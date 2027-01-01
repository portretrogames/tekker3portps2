// SPDX-License-Identifier: MIT
// Som do port: as vozes da SPU do PS1 tocam no chip de som do PS2 (SPU2), com
// reverberação (ps2_spu2.c, kit 0.23.0); a música XA/CD do disco é gerada
// aqui (psyz_spu.c, só a parte do CD) e vai como PCM pelo audsrv do kit
// (kit/som.h). Com SPU_SOFT=1, ou se o canal da SPU2 não subir, a SPU inteira
// volta ao software do PsyZ (24 vozes e reverb no EE, ~3,3 ms/VBlank).
//
// Uma thread de som, de prioridade maior que a do jogo, é acordada a cada
// VBlank (ps2_tela.c). Ela manda ao IOP o que já está pronto, gera as amostras
// de 44,1 kHz que passaram desde o último VBlank e converte para 48 kHz (a taxa
// da SPU2: o IOP não reamostra). Thread e não "uma vez por quadro do jogo"
// porque o jogo para em carregamentos: com a thread o som continua enquanto o
// jogo lê o pendrive (o EE troca para ela na volta da interrupção).
//
// Malha fechada: o VBlank (GS) e a SPU2 têm cristais diferentes; gerando só
// pelo VBlank a fila do IOP esvaziaria ou encheria aos poucos. A cada ~0,5 s a
// thread pergunta ao IOP quanto há na fila e ajusta a quantidade gerada por
// VBlank (até ±1%) para a fila ficar perto do ALVO. Se a fila cair muito
// completa com silêncio; se passar do dobro (depois de a thread ficar parada
// e gerar vários VBlanks de uma vez) joga fora o mais velho, para o atraso não
// ficar grande. No começo a fila do IOP já vem com meia capacidade de zeros
// (audsrv_set_format), que serve de folga.
//
// Trava (Psyz_AudioLock): o libcd do PsyZ trava ao mexer no CD/XA, e esta
// thread trava enquanto puxa as amostras — igual à trava do SDL na versão PC.
// Recursiva: o xa_pull_samples trava de novo dentro da mesma thread.
//
// Inclui o <kernel.h> do ps2sdk: fica no alvo psyz_ps2_os (ver ps2_os.c).
#include <kernel.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "kit/som.h"
#include "psyz_ps2.h"

void Psyz_SpuPullSamples(short* out, int numFrames); // psyz/spu.h
extern void* _gp;

#define SAIDA_HZ PS2_SOM_HZ // ps2_interno.h (a abertura usa a mesma)
#define ENTRADA_HZ 44100u
// VBlank do NTSC: 60000/1001 Hz. Quadros de 48 kHz por VBlank = 48000*1001/60000
// (a malha fechada corrige a diferença real entre os relógios)
#define VB_NUM (SAIDA_HZ * 1001u)
#define VB_DEN 60000u
// passo do reamostrador em Q16: 44100/48000 (erro de 3 ppm, inaudível)
#define PASSO_Q16 ((ENTRADA_HZ << 16) / SAIDA_HZ)
#define ANEL 8192u       // quadros (L, R) de 48 kHz esperando o IOP (~170 ms)
#define BLOCO 256        // quadros de 44,1 kHz puxados da SPU por vez
#define ALVO 2400u       // fila do IOP + anel do EE: 50 ms de atraso
#define VB_MAX 8u        // depois de ficar parada: no máximo 8 VBlanks de uma vez
#define CONFERIR_VB 30u  // pergunta a fila ao IOP a cada 30 VBlanks
#define AJUSTE_MAX 8     // quadros a mais/menos por VBlank (~1%)
#define CICLOS_POR_US 295u // contador do EE: 294,912 MHz

volatile int g_Ps2SomThread = -1;

static int16_t anel[ANEL * 2] __attribute__((aligned(64)));
static unsigned anel_ini, anel_n;
static int16_t entrada[BLOCO * 2];
static int entrada_pos = BLOCO, entrada_n = BLOCO;
static int16_t s0[2], s1[2];   // amostras vizinhas do reamostrador
static uint32_t fase;          // Q16 entre s0 e s1
static uint32_t resto_vb;      // fração de quadro de 48 kHz entre VBlanks
static int ajuste;             // quadros a mais (ou menos) por VBlank
static unsigned silencio;      // quadros de silêncio ainda a mandar ao IOP
static unsigned voo_silencio;  // quadros de silêncio do envio em voo (0 = som)
static volatile int pausado;

// estatísticas (lidas pelo LogQuadro do ps2_gpu.c)
static volatile uint32_t est_ciclos, est_acordou, est_descartado, est_ocupado;
static volatile uint32_t est_spu, est_dif, est_quadros, est_fila, est_silencio;

// ---- trava recursiva --------------------------------------------------------
static int trava = -1;
static volatile int dono = -1;
static int profundidade;

void Ps2Som_Travar(void) {
    if (trava < 0) {
        return;
    }
    int eu = GetThreadId();
    if (dono == eu) {
        profundidade++;
        return;
    }
    WaitSema(trava);
    dono = eu;
    profundidade = 1;
}

void Ps2Som_Destravar(void) {
    if (trava < 0 || dono != GetThreadId()) {
        return;
    }
    if (--profundidade == 0) {
        dono = -1;
        SignalSema(trava);
    }
}

void Ps2Som_Pausar(int p) { pausado = p; }

// ---- geração ----------------------------------------------------------------
static void ProximaEntrada(void) {
    if (entrada_pos >= entrada_n) {
        if (pausado) {
            memset(entrada, 0, sizeof(entrada));
        } else {
            uint32_t a, b;
            Ps2Som_Travar();
            __asm__ volatile("mfc0 %0, $9" : "=r"(a));
            Psyz_SpuPullSamples(entrada, BLOCO);
            __asm__ volatile("mfc0 %0, $9" : "=r"(b));
            Ps2Som_Destravar();
            est_spu += b - a;
        }
        entrada_pos = 0;
        entrada_n = BLOCO;
    }
    s0[0] = s1[0];
    s0[1] = s1[1];
    s1[0] = entrada[entrada_pos * 2];
    s1[1] = entrada[entrada_pos * 2 + 1];
    entrada_pos++;
}

// Gera n quadros de 48 kHz no fim do anel; o que não couber é descartado
// (a SPU anda do mesmo jeito, para a música e os efeitos não atrasarem).
static void Produzir(unsigned n) {
    unsigned dif = 0, desc = 0;
    for (unsigned i = 0; i < n; i++) {
        while (fase >= 0x10000u) {
            ProximaEntrada();
            fase -= 0x10000u;
        }
        // (diferença de até 65535) x (fase em Q15) cabe em 32 bits
        int f = (int)(fase >> 1);
        int l = s0[0] + (((s1[0] - s0[0]) * f) >> 15);
        int r = s0[1] + (((s1[1] - s0[1]) * f) >> 15);
        fase += PASSO_Q16;
        dif += l != r;
        if (anel_n < ANEL) {
            unsigned p = (anel_ini + anel_n) % ANEL;
            anel[p * 2] = (int16_t)l;
            anel[p * 2 + 1] = (int16_t)r;
            anel_n++;
        } else {
            desc++;
        }
    }
    est_dif += dif;
    est_descartado += desc;
    est_quadros += n;
}

// A cada CONFERIR_VB: fila do IOP + anel perto do ALVO. Só sem envio em voo
// (kit_som_livre é uma pergunta ao IOP que espera a resposta, ~0,2 ms).
// a_gerar: quadros que este VBlank ainda vai gerar além do normal (a thread
// ficou parada e vai repor vários VBlanks de uma vez).
static void Conferir(unsigned a_gerar) {
    // Atraso grande: só o excesso no anel do EE (certo). A fila que o IOP
    // informa não serve para isso: depois de secar, o cursor de leitura do
    // audsrv passa o de escrita e a conta pode dar "cheia" (revisão).
    if (anel_n > 2u * ALVO) {
        unsigned tirar = anel_n - ALVO;
        anel_ini = (anel_ini + tirar) % ANEL;
        anel_n -= tirar;
        est_descartado += tirar;
    }
    kit_som_livre();
    unsigned total = kit_som_na_fila() + anel_n + silencio + a_gerar;
    est_fila = total;
    if (total < ALVO / 2u) {
        // fila quase no fim (thread ficou parada): repõe com silêncio
        silencio += ALVO - total;
        est_silencio += ALVO - total;
        ajuste = 0;
        return;
    }
    // espalha a diferença pelos próximos CONFERIR_VB VBlanks
    int erro = (int)ALVO - (int)total;
    ajuste = erro / (int)CONFERIR_VB;
    if (ajuste > AJUSTE_MAX) {
        ajuste = AJUSTE_MAX;
    } else if (ajuste < -AJUSTE_MAX) {
        ajuste = -AJUSTE_MAX;
    }
}

// Tira do anel o que o IOP aceitou, confere a fila se pedido e manda o
// próximo lote (sem esperar). Com um envio ainda em voo não faz nada.
static int Enviar(int conferir, unsigned a_gerar) {
    int aceitos = kit_som_concluir();
    if (aceitos < 0) { // o envio anterior ainda não voltou
        est_ocupado++;
        return 0;
    }
    if (voo_silencio) {
        unsigned a = (unsigned)aceitos > voo_silencio ? voo_silencio : (unsigned)aceitos;
        if (a > silencio) {
            a = silencio;
        }
        silencio -= a;
    } else {
        unsigned a = (unsigned)aceitos > anel_n ? anel_n : (unsigned)aceitos;
        anel_ini = (anel_ini + a) % ANEL;
        anel_n -= a;
    }
    voo_silencio = 0;
    if (conferir) {
        Conferir(a_gerar);
    }
    if (silencio) { // silêncio antes do som novo (começo, ou depois de parada)
        unsigned n = silencio < KIT_SOM_LOTE ? silencio : KIT_SOM_LOTE;
        if (!kit_som_mandar_silencio(n)) {
            silencio = 0; // o kit recusou: não deixa o silêncio segurar o som
            return 1;
        }
        voo_silencio = n;
        return 1;
    }
    if (!anel_n) {
        return 1;
    }
    unsigned n = anel_n < KIT_SOM_LOTE ? anel_n : KIT_SOM_LOTE;
    unsigned a = ANEL - anel_ini;
    if (a > n) {
        a = n;
    }
    kit_som_mandar(&anel[anel_ini * 2], a, anel, n - a);
    return 1;
}

static uint8_t pilha[64 * 1024] __attribute__((aligned(16)));

static void Laco(void* arg) {
    (void)arg;
    unsigned vb_ult = Ps2Tela_VBlanks(), conta = 0;
    for (;;) {
        g_Ps2PassoSom = "dormindo";
        SleepThread();
        g_Ps2SomVoltas++;
        unsigned vb = Ps2Tela_VBlanks();
        unsigned dv = vb - vb_ult;
        vb_ult = vb;
        if (!dv) {
            continue; // acordada de novo no mesmo VBlank
        }
        if (dv > VB_MAX) {
            dv = VB_MAX;
        }
        uint32_t t0, t1;
        __asm__ volatile("mfc0 %0, $9" : "=r"(t0));
        // primeiro o que já está pronto: se a geração travar (o jogo com a
        // trava do CD), a fila do IOP não fica sem o que já foi gerado
        resto_vb += dv * VB_NUM;
        int n = (int)(resto_vb / VB_DEN) + ajuste * (int)dv;
        resto_vb %= VB_DEN;
        if (n < 0) {
            n = 0;
        }
        unsigned normal = VB_NUM / VB_DEN + 1u;
        conta += dv;
        g_Ps2PassoSom = "enviando";
        if (Enviar(conta >= CONFERIR_VB, (unsigned)n > normal ? (unsigned)n - normal : 0u) &&
            conta >= CONFERIR_VB) {
            conta = 0; // conferiu (com envio em voo fica para o próximo VBlank)
        }
#ifndef PS2_SPU_SOFTWARE
        g_Ps2PassoSom = "spu2";
        Ps2Spu2_Enviar();
#endif
        g_Ps2PassoSom = "gerando";
        Produzir((unsigned)n);
        __asm__ volatile("mfc0 %0, $9" : "=r"(t1));
        est_ciclos += t1 - t0;
        est_acordou++;
    }
}

int Ps2Som_Iniciar(void) {
#ifdef PS2_SEM_SOM
    // diagnóstico (ps2_compilar.sh SEM_SOM=1): sem audsrv nem thread de som
    printf("ps2: som: desligado (SEM_SOM)\n");
    return 0;
#endif
    static int feito, ok;
    if (feito) {
        return ok;
    }
    feito = 1;
    if (!Ps2Tela_TemVBlank()) {
        printf("ps2: som: sem interrupção de VBlank, som desligado\n");
        return 0;
    }
    g_Ps2Passo = "som: kit_som_iniciar";
    if (!kit_som_iniciar((int)SAIDA_HZ)) {
        printf("ps2: som: %s\n", kit_som_estado());
        return 0;
    }
#ifndef PS2_SPU_SOFTWARE
    g_Ps2Passo = "som: Ps2Spu2_Iniciar";
    Ps2Spu2_Iniciar(); // antes da thread de som (ela manda os pacotes)
#endif
    ee_sema_t s;
    memset(&s, 0, sizeof(s));
    s.init_count = 1;
    s.max_count = 1;
    int sema = CreateSema(&s);
    if (sema < 0) {
        printf("ps2: som: sem semáforo\n");
        return 0;
    }
    // prioridade: menor número = mais alta. A thread de som fica acima do jogo.
    ee_thread_status_t st;
    int principal = GetThreadId();
    memset(&st, 0, sizeof(st));
    ReferThreadStatus(principal, &st);
    int prio_antes = st.current_priority, prio_jogo = prio_antes;
    if (prio_jogo < 32) {
        ChangeThreadPriority(principal, 32);
        prio_jogo = 32;
    }
    ee_thread_t t;
    memset(&t, 0, sizeof(t));
    t.func = (void*)Laco;
    t.stack = pilha;
    t.stack_size = sizeof(pilha);
    t.gp_reg = &_gp;
    t.initial_priority = prio_jogo - 8;
    trava = sema; // antes da thread: ela trava ao puxar a SPU
    g_Ps2Passo = "som: criando a thread";
    int id = CreateThread(&t);
    int partiu = id >= 0 ? StartThread(id, NULL) : -1;
    if (id < 0 || partiu < 0) {
        printf("ps2: som: thread não criada (CreateThread %d, StartThread %d)\n", id,
               partiu);
        if (id >= 0) {
            DeleteThread(id);
        }
        trava = -1; // Psyz_AudioLock volta a não fazer nada
        DeleteSema(sema);
        if (prio_jogo != prio_antes) {
            ChangeThreadPriority(principal, prio_antes);
        }
        return 0;
    }
    // música XA: leitor adiantado entre o som e o jogo (sem ele, o libcd lê
    // na própria thread de som, como antes). Antes de soltar a thread de som.
    g_Ps2Passo = "som: Ps2Xa_Iniciar";
    Ps2Xa_Iniciar(prio_jogo - 4);
    g_Ps2SomThread = id; // a partir daqui o VBlank acorda a thread
    printf("ps2: som: %s, thread %d (prioridade %d, jogo %d)\n", kit_som_estado(),
           id, prio_jogo - 8, prio_jogo);
    g_Ps2Passo = "jogo (som ligado)";
    Ps2_LogAgora(); // sotn_log.elf: o som ligou (V31 parava logo depois)
    ok = 1;
    return 1;
}

void Ps2Som_Estatisticas(Ps2SomEst* e) {
    int ligadas = DIntr();
    e->us = est_ciclos / CICLOS_POR_US;
    e->spu_us = est_spu / CICLOS_POR_US;
    e->acordou = est_acordou;
    e->quadros = est_quadros;
    e->descartado = est_descartado;
    e->ocupado = est_ocupado;
    e->dif = est_dif;
    e->fila = est_fila;
    e->silencio = est_silencio;
    e->ajuste = ajuste;
#ifndef PS2_SPU_SOFTWARE
    e->spu2 = Ps2Spu2_Ativa();
    Ps2Spu2_Estatisticas(&e->spu2_pacotes, &e->spu2_bytes, &e->spu2_regs,
                         &e->spu2_ressinc, &e->spu2_fila);
#else
    e->spu2 = 0;
#endif
    est_ciclos = est_acordou = est_descartado = est_ocupado = est_spu = 0;
    est_dif = est_quadros = est_silencio = 0;
    if (ligadas) {
        EIntr();
    }
}
