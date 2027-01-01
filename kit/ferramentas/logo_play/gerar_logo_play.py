#!/usr/bin/env python3
"""Gera src/logo_play_dados.h (a logo da Retrogames em partes, para a vinheta "Play" da abertura, kit 0.25.0).

    python3 ferramentas/logo_play/gerar_logo_play.py ["ferramentas/logo_play/logo retrogames vetor.png"] [src/logo_play_dados.h]

A entrada é a logo vetorial: a prévia 648x256 que o CorelDRAW guarda dentro do CDR da loja
("PROJETOS/logo marca 3d port ps2/LOGO RETROGAMES.cdr", previews/thumbnail.png; o CDR é do CorelDRAW 2025 e a
libcdr do Ubuntu ainda não o lê). Fundo branco; a marca em cinza-escuro e vermelho.

O que sai (cada parte já no tamanho e no lugar da tela 320x224, cor 0xAARRGGBB com alfa "reto"):
  - controle: o controle da esquerda (o cinza-escuro vira branco: a vinheta tem fundo escuro);
  - play:     o triângulo vermelho com a engrenagem dentro, opaco e com as cores do desenho, guardado em
              2x (a vinheta o mostra até 1,7x maior; o .c amostra com filtro bilinear);
  - retro, games: as duas palavras (RETRO em branco, GAMES no vermelho da marca);
  - frase:    "MANUTENÇÃO . COMPRA . VENDA", num lilás claro.
Requer Pillow e numpy.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

AQUI = Path(__file__).resolve().parent
ENTRADA = Path(sys.argv[1]) if len(sys.argv) > 1 else AQUI / "logo retrogames vetor.png"
SAIDA = Path(sys.argv[2]) if len(sys.argv) > 2 else AQUI.parent.parent / "src" / "logo_play_dados.h"

W, H = 320, 224
ESC = 0.385          # 648 -> ~250 px de largura na tela
TRI_X = 80           # o triângulo começa depois desta coluna (antes é o controle, com o direcional vermelho)
OY = 22              # topo da logo na tela
FRASE_COR = (205, 210, 238)

im = np.asarray(Image.open(ENTRADA).convert("RGB")).astype(np.float32)
IH, IW = im.shape[:2]
# alfa pela distância ao branco; cor sem o branco misturado na borda
alfa = np.clip((255 - im.min(axis=2)) / 200, 0, 1)
cor = ((im - (1 - alfa[..., None]) * 255) / np.maximum(alfa[..., None], 1e-3)).clip(0, 255)
cor0 = cor.copy()   # sem trocar o cinza (para a beirada do triângulo)
verm = (cor[..., 0] - cor[..., 1] > 60) & (cor[..., 0] - cor[..., 2] > 50)
cinza = (cor.max(axis=2) - cor.min(axis=2)) < 45
cor[cinza] = 255
rgba = np.dstack([cor, alfa * 255])

# o triângulo: em cada linha do ícone, do primeiro ao último vermelho depois de TRI_X (opaco, cores originais)
ICONE_Y1, ICONE_X1 = 124, 184
tri = np.zeros(alfa.shape, bool)
for y in range(ICONE_Y1):
    xs = np.nonzero(verm[y, TRI_X:ICONE_X1])[0]
    if len(xs):
        tri[y, TRI_X + xs[0]: TRI_X + xs[-1] + 1] = True
orig = np.dstack([im, np.full(alfa.shape, 255.0)])
# na beirada do triângulo (2 px) o desenho mistura o vermelho com o branco do fundo: lá vale o alfa do recorte
# e a cor sem o branco (senão fica um contorno claro sobre o fundo escuro)
miolo = tri.copy()
for _ in range(2):
    m = miolo.copy()
    m[1:, :] &= miolo[:-1, :]; m[:-1, :] &= miolo[1:, :]; m[:, 1:] &= miolo[:, :-1]; m[:, :-1] &= miolo[:, 1:]
    miolo = m
beira = tri & ~miolo
orig[beira, :3] = cor0[beira]
orig[beira, 3] = alfa[beira] * 255

OX = (W - IW * ESC) / 2


def recorta(arr, x0, y0, x1, y1, mascara=None):
    a = arr[y0:y1, x0:x1].copy()
    if mascara is not None:
        a[~mascara[y0:y1, x0:x1], 3] = 0
    return a


def reduz(arr, escala):
    """reduz em RGBA pré-multiplicado (sem halo escuro na borda) e volta ao alfa reto"""
    h, w = arr.shape[:2]
    pm = arr.copy()
    pm[..., :3] *= pm[..., 3:4] / 255
    nw, nh = max(1, round(w * escala)), max(1, round(h * escala))
    canais = [np.asarray(Image.fromarray(pm[..., c].astype(np.float32), "F").resize((nw, nh), Image.LANCZOS))
              for c in range(4)]
    out = np.dstack(canais).clip(0, 255)
    a = out[..., 3:4]
    out[..., :3] = np.where(a > 0.5, out[..., :3] * 255 / np.maximum(a, 1e-3), 0)
    return out.clip(0, 255)


def caixa(arr):
    ys, xs = np.nonzero(arr[..., 3] >= 1)
    return xs.min(), ys.min(), xs.max() + 1, ys.max() + 1


partes = []   # (nome, array, x, y) — x, y: canto na tela (no play: centro na tela)

ctl = recorta(rgba, 0, 0, ICONE_X1, ICONE_Y1, ~tri)
partes.append(("controle", reduz(ctl, ESC), OX, OY))
for nome, (x0, y0, x1, y1) in (("retro", (186, 0, IW, 124)), ("games", (76, 124, 572, 206)),
                               ("frase", (44, 220, 630, IH))):
    p = rgba[y0:y1, x0:x1].copy()
    if nome == "frase":
        p[..., :3] = FRASE_COR
    partes.append((nome, reduz(p, ESC), OX + x0 * ESC, OY + y0 * ESC))
pl = recorta(orig, 0, 0, ICONE_X1, ICONE_Y1, tri)
bx0, by0, bx1, by1 = caixa(pl)
pl = pl[by0:by1, bx0:bx1]
cx = OX + (bx0 + bx1) / 2 * ESC
cy = OY + (by0 + by1) / 2 * ESC
partes.append(("play", reduz(pl, ESC * 2), cx, cy))

linhas = [
    "/* Gerado por ferramentas/logo_play/gerar_logo_play.py (kit 0.25.0) a partir de",
    f" * \"{ENTRADA.name}\" — não editar à mão. A logo da Retrogames em partes para a vinheta \"Play\"",
    " * (src/abertura.c). Cor 0xAARRGGBB, alfa reto. x, y: canto da parte na tela 320x224; no play, o centro",
    " * (e os pixels em 2x: a vinheta o desenha até 1,7x maior). */",
    "#ifndef LOGO_PLAY_DADOS_H",
    "#define LOGO_PLAY_DADOS_H",
    "#include <stdint.h>",
    "",
    "typedef struct { int16_t x, y, w, h; const uint32_t *px; } LogoPlayParte;",
    "",
]
defs = []
for nome, arr, x, y in partes:
    h, w = arr.shape[:2]
    a = arr.round().astype(np.uint32)
    v = (a[..., 3] << 24) | (a[..., 0] << 16) | (a[..., 1] << 8) | a[..., 2]
    v[a[..., 3] == 0] = 0
    linhas.append(f"static const uint32_t logo_play_{nome}_px[{w * h}] = {{")
    flat = v.reshape(-1)
    for i in range(0, len(flat), 8):
        linhas.append("    " + ", ".join(f"0x{int(p):08X}u" for p in flat[i:i + 8]) + ",")
    linhas.append("};")
    defs.append(f"static const LogoPlayParte logo_play_{nome} = {{{round(x)}, {round(y)}, {w}, {h}, logo_play_{nome}_px}};")
    print(f"{nome}: {w}x{h} em ({round(x)}, {round(y)})")
linhas += [""] + defs + ["", "#endif", ""]
SAIDA.write_text("\n".join(linhas), encoding="utf-8")
print("escrito", SAIDA)
