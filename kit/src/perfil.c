/* perfil.c - ver include/kit/perfil.h (0.24.0; origem: Coletânea DK, ps2/perfil_ee.c, 17/12/2026) */
#include <kernel.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <timer.h>
#include "kit/perfil.h"

extern char _ftext[], _etext[];
extern void *_gp;

volatile int kit_perfil_zona;
static int s_so_zona = -1;
static uint16_t *s_baldes;
static uint32_t s_ini, s_tam, s_nbaldes, s_alvo;
static volatile uint32_t s_total, s_fora, s_ultima_fora;
static volatile uint32_t s_fora_zona[16];   /* 0.55.0: amostras fora do código por zona (kit_perfil_zona & 15) */
static int s_sema = -1, s_ligado, s_tratador = -1;
static uint8_t s_pilha[16 * 1024] __attribute__((aligned(16)));

static int trata(int causa, void *arg, void *onde)
{
    (void)causa; (void)arg;
    const uint32_t epc = (uint32_t)(uintptr_t)onde;   /* AddIntcHandler2: onde o EE estava */
    *T1_MODE |= (1u << 10);                            /* EQUF: limpa o pedido */
    if (s_so_zona >= 0 && kit_perfil_zona != s_so_zona) { ExitHandler(); return 0; }
    const uint32_t d = epc - s_ini;
    if (d < s_tam) {
        uint16_t *b = &s_baldes[d >> 6];
        if (*b != 0xffffu) (*b)++;
    } else {
        s_fora++;
        s_ultima_fora = epc;
        s_fora_zona[kit_perfil_zona & 15]++;
    }
    if (++s_total == s_alvo) {
        *T1_MODE = 0;
        iSignalSema(s_sema);
    }
    ExitHandler();
    return 0;
}

static void mostra(void *arg)
{
    (void)arg;
    WaitSema(s_sema);
    DisableIntc(INTC_TIM1);
    RemoveIntcHandler(INTC_TIM1, s_tratador);
    printf("PERFIL: %u amostras (%u fora do codigo, ultima fora %08x)\n", (unsigned)s_total,
           (unsigned)s_fora, (unsigned)s_ultima_fora);
    printf("PERFIL: fora por zona:");
    for (int z = 0; z < 16; z++) if (s_fora_zona[z]) printf(" %d=%u", z, (unsigned)s_fora_zona[z]);
    printf("\n");
    for (int k = 0; k < KIT_PERFIL_LINHAS; k++) {
        uint32_t mi = 0, mv = 0;
        for (uint32_t i = 0; i < s_nbaldes; i++)
            if (s_baldes[i] > mv) { mv = s_baldes[i]; mi = i; }
        if (!mv) break;
        printf("PERFIL: %08x %u %u.%u%%\n", (unsigned)(s_ini + (mi << 6)), (unsigned)mv,
               (unsigned)(mv * 100u / s_total), (unsigned)(mv * 1000u / s_total % 10u));
        s_baldes[mi] = 0;
    }
    printf("PERFIL: fim\n");
    /* revisão 17/12: os baldes (malloc) ficam: liberar daqui poderia cruzar um malloc do jogo interrompido no meio */
    DeleteSema(s_sema);
    ExitDeleteThread();
}

void kit_perfil_so_zona(int n) { s_so_zona = n; }
unsigned kit_perfil_total(void) { return s_total; }

int kit_perfil_liga(unsigned amostras)
{
    if (s_ligado || !amostras) return -1;
    /* os baldes são uint16_t: acima de 65535 amostras um balde quente saturaria (revisão 17/12) */
    if (amostras > 65535u) amostras = 65535u;
    s_ini = (uint32_t)(uintptr_t)_ftext & ~63u;
    s_tam = ((uint32_t)(uintptr_t)_etext - s_ini + 63u) & ~63u;
    s_nbaldes = s_tam >> 6;
    if (!s_baldes) s_baldes = (uint16_t *)malloc(s_nbaldes * sizeof *s_baldes);
    if (!s_baldes) { printf("PERFIL: sem memoria para %u baldes\n", (unsigned)s_nbaldes); return -1; }
    memset(s_baldes, 0, s_nbaldes * sizeof *s_baldes);
    s_total = s_fora = 0;
    memset((void *)s_fora_zona, 0, sizeof s_fora_zona);
    s_alvo = amostras;
    /* revisão 17/12: cada chamada ao kernel é conferida e desfeita se a seguinte falhar; nada liga antes */
    ee_sema_t sm = {0};
    sm.init_count = 0;
    sm.max_count = 1;
    s_sema = CreateSema(&sm);
    if (s_sema < 0) { printf("PERFIL: CreateSema falhou\n"); return -1; }
    ee_thread_t t = {0};
    t.func = (void *)mostra;
    t.stack = s_pilha;
    t.stack_size = sizeof s_pilha;
    t.gp_reg = &_gp;
    t.initial_priority = 32;
    const int id = CreateThread(&t);
    if (id < 0) { DeleteSema(s_sema); printf("PERFIL: CreateThread falhou\n"); return -1; }
    *T1_MODE = 0;
    *T1_MODE = (1u << 10) | (1u << 11);              /* limpa EQUF/OVFF que tenham sobrado */
    *T1_COUNT = 0;
    *T1_COMP = 288;                                    /* BUSCLK/256 = 576 kHz: 2000 amostras/s */
    s_tratador = AddIntcHandler2(INTC_TIM1, trata, 0, NULL);
    if (s_tratador < 0) {
        DeleteThread(id); DeleteSema(s_sema);
        printf("PERFIL: AddIntcHandler2 falhou\n");
        return -1;
    }
    if (StartThread(id, NULL) < 0) {
        RemoveIntcHandler(INTC_TIM1, s_tratador); DeleteThread(id); DeleteSema(s_sema);
        printf("PERFIL: StartThread falhou\n");
        return -1;
    }
    s_ligado = 1;
    /* o log sai antes de ligar o timer: a thread do perfil (32) só acorda no fim, mas um printf da thread do
     * jogo no meio do dela ainda pode se misturar (só teste; ver perfil.h) */
    printf("PERFIL: ligado (%08x..%08x, %u baldes, sema %d, thread %d, tratador %d)\n", (unsigned)s_ini,
           (unsigned)(s_ini + s_tam), (unsigned)s_nbaldes, s_sema, id, s_tratador);
    /* o jogo desce para a prioridade 64; a thread do perfil (32) entra assim que acordar */
    ChangeThreadPriority(GetThreadId(), 64);
    EnableIntc(INTC_TIM1);
    *T1_MODE = 2u | (1u << 6) | (1u << 7) | (1u << 8) | (1u << 10);   /* CLKS, ZRET, CUE, CMPE */
    return 0;
}
