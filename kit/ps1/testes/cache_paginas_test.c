/* cache_paginas_test.c — comum/cache_paginas.h (kit 0.51.0) contra uma memória do GS imitada: a página pedida está
 * sempre onde o cache diz, inteira, e nunca passa do fim; e o caso do Crash 2 cabe onde antes não cabia. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../comum/cache_paginas.h"

#define MAX 80u
static MeiaFatia m[MAX];
static uint8_t onde[64];
static uint32_t gs[MAX], relogio;      /* o que está escrito em cada meia: chave, e a metade no bit 31 */
static unsigned envios;

static void zerar(void)
{
    cp_limpar(m, 0, MAX); memset(gs, 0xEE, sizeof gs); memset(onde, 0, sizeof onde);
    relogio = 0; envios = 0;
}
static unsigned pedir(unsigned meias, uint32_t ch)
{
    int i = cp_procurar(m, meias, onde, ch);
    if (i < 0) {
        i = (int)cp_reservar(m, meias, onde, ch);
        gs[i] = ch;
        if (cp_prof(ch)) { assert(!(i & 1)); gs[i + 1] = ch | 0x80000000u; }
        envios++;
    }
    m[i].uso = ++relogio;
    assert((unsigned)i + (unsigned)cp_prof(ch) < meias);
    assert(gs[i] == ch && (!cp_prof(ch) || gs[i + 1] == (ch | 0x80000000u)));
    return (unsigned)i;
}

int main(void)
{
    static const unsigned tam[] = { 16, 18, 24, 34, 60, 80 };
    uint32_t s = 12345u;
    unsigned t, n, k, a, b;
    for (t = 0; t < sizeof tam / sizeof tam[0]; t++) {
        unsigned meias = tam[t];
        zerar();
        for (n = 0; n < 400000u; n++) {
            uint32_t ch;
            s = s * 1103515245u + 12345u;
            ch = (s >> 16) & 63u;
            if (((s >> 24) & 7u) == 0u) ch |= (1u + ((s >> 10) & 1u)) << 6;     /* bancos 1 e 2 */
            pedir(meias, ch);
            if (n % 50000u == 49999u) cp_limpar(m, 0, meias);                   /* recomeço (gsr_init, largo) */
            if (n % 997u == 0u)                                                 /* tudo coerente */
                for (a = 0; a < meias; a++) {
                    if (m[a].chave == CP_PAR) assert((a & 1u) && cp_prof(m[a - 1u].chave) && m[a - 1u].chave < CP_PAR);
                    if (m[a].chave >= CP_PAR) continue;
                    if (cp_prof(m[a].chave)) assert(!(a & 1u) && m[a + 1u].chave == CP_PAR);
                    for (b = a + 1u; b < meias; b++) assert(m[b].chave != m[a].chave);
                }
        }
    }
    /* Crash 2: 14 páginas de 4 bits e 10 de 8 bits por quadro = 34 meias; antes eram 24 fatias de 64 KB */
    zerar();
    for (n = 0; n < 100u; n++) {
        for (k = 0; k < 14u; k++) pedir(34u, cp_chave((int)k * 64, 256, 0, 0));
        for (k = 0; k < 10u; k++) pedir(34u, cp_chave((int)k * 64, 256, 1, 0));
    }
    printf("cache_paginas: OK (Crash 2 em 17 fatias: %u envios em 100 quadros)\n", envios);
    assert(envios <= 30u);
    return 0;
}
