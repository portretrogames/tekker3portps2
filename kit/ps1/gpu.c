/*
 * GPU do PS1 para o runtime do EE.
 * Especificação: PSX-SPX; referência do projeto: PSXRecomp (mstan),
 * PolyForm Noncommercial 1.0.0, e Tekken3Recompiled (FishB0nes98).
 */
#include "quente.h"
#include "gpu.h"
#include "ram.h"            /* ps2_u32a */

#include <stdio.h>
#include <string.h>

/* muda a cada envio CPU->VRAM e cópia VRAM->VRAM (io.c: redesenho igual) */
PS2_QUENTE uint32_t g_ps2_vram_geracao;

#ifdef _EE
#include "gs_render.h"
#define GS_ATIVO g_gsr_ativo
#else
#define GS_ATIVO 0
#endif

static uint16_t vram[PS2_GPU_LARGURA * PS2_GPU_ALTURA]
    __attribute__((aligned(64)));

typedef struct {
    uint32_t pacote[16], recebido, esperado;
    union {                             /* o estado que o gs_render.c lê, sem copiar a cada polígono */
#ifdef _EE
        GsrEstado estado;
#endif
        struct { uint32_t modo, janela, area_ini, area_fim, mascara; };
    };
    uint32_t offset;
    uint32_t display_x, display_y, display_h, display_v, display_mode;
    uint32_t display_off, dma_direction, leitura;
    uint32_t x, y, largura, altura, indice, total;
    uint32_t cx, cy;   /* V48: indice % largura e indice / largura (sem dividir a cada pixel) */
    int transferencia; /* 1: CPU -> VRAM; 2: VRAM -> CPU */
    uint32_t linha_op, linha_pos, linha_cor, linha_proxima_cor;
    int polilinha, linha_aguarda_pos;
} GPU;

static PS2_QUENTE GPU gpu;

#ifdef _EE
/* o struct sem nome da union espelha GsrEstado (gs_render.h) campo a campo */
#define MESMO_LUGAR(c) (__builtin_offsetof(GPU, c) - __builtin_offsetof(GPU, estado) == __builtin_offsetof(GsrEstado, c))
_Static_assert(sizeof(GsrEstado) == 20 && MESMO_LUGAR(modo) && MESMO_LUGAR(janela) && MESMO_LUGAR(area_ini) &&
               MESMO_LUGAR(area_fim) && MESMO_LUGAR(mascara), "gpu.c: a union do estado não bate com GsrEstado");
#undef MESMO_LUGAR
#endif

static PS2_QUENTE int area_velha;      /* V50: a área de desenho atual já está marcada como velha na sombra */

#ifdef _EE
static void marcar_area_velha(void);
/* o estado para o gs_render.c, em todo desenho que vai só para o GS */
static const GsrEstado *estado_gs(void)
{
    if (!area_velha) marcar_area_velha();
    return &gpu.estado;
}
#endif


/* 0.70.0: quadro pulado (io.c): os comandos de desenho só passam adiante o estado (página de textura, polilinha) */
static PS2_QUENTE int sem_desenho;
void ps2_gpu_sem_desenho(int ligar) { sem_desenho = ligar; }
int ps2_gpu_desenho_direto;             /* ver gpu.h */

static uint16_t *pixel(unsigned x, unsigned y)
{
    return &vram[(y & 511u) * PS2_GPU_LARGURA + (x & 1023u)];
}

static void escrever_pixel(unsigned x, unsigned y, uint16_t cor)
{
    uint16_t *destino = pixel(x, y);
    if ((gpu.mascara & 2u) && (*destino & 0x8000u)) return;
    *destino = (uint16_t)(cor | ((gpu.mascara & 1u) << 15));
}

static uint32_t dimensao(uint32_t n, uint32_t mascara)
{
    return ((n - 1u) & mascara) + 1u;
}

static void transferencia_inicio(int modo, uint32_t pos, uint32_t tam)
{
    gpu.x = pos & 1023u;
    gpu.y = (pos >> 16) & 511u;
    gpu.largura = dimensao(tam & 0xffffu, 1023u);
    gpu.altura = dimensao(tam >> 16, 511u);
    gpu.indice = 0;
    gpu.cx = gpu.cy = 0;
    gpu.total = gpu.largura * gpu.altura;
    gpu.transferencia = modo;
}

/* V50: onde a sombra da VRAM está em dia (ver gpu.h). 1 bit por halfword;
 * linha y = sombra_ok[y * PS2_GPU_SOMBRA_PALAVRAS ...]. */
#define SP PS2_GPU_SOMBRA_PALAVRAS
static uint64_t sombra_ok[512u * SP];
/* VBlank da última escrita da CPU em cada grupo de 64 halfwords (envelhecer) */
static uint32_t escrita_vb[512u * SP];
static PS2_QUENTE uint32_t vb_contador;
const uint64_t *ps2_gpu_sombra_ok(void) { return sombra_ok; }

/* bits [x, x+n) de uma linha (com a volta em 1024) */
static void faixa_bits(uint64_t *lin, uint32_t x, uint32_t n, int em_dia)
{
    x &= 1023u;
    if (n > 1024u) n = 1024u;
    while (n) {
        uint32_t b = x & 63u, k = 64u - b;
        uint64_t m;
        if (k > n) k = n;
        m = k == 64u ? ~0ull : (((1ull << k) - 1ull) << b);
        if (em_dia) lin[x >> 6] |= m; else lin[x >> 6] &= ~m;
        n -= k;
        x = (x + k) & 1023u;
    }
}

/* o retângulo (com a volta da VRAM) toca a área de desenho? */
static int toca_area_desenho(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t ax0 = gpu.area_ini & 1023u, ay0 = (gpu.area_ini >> 10) & 511u;
    uint32_t ax1 = gpu.area_fim & 1023u, ay1 = (gpu.area_fim >> 10) & 511u;
    x &= 1023u; y &= 511u;
    if (x + w > 1024u || y + h > 512u) return 1;          /* dá a volta: na dúvida, sim */
    return x <= ax1 && x + w > ax0 && y <= ay1 && y + h > ay0;
}

void ps2_gpu_sombra_marcar(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int em_dia)
{
    uint32_t j;
    if (!w || !h) return;
    if (w > 1024u) w = 1024u;
    if (h > 512u) h = 512u;
    for (j = 0; j < h; j++) {
        uint32_t lin = ((y + j) & 511u) * SP;
        faixa_bits(&sombra_ok[lin], x, w, em_dia);
        if (em_dia) {
            uint32_t g0 = (x & 1023u) >> 6, ng = ((x & 63u) + w + 63u) >> 6, g;
            if (ng > SP) ng = SP;
            for (g = 0; g < ng; g++) escrita_vb[lin + ((g0 + g) & (SP - 1u))] = vb_contador;
        }
    }
    /* escrita na área de desenho: o próximo desenho só no GS a marca como
     * velha de novo (fora dela, como as texturas, não precisa) */
    if (em_dia && toca_area_desenho(x, y, w, h)) area_velha = 0;
}

int ps2_gpu_sombra_faixa(unsigned y, unsigned x, unsigned n)
{
    const uint64_t *lin = &sombra_ok[(y & 511u) * SP];
    int algum = 0, todos = 1;
    x &= 1023u;
    if (n > 1024u) n = 1024u;
    while (n) {
        unsigned b = x & 63u, k = 64u - b;
        uint64_t m, v;
        if (k > n) k = n;
        m = k == 64u ? ~0ull : (((1ull << k) - 1ull) << b);
        v = lin[x >> 6] & m;
        if (v) algum = 1;
        if (v != m) todos = 0;
        if (algum && !todos) return PS2_SOMBRA_MISTA;
        n -= k;
        x = (x + k) & 1023u;
    }
    return todos ? PS2_SOMBRA_EM_DIA : PS2_SOMBRA_VELHA;
}

void ps2_gpu_sombra_envelhecer(unsigned vblanks)
{
    uint32_t i;
    for (i = 0; i < 512u * SP; i++)
        if ((int32_t)(vb_contador - escrita_vb[i]) > (int32_t)vblanks) sombra_ok[i] = 0;
}

#ifdef _EE
/* Com o GS, polígonos, sprites e linhas vão só para o GS: a área de desenho
 * inteira fica velha na sombra (uma vez, até a área mudar ou ser escrita) */
static void marcar_area_velha(void)
{
    uint32_t ax0 = gpu.area_ini & 1023u, ay0 = (gpu.area_ini >> 10) & 511u;
    uint32_t ax1 = gpu.area_fim & 1023u, ay1 = (gpu.area_fim >> 10) & 511u;
    area_velha = 1;
    if (ax1 < ax0 || ay1 < ay0) return;
    {
        uint32_t j;
        for (j = ay0; j <= ay1; j++) faixa_bits(&sombra_ok[j * SP], ax0, ax1 - ax0 + 1u, 0);
    }
}
#endif

/* 0.69.0: o jogo vai ler a VRAM (StoreImage). O que o GS desenhou não está na sombra: traz de lá só os pontos velhos
 * (os escritos pela CPU já estão certos) e os marca em dia; ler de novo sem desenhar no meio não custa nada. Cada
 * viagem ao GS espera o desenho acabar, como no PS1. Se a leitura falhar, fica a cópia antiga, como antes.
 * 0.70.0: também antes de escrever com a máscara ligada (E6): a máscara é conferida ponto a ponto na sombra. */
#ifdef _EE
#define LER_PONTOS 8192u
static void sombra_do_gs(uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh)
{
    static uint16_t faixa[LER_PONTOS] __attribute__((aligned(64)));
    uint32_t feitas = 0;
    int falhou = 0;
    if (!GS_ATIVO) return;
    while (feitas < rh) {
        uint32_t y = (ry + feitas) & 511u, col = 0, linhas, n;
        if (ps2_gpu_sombra_faixa(y, rx, rw) == PS2_SOMBRA_EM_DIA) { feitas++; continue; }
        /* quantas linhas de uma vez: cabem na faixa, sem dar a volta embaixo */
        n = LER_PONTOS / ((rw + 14u) & ~7u);
        linhas = rh - feitas;
        if (linhas > 512u - y) linhas = 512u - y;
        if (linhas > n) linhas = n;
        while (col < rw) {                     /* duas partes se dá a volta na direita */
            uint32_t x = (rx + col) & 1023u, w = rw - col, x0 = x & ~7u, w0, i, j;
            if (w > 1024u - x) w = 1024u - x;
            w0 = (x - x0 + w + 7u) & ~7u;               /* múltiplo de 8 pontos = 16 bytes */
            if (gsr_ler_vram(x0, y, w0, linhas, faixa)) {
                for (j = 0; j < linhas; j++) {
                    const uint64_t *ok = &sombra_ok[(y + j) * SP];
                    for (i = 0; i < w; i++)
                        if (!((ok[(x + i) >> 6] >> ((x + i) & 63u)) & 1u)) *pixel(x + i, y + j) = faixa[j * w0 + x - x0 + i];
                }
            } else falhou = 1;
            col += w;
        }
        if (!falhou) ps2_gpu_sombra_marcar(rx, y, rw, linhas, 1);
        feitas += linhas;
    }
}
#endif

static void transferencia_fim(void)
{
    gpu.transferencia = 0;
    ps2_gpu_sombra_marcar(gpu.x, gpu.y, gpu.largura, gpu.altura, 1);
    g_ps2_vram_geracao++;
#ifdef _EE
    /* 0.37.0: com a exibição em 24 bits (vídeo) a faixa só vai ao GS antes do próximo comando a ele
     * (gs_render.c, gsr_enviar_adiado): a imagem de 24 bits sai da sombra, não do GS */
    if (GS_ATIVO) {
        if (gpu.display_mode & 0x10u) gsr_enviar_adiado(vram, gpu.x, gpu.y, gpu.largura, gpu.altura);
        else gsr_enviar(vram, gpu.x, gpu.y, gpu.largura, gpu.altura);
    }
#endif
}

static void transferencia_avancar(void)
{
    if (++gpu.cx == gpu.largura) { gpu.cx = 0; gpu.cy++; }
}

static void transferencia_escrever(uint16_t valor)
{
    escrever_pixel(gpu.x + gpu.cx, gpu.y + gpu.cy, valor);
    transferencia_avancar();
    if (++gpu.indice == gpu.total) transferencia_fim();
}

static uint16_t transferencia_ler(void)
{
    uint16_t valor = *pixel(gpu.x + gpu.cx, gpu.y + gpu.cy);
    transferencia_avancar();
    if (++gpu.indice == gpu.total) gpu.transferencia = 0;
    return valor;
}

/* V48: imagem CPU -> VRAM em bloco (DMA2 em blocos, LoadImage). Antes cada
 * pixel passava por ps2_gpu_gp0 e calculava a posição com divisão e resto
 * (~2 divisões por pixel: o vídeo da abertura manda 16 faixas de 24x224 por
 * quadro). Mesmo resultado do caminho de 1 palavra: metade baixa primeiro e,
 * se a imagem acabar no meio da palavra, a metade alta é descartada.
 * Devolve quantas palavras de p consumiu (0 se não há transferência). */
unsigned ps2_gpu_gp0_imagem(const void *dados, unsigned n)
{
    unsigned usadas = 0;
    /* lido como palavras de um vetor de bytes (g_ps1_ram): may_alias.
     * dados precisa estar alinhado a 4 bytes (gpu.h). */
    const ps2_u32a *p = (const ps2_u32a *)dados;
    const uint16_t bit = (uint16_t)((gpu.mascara & 1u) << 15);
    const int checar = (gpu.mascara & 2u) != 0u;
    while (usadas < n && gpu.transferencia == 1) {
        /* pixels até o fim da linha atual, em pares (palavras inteiras) */
        uint32_t resto_linha = gpu.largura - gpu.cx;
        uint32_t resto_total = gpu.total - gpu.indice;
        uint32_t k = resto_linha < resto_total ? resto_linha : resto_total;
        uint16_t *linha = &vram[((gpu.y + gpu.cy) & 511u) * PS2_GPU_LARGURA];
        uint32_t x = gpu.x + gpu.cx, i;
        if (k < 2u) {
            /* fim de linha no meio de uma palavra: caminho de 1 palavra */
            ps2_gpu_gp0(p[usadas++]);
            continue;
        }
        k &= ~1u;                                   /* pares inteiros nesta linha */
        if (k / 2u > n - usadas) k = (n - usadas) * 2u;
        if (!checar && (x & 1023u) + k <= 1024u) {
            /* caso comum (vídeo, texturas): sem máscara e sem dar a volta em x */
            uint16_t *d = &linha[x & 1023u];
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            if (!bit) {                             /* cópia pura: metade baixa primeiro */
                memcpy(d, (const void *)&p[usadas], k * 2u);
                usadas += k / 2u;
            } else
#endif
            for (i = 0; i < k; i += 2u) {
                uint32_t w = p[usadas++];
                d[i] = (uint16_t)((uint16_t)w | bit);
                d[i + 1u] = (uint16_t)((uint16_t)(w >> 16) | bit);
            }
        } else {
            for (i = 0; i < k; i += 2u) {
                uint32_t w = p[usadas++];
                uint16_t *d0 = &linha[(x + i) & 1023u], *d1 = &linha[(x + i + 1u) & 1023u];
                if (!checar || !(*d0 & 0x8000u)) *d0 = (uint16_t)((uint16_t)w | bit);
                if (!checar || !(*d1 & 0x8000u)) *d1 = (uint16_t)((uint16_t)(w >> 16) | bit);
            }
        }
        gpu.cx += k; gpu.indice += k;
        if (gpu.cx == gpu.largura) { gpu.cx = 0; gpu.cy++; }
        if (gpu.indice == gpu.total) transferencia_fim();
    }
    return usadas;
}

static uint16_t cor15(uint32_t cor)
{
    return (uint16_t)(((cor >> 3) & 31u) |
                      ((cor >> 6) & 0x3e0u) |
                      ((cor >> 9) & 0x7c00u));
}

typedef struct {
    int x, y, u, v;
    int r, g, b;
} Vertice;

static int sinal11(uint32_t n)
{
    n &= 2047u;
    return (n & 1024u) ? (int)n - 2048 : (int)n;
}

static Vertice vertice(uint32_t pos, uint32_t cor, uint32_t uv)
{
    Vertice v;
    v.x = sinal11(pos) + sinal11(gpu.offset);
    v.y = sinal11(pos >> 16) + sinal11(gpu.offset >> 11);
    v.u = (int)(uv & 255u); v.v = (int)((uv >> 8) & 255u);
    v.r = (int)(cor & 255u); v.g = (int)((cor >> 8) & 255u);
    v.b = (int)((cor >> 16) & 255u);
    return v;
}


static int limitar(int n, int maximo)
{
    return n < 0 ? 0 : n > maximo ? maximo : n;
}

static uint16_t textura(int u, int v, uint32_t clut)
{
    unsigned mx = (gpu.janela & 31u) << 3;
    unsigned my = ((gpu.janela >> 5) & 31u) << 3;
    unsigned ox = ((gpu.janela >> 10) & 31u) << 3;
    unsigned oy = ((gpu.janela >> 15) & 31u) << 3;
    unsigned tx = (gpu.modo & 15u) * 64u;
    unsigned ty = ((gpu.modo >> 4) & 1u) * 256u;
    unsigned profundidade = (gpu.modo >> 7) & 3u;
    unsigned valor, indice;
    u = (int)(((unsigned)u & 255u & ~mx) | (ox & mx));
    v = (int)(((unsigned)v & 255u & ~my) | (oy & my));
    if (profundidade >= 2u) return *pixel(tx + (unsigned)u, ty + (unsigned)v);
    valor = *pixel(tx + ((unsigned)u >> (profundidade ? 1 : 2)), ty + (unsigned)v);
    indice = profundidade ? ((valor >> ((u & 1) * 8)) & 255u)
                          : ((valor >> ((u & 3) * 4)) & 15u);
    return *pixel(((clut & 63u) << 4) + indice, (clut >> 6) & 511u);
}

static int mistura(int fundo, int frente, unsigned modo)
{
    switch (modo) {
    case 0: return (fundo >> 1) + (frente >> 1);
    case 1: return limitar(fundo + frente, 31);
    case 2: return limitar(fundo - frente, 31);
    default: return limitar(fundo + (frente >> 2), 31);
    }
}

/* Pixel já recortado (dentro da área de desenho e da VRAM). */
static void pixel_final(int x, int y, int r, int g, int b, int u, int v,
                        unsigned op, uint32_t clut)
{
    uint16_t tex = 0, fundo, cor;
    int tr, tg, tb;
    if (op & 4u) {
        tex = textura(u, v, clut);
        if (tex == 0) return;
        tr = tex & 31; tg = (tex >> 5) & 31; tb = (tex >> 10) & 31;
        if (!(op & 1u)) {
            tr = limitar((tr * r) >> 7, 31);
            tg = limitar((tg * g) >> 7, 31);
            tb = limitar((tb * b) >> 7, 31);
        }
    } else {
        tr = limitar(r, 255) >> 3;
        tg = limitar(g, 255) >> 3;
        tb = limitar(b, 255) >> 3;
    }
    if ((op & 2u) && (!(op & 4u) || (tex & 0x8000u))) {
        unsigned modo = (gpu.modo >> 5) & 3u;
        fundo = *pixel((unsigned)x, (unsigned)y);
        tr = mistura(fundo & 31, tr, modo);
        tg = mistura((fundo >> 5) & 31, tg, modo);
        tb = mistura((fundo >> 10) & 31, tb, modo);
    }
    cor = (uint16_t)(tr | (tg << 5) | (tb << 10) | (tex & 0x8000u));
    escrever_pixel((unsigned)x, (unsigned)y, cor);
}

static void desenhar_pixel(int x, int y, int r, int g, int b, int u, int v,
                           unsigned op, uint32_t clut)
{
    if (x < (int)(gpu.area_ini & 1023u) || x > (int)(gpu.area_fim & 1023u) ||
        y < (int)((gpu.area_ini >> 10) & 1023u) ||
        y > (int)((gpu.area_fim >> 10) & 1023u) ||
        x < 0 || x >= 1024 || y < 0 || y >= 512) return;
    pixel_final(x, y, r, g, b, u, v, op, clut);
}

static int64_t borda(const Vertice *a, const Vertice *b, int x, int y)
{
    return (int64_t)(b->x - a->x) * (y - a->y) -
           (int64_t)(b->y - a->y) * (x - a->x);
}

static int borda_incluida(const Vertice *a, const Vertice *b)
{
    return b->y < a->y || (b->y == a->y && b->x > a->x);
}

/*
 * Triângulo por funções de borda, de forma INCREMENTAL (otimizado):
 *  - as três bordas (medidas no canto do pixel, com a regra de
 *    inclusão topo-esquerda) são atualizadas com somas por pixel/linha;
 *  - cor e UV são interpoladas em ponto fixo 16.16: as divisões só
 *    acontecem uma vez por linha, não por pixel;
 *  - flat (sem Gouraud) e sem textura pulam as interpolações;
 *  - o recorte é feito uma vez (caixa x área de desenho x VRAM).
 */
typedef struct { int64_t w, dx, dy; int incl; } Borda;

static Borda borda_init(const Vertice *a, const Vertice *b, int x0, int y0)
{
    Borda e;
    e.w = 2 * borda(a, b, x0, y0);      /* 0.60.0: no canto do ponto, como o PS1 (era no centro) */
    e.dx = -2 * (int64_t)(b->y - a->y);
    e.dy = 2 * (int64_t)(b->x - a->x);
    e.incl = borda_incluida(a, b);
    return e;
}

static inline int dentro(int64_t w, int incl)
{
    return w > 0 || (w == 0 && incl);
}

/* valor 16.16 de um atributo no ponto (wa,wb,wc) */
static inline int64_t atributo(int64_t wa, int64_t wb, int64_t wc,
                               int ca, int cb, int cc, int64_t div)
{
    return ((wa * ca + wb * cb + wc * cc) * 65536) / div;
}

static void triangulo(Vertice a, Vertice b, Vertice c, unsigned op, uint32_t clut)
{
    int minx = a.x, maxx = a.x, miny = a.y, maxy = a.y, x, y;
    int ax0, ay0, ax1, ay1;
    int gouraud = (op & 0x10u) != 0, tex = (op & 4u) != 0;
    int64_t area = borda(&a, &b, c.x, c.y), div;
    Borda ea, eb, ec;
    int64_t dr = 0, dg = 0, dbl = 0, du = 0, dv = 0;   /* gradientes 16.16 por x */

    if (!area) return;
    if (area < 0) { Vertice t = b; b = c; c = t; area = -area; }
    if (b.x < minx) minx = b.x;
    if (c.x < minx) minx = c.x;
    if (b.x > maxx) maxx = b.x;
    if (c.x > maxx) maxx = c.x;
    if (b.y < miny) miny = b.y;
    if (c.y < miny) miny = c.y;
    if (b.y > maxy) maxy = b.y;
    if (c.y > maxy) maxy = c.y;
    if (maxx - minx > 1023 || maxy - miny > 511) return;
    ax0 = (int)(gpu.area_ini & 1023u); ay0 = (int)((gpu.area_ini >> 10) & 1023u);
    ax1 = (int)(gpu.area_fim & 1023u); ay1 = (int)((gpu.area_fim >> 10) & 1023u);
    if (minx < ax0) minx = ax0;
    if (miny < ay0) miny = ay0;
    if (maxx > ax1) maxx = ax1;
    if (maxy > ay1) maxy = ay1;
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx > 1023) maxx = 1023;
    if (maxy > 511) maxy = 511;
    if (minx > maxx || miny > maxy) return;

    div = area * 2;
    ea = borda_init(&b, &c, minx, miny);
    eb = borda_init(&c, &a, minx, miny);
    ec = borda_init(&a, &b, minx, miny);
    if (gouraud) {
        dr  = ((ea.dx * a.r + eb.dx * b.r + ec.dx * c.r) * 65536) / div;
        dg  = ((ea.dx * a.g + eb.dx * b.g + ec.dx * c.g) * 65536) / div;
        dbl = ((ea.dx * a.b + eb.dx * b.b + ec.dx * c.b) * 65536) / div;
    }
    if (tex) {
        du = ((ea.dx * a.u + eb.dx * b.u + ec.dx * c.u) * 65536) / div;
        dv = ((ea.dx * a.v + eb.dx * b.v + ec.dx * c.v) * 65536) / div;
    }

    for (y = miny; y <= maxy; ++y) {
        int64_t wa = ea.w, wb = eb.w, wc = ec.w;
        int64_t r = 0, g = 0, bl = 0, u = 0, v = 0;
        int inicio = 1;
        for (x = minx; x <= maxx; ++x, wa += ea.dx, wb += eb.dx, wc += ec.dx) {
            if (!dentro(wa, ea.incl) || !dentro(wb, eb.incl) || !dentro(wc, ec.incl)) {
                if (!inicio) break;          /* saiu do triângulo: fim da linha */
                continue;
            }
            if (inicio) {                    /* 1º pixel da linha: valores exatos */
                inicio = 0;
                if (gouraud) {
                    r  = atributo(wa, wb, wc, a.r, b.r, c.r, div);
                    g  = atributo(wa, wb, wc, a.g, b.g, c.g, div);
                    bl = atributo(wa, wb, wc, a.b, b.b, c.b, div);
                }
                if (tex) {
                    /* + meio texel, como o PS1 (0.60.0; ver MEIO_TEXEL em comum/gs_render.c) */
                    u = atributo(wa, wb, wc, a.u, b.u, c.u, div) + 32768;
                    v = atributo(wa, wb, wc, a.v, b.v, c.v, div) + 32768;
                }
            }
            pixel_final(x, y,
                        gouraud ? (int)(r >> 16) : a.r,
                        gouraud ? (int)(g >> 16) : a.g,
                        gouraud ? (int)(bl >> 16) : a.b,
                        (int)(u >> 16), (int)(v >> 16), op, clut);
            r += dr; g += dg; bl += dbl; u += du; v += dv;
        }
        ea.w += ea.dy; eb.w += eb.dy; ec.w += ec.dy;
    }
}

static void poligono(unsigned op)
{
    Vertice v[4];
    unsigned n = (op & 8u) ? 4u : 3u, i, p = 1;
    uint32_t cor = gpu.pacote[0], clut = 0;
    int minx, maxx, miny, maxy;
    for (i = 0; i < n; ++i) {
        uint32_t pos, uv = 0;
        if (i && (op & 16u)) cor = gpu.pacote[p++];
        pos = gpu.pacote[p++];
        if (op & 4u) {
            uv = gpu.pacote[p++];
            if (i == 0) clut = uv >> 16;
            if (i == 1) gpu.modo = (gpu.modo & ~0x9ffu) | ((uv >> 16) & 0x9ffu);
        }
        v[i] = vertice(pos, cor, uv);
    }
    if (sem_desenho) return;
    minx = maxx = v[0].x;
    miny = maxy = v[0].y;
    for (i = 1; i < n; ++i) {
        if (v[i].x < minx) minx = v[i].x;
        if (v[i].x > maxx) maxx = v[i].x;
        if (v[i].y < miny) miny = v[i].y;
        if (v[i].y > maxy) maxy = v[i].y;
    }
    if (maxx - minx <= 1023 && maxy - miny <= 511) {
#ifdef _EE
        if (GS_ATIVO) {
            gsr_poligono(estado_gs(), (const GsrVertice *)v, (int)n, op, clut);
            return;
        }
#endif
        triangulo(v[0], v[1], v[2], op, clut);
        if (n == 4) triangulo(v[1], v[2], v[3], op, clut);
    }
}

/*
 * Retângulo/sprite texturizado, caminho rápido (sem janela de textura e
 * sem espelhamento): linha da textura e CLUT acessadas por ponteiro, sem
 * recalcular página/janela por pixel. Mesmo resultado de pixel_final.
 */
static void ret_texturizado(int cx0, int cy0, int cx1, int cy1, int x0, int y0,
                            const Vertice *a, unsigned op, uint32_t clut)
{
    unsigned tx = (gpu.modo & 15u) * 64u, ty = ((gpu.modo >> 4) & 1u) * 256u;
    unsigned prof = (gpu.modo >> 7) & 3u, modo_semi = (gpu.modo >> 5) & 3u;
    unsigned cx = (clut & 63u) << 4, cy = (clut >> 6) & 511u;
    int bruto = (op & 1u) || (a->r == 128 && a->g == 128 && a->b == 128);
    uint16_t mask_set = (uint16_t)((gpu.mascara & 1u) << 15);
    int mask_chk = (gpu.mascara & 2u) != 0;
    int yy, xx;

    /* Caso mais comum: cor da textura sem modulação, opaco, sem máscara.
     * Um laço por profundidade, sem decisões por pixel além de "texel 0". */
    if (bruto && !(op & 2u) && !mask_chk && !mask_set) {
        const uint16_t *lc = &vram[cy * 1024u];
        for (yy = cy0; yy <= cy1; ++yy) {
            unsigned v = (unsigned)(a->v + (yy - y0)) & 255u;
            const uint16_t *lt = &vram[((ty + v) & 511u) * 1024u];
            uint16_t *ld = &vram[(unsigned)yy * 1024u];
            unsigned u = (unsigned)(a->u + (cx0 - x0));
            if (prof >= 2u) {          /* 15 bits (3 = reservado, igual a 15) */
                for (xx = cx0; xx <= cx1; ++xx, ++u) {
                    uint16_t t = lt[(tx + (u & 255u)) & 1023u];
                    if (t) ld[xx] = t;
                }
            } else if (prof == 1u) {
                for (xx = cx0; xx <= cx1; ++xx, ++u) {
                    unsigned uu = u & 255u;
                    uint16_t t = lc[(cx + ((lt[(tx + (uu >> 1)) & 1023u] >> ((uu & 1u) * 8u)) & 255u)) & 1023u];
                    if (t) ld[xx] = t;
                }
            } else {
                for (xx = cx0; xx <= cx1; ++xx, ++u) {
                    unsigned uu = u & 255u;
                    uint16_t t = lc[(cx + ((lt[(tx + (uu >> 2)) & 1023u] >> ((uu & 3u) * 4u)) & 15u)) & 1023u];
                    if (t) ld[xx] = t;
                }
            }
        }
        return;
    }

    for (yy = cy0; yy <= cy1; ++yy) {
        unsigned v = (unsigned)(a->v + (yy - y0)) & 255u;
        const uint16_t *lt = &vram[((ty + v) & 511u) * 1024u];
        uint16_t *ld = &vram[(unsigned)yy * 1024u];
        for (xx = cx0; xx <= cx1; ++xx) {
            unsigned u = (unsigned)(a->u + (xx - x0)) & 255u;
            uint16_t tex, d;
            int tr, tg, tb;
            if (prof == 0u) {
                unsigned val = lt[(tx + (u >> 2)) & 1023u];
                tex = vram[cy * 1024u + ((cx + ((val >> ((u & 3u) * 4u)) & 15u)) & 1023u)];
            } else if (prof == 1u) {
                unsigned val = lt[(tx + (u >> 1)) & 1023u];
                tex = vram[cy * 1024u + ((cx + ((val >> ((u & 1u) * 8u)) & 255u)) & 1023u)];
            } else {
                tex = lt[(tx + u) & 1023u];
            }
            if (!tex) continue;
            d = ld[xx];
            if (mask_chk && (d & 0x8000u)) continue;
            tr = tex & 31; tg = (tex >> 5) & 31; tb = (tex >> 10) & 31;
            if (!bruto) {
                tr = limitar((tr * a->r) >> 7, 31);
                tg = limitar((tg * a->g) >> 7, 31);
                tb = limitar((tb * a->b) >> 7, 31);
            }
            if ((op & 2u) && (tex & 0x8000u)) {
                tr = mistura(d & 31, tr, modo_semi);
                tg = mistura((d >> 5) & 31, tg, modo_semi);
                tb = mistura((d >> 10) & 31, tb, modo_semi);
            }
            ld[xx] = (uint16_t)(tr | (tg << 5) | (tb << 10) | (tex & 0x8000u) | mask_set);
        }
    }
}

static void retangulo(unsigned op)
{
    unsigned p = 2, w, h, clut = 0;
    uint32_t uv = 0;
    Vertice a;
    if (sem_desenho) return;
    if (op & 4u) { uv = gpu.pacote[p++]; clut = uv >> 16; }
    switch ((op >> 3) & 3u) {
    case 0: w = gpu.pacote[p] & 1023u; h = (gpu.pacote[p] >> 16) & 511u; break;
    case 1: w = h = 1; break;
    case 2: w = h = 8; break;
    default: w = h = 16; break;
    }
    a = vertice(gpu.pacote[1], gpu.pacote[0], uv);
#ifdef _EE
    if (GS_ATIVO) {
        gsr_sprite(estado_gs(), (const GsrVertice *)&a, (int)w, (int)h, op, clut);
        return;
    }
#endif
    {
        /* Recorta UMA vez contra a área de desenho e a VRAM (antes era
         * conferido em cada pixel: 95% do tempo do port ia para isto). */
        int ax0 = (int)(gpu.area_ini & 1023u), ay0 = (int)((gpu.area_ini >> 10) & 1023u);
        int ax1 = (int)(gpu.area_fim & 1023u), ay1 = (int)((gpu.area_fim >> 10) & 1023u);
        int x0 = a.x, y0 = a.y, x1 = a.x + (int)w - 1, y1 = a.y + (int)h - 1;
        int cx0, cy0, cx1, cy1;
        if (ax1 > 1023) ax1 = 1023;
        if (ay1 > 511) ay1 = 511;
        cx0 = x0 > ax0 ? x0 : ax0; cy0 = y0 > ay0 ? y0 : ay0;
        cx1 = x1 < ax1 ? x1 : ax1; cy1 = y1 < ay1 ? y1 : ay1;
        if (cx0 < 0) cx0 = 0;
        if (cy0 < 0) cy0 = 0;
        if (w && h && cx0 <= cx1 && cy0 <= cy1) {
            if (!(op & 6u)) {
                /* Caminho rápido: cor sólida, sem textura e sem transparência */
                uint16_t cor = (uint16_t)((limitar(a.r, 255) >> 3) |
                                          ((limitar(a.g, 255) >> 3) << 5) |
                                          ((limitar(a.b, 255) >> 3) << 10) |
                                          ((gpu.mascara & 1u) << 15));
                int yy, xx;
                for (yy = cy0; yy <= cy1; ++yy) {
                    uint16_t *linha_vram = pixel((unsigned)cx0, (unsigned)yy);
                    if (gpu.mascara & 2u) {
                        for (xx = 0; xx <= cx1 - cx0; ++xx)
                            if (!(linha_vram[xx] & 0x8000u)) linha_vram[xx] = cor;
                    } else {
                        for (xx = 0; xx <= cx1 - cx0; ++xx) linha_vram[xx] = cor;
                    }
                }
            } else if ((op & 4u) && gpu.janela == 0u && !(gpu.modo & 0x3000u)) {
                ret_texturizado(cx0, cy0, cx1, cy1, x0, y0, &a, op, clut);
            } else {
                int yy, xx;
                for (yy = cy0; yy <= cy1; ++yy) {
                    int dy = yy - y0;
                    for (xx = cx0; xx <= cx1; ++xx) {
                        int dx = xx - x0;
                        desenhar_pixel(xx, yy, a.r, a.g, a.b,
                                       (gpu.modo & 0x1000u) ? (a.u | 1) - dx : a.u + dx,   /* espelhado: U ímpar, como o PS1 */
                                       a.v + ((gpu.modo & 0x2000u) ? -dy : dy),
                                       op, clut);
                    }
                }
            }
        }
    }
}

static void linha(Vertice a, Vertice b, unsigned op)
{
    int dx = b.x - a.x, dy = b.y - a.y, passos, i;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (sem_desenho || ax > 1023 || ay > 511) return;
#ifdef _EE
    if (GS_ATIVO) {
        gsr_linha(estado_gs(), (const GsrVertice *)&a, (const GsrVertice *)&b, op);
        return;
    }
#endif
    passos = ax > ay ? ax : ay;
    if (!passos) passos = 1;
    for (i = 0; i <= passos; ++i)
        desenhar_pixel(a.x + dx * i / passos, a.y + dy * i / passos,
                       a.r + (b.r - a.r) * i / passos,
                       a.g + (b.g - a.g) * i / passos,
                       a.b + (b.b - a.b) * i / passos, 0, 0, op & ~4u, 0);
}

static void preencher(void)
{
    uint32_t x = gpu.pacote[1] & 0x3f0u;
    uint32_t y = (gpu.pacote[1] >> 16) & 511u;
    uint32_t w = ((gpu.pacote[2] & 1023u) + 15u) & ~15u;
    uint32_t h = (gpu.pacote[2] >> 16) & 511u;
    uint32_t i, j;
    uint16_t c = cor15(gpu.pacote[0]);
    int sombra = 1;
    if (sem_desenho) return;
#ifdef _EE
    /* Com o GS a imagem é desenhada lá; a sombra em RAM só serve para montar
     * texturas de 4/8 bits. Limpar a tela (368x480) escrevia ~350 KB por
     * quadro na RAM (auditoria V19 2.1): só escreve onde já houve textura. */
    if (GS_ATIVO) {
        /* V50: dá a volta na VRAM como na sombra (o gsr_preencher corta na
         * borda): até 4 pedaços */
        uint32_t w1 = x + w > 1024u ? 1024u - x : w, h1 = y + h > 512u ? 512u - y : h;
        gsr_preencher(x, y, w1, h1, c);
        if (w1 < w) gsr_preencher(0, y, w - w1, h1, c);
        if (h1 < h) gsr_preencher(x, 0, w1, h - h1, c);
        if (w1 < w && h1 < h) gsr_preencher(0, 0, w - w1, h - h1, c);
        sombra = gsr_area_com_textura(x, y, w, h);
    }
#endif
    if (sombra)
        for (j = 0; j < h; ++j) {
            uint16_t *lin = pixel(0, y + j);
            for (i = 0; i < w; ++i) lin[(x + i) & 1023u] = c;
        }
    ps2_gpu_sombra_marcar(x, y, w, h, sombra);     /* V50 */
}

static void copiar_vram(void)
{
    uint32_t sx = gpu.pacote[1] & 1023u;
    uint32_t sy = (gpu.pacote[1] >> 16) & 511u;
    uint32_t dx = gpu.pacote[2] & 1023u;
    uint32_t dy = (gpu.pacote[2] >> 16) & 511u;
    uint32_t w = dimensao(gpu.pacote[3] & 0xffffu, 1023u);
    uint32_t h = dimensao(gpu.pacote[3] >> 16, 511u);
    uint32_t ii, jj;
    /* Cópia de uma área para ela mesma, sem máscara: não muda um ponto. O Tekken 3 manda uma de 2 x 512 em (0, 0) no
     * fim de cada quadro da luta (marca de fim de desenho): eram ~0,35 ms para copiar e ~0,2 ms para marcar de novo
     * a área de desenho como velha na sombra, porque a faixa cai dentro dela. */
    if (sx == dx && sy == dy && !gpu.mascara) return;
    /* 0.70.0: com a máscara ligada o GS não serve (gsr_copiar não testa nem grava o bit 15): a cópia é feita na sombra, com
     * os pontos que o GS desenhou trazidos antes, e o resultado vai para o GS */
    const int pela_sombra = GS_ATIVO && gpu.mascara;
    /* V50: origem e destino sobrepostos podem ser copiados em ordem diferente na sombra e no GS: o destino fica velho */
    const int sobrepoe = GS_ATIVO && !pela_sombra &&
                   (((dx - sx) & 1023u) < w || ((sx - dx) & 1023u) < w) &&
                   (((dy - sy) & 511u) < h || ((sy - dy) & 511u) < h);
#ifdef _EE
    if (pela_sombra) { sombra_do_gs(sx, sy, w, h); sombra_do_gs(dx, dy, w, h); }
#endif
    /* V51: ordem da cópia igual à do GS (gsr_copiar, TRXPOS.DIR): de baixo
     * para cima se o destino está abaixo, da direita se está à direita. Com
     * sobreposição as duas cópias dão o mesmo resultado (as texturas de 4/8
     * bits saem da sombra) */
    for (jj = 0; jj < h; ++jj) {
        uint32_t j = dy > sy ? h - 1u - jj : jj;
        const uint16_t *lo = pixel(0, sy + j);
        uint16_t *ld = pixel(0, dy + j);
        const uint64_t *so = &sombra_ok[((sy + j) & 511u) * SP];
        uint64_t *sd = &sombra_ok[((dy + j) & 511u) * SP];
        /* o destino fica em dia só onde a origem estava */
        int est = sobrepoe ? PS2_SOMBRA_VELHA : ps2_gpu_sombra_faixa(sy + j, sx, w);
        if (!gpu.mascara && est != PS2_SOMBRA_MISTA && sx + w <= 1024u && dx + w <= 1024u) {
            memmove(ld + dx, lo + sx, w * 2u);          /* a linha toda no mesmo estado: o caso comum */
            faixa_bits(sd, dx, w, est == PS2_SOMBRA_EM_DIA);
            continue;
        }
        for (ii = 0; ii < w; ++ii) {
            uint32_t i = dx > sx ? w - 1u - ii : ii;
            uint32_t ox = (sx + i) & 1023u, qx = (dx + i) & 1023u;
            uint64_t bit = 1ull << (qx & 63u);
            int ok = (int)((so[ox >> 6] >> (ox & 63u)) & 1u);
            if ((gpu.mascara & 2u) && (ld[qx] & 0x8000u)) continue;     /* protegido: não muda */
            ld[qx] = (uint16_t)(lo[ox] | ((gpu.mascara & 1u) << 15));
            if (ok && !sobrepoe) sd[qx >> 6] |= bit; else sd[qx >> 6] &= ~bit;
        }
    }
    {   /* carimbo de escrita (envelhecer) e a área de desenho volta a ser
         * marcada no próximo desenho só no GS */
        uint32_t g0 = dx >> 6, ng = ((dx & 63u) + w + 63u) >> 6, g, j;
        if (ng > SP) ng = SP;
        for (j = 0; j < h; ++j)
            for (g = 0; g < ng; g++) escrita_vb[((dy + j) & 511u) * SP + ((g0 + g) & (SP - 1u))] = vb_contador;
        if (toca_area_desenho(dx, dy, w, h)) area_velha = 0;
    }
    g_ps2_vram_geracao++;
#ifdef _EE
    if (pela_sombra) gsr_enviar(vram, dx, dy, w, h);
    else if (GS_ATIVO) gsr_copiar(sx, sy, dx, dy, w, h);
#endif
}

static void executar(void)
{
    uint32_t op = gpu.pacote[0] >> 24;
    if (op == 0x02u || op - 0x20u < 0x60u) ps2_gpu_desenho_direto = 1;
    if (op >= 0x20 && op <= 0x3f) { poligono(op); return; }
    if (op >= 0x40 && op <= 0x5f) {
        uint32_t cor2 = (op & 16u) ? gpu.pacote[2] : gpu.pacote[0];
        uint32_t pos2 = gpu.pacote[(op & 16u) ? 3 : 2];
        linha(vertice(gpu.pacote[1], gpu.pacote[0], 0), vertice(pos2, cor2, 0), op);
        if (op & 8u) {
            gpu.polilinha = 1;
            gpu.linha_op = op;
            gpu.linha_pos = pos2;
            gpu.linha_cor = cor2;
            gpu.linha_aguarda_pos = 0;
        }
        return;
    }
    if (op >= 0x60 && op <= 0x7f) { retangulo(op); return; }
    if (op >= 0x80 && op <= 0x9f) { copiar_vram(); return; }
    if (op >= 0xa0 && op <= 0xbf) {
        transferencia_inicio(1, gpu.pacote[1], gpu.pacote[2]);
#ifdef _EE
        if (gpu.mascara & 2u) sombra_do_gs(gpu.x, gpu.y, gpu.largura, gpu.altura);
#endif
        return;
    }
    if (op >= 0xc0 && op <= 0xdf) {
        transferencia_inicio(2, gpu.pacote[1], gpu.pacote[2]);
#ifdef _EE
        sombra_do_gs(gpu.x, gpu.y, gpu.largura, gpu.altura);
#endif
        return;
    }
    switch (op) {
    case 0x00: case 0x01: break;
    case 0x02: preencher(); break;
    case 0xe1: gpu.modo = gpu.pacote[0] & 0x3fffu; break;
    case 0xe2: gpu.janela = gpu.pacote[0] & 0xfffffu; break;
    /* área/deslocamento de desenho: se mudar, o mesmo conteúdo de lista
     * desenha em outro lugar (io.c não pode pular o "redesenho igual") */
    case 0xe3: { uint32_t v = gpu.pacote[0] & 0xfffffu;
                 if (v != gpu.area_ini) { g_ps2_vram_geracao++; area_velha = 0; }
                 gpu.area_ini = v; break; }
    case 0xe4: { uint32_t v = gpu.pacote[0] & 0xfffffu;
                 if (v != gpu.area_fim) { g_ps2_vram_geracao++; area_velha = 0; }
                 gpu.area_fim = v; break; }
    case 0xe5: { uint32_t v = gpu.pacote[0] & 0x3fffffu;
                 if (v != gpu.offset) g_ps2_vram_geracao++;
                 gpu.offset = v; break; }
    case 0xe6: gpu.mascara = gpu.pacote[0] & 3u; break;
    default: break;                     /* comando que o jogo não usa */
    }
}

static uint32_t tamanho_pacote(uint32_t op)
{
    if (op == 0x02u || (op >= 0xa0u && op <= 0xdfu)) return 3;
    if (op >= 0x80u && op <= 0x9fu) return 4;
    if (op >= 0x20u && op <= 0x3fu) {
        uint32_t vertices = (op & 8u) ? 4u : 3u;
        return 1u + vertices * (1u + !!(op & 4u)) +
               ((op & 16u) ? vertices - 1u : 0u);
    }
    if (op >= 0x40u && op <= 0x5fu)
        return (op & 16u) ? 4u : 3u;
    if (op >= 0x60u && op <= 0x7fu)
        return 2u + !!(op & 4u) + ((op & 0x18u) == 0u);
    return 1;
}

void ps2_gpu_reset(void)
{
    memset(&gpu, 0, sizeof(gpu));
    memset(vram, 0, sizeof(vram));
    memset(sombra_ok, 0xFF, sizeof(sombra_ok));     /* sombra e GS começam zerados */
    memset(escrita_vb, 0, sizeof(escrita_vb));
    vb_contador = 0;
    area_velha = 0;
    gpu.display_off = 1;
}


int g_ps2_gpu_pk = 1;   /* V29: caminho direto dos polígonos (0 = antigo) */

void ps2_gpu_gp0(uint32_t palavra)
{
    if (gpu.transferencia == 1) {
        transferencia_escrever((uint16_t)palavra);
        if (gpu.transferencia == 1)
            transferencia_escrever((uint16_t)(palavra >> 16));
        return;
    }
    if (gpu.polilinha) {
        if (!gpu.linha_aguarda_pos &&
            (palavra & 0xf000f000u) == 0x50005000u) {
            gpu.polilinha = 0;
            return;
        }
        if ((gpu.linha_op & 16u) && !gpu.linha_aguarda_pos) {
            gpu.linha_proxima_cor = palavra;
            gpu.linha_aguarda_pos = 1;
            return;
        }
        if (!(gpu.linha_op & 16u)) gpu.linha_proxima_cor = gpu.linha_cor;
        linha(vertice(gpu.linha_pos, gpu.linha_cor, 0),
              vertice(palavra, gpu.linha_proxima_cor, 0), gpu.linha_op);
        gpu.linha_pos = palavra;
        gpu.linha_cor = gpu.linha_proxima_cor;
        gpu.linha_aguarda_pos = 0;
        return;
    }
    if (gpu.recebido == 0)
        gpu.esperado = tamanho_pacote(palavra >> 24);
    gpu.pacote[gpu.recebido++] = palavra;
    if (gpu.recebido == gpu.esperado) {
        executar();
        gpu.recebido = 0;
    }
}

/* Vários comandos inteiros de uma vez (nó da lista de DMA): copia direto
 * para o pacote e executa, sem passar palavra por palavra. */
void ps2_gpu_gp0_bloco(const uint32_t *p, unsigned n)
{
    unsigned i = 0;
    while (i < n) {
        if (!gpu.transferencia && !gpu.polilinha && gpu.recebido == 0) {
            uint32_t tam = tamanho_pacote(p[i] >> 24);
            if (tam <= n - i) {
#if defined(_EE) && !defined(PS2_DEBUG_GPU)
                {   /* V29: polígono direto do pacote para a fila do GS */
                    uint32_t op = p[i] >> 24;
                    if (op >= 0x20u && op <= 0x3fu && GS_ATIVO && g_ps2_gpu_pk && !sem_desenho) {
                        const uint32_t *pk = &p[i];
                        uint32_t clut = 0;
                        if (op & 4u) {
                            clut = pk[2] >> 16;
                            gpu.modo = (gpu.modo & ~0x9ffu) | ((pk[(op & 16u) ? 5u : 4u] >> 16) & 0x9ffu);
                        }
                        gsr_poligono_pk(estado_gs(), pk, op, clut, sinal11(gpu.offset), sinal11(gpu.offset >> 11));
                        i += tam;
                        continue;
                    }
                }
#endif
                memcpy(gpu.pacote, &p[i], tam * 4u);
                executar();
                i += tam;
                continue;
            }
        }
        ps2_gpu_gp0(p[i++]);
    }
}

uint32_t ps2_gpu_read(void)
{
    uint32_t valor;
    if (gpu.transferencia != 2) return gpu.leitura;
    valor = transferencia_ler();
    if (gpu.transferencia == 2) valor |= (uint32_t)transferencia_ler() << 16;
    gpu.leitura = valor;
    return valor;
}

void ps2_gpu_gp1(uint32_t palavra)
{
    switch (palavra >> 24) {
    case 0x00:
        /* O reset da GPU não apaga a VRAM. */
        memset(&gpu, 0, sizeof(gpu));
        gpu.display_off = 1;
        gpu.display_h = 0xC00200u; gpu.display_v = 0x040010u;   /* 0.70.0: 256 x 240, como o PS1 depois do reset */
        area_velha = 0;                                         /* a área de desenho mudou */
        g_ps2_vram_geracao++;
        break;
    case 0x01: gpu.recebido = 0; gpu.transferencia = 0; gpu.polilinha = 0; break;
    case 0x03: gpu.display_off = palavra & 1u; break;
    case 0x04: gpu.dma_direction = palavra & 3u; break;
    case 0x05: {
        unsigned nx = palavra & 1023u, ny = (palavra >> 10) & 511u;
        if (nx != gpu.display_x || ny != gpu.display_y) {       /* 0.55.0: ver ps2_gpu_trocas (gpu.h) */
            /* fraca: os testes no PC que ligam a GPU sem o io.c ficam sem o relógio */
            extern uint32_t ps2_ps1_cycles(void) __attribute__((weak));
            ps2_gpu_trocas++; ps2_gpu_troca_t = ps2_ps1_cycles ? ps2_ps1_cycles() : 0u;
        }
        gpu.display_x = nx; gpu.display_y = ny;
        break;
    }
    case 0x06: gpu.display_h = palavra & 0xffffffu; break;
    case 0x07: gpu.display_v = palavra & 0xfffffu; break;
    case 0x08: gpu.display_mode = palavra & 0xffu; break;
    case 0x10:
        switch (palavra & 15u) {
        case 2: gpu.leitura = gpu.janela; break;
        case 3: gpu.leitura = gpu.area_ini; break;
        case 4: gpu.leitura = gpu.area_fim; break;
        case 5: gpu.leitura = gpu.offset; break;
        case 7: gpu.leitura = 2; break;
        default: break;
        }
        break;
    default: break;
    }
}

/* Campo atual (par/ímpar) do vídeo entrelaçado: alterna a cada VBlank.
 * A VSync() da libetc espera o bit 31 do GPUSTAT mudar no modo 480i. */
static uint32_t campo_impar;

void ps2_gpu_vblank(void)
{
    campo_impar ^= 1u;
    vb_contador++;                      /* V50: carimbo das escritas (envelhecer) */
}

uint32_t ps2_gpu_status(void)
{
    uint32_t modo = gpu.display_mode;
    uint32_t status = (gpu.modo & 0x7ffu) |
        ((gpu.mascara & 3u) << 11) |
        ((modo & 0x40u) << 10) |
        ((modo & 0x80u) << 7) |
        ((modo & 3u) << 17) |
        ((modo & 0x3cu) << 17) |
        (gpu.display_off << 23) |
        0x1c000000u | (gpu.dma_direction << 29);
    if (gpu.dma_direction != 0) status |= 1u << 25;
    /* bit 31: linha par/ímpar. Entrelaçado: campo atual; senão alterna a
     * cada leitura (simula as linhas passando). bit 13: igual ao campo. */
    if (modo & 0x20u) {
        status |= campo_impar << 31;
        status |= campo_impar << 13;
    } else {
        static uint32_t linha;
        linha ^= 1u;
        status |= linha << 31;
    }
    return status;
}

const uint16_t *ps2_gpu_vram(void) { return vram; }

/* 0.55.0: quantas vezes o jogo trocou o quadro exibido (GP1 05h com outro endereço) e o relógio do PS1
 * (ps2_ps1_cycles, 33.868.800 por segundo) da última troca. O port mede a cadência dos quadros por aqui: a
 * hora é a da troca, não a de quando ele olhou. */
uint32_t ps2_gpu_trocas, ps2_gpu_troca_t;

Ps2GpuDisplay ps2_gpu_display(void)
{
    static const unsigned larguras[4] = {256, 320, 512, 640};
    static const unsigned divisoes[4] = {10, 8, 5, 4};
    unsigned modo = gpu.display_mode & 3u;
    unsigned largura = (gpu.display_mode & 0x40u) ? 368u : larguras[modo];
    unsigned div = (gpu.display_mode & 0x40u) ? 7u : divisoes[modo];
    unsigned hi = gpu.display_h & 0xfffu, hf = (gpu.display_h >> 12) & 0xfffu;
    unsigned vi = gpu.display_v & 0x3ffu, vf = (gpu.display_v >> 10) & 0x3ffu;
    unsigned h = vf > vi ? vf - vi : 0;
    unsigned w = hf > hi ? (hf - hi) / div : 0;
    Ps2GpuDisplay d;
    if ((gpu.display_mode & 0x24u) == 0x24u) h *= 2;
    if (w > largura) w = largura;
    if (h > 512) h = 512;
    d.x = gpu.display_x; d.y = gpu.display_y;
    d.largura = w; d.altura = h;
    d.ativo = !gpu.display_off && w && h;
    d.cor24 = !!(gpu.display_mode & 0x10u);
    return d;
}
