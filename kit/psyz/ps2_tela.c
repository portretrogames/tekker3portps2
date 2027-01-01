// SPDX-License-Identifier: MIT
// Tela do PS2 da PsyZ (API Ps2Tela_*, psyz_ps2.h).
// Compilado no alvo psyz_ps2_os (includes do ps2sdk antes; ver ps2_os.c).
//
// 0.40.0: o trabalho é o de kit/comum/tela_gs.c, o MESMO da recompilação (ps1/video_gs.c): modos,
// posição, memória do GS (VRAM do PS1 + cache do gs_render), cópia da VRAM para a textura e o sprite
// na tela. Incluído aqui para o CMake do SOTN não mudar. Fica aqui só a API da PsyZ e o jeito dela:
// um buffer de 32 bits, as telas (AJUSTES, "a imagem apareceu?") no 480i de 448 linhas que toda TV
// mostra, e as threads de som e da vigia acordadas no VBlank.
//
// Modos (Ps2Tela_AbrirModo): o jogo no que o jogador escolheu nos AJUSTES (ps2_telas.c) ou no do teste
// da bancada (kit/teste_video.h). 480p: 640x480 (as 240 linhas do PS1 dobradas, sem sobra); 16:9: a
// imagem 4:3 no meio, 480 de largura, com faixas pretas (a TV larga estica de volta); 240p e o 480i do
// teste: 640x240, o quadro do PS1 linha por linha (no 480i cada linha aparece nos dois campos). O modo
// é escolhido antes de a VRAM do PS1 ir para o GS (Ps2Tela_IniciarDesenho).
#include <kernel.h>
#include <dmaKit.h>
#include <gsKit.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <timer.h>
#include "gs_render.h"
#include "psyz_ps2.h"
#include "../comum/tela_gs.c"

_Static_assert(PS2_TELA_MENU == TELA_GS_480I && PS2_TELA_240P == TELA_GS_240P &&
               PS2_TELA_480P == TELA_GS_480P && PS2_TELA_480I_240 == TELA_GS_480I_240, "modos de vídeo");

#define TELA_W TELA_GS_LARGURA

// Inicialização testada no console desde o Tekken 3: NTSC entrelaçado em FIELD, um buffer só e sem
// limpar a tela antes de desenhar (limpar fazia a TV mostrar faixas pretas).
static const TelaGsJeito jeito_psyz = {GS_PSM_CT32, 448u, 0};
static int modo_ok; // a última Ps2Tela_AbrirModo terminou bem

static void AoVBlank(void) {
    if (g_Ps2SomThread >= 0) {
        iWakeupThread(g_Ps2SomThread); // ps2_som.c: roda na volta da interrupção
    }
    if (g_Ps2VigiaThread >= 0 && tela_gs_vblanks() % 60u == 0) {
        iWakeupThread(g_Ps2VigiaThread); // ps2_vigia.c (sotn_log.elf), ~1 s
    }
}

int Ps2Tela_TemVBlank(void) { return tela_gs_tem_vblank(); }
unsigned int Ps2Tela_VBlanks(void) { return tela_gs_vblanks(); }
int Ps2Tela_Modo(void) { return modo_ok ? tela_gs_modo() : -1; } // -1: nenhum modo aberto

static void Limpar(void) {
    if (g_gsr_ativo) {
        gsr_flush(); // o que o gs_render tem na fila vai antes do gsKit
        dmaKit_wait(DMA_CHANNEL_GIF, 0);
    }
    tela_gs_limpar();
    gsr_estado_perdido();
}

// Abre o modo de vídeo (PS2_TELA_*). Antes do desenho do GS (Ps2Tela_IniciarDesenho) dá para trocar
// quantas vezes quiser: a memória do GS é refeita do zero. Depois, não.
int Ps2Tela_AbrirModo(int modo, int larga) {
    if (tela_gs_desenho_pronto()) {
        printf("ps2: tela: modo não muda depois do desenho no GS\n");
        return -1;
    }
    if (!tela_gs_base(AoVBlank)) {
        return -1;
    }
    modo_ok = 0;
    if (!tela_gs_abrir(&jeito_psyz, modo, larga)) {
        return -1;
    }
    Limpar();
    modo_ok = 1;
    return 0;
}

// 16:9 com faixas pretas (só no 480p): no jogo também (L2+R2+X)
void Ps2Tela_Larga(int larga) {
    if (tela_gs_larga(larga)) {
        Limpar(); // as faixas ficam pretas (a tela não é limpa a cada quadro)
    }
}

int Ps2Tela_EhLarga(void) { return tela_gs_img_w() < TELA_W; }

int Ps2Tela_IniciarDesenho(const unsigned short* sombra, int usar_gs) {
    if (!tela_gs() || !modo_ok) {
        return -1;
    }
    tela_gs_iniciar_desenho(sombra, usar_gs);
    Limpar();
    return 0;
}

void Ps2Tela_Mostrar(const unsigned short* vram, int x, int y, int w, int h, int cor24) {
    GSTEXTURE t;
    if (!tela_gs()) {
        return;
    }
    if (g_gsr_ativo) {
        gsr_flush(); // o que o gs_render tem na fila vai antes do gsKit
        dmaKit_wait(DMA_CHANNEL_GIF, 0);
    }
    if (!vram || w <= 0 || h <= 0) {
        tela_gs_limpar();
        gsr_estado_perdido();
        return;
    }
    if (w > (int)TELA_GS_LARGURA) {
        w = TELA_GS_LARGURA;
    }
    if (h > (int)TELA_GS_TEX_ALTURA) {
        h = TELA_GS_TEX_ALTURA;
    }
    // vídeos (24 bits): CT24 se couber na área da textura; senão, convertido para 15 bits
    if (!(cor24 && tela_gs_copiar24(vram, (unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, NULL, &t))) {
        t = tela_gs_copiar15(vram, (unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h, cor24, NULL);
    }
    tela_gs_desenhar(&t, (unsigned)w, (unsigned)h, tela_gs_altura());
    gsr_estado_perdido(); // o gsKit mexeu nos registradores do GS
}

// Quadro para as telas do kit desenharem sem alocar nada no meio do jogo (revisão: um memalign de
// 280 KB podia falhar com o heap picado). É o buffer da textura: o Ps2Tela_MostrarRgb converte no lugar.
uint32_t* Ps2Tela_QuadroRgb(void) { return (uint32_t*)tela_gs_imagem(); }

// Telas do kit (abertura, AJUSTES): quadro 0x00RRGGBB feito pela CPU, com o brilho 0..128, esticado na
// tela inteira, em 32 bits (tela_gs_rgb).
void Ps2Tela_MostrarRgb(const uint32_t* q, int w, int h, int brilho) {
    GSTEXTURE t;
    if (!tela_gs() || w <= 0 || h <= 0) {
        return;
    }
    if (g_gsr_ativo) {
        gsr_flush();
        dmaKit_wait(DMA_CHANNEL_GIF, 0);
    }
    if (!tela_gs_rgb(q, (unsigned)w, (unsigned)h, brilho, &t)) {
        return;
    }
    tela_gs_desenhar(&t, (unsigned)w, (unsigned)h, tela_gs_altura());
    gsr_estado_perdido();
}

// Desenho no GS: copia a área mostrada da VRAM do PS1 (na memória do GS) para a tela, sem passar pela RAM.
void Ps2Tela_MostrarGs(int x, int y, int w, int h) {
    GSGLOBAL* gs = tela_gs();
    if (!gs || !g_gsr_ativo) {
        return;
    }
    gsr_exibir_em(gs->ScreenBuffer[0], TELA_W / 64u, gs->PSM, tela_gs_img_x(), tela_gs_img_w(),
                  (unsigned)gs->Height, (unsigned)x, (unsigned)y, (unsigned)w, (unsigned)h);
}
