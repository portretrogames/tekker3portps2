/* mdec.c — ver mdec.h. */
#include "mdec.h"
#include "ram.h"
#ifdef KIT_VIDEO640
#include "video640.h"
#endif

#include <string.h>

#define ENTRADA_MAX 0x10000u            /* palavras de parâmetro (16 bits) */
#define SAIDA_MAX   (0x20000u)          /* palavras de saída (512 KB) */

static uint32_t entrada[ENTRADA_MAX];
static uint32_t saida[SAIDA_MAX];
static uint32_t sai_ini, sai_fim;       /* fila de saída: [ini, fim) */

static uint32_t cmd;                    /* comando atual */
static uint32_t faltam;                 /* parâmetros que ainda faltam */
static uint32_t recebidos;
static uint32_t controle;               /* bits 29/30 do registrador de controle */

static uint8_t  q_luma[64], q_croma[64];
static int16_t  escala[64];

static uint32_t pend_madr, pend_palavras;   /* DMA1 esperando dados */

/* V48: decodificação em andamento (sob demanda, ver dec_continuar) */
static struct {
    int ativo;                          /* ainda há entrada para decodificar */
    uint32_t prof;                      /* 0=4 bits, 1=8, 2=24, 3=15 */
    int sem_sinal;
    uint16_t bit15;
    uint32_t pos, total;                /* em halfwords da entrada */
    uint32_t pretas;                    /* video640: palavras em 0 a entregar no lugar da imagem do MDEC */
} dec;

static const uint8_t zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

void ps2_mdec_reset(void)
{
    dec.ativo = 0;                      /* V48: descarta a decodificação pendente */
    dec.pretas = 0;
    cmd = 0; faltam = 0; recebidos = 0;
    sai_ini = sai_fim = 0;
    pend_palavras = 0;
}

/* ---------------- decodificação ---------------- */

static int s10(uint32_t n) { return (int)((n & 0x3FFu) ^ 0x200u) - 0x200; }
static int lim(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

/* V48: a tabela de escala já deslocada (o IDCT usa escala >> 3), calculada
 * quando a tabela chega e não a cada multiplicação. */
static int16_t esc3[64] __attribute__((aligned(16)));   /* 0.37.0: alinhada (MMI) */

/* Lê um bloco RLE (halfwords) a partir de *pos. 0 se os dados acabaram.
 * V48: *col recebe as colunas (bit = índice & 7) que têm coeficiente
 * diferente de zero; o IDCT pula as outras. */
static int rle_bloco(int16_t *blk, const uint8_t *qt, uint32_t *pos, uint32_t total,
                     unsigned *col)
{
    const uint16_t *src = (const uint16_t *)entrada;
    uint32_t n;
    int k, q, val;
    unsigned c = 0;

    do {
        if (*pos >= total) return 0;
        n = src[(*pos)++];
    } while (n == 0xFE00u);
    memset(blk, 0, 64 * sizeof(int16_t));
    q = (int)((n >> 10) & 0x3Fu);
    k = 0;
    val = s10(n) * qt[0];
    for (;;) {
        int i;
        if (q == 0) val = s10(n) * 2;
        val = lim(val, -0x400, 0x3FF);
        i = q ? zigzag[k] : k;
        blk[i] = (int16_t)val;
        if (val) c |= 1u << (i & 7);
        /* 0.19.0: no console o bloco acaba ao escrever o coeficiente 63, mesmo sem o código de fim (FE00h)
         * (psx-spx; ps1-tests mdec/frame). O kit continuava lendo e tomava o DC do bloco seguinte como AC: um vídeo
         * sem FE00 depois do coeficiente 63 sai picotado. Com o FE00 (o codificador da Sony sempre põe) os dois
         * dão o mesmo resultado. -DKIT_MDEC_FIM_63 liga o jeito do console; desligado até o port (Tekken:
         * tests/mdec_test.c compara com o jeito antigo) acertar o teste dele. */
#ifdef KIT_MDEC_FIM_63
        if (k >= 63) break;
#endif
        if (*pos >= total) break;
        n = src[(*pos)++];
        k += (int)((n >> 10) & 0x3Fu) + 1;
        if (k > 63) break;
        val = (s10(n) * qt[k] * q + 4) >> 3;
    }
    *col = c;
    return 1;
}

/* IDCT em duas passadas, com as mesmas contas e arredondamentos de antes
 * (psx-spx): tmp[x+y*8] = (soma_z blk[y+z*8] * E[x+z*8] + 0xFFF) >> 13 e
 * depois blk[x+y*8] = (soma_z tmp[y+z*8] * E[x+z*8] + 0xFFF) >> 13, com
 * E = escala >> 3. V48: só entram os termos que podem ser diferentes de zero
 * — na 1a passada, os coeficientes não nulos das colunas de 'col' (uma
 * coluna toda zero dá tmp zero); na 2a, só essas colunas de tmp. Os blocos do
 * vídeo têm em média ~3 colunas e poucos coeficientes, então em vez de 1024
 * multiplicações por bloco ficam ~200. Somar zeros a menos não muda nada
 * (inteiros, sem estouro). */
/* 0.37.0 (vídeo da abertura do Yu-Gi-Oh a ~12 quadros/s no PS2 real; o IDCT era 15% do tempo): metade
 * das multiplicações, resultado igual bit a bit. Na tabela de escala do PS1 (a do DCT) as linhas pares são
 * simétricas, E[z][7-x] = E[z][x], e nas ímpares o espelho é o complemento (E707h = ~18F8h), ou seja
 * E[z][x] + E[z][7-x] = c[z], o mesmo para toda a linha (-1; depois do >> 3 continua assim). Então cada
 * coeficiente v != 0 só precisa dos produtos das saídas 0..3: na linha par v*E[z][7-x] = v*E[z][x]; na ímpar
 * v*E[z][7-x] = v*c[z] - v*E[z][x]. São os mesmos inteiros das somas de antes, só agrupados: 4 ou 5
 * multiplicações por coeficiente em vez de 8, mantendo o pulo dos zeros (os blocos do vídeo têm poucos
 * coeficientes; somar tudo, sem pular zeros, saiu mais lento no PS2). A forma da tabela é conferida quando ela
 * chega (tabela_conferir); com uma tabela diferente fica o caminho antigo. */
static int idct_somadif;
static int32_t ic[4];                   /* linhas ímpares z = 1,3,5,7: E[z][x] + E[z][7-x] */

static void tabela_conferir(void)
{
    int z, x, ok = 1;
    for (z = 0; z < 8; z++)
        for (x = 0; x < 4; x++) {
            int32_t e = esc3[z * 8 + x], m = esc3[z * 8 + 7 - x];
            if (!(z & 1)) { if (m != e) ok = 0; }
            else {
                if (e + m != esc3[z * 8] + esc3[z * 8 + 7]) ok = 0;
                ic[z >> 1] = e + m;
            }
        }
    idct_somadif = ok;
}

/* uma passada: s[x] = soma_z in[z * passo] * E[x + z*8] para as entradas z de zmask, gravando
 * (s + 0xFFF) >> 13 em o[0..7] */
#define IDCT_PASSO(ENTRADA, ZMASK, SAIDA, TIPO) do {                                          \
        int32_t a0 = 0, a1 = 0, a2 = 0, a3 = 0, b0 = 0, b1 = 0, b2 = 0, b3 = 0, c = 0;        \
        int z_;                                                                            \
        for (z_ = 0; z_ < 8; z_ += 2) {                                                    \
            int32_t v = ((ZMASK) >> z_) & 1u ? (int32_t)(ENTRADA(z_)) : 0;                   \
            const int16_t *e = &esc3[z_ * 8];                                              \
            if (!v) continue;                                                              \
            a0 += v * e[0]; a1 += v * e[1]; a2 += v * e[2]; a3 += v * e[3];                \
        }                                                                                  \
        for (z_ = 1; z_ < 8; z_ += 2) {                                                    \
            int32_t v = ((ZMASK) >> z_) & 1u ? (int32_t)(ENTRADA(z_)) : 0;                   \
            const int16_t *e = &esc3[z_ * 8];                                              \
            if (!v) continue;                                                              \
            b0 += v * e[0]; b1 += v * e[1]; b2 += v * e[2]; b3 += v * e[3];                \
            c += v * ic[z_ >> 1];                                                          \
        }                                                                                  \
        SAIDA[0] = (TIPO)((a0 + b0 + 0xFFF) >> 13); SAIDA[7] = (TIPO)((a0 + c - b0 + 0xFFF) >> 13); \
        SAIDA[1] = (TIPO)((a1 + b1 + 0xFFF) >> 13); SAIDA[6] = (TIPO)((a1 + c - b1 + 0xFFF) >> 13); \
        SAIDA[2] = (TIPO)((a2 + b2 + 0xFFF) >> 13); SAIDA[5] = (TIPO)((a2 + c - b2 + 0xFFF) >> 13); \
        SAIDA[3] = (TIPO)((a3 + b3 + 0xFFF) >> 13); SAIDA[4] = (TIPO)((a3 + c - b3 + 0xFFF) >> 13); \
    } while (0)

static void idct_rapida(int16_t *blk, unsigned col)
{
    int32_t t1[8][8];                      /* t1[y][x] = tmp[x + y*8] (como em idct) */
    int y;
    for (y = 0; y < 8; y++) {
        int32_t *t = t1[y];
        if (!((col >> y) & 1u)) continue;  /* coluna toda zero: tmp zero, a 2a passada não a lê */
#define ENT1(z) blk[y + (z) * 8]
        IDCT_PASSO(ENT1, 0xFFu, t, int32_t);
#undef ENT1
    }
    for (y = 0; y < 8; y++) {
        int16_t *o = &blk[y * 8];
#define ENT2(z) t1[z][y]
        IDCT_PASSO(ENT2, col, o, int16_t);
#undef ENT2
    }
}
#undef IDCT_PASSO

static void idct_c(int16_t *blk, unsigned col)
{
    int32_t t1[8][8];                      /* t1[y][x] = tmp[x + y*8] */
    int zc[8], nc = 0, i, y, z;
    if (!col) return;                      /* bloco todo zero: a saída é zero */
    if (idct_somadif) { idct_rapida(blk, col); return; }
    for (i = 0; i < 8; i++)
        if ((col >> i) & 1u) zc[nc++] = i;
    /* Laços de 8 escritos à mão com somas em variáveis locais: o gcc do EE
     * guardava o vetor de somas na pilha e relia a cada multiplicação. */
    for (i = 0; i < nc; i++) {
        int32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0;
        y = zc[i];
        for (z = 0; z < 8; z++) {
            int32_t v = blk[y + z * 8];
            const int16_t *e = &esc3[z * 8];
            if (!v) continue;
            s0 += v * e[0]; s1 += v * e[1]; s2 += v * e[2]; s3 += v * e[3];
            s4 += v * e[4]; s5 += v * e[5]; s6 += v * e[6]; s7 += v * e[7];
        }
        t1[y][0] = (s0 + 0xFFF) >> 13; t1[y][1] = (s1 + 0xFFF) >> 13;
        t1[y][2] = (s2 + 0xFFF) >> 13; t1[y][3] = (s3 + 0xFFF) >> 13;
        t1[y][4] = (s4 + 0xFFF) >> 13; t1[y][5] = (s5 + 0xFFF) >> 13;
        t1[y][6] = (s6 + 0xFFF) >> 13; t1[y][7] = (s7 + 0xFFF) >> 13;
    }
    for (y = 0; y < 8; y++) {
        int32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0;
        int16_t *o = &blk[y * 8];
        for (i = 0; i < nc; i++) {
            int32_t t;
            const int16_t *e;
            z = zc[i];
            t = t1[z][y];                  /* = tmp[y + z*8] */
            e = &esc3[z * 8];
            if (!t) continue;
            s0 += t * e[0]; s1 += t * e[1]; s2 += t * e[2]; s3 += t * e[3];
            s4 += t * e[4]; s5 += t * e[5]; s6 += t * e[6]; s7 += t * e[7];
        }
        o[0] = (int16_t)((s0 + 0xFFF) >> 13); o[1] = (int16_t)((s1 + 0xFFF) >> 13);
        o[2] = (int16_t)((s2 + 0xFFF) >> 13); o[3] = (int16_t)((s3 + 0xFFF) >> 13);
        o[4] = (int16_t)((s4 + 0xFFF) >> 13); o[5] = (int16_t)((s5 + 0xFFF) >> 13);
        o[6] = (int16_t)((s6 + 0xFFF) >> 13); o[7] = (int16_t)((s7 + 0xFFF) >> 13);
    }
}

/* 0.37.0: IDCT com as instruções de 128 bits do EE (MMI). PMADDH faz 8 multiplicações de 16 bits e soma
 * cada uma no seu acumulador de 32 bits (LO/HI): com a entrada z copiada nas 8 posições (PCPYLD + PCPYH) e a
 * linha z da tabela, uma instrução soma v*E[z][x] nas 8 saídas x de uma vez. As somas são as mesmas da conta
 * em C (inteiros de 32 bits, sem estouro: no máximo 8 * 1024 * 4017 na 1a passada e 8 * 4017 * 4017 na 2a), e
 * o arredondamento também ((s + 0xFFF) >> 13, guardado em 16 bits como no C). O tmp da 1a passada cabe em
 * 16 bits (|tmp| <= 4017, os coeficientes vêm limitados a -0x400..0x3FF). Antes de usar, idct_conferir_mmi
 * compara com o C em blocos de teste; se algo diferir, fica o C. Só no EE e com -DKIT_MDEC_MMI: o PMADDH usa
 * também o multiplicador 1 (HI1/LO1), e a conferência build/mult1_ok do Makefile do port precisa aceitar
 * mdec.o (o modelo port_ps1_recomp já faz as duas coisas). No PC (make test) é sempre o C. */
#if defined(_EE) && defined(KIT_MDEC_MMI)
static int idct_mmi_ok;
static const int32_t mmi_arred[4] __attribute__((aligned(16))) = { 0xFFF, 0xFFF, 0xFFF, 0xFFF };
#define MMI_Z(z) "lh $8, " #z "*16(%0)\n\tlq $9, " #z "*16(%1)\n\tpcpyld $8, $8, $8\n\tpcpyh $8, $8\n\t" \
                 "pmaddh $0, $8, $9\n\t"
/* out[x] = (soma_z in[z*8] * e[z*8 + x] + 0xFFF) >> 13, x = 0..7 (in com passo de 16 bytes; e e out alinhados) */
static inline void idct_linha_mmi(const int16_t *in, const int16_t *e, int16_t *out)
{
    __asm__ volatile(
        "pmtlo $0\n\tpmthi $0\n\t"
        MMI_Z(0) MMI_Z(1) MMI_Z(2) MMI_Z(3) MMI_Z(4) MMI_Z(5) MMI_Z(6) MMI_Z(7)
        "pmflo $10\n\tpmfhi $11\n\tlq $12, 0(%3)\n\t"   /* LO = s0,s1,s4,s5  HI = s2,s3,s6,s7 */
        "paddw $10, $10, $12\n\tpaddw $11, $11, $12\n\t"
        "psraw $10, $10, 13\n\tpsraw $11, $11, 13\n\t"
        "ppach $10, $11, $10\n\tpexcw $10, $10\n\t"     /* 16 bits, na ordem s0..s7 */
        "sq $10, 0(%2)\n\t"
        : : "r"(in), "r"(e), "r"(out), "r"(mmi_arred)
        : "$8", "$9", "$10", "$11", "$12", "hi", "lo", "memory");
}
#undef MMI_Z

static void idct_mmi(int16_t *blk, unsigned col)
{
    int16_t t1[8][8] __attribute__((aligned(16)));    /* t1[y][x] = tmp[x + y*8] */
    int y;
    for (y = 0; y < 8; y++) {
        if ((col >> y) & 1u) idct_linha_mmi(&blk[y], esc3, t1[y]);
        else { uint64_t *z = (uint64_t *)t1[y]; z[0] = z[1] = 0; }
    }
    for (y = 0; y < 8; y++) idct_linha_mmi(&t1[0][y], esc3, &blk[y * 8]);
}
#endif

#if defined(_EE) && defined(KIT_MDEC_MMI)
/* compara o IDCT MMI com o C (idct_c) em blocos de teste: ralos, cheios e com os valores extremos */
static void idct_conferir_mmi(void)
{
    static int16_t a[64] __attribute__((aligned(16))), b[64] __attribute__((aligned(16)));
    uint32_t r = 0x12345678u;
    int k, i, ok = 1;
    for (k = 0; k < 64 && ok; k++) {
        unsigned col = 0;
        for (i = 0; i < 64; i++) {
            int v;
            r = r * 1103515245u + 12345u;
            v = (int)((r >> 8) % 2048u) - 1024;                     /* -1024..1023, como no RLE */
            if (k == 0) v = (i & 1) ? -1024 : 1023;
            else if ((r >> 24) % (unsigned)(k % 5 + 1)) v = 0;
            a[i] = b[i] = (int16_t)v;
            if (v) col |= 1u << (i & 7);
        }
        if (!col) continue;
        idct_c(a, col);
        idct_mmi(b, col);
        for (i = 0; i < 64; i++) if (a[i] != b[i]) ok = 0;
    }
    idct_mmi_ok = ok;
}
#endif

static void idct(int16_t *blk, unsigned col)
{
    if (!col) return;                      /* bloco todo zero: a saída é zero */
#if defined(_EE) && defined(KIT_MDEC_MMI)
    if (idct_mmi_ok) { idct_mmi(blk, col); return; }
#endif
    idct_c(blk, col);
}

static uint8_t mb_rgb[16 * 16 * 3];     /* macrobloco 16x16 em R,G,B */

/* Cr, Cb e os 4 blocos Y -> mb_rgb. V48: a parte da cor de cada amostra de
 * croma (usada por 4 pixels) é calculada uma vez só. */
static void macrobloco_rgb(int16_t blk[6][64], int sem_sinal)
{
    int cr_[64], cg_[64], cb_[64];
    int c, b, x, y;
    for (c = 0; c < 64; c++) {
        int R = blk[0][c], B = blk[1][c];
        cg_[c] = (-352 * B - 731 * R) >> 10;
        cr_[c] = (1436 * R) >> 10;
        cb_[c] = (1815 * B) >> 10;
    }
    for (b = 0; b < 4; b++) {
        const int16_t *yb = blk[2 + b];
        int xx = (b & 1) * 8, yy = (b >> 1) * 8;
        for (y = 0; y < 8; y++) {
            uint8_t *o = &mb_rgb[(xx + (y + yy) * 16) * 3];
            const int *pr = &cr_[(xx >> 1) + ((y + yy) >> 1) * 8];
            const int *pg = &cg_[(xx >> 1) + ((y + yy) >> 1) * 8];
            const int *pb = &cb_[(xx >> 1) + ((y + yy) >> 1) * 8];
            for (x = 0; x < 8; x++, o += 3) {
                int Y = yb[x + y * 8];
                int R = lim(Y + pr[x >> 1], -128, 127);
                int G = lim(Y + pg[x >> 1], -128, 127);
                int B = lim(Y + pb[x >> 1], -128, 127);
                if (sem_sinal) { R ^= 0x80; G ^= 0x80; B ^= 0x80; }
                o[0] = (uint8_t)R; o[1] = (uint8_t)G; o[2] = (uint8_t)B;
            }
        }
    }
}

static void emitir_bytes(const uint8_t *b, uint32_t n)
{
    uint32_t palavras = n / 4u;             /* n é sempre múltiplo de 4 */
    if (palavras > SAIDA_MAX - sai_fim) palavras = SAIDA_MAX - sai_fim;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    memcpy(&saida[sai_fim], b, palavras * 4u);   /* = montar byte a byte (EE e PC) */
    sai_fim += palavras;
#else
    for (; palavras; palavras--, b += 4)
        saida[sai_fim++] = (uint32_t)b[0] | (uint32_t)b[1] << 8 |
                           (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
#endif
}

/*
 * V48: decodificação SOB DEMANDA, como o MDEC de verdade (que para quando a
 * fila de saída enche): o comando de decodificar só guarda a entrada, e os
 * macroblocos são feitos quando o DMA1 (ou a porta de dados) pede a saída.
 * Antes o quadro inteiro (~25 ms no PCSX2) era decodificado dentro da escrita
 * do CHCR do DMA0, sem atender interrupções: o CD esperava e o vídeo e a
 * música da abertura andavam ~30% mais devagar que o PS1. Agora o trabalho
 * vem em pedaços (uma faixa de 16 pixels por pedido do tocador) e as IRQs do
 * CD são atendidas entre eles. A saída é a mesma, na mesma ordem: um comando
 * novo (ou tabela nova) primeiro termina o que falta do anterior.
 */

static void dec_iniciar(void)
{
    /* fila já consumida: recomeça do início; com sobra, move a sobra para o
     * início para a saída nova caber (auditoria V19 1.5) */
    if (sai_ini == sai_fim) sai_ini = sai_fim = 0;
    else if (sai_ini > 0u) {
        memmove(saida, saida + sai_ini, (size_t)(sai_fim - sai_ini) * 4u);
        sai_fim -= sai_ini;
        sai_ini = 0;
    }
    dec.prof = (cmd >> 27) & 3u;
    dec.sem_sinal = !((cmd >> 26) & 1u);
    dec.bit15 = (cmd >> 25) & 1u ? 0x8000u : 0u;
    dec.pos = 0;
    dec.total = recebidos * 2u;
    dec.ativo = 1;
#ifdef KIT_VIDEO640
    dec.pretas = dec.prof >= 2u ? video640_mdec((const uint16_t *)entrada, dec.total) : 0u;   /* em pontos */
    dec.pretas = dec.prof == 2u ? dec.pretas * 3u / 4u : dec.pretas / 2u;
#endif
}

/* decodifica até a fila ter 'quer' palavras ou a entrada acabar */
static void dec_continuar(uint32_t quer)
{
    static int16_t blk[6][64] __attribute__((aligned(16)));   /* 0.37.0: alinhado (MMI) */
    unsigned col[6];
    if (!dec.ativo || sai_fim - sai_ini >= quer) return;
    while (dec.ativo && sai_fim - sai_ini < quer) {
        int i;
        /* fila vazia: volta ao começo (a saída fica pequena e no cache) */
        if (sai_ini == sai_fim) sai_ini = sai_fim = 0;
        else if (sai_ini > 0u && sai_fim > SAIDA_MAX - 256u) {
            memmove(saida, saida + sai_ini, (size_t)(sai_fim - sai_ini) * 4u);
            sai_fim -= sai_ini;
            sai_ini = 0;
        }
        if (dec.pretas) {               /* o quadro já foi decodificado pelo IPU */
            uint32_t n = dec.pretas < 192u ? dec.pretas : 192u;
            memset(saida + sai_fim, 0, n * 4u);
            sai_fim += n;
            if (!(dec.pretas -= n)) dec.ativo = 0;
            continue;
        }
        if (dec.prof <= 1u) {           /* monocromático: só blocos Y */
            uint8_t b[64];
            if (!rle_bloco(blk[0], q_luma, &dec.pos, dec.total, &col[0])) { dec.ativo = 0; break; }
            idct(blk[0], col[0]);
            for (i = 0; i < 64; i++) {
                int v = lim(blk[0][i], -128, 127);
                b[i] = (uint8_t)(dec.sem_sinal ? v ^ 0x80 : v);
            }
            if (dec.prof == 1u) emitir_bytes(b, 64);
            else {
                uint8_t p[32];
                for (i = 0; i < 32; i++) p[i] = (uint8_t)((b[2 * i] >> 4) | (b[2 * i + 1] & 0xF0u));
                emitir_bytes(p, 32);
            }
            continue;
        }
        if (!rle_bloco(blk[0], q_croma, &dec.pos, dec.total, &col[0]) ||     /* Cr */
            !rle_bloco(blk[1], q_croma, &dec.pos, dec.total, &col[1])) {     /* Cb */
            dec.ativo = 0;
            break;
        }
        for (i = 2; i < 6; i++)
            if (!rle_bloco(blk[i], q_luma, &dec.pos, dec.total, &col[i])) break;
        if (i < 6) { dec.ativo = 0; break; }        /* macrobloco incompleto: descarta */
        for (i = 0; i < 6; i++) idct(blk[i], col[i]);
        macrobloco_rgb(blk, dec.sem_sinal);
        if (dec.prof == 2u) emitir_bytes(mb_rgb, sizeof(mb_rgb));
        else {
            uint8_t p[16 * 16 * 2];
            for (i = 0; i < 256; i++) {
                const uint8_t *c = &mb_rgb[i * 3];
                /* 0.18.0: o console arredonda 8 -> 5 bits ((x + 4) >> 3, no máximo 31); o kit corta (x >> 3) e o vídeo de
                 * 15 bits sai meio degrau mais escuro (ps1-tests mdec/frame: 49% igual cortando, 94% arredondando,
                 * nunca mais que 1 degrau). Com -DKIT_MDEC_ARREDONDA o kit arredonda; fica desligado até o port
                 * (Tekken: tests/mdec_test.c compara com o corte) decidir e testar no PS2. */
#ifdef KIT_MDEC_ARREDONDA
#define KIT_MDEC_8PARA5(x) ((x) >= 252u ? 31u : ((unsigned)(x) + 4u) >> 3)
#else
#define KIT_MDEC_8PARA5(x) ((unsigned)(x) >> 3)
#endif
                uint16_t v = (uint16_t)(KIT_MDEC_8PARA5(c[0]) | KIT_MDEC_8PARA5(c[1]) << 5 | KIT_MDEC_8PARA5(c[2]) << 10 | dec.bit15);
                p[2 * i] = (uint8_t)v; p[2 * i + 1] = (uint8_t)(v >> 8);
            }
            emitir_bytes(p, sizeof(p));
        }
    }
}

static void executar(void)
{
    uint32_t c = cmd >> 29;
    uint32_t i;
    const uint8_t *b = (const uint8_t *)entrada;
    if (c == 1u)
        dec_iniciar();                  /* a decodificação vem sob demanda */
    else if (c == 2u) {
        for (i = 0; i < 64; i++) q_luma[i] = b[i];
        if (cmd & 1u) for (i = 0; i < 64; i++) q_croma[i] = b[64 + i];
    } else if (c == 3u) {
        const uint16_t *h = (const uint16_t *)entrada;
        for (i = 0; i < 64; i++) { escala[i] = (int16_t)h[i]; esc3[i] = (int16_t)(escala[i] >> 3); }
        tabela_conferir();                  /* 0.37.0 */
#if defined(_EE) && defined(KIT_MDEC_MMI)
        idct_conferir_mmi();
#endif
    }
    /* DMA1 esperando? */
    if (pend_palavras) {
        uint32_t faltavam = pend_palavras;
        if (ps2_mdec_dma_out(pend_madr, faltavam)) ps2_dma_mdec_saida_pronta(faltavam);
    }
}

void ps2_mdec_write_data(uint32_t v)
{
    if (faltam) {
        if (recebidos < ENTRADA_MAX) entrada[recebidos++] = v;
        if (--faltam == 0) executar();
        return;
    }
    /* comando novo: termina o que falta do anterior antes de trocar a
     * entrada ou as tabelas */
    if (dec.ativo) dec_continuar(0xFFFFFFFFu);
    cmd = v;
    recebidos = 0;
    switch (v >> 29) {
    case 1: faltam = v & 0xFFFFu; break;
    case 2: faltam = (v & 1u) ? 32u : 16u; break;
    case 3: faltam = 32u; break;
    default: faltam = 0; break;
    }
    if (faltam == 0 && (v >> 29) == 1u) executar();
}

uint32_t ps2_mdec_read_data(void)
{
    if (sai_ini >= sai_fim) dec_continuar(1u);
    if (sai_ini < sai_fim) return saida[sai_ini++];
    return 0;
}

uint32_t ps2_mdec_read_status(void)
{
    uint32_t s = 0;
    if (sai_ini >= sai_fim) dec_continuar(1u);             /* V48: vazia de verdade? */
    if (sai_ini >= sai_fim) s |= 1u << 31;                 /* saída vazia */
    if (faltam) s |= 1u << 29;                             /* comando em andamento */
    if ((controle & (1u << 30)) && faltam) s |= 1u << 28;  /* pede entrada */
    if ((controle & (1u << 29)) && sai_ini < sai_fim) s |= 1u << 27;
    s |= ((cmd >> 25) & 0xFu) << 23;                       /* formato */
    if (!faltam) s |= 4u << 16;                            /* bloco atual (ocioso) */
    s |= faltam ? ((faltam - 1u) & 0xFFFFu) : 0xFFFFu;
    return s;
}

void ps2_mdec_write_control(uint32_t v)
{
    if (v & (1u << 31)) ps2_mdec_reset();
    controle = v & (3u << 29);
}

void ps2_mdec_dma_in(uint32_t madr, uint32_t palavras)
{
    uint32_t a = madr & 0x1FFFFCu;
    while (palavras--) {
        ps2_mdec_write_data(ps2_ram_get32(a));
        a = (a + 4u) & 0x1FFFFCu;
    }
}

int ps2_mdec_dma_out(uint32_t madr, uint32_t palavras)
{
    uint32_t a = madr & 0x1FFFFCu;
    dec_continuar(palavras);                               /* V48: sob demanda */
    while (palavras && sai_ini < sai_fim) {
        /* V48: trecho contínuo de uma vez, marcando os grânulos de código
         * de 64 bytes uma vez só (antes, palavra a palavra) */
        uint32_t n = sai_fim - sai_ini;
        if (n > palavras) n = palavras;
        if (n > (0x200000u - a) / 4u) n = (0x200000u - a) / 4u;
        memcpy(&g_ps1_ram[a], &saida[sai_ini], n * 4u);
        ps2_cod_marcar_faixa(a, n * 4u);
        sai_ini += n;
        a = (a + n * 4u) & 0x1FFFFCu;
        palavras -= n;
    }
    pend_madr = a;
    pend_palavras = palavras;
    return palavras == 0;
}
