#!/usr/bin/env python3
"""preencher_modelo.py <Codigo/<id>> <identidade.env> <EXE do Tekken 3> --id X --nome N --tela T [--sem-v56]

(novo_port_ps1.sh, etapa ps2) Troca os marcadores @...@ do modelo
kit/modelos/port_ps1_recomp pelos valores do jogo. Acha duas rotinas da Psy-Q
pelos bytes das do Tekken 3 (instruções com endereço/constante mascarados):
  v_wait da libetc (80085B20 no Tekken; ajuste V48, VWAIT em tools/jogo_transformar.py)
  tratador do VBlank da libpad (80092D34 no Tekken; JOGO_PAD_VBLANK do jogo.h)
"""
import argparse, os, re, shlex, struct, sys

ap = argparse.ArgumentParser()
ap.add_argument("pasta"); ap.add_argument("identidade"); ap.add_argument("exe_tekken")
ap.add_argument("--id", required=True); ap.add_argument("--nome", required=True)
ap.add_argument("--tela", required=True); ap.add_argument("--sem-v56", action="store_true")
a = ap.parse_args()

ident = {}
for l in open(a.identidade, encoding="utf-8"):
    if "=" in l:
        k, v = l.rstrip("\n").split("=", 1)
        ident[k] = shlex.split(v)[0] if v else ""

def norm(w):
    op = w >> 26
    if op in (2, 3): return w & 0xFC000000
    if op in (0x0F, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x20, 0x21, 0x23, 0x24, 0x25, 0x28, 0x29, 0x2B):
        return w & 0xFFFF0000
    return w
t = open(a.exe_tekken, "rb").read()
d = open(os.path.join(os.path.dirname(a.identidade), "disc", ident["EXE"]), "rb").read()
carga = struct.unpack_from("<I", d, 0x18)[0]
n = (len(d) - 0x800) // 4
ws = [norm(w) for w in struct.unpack_from("<%dI" % n, d, 0x800)]
def acha(end, tam, minimo):
    ref = [norm(w) for w in struct.unpack_from("<%dI" % tam, t, end - 0x80010000 + 0x800)]
    best = max((sum(1 for x, y in zip(ws[k:k + tam], ref) if x == y), k) for k in range(n - tam))
    return "%08X" % (carga + 4 * best[1]) if best[0] >= minimo else None
vwait, padvb = acha(0x80085B20, 20, 16), acha(0x80092D34, 24, 22)
print("   v_wait: %s   VBlank da libpad: %s" % (vwait or "não achado", padvb or "não achado"))

up, lo = a.id.upper(), a.id
cdda = ident.get("CDDA", "")
v = {
    "@EXE@": ident["EXE"], "@SERIAL@": ident["SERIAL"], "@BIN_REDUMP@": ident["BIN_REDUMP"],
    "@CDDA_REDUMP@": ident.get("CDDA_REDUMP") or f"{up}_2.BIN",
    "@CDDA@": (f'#define JOGO_CDDA_NOMES  JOGO_CDDA_REDUMP, "../" JOGO_CDDA_REDUMP, "{up}_2.BIN"'
               if cdda else "/* (sem faixa de áudio CD-DA neste disco) */"),
    "@NOME@": a.nome, "@TELA@": a.tela, "@UP@": up, "@LO@": lo, "@CAM@": up[0] + lo[1:],
    # 0.57.0: só letras (o criador recusa número aqui: um --id "re2" ou "ff7" parava no pacote)
    "@ISO_ID@": (re.sub("[^A-Z]", "", up) + "XXXX")[:4] + "_001.01",
    "@PADVB@": ("0x%su   /* libpad: tratador do VBlank (achado pelos bytes do 80092D34 do Tekken 3) */" % padvb
                if padvb else "0x00000000u   /* não achado: o io.c só não adianta as esperas */"),
    "@VWAIT@": vwait or "__nao_achado__",
    "@T1@": ident["SET1"], "@T2@": ident["SET2"], "@T3@": ident["SET3"],
    "@T1_CRC@": ident["SET1_CRC"], "@T2_CRC@": ident["SET2_CRC"],
}
for raiz, _, arqs in os.walk(a.pasta):
    for nome in arqs:
        p = os.path.join(raiz, nome)
        if os.path.islink(p): continue
        try: s = open(p, encoding="utf-8").read()
        except UnicodeDecodeError: continue
        r = s
        for k, x in v.items(): r = r.replace(k, x)
        if r != s: open(p, "w", encoding="utf-8").write(r)

if a.sem_v56:
    # kit 0.41: o motor é do kit (ps1/ferramentas/transformar_gerado.py); o jogo só diz que não quer
    p = os.path.join(a.pasta, "tools/jogo_transformar.py")
    with open(p, "a", encoding="utf-8") as f:
        f.write("\n# --sem-v56: pilhas trocadas à mão, $sp usado como dado\nPILHA_DIRETA = False\n")
    print("   V56 desligado")

sobra = set()
for raiz, _, arqs in os.walk(a.pasta):
    for nome in arqs:
        p = os.path.join(raiz, nome)
        if os.path.islink(p): continue
        try: sobra |= set(re.findall(r"@[A-Z_0-9]+@", open(p, encoding="utf-8").read()))
        except UnicodeDecodeError: pass
if sobra: sys.exit("ERRO: marcadores sem valor: " + " ".join(sorted(sobra)))
