// SPDX-License-Identifier: MIT
// Leitor da música XA do disco, adiantado, numa thread própria.
//
// No console cada setor lido do pendrive leva vários ms (às vezes dezenas):
// lido na thread de som, ela parava, a fila do IOP secava e a música e as
// falas picotavam (teste da V24). Aqui uma thread de leitura (prioridade entre
// a do som e a do jogo) busca os setores do canal tocado à frente, num anel de
// XA_ANEL setores (~1,7 s de música); a thread de som só copia da memória
// (Ps2Xa_Proximo) e nunca espera a USB. Faltou setor: o libcd toca um instante
// de silêncio e tenta de novo.
//
// Só lê os setores do canal: aprende a distância entre eles (o SOTN intercala
// 8 canais) e pula direto (lseek); o passo só vale visto 2 vezes seguidas, se
// for potência de 2 (2 a 32), e é conferido de novo a cada 64 saltos.
//
// Modo vídeo (filme .STR, pedido com filme = 1): lê todos os setores, em blocos,
// e separa o áudio (anel de sempre) dos setores de vídeo (anel_v: os 2048 bytes
// de dados, cabeçalho StHEADER + 2016 de imagem), que o ps2_filme.c entrega ao
// libcd no ritmo do disco. Só lê um bloco com espaço nos dois anéis.
//
// Inclui o <kernel.h> do ps2sdk: alvo psyz_ps2_os (ver ps2_os.c).
#include <kernel.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "psyz_ps2.h"

extern void* _gp;

#define SETOR 2352
#define XA_ANEL 32        // setores do canal guardados à frente
#define GAP_MAX 64        // setores seguidos de outro canal: fim do trecho

static uint8_t anel[XA_ANEL][SETOR] __attribute__((aligned(64)));
static int anel_abs[XA_ANEL];
static unsigned anel_ini, anel_n;

#define V_ANEL 256        // setores de vídeo guardados à frente (~25 quadros)
#define V_DADOS 2048
static uint8_t anel_v[V_ANEL][V_DADOS] __attribute__((aligned(64)));
static int anel_v_abs[V_ANEL];
static unsigned anel_v_ini, anel_v_n;

// pedido (escrito pelo jogo em Ps2Xa_Comecar/Parar, lido pelo leitor)
static char p_caminho[PS2_CAMINHO_MAX];
static long p_setor_arq;      // setor dentro do arquivo .bin
static int p_setor_abs;       // setor absoluto do disco (para o libcd)
static int p_filtro;          // CdlModeSF ligado
static uint8_t p_arq, p_can;  // filtro (arquivo, canal)
static int p_filme;           // modo vídeo (.STR)
static unsigned geracao;      // muda a cada pedido
static int ativo;
static int fim; // 0 = lendo; 1 = trecho acabou (outro canal); 2 = fim do arquivo/erro

static int trava = -1, acorda = -1;
static volatile int tid = -1;
static volatile unsigned est_lidos, est_faltas;

static void Travar(void) { WaitSema(trava); }
static void Destravar(void) { SignalSema(trava); }

// ---- leitor -----------------------------------------------------------------
static struct {
    int fd;
    char caminho[PS2_CAMINHO_MAX];
    long setor_arq; // próximo setor a ler no arquivo
    int setor_abs;  // setor absoluto correspondente
    int filtro;
    uint8_t arq, can;
    int filme;
    int passo, candidato, tem_anterior, saltos;
} L = {.fd = -1};

static int Combina(const uint8_t* s) {
    if ((s[0x12] & 0x44) != 0x44) { // não é áudio em tempo real
        return 0;
    }
    return !L.filtro || (s[0x10] == L.arq && s[0x11] == L.can);
}

// Lendo um por um (procurando o canal), BLOCO setores numa leitura só: cada
// ida ao pendrive custa vários ms, e procurar o canal depois de uma troca de
// fala lia até 8 setores separados (no PCSX2 com 15 ms por leitura, ~0,3 s
// de silêncio no começo da fala). No modo de salto, só o setor do canal.
#define BLOCO 8
static uint8_t bloco[BLOCO][SETOR] __attribute__((aligned(64)));
static long bloco_ini = -1; // setor do arquivo em bloco[0]
static int bloco_n;

// Uma leitura do pendrive, com até 3 tentativas (falha passageira da USB).
// Devolve os bytes lidos (0 = fim do arquivo) ou -1 (erro que ficou).
static int LerTentando(void* d, int tam) {
    int r = -1;
    for (int t = 0; t < 3 && r < 0; t++) {
        if (lseek(L.fd, (off_t)L.setor_arq * SETOR, SEEK_SET) >= 0) {
            r = read(L.fd, d, tam);
        }
    }
    return r;
}

static int LerSetor(uint8_t* s, int um_so) {
    long k = L.setor_arq - bloco_ini;
    if (bloco_ini >= 0 && k >= 0 && k < bloco_n) {
        memcpy(s, bloco[k], SETOR);
    } else if (um_so) {
        if (LerTentando(s, SETOR) != SETOR) {
            return 0;
        }
        est_lidos++;
    } else {
        int r = LerTentando(bloco, sizeof(bloco));
        if (r < SETOR) {
            bloco_ini = -1;
            return 0;
        }
        bloco_ini = L.setor_arq;
        bloco_n = r / SETOR;
        est_lidos += (unsigned)bloco_n;
        memcpy(s, bloco[0], SETOR);
    }
    L.setor_arq++;
    L.setor_abs++;
    return 1;
}

static int PassoValido(int p) { return p >= 2 && p <= 32 && !(p & (p - 1)); }

// Próximo setor do canal em s. 1 = achou; 0 = fim do arquivo (ou erro de
// leitura); -1 = fim do trecho (GAP_MAX setores seguidos de outro canal).
static int Proximo(uint8_t* s, int* abs) {
    int pulou = 0, lidos = 0, gap = 0;
    if (L.passo && ++L.saltos >= 64) {
        L.passo = 0;
        L.saltos = 0;
    }
    if (L.passo) {
        pulou = L.passo - 1;
        L.setor_arq += pulou;
        L.setor_abs += pulou;
    }
    for (;;) {
        if (!LerSetor(s, pulou && !lidos)) {
            if (pulou && !lidos) { // o salto passou do fim: volta, um por um
                L.setor_arq -= pulou;
                L.setor_abs -= pulou;
                pulou = 0;
                L.passo = 0;
                continue;
            }
            return 0;
        }
        lidos++;
        if (!Combina(s)) {
            if (pulou && lidos == 1) {
                // o salto caiu fora do canal: volta ao começo do trecho
                // pulado e procura um por um (em bloco), sem perder setor
                L.setor_arq -= pulou + 1;
                L.setor_abs -= pulou + 1;
                pulou = 0;
                lidos = 0;
                L.passo = 0;
                L.candidato = 0;
                continue;
            }
            if (++gap >= GAP_MAX) {
                return -1;
            }
            continue;
        }
        if (pulou && lidos > 1) {
            L.passo = 0; // o salto não caiu no canal: aprende de novo
            L.candidato = 0;
        } else if (!pulou && L.tem_anterior) {
            if (lidos == L.candidato && PassoValido(lidos)) {
                L.passo = lidos;
                L.saltos = 0;
            }
            L.candidato = lidos;
        }
        L.tem_anterior = 1;
        *abs = L.setor_abs - 1;
        return 1;
    }
}

// Modo vídeo: lê um bloco (até BLOCO setores) e separa áudio e vídeo nos anéis.
// Chamado com espaço para o bloco inteiro nos dois anéis; a leitura (lenta)
// fora da trava. 1 = leu; 0 = fim do arquivo (ou erro de leitura).
static int BlocoFilme(unsigned minha) {
    int r = LerTentando(bloco, sizeof(bloco));
    if (r < SETOR) {
        return 0;
    }
    int n = r / SETOR;
    est_lidos += (unsigned)n;
    Travar();
    if (minha == geracao) { // o pedido não mudou durante a leitura
        for (int i = 0; i < n; i++) {
            const uint8_t* s = bloco[i];
            if (Combina(s)) {
                if (anel_n >= XA_ANEL) {
                    continue; // sem a thread de som ninguém consome: fora
                }
                unsigned p = (anel_ini + anel_n) % XA_ANEL;
                memcpy(anel[p], s, SETOR);
                anel_abs[p] = L.setor_abs + i;
                anel_n++;
            } else if (!(s[0x12] & 0x20) && s[0x18] == 0x60 && s[0x19] == 0x01) {
                // dados (forma 1) com o id 0x0160 do StHEADER: vídeo
                unsigned p = (anel_v_ini + anel_v_n) % V_ANEL;
                memcpy(anel_v[p], s + 0x18, V_DADOS);
                anel_v_abs[p] = L.setor_abs + i;
                anel_v_n++;
            }
        }
    }
    Destravar();
    L.setor_arq += n;
    L.setor_abs += n;
    return 1;
}

// múltiplos de 64 bytes: a leitura do IOP chega por DMA e mexe no cache por
// linhas inteiras; nada de outra variável dividindo a última linha
#define SETOR_64 ((SETOR + 63) & ~63)
static uint8_t buf[SETOR_64] __attribute__((aligned(64)));
static uint8_t pilha[16 * 1024] __attribute__((aligned(64)));

static void Leitor(void* arg) {
    (void)arg;
    unsigned minha = ~0u;
    for (;;) {
        g_Ps2PassoXa = "esperando pedido";
        WaitSema(acorda);
        for (;;) {
            g_Ps2PassoXa = "trava";
            Travar();
            // modo vídeo: espaço para um bloco nos dois anéis (o de áudio só
            // conta com a thread de som rodando: sem ela, o áudio é jogado
            // fora e o vídeo não para)
            int sem_som = g_Ps2SomThread < 0;
            if (!ativo || fim || (anel_n >= XA_ANEL && !(L.filme && sem_som)) ||
                (L.filme && minha == geracao &&
                 ((!sem_som && XA_ANEL - anel_n < BLOCO) || V_ANEL - anel_v_n < BLOCO))) {
                Destravar();
                break;
            }
            if (minha != geracao) { // pedido novo: posição, filtro, arquivo
                minha = geracao;
                int reabrir = L.fd < 0 || strcmp(L.caminho, p_caminho) != 0;
                strcpy(L.caminho, p_caminho);
                L.setor_arq = p_setor_arq;
                L.setor_abs = p_setor_abs;
                L.filtro = p_filtro;
                L.arq = p_arq;
                L.can = p_can;
                L.filme = p_filme;
                L.passo = L.candidato = L.tem_anterior = L.saltos = 0;
                Destravar();
                if (reabrir) {
                    bloco_ini = -1;
                    if (L.fd >= 0) {
                        close(L.fd);
                    }
                    g_Ps2PassoXa = "abrindo o .bin";
                    L.fd = open(L.caminho, O_RDONLY);
                }
                if (L.fd < 0) {
                    Travar();
                    if (minha == geracao) {
                        fim = 2;
                    }
                    Destravar();
                    break;
                }
                continue;
            }
            Destravar();
            if (L.filme) {
                g_Ps2PassoXa = "lendo (filme)";
                if (!BlocoFilme(minha)) {
                    Travar();
                    if (minha == geracao) {
                        fim = 2;
                    }
                    Destravar();
                }
                continue;
            }
            int abs = 0;
            g_Ps2PassoXa = "lendo";
            int ok = Proximo(buf, &abs); // a parte lenta, sem a trava
            Travar();
            if (minha == geracao) { // o pedido não mudou durante a leitura
                if (ok > 0) {
                    unsigned p = (anel_ini + anel_n) % XA_ANEL;
                    memcpy(anel[p], buf, SETOR);
                    anel_abs[p] = abs;
                    anel_n++;
                } else {
                    fim = ok < 0 ? 1 : 2;
                }
            }
            Destravar();
        }
    }
}

// ---- interface (ps2_interno.h) -----------------------------------------------
int Ps2Xa_Iniciar(int prioridade) {
    ee_sema_t s;
    memset(&s, 0, sizeof(s));
    s.init_count = 1;
    s.max_count = 1;
    trava = CreateSema(&s);
    s.init_count = 0;
    acorda = CreateSema(&s);
    if (trava < 0 || acorda < 0) {
        if (trava >= 0) {
            DeleteSema(trava);
        }
        if (acorda >= 0) {
            DeleteSema(acorda);
        }
        trava = acorda = -1;
        return 0;
    }
    ee_thread_t t;
    memset(&t, 0, sizeof(t));
    t.func = (void*)Leitor;
    t.stack = pilha;
    t.stack_size = sizeof(pilha);
    t.gp_reg = &_gp;
    t.initial_priority = prioridade;
    int id = CreateThread(&t);
    if (id < 0 || StartThread(id, NULL) < 0) {
        printf("ps2: xa: thread de leitura não criada (%d)\n", id);
        if (id >= 0) {
            DeleteThread(id);
        }
        DeleteSema(trava);
        DeleteSema(acorda);
        trava = acorda = -1;
        return 0;
    }
    tid = id; // só agora o libcd passa a usar o leitor
    printf("ps2: xa: leitor adiantado, thread %d (prioridade %d)\n", tid, prioridade);
    return 1;
}

int Ps2Xa_Pronto(void) { return tid >= 0; }
int Ps2Xa_Thread(void) { return tid; }

void Ps2Xa_Comecar(const char* caminho, long setor_arq, int setor_abs, int filtro,
                   int arq, int canal, int filme) {
#ifdef PS2_LOG
    static int pedidos;
    if (pedidos < 40) { // no log: qual trecho do disco o jogo pediu
        pedidos++;
        printf("ps2: xa: pedido setor %d (arquivo %ld) filtro %d arq %d canal %d filme %d\n",
               setor_abs, setor_arq, filtro, arq, canal, filme);
    }
#endif
#ifdef PS2_SEM_XA
    // diagnóstico (ps2_compilar.sh SEM_XA=1): nenhuma leitura de música/vídeo
    return;
#endif
    if (tid < 0) {
        return;
    }
    if (strlen(caminho) >= sizeof(p_caminho)) {
        printf("ps2: xa: caminho longo demais: %s\n", caminho);
        Ps2Xa_Parar();
        return;
    }
    Travar();
    strcpy(p_caminho, caminho);
    p_setor_arq = setor_arq;
    p_setor_abs = setor_abs;
    p_filtro = filtro;
    p_arq = (uint8_t)arq;
    p_can = (uint8_t)canal;
    p_filme = filme;
    geracao++;
    anel_ini = anel_n = 0;
    anel_v_ini = anel_v_n = 0;
    fim = 0;
    ativo = 1;
    Destravar();
    SignalSema(acorda);
}

void Ps2Xa_Parar(void) {
    if (tid < 0) {
        return;
    }
    Travar();
    ativo = 0;
    geracao++;
    anel_ini = anel_n = 0;
    anel_v_ini = anel_v_n = 0;
    Destravar();
}

// Sem a trava (uma palavra só): o ps2_filme.c chama em laço apertado.
unsigned Ps2Xa_Geracao(void) { return *(volatile unsigned*)&geracao; }

int Ps2Xa_ProximoVideo(unsigned char* dados, int* setor_abs, unsigned* ger) {
    int r;
    *ger = geracao; // antes da trava: quem chama compara sempre
    if (tid < 0) {
        return -1;
    }
    Travar();
    *ger = geracao;
    if (anel_v_n) {
        memcpy(dados, anel_v[anel_v_ini], V_DADOS);
        *setor_abs = anel_v_abs[anel_v_ini];
        anel_v_ini = (anel_v_ini + 1) % V_ANEL;
        anel_v_n--;
        r = 1;
    } else {
        r = !ativo || !p_filme || fim ? -1 : 0;
    }
    int acordar = r > 0 && V_ANEL - anel_v_n >= BLOCO; // só se o leitor pode ler
    Destravar();
    if (acordar) {
        SignalSema(acorda); // leitor: completa os anéis
    }
    return r;
}

int Ps2Xa_Proximo(unsigned char* setor, int* setor_abs) {
    int r;
    if (tid < 0) {
        return -1;
    }
    Travar();
    if (anel_n) {
        memcpy(setor, anel[anel_ini], SETOR);
        *setor_abs = anel_abs[anel_ini];
        anel_ini = (anel_ini + 1) % XA_ANEL;
        anel_n--;
        r = 1;
    } else {
        r = !ativo || fim == 1 ? -1 : fim == 2 ? -2 : 0;
        if (!r) {
            est_faltas++;
        }
    }
    Destravar();
    if (r >= 0) {
        SignalSema(acorda); // leitor: completa o anel
    }
    return r;
}

void Ps2Xa_Estatisticas(unsigned* lidos, unsigned* faltas) {
    *lidos = est_lidos;   // só crescem: quem lê faz a diferença
    *faltas = est_faltas;
}
