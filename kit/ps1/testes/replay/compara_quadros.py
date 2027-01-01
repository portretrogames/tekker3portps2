#!/usr/bin/env python3
"""compara_quadros.py REF AGORA — compara duas saídas do repete_gpu (32 bytes + VRAM de 1 MB por quadro).

Conta os pontos diferentes na tela mostrada e no resto da VRAM (sem o bit 15, que só vale no resto) e grava, dos
piores quadros, uma imagem: referência | agora | diferença ampliada. Sai com 1 se algum quadro passa do --limite."""
import argparse
import os
import shutil
import sys

import numpy as np
from PIL import Image

TAM = 32 + 1024 * 512 * 2


def quadros(caminho):
    d = np.memmap(caminho, dtype=np.uint8, mode="r")
    if d.size == 0 or d.size % TAM:
        sys.exit(f"ERRO       {caminho}: tamanho estranho ({d.size})")
    for i in range(0, d.size, TAM):
        cab = d[i:i + 32].view("<u4")
        yield tuple(int(v) for v in cab[1:5]), d[i + 32:i + TAM].view("<u2").reshape(512, 1024)


def canais(v):
    return np.stack([v & 31, v >> 5 & 31, v >> 10 & 31], -1).astype(np.uint8)


def main():
    a = argparse.ArgumentParser()
    a.add_argument("ref"); a.add_argument("agora")
    a.add_argument("--nome", default="?"); a.add_argument("--saida", required=True)
    a.add_argument("--limite", type=int, default=0); a.add_argument("--piores", type=int, default=3)
    a.add_argument("--informa", action="store_true", help="só mostra os números, não reprova")
    o = a.parse_args()
    shutil.rmtree(o.saida, ignore_errors=True)
    A, B = list(quadros(o.ref)), list(quadros(o.agora))
    if len(A) != len(B):
        print(f"DIFERENTE  {o.nome}: {len(A)} quadros na referência, {len(B)} agora")
        return 1
    linhas, pior_vram = [], 0
    for q, ((ra, va), (rb, vb)) in enumerate(zip(A, B)):
        x, y, w, h = ra
        ca, cb = canais(va[y:y + h, x:x + w]), canais(vb[y:y + h, x:x + w])
        dif = np.abs(ca.astype(np.int8) - cb.astype(np.int8)).max(-1)
        fora = va != vb
        fora[y:y + h, x:x + w] = False
        n, f = int(np.count_nonzero(dif)), int(np.count_nonzero(fora))
        pior_vram = max(pior_vram, f)
        linhas.append((n if ra == rb else w * h, q, int(dif.max(initial=0)), int(np.count_nonzero(dif > 1)), f, w * h, ca, cb, dif))
    ruins = [l for l in linhas if l[0] > o.limite or l[4] > o.limite]
    pior = max(linhas, key=lambda l: l[0])
    texto = (f"{len(ruins)} de {len(linhas)} quadros mudaram; pior: quadro {pior[1]}, {pior[0]} pontos "
             f"({100 * pior[0] / max(pior[5], 1):.2f}% da tela), até {pior[2]} de 31 degraus, {pior[3]} acima de 1 degrau; "
             f"fora da tela: até {pior_vram}")
    if ruins:
        os.makedirs(o.saida, exist_ok=True)
        for n, q, _, _, _, _, ca, cb, dif in sorted(ruins, key=lambda l: -l[0])[:o.piores]:
            d = np.repeat((np.minimum(dif.astype(np.uint16) * 32, 255)).astype(np.uint8)[..., None], 3, -1)
            Image.fromarray(np.concatenate([ca << 3, cb << 3, d], 1)).save(f"{o.saida}/quadro{q:02d}.png")
        texto += f"; imagens em {o.saida}"
    if o.informa:
        print(f"SOFTWARE   {o.nome}: {texto}")
        return 0
    print(f"{'DIFERENTE ' if ruins else 'PASSA     '} {o.nome}: " + (texto if ruins else f"{len(linhas)} quadros iguais"))
    return 1 if ruins else 0


if __name__ == "__main__":
    sys.exit(main())
