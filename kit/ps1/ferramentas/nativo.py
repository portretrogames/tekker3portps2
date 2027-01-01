#!/usr/bin/env python3
"""
nativo.py — traduz rotinas "folha" do executável do PS1 (sem jal/j, terminam
em jr $ra) para C nativo otimizado para o EE.

Diferente do código gerado pelo psxrecomp (CPS, registradores em cpu->gpr,
volta ao despacho a cada chamada e checagem de interrupção a cada desvio),
aqui:
  - os registradores do PS1 viram variáveis locais (o gcc aloca em registros);
  - a rotina inteira roda de uma vez (sem despacho, sem checar interrupção —
    a interrupção pendente é atendida no próximo despacho);
  - memória pelo caminho rápido de fast_memory.h (RAM, scratchpad, I/O) e
    GTE em linha (gte_regs.h) ou gte_execute.
Slot de atraso dos desvios: sim. Atraso de carga (0.58.0): a instrução que roda
logo depois de lb/lh/lw/lbu/lhu/mfc0/mfc2/cfc2 e lê o registrador carregado usa o
valor de antes da carga, como no PS1 (ex.: mfc2 no slot em 800374FC, lido em
80037500 no Tekken 3). O caso que não dá para traduzir sai com aviso na tela.

Uso: nativo.py <executável (PS-X EXE) ou .bin do disco> <saida.c> <inicio:fim> [...]
     (ou listas .txt; "inicio:fim lba:base" = rotina de overlay, só com o .bin)
"""
import re, struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from disco_iso import Disco
from soma_codigo import soma_codigo

BASE = 0x80010000      # só para EXE sem cabeçalho; com ele vale o endereço de carga (Rotina)


def ler_exe(caminho):
    """bytes do executável: um PS-X EXE solto, ou o do BOOT do SYSTEM.CNF de um .bin de 2352 bytes por setor"""
    d = open(caminho, 'rb').read(8)
    return open(caminho, 'rb').read() if d == b'PS-X EXE' else Disco(caminho).executavel()[1]


class Rotina:
    def __init__(self, exe, ini, fim, cod=None):
        self.exe, self.ini, self.fim, self.cod = exe, ini, fim, cod
        # 0.57.0: endereço de carga do cabeçalho. Antes era 0x80010000 fixo: num jogo que carrega em outro lugar
        # a tradução saía de outras instruções, sem aviso.
        self.base = struct.unpack('<I', exe[0x18:0x1C])[0] if exe and exe[:8] == b'PS-X EXE' else BASE

    def word(self, a):
        if self.cod is not None:                 # V48: overlay (bytes de ini a fim+4)
            o = a - self.ini
            return struct.unpack('<I', self.cod[o:o + 4])[0]
        o = 0x800 + a - self.base
        if o < 0x800 or o + 4 > len(self.exe):
            sys.exit('nativo: %08x fora do executavel (carregado em %08x)' % (a, self.base))
        return struct.unpack('<I', self.exe[o:o + 4])[0]


def ler_overlay(caminho, lba, base, ini, fim):
    """V48: bytes de [ini, fim+4) de um overlay que o jogo carrega do disco
    (setores de 2048 bytes a partir de 'lba', carregados em 'base').
    None se a entrada for só o executável (sem o disco não há overlay: o
    interpretador atende esses endereços)."""
    if ini < base or fim < ini or (ini | fim | base) & 3:
        sys.exit('nativo: faixa de overlay invalida %08x:%08x (base %08x)' % (ini, fim, base))
    out = bytearray()
    with open(caminho, 'rb') as f:
        if f.read(8) == b'PS-X EXE':
            return None
        a = ini
        while a < fim + 4:
            off = a - base
            s, o = lba + off // 2048, off % 2048
            n = min(2048 - o, fim + 4 - a)
            f.seek(s * 2352 + 24 + o)
            out += f.read(n)
            a += n
    if len(out) != fim + 4 - ini:
        sys.exit('nativo: overlay curto em %08x' % ini)
    return bytes(out)


_despejos = {}
def ler_despejo(caminho, ini, fim):
    """V70: bytes de [ini, fim+4) tirados de linhas "DIAG: mem A w0..w7"."""
    if caminho not in _despejos:
        m = {}
        for l in open(caminho, errors='replace'):
            r = re.match(r'DIAG: mem ([0-9a-f]{8})((?: [0-9a-f]{8}){8})', l)
            if r:
                a = int(r.group(1), 16)
                for k, w in enumerate(r.group(2).split()):
                    m[a + 4 * k] = int(w, 16)
        _despejos[caminho] = m
    m = _despejos[caminho]
    out = bytearray()
    for a in range(ini, fim + 4, 4):
        if a not in m:
            sys.exit('nativo: %08x fora do despejo %s' % (a, caminho))
        out += struct.pack('<I', m[a])
    return bytes(out)


def sx16(v):
    return v - 0x10000 if v & 0x8000 else v


def R(n):
    return '0u' if n == 0 else 'r%d' % n


# ---------------------------------------------------------------- decodifica
def decodificar(w, a):
    """Devolve dict: tipo ('alu','load','store','branch','jr','gte','nop'),
    leituras (regs), escrita (reg ou None), codigo C (para alu/load/...)."""
    op = w >> 26
    rs = (w >> 21) & 31
    rt = (w >> 16) & 31
    rd = (w >> 11) & 31
    sa = (w >> 6) & 31
    fn = w & 63
    imm = w & 0xFFFF
    simm = sx16(imm)
    I = {'w': w, 'a': a, 'le': set(), 'esc': None}

    def alu(dst, expr, le):
        I.update(tipo='alu', esc=dst, le=set(le), c=('%s = %s;' % (R(dst), expr)) if dst else '')
        return I

    if w == 0:
        I['tipo'] = 'nop'
        return I
    if op == 0:
        if fn == 0:  return alu(rd, '%s << %d' % (R(rt), sa), [rt])
        if fn == 2:  return alu(rd, '%s >> %d' % (R(rt), sa), [rt])
        if fn == 3:  return alu(rd, '(uint32_t)((int32_t)%s >> %d)' % (R(rt), sa), [rt])
        if fn == 4:  return alu(rd, '%s << (%s & 31u)' % (R(rt), R(rs)), [rt, rs])
        if fn == 6:  return alu(rd, '%s >> (%s & 31u)' % (R(rt), R(rs)), [rt, rs])
        if fn == 7:  return alu(rd, '(uint32_t)((int32_t)%s >> (%s & 31u))' % (R(rt), R(rs)), [rt, rs])
        if fn == 8:
            I.update(tipo='jr', le={rs}, rs=rs)
            return I
        if fn in (0x20, 0x21): return alu(rd, '%s + %s' % (R(rs), R(rt)), [rs, rt])
        if fn in (0x22, 0x23): return alu(rd, '%s - %s' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x24: return alu(rd, '%s & %s' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x25: return alu(rd, '%s | %s' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x26: return alu(rd, '%s ^ %s' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x27: return alu(rd, '~(%s | %s)' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x2A: return alu(rd, '((int32_t)%s < (int32_t)%s)' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x2B: return alu(rd, '(%s < %s)' % (R(rs), R(rt)), [rs, rt])
        if fn == 0x10: I.update(tipo='alu', esc=rd, le=set(), c='%s = hi;' % R(rd) if rd else '', usa_hilo=1); return I
        if fn == 0x12: I.update(tipo='alu', esc=rd, le=set(), c='%s = lo;' % R(rd) if rd else '', usa_hilo=1); return I
        if fn == 0x18:
            I.update(tipo='alu', le={rs, rt}, usa_hilo=1,
                     c='{ int64_t p = (int64_t)(int32_t)%s * (int32_t)%s; lo = (uint32_t)p; hi = (uint32_t)((uint64_t)p >> 32); }' % (R(rs), R(rt)))
            return I
        if fn == 0x19:
            I.update(tipo='alu', le={rs, rt}, usa_hilo=1,
                     c='{ uint64_t p = (uint64_t)%s * %s; lo = (uint32_t)p; hi = (uint32_t)(p >> 32); }' % (R(rs), R(rt)))
            return I
        if fn == 0x1A:   # V68: div (R3000: divisão por zero e 0x80000000/-1 sem exceção)
            I.update(tipo='alu', le={rs, rt}, usa_hilo=1,
                     c='{ int32_t n = (int32_t)%s, d = (int32_t)%s; if (d == 0) { lo = n >= 0 ? 0xFFFFFFFFu : 1u; hi = (uint32_t)n; } else if (n == (int32_t)0x80000000 && d == -1) { lo = 0x80000000u; hi = 0u; } else { lo = (uint32_t)(n / d); hi = (uint32_t)(n %% d); } }' % (R(rs), R(rt)))
            return I
        if fn == 0x1B:   # V68: divu
            I.update(tipo='alu', le={rs, rt}, usa_hilo=1,
                     c='{ uint32_t n = %s, d = %s; if (d == 0u) { lo = 0xFFFFFFFFu; hi = n; } else { lo = n / d; hi = n %% d; } }' % (R(rs), R(rt)))
            return I
        if fn == 0x11: I.update(tipo='alu', le={rs}, usa_hilo=1, c='hi = %s;' % R(rs)); return I
        if fn == 0x13: I.update(tipo='alu', le={rs}, usa_hilo=1, c='lo = %s;' % R(rs)); return I
        raise ValueError('SPECIAL %02x em %08x' % (fn, a))
    if op == 1:
        cond = {0: '(int32_t)%s < 0', 1: '(int32_t)%s >= 0'}.get(rt)
        if cond is None:
            raise ValueError('REGIMM %d em %08x' % (rt, a))
        I.update(tipo='branch', le={rs}, cond=cond % R(rs), alvo=(a + 4 + (simm << 2)) & 0xFFFFFFFF)
        return I
    if op in (4, 5, 6, 7):
        c = {4: '%s == %s' % (R(rs), R(rt)), 5: '%s != %s' % (R(rs), R(rt)),
             6: '(int32_t)%s <= 0' % R(rs), 7: '(int32_t)%s > 0' % R(rs)}[op]
        I.update(tipo='branch', le={rs, rt} if op in (4, 5) else {rs}, cond=c,
                 alvo=(a + 4 + (simm << 2)) & 0xFFFFFFFF)
        return I
    if op in (2, 3):
        raise ValueError('j/jal em %08x (rotina nao e folha)' % a)
    if op in (8, 9):  return alu(rt, '%s + 0x%Xu' % (R(rs), simm & 0xFFFFFFFF), [rs])
    if op == 0xA:     return alu(rt, '((int32_t)%s < %d)' % (R(rs), simm), [rs])
    if op == 0xB:     return alu(rt, '(%s < 0x%Xu)' % (R(rs), simm & 0xFFFFFFFF), [rs])
    if op == 0xC:     return alu(rt, '%s & 0x%Xu' % (R(rs), imm), [rs])
    if op == 0xD:     return alu(rt, '%s | 0x%Xu' % (R(rs), imm), [rs])
    if op == 0xE:     return alu(rt, '%s ^ 0x%Xu' % (R(rs), imm), [rs])
    if op == 0xF:     return alu(rt, '0x%08Xu' % (imm << 16), [])
    end = '%s + 0x%Xu' % (R(rs), simm & 0xFFFFFFFF)
    if op in (0x20, 0x21, 0x23, 0x24, 0x25):
        f = {0x20: 'ps2_jan_rd8s(%s)',
             0x24: 'ps2_jan_rd8(%s)',
             0x21: 'ps2_jan_rd16s(%s)',
             0x25: 'ps2_jan_rd16(%s)',
             0x23: 'ps2_jan_rd32(%s)'}[op]
        I.update(tipo='load', esc=rt if rt else None, le={rs}, expr=f % end)
        return I
    if op in (0x28, 0x29, 0x2B):
        f = {0x28: 'ps2_jan_wr8(%s, (uint8_t)%s);', 0x29: 'ps2_jan_wr16(%s, (uint16_t)%s);',
             0x2B: 'ps2_jan_wr32(%s, %s);'}[op]
        I.update(tipo='store', le={rs, rt}, c=f % (end, R(rt)))
        return I
    if op in (0x22, 0x26):  # V66: lwl / lwr (little-endian, sem atraso de load, como o código gerado)
        if not rt:
            I['tipo'] = 'nop'
            return I
        if op == 0x22:
            e = '(%s & (0x00FFFFFFu >> _s)) | (_w << (24u - _s))' % R(rt)
        else:
            e = '(%s & ~(0xFFFFFFFFu >> _s)) | (_w >> _s)' % R(rt)
        I.update(tipo='alu', esc=rt, le={rs, rt},
                 c='{ uint32_t _a = %s, _w = ps2_jan_rd32(_a & ~3u); unsigned _s = (_a & 3u) * 8u; %s = %s; }' % (end, R(rt), e))
        return I
    if op in (0x2A, 0x2E):  # V66: swl / swr
        if op == 0x2A:
            e = '(_m & ~(0xFFFFFFFFu >> (24u - _s))) | (%s >> (24u - _s))' % R(rt)
        else:
            e = '(_m & ~(0xFFFFFFFFu << _s)) | (%s << _s)' % R(rt)
        I.update(tipo='store', le={rs, rt},
                 c='{ uint32_t _a = %s, _m = ps2_jan_rd32(_a & ~3u); unsigned _s = (_a & 3u) * 8u; ps2_jan_wr32(_a & ~3u, %s); }' % (end, e))
        return I
    if op == 0x32:  # lwc2
        I.update(tipo='gte', le={rs}, c='gte_wr_data_i(cpu, %d, ps2_jan_rd32(%s));' % (rt, end))
        return I
    if op == 0x3A:  # swc2
        I.update(tipo='gte', le={rs}, c='ps2_jan_wr32(%s, gte_rd_data_i(cpu, %d));' % (end, rt))
        return I
    if op == 0x10:   # COP0 (V48: o decodificador do vídeo mexe no SR)
        if rs == 0:
            I.update(tipo='load', esc=rt if rt else None, le=set(), expr='cpu->cop0[%d]' % rd)
            return I
        if rs == 4:
            I.update(tipo='gte', le={rt}, c='cpu->cop0[%d] = %s;' % (rd, R(rt)))
            return I
        raise ValueError('COP0 %08x nao suportada em %08x' % (w, a))
    if op == 0x12:
        if w & (1 << 25):
            k = '%X' % (w & 0x1FFFFFF)
            if k in GTE_K:   # V30: comando especializado (gte.c)
                I.update(tipo='gte', c='gte_k_%s(cpu);' % k)
            else:
                I.update(tipo='gte', c='gte_execute(cpu, 0x%07Xu);' % (w & 0x1FFFFFF))
            return I
        if rs == 0:   # mfc2: atraso como load
            I.update(tipo='load', esc=rt if rt else None, le=set(), expr='gte_rd_data_i(cpu, %d)' % rd)
            return I
        if rs == 2:
            I.update(tipo='load', esc=rt if rt else None, le=set(), expr='gte_read_ctrl(cpu, %d)' % rd)
            return I
        if rs == 4:
            I.update(tipo='gte', le={rt}, c='gte_wr_data_i(cpu, %d, %s);' % (rd, R(rt)))
            return I
        if rs == 6:
            I.update(tipo='gte', le={rt}, c='gte_write_ctrl(cpu, %d, %s);' % (rd, R(rt)))
            return I
    raise ValueError('instrucao %08x nao suportada em %08x' % (w, a))


# ---------------------------------------------------------------- atraso de carga (0.58.0)
def carga_lida(ins, a, s):
    """A instrução em s, que roda logo depois da carga em a, lê o registrador carregado? Devolve-o ou None."""
    I, S = ins.get(a), ins.get(s)
    if not I or not S or I['tipo'] != 'load' or not I['esc']:
        return None
    r, op = I['esc'], S['w'] >> 26
    if op in (0x22, 0x26):          # lwl/lwr enxergam a carga pendente em rt: só a base conta
        return r if ((S['w'] >> 21) & 31) == r else None
    return r if r in S['le'] else None


def aviso_atraso(a, s):
    sys.stderr.write('nativo: aviso: %08X le o registrador que %08X acabou de carregar e nao foi traduzido '
                     'com o valor velho (atraso de carga do PS1)\n' % (s, a))


def le_velho(ins, a, s, simples, vai):
    """C que segue de s com o valor velho (variável "velho") do registrador carregado em a; None se s não o
    lê ou se é um caso não tratado (sai o aviso). vai(x) = C que segue do endereço x."""
    r = carga_lida(ins, a, s)
    if r is None:
        return None
    S, t = ins[s], ins[s]['tipo']

    def v(c):
        return re.sub(r'\br%d\b' % r, 'velho', c)

    c = None
    if t == 'branch':
        ds = ins.get(s + 4)
        dsc = simples(ds) if ds is not None else None
        # carga no slot deste desvio, lida logo depois dele: seria outro atraso em cima deste
        if dsc is not None and carga_lida(ins, s + 4, S['alvo']) is None and carga_lida(ins, s + 4, s + 8) is None:
            c = '{ int c2 = %s; %s if (c2) %s %s }' % (v(S['cond']), dsc, vai(S['alvo']), vai(s + 8))
    elif t == 'load':
        if carga_lida(ins, s, s + 4) is None:
            c = '{ %s = %s; %s }' % (R(S['esc']) if S['esc'] else '(void)0, velho', v(S['expr']), vai(s + 4))
    elif t in ('store', 'gte'):
        c = '{ %s %s }' % (v(S['c']), vai(s + 4))
    elif t == 'alu' and (S['w'] >> 26) not in (0x22, 0x26):
        m = re.match(r'(r\d+) = (.*)$', S['c'], re.S)      # o destino continua o registrador de verdade
        c = '{ %s %s }' % ('%s = %s' % (m.group(1), v(m.group(2))) if m else v(S['c']), vai(s + 4))
    if c is None:
        aviso_atraso(a, s)
    return c


# ---------------------------------------------------------------- traduz
def traduzir(exe, ini, fim, nome, cod=None):
    rot = Rotina(exe, ini, fim, cod)
    ins = {}
    a = ini
    while a <= fim:
        ins[a] = decodificar(rot.word(a), a)
        a += 4
    alvos = {ini}
    for a, I in ins.items():
        if I['tipo'] == 'branch':
            if not (ini <= I['alvo'] <= fim):
                raise ValueError('desvio para fora da rotina em %08x -> %08x' % (a, I['alvo']))
            alvos.add(I['alvo'])
    # instruções em slot de atraso (de desvio) não podem ser desvio
    for a, I in ins.items():
        if I['tipo'] in ('branch', 'jr') and ins.get(a + 4, {}).get('tipo') in ('branch', 'jr'):
            raise ValueError('desvio no slot de atraso em %08x' % (a + 4))

    usados, escritos, hilo = set(), set(), False
    for I in ins.values():
        usados |= I['le']
        if I.get('esc'):
            usados.add(I['esc']); escritos.add(I['esc'])
        hilo = hilo or I.get('usa_hilo', 0)
    usados.discard(0)

    def codigo_simples(I):
        """Código de uma instrução que não é desvio, sem atraso de load."""
        t = I['tipo']
        if t == 'nop':
            return ''
        if t == 'load':
            return ('%s = %s;' % (R(I['esc']), I['expr'])) if I['esc'] else '(void)%s;' % I['expr']
        return I['c']

    def simples(I):
        return None if I['tipo'] in ('branch', 'jr') else codigo_simples(I)

    def vai(x):
        alvos.add(x)
        return 'goto L_%08X;' % x

    out = []
    p = out.append
    p('/* %s: rotina folha 0x%08X-0x%08X traduzida por tools/nativo.py */' % (nome, ini, fim))
    p('void %s(CPUState *cpu)' % nome)
    p('{')
    p('    uint32_t %s;' % ', '.join('r%d = cpu->gpr[%d]' % (r, r) for r in sorted(usados)))
    if hilo:
        p('    uint32_t hi = cpu->hi, lo = cpu->lo;')
    a = ini
    while a <= fim:
        I = ins[a]
        if a in alvos or a == ini:
            p('L_%08X:' % a)
        t = I['tipo']
        if t in ('branch', 'jr'):
            ds = ins.get(a + 4)
            if ds is None:
                raise ValueError('slot de atraso fora da rotina em %08x' % a)
            dsc = codigo_simples(ds) if ds['tipo'] != 'load' else (
                ('%s = %s;' % (R(ds['esc']), ds['expr'])) if ds['esc'] else '(void)%s;' % ds['expr'])
            if t == 'jr':
                p('    { uint32_t alvo = %s; %s' % (R(I['rs']), dsc))
                for r in sorted(escritos):
                    p('      cpu->gpr[%d] = r%d;' % (r, r))
                if hilo:
                    p('      cpu->hi = hi; cpu->lo = lo;')
                p('      cpu->pc = alvo; return; }')
            else:
                sempre = I['cond'] in ('(int32_t)0u >= 0', '0u == 0u')
                v_sim = le_velho(ins, a + 4, I['alvo'], simples, vai)
                v_nao = None if sempre else le_velho(ins, a + 4, a + 8, simples, vai)
                if v_sim or v_nao:
                    dsc_v = 'uint32_t velho = %s; %s' % (R(ds['esc']), dsc)
                else:
                    dsc_v = dsc
                if sempre:
                    p('    { %s %s }' % (dsc_v, v_sim or vai(I['alvo'])))
                else:
                    p('    { int c = %s; %s if (c) %s %s }' % (I['cond'], dsc_v, v_sim or vai(I['alvo']), v_nao or vai(a + 8)))
            # o slot de atraso só roda "solto" se for alvo de algum desvio
            if a + 4 in alvos:
                p('L_%08X:' % (a + 4))
                p('    %s' % dsc)
                if t == 'branch':
                    p('    goto L_%08X;' % (a + 8))
                    alvos.add(a + 8)
            a += 8
            continue
        c = codigo_simples(I)
        velho = le_velho(ins, a, a + 4, simples, vai)
        if velho:
            p('    { uint32_t velho = %s; %s %s }' % (R(I['esc']), c, velho))
        elif c:
            p('    %s' % c)
        a += 4
    p('    /* fim sem jr: não deveria chegar aqui */')
    p('    cpu->pc = 0x%08Xu;' % (fim + 4))
    p('}')
    # tira rótulos não usados (evita aviso)
    txt = '\n'.join(out)
    usados_lbl = set(re.findall(r'goto (L_[0-9A-F]{8})', txt))
    linhas = [l for l in out if not (re.fullmatch(r'L_[0-9A-F]{8}:', l) and l[:-1] not in usados_lbl)]
    return '\n'.join(linhas) + '\n'


def traduzir_regiao(exe, faixas, entradas, nome, cods=None, direta=False, conhecidos=None, tabela=False):
    """V67: uma região inteira de código (várias rotinas que pulam umas para as
    outras, com jal/jalr internos e jr por registrador), como uma função C só.
    Cada palavra de [ini, fim] vira um rótulo; jal/jalr guardam o ra e seguem
    dentro se o alvo for da região; jr por registrador vai por um switch sobre
    todos os endereços da região; alvo de fora = volta ao despacho com
    cpu->pc = alvo (o código gerado continua dali, inclusive na volta). Palavra
    que não decodifica (dados no meio do código) vira saída para o despacho.
    direta (0.53.0, linha "O chamada_direta" na lista): jal/jalr com retorno para FORA da região não volta
    ao laço de despacho: grava os registradores, chama o alvo ali mesmo (ps2_nat_chamar: outra região ou a
    função recompilada) e, se ele voltou para o endereço de retorno, relê os registradores e segue.
    conhecidos (0.53.0, linha "O saltos_conhecidos"): conjunto dos endereços onde se pode ENTRAR na região
    (ponteiros achados no executável, ver alvos_indiretos). Só eles, as entradas da lista, o começo de cada
    faixa e o retorno de cada jal/jalr viram "case" do switch; o resto são rótulos comuns. Sem isto cada
    instrução é um destino do switch e o compilador tem de guardar todo registrador na pilha a cada
    instrução. Salto por registrador para endereço fora do conjunto sai para o despacho (o código gerado
    ou o interpretador fazem), como qualquer endereço de fora.
    tabela (0.55.0, linha "O tabela_saltos"): o salto por registrador (jr, jalr, a volta de toda sub-rotina
    da região) deixa de passar pelo "switch (alvo)" e vai por uma tabela de rótulos indexada pelo endereço
    ("goto *", extensão do GCC): uma conta, uma leitura e um salto, em vez da busca binária que o
    compilador faz para centenas de "case" espalhados. Os destinos são os mesmos do switch."""
    ins = {}
    dentro = set()
    for ini, fim in faixas:
        rot = Rotina(exe, ini, fim, (cods or {}).get(ini))   # V70: cods = bytes de overlay
        a = ini
        while a <= fim:
            w = rot.word(a)
            op, fn = w >> 26, w & 63
            I = None
            try:
                if op == 2 or op == 3:
                    I = {'tipo': 'j', 'link': op == 3, 'alvo': ((a + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2),
                         'le': set(), 'esc': 31 if op == 3 else None, 'w': w, 'a': a}
                elif op == 0 and fn == 9:
                    rs, rd = (w >> 21) & 31, (w >> 11) & 31
                    I = {'tipo': 'jalr', 'rs': rs, 'rd': rd, 'le': {rs}, 'esc': rd or None, 'w': w, 'a': a}
                else:
                    I = decodificar(w, a)
            except ValueError:
                I = {'tipo': 'ruim', 'le': set(), 'esc': None, 'w': w, 'a': a}
            ins[a] = I
            dentro.add(a)
            a += 4
    usados, escritos, hilo = set([31]), set(), False
    for I in ins.values():
        usados |= I['le']
        if I.get('esc'):
            usados.add(I['esc']); escritos.add(I['esc'])
        hilo = hilo or I.get('usa_hilo', 0)
    escritos.add(31)
    usados.discard(0)

    def simples(I):
        t = I['tipo']
        if t == 'nop':
            return ''
        if t == 'load':
            return ('%s = %s;' % (R(I['esc']), I['expr'])) if I['esc'] else '(void)%s;' % I['expr']
        if t in ('alu', 'store', 'gte'):
            return I['c']
        return None     # desvio no slot de atraso ou palavra ruim: não dá

    wb = ' '.join('cpu->gpr[%d] = r%d;' % (r, r) for r in sorted(escritos)) + (' cpu->hi = hi; cpu->lo = lo;' if hilo else '')

    def sai(expr):
        return '{ %s cpu->pc = %s; return 1; }' % (wb, expr)

    def vai(alvo):
        return ('goto L_%08X;' % alvo) if alvo in dentro else sai('0x%08Xu' % alvo)

    out = []
    p = out.append
    p('/* %s: região %s traduzida por tools/nativo.py (V67) */' % (nome, ', '.join('0x%08X-0x%08X' % f for f in faixas)))
    p('static int %s(CPUState *cpu, uint32_t entrada)' % nome)
    p('{')
    p('    uint32_t %s;' % ', '.join('r%d = cpu->gpr[%d]' % (r, r) for r in sorted(usados)))
    if hilo:
        p('    uint32_t hi = cpu->hi, lo = cpu->lo;')
    p('    uint32_t alvo;')
    if direta:
        p('    uint32_t volta = 0u;')
    p('    alvo = entrada;')
    # endereços que a região não executa (palavra ruim, desvio com slot que não
    # dá): entrar neles devolve 0 e o código gerado faz; no meio da execução,
    # sai para o despacho, que (com o 0 da região) usa o código gerado.
    ruins = set()
    for a in sorted(dentro):
        I = ins[a]
        if I['tipo'] == 'ruim':
            ruins.add(a)
        elif I['tipo'] in ('branch', 'jr', 'j', 'jalr'):
            ds = ins.get(a + 4)
            if ds is None or simples(ds) is None:
                ruins.add(a)
    bons = sorted(dentro - ruins)
    if conhecidos is not None:
        pode = set(entradas) | set(conhecidos) | set(f[0] for f in faixas)
        for a in dentro:
            I = ins[a]
            if (I['tipo'] == 'j' and I['link']) or (I['tipo'] == 'jalr' and I['rd']):
                pode.add(a + 8)                     # retorno de chamada
            # o que vem depois de um desvio sem condição só se alcança por salto: se nenhum desvio fixo
            # aponta para lá, é destino de salto calculado (tabela de "b alvo" de 8 em 8 bytes, braço de
            # switch, começo de rotina). Medido no Crash 2: 8003C134-8003C2C4, tabelas de "b" com jr calculado.
            if I['tipo'] in ('j', 'jr', 'jalr') or (I['tipo'] == 'branch' and I['cond'] in ('(int32_t)0u >= 0', '0u == 0u')):
                pode.add(a + 8)
            if I['tipo'] == 'ruim' or a in ruins:
                pode.add(a + 4); pode.add(a + 8)    # depois do que o código gerado fez no lugar da região
        bons = [a for a in bons if a in pode]
    p('    int primeiro = 1;')
    p('L_SALTO:')
    # 0.55.0: tabela de rótulos no lugar do switch (só se couber: até 64 mil posições, 256 KB)
    if tabela and bons and (bons[-1] - bons[0]) // 4 < 65536:
        base, npos = bons[0], (bons[-1] - bons[0]) // 4 + 1
        p('    {   static const void *const tab_saltos[%d] = {' % npos)
        for k in range(0, len(bons), 6):
            p('            ' + ' '.join('[%d] = &&L_%08X,' % ((a - base) // 4, a) for a in bons[k:k + 6]))
        p('        };')
        p('        uint32_t i_salto = alvo - 0x%08Xu;' % base)
        p('        if (i_salto < %du && !(i_salto & 3u) && tab_saltos[i_salto >> 2]) goto *tab_saltos[i_salto >> 2];' % (npos * 4))
        p('    }')
        if direta:
            p('    if (primeiro) return 0; if (volta) goto L_CHAMA; %s' % sai('alvo'))
        else:
            p('    if (primeiro) return 0; %s' % sai('alvo'))
    else:
        p('    switch (alvo) {')
        for a in bons:
            p('    case 0x%08Xu: goto L_%08X;' % (a, a))
        if direta:
            p('    default: if (primeiro) return 0; if (volta) goto L_CHAMA; %s' % sai('alvo'))
        else:
            p('    default: if (primeiro) return 0; %s' % sai('alvo'))
        p('    }')
    if direta:
        # bloco comum das chamadas para fora: um só por região (o gravar/reler dos registradores é grande)
        rl = ' '.join('r%d = cpu->gpr[%d];' % (r, r) for r in sorted(usados)) + (' hi = cpu->hi; lo = cpu->lo;' if hilo else '')
        p('L_CHAMA:')
        p('    { %s cpu->pc = alvo; if (!ps2_nat_chamar(cpu, alvo, volta)) return 1; %s alvo = volta; volta = 0u; goto L_SALTO; }' % (wb, rl))
    ultimo = max(dentro)
    for a in sorted(dentro):
        I = ins[a]
        t = I['tipo']
        # 0.57.0: fim de uma faixa que não é a última: quem passa dela sai para o despacho. Antes caía na
        # primeira instrução da faixa seguinte (achado pelo nativo_teste.py no Crash 3, entrando em 8003A83C).
        if a != min(dentro) and a - 4 not in dentro:
            p('    %s' % sai('0x%08Xu' % (anterior + 4)))
        anterior = a
        p('L_%08X:' % a)
        if t == 'ruim':
            p('    %s' % sai('0x%08Xu' % a))
            continue
        if t in ('branch', 'jr', 'j', 'jalr'):
            ds = ins.get(a + 4)
            dsc = simples(ds) if ds is not None else None
            if dsc is None:
                p('    %s' % sai('0x%08Xu' % a))     # slot de atraso que não dá: o código gerado faz
                continue
            if t == 'branch':
                sempre = I['cond'] in ('(int32_t)0u >= 0', '0u == 0u')
                v_sim = le_velho(ins, a + 4, I['alvo'], simples, vai)
                v_nao = None if sempre else le_velho(ins, a + 4, a + 8, simples, vai)
                if v_sim or v_nao:
                    dsc = 'uint32_t velho = %s; %s' % (R(ds['esc']), dsc)
                if sempre:
                    p('    { %s %s }' % (dsc, v_sim or vai(I['alvo'])))
                else:
                    p('    { int c = %s; %s if (c) %s %s }' % (I['cond'], dsc, v_sim or vai(I['alvo']), v_nao or vai(a + 8)))
            elif t == 'j':
                lk = ('r31 = 0x%08Xu; ' % (a + 8)) if I['link'] else ''
                if carga_lida(ins, a + 4, I['alvo']) is not None:
                    aviso_atraso(a + 4, I['alvo'])
                if direta and I['link'] and I['alvo'] not in dentro:
                    p('    { %s%s alvo = 0x%08Xu; volta = 0x%08Xu; primeiro = 0; goto L_CHAMA; }' % (lk, dsc, I['alvo'], a + 8))
                else:
                    p('    { %s%s %s }' % (lk, dsc, vai(I['alvo'])))
            elif t == 'jalr':
                lk = ('r%d = 0x%08Xu; ' % (I['rd'], a + 8)) if I['rd'] else ''
                vt = ('volta = 0x%08Xu; ' % (a + 8)) if direta and I['rd'] == 31 else ('volta = 0u; ' if direta else '')
                p('    { alvo = %s; %s%s %sprimeiro = 0; goto L_SALTO; }' % (R(I['rs']), lk, dsc, vt))
            else:  # jr
                p('    { alvo = %s; %s %sprimeiro = 0; goto L_SALTO; }' % (R(I['rs']), dsc, 'volta = 0u; ' if direta else ''))
            continue
        c = simples(I)
        # slot de um desvio: o que roda depois dele é o destino (tratado no desvio), não a + 4
        slot = ins.get(a - 4, {}).get('tipo') in ('branch', 'jr', 'j', 'jalr')
        velho = None if slot else le_velho(ins, a, a + 4, simples, vai)
        if velho:
            p('    { uint32_t velho = %s; %s %s }' % (R(I['esc']), c, velho))
        elif c:
            p('    %s' % c)
    p('    %s' % sai('0x%08Xu' % (ultimo + 4)))
    p('}')
    return '\n'.join(out) + '\n'


def alvos_indiretos(exe, faixas):
    """0.53.0: endereços das faixas que aparecem no executável como ponteiro: palavra de dados alinhada
    com esse valor (tabelas de salto, ponteiros de função) ou par lui + addiu/ori (até 8 instruções
    depois, mesmo registrador). São os destinos possíveis de jr/jalr por registrador."""
    n = (len(exe) - 0x800) // 4
    w = struct.unpack_from('<%dI' % n, exe, 0x800)
    def dentro(v):
        return (v & 3) == 0 and any(i <= v <= f for i, f in faixas)
    achados = set(v for v in w if dentro(v))
    for i in range(n):
        x = w[i]
        if x >> 26 != 0xF:
            continue
        rt, alto = (x >> 16) & 31, (x & 0xFFFF) << 16
        for j in range(i + 1, min(i + 9, n)):
            y = w[j]
            op, rs = y >> 26, (y >> 21) & 31
            if op in (8, 9) and rs == rt:
                v = (alto + sx16(y & 0xFFFF)) & 0xFFFFFFFF
            elif op == 0xD and rs == rt:
                v = alto | (y & 0xFFFF)
            else:
                if y >> 26 == 0xF and ((y >> 16) & 31) == rt:
                    break                           # outro lui no mesmo registrador
                continue
            if dentro(v):
                achados.add(v)
    return achados


def ler_gte_k():
    """Comandos do GTE com função especializada (gte_k_<cmd> em gte.c): lidos
    da GTE_LISTA_K de kit/ps1/gte_regs.h (desde o kit 0.5.0 a lista mora na
    base ps2-port-kit; antes era uma cópia à mão aqui, que podia divergir)."""
    h = Path(__file__).resolve().parent.parent / 'gte_regs.h'   # kit/ps1/ferramentas -> kit/ps1
    try:
        txt = h.read_text(encoding='utf-8')
    except OSError as e:
        sys.exit('ferramentas: não consegui ler %s (%s)' % (h, e))
    m = re.search(r'#define\s+GTE_LISTA_K\(X\)((?:[^\n]*\\\n)*[^\n]*)', txt)
    k = set(re.findall(r'X\(([0-9A-Fa-f]+)\)', m.group(1))) if m else set()
    if not k:
        sys.exit('ferramentas: GTE_LISTA_K não encontrada (ou vazia) em %s' % h)
    return {x.upper() for x in k}


GTE_K = ler_gte_k()

# 0.53.0: chamada direta para fora de uma região. O alvo roda aqui mesmo, na ordem do laço de despacho do
# port: o gancho do jogo (ps2_nat_fora, opcional: código que não é do executável), outra região, a função
# recompilada. Devolve 1 se rodou e voltou para "volta"; 0 = o laço de despacho continua de cpu->pc
# (BIOS, interpretador, ou o alvo saiu por outro caminho). Quem chama já gravou os registradores.
CHAMAR = '''extern int psx_dispatch_game_compiled(CPUState *cpu, uint32_t addr);
int ps2_nat_regiao(CPUState *cpu, uint32_t alvo);
extern int ps2_nat_fora(CPUState *cpu, uint32_t alvo) __attribute__((weak));
static int ps2_nat_chamar(CPUState *cpu, uint32_t alvo, uint32_t volta)
{
    if (!(&ps2_nat_fora && ps2_nat_fora(cpu, alvo)) && !ps2_nat_regiao(cpu, alvo) && !psx_dispatch_game_compiled(cpu, alvo))
        return 0;
    return cpu->pc == volta;
}
'''

def main():
    # "--codigos arq": grava à parte o código original dos overlays, só para o nativo_teste.py (não entra no ELF)
    codigos = None
    if '--codigos' in sys.argv:
        k = sys.argv.index('--codigos')
        codigos = sys.argv[k + 1]
        del sys.argv[k:k + 2]
    vetores = []
    exe = ler_exe(sys.argv[1])
    saida = sys.argv[2]
    partes = ['/* Gerado por tools/nativo.py a partir do executavel do jogo: NAO distribuir. */',
              '#include <stdint.h>', '#include <string.h>', '#include "ram.h"', '#include "cpu_state.h"', '#include "fast_memory.h"', '#include "janela.h"', '#include "gte_regs.h"',
              '#include "nativo_overlay.h"',
              'extern void gte_execute(CPUState *cpu, uint32_t cmd);',
              'extern uint32_t gte_read_ctrl(CPUState *cpu, uint8_t reg);',
              'extern void gte_write_ctrl(CPUState *cpu, uint8_t reg, uint32_t v);', '']
    rotinas = []
    for arg in sys.argv[3:]:
        if '/' in arg or arg.endswith('.txt'):      # arquivo com a lista
            for l in open(arg):
                l = l.split('#')[0].strip()
                if l:
                    rotinas.append(l)
        else:
            rotinas.append(arg)
    partes.append('int ps2_nat_executar(CPUState *cpu, uint32_t ini, void (*nat)(CPUState *));')
    overlays = []
    nreg = 0
    regioes = []
    # 0.53.0: linha "O chamada_direta" na lista liga a chamada direta nas regiões (ver traduzir_regiao)
    direta = any(r.split() == ['O', 'chamada_direta'] for r in rotinas)
    # 0.53.0: linha "O saltos_conhecidos": só entra na região por endereço conhecido (ver traduzir_regiao);
    # linhas "E endereço,endereço..." acrescentam destinos de salto que a procura no executável não acha
    conhece = any(r.split() == ['O', 'saltos_conhecidos'] for r in rotinas)
    extras = set()
    for r in rotinas:
        if r.startswith('E '):
            for e in r[2:].replace(',', ' ').split():
                if ':' in e:                        # faixa "ini:fim": todo endereço dela é destino (laço
                    i0, f0 = (int(x, 16) for x in e.split(':'))   # desenrolado em que se entra pelo meio)
                    extras |= set(range(i0, f0 + 4, 4))
                else:
                    extras.add(int(e, 16))
    rotinas = [r for r in rotinas if not r.startswith('E ')]
    # 0.55.0: linha "O tabela_saltos": salto por registrador por tabela de rótulos (ver traduzir_regiao)
    tabela = any(r.split() == ['O', 'tabela_saltos'] for r in rotinas)
    desconhecidas = [r for r in rotinas if r.startswith('O ') and r.split() not in (['O', 'chamada_direta'], ['O', 'saltos_conhecidos'], ['O', 'tabela_saltos'])]
    if desconhecidas:
        sys.exit('nativo: opcao desconhecida: %r' % desconhecidas[0])
    rotinas = [r for r in rotinas if not r.startswith('O ')]
    if direta:
        partes.append(CHAMAR)
    for arg in rotinas:
        if arg.startswith('R ') and ' mem:' in arg:
            # V70: região de overlay "R ini:fim[,ini:fim...] mem:DESPEJO": código que o
            # jogo carrega do disco. ps2_nat_regiao só a usa se a RAM tiver estes bytes.
            fx, arq = arg[2:].split(' mem:')
            faixas = [tuple(int(x, 16) for x in f.split(':')) for f in fx.split(',')]
            cods = {i0: ler_despejo(arq.strip(), i0, f0) for i0, f0 in faixas}
            nome = 'ps2_reg_%d' % nreg
            nreg += 1
            partes.append(traduzir_regiao(exe, faixas, [], nome, cods, direta, tabela=tabela))
            for i0, f0 in faixas:
                pal = struct.unpack('<%dI' % (len(cods[i0]) // 4), cods[i0])
                partes.append('static const uint32_t %s_%08X_cod[%d] = {' % (nome, i0, len(pal)))
                for k in range(0, len(pal), 6):
                    partes.append('    ' + ' '.join('0x%08Xu,' % v for v in pal[k:k + 6]))
                partes.append('};\n')
            # Aqui o código do jogo vai inteiro no ELF. Não dá para trocar pela soma: ps2_nat_regiao confere a cada
            # entrada na região (amostras primeiro), e a soma teria de ler tudo todas as vezes.
            sys.stderr.write('nativo: ATENCAO: a linha "R ... mem:" (%s) grava %d bytes do codigo do jogo dentro do ELF (%s_*_cod). '
                             'Nao distribua esse ELF: use so em teste.\n' % (fx, sum(len(c) for c in cods.values()), nome))
            regioes.append((nome, faixas, True))
            continue
        if arg.startswith('R '):         # V67: região "R ini:fim[,ini:fim...] > entrada,entrada,..."
            fx, ent = arg[2:].split('>')
            faixas = [tuple(int(x, 16) for x in f.split(':')) for f in fx.split(',')]
            entradas = [int(e, 16) for e in ent.replace(',', ' ').split()]
            nome = 'ps2_reg_%d' % nreg
            nreg += 1
            conhecidos = (alvos_indiretos(exe, faixas) | extras) if conhece else None
            partes.append(traduzir_regiao(exe, faixas, entradas, nome, direta=direta, conhecidos=conhecidos, tabela=tabela))
            if conhece:
                sys.stderr.write('nativo: %s: %d destinos de salto conhecidos, %d entradas\n' % (nome, len(conhecidos), len(entradas)))
            regioes.append((nome, faixas))
            for e in entradas:
                partes.append('int ps2_nat_%08X_gancho(CPUState *cpu) { return %s(cpu, 0x%08Xu); }\n' % (e, nome, e))
            continue
        campos = arg.split()
        if len(campos) not in (1, 2):
            sys.exit('nativo: linha invalida: %r' % arg)
        i, f = campos[0].split(':')
        i, f = int(i, 16), int(f, 16)
        if len(campos) == 1:            # rotina do executável: gancho no código gerado
            partes.append(traduzir(exe, i, f, 'ps2_nat_%08X' % i))
            partes.append('int ps2_nat_%08X_gancho(CPUState *cpu) { return ps2_nat_executar(cpu, 0x%08Xu, ps2_nat_%08X); }\n' % (i, i, i))
            continue
        # V48: rotina de overlay "inicio:fim lba:base". Vai para a tabela que o
        # interpretador consulta; o código esperado vai junto para conferir que
        # a RAM ainda tem ESTE overlay antes de usar a versão nativa.
        if campos[1].startswith('mem:'):
            # V70: bytes de um despejo "DIAG: mem ENDERECO 8 palavras" do ELF de
            # diagnóstico (código que o jogo carrega do disco em lugar variável:
            # a tabela confere os bytes na RAM antes de usar a versão nativa)
            cod = ler_despejo(campos[1][4:], i, f)
        else:
            lba, base = campos[1].split(':')
            cod = ler_overlay(sys.argv[1], int(lba), int(base, 16), i, f)
        if cod is None:
            sys.stderr.write('nativo: %08X e de overlay e a entrada e o executavel: fica no interpretador\n' % i)
            continue
        try:
            partes.append(traduzir(exe, i, f, 'ps2_nat_%08X' % i, cod))
        except ValueError as e:   # V70: rotina de overlay com chamada (jal/jalr): fica no interpretador
            sys.stderr.write('nativo: overlay %08X fica no interpretador (%s)\n' % (i, e))
            continue
        pal = struct.unpack('<%dI' % (len(cod) // 4), cod)
        vetores.append('static const uint32_t ps2_ovl_%08X_cod[%d] = {%s};' % (i, len(pal), ' '.join('0x%08Xu,' % v for v in pal)))
        overlays.append((i, len(pal)) + soma_codigo(pal))    # só a soma: os bytes do jogo não vão no ELF
    # V67: o laço de despacho manda para a região qualquer endereço dela (inclusive
    # a volta de uma chamada para fora): a região continua nativa.
    partes.append('int ps2_nat_regiao(CPUState *cpu, uint32_t alvo)')
    partes.append('{')
    for r in regioes:
        nome, faixas = r[0], r[1]
        if len(r) > 2:   # V70: overlay: confere na RAM a palavra de entrada, as 3 seguintes e 16 espalhadas
            for i0, f0 in faixas:
                n = (f0 + 4 - i0) // 4
                amostras = sorted(set((k * (n - 1)) // 15 for k in range(16)))
                cond = ' && '.join('_m[%d] == %s_%08X_cod[%d]' % (k, nome, i0, k) for k in amostras)
                partes.append('    if (alvo >= 0x%08Xu && alvo <= 0x%08Xu) {' % (i0, f0))
                partes.append('        const uint32_t *_m = (const uint32_t *)(ps2_ram_data() + 0x%Xu); uint32_t _k = (alvo - 0x%08Xu) >> 2, _j;' % (i0 & 0x1FFFFF, i0))
                partes.append('        for (_j = _k; _j < _k + 4u && _j < %du; _j++) if (_m[_j] != %s_%08X_cod[_j]) return 0;' % (n, nome, i0))
                partes.append('        if (%s) return %s(cpu, alvo);' % (cond, nome))
                partes.append('        return 0;')
                partes.append('    }')
            continue
        cond = ' || '.join('(alvo >= 0x%08Xu && alvo <= 0x%08Xu)' % f for f in faixas)
        partes.append('    if (%s) return %s(cpu, alvo);' % (cond, nome))
    partes.append('    (void)cpu; (void)alvo; return 0;')
    partes.append('}\n')
    partes.append('/* V48: rotinas de overlay (runtime/interp.c, runtime/nativo_overlay.h) */')
    if overlays:
        partes.append('const Ps2NatOverlay ps2_nat_overlays[] = {')
        for i, n, sa, sb in overlays:
            partes.append('    {0x%08Xu, %du, 0x%08Xu, 0x%08Xu, ps2_nat_%08X},' % (i, n, sa, sb, i))
        partes.append('};')
    else:
        partes.append('const Ps2NatOverlay ps2_nat_overlays[1] = {{0u, 0u, 0u, 0u, 0}};')
    partes.append('const unsigned ps2_nat_n_overlays = %du;\n' % len(overlays))
    open(saida, 'w').write('\n'.join(partes))
    if codigos:
        open(codigos, 'w').write('\n'.join(
            ['/* Gerado por nativo.py --codigos: codigo do jogo, SO para os testes no PC. NAO distribuir. */'] + vetores +
            ['static const uint32_t *const ps2_ovl_codigos[] = {%s 0};' % ''.join('ps2_ovl_%08X_cod, ' % o[0] for o in overlays),
             'static const unsigned ps2_ovl_n_codigos = %du;' % len(overlays)]) + '\n')


if __name__ == '__main__':
    main()
