#!/usr/bin/env python3
"""
nativo_teste.py — confere no PC, com estados sorteados, cada rotina que o nativo.py traduz contra o código
original do jogo (kit 0.57.0). Ver ps1/testes/nativo_test.c.

Uso (na pasta do port):
  nativo_teste.py <executável PS-X EXE ou .bin> --inc <include do psxrecomp> [--saida build/tests]
                  [--casos 2000] [--semente 1] [--faltam] [--prova N] <lista.txt | inicio:fim> [...]

Os argumentos do fim são os mesmos do nativo.py. Sai com 0 se tudo for igual, 1 se alguma rotina diferir.
  --faltam   mostra as instruções que nenhum caso alcançou
  --prova N  põe N erros de propósito no C traduzido, um por vez, e conta quantos o teste acha: mede se o
             teste serve para aquelas rotinas (o que escapa costuma ser troca que não muda o resultado)
"""
import argparse
import random
import re
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))
import nativo  # noqa: E402

PS1 = AQUI.parent


def tabela(c, exe, codigos=''):
    """Lê do C gerado quais rotinas ele tem (comentários do nativo.py) e monta a tabela do teste.
    codigos = o arquivo do --codigos: o código original dos overlays, que o C gerado não tem mais."""
    vetores = {m.group(1): [int(x, 16) for x in re.findall(r'0x([0-9A-F]{8})u', m.group(2))]
               for m in re.finditer(r'static const uint32_t (\w+_cod)\[\d+\] = \{(.*?)\};', c + codigos, re.S)}
    saida = ['/* Gerado por nativo_teste.py a partir do jogo: NAO distribuir. */', '#include "nativo_test.h"']
    linhas = []

    def faixas(nome, fxs, vetor):
        itens = []
        for i, f in fxs:
            cod = vetores.get(vetor % i)
            if cod is None:
                rot = nativo.Rotina(exe, i, f)
                cod = [rot.word(a) for a in range(i, f + 4, 4)]
            saida.append('static const uint32_t %s_%08X[] = {%s};' % (nome, i, ','.join('0x%08Xu' % w for w in cod)))
            itens.append('{0x%08Xu,0x%08Xu,%s_%08X}' % (i, f, nome, i))
        saida.append('static const NtFaixa f_%s[] = {%s};' % (nome, ','.join(itens)))

    for m in re.finditer(r'/\* (ps2_nat_([0-9A-F]{8})): rotina folha 0x([0-9A-F]{8})-0x([0-9A-F]{8}) ', c):
        fx = [(int(m.group(3), 16), int(m.group(4), 16))]
        faixas('t_' + m.group(2), fx, 'ps2_ovl_%08X_cod')
        saida.append('extern void %s(CPUState *);' % m.group(1))
        linhas.append('{"%s",%s,f_t_%s,1,0,0},' % (m.group(2), m.group(1), m.group(2)))
    for m in re.finditer(r'/\* (ps2_reg_(\d+)): região (.*?) traduzida ', c):
        fx = [(int(a, 16), int(b, 16)) for a, b in re.findall(r'0x([0-9A-F]{8})-0x([0-9A-F]{8})', m.group(3))]
        nome = 'r_' + m.group(2)
        faixas(nome, fx, m.group(1) + '_%08X_cod')
        # entradas: todo endereço que a região aceita (o switch ou a tabela de rótulos do L_SALTO)
        corpo = c[m.end():c.index('\n}\n', m.end())]
        ent = sorted(set(int(e, 16) for e in re.findall(r'(?:goto|&&)\s?L_([0-9A-F]{8})', corpo[:corpo.index('\nL_', corpo.index('L_SALTO:') + 8)])))
        if ent:
            saida.append('static const uint32_t e_%s[] = {%s};' % (nome, ','.join('0x%08Xu' % e for e in ent)))
        linhas.append('{"regiao %s",0,f_%s,%d,%s,%d},' % (m.group(2), nome, len(fx), 'e_' + nome if ent else '0', len(ent)))
    saida.append('const NtRotina nt_rotinas[] = {%s {0,0,0,0,0,0}};' % '\n'.join(linhas))
    saida.append('const unsigned nt_n = %du;' % len(linhas))
    return '\n'.join(saida) + '\n', len(linhas)


TROCAS = [  # erros de propósito (--prova): (o que procurar, o que pôr)
    (r' \+ (?!0x0u)', ' - '), (r' - (?=r\d)', ' + '), (r' & ', ' | '), (r' \| ', ' ^ '), (r' \^ ', ' & '), (r' < ', ' <= '),
    (r' == ', ' != '), (r' != ', ' == '), (r' >= 0', ' > 0'), (r' <= 0', ' < 0'), (r' << (?=\d)', ' >> '), (r' >> (?=\d)', ' << '),
    (r'\(int32_t\)', '(uint32_t)'), (r'ps2_jan_rd16s\(', 'ps2_jan_rd16('), (r'ps2_jan_rd8s\(', 'ps2_jan_rd8('),
    (r'ps2_jan_wr16\(', 'ps2_jan_wr32('), (r'0x([1-9A-F])u', r'0x\g<1>0u'), (r'gte_wr_data_i\(cpu, 9,', 'gte_wr_data_i(cpu, 10,'),
]


def com_erro(c, rnd):
    """Uma cópia do C com um erro numa instrução traduzida qualquer. Devolve (C, descrição)."""
    linhas = c.split('\n')
    dentro, alvos = False, []
    for i, l in enumerate(linhas):
        if re.match(r'(void ps2_nat_[0-9A-F]{8}|static int ps2_reg_\d+)\(', l):
            dentro = True
        elif l == '}':
            dentro = False
        elif dentro and re.match(r'    (r\d+ = |ps2_jan_wr|gte_wr|\{ (int c|uint32_t _a|\(void\)|r\d+ = ))', l):
            alvos.append(i)
    while alvos:
        i = rnd.choice(alvos)
        velho = linhas[i]
        de, para = rnd.choice(TROCAS)
        achados = list(re.finditer(de, velho))
        if not achados:
            continue
        m = rnd.choice(achados)
        linhas[i] = velho[:m.start()] + m.expand(para) + velho[m.end():]
        if linhas[i] != velho:
            return '\n'.join(linhas), '%s  ->  %s' % (velho.strip()[:150], linhas[i].strip()[:150])
    sys.exit('nativo_teste: nada para trocar')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('exe')
    ap.add_argument('listas', nargs='+')
    ap.add_argument('--inc', required=True)
    ap.add_argument('--saida', default='build/tests')
    ap.add_argument('--casos', type=int, default=2000)
    ap.add_argument('--semente', type=int, default=1)
    ap.add_argument('--faltam', action='store_true')
    ap.add_argument('--prova', type=int, default=0)
    a = ap.parse_args()
    d = Path(a.saida)
    d.mkdir(parents=True, exist_ok=True)

    # o mesmo caminho do Makefile do port: o nativo.py inteiro, com as listas do port
    subprocess.run([sys.executable, str(AQUI / 'nativo.py'), a.exe, str(d / 'nativo_t.c')] + a.listas +
                   ['--codigos', str(d / 'nativo_t_codigos.c')],
                   check=True, stderr=subprocess.DEVNULL)
    c = (d / 'nativo_t.c').read_text()
    exe = nativo.ler_exe(a.exe)
    (d / 'nativo_t.exe').write_bytes(exe)
    t, n = tabela(c, exe, (d / 'nativo_t_codigos.c').read_text())
    if n == 0:
        print('nativo_teste: nenhuma rotina nativa na lista: OK')
        return 0
    (d / 'nativo_t_tabela.c').write_text(t)

    inc = ['-DPSX_NO_DEBUG_TOOLS=1', '-DPSX_NATIVE_BUILD=1', '-I' + str(PS1), '-I' + a.inc, '-I' + str(PS1 / 'testes')]
    # -fwrapv/-w: o C traduzido segue as contas do MIPS; os avisos dele não interessam aqui
    trad = ['gcc', '-std=gnu11', '-O1', '-w', '-fwrapv', '-fno-strict-aliasing', '-include', str(PS1 / 'testes/nativo_test_janela.h')] + inc
    subprocess.run(['gcc', '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror'] + inc +
                   ['-c', str(PS1 / 'testes/nativo_test.c'), '-o', str(d / 'nativo_t_teste.o')], check=True)
    partes = [str(d / 'nativo_t_teste.o')]
    for nome, f in (('tabela', d / 'nativo_t_tabela.c'), ('gte', PS1 / 'gte.c'), ('ram', PS1 / 'ram.c'), ('codigo', PS1 / 'codigo.c')):
        o = str(d / ('nativo_t_%s.o' % nome))
        subprocess.run(['gcc', '-std=gnu11', '-O2', '-w'] + inc + ['-c', str(f), '-o', o], check=True)
        partes.append(o)

    def montar(fonte, prog):
        subprocess.run(trad + ['-c', str(fonte), '-o', str(prog) + '.o'], check=True)
        subprocess.run(['gcc', '-no-pie', str(prog) + '.o'] + partes + ['-o', str(prog)], check=True)

    def rodar(prog, **k):
        return subprocess.run([str(prog), str(d / 'nativo_t.exe'), str(a.casos), str(a.semente)], **k)

    prog = (d / 'nativo_test').resolve()
    montar(d / 'nativo_t.c', prog)
    import os
    amb = dict(os.environ)
    if a.faltam:
        amb['NT_FALTAM'] = '1'
    r = rodar(prog, env=amb)
    if r.returncode or not a.prova:
        return r.returncode

    rnd = random.Random(a.semente)
    erros = [com_erro(c, rnd) for _ in range(a.prova)]

    def tentar(k):
        p = (d / ('nativo_prova_%d' % k)).resolve()
        Path(str(p) + '.c').write_text(erros[k][0])
        montar(str(p) + '.c', p)
        achou = rodar(p, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0
        for s in ('', '.c', '.o'):
            Path(str(p) + s).unlink()
        return achou

    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        res = list(pool.map(tentar, range(a.prova)))
    print('nativo_teste: %d de %d erros de propósito achados' % (sum(res), a.prova))
    for k, ok in enumerate(res):
        if not ok:
            print('    escapou: ' + erros[k][1])
    return 0


if __name__ == '__main__':
    sys.exit(main())
