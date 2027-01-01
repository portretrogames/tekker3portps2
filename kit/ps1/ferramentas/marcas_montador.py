#!/usr/bin/env python3
"""marcas_montador.py - diz que faixa de versão do ASPSX (montador da Sony) deixou marcas num executável de PS1 e
lista as cargas em lugares onde o GCC + ASPSX nunca as põe (sinal de rotina escrita à mão).

uso: python3 -I ps1/ferramentas/marcas_montador.py [--lista] EXE [EXE...]        (só lê; aceita PS-X EXE e, com --base 0x..., binário puro)
Regras medidas pelo projeto maspsx nos ASPSX de verdade (tabela "Known Differences"); código escrito do zero para o
ps2-port-kit em 31/12/2026. As contagens misturam o jogo e as bibliotecas da Sony, que vêm montadas com outra versão:
por isso a saída também separa por faixa de endereço (--faixas N). Dado tomado por código dá alarme falso: conferir."""
import struct, sys, collections

def carrega(w):
    op, s, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
    return rt if 0x20 <= op <= 0x26 or (op == 0x10 and s == 0) or (op == 0x12 and s in (0, 2)) else 0

def le(w):
    op, rs, rt, f = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 63
    if op == 0:
        if f in (0, 2, 3): return {rt}
        if f in (8, 9, 0x11, 0x13): return {rs}
        if f in (0x10, 0x12, 0x0c, 0x0d): return set()
        return {rs, rt}
    if op in (1, 6, 7) or 8 <= op <= 0x0e: return {rs}
    if op in (4, 5, 0x22, 0x26, 0x28, 0x29, 0x2a, 0x2b, 0x2e): return {rs, rt}
    if op in (0x10, 0x12): return {rt} if rs in (4, 6) else set()
    if 0x20 <= op <= 0x25 or op in (0x32, 0x3a): return {rs}
    return set()

def desvio(w):
    op, f = w >> 26, w & 63
    return 1 <= op <= 7 or (op == 0 and f in (8, 9))

MARCAS = [  # nome, o que quer dizer
 ('at_addiu',  '$at com lui/addiu/addu      -> até 2.21'),
 ('at_lo',     '$at com lui/addu/%lo        -> 2.30 ou mais nova'),
 ('nop_at',    'carga, nop, lui $at, grava  -> até 2.21'),
 ('sem_nop_at','carga, lui $at, grava       -> 2.30 ou mais nova'),
 ('li_ori',    'constante 1..32767 com ori  -> até 2.34'),
 ('li_addiu',  'constante 1..32767 com addiu-> 2.56 ou mais nova'),
 ('sltu_at',   'li $at,-n ; sltu            -> até 2.56'),
 ('sltiu_neg', 'sltiu com número negativo   -> 2.67 ou mais nova'),
 ('hilo_perto','mflo/mfhi e mult/div a menos de 2 instruções -> até 2.21'),
 ('hilo_longe','mflo/mfhi, nop, nop, mult/div -> 2.30 ou mais nova'),
 ('div_tge',   'divisão com tge             -> 2.05/2.08'),
 ('div_break', 'divisão com break 6         -> outras'),
 ('gp_dado',   'dado pelo $gp (-G)          -> 2.21 ou mais nova'),
 ('gp_la',     'endereço pelo $gp           -> 2.81 ou mais nova'),
]

def marcas(W, base, ini, fim):
    c = collections.defaultdict(list)
    for i in range(ini, min(fim, len(W) - 4)):
        w, x, y, z = W[i:i + 4]; a = base + 4 * i
        op, rs, rt, rd, f = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, w & 63
        if w >> 16 == 0x3c01:                                                   # lui $at
            if x >> 16 == 0x2421 and y & 0xffe0ffff == 0x00200821 and (z >> 21) & 31 == 1 and z >> 26 >= 0x20 and not z & 0xffff:
                c['at_addiu'].append(a)
            if x >> 26 == 0 and x & 0xffff == 0x0821 and 1 in ((x >> 21) & 31, (x >> 16) & 31) and (y >> 21) & 31 == 1 and y >> 26 >= 0x20:
                c['at_lo'].append(a)
        t = carrega(w)
        if t and op >= 0x20:
            if x == 0 and y >> 16 == 0x3c01 and z >> 26 in (0x28, 0x29, 0x2b) and (z >> 21) & 31 == 1 and (z >> 16) & 31 == t:
                c['nop_at'].append(a)
            if x >> 16 == 0x3c01 and y >> 26 in (0x28, 0x29, 0x2b) and (y >> 21) & 31 == 1 and (y >> 16) & 31 == t:
                c['sem_nop_at'].append(a)
        if op in (9, 13) and rs == 0 and rt > 1 and 0 < w & 0xffff < 0x8000:
            c['li_ori' if op == 13 else 'li_addiu'].append(a)
        if w >> 16 == 0x2401 and w & 0x8000 and x >> 26 == 0 and x & 0x7ff == 0x2b and (x >> 16) & 31 == 1: c['sltu_at'].append(a)
        if op == 11 and w & 0x8000: c['sltiu_neg'].append(a)
        if op == 0 and f in (0x10, 0x12) and w & 0x03ff07c0 == 0:
            md = lambda q: q >> 26 == 0 and q & 63 in (0x18, 0x19, 0x1a, 0x1b) and not q & 0xffc0
            if x == 0 and y == 0 and md(z): c['hilo_longe'].append(a)
            elif md(x) or (md(y) and not desvio(x)): c['hilo_perto'].append(a)
        if w == 0x00001770: c['div_tge'].append(a)
        if w == 0x0006000d: c['div_break'].append(a)
        if rs == 28 and rt != 28 and op in (0x20, 0x21, 0x23, 0x24, 0x25, 0x28, 0x29, 0x2b): c['gp_dado'].append(a)
        if op == 9 and rs == 28 and rt not in (28, 0): c['gp_la'].append(a)
    return c

def cargas_estranhas(W, base):
    """carga (lw/lh/lb/mfc0/mfc2/cfc2) no atraso de desvio, e carga cuja instrução seguinte lê o valor velho"""
    slot, velho = [], []
    for i in range(1, len(W) - 1):
        t = carrega(W[i])
        if not t: continue
        if desvio(W[i - 1]): slot.append(base + 4 * i)
        elif t in le(W[i + 1]) and not (W[i + 1] >> 26 in (0x22, 0x26) and carrega(W[i + 1]) == t and (W[i + 1] >> 21) & 31 != t):
            velho.append(base + 4 * i)
    return slot, velho

def main():
    arg = sys.argv[1:]; lista = '--lista' in arg; faixas = 1; base0 = None; nomes = []
    while arg:
        a = arg.pop(0)
        if a == '--faixas': faixas = int(arg.pop(0))
        elif a == '--base': base0 = int(arg.pop(0), 0)
        elif a != '--lista': nomes.append(a)
    if not nomes or '-h' in nomes or '--help' in nomes: sys.exit(__doc__)
    for n in nomes:
        d = open(n, 'rb').read()
        if d[:8] == b'PS-X EXE': base, d = struct.unpack_from('<I', d, 0x18)[0], d[0x800:]
        elif base0 is not None: base = base0
        else: sys.exit(n + ': não é PS-X EXE (use --base)')
        W = struct.unpack('<%dI' % (len(d) // 4), d[:len(d) & ~3])
        fim = max((i for i, w in enumerate(W) if w == 0x03e00008), default=len(W)) + 2
        print('\n== %s  codigo até %08X' % (n.split('/')[-1], base + 4 * fim))
        passo = -(-fim // faixas)
        cols = [marcas(W, base, k, min(k + passo, fim)) for k in range(0, fim, passo)]
        if faixas > 1: print('%-11s' % '' + ''.join('%7X' % ((base + 4 * k) & 0xffffff) for k in range(0, fim, passo)))
        for m, q in MARCAS: print('%-11s' % m + ''.join('%7d' % len(c[m]) for c in cols) + '   ' + q)
        slot, velho = cargas_estranhas(W[:fim], base)
        print('cargas no atraso de desvio: %d; cargas com leitura do valor velho logo depois: %d' % (len(slot), len(velho)))
        if lista:
            print(' atraso:', ' '.join('%08X' % a for a in slot)); print(' velho:', ' '.join('%08X' % a for a in velho))
if __name__ == '__main__': main()
