#!/usr/bin/env python3
"""confere_gerado.py — o que o C gerado pelo psxrecomp deixou de fora, e o que ele fez de dados (kit 0.68.0).

  confere_gerado.py EXE PASTA_DO_GERADO [--nativas tools/nativas.txt] [--ini H --fim H]      confere um port (só leitura, ~2 s)
  confere_gerado.py EXE [--ini H --fim H]                      só lista as funções do executável
  confere_gerado.py overlay.bin --base 800D9D58 --ini H --fim H        idem, num overlay

O que falta no gerado roda no interpretador do kit: funciona, mais devagar. Mostra:
  - função sem entrada no despacho e quem aponta para ela (sem ponteiro nem chamada: provável código sem uso);
  - endereço de código guardado numa tabela dos dados, sem entrada (tabela de funções ou de saltos);
  - quantas "funções" o gerador fez fora do trecho de código (dados lidos como código: só ocupam memória).
Tudo é candidato: ler o código no Ghidra antes de pôr em sementes.txt. E uma função que o gerador fez fora do trecho pode
ser usada por ponteiro: conferir uma a uma antes de cortar.

Só biblioteca padrão. A ideia de seguir o código em ordem, fechando a função no "jr ra" que nenhum desvio pula, vem do
splat/spimdisasm (MIT); código escrito do zero. Duas diferenças, medidas em 31/12/2026: o alcance dos desvios é zerado a
cada função, e desvio que passa do próximo começo conhecido é ignorado. Sem isso uma tabela de números no meio do código
cola todas as funções seguintes (no Tekken 3, a de 8004AF40).
"""
import argparse
import glob
import re
import struct
import sys

JR_RA = 0x03E00008


def desvio(w, pc):
    """destino de um desvio condicional (ou b), senão None"""
    op = w >> 26
    if op in (4, 5, 6, 7) or (op == 1 and (w >> 16 & 31) in (0, 1, 16, 17)):
        return pc + 4 + (((w & 0xFFFF) ^ 0x8000) - 0x8000) * 4
    return None


def alvo_jal(w):
    return 0x80000000 | (w & 0x3FFFFFF) << 2


def limites(W, base):
    """(ini, fim) do maior trecho com 'jr ra' a menos de 48 KB um do outro: é o código"""
    pos = [i for i, w in enumerate(W) if w == JR_RA]
    if not pos:
        sys.exit('confere_gerado: nenhum "jr ra" no arquivo; passe --ini e --fim se houver código')
    grupos = [[pos[0]]]
    for i in pos[1:]:
        if i - grupos[-1][-1] < 12288:
            grupos[-1].append(i)
        else:
            grupos.append([i])
    g = max(grupos, key=len)
    fim, a = base + 4 * g[-1] + 8, max(0, g[0] - 12288)
    alvos = [alvo_jal(w) for w in W[g[0]:g[-1]] if w >> 26 == 3]
    return min((t for t in alvos if base + 4 * a <= t < fim), default=base + 4 * a), fim


def achar(W, base, ini, fim, extra=()):
    """[(começo, fim)] das funções, na ordem"""
    k = lambda e: (e - base) // 4
    certos = {alvo_jal(w) for w in W[k(ini):k(fim)] if w >> 26 == 3} | set(extra)
    certos = sorted(t for t in certos if ini <= t < fim) + [fim]
    saida, pc, prox = [], ini, 0
    while pc < fim:
        while pc < fim and W[k(pc)] == 0 and pc not in certos[prox:prox + 1]:
            pc += 4
        if pc >= fim:
            break
        while certos[prox] <= pc:
            prox += 1
        teto, comeco, longe = certos[prox], pc, pc
        while pc < teto:
            w = W[k(pc)]
            d = desvio(w, pc)
            if d is not None and d < teto:
                longe = max(longe, d)
            pc += 4
            if w == JR_RA and longe < pc:
                pc = min(pc + 4, teto)
                break
        saida.append((comeco, pc))
    return saida


def ponteiros(W, base, ini, fim):
    """(montados, tabelas): {alvo: onde}. Montado com lui + addiu no código; tabela = 2 ou mais colados nos dados.
    Ponteiro solto nos dados entra nas tabelas só se for começo de função (ver main)."""
    montados, soltos, tabelas, alto = {}, {}, {}, {}
    bom = [ini <= w < fim and not w & 3 for w in W] + [False]
    for i, w in enumerate(W):
        e = base + 4 * i
        if not ini <= e < fim:
            if bom[i]:
                (tabelas if bom[i - 1] or bom[i + 1] else soltos).setdefault(w, e)
            continue
        op, rs, rt, im = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 0xFFFF
        if op == 15:
            alto[rt] = (im << 16, i)
        elif op == 9 and rs in alto and i - alto[rs][1] < 12:
            v = alto[rs][0] + (im ^ 0x8000) - 0x8000
            if ini <= v < fim and not v & 3:
                montados.setdefault(v, e)
    return montados, soltos, tabelas


def do_gerado(pasta):
    """(entradas do despacho, começos das funções geradas)"""
    d, r = glob.glob(glob.escape(pasta) + '/*_dispatch.c'), glob.glob(glob.escape(pasta) + '/*_full.ranges')
    if not d or not r:
        sys.exit('confere_gerado: %s não tem *_dispatch.c e *_full.ranges' % pasta)
    q = open(d[0], encoding='utf-8').read()
    k = q.find('k_psx_game_dispatch[] = {')
    if k < 0:
        sys.exit('confere_gerado: não achei a tabela k_psx_game_dispatch em %s' % d[0])
    desp = {int(x, 16) for x in re.findall(r'^\s*\{0x([0-9A-Fa-f]+)', q[k:q.index('};', k)], re.M)}
    return desp, [int(l.split()[1], 16) for l in open(r[0]) if l[0] == 'F']


def de_nativas(lista):
    """[(início, fim)] das rotinas e regiões do executável traduzidas pelo nativo.py (as de overlay, com mem:, não contam)"""
    linhas = [l.split('#')[0].split('>')[0] for l in open(lista, encoding='utf-8')]
    return [(int(i, 16), int(f, 16)) for l in linhas if 'mem:' not in l and not l.startswith(('O ', 'E '))
            for i, f in re.findall(r'\b([0-9A-Fa-f]{8}):([0-9A-Fa-f]{8})\b', l)]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    h = lambda s: int(s, 16)
    a.add_argument('arquivo')
    a.add_argument('gerado', nargs='?')
    a.add_argument('--nativas', help='lista do nativo.py (tools/nativas.txt): o que ela cobre não falta')
    a.add_argument('--base', type=h)
    a.add_argument('--ini', type=h)
    a.add_argument('--fim', type=h)
    a = a.parse_args()
    b, entrada = open(a.arquivo, 'rb').read(), []
    if b[:8] == b'PS-X EXE':
        pc, _, a.base, tam = struct.unpack_from('<4I', b, 16)
        entrada, b = [pc], b[0x800:0x800 + tam]
    elif a.base is None:
        sys.exit('confere_gerado: não é PS-X EXE; passe --base')
    W = struct.unpack('<%dI' % (len(b) // 4), b[:len(b) // 4 * 4])
    ini, fim = (a.ini, a.fim) if a.ini and a.fim else limites(W, a.base)
    ini, fim = a.ini or ini, a.fim or fim
    if not a.base <= ini < fim <= a.base + len(b):
        sys.exit('confere_gerado: trecho %08X a %08X fora do arquivo' % (ini, fim))
    fs = achar(W, a.base, ini, fim, entrada)
    montados, soltos, tabelas = ponteiros(W, a.base, ini, fim)
    chamadas = {alvo_jal(w) for w in W if w >> 26 == 3}
    quem = {**soltos, **tabelas, **montados}
    print('código %08X a %08X: %d funções' % (ini, fim, len(fs)))
    if not a.gerado:
        for c, z in fs:
            print('%08X %5X%s' % (c, z - c, '  ponteiro em %08X' % quem[c] if c in quem else ''))
        return
    desp, geradas = do_gerado(a.gerado)
    nativas = de_nativas(a.nativas) if a.nativas else []
    coberto = lambda e: e in desp or any(i <= e < f for i, f in nativas)
    faltam = [(c, z) for c, z in fs if not coberto(c)]
    usada = lambda c: c in quem or c in chamadas
    print('despacho do gerado: %d entradas; funções sem entrada: %d' % (len(desp), len(faltam)))
    for c, z in sorted(faltam, key=lambda f: (not usada(f[0]), f[0])):
        print('  %08X %5X  %s' % (c, z - c, 'ponteiro em %08X' % quem[c] if c in quem else
                                  'chamada por jal' if c in chamadas else 'ninguém aponta: provável código sem uso'))
    comecos = {c for c, _ in fs}
    resto = sorted(v for v in tabelas if not coberto(v) and v not in comecos)
    print('endereços de código em tabela dos dados, sem entrada: %d' % len(resto))
    for v in resto:
        print('  %08X         tabela em %08X' % (v, tabelas[v]))
    fora = sum(not ini <= x < fim for x in geradas)
    print('funções geradas: %d; fora do trecho de código: %d%s' % (len(geradas), fora,
          ' (dados lidos como código? ver text_size no game.toml)' if fora > len(geradas) // 10 else ''))


if __name__ == '__main__':
    main()
