// SPDX-License-Identifier: MIT
/* tela_gs.c — ver tela_gs.h. A tela do PS2 dos ports de PS1, a MESMA para todos (kit/comum, 0.40.0).
 * Junta ps1/video_gs.c (Tekken V48–V61, kit 0.33–0.37) e psyz/ps2_tela.c (SOTN); onde as duas faziam
 * diferente, ficou a versão mais nova (anotado no ponto). */
#include "pcrtc.h"
#include "tela_gs.h"
#include "gs_render.h"

#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <timer.h>
#include <dmaKit.h>

static GSGLOBAL *tg_gs;
static GSTEXTURE tg_tex;               /* a textura da imagem no GS (640 x 512 em 16 bits) */
static uint16_t tg_imagem[TELA_GS_LARGURA * TELA_GS_TEX_ALTURA] __attribute__((aligned(128)));
static uint32_t tg_buf[2];
static unsigned tg_h = 480u, tg_img_x, tg_img_w = TELA_GS_LARGURA;
static int tg_modo = TELA_GS_480I;
static int tg_pos_x, tg_pos_y;
static int tg_desenho_pronto;
static uint32_t tg_cache_ini, tg_cache_bytes;

/* ---------------- VBlank ---------------- */
static volatile unsigned tg_vblanks;
static int tg_vblank_ok;
static void (*tg_no_vblank)(void);

static int tg_ao_vblank(int causa)
{
    (void)causa;
    tg_vblanks++;
    if (tg_no_vblank) tg_no_vblank();
    ExitHandler();
    return -1;
}

int tela_gs_base(void (*cb)(void))
{
    static int pronta;
    if (pronta) return 1;
    if (dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                    D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1u << DMA_CHANNEL_GIF) < 0 ||
        dmaKit_chan_init(DMA_CHANNEL_GIF) < 0) {
        printf("tela_gs: falha no DMA do GS\n");
        return 0;
    }
    tg_no_vblank = cb;
    if (AddIntcHandler(INTC_VBLANK_S, tg_ao_vblank, 0) >= 0) {
        EnableIntc(INTC_VBLANK_S);
        tg_vblank_ok = 1;
    } else {
        printf("tela_gs: sem interrupção de VBlank, usando o relógio do EE\n");
    }
    pronta = 1;
    return 1;
}

int tela_gs_tem_vblank(void) { return tg_vblank_ok; }

/* Sem a interrupção, conta pelo relógio de 64 bits do barramento (147,456 MHz / 59,94 Hz = 2460064
 * ciclos por VBlank): quem espera o VSync não fica parado num contador que não anda. */
unsigned tela_gs_vblanks(void)
{
    return tg_vblank_ok ? tg_vblanks : (unsigned)(GetTimerSystemTime() / 2460064ull);
}

/* ---------------- modos ---------------- */
/* Onde o PCRTC mostra o buffer fora do 480i normal. Números do port do Yu-Gi-Oh (gs_gpu.c, testados no
 * console): 480p com 1440 pontos por linha a partir de 232 e da linha 35; NTSC com 2560 a partir de 652,
 * o quadro de 240 linhas subindo as 16 que passam de 224 (a TV cortava embaixo); no 480i com o quadro de
 * 240 linhas cada linha vale duas (MAGV 1). + a posição da tela AJUSTES. */
/* 0.48.0: a conta do DISPLAY é a de comum/pcrtc.h (a mesma do port do Yu-Gi-Oh, que liga o PCRTC direto). */
uint64_t tela_gs_display(unsigned linhas, int desce)
{
    int p480 = tg_gs->Mode == GS_MODE_DTV_480P;
    unsigned magh = (p480 ? 1440u : 2560u) / TELA_GS_LARGURA;
    return pcrtc_display(p480, tg_gs->Interlace == GS_INTERLACED, TELA_GS_LARGURA, linhas, 0,
                         tg_pos_x * (int)magh, tg_pos_y + desce);
}
static void tg_ajustar_pcrtc(void)
{
    uint64_t d = tela_gs_display(tg_h, 0);
    *(volatile uint64_t *)0x12000080 = d;   /* DISPLAY1 */
    *(volatile uint64_t *)0x120000A0 = d;   /* DISPLAY2 */
}

static void tg_posicionar(void)
{
    if (tg_modo != TELA_GS_480I) tg_ajustar_pcrtc();
    else gsKit_set_display_offset(tg_gs, tg_pos_x * (tg_gs->MagH + 1), tg_pos_y);   /* o 480i como o gsKit põe */
}

int tela_gs_abrir(const TelaGsJeito *j, int modo, int larga)
{
    if (tg_desenho_pronto) {
        printf("tela_gs: o modo não muda depois do desenho no GS\n");
        return 0;
    }
    if (tg_gs) {
        gsKit_vram_clear(tg_gs);
        gsKit_deinit_global(tg_gs);
        tg_gs = NULL;
    }
    tg_gs = gsKit_init_global();
    if (!tg_gs) {
        printf("tela_gs: falha no gsKit\n");
        return 0;
    }
    tg_modo = modo >= TELA_GS_240P && modo <= TELA_GS_480I_240 ? modo : TELA_GS_480I;
    tg_gs->Mode = GS_MODE_NTSC;
    tg_gs->Interlace = GS_INTERLACED;
    tg_gs->Field = GS_FIELD;               /* linhas de verdade (FRAME divide por 2) */
    tg_h = j->altura_480i;
    if (tg_modo == TELA_GS_480P) {
        tg_gs->Mode = GS_MODE_DTV_480P;
        tg_gs->Interlace = GS_NONINTERLACED;
        tg_gs->Field = GS_FRAME;
        tg_h = 480u;
    } else if (tg_modo == TELA_GS_240P) {
        tg_gs->Interlace = GS_NONINTERLACED;
        tg_gs->Field = GS_FRAME;
        tg_h = 240u;
    } else if (tg_modo == TELA_GS_480I_240) {
        tg_h = 240u;
    }
    tg_gs->Width = TELA_GS_LARGURA;
    tg_gs->Height = tg_h;
    tg_gs->PSM = j->psm;
    tg_gs->DoubleBuffering = GS_SETTING_OFF;   /* a troca de buffer (se houver) é de quem usa */
    tg_gs->ZBuffering = GS_SETTING_OFF;
    gsKit_init_screen(tg_gs);
    gsKit_mode_switch(tg_gs, GS_ONESHOT);
    tg_posicionar();
    tg_img_x = 0u;
    tg_img_w = TELA_GS_LARGURA;
    if (larga && tg_modo == TELA_GS_480P) {     /* 16:9 só no 480p (kit 0.9.6) */
        tg_img_w = TELA_GS_LARGURA * 3u / 4u;
        tg_img_x = (TELA_GS_LARGURA - tg_img_w) / 2u;
    }
    tg_buf[0] = tg_buf[1] = tg_gs->ScreenBuffer[0];
    if (j->dois_buffers) {
        uint32_t b = gsKit_vram_alloc(tg_gs, gsKit_texture_size(TELA_GS_LARGURA, tg_h, j->psm),
                                      GSKIT_ALLOC_SYSBUFFER);
        if (b != GSKIT_ALLOC_ERROR) tg_buf[1] = b;
    }
    memset(&tg_tex, 0, sizeof(tg_tex));
    tg_tex.PSM = GS_PSM_CT16;
    tg_tex.Filter = GS_FILTER_NEAREST;
    tg_tex.Mem = (u32 *)tg_imagem;
    tg_tex.Vram = gsKit_vram_alloc(tg_gs, gsKit_texture_size(TELA_GS_LARGURA, TELA_GS_TEX_ALTURA, GS_PSM_CT16),
                                GSKIT_ALLOC_USERBUFFER);
    if (tg_tex.Vram == GSKIT_ALLOC_ERROR) {
        printf("tela_gs: memória do GS insuficiente para a textura\n");
        return 0;
    }
    {
        static const char *const nomes[] = {"480i", "240p", "480p", "480i com o quadro do 240p"};
        printf("tela_gs: modo %s, GS %ux%u em %s%s, imagem %u+%u\n", nomes[tg_modo], TELA_GS_LARGURA,
               tg_h, j->psm == GS_PSM_CT16 ? "16 bits" : "32 bits", tg_buf[1] != tg_buf[0] ? " x2" : "",
               tg_img_x, tg_img_w);
    }
    return 1;
}

GSGLOBAL *tela_gs(void) { return tg_gs; }
int tela_gs_modo(void) { return tg_modo; }
unsigned tela_gs_altura(void) { return tg_h; }
unsigned tela_gs_img_x(void) { return tg_img_x; }
unsigned tela_gs_img_w(void) { return tg_img_w; }
uint32_t tela_gs_buffer(int i) { return tg_buf[i & 1]; }

void tela_gs_posicao(int x, int y)
{
    tg_pos_x = x; tg_pos_y = y;
    if (tg_gs) tg_posicionar();
}

int tela_gs_larga(int larga)
{
    unsigned w = larga && tg_modo == TELA_GS_480P ? TELA_GS_LARGURA * 3u / 4u : TELA_GS_LARGURA;
    if (!tg_gs || w == tg_img_w) return 0;
    tg_img_w = w;
    tg_img_x = (TELA_GS_LARGURA - w) / 2u;
    printf("tela_gs: %s\n", w < TELA_GS_LARGURA ? "16:9 (faixas pretas)" : "4:3");
    return 1;
}

/* ---------------- VRAM do PS1 no GS ---------------- */
/* VRAM do PS1 (1 MB, alinhada a página de 8 KB) + cache de texturas de 4/8 bits (fatias de 64 KB,
 * contíguas a partir da 1ª, como o gs_render supõe). */
int tela_gs_iniciar_desenho(const uint16_t *sombra, int usar_gs)
{
    uint32_t a, vram_ini, cache_ini = 0;
    unsigned fatias = 0;
    if (!tg_gs) return 0;
    tg_desenho_pronto = 1;
    if (!usar_gs) {
        printf("tela_gs: desenho por software pedido\n");
        return 0;
    }
    a = gsKit_vram_alloc(tg_gs, 1024u * 1024u + 8192u, GSKIT_ALLOC_USERBUFFER);
    if (a == GSKIT_ALLOC_ERROR) {
        printf("tela_gs: sem memória do GS para a VRAM do PS1 (desenho por software)\n");
        return 0;
    }
    vram_ini = (a + 8191u) & ~8191u;
    /* só pede o que cabe (evita a mensagem de erro do gsKit) */
    while (fatias < 40u && tg_gs->CurrentPointer + 65536u <= 4u * 1024u * 1024u) {
        uint32_t f = gsKit_vram_alloc(tg_gs, 65536u, GSKIT_ALLOC_USERBUFFER);
        if (f == GSKIT_ALLOC_ERROR) break;
        if (fatias && f != cache_ini + fatias * 65536u) {
            printf("tela_gs: fatia do cache fora de sequência, parando em %u\n", fatias);
            break;
        }
        if (!fatias) cache_ini = f;
        fatias++;
    }
    if (fatias < 8u) {
        printf("tela_gs: cache de texturas pequeno demais (%u), desenho por software\n", fatias);
        return 0;
    }
    gsr_definir_sombra(sombra);
    gsr_init(vram_ini, cache_ini, fatias);
    tg_cache_ini = cache_ini;
    tg_cache_bytes = fatias * 65536u;
    return 1;
}

int tela_gs_desenho_pronto(void) { return tg_desenho_pronto; }
uint32_t tela_gs_textura_fim(void)
{
    return tg_tex.Vram + gsKit_texture_size(TELA_GS_LARGURA, TELA_GS_TEX_ALTURA, GS_PSM_CT16);
}
/* O cache e a sobra até o fim da memória do GS (menos de 64 KB: não dava outra fatia), se ninguém a pediu. */
uint32_t tela_gs_cache(uint32_t *bytes)
{
    *bytes = tg_cache_bytes && tg_gs->CurrentPointer == tg_cache_ini + tg_cache_bytes ? 4u * 1024u * 1024u - tg_cache_ini
                                                                                     : tg_cache_bytes;
    return tg_cache_ini;
}
uint16_t *tela_gs_imagem(void) { return tg_imagem; }

/* ---------------- imagem da RAM para o GS ---------------- */
static GSTEXTURE tg_textura(unsigned psm, unsigned w, unsigned h)
{
    GSTEXTURE t = tg_tex;
    t.PSM = psm;
    t.Width = w;
    t.Height = h;
    t.TBW = (w + 63u) / 64u;
    return t;
}

GSTEXTURE tela_gs_copiar15(const uint16_t *vram, unsigned x0, unsigned y0, unsigned w, unsigned h,
                           int cor24, const TelaGsSombra *s)
{
    unsigned x, y;
    if (w > TELA_GS_LARGURA) w = TELA_GS_LARGURA;
    if (h > TELA_GS_TEX_ALTURA) h = TELA_GS_TEX_ALTURA;
    x0 &= 1023u;
    for (y = 0; y < h; ++y) {
        const uint16_t *lin = &vram[((y0 + y) & 511u) * 1024u];
        uint16_t *o = &tg_imagem[y * w];
        if (!cor24) {
            for (x = 0; x < w; ++x) o[x] = lin[(x0 + x) & 1023u] | 0x8000u;
            continue;
        }
        {
            const uint8_t *b8 = (const uint8_t *)lin;
            unsigned b = x0 * 2u;
            /* V50 (ps1/): com o GS, a sombra só está em dia onde a CPU escreveu depois do último desenho
             * no GS; o resto (linhas fora do quadro do vídeo) era sobra de tela antiga: sai preto. */
            int estado = s ? s->faixa(y0 + y, x0, (w * 3u + 1u) / 2u) : TELA_GS_SOMBRA_EM_DIA;
            if (estado == TELA_GS_SOMBRA_VELHA) {
                for (x = 0; x < w; ++x) o[x] = 0x8000u;
                continue;
            }
            if (estado == TELA_GS_SOMBRA_MISTA) {
                unsigned yy = (y0 + y) & 511u;
                for (x = 0; x < w; ++x, b += 3u) {
                    unsigned r, g, bl;
                    if (!s->hw(s->em_dia, (b & 2047u) >> 1, yy) ||
                        !s->hw(s->em_dia, ((b + 2u) & 2047u) >> 1, yy)) { o[x] = 0x8000u; continue; }
                    r = b8[b & 2047u]; g = b8[(b + 1u) & 2047u]; bl = b8[(b + 2u) & 2047u];
                    o[x] = (uint16_t)((r >> 3) | (g >> 3) << 5 | (bl >> 3) << 10 | 0x8000u);
                }
                continue;
            }
            if (b + w * 3u <= 2048u) {      /* V48: linha sem dar a volta, sem máscara a cada byte */
                const uint8_t *p = b8 + b;
                for (x = 0; x < w; ++x, p += 3)
                    o[x] = (uint16_t)((p[0] >> 3) | (p[1] >> 3) << 5 | (p[2] >> 3) << 10 | 0x8000u);
                continue;
            }
            for (x = 0; x < w; ++x, b += 3u) {
                unsigned r = b8[b & 2047u], g = b8[(b + 1u) & 2047u], bl = b8[(b + 2u) & 2047u];
                o[x] = (uint16_t)((r >> 3) | (g >> 3) << 5 | (bl >> 3) << 10 | 0x8000u);
            }
        }
    }
    return tg_textura(GS_PSM_CT16, w, h);
}

/* 0.37.0 (ps1/; a psyz/ já fazia): 24 bits como textura CT24, que é o formato da VRAM do PS1 nesse modo
 * (R,G,B em bytes seguidos): cada linha é um memcpy, sem converter e sem perder cor. Linhas de w8 pixels
 * (o GS quer largura múltipla de 8 nas transferências de 24 bits); o que passa de w fica preto. */
int tela_gs_copiar24(const uint16_t *vram, unsigned x0, unsigned y0, unsigned w, unsigned h,
                     const TelaGsSombra *s, GSTEXTURE *saida)
{
    uint8_t *base = (uint8_t *)tg_imagem;
    unsigned x, y, w8 = (w + 7u) & ~7u, n = w * 3u, passo = w8 * 3u;
    if (!w || !h || w8 * 3u * h > sizeof(tg_imagem) ||
        gsKit_texture_size(w8, h, GS_PSM_CT24) > gsKit_texture_size(TELA_GS_LARGURA, TELA_GS_TEX_ALTURA,
                                                                    GS_PSM_CT16))
        return 0;
    x0 &= 1023u;
    for (y = 0; y < h; ++y) {
        const uint8_t *lin = (const uint8_t *)&vram[((y0 + y) & 511u) * 1024u];
        uint8_t *o = base + y * passo;
        unsigned b = x0 * 2u;
        int estado = s ? s->faixa(y0 + y, x0, (n + 1u) / 2u) : TELA_GS_SOMBRA_EM_DIA;
        if (passo > n) memset(o + n, 0, passo - n);
        if (estado == TELA_GS_SOMBRA_VELHA) { memset(o, 0, n); continue; }
        if (estado == TELA_GS_SOMBRA_MISTA) {
            unsigned yy = (y0 + y) & 511u;
            for (x = 0; x < w; ++x, b += 3u, o += 3) {
                if (!s->hw(s->em_dia, (b & 2047u) >> 1, yy) ||
                    !s->hw(s->em_dia, ((b + 2u) & 2047u) >> 1, yy)) { o[0] = o[1] = o[2] = 0; continue; }
                o[0] = lin[b & 2047u]; o[1] = lin[(b + 1u) & 2047u]; o[2] = lin[(b + 2u) & 2047u];
            }
            continue;
        }
        if (b + n <= 2048u) { memcpy(o, lin + b, n); continue; }
        for (x = 0; x < n; ++x) o[x] = lin[(b + x) & 2047u];
    }
    *saida = tg_textura(GS_PSM_CT24, w8, h);
    return 1;
}

/* Telas do kit: CT32 (cor cheia, da psyz/) quando cabe na área da textura de 16 bits; senão 15 bits. */
int tela_gs_rgb(const uint32_t *q, unsigned w, unsigned h, int brilho, GSTEXTURE *saida)
{
    unsigned i, b = brilho < 0 ? 0u : brilho > 128 ? 128u : (unsigned)brilho;
    int c32;
    if (!q || !w || !h || w > TELA_GS_LARGURA || h > TELA_GS_TEX_ALTURA) return 0;
    c32 = (size_t)w * h * 4u <= sizeof(tg_imagem) &&
          gsKit_texture_size(w, h, GS_PSM_CT32) <= gsKit_texture_size(TELA_GS_LARGURA, TELA_GS_TEX_ALTURA,
                                                                      GS_PSM_CT16);
    /* no lugar quando q é a própria imagem: cada pixel é lido antes de ser escrito */
    for (i = 0; i < w * h; i++) {
        uint32_t c = q[i];
        unsigned r = (c >> 16) & 255u, g = (c >> 8) & 255u, bl = c & 255u;
        if (b < 128u) { r = r * b >> 7; g = g * b >> 7; bl = bl * b >> 7; }
        if (c32) ((uint32_t *)tg_imagem)[i] = r | (g << 8) | (bl << 16) | 0x80000000u;   /* CT32: R no byte baixo */
        else tg_imagem[i] = (uint16_t)((r >> 3) | (g >> 3) << 5 | (bl >> 3) << 10 | 0x8000u);
    }
    *saida = tg_textura(c32 ? GS_PSM_CT32 : GS_PSM_CT16, w, h);
    return 1;
}

void tela_gs_desenhar(GSTEXTURE *t, unsigned w, unsigned h, unsigned alt_destino)
{
    tela_gs_desenhar_em(t, w, h, 0u, alt_destino);
}

void tela_gs_desenhar_em(GSTEXTURE *t, unsigned w, unsigned h, unsigned y, unsigned alt_destino)
{
    /* Amostra no centro de cada pixel da tela. Fora da escala inteira (512 -> 640, 320 -> 480 no 16:9)
     * começa em 1/8 de texel (0.33.0 da ps1/, ver gsr_exibir_em): longe da borda do texel. */
    float mu = (w * 2u == tg_img_w || w == tg_img_w) ? 0.5f * (float)w / (float)tg_img_w : 0.125f;
    float mv = 0.5f * (float)h / (float)alt_destino;
    if (t->Mem) {                       /* 0.71.0: sem Mem, a textura já está no GS */
        FlushCache(0);                  /* a imagem sai da RAM por DMA */
        gsKit_texture_upload(tg_gs, t);
    }
    gsKit_prim_sprite_texture(tg_gs, t, (float)tg_img_x, (float)y, mu, mv, (float)(tg_img_x + tg_img_w),
                              (float)(y + alt_destino),
                              (float)w + mu, (float)h + mv, 0, GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0));
    gsKit_queue_exec(tg_gs);
    dmaKit_wait_fast();
}

void tela_gs_limpar(void)
{
    gsKit_clear(tg_gs, GS_SETREG_RGBAQ(0, 0, 0, 0x80, 0));
    gsKit_queue_exec(tg_gs);
    dmaKit_wait_fast();
}
