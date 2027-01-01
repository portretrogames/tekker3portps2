#!/usr/bin/env python3
"""Ícone do save no Memory Card do PS2 (runtime/cartao_icone.h).

V62: o gerador agora é do kit (kit/ferramentas/gerar_icone.py, kit 0.12.0, igual para todos os ports);
aqui ficam só os valores do Tekken 3. A saída é a mesma de antes, byte a byte.
"""
import subprocess
import sys
from pathlib import Path

PS2 = Path(__file__).resolve().parent.parent
KIT = PS2.parent / "kit" / "ferramentas" / "gerar_icone.py"
sys.exit(subprocess.call([sys.executable, str(KIT),
                          "--rotulo", "T3", "--titulo", "Tekken 3", "--nome", "t3ps2.icn",
                          "--versao", "T3ICON1", "--prefixo", "T3",
                          "--saida", str(PS2 / "runtime" / "cartao_icone.h")]))
