"""soma_codigo_casos.py — trechos sorteados (sem nada de jogo) com a soma do ferramentas/soma_codigo.py, para o soma_codigo_test.c."""
import os, random, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'ferramentas'))
from soma_codigo import soma_codigo
random.seed(20261230)
casos = [[], [0], [0xFFFFFFFF], [0] * 7, [0xFFFFFFFF] * 7] + [[random.getrandbits(32) for _ in range(n)] for n in (1, 2, 3, 8, 64, 216, 1500)]
print('static const uint32_t palavras[] = {%s};' % ','.join('0x%08Xu' % w for c in casos for w in c))
print('static const struct { uint32_t n, a, b; } casos[] = {%s};' % ','.join('{%du,0x%08Xu,0x%08Xu}' % ((len(c),) + soma_codigo(c)) for c in casos))
