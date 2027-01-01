/* telas_erro.c — "Jogo não encontrado" (a tela de erro do kit, kit/ajustes.h). Fica num arquivo à parte porque
 * os nomes do kit/ajustes.h (Ajustes, AJUSTE_*) são os mesmos das telas do Yu-Gi-Oh (ajustes.h). Sem o disco
 * não há arte do jogo: sai no visual do kit. */
#include "telas.h"
#include "jogo.h"
#include "video_gs.h"
#include "kit/ajustes.h"
#include "kit/controle.h"
#include "kit/som.h"

#include <malloc.h>
#include <stdlib.h>
#include <string.h>

extern unsigned char msx[];

void ps2_telas_erro_disco(const char *pasta_elf, const char *detalhe)
{
    static const KitAjustesJogo j = { JOGO_TITULO, JOGO_PASTA, JOGO_MC_PASTA, 0, 1 };
    uint32_t *q = memalign(64, sizeof(uint32_t) * FORMATO_W * FORMATO_H);
    unsigned antes = 0xFFFFu;        /* só vale o botão apertado depois que a tela apareceu */
    int f;
    (void)pasta_elf;
    if (!q) return;
    kit_ajustes_jogo(&j);
    for (f = 0; f < 60 * 60; f++) {  /* sem controle, volta sozinha ao carregador depois de ~60 s */
        kit_controle_estado e;
        unsigned b = 0;
        int p;
        for (p = 0; p < 2; p++)
            if (kit_controle_ler(p, &e)) b |= 0xFFFFu & ~(unsigned)e.botoes;
        if ((b & ~antes) & (KIT_BOTAO_START | KIT_BOTAO_X)) break;
        antes = b;
        if (kit_som_pronto()) { kit_som_livre(); kit_som_completar(4800); }
        kit_ajustes_erro_disco(q, msx, 0, JOGO_BIN, detalhe, f);
        ps2_video_mostrar_rgb(q, FORMATO_W, FORMATO_H);
    }
    memset(q, 0, sizeof(uint32_t) * FORMATO_W * FORMATO_H);
    ps2_video_mostrar_rgb(q, FORMATO_W, FORMATO_H);
    free(q);
}
