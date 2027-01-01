/*
 * soma_codigo_test.c — a soma do C (soma_codigo.h) é a mesma do Python (ferramentas/soma_codigo.py) e recusa trocas.
 * Os trechos vêm do soma_codigo_casos.py (sorteados, nada de jogo): para cada um, aceita o original; recusa o tamanho
 * errado, cada bit trocado, cada par de palavras vizinhas trocado de lugar; e cada uma das duas contas é conferida.
 */
#include <stdio.h>
#include <string.h>
#include "soma_codigo.h"
#include "soma_codigo_casos.h"

int main(void)
{
    static uint32_t m[2048];
    const uint32_t *p = palavras;
    unsigned c, erros = 0, nc = sizeof(casos) / sizeof(casos[0]);
    unsigned long trocas = 0;
    for (c = 0; c < nc; c++) {
        uint32_t n = casos[c].n, a = casos[c].a, b = casos[c].b, i, k;
        memset(m, 0, sizeof(m));
        memcpy(m, p, n * 4u);
        p += n;
#define PEDE(cond, texto) do { if (!(cond)) { printf("caso %u: %s\n", c, texto); erros++; } } while (0)
        PEDE(ps2_soma_codigo_igual(m, n, a, b), "C e Python diferentes");
        PEDE(!ps2_soma_codigo_igual(m, n, a ^ 1u, b), "não olhou a primeira conta");
        PEDE(!ps2_soma_codigo_igual(m, n, a, b ^ 1u), "não olhou a segunda conta");
        PEDE(!ps2_soma_codigo_igual(m, n + 1u, a, b), "aceitou uma palavra a mais");
        if (n) PEDE(!ps2_soma_codigo_igual(m, n - 1u, a, b), "aceitou uma palavra a menos");
        for (i = 0; i < n; i++) {
            for (k = 0; k < 32u; k++) {
                m[i] ^= 1u << k;
                PEDE(!ps2_soma_codigo_igual(m, n, a, b), "aceitou um bit trocado");
                m[i] ^= 1u << k;
                trocas++;
            }
            if (i + 1u < n && m[i] != m[i + 1u]) {
                uint32_t t = m[i];
                m[i] = m[i + 1u]; m[i + 1u] = t;
                PEDE(!ps2_soma_codigo_igual(m, n, a, b), "aceitou duas palavras fora de ordem");
                t = m[i]; m[i] = m[i + 1u]; m[i + 1u] = t;
                trocas++;
            }
        }
    }
    printf("soma_codigo_test: %u trechos, %lu trocas recusadas, %u erro(s)\n", nc, trocas, erros);
    return erros ? 1 : 0;
}
