/*
 * soma_codigo.h — soma de 64 bits do código do jogo que se espera achar na RAM.
 *
 * Antes de usar uma versão nativa de código que vem do disco (overlay, objeto GOOL), o port confere se a
 * RAM tem aquele código. Antes a comparação era com uma cópia das instruções dentro do ELF, ou seja, com
 * bytes do jogo no programa distribuído. Aqui fica no ELF só a soma, feita na compilação por
 * ferramentas/soma_codigo.py (as duas contas têm de ser iguais: testes/soma_codigo_test.c).
 *
 * São duas contas de 32 bits separadas, cada uma passando por TODAS as palavras. Em cada passo, tanto o
 * estado quanto a palavra entram de forma reversível (xor ou soma, vezes ímpar, xor com o próprio
 * deslocado), então trocar uma palavra só (1 bit, 1 byte ou os 4) muda SEMPRE as duas contas. Trocas em
 * várias palavras passam com chance de 1 em 2^64, aproximadamente. Não serve contra quem quer enganar de propósito (não é
 * criptografia); serve para "este é ou não é o código que foi traduzido".
 */
#ifndef PS2_SOMA_CODIGO_H
#define PS2_SOMA_CODIGO_H

#include <stdint.h>

static inline int ps2_soma_codigo_igual(const uint32_t *m, uint32_t n, uint32_t soma_a, uint32_t soma_b)
{
    uint32_t a = 0x9E3779B9u ^ n, b = 0x7F4A7C15u + n;
    while (n--) {
        uint32_t w = *m++;
        a = (a ^ w) * 0x85EBCA6Bu; a ^= a >> 15;
        b = (b + w) * 0xC2B2AE35u; b ^= b >> 13;
    }
    return a == soma_a && b == soma_b;
}

#endif
