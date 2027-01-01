/* video640.h — vídeo de 640x448 (MPEG-2 pelo IPU do PS2) no lugar de um STR do PS1. Só com -DKIT_VIDEO640 e
 * -lmpeg (KIT_VIDEO640_OBJS e KIT_VIDEO640_LIBS no kit.mk); sem isso nada muda.
 *
 * O fluxo MPEG-2 vem nos próprios setores do STR, numa cópia do disco feita por ferramentas/troca_video640.c: a
 * leitura, o ritmo e o som XA são os do jogo. No disco original não há a marca, e o vídeo segue pelo MDEC.
 * O número do quadro atravessa o descompactador do jogo dentro de um quadro mínimo do MDEC. */
#ifndef PS2_VIDEO640_H
#define PS2_VIDEO640_H
#include <stdint.h>

#define V640_MAGICA 0x30343654u /* "T640" */
#define V640_CAB 48
typedef struct Video640Cab {
    uint8_t mdec[20];
    uint32_t magica;
    uint32_t quadro;   /* de 1 em diante, como no STR */
    uint32_t pos;      /* onde o pedaço começa no fluxo */
    uint32_t bytes;
    uint32_t precisa;  /* até onde o fluxo precisa ter chegado para este quadro sair */
    uint32_t gop;      /* baixo: onde começa um grupo neste pedaço; alto: o quadro dele (0xFFFFFFFF: não há) */
    uint32_t quadros;
} Video640Cab;

void  video640_setor(const uint8_t *setor);              /* cdrom.c: um setor de dados (2352 bytes) saiu do disco */
/* mdec.c: a entrada de um comando de decodificar. Se for do 640x448, decodifica a imagem e devolve quantos
 * pontos o MDEC tem de entregar (pretos); senão 0. */
uint32_t video640_mdec(const uint16_t *h, uint32_t n);
int   video640_ativo(void);                              /* 1: há imagem do 640x448 para mostrar */
int   video640_nova(void);                               /* 1 uma vez por imagem */
void  video640_mostrada(void);
void *video640_cadeia(uint32_t bp, int *qwords);         /* DMA em cadeia que leva a imagem ao GS (CT32) */
void  video640_fim(void);
#endif
