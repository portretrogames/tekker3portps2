/* mdec_kit.c — roda no kit/ps1/mdec.c os mesmos pedidos dos testes mdec/ do ps1-tests (JaCzekanski, MIT) e grava
 * a saída para comparar com o que um PS1 DE VERDADE deu (psx.log / vram*.png; compara_mdec.py faz a conta).
 * kit 0.18.0, 04/12/2026.
 *
 * uso: mdec_kit <ps1-tests> <pasta de saída>
 *   grava 4bit.bin (32 bytes), 8bit.bin (64 bytes) e frame15.vram / frame24.vram (VRAM 1024x512 de 16 bits,
 *   montada como o teste monta: faixas de 16 pixels; no 15 bits com a troca de blocos do mdec_readDecoded)
 * compilar (preparar.sh faz): gcc -std=gnu11 -D_DEFAULT_SOURCE -I<kit>/ps1 -I<runtime do port> mdec.c ram.c codigo.c */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mdec.h"

void ps2_dma_mdec_saida_pronta(uint32_t palavras) { (void)palavras; }

static uint8_t *ler(const char *base, const char *nome, long *n)
{
    char c[1024]; snprintf(c, sizeof c, "%s/%s", base, nome);
    FILE *f = fopen(c, "rb");
    if (!f) { perror(c); exit(2); }
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)*n + 4);
    if (fread(b, 1, (size_t)*n, f) != (size_t)*n) { perror(c); exit(2); }
    fclose(f);
    return b;
}
static void gravar(const char *pasta, const char *nome, const void *b, size_t n)
{
    char c[1024]; snprintf(c, sizeof c, "%s/%s", pasta, nome);
    FILE *f = fopen(c, "wb");
    if (!f || fwrite(b, 1, n, f) != n) { perror(c); exit(2); }
    fclose(f);
}

static void tabelas(const char *ref)
{
    long n;
    uint8_t *q = ler(ref, "common/mdec/quant.bin", &n);     /* as mesmas tabelas do mdec.cpp do teste */
    if (n < 128) { fprintf(stderr, "quant.bin curto (%ld bytes)\n", n); exit(2); }
    uint8_t *d = ler(ref, "common/mdec/idct.bin", &n);
    if (n < 128) { fprintf(stderr, "idct.bin curto (%ld bytes)\n", n); exit(2); }
    ps2_mdec_write_control(1u << 31);                        /* mdec_reset */
    ps2_mdec_write_data((2u << 29) | 1u);                    /* mdec_quantTable(quant, color = true) */
    for (int i = 0; i < 32; i++) ps2_mdec_write_data((uint32_t)q[i*4] | q[i*4+1] << 8 | q[i*4+2] << 16 | (uint32_t)q[i*4+3] << 24);
    ps2_mdec_write_data(3u << 29);                           /* mdec_idctTable */
    for (int i = 0; i < 32; i++) ps2_mdec_write_data((uint32_t)d[i*4] | d[i*4+1] << 8 | d[i*4+2] << 16 | (uint32_t)d[i*4+3] << 24);
    ps2_mdec_write_control((1u << 30) | (1u << 29));         /* mdec_enableDma */
    free(q); free(d);
}
static void decodificar(const uint8_t *b, long bytes, unsigned prof)
{
    uint32_t palavras = (uint32_t)bytes / 4u;
    ps2_mdec_write_data((1u << 29) | (prof << 27) | (palavras & 0xFFFFu));   /* sem sinal, sem bit 15 */
    for (uint32_t i = 0; i < palavras; i++)
        ps2_mdec_write_data((uint32_t)b[i*4] | b[i*4+1] << 8 | b[i*4+2] << 16 | (uint32_t)b[i*4+3] << 24);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "uso: %s <ps1-tests> <saida>\n", argv[0]); return 2; }
    const char *ref = argv[1], *sai = argv[2];
    long n;
    /* 4bit e 8bit: um bloco 8x8 (heart.mdec), lido inteiro */
    for (unsigned prof = 0; prof <= 1; prof++) {
        uint8_t *h = ler(ref, prof ? "mdec/8bit/heart.mdec" : "mdec/4bit/heart.mdec", &n);
        tabelas(ref);
        decodificar(h, n, prof);
        uint32_t o[16];
        unsigned palavras = prof ? 16u : 8u;
        for (unsigned i = 0; i < palavras; i++) o[i] = ps2_mdec_read_data();
        gravar(sai, prof ? "8bit.bin" : "4bit.bin", o, palavras * 4u);
        free(h);
    }
    /* frame: 320x240 (sunset.mdec), 20 faixas de 16x240 lidas uma a uma e postas na VRAM em x = c * largura */
    static uint16_t vram[512][1024];
    static uint32_t bruto[320 * 240 / 2]; unsigned nbruto = 0;   /* a saída do MDEC na ordem em que sai (15 bits) */
    for (int prof24 = 0; prof24 <= 1; prof24++) {
        uint8_t *fr = ler(ref, "mdec/frame/sunset.mdec", &n);
        memset(vram, 0, sizeof vram);
        tabelas(ref);
        decodificar(fr, n, prof24 ? 2u : 3u);
        const int bpp = prof24 ? 3 : 2, larg = prof24 ? 24 : 16;
        static uint16_t faixa[16 * 240 * 2];
        for (int c = 0; c < 320 / 16; c++) {
            unsigned palavras = 16u * 240u * (unsigned)bpp / 4u;
            if (!prof24) {
                /* Como o teste com USE_MDECOUT_DMA (o caminho dos jogos: DMA1): o macrobloco sai 16x16, linha a
                 * linha, e vai direto para a VRAM. (Pela porta de dados o console entrega em blocos 8x8 e o
                 * mdec_readDecoded do teste reordena; o kit entrega igual ao DMA nos dois caminhos.) */
                for (unsigned i = 0; i < palavras; i++) {
                    uint32_t d = ps2_mdec_read_data();
                    bruto[nbruto++] = d;
                    faixa[2*i] = (uint16_t)d; faixa[2*i+1] = (uint16_t)(d >> 16);
                }
            } else {
                for (unsigned i = 0; i < palavras; i++) { uint32_t d = ps2_mdec_read_data(); faixa[2*i] = (uint16_t)d; faixa[2*i+1] = (uint16_t)(d >> 16); }
            }
            for (int y = 0; y < 240; y++) for (int x = 0; x < larg; x++) vram[y][c * larg + x] = faixa[y * larg + x];
        }
        gravar(sai, prof24 ? "frame24.vram" : "frame15.vram", vram, sizeof vram);
        if (!prof24) gravar(sai, "frame15.saida", bruto, nbruto * 4u);
        free(fr);
    }
    printf("mdec_kit: saídas em %s\n", sai);
    return 0;
}
