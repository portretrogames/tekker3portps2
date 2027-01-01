/*
 * spu.h — SPU do PS1 tocada na SPU2 do PS2 (ps1/spu.c; Tekken 3 V53).
 */
#ifndef PS2_SPU_H
#define PS2_SPU_H
#include <stdint.h>

/* som.c: escrita em 0x1F801C00-0x1F801FFF (off = endereço - 0x1F801000) */
void ps2_spu_escrita(uint32_t off, uint32_t v, unsigned w);
/* som.c: leitura de registrador que a SPU2 responde (ENDX, ENVX); 1 = tratou */
/* 0.32.0: KONs feitos pelo jogo desde o começo (o port vê se o som está parado) */
extern volatile uint32_t ps2_spu_n_kon;
int ps2_spu_leitura(uint32_t off, unsigned w, uint32_t *v);
/* som.c: DMA 4 (bit 0 do CHCR: 1 = RAM -> SPU) */
void ps2_spu_dma4(uint32_t madr, uint32_t bcr, uint32_t chcr);
/* som.c: uma vez por VBlank do PS1 */
void ps2_spu_vblank(void);
/* 0.55.0: 1 = pacote cheio com o IOP ocupado vai para uma fila em vez de parar o jogo (o port liga no começo) */
extern int ps2_spu_sem_espera;
/* 0.55.0: manda o próximo pacote da fila se o IOP estiver livre (bios_hle.c, a cada conferência de interrupções) */
void ps2_spu_bombear(void);

#endif
