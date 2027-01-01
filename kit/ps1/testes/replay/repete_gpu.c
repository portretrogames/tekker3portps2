/* repete_gpu.c — redesenha uma gravação .rgp e guarda a VRAM no fim de cada quadro (ver README.md).
 *   no EE: gpu.c + comum/gs_render.c, o desenho de verdade do PS2 (host:GRAVACAO.RGP -> host:SAIDA.BIN), e depois
 *          PASSADAS vezes só para medir: ciclos da CPU por quadro e até o GS acabar;
 *   no PC: gpu.c com o desenho em software (repete_pc GRAVACAO SAIDA). */
#include "gpu.h"
#include "formato.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _EE
#include <kernel.h>
#include "tela_gs.h"
#include "gs_render.h"
#include "quente.h"
/* o cache de dados como no port (ver quente.h): os dados quentes num bloco de 4 KB, que o linkfile põe primeiro porque
 * este arquivo é o primeiro da linha de compilação, e a pilha em 8 posições. Sem isto, duas compilações do MESMO
 * desenho mediram 3,4 e 4,5 ms por quadro no PS2 real. */
uint8_t g_ps2_quente[4096] __attribute__((aligned(4096), section(".bss.quente")));
#ifndef PILHAS
#define PILHAS 8u
#endif
#ifndef PASSADAS
#define PASSADAS 5
#endif
#define MAX_QUADROS 64
static uint32_t t_cpu[MAX_QUADROS], t_tudo[MAX_QUADROS];
static inline uint32_t ciclos(void) { uint32_t c; __asm__ volatile("mfc0 %0, $9" : "=r"(c)); return c; }
static uint16_t faixa[1024 * 64] __attribute__((aligned(64)));
static void espera_gs(void) { gsr_ler_vram(0, 0, 64, 1, faixa); }   /* a leitura só sai depois do que está na fila */
#endif

#ifdef _EE
/* a leitura do GS em tamanhos com e sem resto de 128 bytes, contra a VRAM que acabou de subir */
static void testa_leitura(const uint8_t *g)
{
    static const uint16_t tam[] = { 64, 8, 16, 56, 72, 120, 200, 8 };
    const uint16_t *certo = (const uint16_t *)(g + sizeof(RgpCabecalho)) + 100u * 1024u + 64u;
    unsigned i;
    for (i = 0; i < sizeof(tam) / sizeof(tam[0]); i++) {
        int leu;
        memset(faixa, 0xA5, 512);
        leu = gsr_ler_vram(64, 100, tam[i], 1, faixa);
        printf("REPETE: leitura de %u pontos: %s\n", tam[i], !leu ? "ERRO travou" :
               memcmp(faixa, certo, tam[i] * 2u) ? "ERRO dados" : faixa[tam[i]] != 0xA5A5u ? "ERRO passou do fim" : "ok");
    }
}
#endif

static void estado_inicial(const uint8_t *g)
{
    const RgpCabecalho *c = (const RgpCabecalho *)g;
    const uint8_t *vram_gs = g + sizeof(*c), *sombra = vram_gs + RGP_VRAM, *mapa = sombra + RGP_VRAM;
    unsigned i;
    ps2_gpu_gp1(0);
    ps2_gpu_gp0(0xE6000000u);
    ps2_gpu_gp0(0xA0000000u); ps2_gpu_gp0(0); ps2_gpu_gp0(512u << 16 | 1024u);
    ps2_gpu_gp0_imagem(vram_gs, RGP_VRAM / 4u);
#ifdef _EE
    espera_gs();
    /* só no EE: a sombra e o mapa como estavam (no PC a VRAM é uma só) */
    memcpy((void *)(uintptr_t)ps2_gpu_vram(), sombra, RGP_VRAM);
    memcpy((void *)(uintptr_t)ps2_gpu_sombra_ok(), mapa, RGP_MAPA);
#else
    (void)mapa;
#endif
    for (i = 0; i < 6u; i++) if (c->gp1[i]) ps2_gpu_gp1(c->gp1[i]);
    ps2_gpu_gp0(0xE1000000u | (c->status & 0x7FFu));
    ps2_gpu_gp0(0xE2000000u | c->janela);
    ps2_gpu_gp0(0xE3000000u | c->area_ini);
    ps2_gpu_gp0(0xE4000000u | c->area_fim);
    ps2_gpu_gp0(0xE5000000u | c->offset);
    ps2_gpu_gp0(0xE6000000u | ((c->status >> 11) & 3u));
}

/* repete até o fim do quadro; NULL no fim da gravação */
static const uint32_t *um_quadro(const uint32_t *p, const uint32_t *fim)
{
    while (p < fim) {
        unsigned op = *p >> 28, n = *p & 0x0FFFFFFFu, i;
        p++;
        if (op == RGP_QUADRO) return p;
        if (op == RGP_LEITURA) { for (i = 0; i < n; i++) (void)ps2_gpu_read(); continue; }
        if (n > (unsigned)(fim - p)) break;
        if (op == RGP_GP0) for (i = 0; i < n; i++) ps2_gpu_gp0(p[i]);
        else if (op == RGP_BLOCO) ps2_gpu_gp0_bloco(p, n);
        else if (op == RGP_IMAGEM) {
            i = ps2_gpu_gp0_imagem(p, n);
            if (i != n) printf("REPETE: imagem usou %u de %u palavras\n", i, n);
        } else if (op == RGP_GP1) for (i = 0; i < n; i++) ps2_gpu_gp1(p[i]);
        else { printf("REPETE: ERRO registro %u desconhecido\n", op); return NULL; }
        p += n;
    }
    return NULL;
}

static int guarda(FILE *f, unsigned q)
{
    Ps2GpuDisplay d = ps2_gpu_display();
    RgpImagem im = { q, d.x, d.y, d.largura, d.altura, { 0, 0, 0 } };
    int ok = fwrite(&im, sizeof(im), 1, f) == 1;
#ifdef _EE
    unsigned y;
    for (y = 0; y < 512u; y += 64u) {
        int leu = gsr_ler_vram(0, y, 1024u, 64u, faixa);
        if (!leu) {                     /* de novo: o log diz se o GS voltou */
            leu = gsr_ler_vram(0, y, 1024u, 64u, faixa);
            printf("REPETE: quadro %u, linha %u: a 1a leitura travou, a 2a %s\n", q, y, leu ? "saiu" : "tambem");
        }
        ok &= leu && fwrite(faixa, sizeof(faixa), 1, f) == 1;
    }
    gsr_exibir_em(tela_gs_buffer(0), TELA_GS_LARGURA / 64u, GS_PSM_CT16, 0, TELA_GS_LARGURA, d.altura * 2u,
                  d.x, d.y, d.largura, d.altura);
    gsr_flush();
#else
    ok &= fwrite(ps2_gpu_vram(), RGP_VRAM, 1, f) == 1;
#endif
    return ok;
}

#ifdef _EE
/* PASSADAS vezes com a pilha numa posição; devolve a média, em us, do menor tempo de CPU de cada quadro */
static unsigned __attribute__((noinline)) mede(const uint8_t *g, const uint32_t *ini, const uint32_t *fim, unsigned n,
                                               unsigned pilha, int primeira)
{
    uint32_t menor[MAX_QUADROS], soma = 0;
    unsigned v, i;
    PS2_PILHA_EM(pilha);
    for (v = 0; v < PASSADAS; v++) {
        const uint32_t *p = ini;
        estado_inicial(g);
        espera_gs();
        for (i = 0; i < n && p; i++) {
            uint32_t t0 = ciclos(), t1, t2;
            p = um_quadro(p, fim);
            gsr_flush();
            t1 = ciclos();
            espera_gs();
            t2 = ciclos();
            /* a menor das passadas: sem a interrupção que caiu no meio */
            if (!v || t1 - t0 < menor[i]) menor[i] = t1 - t0;
            if ((primeira && !v) || t1 - t0 < t_cpu[i]) t_cpu[i] = t1 - t0;
            if ((primeira && !v) || t2 - t0 < t_tudo[i]) t_tudo[i] = t2 - t0;
        }
    }
    for (i = 0; i < n; i++) soma += menor[i] / 295u;
    return n ? soma / n : 0;
}
#endif

int main(int argc, char **argv)
{
    const char *entrada = "host:GRAVACAO.RGP", *saida = "host:SAIDA.BIN";
    uint8_t *g;
    const uint32_t *p, *ini, *fim;
    unsigned q = 0;
    long tam;
    int ok = 1;
    FILE *f;
#ifdef _EE
    static const TelaGsJeito jeito = { GS_PSM_CT16, 480u, 1 };      /* o mesmo do video_gs.c */
    (void)argc; (void)argv;
#else
    if (argc != 3) { fprintf(stderr, "uso: repete_pc GRAVACAO SAIDA\n"); return 2; }
    entrada = argv[1]; saida = argv[2];
#endif
    f = fopen(entrada, "rb");
    if (!f) { printf("REPETE: ERRO sem %s\n", entrada); goto fora; }
    fseek(f, 0, SEEK_END); tam = ftell(f); fseek(f, 0, SEEK_SET);
    g = tam > (long)(sizeof(RgpCabecalho) + 2u * RGP_VRAM + RGP_MAPA) ? malloc((size_t)tam) : NULL;
    if (!g || fread(g, 1, (size_t)tam, f) != (size_t)tam || ((RgpCabecalho *)g)->magico != RGP_MAGICO) {
        printf("REPETE: ERRO gravacao ruim (%ld bytes)\n", tam); goto fora;
    }
    fclose(f);
    ini = (const uint32_t *)(g + sizeof(RgpCabecalho) + 2u * RGP_VRAM + RGP_MAPA);
    fim = (const uint32_t *)(g + (tam & ~3l));
    ps2_gpu_reset();
#ifdef _EE
    if (!tela_gs_base(NULL) || !tela_gs_abrir(&jeito, TELA_GS_480I, 0) || !tela_gs_iniciar_desenho(ps2_gpu_vram(), 1)) {
        printf("REPETE: ERRO sem o desenho do GS\n"); goto fora;
    }
#endif
    f = fopen(saida, "wb");
    if (!f) { printf("REPETE: ERRO nao abriu %s\n", saida); goto fora; }
    estado_inicial(g);
    for (p = ini; ok && (p = um_quadro(p, fim)) != NULL; q++) {
        ok &= guarda(f, q);
#ifdef _EE
        printf("REPETE: quadro %u guardado\n", q);
#endif
    }
    ok &= fclose(f) == 0;
    printf("REPETE: quadros=%u gravacao=%s\n", q, ok ? "ok" : "ERRO");
#ifdef _EE
    {
        unsigned v, i, n = q > MAX_QUADROS ? MAX_QUADROS : q;
        for (v = 0; v < PILHAS; v++) printf("REPETE: pilha=%u media_cpu_us=%u\n", v * 512u, mede(g, ini, fim, n, v * 512u, !v));
        for (i = 0; i < n; i++)
            printf("REPETE: tempo quadro=%u cpu_us=%u total_us=%u\n", i, (unsigned)(t_cpu[i] / 295u),
                   (unsigned)(t_tudo[i] / 295u));
    }
    estado_inicial(g);
    testa_leitura(g);
#endif
fora:
    printf("REPETE: FIM\n");
#ifdef _EE
    fflush(stdout);
    SleepThread();
#endif
    return !ok || !q;
}
