// SPDX-License-Identifier: MIT
/* tela_gs.h — a tela do PS2 dos ports de PS1, a MESMA para todos (kit/comum, 0.40.0).
 *
 * Junta o que ps1/video_gs.c (Tekken, Crash, gerador) e psyz/ps2_tela.c (SOTN) faziam em dobro:
 * DMA do GS e interrupção de VBlank, modos de vídeo (480i, 240p, 480p, 16:9 com faixas pretas, o 480i
 * com o quadro do 240p da bancada), posição da imagem na TV (PCRTC), a memória do GS para a VRAM do
 * PS1 e o cache de texturas do gs_render, a cópia da VRAM do PS1 para a textura (15 e 24 bits) e o
 * sprite que estica a imagem na tela. Corrigir aqui vale para todos.
 *
 * O que continua em cada camada (é diferente de verdade, não cópia):
 * - ps1/video_gs.c: os 2 buffers com a troca no VBlank, o controle e o VBlank emulado do PS1, a sombra
 *   da VRAM da GPU emulada (o que a CPU escreveu);
 * - psyz/ps2_tela.c: a API Ps2Tela_* da PsyZ (threads de som e vigia acordadas no VBlank).
 * O jeito de cada uma (buffer de 16 ou 32 bits, 480 ou 448 linhas no 480i, 1 ou 2 buffers) vem em
 * TelaGsJeito. */
#ifndef KIT_TELA_GS_H
#define KIT_TELA_GS_H

#include <stdint.h>
#include <gsKit.h>

/* Modos (os mesmos números de PS2_VIDEO_* da ps1/ e PS2_TELA_* da psyz/) */
enum { TELA_GS_480I = 0, TELA_GS_240P = 1, TELA_GS_480P = 2, TELA_GS_480I_240 = 3 };

#define TELA_GS_LARGURA 640u        /* largura do buffer da tela (FBW 10) */
#define TELA_GS_TEX_ALTURA 512u     /* textura da imagem: até 640 x 512 em 16 bits */

typedef struct {
    unsigned psm;           /* buffer da tela: GS_PSM_CT16 (ps1/) ou GS_PSM_CT32 (psyz/) */
    unsigned altura_480i;   /* linhas do buffer no 480i: 480 (ps1/) ou 448 (psyz/) */
    int dois_buffers;       /* 1: reserva o 2º buffer (a troca no VBlank é de quem usa) */
} TelaGsJeito;

/* Uma vez: DMA do GS e a interrupção de VBlank. no_vblank roda dentro da interrupção, depois de contar o
 * VBlank (pode ser NULL). 1 = ok (o DMA é obrigatório; a interrupção, não: ver tela_gs_vblanks). */
int tela_gs_base(void (*no_vblank)(void));
int tela_gs_tem_vblank(void);
/* VBlanks reais do PS2; sem a interrupção, pelo relógio do barramento (59,94 Hz) */
unsigned tela_gs_vblanks(void);

/* (Re)abre a tela no modo pedido; a memória do GS é refeita do zero. Só antes de
 * tela_gs_iniciar_desenho. larga = 16:9 (só no 480p). 1 = ok. */
int tela_gs_abrir(const TelaGsJeito *jeito, int modo, int larga);
GSGLOBAL *tela_gs(void);            /* NULL antes de abrir */
int tela_gs_modo(void);
unsigned tela_gs_altura(void);      /* linhas do buffer da tela no modo aberto */
unsigned tela_gs_img_x(void);       /* onde a imagem vai na largura (16:9: faixas pretas dos lados) */
unsigned tela_gs_img_w(void);
uint32_t tela_gs_buffer(int i);     /* endereço do buffer 0 ou 1 (sem o 2º, os dois são o mesmo) */
/* posição da imagem na TV (pontos da tela e linhas; 0, 0 = a de sempre), na hora */
void tela_gs_posicao(int x, int y);
/* 16:9 com faixas pretas (só no 480p): 1 se mudou (quem usa limpa os buffers) */
int tela_gs_larga(int larga);

/* Reserva no GS a VRAM do PS1 (1 MB) e o cache de texturas e liga o gs_render. Depois o modo fica.
 * 1 = desenho no GS; 0 = desenho por software (usar_gs 0 ou memória do GS curta). */
int tela_gs_iniciar_desenho(const uint16_t *sombra, int usar_gs);
int tela_gs_desenho_pronto(void);
/* 0.71.0: o cache de texturas no GS (endereço em bytes e tamanho), para quem o usa no lugar do gs_render por um
 * tempo (vídeo de 640x448). Depois: gsr_cache_perdido. 0 = não há. */
uint32_t tela_gs_cache(uint32_t *bytes);
uint32_t tela_gs_textura_fim(void); /* onde acaba a área que começa no buffer 0 (buffers e textura da tela) */

/* A imagem que vai para a textura (RAM, 640 x 512 x 2 bytes) */
uint16_t *tela_gs_imagem(void);

/* Sombra (só ps1/): onde a VRAM na RAM está em dia. NULL = toda em dia. */
enum { TELA_GS_SOMBRA_VELHA = 0, TELA_GS_SOMBRA_MISTA = 1, TELA_GS_SOMBRA_EM_DIA = 2 };
typedef struct {
    const uint64_t *em_dia;
    int (*faixa)(unsigned y, unsigned x, unsigned n_hw);           /* TELA_GS_SOMBRA_* da linha */
    int (*hw)(const uint64_t *em_dia, unsigned x_hw, unsigned y);  /* 1 = halfword em dia */
} TelaGsSombra;

/* Copia (x, y, w, h) da VRAM do PS1 para a imagem em 16 bits do GS, linhas de w pixels; cor24 = área
 * de 24 bits convertida para 15. Devolve a textura pronta (CT16). */
GSTEXTURE tela_gs_copiar15(const uint16_t *vram, unsigned x, unsigned y, unsigned w, unsigned h,
                           int cor24, const TelaGsSombra *s);
/* 24 bits como textura CT24 (sem converter), linhas de w8 = w arredondado a 8. 0 = não cabe (usar
 * tela_gs_copiar15 com cor24). */
int tela_gs_copiar24(const uint16_t *vram, unsigned x, unsigned y, unsigned w, unsigned h,
                     const TelaGsSombra *s, GSTEXTURE *saida);
/* Quadro 0x00RRGGBB (telas do kit) com brilho 0..128: CT32 se couber (cor cheia), senão CT16. q pode
 * ser a própria tela_gs_imagem() (converte no lugar). 0 = tamanho inválido. */
int tela_gs_rgb(const uint32_t *q, unsigned w, unsigned h, int brilho, GSTEXTURE *saida);

/* Manda a textura (w x h usados) e a estica em img_x..img_x+img_w x 0..alt_destino no buffer ativo do
 * gsKit; espera o GS. Amostra no centro de cada pixel da tela. */
void tela_gs_desenhar(GSTEXTURE *t, unsigned w, unsigned h, unsigned alt_destino);
void tela_gs_desenhar_em(GSTEXTURE *t, unsigned w, unsigned h, unsigned y, unsigned alt_destino);   /* 0.71.0: a partir da linha y */
/* 0.71.0: o valor de DISPLAY1/2 para mostrar só linhas do buffer, desce linhas abaixo do normal (480p e 240p) */
uint64_t tela_gs_display(unsigned linhas, int desce);
/* Limpa o buffer ativo do gsKit (preto) e espera o GS */
void tela_gs_limpar(void);

#endif
