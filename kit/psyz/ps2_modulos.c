// SPDX-License-Identifier: MIT
// Psyz_ModuleOpen/Close no PS2: procura o overlay na tabela (todos estão
// ligados no ELF) em vez de abrir um .so/.prx.
//
// Reabrir um overlay: no PS1, entrar de novo numa área lê o overlay do CD, e
// os dados dele voltam ao valor inicial (no PC o dlclose/dlopen faz o mesmo).
// Aqui o overlay está sempre na RAM, então na 2ª abertura em diante:
//   - o .data (seção .data.mdata_<nome>) é lido de novo do próprio ELF;
//   - o .bss (.bss.mbss_<nome>) é zerado.
// Visto no PCSX2 em 21/11/2026: o menu ('sel') fecha e reabre ao sair do título.
// Ler do ELF não gasta RAM; guardar uma cópia de todos os .data custaria ~6,6 MB.
//
// Abrir um overlay que já está aberto (sem fechar antes) não reinicia nada:
// conta mais uma referência, chama start(param) de novo (o PC também chama
// psyz_module_start a cada abertura: as armas preenchem a tabela de funções no
// param) e devolve o mesmo descritor, como o dlopen.
//
// Se reler o .data falhar (ELF inacessível), o overlay abre assim mesmo, com
// os dados da visita anterior, e o log avisa: recusar faria o jogo abortar
// (HandleWeaponPrg chama abort()). A leitura vai para um buffer à parte, então
// a falha nunca deixa meio .data trocado.
#include <psyz/log.h>
#include <psyz/module.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psyz_ps2.h"
#include "ps2_modulos.h"

#define MAX_ABERTOS 16
static struct {
    const Ps2Modulo* m;
    int refs;
} abertos[MAX_ABERTOS];
static unsigned char* ja_aberto; // [g_Ps2ModulosQtd]: o overlay já rodou
char g_Ps2CaminhoElf[PS2_CAMINHO_MAX];       // ps2_interno.h

// tamanho de [ini, fim) sem aritmética de ponteiro nulo (overlay sem .data/.bss
// tem os dois símbolos fracos em NULL)
static uint32_t Tamanho(const char* ini, const char* fim) {
    if (!ini || !fim || fim < ini) {
        return 0;
    }
    return (uint32_t)((uintptr_t)fim - (uintptr_t)ini);
}

static void LogTamanhos(void) {
    static int feito;
    unsigned dados = 0, bss = 0;
    if (feito) {
        return;
    }
    feito = 1;
    for (int i = 0; i < g_Ps2ModulosQtd; i++) {
        const Ps2Modulo* m = &g_Ps2Modulos[i];
        dados += Tamanho(m->dados_ini, m->dados_fim);
        bss += Tamanho(m->bss_ini, m->bss_fim);
    }
    INFOF("ps2: %d overlays no ELF, .data somado %u KB, .bss somado %u KB",
          g_Ps2ModulosQtd, dados / 1024, bss / 1024);
    ja_aberto = calloc(g_Ps2ModulosQtd > 0 ? g_Ps2ModulosQtd : 1, 1);
    if (!ja_aberto) {
        ERRORF("sem memória para a lista de overlays: não serão reiniciados");
    }
}

static uint32_t Le32(const unsigned char* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Soma de conferência (FNV-1a por palavra + bytes do fim) de um .data.
static uint32_t Soma(const unsigned char* p, uint32_t tam) {
    uint32_t h = 2166136261u;
    uint32_t i = 0;
    for (; i + 4 <= tam; i += 4) {
        h = (h ^ Le32(p + i)) * 16777619u;
    }
    for (; i < tam; i++) {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

// Soma do .data de cada overlay como está no ELF (calculada no boot, antes de
// qualquer overlay rodar): a releitura só copia o que bater com ela.
static uint32_t* assinaturas;

void Ps2Modulos_Assinar(void) {
    if (assinaturas || g_Ps2ModulosQtd <= 0) {
        return;
    }
    assinaturas = malloc(g_Ps2ModulosQtd * sizeof(*assinaturas));
    if (!assinaturas) {
        ERRORF("sem memória para as somas dos overlays: releitura sem conferência");
        return;
    }
    for (int i = 0; i < g_Ps2ModulosQtd; i++) {
        const Ps2Modulo* m = &g_Ps2Modulos[i];
        assinaturas[i] = Soma((const unsigned char*)m->dados_ini,
                              Tamanho(m->dados_ini, m->dados_fim));
    }
}

// ELF aberto, com os PT_LOAD lidos uma vez só: no pendrive cada leitura é
// uma ida ao IOP/USB (~10 ms), e reler cabeçalho e segmentos a cada amostra
// custava ~1,6 s no boot do console.
#define MAX_SEGS 16
typedef struct {
    FILE* f;
    int n;
    struct {
        uint32_t off, vaddr, filesz;
    } seg[MAX_SEGS];
} ElfAberto;

// Abre o ELF e lê a tabela de segmentos; 0 = ok (feche com FecharElf).
static int AbrirElf(const char* caminho, ElfAberto* e) {
    unsigned char cab[52], ph[32];
    e->n = 0;
    e->f = fopen(caminho, "rb");
    if (!e->f) {
        return -1;
    }
    if (fread(cab, 1, sizeof(cab), e->f) == sizeof(cab) && !memcmp(cab, "\177ELF", 4)) {
        uint32_t phoff = Le32(cab + 0x1C);
        unsigned phent = cab[0x2A] | (cab[0x2B] << 8);
        unsigned phnum = cab[0x2C] | (cab[0x2D] << 8);
        // a tabela é contígua: uma leitura por entrada, sem voltar ao início.
        // Leitura curta no meio ou PT_LOAD demais: falha (tabela pela metade
        // daria "não leu" mais tarde, longe da causa).
        int ok = phent >= sizeof(ph) && fseek(e->f, (long)phoff, SEEK_SET) == 0;
        for (unsigned i = 0; ok && i < phnum; i++) {
            if ((i > 0 && phent > sizeof(ph) &&
                 fseek(e->f, (long)(phoff + i * phent), SEEK_SET) != 0) ||
                fread(ph, 1, sizeof(ph), e->f) != sizeof(ph)) {
                ok = 0;
            } else if (Le32(ph) == 1) { // PT_LOAD
                if (e->n == MAX_SEGS) {
                    ERRORF("'%s': mais de %d PT_LOAD", caminho, MAX_SEGS);
                    ok = 0;
                } else {
                    e->seg[e->n].off = Le32(ph + 4);
                    e->seg[e->n].vaddr = Le32(ph + 8);
                    e->seg[e->n].filesz = Le32(ph + 16);
                    e->n++;
                }
            }
        }
        if (!ok) {
            e->n = 0;
        }
    }
    if (e->n == 0) {
        fclose(e->f);
        e->f = NULL;
        return -1;
    }
    return 0;
}

static void FecharElf(ElfAberto* e) {
    if (e->f) {
        fclose(e->f);
        e->f = NULL;
    }
}

// Lê [end, end+tam) do ELF aberto em dst (0 = leu tudo): acha o PT_LOAD que
// contém a faixa e converte para posição no arquivo (p_offset + endereço -
// p_vaddr).
static int LerDoElf(ElfAberto* e, uint32_t end, void* dst, uint32_t tam) {
    for (int i = 0; i < e->n; i++) {
        uint32_t vaddr = e->seg[i].vaddr, filesz = e->seg[i].filesz;
        if (end < vaddr || end - vaddr > filesz || tam > filesz - (end - vaddr)) {
            continue; // não contém a faixa inteira
        }
        return fseek(e->f, (long)(e->seg[i].off + (end - vaddr)), SEEK_SET) == 0 &&
                       fread(dst, 1, tam, e->f) == tam
                   ? 0
                   : -1;
    }
    return -1;
}

// Relê o .data do overlay i do ELF num buffer à parte e só copia se leu tudo
// e a soma bate com a do boot: falha não deixa meio .data nem dado de outro
// build.
static int RelerDoElf(int i, char* ini, uint32_t tam) {
    uint32_t end = (uint32_t)(uintptr_t)ini;
    if (tam == 0) {
        return 0;
    }
    if (!g_Ps2CaminhoElf[0]) {
        ERRORF("nenhum ELF com os overlays (ver o boot): não dá para reler");
        return -1;
    }
    unsigned char* tmp = malloc(tam);
    if (!tmp) {
        ERRORF("sem memória para reler %u bytes do overlay", (unsigned)tam);
        return -1;
    }
    int ok = -1;
    ElfAberto e;
    if (AbrirElf(g_Ps2CaminhoElf, &e) != 0) {
        ERRORF("não abriu o ELF '%s' para reler o overlay", g_Ps2CaminhoElf);
    } else {
        ok = LerDoElf(&e, end, tmp, tam);
        FecharElf(&e);
        if (ok != 0) {
            ERRORF("não leu %u bytes em %08X do ELF", (unsigned)tam, (unsigned)end);
        } else if (!assinaturas) {
            // sem a soma não dá para saber se é deste build: não arrisca
            ERRORF("sem as somas do boot: .data relido não copiado");
            ok = -1;
        } else if (Soma(tmp, tam) != assinaturas[i]) {
            ERRORF("o .data relido de '%s' não bate com o do boot (ELF de outro "
                   "build?): não copiado", g_Ps2CaminhoElf);
            ok = -1;
        }
    }
    if (ok == 0) {
        memcpy(ini, tmp, tam);
    }
    free(tmp);
    return ok;
}

// -1 = diferente ou não leu; 0 = .data pequeno demais (não conta); n = amostras
static int ConfereModulo(ElfAberto* e, const Ps2Modulo* m) {
    unsigned char buf[64];
    uint32_t ini = (uint32_t)(uintptr_t)m->dados_ini;
    uint32_t tam = Tamanho(m->dados_ini, m->dados_fim);
    if (tam < sizeof(buf)) {
        return 0;
    }
    // começo, meio e fim, sempre dentro do .data
    uint32_t pos[3] = {0, ((tam - sizeof(buf)) / 2) & ~3u, tam - sizeof(buf)};
    for (int k = 0; k < 3; k++) {
        if (LerDoElf(e, ini + pos[k], buf, sizeof(buf)) != 0 ||
            memcmp(buf, (const char*)m->dados_ini + pos[k], sizeof(buf)) != 0) {
            return -1;
        }
    }
    return 3;
}

// O ELF em `caminho` é deste build? Escolha rápida do arquivo no boot (antes
// de abrir qualquer overlay, quando os .data na memória ainda são os do
// arquivo): amostras do .data de ~8 overlays espalhados e do último. A
// garantia de verdade é a soma conferida em cada releitura (RelerDoElf).
int Ps2_ElfConfere(const char* caminho) {
    ElfAberto e;
    if (AbrirElf(caminho, &e) != 0) {
        return 0;
    }
    int amostras = 0, n = 0;
    int qtd = g_Ps2ModulosQtd;
    int passo = qtd > 8 ? qtd / 8 : 1;
    for (int i = 0; i < qtd && n >= 0; i += passo) {
        if ((n = ConfereModulo(&e, &g_Ps2Modulos[i])) > 0) {
            amostras += n;
        }
    }
    if (n >= 0 && qtd > 0 && (qtd - 1) % passo != 0) {
        if ((n = ConfereModulo(&e, &g_Ps2Modulos[qtd - 1])) > 0) {
            amostras += n;
        }
    }
    FecharElf(&e);
    return n >= 0 && amostras > 0;
}

PsyzModule Psyz_ModuleOpen(const char* name, void* param) {
    LogTamanhos();
    if (!name) {
        ERRORF("overlay sem nome");
        return 0;
    }
    // já aberto: mais uma referência, sem reiniciar (como o dlopen)
    for (int d = 0; d < MAX_ABERTOS; d++) {
        if (abertos[d].m && !strcmp(abertos[d].m->nome, name)) {
            abertos[d].refs++;
            WARNF("overlay '%s' aberto de novo sem fechar (refs=%d)", name,
                  abertos[d].refs);
            abertos[d].m->start(param);
            return (PsyzModule)(d + 1);
        }
    }
    for (int i = 0; i < g_Ps2ModulosQtd; i++) {
        const Ps2Modulo* m = &g_Ps2Modulos[i];
        if (strcmp(m->nome, name) != 0) {
            continue;
        }
        int d;
        for (d = 0; d < MAX_ABERTOS && abertos[d].m; d++) {
        }
        if (d == MAX_ABERTOS) {
            ERRORF("muitos overlays abertos ao mesmo tempo");
            return 0;
        }
        uint32_t dados = Tamanho(m->dados_ini, m->dados_fim);
        uint32_t bss = Tamanho(m->bss_ini, m->bss_fim);
        if (ja_aberto && ja_aberto[i]) {
            if (RelerDoElf(i, m->dados_ini, dados) != 0) {
                ERRORF("overlay '%s' reaberto SEM reiniciar o .data (ficam os "
                       "valores da visita anterior)", m->nome);
            }
            if (bss) {
                memset(m->bss_ini, 0, bss);
            }
            INFOF("ps2: overlay '%s' reaberto: .data relido do ELF (%u B), "
                  ".bss zerado (%u B)", m->nome, (unsigned)dados, (unsigned)bss);
        } else {
            INFOF("ps2: overlay '%s' (.data %u B, .bss %u B)", m->nome,
                  (unsigned)dados, (unsigned)bss);
        }
        if (ja_aberto) {
            ja_aberto[i] = 1;
        }
        abertos[d].m = m;
        abertos[d].refs = 1;
        m->start(param);
        return (PsyzModule)(d + 1);
    }
    ERRORF("overlay '%s' não está no ELF", name);
    return 0;
}

void Psyz_ModuleClose(PsyzModule module) {
    if (module == 0 || module > MAX_ABERTOS || !abertos[module - 1].m) {
        WARNF("overlay %u inválido ou já fechado", module);
        return;
    }
    if (--abertos[module - 1].refs > 0) {
        return; // ainda tem quem use
    }
    abertos[module - 1].m->stop();
    abertos[module - 1].m = NULL;
}
