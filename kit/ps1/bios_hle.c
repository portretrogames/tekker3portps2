/* bios_hle.c — ver bios_hle.h. */
#include "cartao_ps1.h"
#include "bios_hle.h"
#include "io.h"
#include "cdrom.h"
#include "ram.h"
#include "video_gs.h"
#include "gpu.h"
#include "pad.h"
#include "som.h"
#include "jogo.h"

#include <stdio.h>
#include <string.h>

#include "bios_libc.h"      /* 0.59.0: a libc e o heap da BIOS (tabela A0) */

/* ---------------- estado de exceção/interrupção ---------------- */

jmp_buf g_ps2_volta_ao_laco;

static uint32_t custom_exit;          /* endereço do jmp_buf do jogo (0 = nenhum) */
static int      em_excecao;
static int      so_callbacks;          /* exceção "falsa" só para rodar callbacks */
static uint32_t salvo_gpr[32], salvo_hi, salvo_lo, salvo_epc, salvo_sr;

#define CICLOS_VBLANK 565045u          /* 33.868.800 / 59,94 Hz (NTSC) */
static uint32_t proximo_vblank;
static int      vblank_iniciado;

/* ---------------- eventos (OpenEvent/TestEvent/DeliverEvent...) ---------------- */

#define EV_MAX      32
#define EV_LIVRE    0x0000u
#define EV_FECHADO  0x1000u   /* aberto, desabilitado */
#define EV_ATIVO    0x2000u   /* habilitado, esperando */
#define EV_PRONTO   0x4000u   /* aconteceu (modo sem callback) */
#define EVMD_INTR   0x1000u   /* modo: chama função */
#define EVMD_NOINTR 0x2000u   /* modo: só marca "pronto" */

typedef struct { uint32_t classe, spec, modo, func, estado; } Evento;
static Evento ev[EV_MAX];

static uint32_t ev_abrir(uint32_t classe, uint32_t spec, uint32_t modo, uint32_t func)
{
    unsigned i;
    for (i = 0; i < EV_MAX; i++)
        if (ev[i].estado == EV_LIVRE) {
            ev[i].classe = classe; ev[i].spec = spec;
            ev[i].modo = modo; ev[i].func = func;
            ev[i].estado = EV_FECHADO;
            return 0xF1000000u | i;
        }
    return 0xFFFFFFFFu;
}

static Evento *ev_de(uint32_t h)
{
    uint32_t i = h & 0xFFFFu;
    return (i < EV_MAX && ev[i].estado != EV_LIVRE) ? &ev[i] : NULL;
}

/* Funções de evento (modo EvMdINTR) a chamar na exceção atual. */
static uint32_t cb_fila[16];
static unsigned cb_n;

static void ev_entregar(uint32_t classe, uint32_t spec)
{
    unsigned i;
    for (i = 0; i < EV_MAX; i++) {
        if (ev[i].estado != EV_ATIVO || ev[i].classe != classe || ev[i].spec != spec)
            continue;
        if (ev[i].modo == EVMD_NOINTR)
            ev[i].estado = EV_PRONTO;
        else if (ev[i].modo == EVMD_INTR && ev[i].func && cb_n < 16u)   /* 0.59.0: só o modo 1000 exato, como na BIOS */
            cb_fila[cb_n++] = ev[i].func;       /* chamada na exceção (ver continuar_excecao) */
    }
}

/*
 * Processamento de exceção, como a BIOS do PS1:
 *   1. salva os registradores;
 *   2. para cada prioridade 0..3, para cada handler registrado com
 *      SysEnqIntRP: chama func1 (struct+8); se devolver != 0 e houver
 *      func2 (struct+4), chama func2(v0);
 *   3. se o jogo registrou SetCustomExitFromException, pula para lá (o
 *      jogo termina com ReturnFromException); senão, restaura e volta.
 * As funções do jogo rodam no próprio laço de despacho: o "retorno" delas
 * cai no endereço mágico RET_MAGICO, que continua esta sequência.
 */
#define RET_MAGICO   0x00000F00u
#define PILHA_EXC    0x8000F000u      /* pilha da exceção (área do kernel) */

static uint32_t rcnt_clear[4] = {1, 1, 1, 1};   /* ChangeClearRCnt (padrão da BIOS) */
static uint32_t lista_irq[4];          /* SysEnqIntRP: cabeça por prioridade */

/* 0.28.0 (Crash 1 e 2): controle pela BIOS. Jogos com a PadInit/PadRead da PsyQ (libapi) não falam
 * com a SIO: a BIOS lê os controles no VBlank e grava num lugar do jogo.
 *  - B0:15 (type, dest): uma palavra; bits 0-15 controle 1, 16-31 controle 2, ativo em 0, com os dois
 *    bytes de botões trocados (o PadRead da PsyQ só faz ~palavra: START = bit 11, X = bit 6).
 *  - B0:12/13 (InitPAD/StartPAD): buffers do jogo no formato da SIO: [0] 00 = ok / FF = sem controle,
 *    [1] ID 41 (digital), [2] e [3] os dois bytes de botões. */
static uint32_t pad_b15;
static uint32_t pad_buf[2], pad_tam[2];
static int pad_ligado;
static int pad_patch_libpad;   /* 0.29.0: a libpad fez o _patch_pad (B0:57) */

static void bios_pad_vblank(void)
{
    unsigned p;
    if (pad_b15) {
        uint32_t w = 0;
        for (p = 0; p < 2u; p++) {
            uint16_t b = ps2_pad_ligado[p] ? ps2_pad_botoes[p] : 0xFFFFu;
            w |= (uint32_t)(uint16_t)((b << 8) | (b >> 8)) << (16u * p);
        }
        ps2_ram_set32(pad_b15, w);
    }
    /* 0.30.0: depois do _patch_pad (B0:57) há dois casos. A libpad nova
     * (PadInitDirect, Crash 3) fala sozinha com a SIO e usa os mesmos buffers: a
     * BIOS não grava (0.29.0). A libapi antiga (InitPAD + _patch_pad, Crash 2) não
     * toca na SIO e continua lendo os buffers que a BIOS enche: a BIOS grava.
     * Decide pelo que o jogo faz: comando de controle pela SIO = libpad direta. */
    if (!pad_ligado || (pad_patch_libpad && ps2_pad_sio_jogo)) return;
    for (p = 0; p < 2u; p++) {
        uint16_t b = ps2_pad_botoes[p];
        if (!pad_buf[p] || pad_tam[p] < 1u) continue;
        if (!ps2_pad_ligado[p]) { ps2_ram_set8(pad_buf[p], 0xFFu); continue; }
        ps2_ram_set8(pad_buf[p], 0x00u);
        if (pad_tam[p] >= 2u) ps2_ram_set8(pad_buf[p] + 1u, 0x41u);
        if (pad_tam[p] >= 4u) {
            ps2_ram_set8(pad_buf[p] + 2u, (uint8_t)b);
            ps2_ram_set8(pad_buf[p] + 3u, (uint8_t)(b >> 8));
        }
    }
}

static int      exc_prio;              /* prioridade atual */
static uint32_t exc_no;                /* struct atual */
static int      exc_etapa;             /* 0 = vai chamar func1, 1 = chamou func1, 2 = chamou func2, 3 = chamou callback */
/* Etapa e v0 de antes dos callbacks: func1 pode chamar DeliverEvent e os
 * callbacks rodam quando ela volta; depois a sequência continua de onde
 * estava (auditoria V19 1.1: antes func2 se perdia e func1 rodava 2 vezes). */
static int      cb_etapa_salva = -1;
static uint32_t cb_v0_salvo;

static void chamar_jogo(CPUState *cpu, uint32_t func, uint32_t a0)
{
    ps2_timer_pad_adianta(func == JOGO_PAD_VBLANK);
    cpu->gpr[4]  = a0;
    cpu->gpr[29] = PILHA_EXC;
    cpu->gpr[31] = RET_MAGICO;
    cpu->pc      = func;
}

static void sair_da_excecao(CPUState *cpu);
static void return_from_exception(CPUState *cpu);

/* Avança a sequência da exceção; sempre deixa cpu->pc com o próximo passo. */
static void continuar_excecao(CPUState *cpu)
{
    /* 1º: funções de evento (timers/VBlank e DeliverEvent feitos na exceção) */
    if (cb_n > 0u) {
        uint32_t f = cb_fila[0];
        memmove(cb_fila, cb_fila + 1, (cb_n - 1u) * sizeof(cb_fila[0]));
        cb_n--;
        if (exc_etapa != 3) { cb_etapa_salva = exc_etapa; cb_v0_salvo = cpu->gpr[2]; }
        exc_etapa = 3;
        chamar_jogo(cpu, f, 0);
        return;
    }
    if (exc_etapa == 3) {
        if (cb_etapa_salva >= 0) { exc_etapa = cb_etapa_salva; cpu->gpr[2] = cb_v0_salvo; }
        else exc_etapa = 0;
        cb_etapa_salva = -1;
    }
    if (so_callbacks) {                    /* DeliverEvent fora de exceção: acabou */
        so_callbacks = 0;
        return_from_exception(cpu);
        return;
    }
    for (;;) {
        if (exc_etapa == 1) {                       /* voltou de func1 */
            uint32_t func2 = ps2_ram_get32(exc_no + 4);
            if (cpu->gpr[2] != 0u && func2) {
                exc_etapa = 2;
                chamar_jogo(cpu, func2, cpu->gpr[2]);
                return;
            }
            exc_no = ps2_ram_get32(exc_no);         /* próximo */
            exc_etapa = 0;
        } else if (exc_etapa == 2) {                /* voltou de func2 */
            exc_no = ps2_ram_get32(exc_no);
            exc_etapa = 0;
        }
        /* procura o próximo handler */
        while (exc_no == 0u && exc_prio < 4) {
            exc_no = lista_irq[exc_prio++];
        }
        if (exc_no == 0u) {                         /* acabou a fila */
            sair_da_excecao(cpu);
            return;
        }
        {
            uint32_t func1 = ps2_ram_get32(exc_no + 8);
            if (func1) {
                exc_etapa = 1;
                chamar_jogo(cpu, func1, 0);
                return;
            }
            exc_no = ps2_ram_get32(exc_no);
        }
    }
}

/* V43: timers cuja IRQ esta exceção está atendendo (bit t). io.c usa para
 * reconhecer a escrita no modo feita pela própria callback do timer. */
unsigned g_ps2_tmr_servindo;

/* V47: o laço da espera do quadro (800296C4: chama 8004CE54 e confere
 * 8009BC5C até a IRQ do timer 2 liberar o passo seguinte). Conferência de
 * IRQ com o PC num destes = o jogo está parado esperando.
 * NÃO é tempo livre o laço de 80029A28, que a espera chama antes (com
 * 8009542C ligado): ele faz trabalho do jogo enquanto 80029674 diz que o
 * contador do timer 2 ainda não chegou no limite. Decodificar lá (testado no
 * PCSX2) tirou o tempo do jogo: relógio do round 99% -> 93%. */
/* Os endereços são do jogo: JOGO_PC_ESPERA_A/B/C no jogo.h (opcionais; sem
 * eles nenhum PC conta como espera). No Tekken 3: 80029720, 80029728, 8004CE54. */
extern int g_ps2_contagem_irq;           /* stubs.c */
static int na_espera(const CPUState *cpu, uint32_t pc)
{
#ifdef JOGO_PC_ESPERA_A
    return pc == JOGO_PC_ESPERA_A || pc == JOGO_PC_ESPERA_B ||
           (pc == JOGO_PC_ESPERA_C && cpu->gpr[31] == JOGO_PC_ESPERA_B);
#else
    (void)cpu; (void)pc;
    return 0;
#endif
}

static void return_from_exception(CPUState *cpu)
{
    g_ps2_tmr_servindo = 0;
    memcpy(cpu->gpr, salvo_gpr, sizeof(salvo_gpr));
    cpu->hi = salvo_hi; cpu->lo = salvo_lo;
    cpu->cop0[12] = salvo_sr;
    cpu->pc = salvo_epc;
    em_excecao = 0;
    /* V47: volta para o laço da espera do quadro (depois da IRQ do VBlank,
     * ~1,2 ms antes da IRQ do timer 2) com música na fila: confere logo, e
     * ps2_irq_poll decodifica já (antes esperava 256 conferências, ~0,8 ms) */
    /* V61: sem música na fila também (revisão da equipe): o laço da espera
     * não tem o que fazer, e com 256 conferências a IRQ que libera o passo
     * seguinte atrasava até ~0,8 ms (média ~0,4 ms) do tempo do quadro */
    if (na_espera(cpu, salvo_epc)) g_ps2_contagem_irq = 1;
}

static void sair_da_excecao(CPUState *cpu)
{
    uint32_t b = custom_exit;
    int i;
    if (b == 0u) {                                  /* saída padrão */
        return_from_exception(cpu);
        return;
    }
    /* longjmp da BIOS do PS1: ra, sp, fp, s0-s7, gp; devolve 1 em v0. */
    cpu->pc       = ps2_ram_get32(b + 0);
    cpu->gpr[29]  = ps2_ram_get32(b + 4);
    cpu->gpr[30]  = ps2_ram_get32(b + 8);
    for (i = 0; i < 8; i++)
        cpu->gpr[16 + i] = ps2_ram_get32(b + 12 + 4u * (uint32_t)i);
    cpu->gpr[28]  = ps2_ram_get32(b + 44);
    cpu->gpr[2]   = 1;
}

static void entrar_na_excecao(CPUState *cpu, uint32_t pc)
{
    memcpy(salvo_gpr, cpu->gpr, sizeof(salvo_gpr));
    salvo_hi = cpu->hi; salvo_lo = cpu->lo;
    salvo_epc = pc;
    salvo_sr = cpu->cop0[12];
    /* Como o hardware: empilha os bits de modo/IE (desliga interrupções). */
    cpu->cop0[12] = (salvo_sr & ~0x3Fu) | ((salvo_sr << 2) & 0x3Cu);
    cpu->cop0[14] = pc;               /* EPC */
    cpu->cop0[13] = 0x400u;           /* CAUSE: interrupção (IP2) */
    em_excecao = 1;

    /* ChangeClearRCnt: a BIOS reconhece sozinha as IRQs de timer/VBlank
     * marcadas (t = 0..2 timers, 3 = VBlank). */
    {
        if (ps2_irq_pending() & (1u << IRQ_VBLANK)) bios_pad_vblank();   /* 0.28.0 */
        static const unsigned bit_rcnt[4] = { IRQ_TMR0, IRQ_TMR1, IRQ_TMR2, IRQ_VBLANK };
        unsigned t;
        /* cb_fila NÃO é zerada: entregas pendentes são processadas aqui (F3) */
        for (t = 0; t < 4; t++)
            if (ps2_irq_pending() & (1u << bit_rcnt[t])) {
                if (t < 3) g_ps2_tmr_servindo |= 1u << t;     /* V43 */
                if (rcnt_clear[t])
                    ps2_irq_ack(bit_rcnt[t]);
                ev_entregar(0xF2000000u | t, 0x0002u);   /* RCntCNTn, EvSpINT */
            }
    }

    exc_prio = 0; exc_no = 0; exc_etapa = 0; cb_etapa_salva = -1;
    continuar_excecao(cpu);
    longjmp(g_ps2_volta_ao_laco, 1);
}

int ps2_bios_em_excecao(void) { return em_excecao; }

static void irq_poll_corpo(CPUState *cpu, uint32_t pc, int *entrar);
void ps2_irq_poll(CPUState *cpu, uint32_t pc)
{
    int entrar = 0;
    irq_poll_corpo(cpu, pc, &entrar);
    if (entrar) entrar_na_excecao(cpu, pc);
    /* V47: parado no laço da espera do quadro: decodifica 1 grupo da música
     * (1/18 de setor, ~45 us no PCSX2) e confere as IRQs de novo daqui a 4
     * conferências (no laço, 256 levavam ~0,8 ms): a IRQ que acaba a
     * espera atrasa no máximo esse grupo. */
    if (!em_excecao && na_espera(cpu, pc)) {
        ps2_som_ocioso();
        g_ps2_contagem_irq = 4;         /* V61: com ou sem música na fila */
    }
}

#ifdef _EE
volatile int kit_perfil_zona __attribute__((weak));   /* 0.55.0: o ELF sem o perfil (src/perfil.c) fica com esta */
#endif
static void irq_poll_corpo(CPUState *cpu, uint32_t pc, int *entrar)
{
    PS2_ZONA(11);
    ps2_pad_tick();
    uint32_t agora = ps2_ps1_cycles();
    uint32_t sr = cpu->cop0[12];

    PS2_ZONA(12);
    ps2_cdrom_update(agora);
    PS2_ZONA(11);
    ps2_timers_poll();
    ps2_dma_poll();                       /* V48: fim do DMA1 (MDEC -> RAM) */
    PS2_ZONA(13);
    { extern void ps2_spu_bombear(void); ps2_spu_bombear(); }   /* 0.55.0: fila de pacotes de som (spu.c) */
    PS2_ZONA(11);
    if (!vblank_iniciado) {
        proximo_vblank = agora + CICLOS_VBLANK;
        vblank_iniciado = 1;
    }
    if ((int32_t)(agora - proximo_vblank) >= 0) {
        ps2_gpu_vblank();
        { extern void ps2_gpu_orcamento_vblank(void); ps2_gpu_orcamento_vblank(); }
        PS2_ZONA(14);
        ps2_video_vblank();
        PS2_ZONA(15);
        ps2_som_vblank();                 /* V47: música XA */
        PS2_ZONA(11);
        ps2_irq_raise(IRQ_VBLANK);
        proximo_vblank += CICLOS_VBLANK;
        /* atrasou mais de um período: pula os VBlanks perdidos SEM perder a
         * fase (antes somava o atraso todo e o PS1 ficava ~1,5% mais lento
         * que o PS2: 120 VBlanks para 122 reais) */
        while ((int32_t)(agora - proximo_vblank) >= 0)
            proximo_vblank += CICLOS_VBLANK;
    }
    if (em_excecao || pc == 0 || pc == RET_MAGICO)
        return;
    if (custom_exit == 0 && !lista_irq[0] && !lista_irq[1] && !lista_irq[2] && !lista_irq[3])
        return;
    if (!ps2_irq_pending() || (sr & 0x401u) != 0x401u)   /* IEc e IM2 */
        return;
    *entrar = 1;
}

/* ---------------- memory card (V59, cartao_ps1.c) ---------------- */
/* Eventos do cartão: SwCARD e HwCARD; IOE = pronto, TIMOUT = sem cartão. */
#define EV_SWCARD 0xF4000001u
#define EV_HWCARD 0xF0000011u
#define MC_FD_BASE 2u               /* fds da BIOS: 0 e 1 são o terminal */

static void cartao_evento(int ok)
{
    ev_entregar(EV_SWCARD, ok ? 0x0004u : 0x0100u);
    ev_entregar(EV_HWCARD, ok ? 0x0004u : 0x0100u);
}

/* "bu00:NOME" (porta 1) -> NOME; NULL para outro dispositivo ou porta 2 */
static const char *nome_bu(uint32_t a, char *nome, unsigned cap)
{
    unsigned i;
    for (i = 0; i + 1u < cap; i++) {
        nome[i] = (char)bl8(a + i);
        if (!nome[i]) break;
    }
    nome[i] = 0;
    if (strncmp(nome, "bu00:", 5) != 0) return NULL;
    return nome + 5;
}

static int fd_bu(uint32_t fd) { return fd >= MC_FD_BASE && fd < MC_FD_BASE + MC_FDS && mc_modo((int)(fd - MC_FD_BASE)) >= 0; }

static uint8_t mc_buf[MC_BLOCO];

/* read/write de um arquivo do cartão: copia em pedaços pelo mc_buf */
static uint32_t cartao_rw(uint32_t fd, uint32_t end, uint32_t n, int escrever)
{
    int f = (int)(fd - MC_FD_BASE), modo = mc_modo(f);
    uint32_t feito = 0;
    while (feito < n) {
        uint32_t parte = n - feito, i;
        int r;
        if (parte > MC_BLOCO) parte = MC_BLOCO;
        if (escrever) {
            for (i = 0; i < parte; i++) mc_buf[i] = (uint8_t)bl8(end + feito + i);
            r = mc_escrever(f, mc_buf, parte);
        } else {
            r = mc_ler(f, mc_buf, parte);
            for (i = 0; r > 0 && i < (uint32_t)r; i++) bg8(end + feito + i, mc_buf[i]);
        }
        if (r < 0) { feito = 0xFFFFFFFFu; break; }     /* erro (mesmo depois de uma parte) */
        if (r == 0) break;                              /* fim do arquivo */
        feito += (uint32_t)r;
        if ((uint32_t)r < parte) break;
    }
    if (modo & MC_FASYNC) cartao_evento(feito != 0xFFFFFFFFu);
    return feito;
}


/* ---------------- chamadas da BIOS ---------------- */



/* 0.27.0 (Crash 2): tabelas da BIOS para GetC0Table/GetB0Table (B0:56/57). A libpad da
 * PsyQ (_patch_pad) lê B0[0x5B], escreve NOPs no código do controle da BIOS e depois
 * chama as rotinas internas em B0[0x5B]+0x884 / +0x894. Aqui as tabelas ficam na RAM do
 * kernel (zeradas), B0[0x5B] aponta para uma área livre e as duas rotinas só voltam. */
#define TAB_B0_FALSA   0x00007A00u
#define TAB_C0_FALSA   0x00007C00u
#define PAD_BIOS_FALSO 0x00007000u

/* kit 0.49.0: função da BIOS que o kit não trata devolve 0 calada. No ELF de diagnóstico (PORT_DIAG, ou
 * -DKIT_BIOS_AVISO em qualquer port) cada uma aparece no log UMA vez, com quem chamou. Fora dele, nada é compilado. */
#if defined(PORT_DIAG) || defined(KIT_BIOS_AVISO)
static uint32_t bios_avisada[3][8];
static void bios_sem_tratamento(const CPUState *cpu, unsigned tab, unsigned num)
{
    uint32_t bit = 1u << (num & 31u);
    if (bios_avisada[tab][num >> 5] & bit) return;
    bios_avisada[tab][num >> 5] |= bit;
    printf("BIOS: %c0:%02X sem tratamento, devolve 0 (ra=%08x a0=%08x a1=%08x a2=%08x a3=%08x)\n",
           "ABC"[tab], num, (unsigned)cpu->gpr[31], (unsigned)cpu->gpr[4], (unsigned)cpu->gpr[5],
           (unsigned)cpu->gpr[6], (unsigned)cpu->gpr[7]);
}
#else
#define bios_sem_tratamento(cpu, tab, num) ((void)0)
#endif

/* 0.59.0: GetConf/SetConf: valores de fábrica (16 eventos, 4 threads); as tabelas do kit não mudam de tamanho */
static uint32_t conf_bios[3] = { 16u, 4u, 0x801FFF00u };

/*
 * 0.59.0: timers pela BIOS (B0:02 a 06; a libapi usa: SetRCnt, GetRCnt, StartRCnt, StopRCnt, ResetRCnt). Antes não
 * faziam nada e devolviam 0. t = 3 é o VBlank, que só tem a máscara da IRQ.
 */
static uint32_t timer_bios(uint32_t num, uint32_t t, uint32_t alvo, uint32_t op)
{
    static const uint32_t bit[4] = { 1u << IRQ_TMR0, 1u << IRQ_TMR1, 1u << IRQ_TMR2, 1u << IRQ_VBLANK };
    uint32_t r = 0x1F801100u + 16u * t;
    if (t > 3u) return 0;
    if (num == 0x04u) { ps2_io_write(0x1F801074u, ps2_io_read(0x1F801074u, 4u) | bit[t], 4u); return t < 3u; }
    if (num == 0x05u) { ps2_io_write(0x1F801074u, ps2_io_read(0x1F801074u, 4u) & ~bit[t], 4u); return 1; }
    if (t == 3u) return 0;
    if (num == 0x03u) return ps2_io_read(r, 2u) & 0xFFFFu;
    if (num == 0x02u) {                              /* init_timer(t, alvo, opções) */
        uint32_t modo = (op & 0x10u) ? 0x49u : 0x48u;
        if (!(op & 1u)) modo |= 0x100u;              /* relógio próprio do timer (ponto/hblank) */
        if (op & 0x1000u) modo |= 0x10u;             /* IRQ no alvo */
        ps2_io_write(r + 4u, 0, 2u);
        ps2_io_write(r + 8u, alvo & 0xFFFFu, 2u);
        ps2_io_write(r + 4u, modo, 2u);
    } else
        ps2_io_write(r, 0, 2u);                      /* 06: zera o contador */
    return 1;
}

/*
 * 0.59.0: threads da BIOS (B0:0E a 10). Antes devolviam 0: um jogo que cria uma thread seguia sem ela. As fichas (TCB,
 * 0xC0 bytes cada) ficam na RAM porque o jogo mexe nelas direto (põe o SR da thread nova), achando a tabela pelos
 * ponteiros do kernel em 0x108 (processo) e 0x110 (fichas). Só são criadas no 1º OpenThread: jogo sem threads não vê
 * nenhuma mudança na RAM do kernel. Trocar de thread dentro de um tratador de IRQ não é tratado.
 */
#define PCB_FALSO 0x00006800u
#define TCB(i)    (0x00006810u + 0xC0u * (i))
static int thread_tab(void) { return ps2_ram_get32(0x110u) == (0x80000000u | TCB(0)); }
static uint32_t thread_abrir(uint32_t pc, uint32_t sp, uint32_t gp)
{
    uint32_t i;
    if (!thread_tab()) {
        for (i = PCB_FALSO; i < TCB(4); i += 4u) ps2_ram_set32(i, 0);
        for (i = 0; i < 4u; i++) ps2_ram_set32(TCB(i), i ? 0x1000u : 0x4000u);
        ps2_ram_set32(PCB_FALSO, 0x80000000u | TCB(0));
        ps2_ram_set32(0x108u, 0x80000000u | PCB_FALSO); ps2_ram_set32(0x10Cu, 4u);
        ps2_ram_set32(0x110u, 0x80000000u | TCB(0));    ps2_ram_set32(0x114u, 4u * 0xC0u);
    }
    for (i = 0; i < 4u; i++)
        if (ps2_ram_get32(TCB(i)) == 0x1000u) {
            ps2_ram_set32(TCB(i), 0x4000u); ps2_ram_set32(TCB(i) + 4u, 0x1000u);
            ps2_ram_set32(TCB(i) + 0x78u, gp);
            ps2_ram_set32(TCB(i) + 0x7Cu, sp); ps2_ram_set32(TCB(i) + 0x80u, sp);
            ps2_ram_set32(TCB(i) + 0x88u, pc);
            return 0xFF000000u | i;
        }
    return 0xFFFFFFFFu;
}
/* guarda a thread atual (que volta depois da chamada, com v0 = 1) e põe a outra no lugar; 0 = não trocou */
static int thread_trocar(CPUState *cpu, uint32_t id)
{
    uint32_t t, i, sr;
    if (id > 3u || em_excecao || !thread_tab()) return 0;
    t = ps2_ram_get32(PCB_FALSO);
    cpu->gpr[2] = 1;
    for (i = 0; i < 32u; i++) ps2_ram_set32(t + 8u + 4u * i, cpu->gpr[i]);
    ps2_ram_set32(t + 0x88u, cpu->pc);
    ps2_ram_set32(t + 0x8Cu, cpu->hi); ps2_ram_set32(t + 0x90u, cpu->lo);
    sr = cpu->cop0[12];                              /* na ficha o SR está como dentro da exceção (bits empilhados) */
    ps2_ram_set32(t + 0x94u, (sr & ~0x3Fu) | ((sr << 2) & 0x3Cu));
    t = 0x80000000u | TCB(id);
    ps2_ram_set32(PCB_FALSO, t);
    for (i = 1; i < 32u; i++) cpu->gpr[i] = ps2_ram_get32(t + 8u + 4u * i);
    cpu->pc = ps2_ram_get32(t + 0x88u);
    cpu->hi = ps2_ram_get32(t + 0x8Cu); cpu->lo = ps2_ram_get32(t + 0x90u);
    sr = ps2_ram_get32(t + 0x94u);
    cpu->cop0[12] = (sr & ~0x0Fu) | ((sr >> 2) & 0x0Fu);
    return 1;
}

#if defined(PORT_DIAG) || defined(KIT_BIOS_AVISO)
/* 0.59.0: printf da BIOS (A0:3F) no log do ELF de diagnóstico: mostra o que o jogo diz (mensagens da PsyQ) */
static void bios_printf(const CPUState *cpu)
{
    uint32_t f = cpu->gpr[4], n = 1, c;
    unsigned saiu = 0;
    if (!f) return;
    while ((c = bl8(f++)) != 0u && saiu < 1024u) {
        char fmt[24], tmp[96]; unsigned k = 0; uint32_t v;
        if (c != '%') { putchar((int)c); saiu++; continue; }
        fmt[k++] = '%';
        while ((c = bl8(f++)) != 0u && k < 16u && strchr("-+ #0123456789.lh*", (int)c))
            if (c == '*') n++; else if (c != 'l' && c != 'h') fmt[k++] = (char)c;
        if (!c) break;
        if (c == '%') { putchar('%'); saiu++; continue; }
        v = n < 4u ? cpu->gpr[4u + n] : bl32(cpu->gpr[29] + 4u * n);
        n++;
        if (c == 'n') { if (v) bg32(v, saiu); continue; }
        if (c == 's') {
            for (k = 0; v && k < 256u && (c = bl8(v + k)) != 0u; k++) putchar((int)c);
            saiu += k;
            continue;
        }
        if (c == 'D') c = 'd'; else if (c == 'O') c = 'o'; else if (c == 'p') c = 'x';
        if (!strchr("diuxXoc", (int)c)) { putchar((int)c); saiu++; continue; }
        fmt[k++] = (char)c; fmt[k] = 0;
        saiu += (unsigned)snprintf(tmp, sizeof tmp, fmt, (unsigned)v);
        fputs(tmp, stdout);
    }
}
#endif

int ps2_bios_call(CPUState *cpu, uint32_t endereco)
{
    PS2_ZONA(10);
    uint32_t num = cpu->gpr[9] & 0xFFu;
    uint32_t a0 = cpu->gpr[4], a1 = cpu->gpr[5], a2 = cpu->gpr[6];
    unsigned tab;
    uint32_t v0 = 0;

    if (endereco == RET_MAGICO && em_excecao) {     /* voltou de um handler */
        ps2_timer_pad_adianta(0);
        continuar_excecao(cpu);
        return 1;
    }

    if (endereco == RET_COMPARA && ord_n > 0) {     /* 0.59.0: a comparação do qsort/lsearch/bsearch voltou */
        ord_passo(cpu, (int32_t)cpu->gpr[2]);
        return 1;
    }

    {   /* 0.27.0: rotinas internas do controle chamadas pela libpad depois do patch */
        uint32_t e = endereco & 0x1FFFFFFFu;
        if (e == PAD_BIOS_FALSO + 0x884u || e == PAD_BIOS_FALSO + 0x894u) {
            cpu->pc = cpu->gpr[31];
            return 1;
        }
    }
    switch (endereco & 0x1FFFFFFFu) {
    case 0xA0: tab = 0; break;
    case 0xB0: tab = 1; break;
    case 0xC0: tab = 2; break;
    default: return 0;
    }

    cpu->pc = cpu->gpr[31];     /* padrão: volta para quem chamou (jr $ra) */

    if (tab == 0 && num >= 0x48u && num <= 0x4Cu) {   /* GPU (F1) */
        switch (num) {
        case 0x48: ps2_gpu_gp1(a0); break;                 /* SendGP1Command */
        case 0x49: ps2_gpu_gp0(a0); break;                 /* GPU_cw */
        case 0x4A: {                                       /* GPU_cwp(src, n) */
            uint32_t i;
            for (i = 0; i < a1; i++) ps2_gpu_gp0(bl32(a0 + 4u * i));
            break; }
        case 0x4B: {                                       /* send_gpu_linked_list */
            uint32_t a = a0 & 0x1FFFFCu, nos = 0;
            while (nos++ < 0x80000u) {
                uint32_t cab = ps2_ram_get32(a), n = cab >> 24, i;
                for (i = 0; i < n; i++) ps2_gpu_gp0(ps2_ram_get32(a + 4u + 4u * i));
                if (cab & 0x800000u) break;
                a = cab & 0x1FFFFCu;
            }
            break; }
        case 0x4C: break;                                  /* gpu_abort_dma */
        }
        cpu->gpr[2] = 0;
        return 1;
    }
    /* 0.26.0 (Crash 1): setjmp/longjmp da BIOS (A0:13/A0:14). O Crash 1 monta o
     * jmp_buf da saída das interrupções (SetCustomExitFromException) com o setjmp
     * da BIOS; sem ele o buffer ficava sem ra e a 1ª IRQ saltava para 0. */
    if (tab == 0 && num == 0x13u) {                    /* setjmp(buf) */
        uint32_t i;
        ps2_ram_set32(a0 + 0, cpu->gpr[31]);
        ps2_ram_set32(a0 + 4, cpu->gpr[29]);
        ps2_ram_set32(a0 + 8, cpu->gpr[30]);
        for (i = 0; i < 8u; i++) ps2_ram_set32(a0 + 12u + 4u * i, cpu->gpr[16 + i]);
        ps2_ram_set32(a0 + 44, cpu->gpr[28]);
        cpu->gpr[2] = 0;
        return 1;
    }
    if (tab == 0 && num == 0x14u) {                    /* longjmp(buf, val) */
        uint32_t i;
        cpu->pc      = ps2_ram_get32(a0 + 0);
        cpu->gpr[31] = cpu->pc;
        cpu->gpr[29] = ps2_ram_get32(a0 + 4);
        cpu->gpr[30] = ps2_ram_get32(a0 + 8);
        for (i = 0; i < 8u; i++) cpu->gpr[16 + i] = ps2_ram_get32(a0 + 12u + 4u * i);
        cpu->gpr[28] = ps2_ram_get32(a0 + 44);
        cpu->gpr[2]  = a1;
        return 1;
    }
    if (tab == 0 && bios_ordena_a0(cpu, num, em_excecao))      /* 0.59.0: qsort/lsearch/bsearch: o pc já é o da comparação */
        return 1;
    if (tab == 0 && bios_libc_a0(num, a0, a1, a2, &v0)) {
        cpu->gpr[2] = v0;
        return 1;
    }
    if (tab == 1 && num >= 0x12u && num <= 0x16u) {   /* 0.28.0: controle pela BIOS */
        switch (num) {
        case 0x12: pad_buf[0] = a0; pad_tam[0] = a1; pad_buf[1] = a2; pad_tam[1] = cpu->gpr[7]; break;
        case 0x13: pad_ligado = 1; break;
        case 0x14: pad_ligado = 0; pad_b15 = 0; break;
        case 0x15: pad_b15 = a1; if (a1) ps2_ram_set32(a1, 0xFFFFFFFFu); break;
        case 0x16: break;
        }
        cpu->gpr[2] = 1;
        return 1;
    }
    if (tab == 1 && (num == 0x56u || num == 0x57u)) {  /* GetC0Table / GetB0Table */
        ps2_ram_set32(TAB_B0_FALSA + 4u * 0x5Bu, PAD_BIOS_FALSO);
        if (num == 0x57u) pad_patch_libpad = 1;     /* 0.29.0 */
        cpu->gpr[2] = (num == 0x56u) ? TAB_C0_FALSA : TAB_B0_FALSA;
        return 1;
    }
    if (tab == 0 && (num == 0xABu || num == 0xACu)) {   /* _card_info/_card_load */
        /* V61: confere se o cartão do PS2 foi trocado/tirado/posto (cartao_ps2.c) */
        int ok = ps2_cartao_conferir((int)a0);          /* só a porta 1 tem cartão */
        cartao_evento(ok);
        v0 = 1;
    } else if (tab == 0 && num == 0x9Cu) {              /* 0.59.0: SetConf(eventos, threads, pilha): só guarda */
        conf_bios[0] = a0; conf_bios[1] = a1; conf_bios[2] = a2;
    } else if (tab == 0 && num == 0x9Du) {              /* GetConf(*eventos, *threads, *pilha) */
        bg32(a0, conf_bios[0]); bg32(a1, conf_bios[1]); bg32(a2, conf_bios[2]);
#if defined(PORT_DIAG) || defined(KIT_BIOS_AVISO)
    } else if (tab == 0 && num == 0x3Fu) {              /* printf: só no ELF de diagnóstico */
        bios_printf(cpu);
#endif
    } else if (tab == 0) {
        bios_sem_tratamento(cpu, 0u, num);
    }
    if (tab == 1) {
        switch (num) {
        case 0x00: v0 = heap_malloc(&heap_kernel, a0); break;     /* 0.59.0: heap do kernel (só depois de C0:08) */
        case 0x01: heap_free(a0); break;
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06:
            v0 = timer_bios(num, a0 & 0xFFFFu, a1, a2); break;
        case 0x0E: v0 = thread_abrir(a0, a1, a2); break;          /* OpenThread(pc, sp, gp) */
        case 0x0F: v0 = 1; if (thread_tab() && (a0 & 0xFFFFu) < 4u) ps2_ram_set32(TCB(a0 & 0xFFFFu), 0x1000u); break;   /* CloseThread */
        case 0x10:                                                /* ChangeThread */
            if (thread_trocar(cpu, a0 & 0xFFFFu)) return 1;
            v0 = 1; break;
        case 0x17:              /* ReturnFromException */
            if (em_excecao) { return_from_exception(cpu); return 1; }
            break;
        case 0x07:                                                /* DeliverEvent */
            ev_entregar(a0, a1);
            if (!em_excecao && cb_n > 0u) {
                /* Fora de exceção: roda os callbacks agora, como chamadas
                 * do jogo, e depois volta para quem chamou com v0 = 1 (F3). */
                memcpy(salvo_gpr, cpu->gpr, sizeof(salvo_gpr));
                salvo_gpr[2] = 1;
                salvo_hi = cpu->hi; salvo_lo = cpu->lo;
                salvo_sr = cpu->cop0[12];
                salvo_epc = cpu->gpr[31];
                em_excecao = 1; so_callbacks = 1;
                exc_etapa = 0; cb_etapa_salva = -1;
                continuar_excecao(cpu);
                return 1;
            }
            v0 = 1;
            break;
        case 0x08: v0 = ev_abrir(a0, a1, a2, cpu->gpr[7]); break; /* OpenEvent */
        case 0x09: { Evento *e = ev_de(a0); if (e) e->estado = EV_LIVRE; v0 = 1; break; }
        case 0x0A: { Evento *e = ev_de(a0);                       /* WaitEvent */
                     if (e && e->estado == EV_PRONTO) { e->estado = EV_ATIVO; v0 = 1; }
                     else if (e && e->estado == EV_ATIVO) {
                         /* Ainda não aconteceu: repete a chamada (pc = 0xB0,
                          * mesmos registradores) atendendo interrupções (F4). */
                         cpu->pc = endereco;
                         ps2_irq_poll(cpu, endereco);   /* pode fazer longjmp */
                         return 1;
                     }
                     break; }
        case 0x0B: { Evento *e = ev_de(a0);                       /* TestEvent */
                     if (e && e->estado == EV_PRONTO) { e->estado = EV_ATIVO; v0 = 1; }
                     break; }
        case 0x0C: { Evento *e = ev_de(a0);                       /* EnableEvent */
                     if (e) e->estado = EV_ATIVO;          /* 0.59.0: "pronto" também volta a esperar, como na BIOS */
                     v0 = 1; break; }
        case 0x0D: { Evento *e = ev_de(a0);                       /* DisableEvent */
                     if (e) e->estado = EV_FECHADO;
                     v0 = 1; break; }
        case 0x20: { unsigned i;                                  /* UnDeliverEvent */
                     for (i = 0; i < EV_MAX; i++)
                         if (ev[i].estado == EV_PRONTO && ev[i].classe == a0 &&
                             ev[i].spec == a1) ev[i].estado = EV_ATIVO;
                     break; }
        case 0x18: custom_exit = 0; break;          /* SetDefaultExitFromException */
        case 0x19: custom_exit = a0; break;         /* SetCustomExitFromException */
        case 0x32: {                                /* open(nome, modo) */
            char nome[40];
            const char *n = nome_bu(a0, nome, sizeof(nome));
            int fd = n ? mc_abrir(n, a1) : -1;
            v0 = fd >= 0 ? (uint32_t)fd + MC_FD_BASE : 0xFFFFFFFFu;
            break; }
        case 0x33:                                  /* lseek(fd, pos, de) */
            v0 = fd_bu(a0) ? (uint32_t)mc_posicionar((int)(a0 - MC_FD_BASE), (int32_t)a1, (int)a2) : 0xFFFFFFFFu;
            break;
        case 0x34:                                  /* read(fd, dst, n) */
            v0 = fd_bu(a0) ? cartao_rw(a0, a1, a2, 0) : 0xFFFFFFFFu;
            break;
        case 0x36: {                                /* close(fd) */
            int r = fd_bu(a0) ? mc_fechar((int)(a0 - MC_FD_BASE)) : -1;
            v0 = r >= 0 ? (uint32_t)r + MC_FD_BASE : 0xFFFFFFFFu;
            break; }
        case 0x41:                                  /* format("bu00:") */
            { char nome[40]; v0 = 0;
              if (nome_bu(a0, nome, sizeof(nome)) && g_mc_presente) { mc_formatar_cartao(); v0 = 1; } }
            break;
        case 0x42: case 0x43: {                     /* firstfile(padrao, ent) / nextfile(ent) */
            uint8_t ent[0x28]; char nome[40]; unsigned i; int achou = 0;
            uint32_t dest = num == 0x42u ? a1 : a0;
            if (num == 0x42u) { const char *n = nome_bu(a0, nome, sizeof(nome)); achou = n && mc_primeiro(n, ent); }
            else achou = mc_proximo(ent);
            if (achou) for (i = 0; i < sizeof(ent); i++) bg8(dest + i, ent[i]);
            v0 = achou ? dest : 0;
            break; }
        case 0x45: {                                /* erase(nome) */
            char nome[40]; const char *n = nome_bu(a0, nome, sizeof(nome));
            v0 = n ? (uint32_t)mc_apagar(n) : 0;
            break; }
        case 0x4E: case 0x4F: {                     /* write/read_card_sector(porta, quadro, buf) */
            uint8_t q[MC_QUADRO]; unsigned i; int ok = a0 == 0u && g_mc_presente;
            if (ok && num == 0x4Eu) {
                for (i = 0; i < MC_QUADRO; i++) q[i] = (uint8_t)bl8(a2 + i);
                ok = mc_quadro_escrever(a1, q);
            } else if (ok) {
                ok = mc_quadro_ler(a1, q);
                for (i = 0; ok && i < MC_QUADRO; i++) bg8(a2 + i, q[i]);
            }
            cartao_evento(ok);
            v0 = 1;
            break; }
        case 0x35:                                  /* write(fd, buf, len) */
            if (fd_bu(a0)) {
                v0 = cartao_rw(a0, a1, a2, 1);
                break;
            }
            if (a0 == 1u) {
                uint32_t i;
                for (i = 0; i < a2 && i < 512u; i++)
                    putchar((int)bl8(a1 + i));
            }
            v0 = a2;
            break;
        case 0x3D: putchar((int)(a0 & 0xFFu)); v0 = 1; break;   /* putchar */
        default: bios_sem_tratamento(cpu, 1u, num); break;
        }
    } else if (tab == 2) {
        switch (num) {
        case 0x02:              /* SysEnqIntRP(prio, struct): insere no começo */
            if (a0 < 4u) {
                ps2_ram_set32(a1, lista_irq[a0]);
                lista_irq[a0] = a1;
            }
            break;
        case 0x03:              /* SysDeqIntRP(prio, struct) */
            if (a0 < 4u) {
                uint32_t *p = &lista_irq[a0], n = *p, ant = 0;
                while (n) {
                    if (n == a1) {
                        v0 = n;                         /* 0.59.0: devolve o elemento tirado (0 = não estava) */
                        if (ant) ps2_ram_set32(ant, ps2_ram_get32(n));
                        else *p = ps2_ram_get32(n);
                        break;
                    }
                    ant = n; n = ps2_ram_get32(n);
                }
            }
            break;
        case 0x08: heap_iniciar(&heap_kernel, a0, a1); break;     /* 0.59.0: SysInitMemory */
        case 0x0A:              /* ChangeClearRCnt(t, flag): devolve o antigo */
            if (a0 < 4u) { v0 = rcnt_clear[a0]; rcnt_clear[a0] = a1; }
            break;
        default: bios_sem_tratamento(cpu, 2u, num); break;
        }
    }
    cpu->gpr[2] = v0;
    return 1;
}
