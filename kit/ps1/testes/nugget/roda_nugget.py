#!/usr/bin/env python3
"""roda_nugget.py — roda os testes do nugget pelo nugget_test (ver nugget_test.c) e mostra o que passa e o que falha.

  roda_nugget.py <nugget_test> <pasta do nugget> [grupo/teste ...] [--disco PASTA] [--det]

Cada caso (CESTER_TEST) roda sozinho, num processo só dele: um caso que trava ou para o kit não esconde os outros.
Sem nomes roda a lista PADRAO; ficam fora os que não têm como ser julgados no PC (motivos no README.md de ps1/testes).
--det mostra a mensagem de cada falha. Código de saída: 0 se só falhou o que está em nugget_falhas.txt.
"""
import concurrent.futures as cf, glob, os, re, subprocess, sys

AQUI = os.path.dirname(os.path.abspath(__file__))
PADRAO = """timers/timers timers/irq-modes dma/dma dma/edges dma/ram-edge bios/kernel-objects bios/kernel-heap
bios/kernel-lib bios/libc-conformance bios/kernel-conformance cpu/cpu cpu/opcodes cpu/load-delay cpu/lwl-cases
libc/libc cdrom/commands cdrom/reading""".split()
LIMITE = "150"                                  # milhões de instruções por caso


def casos(pasta):
    """nomes dos casos nos fontes do teste, na ordem; casos pulados de propósito (PCSX_TESTS) ficam de fora"""
    nomes, vistos = [], set()

    def ler(arq):
        if arq in vistos or not os.path.exists(arq):
            return
        vistos.add(arq)
        txt = open(arq, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r'^(?:#include "([^"]+\.c)"|CESTER_TEST\(\s*(\w+))', txt, re.M):
            if m.group(1):
                ler(os.path.join(os.path.dirname(arq), m.group(1)))
            elif m.group(2) not in nomes:
                nomes.append(m.group(2))
    for arq in sorted(glob.glob(os.path.join(pasta, "*.c"))):
        ler(arq)
    return nomes


def rodar(prog, exe, extra, args):
    try:
        r = subprocess.run([prog, exe, "--limite", LIMITE, *extra, "--cester-nocolor", "--cester-noisolation", *args],
                           capture_output=True, timeout=120)
        return r.stdout.decode("latin-1")
    except subprocess.TimeoutExpired as e:
        return (e.stdout or b"").decode("latin-1") + "\nNUGGET: TEMPO esgotado\n"


def veredito(txt):
    m = re.search(r"Synthesis: (\w+) Tests: (\d+) \| Passing: (\d+) \| Failing: (\d+)", txt)
    if m:
        if m.group(1) == "SUCCESS" and int(m.group(3)) > 0:
            return "passou", ""
        if int(m.group(4)) > 0:
            return "falhou", "; ".join(re.findall(r"^EvaluationError (.*)$", txt, re.M))
        return "pulado", ""
    m = re.search(r"^NUGGET: (.*)$", txt, re.M)
    return "parou", m.group(1) if m else "sem veredito"


def main():
    a = sys.argv[1:]
    det = "--det" in a
    a = [x for x in a if x != "--det"]
    extra = []
    if "--disco" in a:
        i = a.index("--disco")
        extra = ["--disco", os.path.join(a[i + 1], "")]
        del a[i:i + 2]
    if len(a) < 2:
        sys.exit(__doc__)
    prog, raiz, lista = os.path.abspath(a[0]), a[1], a[2:] or PADRAO
    if not extra and not a[2:]:
        lista = [t for t in lista if not t.startswith("cdrom/")]
        print("sem --disco: os testes cdrom/ não rodam")
    aceitas = {}
    arq = os.path.join(AQUI, "nugget_falhas.txt")
    if os.path.exists(arq):
        for l in open(arq, encoding="utf-8"):
            p = l.split("#", 1)[0].split()
            if len(p) >= 2:
                aceitas[(p[0], p[1])] = True
    novas, ok_agora, tot = [], [], {}
    with cf.ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as ex:
        fut = []
        for t in lista:
            pasta = os.path.join(raiz, "tests", t)
            exe = glob.glob(os.path.join(pasta, "*.ps-exe"))
            if not exe:
                print(f"{t}: sem .ps-exe (compilar antes)")
                novas.append((t, "-"))
                continue
            for c in casos(pasta):
                fut.append((t, c, ex.submit(rodar, prog, exe[0], extra, ["--cester-test=" + c])))
        for t, c, f in fut:
            v, msg = veredito(f.result())
            tot.setdefault(t, {}).setdefault(v, []).append((c, msg))
            ruim, esperada = v in ("falhou", "parou"), (t, c) in aceitas or (t, "*") in aceitas
            if ruim and not esperada:
                novas.append((t, c))
            if not ruim and (t, c) in aceitas:
                ok_agora.append((t, c))
    for t in lista:
        r = tot.get(t, {})
        n = {k: len(r.get(k, [])) for k in ("passou", "falhou", "parou", "pulado")}
        print(f"{t:26s} passou {n['passou']:3d}  falhou {n['falhou']:3d}  parou {n['parou']:3d}  pulado {n['pulado']:3d}")
        if det:
            for k in ("falhou", "parou"):
                for c, msg in r.get(k, []):
                    print(f"    {k} {c}: {msg[:300]}")
    s = {k: sum(len(r.get(k, [])) for r in tot.values()) for k in ("passou", "falhou", "parou", "pulado")}
    print("TOTAL", " ".join(f"{k}={v}" for k, v in s.items()))
    for t, c in ok_agora:
        print(f"aviso: {t} {c} passou e está em nugget_falhas.txt (tirar de lá)")
    if novas:
        print(f"{len(novas)} falha(s) fora da lista de nugget_falhas.txt:", " ".join(f"{t}:{c}" for t, c in novas[:40]))
    return 1 if novas else 0


if __name__ == "__main__":
    sys.exit(main())
