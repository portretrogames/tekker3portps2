/* O tema das telas antes do jogo, lido do disco do jogador (tema_disco.h). */
#include "tema_disco.h"
#include <stdio.h>
#include <string.h>

/* Posições no TEKKEN3.BNS (imagens TIM; achadas no disco em 21/12/2026). */
#define BNS_SETOR 250156u
#define CAPA1_POS 37375236u  /* 108 x 256, 8 bits */
#define CAPA2_POS 37435516u
#define FONTE_P_POS 37660696u /* 252 x 36, 4 bits (VRAM 640, 0) */
#define FONTE_G_POS 37665296u /* 252 x 60, 4 bits (VRAM 640, 36) */
#define COURO_POS 1993040u    /* 128 x 64, 4 bits */

/* n bytes do BNS a partir de pos: setores de 2352 bytes, dados do 24 ao 2071. */
static int le_bns(FILE *f, uint32_t pos, void *destino, size_t n)
{
    uint8_t *d = destino;
    while (n) {
        uint32_t setor = BNS_SETOR + pos / 2048, dentro = pos % 2048;
        size_t parte = 2048 - dentro < n ? 2048 - dentro : n;
        if (fseek(f, (long)setor * 2352 + 24 + (long)dentro, SEEK_SET) || fread(d, 1, parte, f) != parte) return 0;
        d += parte, pos += (uint32_t)parte, n -= parte;
    }
    return 1;
}

static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static unsigned u16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/* Uma TIM com paleta em pos: confere o cabeçalho (bpp 0 = 4 bits, 1 = 8 bits; largura em pontos e altura)
 * e lê a paleta (cores) e os pontos, linha a linha, em destino (passo bytes por linha). */
static int le_tim(FILE *f, uint32_t pos, unsigned bpp, unsigned w, unsigned h, uint16_t *pal, unsigned cores,
                  uint8_t *destino, unsigned passo)
{
    uint8_t c[20], img[12];
    unsigned i, linha = bpp ? w : w / 2;
    if (!le_bns(f, pos, c, sizeof c)) return 0;
    if (u32(c) != 0x10u || u32(c + 4) != (8u | bpp)) return 0;
    uint32_t bl = u32(c + 8);
    if (u16(c + 16) < cores || bl != 12u + 2u * u16(c + 16) * u16(c + 18)) return 0;
    for (i = 0; i < cores; i++) {
        uint8_t p[2];
        if (!le_bns(f, pos + 20u + 2u * i, p, 2)) return 0;
        pal[i] = (uint16_t)u16(p);
    }
    pos += 8u + bl;
    if (!le_bns(f, pos, img, sizeof img)) return 0;
    if (u16(img + 8) * 2u != linha || u16(img + 10) != h) return 0;
    for (i = 0; i < h; i++)
        if (!le_bns(f, pos + 12u + i * linha, destino + (size_t)i * passo, linha)) return 0;
    return 1;
}

int tema_disco_le(const char *caminho_bin, TemaDisco *t)
{
    FILE *f;
    uint16_t pal[16];
    int ok;
    if (!caminho_bin || !t || !(f = fopen(caminho_bin, "rb"))) return 0;
    memset(t->fonte, 0, sizeof t->fonte);
    ok = le_tim(f, CAPA1_POS, 1, TEMA_ARTE_W, TEMA_ARTE_H, t->arte_pal[0], 256, t->arte[0], TEMA_ARTE_W) &&
         le_tim(f, CAPA2_POS, 1, TEMA_ARTE_W, TEMA_ARTE_H, t->arte_pal[1], 256, t->arte[1], TEMA_ARTE_W) &&
         le_tim(f, FONTE_P_POS, 0, 252, 36, pal, 16, &t->fonte[0][0], TEMA_FONTE_W / 2) &&
         le_tim(f, FONTE_G_POS, 0, 252, 60, pal, 16, &t->fonte[TEMA_FONTE_GRANDE_Y][0], TEMA_FONTE_W / 2) &&
         le_tim(f, COURO_POS, 0, TEMA_PEDRA_W, TEMA_PEDRA_H, t->pedra_pal, 16, &t->pedra[0][0], TEMA_PEDRA_W / 2);
    fclose(f);
    return ok;
}
