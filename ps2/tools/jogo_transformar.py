"""O que é deste jogo no transformar_gerado.py do kit (kit/ps1/ferramentas/)."""
EXE = 'SLUS_004.02'
VWAIT = '80085B20'    # V48: v_wait da libetc
V55 = True            # laço da luta 800508C4 (runtime/nativo_ganchos.c)
R0_ZERO = False       # V63 ainda não testado no Tekken 3
# 0.58.0: o jogo testa t0 logo depois do mfc2 que o carrega (ordem dos polígonos de dupla face); o PS1 vê o valor velho
ATRASO = (('800374FC', '80037500'), ('80037728', '8003772C'))
