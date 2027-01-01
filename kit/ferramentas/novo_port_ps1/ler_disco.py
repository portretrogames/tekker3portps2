#!/usr/bin/env python3
"""ler_disco.py <imagem .cue|.bin> <pasta referencia/<id>>  (novo_port_ps1.sh, etapa preparar)

Lê o disco do PS1: SYSTEM.CNF -> EXE (também dentro de pasta), extrai o EXE em
<ref>/disc/, acha as faixas (dados + áudio) e grava <ref>/identidade.env com
EXE, volume, faixas, tamanhos em setores e CRC32 (para o criador do jogador).
Não copia o disco: só lê.
"""
import hashlib, os, re, struct, sys, zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../ps1/ferramentas"))
from disco_iso import Disco  # noqa: E402

img, ref = os.path.realpath(sys.argv[1]), sys.argv[2]
os.makedirs(os.path.join(ref, "disc"), exist_ok=True)
faixas = []   # (arquivo, tipo)
if img.lower().endswith(".cue"):
    base = os.path.dirname(img); atual = None
    for l in open(img, encoding="latin1"):
        m = re.match(r'\s*FILE\s+"(.*)"\s+BINARY', l, re.I)
        if m:
            atual = os.path.join(base, m.group(1))
            if not os.path.exists(atual):   # nome errado no .cue: o maior .bin da pasta
                bins = sorted((os.path.getsize(os.path.join(base, f)), f)
                              for f in os.listdir(base) if f.lower().endswith(".bin"))
                if not bins: sys.exit("ERRO: o .cue cita %s e não há .bin na pasta" % m.group(1))
                atual = os.path.join(base, bins[-1][1])
            continue
        m = re.match(r'\s*TRACK\s+(\d+)\s+(\S+)', l, re.I)
        if m: faixas.append((atual, m.group(2).upper()))
elif img.lower().endswith((".bin", ".img")):
    faixas = [(img, "MODE2/2352")]
elif img.lower().endswith(".iso"):
    sys.exit("ERRO: .iso de 2048 bytes perde o áudio XA. Use a imagem .bin/.cue (2352).")
else:
    sys.exit("ERRO: formato não aceito: " + img)
if not faixas or faixas[0][1] == "AUDIO": sys.exit("ERRO: a 1ª faixa não é de dados")
dados = os.path.realpath(faixas[0][0])
audio = [f for f, t in faixas if t == "AUDIO"]
mesma = [f for f in audio if os.path.realpath(f) == dados]
cd_sep = []
for a in audio:
    r = os.path.realpath(a)
    if r != dados and r not in cd_sep: cd_sep.append(r)
tam = os.path.getsize(dados)
if tam % 2352: sys.exit(f"ERRO: {dados} não tem 2352 bytes/setor (tamanho {tam})")
d = Disco(dados)
exe, bexe = d.executavel()
exe = exe.split("/")[-1].upper()
if bexe[:8] != b"PS-X EXE": sys.exit(f"ERRO: {exe} não é PS-X EXE")
open(os.path.join(ref, "disc", exe), "wb").write(bexe)
pc0, gp, dest, tsize = struct.unpack("<IIII", bexe[0x10:0x20])
vol = d.pvd[40:72].decode("latin1").strip()

def crc(p):
    c = 0
    with open(p, "rb") as g:
        while True:
            b = g.read(1 << 22)
            if not b: return c
            c = zlib.crc32(b, c)
setores = lambda p: os.path.getsize(p) // 2352
t1 = setores(dados)
t2 = setores(cd_sep[0]) if cd_sep else 0
t3 = setores(cd_sep[1]) if len(cd_sep) > 1 else 0
serial = re.sub(r"[_.]", "", exe[:4]) + "-" + re.sub(r"\D", "", exe)
with open(os.path.join(ref, "identidade.env"), "w") as o:
    o.write(f'EXE="{exe}"\nSERIAL="{serial}"\nVOLUME="{vol}"\nMD5_EXE="{hashlib.md5(bexe).hexdigest()}"\n'
            f'ENTRY="0x{pc0:08X}"\nCARGA="0x{dest:08X}"\nTEXTO="0x{tsize:08X}"\n'
            f'DADOS="{dados}"\nBIN_REDUMP="{os.path.basename(dados)}"\n'
            f'CDDA="{cd_sep[0] if cd_sep else ""}"\nCDDA_REDUMP="{os.path.basename(cd_sep[0]) if cd_sep else ""}"\n'
            f'N_AUDIO="{len(audio)}"\nAUDIO_NA_MESMA="{len(mesma)}"\n'
            f'SET1="{t1}"\nSET2="{t2}"\nSET3="{t3}"\n'
            f'SET1_CRC="0x{crc(dados):08X}"\nSET2_CRC="0x{(crc(cd_sep[0]) if cd_sep else 0):08X}"\n')
print(f"   EXE {exe} ({serial})  volume {vol}  entrada 0x{pc0:08X}  carga 0x{dest:08X}  texto {tsize} bytes")
print(f"   faixa de dados {os.path.basename(dados)} ({t1} setores); faixas de áudio: {len(audio)}")
if mesma:
    print("   AVISO: há faixa de áudio dentro do mesmo .bin dos dados; separe as faixas (binmerge -s / bchunk) para o CD-DA tocar.")
if len(cd_sep) > 1:
    print(f"   AVISO: {len(cd_sep)} faixas de áudio; o port toca só a 1ª ({os.path.basename(cd_sep[0])}).")
