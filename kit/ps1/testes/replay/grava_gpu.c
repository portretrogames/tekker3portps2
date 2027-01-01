/* grava_gpu.c — grava os comandos da GPU que o jogo manda, para redesenhar fora dele (ver README.md).
 *
 * Entra só num ELF de teste, sem mudar o kit: o linker troca as chamadas (--wrap, ver RGP_WRAP no README).
 * Lê host:GRAVA.TXT, uma gravação por linha: "segundo quadros" (ex.: "75 8"). Sai host:gpu0.rgp, gpu1.rgp...
 * O segundo é contado nos VBlanks do jogo. Um quadro = o que foi desenhado entre dois
 * VBlanks do jogo; VBlank sem desenho não conta. (Não serve a troca do quadro exibido, GP1 05h: na luta o Tekken 3
 * usa um buffer só, em 480 linhas, e nunca troca.) */
#include "gpu.h"
#include "gs_render.h"
#include "formato.h"
#include <stdio.h>
#include <string.h>

void __real_ps2_gpu_gp0(uint32_t p);
void __real_ps2_gpu_gp0_bloco(const uint32_t *p, unsigned n);
unsigned __real_ps2_gpu_gp0_imagem(const void *p, unsigned n);
void __real_ps2_gpu_gp1(uint32_t p);
uint32_t __real_ps2_gpu_read(void);
void __real_ps2_gpu_vblank(void);

#define BUF 65536u
static uint32_t buf[BUF], usado, ultimo_gp0 = ~0u;
static uint32_t gp1[6], vblanks;
static struct { unsigned seg, quadros; } pedido[16];
static unsigned n_pedidos, atual, faltam;
static int lido, desenhou;
static FILE *arq;

static void descarrega(void)
{
    if (usado && fwrite(buf, 4, usado, arq) != usado) printf("GRAVA: erro ao gravar\n");
    usado = 0;
    ultimo_gp0 = ~0u;
}

static void registro(unsigned op, const void *p, unsigned n, unsigned dados)
{
    if (usado + 1u + dados > BUF) descarrega();
    if (1u + dados > BUF) {             /* imagem maior que o buffer: direto para o arquivo */
        uint32_t c = (uint32_t)op << 28 | n;
        fwrite(&c, 4, 1, arq);
        fwrite(p, 4, dados, arq);
        return;
    }
    buf[usado++] = (uint32_t)op << 28 | n;
    if (dados) memcpy(&buf[usado], p, dados * 4u);
    usado += dados;
    ultimo_gp0 = ~0u;
}

static void comeca(void)
{
    static uint16_t faixa[1024 * 64] __attribute__((aligned(64)));
    RgpCabecalho c;
    char nome[32];
    unsigned y;
    snprintf(nome, sizeof(nome), "host:gpu%u.rgp", atual);
    arq = fopen(nome, "wb");
    if (!arq) { printf("GRAVA: nao abriu %s\n", nome); atual = n_pedidos; return; }
    memset(&c, 0, sizeof(c));
    c.magico = RGP_MAGICO;
    __real_ps2_gpu_gp1(0x10000002u); c.janela = __real_ps2_gpu_read();
    __real_ps2_gpu_gp1(0x10000003u); c.area_ini = __real_ps2_gpu_read();
    __real_ps2_gpu_gp1(0x10000004u); c.area_fim = __real_ps2_gpu_read();
    __real_ps2_gpu_gp1(0x10000005u); c.offset = __real_ps2_gpu_read();
    c.status = ps2_gpu_status();
    memcpy(c.gp1, gp1, sizeof(gp1));
    c.vblank = vblanks;
    fwrite(&c, sizeof(c), 1, arq);
    for (y = 0; y < 512u; y += 64u) {
        if (!gsr_ler_vram(0, y, 1024u, 64u, faixa)) printf("GRAVA: leitura do GS falhou\n");
        fwrite(faixa, sizeof(faixa), 1, arq);
    }
    fwrite(ps2_gpu_vram(), RGP_VRAM, 1, arq);
    fwrite(ps2_gpu_sombra_ok(), RGP_MAPA, 1, arq);
    faltam = pedido[atual].quadros;
    desenhou = 0;
    printf("GRAVA: %s comecou no segundo %u\n", nome, (unsigned)(vblanks / 60u));
}

static void fim_de_quadro(void)
{
    if (!lido) {
        char l[80];
        FILE *f = fopen("host:GRAVA.TXT", "r");
        lido = 1;
        while (f && n_pedidos < 16u && fgets(l, sizeof(l), f))
            if (sscanf(l, "%u %u", &pedido[n_pedidos].seg, &pedido[n_pedidos].quadros) == 2) n_pedidos++;
        if (f) fclose(f);
        printf("GRAVA: %u gravacoes pedidas\n", n_pedidos);
    }
    if (arq) {
        if (!desenhou) return;
        desenhou = 0;
        registro(RGP_QUADRO, NULL, 0, 0);
        descarrega();
        if (--faltam == 0) {
            fclose(arq); arq = NULL;
            printf("GRAVA: gpu%u.rgp pronta\n", atual++);
            if (atual == n_pedidos) printf("GRAVA: FIM\n");
        }
    } else if (atual < n_pedidos && vblanks >= pedido[atual].seg * 60u)
        comeca();
}

void __wrap_ps2_gpu_vblank(void) { vblanks++; __real_ps2_gpu_vblank(); fim_de_quadro(); }

void __wrap_ps2_gpu_gp0(uint32_t p)
{
    if (arq) {                          /* palavras soltas seguidas num registro só */
        if (ultimo_gp0 != ~0u && usado < BUF) { buf[ultimo_gp0]++; buf[usado++] = p; }
        else { registro(RGP_GP0, &p, 1, 1); ultimo_gp0 = usado - 2u; }
    }
    __real_ps2_gpu_gp0(p);
}

void __wrap_ps2_gpu_gp0_bloco(const uint32_t *p, unsigned n)
{
    if (arq) { registro(RGP_BLOCO, p, n, n); desenhou = 1; }
    __real_ps2_gpu_gp0_bloco(p, n);
}

unsigned __wrap_ps2_gpu_gp0_imagem(const void *p, unsigned n)
{
    unsigned k = __real_ps2_gpu_gp0_imagem(p, n);
    if (arq && k) registro(RGP_IMAGEM, p, k, k);
    return k;
}

uint32_t __wrap_ps2_gpu_read(void)
{
    if (arq) registro(RGP_LEITURA, NULL, 1, 0);
    return __real_ps2_gpu_read();
}

void __wrap_ps2_gpu_gp1(uint32_t p)
{
    unsigned r = (p >> 24) & 0x3Fu;
    if (arq) registro(RGP_GP1, &p, 1, 1);
    if (r == 0u) memset(gp1, 0, sizeof(gp1));
    if (r >= 3u && r <= 8u) gp1[r - 3u] = p;
    __real_ps2_gpu_gp1(p);
}
