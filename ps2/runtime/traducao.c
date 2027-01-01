/*
 * traducao.c — tradução do Tekken 3 para português (linha Idioma da tela AJUSTES).
 *
 * Sem tradução (o modelo): jogo_traducao_pronta() = 0, a linha Idioma muda só as telas do port (português ou
 * inglês) e diz que o jogo fica em inglês (KitAjustesJogo.idioma_so_telas).
 *
 * Com tradução: devolva 1 e aplique em jogo_traducao_aplicar(0) os textos em português, depois do EXE na RAM e
 * antes do jogo (ex.: um arquivo PT-BR ao lado do ELF com trocas de texto na RAM ou nos setores do disco lidos
 * pelo cdrom.c). Os textos traduzidos são do port; nunca publicar os bytes originais do jogo. Exemplo: o port do
 * Yu-Gi-Oh FM (languages/pt-br.txt, tools/ps2/pt_br/, platform_ps2.c aplica_idioma).
 */
#include "telas.h"

int jogo_traducao_pronta(void) { return 0; }

void jogo_traducao_aplicar(int idioma)
{
    (void)idioma;           /* 1 = inglês: o jogo original, nada a fazer */
}
