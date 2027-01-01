/* shim.c — faz os testes gpu/ do ps1-tests (JaCzekanski, MIT) rodarem no PC, desenhando no kit/ps1/gpu.c (o
 * desenho em software, sem o GS). Substitui a biblioteca "common" do ps1-tests e as funções da PSn00bSDK que os
 * testes chamam (DrawPrim, LoadImage, PutDrawEnv...): cada uma vira as mesmas palavras de GP0/GP1 que o console
 * receberia. Os cabeçalhos de tipos e macros são os da PSn00bSDK (MPL), só incluídos. kit 0.18.0, 04/12/2026.
 *
 * O main() do teste vira teste_main(); VSync() conta os quadros e, no limite (padrão 3), volta para cá com
 * longjmp, porque os testes ficam num laço infinito. No fim a VRAM do kit vai para o arquivo de saída. */
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psxgpu.h>
#include "gpu.h"           /* o do kit/ps1 (ps2_gpu_*) */
#include "common.h"        /* o nosso (no lugar do common.h do ps1-tests) */

static jmp_buf g_fim;
static int g_quadros, g_limite = 3;

/* ---- PSn00bSDK: o que os testes usam ---- */
void DrawPrim(const void *p)
{
    const uint32_t *w = (const uint32_t *)p;
    unsigned n = w[0] >> 24;                 /* P_TAG: endereço (24 bits) e tamanho em palavras (8 bits) */
    for (unsigned i = 1; i <= n; i++) ps2_gpu_gp0(w[i]);
}
int DrawSync(int modo) { (void)modo; return 0; }
int VSync(int modo)
{
    (void)modo;
    ps2_gpu_vblank();
    if (++g_quadros >= g_limite) longjmp(g_fim, 1);
    return g_quadros;
}
void ResetGraph(int modo) { (void)modo; ps2_gpu_gp1(0); }
void SetDispMask(int m) { ps2_gpu_gp1(0x03000000u | (m ? 0u : 1u)); }
DISPENV *SetDefDispEnv(DISPENV *e, int x, int y, int w, int h)
{
    memset(e, 0, sizeof *e);
    e->disp.x = (int16_t)x; e->disp.y = (int16_t)y; e->disp.w = (int16_t)w; e->disp.h = (int16_t)h;
    return e;
}
DRAWENV *SetDefDrawEnv(DRAWENV *e, int x, int y, int w, int h)
{
    memset(e, 0, sizeof *e);
    e->clip.x = (int16_t)x; e->clip.y = (int16_t)y; e->clip.w = (int16_t)w; e->clip.h = (int16_t)h;
    e->tw.w = 256; e->tw.h = 256;
    e->tpage = 0x0a; e->dtd = 1;
    return e;
}
void PutDispEnv(const DISPENV *e)
{
    ps2_gpu_gp1(0x05000000u | ((uint32_t)e->disp.x & 1023u) | ((uint32_t)e->disp.y & 511u) << 10);
}
static uint32_t mascara_janela(int t) { uint32_t m = (uint32_t)t >> 3; m |= m << 1; m |= m << 2; m |= m << 4; return m & 0x1f; }
void PutDrawEnv(DRAWENV *e)
{
    int x1 = e->clip.x + e->clip.w - 1, y1 = e->clip.y + e->clip.h - 1;
    ps2_gpu_gp0(0xe1000000u | e->tpage | (uint32_t)(e->dtd & 1) << 9 | (uint32_t)(e->dfe & 1) << 10);
    ps2_gpu_gp0(0xe2000000u | mascara_janela(e->tw.w) | mascara_janela(e->tw.h) << 5 |
                ((uint32_t)e->tw.x & 0xf8) << 7 | ((uint32_t)e->tw.y & 0xf8) << 12);
    ps2_gpu_gp0(0xe3000000u | ((uint32_t)e->clip.x & 1023u) | ((uint32_t)e->clip.y & 1023u) << 10);
    ps2_gpu_gp0(0xe4000000u | ((uint32_t)x1 & 1023u) | ((uint32_t)y1 & 1023u) << 10);
    ps2_gpu_gp0(0xe5000000u | ((uint32_t)(e->clip.x + e->ofs[0]) & 0x7ff) | ((uint32_t)(e->clip.y + e->ofs[1]) & 0x7ff) << 11);
    if (e->isbg) {
        ps2_gpu_gp0(0x02000000u | e->r0 | (uint32_t)e->g0 << 8 | (uint32_t)e->b0 << 16);
        ps2_gpu_gp0(((uint32_t)e->clip.x & 0xffff) | ((uint32_t)e->clip.y & 0xffff) << 16);
        ps2_gpu_gp0(((uint32_t)e->clip.w & 0xffff) | (uint32_t)(e->clip.h > 0x1ff ? 0x1ff : e->clip.h) << 16);
    }
}
int LoadImage(const RECT *r, const uint32_t *dados)
{
    unsigned n = ((unsigned)r->w * (unsigned)r->h + 1u) / 2u;
    ps2_gpu_gp0(0xa0000000u);
    ps2_gpu_gp0(((uint32_t)r->x & 0xffff) | ((uint32_t)r->y & 0xffff) << 16);
    ps2_gpu_gp0(((uint32_t)r->w & 0xffff) | ((uint32_t)r->h & 0xffff) << 16);
    for (unsigned i = 0; i < n; i++) ps2_gpu_gp0(dados[i]);
    return 0;
}
int GetTimInfo(const uint32_t *tim, TIM_IMAGE *info)
{
    /* como a PSn00bSDK: os ponteiros apontam para dentro do próprio TIM (vale para vários TIM ao mesmo tempo) */
    if ((tim[0] & 0xff) != 0x10) return 1;
    info->mode = tim[1];
    const uint32_t *p = tim + 2;
    if (info->mode & 8) {                    /* com paleta (CLUT) */
        info->crect = (RECT *)(p + 1); info->caddr = (uint32_t *)(p + 3);
        p += p[0] / 4;
    } else { info->crect = NULL; info->caddr = NULL; }
    info->prect = (RECT *)(p + 1); info->paddr = (uint32_t *)(p + 3);
    return 0;
}
void InitGeom(void) {}
void FntLoad(int x, int y) { (void)x; (void)y; }
int FntOpen(int x, int y, int w, int h, int isbg, int n) { (void)x; (void)y; (void)w; (void)h; (void)isbg; (void)n; return 0; }
int FntPrint(int id, const char *fmt, ...) { (void)id; (void)fmt; return 0; }
void *FntFlush(int id) { (void)id; return NULL; }
void FntInit(void) {}
/* rand() da libc da PSn00bSDK (os testes que sorteiam cores dão as mesmas cores do console) */
static uint32_t g_semente;
int kit_rand(void) { g_semente = g_semente * 0x41c64e6du + 12345u; return (int)((g_semente >> 16) & 0x7fffu); }
void kit_srand(unsigned s) { g_semente = s; }
void FntPos(int x, int y) { (void)x; (void)y; }           /* a fonte de depuração do teste: o texto não é comparado */
void FntPrintf(const char *fmt, ...) { (void)fmt; }
/* seno e cosseno em ponto fixo da PSn00bSDK (4096 = uma volta, 4096 = 1,0) */
#include <math.h>
int isin(int a) { return (int)lrint(sin((double)a * (2.0 * M_PI / 4096.0)) * 4096.0); }
int icos(int a) { return (int)lrint(cos((double)a * (2.0 * M_PI / 4096.0)) * 4096.0); }

/* ---- a biblioteca "common" do ps1-tests (gpu.cpp), refeita: as mesmas palavras de GP0/GP1 ---- */
void initVideo(int w, int h)
{
    DISPENV d; DRAWENV e;
    ResetGraph(0);
    SetDefDispEnv(&d, 0, 0, w, h);
    SetDefDrawEnv(&e, 0, 0, 1024, 512);
    if (h == 480) { d.isinter = 1; e.dfe = 1; }
    PutDispEnv(&d); PutDrawEnv(&e);
    SetDispMask(1);
}
void fillRect(int x, int y, int w, int h, int r, int g, int b)
{
    ps2_gpu_gp0(0x02000000u | (uint32_t)(r & 255) | (uint32_t)(g & 255) << 8 | (uint32_t)(b & 255) << 16);
    ps2_gpu_gp0(((uint32_t)x & 0xffff) | ((uint32_t)y & 0xffff) << 16);
    ps2_gpu_gp0(((uint32_t)w & 0xffff) | ((uint32_t)h & 0xffff) << 16);
}
void clearScreenColor(uint8_t r, uint8_t g, uint8_t b)
{
    fillRect(0, 0, 512, 256, r, g, b); fillRect(512, 0, 512, 256, r, g, b);
    fillRect(0, 256, 512, 256, r, g, b); fillRect(512, 256, 0x3f1, 256, r, g, b);
}
void clearScreen(void) { clearScreenColor(0, 0, 0); }
void setMaskBitSetting(bool setBit, bool checkBit) { ps2_gpu_gp0(0xe6000000u | (setBit ? 1u : 0u) | (checkBit ? 2u : 0u)); }
void gpuNop(void) { ps2_gpu_gp0(0); }
uint32_t ReadGPUstat(void) { return ps2_gpu_status(); }
void writeGP0(uint8_t cmd, uint32_t v) { ps2_gpu_gp0((uint32_t)cmd << 24 | (v & 0xffffffu)); }
void writeGP1(uint8_t cmd, uint32_t v) { ps2_gpu_gp1((uint32_t)cmd << 24 | (v & 0xffffffu)); }
uint32_t readGPU(void) { return ps2_gpu_read(); }
void kit_gp0_escreve(uint32_t v) { ps2_gpu_gp0(v); }
void vramPut(int x, int y, uint16_t p)
{
    ps2_gpu_gp0(0xa0000000u); ps2_gpu_gp0(((uint32_t)x & 0xffff) | ((uint32_t)y & 0xffff) << 16);
    ps2_gpu_gp0(1u | 1u << 16); ps2_gpu_gp0(p);
}
uint32_t vramGet(int x, int y)
{
    ps2_gpu_gp0(0xc0000000u); ps2_gpu_gp0(((uint32_t)x & 0xffff) | ((uint32_t)y & 0xffff) << 16);
    ps2_gpu_gp0(1u | 1u << 16);
    return ps2_gpu_read();
}
void vramWrite(int x, int y, int w, int h, uint16_t *p)
{
    ps2_gpu_gp0(0xa0000000u); ps2_gpu_gp0(((uint32_t)x & 0xffff) | ((uint32_t)y & 0xffff) << 16);
    ps2_gpu_gp0(((uint32_t)w & 0xffff) | ((uint32_t)h & 0xffff) << 16);
    for (int i = 0; i < w * h; i += 2) ps2_gpu_gp0((uint32_t)p[i] | (i + 1 < w * h ? (uint32_t)p[i + 1] << 16 : 0u));
}
void vramWriteDMA(int x, int y, int w, int h, uint16_t *p) { vramWrite(x, y, w, h, p); }
void vramReadDMA(int x, int y, int w, int h, uint16_t *p)
{
    ps2_gpu_gp0(0xc0000000u); ps2_gpu_gp0(((uint32_t)x & 0xffff) | ((uint32_t)y & 0xffff) << 16);
    ps2_gpu_gp0(((uint32_t)w & 0xffff) | ((uint32_t)h & 0xffff) << 16);
    for (int i = 0; i < w * h; i += 2) { uint32_t d = ps2_gpu_read(); p[i] = (uint16_t)d; if (i + 1 < w * h) p[i + 1] = (uint16_t)(d >> 16); }
}
void vramToVramCopy(int sx, int sy, int dx, int dy, int w, int h)
{
    ps2_gpu_gp0(0x80000000u);
    ps2_gpu_gp0(((uint32_t)sx & 0xffff) | ((uint32_t)sy & 0xffff) << 16);
    ps2_gpu_gp0(((uint32_t)dx & 0xffff) | ((uint32_t)dy & 0xffff) << 16);
    ps2_gpu_gp0(((uint32_t)w & 0xffff) | ((uint32_t)h & 0xffff) << 16);
}

int teste_main(void);
int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "uso: %s <saida.vram> [quadros] [valor inicial da VRAM]\n", argv[0]); return 2; }
    if (argc > 2) g_limite = atoi(argv[2]);
    ps2_gpu_reset();
    if (argc > 3) {   /* VRAM inicial toda com um valor: rodando com dois valores, o que muda é o que o teste não pinta */
        uint32_t v = (uint32_t)strtoul(argv[3], NULL, 0) & 0xffffu;
        ps2_gpu_gp0(0xa0000000u); ps2_gpu_gp0(0); ps2_gpu_gp0(1024u | 512u << 16);
        for (unsigned i = 0; i < 1024u * 512u / 2u; i++) ps2_gpu_gp0(v | v << 16);
    }
    if (!setjmp(g_fim)) teste_main();
    FILE *f = fopen(argv[1], "wb");
    if (!f || fwrite(ps2_gpu_vram(), 2, 1024 * 512, f) != 1024 * 512) { perror(argv[1]); return 2; }
    fclose(f);
    return 0;
}
