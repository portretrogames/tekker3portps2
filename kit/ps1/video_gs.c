#include "pad.h"
#include "ram.h"
#include "video_gs.h"
#include "gpu.h"
#include "jogo.h"
#include "io.h"
#include "kit/controle.h"
#include "gs_render.h"
#include "som.h"
#include "kit/diagnostico.h"   /* kit_relogio: o COUNT do EE (um só no kit) */
#include "jogo_ganchos.h"       /* 0.12.0: ps2_cartao_vblank (do port) */

#ifdef KIT_VIDEO640
#include "video640.h"
#endif

#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <gsKit.h>
#include <dmaKit.h>

/* 0.40.0: a tela do PS2 (modos, posição, memória do GS, cópia da VRAM e o sprite na tela) é a de
 * kit/comum/tela_gs.c, a mesma do SOTN (psyz/). Incluída aqui para os Makefiles dos ports não mudarem.
 * Fica aqui o que é só da recompilação: os 2 buffers com a troca no VBlank real, o VBlank emulado do PS1
 * (controle, memory card, cópia da tela) e a sombra da VRAM da GPU emulada. */
#include "../comum/tela_gs.c"

/* 0.33.0: 480 linhas no 480i (eram 448). Imagem de 240 linhas do PS1 sai com cada linha em exatamente 2
 * linhas da TV: os dois campos do entrelaçado ficam iguais. Com 448 (escala 1,87) algumas linhas do PS1
 * caíam em uma linha só da TV, aparecendo em um campo e não no outro: tremido nas bordas.
 * 0.33.0 (tela tremendo no meio): 2 buffers de 16 bits (o PS1 tem 15 bits de cor); desenha no que não
 * está na TV e a troca (DISPFB2) é feita no começo do VBlank real (ao_vsync). */
static const TelaGsJeito jeito_ps1 = { GS_PSM_CT16, 480u, 1 };
#define TELA_LARGURA TELA_GS_LARGURA
#define TELA_ALTURA tela_gs_altura()

static GSGLOBAL *gs;

/* Sombra da GPU emulada para a cópia de 24 bits (tela_gs_copiar15/24) */
static int sombra_faixa(unsigned y, unsigned x, unsigned n) { return ps2_gpu_sombra_faixa(y, x, n); }
static int sombra_hw(const uint64_t *m, unsigned x, unsigned y) { return ps2_gpu_sombra_hw(m, x, y); }
_Static_assert((int)PS2_SOMBRA_VELHA == (int)TELA_GS_SOMBRA_VELHA && (int)PS2_SOMBRA_MISTA == (int)TELA_GS_SOMBRA_MISTA &&
               (int)PS2_SOMBRA_EM_DIA == (int)TELA_GS_SOMBRA_EM_DIA, "estados da sombra");
_Static_assert((int)PS2_VIDEO_480I == (int)TELA_GS_480I && (int)PS2_VIDEO_240P == (int)TELA_GS_240P &&
               (int)PS2_VIDEO_480P == (int)TELA_GS_480P, "modos de vídeo");

static uint32_t tela_buf[2];
static volatile int tela_mostrada, tela_pendente = -1;
static int tela_proxima = -1;           /* cópia na fila do GS, ainda não pendente */
static unsigned proxima_vbs;
static inline int gif_ocupado(void) { return (int)((*(volatile uint32_t *)0x1000A000u >> 8) & 1u); }
static uint32_t tela_alvo(int com_gskit);
static void tela_trocar(uint32_t t);
static unsigned altura_usada(unsigned h);
static void limpar_se_mudou(uint32_t t, unsigned u, int gskit_ativo);
static unsigned alt_buf[2];
/* 0.33.0: saída entrelaçada = 2 campos por imagem da TV. A troca de buffer
 * só no começo do par, para os dois campos de uma imagem virem do mesmo
 * quadro do jogo (senão a TV junta o campo de um quadro com o do seguinte:
 * serrilhado/tremido nas bordas). GS CSR bit 13 = campo (0 par, 1 ímpar).
 * KIT_CAMPO_TROCA: 0 ou 1 = campo em que troca; -1 = alterna a cada 10 s
 * (teste na captura). */
#ifndef KIT_CAMPO_TROCA
#define KIT_CAMPO_TROCA 2               /* 2 = troca em qualquer campo (falta medir qual campo é o certo) */
#endif
static inline int troca_no_campo(void)
{
    int campo = (int)((*GS_CSR >> 13) & 1u);
#if KIT_CAMPO_TROCA < 0
    return campo == (int)((tela_gs_vblanks() / 600u) & 1u);
#elif KIT_CAMPO_TROCA > 1
    (void)campo; return 1;
#else
    return campo == KIT_CAMPO_TROCA;
#endif
}
/* dentro da interrupção de VBlank (tela_gs conta o VBlank antes) */
#ifdef KIT_VIDEO640
static volatile int v640_pendente;      /* 1 + buffer de 32 bits que entra no próximo VBlank */
static uint32_t v640_buf[2];
static volatile uint64_t v640_display;  /* DISPLAY2 das 448 linhas */
static int v640_display_ligado;
#endif
static void ao_vsync(void)
{
#ifdef KIT_VIDEO640
    if (v640_pendente && troca_no_campo()) {
        GS_SET_DISPFB2(v640_buf[v640_pendente - 1] / 8192u, TELA_LARGURA / 64u, GS_PSM_CT32, 0, 0);
        *(volatile uint64_t *)0x120000A0 = v640_display;
        v640_display_ligado = 1;
        v640_pendente = 0;
    }
#endif
    if (tela_pendente >= 0 && troca_no_campo()) {
        int t = tela_pendente;
        GS_SET_DISPFB2(tela_buf[t] / 8192u, TELA_LARGURA / 64u, GS_PSM_CT16, 0, 0);
#ifdef KIT_VIDEO640
        if (v640_display_ligado) {
            *(volatile uint64_t *)0x120000A0 = tela_gs_display(TELA_ALTURA, 0);
            v640_display_ligado = 0;
        }
#endif
        tela_mostrada = t;
        tela_pendente = -1;
    }
}

/* V59: o stick esquerdo também move (o jogo do PS1 é digital). Em cada
 * eixo, o direcional apertado manda (sem esquerda+direita juntos). */
#define STICK_ZONA_MORTA 64
#define PAD2_DESLIGA 30u
static uint16_t botoes_com_stick(const kit_controle_estado *e)
{
    const uint16_t horiz = KIT_BOTAO_ESQUERDA | KIT_BOTAO_DIREITA, vert = KIT_BOTAO_CIMA | KIT_BOTAO_BAIXO;
    uint16_t dpad = (uint16_t)~e->botoes, s = kit_controle_stick_direcional(e, STICK_ZONA_MORTA);
    if (dpad & horiz) s &= (uint16_t)~horiz;
    if (dpad & vert) s &= (uint16_t)~vert;
    return e->botoes & (uint16_t)~s;
}

/* V59 (abertura.c): mostra um quadro w x h (0x00RRGGBB, w <= 640, h <= 512)
 * na tela inteira, um por VBlank. 0.40.0: em 32 bits quando cabe (tela_gs_rgb). */
void ps2_video_mostrar_rgb(const uint32_t *p, unsigned w, unsigned h)
{
    GSTEXTURE t;
    unsigned v0;
    uint32_t t0;
    uint32_t tb;
    unsigned u = altura_usada(h);
    if (!gs || !tela_gs_rgb(p, w, h, 128, &t)) return;
    /* um quadro por VBlank, desenhado logo depois dele; sem a interrupção
     * do VBlank (não deveria acontecer), segue depois de ~2 VBlanks pelo
     * relógio do EE (294,912 MHz) em vez de esperar para sempre */
    v0 = tela_gs_vblanks();
    t0 = kit_relogio();
    while (tela_gs_vblanks() == v0 && (uint32_t)(kit_relogio() - t0) < KIT_CICLOS_POR_MS * 1000u / 30u) {}
    if (g_gsr_ativo) { gsr_flush(); dmaKit_wait(DMA_CHANNEL_GIF, 0); }
    tb = tela_alvo(1);                  /* 0.33.0: no buffer fora da TV, troca no VBlank */
    limpar_se_mudou(tb, u, 1);
    tela_gs_desenhar(&t, w, h, u);
    tela_trocar(tb);
    if (g_gsr_ativo) gsr_estado_perdido();
}

/* (Re)abre a tela no modo pedido (tela_gs_abrir) e zera o estado dos 2 buffers. */
static int abrir_tela(int modo, int larga)
{
    tela_pendente = -1;                 /* a interrupção não troca buffer no meio */
    tela_proxima = -1;
    gs = NULL;
    if (!tela_gs_abrir(&jeito_ps1, modo, larga)) return 0;
    gs = tela_gs();
    tela_buf[0] = tela_gs_buffer(0);
    tela_buf[1] = tela_gs_buffer(1);
    tela_mostrada = 0;
    alt_buf[0] = alt_buf[1] = 0xFFFFu;  /* limpa tudo no primeiro quadro de cada buffer */
    return 1;
}

int ps2_video_init_telas(void)
{
    return tela_gs_base(ao_vsync) && abrir_tela(PS2_VIDEO_480I, 0);
}

int ps2_video_abrir_modo(int modo, int larga)
{
    if (tela_gs_desenho_pronto() || !tela_gs_base(ao_vsync)) return 0;
    return abrir_tela(modo, larga);
}

int ps2_video_modo(void) { return tela_gs_modo(); }

void ps2_video_posicao(int x, int y) { tela_gs_posicao(x, y); }
int ps2_video_eh_larga(void) { return tela_gs_img_w() < TELA_LARGURA; }

/* 16:9 com faixas pretas (só no 480p): vale também no jogo; os dois buffers são limpos no próximo quadro */
void ps2_video_larga(int larga)
{
    if (tela_gs_larga(larga)) alt_buf[0] = alt_buf[1] = 0xFFFFu;
}

int ps2_video_init(void)
{
    return ps2_video_init_telas() && ps2_video_iniciar_desenho();
}

int ps2_video_iniciar_desenho(void)
{
    if (!gs) return 0;
    if (tela_gs_desenho_pronto()) return 1;
    /* VRAM do PS1 + cache de texturas no GS; senão (cache pequeno demais), desenho em software */
    if (tela_gs_iniciar_desenho(ps2_gpu_vram(), 1)) {
        extern void gte_autoteste(void);
        gsr_autoteste();
        gte_autoteste();
    }
    return 1;
}

/* V61: a tela já foi apagada (exibição desligada com o GS); qualquer quadro
 * mostrado depois, inclusive pelo caminho de 24 bits, zera */
static int apagada;

/* 0.33.0: o buffer que não está na TV vira o alvo do gsKit (contexto 1) */
static uint32_t tela_alvo(int com_gskit)
{
    int t = tela_mostrada ^ 1;
    tela_pendente = -1;                 /* desenho novo: troca antiga cancelada */
    tela_proxima = -1;
    gs->ScreenBuffer[0] = gs->ScreenBuffer[1] = tela_buf[t];
    if (com_gskit) gsKit_setactive(gs);  /* FRAME do gsKit (vai na fila dele) */
    return (uint32_t)t;
}
/* chamado depois que o desenho no alvo terminou (DMA esperado) */
static void tela_trocar(uint32_t t)
{
    if (tela_buf[0] != tela_buf[1]) tela_pendente = (int)t;
}
/* linhas da TV usadas por uma imagem de h linhas do PS1: o dobro (inteiro)
 * quando cabe; 480i do PS1 sai 1:1 */
static unsigned altura_usada(unsigned h)
{
    if (h * 2u <= TELA_ALTURA) return h * 2u;
    return h < TELA_ALTURA ? h : TELA_ALTURA;
}
/* o resto do buffer (abaixo da imagem) fica preto: limpa quando a altura
 * usada naquele buffer muda */
static void limpar_se_mudou(uint32_t t, unsigned u, int gskit_ativo)
{
    if (alt_buf[t] == u) return;
    if (!gskit_ativo) gsKit_setactive(gs);
    tela_gs_limpar();
    alt_buf[t] = u;
}

#ifdef KIT_VIDEO640
/* ---- vídeo de 640x448 (video640.c) no lugar da imagem de 24 bits do jogo ----
 * 480p com a imagem 4:3: dois buffers de 640x448 em 32 bits, um por cima dos dois de 16 bits, outro no cache de
 * texturas; a saída de vídeo (DISPLAY2) mostra só essas 448 linhas, no meio do quadro do jogo. Nos outros modos
 * (240p, 16:9): a imagem vai para o cache e um sprite a leva à tela de 16 bits. */
#define V640_BYTES (640u * 448u * 4u)
static int v640_modo, v640_na_tv;       /* modo: 0 parado, 1 dois buffers de 32 bits, 2 sprite. na_tv: 1 + buffer */

static void v640_envia(uint32_t bytes)
{
    int qw;
    void *c = video640_cadeia(bytes / 256u, &qw);
    dmaKit_wait(DMA_CHANNEL_GIF, 0);
    *(volatile uint32_t *)0x1000A020u = 0;                              /* D2_QWC */
    *(volatile uint32_t *)0x1000A030u = (uint32_t)(uintptr_t)c & 0x1FFFFFFFu;   /* D2_TADR */
    *(volatile uint32_t *)0x1000A000u = 0x105u;                         /* D2_CHCR: cadeia, da memória */
    while (gif_ocupado()) {}
}

static void v640_espera_troca(void)     /* no máximo 3 VBlanks (sem a interrupção não há troca) */
{
    unsigned v0 = tela_gs_vblanks();
    while ((v640_pendente || tela_pendente >= 0) && tela_gs_vblanks() - v0 < 3u) {}
}

/* linhas: as que o jogo mostra. A imagem (224 linhas do PS1) fica no meio delas: o Tekken 3 mostra 240. */
static void v640_mostra(unsigned linhas)
{
    uint32_t cb, ini = tela_gs_cache(&cb), cache = (ini + 8191u) & ~8191u;
    if (linhas < 224u || linhas > 240u) linhas = 224u;
    if (cb < cache - ini + V640_BYTES) return;
    gsr_flush(); dmaKit_wait(DMA_CHANNEL_GIF, 0);
    if (!v640_modo) {
        v640_buf[0] = tela_buf[0];
        v640_buf[1] = cache;
        v640_modo = tela_gs_modo() == TELA_GS_480P && tela_gs_img_w() == TELA_LARGURA &&
                    tela_gs_textura_fim() - tela_buf[0] >= V640_BYTES && !(tela_buf[0] & 8191u) ? 1 : 2;
        v640_na_tv = 0;
    }
    if (v640_modo == 1) {
        int b = v640_na_tv == 2 ? 0 : 1;
        if (v640_pendente || tela_pendente >= 0) v640_espera_troca();
        v640_envia(v640_buf[b]);
        v640_display = tela_gs_display(448u, (int)(linhas - 224u));
        v640_na_tv = b + 1;
        v640_pendente = b + 1;
    } else {
        GSTEXTURE t;
        unsigned u = altura_usada(linhas), v = u * 224u / linhas;
        uint32_t a = tela_alvo(1);
        memset(&t, 0, sizeof(t));
        t.PSM = GS_PSM_CT32; t.Width = 640; t.Height = 448; t.TBW = 10;
        t.Filter = GS_FILTER_LINEAR;    /* 448 linhas em 224: a média de cada duas */
        t.Vram = cache;
        v640_envia(cache);
        limpar_se_mudou(a, 0x8000u | u, 1);     /* o 0x8000: o quadro do jogo de mesma altura também limpa */
        tela_gs_desenhar_em(&t, 640u, 448u, (u - v) / 2u, v);
        tela_trocar(a);
    }
    video640_mostrada();
    apagada = 0;
    gsr_estado_perdido();
}

/* O jogo saiu do vídeo: tela preta nos buffers de 16 bits, memória do GS e da RAM de volta ao jogo. */
static void v640_encerra(void)
{
    if (v640_modo == 1) {
        gsr_flush(); dmaKit_wait(DMA_CHANNEL_GIF, 0);
        v640_espera_troca();
        if (v640_na_tv == 1) {          /* a TV mostra por cima dos buffers de 16 bits: passa para o outro antes */
            v640_envia(v640_buf[1]);
            v640_pendente = 2;
            v640_espera_troca();
        }
        for (int i = 0; i < 2; i++) {
            uint32_t t = tela_alvo(1);
            tela_gs_limpar();
            alt_buf[t] = 0xFFFFu;
            tela_trocar(t);
            v640_espera_troca();
        }
    }
    if (v640_modo) { gsr_cache_perdido(); gsr_estado_perdido(); }
    v640_modo = v640_na_tv = 0;
    video640_fim();
}
#endif

void ps2_video_vblank(void)
{
    ps2_cartao_vblank();            /* V59: o port grava o memory card em etapas (jogo_ganchos.h) */
    {   /* controle do PS2 (kit) -> controle do PS1 (pad.c) */
        static unsigned sem_p2 = PAD2_DESLIGA;
        kit_controle_estado e;
        kit_controle_ler(0, &e);
        ps2_pad_botoes[0] = botoes_com_stick(&e) & ps2_pad_forcar;   /* 0.32.0: botão forçado pelo port */
        /* V59: controle 2. A porta 1 responde sempre (como antes); a 2 só
         * com controle ligado, como num PS1 sem nada na porta 2. Desligada
         * só depois de PAD2_DESLIGA quadros seguidos sem controle: na troca
         * para o modo analógico a libpad fica alguns quadros sem ler. */
        kit_controle_ler(1, &e);
        ps2_pad_botoes[1] = botoes_com_stick(&e);
        sem_p2 = e.conectado ? 0u : sem_p2 + (sem_p2 < PAD2_DESLIGA);
        ps2_pad_ligado[1] = (uint8_t)(sem_p2 < PAD2_DESLIGA);
    }
    if (!gs) return;
    Ps2GpuDisplay d = ps2_gpu_display();
    const uint16_t *vram = ps2_gpu_vram();
    static unsigned quadro;
    {   /* V50: começo de um vídeo (a tela passou a 24 bits): o que a CPU não
         * escreveu no último meio segundo (30 VBlanks, folga para o 1º
         * quadro enviado antes da troca) é sobra de tela antiga; num PS1
         * ficaria fora da área visível da TV de tubo (linhas fora do quadro
         * do vídeo). Sai preto (ver tela_gs_copiar15). */
        static int era24;
        int e24 = d.cor24;
        if (e24 && !era24) ps2_gpu_sombra_envelhecer(30u);
        era24 = e24;
    }
#ifdef KIT_VIDEO640
    if (d.ativo && d.cor24 && video640_ativo()) {
        if (video640_nova()) v640_mostra(d.altura);     /* sem imagem nova: fica a anterior */
        return;
    }
    if (v640_modo) v640_encerra();
#endif
    /* Com o GS desenhando, exibir é só um sprite da VRAM no GS para a tela
     * (todo VBlank). Sem GS (ou 24 bits), copia da sombra a cada 3 VBlanks. */
    if (g_gsr_ativo && !(d.ativo && d.cor24)) {
        if (d.ativo) {
            uint32_t t;
            unsigned u = altura_usada(d.altura);
            /* 0.33.0: sem esperar o GS. A cópia vai na fila; no VBlank
             * seguinte (com o DMA do GIF parado: a cópia já foi) ela vira a
             * troca pendente, feita pela interrupção do VBlank. Enquanto há
             * cópia esperando, não copia de novo. Esperar o GS a cada VBlank
             * (dmaKit_wait) segurava o jogo: lento em cenas pesadas. */
            if (tela_proxima >= 0) {
                if (!gif_ocupado() || ++proxima_vbs >= 3u) {
                    if (proxima_vbs >= 3u) dmaKit_wait(DMA_CHANNEL_GIF, 0);
                    tela_pendente = tela_proxima;
                    tela_proxima = -1;
                } else { apagada = 0; return; }
            }
            if (tela_pendente >= 0) { apagada = 0; return; }
            t = tela_alvo(0);
            if (alt_buf[t] != u) {
                gsr_flush(); dmaKit_wait(DMA_CHANNEL_GIF, 0);
                limpar_se_mudou(t, u, 0);
                gsr_estado_perdido();
            }
#ifdef KIT_LARGO
            /* 0.44.0: o port pediu o 16:9 largo (o 3D até as bordas) no lugar das faixas pretas */
            if (gsr_largo_ligado() != ps2_video_eh_larga()) gsr_largo(ps2_video_eh_larga());
#endif
            gsr_exibir_em(tela_buf[t], TELA_LARGURA / 64u, gs->PSM, tela_gs_img_x(), tela_gs_img_w(), u,
                       d.x, d.y, d.largura, d.altura);
            gsr_flush();
            if (tela_buf[0] != tela_buf[1]) { tela_proxima = (int)t; proxima_vbs = 0; }
            apagada = 0;
        } else if (!apagada) {
            /* V61 (revisão da equipe): exibição desligada pelo jogo (GP1 03h)
             * = tela preta, como no PS1 e no caminho sem GS; antes ficava a
             * última imagem parada. Uma limpeza por desligamento basta. */
            uint32_t t;
            gsr_flush(); dmaKit_wait(DMA_CHANNEL_GIF, 0);
            t = tela_alvo(1);
            tela_gs_limpar();
            alt_buf[t] = 0u;
            tela_trocar(t);
            gsr_estado_perdido();
            apagada = 1;
        }
        return;
    }
    /* 0.37.0: no vídeo (24 bits) copia quando há quadro novo: o jogo trocou o quadro exibido (GP1 05h,
     * o caso dos tocadores de vídeo com 2 buffers) ou, sem troca, a VRAM mudou (a cada 3 VBlanks, como
     * antes). Antes copiava a cada 3 VBlanks fixos: um vídeo de 15 quadros/s (um quadro a cada 4 VBlanks)
     * saía com quadros de 3 e de 6 VBlanks (tranco), e copiava também sem nada novo. */
    {
        static unsigned ux = 0xFFFFu, uy, desde;
        static uint32_t ugen;
        extern uint32_t g_ps2_vram_geracao;
        ++quadro;
        if (d.ativo && d.cor24) {
            int trocou = d.x != ux || d.y != uy;
            ++desde;
            if (!(trocou && desde >= 2u) && !(g_ps2_vram_geracao != ugen && desde >= 3u)) return;
            ux = d.x; uy = d.y; ugen = g_ps2_vram_geracao; desde = 0;
        } else {
            ux = 0xFFFFu;
            if (quadro % 3u) return;
        }
    }
    {
        uint32_t t;
        GSTEXTURE tx;
        memset(&tx, 0, sizeof(tx));
        TelaGsSombra sombra = { NULL, sombra_faixa, sombra_hw };
        const TelaGsSombra *s = NULL;
        if (g_gsr_ativo) { sombra.em_dia = ps2_gpu_sombra_ok(); s = &sombra; }
        if (d.ativo && !(d.cor24 && tela_gs_copiar24(vram, d.x, d.y, d.largura, d.altura, s, &tx)))
            tx = tela_gs_copiar15(vram, d.x, d.y, d.largura, d.altura, d.cor24, s);
        if (g_gsr_ativo) { gsr_flush(); dmaKit_wait(DMA_CHANNEL_GIF, 0); }
        t = tela_alvo(1);
        /* V49: sem limpar a tela antes: o sprite cobre a tela inteira. Com o
         * gsKit_clear, entre a limpeza e o sprite (envio da textura) a tela
         * ficava preta e, como não há troca de buffer, a TV mostrava faixas
         * pretas na altura em que estava desenhando (vídeo da abertura). */
        if (d.ativo) {
            unsigned u = altura_usada(d.altura);
            apagada = 0;
            limpar_se_mudou(t, u, 1);
            tela_gs_desenhar(&tx, d.largura, d.altura, u);
        } else {
            tela_gs_limpar();
            alt_buf[t] = 0u;
        }
        tela_trocar(t);
        if (g_gsr_ativo) gsr_estado_perdido();
    }
}
