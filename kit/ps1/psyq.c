/*
 * psyq.c — camada Psy-Q nativa (ver psyq.h; histórico no CHANGELOG.md). Licença: MIT.
 *
 * Cada função segue o código da Psy-Q que o rg_psyq achou nos ports (lido
 * instrução por instrução; as versões do Tekken 3 e dos Crash 1/2/3 têm o
 * mesmo corpo). Casos de borda iguais aos da original: ponteiro nulo,
 * tamanho <= 0, caracteres com sinal (lb) nas comparações.
 *
 * Memória: o mesmo caminho do código recompilado (fast_memory.h: RAM,
 * scratchpad, resto por memory.c) e a marcação de código sujo (ram.h). Em
 * bloco quando a faixa toda está na RAM em KSEG0 (o caso comum).
 */
#ifndef __mips__
#include <stdio.h>          /* ALINHADO: só no teste do PC */
#include <stdlib.h>
#endif
#include <string.h>
#include "psyq.h"
#include "ram.h"
#include "fast_memory.h"
#include "gte_regs.h"      /* registradores em linha e os comandos especializados gte_k_* */

extern void gte_execute(CPUState *cpu, uint32_t cmd);

#define V0 cpu->gpr[2]
#define V1 cpu->gpr[3]
#define A0 cpu->gpr[4]
#define A1 cpu->gpr[5]
#define A2 cpu->gpr[6]
#define A3 cpu->gpr[7]

static inline int volta(CPUState *cpu)
{
    cpu->pc = cpu->gpr[31];     /* jr ra */
    return 1;
}

/* [a, a+n) inteira na RAM em KSEG0, sem dar a volta nos 2 MB */
static inline int faixa_ram(uint32_t a, uint32_t n)
{
    return ps2_kseg0_ram(a) && (a & PS2_RAM_MASK) + n <= PS2_RAM_SIZE;
}

static void encher(uint32_t d, uint8_t c, uint32_t n)
{
    if (faixa_ram(d, n)) {
        memset(&g_ps1_ram[d & PS2_RAM_MASK], c, n);
        ps2_cod_marcar_faixa(d, n);
        return;
    }
    while (n--) ps2_fast_write_byte(d++, c);
}

/* cópia byte a byte para a frente, como a LIBC2 (com sobreposição e destino
 * depois da origem o padrão se repete, igual ao original) */
static void copiar(uint32_t d, uint32_t s, uint32_t n)
{
    if (faixa_ram(d, n) && faixa_ram(s, n)) {
        uint8_t *pd = &g_ps1_ram[d & PS2_RAM_MASK];
        const uint8_t *ps = &g_ps1_ram[s & PS2_RAM_MASK];
        if (pd > ps && pd < ps + n) { uint32_t i; for (i = 0; i < n; i++) pd[i] = ps[i]; }
        else memmove(pd, ps, n);
        ps2_cod_marcar_faixa(d, n);
        return;
    }
    while (n--) ps2_fast_write_byte(d++, ps2_fast_read_byte(s++));
}

static inline int32_t sb(uint32_t a) { return (int8_t)ps2_fast_read_byte(a); }   /* lb */

/* ---- LIBC2 ---- */

int ps2_psyq_memset(CPUState *cpu)      /* void *memset(void *d, int c, int n) */
{
    uint32_t d = A0;
    int32_t n = (int32_t)A2;
    if (d == 0u || n <= 0) V0 = 0u;      /* n <= 0 também devolve 0 */
    else { encher(d, (uint8_t)A1, (uint32_t)n); V0 = d; }
    return volta(cpu);
}

int ps2_psyq_bzero(CPUState *cpu)       /* void bzero(void *d, int n): v0 como o memset */
{
    uint32_t d = A0;
    int32_t n = (int32_t)A1;
    if (d == 0u || n <= 0) V0 = 0u;
    else { encher(d, 0u, (uint32_t)n); V0 = d; }
    return volta(cpu);
}

int ps2_psyq_memcpy(CPUState *cpu)      /* void *memcpy(void *d, void *s, int n) */
{
    uint32_t d = A0;
    int32_t n = (int32_t)A2;
    if (d == 0u) V0 = 0u;
    else { if (n > 0) copiar(d, A1, (uint32_t)n); V0 = d; }   /* n <= 0: devolve d */
    return volta(cpu);
}

int ps2_psyq_strlen(CPUState *cpu)
{
    uint32_t a = A0, n = 0u;
    if (a != 0u) while (ps2_fast_read_byte(a + n)) n++;
    V0 = n;
    return volta(cpu);
}

int ps2_psyq_strcpy(CPUState *cpu)      /* devolve d; 0 se d ou s nulo */
{
    uint32_t d = A0, s = A1;
    if (d == 0u || s == 0u) { V0 = 0u; return volta(cpu); }
    for (;;) {
        uint8_t c = ps2_fast_read_byte(s++);
        ps2_fast_write_byte(d++, c);
        if (!c) break;
    }
    V0 = A0;
    return volta(cpu);
}

/* nulos: os dois = 0, só o 1º = -1, só o 2º = 1 */
static inline int nulos(CPUState *cpu, uint32_t a, uint32_t b)
{
    if (a != 0u && b != 0u) return 0;
    V0 = a == b ? 0u : a == 0u ? 0xFFFFFFFFu : 1u;
    return 1;
}

int ps2_psyq_strcmp(CPUState *cpu)
{
    uint32_t a = A0, b = A1;
    if (nulos(cpu, a, b)) return volta(cpu);
    for (;; a++, b++) {
        int32_t ca = sb(a), cb = sb(b);
        if (ca != cb) { V0 = (uint32_t)(ca - cb); break; }
        if (ca == 0) { V0 = 0u; break; }
    }
    return volta(cpu);
}

int ps2_psyq_strncmp(CPUState *cpu)
{
    uint32_t a = A0, b = A1;
    uint32_t n = A2;                     /* contado com sinal, como o bltz/bgez da original */
    if (nulos(cpu, a, b)) return volta(cpu);
    V0 = 0u;
    for (n--; (int32_t)n >= 0; n--, a++, b++) {
        int32_t ca = sb(a), cb = sb(b);
        if (ca != cb) { V0 = (uint32_t)(ca - cb); break; }
        if (ca == 0) break;
    }
    return volta(cpu);
}

/* 0.61.0: no PC (psyq_test) um endereço desalinhado para o teste. O fast_memory.h arredonda o endereço, então um
 * deslocamento errado (14 no lugar de 12) passava como certo; no PS1 seria exceção. No EE não custa nada. */
#ifdef __mips__
#define ALINHADO(a, n) (a)
#else
static uint32_t alinhado(uint32_t a, uint32_t n, int linha)
{
    if (a & (n - 1u)) { fprintf(stderr, "psyq.c:%d: endereço desalinhado %08X\n", linha, a); abort(); }
    return a;
}
#define ALINHADO(a, n) alinhado((a), (n), __LINE__)
#endif
#define RD(a)  ps2_fast_read_word(ALINHADO(a, 4u))
#define WR(a, v) ps2_fast_write_word(ALINHADO(a, 4u), (v))
#define RDH(a)    ps2_fast_read_half(ALINHADO(a, 2u))
#define WRH(a, v) ps2_fast_write_half(ALINHADO(a, 2u), (uint16_t)(v))
#define WRB(a, v) ps2_fast_write_byte((a), (uint8_t)(v))
#define SX16(x)   ((uint32_t)(int32_t)(int16_t)(x))
#define SP        cpu->gpr[29]

/* ---- LIBGTE ----
 * Registradores com número constante (gte_regs.h em linha) e comandos especializados (gte_k_*): cada acesso por
 * função custava 0,06 a 0,08 ms por passo no Tekken 3 (C29). */

static inline void um_vetor(CPUState *cpu, uint32_t a)      /* lwc2 VXY0, VZ0 */
{
    gte_wr_data_i(cpu, 0, RD(a)); gte_wr_data_i(cpu, 1, RD(a + 4u));
}

static void tres_vetores(CPUState *cpu, uint32_t a, uint32_t b, uint32_t c)
{
    um_vetor(cpu, a);
    gte_wr_data_i(cpu, 2, RD(b)); gte_wr_data_i(cpu, 3, RD(b + 4u));
    gte_wr_data_i(cpu, 4, RD(c)); gte_wr_data_i(cpu, 5, RD(c + 4u));
}

static void tres_telas(CPUState *cpu, uint32_t a, uint32_t b, uint32_t c)
{
    WR(a, gte_rd_data_i(cpu, 12)); WR(b, gte_rd_data_i(cpu, 13)); WR(c, gte_rd_data_i(cpu, 14));
}

static inline void ler_ir(CPUState *cpu, uint32_t r[3])
{
    r[0] = gte_rd_data_i(cpu, 9); r[1] = gte_rd_data_i(cpu, 10); r[2] = gte_rd_data_i(cpu, 11);
}

static inline void ler_mac(CPUState *cpu, uint32_t r[3])
{
    r[0] = gte_rd_data_i(cpu, 25); r[1] = gte_rd_data_i(cpu, 26); r[2] = gte_rd_data_i(cpu, 27);
}

static inline void por_ir(CPUState *cpu, uint32_t a, uint32_t b, uint32_t c)
{
    gte_wr_data_i(cpu, 9, a); gte_wr_data_i(cpu, 10, b); gte_wr_data_i(cpu, 11, c);
}

static inline void rot5(CPUState *cpu, uint32_t m)          /* matriz de rotação <- 5 palavras de m */
{
    gte_wr_ctrl_i(cpu, 0, RD(m));       gte_wr_ctrl_i(cpu, 1, RD(m + 4u)); gte_wr_ctrl_i(cpu, 2, RD(m + 8u));
    gte_wr_ctrl_i(cpu, 3, RD(m + 12u)); gte_wr_ctrl_i(cpu, 4, RD(m + 16u));
}

static inline __attribute__((always_inline)) void ctrl5(CPUState *cpu, uint32_t a, uint8_t base)
{                                                           /* lw t0..t4, 0..16(a); ctc2 base..base+4 */
    uint32_t *t = &cpu->gpr[8];
    unsigned i;
    for (i = 0; i < 5u; i++) t[i] = RD(a + 4u * i);
    gte_wr_ctrl_i(cpu, base, t[0]);
    gte_wr_ctrl_i(cpu, (uint8_t)(base + 1u), t[1]);
    gte_wr_ctrl_i(cpu, (uint8_t)(base + 2u), t[2]);
    gte_wr_ctrl_i(cpu, (uint8_t)(base + 3u), t[3]);
    gte_wr_ctrl_i(cpu, (uint8_t)(base + 4u), t[4]);
}

int ps2_psyq_SetRotMatrix(CPUState *cpu)   { ctrl5(cpu, A0, 0);  return volta(cpu); }
int ps2_psyq_SetTransMatrix(CPUState *cpu)      /* lw t0..t2, 20..28(a0); ctc2 TRX..TRZ */
{
    unsigned i;
    for (i = 0; i < 3u; i++) cpu->gpr[8 + i] = ps2_fast_read_word(A0 + 20u + 4u * i);
    gte_wr_ctrl_i(cpu, 5, cpu->gpr[8]); gte_wr_ctrl_i(cpu, 6, cpu->gpr[9]); gte_wr_ctrl_i(cpu, 7, cpu->gpr[10]);
    return volta(cpu);
}

int ps2_psyq_SetGeomOffset(CPUState *cpu)       /* ofx, ofy em 16.16 */
{
    A0 <<= 16;
    A1 <<= 16;
    gte_wr_ctrl_i(cpu, 24, A0);
    gte_wr_ctrl_i(cpu, 25, A1);
    return volta(cpu);
}

/* long RotTransPers(SVECTOR *v, long *sxy, long *p, long *flag): RTPS */
int ps2_psyq_RotTransPers(CPUState *cpu)
{
    gte_wr_data_i(cpu, 0, ps2_fast_read_word(A0));        /* lwc2 VXY0 */
    gte_wr_data_i(cpu, 1, ps2_fast_read_word(A0 + 4u));   /* lwc2 VZ0 */
    gte_k_180001(cpu);                          /* RTPS */
    ps2_fast_write_word(A1, gte_rd_data_i(cpu, 14));       /* swc2 SXY2 */
    ps2_fast_write_word(A2, gte_rd_data_i(cpu, 8));        /* swc2 IR0 */
    V1 = gte_rd_ctrl_i(cpu, 31);                           /* cfc2 FLAG */
    V0 = gte_rd_data_i(cpu, 19);                           /* mfc2 SZ3 */
    ps2_fast_write_word(A3, V1);
    V0 = (uint32_t)((int32_t)V0 >> 2);
    return volta(cpu);
}

/* ---- LIBGTE, kit 0.43 (matrizes; mesma ordem de acesso à GTE da original) ---- */

int ps2_psyq_SetLightMatrix(CPUState *cpu) { ctrl5(cpu, A0, 8);  return volta(cpu); }
int ps2_psyq_SetColorMatrix(CPUState *cpu) { ctrl5(cpu, A0, 16); return volta(cpu); }

static inline __attribute__((always_inline)) void cor3(CPUState *cpu, uint8_t base)     /* sll a0..a2, 4; ctc2 */
{
    A0 <<= 4; A1 <<= 4; A2 <<= 4;
    gte_wr_ctrl_i(cpu, base, A0);
    gte_wr_ctrl_i(cpu, (uint8_t)(base + 1u), A1);
    gte_wr_ctrl_i(cpu, (uint8_t)(base + 2u), A2);
}
int ps2_psyq_SetBackColor(CPUState *cpu) { cor3(cpu, 13); return volta(cpu); }
int ps2_psyq_SetFarColor(CPUState *cpu)  { cor3(cpu, 21); return volta(cpu); }

/* cfc2 base..base+7 -> MATRIX inteira (m[3][3] + t[3]) */
static inline __attribute__((always_inline)) int ler_ctrl8(CPUState *cpu, uint8_t base)
{
    uint32_t a = A0;
    WR(a, gte_rd_ctrl_i(cpu, base));
    WR(a + 4u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 1u)));
    WR(a + 8u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 2u)));
    WR(a + 12u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 3u)));
    WR(a + 16u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 4u)));
    WR(a + 20u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 5u)));
    WR(a + 24u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 6u)));
    WR(a + 28u, gte_rd_ctrl_i(cpu, (uint8_t)(base + 7u)));
    return volta(cpu);
}

int ps2_psyq_ReadRotMatrix(CPUState *cpu)   { return ler_ctrl8(cpu, 0); }
int ps2_psyq_ReadLightMatrix(CPUState *cpu) { return ler_ctrl8(cpu, 8); }
int ps2_psyq_ReadColorMatrix(CPUState *cpu) { return ler_ctrl8(cpu, 16); }

/* matriz de rotação da GTE x as 3 colunas da matriz m (MVMVA): r = o resultado nas 5 palavras de uma MATRIX.
 * Lê m inteira antes de quem chama gravar, como a original (a saída pode ser a própria m). */
static void mul_colunas(CPUState *cpu, uint32_t m, uint32_t r[5])
{
    uint32_t a[3], b[3];
    gte_wr_data_i(cpu, 0, RDH(m) | (RD(m + 4u) & 0xFFFF0000u));
    gte_wr_data_i(cpu, 1, RD(m + 12u));
    gte_k_486012(cpu);
    ler_ir(cpu, a);
    gte_wr_data_i(cpu, 0, RDH(m + 2u) | (RD(m + 8u) << 16));
    gte_wr_data_i(cpu, 1, RDH(m + 14u));
    gte_k_486012(cpu);
    ler_ir(cpu, b);
    gte_wr_data_i(cpu, 0, RDH(m + 4u) | (RD(m + 8u) & 0xFFFF0000u));
    gte_wr_data_i(cpu, 1, RD(m + 16u));
    gte_k_486012(cpu);
    r[0] = (a[0] & 0xFFFFu) | (b[0] << 16);
    r[1] = (gte_rd_data_i(cpu, 9) & 0xFFFFu) | (a[1] << 16);
    r[2] = (b[1] & 0xFFFFu) | (gte_rd_data_i(cpu, 10) << 16);
    r[3] = (a[2] & 0xFFFFu) | (b[2] << 16);
    r[4] = gte_rd_data_i(cpu, 11);
}

/* rotação da GTE x m -> memória; v0 = saída */
static int mul_para(CPUState *cpu, uint32_t m, uint32_t saida)
{
    uint32_t r[5], i;
    mul_colunas(cpu, m, r);
    for (i = 0; i < 5u; i++) WR(saida + 4u * i, r[i]);
    V0 = saida;
    return volta(cpu);
}

/* rotação da GTE x m -> rotação da GTE */
static void mul_para_gte(CPUState *cpu, uint32_t m)
{
    uint32_t r[5];
    mul_colunas(cpu, m, r);
    gte_wr_ctrl_i(cpu, 0, r[0]); gte_wr_ctrl_i(cpu, 1, r[1]); gte_wr_ctrl_i(cpu, 2, r[2]);
    gte_wr_ctrl_i(cpu, 3, r[3]); gte_wr_ctrl_i(cpu, 4, r[4]);
}

int ps2_psyq_MulMatrix0(CPUState *cpu) { rot5(cpu, A0); return mul_para(cpu, A1, A2); }
int ps2_psyq_MulMatrix(CPUState *cpu)  { rot5(cpu, A0); return mul_para(cpu, A1, A0); }
int ps2_psyq_MulMatrix2(CPUState *cpu) { rot5(cpu, A0); return mul_para(cpu, A1, A1); }

int ps2_psyq_ApplyMatrix(CPUState *cpu)          /* VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v, VECTOR *r): MAC1..3 */
{
    rot5(cpu, A0);
    um_vetor(cpu, A1);
    gte_k_486012(cpu);
    WR(A2, gte_rd_data_i(cpu, 25));
    WR(A2 + 4u, gte_rd_data_i(cpu, 26));
    WR(A2 + 8u, gte_rd_data_i(cpu, 27));
    V0 = A2;
    return volta(cpu);
}

int ps2_psyq_ApplyRotMatrix(CPUState *cpu)       /* IR1..3 -> a1; v0 = a2, como a original */
{
    cpu->gpr[8] = RD(A0); cpu->gpr[9] = RD(A0 + 4u);
    gte_wr_data_i(cpu, 0, cpu->gpr[8]);
    gte_wr_data_i(cpu, 1, cpu->gpr[9]);
    gte_k_486012(cpu);
    WR(A1, gte_rd_data_i(cpu, 9));
    WR(A1 + 4u, gte_rd_data_i(cpu, 10));
    WR(A1 + 8u, gte_rd_data_i(cpu, 11));
    V0 = A2;
    return volta(cpu);
}

int ps2_psyq_RotTrans(CPUState *cpu)             /* MVMVA com translação; MAC1..3 -> a1; FLAG -> a2 */
{
    um_vetor(cpu, A0);
    gte_k_480012(cpu);
    WR(A1, gte_rd_data_i(cpu, 25));
    WR(A1 + 4u, gte_rd_data_i(cpu, 26));
    WR(A1 + 8u, gte_rd_data_i(cpu, 27));
    V0 = gte_rd_ctrl_i(cpu, 31);
    WR(A2, V0);
    return volta(cpu);
}

int ps2_psyq_NormalClip(CPUState *cpu)           /* SXY0, SXY2, SXY1 (ordem da original); NCLIP; MAC0 */
{
    gte_wr_data_i(cpu, 12, A0);
    gte_wr_data_i(cpu, 14, A2);
    gte_wr_data_i(cpu, 13, A1);
    gte_k_1400006(cpu);
    V0 = gte_rd_data_i(cpu, 24);
    return volta(cpu);
}

int ps2_psyq_TransMatrix(CPUState *cpu)          /* m->t = v */
{
    uint32_t x = RD(A1), y = RD(A1 + 4u), z = RD(A1 + 8u);
    WR(A0 + 20u, x); WR(A0 + 24u, y); WR(A0 + 28u, z);
    V0 = A0;
    return volta(cpu);
}

int ps2_psyq_TransposeMatrix(CPUState *cpu)      /* mesma sequência de lw/sw/sh da original */
{
    uint32_t a = A0, b = A1, t1, t2, t3;
    V0 = b;
    t1 = RD(a); t2 = RD(a + 4u);
    WR(b + 4u, t1); WR(b, t2); ps2_fast_write_half(b, (uint16_t)t1);
    t3 = RD(a + 8u); t1 = RD(a + 12u);
    WR(b + 12u, t3); WR(b + 8u, t1);
    ps2_fast_write_half(b + 12u, (uint16_t)t2); ps2_fast_write_half(b + 8u, (uint16_t)t3);
    t2 = (uint32_t)(int32_t)(int16_t)ps2_fast_read_half(a + 16u);
    ps2_fast_write_half(b + 4u, (uint16_t)t1);
    ps2_fast_write_half(b + 16u, (uint16_t)t2);
    return volta(cpu);
}

/* MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v): m[i][j] = m[i][j] * v[j] >> 12 (multu, 32 bits de baixo) */
int ps2_psyq_ScaleMatrix(CPUState *cpu)
{
    uint32_t m = A0, s[3], w[5], k;
    uint64_t p = 0;
    int16_t e[10];
    s[0] = RD(A1); s[1] = RD(A1 + 4u); s[2] = RD(A1 + 8u);
    for (k = 0; k < 5u; k++) {
        uint32_t x = RD(m + 4u * k);
        e[2 * k] = (int16_t)x; e[2 * k + 1] = (int16_t)(x >> 16);
    }
    for (k = 0; k < 9u; k++) {
        p = (uint64_t)(uint32_t)(int32_t)e[k] * s[k % 3u];
        w[k / 2u] = (k & 1u) ? (w[k / 2u] | (uint32_t)((int32_t)(uint32_t)p >> 12) << 16)
                             : ((uint32_t)((int32_t)(uint32_t)p >> 12) & (k == 8u ? 0xFFFFFFFFu : 0xFFFFu));
        if (k & 1u || k == 8u) WR(m + 4u * (k / 2u), w[k / 2u]);
    }
    cpu->hi = (uint32_t)(p >> 32);
    cpu->lo = (uint32_t)p;
    V0 = m;
    return volta(cpu);
}

/* ---- LIBGPU, kit 0.43: primitivas na RAM (sem hardware) ---- */

int ps2_psyq_GetTPage(CPUState *cpu)             /* (tp, abr, x, y) */
{
    V0 = ((A0 & 3u) << 7) | ((A1 & 3u) << 5) | ((A3 & 0x100u) >> 4) | ((A2 & 0x3FFu) >> 6) | ((A3 & 0x200u) << 2);
    return volta(cpu);
}

int ps2_psyq_GetClut(CPUState *cpu)              /* (x, y) */
{
    V0 = ((A1 << 6) | ((uint32_t)((int32_t)A0 >> 4) & 0x3Fu)) & 0xFFFFu;
    return volta(cpu);
}

int ps2_psyq_NextPrim(CPUState *cpu)  { V0 = (RD(A0) & 0xFFFFFFu) | 0x80000000u; return volta(cpu); }
int ps2_psyq_IsEndPrim(CPUState *cpu) { V0 = (RD(A0) & 0xFFFFFFu) == 0xFFFFFFu; return volta(cpu); }
int ps2_psyq_TermPrim(CPUState *cpu)  { V0 = RD(A0) | 0xFFFFFFu; WR(A0, V0); return volta(cpu); }

int ps2_psyq_CatPrim(CPUState *cpu)              /* p0->tag = p1 */
{
    V0 = (RD(A0) & 0xFF000000u) | (A1 & 0xFFFFFFu);
    WR(A0, V0);
    return volta(cpu);
}

int ps2_psyq_AddPrim(CPUState *cpu)              /* p->tag = *ot; *ot = p (24 bits) */
{
    WR(A1, (RD(A1) & 0xFF000000u) | (RD(A0) & 0xFFFFFFu));
    V0 = (RD(A0) & 0xFF000000u) | (A1 & 0xFFFFFFu);
    WR(A0, V0);
    return volta(cpu);
}

int ps2_psyq_AddPrims(CPUState *cpu)             /* (ot, p0, p1) */
{
    WR(A2, (RD(A2) & 0xFF000000u) | (RD(A0) & 0xFFFFFFu));
    V0 = (RD(A0) & 0xFF000000u) | (A1 & 0xFFFFFFu);
    WR(A0, V0);
    return volta(cpu);
}

static int bit_cod(CPUState *cpu, uint8_t bit)   /* SetSemiTrans / SetShadeTex: bit no byte do código */
{
    uint8_t c = ps2_fast_read_byte(A0 + 7u);
    c = A1 ? (uint8_t)(c | bit) : (uint8_t)(c & ~bit);
    V0 = c;
    ps2_fast_write_byte(A0 + 7u, c);
    return volta(cpu);
}
int ps2_psyq_SetSemiTrans(CPUState *cpu) { return bit_cod(cpu, 2u); }
int ps2_psyq_SetShadeTex(CPUState *cpu)  { return bit_cod(cpu, 1u); }

/* setlen + setcode; as linhas com várias pontas ainda põem o fim 0x55555555 */
static int prim(CPUState *cpu, uint8_t len, uint8_t cod, uint32_t fim)
{
    ps2_fast_write_byte(A0 + 3u, len);
    ps2_fast_write_byte(A0 + 7u, cod);
    if (fim) { V1 = 0x55555555u; WR(A0 + fim, V1); }
    V0 = cod;
    return volta(cpu);
}
#define PRIM(nome, len, cod, fim) int ps2_psyq_##nome(CPUState *cpu) { return prim(cpu, len, cod, fim); }
PRIM(SetPolyF3, 4, 0x20, 0)  PRIM(SetPolyFT3, 7, 0x24, 0)  PRIM(SetPolyG3, 6, 0x30, 0)  PRIM(SetPolyGT3, 9, 0x34, 0)
PRIM(SetPolyF4, 5, 0x28, 0)  PRIM(SetPolyFT4, 9, 0x2C, 0)  PRIM(SetPolyG4, 8, 0x38, 0)  PRIM(SetPolyGT4, 12, 0x3C, 0)
PRIM(SetSprt8, 3, 0x74, 0)   PRIM(SetSprt16, 3, 0x7C, 0)   PRIM(SetSprt, 4, 0x64, 0)
PRIM(SetTile1, 2, 0x68, 0)   PRIM(SetTile8, 2, 0x70, 0)    PRIM(SetTile16, 2, 0x78, 0)  PRIM(SetTile, 3, 0x60, 0)
PRIM(SetLineF2, 3, 0x40, 0)  PRIM(SetLineG2, 4, 0x50, 0)
PRIM(SetLineF3, 5, 0x48, 20) PRIM(SetLineG3, 7, 0x58, 28)  PRIM(SetLineF4, 6, 0x4C, 24) PRIM(SetLineG4, 9, 0x5C, 36)

/* ClearOTag(ot, n): lista ligada para a frente; o último aponta para a
 * primitiva de fim da LIBGPU. Os endereços (nível de depuração e fim) saem
 * das instruções da própria função (lui/lbu, lui/addiu), que psyq_lista
 * conferiu pelo hash. Nível de depuração >= 2 (printf) ou n == 0: fica com a
 * recompilada. */
uint32_t ps2_psyq_ende;

static uint32_t hi_lo(uint32_t w0, uint32_t w1) { return (w0 << 16) + (uint32_t)(int32_t)(int16_t)w1; }

int ps2_psyq_ClearOTag(CPUState *cpu)
{
    static uint32_t c_end, c_nivel, c_fim, c_val;
    uint32_t ot = A0, n = A1, i, ult;
    if (c_end != ps2_psyq_ende) {
        uint32_t e = ps2_psyq_ende, w[50];
        for (i = 0; i < 50u; i++) w[i] = RD(e + 4u * i);
        if ((w[0] >> 16) != 0x3C02u || (w[1] >> 16) != 0x9042u) return 0;
        c_nivel = hi_lo(w[0], w[1]);
        c_fim = c_val = 0u;
        for (i = 0; i + 1u < 50u; i++) {
            if ((w[i] >> 16) == 0x3C05u && (w[i + 1] >> 16) == 0x24A5u) c_fim = hi_lo(w[i], w[i + 1]);
            if ((w[i] >> 16) == 0x3C03u && (w[i + 1] >> 16) == 0x2463u) c_val = hi_lo(w[i], w[i + 1]);
        }
        if (!c_fim || !c_val) return 0;
        c_end = e;
    }
    if (ps2_fast_read_byte(c_nivel) >= 2u || n == 0u) return 0;
    /* prólogo: guarda s0, s1, ra na pilha (sp - 32 + 16..24), como a original */
    WR(cpu->gpr[29] - 16u, cpu->gpr[16]);
    WR(cpu->gpr[29] - 12u, cpu->gpr[17]);
    WR(cpu->gpr[29] - 8u, cpu->gpr[31]);
    ult = ot + 4u * (n - 1u);
    if (faixa_ram(ot, 4u * n)) {
        uint8_t *p = &g_ps1_ram[ot & PS2_RAM_MASK];
        for (i = 0; i + 1u < n; i++) {
            uint32_t v = (ot + 4u * (i + 1u)) & 0xFFFFFFu;
            memcpy(p + 4u * i, &v, 4);
        }
        ps2_cod_marcar_faixa(ot, 4u * n);
    } else {
        for (i = 0; i + 1u < n; i++) WR(ot + 4u * i, (ot + 4u * (i + 1u)) & 0xFFFFFFu);
    }
    WR(c_fim, (c_val & 0xFFFFFFu) | 0x04000000u);
    WR(ult, c_fim & 0xFFFFFFu);
    V0 = ult;
    return volta(cpu);
}

/* ---- kit 0.61: LIBGTE e LIBGPU que faltavam. Rascunho da IA local (ferramentas/psyq_ia.py), lido e conferido uma a uma
 * contra a original no psyq_test, com todas as instruções executadas. ---- */

int ps2_psyq_SetVertex0(CPUState *cpu)
{
    um_vetor(cpu, A0);
    return volta(cpu);
}

int ps2_psyq_SetVertex1(CPUState *cpu)
{
    gte_wr_data_i(cpu, 2, RD(A0));
    gte_wr_data_i(cpu, 3, RD(A0 + 4u));
    return volta(cpu);
}

int ps2_psyq_SetVertex2(CPUState *cpu)
{
    gte_wr_data_i(cpu, 4, RD(A0));
    gte_wr_data_i(cpu, 5, RD(A0 + 4u));
    return volta(cpu);
}

int ps2_psyq_AverageSZ3(CPUState *cpu)
{
    gte_k_158002D(cpu);
    V0 = gte_rd_data_i(cpu, 7);
    return volta(cpu);
}

int ps2_psyq_SetBlockFill(CPUState *cpu)
{
    WRB(A0 + 3u, 3);
    V0 = 2;
    WRB(A0 + 7u, V0);
    return volta(cpu);
}

int ps2_psyq_SetRGBfifo(CPUState *cpu)
{
    gte_wr_data_i(cpu, 20, RD(A0));
    gte_wr_data_i(cpu, 21, RD(A1));
    gte_wr_data_i(cpu, 22, RD(A2));
    return volta(cpu);
}

int ps2_psyq_SetIR123(CPUState *cpu)
{
    gte_wr_data_i(cpu, 9, A0);
    gte_wr_data_i(cpu, 10, A1);
    gte_wr_data_i(cpu, 11, A2);
    return volta(cpu);
}

int ps2_psyq_SetSZfifo3(CPUState *cpu)
{
    gte_wr_data_i(cpu, 17, A0);
    gte_wr_data_i(cpu, 18, A1);
    gte_wr_data_i(cpu, 19, A2);
    return volta(cpu);
}

int ps2_psyq_SetSXSYfifo(CPUState *cpu)
{
    gte_wr_data_i(cpu, 12, A0);
    gte_wr_data_i(cpu, 13, A1);
    gte_wr_data_i(cpu, 14, A2);
    return volta(cpu);
}

int ps2_psyq_SetRii(CPUState *cpu)
{
    gte_wr_ctrl_i(cpu, 0, A0);
    gte_wr_ctrl_i(cpu, 2, A1);
    gte_wr_ctrl_i(cpu, 4, A2);
    return volta(cpu);
}

int ps2_psyq_SetMAC123(CPUState *cpu)
{
    gte_wr_data_i(cpu, 25, A0);
    gte_wr_data_i(cpu, 26, A1);
    gte_wr_data_i(cpu, 27, A2);
    return volta(cpu);
}

int ps2_psyq_SetSZfifo4(CPUState *cpu)
{
    gte_wr_data_i(cpu, 16, A0);
    gte_wr_data_i(cpu, 17, A1);
    gte_wr_data_i(cpu, 18, A2);
    gte_wr_data_i(cpu, 19, A3);
    return volta(cpu);
}

int ps2_psyq_DpqColor(CPUState *cpu)
{
    gte_wr_data_i(cpu, 6, RD(A0));
    gte_wr_data_i(cpu, 8, A1);
    gte_k_780010(cpu);
    WR(A2, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_NormalColor(CPUState *cpu)
{
    um_vetor(cpu, A0);
    gte_execute(cpu, 0xC8041Eu);
    WR(A1, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_AverageSZ4(CPUState *cpu)
{
    gte_k_168002E(cpu);
    V0 = gte_rd_data_i(cpu, 7);
    return volta(cpu);
}

int ps2_psyq_ReadSZfifo3(CPUState *cpu)
{
    WR(A0, gte_rd_data_i(cpu, 17));
    WR(A1, gte_rd_data_i(cpu, 18));
    WR(A2, gte_rd_data_i(cpu, 19));
    return volta(cpu);
}

int ps2_psyq_SetVertexTri(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    return volta(cpu);
}

int ps2_psyq_ReadSZfifo4(CPUState *cpu)
{
    WR(A0, gte_rd_data_i(cpu, 16));
    WR(A1, gte_rd_data_i(cpu, 17));
    WR(A2, gte_rd_data_i(cpu, 18));
    WR(A3, gte_rd_data_i(cpu, 19));
    return volta(cpu);
}

int ps2_psyq_NormalColorCol(CPUState *cpu)
{
    um_vetor(cpu, A0);
    gte_wr_data_i(cpu, 6, RD(A1));
    gte_k_108041B(cpu);
    WR(A2, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_AverageZ3(CPUState *cpu)
{
    gte_wr_data_i(cpu, 17, A0);
    gte_wr_data_i(cpu, 18, A1);
    gte_wr_data_i(cpu, 19, A2);
    gte_k_158002D(cpu);
    V0 = gte_rd_data_i(cpu, 7);
    return volta(cpu);
}

int ps2_psyq_LocalLight(CPUState *cpu)
{
    um_vetor(cpu, A0);
    gte_k_4A6412(cpu);
    WR(A1, gte_rd_data_i(cpu, 9));
    WR(A1 + 4u, gte_rd_data_i(cpu, 10));
    WR(A1 + 8u, gte_rd_data_i(cpu, 11));
    return volta(cpu);
}

int ps2_psyq_NormalColorDpq(CPUState *cpu)
{
    um_vetor(cpu, A0);
    gte_wr_data_i(cpu, 6, RD(A1));
    gte_wr_data_i(cpu, 8, A2);
    gte_execute(cpu, 0xE80413u);
    WR(A3, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_ColorCol(CPUState *cpu)
{
    gte_wr_data_i(cpu, 9, RD(A0));
    gte_wr_data_i(cpu, 10, RD(A0 + 4u));
    gte_wr_data_i(cpu, 11, RD(A0 + 8u));
    gte_wr_data_i(cpu, 6, RD(A1));
    gte_k_138041C(cpu);
    WR(A2, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_ColorDpq(CPUState *cpu)
{
    gte_wr_data_i(cpu, 9, RD(A0));
    gte_wr_data_i(cpu, 10, RD(A0 + 4u));
    gte_wr_data_i(cpu, 11, RD(A0 + 8u));
    gte_wr_data_i(cpu, 6, RD(A1));
    gte_wr_data_i(cpu, 8, A2);
    gte_execute(cpu, 0x1280414u);
    WR(A3, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_Square0(CPUState *cpu)
{
    gte_wr_data_i(cpu, 9, RD(A0));
    gte_wr_data_i(cpu, 10, RD(A0 + 4u));
    gte_wr_data_i(cpu, 11, RD(A0 + 8u));
    gte_k_A00428(cpu);
    WR(A1, gte_rd_data_i(cpu, 25));
    WR(A1 + 4u, gte_rd_data_i(cpu, 26));
    WR(A1 + 8u, gte_rd_data_i(cpu, 27));
    V0 = A1;
    return volta(cpu);
}

int ps2_psyq_AverageZ4(CPUState *cpu)
{
    gte_wr_data_i(cpu, 16, A0);
    gte_wr_data_i(cpu, 17, A1);
    gte_wr_data_i(cpu, 18, A2);
    gte_wr_data_i(cpu, 19, A3);
    gte_k_168002E(cpu);
    V0 = gte_rd_data_i(cpu, 7);
    return volta(cpu);
}

int ps2_psyq_RotTransSV(CPUState *cpu)
{
    um_vetor(cpu, A0);
    gte_k_480012(cpu);
    V0 = gte_rd_data_i(cpu, 9);
    V1 = gte_rd_data_i(cpu, 10);
    WR(A1 + 4u, gte_rd_data_i(cpu, 11));
    WRH(A1, V0);
    WRH(A1 + 2u, V1);
    V0 = gte_rd_ctrl_i(cpu, 31);
    WR(A2, V0);
    return volta(cpu);
}

int ps2_psyq_NormalColor3(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_execute(cpu, 0xD80420u);
    uint32_t t0 = RD(SP + 16u), t1 = RD(SP + 20u);
    WR(A3, gte_rd_data_i(cpu, 20));
    WR(t0, gte_rd_data_i(cpu, 21));
    WR(t1, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_RotAverageNclip3_nom(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_k_280030(cpu);
    V0 = gte_rd_ctrl_i(cpu, 31);
    gte_k_158002D(cpu);
    gte_k_1400006(cpu);
    return volta(cpu);
}

int ps2_psyq_RotTransPers3(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_k_280030(cpu);
    uint32_t t0 = RD(SP + 16u), t1 = RD(SP + 20u), t2 = RD(SP + 24u), t3 = RD(SP + 28u);
    WR(A3, gte_rd_data_i(cpu, 12));
    WR(t0, gte_rd_data_i(cpu, 13));
    WR(t1, gte_rd_data_i(cpu, 14));
    WR(t2, gte_rd_data_i(cpu, 8));
    V1 = gte_rd_ctrl_i(cpu, 31);
    V0 = gte_rd_data_i(cpu, 19);
    WR(t3, V1);
    V0 = (uint32_t)((int32_t)V0 >> 2);
    return volta(cpu);
}

int ps2_psyq_RotAverage3(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_k_280030(cpu);
    uint32_t t0 = RD(SP + 16u), t1 = RD(SP + 20u), t2 = RD(SP + 24u), t3 = RD(SP + 28u);
    WR(A3, gte_rd_data_i(cpu, 12));
    WR(t0, gte_rd_data_i(cpu, 13));
    WR(t1, gte_rd_data_i(cpu, 14));
    t0 = gte_rd_ctrl_i(cpu, 31);
    WR(t2, gte_rd_data_i(cpu, 8));
    WR(t3, t0);
    gte_k_158002D(cpu);
    V0 = gte_rd_data_i(cpu, 7);
    return volta(cpu);
}

int ps2_psyq_SetDrawStp(CPUState *cpu)
{
    WRB(A0 + 3u, 2);
    if (A1 != 0u) V0 = 0xE6000001u;
    else V0 = 0xE6000000u;
    WR(A0 + 4u, V0);
    WR(A0 + 8u, 0u);
    return volta(cpu);
}

int ps2_psyq_SetPriority(CPUState *cpu)
{
    WRB(A0 + 3u, 2);
    if (A1 != 0u) V0 = 0xE6000002u;
    else V0 = 0xE6000000u;
    if (A2 != 0u) V0 |= 1u;
    WR(A0 + 4u, V0);
    WR(A0 + 8u, 0u);
    return volta(cpu);
}

int ps2_psyq_SetDefDispEnv(CPUState *cpu)
{
    uint32_t sp = SP + 16u;
    WRH(A0, A1);
    WRH(A0 + 2u, A2);
    WRH(A0 + 4u, A3);
    WRH(A0 + 8u, 0u);
    WRH(A0 + 10u, 0u);
    WRH(A0 + 12u, 0u);
    WRH(A0 + 14u, 0u);
    WRB(A0 + 17u, 0);
    WRB(A0 + 16u, 0);
    WRB(A0 + 19u, 0);
    WRB(A0 + 18u, 0);
    WRH(A0 + 6u, RD(sp));
    V0 = A0;
    return volta(cpu);
}

int ps2_psyq_NormalColorCol3(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_wr_data_i(cpu, 6, RD(A3));
    gte_k_118043F(cpu);
    WR(RD(SP + 16u), gte_rd_data_i(cpu, 20));
    WR(RD(SP + 20u), gte_rd_data_i(cpu, 21));
    WR(RD(SP + 24u), gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_RotAverage4(CPUState *cpu)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_k_280030(cpu);
    WR(RD(SP + 16u), gte_rd_data_i(cpu, 12));
    WR(RD(SP + 20u), gte_rd_data_i(cpu, 13));
    WR(RD(SP + 24u), gte_rd_data_i(cpu, 14));
    V1 = gte_rd_ctrl_i(cpu, 31);
    um_vetor(cpu, A3);
    gte_k_180001(cpu);
    WR(RD(SP + 28u), gte_rd_data_i(cpu, 14));
    V0 = gte_rd_ctrl_i(cpu, 31);
    WR(RD(SP + 32u), gte_rd_data_i(cpu, 8));
    V0 |= V1;
    WR(RD(SP + 36u), V0);
    gte_k_168002E(cpu);
    V0 = gte_rd_data_i(cpu, 7);
    return volta(cpu);
}

int ps2_psyq_MulRotMatrix0(CPUState *cpu) { return mul_para(cpu, A0, A1); }

int ps2_psyq_SetMulMatrix(CPUState *cpu) { rot5(cpu, A0); mul_para_gte(cpu, A1); V0 = A0; return volta(cpu); }

/* kit 0.62: rascunhos do ornith-1.5:9b e do mimo-v2.6:9b (Ollama), lidos contra o MIPS */
int ps2_psyq_SetDrawTPage(CPUState *cpu)
{
    uint32_t v1, v0;       /* a0 = primitiva, a1 = dfe, a2 = dtd, a3 = tpage */
    WRB(A0 + 3, 1);
    v1 = 0xE1000000u;
    if (A2 != 0u) v1 |= 0x200u;
    v0 = A3 & 0x9ffu;
    if (A1 != 0u) v0 |= 0x400u;
    V0 = v0 | v1;
    WR(A0 + 4, V0);
    return volta(cpu);
}

int ps2_psyq_ReadGeomOffset(CPUState *cpu)
{
    uint32_t a = (uint32_t)((int32_t)gte_rd_ctrl_i(cpu, 24) >> 16);
    uint32_t b = (uint32_t)((int32_t)gte_rd_ctrl_i(cpu, 25) >> 16);
    WR(A0, a);
    WR(A1, b);
    return volta(cpu);
}

int ps2_psyq_NormalColorDpq3(CPUState *cpu)
{
    uint32_t a, b, c;
    tres_vetores(cpu, A0, A1, A2);
    gte_wr_data_i(cpu, 6, RD(A3));
    gte_wr_data_i(cpu, 8, RD(SP + 16));
    gte_execute(cpu, 0xf80416u);
    a = RD(SP + 20);
    b = RD(SP + 24u);
    c = RD(SP + 28u);
    WR(a, gte_rd_data_i(cpu, 20));
    WR(b, gte_rd_data_i(cpu, 21));
    WR(c, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

int ps2_psyq_RotColorDpq(CPUState *cpu)
{
    um_vetor(cpu, A0);
    gte_k_180001(cpu);
    uint32_t t0 = RD(SP + 20u);      /* antes de gravar em a3, como a original */
    V0 = gte_rd_ctrl_i(cpu, 31);
    WR(A3, gte_rd_data_i(cpu, 14));
    WR(t0, V0);
    um_vetor(cpu, A1);
    gte_wr_data_i(cpu, 6, RD(A2));
    gte_execute(cpu, 0xe80413u);
    V0 = gte_rd_data_i(cpu, 19);
    WR(RD(SP + 16), gte_rd_data_i(cpu, 22));
    V0 = (uint32_t)((int32_t)V0 >> 2);
    return volta(cpu);
}

int ps2_psyq_ApplyMatrixSV(CPUState *cpu)
{
    rot5(cpu, A0);
    um_vetor(cpu, A1);
    gte_k_486012(cpu);
    uint32_t t0 = gte_rd_data_i(cpu, 9);
    uint32_t t1 = gte_rd_data_i(cpu, 10);
    uint32_t t2 = gte_rd_data_i(cpu, 11);
    WRH(A2, t0);
    WRH(A2 + 2, t1);
    WRH(A2 + 4, t2);
    V0 = A2;
    return volta(cpu);
}

int ps2_psyq_SetMulRotMatrix(CPUState *cpu) { mul_para_gte(cpu, A0); V0 = A0; return volta(cpu); }

/* kit 0.63: rascunhos do qwen3.5:9b (Ollama), lidos contra o MIPS; o bcopy usa o copiar() do memcpy */
int ps2_psyq_bcopy(CPUState *cpu)       /* bcopy(s, d, n): origem primeiro; devolve s, 0 se s nulo */
{
    uint32_t s = A0;
    int32_t n = (int32_t)A2;
    if (s != 0u && n > 0) copiar(A1, s, (uint32_t)n);
    V0 = s;
    return volta(cpu);
}

int ps2_psyq_MulRotMatrix(CPUState *cpu)  { return mul_para(cpu, A0, A0); }   /* saída em cima da entrada */

/* ---- kit 0.64: rascunhos do qwen4 (IA local), lidos contra o MIPS e reescritos mais curtos onde dava. ---- */

/* Endereço que a original monta com lui + lw/addiu (palavras i e j da função): cada jogo tem o seu, como no ClearOTag. */
static uint32_t fixo(uint32_t i, uint32_t j)
{
    return hi_lo(RD(ps2_psyq_ende + 4u * i), RD(ps2_psyq_ende + 4u * j));
}

int ps2_psyq_memchr(CPUState *cpu)      /* 0 se a nulo, n <= 0 ou não achou */
{
    uint32_t a = A0, i;
    int32_t n = (int32_t)A2;
    V0 = 0u;
    if (a != 0u)
        for (i = 0; n > 0 && i < (uint32_t)n; i++)
            if (ps2_fast_read_byte(a + i) == (A1 & 0xFFu)) { V0 = a + i; break; }
    return volta(cpu);
}

int ps2_psyq_memmove(CPUState *cpu)     /* copiando para a frente (d < s) devolve d + n, não d: é assim na original */
{
    uint32_t d = A0, s = A1, n = A2;
    V0 = d;
    if ((int32_t)n <= 0) return volta(cpu);
    if (d < s) {
        copiar(d, s, n);
        V0 = d + n;
    } else if (faixa_ram(d, n) && faixa_ram(s, n)) {
        memmove(&g_ps1_ram[d & PS2_RAM_MASK], &g_ps1_ram[s & PS2_RAM_MASK], n);
        ps2_cod_marcar_faixa(d, n);
    } else {
        while (n--) ps2_fast_write_byte(d + n, ps2_fast_read_byte(s + n));
    }
    return volta(cpu);
}

int ps2_psyq_strncpy(CPUState *cpu)     /* completa com zeros até n; 0 se d ou s nulo */
{
    uint32_t d = A0, s = A1, i;
    int32_t n = (int32_t)A2;
    uint8_t c = 1u;
    if (d == 0u || s == 0u) { V0 = 0u; return volta(cpu); }
    for (i = 0; n > 0 && i < (uint32_t)n; i++) {
        if (c) c = ps2_fast_read_byte(s + i);
        ps2_fast_write_byte(d + i, c);
    }
    V0 = d;
    return volta(cpu);
}

int ps2_psyq_MargePrim(CPUState *cpu)   /* junta p1 em p0; -1 se passar do limite */
{
    uint32_t n = ps2_fast_read_byte(A0 + 3u) + ps2_fast_read_byte(A1 + 3u) + 1u, k;
    if (n < (RD(ps2_psyq_ende + 20u) & 0xFFFFu)) {          /* slti da original: 17 no Tekken 3 e no Crash 2; 33 no SOTN e no Crash 1 */
        WRB(A0 + 3u, n);
        for (k = 8u; k < 13u; k++)                          /* sw zero,0(a1): a do SOTN não tem */
            if (RD(ps2_psyq_ende + 4u * k) == 0xACA00000u) WR(A1, 0u);
        V0 = 0u;
    } else {
        V0 = 0xFFFFFFFFu;
    }
    return volta(cpu);
}

int ps2_psyq_SetDrawMove(CPUState *cpu)     /* (DR_MOVE *p, RECT *r, int x, int y); retângulo vazio: tamanho 0 */
{
    uint32_t p = A0, r = A1, xy;
    uint32_t n = RDH(r + 4u) != 0u && RDH(r + 6u) != 0u ? 5u : 0u;
    WR(p + 4u, 0x01000000u);
    WR(p + 8u, 0x80000000u);
    WRB(p + 3u, n);
    xy = RD(r);
    WR(p + 16u, (A3 << 16) | (A2 & 0xFFFFu));
    WR(p + 12u, xy);
    V0 = RD(r + 4u);
    WR(p + 20u, V0);
    return volta(cpu);
}

int ps2_psyq_GetDrawEnv(CPUState *cpu)      /* copia o DRAWENV atual (92 bytes) */
{
    uint32_t e = fixo(2u, 3u), i, j, w[4];
    for (i = 0; i < 23u; i += 4u) {         /* lê 4 palavras e grava 4, como a original (as últimas são 3) */
        uint32_t n = i < 20u ? 4u : 3u;
        for (j = 0; j < n; j++) w[j] = RD(e + 4u * (i + j));
        for (j = 0; j < n; j++) WR(A0 + 4u * (i + j), w[j]);
    }
    V0 = A0;
    return volta(cpu);
}

/* comando E5h: a variável fixa diz se a GPU é a de campos de 12 bits; a que começa com andi a1,a1,0x7ff só conhece 11 */
int ps2_psyq_get_ofs(CPUState *cpu)
{
    if (RD(ps2_psyq_ende) != 0x30A507FFu && RD(fixo(0u, 1u))) V0 = 0xE5000000u | (A1 & 0xFFFu) << 12 | (A0 & 0xFFFu);
    else V0 = 0xE5000000u | (A1 & 0x7FFu) << 11 | (A0 & 0x7FFu);
    return volta(cpu);
}

int ps2_psyq_get_tw(CPUState *cpu)      /* janela de textura (E2h); a original deixa os 4 campos na pilha */
{
    uint32_t r = A0, sp = SP - 16u, x, y, w, h;
    V0 = 0u;
    if (r != 0u) {
        x = ps2_fast_read_byte(r) >> 3;
        WR(sp, x);
        w = ((0u - RDH(r + 4u)) & 0xFFu) >> 3;
        WR(sp + 8u, w);
        y = ps2_fast_read_byte(r + 2u) >> 3;
        WR(sp + 4u, y);
        h = ((0u - RDH(r + 6u)) & 0xFFu) >> 3;
        WR(sp + 12u, h);
        V0 = 0xE2000000u | y << 15 | x << 10 | h << 5 | w;
    }
    return volta(cpu);
}

/* produto de 32 bits (mult/multu + mflo) e >> 12 com sinal */
static inline uint32_t mul12(uint32_t a, uint32_t b) { return (uint32_t)((int32_t)(a * b) >> 12); }

int ps2_psyq_gte_scale_matrix(CPUState *cpu)    /* coluna k da matriz x a1/a2/a3 (16 bits); v0 = 1 se mudou alguma */
{
    uint32_t m = A0, k, i, v[3];
    const uint32_t f[3] = { SX16(A1), SX16(A2), SX16(A3) };
    V0 = 0u;
    for (k = 0; k < 3u; k++) {
        if (f[k] == 4096u) continue;
        for (i = 0; i < 3u; i++) v[i] = mul12(SX16(RDH(m + 2u * k + 6u * i)), f[k]);
        for (i = 0; i < 3u; i++) WRH(m + 2u * k + 6u * i, v[i]);
        V0 = 1u;
    }
    return volta(cpu);
}

int ps2_psyq_ScaleMatrixL(CPUState *cpu)        /* linha k da matriz x v[k]; a palavra 4 sai com 32 bits */
{
    static const uint8_t lin[8] = { 0, 0, 0, 1, 1, 1, 2, 2 };
    uint32_t m = A0, f[3], i, w = RD(m), prox;
    for (i = 0; i < 3u; i++) f[i] = RD(A1 + 4u * i);
    for (i = 0; i < 4u; i++) {
        prox = RD(m + 4u * (i + 1u));           /* a original lê a palavra seguinte antes de gravar esta */
        WR(m + 4u * i, (mul12(SX16(w), f[lin[2u * i]]) & 0xFFFFu) | mul12(SX16(w >> 16), f[lin[2u * i + 1u]]) << 16);
        w = prox;
    }
    WR(m + 16u, mul12(SX16(w), f[2]));
    V0 = m;
    return volta(cpu);
}

/* gira as linhas p e q (deslocamentos em bytes) da matriz a1; tabela do jogo: seno na metade baixa, cosseno na alta;
 * inv troca o sinal do seno (a RotMatrixY gira ao contrário) */
static int girar(CPUState *cpu, uint32_t p, uint32_t q, uint32_t inv)
{
    uint32_t m = A1, neg = A0 >> 31, i, a[3], b[3];
    uint32_t t = RD(fixo(8u, 10u) + 4u * ((neg ? 0u - A0 : A0) & 0xFFFu));
    uint32_t s = neg != inv ? 0u - SX16(t) : SX16(t), c = SX16(t >> 16);
    for (i = 0; i < 3u; i++) { a[i] = SX16(RDH(m + p + 2u * i)); b[i] = SX16(RDH(m + q + 2u * i)); }
    for (i = 0; i < 3u; i++) {
        WRH(m + p + 2u * i, (uint32_t)((int32_t)(c * a[i] - s * b[i]) >> 12));
        WRH(m + q + 2u * i, (uint32_t)((int32_t)(s * a[i] + c * b[i]) >> 12));
    }
    V0 = m;
    return volta(cpu);
}

int ps2_psyq_RotMatrixX(CPUState *cpu) { return girar(cpu, 6u, 12u, 0u); }
int ps2_psyq_RotMatrixZ(CPUState *cpu) { return girar(cpu, 0u, 6u, 0u); }

int ps2_psyq_RotTransPersN(CPUState *cpu)       /* (v, sxy, sz, p, flag, n); roda ao menos uma vez, como a original */
{
    uint32_t v = A0, sxy = A1, sz = A2, p = A3, flag = RD(SP + 16u), i = 0u;
    uint32_t n = RD(SP + 20u);
    do {
        um_vetor(cpu, v + 8u * i);
        gte_k_180001(cpu);                       /* RTPS */
        WR(sxy + 4u * i, gte_rd_data_i(cpu, 14));
        WRH(sz + 2u * i, gte_rd_data_i(cpu, 19));
        WRH(p + 2u * i, gte_rd_data_i(cpu, 8));
        WRH(flag + 2u * i, gte_rd_ctrl_i(cpu, 31) >> 12);
        i++;
    } while ((int32_t)--n > 0);
    return volta(cpu);
}

/* ---- kit 0.65: conferidas com o MIPS; onde há tabela ou variável do jogo, o endereço sai da própria original (fixo). ---- */

int ps2_psyq_SetIR0(CPUState *cpu) { gte_wr_data_i(cpu, 8, A0); return volta(cpu); }
int ps2_psyq_SetData32(CPUState *cpu) { gte_wr_data_i(cpu, 30, A0); return volta(cpu); }
int ps2_psyq_SetDQA(CPUState *cpu) { gte_wr_ctrl_i(cpu, 27, A0); return volta(cpu); }
int ps2_psyq_SetDQB(CPUState *cpu) { gte_wr_ctrl_i(cpu, 28, A0); return volta(cpu); }

int ps2_psyq_NormalClipS(CPUState *cpu)
{
    gte_k_1400006(cpu);                           /* NCLIP com o que já está na fila de telas */
    V0 = gte_rd_data_i(cpu, 24);
    return volta(cpu);
}

/* tabela de tipos do jogo: bit 1 = minúscula, bit 0 = maiúscula; o resultado volta como char com sinal */
static int trocar_caixa(CPUState *cpu, uint32_t bit, uint32_t soma)
{
    uint32_t c = A0;
    if (ps2_fast_read_byte(fixo(2u, 4u) + (c & 0xFFu)) & bit) c += soma;
    V0 = (uint32_t)(int32_t)(int8_t)c;
    return volta(cpu);
}

int ps2_psyq_toupper(CPUState *cpu) { return trocar_caixa(cpu, 2u, 0u - 32u); }
int ps2_psyq_tolower(CPUState *cpu) { return trocar_caixa(cpu, 1u, 32u); }

int ps2_psyq_mem2mem(CPUState *cpu)     /* (d, s, palavras): sempre para a frente */
{
    uint32_t d = A0, s = A1, n = A2, i;
    for (i = 0; i < n; i++) WR(d + 4u * i, RD(s + 4u * i));
    if (n != 0u) V0 = 0u;
    return volta(cpu);
}

static int copiar_cd(CPUState *cpu, uint32_t n)     /* s nulo: só zera o primeiro byte; v0 fica como estava */
{
    uint32_t d = A0, s = A1, i;
    if (d != 0u && s == 0u) WRB(d, 0u);
    if (d != 0u && s != 0u) {
        for (i = 0; i < n; i++) WRB(d + i, ps2_fast_read_byte(s + i));
        V0 = 0u;
    }
    return volta(cpu);
}

int ps2_psyq_parcpy(CPUState *cpu) { return copiar_cd(cpu, 4u); }
int ps2_psyq_rescpy(CPUState *cpu) { return copiar_cd(cpu, 8u); }

static inline uint32_t de_bcd(uint32_t b) { return (b >> 4) * 10u + (b & 15u); }
static inline uint32_t em_bcd(int32_t n) { return (uint32_t)(n / 10 * 16 + n % 10); }

int ps2_psyq_CdPosToInt(CPUState *cpu)  /* minuto:segundo:quadro em BCD -> setor (75 por segundo, menos os 2 s do começo) */
{
    uint32_t m = de_bcd(ps2_fast_read_byte(A0)), s = de_bcd(ps2_fast_read_byte(A0 + 1u)), q = de_bcd(ps2_fast_read_byte(A0 + 2u));
    V0 = (m * 60u + s) * 75u + q - 150u;
    return volta(cpu);
}

int ps2_psyq_CdIntToPos(CPUState *cpu)
{
    int32_t n = (int32_t)(A0 + 150u), s = n / 75;
    uint32_t p = A1;
    WRB(p + 2u, em_bcd(n % 75));
    WRB(p + 1u, em_bcd(s % 60));
    WRB(p, em_bcd(s / 60));
    V0 = p;
    return volta(cpu);
}

int ps2_psyq_SetDrawLoad(CPUState *cpu)     /* (p, RECT): imagem até 12 palavras vai junto na primitiva; maior, tamanho 0 */
{
    uint32_t p = A0, r = A1, n = SX16(RDH(r + 4u)) * SX16(RDH(r + 6u)) + 1u;
    n = (uint32_t)((int32_t)(n + (n >> 31)) >> 1);          /* pontos de 16 bits -> palavras */
    n = n < 13u ? n + 4u : 0u;
    WRB(p + 3u, n);
    WR(p + 4u, 0xA0000000u);
    WR(p + 8u, RD(r));
    WR(p + 12u, RD(r + 4u));
    V0 = p + 4u * n;
    WR(V0, 0x01000000u);
    return volta(cpu);
}

int ps2_psyq_SetDrawMode(CPUState *cpu)     /* (p, dfe, dtd, tpage, RECT da janela de textura ou nulo) */
{
    uint32_t p = A0, tw = RD(SP + 16u), w;
    WRB(p + 3u, 2u);
    V0 = 0xE1000000u | (A2 ? 0x200u : 0u) | (A3 & 0x9FFu) | (A1 ? 0x400u : 0u);
    WR(p + 4u, V0);
    if (tw == 0u) { WR(p + 8u, 0u); return volta(cpu); }
    w = 0xE2000000u | (uint32_t)(ps2_fast_read_byte(tw + 2u) >> 3) << 15 | (uint32_t)(ps2_fast_read_byte(tw) >> 3) << 10;
    w |= ((0u - RDH(tw + 6u)) & 0xF8u) << 2;
    V0 = ((0u - RDH(tw + 4u)) & 0xFFu) >> 3;
    WR(p + 8u, w | V0);
    return volta(cpu);
}

int ps2_psyq_get_mode(CPUState *cpu)        /* comando E1h; a versão do SOTN olha antes se a GPU é a nova */
{
    uint32_t nova = 0u, comum = 1u;
    if ((RD(ps2_psyq_ende) >> 26) == 0x0Fu) { nova = RD(fixo(0u, 1u)); comum = 0u; }
    if (nova) V0 = 0xE1000000u | (A1 ? 0x800u : 0u) | (A2 & 0x27FFu) | (A0 ? 0x1000u : 0u);
    else V0 = 0xE1000000u | (A1 ? 0x200u : 0u) | (A2 & (comum ? 0x9FFu : 0x1FFu)) | (A0 ? 0x400u : 0u);
    return volta(cpu);
}

/* limite de 16 bits guardado pelo jogo (largura ou altura da VRAM) */
static uint32_t limitar(uint32_t v, uint32_t lim)
{
    int32_t x = (int16_t)v, m = (int32_t)SX16(RDH(lim)) - 1;
    return x < 0 ? 0u : x > m ? (uint32_t)RDH(lim) - 1u : v;
}

static int canto(CPUState *cpu, uint32_t cmd)
{
    if (RD(ps2_psyq_ende) == 0x00041400u) {     /* sll v0,a0,16: Tekken 3, Crash 3, Yu-Gi-Oh. O comando também sai
                                                 * da original: o rg_psyq chama as duas de get_ce em alguns jogos */
        uint32_t x = limitar(A0, fixo(4u, 5u)), y = limitar(A1, fixo(19u, 20u));
        V0 = RD(ps2_psyq_ende + 4u * 34u) << 16 | (y & 0x3FFu) << 10 | (x & 0x3FFu);
    } else {                                    /* SOTN: a variável fixa diz se a GPU é a de campos de 12 bits */
        int32_t x = (int16_t)A0, y = (int16_t)A1;
        uint32_t nova = RD(fixo(16u, 17u));
        int32_t ymax = nova ? 1023 : 511;
        x = x < 0 ? 0 : x > 1023 ? 1023 : x;
        y = y < 0 ? 0 : y > ymax ? ymax : y;
        V0 = cmd | (uint32_t)x | (uint32_t)y << (nova ? 12 : 10);
    }
    return volta(cpu);
}

int ps2_psyq_get_cs(CPUState *cpu) { return canto(cpu, 0xE3000000u); }
int ps2_psyq_get_ce(CPUState *cpu) { return canto(cpu, 0xE4000000u); }

int ps2_psyq_gte_read_lc(CPUState *cpu)     /* matriz de cor de luz da LIBGS: 32 bytes, em grupos de 3, 3 e 2 palavras */
{
    uint32_t e = fixo(0u, 1u), d = A0, i, j, w[3];
    for (i = 0; i < 8u; i += 3u) {
        uint32_t n = i < 6u ? 3u : 2u;
        for (j = 0; j < n; j++) w[j] = RD(e + 4u * (i + j));
        for (j = 0; j < n; j++) WR(d + 4u * (i + j), w[j]);
    }
    V0 = w[0];
    return volta(cpu);
}

int ps2_psyq_ColorMatCol(CPUState *cpu)     /* (normal, cor, saída, expoente do brilho) */
{
    uint32_t n = A3;
    um_vetor(cpu, A0);
    gte_k_4A6412(cpu);
    do gte_k_A80428(cpu); while ((int32_t)--n > 0);       /* ao menos uma vez */
    gte_wr_data_i(cpu, 6, RD(A1));
    gte_k_138041C(cpu);
    WR(A2, gte_rd_data_i(cpu, 22));
    return volta(cpu);
}

/* RTPS do 4º vetor (a3) depois do RTPT: sxy, p e o flag dos dois juntos */
static void quarto_vetor(CPUState *cpu, uint32_t sxy, uint32_t p, uint32_t flag, uint32_t flag3)
{
    um_vetor(cpu, A3);
    gte_k_180001(cpu);
    WR(sxy, gte_rd_data_i(cpu, 14));
    WR(p, gte_rd_data_i(cpu, 8));
    WR(flag, gte_rd_ctrl_i(cpu, 31) | flag3);
}

int ps2_psyq_RotTransPers4(CPUState *cpu)
{
    uint32_t flag3;
    tres_vetores(cpu, A0, A1, A2);
    gte_k_280030(cpu);
    tres_telas(cpu, RD(SP + 16u), RD(SP + 20u), RD(SP + 24u));
    flag3 = gte_rd_ctrl_i(cpu, 31);
    quarto_vetor(cpu, RD(SP + 28u), RD(SP + 32u), RD(SP + 36u), flag3);
    V0 = (uint32_t)((int32_t)gte_rd_data_i(cpu, 19) >> 2);
    return volta(cpu);
}

/* RTPT + NCLIP das RotAverageNclip*: grava o flag; v0 = área. Devolve 0 se o triângulo está de costas (nada mais é gravado). */
static int de_frente(CPUState *cpu, uint32_t flag)
{
    tres_vetores(cpu, A0, A1, A2);
    gte_k_280030(cpu);
    WR(flag, gte_rd_ctrl_i(cpu, 31));
    gte_k_1400006(cpu);
    V0 = gte_rd_data_i(cpu, 24);
    return (int32_t)V0 > 0;
}

int ps2_psyq_RotAverageNclip3(CPUState *cpu)
{
    if (!de_frente(cpu, RD(SP + 32u))) return volta(cpu);
    tres_telas(cpu, A3, RD(SP + 16u), RD(SP + 20u));
    WR(RD(SP + 24u), gte_rd_data_i(cpu, 8));
    gte_k_158002D(cpu);                           /* AVSZ3 */
    WR(RD(SP + 28u), gte_rd_data_i(cpu, 7));
    return volta(cpu);
}

int ps2_psyq_RotAverageNclip4(CPUState *cpu)
{
    uint32_t flag3;
    if (!de_frente(cpu, RD(SP + 40u))) return volta(cpu);
    flag3 = RD(RD(SP + 40u));                               /* o NCLIP zerou o registrador */
    tres_telas(cpu, RD(SP + 16u), RD(SP + 20u), RD(SP + 24u));
    quarto_vetor(cpu, RD(SP + 28u), RD(SP + 32u), RD(SP + 40u), flag3);
    gte_k_168002E(cpu);                           /* AVSZ4 */
    WR(RD(SP + 36u), gte_rd_data_i(cpu, 7));
    return volta(cpu);
}

int ps2_psyq_RotAverageNclipColorCol3(CPUState *cpu)    /* (v0-v2, n0-n2, cor, sxy0-2, rgb0-2, otz, flag) */
{
    if (!de_frente(cpu, RD(SP + 56u))) {
        gte_wr_data_i(cpu, 0, RD(A3));                     /* slot de atraso do desvio: roda também de costas */
        return volta(cpu);
    }
    tres_vetores(cpu, A3, RD(SP + 16u), RD(SP + 20u));
    gte_wr_data_i(cpu, 6, RD(RD(SP + 24u)));
    gte_k_118043F(cpu);                           /* NCCT */
    tres_telas(cpu, RD(SP + 28u), RD(SP + 32u), RD(SP + 36u));
    WR(RD(SP + 40u), gte_rd_data_i(cpu, 20));
    WR(RD(SP + 44u), gte_rd_data_i(cpu, 21));
    WR(RD(SP + 48u), gte_rd_data_i(cpu, 22));
    gte_k_158002D(cpu);
    WR(RD(SP + 52u), gte_rd_data_i(cpu, 7));
    return volta(cpu);
}

/* matriz de rotação da GTE x vetor de 32 bits: parte alta (>> 15) e baixa em separado, com o sinal de cada número */
static int girar_longo(CPUState *cpu, uint32_t v, uint32_t d)
{
    uint32_t hi[3], lo[3], i;
    for (i = 0; i < 3u; i++) {
        uint32_t x = RD(v + 4u * i), neg = x >> 31, a = neg ? 0u - x : x;
        hi[i] = (uint32_t)((int32_t)a >> 15);
        lo[i] = a & 0x7FFFu;
        if (neg) { hi[i] = 0u - hi[i]; lo[i] = 0u - lo[i]; }
    }
    por_ir(cpu, hi[0], hi[1], hi[2]);
    gte_k_41E012(cpu);
    ler_mac(cpu, hi);
    por_ir(cpu, lo[0], lo[1], lo[2]);
    gte_k_49E012(cpu);
    ler_mac(cpu, lo);
    for (i = 0; i < 3u; i++) WR(d + 4u * i, lo[i] + (hi[i] << 3));
    V0 = d;
    return volta(cpu);
}

int ps2_psyq_ApplyRotMatrixLV(CPUState *cpu) { return girar_longo(cpu, A0, A1); }

int ps2_psyq_ApplyMatrixLV(CPUState *cpu)
{
    rot5(cpu, A0);
    return girar_longo(cpu, A1, A2);
}

/* linha l da matriz m x (x, y, z), em 32 bits; linha igual à da identidade devolve o próprio número */
static uint32_t linha(CPUState *cpu, uint32_t m, uint32_t l, uint32_t x, uint32_t y, uint32_t z, uint32_t v0_ident)
{
    uint32_t a = SX16(RDH(m + 6u * l)), b = SX16(RDH(m + 6u * l + 2u)), c = SX16(RDH(m + 6u * l + 4u));
    if (a == (l == 0u ? 4096u : 0u) && b == (l == 1u ? 4096u : 0u) && c == (l == 2u ? 4096u : 0u)) {
        V0 = v0_ident;
        return l == 0u ? x : l == 1u ? y : z;
    }
    return V0 = (uint32_t)((int32_t)(a * x + b * y + c * z) >> 12);
}

int ps2_psyq_gte_apply_matrixl(CPUState *cpu)       /* (m, x, y, z, &x, &y, &z) */
{
    uint32_t l;
    for (l = 0; l < 3u; l++) WR(RD(SP + 16u + 4u * l), linha(cpu, A0, l, A1, A2, A3, 4096u));
    return volta(cpu);
}

int ps2_psyq_gte_apply_matrixll(CPUState *cpu)      /* (m, v, saída): relê v a cada linha, como a original (saída = v) */
{
    uint32_t l, z;
    for (l = 0; l < 3u; l++) {
        z = RD(A1 + 8u);
        WR(A2 + 4u * l, linha(cpu, A0, l, RD(A1), RD(A1 + 4u), z, z));
    }
    return volta(cpu);
}

int ps2_psyq_CompMatrix(CPUState *cpu)      /* saída = a0 x a1, com a translação */
{
    uint32_t m = A0, n = A1, d = A2, r[5], t[3], i;
    rot5(cpu, m);
    mul_colunas(cpu, n, r);
    WR(d, r[0]); WR(d + 12u, r[3]); WR(d + 16u, r[4]);      /* antes de ler a translação, como a original */
    gte_wr_data_i(cpu, 0, RDH(n + 20u) | RD(n + 24u) << 16);
    gte_wr_data_i(cpu, 1, RD(n + 28u));
    gte_k_486012(cpu);
    WR(d + 4u, r[1]); WR(d + 8u, r[2]);
    for (i = 0; i < 3u; i++) t[i] = RD(m + 20u + 4u * i);
    WR(d + 20u, gte_rd_data_i(cpu, 25) + t[0]);
    WR(d + 24u, gte_rd_data_i(cpu, 26) + t[1]);
    WR(d + 28u, gte_rd_data_i(cpu, 27) + t[2]);
    V0 = d;
    return volta(cpu);
}

int ps2_psyq_gteMIMefunc(CPUState *cpu)     /* (vértices, diferenças, n, peso): soma diferença x peso; n >= 1 */
{
    uint32_t d = A0, s = A1, fim = A1 + 8u * A2, i, v[3], ir[3], w;
    gte_wr_data_i(cpu, 8, A3);
    do {
        w = RD(s);
        gte_wr_data_i(cpu, 9, w & 0xFFFFu);
        gte_wr_data_i(cpu, 10, SX16(w >> 16));
        gte_wr_data_i(cpu, 11, SX16(RDH(s + 4u)));
        gte_k_198003D(cpu);                       /* GPF */
        w = RD(d);
        v[0] = w & 0xFFFFu; v[1] = w >> 16; v[2] = RDH(d + 4u);
        ler_ir(cpu, ir);
        for (i = 0; i < 3u; i++) v[i] += ir[i];
        for (i = 0; i < 3u; i++) WRH(d + 2u * i, v[i]);
        d += 8u; s += 8u;
    } while (s != fim);
    V0 = v[0];
    return volta(cpu);
}

/* Raízes da LIBGTE: normaliza pelo contador de zeros da GTE e consulta a tabela do jogo (lui na palavra i, lh na i + 2).
 * *e = bits de sinal repetidos (1 a 32), arredondado para par; devolve 0 com os números 0 e -1 (contagem 32). */
static int raiz(CPUState *cpu, uint32_t i, uint32_t *e, uint32_t *t)
{
    uint32_t a = A0, n;
    gte_wr_data_i(cpu, 30, a);
    n = gte_rd_data_i(cpu, 31);
    if (n == 32u) return 0;
    *e = n & ~1u;
    a = *e >= 24u ? a << (*e - 24u) : (uint32_t)((int32_t)a >> (24u - *e));
    *t = SX16(RDH(fixo(i, i + 2u) + 2u * (a - 64u)));
    return 1;
}

int ps2_psyq_SquareRoot0(CPUState *cpu)
{
    uint32_t e, t;
    V0 = raiz(cpu, 23u, &e, &t) ? (t << ((31u - e) >> 1)) >> 12 : 0u;
    return volta(cpu);
}

int ps2_psyq_SquareRoot12(CPUState *cpu)    /* entrada e saída com 12 bits de fração */
{
    uint32_t e, t;
    if (!raiz(cpu, 23u, &e, &t)) V0 = 0u;
    else if (e <= 18u) V0 = t << ((19u - e) >> 1);
    else V0 = t >> ((e - 18u) >> 1);
    return volta(cpu);
}

int ps2_psyq_InvSquareRoot(CPUState *cpu)   /* (a, &mantissa, &expoente); devolve -1 se a é 0 ou -1 */
{
    uint32_t e, t;
    if (!raiz(cpu, 25u, &e, &t)) V0 = 0xFFFFFFFFu;
    else {
        WR(A2, (31u - e) >> 1);
        WR(A1, t);
        V0 = 1u;
    }
    return volta(cpu);
}

/* seno de 0..4095 (4096 = volta inteira) pela tabela de um quarto de volta */
static uint32_t seno(uint32_t tab, int32_t a)
{
    int32_t i = a < 1025 ? a : a < 2049 ? 2048 - a : a < 3073 ? a - 2048 : 4096 - a;
    uint32_t v = SX16(RDH(tab + 2u * (uint32_t)i));
    return a < 2049 ? v : 0u - v;
}

int ps2_psyq_sin_1(CPUState *cpu)
{
    V0 = seno(fixo(5u, 7u), (int32_t)A0);
    return volta(cpu);
}

int ps2_psyq_rcos(CPUState *cpu)
{
    uint32_t tab = fixo(11u, 13u), a = ((int32_t)A0 < 0 ? 0u - A0 : A0) & 0xFFFu, i;
    i = a <= 1024u ? 1024u - a : a <= 2048u ? a - 1024u : a < 3073u ? 3072u - a : a - 3072u;
    V0 = SX16(RDH(tab + 2u * i));
    if (a > 1024u && a < 3073u) V0 = 0u - V0;
    return volta(cpu);
}

/* arco tangente e seno/cosseno por CORDIC; as três sequências ficam na pilha, como na original */
static uint32_t cordic(uint32_t p, uint32_t passo, uint32_t n, uint32_t tab, uint32_t inv)
{
    uint32_t i, x, y, z, dx, dy;
    for (i = 0; i < n; i++, p += 4u) {
        x = RD(p); y = RD(p + passo); z = RD(p + 2u * passo);
        dx = (uint32_t)((int32_t)y >> i);
        dy = (uint32_t)((int32_t)x >> i);
        if ((inv ? z : ~y) >> 31) { x += dx; y -= dy; z += RD(tab + 4u * i); }
        else { x -= dx; y += dy; z -= RD(tab + 4u * i); }
        WR(p + 4u, x); WR(p + passo + 4u, y); WR(p + 2u * passo + 4u, z);
    }
    return p;
}

int ps2_psyq_catan(CPUState *cpu)
{
    uint32_t p = SP - 168u;
    WR(p, 4096u); WR(p + 56u, A0); WR(p + 112u, 0u);
    V0 = RD(cordic(p, 56u, 12u, fixo(3u, 4u), 0u) + 112u);
    return volta(cpu);
}

int ps2_psyq_csincos(CPUState *cpu)         /* (ângulo, &seno, &cosseno) */
{
    uint32_t p = SP - 96u, x, y, z;
    WR(p, 2487u); WR(p + 32u, 0u); WR(p + 64u, A0);
    p = cordic(p, 32u, 6u, fixo(3u, 4u), 1u);
    x = RD(p); y = RD(p + 32u); z = RD(p + 64u);
    WR(A2, x - mul12(z, y));
    V0 = y + mul12(z, x);
    WR(A1, V0);
    return volta(cpu);
}

int ps2_psyq_RotMatrixY(CPUState *cpu) { return girar(cpu, 0u, 12u, 1u); }

/* seno (s) e cosseno (c) dos ângulos x, y, z do SVECTOR a0 */
static void angulos(CPUState *cpu, uint32_t tab, uint32_t s[3], uint32_t c[3])
{
    uint32_t i;
    for (i = 0; i < 3u; i++) {
        uint32_t a = SX16(RDH(A0 + 2u * i)), neg = a >> 31, t = RD(tab + 4u * ((neg ? 0u - a : a) & 0xFFFu));
        s[i] = neg ? 0u - SX16(t) : SX16(t);
        c[i] = SX16(t >> 16);
    }
}

static int gravar_matriz(CPUState *cpu, const uint32_t m[9])
{
    uint32_t i;
    for (i = 0; i < 9u; i++) WRH(A1 + 2u * i, m[i]);
    V0 = A1;
    return volta(cpu);
}

#define NEG12(a, b) ((uint32_t)((int32_t)(0u - (a) * (b)) >> 12))      /* -(a*b) >> 12: arredonda diferente de -(a*b >> 12) */

int ps2_psyq_RotMatrix(CPUState *cpu)
{
    uint32_t s[3], c[3], m[9], t;
    angulos(cpu, fixo(8u, 10u), s, c);
    m[2] = s[1]; m[5] = NEG12(c[1], s[0]); m[8] = mul12(c[1], c[0]);
    m[0] = mul12(c[2], c[1]); m[1] = NEG12(s[2], c[1]);
    t = mul12(c[2], 0u - s[1]);
    m[3] = mul12(s[2], c[0]) - mul12(t, s[0]); m[6] = mul12(s[2], s[0]) + mul12(t, c[0]);
    t = mul12(s[2], 0u - s[1]);
    m[4] = mul12(c[2], c[0]) + mul12(t, s[0]); m[7] = mul12(c[2], s[0]) - mul12(t, c[0]);
    return gravar_matriz(cpu, m);
}

int ps2_psyq_RotMatrixYXZ(CPUState *cpu)
{
    uint32_t s[3], c[3], m[9], t;
    angulos(cpu, fixo(8u, 10u), s, c);
    m[5] = 0u - s[0]; m[2] = mul12(s[1], c[0]); m[8] = mul12(c[1], c[0]);
    m[3] = mul12(s[2], c[0]); m[4] = mul12(c[2], c[0]);
    t = mul12(s[1], s[0]);
    m[0] = mul12(c[1], c[2]) + mul12(t, s[2]); m[1] = mul12(t, c[2]) - mul12(c[1], s[2]);
    t = mul12(c[1], s[0]);
    m[7] = mul12(s[1], s[2]) + mul12(t, c[2]); m[6] = mul12(t, s[2]) - mul12(s[1], c[2]);
    return gravar_matriz(cpu, m);
}

int ps2_psyq_RotMatrixZYX(CPUState *cpu)
{
    uint32_t s[3], c[3], m[9], t;
    angulos(cpu, fixo(8u, 10u), s, c);
    m[6] = 0u - s[1]; m[7] = mul12(s[0], c[1]); m[8] = mul12(c[0], c[1]);
    m[0] = mul12(c[1], c[2]); m[3] = mul12(s[2], c[1]);
    t = mul12(s[0], s[1]);
    m[1] = mul12(t, c[2]) - mul12(s[2], c[0]); m[4] = mul12(t, s[2]) + mul12(c[0], c[2]);
    t = mul12(s[1], c[0]);
    m[2] = mul12(t, c[2]) + mul12(s[0], s[2]); m[5] = mul12(t, s[2]) - mul12(s[0], c[2]);
    return gravar_matriz(cpu, m);
}

int ps2_psyq_RotMatrixZXY(CPUState *cpu)
{
    uint32_t s[3], c[3], m[9], t;
    angulos(cpu, fixo(8u, 10u), s, c);
    m[7] = s[0]; m[6] = NEG12(c[0], s[1]); m[8] = mul12(c[0], c[1]);
    m[4] = mul12(c[2], c[0]); m[1] = NEG12(s[2], c[0]);
    t = mul12(s[0], s[1]);
    m[0] = mul12(c[2], c[1]) - mul12(t, s[2]); m[3] = mul12(s[2], c[1]) + mul12(t, c[2]);
    t = mul12(s[0], c[1]);
    m[2] = mul12(c[2], s[1]) + mul12(t, s[2]); m[5] = mul12(s[2], s[1]) - mul12(t, c[2]);
    return gravar_matriz(cpu, m);
}

static void gpf(CPUState *cpu, uint32_t f, uint32_t a, uint32_t b, uint32_t c, uint32_t r[3])     /* r = f x (a, b, c) >> 12 */
{
    gte_wr_data_i(cpu, 8, f);
    por_ir(cpu, a, b, c);
    gte_k_198003D(cpu);
    ler_ir(cpu, r);
}

/* os quatro produtos que as RotMatrix*_gte dividem; p = primeiro eixo, q = segundo (x, y ou y, x) */
static void produtos(CPUState *cpu, const uint32_t s[3], const uint32_t c[3], uint32_t p, uint32_t q, uint32_t r[4][3])
{
    gpf(cpu, c[p], s[q], s[2], c[2], r[0]);
    gpf(cpu, s[p], s[q], s[2], c[2], r[1]);
    gpf(cpu, c[2], c[q], r[1][0], r[0][0], r[2]);
    gpf(cpu, s[2], c[q], r[1][0], r[0][0], r[3]);
}

int ps2_psyq_RotMatrix_gte(CPUState *cpu)
{
    uint32_t s[3], c[3], r[4][3], m[9];
    angulos(cpu, fixo(2u, 3u), s, c);
    produtos(cpu, s, c, 0u, 1u, r);
    m[0] = r[2][0]; m[1] = 0u - r[3][0]; m[2] = s[1];
    m[3] = r[2][1] + r[0][1]; m[4] = r[0][2] - r[3][1]; m[5] = 0u - mul12(c[1], s[0]);
    m[6] = r[1][1] - r[2][2]; m[7] = r[1][2] + r[3][2]; m[8] = mul12(c[1], c[0]);
    return gravar_matriz(cpu, m);
}

int ps2_psyq_RotMatrixZYX_gte(CPUState *cpu)
{
    uint32_t s[3], c[3], r[4][3], m[9];
    angulos(cpu, fixo(2u, 3u), s, c);
    produtos(cpu, s, c, 0u, 1u, r);
    m[0] = r[2][0]; m[1] = r[2][1] - r[0][1]; m[2] = r[2][2] + r[1][1];
    m[3] = r[3][0]; m[4] = r[3][1] + r[0][2]; m[5] = r[3][2] - r[1][2];
    m[6] = 0u - s[1]; m[7] = mul12(c[1], s[0]); m[8] = mul12(c[1], c[0]);
    return gravar_matriz(cpu, m);
}

int ps2_psyq_RotMatrixYXZ_gte(CPUState *cpu)
{
    uint32_t s[3], c[3], r[4][3], m[9];
    angulos(cpu, fixo(2u, 3u), s, c);
    produtos(cpu, s, c, 1u, 0u, r);
    m[0] = r[0][2] + r[3][1]; m[1] = r[2][1] - r[0][1]; m[2] = mul12(c[0], s[1]);
    m[3] = r[3][0]; m[4] = r[2][0]; m[5] = 0u - s[0];
    m[6] = r[3][2] - r[1][2]; m[7] = r[2][2] + r[1][1]; m[8] = mul12(c[0], c[1]);
    return gravar_matriz(cpu, m);
}

/* base x 2^(passos / 384): multiplica por 4155/4096 a cada 32 passos e interpola o resto; deixa o último produto na pilha */
static uint32_t afinar(CPUState *cpu, uint32_t base, uint32_t passos)
{
    uint32_t f = 4155u, a = base << 12, b = base * f, n = passos >> 5, i;
    WR(SP - 8u, b);
    for (i = 0; i < n; i++) {
        a = b;
        f = (f * 4155u) >> 12;
        b = base * f;
        WR(SP - 8u, b);
    }
    return (a + ((b - a) >> 5) * (passos & 31u)) >> 12;
}

int ps2_psyq__spu_2pitch(CPUState *cpu)
{
    V0 = afinar(cpu, A0, A1);
    return volta(cpu);
}

int ps2_psyq__spu_note2pitch(CPUState *cpu)     /* (nota central, fração, nota, fração): 128 frações por nota, 1536 por oitava */
{
    uint32_t d = ((A2 & 0xFFFFu) << 7) + (A3 & 0xFFFFu) - ((A0 & 0xFFFFu) << 7) - (A1 & 0xFFFFu), neg = d >> 31;
    uint32_t a = neg ? 0u - d : d, o = a / 1536u, r = a % 1536u, base;
    if (neg && r != 0u) { o++; r = 1536u - r; }
    base = neg ? 4096u >> (o & 31u) : 4096u << (o & 31u);
    V0 = afinar(cpu, base & 0xFFFFu, r);
    if (V0 > 0x3FFFu) V0 = 0x3FFFu;
    return volta(cpu);
}

int ps2_psyq__spu_pitch2note(CPUState *cpu)     /* (nota central, fração, pitch) -> nota << 8 | fração */
{
    uint32_t p = A2 & 0xFFFFu, bit = 15u, f = 4096u, i, j, a, d, k = 1536u;
    while (bit != 0u && !(p >> bit & 1u)) bit--;
    for (i = 0; i < 48u && k == 1536u; i++) {
        a = f << bit;
        f = (f * 4155u) >> 12;
        d = ((f << bit) - a) >> 5;
        for (j = 0; j < 32u; j++)
            if (p >= (a + d * j) >> 12 && p < (a + d * (j + 1u)) >> 12) { k = i * 32u + j; break; }
    }
    V0 = ((A0 & 0xFFFFu) + (k >> 7) + (bit - 12u) * 12u) << 8 | ((A1 & 0xFFFFu) + (k & 127u));
    return volta(cpu);
}

int ps2_psyq__SsUtResolveADSR(CPUState *cpu)    /* (adsr1, adsr2, saída): separa os campos em meias palavras */
{
    uint32_t a = A0, b = A1, d = A2;
    WRH(d + 10u, a & 0x8000u); WRH(d + 12u, b & 0x8000u); WRH(d + 16u, b & 0x4000u); WRH(d + 14u, b & 0x20u);
    WRH(d, a >> 8 & 0x7Fu); WRH(d + 2u, a >> 4 & 15u); WRH(d + 4u, a & 15u);
    V0 = b >> 6 & 0x7Fu;
    WRH(d + 6u, V0); WRH(d + 8u, b & 0x1Fu);
    return volta(cpu);
}

int ps2_psyq__SsUtBuildADSR(CPUState *cpu)      /* o contrário: (campos, &adsr1, &adsr2) */
{
    uint32_t s = A0, a, b, c;
    b = (RDH(s + 12u) ? 0xFFFF8000u : 0u) | (RDH(s + 16u) ? 0x4000u : 0u);
    a = (RDH(s + 10u) ? 0x8000u : 0u) | (RDH(s) << 8 & 0x7F00u) | (RDH(s + 2u) << 4 & 0xF0u) | (RDH(s + 4u) & 15u);
    V0 = b | (RDH(s + 6u) << 6 & 0x1FC0u);
    c = RDH(s + 8u) & 0x1Fu;
    WRH(A1, a);
    WRH(A2, V0 | c);
    return volta(cpu);
}

/* temporários da convenção MIPS: v1, a0-a3, t0-t9 */
#define LIVRES_LIBC ((1u << 3) | (0xFu << 4) | (0xFFu << 8) | (3u << 24))
/* + at (as funções de matriz usam lui at) */
#define LIVRES_AT (LIVRES_LIBC | 2u)

const Ps2Psyq ps2_psyq_tabela[] = {
    { "memset",         ps2_psyq_memset,         LIVRES_LIBC },
    { "bzero",          ps2_psyq_bzero,          LIVRES_LIBC },
    { "memcpy",         ps2_psyq_memcpy,         LIVRES_LIBC },
    { "strlen",         ps2_psyq_strlen,         LIVRES_LIBC },
    { "strcpy",         ps2_psyq_strcpy,         LIVRES_LIBC },
    { "strcmp",         ps2_psyq_strcmp,         LIVRES_LIBC },
    { "strncmp",        ps2_psyq_strncmp,        LIVRES_LIBC },
    { "SetRotMatrix",   ps2_psyq_SetRotMatrix,   0u },
    { "SetTransMatrix", ps2_psyq_SetTransMatrix, 0u },
    { "SetGeomOffset",  ps2_psyq_SetGeomOffset,  0u },
    { "RotTransPers",   ps2_psyq_RotTransPers,   0u },
    { "SetLightMatrix", ps2_psyq_SetLightMatrix,  LIVRES_AT },
    { "SetColorMatrix", ps2_psyq_SetColorMatrix,  LIVRES_AT },
    { "SetBackColor",   ps2_psyq_SetBackColor,    LIVRES_AT },
    { "SetFarColor",    ps2_psyq_SetFarColor,     LIVRES_AT },
    { "ReadLightMatrix", ps2_psyq_ReadLightMatrix, LIVRES_AT },
    { "MulMatrix0",     ps2_psyq_MulMatrix0,      LIVRES_AT },
    { "MulMatrix",      ps2_psyq_MulMatrix,       LIVRES_AT },
    { "MulMatrix2",     ps2_psyq_MulMatrix2,      LIVRES_AT },
    { "ApplyMatrix",    ps2_psyq_ApplyMatrix,     LIVRES_AT },
    { "ApplyRotMatrix", ps2_psyq_ApplyRotMatrix,  LIVRES_AT },
    { "RotTrans",       ps2_psyq_RotTrans,        LIVRES_AT },
    { "NormalClip",     ps2_psyq_NormalClip,      LIVRES_AT },
    { "TransMatrix",    ps2_psyq_TransMatrix,     LIVRES_AT },
    { "TransposeMatrix", ps2_psyq_TransposeMatrix, LIVRES_AT },
    { "ScaleMatrix",    ps2_psyq_ScaleMatrix,     LIVRES_AT },
    { "GetTPage",       ps2_psyq_GetTPage,        LIVRES_AT },
    { "GetClut",        ps2_psyq_GetClut,         LIVRES_AT },
    { "NextPrim",       ps2_psyq_NextPrim,        LIVRES_AT },
    { "IsEndPrim",      ps2_psyq_IsEndPrim,       LIVRES_AT },
    { "TermPrim",       ps2_psyq_TermPrim,        LIVRES_AT },
    { "CatPrim",        ps2_psyq_CatPrim,         LIVRES_AT },
    { "AddPrim",        ps2_psyq_AddPrim,         LIVRES_AT },
    { "AddPrims",       ps2_psyq_AddPrims,        LIVRES_AT },
    { "SetSemiTrans",   ps2_psyq_SetSemiTrans,    LIVRES_AT },
    { "SetShadeTex",    ps2_psyq_SetShadeTex,     LIVRES_AT },
    { "SetPolyF3",      ps2_psyq_SetPolyF3,       LIVRES_AT },
    { "SetPolyFT3",     ps2_psyq_SetPolyFT3,      LIVRES_AT },
    { "SetPolyG3",      ps2_psyq_SetPolyG3,       LIVRES_AT },
    { "SetPolyGT3",     ps2_psyq_SetPolyGT3,      LIVRES_AT },
    { "SetPolyF4",      ps2_psyq_SetPolyF4,       LIVRES_AT },
    { "SetPolyFT4",     ps2_psyq_SetPolyFT4,      LIVRES_AT },
    { "SetPolyG4",      ps2_psyq_SetPolyG4,       LIVRES_AT },
    { "SetPolyGT4",     ps2_psyq_SetPolyGT4,      LIVRES_AT },
    { "SetSprt8",       ps2_psyq_SetSprt8,        LIVRES_AT },
    { "SetSprt16",      ps2_psyq_SetSprt16,       LIVRES_AT },
    { "SetSprt",        ps2_psyq_SetSprt,         LIVRES_AT },
    { "SetTile1",       ps2_psyq_SetTile1,        LIVRES_AT },
    { "SetTile8",       ps2_psyq_SetTile8,        LIVRES_AT },
    { "SetTile16",      ps2_psyq_SetTile16,       LIVRES_AT },
    { "SetTile",        ps2_psyq_SetTile,         LIVRES_AT },
    { "SetLineF2",      ps2_psyq_SetLineF2,       LIVRES_AT },
    { "SetLineG2",      ps2_psyq_SetLineG2,       LIVRES_AT },
    { "SetLineF3",      ps2_psyq_SetLineF3,       LIVRES_AT },
    { "SetLineG3",      ps2_psyq_SetLineG3,       LIVRES_AT },
    { "SetLineF4",      ps2_psyq_SetLineF4,       LIVRES_AT },
    { "SetLineG4",      ps2_psyq_SetLineG4,       LIVRES_AT },
    { "ClearOTag",      ps2_psyq_ClearOTag,       LIVRES_AT },
    { "SetVertex0", ps2_psyq_SetVertex0, LIVRES_AT },
    { "SetVertex1", ps2_psyq_SetVertex1, LIVRES_AT },
    { "SetVertex2", ps2_psyq_SetVertex2, LIVRES_AT },
    { "AverageSZ3", ps2_psyq_AverageSZ3, LIVRES_AT },
    { "SetBlockFill", ps2_psyq_SetBlockFill, LIVRES_AT },
    { "SetRGBfifo", ps2_psyq_SetRGBfifo, LIVRES_AT },
    { "SetIR123", ps2_psyq_SetIR123, LIVRES_AT },
    { "SetSZfifo3", ps2_psyq_SetSZfifo3, LIVRES_AT },
    { "SetSXSYfifo", ps2_psyq_SetSXSYfifo, LIVRES_AT },
    { "SetRii", ps2_psyq_SetRii, LIVRES_AT },
    { "SetMAC123", ps2_psyq_SetMAC123, LIVRES_AT },
    { "SetSZfifo4", ps2_psyq_SetSZfifo4, LIVRES_AT },
    { "DpqColor", ps2_psyq_DpqColor, LIVRES_AT },
    { "NormalColor", ps2_psyq_NormalColor, LIVRES_AT },
    { "AverageSZ4", ps2_psyq_AverageSZ4, LIVRES_AT },
    { "ReadSZfifo3", ps2_psyq_ReadSZfifo3, LIVRES_AT },
    { "SetVertexTri", ps2_psyq_SetVertexTri, LIVRES_AT },
    { "ReadSZfifo4", ps2_psyq_ReadSZfifo4, LIVRES_AT },
    { "NormalColorCol", ps2_psyq_NormalColorCol, LIVRES_AT },
    { "AverageZ3", ps2_psyq_AverageZ3, LIVRES_AT },
    { "LocalLight", ps2_psyq_LocalLight, LIVRES_AT },
    { "NormalColorDpq", ps2_psyq_NormalColorDpq, LIVRES_AT },
    { "ColorCol", ps2_psyq_ColorCol, LIVRES_AT },
    { "ColorDpq", ps2_psyq_ColorDpq, LIVRES_AT },
    { "Square0", ps2_psyq_Square0, LIVRES_AT },
    { "AverageZ4", ps2_psyq_AverageZ4, LIVRES_AT },
    { "RotTransSV", ps2_psyq_RotTransSV, LIVRES_AT },
    { "NormalColor3", ps2_psyq_NormalColor3, LIVRES_AT },
    { "RotAverageNclip3_nom", ps2_psyq_RotAverageNclip3_nom, LIVRES_AT },
    { "ReadColorMatrix", ps2_psyq_ReadColorMatrix, LIVRES_AT },
    { "ReadRotMatrix", ps2_psyq_ReadRotMatrix, LIVRES_AT },
    { "RotTransPers3", ps2_psyq_RotTransPers3, LIVRES_AT },
    { "RotAverage3", ps2_psyq_RotAverage3, LIVRES_AT },
    { "SetDrawStp", ps2_psyq_SetDrawStp, LIVRES_AT },
    { "SetPriority", ps2_psyq_SetPriority, LIVRES_AT },
    { "SetDefDispEnv", ps2_psyq_SetDefDispEnv, LIVRES_AT },
    { "NormalColorCol3", ps2_psyq_NormalColorCol3, LIVRES_AT },
    { "RotAverage4", ps2_psyq_RotAverage4, LIVRES_AT },
    { "MulRotMatrix0", ps2_psyq_MulRotMatrix0, LIVRES_AT },
    { "SetMulMatrix", ps2_psyq_SetMulMatrix, LIVRES_AT },
    { "SetDrawTPage", ps2_psyq_SetDrawTPage, LIVRES_AT },
    { "ReadGeomOffset", ps2_psyq_ReadGeomOffset, LIVRES_AT },
    { "NormalColorDpq3", ps2_psyq_NormalColorDpq3, LIVRES_AT },
    { "RotColorDpq", ps2_psyq_RotColorDpq, LIVRES_AT },
    { "ApplyMatrixSV", ps2_psyq_ApplyMatrixSV, LIVRES_AT },
    { "SetMulRotMatrix", ps2_psyq_SetMulRotMatrix, LIVRES_AT },
    { "bcopy", ps2_psyq_bcopy, LIVRES_LIBC },
    { "MulRotMatrix", ps2_psyq_MulRotMatrix, LIVRES_AT },
    { "memchr", ps2_psyq_memchr, LIVRES_LIBC },
    { "memmove", ps2_psyq_memmove, LIVRES_LIBC },
    { "strncpy", ps2_psyq_strncpy, LIVRES_LIBC },
    { "MargePrim", ps2_psyq_MargePrim, LIVRES_AT },
    { "SetDrawMove", ps2_psyq_SetDrawMove, LIVRES_AT },
    { "GetDrawEnv", ps2_psyq_GetDrawEnv, LIVRES_AT },
    { "get_cs", ps2_psyq_get_cs, LIVRES_AT },
    { "get_ofs", ps2_psyq_get_ofs, LIVRES_AT },
    { "get_tw", ps2_psyq_get_tw, LIVRES_AT },
    { "gte_scale_matrix", ps2_psyq_gte_scale_matrix, LIVRES_AT },
    { "ScaleMatrixL", ps2_psyq_ScaleMatrixL, LIVRES_AT },
    { "RotMatrixX", ps2_psyq_RotMatrixX, LIVRES_AT },
    { "RotMatrixZ", ps2_psyq_RotMatrixZ, LIVRES_AT },
    { "RotTransPersN", ps2_psyq_RotTransPersN, LIVRES_AT },
    { "SetIR0", ps2_psyq_SetIR0, LIVRES_AT },
    { "SetData32", ps2_psyq_SetData32, LIVRES_AT },
    { "SetDQA", ps2_psyq_SetDQA, LIVRES_AT },
    { "SetDQB", ps2_psyq_SetDQB, LIVRES_AT },
    { "NormalClipS", ps2_psyq_NormalClipS, LIVRES_AT },
    { "toupper", ps2_psyq_toupper, LIVRES_AT },
    { "tolower", ps2_psyq_tolower, LIVRES_AT },
    { "mem2mem", ps2_psyq_mem2mem, LIVRES_AT },
    { "parcpy", ps2_psyq_parcpy, LIVRES_AT },
    { "rescpy", ps2_psyq_rescpy, LIVRES_AT },
    { "CdPosToInt", ps2_psyq_CdPosToInt, LIVRES_AT },
    { "CdIntToPos", ps2_psyq_CdIntToPos, LIVRES_AT },
    { "SetDrawLoad", ps2_psyq_SetDrawLoad, LIVRES_AT },
    { "SetDrawMode", ps2_psyq_SetDrawMode, LIVRES_AT },
    { "get_mode", ps2_psyq_get_mode, LIVRES_AT },
    { "get_ce", ps2_psyq_get_ce, LIVRES_AT },
    { "gte_read_lc", ps2_psyq_gte_read_lc, LIVRES_AT },
    { "ColorMatCol", ps2_psyq_ColorMatCol, LIVRES_AT },
    { "RotTransPers4", ps2_psyq_RotTransPers4, LIVRES_AT },
    { "RotAverageNclip3", ps2_psyq_RotAverageNclip3, LIVRES_AT },
    { "RotAverageNclip4", ps2_psyq_RotAverageNclip4, LIVRES_AT },
    { "RotAverageNclipColorCol3", ps2_psyq_RotAverageNclipColorCol3, LIVRES_AT },
    { "ApplyRotMatrixLV", ps2_psyq_ApplyRotMatrixLV, LIVRES_AT },
    { "ApplyMatrixLV", ps2_psyq_ApplyMatrixLV, LIVRES_AT },
    { "gte_apply_matrixl", ps2_psyq_gte_apply_matrixl, LIVRES_AT },
    { "gte_apply_matrixll", ps2_psyq_gte_apply_matrixll, LIVRES_AT },
    { "CompMatrix", ps2_psyq_CompMatrix, LIVRES_AT },
    { "gteMIMefunc", ps2_psyq_gteMIMefunc, LIVRES_AT },
    { "SquareRoot0", ps2_psyq_SquareRoot0, LIVRES_AT },
    { "SquareRoot12", ps2_psyq_SquareRoot12, LIVRES_AT },
    { "InvSquareRoot", ps2_psyq_InvSquareRoot, LIVRES_AT },
    { "sin_1", ps2_psyq_sin_1, LIVRES_AT },
    { "rcos", ps2_psyq_rcos, LIVRES_AT },
    { "catan", ps2_psyq_catan, LIVRES_AT },
    { "csincos", ps2_psyq_csincos, LIVRES_AT },
    { "RotMatrixY", ps2_psyq_RotMatrixY, LIVRES_AT },
    { "RotMatrix", ps2_psyq_RotMatrix, LIVRES_AT },
    { "RotMatrixYXZ", ps2_psyq_RotMatrixYXZ, LIVRES_AT },
    { "RotMatrixZYX", ps2_psyq_RotMatrixZYX, LIVRES_AT },
    { "RotMatrixZXY", ps2_psyq_RotMatrixZXY, LIVRES_AT },
    { "RotMatrix_gte", ps2_psyq_RotMatrix_gte, LIVRES_AT },
    { "RotMatrixZYX_gte", ps2_psyq_RotMatrixZYX_gte, LIVRES_AT },
    { "RotMatrixYXZ_gte", ps2_psyq_RotMatrixYXZ_gte, LIVRES_AT },
    { "_spu_2pitch", ps2_psyq__spu_2pitch, LIVRES_AT },
    { "_spu_note2pitch", ps2_psyq__spu_note2pitch, LIVRES_AT },
    { "_spu_pitch2note", ps2_psyq__spu_pitch2note, LIVRES_AT },
    { "_SsUtResolveADSR", ps2_psyq__SsUtResolveADSR, LIVRES_AT },
    { "_SsUtBuildADSR", ps2_psyq__SsUtBuildADSR, LIVRES_AT },
    { "DsPosToInt", ps2_psyq_CdPosToInt, LIVRES_AT },
    { "DsIntToPos", ps2_psyq_CdIntToPos, LIVRES_AT },
};
const unsigned ps2_psyq_n = sizeof(ps2_psyq_tabela) / sizeof(ps2_psyq_tabela[0]);
