/*
 * pad.h — porta de controle/memory card do PS1 (SIO0, 0x1F801040-0x1F80104F).
 *
 * Simula um controle digital (SCPH-1080) na porta 1 e, com o controle 2 do
 * PS2 ligado, na porta 2 (V59); memory cards: desconectados. Os botões vêm
 * de ps2_pad_botoes (ativo em 0, formato do PS1), preenchido por video_gs.c
 * a cada VBlank com os controles do PS2 (kit).
 */
#ifndef PS2_PAD_H
#define PS2_PAD_H

#include <stdint.h>

extern uint16_t ps2_pad_botoes[2];   /* 0xFFFF = nada apertado */
extern uint8_t  ps2_pad_ligado[2];   /* 1 = porta responde (a 1 sempre) */

void     ps2_pad_reset(void);
void     ps2_pad_tick(void);     /* entrega a IRQ de ACK adiada */
/* 0.30.0: 1 depois que o jogo mandou um comando de controle (0x01) pela SIO: a
 * libpad (PadInitDirect) lê sozinha e a BIOS HLE não grava mais nos buffers do
 * InitPAD dela (bios_hle.c). */
extern int ps2_pad_sio_jogo;
/* 0.32.0: botões que o PORT força apertados no controle 1 (ativo em 0, como
 * ps2_pad_botoes; 0xFFFF = nenhum). video_gs.c aplica depois de ler o controle. */
extern uint16_t ps2_pad_forcar;
int ps2_pad_ack_ocupado(void);       /* io.c: esperas da libpad (ver pad.c) */
uint32_t ps2_pad_read(uint32_t off, unsigned w);    /* off = 0x40..0x4F */
void     ps2_pad_write(uint32_t off, uint32_t v, unsigned w);

#endif
