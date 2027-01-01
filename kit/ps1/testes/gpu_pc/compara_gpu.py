"""compara_gpu.py <pasta de trabalho> <teste...>: VRAM do kit x a foto da VRAM de um PS1 de verdade (vram.png do
ps1-tests), só nos pontos que o teste pinta. O teste roda duas vezes no kit, com a VRAM começando toda 0x0000
(kit.vram) e toda 0x7FFF (kit_b.vram): ponto que sai diferente nas duas não foi pintado (no console ficou o que já
estava lá) e fica fora da conta. Compara a cor de 15 bits (a foto não guarda o bit 15). Grava a folha
kit | PS1 | diferença (vermelho = diferente; cinza = fora da conta) em gpu/<teste>/folha.png. Sai com 1 se algum
teste tiver ponto diferente ou não pintar nada.
Limite: a máscara vem do próprio kit; se o kit deixar de desenhar algo, aqueles pontos saem da conta. Por isso a
coluna "pintados" aparece no resultado: ela cair de uma rodada para outra também é sinal de erro."""
import sys
import numpy as np
from PIL import Image

w = sys.argv[1]
print(f"{'teste':24s} {'pintados':>9s} {'iguais ao PS1':>14s} {'diferentes':>11s}   onde")
ruins = 0
for t in sys.argv[2:]:
    d = f"{w}/gpu/{t}"
    try:
        a = np.fromfile(f"{d}/kit.vram", dtype="<u2").reshape(512, 1024).astype(np.int32)
        b = np.fromfile(f"{d}/kit_b.vram", dtype="<u2").reshape(512, 1024).astype(np.int32)
    except (FileNotFoundError, ValueError):
        print(f"{t:24s} {'(sem saída)':>9s}"); ruins += 1; continue
    pintado = a == b
    ref = np.asarray(Image.open(f"{w}/ref/ps1-tests/gpu/{t}/vram.png").convert("RGB"), dtype=np.int32)[:512, :1024]
    kit = np.stack([(a & 31) << 3, ((a >> 5) & 31) << 3, ((a >> 10) & 31) << 3], -1)
    dif = np.any((kit >> 3) != (ref >> 3), axis=-1) & pintado
    n, p = int(dif.sum()), int(pintado.sum())
    onde = ""
    if p == 0:
        onde = "ERRO: o teste não pintou nada"; ruins += 1
    if n:
        ys, xs = np.nonzero(dif)
        onde = f"x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}"
        ruins += 1
    print(f"{t:24s} {p:9d} {100.0 * (1 - n / max(p, 1)):13.3f}% {n:11d}   {onde}")
    marca = np.zeros_like(kit); marca[~pintado] = (60, 60, 60); marca[dif] = (255, 0, 0)
    Image.fromarray(np.concatenate([kit, ref, marca], 1).astype(np.uint8)).save(f"{d}/folha.png")
sys.exit(1 if ruins else 0)
