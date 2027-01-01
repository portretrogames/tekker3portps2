// SPDX-License-Identifier: MIT
// Arquivos do jogo lidos de DENTRO da imagem do disco (.bin), sem a pasta
// extraída disks/us: o pendrive fica só com o ELF e o .cue/.bin do usuário.
//
// O src/pc abre "disks/us/BIN/F_TITLE0.BIN" e afins (io.c, patch): no PS2,
// Ps2Iso_Abrir procura o arquivo no ISO9660 da faixa 1 e devolve um FILE*
// (funopen) que lê os 2048 bytes de dados de cada setor bruto de 2352. Arquivo
// marcado como Form 2 no XA (vídeo/áudio) sai com os setores brutos inteiros,
// igual à extração do sotn-disk que a versão PC usa.
//
// Leitura em blocos de BLOCO setores brutos numa ida ao pendrive (cada ida
// custa vários ms no console). Só a thread do jogo usa (a música XA tem leitor
// próprio, ps2_xa.c).
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "psyz_ps2.h"

#define RAW 2352
#define DADOS 2048
#define BLOCO 32 // setores brutos por leitura (75 KB)

static FILE* bin;
static long bin_setores;
static int desloc; // início dos dados no setor bruto: 24 (modo 2) ou 16 (modo 1)
static uint32_t raiz_lba, raiz_tam;
static uint8_t bloco[BLOCO * RAW] __attribute__((aligned(64)));
static long bloco_ini = -1;
static int bloco_n;
static unsigned est_leituras;

// Índice da árvore toda, montado uma vez em Ps2Iso_Montar: abrir um arquivo não
// lê diretório do pendrive (o bloco de dados fica no cache). O disco do SOTN
// tem ~300 arquivos e uma dúzia de pastas.
#define INDICE_MAX 1024
#define NOME_MAX 64
typedef struct {
    char caminho[NOME_MAX]; // "BIN/F_TITLE0.BIN" (maiúsculas, sem ";1")
    uint32_t lba, tam;
    uint8_t form2;
} Entrada;
static Entrada indice[INDICE_MAX];
static int indice_n;

// Ponteiro para o setor bruto lba (do bloco em memória); NULL se não deu.
// lim: setores por leitura (até BLOCO). Os arquivos leem BLOCO; o índice lê
// só os setores da pasta (V32: 75 KB por pasta levavam ~8,6 s no pendrive).
static const uint8_t* SetorAte(long lba, int lim) {
    if (!bin || lba < 0 || lba >= bin_setores || lim <= 0) {
        return NULL;
    }
    if (lim > BLOCO) {
        lim = BLOCO;
    }
    if (bloco_ini < 0 || lba < bloco_ini || lba >= bloco_ini + bloco_n) {
        long n = bin_setores - lba;
        if (n > lim) {
            n = lim;
        }
        const char* antes = g_Ps2Passo; // ps2_vigia.c
        g_Ps2Passo = "iso: lendo do pendrive";
        if (fseek(bin, lba * (long)RAW, SEEK_SET) != 0 ||
            fread(bloco, RAW, (size_t)n, bin) != (size_t)n) {
            g_Ps2Passo = antes;
            bloco_ini = -1;
            return NULL;
        }
        g_Ps2Passo = antes;
        bloco_ini = lba;
        bloco_n = (int)n;
        est_leituras++;
    }
    return &bloco[(lba - bloco_ini) * RAW];
}

static const uint8_t* Setor(long lba) { return SetorAte(lba, BLOCO); }

static uint32_t Le32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

// ---- arquivo aberto (funopen) -------------------------------------------------
typedef struct {
    uint32_t lba, tam; // tam em bytes como o jogo vê (2048 ou 2352 por setor)
    int bruto;         // Form 2: setores brutos inteiros
    long pos;
} Arq;

static int ArqLer(void* c, char* dst, int n) {
    Arq* a = c;
    int feito = 0;
    int por_setor = a->bruto ? RAW : DADOS;
    while (feito < n && (uint32_t)a->pos < a->tam) {
        long setor = a->pos / por_setor, off = a->pos % por_setor;
        const uint8_t* s = Setor((long)a->lba + setor);
        if (!s) {
            if (!feito) {
                errno = EIO; // falha do pendrive, não fim do arquivo
                return -1;
            }
            break;
        }
        long k = por_setor - off;
        if (k > n - feito) {
            k = n - feito;
        }
        if (k > (long)a->tam - a->pos) {
            k = (long)a->tam - a->pos;
        }
        memcpy(dst + feito, s + (a->bruto ? 0 : desloc) + off, (size_t)k);
        feito += (int)k;
        a->pos += k;
    }
    return feito;
}

static fpos_t ArqPosicionar(void* c, fpos_t off, int de) {
    Arq* a = c;
    long p;
    switch (de) {
    case SEEK_SET:
        p = (long)off;
        break;
    case SEEK_CUR:
        p = a->pos + (long)off;
        break;
    case SEEK_END:
        p = (long)a->tam + (long)off;
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    if (p < 0) {
        errno = EINVAL;
        return -1;
    }
    a->pos = p;
    return p;
}

static int ArqFechar(void* c) {
    free(c);
    return 0;
}

// ---- diretórios do ISO9660 ---------------------------------------------------
// Acrescenta ao índice o conteúdo do diretório (dlba, dtam), com o prefixo
// "pai/"; desce nas subpastas (até 8 níveis).
static void Indexar(uint32_t dlba, uint32_t dtam, const char* pai, int nivel) {
    if (nivel > 8) {
        return;
    }
    uint32_t setores = dtam / DADOS + (dtam % DADOS != 0);
    for (uint32_t s = 0; s < setores; s++) {
        // lê só o que resta desta pasta (o resto do bloco seriam arquivos)
        uint32_t resta = setores - s;
        const uint8_t* setor = SetorAte((long)dlba + s, resta > BLOCO ? BLOCO : (int)resta);
        if (!setor) {
            return;
        }
        // cópia: descer numa subpasta troca o bloco em memória
        uint8_t d[DADOS];
        memcpy(d, setor + desloc, DADOS);
        for (int i = 0; i < DADOS;) {
            int len = d[i];
            if (len == 0) {
                break; // o resto do setor não tem registro
            }
            if (len < 34 || i + len > DADOS) {
                break;
            }
            const uint8_t* r = &d[i];
            int nl = r[32];
            i += len;
            if (nl == 0 || 33 + nl > len) {
                continue; // nome que não cabe no registro: ignora
            }
            const char* rn = (const char*)&r[33];
            if (nl == 1 && (rn[0] == 0 || rn[0] == 1)) {
                continue; // "." e ".."
            }
            int base = nl;
            for (int k = 0; k < nl; k++) {
                if (rn[k] == ';') {
                    base = k;
                    break;
                }
            }
            if (base > 0 && rn[base - 1] == '.') {
                base--; // "NOME." (sem extensão)
            }
            char caminho[NOME_MAX];
            int n = snprintf(caminho, sizeof(caminho), "%s%.*s", pai, base, rn);
            if (n <= 0 || n >= (int)sizeof(caminho)) {
                continue;
            }
            for (char* c = caminho; *c; c++) {
                *c = (char)toupper((unsigned char)*c);
            }
            uint32_t lba = Le32(&r[2]), tam = Le32(&r[10]);
            if (r[25] & 2) { // pasta
                char filho[NOME_MAX];
                if (snprintf(filho, sizeof(filho), "%s/", caminho) < (int)sizeof(filho)) {
                    Indexar(lba, tam, filho, nivel + 1);
                }
                continue;
            }
            // área do sistema (XA) depois do nome, alinhada em 2: atributos em
            // big-endian, 0x1000 = Form 2, 0x4000 = faixa de áudio do CD (o
            // sotn-disk extrai vazio)
            int form2 = 0;
            int su = 33 + nl + ((nl & 1) ? 0 : 1);
            if (su + 14 <= len && r[su + 6] == 'X' && r[su + 7] == 'A') {
                int attr = (r[su + 4] << 8) | r[su + 5];
                form2 = (attr & 0x1000) != 0;
                if (attr & 0x4000) {
                    tam = 0;
                }
            }
            uint32_t setores = (tam + DADOS - 1) / DADOS;
            // fora da imagem só vale vazio (CD-DA aponta para a faixa 2)
            if (indice_n < INDICE_MAX && (!setores || (long)lba + (long)setores <= bin_setores)) {
                Entrada* e = &indice[indice_n++];
                strcpy(e->caminho, caminho);
                e->lba = lba;
                e->tam = tam;
                e->form2 = (uint8_t)form2;
            }
        }
    }
}

// ---- interface ----------------------------------------------------------------
int Ps2Iso_Montar(const char* cue) {
    if (bin) {
        fclose(bin);
        bin = NULL;
    }
    bloco_ini = -1;
    indice_n = 0;
    // 1ª linha FILE do .cue = a faixa de dados, relativa à pasta do .cue
    // (aceita BOM do Bloco de Notas, "file" minúsculo e nome sem aspas)
    FILE* f = fopen(cue, "r");
    if (!f) {
        printf("ps2: iso: não abri %s\n", cue);
        return 0;
    }
    char lin[512], nome[PS2_CAMINHO_MAX] = "";
    while (fgets(lin, sizeof(lin), f)) {
        char* p = lin;
        if ((uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) {
            p += 3;
        }
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (strncasecmp(p, "FILE", 4) == 0 && (p[4] == ' ' || p[4] == '\t')) {
            p += 5;
            while (*p == ' ' || *p == '\t') {
                p++;
            }
            char* a;
            size_t n;
            if (*p == '"') {
                a = p + 1;
                char* b = strchr(a, '"');
                n = b ? (size_t)(b - a) : 0;
            } else {
                a = p;
                n = strcspn(a, " \t\r\n");
            }
            if (n > 0 && n < sizeof(nome)) {
                memcpy(nome, a, n);
                nome[n] = 0;
            }
            break;
        }
    }
    fclose(f);
    if (!nome[0]) {
        printf("ps2: iso: %s sem linha FILE\n", cue);
        return 0;
    }
    char caminho[PS2_CAMINHO_MAX * 2];
    const char* barra = strrchr(cue, '/');
    if (!barra) {
        barra = strrchr(cue, '\\'); // cdrom0:\DISK1.CUE;1 (ISO do criador)
    }
    if (barra) {
        snprintf(caminho, sizeof(caminho), "%.*s%s", (int)(barra - cue) + 1, cue, nome);
    } else {
        snprintf(caminho, sizeof(caminho), "%s", nome);
    }
    if (!Ps2_CaminhoCd(caminho, sizeof(caminho))) {
        printf("ps2: iso: caminho longo demais: %s\n", caminho);
        return 0;
    }
    printf("ps2: iso: abrindo %s\n", caminho);
    Ps2_LogAgora();
    bin = fopen(caminho, "rb");
    if (!bin) {
        printf("ps2: iso: não abri %s\n", caminho);
        return 0;
    }
    setvbuf(bin, NULL, _IONBF, 0); // os blocos já são grandes
    fseek(bin, 0, SEEK_END);
    bin_setores = ftell(bin) / RAW;
    printf("ps2: iso: %ld setores; lendo o setor 16\n", bin_setores);
    Ps2_LogAgora();
    // descritor primário no setor 16: modo do setor no byte 15
    bloco_ini = -1;
    const uint8_t* s = Setor(16);
    if (s) {
        desloc = s[15] == 2 ? 24 : 16;
    }
    if (!s || s[desloc] != 1 || memcmp(&s[desloc + 1], "CD001", 5) != 0) {
        printf("ps2: iso: %s não tem ISO9660 no setor 16\n", caminho);
        fclose(bin);
        bin = NULL;
        return 0;
    }
    raiz_lba = Le32(&s[desloc + 156 + 2]);
    raiz_tam = Le32(&s[desloc + 156 + 10]);
    printf("ps2: iso: lendo os diretórios\n");
    Ps2_LogAgora();
    Indexar(raiz_lba, raiz_tam, "", 0);
    printf("ps2: iso: índice pronto (%u leituras)\n", est_leituras);
    Ps2_LogAgora();
    if (!indice_n) {
        printf("ps2: iso: %s sem arquivos no ISO9660\n", caminho);
        fclose(bin);
        bin = NULL;
        return 0;
    }
    printf("ps2: iso: arquivos lidos de dentro de %s (%ld setores, modo %d, %d arquivos)\n",
           caminho, bin_setores, desloc == 24 ? 2 : 1, indice_n);
    return 1;
}

int Ps2Iso_Montado(void) { return bin != NULL; }

FILE* Ps2Iso_Abrir(const char* caminho) {
    if (!bin) {
        return NULL;
    }
    // normaliza: sem "/" no começo, maiúsculas, "NOME." = "NOME"
    char quer[NOME_MAX];
    while (*caminho == '/') {
        caminho++;
    }
    size_t n = strlen(caminho);
    if (n >= sizeof(quer)) {
        return NULL;
    }
    for (size_t k = 0; k <= n; k++) {
        quer[k] = (char)toupper((unsigned char)caminho[k]);
    }
    if (n > 0 && quer[n - 1] == '.') {
        quer[n - 1] = 0;
    }
    const Entrada* e = NULL;
    for (int i = 0; i < indice_n && !e; i++) {
        if (strcmp(indice[i].caminho, quer) == 0) {
            e = &indice[i];
        }
    }
    if (!e) {
        return NULL;
    }
    Arq* a = calloc(1, sizeof(Arq));
    if (!a) {
        return NULL;
    }
    a->lba = e->lba;
    a->bruto = e->form2;
    // Form 2: o tamanho no diretório conta 2048 por setor; o arquivo bruto tem 2352
    a->tam = e->form2 ? (e->tam + DADOS - 1) / DADOS * RAW : e->tam;
    FILE* f = funopen(a, ArqLer, NULL, ArqPosicionar, ArqFechar);
    if (!f) {
        free(a);
    }
    return f;
}

unsigned Ps2Iso_Leituras(void) { return est_leituras; }
