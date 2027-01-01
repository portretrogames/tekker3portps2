/*
 * io.h — registradores de hardware do PS1 (0x1F801000-0x1F802FFF).
 *
 * Fase 2: implementação mínima para o jogo avançar na inicialização.
 *  - Interrupções: I_STAT (0x1F801070) / I_MASK (0x1F801074)
 *  - Timers 0-2 (0x1F801100-0x1F80112F), contados pelo relógio do EE
 *  - DMA (0x1F801080-0x1F8010F7): conclusão instantânea; canal 1
 *    escreve zeros, canal 3 lê CD e canal 6 monta a ordering table
 *  - MDEC: status pronto e dados descartados, sem decodificação
 *  - GPU: comandos GP0/GP1 e DMA2 no módulo gpu.c
 *  - SPU: apenas registradores mínimos, sem reprodução
 *  - O resto: registrador genérico (guarda o valor)
 */
#ifndef PS2_IO_H
#define PS2_IO_H

#include <stdint.h>

/* Bits de I_STAT/I_MASK */
#define IRQ_VBLANK 0
#define IRQ_GPU    1
#define IRQ_CDROM  2
#define IRQ_DMA    3
#define IRQ_TMR0   4
#define IRQ_TMR1   5
#define IRQ_TMR2   6
#define IRQ_PAD    7
#define IRQ_SIO    8
#define IRQ_SPU    9

void     ps2_io_init(void);
int      ps2_io_hit(uint32_t address);          /* 1 se é I/O tratado aqui */
uint32_t ps2_io_read(uint32_t address, unsigned width);
void     ps2_io_write(uint32_t address, uint32_t value, unsigned width);

void     ps2_irq_raise(unsigned bit);
void     ps2_irq_ack(unsigned bit);
uint32_t ps2_irq_pending(void);                /* I_STAT & I_MASK */

/* 0.55.0: zona do perfil (kit/perfil.h). A camada do PS1 marca em que parte dela o EE entrou por último; o
 * perfil conta por zona as amostras que caem FORA do código (o EE dormindo à espera do IOP): assim se vê quem
 * fez o jogo esperar. 8 = escrita em E/S, 9 = leitura de E/S, 10 = BIOS, 11 = controle/timers/DMA,
 * 12 = CD, 13 = fila do som, 14 = VBlank (vídeo, controle, memory card), 15 = VBlank (som). Uma gravação
 * numa variável; sem o perfil ligado não muda nada. */
#ifdef _EE
extern volatile int kit_perfil_zona;
#define PS2_ZONA(n) (kit_perfil_zona = (n))
#else
#define PS2_ZONA(n) ((void)0)
#endif
void     ps2_timers_poll(void);                /* IRQs dos timers */
void     ps2_dma_poll(void);                   /* V48: fim atrasado do DMA1 */

/* Relógio do PS1 (33,8688 MHz) derivado do contador do EE. */
uint32_t ps2_ps1_cycles(void);

/* V56: liga/desliga o adiantamento das esperas da libpad (io.c) */
void ps2_timer_pad_adianta(int ligar);

#endif
