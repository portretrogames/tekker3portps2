/* video640.c — ver video640.h. Veio do port do Yu-Gi-Oh (src/ps2/video640.c), com a entrada por setor.
 *
 * Os pedaços vão para um anel; o IPU lê dele por DMA. Se o jogo pulou quadros, os do meio são decodificados
 * também (os quadros P dependem deles). Um setor perdido para a imagem até o próximo grupo de quadros.
 * A libmpeg usa o scratchpad do EE (0x70000000) e os canais 3, 4, 8 e 9 do DMA: nada mais na camada ps1/ os usa. */
#include "video640.h"
#include "ram.h"

#include <dma_tags.h>
#include <gif_tags.h>
#include <gs_gp.h>
#include <gs_psm.h>
#include <kernel.h>
#include <libmpeg.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#define LARG 640
#define ALT 448
#define MBS ((LARG / 16) * (ALT / 16))
#ifndef KIT_VIDEO640_ANEL_KB
#define KIT_VIDEO640_ANEL_KB 2752   /* o adiantamento da ferramenta + os quadros na fila do jogo */
#endif
#define ANEL (KIT_VIDEO640_ANEL_KB * 1024u)
#define BLOCO 2048u
#define GUARDA 256u                 /* a libmpeg devolve ao IPU até 10 qwords de antes do endereço do DMA */
#define IMAGEM_BYTES (MBS * 1024u)
#define CADEIA_QW (4 + MBS * 6 + 1)
/* O que a libmpeg pede (_init_seq): 3 quadros de (linhas + 1) macroblocos + 1, e a tabela de posições. */
#define LIBMPEG_BYTES (3u * ((LARG / 16) * (ALT / 16 + 1) + 1) * 384u + MBS * 2u + 1024u)
#define TUDO (IMAGEM_BYTES + GUARDA + ANEL + CADEIA_QW * 16u)

#define D4_CHCR ((volatile uint32_t *)0x1000B400)
#define D4_MADR ((volatile uint32_t *)0x1000B410)
#define D4_QWC ((volatile uint32_t *)0x1000B420)

_Static_assert(TUDO <= PS2_JANELA_SPAD - PS2_RAM_SIZE, "o anel do video640 não cabe no meio da janela");

static uint8_t *imagem, *anel_mem, *anel;
static qword_t *cadeia;
static void *reserva;               /* segura a memória da libmpeg até a hora: ela não confere a alocação dela */
static int cadeia_qw, mpeg_on, nova, tem_imagem, sem_memoria;
static uint32_t base, chegou, lido; /* posições no fluxo; o anel guarda (posição - base) % ANEL */
static uint32_t saiu;               /* o número da última imagem pronta */
static s64 pts_atual;
static Video640Cab cab;             /* o do quadro do STR que está chegando */
static uint32_t prox_parte;         /* o pedaço do quadro que falta chegar */
static uint32_t pontos;             /* tamanho do quadro do STR (o que o jogo espera do MDEC) */
static uint32_t precisa[16];        /* cab.precisa dos últimos quadros, pelo número */
static uint32_t precisa_q[16];
unsigned g_video640_perdas, g_video640_feitos;

static int manda_ipu(void *u)
{
    int espera = 100000;
    (void)u;
    if (chegou - lido < BLOCO) return 0;
    while ((*D4_CHCR & 0x100) && --espera) {} /* o QWC já chegou a 0: falta só o canal fechar */
    if (!espera) return 0;
    *D4_MADR = (uint32_t)(uintptr_t)(anel + (lido - base) % ANEL);
    *D4_QWC = BLOCO / 16;
    *D4_CHCR = 0x101;
    lido += BLOCO;
    return 1;
}

static void *comeca_seq(void *u, MPEGSequenceInfo *si) { (void)u; (void)si; return imagem; }

static void para_mpeg(void)
{
    if (mpeg_on) MPEG_Destroy();
    mpeg_on = 0;
}

/* A cadeia leva os blocos de 16x16 que o IPU escreve; só o endereço de destino muda (video640_cadeia). */
static void monta_cadeia(void)
{
    qword_t *q = cadeia;
    uint8_t *img = imagem;
    int x, y;
    DMATAG_CNT(q, 3, 0, 0, 0); q++;
    PACK_GIFTAG(q, GIF_SET_TAG(2, 0, 0, 0, 0, 1), GIF_REG_AD); q++;
    PACK_GIFTAG(q, GS_SET_TRXREG(16, 16), GS_REG_TRXREG); q++;
    q++; /* o BITBLTBUF */
    for (y = 0; y < ALT; y += 16)
        for (x = 0; x < LARG; x += 16, img += 1024) {
            DMATAG_CNT(q, 4, 0, 0, 0); q++;
            PACK_GIFTAG(q, GIF_SET_TAG(2, 0, 0, 0, 0, 1), GIF_REG_AD); q++;
            PACK_GIFTAG(q, GS_SET_TRXPOS(0, 0, x, y, 0), GS_REG_TRXPOS); q++;
            PACK_GIFTAG(q, GS_SET_TRXDIR(0), GS_REG_TRXDIR); q++;
            PACK_GIFTAG(q, GIF_SET_TAG(64, 1, 0, 0, 2, 0), 0); q++;
            DMATAG_REF(q, 64, (uint32_t)(uintptr_t)img, 0, 0, 0); q++;
        }
    DMATAG_END(q, 0, 0, 0, 0); q++;
    cadeia_qw = (int)(q - cadeia);
}

static int prepara(void)
{
    if (!imagem) {
        /* nos 6 MB do meio da janela (ram.h), que ninguém usa: o port não tem 4 MB livres para o malloc */
        imagem = g_ps2_janela + PS2_RAM_SIZE;
        {
            anel_mem = imagem + IMAGEM_BYTES;
            anel = anel_mem + GUARDA;
            cadeia = (qword_t *)(anel + ANEL);
            memset(imagem, 0, TUDO);
            monta_cadeia();
            SyncDCache(imagem, imagem + TUDO);
        }
    }
    if (imagem && !reserva) reserva = memalign(64, LIBMPEG_BYTES);
    if (imagem && reserva) { sem_memoria = 0; return 1; }
    if (!sem_memoria) printf("video640: sem memoria (%u bytes)\n", (unsigned)LIBMPEG_BYTES);
    sem_memoria = 1;
    video640_fim();
    return 0;
}

static void guarda_bytes(const uint8_t *de, uint32_t n)
{
    while (n) {
        uint32_t em = (chegou - base) % ANEL, parte = ANEL - em < n ? ANEL - em : n;
        memcpy(anel + em, de, parte);
        SyncDCache(anel + em, anel + em + parte);
        if (em + parte == ANEL) {
            memcpy(anel_mem, anel + ANEL - GUARDA, GUARDA);
            SyncDCache(anel_mem, anel_mem + GUARDA);
        }
        de += parte; n -= parte; chegou += parte;
    }
}

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }

void video640_setor(const uint8_t *setor)
{
    const uint8_t *s = setor + 24, *corpo;
    uint32_t parte, de, n, pos;
    if (le16(s) != 0x160u || le16(s + 2) != 0x8001u) return;
    parte = le16(s + 4);
    if (parte == 0) {
        memcpy(&cab, s + 32, sizeof(cab));
        if (cab.magica != V640_MAGICA) { prox_parte = 0; return; }
        pontos = le16(s + 16) * le16(s + 18);
        precisa[cab.quadro & 15u] = cab.precisa;
        precisa_q[cab.quadro & 15u] = cab.quadro;
        if (cab.quadro == 1) {      /* o vídeo começa (ou recomeça) */
            para_mpeg();
            nova = tem_imagem = 0;
            g_video640_perdas = g_video640_feitos = 0;
            if (!prepara()) { prox_parte = 0; return; }
        } else if (!imagem) { prox_parte = 0; return; }
    } else if (!prox_parte || parte != prox_parte || le16(s + 8) != (cab.quadro & 0xFFFFu)) {
        prox_parte = 0;             /* faltou setor: o resto deste quadro não serve (a falha aparece no próximo) */
        return;
    }
    prox_parte = parte + 1u;
    /* o trecho do fluxo que está neste setor */
    de = parte ? parte * 2016u - V640_CAB : 0u;
    if (de >= cab.bytes) return;
    corpo = s + 32 + (parte ? 0u : V640_CAB);
    n = parte ? 2016u : 2016u - V640_CAB;
    if (n > cab.bytes - de) n = cab.bytes - de;
    pos = cab.pos + de;
    if (mpeg_on) {
        if ((int32_t)(pos + n - chegou) <= 0) return;                         /* releitura */
        if (pos == chegou && chegou + n - lido <= ANEL - 2u * BLOCO) { guarda_bytes(corpo, n); return; }
        g_video640_perdas++;
        para_mpeg();
    }
    {   /* Começo, ou volta depois de uma perda: só num grupo de quadros. */
        uint32_t em = cab.gop & 0xFFFFu;
        if (cab.gop == 0xFFFFFFFFu || em < de || em >= de + n || !prepara()) return;
        base = chegou = lido = cab.pos + em;
        saiu = (cab.gop >> 16) - 1u;
        *D4_CHCR = 0;
        MPEG_Initialize(manda_ipu, NULL, comeca_seq, NULL, &pts_atual);
        mpeg_on = 1;
        guarda_bytes(corpo + (em - de), n - (em - de));
    }
}

/* O quadro mínimo da ferramenta, depois do descompactador do jogo: [q|Cr] FE00 [q|Cb] FE00 [q|Y -400] FE00 ... */
uint32_t video640_mdec(const uint16_t *h, uint32_t n)
{
    uint32_t q;
    if (n < 12u || !pontos || h[1] != 0xFE00u || h[3] != 0xFE00u || h[5] != 0xFE00u || (h[4] & 0x3FFu) != 0x270u ||
        (h[6] & 0x3FFu) != 0x270u || h[0] >> 10 != 1u) return 0;
    q = ((h[0] & 0x3FFu) >> 2) << 7 | (h[2] & 0x3FFu) >> 2;
    if (!imagem || precisa_q[q & 15u] != q) return pontos;
    while (mpeg_on && saiu < q && (int32_t)(chegou - precisa[q & 15u]) >= 0) {
        s64 pts;
        free(reserva);              /* o primeiro quadro: a libmpeg aloca agora */
        reserva = NULL;
        if (!MPEG_Picture(imagem, &pts)) { /* dado ruim: espera o próximo grupo */
            g_video640_perdas++;
            para_mpeg();
            break;
        }
        saiu++;
        g_video640_feitos++;
        nova = tem_imagem = 1;
    }
    return pontos;
}

int video640_ativo(void) { return tem_imagem; }
int video640_nova(void) { return nova; }
void video640_mostrada(void) { nova = 0; }

void *video640_cadeia(uint32_t bp, int *qwords)
{
    qword_t *q = cadeia + 3;
    PACK_GIFTAG(q, GS_SET_BITBLTBUF(0, 0, 0, bp, LARG / 64, GS_PSM_32), GS_REG_BITBLTBUF);
    SyncDCache(cadeia, cadeia + cadeia_qw);
    *qwords = cadeia_qw;
    return cadeia;
}

void video640_fim(void)
{
    para_mpeg();
    if (g_video640_feitos) printf("video640: %u imagens, %u perdas\n", g_video640_feitos, g_video640_perdas);
    g_video640_feitos = 0;
    free(reserva); reserva = NULL;
    imagem = NULL;
    nova = tem_imagem = 0;
    prox_parte = 0;
}
