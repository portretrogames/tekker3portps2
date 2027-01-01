#!/usr/bin/env python3
"""xa_disco.py — o som XA de um disco de PS1: lista e exporta para WAV (kit 0.68.0).

  xa_disco.py disco.bin                         lista as faixas (setor inicial, passo, arquivo, canal, duração)
  xa_disco.py disco.bin --canais                resumo por arquivo e canal, com os setores que não são som
  xa_disco.py disco.bin --wav PASTA 0 5 12      grava essas faixas da lista
  xa_disco.py disco.bin --canal ARQ CANAL saida.wav [--max SETORES]     grava o canal inteiro, faixas emendadas

Só LÊ o disco (.bin de 2352 bytes por setor; o setor é contado do começo do .bin). Só biblioteca padrão. Código nosso,
pela psx-spx, com a mesma conta de decodificar() em ps1/som.c: serve para ouvir o original e comparar com o port.
Uma faixa = mesmo arquivo e canal, sempre com a mesma distância entre os setores, até o bit de fim (0x80), um setor vazio
ou uma quebra na distância; faixa muda (só zeros) fica de fora. O XA de 8 bits não foi testado (nenhum disco daqui usa).
"""
import argparse
import array
import os
import sys
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'ps1/ferramentas'))
from disco_iso import SETOR, SINC  # noqa: E402

LOTE = 2048
GRUPOS = [(24 + g * 128, 40 + g * 128, 152 + g * 128) for g in range(18)]
ZERO = bytes(112)
K0, K1 = (0, 60, 115, 98), (0, 0, -52, -55)


def setores_xa(caminho):
    """(lba, setor) de cada setor modo 2 com o bit de áudio"""
    lba = 0
    with open(caminho, 'rb') as f:
        while True:
            b = f.read(SETOR * LOTE)
            if lba == 0 and b[:12] != SINC:
                sys.exit('xa_disco: não é um .bin com setores de 2352 bytes')
            for o in range(0, len(b) - SETOR + 1, SETOR):
                if b[o + 15] == 2 and b[o + 18] & 4:
                    yield lba, b[o:o + SETOR]
                lba += 1
            if len(b) < SETOR * LOTE:
                return


def formato(cod):
    """(lados, Hz, segundos por setor)"""
    lados, hz = 2 if cod & 1 else 1, 18900 if cod & 4 else 37800
    return lados, hz, (2016 if cod & 0x10 else 4032) / lados / hz


def nome_formato(cod):
    lados, hz, _ = formato(cod)
    return '%d Hz %-7s %d bits' % (hz, 'estéreo' if lados == 2 else 'mono', 8 if cod & 16 else 4)


def faixas(caminho):
    """[(primeiro, passo, quantos, arquivo, canal, codificação)] em ordem de disco"""
    abertas, prontas = {}, []        # (arq, canal) -> [setores, tem som, fim, codificação]

    def fechar(chave):
        s, som, _, cod = abertas.pop(chave)
        if som:
            prontas.append((s[0], s[1] - s[0] if len(s) > 1 else 0, len(s), chave[0], chave[1], cod))

    for lba, x in setores_xa(caminho):
        if not x[18] & 0x40:                                    # sem o bit de tempo real o PS1 não toca
            continue
        chave = (x[16], x[17])
        if not any(any(x[a:b]) for a, b, _ in GRUPOS):          # vazio: fim da faixa
            if chave in abertas:
                fechar(chave)
            continue
        t = abertas.get(chave)
        if t:
            s = t[0]
            passo, dist = s[1] - s[0] if len(s) > 1 else 0, lba - s[-1]
            if t[2] or t[3] != x[19] or (passo and dist != passo) or dist > 32:
                fechar(chave)
                t = None
        if not t:
            t = abertas[chave] = [[], False, False, x[19]]
        t[0].append(lba)
        t[1] = t[1] or any(x[b:c] != ZERO for _, b, c in GRUPOS)
        t[2] = bool(x[18] & 0x80)
    for chave in list(abertas):
        fechar(chave)
    return sorted(prontas)


def canais(caminho):
    r = {}
    for lba, s in setores_xa(caminho):
        c = r.setdefault((s[16], s[17], s[19], bool(s[18] & 0x40)), [0, lba, lba])
        c[0] += 1
        c[2] = lba
    return r


def decodificar(s, hist, saida):
    est, oito = s[19] & 1, s[19] & 16
    for g in range(24, 24 + 18 * 128, 128):
        lados = ([], [])
        for u in range(4 if oito else 8):
            p = s[g + 4 + u]
            sh, f, lado = p & 15, (p >> 4) & 3, u & 1 if est else 0
            if sh > 12:
                sh = 9
            k0, k1, (h0, h1), o = K0[f], K1[f], hist[lado], lados[lado]
            for i in range(28):
                if oito:
                    v = s[g + 16 + u + 4 * i] << 8
                else:
                    v = (s[g + 16 + (u >> 1) + 4 * i] >> (4 * (u & 1)) & 15) << 12
                if v & 0x8000:
                    v -= 0x10000
                v = max(-32768, min(32767, (v >> sh) + ((h0 * k0 + h1 * k1 + 32) >> 6)))
                h1, h0 = h0, v
                o.append(v)
            hist[lado] = (h0, h1)
        if est:
            for par in zip(*lados):
                saida.extend(par)
        else:
            saida.extend(lados[0])


def gravar(setores, destino):
    """decodifica os setores (todos da mesma faixa ou canal) e grava o WAV; devolve quantos"""
    hist, saida, n, cod = [(0, 0), (0, 0)], array.array('h'), 0, None
    for s in setores:
        if cod is None:
            cod = s[19]
        elif s[19] != cod:
            sys.exit('xa_disco: o som muda de formato no meio; exportação parada')
        decodificar(s, hist, saida)
        n += 1
    if cod is None:
        sys.exit('xa_disco: canal não encontrado')
    if sys.byteorder == 'big':
        saida.byteswap()
    lados, hz, _ = formato(cod)
    with wave.open(destino, 'wb') as w:
        w.setnchannels(lados)
        w.setsampwidth(2)
        w.setframerate(hz)
        w.writeframes(saida.tobytes())
    print('%d setores -> %s' % (n, destino))
    return n


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('disco')
    a.add_argument('--canais', action='store_true')
    a.add_argument('--wav', nargs='+', metavar=('PASTA', 'N'))
    a.add_argument('--canal', nargs=3, metavar=('ARQ', 'CANAL', 'SAIDA'))
    a.add_argument('--max', type=int, default=0)
    a = a.parse_args()
    if a.canais:
        r = canais(a.disco)
        for (arq, can, cod, rt), (n, x, z) in sorted(r.items()):
            print('arq %3d canal %3d  %6d setores  %8.1f s  %s  LBA %d a %d%s' % (arq, can, n, n * formato(cod)[2],
                  nome_formato(cod), x, z, '' if rt else '  (sem tempo real: não é som)'))
        print('%d canais' % len(r) if r else 'nenhum setor XA neste disco')
    elif a.canal:
        arq, can = int(a.canal[0]), int(a.canal[1])

        def do_canal():
            n = 0
            for _, s in setores_xa(a.disco):
                if (s[16], s[17]) == (arq, can) and s[18] & 0x40:
                    yield s
                    n += 1
                    if n == a.max:
                        return
        gravar(do_canal(), a.canal[2])
    else:
        lista = faixas(a.disco)
        if not a.wav:
            print('faixa   setor  passo  arq canal  setores  formato                    duração')
            for i, (ini, passo, q, arq, can, cod) in enumerate(lista):
                print('%5d  %6d  %5d  %3d %5d  %7d  %s  %7.1f s' % (i, ini, passo, arq, can, q, nome_formato(cod), q * formato(cod)[2]))
            print('%d faixas' % len(lista))
            return
        pasta, quais = a.wav[0], [int(n) for n in a.wav[1:]]
        if not quais or not all(0 <= i < len(lista) for i in quais):
            sys.exit('xa_disco: diga quais faixas, de 0 a %d' % (len(lista) - 1))
        os.makedirs(pasta, exist_ok=True)
        with open(a.disco, 'rb') as f:
            for i in quais:
                ini, passo, q = lista[i][:3]

                def da_faixa():
                    for k in range(q):
                        f.seek((ini + k * passo) * SETOR)
                        yield f.read(SETOR)
                gravar(da_faixa(), os.path.join(pasta, 'faixa_%03d_setor_%d.wav' % (i, ini)))


if __name__ == '__main__':
    main()
