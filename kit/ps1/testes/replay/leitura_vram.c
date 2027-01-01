/* leitura_vram.c — o jogo lê de volta (GP0 C0h, StoreImage) o que o GS desenhou (kit 0.69.0; rode com leitura_vram.sh).
 * A VRAM começa com um padrão escrito pela CPU; retângulos vão só para o GS; cada leitura tem de dar o que o PS1 daria. */
#include "gpu.h"
#include "gs_render.h"
#include "tela_gs.h"
#include <kernel.h>
#include <stdio.h>
#include <string.h>

static uint16_t certo[512][1024];
static unsigned erros, casos;

static uint32_t ciclos(void) { uint32_t c; __asm__ volatile("mfc0 %0, $9" : "=r"(c)); return c; }

static void ret(unsigned x, unsigned y, unsigned w, unsigned h, unsigned r, unsigned g, unsigned b)    /* GP0 60h */
{
    unsigned i, j;
    ps2_gpu_gp0(0x60000000u | b << 19 | g << 11 | r << 3);
    ps2_gpu_gp0(y << 16 | x);
    ps2_gpu_gp0(h << 16 | w);
    for (j = y; j < y + h && j < 512u; j++) for (i = x; i < x + w && i < 1024u; i++) certo[j][i] = (uint16_t)(b << 10 | g << 5 | r);
}

static void subir(unsigned x, unsigned y, unsigned w, unsigned h, unsigned semente)                   /* GP0 A0h */
{
    unsigned i, j, n = 0;
    uint32_t p = 0;
    ps2_gpu_gp0(0xA0000000u); ps2_gpu_gp0(y << 16 | x); ps2_gpu_gp0(h << 16 | w);
    for (j = 0; j < h; j++) for (i = 0; i < w; i++) {
        uint16_t v = (uint16_t)((i * 7u + j * 131u + semente) * 2654435761u >> 16);     /* com o bit 15 também */
        certo[(y + j) & 511u][(x + i) & 1023u] = v;
        if (n++ & 1u) ps2_gpu_gp0(p | (uint32_t)v << 16); else p = v;
    }
    if (n & 1u) ps2_gpu_gp0(p);
}

static void le(const char *nome, unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned i, n = w * h, ruim = 0;
    uint32_t v = 0, t = ciclos();
    ps2_gpu_gp0(0xC0000000u); ps2_gpu_gp0(y << 16 | x); ps2_gpu_gp0((h & 511u) << 16 | (w & 1023u));
    t = ciclos() - t;
    for (i = 0; i < n; i++) {
        uint16_t c = certo[(y + i / w) & 511u][(x + i % w) & 1023u], a;
        if (!(i & 1u)) v = ps2_gpu_read();
        a = (uint16_t)(i & 1u ? v >> 16 : v);
        if (a != c && !ruim++) printf("LEITURA: %s: ponto %u,%u: leu %04X, certo %04X\n", nome, i % w, i / w, a, c);
    }
    casos++; erros += ruim != 0;
    printf("LEITURA: %-32s %4ux%-3u %s (%u us para trazer do GS)\n", nome, w, h, ruim ? "ERRO" : "ok", (unsigned)(t / 295u));
}

int main(void)
{
    static const TelaGsJeito jeito = { GS_PSM_CT16, 480u, 1 };
    ps2_gpu_reset();
    if (!tela_gs_base(NULL) || !tela_gs_abrir(&jeito, TELA_GS_480I, 0) || !tela_gs_iniciar_desenho(ps2_gpu_vram(), 1)) {
        printf("LEITURA: ERRO sem o desenho do GS\nLEITURA: FIM\n"); SleepThread();
    }
    ps2_gpu_gp0(0xE1000000u); ps2_gpu_gp0(0xE2000000u); ps2_gpu_gp0(0xE5000000u); ps2_gpu_gp0(0xE6000000u);
    subir(0, 0, 1024, 512, 1);
    ps2_gpu_gp0(0xE3000000u); ps2_gpu_gp0(0xE4000000u | 239u << 10 | 319u);        /* desenha em 0,0 a 319,239 */
    le("so da CPU", 400, 100, 64, 64);
    ret(10, 20, 100, 50, 31, 0, 5);
    le("desenho, alinhado", 16, 24, 64, 32);
    le("de novo, sem desenhar", 16, 24, 64, 32);
    ret(12, 22, 7, 9, 1, 30, 2);
    le("desenho em cima do ja lido", 5, 15, 37, 41);
    le("x impar, 1 ponto", 13, 23, 1, 1);
    le("metade desenho, metade CPU", 91, 55, 50, 30);
    ret(0, 0, 320, 240, 3, 4, 5);
    subir(40, 40, 33, 17, 99);
    le("CPU por cima do desenho", 30, 30, 61, 47);
    ret(50, 45, 9, 5, 9, 8, 7);
    le("desenho por cima da CPU", 30, 30, 61, 47);
    ret(100, 100, 30, 30, 2, 2, 2);
    le("tela inteira", 0, 0, 320, 240);
    ps2_gpu_gp0(0xE3000000u | 300u << 10 | 900u); ps2_gpu_gp0(0xE4000000u | 511u << 10 | 1023u);
    ret(900, 300, 124, 212, 20, 10, 30);
    le("volta na direita e embaixo", 1001, 490, 60, 40);
    le("VRAM inteira", 0, 0, 1024, 512);
    printf("LEITURA: %u casos, %u com erro: %s\nLEITURA: FIM\n", casos, erros, erros ? "FALHOU" : "PASSA");
    fflush(stdout);
    SleepThread();
    return 0;
}
