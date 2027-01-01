/* common.h — no lugar do common.h do ps1-tests (que fala com o hardware): as mesmas funções, feitas em shim.c. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <psxgpu.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CPU2VRAM { unsigned int tag; unsigned char p0, p1, p2, code; unsigned short x0, y0, w, h; unsigned int data; } CPU2VRAM;
typedef struct VRAM2CPU { unsigned int tag; unsigned char p0, p1, p2, code; unsigned short x0, y0, w, h; } VRAM2CPU;

void initVideo(int width, int height);
void fillRect(int x, int y, int w, int h, int r, int g, int b);
void clearScreenColor(uint8_t r, uint8_t g, uint8_t b);
void clearScreen(void);
void setMaskBitSetting(bool setBit, bool checkBit);
void gpuNop(void);
uint32_t ReadGPUstat(void);
void writeGP0(uint8_t cmd, uint32_t value);
void writeGP1(uint8_t cmd, uint32_t data);
uint32_t readGPU(void);
void vramPut(int x, int y, uint16_t pixel);
uint32_t vramGet(int x, int y);
void vramReadDMA(int x, int y, int w, int h, uint16_t *ptr);
void vramWrite(int x, int y, int w, int h, uint16_t *ptr);
void vramWriteDMA(int x, int y, int w, int h, uint16_t *ptr);
void vramToVramCopy(int srcX, int srcY, int dstX, int dstY, int w, int h);
void kit_gp0_escreve(uint32_t v);
void FntInit(void);
void FntPos(int x, int y);
void FntPrintf(const char *fmt, ...);
int kit_rand(void);
void kit_srand(unsigned s);   /* o "*GP0 = valor" direto no registrador vira esta chamada (roda_gpu.sh troca) */

#ifdef __cplusplus
}
#endif
#define rand kit_rand      /* depois dos cabeçalhos do sistema: só o código do teste usa */
#define srand kit_srand
