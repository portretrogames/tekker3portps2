/*
 * jogo_ganchos.h — o que a camada ps1/ chama e que o PORT tem de fornecer (kit 0.12.0).
 *
 * Antes cada arquivo da ps1/ declarava isso com "extern" solto (às vezes dentro da função), e um segundo jogo
 * de PS1 só descobria o que faltava no link. Aqui fica a lista, com quem fornece no Tekken 3 (o modelo).
 * Faltou algum? O link para com "undefined reference" no nome daqui.
 */
#ifndef PS1_JOGO_GANCHOS_H
#define PS1_JOGO_GANCHOS_H

#include <stdint.h>
#include "cpu_state.h"

/* ---- Despacho do código gerado (psxrecomp) ----
 * Tekken: gerados pelo psxrecomp em SLUS_*_dispatch.c; o 3º vem do ps2/tools/transformar_gerado.py. */
int  psx_game_is_function_entry(uint32_t addr);   /* interp.c: 1 = começo de função recompilada */
int  psx_game_text_native_ok(uint32_t addr);      /* interp.c: 1 = o código na RAM ainda é o original */
void ps2_despacho_paginas_de_codigo(void);        /* exe.c: marca as páginas com código depois de carregar */

/* ---- Rotinas de overlay em C nativo (nativo_overlay.h tem a tabela) ----
 * Tekken: ps2_nat_overlays / ps2_nat_n_overlays no build/r/nativo.c (tools/nativo.py) e
 * ps2_nat_executar_overlay no ps2/runtime/nativo_ganchos.c. Port sem rotinas nativas: tabela vazia
 * (n = 0) e uma ps2_nat_executar_overlay que só chama a rotina. */
int ps2_nat_executar_overlay(CPUState *cpu, uint32_t ini, void (*nat)(CPUState *));

/* ---- Memory card do PS2 (onde fica a imagem do cartão do PS1 de cartao_ps1.c) ----
 * Tekken: ps2/runtime/cartao_ps2.c. Port sem save: ps2_cartao_vblank vazia e ps2_cartao_conferir
 * devolvendo 0 (o jogo vê a porta vazia). */
void ps2_cartao_vblank(void);          /* video_gs.c: uma vez por VBlank (gravação em etapas) */
int  ps2_cartao_conferir(int porta);   /* bios_hle.c: _card_info/_card_load; 1 = a porta tem cartão */

#endif
