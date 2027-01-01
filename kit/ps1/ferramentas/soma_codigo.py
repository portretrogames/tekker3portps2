"""soma_codigo.py — a mesma soma de ../soma_codigo.h, feita na compilação a partir do disco do usuário."""
M32 = 0xFFFFFFFF


def soma_codigo(palavras):
    """palavras = lista de inteiros de 32 bits; devolve (soma_a, soma_b)"""
    n = len(palavras)
    a, b = 0x9E3779B9 ^ n, (0x7F4A7C15 + n) & M32
    for w in palavras:
        a = ((a ^ w) * 0x85EBCA6B) & M32
        a ^= a >> 15
        b = ((b + w) * 0xC2B2AE35) & M32
        b ^= b >> 13
    return a, b
