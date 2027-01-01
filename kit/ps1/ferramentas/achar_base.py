#!/usr/bin/env python3
"""
achar_base.py — descobre em que endereço o jogo de PS1 carrega um código que vem do disco (overlay), sem rodar o
jogo (kit 0.57.0). É o "base" das linhas "inicio:fim lba:base" do tools/nativas_overlay.txt.

Por quê: o "jal" do MIPS guarda o endereço completo do destino. Na base certa, quase todo "jal" de dentro do
arquivo cai no começo de uma função dele; em qualquer outra, quase nenhum. (Ideia do psx-recomp-skills, de
thypirate, MIT; o código é nosso.)

Uso:
  achar_base.py <disco.bin>                          varre os arquivos do disco e mostra os que têm código
  achar_base.py <disco.bin> --lba 251748 [--setores 128]   um pedaço do disco sem nome de arquivo
  achar_base.py --arquivo F [--pular N]              um arquivo solto (N bytes de cabeçalho antes do código)

"certa" = pelo menos 8 funções confirmadas, 80% dos jal internos no lugar e o dobro da segunda colocada. Fora
disso é "duvidosa": confira no jogo (o interpretador do kit anota o endereço de onde o código roda).
Limites: arquivo comprimido não mostra código; vários códigos no mesmo arquivo dão várias bases (use --lba).
"""
import argparse
import re
import struct
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disco_iso import Disco  # noqa: E402

JR_RA = 0x03E00008


def bases(cod, maximo=3):
    """Lista de (base, funções confirmadas, destinos internos), da melhor para a pior; e o nº de jr ra."""
    n = len(cod) // 4
    w = struct.unpack('<%dI' % n, cod[:n * 4])
    nret = sum(1 for x in w if x == JR_RA)
    # começo de função: abre a pilha, ou é a primeira instrução depois do "jr ra" e do slot dele
    comecos = {i * 4 for i, x in enumerate(w) if x >> 16 == 0x27BD and x & 0x8000}
    for i, x in enumerate(w[:-2]):
        if x == JR_RA:
            j = i + 2
            while j < n and w[j] == 0 and j < i + 6:
                j += 1
            if j < n and w[j]:
                comecos.add(j * 4)
    destinos = sorted({0x80000000 | (x & 0x3FFFFFF) << 2 for x in w if x >> 26 == 3 and 0x10000 <= (x & 0x3FFFFFF) << 2 < 0x200000})
    if not comecos or not destinos:
        return [], nret
    # cada par (destino, começo) vota numa base; arquivo grande: vota com uma amostra e confere com todos
    votos = Counter()
    for t in destinos[::max(1, len(destinos) // 1500)]:
        votos.update(t - o for o in comecos)
    res = []
    for b, _ in votos.most_common(40):
        if b < 0x80010000 or b + len(cod) > 0x80200000 + 2048:
            continue
        dentro = [t for t in destinos if b <= t < b + len(cod)]
        certos = sum(1 for t in dentro if t - b in comecos)
        res.append((b, certos, len(dentro)))
    res.sort(key=lambda r: (-r[1], r[2]))
    return res[:maximo], nret


def veredito(res):
    if not res:
        return None
    b, c, d = res[0]
    segunda = res[1][1] if len(res) > 1 else 0
    return 'certa' if c >= 8 and c * 10 >= d * 8 and c >= 2 * segunda else 'duvidosa'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('disco', nargs='?')
    ap.add_argument('--lba', type=int)
    ap.add_argument('--setores', type=int, default=128)
    ap.add_argument('--arquivo')
    ap.add_argument('--pular', type=lambda x: int(x, 0), default=0)
    a = ap.parse_args()
    if a.arquivo:
        itens = [(a.arquivo, None, open(a.arquivo, 'rb').read()[a.pular:])]
    elif a.disco and a.lba is not None:
        itens = [('setor %d' % a.lba, a.lba, Disco(a.disco, listar=False).ler(a.lba, a.setores * 2048))]
    elif a.disco:
        d = Disco(a.disco)
        # vídeo e som (.STR, .XA) e arquivo maior que a RAM do PS1 não são um overlay inteiro
        itens = ((nome, lba, d.ler(lba, tam)) for nome, lba, tam, pasta, _ in sorted(d.arq)
                 if not pasta and 0 < tam <= 0x200000 and not re.search(r'\.(STR|XA|DA|STM)$', nome, re.I))
    else:
        ap.error('falta o disco ou --arquivo')
    achou = 0
    print('%-28s %8s %9s  %-9s %-9s %s' % ('arquivo', 'setor', 'bytes', 'base', '', 'funções no lugar / jal internos (2ª base)'))
    for nome, lba, cod in itens:
        if cod[:8] == b'PS-X EXE':
            print('%-28s %8s %9d  %08X  executável (cabeçalho)' % (nome, lba, len(cod), struct.unpack('<I', cod[0x18:0x1C])[0]))
            continue
        res, nret = bases(cod)
        v = veredito(res)
        if v is None or (nret < 4 and v != 'certa') or (v != 'certa' and a.lba is None and not a.arquivo and res[0][1] < 4):
            if a.lba is not None or a.arquivo:
                print('%-28s sem código reconhecível' % nome)
            continue
        achou += 1
        seg = ' (%08X: %d/%d)' % res[1] if len(res) > 1 else ''
        print('%-28s %8s %9d  %08X  %-9s %d/%d%s' % (nome, '-' if lba is None else lba, len(cod), res[0][0], v, res[0][1], res[0][2], seg))
    if not achou and a.lba is None and not a.arquivo:
        print('nenhum arquivo com código além do executável: ou não há overlay, ou está dentro de um arquivo grande ou comprimido (--lba)')
    return 0 if achou else 1


if __name__ == '__main__':
    sys.exit(main())
