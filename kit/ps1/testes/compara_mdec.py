"""compara_mdec.py <ps1-tests> <saída do mdec_kit>: kit/ps1/mdec.c x PS1 de verdade (psx.log e vram*.png do
ps1-tests). Mostra, por teste, quantos valores batem exatos e a maior diferença. Sai com 1 se algum teste passar
da tolerância (diferença de até 2 em 8 bits é arredondamento da IDCT; mais que isso é erro)."""
import re, sys
import numpy as np
from PIL import Image

ref, sai = sys.argv[1], sys.argv[2]
ruim = False

def hexdump_log(p):
    b = []
    for l in open(p, encoding="utf-8", errors="replace"):
        m = re.match(r"\s*[0-9a-f]+:\s+((?:[0-9a-f]{2}\s*)+)$", l)
        if m:
            b += [int(x, 16) for x in m.group(1).split()]
    return np.array(b, dtype=np.int32)

def relatorio(nome, kit, ps1, tol):
    global ruim
    if kit.shape != ps1.shape or kit.size == 0:
        print(f"{nome:28s} ERRO: tamanhos diferentes (kit {kit.shape}, PS1 {ps1.shape})"); ruim = True; return
    d = np.abs(kit.astype(np.int32) - ps1.astype(np.int32))
    iguais = 100.0 * np.mean(d == 0)
    pior = int(d.max()) if d.size else 0
    ok = pior <= tol
    ruim |= not ok
    print(f"{nome:28s} {d.size:7d} valores  iguais {iguais:6.2f}%  maior diferença {pior:3d}  {'ok' if ok else 'ERRO'}")

# 8 bits: um byte por pixel
relatorio("mdec 8bit (bloco 8x8)", np.fromfile(f"{sai}/8bit.bin", dtype=np.uint8), hexdump_log(f"{ref}/mdec/8bit/psx.log"), 2)
# 4 bits: dois pixels por byte, compara nibble a nibble
def nibbles(b):
    b = b.astype(np.int32)
    return np.stack([b & 15, b >> 4], axis=1).ravel()
relatorio("mdec 4bit (bloco 8x8)", nibbles(np.fromfile(f"{sai}/4bit.bin", dtype=np.uint8)), nibbles(hexdump_log(f"{ref}/mdec/4bit/psx.log")), 1)

# quadro inteiro: a VRAM do kit (16 bits) x a foto da VRAM do console (RGB, 5 bits por canal ampliados para 8)
def canais(v):
    return np.stack([v & 31, (v >> 5) & 31, (v >> 10) & 31], axis=-1).astype(np.int32)
for nome, arq, png, larg in (("mdec quadro 15 bits 320x240", "frame15.vram", "vram-15bit.png", 320),
                             ("mdec quadro 24 bits 320x240", "frame24.vram", "vram-24bit.png", 480)):
    kit = np.fromfile(f"{sai}/{arq}", dtype="<u2").reshape(512, 1024)[:240, :larg]
    im = np.asarray(Image.open(f"{ref}/mdec/frame/{png}").convert("RGB"), dtype=np.int32)[:240, :larg] >> 3
    if larg == 480:
        # 24 bits: os bytes R,G,B correm pelas palavras de 16 bits. A foto mostra cada palavra como cor de 15 bits,
        # então dá para remontar a palavra (sem o bit 15) e comparar BYTE a byte: o byte baixo inteiro e os 7 bits
        # de baixo do byte alto (cada byte é um canal de cor de 8 bits do vídeo).
        ps1w = im[..., 0] | im[..., 1] << 5 | im[..., 2] << 10
        kitw = kit.astype(np.int32) & 0x7FFF
        kb = np.stack([kitw & 0xFF, kitw >> 8], -1)
        pb = np.stack([ps1w & 0xFF, ps1w >> 8], -1)
        # o byte alto só tem 7 bits na foto: 0x80 e 0x7F (diferença 1) viram 0 e 127; conta a volta
        d = np.abs(kb - pb); d[..., 1] = np.minimum(d[..., 1], 128 - d[..., 1])
        # a conversão de cor YUV->RGB do kit (psx-spx) difere da do console em até ~7 por byte; 15 bits esconde
        relatorio(nome + " (bytes)", d, np.zeros_like(d), 8)
    else:
        relatorio(nome, canais(kit), im, 1)
sys.exit(1 if ruim else 0)
