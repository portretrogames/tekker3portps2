#!/usr/bin/env python3
"""Monta o Criar_<Jogo>_PS2.html de um port: um arquivo só, que abre em qualquer navegador, com o núcleo
comum (nucleo.js), o jogo.js do port, o ELF e o LEIA-ME embutidos. Não usa nada do jogo.
(ps2-port-kit 0.13.0; veio do tools/montar_criador.py do Tekken 3.)

Uso (de dentro do port, depois de gerar o ELF do pacote):
    python3 kit/ferramentas/criador/montar_criador.py --config ps2/criador/criador.json \\
        --jogo-js ps2/criador/jogo.js --elf build/pacote/APPS/TEKKEN3/tekken3.elf \\
        --leia-me pacote/LEIA-ME.txt --versao V62 --saida build/pacote/Criar_Tekken3_PS2.html

O criador.json tem: titulo, pasta, elf, iso_id, iso_nome (obrigatórios) e title_cfg, nome_arquivo,
iso_volume, iso_vmode, leia_me, site, issues, aviso_legal (opcionais). Ver README.md desta pasta.
"""
import argparse
import base64
import gzip
import hashlib
import json
import re
import sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent


def js_seguro(nome, texto):
    if "</script" in texto.lower() or "@@" in texto:
        raise SystemExit(f"{nome} não pode ter </script nem @@")
    return texto


def json_no_script(valor):
    # JSON dentro de um <script>: sem "</" (fecharia o script) e sem "@" (as marcas)
    return json.dumps(valor, ensure_ascii=False).replace("</", "<\\/").replace("@", "\\u0040")


def ler_elf(caminho):
    elf = Path(caminho).read_bytes()
    if elf[:4] != b"\x7fELF":
        raise SystemExit(f"{caminho} não é um ELF")
    b64 = base64.b64encode(elf).decode()
    return hashlib.sha256(elf).hexdigest(), "\n".join(b64[i:i + 120] for i in range(0, len(b64), 120))


def conferir_edicoes(config, edicoes, dadas):
    """Uma edição do criador.json para cada --edicao ID=ELF (a primeira é a do --elf). Devolve [(id, elf)]."""
    for e in edicoes:
        if not re.fullmatch(r"[a-z0-9]{1,12}", e.get("id") or "") or not e.get("nome"):
            raise SystemExit(f"{config}: cada edição precisa de 'id' (a-z, 0-9) e 'nome'")
        if re.search(r'[\\/:*?"<>|\x00-\x1f]', e.get("iso_nome") or ""):
            raise SystemExit(f"{config}: iso_nome da edição com letra que o FAT32 não aceita")
    ids = [e["id"] for e in edicoes]
    pares = [d.partition("=")[::2] for d in dadas]
    if len(set(ids)) != len(ids) or sorted(p[0] for p in pares) != sorted(ids[1:]):
        raise SystemExit(f"{config}: as edições são {ids or 'nenhuma'}; passe um --edicao ID=ELF para cada uma depois da primeira")
    return pares


def abertura(config, cfg):
    """0.72.0: o código e a rede da abertura em 640x448 (pasta abertura/), se o criador.json tiver "abertura"."""
    ab = cfg.get("abertura")
    if not ab:
        return ""
    if not isinstance(ab.get("arquivo"), str) or any(type(ab.get(k)) is not int or ab[k] < 1 for k in ("inicio", "quadros", "largura", "altura", "adiante_kb")):
        raise SystemExit(f"{config}: 'abertura' precisa de arquivo, inicio, quadros, largura, altura e adiante_kb")
    d = AQUI / "abertura"
    codigo = "".join(js_seguro(n, (d / n).read_text(encoding="utf-8")) for n in ("disco.js", "mpeg2.js", "rede.js", "abertura.js"))
    b = base64.b64encode(gzip.compress((d / "imagem.pesos").read_bytes(), 9, mtime=0)).decode()
    pesos = "\n".join(b[i:i + 120] for i in range(0, len(b), 120))
    rede = (d / "imagem.param").read_text(encoding="utf-8")
    return (f'\n<script id="abertura-rede" type="text/plain">{rede}</script>\n<script id="abertura-pesos" type="application/octet-stream">\n{pesos}\n</script>'
            f"\n<script>\n{codigo}</script>")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--config", required=True)
    ap.add_argument("--jogo-js", required=True)
    ap.add_argument("--elf", required=True)
    ap.add_argument("--edicao", action="append", default=[], metavar="ID=ELF",
                    help="ELF de cada edição do criador.json além da primeira, que é o --elf (0.66.3)")
    ap.add_argument("--leia-me", help="LEIA-ME.txt que vai na pasta APPS (opcional)")
    ap.add_argument("--versao", required=True, help="versão mostrada (ex.: V62)")
    ap.add_argument("--saida", required=True)
    a = ap.parse_args()

    cfg = json.loads(Path(a.config).read_text(encoding="utf-8"))
    for k in ("titulo", "pasta", "elf", "iso_id", "iso_nome"):
        if not cfg.get(k):
            raise SystemExit(f"{a.config}: falta '{k}'")
    if not re.fullmatch(r"[A-Z]{4}_[0-9]{3}\.[0-9]{2}", cfg["iso_id"]):
        raise SystemExit(f"{a.config}: iso_id no formato ABCD_000.01")
    if not re.fullmatch(r"[A-Z0-9_]{1,32}", cfg["pasta"]):
        raise SystemExit(f"{a.config}: pasta só com A-Z, 0-9 e _")
    if re.search(r'[\\/:*?"<>|\x00-\x1f]', cfg["iso_nome"]):
        raise SystemExit(f"{a.config}: iso_nome com letra que o FAT32 não aceita")
    for k in ("elf", "leia_me"):   # 0.13.3: a mesma regra do nomeSimples do nucleo.js
        n = cfg.get(k)
        if n is not None and (n in (".", "..") or len(n) > 120 or re.search(r'[\\/:*?"<>|\x00-\x1f]', n)
                              or n != n.strip() or n.endswith(".")):
            raise SystemExit(f"{a.config}: '{k}' não é um nome de arquivo simples")
    sha, b64 = ler_elf(a.elf)
    elfs = conferir_edicoes(a.config, cfg.get("edicoes") or [], a.edicao)
    # os ELFs das outras edições vão em <script> próprios, decodificados só quando escolhidos
    extras = ""
    for ident, caminho in elfs:
        s, b = ler_elf(caminho)
        extras += f'\n<script id="elf-{ident}" data-sha="{s[:16]}" type="application/octet-stream">\n{b}\n</script>'
    leia = Path(a.leia_me).read_text(encoding="utf-8").replace("\r\n", "\n").replace("\n", "\r\n") if a.leia_me else ""
    jogo = js_seguro(a.jogo_js, Path(a.jogo_js).read_text(encoding="utf-8"))
    if "JogoCriador" not in jogo:
        raise SystemExit(f"{a.jogo_js} precisa definir JogoCriador")
    nucleo = js_seguro("nucleo.js", (AQUI / "nucleo.js").read_text(encoding="utf-8"))
    html = (AQUI / "modelo.html").read_text(encoding="utf-8")
    trocas = {
        "/*@@NUCLEO@@*/": nucleo,
        "/*@@JOGO@@*/": jogo,
        "@@CFG_JSON@@": json_no_script(cfg),
        "@@LEIAME_JSON@@": json_no_script(leia),
        "@@ELF_B64@@": b64,
        "<!--@@ELFS_EDICOES@@-->": extras,
        "<!--@@ABERTURA@@-->": abertura(a.config, cfg),
        "@@ELF_SHA_CURTO@@": sha[:16],
        "@@VERSAO@@": a.versao.replace("&", "&amp;").replace("<", "&lt;"),
        "@@TITULO@@": cfg["titulo"].replace("&", "&amp;").replace("<", "&lt;"),
    }
    for marca, valor in trocas.items():
        if marca not in html:
            raise SystemExit(f"marca {marca} não encontrada no modelo")
        html = html.replace(marca, valor)
    if "@@" in html:
        raise SystemExit("sobrou marca sem trocar")
    saida = Path(a.saida)
    saida.parent.mkdir(parents=True, exist_ok=True)
    saida.write_text(html, encoding="utf-8", newline="\n")
    print(f"{saida} ({saida.stat().st_size // 1024} KB, port {a.versao}, ELF {sha[:16]})")


if __name__ == "__main__":
    sys.exit(main())
