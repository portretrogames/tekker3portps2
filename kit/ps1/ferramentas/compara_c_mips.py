#!/usr/bin/env python3
"""compara_c_mips.py — executa o C de uma função e o código original do jogo lado a lado, no PC (kit 0.68.0).

  compara_c_mips.py EXE funcoes.c [mais.c...] --inc PSXRECOMP_INCLUDE [--so func_80012345] [--casos 40] [--simbolos nomes.txt]

Para C comum (rascunho do m2c, resposta de IA, função reescrita à mão), com ponteiros e tipos normais. As funções na forma
do kit (CPUState *) são do psyq_test e do nativo_teste.py. Confere toda função do arquivo cujo nome acaba no endereço
(func_80012345); chamada a outra função ou variável com nome assim usa a do jogo. Outros nomes: --simbolos, linhas "nome = 0x80012345".

O C é compilado para MIPS e os dois rodam no interpretador do kit, com as mesmas entradas sorteadas: memória, retorno e GTE
têm de sair iguais. "igual" NÃO é prova: ler o C contra o MIPS, sobretudo se houver instrução que nunca rodou.
Não confere tempo, nem função que chama a BIOS. Precisa do GCC do IOP (ps2dev) e do gcc do PC. PSXRECOMP_INCLUDE: a
pasta runtime/include do psxrecomp do port. Sai com 1 se alguma função for diferente ou não compilar.
"""
import argparse
import collections
import os
import re
import subprocess
import sys
import tempfile

KIT = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
CC = os.path.join(os.environ.get('PS2DEV') or os.path.expanduser('~/ps2dev/ps2dev'), 'iop/bin/mipsel-none-elf-')
LIGA = ('SECTIONS { . = 0x801C0000; .text : { *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.sbss*) *(.bss*) *(COMMON) '
        '. = ALIGN(4); LONG(0) } /DISCARD/ : { *(*) } }')
OPC = ['-w', '-march=r3000', '-mabi=32', '-msoft-float', '-O1', '-G0', '-std=gnu89', '-fno-builtin', '-fno-strict-aliasing', '-fwrapv',
       '-ffreestanding', '-mno-abicalls', '-fno-pic', '-include', KIT + '/testes/c_mips_tipos.h']
TIPO = {'s8': 'b', 'char': 'b', 'int8_t': 'b', 'u8': 'B', 'unsigned char': 'B', 'uint8_t': 'B',
        's16': 'h', 'short': 'h', 'int16_t': 'h', 'u16': 'H', 'unsigned short': 'H', 'uint16_t': 'H'}


def roda(*c):
    return subprocess.run(c, capture_output=True, text=True)


def funcoes(texto):
    """{nome: (tipos dos argumentos, 1 se devolve algo)} das funções definidas no arquivo com o endereço no nome"""
    r = {}
    for m in re.finditer(r'^([A-Za-z_][\w \t]*?[\s*]+)(\w+_([0-9A-Fa-f]{8}))\s*\(([^)]*)\)\s*\{', texto, re.M):
        volta = m[1].replace('static', '').split() != ['void']
        tipos = ''
        for p in m[4].split(','):
            p = p.strip()
            if p in ('', 'void', '...'):
                continue
            t = re.sub(r'\b(const|volatile|register)\b', '', p)
            t = ' '.join((t.rsplit(None, 1)[0] if len(t.split()) > 1 else t).split())
            tipos += 'p' if '*' in p or '[' in p else TIPO.get(t, 'i')
        r[m[2]] = (tipos or '-', int(volta))
    return r


def compila(fonte, pasta, extras):
    """(o .bin, {nome: endereço}) ou (None, motivo)"""
    o, elf, b, c = (os.path.join(pasta, 'c' + e) for e in ('.o', '.elf', '.bin', '.c'))
    with open(fonte, encoding='utf-8') as f:
        texto = f.read()
    with open(c, 'w', encoding='utf-8') as f:       # variável de tipo desconhecido do m2c: ele soma ao endereço em bytes
        f.write('#line 1 "%s"\n' % os.path.basename(fonte) + re.sub(r'^extern M2C_UNK (?=\w+;)', 'extern M2C_UNK8 ', texto, flags=re.M))
    r = roda(CC + 'gcc', *OPC, '-c', c, '-o', o)
    if r.returncode:
        return None, 'não compila: ' + (re.findall(r'error: (.*)', r.stderr) or [r.stderr.strip()[-150:]])[0]
    ds = []
    for s in {l.split()[-1] for l in roda(CC + 'nm', '-u', o).stdout.splitlines() if l.strip()}:
        m = re.search(r'_([0-9A-Fa-f]{8})$', s)
        if s in extras or m:
            ds.append('--defsym=%s=0x%X' % (s, extras.get(s) or int(m[1], 16)))
    ld = os.path.join(pasta, 'l.ld')
    with open(ld, 'w') as f:
        f.write(LIGA)
    gcc = roda(CC + 'gcc', '-march=r3000', '-msoft-float', '-print-libgcc-file-name').stdout.strip()
    r = roda(CC + 'ld', '-T', ld, '-e', '0', *ds, o, gcc, '-o', elf)
    if r.returncode:
        falta = sorted(set(re.findall(r"undefined reference to [`']([^']+)", r.stderr)))
        return None, 'falta o endereço de %s (--simbolos)' % ', '.join(falta) if falta else 'não liga: ' + r.stderr.strip()[-150:]
    roda(CC + 'objcopy', '-O', 'binary', '-j', '.text', elf, b)
    return b, {l.split()[2]: int(l.split()[0], 16) & 0xFFFFFFFF for l in roda(CC + 'nm', elf).stdout.splitlines() if len(l.split()) == 3}


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('exe')
    a.add_argument('fontes', nargs='+')
    a.add_argument('--inc', required=True)
    a.add_argument('--so', action='append')
    a.add_argument('--casos', type=int, default=40)
    a.add_argument('--simbolos')
    a = a.parse_args()
    if not os.path.exists(CC + 'gcc'):
        sys.exit('compara_c_mips: falta %sgcc (ps2dev)' % CC)
    extras = {}
    if a.simbolos:
        extras = {m[1]: int(m[2], 16) for m in re.finditer(r'^\s*(\w+)\s*=\s*(0x[0-9A-Fa-f]+)', open(a.simbolos).read(), re.M)}
    placar = collections.Counter()
    with tempfile.TemporaryDirectory(prefix='c_mips_') as d:
        prog = d + '/c_mips_test'
        r = roda('gcc', '-std=gnu99', '-O2', '-Wall', '-Wextra', '-Werror', '-DPSX_NO_DEBUG_TOOLS=1', '-DPSX_NATIVE_BUILD=1',
                 '-I' + KIT, '-I' + a.inc, KIT + '/testes/c_mips_test.c', *(KIT + '/%s.c' % m for m in ('ram', 'codigo', 'gte')),
                 KIT + '/testes/stubs_pc.c', '-o', prog)
        if r.returncode:
            sys.exit('compara_c_mips: o comparador não compila:\n' + r.stderr[-1500:])
        for fonte in a.fontes:
            fs = funcoes(open(fonte, encoding='utf-8').read())
            fs = {n: v for n, v in fs.items() if not a.so or n in a.so}
            if not fs:
                continue
            b, onde = compila(fonte, d, extras)
            for n, (tipos, volta) in fs.items():
                if b is None:
                    res, txt = 'não testada', onde
                elif n not in onde:
                    res, txt = 'não testada', 'o compilador tirou a função (static sem uso?)'
                else:
                    try:
                        s = subprocess.run([prog, a.exe, b, n[-8:], '%08X' % onde[n], tipos, str(volta), str(a.casos)],
                                           capture_output=True, text=True, timeout=300)
                        res, _, txt = s.stdout.strip().partition(' ')
                        res = {'IGUAL': 'igual', 'DIFERENTE': 'DIFERENTE', 'SEM_ENTRADA': 'sem entrada'}.get(res, 'não testada')
                        txt = txt or 'o comparador parou (código %d)' % s.returncode
                    except subprocess.TimeoutExpired:
                        res, txt = 'não testada', 'passou de 5 minutos'
                placar[res] += 1
                print('%-28s %-11s %s' % (n, res, txt), flush=True)
    if not placar:
        sys.exit('compara_c_mips: nenhuma função com o endereço no nome (func_80012345)')
    print(', '.join('%d %s' % (v, k) for k, v in placar.most_common()))
    sys.exit(1 if placar['DIFERENTE'] or placar['não testada'] else 0)


if __name__ == '__main__':
    main()
