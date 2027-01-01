/* telas.c — ver telas.h. Kit 0.36.0: liga as telas do port do Yu-Gi-Oh FM (ajustes.c, tema_disco.c,
 * trapacas.c, intro_qr.h, copiados de Yu-Gi-Oh! Forbidden Memories/Codigo/src/ps2/) ao port recompilado: o
 * quadro vai para a tela por ps2_video_mostrar_rgb, os botões vêm do kit_controle, o som do kit_som e o modo
 * de vídeo do kit/ps1/video_gs.c. A lógica da tela AJUSTES é a do platform_ps2.c do Yu-Gi-Oh (tela_ajustes,
 * confirma_video, trapacas_carrega/salva). */
#include "telas.h"
#include "jogo.h"
#include "ram.h"
#include "video_gs.h"
#include "ajustes.h"
#include "intro_qr.h"
#include "kit/abertura.h"
#include "kit/cartao.h"
#include "kit/teste_video.h"
#include "kit/controle.h"
#include "kit/diagnostico.h"
#include "kit/som.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned char msx[];          /* fonte 8x8 da libdebug do PS2SDK (-ldebug) */

#define TAXA 48000                   /* o que main.c pediu ao kit_som */
enum { W = AJUSTES_W, H = AJUSTES_H };   /* 320 x 240, o quadro das telas do Yu-Gi-Oh */
#define AJ_NOME "AJUSTES.TXT"

static uint32_t *quadro;             /* 300 KB: pedido ao entrar nas telas, devolvido antes do jogo */

/* ---- ligação comum: quadro, botões, som ---- */

static void mostra_brilho(uint32_t *q, int w, int h, int brilho)
{
    if (brilho < 128) {
        unsigned i, b = brilho < 0 ? 0u : (unsigned)brilho;
        for (i = 0; i < (unsigned)(w * h); i++) {
            uint32_t c = q[i];
            q[i] = ((((c >> 16) & 255u) * b >> 7) << 16) | ((((c >> 8) & 255u) * b >> 7) << 8) |
                   ((c & 255u) * b >> 7);
        }
    }
    ps2_video_mostrar_rgb(q, (unsigned)w, (unsigned)h);
}

static void mostra(void) { mostra_brilho(quadro, W, H, 128); }

/* Botões seguros agora (ativo em 1, KIT_BOTAO_*), dos dois controles. */
static unsigned botoes(void)
{
    kit_controle_estado e;
    unsigned b = 0;
    int p;
    for (p = 0; p < 2; p++)
        if (kit_controle_ler(p, &e)) b |= 0xFFFFu & ~(unsigned)e.botoes;
    return b;
}

static void silencio(void)
{
    if (!kit_som_pronto()) return;
    kit_som_livre();
    kit_som_completar(TAXA / 10);
}

static int pede_quadro(void)
{
    if (!quadro) quadro = memalign(64, sizeof(uint32_t) * W * H);
    return quadro != NULL;
}

/* ---- tema: a arte do disco do jogador (tema_disco.c) ---- */

static TemaDisco *tema_dados;

void jogo_tema_do_disco(const char *pasta_disco)
{
    static const char *const nomes[] = { JOGO_DISCO_NOMES };
    char caminho[300];
    unsigned i;
    if (!tema_dados && !(tema_dados = memalign(64, sizeof(TemaDisco)))) return;
    const char *pastas[2];
    unsigned k;
    pastas[0] = pasta_disco; pastas[1] = JOGO_PASTA_USB;
    for (k = 0; k < 2; k++)
        for (i = 0; i < sizeof(nomes) / sizeof(nomes[0]); i++) {
            snprintf(caminho, sizeof(caminho), "%s%s", pastas[k], nomes[i]);
            if (tema_disco_le(caminho, tema_dados)) {
                ajustes_tema(tema_dados);
                return;
            }
        }
    free(tema_dados);                /* sem o disco certo: as telas ficam no visual de estrelas */
    tema_dados = NULL;
    ajustes_tema(NULL);
}

/* ---- abertura: a vinheta do kit, depois o título e a tela de apoio do Yu-Gi-Oh (intro_ps2.c) ---- */

static void kit_mostra(void *ctx, uint32_t *q, int brilho) { (void)ctx; mostra_brilho(q, KIT_ABERTURA_W, KIT_ABERTURA_H, brilho); }
static unsigned kit_botoes(void *ctx)
{
    unsigned b = botoes(), r = 0;
    (void)ctx;
    if (b & KIT_BOTAO_START) r |= KIT_ABERTURA_START;
    if (b & KIT_BOTAO_X) r |= KIT_ABERTURA_X;
    return r;
}
static int kit_som_livre_cb(void *ctx) { (void)ctx; return (int)kit_som_livre(); }
static void kit_som_manda_cb(void *ctx, const int16_t *e, int n) { (void)ctx; if (n > 0) kit_som_enviar(e, (unsigned)n); }

void ps2_telas_abertura(void)
{
    enum { B_START = 0, B_FADE = 120, C_START = 150 };
    KitAbertura a = {
        .titulo1 = JOGO_TITULO, .titulo2 = "", .versao = JOGO_VERSAO_NUM,
        .apoio3 = NULL, .apoio4 = NULL, .ctx = NULL,
        .mostra = kit_mostra, .botoes = kit_botoes,
        .taxa_som = kit_som_pronto() ? TAXA : 0, .som_livre = kit_som_livre_cb, .som_manda = kit_som_manda_cb,
        .so_vinheta = 1,
    };
    unsigned held = 0xFFFFu;
    int f, leaving = -1, leave_at = 0, skip = 0;
    kit_abertura(&a);
    if (!pede_quadro()) return;
    for (f = 0;; f++) {
        unsigned now = botoes(), pressed = now & ~held;
        int g = f + skip, bright = 128;
        held = now;
        if (g < C_START && (pressed & KIT_BOTAO_START)) skip += C_START - g, g = C_START;
        if (g >= C_START + 60 && leaving < 0 && (pressed & (KIT_BOTAO_START | KIT_BOTAO_X))) leaving = 0;
        if (g >= C_START + 60 * 20 && leaving < 0) leaving = 0;
        silencio();
        if (g < C_START) {
            ajustes_titulo(quadro, msx, "versão " JOGO_VERSAO_NUM, g);
            if (g < B_START + 20) bright = (g - B_START) * 128 / 20;
            if (g >= B_FADE) bright = 128 - (g - B_FADE) * 128 / (C_START - B_FADE);
        } else {
            ajustes_apoio(quadro, msx, g - C_START, g >= C_START + 60, &intro_qr[0][0], INTRO_QR_N);
            if (g < C_START + 20) bright = (g - C_START) * 128 / 20;
        }
        if (leaving == 0) leave_at = g, leaving = 1;
        if (leaving > 0) {
            bright = 128 - (g - leave_at) * 128 / 20;
            if (g - leave_at > 20) break;
        }
        mostra_brilho(quadro, W, H, bright < 0 ? 0 : bright);
    }
}

/* ---- ajustes guardados: AJUSTES.TXT ---- */

typedef struct {
    int video, tela, idioma, pos_x, pos_y, confirmado;
} Escolha;

static Escolha atual;
static char aj_arquivo[256];         /* AJUSTES.TXT ao lado do ELF ("" = não) */
static int aj_mc;                    /* 1 = ELF da ISO (cdrom0:): no memory card, pasta JOGO_MC_PASTA */

static void aj_lugar(const char *pasta_elf)
{
    aj_mc = pasta_elf && strncmp(pasta_elf, "cdrom", 5) == 0;
    aj_arquivo[0] = '\0';
    if (!aj_mc && pasta_elf && pasta_elf[0] &&
        snprintf(aj_arquivo, sizeof(aj_arquivo), "%s" AJ_NOME, pasta_elf) >= (int)sizeof(aj_arquivo))
        aj_arquivo[0] = '\0';
}

/* "video=480p", "tela=16:9", "idioma=pt", "posicao=-2,4", "confirmado=1" (uma por linha). 1 = leu o vídeo. */
static int interpretar(const char *t, int n, Escolha *e)
{
    char linha[64];
    int i = 0, achou = 0;
    while (i < n) {
        int k = 0;
        while (i < n && t[i] != '\n' && t[i] != '\r') {
            if (k < (int)sizeof(linha) - 1) linha[k++] = t[i];
            i++;
        }
        while (i < n && (t[i] == '\n' || t[i] == '\r')) i++;
        linha[k] = '\0';
        if (!strcmp(linha, "video=240p")) e->video = VIDEO_240P, achou = 1;
        else if (!strcmp(linha, "video=480p")) e->video = VIDEO_480P, achou = 1;
        else if (!strcmp(linha, "tela=4:3")) e->tela = 0;
        else if (!strcmp(linha, "tela=16:9")) e->tela = 1;
        else if (!strcmp(linha, "idioma=pt")) e->idioma = 0;
        else if (!strcmp(linha, "idioma=en")) e->idioma = 1;
        else if (!strcmp(linha, "confirmado=1")) e->confirmado = 1;
        else if (!strncmp(linha, "posicao=", 8)) {
            int x = 0, y = 0;
            if (sscanf(linha + 8, "%d,%d", &x, &y) == 2 && x >= -AJUSTE_POS_MAX && x <= AJUSTE_POS_MAX &&
                y >= -AJUSTE_POS_MAX && y <= AJUSTE_POS_MAX)
                e->pos_x = x, e->pos_y = y;
        }
    }
    return achou;
}

static int ler(Escolha *e)
{
    char t[512];
    int n = -1;
    if (aj_arquivo[0]) {
        FILE *f = fopen(aj_arquivo, "rb");
        if (f) {
            n = (int)fread(t, 1, sizeof(t) - 1, f);
            fclose(f);
        }
    } else if (aj_mc) {
        n = kit_cartao_ler(0, "/" JOGO_MC_PASTA "/" AJ_NOME, t, (int)sizeof(t) - 1);
    }
    if (n <= 0) return 0;
    t[n] = '\0';
    return interpretar(t, n, e);
}

static int gravar(const Escolha *e)
{
    static char t[256];
    int n = snprintf(t, sizeof(t),
                     "# Ajustes do " JOGO_TITULO " PS2 (tela AJUSTES no comeco do jogo)\n"
                     "video=%s\ntela=%s\nidioma=%s\nposicao=%d,%d\nconfirmado=%d\n",
                     e->video == VIDEO_480P ? "480p" : "240p", e->tela ? "16:9" : "4:3", e->idioma ? "en" : "pt",
                     e->pos_x, e->pos_y, e->confirmado ? 1 : 0);
    if (n <= 0 || n >= (int)sizeof(t)) return 0;
    if (aj_arquivo[0]) {
        FILE *f = fopen(aj_arquivo, "wb");
        int ok = f != NULL;
        if (f) {
            ok = fwrite(t, 1, (size_t)n, f) == (size_t)n;
            ok = fclose(f) == 0 && ok;
        }
        return ok;
    }
    if (aj_mc) {
        /* só com o save do jogo já no cartão: uma pasta sem o icon.sys aparece como dado estragado */
        char icone[8];
        kit_cartao_arquivo a;
        uint32_t t0;
        if (kit_cartao_ler(0, "/" JOGO_MC_PASTA "/icon.sys", icone, (int)sizeof(icone)) <= 0) return 0;
        memset(&a, 0, sizeof(a));
        a.nome = AJ_NOME; a.dados = t; a.tam = n;
        if (!kit_cartao_gravar(0, JOGO_MC_PASTA, &a, 1)) return 0;
        t0 = kit_relogio();
        while (kit_cartao_ocupado() && (uint32_t)(kit_relogio() - t0) < KIT_CICLOS_POR_MS * 5000u)
            kit_cartao_passo();
        return !kit_cartao_ocupado() && kit_cartao_resultado() == 1;
    }
    return 0;
}

/* ---- trapaças (trapacas.c do Yu-Gi-Oh: as do TRAPACAS.TXT, GameShark do PS1) ---- */

static Trapacas trap;
static int trap_txt = -1;            /* códigos do TRAPACAS.TXT; -1 = sem arquivo (as de fábrica) */
static int trap_ligadas;
static char trap_pasta[256];

static int le_texto(const char *caminho, char *buf, int max)
{
    FILE *f = fopen(caminho, "rb");
    int n;
    if (!f) return -1;
    n = (int)fread(buf, 1, (size_t)max, f);
    fclose(f);
    return n < 0 ? -1 : n;
}

static void trapacas_carrega(const char *pasta_elf)
{
    char caminho[300], *buf = malloc(TRAPACAS_BYTES + 1);
    int n = -1;
    trapacas_inicia(&trap);
    if (!buf) return;
    snprintf(trap_pasta, sizeof(trap_pasta), "%s", pasta_elf ? pasta_elf : "");
    if (aj_mc) snprintf(caminho, sizeof(caminho), "cdrom0:\\TRAPACAS.TXT;1");
    else snprintf(caminho, sizeof(caminho), "%sTRAPACAS.TXT", trap_pasta);
    n = le_texto(caminho, buf, TRAPACAS_BYTES);
    if (n < 0 && !aj_mc) {           /* a pasta padrão do jogo no pendrive */
        snprintf(caminho, sizeof(caminho), JOGO_PASTA_USB "TRAPACAS.TXT");
        n = le_texto(caminho, buf, TRAPACAS_BYTES);
        if (n >= 0) snprintf(trap_pasta, sizeof(trap_pasta), JOGO_PASTA_USB);
    }
    if (n == TRAPACAS_BYTES)         /* maior que o buffer: só até a última linha inteira */
        while (n > 0 && buf[n - 1] != '\n') --n;
    if (n < 0) trapacas_le(&trap, trapacas_padrao, strlen(trapacas_padrao));
    trap_txt = n < 0 ? -1 : trapacas_le(&trap, buf, (size_t)n);
    if (!aj_mc) {
        snprintf(caminho, sizeof(caminho), "%sTRAPACAS.LIG", trap_pasta);
        n = le_texto(caminho, buf, TRAPACAS_BYTES);
        if (n > 0) trapacas_liga_salvas(&trap, buf, (size_t)n);
    }
    free(buf);
    trap_ligadas = trapacas_ligadas(&trap);
}

static void trapacas_salva(void)
{
    char caminho[300], texto[TRAPACA_MAX * (TRAPACA_NOME * 2 + 2) + 1];
    size_t n = trapacas_texto_ligadas(&trap, texto, sizeof(texto));
    FILE *f;
    if (aj_mc || !trap_pasta[0]) return;
    snprintf(caminho, sizeof(caminho), "%sTRAPACAS.LIG", trap_pasta);
    if ((f = fopen(caminho, "wb"))) {
        fwrite(texto, 1, n, f);
        fclose(f);
    }
}

static int tela_trapacas(void)
{
    unsigned held = botoes();
    int frame, cursor = 0, mudou = 0;
    if (trap.n <= 0) return 0;
    for (frame = 0;; ++frame) {
        unsigned agora = botoes(), apertou = agora & ~held;
        held = agora;
        if (apertou & KIT_BOTAO_CIMA) cursor = (cursor + trap.n - 1) % trap.n;
        if (apertou & KIT_BOTAO_BAIXO) cursor = (cursor + 1) % trap.n;
        if (apertou & KIT_BOTAO_X) trap.t[cursor].ligada = !trap.t[cursor].ligada, mudou = 1;
        if (apertou & (KIT_BOTAO_CIRCULO | KIT_BOTAO_START | KIT_BOTAO_TRIANGULO)) break;
        silencio();
        ajustes_trapacas(quadro, msx, &trap, cursor, trap_txt, frame);
        mostra();
    }
    return mudou;
}

/* ---- tela AJUSTES (tela_ajustes e confirma_video do platform_ps2.c do Yu-Gi-Oh) ---- */

static int modo_de(int video) { return video == VIDEO_480P ? PS2_VIDEO_480P : PS2_VIDEO_240P; }

static int confirma_video(int video)
{
    unsigned held = botoes();
    int frame;
    for (frame = 0; frame < 10 * 60; ++frame) {
        unsigned agora = botoes(), apertou = agora & ~held;
        held = agora;
        if (frame > 20 && (apertou & (KIT_BOTAO_X | KIT_BOTAO_START))) return 1;
        silencio();
        ajustes_confirma(quadro, msx, video, 10 - frame / 60, frame);
        mostra();
    }
    return 0;
}

void ps2_telas_ajustes(const char *pasta_elf)
{
    static char situacao[64], aviso_texto[64];
    Escolha salvo;
    const char *aviso = NULL;
    int tem, contagem, aberta = 0, trapacas_mudou = 0;
    int v = 0, t = 0, entrelacado = 0;

    aj_lugar(pasta_elf);
    trapacas_carrega(pasta_elf);
    memset(&salvo, 0, sizeof(salvo));
    tem = ler(&salvo);
    atual = salvo;
    if (kit_teste_video(&v, &t, &entrelacado)) {
        /* ELF de teste da bancada (kit 0.17.0): o modo do teste, sem a tela, sem perguntar e sem gravar */
#ifdef KIT_TESTE_VIDEO
        printf("kit: teste de video %s\n", kit_teste_video_nome(KIT_TESTE_VIDEO));
#endif
        ps2_video_posicao(salvo.pos_x, salvo.pos_y);
        (void)ps2_video_abrir_modo(entrelacado ? PS2_VIDEO_480I : v ? PS2_VIDEO_480P : PS2_VIDEO_240P, t);
        return;
    }
    if (!pede_quadro()) {
        if (tem && salvo.confirmado) (void)ps2_video_abrir_modo(modo_de(salvo.video), salvo.tela);
        return;
    }
    contagem = tem && salvo.confirmado;
    ps2_video_posicao(salvo.pos_x, salvo.pos_y);
    if (aj_mc) snprintf(situacao, sizeof(situacao), "Saves: Memory Card");
    else snprintf(situacao, sizeof(situacao), "Saves: no pendrive");
    for (;;) {
        Ajustes a;
        unsigned held = botoes();
        int frame, saindo = -1;
        memset(&a, 0, sizeof(a));
        a.linha = contagem ? AJUSTE_JOGAR : AJUSTE_VIDEO;
        a.video = atual.video; a.tela = atual.tela; a.idioma = atual.idioma;
        a.sem_traducao = !jogo_traducao_pronta();
        if (a.sem_traducao) a.idioma = 1;
        a.segundos = -1; a.aviso = aviso; a.situacao = situacao;
        a.largura = 100; a.altura = 100;
        a.pos_x = atual.pos_x; a.pos_y = atual.pos_y;
        a.trapacas = trap_ligadas;
        /* 480i: o único modo que toda TV mostra, pelo AV e também pelo adaptador HDMI */
        (void)ps2_video_abrir_modo(PS2_VIDEO_480I, 0);
        for (frame = 0;; ++frame) {
            unsigned agora = botoes(), apertou = agora & ~held;
            held = agora;
            if (saindo < 0 && apertou && a.ajustando) {
                /* o modo de ajuste da posição: as setas movem a imagem na hora */
                if (apertou & KIT_BOTAO_CIMA) a.pos_y -= AJUSTE_POS_PASSO;
                if (apertou & KIT_BOTAO_BAIXO) a.pos_y += AJUSTE_POS_PASSO;
                if (apertou & KIT_BOTAO_ESQUERDA) a.pos_x -= AJUSTE_POS_PASSO;
                if (apertou & KIT_BOTAO_DIREITA) a.pos_x += AJUSTE_POS_PASSO;
                a.pos_x = a.pos_x < -AJUSTE_POS_MAX ? -AJUSTE_POS_MAX : a.pos_x > AJUSTE_POS_MAX ? AJUSTE_POS_MAX : a.pos_x;
                a.pos_y = a.pos_y < -AJUSTE_POS_MAX ? -AJUSTE_POS_MAX : a.pos_y > AJUSTE_POS_MAX ? AJUSTE_POS_MAX : a.pos_y;
                ps2_video_posicao(a.pos_x, a.pos_y);
                if (apertou & (KIT_BOTAO_X | KIT_BOTAO_CIRCULO | KIT_BOTAO_START)) a.ajustando = 0, a.movendo = 0;
            } else if (saindo < 0 && apertou) {
                int dir = (apertou & KIT_BOTAO_ESQUERDA) ? -1 : (apertou & KIT_BOTAO_DIREITA) ? 1 : 0;
                contagem = 0;
                if ((apertou & KIT_BOTAO_X) && a.linha == AJUSTE_POSICAO) {
                    a.ajustando = 1;
                } else if ((apertou & KIT_BOTAO_X) && a.linha == AJUSTE_TRAPACAS) {
                    trapacas_mudou |= tela_trapacas();
                    trap_ligadas = trapacas_ligadas(&trap);
                    a.trapacas = trap_ligadas;
                    held = botoes();
                } else if (apertou & (KIT_BOTAO_X | KIT_BOTAO_START)) {
                    saindo = frame;
                } else if (apertou & (KIT_BOTAO_CIMA | KIT_BOTAO_BAIXO)) {
                    a.linha = (a.linha + ((apertou & KIT_BOTAO_CIMA) ? AJUSTE_LINHAS - 1 : 1)) % AJUSTE_LINHAS;
                } else if (dir && a.linha != AJUSTE_JOGAR) {
                    if (a.linha == AJUSTE_VIDEO) a.video = a.video == VIDEO_480P ? VIDEO_240P : VIDEO_480P;
                    if (a.linha == AJUSTE_TELA) a.tela = !a.tela;
                    if (a.linha == AJUSTE_IDIOMA && !a.sem_traducao) a.idioma = !a.idioma;
                    if (a.linha == AJUSTE_POSICAO) a.ajustando = 1;   /* as setas dos lados já entram no ajuste */
                    a.aviso = NULL;
                }
            }
            if (saindo < 0 && contagem && frame >= 5 * 60) saindo = frame;
            a.segundos = contagem ? 5 - frame / 60 : -1;
            silencio();
            ajustes_desenha(quadro, msx, &a, frame);
            /* a transição em círculo: abre na entrada, fecha na saída */
            if (saindo >= 0) ajustes_iris(quadro, 200 - (frame - saindo) * 16);
            else if (frame < 12 && !aberta) ajustes_iris(quadro, frame * 17);
            if (saindo >= 0 && frame - saindo > 12) break;
            mostra();
        }
        aberta = 1;
        contagem = 0;
        aviso = NULL;
        atual.video = a.video; atual.tela = a.tela; atual.idioma = a.idioma;
        atual.pos_x = a.pos_x; atual.pos_y = a.pos_y;
        /* o modo já confirmado nesta TV entra direto; um novo pergunta */
        if (tem && salvo.confirmado && a.video == salvo.video) {
            if (ps2_video_abrir_modo(modo_de(a.video), a.tela)) break;
        } else if (ps2_video_abrir_modo(modo_de(a.video), a.tela) && confirma_video(a.video)) {
            break;
        }
        snprintf(aviso_texto, sizeof(aviso_texto), "A TV não mostrou o %s.",
                 a.video == VIDEO_480P ? "480p" : "240p");
        aviso = aviso_texto;
    }
    atual.confirmado = 1;
    if (!tem || atual.video != salvo.video || atual.tela != salvo.tela || atual.idioma != salvo.idioma ||
        atual.pos_x != salvo.pos_x || atual.pos_y != salvo.pos_y || !salvo.confirmado)
        (void)gravar(&atual);
    if (trapacas_mudou) trapacas_salva();
    ajustes_carregando(quadro, msx, 0);
    mostra();
    memset(quadro, 0, sizeof(uint32_t) * W * H);
    mostra();
    free(quadro);
    quadro = NULL;
}

int ps2_telas_idioma(void) { return atual.idioma; }

/* ---- a cada quadro do jogo ---- */

static void trapacas_quadro(void)
{
    /* Os códigos GameShark das ligadas (trapacas_aplica_codigos). Um código que mude a área de código do jogo
     * marca o grânulo como sujo (ps2_cod_marcar, como as escritas do próprio jogo), para o despacho deixar o C
     * recompilado e interpretar o que está na RAM: guarda os bytes antes e só marca o que mudou. */
    enum { MAX = TRAPACA_MAX * TRAPACA_CODIGOS };
    static uint32_t end[MAX];
    static uint8_t largura[MAX];
    static uint16_t antes[MAX];
    uint8_t *ram = ps2_ram_data();
    int i, c, n = 0;
    if (trap_ligadas <= 0) return;
    for (i = 0; i < trap.n; i++) {
        const Trapaca *t = &trap.t[i];
        if (!t->ligada) continue;
        for (c = 0; c < t->codigos; c++) {
            uint32_t tipo = t->codigo[c].endereco >> 24, a = t->codigo[c].endereco & 0x1FFFFFu;
            if (tipo != 0x80u && tipo != 0x30u) continue;            /* os outros só comparam */
            end[n] = a;
            largura[n] = tipo == 0x80u ? 2u : 1u;
            antes[n] = (uint16_t)(largura[n] == 2u ? ram[a] | ram[(a + 1u) & 0x1FFFFFu] << 8 : ram[a]);
            n++;
        }
    }
    trapacas_aplica_codigos(&trap, ram);
    for (i = 0; i < n; i++) {
        uint32_t a = end[i];
        uint16_t agora = (uint16_t)(largura[i] == 2u ? ram[a] | ram[(a + 1u) & 0x1FFFFFu] << 8 : ram[a]);
        if (agora != antes[i]) ps2_cod_marcar(a);                    /* fora do código sai no primeiro teste */
    }
}

void ps2_telas_quadro(void)
{
    /* L2+R2+X: troca 4:3/16:9 no 480p (como no Yu-Gi-Oh e no Mario) */
    static unsigned antes = 0xFFFFu;
    const unsigned combo = KIT_BOTAO_L2 | KIT_BOTAO_R2 | KIT_BOTAO_X;
    kit_controle_estado e;
    unsigned b = 0;
    if (kit_controle_ler(0, &e)) b = 0xFFFFu & ~(unsigned)e.botoes;
    if ((b & combo) == combo && (antes & combo) != combo && ps2_video_modo() == PS2_VIDEO_480P)
        ps2_video_larga(!ps2_video_eh_larga());
    antes = b;
    trapacas_quadro();
}
