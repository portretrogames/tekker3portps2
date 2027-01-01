/*
 * V62: as telas do kit com o que o Tekken 3 passa (runtime/telas.c), no PC — no lugar do abertura_test
 * (a abertura própria saiu). Confere:
 *  - kit_abertura termina sozinha (sem controle) e com START, desenhando quadros não pretos e mandando som;
 *  - "Jogo não encontrado" com o nome do Tekken;
 *  - trapaças do PS1 (GameShark 80/30/D0) lidas, ligadas pelo TRAPACAS.LIG e escritas na RAM de 2 MB.
 * Grava build/tests/telas_*.ppm para olhar.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kit/abertura.h"
#include "kit/ajustes.h"
#include "kit/trapacas.h"
#include "../runtime/jogo.h"
#include "msx_fonte.h"          /* unsigned char msx[2048] */

static uint32_t px[FORMATO_W * FORMATO_H];

static void grava(const char *nome, const uint32_t *q)
{
    char caminho[128];
    FILE *f;
    int i;
    snprintf(caminho, sizeof(caminho), "build/tests/telas_%s.ppm", nome);
    f = fopen(caminho, "wb");
    assert(f);
    assert(fprintf(f, "P6\n%d %d\n255\n", FORMATO_W, FORMATO_H) > 0);
    for (i = 0; i < FORMATO_W * FORMATO_H; i++) {
        unsigned char c[3] = { (unsigned char)(q[i] >> 16), (unsigned char)(q[i] >> 8), (unsigned char)q[i] };
        assert(fwrite(c, 1, 3, f) == 3);
    }
    assert(fclose(f) == 0);
}

static int aceso(const uint32_t *q)
{
    int i, n = 0;
    for (i = 0; i < FORMATO_W * FORMATO_H; i++) n += (q[i] & 0xF0F0F0u) != 0;
    return n;
}

/* ---- abertura ---- */
typedef struct { int quadros, acesos, start_em, som; } Conta;

static void mostra(void *ctx, uint32_t *q, int brilho)
{
    Conta *c = ctx;
    assert(brilho >= 0 && brilho <= 128);
    if (aceso(q) > 1000) c->acesos++;
    if (c->quadros == 400) grava("abertura", q);
    c->quadros++;
    assert(c->quadros < 60 * 60);       /* não pode ficar presa */
}
static unsigned botoes(void *ctx)
{
    Conta *c = ctx;
    return c->start_em && c->quadros >= c->start_em && c->quadros < c->start_em + 3 ? KIT_ABERTURA_START : 0;
}
static int som_livre(void *ctx) { (void)ctx; return 800; }
static void som_manda(void *ctx, const int16_t *e, int n) { Conta *c = ctx; (void)e; c->som += n; }

static Conta abertura(int start_em)
{
    Conta c = { 0, 0, start_em, 0 };
    KitAbertura a = {
        .titulo1 = "Tekken 3", .titulo2 = "", .versao = JOGO_VERSAO_NUM, .ctx = &c,
        .mostra = mostra, .botoes = botoes, .taxa_som = 48000, .som_livre = som_livre, .som_manda = som_manda,
    };
    kit_abertura(&a);
    return c;
}

int main(void)
{
    static uint8_t ram[2 * 1024 * 1024];
    static const KitAjustesJogo j = { JOGO_TITULO, JOGO_PASTA, JOGO_MC_PASTA, 0, 0 };
    Conta c;
    Trapacas *t = calloc(1, sizeof(Trapacas));
    const char *txt =
        "# Tekken 3 (teste)\n"
        "Vida cheia P1 = 800A8E9C 00B4\n"
        "Byte = 30010000 0042\n"
        "Condicional = D0010010 1234 + 80010012 BEEF\n"
        "Ruim = 99999999 0000\n";
    char lig[1024];
    int n;

    kit_ajustes_jogo(&j);

    c = abertura(0);
    printf("abertura sem controle: %d quadros (%d acesos), %d quadros de som\n", c.quadros, c.acesos, c.som);
    assert(c.quadros > 400 && c.acesos > 200 && c.som > 0);
    c = abertura(100);
    printf("abertura com START no quadro 100: %d quadros\n", c.quadros);
    assert(c.quadros > 100 && c.quadros < 60 * 25);

    kit_ajustes_erro_disco(px, msx, 0, JOGO_BIN, NULL, 0);
    assert(aceso(px) > 1000);
    grava("erro", px);

    assert(t);
    kit_trapacas_le(t, KIT_TRAP_PS1, txt, trapacas_corte(txt, strlen(txt)));
    assert(t->n == 4 && t->t[0].codigos == 1 && t->t[2].codigos == 2 && t->t[3].codigos == 0);
    t->t[0].ligada = t->t[1].ligada = t->t[2].ligada = 1;
    n = trapacas_texto_ligadas(t, lig, sizeof(lig));
    assert(n > 0);
    memset(t, 0, sizeof(*t));
    kit_trapacas_le(t, KIT_TRAP_PS1, txt, strlen(txt));
    assert(trapacas_liga_salvas(t, lig, (size_t)n) == 3);
    trapacas_aplica(t, ram);
    assert(ram[0xA8E9C] == 0xB4 && ram[0xA8E9D] == 0 && ram[0x10000] == 0x42);
    assert(ram[0x10012] == 0);                          /* condição falsa: não escreve */
    ram[0x10010] = 0x34; ram[0x10011] = 0x12;
    trapacas_aplica(t, ram);
    assert(ram[0x10012] == 0xEF && ram[0x10013] == 0xBE);
    {
        FormatoTrapaca itens[4];
        ListaTrapacas l;
        int i;
        for (i = 0; i < 4; i++) { itens[i].nome = t->t[i].nome; itens[i].ligada = t->t[i].ligada; itens[i].valida = t->t[i].codigos > 0; }
        l.itens = itens; l.n = 4; l.marcada = 0; l.idioma = 0; l.lugar = "mass:APPS/TEKKEN3/"; l.no_jogo = 0;
        kit_ajustes_trapacas(px, msx, &l, 0, NULL);
        assert(aceso(px) > 1000);
        grava("trapacas", px);
    }
    free(t);
    printf("telas_test: OK\n");
    return 0;
}
