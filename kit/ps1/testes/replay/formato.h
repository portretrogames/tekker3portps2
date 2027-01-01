/* formato.h — gravação de comandos da GPU do PS1 (.rgp). Só para teste. Palavras de 32 bits, a menor primeiro.
 *
 *   RgpCabecalho | VRAM que está no GS (1 MB) | sombra em RAM do gpu.c (1 MB) | mapa sombra_ok (64 KB) | registros
 *
 * As duas cópias da VRAM vão separadas: as texturas de 4/8 bits saem da sombra, e ela pode estar velha onde o GS
 * desenhou. Cada registro é uma palavra (op << 28 | n) e, menos em LEITURA, n palavras de dados: a mesma chamada
 * que o jogo fez, com o mesmo tamanho. */
#ifndef RGP_FORMATO_H
#define RGP_FORMATO_H
#include <stdint.h>

#define RGP_MAGICO 0x31504752u          /* "RGP1" */
#define RGP_VRAM (1024u * 512u * 2u)
#define RGP_MAPA (512u * PS2_GPU_SOMBRA_PALAVRAS * 8u)

typedef struct {
    uint32_t magico, janela, area_ini, area_fim, offset, status;
    uint32_t gp1[6];                    /* últimos GP1 03h a 08h */
    uint32_t vblank, livre[3];
} RgpCabecalho;                         /* 64 bytes */

enum { RGP_GP0 = 1, RGP_BLOCO, RGP_IMAGEM, RGP_GP1, RGP_LEITURA, RGP_QUADRO };

/* arquivo de saída do repete_gpu: um destes e a VRAM inteira (1 MB) por quadro */
typedef struct { uint32_t quadro, x, y, w, h, livre[3]; } RgpImagem;
#endif
