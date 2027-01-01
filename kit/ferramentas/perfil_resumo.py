#!/usr/bin/env python3
"""Junta as linhas "PERFIL: <endereço> <amostras> ..." do log do PS2 (kit/include/kit/perfil.h, 0.24.0) por função.
Uso: python3 kit/ferramentas/perfil_resumo.py <log> <ELF>"""
import collections
import os
import re
import subprocess
import sys

A2L = os.path.join(os.environ.get("PS2DEV", os.path.expanduser("~/ps2dev/ps2dev")), "ee/bin/mips64r5900el-ps2-elf-addr2line")
log, elf = sys.argv[1], sys.argv[2]
amostras = []
total = 0
for linha in open(log, errors="replace"):
    m = re.match(r"PERFIL: ([0-9a-f]{8}) (\d+) ", linha)
    if m:
        amostras.append((m.group(1), int(m.group(2))))
    m = re.match(r"PERFIL: (\d+) amostras", linha)
    if m:   # revisão 17/12: com várias rodadas no mesmo log, vale a última
        total = int(m.group(1))
        amostras = []
if not amostras:   # revisão 17/12: sem endereços o addr2line esperaria o stdin
    sys.exit(f"{log}: nenhuma linha 'PERFIL: <endereço> <amostras>' (o perfil terminou?)")
r = subprocess.run([A2L, "-f", "-e", elf, *[f"0x{a}" for a, _ in amostras]],
                   capture_output=True, text=True, stdin=subprocess.DEVNULL)
if r.returncode:
    sys.exit(f"addr2line falhou: {r.stderr.strip()}")
saida = r.stdout.splitlines()[0::2]
por = collections.Counter()
for (a, n), f in zip(amostras, saida):
    por[f] += n
vistos = sum(por.values())
print(f"{total} amostras; {vistos} nos baldes listados")
for f, n in por.most_common(40):
    print(f"  {100 * n / max(total, 1):5.1f}%  {f}")
