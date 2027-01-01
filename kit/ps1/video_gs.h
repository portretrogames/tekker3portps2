#ifndef PS2_VIDEO_GS_H
#define PS2_VIDEO_GS_H
#include <stdint.h>

/* 0.36.0: modos de vídeo (tela AJUSTES do port). O 480i é o de sempre (as telas e os ports antigos). */
enum { PS2_VIDEO_480I = 0, PS2_VIDEO_240P = 1, PS2_VIDEO_480P = 2 };

/* Tela no 480i e o desenho do GS (VRAM do PS1): o de sempre (Tekken, Crash). */
int ps2_video_init(void);

/* 0.36.0, em etapas (ports com a tela AJUSTES): ps2_video_init_telas (só a tela, 480i, para a abertura e o
 * AJUSTES); ps2_video_abrir_modo quantas vezes quiser (refaz a memória do GS); ps2_video_iniciar_desenho
 * uma vez, antes do jogo (depois o modo não muda mais). 1 = ok. */
int ps2_video_init_telas(void);
int ps2_video_abrir_modo(int modo, int larga);   /* PS2_VIDEO_*; larga = 16:9, só vale no 480p */
int ps2_video_iniciar_desenho(void);
int ps2_video_modo(void);
void ps2_video_larga(int larga);                 /* 16:9 com faixas pretas (só no 480p), também no jogo */
int ps2_video_eh_larga(void);
/* 0.36.0: posição da imagem na TV (pontos da tela e linhas; 0, 0 = a de sempre), na hora, em todos os modos */
void ps2_video_posicao(int x, int y);

void ps2_video_vblank(void);

/* V59 (abertura.c): mostra um quadro w x h (0x00RRGGBB) na tela inteira,
 * um por VBlank. w <= 640, h <= 512. */
void ps2_video_mostrar_rgb(const uint32_t *p, unsigned w, unsigned h);

#endif
