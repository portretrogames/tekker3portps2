// SPDX-License-Identifier: MIT
// SPU do PS1 tocada no chip de som do PS2 (SPU2), com reverberação (kit 0.23.0).
//
// Antes (e ainda com SPU_SOFT=1 no ps2_compilar.sh): a SPU inteira era
// calculada no EE pelo PsyZ (psyz_spu.c: 24 vozes ADPCM, envelope e eco),
// ~3,3 ms por VBlank no console. Agora o psyz_spu.c guarda o que o jogo
// escreve e chama os ganchos daqui; quem toca é a SPU2, pelo caminho da SPU
// do PS1 do kit (kit/som_spu1.h + kit/iop/audsrv/src/ps1spu.c, o mesmo do
// Tekken 3). A música XA continua no EE (só a parte do CD do psyz_spu.c) e
// vai para o audsrv como PCM, como antes.
//
// Fila (a thread do jogo põe, a thread de som tira a cada VBlank):
//   registrador: a palavra do pacote pronta, 1<<28 | i<<16 | valor
//   memória:     3<<28 | bloco inicial << 13 | (blocos - 1), em blocos de 64
//                bytes da RAM do PS1 (o pacote do IOP só aceita de 64 em 64;
//                os bytes saem da cópia da RAM do psyz_spu.c na hora de montar
//                o pacote, então vai sempre o conteúdo mais novo)
// Cada item tem um número de série (seq). A resposta de um pacote vem com o
// seq que ele levou: o psyz_spu.c usa isso para não ler o ENVX de antes do KON.
// A fila é protegida desligando as interrupções (DIntr): sem interrupção o EE
// não troca de thread, e cada operação é curta. A cópia dos bytes da RAM é
// feita fora disso (se o jogo escrever por cima ao mesmo tempo, a escrita nova
// também entrou na fila e o pedaço vai de novo).
#include <kernel.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "kit/som_spu1.h"
#include "psyz_ps2.h"

#ifndef PS2_SPU_SOFTWARE

// psyz_spu.c
unsigned char* Psyz_SpuGetRam(void);
void Psyz_Spu2Ligar(int ligada);
void Psyz_Spu2Resposta(const unsigned short* envx, unsigned endx, unsigned seq);
void Psyz_Spu2Registradores(unsigned short regs[256]);

#define RAM_PS1 0x80000u
#define BLOCO 64u
#define N_BLOCOS (RAM_PS1 / BLOCO)    // 8192: cabe em 13 bits
#define FILA 16384u                   // itens (64 KB)
#define PACOTES_POR_VB 4              // até ~64 KB por VBlank nos carregamentos
#define COPIAS 64                     // trechos de memória num pacote
#define DADOS_MAX (8192u / BLOCO)     // blocos por trecho: o IOP copia num
                                      // buffer de 8 KB (trans_buf do ps1spu.c);
                                      // maior que isso ele joga o resto fora

static uint32_t fila[FILA];
static unsigned fila_ini, fila_n;
static unsigned seq_total;            // seq do último item posto
static unsigned seq_tirado;           // seq do último item tirado
static volatile int transbordou;
static int ativa;

static uint32_t pacote[KIT_SPU1_PALAVRAS] __attribute__((aligned(64)));
static struct {
    unsigned palavra, origem, bytes;
} copia[COPIAS];
static unsigned seq_em_voo;
static int com_voo;                   // há resposta de pacote nosso para ler
static unsigned pendente_n, pendente_seq; // pacote montado que o kit recusou
static uint32_t erros_iop;            // blocos recusados pela SPU2 (total do IOP)

static volatile uint32_t est_pacotes, est_bytes, est_regs, est_ressinc;

// ---- fila (chamar com as interrupções desligadas) --------------------------
static void Por(uint32_t item) {
    if (fila_n >= FILA) {
        transbordou = 1;
        return;
    }
    fila[(fila_ini + fila_n) % FILA] = item;
    fila_n++;
    seq_total++;
}

static uint32_t ItemMem(unsigned ini, unsigned n) {
    return (3u << 28) | (ini << 13) | (n - 1u);
}

static void PorMem(unsigned ini, unsigned fim) { // blocos [ini, fim), fim <= N_BLOCOS
    if (ini >= fim) {
        return;
    }
    // junta com o último item se for memória encostada ou sobreposta
    if (fila_n) {
        uint32_t* u = &fila[(fila_ini + fila_n - 1u) % FILA];
        if ((*u >> 28) == 3u) {
            unsigned a = (*u >> 13) & 0x1FFFu, b = a + (*u & 0x1FFFu) + 1u;
            if (fim >= a && ini <= b) {
                unsigned na = ini < a ? ini : a, nb = fim > b ? fim : b;
                *u = ItemMem(na, nb - na);
                return;
            }
        }
    }
    Por(ItemMem(ini, fim - ini));
}

// i = registrador (deslocamento / 2). Devolve o seq do item.
unsigned Ps2Spu2_Reg(unsigned i, unsigned short v) {
    int di = DIntr();
    Por((1u << 28) | ((i & 0x1FFu) << 16) | v);
    unsigned s = seq_total;
    if (di) {
        EIntr();
    }
    return s;
}

void Ps2Spu2_Mem(unsigned end, unsigned tam) {
    if (!tam) {
        return;
    }
    if (tam > RAM_PS1) {
        tam = RAM_PS1;
    }
    end &= RAM_PS1 - 1u;
    unsigned ini = end / BLOCO, fim = (end + tam + BLOCO - 1u) / BLOCO;
    int di = DIntr();
    if (fim > N_BLOCOS) { // passou do fim da RAM: o resto volta ao começo
        PorMem(0, fim - N_BLOCOS);
        fim = N_BLOCOS;
    }
    PorMem(ini, fim);
    if (di) {
        EIntr();
    }
}

// Registradores que não vão de novo numa ressincronização: KON e KOFF
// (tocariam/cortariam vozes), ENDX e ENVX (só leitura na prática), e os da
// transferência (a memória vai em pacote próprio).
static int SoLeituraOuChave(unsigned i) {
    if (i < 0xC0u) {
        return (i & 7u) == 6u; // ENVX de cada voz
    }
    return i == 0xC4u || i == 0xC5u || i == 0xC6u || i == 0xC7u || // KON, KOFF
           i == 0xCEu || i == 0xCFu ||                             // ENDX
           i == 0xD3u || i == 0xD4u || i == 0xD6u || i == 0xD7u;   // transf., SPUSTAT
}

// Tudo de novo: KOFF em todas as vozes, a RAM inteira e os registradores.
// Ao ligar, depois de a fila transbordar (o jogo escreveu demais sem a thread
// de som rodar: as chaves dessa hora se perdem) e se a SPU2 recusou dados.
// Ordem (revisão): vozes e eco, depois a RAM, e só no fim o mBASE (se o jogo
// já deu um: com 0 o IOP poria a área de trabalho em cima das amostras) e o
// SPUCNT (liga o eco só com tudo no lugar).
#define REG_MBASE 0xD1u
#define REG_SPUCNT 0xD5u
static void Ressincronizar(void) {
    static unsigned short regs[256];
    int di = DIntr();
    seq_tirado += fila_n; // o que estava na fila conta como enviado
    fila_ini = fila_n = 0;
    pendente_n = 0;
    transbordou = 0;
    Psyz_Spu2Registradores(regs);
    // eco desligado enquanto a área e a RAM chegam (revisão: depois de um
    // transbordo o efeito podia estar ligado no IOP)
    Por((1u << 28) | (REG_SPUCNT << 16) | (regs[REG_SPUCNT] & 0xFF7Fu));
    Por((1u << 28) | (0xC6u << 16) | 0xFFFFu); // KOFF 0-15
    Por((1u << 28) | (0xC7u << 16) | 0x00FFu); // KOFF 16-23
    for (unsigned i = 0; i < 256u; i++) {
        if (!SoLeituraOuChave(i) && i != REG_MBASE && i != REG_SPUCNT) {
            Por((1u << 28) | (i << 16) | regs[i]);
        }
    }
    PorMem(0, N_BLOCOS);
    if (regs[REG_MBASE]) {
        Por((1u << 28) | (REG_MBASE << 16) | regs[REG_MBASE]);
    }
    Por((1u << 28) | (REG_SPUCNT << 16) | regs[REG_SPUCNT]);
    est_ressinc++;
    if (di) {
        EIntr();
    }
}

void Ps2Spu2_Ressincronizar(void) {
    if (ativa) {
        Ressincronizar();
    }
}

// ---- pacote -----------------------------------------------------------------
// Monta o próximo pacote com o que couber. Devolve as palavras (0 = fila
// vazia) e em *seq o seq do último item que foi inteiro.
static unsigned Montar(unsigned* seq) {
    unsigned n = 0, nc = 0;
    int di = DIntr();
    while (fila_n) {
        uint32_t it = fila[fila_ini];
        if ((it >> 28) == 1u) {
            if (n + 1u > KIT_SPU1_PALAVRAS) {
                break;
            }
            pacote[n++] = it;
            est_regs++;
        } else {
            unsigned a = (it >> 13) & 0x1FFFu, q = (it & 0x1FFFu) + 1u;
            if (nc >= COPIAS || n + 2u + BLOCO / 4u > KIT_SPU1_PALAVRAS) {
                break;
            }
            unsigned cabe = (KIT_SPU1_PALAVRAS - n - 2u) / (BLOCO / 4u);
            unsigned k = q < cabe ? q : cabe;
            if (k > DADOS_MAX) {
                k = DADOS_MAX;
            }
            pacote[n++] = (2u << 28) | (a * BLOCO / 8u);
            pacote[n++] = k * BLOCO;
            copia[nc].palavra = n;
            copia[nc].origem = a * BLOCO;
            copia[nc].bytes = k * BLOCO;
            nc++;
            n += k * BLOCO / 4u;
            est_bytes += k * BLOCO;
            if (k < q) { // o resto fica para o próximo pacote
                fila[fila_ini] = ItemMem(a + k, q - k);
                break;
            }
        }
        fila_ini = (fila_ini + 1u) % FILA;
        fila_n--;
        seq_tirado++;
    }
    *seq = seq_tirado;
    if (di) {
        EIntr();
    }
    const unsigned char* ram = Psyz_SpuGetRam();
    for (unsigned c = 0; c < nc; c++) {
        memcpy(&pacote[copia[c].palavra], ram + copia[c].origem, copia[c].bytes);
    }
    return n;
}

// Thread de som, a cada VBlank: lê a resposta do pacote anterior e manda o
// próximo (com a fila vazia, um pacote só com 0, para o ENVX/ENDX chegarem
// todo VBlank). Com muita coisa na fila (carregamento) manda até
// PACOTES_POR_VB, esperando cada um voltar.
void Ps2Spu2_Enviar(void) {
    if (!ativa) {
        return;
    }
    if (transbordou) {
        Ressincronizar();
    }
    for (int k = 0; k < PACOTES_POR_VB; k++) {
        if (kit_spu1_ocupado()) {
            if (k == 0) {
                return; // o anterior ainda não voltou: tenta no próximo VBlank
            }
            kit_spu1_esperar();
            if (kit_spu1_ocupado()) {
                return;
            }
        }
        kit_spu1_resposta r;
        if (com_voo && kit_spu1_resposta_nova(&r)) {
            com_voo = 0;
            Psyz_Spu2Resposta(r.envx, r.endx, seq_em_voo);
            if (r.erros != erros_iop) {
                // a SPU2 recusou um bloco de dados: o IOP parou o pacote ali
                // e o resto não foi. Manda tudo de novo (revisão).
                erros_iop = r.erros;
                printf("ps2: spu2: a SPU2 recusou dados (%u no total), ressincronizando\n",
                       (unsigned)r.erros);
                Ressincronizar();
            }
        }
        unsigned seq, n;
        if (pendente_n) { // o kit recusou da outra vez: o mesmo pacote
            n = pendente_n;
            seq = pendente_seq;
        } else {
            n = Montar(&seq);
        }
        if (!n) {
            if (k > 0) {
                return;
            }
            pacote[0] = 0;
            n = 1;
            seq = seq_tirado;
        }
        if (!kit_spu1_enviar(pacote, n)) {
            // RPC falhou: os itens já saíram da fila, então o pacote fica
            // guardado para o próximo VBlank (revisão)
            pendente_n = n;
            pendente_seq = seq;
            return;
        }
        pendente_n = 0;
        seq_em_voo = seq;
        com_voo = 1;
        est_pacotes++;
        if (!fila_n) {
            return;
        }
    }
}

// Ps2Som_Iniciar, depois do kit_som_iniciar: liga a SPU2 se o canal da SPU do
// PS1 subiu no IOP; se não, o PsyZ continua em software.
int Ps2Spu2_Iniciar(void) {
    if (!kit_spu1_pronto()) {
        printf("ps2: som: SPU2 indisponível, SPU do PS1 em software\n");
        return 0;
    }
    int di = DIntr();
    ativa = 1;
    Ressincronizar(); // o que o jogo já escreveu antes de o som ligar
    Psyz_Spu2Ligar(1);
    if (di) {
        EIntr();
    }
    printf("ps2: som: SPU do PS1 na SPU2 (com reverberação)\n");
    return 1;
}

int Ps2Spu2_Ativa(void) { return ativa; }

// psyz_spu.c (sem o kernel.h): seção curta sem interrupções, para o KON
// mexer no ENVX e na fila sem a thread de som no meio
int Ps2Spu2_Travar(void) { return DIntr(); }
void Ps2Spu2_Destravar(int di) {
    if (di) {
        EIntr();
    }
}

void Ps2Spu2_Estatisticas(unsigned* pacotes, unsigned* bytes, unsigned* regs,
                          unsigned* ressinc, unsigned* fila_agora) {
    int di = DIntr();
    *pacotes = est_pacotes;
    *bytes = est_bytes;
    *regs = est_regs;
    *ressinc = est_ressinc;
    *fila_agora = fila_n;
    est_pacotes = est_bytes = est_regs = 0;
    if (di) {
        EIntr();
    }
}
#endif // PS2_SPU_SOFTWARE
