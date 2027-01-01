#!/usr/bin/env python3
"""disco_ps1.py — mapa de um disco de PS1 e troca de arquivo no lugar, para testar mudança no jogo original.

  disco_ps1.py mapa   <disco.bin> [--curto]
      Lista os arquivos na ordem do disco, com o tipo REAL de cada um (lido dos setores, não do diretório):
      dados, vídeo, áudio XA com os canais. Mostra setores com conteúdo fora de qualquer arquivo e quais
      programas do disco guardam posições de arquivo escritas dentro deles (jogo que não pode mudar de lugar).
  disco_ps1.py trocar <disco.bin> <ARQUIVO/NO/DISCO> <arquivo novo> <saida.bin>
      Copia o disco e põe o arquivo novo no lugar do antigo, sem mover mais nada. Refaz EDC e ECC.
      O novo tem de caber nos setores do antigo. Só arquivo de dados (não serve para XA e vídeo).
  disco_ps1.py conferir <disco.bin> [quantos]
      Refaz EDC/ECC de setores espalhados pelo disco e compara com os que estão gravados.

O disco de entrada é aberto só para leitura. Precisa do .bin de 2352 bytes por setor.
Código nosso; EDC e ECC escritos a partir da norma ECMA-130. Ideia de olhar o disco assim: mkpsxiso/dumpsxiso.
"""
import os, shutil, struct, sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'ps1/ferramentas'))
from disco_iso import SETOR as SET, SINC as SYNC, Disco  # noqa: E402

# ---- EDC (soma de conferência) e ECC (correção) do setor Modo 2 Forma 1
EDC = []
for i in range(256):
    for _ in range(8):
        i = i >> 1 ^ (0xD8018001 if i & 1 else 0)
    EDC.append(i)
DOBRO = [(i << 1) ^ (0x11D if i & 0x80 else 0) for i in range(256)]     # multiplica por 2 em GF(256)
DIV3 = [0] * 256
for i in range(256):
    DIV3[i ^ DOBRO[i]] = i


def edc(d):
    c = 0
    for x in d:
        c = c >> 8 ^ EDC[(c ^ x) & 255]
    return struct.pack('<I', c)


def paridade(b, colunas, linhas, passo_col, passo_lin):
    p1, p2 = bytearray(colunas), bytearray(colunas)
    total = colunas * linhas
    for c in range(colunas):
        k = (c >> 1) * passo_col + (c & 1)
        a = s = 0
        for _ in range(linhas):
            a = DOBRO[a ^ b[k]]
            s ^= b[k]
            k = (k + passo_lin) % total
        p1[c] = DIV3[DOBRO[a] ^ s]
        p2[c] = p1[c] ^ s
    return bytes(p1 + p2)


def fechar(setor):
    """Devolve o setor Forma 1 com EDC e ECC refeitos (o endereço conta como zero no Modo 2)."""
    s = bytearray(setor)
    s[2072:2076] = edc(s[16:2072])
    b = bytearray(4) + s[16:2352]
    b[2064:2236] = paridade(b, 86, 24, 2, 86)       # P
    b[2236:2340] = paridade(b, 52, 43, 86, 88)      # Q (cobre também o P)
    s[16:2352] = b[4:2340]
    return bytes(s)


def tipo(s):
    if s[:12] != SYNC:
        return 'audio-cd'
    sub = s[18]
    if sub & 0x20 and sub & 0x04:
        return 'xa:%d.%d' % (s[16], s[17])
    if s[24:28] == b'\x60\x01\x01\x80':
        return 'video'
    if sub & 0x20:
        return 'vazio' if not any(s[24:2348]) else 'forma2'
    return 'dados'


def resumo(d, l, n):
    c = Counter()
    for i in range(l, min(l + n, d.n)):
        c[tipo(d.cru(i))] += 1
    xa = sorted((k[3:] for k in c if k.startswith('xa:')), key=lambda x: [int(y) for y in x.split('.')])
    partes = ['%s %d' % (k, v) for k, v in c.most_common() if not k.startswith('xa:')]
    if xa:
        q = sum(v for k, v in c.items() if k.startswith('xa:'))
        partes.append('XA %d (%d canais: %s)' % (q, len(xa), ' '.join(xa[:16]) + (' ...' if len(xa) > 16 else '')))
    if l + n > d.n:
        partes.append('%d setores fora deste .bin (faixa de áudio)' % (l + n - max(l, d.n)))
    return ', '.join(partes)


def mapa(nome, curto):
    d = Disco(nome)
    arq = [a for a in d.arq if not a[3]]
    print('%d setores, %d arquivos, %d pastas' % (d.n, len(arq), len(d.arq) - len(arq)))
    ocup = bytearray(d.n)
    for l in d.fs:
        ocup[l] = 1
    for c, l, t, _, _ in arq:
        n = max(1, (t + 2047) // 2048)
        for i in range(l, min(l + n, d.n)):
            ocup[i] = 1
        if not curto:
            print('%7d %6d  %-28s %s' % (l, n, c, resumo(d, l, n)))
    # setores com conteúdo que nenhum arquivo cobre (os 23 primeiros são licença, descritores e tabelas)
    ini, achou = None, 0
    for i in range(24, d.n + 1):
        cheio = i < d.n and not ocup[i] and any(d.cru(i)[24:2072])
        if cheio and ini is None:
            ini = i
        elif not cheio and ini is not None:
            achou += 1
            print('FORA DE ARQUIVO: setores %d a %d: %s' % (ini, i - 1, resumo(d, ini, i - ini)))
            ini = None
    if not achou:
        print('Nenhum setor com conteúdo fora dos arquivos.')
    # posições de arquivo escritas dentro de programas do jogo
    pos = {l: c for c, l, t, _, _ in arq if l > 255}
    nada = True
    for c, l, t, _, _ in arq:
        if t > 2 << 20 or l + (t + 2047) // 2048 > d.n:
            continue
        b = d.ler(l, t)
        w = struct.unpack('<%dI' % (len(b) // 4), b[:len(b) // 4 * 4])
        alvo = {x for x in w if x in pos}
        if len(alvo) >= max(3, len(pos) // 10):
            nada = False
            o = next(i for i, x in enumerate(w) if x in pos) * 4
            print('POSIÇÃO FIXA: %s guarda o setor de %d dos %d arquivos (1ª em 0x%X)' % (c, len(alvo), len(pos), o))
    if nada:
        print('Não vi tabela de setores solta em arquivo de até 2 MB (o jogo pode guardar em outro formato).')


def trocar(nome, alvo, novo, saida):
    d = Disco(nome)
    alvo = alvo.upper().strip('/')
    e = d.achar(alvo)
    if not e:
        sys.exit('disco_ps1: %s não está no disco' % alvo)
    if os.path.exists(saida):
        sys.exit('disco_ps1: %s já existe; escolha outro nome' % saida)
    c, l, t, _, reg = e
    b = open(novo, 'rb').read()
    n = (t + 2047) // 2048
    if len(b) > n * 2048:
        sys.exit('disco_ps1: o novo tem %d bytes e só cabem %d' % (len(b), n * 2048))
    if any(tipo(d.cru(l + i)) != 'dados' for i in range(n)):
        sys.exit('disco_ps1: %s tem áudio ou vídeo; esta troca é só para dados' % c)
    b2 = b.ljust(n * 2048, b'\0')
    shutil.copyfile(nome, saida)
    mudou = 0
    with open(saida, 'r+b') as o:
        for i in range(n):
            s = d.cru(l + i)
            if s[24:2072] != b2[i * 2048:i * 2048 + 2048]:
                o.seek((l + i) * SET)
                o.write(fechar(s[:24] + b2[i * 2048:i * 2048 + 2048] + s[2072:]))
                mudou += 1
        if len(b) != t:                                 # tamanho novo no registro da pasta (nas duas ordens)
            ls = reg // SET
            s = bytearray(d.cru(ls))
            p = reg % SET + 10
            s[p:p + 8] = struct.pack('<I', len(b)) + struct.pack('>I', len(b))
            o.seek(ls * SET)
            o.write(fechar(s))
    print('%s: %d de %d setores mudaram; %s pronto' % (c, mudou, n, saida))


def conferir(nome, quantos):
    d = Disco(nome)
    ok = ruim = 0
    for i in range(16, d.n, max(1, d.n // quantos)):
        s = d.cru(i)
        if tipo(s) in ('dados', 'video') and s[15] == 2 and not s[18] & 0x20:
            if fechar(s) == s:
                ok += 1
            else:
                ruim += 1
    print('%s: %d setores conferem, %d não' % (os.path.basename(nome), ok, ruim))


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) >= 2 and a[0] == 'mapa':
        mapa(a[1], '--curto' in a)
    elif len(a) == 5 and a[0] == 'trocar':
        trocar(*a[1:])
    elif len(a) in (2, 3) and a[0] == 'conferir':
        conferir(a[1], int(a[2]) if len(a) == 3 else 2000)
    else:
        sys.exit(__doc__)
