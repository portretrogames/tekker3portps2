#!/usr/bin/env python3
"""psyq_ia.py — a IA local escreve a versão em C de funções Psy-Q; o psyq_test decide se presta (kit 0.61.0).

  psyq_ia.py <EXE do jogo> <lista "ENDERECO NOME"> --exemplos tools/psyq.txt \\
             --inc <include do psxrecomp> --jogo <pasta do jogo.h> -o <pasta de saída>
             [--tentativas 4] [--modelo qwen2.5-coder:7b]        1o: o Coder, no Ollama
             --modelo qwen4 [--tentativas 3] [--pensa 1]          2o: só no que o Coder errou; antes: qwen4 liga (ou leve)
             --modelo neutrino [--tentativas 3] [--pensa 1]       no lugar do qwen4, com o Ghidra aberto; antes: neutrino liga
             --modelo mistral                                      último: só no que sobrou do qwen4 e do --rascunho; antes: mistral liga

Para cada função: mostra o código MIPS ao modelo, compila a resposta e a compara com a original em 400 sorteios
(testes/psyq_test.c). Se falhar, devolve o erro ao modelo ou sorteia outra resposta. Só grava <saída>/NOME.c quando tudo
é igual E toda instrução da original rodou. Nada entra sozinho no psyq.c: ler, limpar e juntar à mão.

Segunda passada (0.66.1): --modelo qwen4 --rascunho --tentativas 4 --pensa 0, só na lista do que o qwen4 errou. A função já traduzida
para C por regras (m2c, sem IA) vai no pedido: mais 10 de 24, contra 3 de 24 repetindo sem ela. Na primeira passada não ajuda.
Precisa do m2c e do singleFileDisasm (spimdisasm) no PATH ou em ~/.local/bin.

Antes de pedir uma função nova, pôr o tipo dos argumentos dela em testes/psyq_entradas.h.
Onde acerta (medido em 27/12/2026): funções curtas em linha reta, GTE e campos de estrutura. Onde erra: laços, textos,
matrizes longas. Números: ferramentas/PSYQ_IA.md. Só fala com os modelos deste PC (127.0.0.1); nada vai para fora.
"""
import argparse, json, os, re, shutil, struct, subprocess, sys, tempfile, time, urllib.error, urllib.request

KIT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
sys.path.insert(0, os.path.join(KIT, 'ferramentas'))
from nativo import ler_exe      # .bin ou PS-X EXE

OBJD = shutil.which('mipsel-none-elf-objdump') or os.path.expanduser('~/ps2dev/ps2dev/iop/bin/mipsel-none-elf-objdump')
OLLAMA = 'http://127.0.0.1:11434/api/chat'
LOCAIS = {      # comando que liga: endereço (formato OpenAI) e nome do modelo
    'qwen4': ('http://127.0.0.1:8340/v1/chat/completions', 'qwen4-35b-a3b-ud-iq4_xs'),      # Strata ou llama.cpp
    'neutrino': ('http://127.0.0.1:8350/v1/chat/completions', 'neutrino-2'),
    'mistral': ('http://127.0.0.1:8341/v1/chat/completions', 'nemochonk-gsq-rco-iq2_xxs'),      # Strata
}
DESVIOS = 'b bal beq bne blez bgtz bltz bgez bltzal bgezal beqz bnez'.split()
CERCA = ['bwrap', '--ro-bind', '/', '/', '--dev', '/dev', '--unshare-all', '--die-with-parent']
FONTES = 'ram codigo memory io gpu mdec cdrom pad gte testes/psyq_test testes/stubs_pc'.split()
FLAGS = ['-std=c99', '-O1', '-Wall', '-Wextra', '-Werror', '-DPSX_NO_DEBUG_TOOLS=1', '-DPSX_NATIVE_BUILD=1']
R="zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp s8 ra".split()


def palavras(exe, end):
    """palavras da função até o "jr ra" (+ slot) depois do qual nenhum desvio dela aponta"""
    # fora do executável, ou sem fim: None
    ini, longe, w = 0x800 + end - struct.unpack('<I', exe[0x18:0x1C])[0], 0, []
    for k in range(1024):
        if ini < 0x800 or ini + 4 * k + 8 > len(exe):
            return None
        x = struct.unpack_from('<I', exe, ini + 4 * k)[0]
        w.append(x)
        op = x >> 26
        if op == 1 or 4 <= op <= 7:
            longe = max(longe, k + 1 + imediato(x))
        elif op == 2:
            alvo = (x & 0x3FFFFFF) - ((end & 0xFFFFFFF) >> 2)
            longe = max(longe, alvo) if 0 <= alvo < 1024 else longe
        if x == 0x03E00008 and k >= longe:
            return w + [struct.unpack_from('<I', exe, ini + 4 * k + 4)[0]]
    return None


def imediato(x):
    return struct.unpack('<h', struct.pack('<H', x & 0xFFFF))[0]


def atraso_de_carga(w):
    """True se alguma instrução lê o registrador do lw/mfc2 logo antes: o psyq_test não faz esse atraso do PS1"""
    for x, y in zip(w, w[1:]):
        op = x >> 26
        if not (0x20 <= op <= 0x26 or (op == 0x12 and (x >> 21 & 31) in (0, 2))):
            continue
        rt, oy = x >> 16 & 31, y >> 26
        le = {y >> 21 & 31} if oy not in (2, 3, 0x0F, 0x12) else set()
        if oy in (0, 4, 5, 0x28, 0x29, 0x2A, 0x2B, 0x2E) or (oy == 0x12 and (y >> 21 & 31) in (4, 6)):
            le.add(y >> 16 & 31)
        if rt and rt in le:
            return True
    return False


# código da função em texto, com o que cada instrução difícil (GTE, lui, slot de atraso) faz escrito ao lado
def asm(exe,end):
    w = palavras(exe, end)
    with tempfile.TemporaryDirectory(prefix='psyq_ia_') as d:
        p = os.path.join(d, 'f.bin')
        with open(p, 'wb') as f:
            f.write(struct.pack('<%dI' % len(w), *w))
        t = subprocess.run([OBJD, '-D', '-b', 'binary', '-m', 'mips:3000', '-EL', '-M', 'no-aliases', p],
                           capture_output=True, text=True).stdout
    L=[]
    for l in t.splitlines():
        m=re.match(r'\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)',l)
        if m: L.append((int(m[1],16),int(m[2],16),m[3],m[4]))
    alvos=set()
    for a,x,o,g in L:
        if o in DESVIOS or o=='j':
            m=re.search(r'0x([0-9a-f]+)$',g)
            if o=='j': alvos.add(((x&0x3ffffff)*4)-(end&0xfffffff))
            elif m: alvos.add(int(m[1],16))
    out=[];slot=False
    for a,x,o,g in L:
        g=g.replace('$','') if not o.endswith('c2') else g
        c=''
        op=x>>26;rs=x>>21&31;rt=x>>16&31;rd=x>>11&31;im=struct.unpack('<h',struct.pack('<H',x&0xffff))[0]
        if op==0x12:
            if rs&16: o,g='cop2',hex(x&0x1ffffff);c='gte_execute(cpu, %s)'%g
            else:
                o={0:'mfc2',2:'cfc2',4:'mtc2',6:'ctc2'}.get(rs,o);g=f'{R[rt]},${rd}'
                c={0:f'{R[rt]} = gte_read_data(cpu, {rd})',2:f'{R[rt]} = gte_read_ctrl(cpu, {rd})',4:f'gte_write_data(cpu, {rd}, {R[rt]})',6:f'gte_write_ctrl(cpu, {rd}, {R[rt]})'}.get(rs,'')
        elif op==0x32: g=f'${rt},{im}({R[rs]})';c=f'gte_write_data(cpu, {rt}, RD({R[rs]} + {im}))'
        elif op==0x3a: g=f'${rt},{im}({R[rs]})';c=f'WR({R[rs]} + {im}, gte_read_data(cpu, {rt}))'
        elif o in DESVIOS or o=='j':
            t=(((x&0x3ffffff)*4)-(end&0xfffffff)) if o=='j' else a+4+4*im
            g=re.sub(r'0x[0-9a-f]+$','L%d'%t,g)
        if op==15: c="%s = 0x%08X"%(R[rt],(x&0xffff)<<16)
        elif op in(9,13) and rs==0: c="%s = 0x%X"%(R[rt],(im&0xffffffff) if op==9 else x&0xffff)
        elif op==3 or (op==0 and (x&63)==3): c="%s = SRA(%s, %d)"%(R[rd],R[rt],x>>6&31) if op==0 else c
        elif op in(0x21,0x20): c="%s = %s(%s + %d))"%(R[rt],"SX16(RDH" if op==0x21 else "SX8(RDB",R[rs],im)
        if x==0: o,g='nop',''
        s=(f'L{a}: ' if a in alvos else '      ')+f'{o} {g}'
        if slot:c=(c+' ' if c else '')+'[delay slot: executes before the jump]' if x else ''
        out.append(s+(' ; '+c if c else ''));slot=o in DESVIOS or o in('j','jr')
        if o=='nop' and not s.startswith('L'): out.pop()
    return '\n'.join(out),w

CAB='''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psyq.h"
#include "ram.h"
#include "fast_memory.h"
extern uint32_t gte_read_data(CPUState *cpu, uint8_t reg);
extern uint32_t gte_read_ctrl(CPUState *cpu, uint8_t reg);
extern void gte_write_data(CPUState *cpu, uint8_t reg, uint32_t val);
extern void gte_write_ctrl(CPUState *cpu, uint8_t reg, uint32_t val);
extern void gte_execute(CPUState *cpu, uint32_t cmd);
#define V0 cpu->gpr[2]
#define V1 cpu->gpr[3]
#define A0 cpu->gpr[4]
#define A1 cpu->gpr[5]
#define A2 cpu->gpr[6]
#define A3 cpu->gpr[7]
#define SP cpu->gpr[29]
static uint32_t al(uint32_t a, uint32_t n) { if (a & (n - 1u)) { fprintf(stderr, "unaligned address %08X\\n", a); abort(); } return a; }
#define RD(a) ps2_fast_read_word(al((a),4u))
#define RDH(a) ps2_fast_read_half(al((a),2u))
#define RDB(a) ps2_fast_read_byte(a)
#define WR(a,v) ps2_fast_write_word(al((a),4u),(v))
#define WRH(a,v) ps2_fast_write_half(al((a),2u),(uint16_t)(v))
#define WRB(a,v) ps2_fast_write_byte((a),(uint8_t)(v))
#define SRA(x,n) ((uint32_t)((int32_t)(x) >> (n)))
#define SX16(x) ((uint32_t)(int32_t)(int16_t)(x))
#define SX8(x) ((uint32_t)(int32_t)(int8_t)(x))
static inline int volta(CPUState *cpu) { cpu->pc = cpu->gpr[31]; return 1; }
uint32_t ps2_psyq_ende;
#line 1 "candidate.c"
'''

SIS='''You translate small PlayStation 1 (MIPS R3000) library functions into clean, short C for a PS2 port. Your C is compiled with -Wall -Wextra -Werror and compared with the original on 400 random inputs: all memory, all GTE registers and v0 must be identical.

Rules:
- Signature: int ps2_psyq_NAME(CPUState *cpu). End with: return volta(cpu);
- V0 is the return register, A0..A3 the arguments, SP the stack pointer (5th argument is RD(SP + 16), 6th RD(SP + 20), ...). All are uint32_t lvalues.
- Do NOT use t0, s0, v1, etc. unless you declare them as uint32_t local variables. Temporaries need not be preserved, but V0 must end with the same value as in the original, even for void functions.
- Memory: RD(addr)=lw, RDH=lhu, RDB=lbu, SX16(RDH(a))=lh, SX8(RDB(a))=lb, WR(addr,val)=sw, WRH=sh, WRB=sb. Addresses are uint32_t numbers, never C pointers.
- GTE: gte_read_data, gte_write_data, gte_read_ctrl, gte_write_ctrl, gte_execute. Keep the exact order of GTE accesses.
- SRA(x,n) = arithmetic shift right. slt/slti/bltz/bgez/blez/bgtz compare as (int32_t). sltu/sltiu compare unsigned. addiu immediates are signed.
- The instruction after a branch or jump (delay slot) always executes, before the target. The branch condition uses register values from before the delay slot.
- Reading saved registers to the stack is unnecessary only if the original does not write to the stack; memory writes must match.
- WRONG: A0[3] = x; *(uint8_t *)(A0 + 3) = x; RIGHT: WRB(A0 + 3, x);
- If the original leaves a constant or temporary in v0 when it returns, assign that value to V0 (example: the byte stored by a Set... function).
- Save A0 in a local variable before you change it: V0 often has to return the original A0.
- Output only one C code block with the function (static helpers allowed before it). No explanations, no #include.'''

# trava contra resposta torta do modelo; o isolamento de verdade é o CERCA (bwrap: disco só leitura, sem rede)
PROIB=re.compile(r'#\s*(include|pragma|embed)|\basm\b|__asm|\bsystem\b|\bfopen\b|\bexec|\bpopen\b|\bunlink\b|\bremove\b|\bsyscall\b|\bfork\b|__attribute__|\bextern\b')
EXEMPLOS = ('SetGeomOffset', 'RotTransPers', 'strlen', 'AddPrims', 'SetSprt8')      # do psyq.c do kit
SPRT8 = '''int ps2_psyq_SetSprt8(CPUState *cpu)
{
    WRB(A0 + 3, 3);
    V0 = 0x74;
    WRB(A0 + 7, V0);
    return volta(cpu);
}'''


def corpo_kit(nome):
    if nome == 'SetSprt8':
        return SPRT8
    s = open(os.path.join(KIT, 'psyq.c'), encoding='utf-8').read()
    c = re.search(r'(int ps2_psyq_%s\(CPUState \*cpu\).*?\n\})' % nome, s, re.S)[1]
    c = re.sub(r'\s*/\*.*?\*/', '', c)
    return c.replace('ps2_fast_read_word', 'RD').replace('ps2_fast_write_word', 'WR').replace('ps2_fast_read_byte', 'RDB')


def pedido(nome, texto):
    return 'NAME = %s\n```asm\n%s\n```' % (nome, texto)


def programa(nome):
    casa = os.path.expanduser('~/.local/bin/' + nome)
    return shutil.which(nome) or (casa if os.access(casa, os.X_OK) else None)


AVISO_M2C = '''

Draft of the same function made by a rule-based decompiler (m2c). Its control flow is reliable, but it uses C pointers and ordinary types, may show GTE instructions as M2C_ERROR, and does not show the final V0 of void functions. Known mistakes of this tool, check each one against the asm:
- A pointer or counter incremented in a delay slot: the draft may increment first and load afterwards. Follow the order of the asm.
- Access width: it may reuse a 16-bit value where the asm loads 32 bits from the same address. The width is the one of the lw/lh/lhu/lb/lbu/sw/sh/sb.
- Pointer arithmetic: arg0 + 4 with arg0 declared as s32 * means 4 BYTES in the asm, not 4 elements.
- Arguments: an unused argument may be missing, which shifts the others. A0..A3 of the asm decide.
If the draft and the asm disagree, the asm is right. Rewrite it with the rules above:
```
%s
```'''


def rascunho(w, end, nome):
    """C da função feito pelo m2c, pronto para o fim do pedido; '' se ele não der conta (o pedido segue só com o MIPS)"""
    dis, m2c = programa('singleFileDisasm'), programa('m2c')
    if not dis or not m2c:
        return ''
    with tempfile.TemporaryDirectory(prefix='psyq_m2c_') as d:
        b, simb, s = os.path.join(d, 'f.bin'), os.path.join(d, 'simbolos.txt'), os.path.join(d, 's')
        with open(b, 'wb') as f:
            f.write(struct.pack('<%dI' % len(w), *w))
        with open(simb, 'w') as f:
            f.write('%s = 0x%08X; // type:func\n' % (nome, end))
        try:
            subprocess.run([dis, b, s, '--vram', hex(end), '--instr-category', 'r3000gte', '--compiler', 'PSYQ', '--endian', 'little',
                            '--symbol-addrs', simb, '--no-asm-comments', '--allow-unksegment'], capture_output=True, timeout=30)
            fontes = [os.path.join(r, f) for r, _, fs in os.walk(s) for f in fs if f.endswith('.s') and 'text' in f]
            if not fontes:
                return ''
            r = subprocess.run([m2c, '-t', 'mipsel-gcc-c', '--knr', fontes[0]], capture_output=True, text=True, timeout=30)
        except (OSError, subprocess.TimeoutExpired):
            return ''
    c = r.stdout.strip()
    return AVISO_M2C % c if r.returncode == 0 and c else ''


def esfriar():
    """placa a 84 °C ou mais: espera baixar de 70 (regra do Guilherme)"""
    def temp():
        try:
            return float(subprocess.run(['nvidia-smi', '--query-gpu=temperature.gpu', '--format=csv,noheader,nounits'],
                                        capture_output=True, text=True).stdout.split()[0])
        except (OSError, ValueError, IndexError):
            return 0.0
    if temp() >= 84:
        print('psyq_ia: placa a 84 °C ou mais, esperando baixar de 70', flush=True)
        while temp() >= 70:
            time.sleep(3)


def local(modelo):
    """'qwen4', 'neutrino', 'mistral' ou None (Ollama: 'mistral:7b' é de lá)"""
    return next((n for n in LOCAIS if modelo.startswith(n) and ':' not in modelo), None)


def pedir(url, corpo, tempo, comando=None):
    req = urllib.request.Request(url, json.dumps(corpo).encode(), {'Content-Type': 'application/json'})
    try:
        with urllib.request.urlopen(req, timeout=tempo) as r:
            return json.load(r)
    except urllib.error.HTTPError as e:
        sys.exit('psyq_ia: %s respondeu %d: %s' % (url, e.code, e.read().decode('utf-8', 'replace')[:300]))
    except OSError as e:
        sys.exit('psyq_ia: sem resposta de %s (%s)%s' % (url, e, '; rode antes: %s liga%s' % (comando, ' (ou qwen4 leve)' if comando == 'qwen4' else '') if comando else ''))


def perguntar(modelo, msgs, temp, semente, pensa=False):
    esfriar()
    n = local(modelo)
    if n:
        # mesmos parâmetros das rodadas medidas (_TESTES/ia-local); o raciocínio curto precisa de mais espaço
        corpo = {'model': LOCAIS[n][1], 'messages': msgs, 'temperature': temp, 'seed': semente, 'top_p': 0.8, 'top_k': 20,
                 'min_p': 0.0, 'max_tokens': 6000 if pensa else 3000, 'reasoning_effort': 'low' if pensa else 'none'}
        if n == 'qwen4':
            corpo['chat_template_kwargs'] = {'enable_thinking': pensa}
        r = pedir(LOCAIS[n][0], corpo, 1500, n)
        return r['choices'][0]['message'].get('content') or ''
    # think: False (0.63.0): há modelo que pensa por padrão e gasta o num_predict antes do código; quem não pensa ignora
    r = pedir(OLLAMA, {'model': modelo, 'messages': msgs, 'stream': False, 'think': False, 'options': {
        'temperature': temp, 'seed': semente, 'num_ctx': 12288, 'num_predict': 3000}}, 600)
    return r['message']['content']


def conferir(a, exe, end, nome, resposta):
    """(passou, mensagem para o modelo, código)"""
    blocos = re.findall(r'```(?:c|C|cpp)?\n(.*?)```', resposta, re.S)
    c = max(blocos, key=len) if blocos else resposta
    if PROIB.search(c):
        return False, 'Forbidden construct (#include, extern, asm...). Output only the function.', c
    if 'ps2_psyq_' + nome not in c:
        return False, 'The function must be named ps2_psyq_%s.' % nome, c
    b = os.path.join(a.trab, nome)
    with open(b + '.c', 'w', encoding='utf-8') as f:
        f.write(CAB + c + '\n#line 1 "tab.c"\nconst Ps2Psyq ps2_psyq_tabela[] = {{ "%s", ps2_psyq_%s, '
                '(1u<<3)|(0xFu<<4)|(0xFFu<<8)|(3u<<24)|2u }};\nconst unsigned ps2_psyq_n = 1;\n' % (nome, nome))
    r = subprocess.run(['gcc', *FLAGS, '-Wno-unused-function', *a.incs, b + '.c', *a.objs, '-o', b],
                       capture_output=True, text=True)
    if r.returncode:
        return False, 'Compile error:\n' + '\n'.join(l for l in r.stderr.splitlines() if 'error' in l)[:700], c
    with open(b + '.txt', 'w') as f:
        f.write('%08X %s\n' % (end, nome))
    try:
        r = subprocess.run([*CERCA, b, exe, b + '.txt'], capture_output=True, text=True, timeout=10)
    except subprocess.TimeoutExpired:
        return False, 'Infinite loop.', c
    if 'fora do interpretador' in r.stderr or 'não voltou' in r.stderr:
        return None, r.stderr[:200], c
    if r.returncode == 0:
        return ('aviso:' not in r.stdout) or None, r.stdout, c
    e = r.stderr.replace('psyq_test:', '').replace('nativa', 'yours')
    e = e.replace('memória diferente', 'memory differs').replace('GTE diferente', 'GTE registers differ')
    if '$2 original' in e:
        e += '\n$2 is V0: V0 has the wrong final value.'
    return False, 'Test failed on a random input:\n' + e[:600], c


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('exe'); p.add_argument('lista')
    p.add_argument('--exemplos', required=True); p.add_argument('--inc', required=True); p.add_argument('--jogo', required=True)
    p.add_argument('-o', '--saida', required=True)
    p.add_argument('--modelo', default='qwen2.5-coder:7b')
    p.add_argument('--tentativas', type=int, help='padrão: 4; com o qwen4 ou o neutrino, 3; com o mistral, 2')
    p.add_argument('--pensa', type=int, help='quantas das últimas tentativas usam raciocínio curto (só qwen4, neutrino e mistral; padrão: 1 de 3; mistral: todas)')
    p.add_argument('--rascunho', action='store_true', help='segunda passada: põe no pedido o rascunho em C do m2c')
    a = p.parse_args()
    loc = local(a.modelo)
    if a.rascunho and not (programa('m2c') and programa('singleFileDisasm')):
        sys.exit('psyq_ia: --rascunho precisa do m2c e do singleFileDisasm (spimdisasm) no PATH ou em ~/.local/bin')
    if a.tentativas is None:
        a.tentativas = 2 if loc == 'mistral' else 3 if loc else 4
    if a.pensa is None:
        a.pensa = a.tentativas if loc == 'mistral' else 1 if loc and a.tentativas >= 3 else 0
    if a.pensa and not loc:
        p.error('--pensa só vale com --modelo qwen4, neutrino ou mistral')
    if not 0 <= a.pensa <= a.tentativas:
        p.error('--pensa precisa ficar entre 0 e --tentativas')
    if a.tentativas < 1:
        p.error('--tentativas precisa ser 1 ou mais')
    if not shutil.which('bwrap') or subprocess.run([*CERCA, 'true'], capture_output=True).returncode:
        sys.exit('psyq_ia: o bwrap (pacote bubblewrap) não roda aqui; sem ele o código do modelo não é executado')
    os.makedirs(a.saida, exist_ok=True)
    dados = ler_exe(a.exe)
    a.incs = ['-I' + KIT, '-I' + a.inc, '-I' + a.jogo]
    with tempfile.TemporaryDirectory(prefix='psyq_ia_') as a.trab:
        exe = os.path.join(a.trab, 'jogo.exe')
        with open(exe, 'wb') as f:
            f.write(dados)
        a.objs = []
        for n in FONTES:
            o = os.path.join(a.trab, os.path.basename(n) + '.o')
            subprocess.run(['gcc', *FLAGS, *a.incs, '-c', os.path.join(KIT, n + '.c'), '-o', o], check=True)
            a.objs.append(o)
        base = [{'role': 'system', 'content': SIS}]
        ends = dict(reversed(l.split()[:2]) for l in open(a.exemplos, encoding='utf-8') if re.match(r'[0-9A-Fa-f]{8} \w', l))
        for n in EXEMPLOS:                      # a ordem conta: os mais parecidos com o pedido por último
            if n in ends and palavras(dados, int(ends[n], 16)):
                base += [{'role': 'user', 'content': pedido(n, asm(dados, int(ends[n], 16))[0])},
                         {'role': 'assistant', 'content': '```c\n' + corpo_kit(n) + '\n```'}]
        certas = total = 0
        for l in open(a.lista, encoding='utf-8'):
            m = re.match(r'([0-9A-Fa-f]{8}) (\w+)', l)
            if not m:
                continue
            end, nome, total = int(m[1], 16), m[2], total + 1
            w = palavras(dados, end)
            if w is None or atraso_de_carga(w):
                print('%-24s fora: %s' % (nome, 'sem fim' if w is None else 'depende do atraso de carga'), flush=True)
                continue
            texto = pedido(nome, asm(dados, end)[0]) + (rascunho(w, end, nome) if a.rascunho else '')
            pergunta, conserto = base + [{'role': 'user', 'content': texto}], []
            for k in range(a.tentativas):       # 1a sem sorteio; depois alterna consertar e recomeçar
                pensa = k >= a.tentativas - a.pensa         # com raciocínio: pergunta limpa; a 1a sem sorteio, como foi medido
                usa = conserto if k % 2 and not pensa else []
                r = perguntar(a.modelo, pergunta + usa, 0 if k == 0 or k == a.tentativas - a.pensa else 0.3 if usa else 0.6, k + 1, pensa)
                ok, msg, c = conferir(a, exe, end, nome, r)
                if ok is not False:
                    break
                conserto = [{'role': 'assistant', 'content': '```c\n' + c + '\n```'},
                            {'role': 'user', 'content': msg + '\nFix the function. Output only the corrected C code block.'}]
            if ok:
                certas += 1
                with open(os.path.join(a.saida, nome + '.c'), 'w', encoding='utf-8') as f:
                    f.write(c)
            print('%-24s %3d instruções: %s' % (nome, len(w), 'igual à original, tentativa %d' % (k + 1) if ok else
                  'não conferida: ' + ' '.join(msg.split())[-120:] if ok is None else 'errou: ' + ' | '.join(msg.split('\n')[:3])[:150]), flush=True)
    print('%d de %d iguais às originais, em %s' % (certas, total, a.saida))
    if loc:
        print('psyq_ia: acabou o lote? %s desliga' % loc)


if __name__ == '__main__':
    main()
