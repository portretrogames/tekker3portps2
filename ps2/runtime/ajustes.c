/* Tekken 3 (21/12/2026): as telas do port do Yu-Gi-Oh FM (este arquivo veio de lá, pelo modelo do kit)
 * com a arte do Tekken 3 lida do disco (tema_disco.c): as duas artes da capa no fundo, as fontes do jogo
 * (só maiúsculas, como nos menus do Tekken), o couro nas molduras e o vermelho das barras do jogo
 * ("STAGE 1"). Fora isso, o mesmo jeito de usar.
 *
 * Telas AJUSTES e "A imagem apareceu?" do port no PS2, no mesmo visual e
 * com o mesmo jeito de usar do port de Super Mario World (formato.c de lá):
 * fundo azul com estrelas, moldura dourada dupla, fonte 8x8 do PS2SDK com
 * os acentos do português, linhas com setas, painel de ajuda e o botão
 * JOGAR. Desenhadas num quadro 320 x 240 de 32 bits (gs_gpu.c mostra).
 *
 * O círculo do teste da tela só fica redondo quando a TV está no modo certo
 * para a opção marcada: no 16:9 ele é desenhado espremido, e a TV em modo
 * Wide (que estica a imagem 4:3 em 4/3) o deixa redondo de novo. */
#include "ajustes.h"
#include "tema_disco.h"
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define W AJUSTES_W
#define H AJUSTES_H
#define OY 8 /* o layout do port do Mario é de 224 linhas: centrado nas 240 */

static uint32_t *px;
static const unsigned char *fonte;

enum {
  DOURADO = 0xF2C14E, AZUL_CLARO = 0xF0D8A0, CINZA = 0xA89A90, TEXTO = 0xF0E4D0,
  BRANCO = 0xFFFFFF, CAIXA = 0x1A0606, BORDA = 0x7A2A20, LARANJA = 0xFF9A4A
};

static void fill(int x, int y, int w, int h, uint32_t rgb) {
  for (int j = y; j < y + h; j++)
    if ((unsigned)j < H)
      for (int i = x; i < x + w; i++)
        if ((unsigned)i < W) px[j * W + i] = rgb;
}

/* Pinta por cima com transparência (a = 0..256). */
static void mistura(int x, int y, int w, int h, uint32_t rgb, int a) {
  /* Dois canais de uma vez (vermelho e azul, depois o verde), sem divisão. */
  const uint32_t ra = 256u - (uint32_t)a, rb = ((rgb & 0xFF00FFu) * (uint32_t)a) >> 8 & 0xFF00FFu,
                 g = ((rgb & 0xFF00u) * (uint32_t)a) >> 8 & 0xFF00u;
  int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
  for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++) {
    uint32_t *p = px + j * W;
    for (int i = x0; i < x1; i++) {
      uint32_t c = p[i];
      p[i] = ((((c & 0xFF00FFu) * ra) >> 8 & 0xFF00FFu) + rb) | ((((c & 0xFF00u) * ra) >> 8 & 0xFF00u) + g);
    }
  }
}

static void contorno(int x, int y, int w, int h, int b, uint32_t rgb) {
  fill(x, y, w, b, rgb), fill(x, y + h - b, w, b, rgb);
  fill(x, y, b, h, rgb), fill(x + w - b, y, b, h, rgb);
}

/* ---- texto ----
   Com o tema lido do disco, a fonte do próprio jogo: a pequena (8x12) no
   texto e a grande (16x16) nos títulos, com o contorno e o sombreado dela
   (cada índice de 4 bits é um tom: 1 o contorno, 2..15 do escuro ao claro),
   larguras pela tinta de cada letra e os acentos do português desenhados no
   mesmo estilo (o jogo não tem letra acentuada). Sem o tema, a fonte 8x8 do
   PS2SDK (MSX), que tem os acentos na metade de cima. */
static const TemaDisco *tema;

/* Letra (já sem o acento) e marca: 1 agudo, 2 grave, 3 circunflexo, 4 til,
   5 cedilha, 6 trema. */
static int decodifica(const char **p, int *marca) {
  static const struct { unsigned char utf, letra, marca, msx; } tabela[] = {
      {0xA1, 'a', 1, 0xA0}, {0xA0, 'a', 2, 0x85}, {0xA2, 'a', 3, 0x83}, {0xA3, 'a', 4, 0xB1}, {0xA7, 'c', 5, 0x87},
      {0xA9, 'e', 1, 0x82}, {0xAA, 'e', 3, 0x88}, {0xAD, 'i', 1, 0xA1}, {0xB3, 'o', 1, 0xA2}, {0xB4, 'o', 3, 0x93},
      {0xB5, 'o', 4, 0xB5}, {0xBA, 'u', 1, 0xA3}, {0xBC, 'u', 6, 0x81}, {0x87, 'C', 5, 0x80}, {0x89, 'E', 1, 0x90},
      {0x83, 'A', 4, 0xB0}, {0x95, 'O', 4, 0xB4}, {0x81, 'A', 1, 'A'}, {0x93, 'O', 1, 'O'}, {0x9A, 'U', 1, 'U'},
      {0x8D, 'I', 1, 'I'}, {0x8A, 'E', 3, 'E'}, {0x94, 'O', 3, 'O'}, {0x82, 'A', 3, 'A'}};
  const unsigned char *s = (const unsigned char *)*p;
  int c = *s++;
  *marca = 0;
  if (c == 0xC3 && *s) {
    int u = *s++;
    c = '?';
    for (size_t i = 0; i < sizeof(tabela) / sizeof(tabela[0]); i++)
      if (tabela[i].utf == u) c = tema ? tabela[i].letra : tabela[i].msx, *marca = tema ? tabela[i].marca : 0;
  }
  *p = (const char *)s;
  return c;
}

static int pixel_fonte(int u, int v) {
  uint8_t b = tema->fonte[v][u >> 1];
  return (u & 1) ? b >> 4 : b & 15;
}

/* As células das fontes do Tekken 3: a pequena 12 x 12 (21 por linha), a grande 18 x 12 (14 por linha). */
#define CW(g) ((g) ? 18 : 12)
#define CH(g) 12

/* Onde a letra está na página: as duas fontes vão de '!' a '_' na ordem do ASCII, sem o '0' (o jogo usa o
   'O'). Minúsculas viram maiúsculas, como nos menus do jogo. 0 = o jogo não tem. */
static int celula(int c, int grande, int *u, int *v) {
  int i, por_linha = grande ? 14 : 21;
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c == '0') c = 'O';
  if (c < '!' || c > '_') return 0;
  i = c - '!' - (c > '0');
  *u = (i % por_linha) * CW(grande);
  *v = (i / por_linha) * CH(grande) + (grande ? TEMA_FONTE_GRANDE_Y : 0);
  return 1;
}


/* Colunas com tinta de cada letra (calculadas uma vez): a largura justa. */
static signed char tinta_esq[2][128], tinta_dir[2][128];
static int tinta_feita;

/* Coluna x (da página) com tinta nas linhas da célula. */
static int coluna_tinta(int x, int v, int ch) {
  if (x < 0 || x >= TEMA_FONTE_W) return 0;
  for (int y = 0; y < ch; y++)
    if (pixel_fonte(x, v + y)) return 1;
  return 0;
}

/* Nas fontes do Tekken algumas letras começam um ponto antes da célula (o F na coluna 143, que é da
   célula do E) ou encostam na vizinha (M e N): a letra começa na primeira coluna da célula, ou na de
   antes quando um traço novo começa nela; a última coluna da célula fica de fora quando um traço novo
   começa nela (é a letra seguinte). Encostadas, o limite é o da célula. */
static void mede_tinta(void) {
  for (int g = 0; g < 2; g++)
    for (int c = 33; c < 127; c++) {
      int u, v, cw = CW(g), ch = CH(g), esq = cw, dir = -2;
      tinta_esq[g][c] = 0, tinta_dir[g][c] = -2;
      if (!celula(c, g, &u, &v)) continue;
      int lo = 0, hi = cw - 1;
      if (coluna_tinta(u - 1, v, ch) && !coluna_tinta(u - 2, v, ch)) lo = -1;
      if (coluna_tinta(u + hi, v, ch) && !coluna_tinta(u + hi - 1, v, ch)) hi--;
      for (int x = lo; x <= hi; x++)
        if (coluna_tinta(u + x, v, ch)) esq = x < esq ? x : esq, dir = x > dir ? x : dir;
      if (dir >= -1) tinta_esq[g][c] = (signed char)esq, tinta_dir[g][c] = (signed char)dir;
    }
  tinta_feita = 1;
}

static int avanco(int c, int grande) {
  if (c == ' ') return grande ? 8 : 5;
  if (c < 33 || c > 126 || tinta_dir[grande][c] < -1) return grande ? 10 : 6;
  return tinta_dir[grande][c] - tinta_esq[grande][c] + 2; /* + 1 ponto entre as letras */
}

/* O tom do índice i (1..15) na cor do texto. */
static uint32_t tom(int i, uint32_t rgb) {
  if (i == 1) return (rgb >> 4) & 0x0F0F0F; /* o contorno, quase preto (canal por canal) */
  int k = 77 + (i - 2) * 179 / 13; /* de 30% a 100% */
  uint32_t r = ((rgb >> 16) & 255) * (uint32_t)k / 256, g = ((rgb >> 8) & 255) * (uint32_t)k / 256,
           b = (rgb & 255) * (uint32_t)k / 256;
  return r << 16 | g << 8 | b;
}

/* As marcas, num quadro de 5 x 2 (a cedilha, 3 x 3, vai embaixo). */
static void marca(int marca_n, int cx, int topo, int base, int esc, uint32_t rgb) {
  static const char *const forma[7][2] = {{0},           {"...##", "..##."}, {"##...", ".##.."}, {".##..", "#..#."},
                                          {".##.#", "#.##."}, {"..#", ".#."}, {"#..#.", "#..#."}};
  /* As de cima encostam no contorno da letra; a cedilha sai do pé do c. */
  int linhas = 2, x0 = cx - (marca_n == 5 ? 1 : 2) * esc, y0 = marca_n == 5 ? base - esc : topo - 2 * esc;
  for (int passo = 0; passo < 2; passo++)
    for (int r = 0; r < linhas; r++)
      for (int c = 0; forma[marca_n][r][c]; c++) {
        if (forma[marca_n][r][c] != '#') continue;
        if (passo == 0) fill(x0 + (c - 1) * esc, y0 + (r - 1) * esc, 3 * esc, 3 * esc, tom(1, rgb));
        else fill(x0 + c * esc, y0 + r * esc, esc, esc, tom(14, rgb));
      }
}

/* Uma letra do jogo em (x, y), o canto da célula; devolve o avanço. */
static int letra_jogo(int x, int y, int c, int m, int grande, int esc, uint32_t rgb) {
  int u, v, cw = CW(grande), ch = CH(grande);
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c == '0') c = 'O';
  if (c == ' ' || !celula(c, grande, &u, &v)) return avanco(c, grande) * esc;
  int esq = tinta_esq[grande][c], topo = ch, base = 0;
  /* Na letra minúscula a marca fica sobre a altura do 'n' (sem o pingo do i). */
  int corte = -1;
  if (m && c >= 'a' && c <= 'z') {
    int nu, nv;
    celula('n', grande, &nu, &nv);
    for (int yy = 0; yy < ch && corte < 0; yy++)
      for (int xx = 0; xx < cw; xx++)
        if (pixel_fonte(nu + xx, nv + yy)) { corte = yy; break; }
  }
  (void)cw;
  for (int yy = 0; yy < ch; yy++)
    for (int xx = esq; xx <= tinta_dir[grande][c]; xx++) {
      int i = pixel_fonte(u + xx, v + yy);
      if (!i) continue;
      if (c == 'i' && m && corte >= 0 && yy < corte) continue;
      topo = yy < topo ? yy : topo, base = yy > base ? yy : base;
      fill(x + (xx - esq) * esc, y + yy * esc, esc, esc, tom(i, rgb));
    }
  if (m) {
    int meio = x + (tinta_dir[grande][c] - esq) * esc / 2;
    int alto = corte >= 0 ? corte : topo;
    marca(m, meio, y + alto * esc, y + base * esc, grande ? 2 * esc : esc, rgb);
  }
  return avanco(c, grande) * esc;
}

/* escala 1: a pequena; 2: a grande; mais: a grande ampliada (o número da contagem). */
static int largura(const char *s, int escala) {
  int n = 0, m;
  if (tema) {
    int grande = escala >= 2, esc = escala >= 4 ? escala / 2 : 1;
    if (!tinta_feita) mede_tinta();
    while (*s) {
      int c = decodifica(&s, &m);
      if (c >= 'a' && c <= 'z') c -= 32;
      if (c == '0') c = 'O';
      n += avanco(c, grande) * esc;
    }
    return n;
  }
  while (*s) decodifica(&s, &m), n++;
  return n ? n * 6 * escala - escala : 0;
}

static void texto(int x, int y, const char *s, uint32_t rgb, int escala) {
  int m;
  if (tema) {
    int grande = escala >= 2, esc = escala >= 4 ? escala / 2 : 1;
    if (!tinta_feita) mede_tinta();
    if (rgb == 0x000001) return; /* a sombra da fonte 8x8: a do jogo já tem contorno */
    y -= 2;                      /* a célula de 12 linhas centrada onde ficavam as 8 */
    while (*s) {
      int c = decodifica(&s, &m);
      x += letra_jogo(x, y, c, m, grande, esc, rgb);
    }
    return;
  }
  while (*s) {
    const unsigned char *g = fonte + decodifica(&s, &m) * 8;
    for (int r = 0; r < 8; r++)
      for (int c = 0; c < 6; c++)
        if (g[r] & (0x80 >> c)) fill(x + c * escala, y + r * escala, escala, escala, rgb);
    x += 6 * escala;
  }
}

/* Centrado na faixa [x0, x0 + w). */
static void texto_em(int x0, int w, int y, const char *s, uint32_t rgb) {
  texto(x0 + (w - largura(s, 1)) / 2, y, s, rgb, 1);
}

static void texto_sombra(int y, const char *s, uint32_t rgb, int escala) {
  int x = (W - largura(s, escala)) / 2;
  texto(x + 1, y + 1, s, 0x000001, escala);
  texto(x, y, s, rgb, escala);
}

/* ---- as caixas do jogo: pedra com hieróglifos na borda e o azul-noite das
   janelas por dentro (como a do "Digite seu NOME!") ---- */
/* As cores da pedra, prontas (ajustes_tema): a normal e a dourada. */
static uint32_t pedra_pronta[2][TEMA_PEDRA_H][TEMA_PEDRA_W];

static void prepara_pedra(void) {
  for (int ouro = 0; ouro < 2; ouro++)
    for (int y = 0; y < TEMA_PEDRA_H; y++)
      for (int x = 0; x < TEMA_PEDRA_W; x++) {
        uint8_t b = tema->pedra[y][x >> 1];
        uint16_t c = tema->pedra_pal[(x & 1) ? b >> 4 : b & 15];
        int r = (c & 31) << 3, g = (c >> 5 & 31) << 3, bl = (c >> 10 & 31) << 3;
        /* o couro do jogo como vem; o marcado, mais claro e dourado */
        if (ouro) r = r * 5 / 4 + 40, g = g * 5 / 4 + 30, bl = bl / 2;
        r = r > 255 ? 255 : r, g = g > 255 ? 255 : g, bl = bl > 255 ? 255 : bl;
        pedra_pronta[ouro][y][x] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)bl;
      }
}

static void pedra_ret(int x, int y, int w, int h, int ouro) {
  int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
  for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++) {
    const uint32_t *linha = pedra_pronta[ouro][j % TEMA_PEDRA_H];
    uint32_t *p = px + j * W;
    for (int i = x0; i < x1; i++) p[i] = linha[i % TEMA_PEDRA_W];
  }
}

static void moldura_pedra(int x, int y, int w, int h, int b, int ouro) {
  pedra_ret(x, y, w, b, ouro), pedra_ret(x, y + h - b, w, b, ouro);
  pedra_ret(x, y + b, b, h - 2 * b, ouro), pedra_ret(x + w - b, y + b, b, h - 2 * b, ouro);
  contorno(x, y, w, h, 1, 0x101014);
  contorno(x + b - 1, y + b - 1, w - 2 * b + 2, h - 2 * b + 2, 1, ouro ? 0xFFE08A : 0x2A0E08);
}

static void fundo_janela(int x, int y, int w, int h) {
  for (int j = 0; j < h; j++) fill(x, y + j, w, 1, (uint32_t)(34 - j * 22 / h) << 16 | (uint32_t)(8 - j * 6 / h) << 8 | (uint32_t)(8 - j * 6 / h));
}

/* Caixa grande (painel, listas): a moldura de pedra do jogo. */
static void caixa(int x, int y, int w, int h, int ouro) {
  if (!tema) {
    fill(x, y, w, h, CAIXA);
    contorno(x, y, w, h, ouro ? 2 : 1, ouro ? DOURADO : BORDA);
    return;
  }
  fundo_janela(x, y, w, h);
  moldura_pedra(x - 2, y - 2, w + 4, h + 4, 4, ouro);
}

/* Linha de opção (14 de altura): a barra do jogo, a marcada em dourado. */
static void barra(int x, int y, int w, int h, int marcada) {
  if (!tema) {
    fill(x, y, w, h, marcada ? 0x3A2A08 : CAIXA);
    contorno(x, y, w, h, marcada ? 2 : 1, marcada ? DOURADO : BORDA);
    return;
  }
  if (marcada) {
    for (int j = 0; j < h; j++) fill(x, y + j, w, 1, (uint32_t)(230 - j * 90 / h) << 16 | (uint32_t)(24 - j * 16 / h) << 8 | (uint32_t)(20 - j * 14 / h));
    contorno(x, y, w, h, 1, 0xFFE08A);
  } else {
    fundo_janela(x, y, w, h);
    contorno(x, y, w, h, 1, 0x6A2A20);
  }
}

/* ---- o ícone que gira ao lado da linha marcada: a capa do jogo, 9 x 12, com uma arte de cada lado,
   virando em 64 quadros ---- */
static void carta_girando(int x, int y, int frame) {
  if (!tema) return;
  const int cw = 9, ch = 12, periodo = 64;
  float a = (float)(frame % periodo) * 6.2831853f / (float)periodo, c = cosf(a);
  int w = (int)(fabsf(c) * (float)cw + 0.5f), qual = c >= 0 ? 0 : 1;
  if (w < 1) w = 1;
  int x0 = x + (cw - w) / 2;
  for (int j = 0; j < ch; j++)
    for (int i = 0; i < w; i++) {
      int sx = i * cw / w;
      uint32_t cor;
      if (sx == 0 || sx == cw - 1 || j == 0 || j == ch - 1) {
        cor = 0xC8962E;
      } else {
        int ax = (sx - 1) * TEMA_ARTE_W / (cw - 2), ay = (j - 1) * TEMA_ARTE_H / (ch - 2);
        uint16_t p = tema->arte_pal[qual][tema->arte[qual][ay * TEMA_ARTE_W + ax]];
        cor = (uint32_t)((p & 31) << 3) << 16 | (uint32_t)((p >> 5 & 31) << 3) << 8 | (uint32_t)((p >> 10 & 31) << 3);
      }
      fill(x0 + i, y + j, 1, 1, cor);
    }
}

/* A transição em círculo entre as telas (como no Mario): fora do raio, preto. */
void ajustes_iris(uint32_t *destino, int raio) {
  if (raio >= 200) return;
  for (int y = 0; y < H; y++) {
    int dy = y - H / 2, dx2 = raio * raio - dy * dy;
    int meia = dx2 > 0 ? (int)sqrtf((float)dx2) : -1;
    for (int x = 0; x < W; x++)
      if (meia < 0 || x < W / 2 - meia || x > W / 2 + meia) destino[y * W + x] = 0;
  }
}

/* ---- fundo: o mesmo do port do Mario ---- */
static unsigned semente;
static float sorteio(void) {
  semente = semente * 1103515245u + 12345u;
  return (float)((semente >> 8) & 0xFFFF) / 65535.0f;
}

/* ---- fundo temático: um mosaico das artes das cartas, escurecido, com as
 * fileiras correndo devagar (a de cima e a de baixo para a esquerda, a do
 * meio para a direita), atrás da moldura dourada ---- */
enum { ARTES_MAX = TEMA_ARTES, ARTE_W = TEMA_ARTE_W, ARTE_H = TEMA_ARTE_H };
static const uint8_t *arte_idx;
static int artes;
static uint32_t arte_cor[ARTES_MAX][256]; /* as paletas já escurecidas */

void ajustes_tema(const TemaDisco *t) {
  tema = t;
  tinta_feita = 0;
  if (t) prepara_pedra();
  arte_idx = t ? &t->arte[0][0] : NULL;
  artes = t ? TEMA_ARTES : 0;
  for (int k = 0; k < artes; k++)
    for (int i = 0; i < 256; i++) {
      uint16_t c = t->arte_pal[k][i];
      int r = (c & 31) << 3, g = (c >> 5 & 31) << 3, b = (c >> 10 & 31) << 3;
      /* 40% da cor, puxando para o vermelho-escuro do resto da tela */
      r = r * 40 / 100 + 14, g = g * 40 / 100 + 3, b = b * 40 / 100 + 4;
      arte_cor[k][i] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
}

static void mosaico(int frame) {
  enum { PASSO = ARTE_W + 8 };
  const int colunas = W / PASSO + 2, esq = -(colunas * PASSO - W) / 2;
  for (int y = 0; y < H; y++) fill(0, y, W, 1, (uint32_t)(10 + y * 10 / H) << 16 | 2u << 8 | 2u);
  for (int k = 0; k < colunas; k++) {
    int x = esq + k * PASSO + 4, qual = k % artes;
    /* cada coluna corre devagar pela arte (uma para cima, a outra para baixo) e volta */
    int curso = ARTE_H + 8, t = (frame / 2 + k * 37) % (2 * curso);
    int desl = t < curso ? t : 2 * curso - t;
    if (k & 1) desl = curso - desl;
    const uint8_t *idx = arte_idx + (size_t)qual * ARTE_W * ARTE_H;
    const uint32_t *pal = arte_cor[qual];
    int i0 = x < 0 ? -x : 0, i1 = x + ARTE_W > W ? W - x : ARTE_W;
    for (int y = 0; y < H; y++) {
      int j = (y + desl) % curso;
      if (j >= ARTE_H) continue; /* o vão entre uma arte e a outra */
      uint32_t *p = px + y * W + x;
      const uint8_t *s = idx + j * ARTE_W;
      for (int i = i0; i < i1; i++) p[i] = pal[s[i]];
    }
    fill(x - 2, 0, 1, H, 0x4A1A10), fill(x + ARTE_W + 1, 0, 1, H, 0x4A1A10);
  }
}

/* Com o mosaico, uma faixa escura atrás do texto solto, para ler. */
static void faixa(int y, int h) {
  if (artes) mistura(18, y, W - 36, h, 0x0A0202, 210);
}

static void fundo(int frame) {
  if (artes) {
    mosaico(frame);
    moldura_pedra(6, 4, W - 12, H - 8, 6, 0); /* a moldura de couro */
    return;
  }
  for (int y = 0; y < H; y++) {
    uint32_t c = (uint32_t)(10 + y * 14 / H) << 16 | (uint32_t)(12 + y * 6 / H) << 8 | (uint32_t)(40 + y * 30 / H);
    for (int x = 0; x < W; x++) px[y * W + x] = c;
  }
  semente = 777;
  for (int i = 0; i < 60; i++) {
    int sx = (int)(sorteio() * W), sy = (int)(sorteio() * H), tw = (int)(sorteio() * 60);
    int k = 40 + (int)(40 * (1 + sinf((frame + tw * 7) * 0.05f)));
    mistura((sx + frame / 8) % W, sy, 1, 1, (uint32_t)k << 16 | (uint32_t)k << 8 | (uint32_t)(k + 20), 200);
  }
  contorno(10, 8, W - 20, H - 16, 2, 0xC8962E);
  contorno(15, 13, W - 30, H - 26, 1, 0x7A5A1C);
}

/* ---- desenhos ---- */

/* TV pequena com um campo de duelo: o céu, a mesa verde e as cartas. larga:
   tela 16:9, com as faixas a mais (a imagem larga tem 54 colunas a mais de
   cada lado das 320) marcadas em dourado. */
static void tv(int x, int y, bool larga) {
  int sw = larga ? 44 : 33, sh = 24, tw = sw + 6, th = sh + 6;
  int sx = x + 3, sy = y + 3, mesa = sy + sh / 2;
  fill(x, y, tw, th, 0x5A6070);
  fill(x + 1, y + 1, tw - 2, th - 2, 0x2B2F3A);
  for (int j = 0; j < sh / 2; j++) fill(sx, sy + j, sw, 1, (uint32_t)(0x18 + j * 3) << 8 | (uint32_t)(0x40 + j * 6));
  fill(sx, mesa, sw, sh - sh / 2, 0x6A5A40);
  fill(sx + 2, sy + 1, sw / 2 - 3, 2, 0xE02020), fill(sx + sw / 2 + 1, sy + 1, sw / 2 - 3, 2, 0xE02020); /* as vidas */
  fill(sx + sw / 2 - 8, mesa - 6, 4, 12, 0xE8C8A0), fill(sx + sw / 2 + 4, mesa - 6, 4, 12, 0x3050C0); /* os dois */
  if (larga) {
    int faixa = sw * 54 / 428 + 1;
    mistura(sx, sy, faixa, sh, DOURADO, 90);
    mistura(sx + sw - faixa, sy, faixa, sh, DOURADO, 90);
  }
  fill(x + tw / 2 - 5, y + th, 10, 2, 0x2B2F3A);
}

/* Contorno de elipse com 2 pixels de espessura. */
static void elipse(int cx, int cy, float rx, float ry, uint32_t cor) {
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < 720; i++) {
      float a = (float)i * 3.14159265f / 360.0f;
      fill(cx + (int)lroundf((rx - k) * cosf(a)), cy + (int)lroundf((ry - k) * sinf(a)), 1, 1, cor);
    }
}

/* Triângulo apontando para a esquerda (dir < 0) ou para a direita. */
static void seta(int x, int cy, int dir, uint32_t cor) {
  for (int i = 0; i < 4; i++) {
    int h = 2 * i + 1, cx = dir < 0 ? x + i : x + 3 - i;
    fill(cx, cy - i, 1, h, cor);
  }
}

/* Seta para cima (dir < 0) ou para baixo, de ponta em (cx, y). */
static void seta_v(int cx, int y, int dir, uint32_t cor) {
  for (int i = 0; i < 5; i++) fill(cx - i, dir < 0 ? y + i : y - i, 2 * i + 1, 1, cor);
}

/* O modo de ajuste do tamanho: setas grandes no meio de cada borda, como no
   ajuste de tela de um monitor. */
static void setas_das_bordas(int frame) {
  uint32_t cor = (frame / 15) % 2 ? DOURADO : BRANCO;
  for (int k = 0; k < 2; k++) {
    seta_v(W / 2, 2 + k * 5, -1, cor);
    seta_v(W / 2, H - 3 - k * 5, 1, cor);
    seta(2 + k * 5, H / 2, -1, cor);
    seta(W - 6 - k * 5, H / 2, 1, cor);
  }
}

/* Ao lado do título: um corte vermelho com borda dourada, como as barras do jogo. */
static void olho(int x, int y) {
  for (int j = 0; j < 8; j++) fill(x + 7 - j, y + j, 6, 1, j == 0 || j == 7 ? 0xF2C14E : 0xD02018);
}

/* Os dois olhos, encostados no título (que muda de largura com a fonte). */
static void olhos_do_titulo(int largura_titulo) {
  int meia = largura_titulo / 2 + 8;
  olho(W / 2 - meia - 10, 19 + OY);
  olho(W / 2 + meia, 19 + OY);
}

/* ---- AJUSTES ---- */

static const char *const kRotulo[AJUSTE_JOGAR] = {"Vídeo", "Tela", "Idioma", "Posição", "Trapaças"};
static const char *const kIdioma[2] = {"Português", "English"};
static const char *const kVideoTxt[3][2] = {
    {"240p: cabo AV, qualquer TV.", "O mais parecido com o PS1."},
    {"480p: componente ou HDMI.", "Sem imagem, volta sozinho."},
    {"480i: cabo AV, TV plana.", "Se o 240p ficar ruim."}};
static const char *const kTelaTxt[2] = {"4:3: TV de tubo.", "16:9: TV larga."};


/* Cinco linhas: 14 de altura a cada 15, para caber o JOGAR e o painel. */
enum { LX = 28, LW = W - 56, LINHA_Y = 42 + OY, LINHA_H = 14, LINHA_PASSO = 15, VALOR_X = 152 };

static const char *valor(const Ajustes *a, int linha) {
  static const char *const videos[] = {"240p", "480p", "480i"};
  switch (linha) {
  case AJUSTE_VIDEO: return videos[a->video];
  case AJUSTE_TELA: return a->tela ? "16:9" : "4:3";
  case AJUSTE_TRAPACAS: {
    static char texto_trapacas[24];
    if (!a->trapacas) return "nenhuma";
    snprintf(texto_trapacas, sizeof(texto_trapacas), a->trapacas == 1 ? "1 ligada" : "%d ligadas", a->trapacas);
    return texto_trapacas;
  }
  case AJUSTE_POSICAO: {
    static char texto_posicao[24];
    if (!a->pos_x && !a->pos_y) snprintf(texto_posicao, sizeof(texto_posicao), "centro");
    else snprintf(texto_posicao, sizeof(texto_posicao), "%+d, %+d", a->pos_x, a->pos_y);
    return texto_posicao;
  }
  default: return kIdioma[a->idioma];
  }
}

static void linha_ajuste(const Ajustes *a, int linha, int frame) {
  int y = LINHA_Y + linha * LINHA_PASSO;
  bool marcada = a->linha == linha;
  barra(LX, y, LW, LINHA_H, marcada);
  if (marcada) carta_girando(LX + 3, y + 1, frame);
  texto(LX + (tema ? 16 : 9), y + 3, kRotulo[linha], marcada ? (tema ? BRANCO : DOURADO) : AZUL_CLARO, 1);
  int fim = LX + LW - 8;
  texto_em(VALOR_X, fim - VALOR_X, y + 3, valor(a, linha), marcada ? BRANCO : TEXTO);
  uint32_t cor = marcada ? DOURADO : BORDA;
  int pulo = marcada && (frame / 15) % 2 ? 1 : 0;
  seta(VALOR_X + 2 - pulo, y + LINHA_H / 2, -1, cor);
  seta(fim - 6 + pulo, y + LINHA_H / 2, 1, cor);
}

static void botao_jogar(const Ajustes *a, int frame) {
  int w = 96, x = (W - w) / 2, y = LINHA_Y + AJUSTE_JOGAR * LINHA_PASSO + 1;
  bool marcado = a->linha == AJUSTE_JOGAR;
  barra(x, y, w, LINHA_H, marcado);
  texto_em(x, w, y + 3, "JOGAR", marcado ? (tema ? BRANCO : DOURADO) : AZUL_CLARO);
  if (marcado && tema) carta_girando(x - 14, y + 1, frame), carta_girando(x + w + 5, y + 1, frame + 32);
  else if (marcado && (frame / 20) % 2 == 0) seta(x - 9, y + LINHA_H / 2, 1, DOURADO), seta(x + w + 5, y + LINHA_H / 2, -1, DOURADO);
}

/* Painel de ajuda da linha marcada. */
static void painel(const Ajustes *a) {
  const int x = LX, y = 137 + OY, w = LW, h = 41;
  caixa(x, y, w, h, 0);
  int tx = x + 8, l1 = y + 5, l2 = y + 16, l3 = y + 27;
  switch (a->linha) {
  case AJUSTE_VIDEO:
    texto(tx, l1, kVideoTxt[a->video][0], BRANCO, 1);
    texto(tx, l2, kVideoTxt[a->video][1], TEXTO, 1);
    texto(tx, l3, "Muda ao apertar X.", CINZA, 1);
    break;
  case AJUSTE_TELA: {
    tv(x + 6, y + 6, a->tela);
    /* O quadro tem 320 x 240 pontos numa TV 4:3: pontos quadrados. Na TV
       em modo 16:9 a imagem é esticada 4/3, então no 16:9 o círculo é
       desenhado 3/4 mais estreito para voltar a ficar redondo. */
    const float ry = 13.0f, rx = a->tela ? ry * 0.75f : ry;
    int cx = x + 76, cy = y + h / 2;
    elipse(cx, cy, rx, ry, DOURADO);
    fill(cx - 1, cy - 1, 3, 3, DOURADO);
    texto(x + 98, l1, kTelaTxt[a->tela], BRANCO, 1);
    texto(x + 98, l2, "Círculo redondo:", TEXTO, 1);
    texto(x + 98, l3, "TV no modo certo.", TEXTO, 1);
    break;
  }
  case AJUSTE_IDIOMA:
    if (a->sem_traducao) {
      texto(tx, l1, "O jogo fica em inglês.", BRANCO, 1);
      texto(tx, l2, "Ainda sem tradução", TEXTO, 1);
      texto(tx, l3, "neste port.", TEXTO, 1);
    } else {
      texto(tx, l1, a->idioma ? "Jogo em inglês (original)." : "Jogo em português.", BRANCO, 1);
      texto(tx, l2, "Menus e finais.", TEXTO, 1);
      texto(tx, l3, "Só no jogo.", CINZA, 1);
    }
    break;
  case AJUSTE_TRAPACAS:
    texto(tx, l1, "Lutadores e vida.", BRANCO, 1);
    texto(tx, l2, "X: vê a lista.", TEXTO, 1);
    texto(tx, l3, "Mudam o save, se salvar.", CINZA, 1);
    break;
  case AJUSTE_POSICAO:
    if (a->ajustando) {
      texto(tx, l1, "Setas: movem a imagem.", BRANCO, 1);
      texto(tx, l2, "Centralize na TV.", TEXTO, 1);
      texto(tx, l3, "X: pronto.", DOURADO, 1);
    } else {
      texto(tx, l1, "Centraliza na TV.", BRANCO, 1);
      texto(tx, l2, "X e as setas.", TEXTO, 1);
      texto(tx, l3, "No jogo: L2+R2+setas.", CINZA, 1);
    }
    break;
  default:
    texto(tx, l1, "X ou START: começa.", BRANCO, 1);
    texto(tx, l2, "L2+R2+X: troca a tela.", TEXTO, 1);
    texto(tx, l3, "Tudo fica salvo.", TEXTO, 1);
    break;
  }
}

void ajustes_desenha(uint32_t *destino, const unsigned char *letras, const Ajustes *a, int frame) {
  px = destino;
  fonte = letras;
  fundo(frame);
  faixa(14 + OY, 24);
  faixa(181 + OY, 35);
  texto_sombra(17 + OY, "AJUSTES", DOURADO, 2);
  olhos_do_titulo(largura("AJUSTES", 2));
  fill(W / 2 - 80, 35 + OY, 160, 1, 0xC8962E);
  for (int l = 0; l < AJUSTE_JOGAR; l++) linha_ajuste(a, l, frame);
  botao_jogar(a, frame);
  painel(a);
  texto_em(0, W, 184 + OY, "Setas: escolhe   X: joga", BRANCO);
  char linha[64];
  if (a->aviso) {
    texto_em(0, W, 195 + OY, a->aviso, LARANJA);
  } else if (a->segundos >= 0) {
    snprintf(linha, sizeof(linha), "Começa em %d s.", a->segundos);
    texto_em(0, W, 195 + OY, linha, DOURADO);
  } else if (a->situacao) {
    texto_em(0, W, 195 + OY, a->situacao, CINZA);
  }
  texto_em(0, W, 206 + OY, "Tekken 3 - Port para PS2", CINZA);
  if (a->segundos >= 0) {
    snprintf(linha, sizeof(linha), "%d", a->segundos % 100);
    texto(W - 24 - largura(linha, 1), 20 + OY, linha, CINZA, 1);
  }
  if (a->ajustando) setas_das_bordas(frame);
}

/* ---- teste do modo novo ---- */

void ajustes_confirma(uint32_t *destino, const unsigned char *letras, int video, int segundos, int frame) {
  static const char *const videos[] = {"240p", "480p", "480i"};
  px = destino;
  fonte = letras;
  fundo(frame);
  char linha[64];
  faixa(40 + OY, 120);
  texto_sombra(46 + OY, "A IMAGEM APARECEU?", DOURADO, 2);
  snprintf(linha, sizeof(linha), "X: fica com o %s.", videos[video]);
  texto_em(0, W, 80 + OY, linha, BRANCO);
  texto_em(0, W, 92 + OY, "Sem resposta, volta.", TEXTO);
  fill(W / 2 - 80, 65 + OY, 160, 1, 0xC8962E);
  snprintf(linha, sizeof(linha), "%d", segundos < 0 ? 0 : segundos % 100);
  int lw = largura(linha, 5);
  texto((W - lw) / 2 + 1, 116 + OY, linha, 0x000001, 5);
  texto((W - lw) / 2, 115 + OY, linha, DOURADO, 5);
}

/* ---- carregando (depois dos AJUSTES, enquanto o jogo sobe) ---- */

void ajustes_carregando(uint32_t *destino, const unsigned char *letras, int frame) {
  px = destino;
  fonte = letras;
  fundo(frame);
  faixa(58 + OY, 92);
  faixa(190 + OY, 18);
  texto_sombra(74 + OY, "TEKKEN 3", DOURADO, 4);
  fill(W / 2 - 100, 103 + OY, 200, 1, 0xC8962E);
  texto_em(0, W, 110 + OY, "Port para PlayStation 2", TEXTO);
  texto_em(0, W, 138 + OY, "Carregando...", BRANCO);
  texto_em(0, W, 196 + OY, "Retrogames Patos de Minas", CINZA);
}

/* ---- a lista das trapaças ---- */
enum { TR_Y = 42 + OY, TR_H = 13, TR_VISIVEIS = 10 };

void ajustes_trapacas(uint32_t *destino, const unsigned char *letras, const Trapacas *t, int cursor, int codigos,
                      int frame) {
  px = destino;
  fonte = letras;
  fundo(frame);
  faixa(14 + OY, 24);
  texto_sombra(17 + OY, "TRAPAÇAS", DOURADO, 2);
  olhos_do_titulo(largura("TRAPAÇAS", 2));
  fill(W / 2 - 80, 35 + OY, 160, 1, 0xC8962E);
  caixa(LX, TR_Y - 3, LW, TR_VISIVEIS * TR_H + 6, 0);
  int topo = cursor - TR_VISIVEIS / 2;
  if (topo > t->n - TR_VISIVEIS) topo = t->n - TR_VISIVEIS;
  if (topo < 0) topo = 0;
  for (int i = 0; i < TR_VISIVEIS && topo + i < t->n; i++) {
    const Trapaca *tr = &t->t[topo + i];
    int y = TR_Y + i * TR_H;
    bool marcada = topo + i == cursor;
    if (marcada) contorno(LX + 2, y - 1, LW - 4, TR_H, 1, DOURADO);
    contorno(LX + 7, y + 1, 9, 9, 1, tr->ligada ? DOURADO : BORDA);
    if (tr->ligada) fill(LX + 9, y + 3, 5, 5, DOURADO);
    texto(LX + 22, y + 2, tr->nome, marcada ? BRANCO : tr->ligada ? DOURADO : TEXTO, 1);
    /* As do TRAPACAS.TXT: um risquinho à direita, para separar das prontas. */
    if (tr->codigos) fill(LX + LW - 10, y + 5, 4, 1, CINZA);
  }
  uint32_t cor = (frame / 15) % 2 ? DOURADO : BORDA;
  if (topo > 0) seta_v(W / 2, TR_Y - 9, -1, cor);
  if (topo + TR_VISIVEIS < t->n) seta_v(W / 2, TR_Y + TR_VISIVEIS * TR_H + 9, 1, cor);
  faixa(181 + OY, 35);
  texto_em(0, W, 182 + OY, "X: liga   O: volta", BRANCO);
  char linha[64];
  if (codigos < 0) snprintf(linha, sizeof(linha), "As de fábrica.");
  else snprintf(linha, sizeof(linha), "TRAPACAS.TXT: %d%s.", codigos, codigos == 1 ? "" : "");
  texto_em(0, W, 195 + OY, linha, CINZA);
  texto_em(0, W, 208 + OY, "O save muda se salvar.", CINZA);
}

/* ---- a abertura com o tema (intro_ps2.c): o título e a tela de apoio ---- */

int ajustes_com_tema(void) { return tema != NULL; }

void ajustes_titulo(uint32_t *destino, const unsigned char *letras, const char *versao, int frame) {
  px = destino;
  fonte = letras;
  fundo(frame);
  faixa(52 + OY, 108);
  texto_sombra(68 + OY, "TEKKEN 3", DOURADO, 4);
  fill(W / 2 - 100, 99 + OY, 200, 1, 0xC8962E);
  texto_em(0, W, 108 + OY, "Port para PlayStation 2", BRANCO);
  texto_em(0, W, 136 + OY, versao, CINZA);
  texto_em(0, W, 148 + OY, "Projeto de fã, grátis", CINZA);
}

void ajustes_apoio(uint32_t *destino, const unsigned char *letras, int frame, int pode_seguir, const char *qr, int n) {
  static const struct { const char *t; uint32_t c; } linhas[] = {
      {"Este port é", BRANCO}, {"grátis e sempre", BRANCO}, {"vai ser.", BRANCO}, {"", 0},
      {"Gostou? Ajude", TEXTO}, {"a fazer os", TEXTO}, {"próximos ports.", TEXTO}, {"", 0},
      {"Pix: aponte a", DOURADO}, {"câmera no QR.", DOURADO}};
  px = destino;
  fonte = letras;
  fundo(frame);
  faixa(14 + OY, 24);
  texto_sombra(17 + OY, "APOIE O PROJETO", DOURADO, 2);
  olhos_do_titulo(largura("APOIE O PROJETO", 2));
  fill(W / 2 - 90, 35 + OY, 180, 1, 0xC8962E);
  caixa(LX - 6, 44 + OY, 160, 120, 0);
  for (int i = 0; i < (int)(sizeof(linhas) / sizeof(linhas[0])); i++)
    if (linhas[i].t[0]) texto(LX + 2, 50 + OY + i * 11, linhas[i].t, linhas[i].c, 1);
  /* O QR: 2 pontos por módulo e 3 módulos de borda branca, numa caixa de pedra. */
  const int m = 2, q = 3, lado = (n + 2 * q) * m, qx = W - LX - lado, qy = 44 + OY + (120 - lado) / 2;
  if (tema) moldura_pedra(qx - 6, qy - 6, lado + 12, lado + 12, 4, 1);
  else fill(qx - 3, qy - 3, lado + 6, lado + 6, 0xC8962E);
  fill(qx, qy, lado, lado, 0xFFFFFF);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (qr[y * (n + 1) + x] == '1') fill(qx + (q + x) * m, qy + (q + y) * m, m, m, 0x000000);
  faixa(172 + OY, 44);
  texto_em(0, W, 176 + OY, "ko-fi.com/guilhermesoti", AZUL_CLARO);
  texto_em(0, W, 188 + OY, "github.com/portretrogames", AZUL_CLARO);
  if (pode_seguir && (frame / 30) % 2 == 0) texto_em(0, W, 202 + OY, "X ou START: jogar", BRANCO);
  else if (!pode_seguir) texto_em(0, W, 202 + OY, "Retrogames Patos de Minas", CINZA);
}
