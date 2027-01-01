#!/usr/bin/env python3
"""Monta o Criar_Tekken3_PS2.html (atalho; V62).

O criador agora é o comum do kit (kit/ferramentas/criador/montar_criador.py, kit 0.13.0), com os nomes em
ps2/criador/criador.json e a parte do disco em ps2/criador/jogo.js. O "make pacote" chama o do kit direto.

Uso (de dentro de Codigo/ps2, depois do "make pacote"):
    python3 tools/montar_criador.py [saida.html]
"""
import re
import subprocess
import sys
from pathlib import Path

PS2 = Path(__file__).resolve().parent.parent
versao = re.search(r'#define JOGO_VERSAO_NUM\s+"([^"]+)"', (PS2 / "runtime" / "jogo.h").read_text(encoding="utf-8"))
if not versao:
    raise SystemExit("não achei JOGO_VERSAO_NUM em runtime/jogo.h")
saida = sys.argv[1] if len(sys.argv) > 1 else str(PS2 / "build" / "pacote" / "Criar_Tekken3_PS2.html")
sys.exit(subprocess.call([sys.executable, str(PS2.parent / "kit" / "ferramentas" / "criador" / "montar_criador.py"),
                          "--config", str(PS2 / "criador" / "criador.json"), "--jogo-js", str(PS2 / "criador" / "jogo.js"),
                          "--elf", str(PS2 / "build" / "pacote" / "APPS" / "TEKKEN3" / "tekken3.elf"),
                          "--leia-me", str(PS2 / "pacote" / "LEIA-ME.txt"), "--versao", versao.group(1), "--saida", saida]))
