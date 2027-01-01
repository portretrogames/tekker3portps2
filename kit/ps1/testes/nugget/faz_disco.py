#!/usr/bin/env python3
"""faz_disco.py <pasta> — cria <pasta>/test.bin, o disco dos testes cdrom/ do nugget (741 MB; não vai para o git).

Escrito para o kit a partir da descrição do disco em tests/cdrom/common/README.md do nugget: faixa de dados de
70 minutos (315.000 setores Modo 2 Forma 1), cada setor com o próprio LBA nos 3 primeiros bytes de dados. O setor 16 começa como o
descritor de um ISO 9660. EDC só em volta do LBA 135000 (onde o dmaTimingsKeepTheData confere); sem ECC (o kit não confere), sem áudio XA e sem faixas de áudio: os testes que precisam disso não entram.
"""
import os, sys

N = 70 * 60 * 75


TAB = []
for _i in range(256):
    for _ in range(8):
        _i = _i >> 1 ^ (0xD8018001 if _i & 1 else 0)
    TAB.append(_i)


def edc(d):
    c = 0
    for x in d:
        c = c >> 8 ^ TAB[(c ^ x) & 255]
    return c.to_bytes(4, "little")


def bcd(v):
    return v // 10 * 16 + v % 10


SUB = b"\0\0\x08\0" * 2


def setor(i):
    t = i + 150
    dados = i.to_bytes(3, "little") + bytes(2045)
    if i == 16:
        dados = b"\1CD001\1" + bytes(2041)
    elif i == 15:
        dados = dados[:0x7F8] + b"\xa5" + dados[0x7F9:]
    s = b"\0" + b"\xff" * 10 + b"\0" + bytes((bcd(t // 4500), bcd(t // 75 % 60), bcd(t % 75), 2)) + SUB + dados
    return s + (edc(s[16:]) if 135000 <= i < 135100 else bytes(4)) + bytes(276)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    os.makedirs(sys.argv[1], exist_ok=True)
    arq = os.path.join(sys.argv[1], "test.bin")
    if os.path.exists(arq) and os.path.getsize(arq) == N * 2352:
        with open(arq, "rb") as f:                      # feito por uma versão anterior deste programa?
            f.seek(16 * 2352)
            if f.read(2352) == setor(16):
                return
    with open(arq + ".tmp", "wb", buffering=1 << 22) as f:
        for i in range(N):
            f.write(setor(i))
    os.replace(arq + ".tmp", arq)


if __name__ == "__main__":
    main()
