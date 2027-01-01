/* O tema das telas antes do jogo (modelo do port do Yu-Gi-Oh FM, kit 0.36.0), lido na hora do disco do
 * jogador: nada do jogo fica no repositório nem no pacote.
 *
 * Tudo vem do \TEKKEN3\TEKKEN3.BNS do Tekken 3 (USA), que começa no setor 250156 (imagens TIM soltas,
 * achadas em 21/12/2026):
 * - as duas artes da capa (108 x 256, 8 bits): o mosaico do fundo e o ícone que gira;
 * - as duas fontes do jogo (4 bits, só maiúsculas): a pequena (células de 12 x 12, 21 por linha) e a
 *   grande (células de 18 x 12, 14 por linha), as do "PUSH START" e dos menus;
 * - a textura de couro (128 x 64, 4 bits), para a moldura das caixas.
 * Também compila no PC (tests/telas_pc.c), para ver as telas. */
#ifndef TEKKEN3_PS2_TEMA_DISCO_H
#define TEKKEN3_PS2_TEMA_DISCO_H
#include <stdint.h>

#define TEMA_ARTES 2
#define TEMA_ARTE_W 108
#define TEMA_ARTE_H 256
#define TEMA_FONTE_W 256 /* a página: 4 bits por ponto, 128 bytes por linha */
#define TEMA_FONTE_H 96  /* a pequena em 0..35, a grande em 36..95 */
#define TEMA_FONTE_GRANDE_Y 36
#define TEMA_PEDRA_W 128 /* o couro, 4 bits, 64 bytes por linha */
#define TEMA_PEDRA_H 64

typedef struct {
    uint8_t arte[TEMA_ARTES][TEMA_ARTE_W * TEMA_ARTE_H];
    uint16_t arte_pal[TEMA_ARTES][256];
    uint8_t fonte[TEMA_FONTE_H][TEMA_FONTE_W / 2];
    uint8_t pedra[TEMA_PEDRA_H][TEMA_PEDRA_W / 2];
    uint16_t pedra_pal[16];
} TemaDisco;

/* Lê do .bin (MODE2/2352) do jogador. 1 = tudo lido. */
int tema_disco_le(const char *caminho_bin, TemaDisco *t);

#endif
