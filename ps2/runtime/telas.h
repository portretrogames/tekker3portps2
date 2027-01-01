/*
 * telas.h — as telas do port do Tekken 3 (kit 0.36.0): as do port do Yu-Gi-Oh FM, copiadas de
 * Yu-Gi-Oh! Forbidden Memories/Codigo/src/ps2/ sem mudar nada (ajustes.c/.h: AJUSTES, "a imagem apareceu?",
 * trapaças, título, apoio e carregando; tema_disco.c/.h: a arte lida do disco do jogador; trapacas.c/.h;
 * intro_qr.h). A ideia é a do port do Super Mario World: as telas com a arte, a fonte e as caixas do próprio
 * jogo. Num jogo novo, troque em tema_disco.c as posições da arte (fundo, fonte, ícone, moldura) pelas deste
 * jogo, e em ajustes.c os textos com o nome do jogo e o desenho da TV (ROTEIRO.md, "Telas e tema do jogo").
 *
 * Ordem em main.c: ps2_video_init_telas -> disco -> jogo_tema_do_disco -> ps2_telas_abertura -> EXE ->
 * ps2_telas_ajustes (abre o modo escolhido) -> ps2_video_iniciar_desenho -> jogo.
 */
#ifndef TELAS_H
#define TELAS_H

/* A arte do disco do jogador nas telas (tema_disco_le + ajustes_tema). Sem o disco certo: o visual de estrelas. */
void jogo_tema_do_disco(const char *pasta_disco);

/* A vinheta do kit (kit_abertura, so_vinheta), depois o título e a tela de apoio do Yu-Gi-Oh (ajustes_titulo,
 * ajustes_apoio). */
void ps2_telas_abertura(void);

/* "Jogo não encontrado" (telas_erro.c, a tela do kit): até START (ou X); a volta é para sair do ELF. */
void ps2_telas_erro_disco(const char *pasta_elf, const char *detalhe);

/* Antes do jogo: TRAPACAS.TXT/.LIG e AJUSTES.TXT (ao lado do ELF, ou no memory card quando o ELF roda da
 * ISO), a tela AJUSTES (vídeo 240p/480p, tela 4:3/16:9, idioma, posição, trapaças, JOGAR) e o modo de vídeo
 * escolhido, confirmado com o jogador ("a imagem apareceu?") quando é novo nesta TV. Com tudo salvo, começa
 * sozinha em 5 s. */
void ps2_telas_ajustes(const char *pasta_elf);

/* O idioma escolhido: 0 = português, 1 = inglês (para traducao.c). */
int ps2_telas_idioma(void);

/* A cada quadro do jogo (ps2_cartao_vblank, chamado pelo video_gs.c): os códigos das trapaças ligadas e o
 * L2+R2+X (troca 4:3/16:9 no 480p). */
void ps2_telas_quadro(void);

/* traducao.c: 1 = o port tem a tradução do jogo (a linha Idioma muda o jogo); aplicar depois do EXE. */
int jogo_traducao_pronta(void);
void jogo_traducao_aplicar(int idioma);

#endif
