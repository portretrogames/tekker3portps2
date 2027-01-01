/* kit/src/abertura.c — ver kit/abertura.h (0.11.0). Veio de snes/abertura/intro.c (que veio do port do
 * Yu-Gi-Oh!), separando o desenho (aqui, igual para todos) de mostrar na tela, ler os botões e mandar o som
 * (do port, pelas funções do KitAbertura).
 * 0.21.0: o título e a tela de apoio com o tema do jogo (kit/tema.h: fundo, cores, caixas, fonte); a vinheta
 * continua a da Retrogames (com o fundo do jogo atrás só se o tema pedir). Sem tema, igual a antes.
 * 0.25.0: vinheta "Play" no lugar da logo 3D (pedido do Guilherme, 18/12/2026): o triângulo de play da logo
 * entra sozinho, assenta, vai para o lugar; o controle aparece; RETRO e GAMES abrem de trás dele; um brilho
 * corre; a frase da loja e a cidade. A logo vem do CDR da loja (src/logo_play_dados.h, gerado por
 * ferramentas/logo_play/gerar_logo_play.py). Som novo: sopro, batida grave e dois toques. */
#include "kit/abertura.h"
#include "kit/tema.h"
#include "abertura_qr.h"
#include "logo_play_dados.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W KIT_ABERTURA_W
#define H KIT_ABERTURA_H

extern unsigned char msx[];  /* fonte 8x8 da libdebug do PS2SDK (scr_printf) */

static uint32_t canvas_px[W * H] __attribute__((aligned(64)));

/* ---- som da vinheta (0.25.0): um sopro (ruído filtrado que abre) até o play assentar em 0,7 s, uma batida
   grave com um estalo nessa hora e dois toques agudos quando o brilho corre (2,05 s). Duas passadas: a
   primeira só acha o pico (para normalizar sem buffer extra), a segunda grava. ---- */
static int16_t *sound;
static unsigned sound_at, sound_frames;

/* seno por tabela (1024 pontos + interpolação): a batida muda de frequência a cada amostra, e sinf por
   amostra custava caro no EE antes de a abertura começar (revisão de 18/12) */
#define SENO_N 1024
static float seno_tab[SENO_N + 1];
static float seno(float fase /* em voltas, 0..1 */) {
  float x = fase * SENO_N;
  int i = (int)x;
  if (i < 0) i = 0;
  if (i >= SENO_N) i = SENO_N - 1;
  return seno_tab[i] + (seno_tab[i + 1] - seno_tab[i]) * (x - i);
}

static float som_gera(int taxa, float ganho) {
  unsigned rs = 7u;
  float lp = 0, pico = 0, fase = 0;
  const float dt = 1.0f / taxa;
  /* toques: osciladores por rotação, decaimento por multiplicação (sem sinf/expf por amostra) */
  const float f1 = 1318.5f, f2 = 1975.5f, d1 = expf(-3.2f * dt);
  float c1 = 1, s1 = 0, c2 = 1, s2 = 0, e1 = 0.10f, e2 = 0.10f;
  const float ca1 = cosf(6.2831853f * f1 * dt), sa1 = sinf(6.2831853f * f1 * dt);
  const float ca2 = cosf(6.2831853f * f2 * dt), sa2 = sinf(6.2831853f * f2 * dt);
  float eb = 0.75f, ec = 0.25f, fq = 70.0f;   /* fq: parte da frequência da batida que cai (70 * e^-6t) */
  const float db = expf(-5.0f * dt), dc = expf(-90.0f * dt), dsopro = expf(-14.0f * dt), dfq = expf(-6.0f * dt);
  float esopro_fim = 1;
  for (int i = 0; i < (int)sound_frames; i++) {
    const float t = i * dt;
    rs = rs * 1103515245u + 12345u;
    const float ruido = ((float)((rs >> 9) & 0xFFFF) / 32768.0f - 1.0f) * 1.7f;
    float v = 0;
    /* sopro 0,1..0,7 s (some depressa depois) */
    if (t >= 0.1f && t < 1.2f) {
      float k = (t - 0.1f) / 0.6f;
      if (k > 1) k = 1;
      lp += (0.02f + 0.25f * k) * (ruido - lp);
      float env;
      if (t < 0.7f) env = ((t - 0.1f) / 0.55f) * ((t - 0.1f) / 0.55f);
      else env = (esopro_fim *= dsopro);
      if (env > 1) env = 1;
      v += lp * env * 0.9f;
    }
    /* batida em 0,7 s: grave que cai de 112 para 42 Hz, e o estalo */
    if (t >= 0.7f && t < 2.0f) {
      fase += (fq + 42.0f) * dt;   /* em voltas */
      if (fase >= 1.0f) fase -= 1.0f;
      v += seno(fase) * eb + ruido * ec;
      eb *= db, ec *= dc, fq *= dfq;
    }
    /* toques em 2,05 s e 2,14 s */
    if (t >= 2.05f) {
      float nc = c1 * ca1 - s1 * sa1, ns = s1 * ca1 + c1 * sa1;
      c1 = nc, s1 = ns;
      v += s1 * e1, e1 *= d1;
      if (t >= 2.14f) {
        nc = c2 * ca2 - s2 * sa2, ns = s2 * ca2 + c2 * sa2;
        c2 = nc, s2 = ns;
        v += s2 * e2, e2 *= d1;
      }
    }
    /* sem estalo no fim */
    const float resta = (float)((int)sound_frames - i) * dt;
    if (resta < 0.4f) v *= resta / 0.4f;
    if (v > pico) pico = v;
    if (-v > pico) pico = -v;
    if (ganho > 0) {
      float o = v * ganho;
      if (o > 1) o = 1;
      if (o < -1) o = -1;
      sound[i * 2] = sound[i * 2 + 1] = (int16_t)(o * 32767);
    }
  }
  return pico;
}

static void synth(int taxa) {
  for (int i = 0; i <= SENO_N; i++) seno_tab[i] = sinf(6.2831853f * i / SENO_N);
  float pico = som_gera(taxa, 0);
  som_gera(taxa, pico > 0 ? 0.8f / pico : 0);
}

static void feed_sound(const KitAbertura *ab) {
  if (!sound || sound_at >= sound_frames || !ab->som_livre || !ab->som_manda) return;
  int room = ab->som_livre(ab->ctx);
  if (room <= 0) return;
  unsigned frames = sound_frames - sound_at;
  if (frames > (unsigned)room) frames = (unsigned)room;
  if (frames > 2048) frames = 2048;
  ab->som_manda(ab->ctx, sound + sound_at * 2, (int)frames);
  sound_at += frames;
}

/* Depois da vinheta (ou ao pular com START): silencio no lugar livre do buffer. O
   IOP do audsrv repete o que ficou nele se nada novo chega (catalogo do Mario, N2). */
static void feed_silence(const KitAbertura *ab) {
  static const int16_t zeros[512 * 2];
  if (!ab->som_livre || !ab->som_manda) return;
  int room = ab->som_livre(ab->ctx);
  while (room > 0) {
    int frames = room > 512 ? 512 : room;
    ab->som_manda(ab->ctx, zeros, frames);
    room -= frames;
  }
}

/* ---- desenho (0x00RRGGBB) ---- */
static inline void add_px(int x, int y, unsigned r, unsigned g, unsigned b) {
  if ((unsigned)x >= W || (unsigned)y >= H) return;
  uint32_t p = canvas_px[y * W + x];
  uint32_t nr = ((p >> 16) & 255) + r, ng = ((p >> 8) & 255) + g, nb = (p & 255) + b;
  canvas_px[y * W + x] = (nr > 255 ? 255 : nr) << 16 | (ng > 255 ? 255 : ng) << 8 | (nb > 255 ? 255 : nb);
}

static void fill(int x, int y, int w, int h, uint32_t rgb) {
  for (int j = y; j < y + h; j++)
    if ((unsigned)j < H)
      for (int i = x; i < x + w; i++)
        if ((unsigned)i < W) canvas_px[j * W + i] = rgb;
}

static uint32_t scale_rgb(uint32_t rgb, int level) /* level 0..256 */ {
  if (level <= 0) return 0;
  if (level >= 256) return rgb;
  return ((((rgb >> 16) & 255) * level >> 8) << 16) | ((((rgb >> 8) & 255) * level >> 8) << 8) |
         ((rgb & 255) * level >> 8);
}

/* Texto na fonte 8x8 do PS2SDK, 6 pixels de avanco por letra. */
/* 0.21.0: pela fonte do tema (sem tema: a 8x8 do PS2SDK, como antes) */
static int so_marca;  /* na vinheta (marca da Retrogames): sempre a fonte do PS2SDK, sem o tema */
static int text_w(const char *s, int scale) {
  if (so_marca) return (int)strlen(s) * 6 * scale - scale;
  return kit_tema_largura(msx, s, scale);
}
static void text(int x, int y, const char *s, uint32_t rgb, int scale) {
  if (!rgb) return;
  if (so_marca) {
    for (; *s; s++, x += 6 * scale) {
      const unsigned char *g = msx + (unsigned char)*s * 8;
      for (int r = 0; r < 8; r++)
        for (int c = 0; c < 6; c++)
          if (g[r] & (0x80 >> c)) fill(x + c * scale, y + r * scale, scale, scale, rgb);
    }
    return;
  }
  kit_tema_texto(canvas_px, W, H, msx, x, y, s, rgb, scale);
}
static void text_c(int y, const char *s, uint32_t rgb, int scale) {
  text((W - text_w(s, scale)) / 2, y, s, rgb, scale);
}
/* Texto com sombra, para ler bem na TV. */
static void text_cs(int y, const char *s, uint32_t rgb, int scale) {
  int x = (W - text_w(s, scale)) / 2;
  if (!so_marca && rgb && kit_tema_atual()->contorno_texto) {  /* por cima da cena do jogo */
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++)
        if (dx || dy) text(x + dx, y + dy, s, 0x000001, scale);
  } else {
    text(x + 1, y + 1, s, 0x000001, scale);
  }
  text(x, y, s, rgb, scale);
}

/* ---- cena 1: a vinheta "Play" (0.25.0) ---- */
/* fundo: roxo escuro com um brilho no meio que acende (o clima da foto da logo). glow: 0..255 por pixel. */
static uint8_t glow[W * H];
static int glow_pronto;
/* a tabela do brilho (71 mil powf: ~140 ms no PS2): feita antes da abertura começar, não no meio dela */
static void glow_prepara(void) {
  if (glow_pronto) return;
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      float dx = (x - 160) / 1.3f, dy = (float)(y - 100), d = 1.0f - sqrtf(dx * dx + dy * dy) / 190.0f;
      glow[y * W + x] = d > 0 ? (uint8_t)(powf(d, 1.6f) * 255.0f) : 0;
    }
  glow_pronto = 1;
}
static void fundo_play(int k256) {
  /* cor em 8.8 por nível de brilho + pontilhado 4x4 (sem ele o degradê escuro mostra anéis na TV) */
  static const uint8_t bayer[16] = {0, 128, 32, 160, 192, 64, 224, 96, 48, 176, 16, 144, 240, 112, 208, 80};
  int32_t lr[256], lg[256], lb[256];
  glow_prepara();
  for (int g = 0; g < 256; g++) {
    const int32_t q = g * k256;   /* 0..65280 */
    lr[g] = 14 * 256 + 80 * q / 255, lg[g] = 6 * 256 + 28 * q / 255, lb[g] = 24 * 256 + 120 * q / 255;
  }
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      const int i = y * W + x, g = glow[i], d = bayer[(y & 3) * 4 + (x & 3)];
      canvas_px[i] = (uint32_t)((lr[g] + d) >> 8) << 16 | (uint32_t)((lg[g] + d) >> 8) << 8 | (uint32_t)((lb[g] + d) >> 8);
    }
}

/* brilho que corre: quanto clarear na coluna x (0..179 = 0,7 em 1/256) */
static int faixa_brilho(int x, int sx) {
  int d = x > sx ? x - sx : sx - x;
  if (d >= 18) return 0;
  int k = 18 - d;
  return k * k * 179 / (18 * 18);
}

/* uma parte da logo em (x, y), com alfa a256 (0..256); só as colunas < vis (revela da esquerda); sx: onde
   está o brilho (ou -1000) */
static void parte_desenha(const LogoPlayParte *p, int x0, int y0, int a256, int vis, int sx) {
  if (a256 <= 0) return;
  for (int j = 0; j < p->h; j++) {
    const int y = y0 + j;
    if ((unsigned)y >= H) continue;
    for (int i = 0; i < p->w && i < vis; i++) {
      const int x = x0 + i;
      if ((unsigned)x >= W) continue;
      const uint32_t s = p->px[j * p->w + i];
      int a = (int)(s >> 24) * a256 >> 8;
      if (!a) continue;
      a += a >> 7;   /* 0..256 */
      const uint32_t d = canvas_px[y * W + x];
      int r = ((int)((s >> 16) & 255) * a + (int)((d >> 16) & 255) * (256 - a)) >> 8;
      int g = ((int)((s >> 8) & 255) * a + (int)((d >> 8) & 255) * (256 - a)) >> 8;
      int b = ((int)(s & 255) * a + (int)(d & 255) * (256 - a)) >> 8;
      const int br = faixa_brilho(x, sx) * a >> 8;
      if (br) {
        r += (255 - r) * br >> 8, g += (255 - g) * br >> 8, b += (255 - b) * br >> 8;
      }
      canvas_px[y * W + x] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
  }
}

/* o play (pixels em 2x) com centro em (cx, cy) e escala esc (1 = tamanho final), filtro bilinear em cor
   pré-multiplicada (sem borda escura) */
static void play_desenha(float cx, float cy, float esc, int a256, int sx) {
  const LogoPlayParte *p = &logo_play_play;
  if (a256 <= 0 || esc <= 0.01f) return;
  const float meio_w = p->w * 0.25f * esc, meio_h = p->h * 0.25f * esc, passo = 2.0f / esc;
  int xa = (int)floorf(cx - meio_w), xb = (int)ceilf(cx + meio_w), ya = (int)floorf(cy - meio_h), yb = (int)ceilf(cy + meio_h);
  if (xa < 0) xa = 0;
  if (ya < 0) ya = 0;
  if (xb > W) xb = W;
  if (yb > H) yb = H;
  for (int y = ya; y < yb; y++) {
    const float v = (y + 0.5f - (cy - meio_h)) * passo - 0.5f;
    const int v0 = (int)floorf(v);
    const float fv = v - v0;
    for (int x = xa; x < xb; x++) {
      const float u = (x + 0.5f - (cx - meio_w)) * passo - 0.5f;
      const int u0 = (int)floorf(u);
      const float fu = u - u0;
      float pr = 0, pg = 0, pb = 0, pa = 0;
      for (int k = 0; k < 4; k++) {
        const int uu = u0 + (k & 1), vv = v0 + (k >> 1);
        if ((unsigned)uu >= (unsigned)p->w || (unsigned)vv >= (unsigned)p->h) continue;
        const uint32_t s = p->px[vv * p->w + uu];
        const float wgt = ((k & 1) ? fu : 1 - fu) * ((k >> 1) ? fv : 1 - fv) * (float)(s >> 24);
        pr += wgt * ((s >> 16) & 255), pg += wgt * ((s >> 8) & 255), pb += wgt * (s & 255), pa += wgt;
      }
      if (pa < 0.5f) continue;
      const float am = a256 / 256.0f, a = pa * am / 255.0f;   /* 0..1 */
      const uint32_t d = canvas_px[y * W + x];
      float r = pr * am / 255.0f + ((d >> 16) & 255) * (1 - a);
      float g = pg * am / 255.0f + ((d >> 8) & 255) * (1 - a);
      float b = pb * am / 255.0f + (d & 255) * (1 - a);
      const float br = faixa_brilho(x, sx) / 256.0f * a;
      r += (255 - r) * br, g += (255 - g) * br, b += (255 - b) * br;
      canvas_px[y * W + x] = (uint32_t)(r > 255 ? 255 : r) << 16 | (uint32_t)(g > 255 ? 255 : g) << 8 |
                             (uint32_t)(b > 255 ? 255 : b);
    }
  }
}

static float sai(float x) { /* desacelera no fim */
  if (x <= 0) return 0;
  if (x >= 1) return 1;
  return 1 - (1 - x) * (1 - x) * (1 - x);
}
static float mola(float x) { /* passa um pouco do ponto e volta */
  if (x <= 0) return 0;
  if (x >= 1) return 1;
  const float s = 1.9f, y = x - 1;
  return 1 + (s + 1) * y * y * y + s * y * y;
}

/* a vinheta no tempo t (s desde o começo dela); fundo: 0 = o tema já pintou o fundo do jogo */
static void vinheta_play(float t, int com_fundo_proprio) {
  if (com_fundo_proprio) fundo_play((int)(0.85f * 256 * sai(t / 1.3f)));
  const int sx = t >= 2.05f && t < 2.75f ? 30 + (int)((t - 2.05f) / 0.7f * 300) : -1000;
  /* RETRO e GAMES abrem da esquerda, de trás do play */
  if (t >= 1.25f) {
    const float k = sai((t - 1.25f) / 0.6f);
    parte_desenha(&logo_play_retro, logo_play_retro.x - (int)(12 * (1 - k)), logo_play_retro.y, 256,
                  (int)(logo_play_retro.w * k), sx);
  }
  if (t >= 1.45f) {
    const float k = sai((t - 1.45f) / 0.6f);
    parte_desenha(&logo_play_games, logo_play_games.x - (int)(12 * (1 - k)), logo_play_games.y, 256,
                  (int)(logo_play_games.w * k), sx);
  }
  /* o controle, quando o play chega */
  if (t >= 1.3f) {
    const float k = sai((t - 1.3f) / 0.4f);
    parte_desenha(&logo_play_controle, logo_play_controle.x + (int)(10 * (1 - k)), logo_play_controle.y,
                  (int)(256 * k), 9999, -1000);
  }
  /* o play: entra no centro com mola, pulsa, desliza para o lugar */
  if (t >= 0.15f) {
    const float k = sai((t - 0.95f) / 0.5f);
    const float x = 160 + (logo_play_play.x - 160) * k, y = 106 + (logo_play_play.y - 106) * k;
    float e = mola((t - 0.15f) / 0.55f) * (1.7f - 0.7f * k);
    if (t > 0.7f && t < 0.95f) e *= 1 + 0.05f * sinf((t - 0.7f) * 38);
    float a = (t - 0.15f) / 0.15f;
    play_desenha(x, y, e, a >= 1 ? 256 : (int)(a * 256), sx);
  }
  /* a frase da loja sobe um pouco ao aparecer */
  if (t >= 2.4f) {
    const float k = (t - 2.4f) / 0.5f;
    parte_desenha(&logo_play_frase, logo_play_frase.x, logo_play_frase.y + (int)(4 * (1 - sai(k))),
                  k >= 1 ? 256 : (int)(k * 256), 9999, -1000);
  }
  if (t >= 3.0f) {
    const int k = (int)((t - 3.0f) / 0.5f * 256);
    text_c(176, "Patos de Minas - MG", scale_rgb(0xA0A6C8, k), 1);
    text_c(192, "apresenta", scale_rgb(0x8088A8, k), 1);
  }
}

static unsigned seed = 0x1234567u;
static float rnd(void) {
  seed = seed * 1103515245u + 12345u;
  return (float)((seed >> 8) & 0xFFFF) / 65535.0f;
}

/* ---- cena 3: apoie o projeto ---- */
static void support_screen(const KitAbertura *ab, int frame, int can_go) {
  const KitTema *t = kit_tema_atual();
  const int com_cena = kit_tema_fundo(canvas_px, W, H, frame, t->escurece);
  if (!com_cena) {  /* (o padrão pinta a tela toda: nada do gancho que desistiu sobra) */
    for (int y = 0; y < H; y++) {
      uint32_t c = (uint32_t)(10 + y * 14 / H) << 16 | (uint32_t)(12 + y * 6 / H) << 8 | (uint32_t)(40 + y * 30 / H);
      for (int x = 0; x < W; x++) canvas_px[y * W + x] = c;
    }
    /* estrelas lentas */
    seed = 777;
    for (int i = 0; i < 60; i++) {
      int sx = (int)(rnd() * W), sy = (int)(rnd() * H), tw = (int)(rnd() * 60);
      int k = 40 + (int)(40 * (1 + sinf((frame + tw * 7) * 0.05f)));
      add_px((sx + frame / 8) % W, sy, k, k, k + 20);
    }
  }
  if (!com_cena || !t->sem_moldura) {
    /* moldura dourada dupla */
    fill(10, 8, W - 20, 2, t->moldura), fill(10, H - 10, W - 20, 2, t->moldura);
    fill(10, 8, 2, H - 16, t->moldura), fill(W - 12, 8, 2, H - 16, t->moldura);
    fill(15, 13, W - 30, 1, t->moldura_escura), fill(15, H - 14, W - 30, 1, t->moldura_escura);
    fill(15, 13, 1, H - 27, t->moldura_escura), fill(W - 16, 13, 1, H - 27, t->moldura_escura);
  }
  /* 0.21.0: com a cena do jogo atrás, o texto fica numa caixa do tema */
  if (com_cena) kit_tema_caixa(canvas_px, W, H, 20, 48, W - 40, 145, 2, t->borda, t->caixa);

  text_cs(22, "APOIE O PROJETO", t->destaque, 2);
  fill(W / 2 - 95, 41, 190, 1, t->moldura);
  {
    const struct { const char *t; uint32_t c; } lines[] = {
        {"Este port e gratuito", t->texto_forte}, {"e sempre vai ser.", t->texto_forte}, {"", 0},
        {"Se ele te divertiu,", t->texto}, {"ajude a fazer os", t->texto},
        {ab->apoio3 ? ab->apoio3 : "proximos ports.", t->texto}, {ab->apoio4 ? ab->apoio4 : "", t->texto}, {"", 0},
        {"Pix: aponte a camera", t->destaque}, {"do celular para o QR.", t->destaque}};
    for (int i = 0; i < (int)(sizeof(lines) / sizeof(lines[0])); i++)
      if (lines[i].t[0]) text(26, 54 + i * 11, lines[i].t, lines[i].c, 1);
  }
  /* QR: 2 px por modulo, borda branca de 4 modulos */
  {
    const int m = 2, n = ABERTURA_QR_N, q = 4, size = (n + 2 * q) * m;
    int ox = W - 26 - size, oy = 52;
    fill(ox - 2, oy - 2, size + 4, size + 4, t->moldura);
    fill(ox, oy, size, size, 0xFFFFFF);
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++)
        if (abertura_qr[y][x] == '1') fill(ox + (q + x) * m, oy + (q + y) * m, m, m, 0x000000);
  }
  text_c(170, "Do exterior: ko-fi.com/guilhermesoti", t->link, 1);
  text_c(182, "portretrogames.github.io", t->link, 1);
  if (can_go && (frame / 30) % 2 == 0) text_cs(199, "Pressione X ou START para jogar", t->texto_forte, 1);
  else if (!can_go) text_cs(199, "Retrogames Patos de Minas", t->apagado, 1);
  if (com_cena) kit_tema_icone(canvas_px, W, H, 26, 199 - (t->icone_h - 8) / 2, frame);
}

void kit_abertura(const KitAbertura *ab) {
  /* 0.25.0: a vinheta "Play" dura 4,75 s (285 quadros), escurecendo nos últimos 30 */
  enum { A_START = 20, A_FADE = A_START + 255, B_START = A_START + 285, B_FADE = B_START + 120,
         C_START = B_START + 150 };
  unsigned held = 0xFFFF;
  int leaving = -1, leave_at = 0, skip = 0;
  char line[64];

  sound_frames = ab->taxa_som > 0 ? (unsigned)ab->taxa_som * 19 / 4 : 0;   /* 4,75 s */
  sound = sound_frames && ab->som_manda ? malloc(sound_frames * 4) : NULL;
  sound_at = 0;
  if (sound) synth(ab->taxa_som);
  glow_prepara();
  snprintf(line, sizeof(line), "versao %s  -  projeto de fa, gratuito", ab->versao ? ab->versao : "");

  /* Um quadro por chamada de mostra() (o port espera a TV). */
  for (int frame = 0;; frame++) {
    int f = frame + skip, bright = 128;
    unsigned now = ab->botoes ? ab->botoes(ab->ctx) : 0, pressed = now & ~held;
    held = now;  /* so vale botao apertado depois de solto */
    if (f < C_START && (pressed & KIT_ABERTURA_START)) skip += C_START - f, f = C_START;
    if (f >= C_START + 60 && leaving < 0 && (pressed & (KIT_ABERTURA_START | KIT_ABERTURA_X))) leaving = 0;
    if (f >= C_START + 60 * 20 && leaving < 0) leaving = 0;
    if (ab->so_vinheta && f >= B_START) break;   /* 0.36.0: o título e o apoio ficam com o port */
    if (f >= A_START && f < C_START) feed_sound(ab);
    else if (f >= C_START && sound) feed_silence(ab);
    memset(canvas_px, 0, sizeof(canvas_px));
    const KitTema *tm = kit_tema_atual();
    /* 0.21.0: fundo do jogo atrás da vinheta (bem escuro) e do título, se o tema pedir/tiver */
    const int vinheta_cena = f >= A_START && f < B_START && tm->vinheta_com_fundo &&
                             kit_tema_fundo(canvas_px, W, H, f, 200);
    so_marca = f < B_START;
    if (f < A_START) {
      /* preto */
    } else if (f < B_START) {
      /* 0.25.0: a vinheta "Play" (60 quadros por segundo; o port mostra um por vsync) */
      const float t = (float)(f - A_START) / 60.0f;
      vinheta_play(t, !vinheta_cena);
      if (f < A_START + 15) bright = (f - A_START) * 128 / 15;
      if (f >= A_FADE) bright = 128 - (f - A_FADE) * 128 / (B_START - A_FADE);
    } else if (f < C_START) {
      int a = (f - B_START) * 6;
      if (tm->fundo && !kit_tema_fundo(canvas_px, W, H, f, tm->escurece))
        memset(canvas_px, 0, sizeof(canvas_px));  /* o gancho pode ter escrito pela metade antes de desistir */
      text_cs(56, ab->titulo1 ? ab->titulo1 : "", scale_rgb(tm->destaque, a), 4);
      text_cs(94, ab->titulo2 ? ab->titulo2 : "", scale_rgb(tm->texto_forte, a), 2);
      fill(W / 2 - 80, 116, 160, 1, scale_rgb(tm->moldura, a));
      text_c(132, "Port nativo para PlayStation 2", scale_rgb(tm->texto, a - 120), 1);
      text_c(156, line, scale_rgb(tm->apagado, a - 200), 1);
      if (f < B_START + 20) bright = (f - B_START) * 128 / 20;
      if (f >= B_FADE) bright = 128 - (f - B_FADE) * 128 / (C_START - B_FADE);
    } else {
      support_screen(ab, f - C_START, f >= C_START + 60);
      if (f < C_START + 20) bright = (f - C_START) * 128 / 20;
    }
    if (leaving == 0) leave_at = f, leaving = 1;
    if (leaving > 0) {
      bright = 128 - (f - leave_at) * 128 / 20;
      if (f - leave_at > 20) break;
    }
    if (bright < 0) bright = 0;
    ab->mostra(ab->ctx, canvas_px, bright);
  }
  memset(canvas_px, 0, sizeof(canvas_px));
  ab->mostra(ab->ctx, canvas_px, 0);
  free(sound);
  sound = NULL;
}
