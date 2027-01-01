/*
 * gte.c — registradores (gte_regs.h) e comandos do GTE. Referências: PSXRecomp
 * (mstan, PolyForm Noncommercial 1.0.0) e documentação PSX-SPX.
 */
#include <stdint.h>
#include "cpu_state.h"

#include "gte_regs.h"

uint32_t gte_read_data(CPUState *cpu, uint8_t reg) { return gte_rd_data_i(cpu, reg); }
uint32_t gte_read_ctrl(CPUState *cpu, uint8_t reg) { return gte_rd_ctrl_i(cpu, reg); }
void gte_write_data(CPUState *cpu, uint8_t reg, uint32_t valor) { gte_wr_data_i(cpu, reg, valor); }
void gte_write_ctrl(CPUState *cpu, uint8_t reg, uint32_t valor) { gte_wr_ctrl_i(cpu, reg, valor); }

/* Obs.: valores com sinal são escalados com multiplicação (x 4096), não com
 * "<<", porque deslocar negativo para a esquerda é comportamento indefinido
 * em C (achado F7 da revisão técnica).
 * ======================================================================
 * Comandos do GTE (gte_execute). Referência: nocash psx-spx
 * ("Geometry Transformation Engine"). Aritmética em 64 bits com as
 * verificações de overflow de 44 bits (MAC1-3), 32 bits (MAC0) e as
 * saturações/flags do hardware.
 * ====================================================================== */

#define D(n)  (cpu->gte_data[n])
#define C(n)  (cpu->gte_ctrl[n])

static uint32_t FLAG;

static inline __attribute__((always_inline)) int32_t lo16(uint32_t v) { return (int16_t)(v & 0xFFFFu); }
/* 32 x 32 -> 64 bits: no R5900 vira um "mult". Multiplicar dois int64_t
 * chama __muldi3 (o EE não tem multiplicação de 64 bits): V22 troca todas. */
#ifdef _EE
static inline int64_t mul32(int32_t a, int32_t b)
{
    /* V29: PMFHL.LW junta LO e HI num registrador de 64 bits (1 instrução) */
    int64_t r;
    __asm__("mult %1, %2\n\tpmfhl.lw %0" : "=r"(r) : "r"(a), "r"(b) : "hi", "lo");
    return r;
}
/* a1*b1 + a2*b2 + a3*b3 em 64 bits: MULT + 2 MADD acumulam em HI:LO */
static inline int64_t prod3(int32_t a1, int32_t b1, int32_t a2, int32_t b2, int32_t a3, int32_t b3)
{
    int64_t r;
    __asm__("mult %1, %2\n\tmadd %3, %4\n\tmadd %5, %6\n\tpmfhl.lw %0"
            : "=r"(r) : "r"(a1), "r"(b1), "r"(a2), "r"(b2), "r"(a3), "r"(b3) : "hi", "lo");
    return r;
}
/* V60: dois prod3 ao mesmo tempo. O EE tem dois multiplicadores: o 0 (MULT/MADD,
 * HI/LO) e o 1 (MULT1/MADD1, HI1/LO1); um não espera o outro. PMFHL.LW junta
 * HI:LO dos dois num registrador de 128 bits (64 de baixo = multiplicador 0,
 * 64 de cima = 1); PCPYUD traz a metade de cima. O GCC não conhece HI1/LO1 (não
 * há clobber para eles): o Makefile (build/mult1_ok) para o build se o
 * multiplicador 1 aparecer no ELF fora de gte.o. As saídas não são early-clobber:
 * PMFHL/PCPYUD vêm depois da última leitura das entradas. */
static inline __attribute__((always_inline)) void prod3_par(
    int32_t a1, int32_t b1, int32_t a2, int32_t b2, int32_t a3, int32_t b3,
    int32_t c1, int32_t d1, int32_t c2, int32_t d2, int32_t c3, int32_t d3, int64_t *r0, int64_t *r1)
{
    int64_t p, q;
    __asm__("mult %2, %3\n\tmult1 %8, %9\n\tmadd %4, %5\n\tmadd1 %10, %11\n\t"
            "madd %6, %7\n\tmadd1 %12, %13\n\tpmfhl.lw %0\n\tpcpyud %1, %0, %0"
            : "=r"(p), "=r"(q)
            : "r"(a1), "r"(b1), "r"(a2), "r"(b2), "r"(a3), "r"(b3),
              "r"(c1), "r"(d1), "r"(c2), "r"(d2), "r"(c3), "r"(d3) : "hi", "lo");
    *r0 = p; *r1 = q;
}
static inline __attribute__((always_inline)) void mul32_par(int32_t a, int32_t b, int32_t c, int32_t d,
                                                            int64_t *r0, int64_t *r1)
{
    int64_t p, q;
    __asm__("mult %2, %3\n\tmult1 %4, %5\n\tpmfhl.lw %0\n\tpcpyud %1, %0, %0"
            : "=r"(p), "=r"(q) : "r"(a), "r"(b), "r"(c), "r"(d) : "hi", "lo");
    *r0 = p; *r1 = q;
}
#else
static inline int64_t mul32(int32_t a, int32_t b) { return (int64_t)a * (int64_t)b; }
static inline int64_t prod3(int32_t a1, int32_t b1, int32_t a2, int32_t b2, int32_t a3, int32_t b3)
{ return (int64_t)a1 * b1 + (int64_t)a2 * b2 + (int64_t)a3 * b3; }
static inline void prod3_par(int32_t a1, int32_t b1, int32_t a2, int32_t b2, int32_t a3, int32_t b3,
                             int32_t c1, int32_t d1, int32_t c2, int32_t d2, int32_t c3, int32_t d3,
                             int64_t *r0, int64_t *r1)
{ *r0 = prod3(a1, b1, a2, b2, a3, b3); *r1 = prod3(c1, d1, c2, d2, c3, d3); }
static inline void mul32_par(int32_t a, int32_t b, int32_t c, int32_t d, int64_t *r0, int64_t *r1)
{ *r0 = mul32(a, b); *r1 = mul32(c, d); }
#endif
/* V29: caminho rápido. Fatores de 16 bits dão produtos < 2^30; com o vetor
 * de translação |t| < 2^30, t*4096 + 3 produtos < 2^43: nenhuma soma parcial
 * estoura os 44 bits do MAC, então as checagens A() não mudam nada e saem. */
int g_gte_rapido = 1;
static inline __attribute__((always_inline)) int t_pequeno(uint32_t a, uint32_t b, uint32_t c)
{
    return ((a + 0x40000000u) | (b + 0x40000000u) | (c + 0x40000000u)) < 0x80000000u;
}
static inline __attribute__((always_inline)) int32_t hi16(uint32_t v) { return (int16_t)(v >> 16); }

/* Matriz 3x3 compactada em 5 registradores (RT: 0, L: 8, LR: 16). */
static inline __attribute__((always_inline)) int32_t M(CPUState *cpu, unsigned base, unsigned l, unsigned c)
{
    unsigned i = l * 3u + c;              /* 0..8 */
    uint32_t r = C(base + i / 2u);
    return (i & 1u) ? hi16(r) : lo16(r);
}

/* Overflow de 44 bits no MAC1..3 e extensão de sinal para 44 bits. */
/* V24: caminho rápido com uma só comparação (quase nunca há overflow); a
 * extensão de sinal só muda o valor quando há overflow. Mesmo resultado. */
static inline int64_t A(int i, int64_t v)
{
    if (__builtin_expect((uint64_t)(v + 0x80000000000LL) >= 0x100000000000ULL, 0)) {
        if (v > 0x7FFFFFFFFFFLL) FLAG |= 1u << (31 - i);   /* 30,29,28 */
        else                     FLAG |= 1u << (28 - i);   /* 27,26,25 */
        return (int64_t)((uint64_t)v << 20) >> 20;
    }
    return v;
}

static inline __attribute__((always_inline)) void set_mac(CPUState *cpu, int i, int64_t v, int sh)
{
    D(24 + i) = (uint32_t)(int32_t)(A(i, v) >> sh);
}

static inline __attribute__((always_inline)) int32_t lim_ir(int i, int32_t v, int lm)
{
    int32_t min = lm ? 0 : -0x8000;
    if (v < min)     { FLAG |= 1u << (25 - i); return min; }    /* 24,23,22 */
    if (v > 0x7FFF)  { FLAG |= 1u << (25 - i); return 0x7FFF; }
    return v;
}

static inline __attribute__((always_inline)) void set_ir(CPUState *cpu, int i, int32_t v, int lm)
{
    D(8 + i) = (uint32_t)lim_ir(i, v, lm);
}

static inline __attribute__((always_inline)) void set_mac_ir(CPUState *cpu, int i, int64_t v, int sh, int lm)
{
    set_mac(cpu, i, v, sh);
    set_ir(cpu, i, (int32_t)D(24 + i), lm);
}

static inline int64_t F(int64_t v)           /* MAC0: 32 bits */
{
    if (__builtin_expect((uint64_t)(v + 0x80000000LL) >= 0x100000000ULL, 0)) {
        if (v > 0x7FFFFFFFLL) FLAG |= 1u << 16;
        else                  FLAG |= 1u << 15;
    }
    return v;
}

static inline __attribute__((always_inline)) void set_ir0(CPUState *cpu, int32_t v)
{
    if (v < 0)      { FLAG |= 1u << 12; v = 0; }
    if (v > 0x1000) { FLAG |= 1u << 12; v = 0x1000; }
    D(8) = (uint32_t)v;
}

static inline __attribute__((always_inline)) void push_sz(CPUState *cpu, int32_t z)
{
    if (z < 0)      { FLAG |= 1u << 18; z = 0; }
    if (z > 0xFFFF) { FLAG |= 1u << 18; z = 0xFFFF; }
    D(16) = D(17); D(17) = D(18); D(18) = D(19); D(19) = (uint32_t)z;
}

static inline __attribute__((always_inline)) void push_sxy(CPUState *cpu, int32_t x, int32_t y)
{
    if (x < -0x400) { FLAG |= 1u << 14; x = -0x400; }
    if (x > 0x3FF)  { FLAG |= 1u << 14; x = 0x3FF; }
    if (y < -0x400) { FLAG |= 1u << 13; y = -0x400; }
    if (y > 0x3FF)  { FLAG |= 1u << 13; y = 0x3FF; }
    D(12) = D(13); D(13) = D(14);
    D(14) = D(15) = ((uint32_t)y << 16) | ((uint32_t)x & 0xFFFFu);
}

static inline __attribute__((always_inline)) uint32_t cor8(int bit, int32_t v)
{
    if (v < 0)   { FLAG |= 1u << bit; return 0; }
    if (v > 255) { FLAG |= 1u << bit; return 255; }
    return (uint32_t)v;
}

static inline __attribute__((always_inline)) void push_cor(CPUState *cpu)
{
    uint32_t r = cor8(21, (int32_t)D(25) >> 4);
    uint32_t g = cor8(20, (int32_t)D(26) >> 4);
    uint32_t b = cor8(19, (int32_t)D(27) >> 4);
    D(20) = D(21); D(21) = D(22);
    D(22) = r | (g << 8) | (b << 16) | (D(6) & 0xFF000000u);
}

/* ---- divisão UNR (H / SZ3) ---- */
/* O que o RTPT em MMI (fim do arquivo) lê a cada chamada, junto: os limites e "pronto" em 2 linhas de cache. */
static struct {
    int32_t ir_max[4], ir_min[4], xy_max[4], xy_min[4];
    int32_t pronto;             /* tabela feita e autoteste sem diferença */
    uint8_t inv[0x101];
} gte_tab __attribute__((aligned(64), used)) = {
    { 0x7FFF, 0x7FFF, 0x7FFF, 0xFFFF }, { -0x8000, -0x8000, -0x8000, 0 },
    { 0x3FF, 0x3FF, 0x3FF, 0x3FF }, { -0x400, -0x400, -0x400, -0x400 }, 0, { 0 }
};
#define unr gte_tab.inv
static int unr_pronta;

static void unr_iniciar(void)
{
    int i;
    for (i = 0; i <= 0x100; i++) {
        int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;
        unr[i] = (uint8_t)(v < 0 ? 0 : v);
    }
    unr_pronta = 1;
    gte_tab.pronto = 1;
}

static inline __attribute__((always_inline)) uint32_t dividir(uint32_t h, uint32_t sz3)
{
    uint32_t z, n, d, u;
    if (h >= sz3 * 2u) { FLAG |= 1u << 17; return 0x1FFFFu; }
    if (!unr_pronta) unr_iniciar();
    /* aqui sz3 != 0 (sz3 == 0 sai acima), então há um bit 1 nos 16 de baixo */
    {   /* zeros à esquerda em 16 bits (o EE não tem clz: __builtin_clz vira __clzdi2) */
        uint32_t v = sz3 & 0xFFFFu;
        z = 0;
        if (!(v & 0xFF00u)) { z += 8; v <<= 8; }
        if (!(v & 0xF000u)) { z += 4; v <<= 4; }
        if (!(v & 0xC000u)) { z += 2; v <<= 2; }
        if (!(v & 0x8000u)) { z += 1; }
    }
    n = h << z;
    d = sz3 << z;
    u = (uint32_t)unr[(d - 0x7FC0u) >> 7] + 0x101u;
    d = (0x2000080u - (d * u)) >> 8;
    d = (0x0000080u + (d * u)) >> 8;
    n = (uint32_t)(((uint64_t)n * d + 0x8000u) >> 16);
    return n > 0x1FFFFu ? 0x1FFFFu : n;
}

/* ---- RTPS/RTPT ---- */
static inline __attribute__((always_inline)) int64_t rtp(CPUState *cpu, int v, int sh, int lm, int ultimo)
{
    int32_t vx = lo16(D(v * 2)), vy = hi16(D(v * 2)), vz = lo16(D(v * 2 + 1));
    int64_t x, y, z;
    int64_t n, m0;
    int32_t z12;
    /* V45: só o caminho completo; o rápido (TR pequeno) é rtp_rapido() */
    x = A(1, A(1, A(1, ((int64_t)(int32_t)C(5) * 4096) + mul32(M(cpu, 0, 0, 0), vx))
                    + mul32(M(cpu, 0, 0, 1), vy)) + mul32(M(cpu, 0, 0, 2), vz));
    y = A(2, A(2, A(2, ((int64_t)(int32_t)C(6) * 4096) + mul32(M(cpu, 0, 1, 0), vx))
                    + mul32(M(cpu, 0, 1, 1), vy)) + mul32(M(cpu, 0, 1, 2), vz));
    z = A(3, A(3, A(3, ((int64_t)(int32_t)C(7) * 4096) + mul32(M(cpu, 0, 2, 0), vx))
                    + mul32(M(cpu, 0, 2, 1), vy)) + mul32(M(cpu, 0, 2, 2), vz));

    D(25) = (uint32_t)(int32_t)(x >> sh);
    D(26) = (uint32_t)(int32_t)(y >> sh);
    D(27) = (uint32_t)(int32_t)(z >> sh);
    set_ir(cpu, 1, (int32_t)D(25), lm);
    set_ir(cpu, 2, (int32_t)D(26), lm);
    /* IR3: valor saturado normal, mas a flag usa MAC3 >> 12 (quirk) */
    {
        int32_t m3 = (int32_t)D(27), min = lm ? 0 : -0x8000;
        D(11) = (uint32_t)(m3 < min ? min : m3 > 0x7FFF ? 0x7FFF : m3);
        z12 = (int32_t)(z >> 12);
        if (z12 < -0x8000 || z12 > 0x7FFF) FLAG |= 1u << 22;
    }
    push_sz(cpu, (int32_t)(z >> 12));
    n = dividir(C(26) & 0xFFFFu, D(19) & 0xFFFFu);
    m0 = F(mul32((int32_t)n, (int32_t)D(9)) + (int32_t)C(24));
    {
        int32_t sx = (int32_t)(m0 >> 16);
        m0 = F(mul32((int32_t)n, (int32_t)D(10)) + (int32_t)C(25));
        push_sxy(cpu, sx, (int32_t)(m0 >> 16));
    }
    if (ultimo) {
        m0 = F(mul32((int32_t)n, lo16(C(27))) + (int32_t)C(28));
        D(24) = (uint32_t)(int32_t)m0;
        set_ir0(cpu, (int32_t)(m0 >> 12));
    }
    return n;
}

/* V45: RTPS/RTPT fora do caminho rápido (TR grande ou g_gte_rapido = 0): raro,
 * então fica fora de linha para não inchar cada gte_k_* (cache de instruções). */
static __attribute__((noinline, cold)) void rtp_lento(CPUState *cpu, int tres, int sh, int lm)
{
    if (tres) { rtp(cpu, 0, sh, lm, 0); rtp(cpu, 1, sh, lm, 0); rtp(cpu, 2, sh, lm, 1); }
    else rtp(cpu, 0, sh, lm, 1);
}

/* ---- V45: RTPS/RTPT rápidos ----
 * Mesmo resultado do rtp() no caminho rápido (TR pequeno: os MAC não estouram
 * os 44 bits), mas: a matriz, o TR e as constantes são lidos uma vez; FLAG fica
 * num registro; MAC/IR dos vértices 0 e 1 (que o 3º sobrescreve) e as filas
 * SZ/SXY são gravados só no fim; os zeros à esquerda da divisão saem numa
 * instrução (PLZCW no EE). Conferido no boot contra o caminho completo
 * (gte_autoteste) e no PC por tests/gte_test.c. */
static inline __attribute__((always_inline)) uint32_t clz16_nz(uint32_t v)   /* v em 1..0xFFFF */
{
#ifdef _EE
    uint64_t r;
    /* PLZCW: bits iguais ao bit de sinal no início de cada palavra, menos 1.
     * Palavra positiva: zeros à esquerda (de 32) - 1 = (16 + z16) - 1. */
    __asm__("plzcw %0, %1" : "=r"(r) : "r"((uint64_t)v));
    return (uint32_t)r - 15u;
#else
    return (uint32_t)__builtin_clz(v) - 16u;
#endif
}

static inline __attribute__((always_inline)) uint32_t dividir_r(uint32_t h, uint32_t sz3, uint32_t *fl)
{   /* = dividir(), mas com FLAG local e PLZCW. A duplicação é de propósito: o
     * caminho completo (dividir) fica como referência independente, e o
     * autoteste do boot compara os dois (confere o PLZCW no console).
     * A tabela unr já tem que estar pronta (rtp_rapido garante). */
    uint32_t z, n, d, u;
    if (h >= sz3 * 2u) { *fl |= 1u << 17; return 0x1FFFFu; }
    z = clz16_nz(sz3 & 0xFFFFu);
    n = h << z;
    d = sz3 << z;
    u = (uint32_t)unr[(d - 0x7FC0u) >> 7] + 0x101u;
    d = (0x2000080u - (d * u)) >> 8;
    d = (0x0000080u + (d * u)) >> 8;
    n = (uint32_t)(((uint64_t)n * d + 0x8000u) >> 16);
    return n > 0x1FFFFu ? 0x1FFFFu : n;
}

static inline __attribute__((always_inline)) void f_r(int64_t v, uint32_t *fl)   /* = F() */
{
    if (__builtin_expect((uint64_t)v + 0x80000000ULL >= 0x100000000ULL, 0))
        *fl |= v > 0x7FFFFFFFLL ? 1u << 16 : 1u << 15;
}

static inline __attribute__((always_inline)) void rtp_rapido(CPUState *cpu, const int nv, int sh, int lm)
{   /* nv = 1 (RTPS, vértice 0) ou 3 (RTPT); só com t_pequeno(TR) e g_gte_rapido */
    const int32_t r11 = lo16(C(0)), r12 = hi16(C(0)), r13 = lo16(C(1));
    const int32_t r21 = hi16(C(1)), r22 = lo16(C(2)), r23 = hi16(C(2));
    const int32_t r31 = lo16(C(3)), r32 = hi16(C(3)), r33 = lo16(C(4));
    const int64_t tx = (int64_t)(int32_t)C(5) * 4096, ty = (int64_t)(int32_t)C(6) * 4096,
                  tz = (int64_t)(int32_t)C(7) * 4096;
    const int32_t ofx = (int32_t)C(24), ofy = (int32_t)C(25);
    const uint32_t h = C(26) & 0xFFFFu;
    const int32_t irmin = lm ? 0 : -0x8000;
    uint32_t fl = 0, n = 0, zf[3], sxyf[3];
    int32_t mac1 = 0, mac2 = 0, mac3 = 0, ir1 = 0, ir2 = 0, ir3 = 0;
    int v;
    if (__builtin_expect(!unr_pronta, 0)) unr_iniciar();
    #pragma GCC unroll 3
    for (v = 0; v < nv; v++) {
        const int32_t vx = lo16(D(v * 2)), vy = hi16(D(v * 2)), vz = lo16(D(v * 2 + 1));
        int64_t px, py;
        prod3_par(r11, vx, r12, vy, r13, vz, r21, vx, r22, vy, r23, vz, &px, &py);   /* V60 */
        const int64_t x = tx + px, y = ty + py;
        const int64_t z = tz + prod3(r31, vx, r32, vy, r33, vz);
        int32_t z12 = (int32_t)(z >> 12), sz, sx, sy;
        int64_t m0;
        mac1 = (int32_t)(x >> sh); mac2 = (int32_t)(y >> sh); mac3 = (int32_t)(z >> sh);
        ir1 = mac1;
        if (ir1 < irmin)       { fl |= 1u << 24; ir1 = irmin; }
        else if (ir1 > 0x7FFF) { fl |= 1u << 24; ir1 = 0x7FFF; }
        ir2 = mac2;
        if (ir2 < irmin)       { fl |= 1u << 23; ir2 = irmin; }
        else if (ir2 > 0x7FFF) { fl |= 1u << 23; ir2 = 0x7FFF; }
        ir3 = mac3 < irmin ? irmin : mac3 > 0x7FFF ? 0x7FFF : mac3;   /* quirk: flag pelo z >> 12 */
        if (z12 < -0x8000 || z12 > 0x7FFF) fl |= 1u << 22;
        sz = z12;                                                     /* push_sz */
        if (sz < 0)           { fl |= 1u << 18; sz = 0; }
        else if (sz > 0xFFFF) { fl |= 1u << 18; sz = 0xFFFF; }
        zf[v] = (uint32_t)sz;
        n = dividir_r(h, (uint32_t)sz, &fl);
        {
            int64_t m1;
            mul32_par((int32_t)n, ir1, (int32_t)n, ir2, &m0, &m1);              /* V60 */
            m0 += ofx; f_r(m0, &fl); sx = (int32_t)(m0 >> 16);
            m1 += ofy; f_r(m1, &fl); sy = (int32_t)(m1 >> 16);
        }
        if (sx < -0x400)     { fl |= 1u << 14; sx = -0x400; }       /* push_sxy */
        else if (sx > 0x3FF) { fl |= 1u << 14; sx = 0x3FF; }
        if (sy < -0x400)     { fl |= 1u << 13; sy = -0x400; }
        else if (sy > 0x3FF) { fl |= 1u << 13; sy = 0x3FF; }
        sxyf[v] = ((uint32_t)sy << 16) | ((uint32_t)sx & 0xFFFFu);
    }
    {   /* último vértice: profundidade (MAC0, IR0) */
        int64_t m0 = mul32((int32_t)n, lo16(C(27))) + (int32_t)C(28);
        int32_t i0;
        f_r(m0, &fl);
        D(24) = (uint32_t)(int32_t)m0;
        i0 = (int32_t)(m0 >> 12);
        if (i0 < 0)           { fl |= 1u << 12; i0 = 0; }
        else if (i0 > 0x1000) { fl |= 1u << 12; i0 = 0x1000; }
        D(8) = (uint32_t)i0;
    }
    D(25) = (uint32_t)mac1; D(26) = (uint32_t)mac2; D(27) = (uint32_t)mac3;
    D(9) = (uint32_t)ir1; D(10) = (uint32_t)ir2; D(11) = (uint32_t)ir3;
    if (nv == 3) {
        D(16) = D(19); D(17) = zf[0]; D(18) = zf[1]; D(19) = zf[2];
        D(12) = sxyf[0]; D(13) = sxyf[1]; D(14) = D(15) = sxyf[2];
    } else {
        D(16) = D(17); D(17) = D(18); D(18) = D(19); D(19) = zf[0];
        D(12) = D(13); D(13) = D(14); D(14) = D(15) = sxyf[0];
    }
    FLAG |= fl;
}

/* ---- iluminação e cor ---- */

/* MAC = (matriz * vetor [+ (cv * 4096)]) >> sh; IR saturado */
static inline __attribute__((always_inline)) void mat_vec(CPUState *cpu, unsigned mbase, int32_t vx, int32_t vy, int32_t vz,
                    int64_t t1, int64_t t2, int64_t t3, int sh, int lm)
{
    int64_t r[3]; int l;
    int64_t t[3] = { t1, t2, t3 };
    if (__builtin_expect(g_gte_rapido && t_pequeno((uint32_t)t1, (uint32_t)t2, (uint32_t)t3), 1)) {
        #pragma GCC unroll 3
        for (l = 0; l < 3; l++)
            r[l] = (t[l] * 4096) + prod3(M(cpu, mbase, (unsigned)l, 0), vx, M(cpu, mbase, (unsigned)l, 1), vy,
                                        M(cpu, mbase, (unsigned)l, 2), vz);
    } else
    #pragma GCC unroll 3
    for (l = 0; l < 3; l++)
        r[l] = A(l + 1, A(l + 1, A(l + 1, (t[l] * 4096) + (int64_t)M(cpu, mbase, (unsigned)l, 0) * vx)
                 + (int64_t)M(cpu, mbase, (unsigned)l, 1) * vy) + (int64_t)M(cpu, mbase, (unsigned)l, 2) * vz);
    #pragma GCC unroll 3
    for (l = 0; l < 3; l++)
        set_mac_ir(cpu, l + 1, r[l], sh, lm);
}

static inline __attribute__((always_inline)) void luz(CPUState *cpu, int v, int sh, int lm)        /* L * V */
{
    mat_vec(cpu, 8, lo16(D(v * 2)), hi16(D(v * 2)), lo16(D(v * 2 + 1)), 0, 0, 0, sh, lm);
}

static inline __attribute__((always_inline)) void cor_luz(CPUState *cpu, int sh, int lm)           /* BK + LR * IR */
{
    mat_vec(cpu, 16, (int32_t)D(9), (int32_t)D(10), (int32_t)D(11),
            (int32_t)C(13), (int32_t)C(14), (int32_t)C(15), sh, lm);
}

/* MAC+(FC-MAC)*IR0, a partir de MAC "cru" (sem shift) */
static inline __attribute__((always_inline)) void interpolar(CPUState *cpu, int64_t m1, int64_t m2, int64_t m3, int sh, int lm)
{
    set_mac_ir(cpu, 1, ((int64_t)(int32_t)C(21) * 4096) - m1, sh, 0);
    set_mac_ir(cpu, 2, ((int64_t)(int32_t)C(22) * 4096) - m2, sh, 0);
    set_mac_ir(cpu, 3, ((int64_t)(int32_t)C(23) * 4096) - m3, sh, 0);
    set_mac_ir(cpu, 1, mul32((int32_t)D(9),  (int32_t)D(8)) + m1, sh, lm);
    set_mac_ir(cpu, 2, mul32((int32_t)D(10), (int32_t)D(8)) + m2, sh, lm);
    set_mac_ir(cpu, 3, mul32((int32_t)D(11), (int32_t)D(8)) + m3, sh, lm);
}

static inline __attribute__((always_inline)) void cor_vezes_ir(CPUState *cpu, int sh, int lm, int interp)   /* RGBC * IR */
{
    int64_t m1 = mul32((int32_t)((D(6) & 0xFFu) << 4), (int32_t)D(9));
    int64_t m2 = mul32((int32_t)(((D(6) >> 8) & 0xFFu) << 4), (int32_t)D(10));
    int64_t m3 = mul32((int32_t)(((D(6) >> 16) & 0xFFu) << 4), (int32_t)D(11));
    if (interp) interpolar(cpu, m1, m2, m3, sh, lm);
    else {
        set_mac_ir(cpu, 1, m1, sh, lm);
        set_mac_ir(cpu, 2, m2, sh, lm);
        set_mac_ir(cpu, 3, m3, sh, lm);
    }
}

static inline __attribute__((always_inline)) void nc(CPUState *cpu, int v, int sh, int lm)     /* NCS */
{
    luz(cpu, v, sh, lm); cor_luz(cpu, sh, lm); push_cor(cpu);
}
static inline __attribute__((always_inline)) void ncc(CPUState *cpu, int v, int sh, int lm)    /* NCCS */
{
    luz(cpu, v, sh, lm); cor_luz(cpu, sh, lm); cor_vezes_ir(cpu, sh, lm, 0); push_cor(cpu);
}
static inline __attribute__((always_inline)) void ncd(CPUState *cpu, int v, int sh, int lm)    /* NCDS */
{
    luz(cpu, v, sh, lm); cor_luz(cpu, sh, lm); cor_vezes_ir(cpu, sh, lm, 1); push_cor(cpu);
}

static inline __attribute__((always_inline)) void dpc(CPUState *cpu, uint32_t rgb, int sh, int lm) /* DPCS/DPCT */
{
    interpolar(cpu, (int64_t)(rgb & 0xFFu) << 16, (int64_t)((rgb >> 8) & 0xFFu) << 16,
               (int64_t)((rgb >> 16) & 0xFFu) << 16, sh, lm);
    push_cor(cpu);
}

/* ---- MVMVA ---- */
static inline __attribute__((always_inline)) void mvmva(CPUState *cpu, uint32_t cmd, int sh, int lm)
{
    unsigned mx = (cmd >> 17) & 3u, vv = (cmd >> 15) & 3u, cv = (cmd >> 13) & 3u;
    int32_t v[3], m[9], t[3] = { 0, 0, 0 };
    int i, l;

    if (vv == 3) { v[0] = (int32_t)D(9); v[1] = (int32_t)D(10); v[2] = (int32_t)D(11); }
    else { v[0] = lo16(D(vv * 2)); v[1] = hi16(D(vv * 2)); v[2] = lo16(D(vv * 2 + 1)); }

    if (mx == 3) {                               /* matriz "reservada" (lixo do hardware) */
        int32_t r = (int32_t)((D(6) & 0xFFu) << 4);
        m[0] = -r; m[1] = r; m[2] = (int32_t)D(8);
        m[3] = m[4] = m[5] = M(cpu, 0, 0, 2);
        m[6] = m[7] = m[8] = M(cpu, 0, 1, 1);
    } else {
        unsigned base = mx == 0 ? 0u : mx == 1 ? 8u : 16u;
        #pragma GCC unroll 9
        for (i = 0; i < 9; i++) m[i] = M(cpu, base, (unsigned)i / 3u, (unsigned)i % 3u);
    }
    if (cv == 0) { t[0] = (int32_t)C(5);  t[1] = (int32_t)C(6);  t[2] = (int32_t)C(7); }
    if (cv == 1) { t[0] = (int32_t)C(13); t[1] = (int32_t)C(14); t[2] = (int32_t)C(15); }
    if (cv == 2) { t[0] = (int32_t)C(21); t[1] = (int32_t)C(22); t[2] = (int32_t)C(23); }

    #pragma GCC unroll 9

    for (l = 0; l < 3; l++) {
        int64_t r;
        if (cv != 2 && g_gte_rapido && t_pequeno((uint32_t)t[0], (uint32_t)t[1], (uint32_t)t[2]))
            r = ((int64_t)t[l] * 4096) + prod3(m[l * 3], v[0], m[l * 3 + 1], v[1], m[l * 3 + 2], v[2]);
        else if (cv == 2) {
            /* bug do FC: a 1ª coluna só afeta as flags */
            int64_t lixo = A(l + 1, ((int64_t)t[l] * 4096) + mul32(m[l * 3], v[0]));
            (void)lim_ir(l + 1, (int32_t)(lixo >> sh), 0);
            r = A(l + 1, A(l + 1, mul32(m[l * 3 + 1], v[1])) + mul32(m[l * 3 + 2], v[2]));
        } else {
            r = A(l + 1, A(l + 1, A(l + 1, ((int64_t)t[l] * 4096) + mul32(m[l * 3], v[0]))
                + mul32(m[l * 3 + 1], v[1])) + mul32(m[l * 3 + 2], v[2]));
        }
        set_mac_ir(cpu, l + 1, r, sh, lm);
    }
}

static inline __attribute__((always_inline)) void gte_corpo(CPUState *cpu, uint32_t cmd);
void gte_execute(CPUState *cpu, uint32_t cmd) { gte_corpo(cpu, cmd); }

static inline __attribute__((always_inline)) void gte_corpo(CPUState *cpu, uint32_t cmd)
{
    int sh = (cmd & (1u << 19)) ? 12 : 0;
    int lm = (cmd & (1u << 10)) ? 1 : 0;
    int i;

    FLAG = 0;
    switch (cmd & 0x3Fu) {
    case 0x01:                                                         /* RTPS */
        if (__builtin_expect(g_gte_rapido && t_pequeno(C(5), C(6), C(7)), 1)) rtp_rapido(cpu, 1, sh, lm);
        else rtp_lento(cpu, 0, sh, lm);
        break;
    case 0x30:                                                         /* RTPT */
        if (__builtin_expect(g_gte_rapido && t_pequeno(C(5), C(6), C(7)), 1)) rtp_rapido(cpu, 3, sh, lm);
        else rtp_lento(cpu, 1, sh, lm);
        break;
    case 0x06: {                                                       /* NCLIP */
        int32_t x0 = lo16(D(12)), y0 = hi16(D(12)), x1 = lo16(D(13)), y1 = hi16(D(13));
        int32_t x2 = lo16(D(14)), y2 = hi16(D(14));
        D(24) = (uint32_t)(int32_t)F(mul32(x0, y1) + mul32(x1, y2) + mul32(x2, y0)
                                     - mul32(x0, y2) - mul32(x1, y0) - mul32(x2, y1));
        break; }
    case 0x0C: {                                                       /* OP */
        int32_t d1 = M(cpu, 0, 0, 0), d2 = M(cpu, 0, 1, 1), d3 = M(cpu, 0, 2, 2);
        int32_t i1 = (int32_t)D(9), i2 = (int32_t)D(10), i3 = (int32_t)D(11);
        set_mac_ir(cpu, 1, mul32(i3, d2) - mul32(i2, d3), sh, lm);
        set_mac_ir(cpu, 2, mul32(i1, d3) - mul32(i3, d1), sh, lm);
        set_mac_ir(cpu, 3, mul32(i2, d1) - mul32(i1, d2), sh, lm);
        break; }
    case 0x10: dpc(cpu, D(6), sh, lm); break;                          /* DPCS */
    case 0x2A: for (i = 0; i < 3; i++) dpc(cpu, D(20), sh, lm); break; /* DPCT */
    case 0x11:                                                         /* INTPL */
        interpolar(cpu, (int64_t)(int32_t)D(9) * 4096, (int64_t)(int32_t)D(10) * 4096,
                   (int64_t)(int32_t)D(11) * 4096, sh, lm);
        push_cor(cpu);
        break;
    case 0x12: mvmva(cpu, cmd, sh, lm); break;                         /* MVMVA */
    case 0x13: ncd(cpu, 0, sh, lm); break;                             /* NCDS */
    case 0x16: for (i = 0; i < 3; i++) ncd(cpu, i, sh, lm); break;     /* NCDT */
    case 0x14:                                                         /* CDP */
        cor_luz(cpu, sh, lm); cor_vezes_ir(cpu, sh, lm, 1); push_cor(cpu); break;
    case 0x1B: ncc(cpu, 0, sh, lm); break;                             /* NCCS */
    case 0x3F: for (i = 0; i < 3; i++) ncc(cpu, i, sh, lm); break;     /* NCCT */
    case 0x1C:                                                         /* CC */
        cor_luz(cpu, sh, lm); cor_vezes_ir(cpu, sh, lm, 0); push_cor(cpu); break;
    case 0x1E: nc(cpu, 0, sh, lm); break;                              /* NCS */
    case 0x20: for (i = 0; i < 3; i++) nc(cpu, i, sh, lm); break;      /* NCT */
    case 0x28:                                                         /* SQR */
        for (i = 1; i <= 3; i++)
            set_mac_ir(cpu, i, mul32((int32_t)D(8 + i), (int32_t)D(8 + i)), sh, lm);
        break;
    case 0x29: cor_vezes_ir(cpu, sh, lm, 1); push_cor(cpu); break;     /* DCPL */
    case 0x2D: case 0x2E: {                                            /* AVSZ3 / AVSZ4 */
        int64_t m0;
        uint32_t s1 = D(17) & 0xFFFFu, s2 = D(18) & 0xFFFFu, s3 = D(19) & 0xFFFFu;
        if ((cmd & 0x3Fu) == 0x2D)
            m0 = F(mul32(lo16(C(29)), (int32_t)(s1 + s2 + s3)));
        else
            m0 = F(mul32(lo16(C(30)), (int32_t)((D(16) & 0xFFFFu) + s1 + s2 + s3)));
        D(24) = (uint32_t)(int32_t)m0;
        {
            int32_t o = (int32_t)(m0 >> 12);
            if (o < 0)      { FLAG |= 1u << 18; o = 0; }
            if (o > 0xFFFF) { FLAG |= 1u << 18; o = 0xFFFF; }
            D(7) = (uint32_t)o;
        }
        break; }
    case 0x3D:                                                         /* GPF */
        for (i = 1; i <= 3; i++)
            set_mac_ir(cpu, i, mul32((int32_t)D(8), (int32_t)D(8 + i)), sh, lm);
        push_cor(cpu);
        break;
    case 0x3E:                                                         /* GPL */
        for (i = 1; i <= 3; i++)
            set_mac_ir(cpu, i, (int64_t)((uint64_t)(int64_t)(int32_t)D(24 + i) << sh) +
                       mul32((int32_t)D(8), (int32_t)D(8 + i)), sh, lm);
        push_cor(cpu);
        break;
    default: break;                                                    /* comando inválido: nada */
    }
    if (FLAG & 0x7F87E000u) FLAG |= 0x80000000u;
    C(31) = FLAG;
}

/* V30: um wrapper por comando que o jogo usa (opcode constante). Com o
 * comando fixo o compilador resolve sf/lm/matriz/vetor/translação e corta
 * a decodificação e os desvios; o código gerado e o nativo chamam estes. */
#define GTE_K(x) void gte_k_##x(CPUState *cpu) { gte_corpo(cpu, 0x##x##u); }
#ifdef _EE
void gte_c_280030(CPUState *cpu) __attribute__((used));
#define gte_k_280030 gte_c_280030       /* o RTPT de todo dia é o de baixo; este fica para os casos raros */
#endif
GTE_LISTA_K(GTE_K)
#undef gte_k_280030
#undef GTE_K

#ifdef _EE
/* ---- RTPT (0x280030) em MMI ----
 * O comando mais usado na luta do Tekken 3. O C aberto três vezes tinha 3268 bytes (51 linhas do cache de instruções) e
 * um desvio por limite; aqui os três vértices passam pelo mesmo laço, sem desvio, com as três linhas da matriz juntas.
 *
 * Vale quando (senão, vai para a versão em C, gte_c_280030):
 *  - |TR| < 2^30 e todo |elemento da matriz| < 0x4000: a soma dos três produtos cabe em 32 bits (< 3 * 2^14 * 2^15) e
 *    (TR * 4096 + soma) >> 12 = TR + (soma >> 12), exato;
 *  - a divisão não estoura (H < 2 * SZ) e o MAC0 cabe em 32 bits.
 * IR1-3 e SZ são limitados juntos (4 palavras), SX e SY também; o que o limite mudou fica acumulado e só vira FLAG no
 * fim, fora do caminho comum. Deslocamentos de CPUState conferidos abaixo. */
_Static_assert(__builtin_offsetof(CPUState, gte_data) == 268 && __builtin_offsetof(CPUState, gte_ctrl) == 396 &&
               __builtin_offsetof(__typeof__(gte_tab), pronto) == 64 &&
               __builtin_offsetof(__typeof__(gte_tab), inv) == 68, "gte.c: o RTPT em MMI usa estes deslocamentos");
/* $4 vértice (cpu + 8v)  $5 gte_tab  $6 filas (cpu + 4v)  $7 cpu + 24  $8 TR (x y z z)  $9 linhas 2:1  $10 linha 3:3
 * $11/$12 limites de IR e SZ  $13/$14 OFX/OFY  $15 H  $20/$21 limites de SX/SY  $24 IR/SZ mudou  $25 SX/SY mudou
 * $1 MAC0 estourou  $16 MAC  $17 IR e SZ  $18 quociente */
__asm__(
"   .text\n   .align 6\n   .globl gte_k_280030\n   .ent gte_k_280030\ngte_k_280030:\n"
"   .set push\n   .set noreorder\n   .set noat\n"
"   lui $5, %hi(gte_tab)\n"
"   addiu $5, $5, %lo(gte_tab)\n"
"   lw $2, 64($5)\n"
"   ld $9, 400($4)\n"                    /* R13 R21 R22 R23 */
"   ld $10, 408($4)\n"                   /* R31 R32 R33 -- */
"   lwu $3, 396($4)\n"                   /* R11 R12 */
"   ld $8, 416($4)\n"                    /* TRX TRY */
"   beqz $2, 8f\n"
"   lwu $24, 424($4)\n"                  /* TRZ */
"   andi $25, $9, 0xFFFF\n"
"   dsll32 $25, $25, 0\n"
"   or $3, $3, $25\n"
"   dsrl $9, $9, 16\n"
"   pcpyld $9, $9, $3\n"                 /* R11 R12 R13 0 | R21 R22 R23 0 */
"   dsll $10, $10, 16\n"
"   dsrl $10, $10, 16\n"
"   pcpyld $10, $10, $10\n"              /* R31 R32 R33 0, duas vezes */
"   pextlw $24, $24, $24\n"
"   pcpyld $8, $24, $8\n"
"   pabsh $2, $9\n"                      /* a matriz e o TR são pequenos? */
"   pabsh $3, $10\n"
"   por $2, $2, $3\n"
"   psrlh $2, $2, 14\n"
"   pabsw $3, $8\n"
"   psrlw $3, $3, 30\n"
"   por $2, $2, $3\n"
"   pcpyud $3, $2, $2\n"
"   or $2, $2, $3\n"
"   bnez $2, 8f\n"
"   addiu $7, $4, 24\n"
"   addiu $sp, $sp, -48\n"
"   sd $16, 0($sp)\n"
"   sd $17, 8($sp)\n"
"   sd $18, 16($sp)\n"
"   sd $19, 24($sp)\n"
"   sd $20, 32($sp)\n"
"   sd $21, 40($sp)\n"
"   lw $2, 344($4)\n"                    /* SZ0 = SZ3 */
"   lw $13, 492($4)\n"
"   lw $14, 496($4)\n"
"   lhu $15, 500($4)\n"
"   sw $2, 332($4)\n"
"   lq $11, 0($5)\n"
"   lq $12, 16($5)\n"
"   lq $20, 32($5)\n"
"   lq $21, 48($5)\n"
"   por $24, $0, $0\n"
"   por $25, $0, $0\n"
"   move $1, $0\n"
"   move $6, $4\n"
"1: lwu $3, 272($4)\n"                   /* VZ */
"   lwu $2, 268($4)\n"                   /* VX VY */
"   dsll32 $3, $3, 0\n"
"   or $2, $2, $3\n"
"   pcpyld $2, $2, $2\n"
"   phmadh $3, $9, $2\n"                 /* x: a b | y: a b */
"   phmadh $2, $10, $2\n"                /* z: a b | z: a b */
"   pexcw $3, $3\n"
"   pexcw $2, $2\n"
"   pcpyld $16, $2, $3\n"
"   pcpyud $3, $3, $2\n"
"   paddw $16, $16, $3\n"
"   psraw $16, $16, 12\n"
"   paddw $16, $16, $8\n"                /* MAC1 MAC2 MAC3 MAC3 */
"   pminw $17, $16, $11\n"
"   pmaxw $17, $17, $12\n"               /* IR1 IR2 IR3 SZ */
"   pxor $2, $16, $17\n"
"   por $24, $24, $2\n"
"   pcpyud $19, $17, $17\n"
"   dsrl32 $19, $19, 0\n"
"   sll $2, $19, 1\n"
"   sltu $2, $15, $2\n"
"   beqz $2, 7f\n"                       /* H >= 2 * SZ: a divisão estoura */
"   sw $19, 336($6)\n"
"   plzcw $3, $19\n"                     /* = dividir_r() */
"   addiu $3, $3, -15\n"
"   sllv $18, $15, $3\n"
"   sllv $19, $19, $3\n"
"   addiu $2, $19, -0x7FC0\n"
"   srl $2, $2, 7\n"
"   addu $2, $2, $5\n"
"   lbu $2, 68($2)\n"
"   lui $3, 0x200\n"
"   addiu $2, $2, 0x101\n"
"   mult $19, $19, $2\n"
"   addiu $3, $3, 0x80\n"
"   subu $3, $3, $19\n"
"   srl $3, $3, 8\n"
"   mult $3, $3, $2\n"
"   ori $2, $0, 0x8000\n"
"   addiu $3, $3, 0x80\n"
"   srl $3, $3, 8\n"
"   mult $18, $3\n"
"   lui $3, 1\n"
"   ori $3, $3, 0xFFFF\n"
"   pmfhl.lw $18\n"
"   daddu $18, $18, $2\n"
"   dsrl $18, $18, 16\n"
"   sltu $2, $3, $18\n"
"   movn $18, $3, $2\n"
"   dsra32 $2, $17, 0\n"
"   mult $18, $17\n"                     /* os dois multiplicadores: n * IR1 e n * IR2 */
"   mult1 $18, $2\n"
"   pmfhl.lw $2\n"
"   pcpyud $3, $2, $2\n"
"   daddu $2, $2, $13\n"
"   daddu $3, $3, $14\n"
"   sll $19, $2, 0\n"
"   xor $19, $19, $2\n"
"   or $1, $1, $19\n"
"   sll $19, $3, 0\n"
"   xor $19, $19, $3\n"
"   or $1, $1, $19\n"
"   dsra $2, $2, 16\n"
"   dsra $3, $3, 16\n"
"   pextlw $2, $3, $2\n"
"   pminw $3, $2, $20\n"
"   pmaxw $3, $3, $21\n"
"   pxor $2, $2, $3\n"
"   por $25, $25, $2\n"
"   ppach $3, $0, $3\n"
"   addiu $4, $4, 8\n"
"   sw $3, 316($6)\n"
"   bne $4, $7, 1b\n"
"   addiu $6, $6, 4\n"
"   addiu $4, $4, -24\n"
"   lh $2, 504($4)\n"                    /* DQA, DQB */
"   sw $3, 328($4)\n"                    /* SXYP = SXY2 */
"   lw $3, 508($4)\n"
"   mult $18, $2\n"
"   pmfhl.lw $2\n"
"   daddu $2, $2, $3\n"
"   sll $3, $2, 0\n"
"   xor $3, $3, $2\n"
"   or $1, $1, $3\n"
"   bnez $1, 7f\n"
"   ori $19, $0, 0x1000\n"
"   sw $2, 364($4)\n"                    /* MAC0 */
"   dsra $2, $2, 12\n"
"   pmaxw $3, $2, $0\n"
"   pminw $3, $3, $19\n"
"   xor $19, $2, $3\n"
"   sw $3, 300($4)\n"                    /* IR0 */
"   dsra32 $2, $16, 0\n"
"   sw $16, 368($4)\n"
"   sw $2, 372($4)\n"
"   pcpyud $2, $16, $16\n"
"   sw $2, 376($4)\n"
"   dsra32 $2, $17, 0\n"
"   sw $17, 304($4)\n"
"   sw $2, 308($4)\n"
"   pcpyud $2, $17, $17\n"
"   sw $2, 312($4)\n"
"   pcpyud $3, $24, $24\n"
"   or $2, $3, $24\n"
"   or $2, $2, $25\n"
"   or $2, $2, $19\n"
"   bnezl $2, 5f\n"
"   sll $2, $24, 0\n"
"4: sw $2, 520($4)\n"                    /* FLAG */
"   ld $16, 0($sp)\n"
"   ld $17, 8($sp)\n"
"   ld $18, 16($sp)\n"
"   ld $19, 24($sp)\n"
"   ld $20, 32($sp)\n"
"   ld $21, 40($sp)\n"
"   jr $31\n"
"   addiu $sp, $sp, 48\n"
"5: sltu $2, $0, $2\n"                   /* algum limite valeu: IR1 IR2 IR3 SZ SX SY IR0 = bits 24 23 22 18 14 13 12 */
"   sll $2, $2, 24\n"
"   dsrl32 $5, $24, 0\n"
"   sltu $5, $0, $5\n"
"   sll $5, $5, 23\n"
"   or $2, $2, $5\n"
"   sll $5, $3, 0\n"
"   sltu $5, $0, $5\n"
"   sll $5, $5, 22\n"
"   or $2, $2, $5\n"
"   dsrl32 $5, $3, 0\n"
"   sltu $5, $0, $5\n"
"   sll $5, $5, 18\n"
"   or $2, $2, $5\n"
"   sll $5, $25, 0\n"
"   sltu $5, $0, $5\n"
"   sll $5, $5, 14\n"
"   or $2, $2, $5\n"
"   dsrl32 $5, $25, 0\n"
"   sltu $5, $0, $5\n"
"   sll $5, $5, 13\n"
"   or $2, $2, $5\n"
"   sltu $5, $0, $19\n"
"   sll $5, $5, 12\n"
"   or $2, $2, $5\n"
"   lui $5, 0x7F87\n"
"   ori $5, $5, 0xE000\n"
"   and $5, $5, $2\n"
"   sltu $5, $0, $5\n"
"   sll $5, $5, 31\n"
"   b 4b\n"
"   or $2, $2, $5\n"
"7: addiu $4, $7, -24\n"                 /* desfaz (SZ3 está guardado em SZ0) e refaz em C */
"   lw $2, 332($4)\n"
"   sw $2, 344($4)\n"
"   ld $16, 0($sp)\n"
"   ld $17, 8($sp)\n"
"   ld $18, 16($sp)\n"
"   ld $19, 24($sp)\n"
"   ld $20, 32($sp)\n"
"   ld $21, 40($sp)\n"
"   addiu $sp, $sp, 48\n"
"8: j gte_c_280030\n"
"   nop\n"
"   .set pop\n   .end gte_k_280030\n   .size gte_k_280030, .-gte_k_280030\n");
#endif

/* Gancho do código gerado (precisão de vértices no PC): no PS2 não faz nada;
 * a escrita na RAM já foi feita pelo SWC2. */
void gte_precision_store_word(uint32_t addr, uint8_t reg)
{
    (void)addr; (void)reg;
}

#ifdef _EE
#include <string.h>
/* Autoteste no boot: caminho rápido x caminho completo em estados aleatórios
 * (confere no console o PLZCW e os dois multiplicadores). Qualquer diferença
 * deixa o caminho completo ligado. */
void gte_autoteste(void)
{
    unsigned i, k;
    {   /* autoteste: caminho rápido x caminho completo, estados aleatórios */
        static const uint32_t ops[] = {0x01,0x12,0x13,0x16,0x1B,0x1C,0x1E,0x20,0x30,0x3F,0x14};
        static CPUState a, b;
        uint32_t sem = 1234567u; unsigned long dif = 0;
        for (k = 0; k < 20000u; k++) {
            uint32_t cmd;
            for (i = 0; i < 32; i++) {
                sem = sem * 1103515245u + 12345u; a.gte_data[i] = sem ^ (sem >> 13);
                sem = sem * 1103515245u + 12345u; a.gte_ctrl[i] = sem ^ (sem >> 11);
                if (k & 1) { a.gte_data[i] &= 0x0FFF0FFFu; a.gte_ctrl[i] &= 0x0FFF0FFFu; }
            }
            for (i = 1; i < 12; i++) if (i == 1 || i == 3 || i == 5 || (i >= 8 && i <= 11))
                a.gte_data[i] = (uint32_t)(int32_t)(int16_t)a.gte_data[i];
            sem = sem * 1103515245u + 12345u;
            /* V45: bits 13..24 (cv, v, mx, sf do MVMVA); antes 17..24 deixava cv/v de fora */
            cmd = ops[(sem >> 8) % (sizeof ops / sizeof ops[0])] | (sem & 0x1FFE000u) | ((sem << 3) & (1u << 10));
            b = a;
            g_gte_rapido = 1; gte_execute(&a, cmd);
            g_gte_rapido = 0; gte_execute(&b, cmd);
            if (memcmp(a.gte_data, b.gte_data, sizeof a.gte_data) || memcmp(a.gte_ctrl, b.gte_ctrl, sizeof a.gte_ctrl))
                dif++;
        }
        /* o RTPT em MMI: contas de jogo (matriz e TR pequenos, vértices com sinal) e, a cada 4, valores soltos */
        for (k = 0; k < 20000u; k++) {
            for (i = 0; i < 32; i++) {
                sem = sem * 1103515245u + 12345u; a.gte_data[i] = sem ^ (sem >> 13);
                sem = sem * 1103515245u + 12345u; a.gte_ctrl[i] = sem ^ (sem >> 11);
            }
            a.gte_ctrl[4] = (uint32_t)lo16(a.gte_ctrl[4]);
            for (i = 1; i < 6; i += 2) a.gte_data[i] = (uint32_t)lo16(a.gte_data[i]);
            if (k & 3u) {
                for (i = 0; i < 5; i++) {
                    int32_t lo = lo16(a.gte_ctrl[i]) >> (k & 4u ? 3 : 2), hi = hi16(a.gte_ctrl[i]) >> (k & 4u ? 3 : 2);
                    a.gte_ctrl[i] = i == 4 ? (uint32_t)lo : ((uint32_t)hi << 16) | ((uint32_t)lo & 0xFFFFu);
                }
                for (i = 5; i < 8; i++) a.gte_ctrl[i] = (uint32_t)((int32_t)a.gte_ctrl[i] >> (k & 8u ? 18 : 15));
                if (k & 8u) a.gte_ctrl[7] = (a.gte_ctrl[7] & 0x3FFFu) + 0x800u;
                for (i = 0; i < 6; i++) if (k & 16u) {
                    int32_t lo = lo16(a.gte_data[i]) >> 5, hi = hi16(a.gte_data[i]) >> 5;
                    a.gte_data[i] = i & 1u ? (uint32_t)lo : ((uint32_t)hi << 16) | ((uint32_t)lo & 0xFFFFu);
                }
                a.gte_ctrl[24] = 184u << 16; a.gte_ctrl[25] = 240u << 16; a.gte_ctrl[26] &= 0x7FFu;
                a.gte_ctrl[28] = (uint32_t)((int32_t)a.gte_ctrl[28] >> 6);
            }
            b = a;
            gte_k_280030(&a);
            g_gte_rapido = 0; gte_execute(&b, 0x280030u); g_gte_rapido = 1;
            if (memcmp(a.gte_data, b.gte_data, sizeof a.gte_data) || memcmp(a.gte_ctrl, b.gte_ctrl, sizeof a.gte_ctrl))
                dif++;
        }
        g_gte_rapido = dif == 0;   /* qualquer diferença: fica no caminho completo */
        gte_tab.pronto = dif == 0;
    }
}
#endif
