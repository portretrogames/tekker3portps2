/* grava_pc.c — grava num .rgp os comandos de um teste gpu/ do ps1-tests (gpu_pc/shim.c), para redesenhar no GS.
 * Liga com --wrap, como o grava_gpu.c. RGP_ARQ = arquivo (junta no fim; começa com o cabeçalho se está vazio),
 * RGP_COR = 0 ou 0xFFFFFF, a cor da VRAM antes do teste. Cada teste vira um quadro. */
#include "gpu.h"
#include "formato.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void __real_ps2_gpu_gp0(uint32_t p);
void __real_ps2_gpu_gp1(uint32_t p);
uint32_t __real_ps2_gpu_read(void);

static FILE *arq;
static void um(unsigned op, uint32_t p)
{
    uint32_t r[2] = { (uint32_t)op << 28 | 1u, p };
    fwrite(r, 4, op == RGP_LEITURA ? 1 : 2, arq);
}
static void fim(void)
{
    uint32_t r = (uint32_t)RGP_QUADRO << 28;
    fwrite(&r, 4, 1, arq);
    fclose(arq);
}
static void comeca(void)
{
    static uint8_t zero[RGP_VRAM * 2u], um_s[RGP_MAPA];
    uint32_t cor = (uint32_t)strtoul(getenv("RGP_COR"), NULL, 0);
    unsigned y;
    arq = fopen(getenv("RGP_ARQ"), "ab");
    if (!arq) { perror("RGP_ARQ"); exit(2); }
    fseek(arq, 0, SEEK_END);
    if (!ftell(arq)) {
        RgpCabecalho c;
        memset(&c, 0, sizeof(c));
        memset(um_s, 0xFF, sizeof(um_s));
        c.magico = RGP_MAGICO;
        fwrite(&c, sizeof(c), 1, arq); fwrite(zero, sizeof(zero), 1, arq); fwrite(um_s, sizeof(um_s), 1, arq);
    }
    um(RGP_GP1, 0);
    for (y = 0; y < 512u; y += 256u) { um(RGP_GP0, 0x02000000u | cor); um(RGP_GP0, y << 16); um(RGP_GP0, 256u << 16 | 0x3FFu); }
    atexit(fim);
}
void __wrap_ps2_gpu_gp0(uint32_t p) { if (!arq) comeca(); um(RGP_GP0, p); __real_ps2_gpu_gp0(p); }
void __wrap_ps2_gpu_gp1(uint32_t p) { if (!arq) comeca(); um(RGP_GP1, p); __real_ps2_gpu_gp1(p); }
uint32_t __wrap_ps2_gpu_read(void) { if (!arq) comeca(); um(RGP_LEITURA, 0); return __real_ps2_gpu_read(); }
