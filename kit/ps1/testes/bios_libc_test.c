/* kit 0.59.0: o que a BIOS ganhou com os testes do nugget e que tem de valer sem o nugget no PC: qsort com IRQ no meio da
 * comparação, longjmp saindo dela, bsearch/lsearch, heap, ponteiros do scratchpad, contagem negativa e threads. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../bios_hle.c"
void ps2_video_vblank(void) {}

#define VET 0x80100000u
#define CMP 0x80030000u
#define SP0 0x801FF000u
#define VOLTA 0x80010008u
static CPUState c;
static unsigned comparacoes;

static uint32_t bios(uint32_t tab, uint32_t num, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3)
{
    c.gpr[9] = num; c.gpr[4] = a0; c.gpr[5] = a1; c.gpr[6] = a2; c.gpr[7] = a3;
    c.gpr[29] = SP0; c.gpr[31] = VOLTA;
    assert(ps2_bios_call(&c, tab));
    return c.gpr[2];
}

/* faz o papel do jogo: roda a função de comparação (diferença de dois int32) até a BIOS voltar para VOLTA */
static uint32_t comparar_ate_voltar(int com_irq)
{
    while (c.pc != VOLTA) {
        int32_t x, y;
        uint32_t volta = c.gpr[31];
        assert(c.pc == CMP && c.gpr[29] < SP0 && (c.gpr[29] & 7u) == (SP0 & 7u));
        x = (int32_t)ps2_ram_get32(c.gpr[4]); y = (int32_t)ps2_ram_get32(c.gpr[5]);
        if (com_irq && comparacoes % 7u == 3u) {            /* IRQ no meio: o tratador estraga os registradores */
            CPUState antes = c;
            if (setjmp(g_ps2_volta_ao_laco) == 0) entrar_na_excecao(&c, c.pc + 4u);
            while (em_excecao) {
                memset(&c.gpr[1], 0x5A, 28u * 4u);
                assert(ps2_bios_call(&c, RET_MAGICO));
            }
            assert(c.pc == CMP + 4u);
            antes.pc = c.pc; antes.cop0[13] = c.cop0[13]; antes.cop0[14] = c.cop0[14];
            assert(memcmp(&antes, &c, sizeof c) == 0);
        }
        comparacoes++;
        c.gpr[2] = (uint32_t)(x < y ? -1 : x > y);
        c.gpr[4] = c.gpr[5] = c.gpr[6] = c.gpr[7] = 0xDEADBEEFu;
        assert(ps2_bios_call(&c, volta));
    }
    assert(c.gpr[29] == SP0 && c.gpr[31] == VOLTA);
    return c.gpr[2];
}

static int cmp_c(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return x < y ? -1 : x > y;
}

int main(void)
{
    static int32_t v[3000];
    unsigned caso, i;
    memset(&c, 0, sizeof c);

    for (caso = 0; caso < 60u; caso++) {                    /* sorteado, já em ordem, ao contrário e todos iguais */
        unsigned n = caso < 8u ? caso : (unsigned)rand() % 3000u;
        for (i = 0; i < n; i++) {
            v[i] = caso % 4u == 0u ? rand() - RAND_MAX / 2 : caso % 4u == 1u ? (int32_t)i : caso % 4u == 2u ? (int32_t)(n - i) : 7;
            ps2_ram_set32(VET + 4u * i, (uint32_t)v[i]);
        }
        ps2_ram_set32(VET + 4u * n, 0xCAFECAFEu);
        qsort(v, n, sizeof v[0], cmp_c);
        bios(0xA0u, 0x31u, VET, n, 4, CMP);
        comparar_ate_voltar(1);
        for (i = 0; i < n; i++) assert(ps2_ram_get32(VET + 4u * i) == (uint32_t)v[i]);
        assert(ps2_ram_get32(VET + 4u * n) == 0xCAFECAFEu && ord_n == 0);
    }
    /* longjmp de dentro da comparação: a ordenação largada não atrapalha as seguintes */
    for (i = 0; i < 10u; i++) { bios(0xA0u, 0x31u, VET, 100, 4, CMP); assert(c.pc == CMP); }
    assert(ord_n == 1);
    comparar_ate_voltar(0);
    assert(ord_n == 0);
    puts("BIOS qsort (com IRQ e longjmp no meio): OK");

    for (i = 0; i < 8u; i++) ps2_ram_set32(VET + 4u * i, 10u * i);
    ps2_ram_set32(VET - 4u, 50);
    ps2_ram_set32(SP0 + 16u, CMP);
    bios(0xA0u, 0x35u, VET - 4u, VET, 8, 4);
    assert(comparar_ate_voltar(0) == VET + 20u);
    bios(0xA0u, 0x36u, VET - 4u, VET, 8, 4);
    assert(comparar_ate_voltar(0) == VET + 20u);
    ps2_ram_set32(VET - 4u, 51);
    bios(0xA0u, 0x35u, VET - 4u, VET, 8, 4);
    assert(comparar_ate_voltar(0) == 0u);
    puts("BIOS lsearch/bsearch: OK");

    {   /* heap: blocos sem sobreposição, free/realloc guardam o conteúdo */
        uint32_t p[40] = {0}, t[40] = {0};
        assert(bios(0xA0u, 0x33u, 16, 0, 0, 0) == 0u);       /* sem InitHeap */
        bios(0xA0u, 0x39u, VET, 0x8000u, 0, 0);
        for (caso = 0; caso < 20000u; caso++) {
            unsigned k = (unsigned)rand() % 40u, j;
            uint32_t n = 1u + (unsigned)rand() % 600u, q;
            if (p[k] && rand() % 2) { bios(0xA0u, 0x34u, p[k], 0, 0, 0); p[k] = 0; continue; }
            q = bios(0xA0u, 0x33u, n, 0, 0, 0);
            if (p[k]) { if (q && q != 0xFFFFFFFFu) bios(0xA0u, 0x34u, q, 0, 0, 0); continue; }
            if (!q || q == 0xFFFFFFFFu) continue;
            assert(q > VET && q + n <= VET + 0x8000u && (q & 3u) == 0u);
            for (j = 0; j < 40u; j++) assert(!p[j] || q + n <= p[j] || p[j] + t[j] <= q);
            p[k] = q; t[k] = n;
        }
        bios(0xA0u, 0x39u, VET, 0x8000u, 0, 0);
        p[0] = bios(0xA0u, 0x33u, 16, 0, 0, 0);
        for (i = 0; i < 16u; i++) ps2_ram_set8(p[0] + i, (uint8_t)(i + 1u));
        (void)bios(0xA0u, 0x33u, 16, 0, 0, 0);               /* não deixa crescer no lugar */
        p[1] = bios(0xA0u, 0x38u, p[0], 400, 0, 0);
        assert(p[1] && p[1] != p[0]);
        for (i = 0; i < 16u; i++) assert(ps2_ram_get8(p[1] + i) == i + 1u);
        p[2] = bios(0xA0u, 0x37u, 10, 10, 0, 0);
        for (i = 0; i < 100u; i++) assert(ps2_ram_get8(p[2] + i) == 0u);
    }
    puts("BIOS heap: OK");

    {   /* scratchpad (K5) e contagem negativa */
        ps2_ram_set32(0x40u, 0x11223344u);
        ps2_ram_set32(VET, 0xA1B2C3D4u);
        assert(bios(0xA0u, 0x2Au, 0x1F800040u, VET, 4, 0) == 0x1F800040u);
        assert(bl32(0x1F800040u) == 0xA1B2C3D4u && ps2_ram_get32(0x40u) == 0x11223344u);
        bios(0xA0u, 0x2Au, VET + 8u, 0x1F800040u, 4, 0);
        assert(ps2_ram_get32(VET + 8u) == 0xA1B2C3D4u);
        bios(0xA0u, 0x28u, 0x1F800040u, 4, 0, 0);
        assert(bl32(0x1F800040u) == 0u && ps2_ram_get32(0x40u) == 0x11223344u);
        assert(bios(0xA0u, 0x2Au, VET, VET + 64u, 0xFFFFFFFFu, 0) == VET);
        assert(bios(0xA0u, 0x2Bu, VET, 0x55, 0x80000000u, 0) == 0u);
        assert(ps2_ram_get32(VET) == 0xA1B2C3D4u);
        /* n < 0 vira 0 na entrada de bios_libc_a0: conferido para trás e com o scratchpad (0.69.0) */
        assert(bios(0xA0u, 0x2Bu, VET, 0x55, 0xFFFFFFFFu, 0) == 0u);
        assert(bios(0xA0u, 0x2Bu, 0x1F800040u, 0x55, 0xFFFFFFF0u, 0) == 0u);
        assert(bios(0xA0u, 0x2Au, 0x1F800040u, VET, 0xFFFFFFF0u, 0) == 0x1F800040u);
        assert(bios(0xA0u, 0x27u, VET + 64u, VET, 0xFFFFFFFFu, 0) == VET + 64u);     /* bcopy(src, dst, n) */
        assert(ps2_ram_get32(VET) == 0xA1B2C3D4u && bl32(0x1F800040u) == 0u);
    }
    puts("BIOS scratchpad e contagem negativa: OK");

    {   /* threads: abre, troca, volta */
        uint32_t id, tcb;
        assert(ps2_ram_get32(0x110u) == 0u);                 /* sem OpenThread a RAM do kernel não muda */
        id = bios(0xB0u, 0x0Eu, 0x80040000u, 0x801E0000u, 0x80050000u, 0);
        assert(id == 0xFF000001u);
        tcb = ps2_ram_get32(0x110u) + 0xC0u;
        ps2_ram_set32(tcb + 0x94u, 0x404u);                  /* o jogo liga as interrupções da thread nova */
        c.gpr[16] = 0x1234u; c.cop0[12] = 0x401u;
        bios(0xB0u, 0x10u, id, 0, 0, 0);
        assert(c.pc == 0x80040000u && c.gpr[29] == 0x801E0000u && c.gpr[28] == 0x80050000u && c.cop0[12] == 0x401u);
        c.gpr[16] = 0x9999u;
        c.gpr[9] = 0x10u; c.gpr[4] = 0xFF000000u; c.gpr[31] = 0x80040010u;
        assert(ps2_bios_call(&c, 0xB0u));
        assert(c.pc == VOLTA && c.gpr[2] == 1u && c.gpr[16] == 0x1234u && c.gpr[29] == SP0 && c.cop0[12] == 0x401u);
        bios(0xB0u, 0x10u, id, 0, 0, 0);
        assert(c.pc == 0x80040010u && c.gpr[16] == 0x9999u);
        bios(0xB0u, 0x0Fu, id + 4u, 0, 0, 0);                /* handle inválido não fecha nenhuma */
        assert(ps2_ram_get32(tcb) == 0x4000u);
        bios(0xB0u, 0x0Fu, id, 0, 0, 0);
        assert(bios(0xB0u, 0x0Eu, 0x80040000u, 0x801E0000u, 0, 0) == id);
    }
    puts("BIOS threads: OK");
    return 0;
}
