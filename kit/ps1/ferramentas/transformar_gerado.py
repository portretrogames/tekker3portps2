#!/usr/bin/env python3
"""Copia um arquivo de ../gerado para build/r/ com ajustes de desempenho.
gerado/ nunca é editado; só a cópia compilada muda.

1. "CPUState* restrict cpu" nas definições func_*: sem isso o compilador supõe
   que cada escrita na RAM do PS1 pode alterar cpu->gpr[] e relê tudo.
2. No despacho: cache direto (PC -> entrada) na frente da busca binária na
   tabela de 22.325 funções. A tabela é constante, então o cache nunca fica
   errado; a validação de código alterado (overlays) continua igual.
3. "cpu->read_word(" / "cpu->write_word(" (e half/byte) viram chamadas
   diretas às funções rápidas de fast_memory.h (antes eram macros que
   reescreviam o "cpu->", sem parênteses externos: auditoria V19 3.3).
   Também vale para <EXE>_decls.h (psx_swl/psx_swr), copiado para
   build/r/ — o #include "..." dos shards acha a cópia primeiro.

Kit 0.41: um motor só para todos os ports de recompilação (antes cada port
tinha a sua cópia). O que é do jogo fica em <pasta>/jogo_transformar.py:
  EXE          nome do executável do disco (ex.: 'SCUS_942.44')
  VWAIT        endereço do v_wait da libetc (V48), '' se não achado
  V55          True só no Tekken 3 (laço da luta)
  PILHA_DIRETA V56 (padrão True; False no Crash 2)
  R0_ZERO      V63 (padrão True; False no Tekken 3)
  JALR_DIRETO  0.54 (padrão False; True nos três Crash): jalr sem o laço de despacho
  JR_LOCAL     0.55 (padrão False): jr de tabela de salto para bloco da mesma função
  ATRASO       0.58 (padrão ()): pares (carga, leitura) em que o jogo lê o registrador na instrução
               logo depois da carga; o PS1 vê o valor velho, o C do psxrecomp o novo
  antes_r0(s)  ajustes do jogo antes do V63 (ex.: V62 do Crash 2)
  fim(s)       ajustes do jogo no fim (ex.: V65 dos Crash 2 e 3)
e as listas <pasta>/nativas.txt (rotinas traduzidas) e <pasta>/psyq.txt (funções
da Psy-Q na camada nativa do kit, kit/ps1/psyq.c).

Uso: transformar_gerado.py <entrada> <saída> [pasta tools do port]
"""
import os, re, sys, importlib.util

ent, sai = sys.argv[1], sys.argv[2]
_pasta = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else os.path.dirname(os.path.abspath(__file__))
class _Jogo:
    EXE = ''
    VWAIT = ''
    V55 = False
    PILHA_DIRETA = True
    R0_ZERO = True
    JALR_DIRETO = False     # 0.54.0: "jalr" (chamada por ponteiro) sem voltar ao laço de despacho
    JR_LOCAL = False        # 0.55.0: "jr" de tabela de salto para bloco da mesma função sem o laço de despacho
    ATRASO = ()             # 0.58.0: atraso de carga que o psxrecomp não faz (ver acima)
    @staticmethod
    def antes_r0(s): return s
    @staticmethod
    def fim(s): return s
_cfg = os.path.join(_pasta, 'jogo_transformar.py')
sys.dont_write_bytecode = True   # sem __pycache__ na pasta tools do port
if os.path.exists(_cfg):
    _spec = importlib.util.spec_from_file_location('jogo_transformar', _cfg)
    _mod = importlib.util.module_from_spec(_spec)
    _spec.loader.exec_module(_mod)
    for _k in ('EXE', 'VWAIT', 'V55', 'PILHA_DIRETA', 'R0_ZERO', 'JALR_DIRETO', 'JR_LOCAL', 'ATRASO', 'antes_r0', 'fim'):
        if hasattr(_mod, _k):
            setattr(_Jogo, _k, staticmethod(getattr(_mod, _k)) if callable(getattr(_mod, _k)) else getattr(_mod, _k))
J = _Jogo
if not J.EXE:
    sys.exit('transformar_gerado: falta EXE em %s' % _cfg)
s = open(ent, encoding='utf-8').read()
# 0.58.0: atraso de carga. Só o caso visto nos jogos: carga no slot de um desvio e a leitura no desvio que vem
# a seguir (o único caminho até ele). O valor velho fica numa variável do arquivo, não da função: entre as duas
# instruções o código gerado pode voltar ao laço de despacho e entrar de novo no meio.
for _c, _l in J.ATRASO:
    _mc = re.compile(r'^( *)(cpu->gpr\[(\d+)\] = [^;\n]*;[^\n]*/\* 0x%s: )' % _c, re.M)
    _ml = re.compile(r'^( *int _bc_%s = )(.*)$' % _l, re.M)
    _nc, _nl = len(_mc.findall(s)), len(_ml.findall(s))
    if not _nc and not _nl:
        continue
    if _nc != _nl:
        sys.exit('transformar_gerado: ATRASO %s/%s: %d cargas e %d leituras em %s' % (_c, _l, _nc, _nl, ent))
    _r = _mc.search(s).group(3)
    if any('cpu->gpr[%s]' % _r not in m.group(2) for m in _ml.finditer(s)):
        sys.exit('transformar_gerado: ATRASO %s/%s: a leitura não usa o registrador %s' % (_c, _l, _r))
    s = _mc.sub(lambda m: '%sps2_velho_%s = cpu->gpr[%s]; %s' % (m.group(1), _l, _r, m.group(2)), s)
    s = _ml.sub(lambda m: m.group(1) + m.group(2).replace('cpu->gpr[%s]' % _r, 'ps2_velho_%s' % _l), s)
    _p = re.search(r'^void func_', s, re.M).start()
    s = s[:_p] + 'static uint32_t ps2_velho_%s;   /* atraso de carga: ver transformar_gerado.py */\n' % _l + s[_p:]
# 6. GTE em linha (V23): mtc2/mfc2/lwc2 sem chamada de função; o gancho
# de precisão de vértices (vazio no PS2) some.
s = re.sub(r'gte_precision_store_word\([^;]*\);', '', s)
s = s.replace('psx_cyc_lwc2_read(cpu, ', 'ps2_fast_read_word(')
s = s.replace('gte_write_data(cpu, ', 'gte_wr_data_i(cpu, ')
s = s.replace('gte_read_data(cpu, ', 'gte_rd_data_i(cpu, ')
# V30: comandos GTE com opcode constante -> wrapper especializado (gte.c)
# 0.53.0: a lista vem da GTE_LISTA_K de ps1/gte_regs.h, como no nativo.py
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nativo import GTE_K as _GTE_K  # noqa: E402
def _gte_k(m):
    k = m.group(1).upper().lstrip('0') or '0'
    return 'gte_k_%s(cpu);' % k if k in _GTE_K else m.group(0)
s = re.sub(r'gte_execute\(cpu, 0x([0-9A-Fa-f]+)\);', _gte_k, s)
s, n_mem = re.subn(r'\bcpu->(read|write)_(word|half|byte)\(', r'ps2_fast_\1_\2(', s)
if re.search(r'cpu->(read|write)_(word|half|byte)\b', s):
    sys.exit('transformar_gerado: acesso de memoria por ponteiro que nao foi trocado')
s = re.sub(r'^(void func_[0-9A-Fa-f_]+)\(CPUState\* cpu\)', r'\1(CPUState* restrict cpu)', s, flags=re.M)

# V56: acessos relativos ao sp (gpr[29]) vão direto pela janela RAM+scratchpad
# (runtime/janela.h): sem o teste de região e sem a marcação de código sujo.
# A pilha do jogo fica sempre na RAM (ou no scratchpad) e nunca em cima de
# código. Com GEN_OPT="-O2 -DPS2_JANELA_VERIFICAR=1" cada acesso é conferido.
_BITS = {'word': '32', 'half': '16', 'byte': '8'}
# (Crash 2: PILHA_DIRETA = False. O jogo troca de pilha à mão e usa $sp como dado.)
_n_pw = _n_pr = 0
if J.PILHA_DIRETA:
  s, _n_pw = re.subn(r'ps2_fast_write_(word|half|byte)\(cpu->gpr\[29\](?: \+ (-?\d+))?, ',
                   lambda m: 'ps2_pil_wr%s(cpu->gpr[29], %s, ' % (_BITS[m.group(1)], m.group(2) or '0'), s)
  s, _n_pr = re.subn(r'psx_cyc_load_(word|half|byte)\(cpu, cpu->gpr\[29\](?: \+ (-?\d+))?, \d+, 0x[0-9A-Fa-f]+u\)',
                   lambda m: 'ps2_pil_rd%s(cpu->gpr[29], %s)' % (_BITS[m.group(1)], m.group(2) or '0'), s)

# 7. Rotinas nativas (V26, tools/nativo.py + runtime/nativo_ganchos.c): na
# entrada normal (cpu->pc == 0) a função chama a versão nativa.
import os
_lista = os.path.join(_pasta, 'nativas.txt')
NATIVAS = []
for _l in open(_lista):
    _l = _l.split('#')[0].strip()
    if not _l or _l.startswith('O ') or _l.startswith('E '):   # 0.53.0: "O ..." = opção do nativo.py (ex.: chamada_direta)
        continue
    if _l.startswith('R '):          # V67: região, ganchos nas entradas depois do '>'
        NATIVAS += [e.strip() for e in _l.split('>')[1].replace(',', ' ').split()]
    else:
        NATIVAS.append(_l.split(':')[0])
for a in NATIVAS:
    cab = 'void func_%s(CPUState* restrict cpu)\n{\n' % a
    if cab in s:
        s = s.replace(cab, cab + '''    { extern int ps2_nat_%s_gancho(CPUState *cpu);
      if (cpu->pc == 0u && ps2_nat_%s_gancho(cpu)) return; }
''' % (a, a), 1)

# Kit 0.42: camada Psy-Q nativa (kit/ps1/psyq.c, modelo da Mega Man X Collection).
# <pasta>/psyq.txt ("ENDERECO NOME", de kit/ps1/ferramentas/psyq_lista.py): a função
# da biblioteca da Sony, achada pelo rg_psyq, roda a versão C do kit na entrada normal.
_psyq = os.path.join(_pasta, 'psyq.txt')
if os.path.exists(_psyq):
    for _l in open(_psyq):
        _l = _l.split('#')[0].split()
        if len(_l) < 2:
            continue
        _a, _nome = _l[0].upper(), _l[1]
        if _a in NATIVAS:
            sys.exit('transformar_gerado: %s está em nativas.txt e em psyq.txt' % _a)
        cab = 'void func_%s(CPUState* restrict cpu)\n{\n' % _a
        if cab in s:
            # kit 0.43: ps2_psyq_ende = endereço da função (o ClearOTag lê dele os endereços do jogo)
            s = s.replace(cab, cab + '''    { extern int ps2_psyq_%s(CPUState *cpu); extern uint32_t ps2_psyq_ende;   /* Psy-Q nativa (kit/ps1/psyq.c) */
      if (cpu->pc == 0u && (ps2_psyq_ende = 0x%sU, ps2_psyq_%s(cpu))) return; }
''' % (_nome, _a, _nome), 1)

# V48: VSync() da libetc espera o VBlank em v_wait(alvo, tempo) (80085B20), que
# desiste depois de tempo<<15 voltas e escreve "VSync: timeout". No PS1 isso
# passa de 16,7 ms; no código compilado a volta é bem mais rápida (~2,5 ms no
# PCSX2) e o VSync(0) do tocador do vídeo da abertura desistia ~5 vezes por
# segundo, antes do VBlank. Aqui o limite fica 8x maior (só na entrada normal;
# o laço guarda o limite na pilha logo no começo). O VSync passa 0 ou 1 (ou
# n-1 em VSync(n)); com o <<3 daqui e o <<15 do v_wait o tempo sobe 18 bits:
# a partir de 0x2000 chegaria a 2^31 e o limite ficaria negativo, então de
# 0x1000 para cima (com folga) fica como está.
cab = 'void func_%s(CPUState* restrict cpu)\n{\n' % J.VWAIT  # V48: v_wait da libetc do jogo (achado pelos bytes do 80085B20 do Tekken; vazio = não achado)
if cab in s:
    s = s.replace(cab, cab + '    if (cpu->pc == 0u && cpu->gpr[5] < 0x1000u) cpu->gpr[5] <<= 3;   /* V48: VSync sem timeout cedo */\n', 1)

# V55: laço da luta 800508C4: o passo de recuperação (sem desenho) só roda se
# a lógica 8002AE58 devolveu 1. runtime/nativo_ganchos.c libera a recuperação
# também na apresentação do round (8002AE58 devolve 0).
_ant = re.compile(r'^\s*int _bc_800508D0\s*=\s*\(cpu->gpr\[16\]\s*!=\s*cpu->gpr\[19\]\);', re.M)
if J.V55 and 'block_800508D0:' in s:  # V55: só no Tekken 3
    s, _n = _ant.subn('    int _bc_800508D0; { extern int ps2_luta_sem_recup(CPUState *c); _bc_800508D0 = ps2_luta_sem_recup(cpu); }', s)
    if not _n or re.search(r'int _bc_800508D0\s*=', s):
        raise SystemExit('transformar_gerado: o teste do laço da luta (800508D0) não foi trocado em todas as cópias ')

# 9. V33: "jal" com alvo constante vira chamada C direta. Se a função chamada
# voltar normalmente (cpu->pc == endereço de retorno) e nenhum código foi
# sobrescrito no meio (g_cod_ver igual), continua no bloco seguinte da própria
# função, sem passar pelo laço de despacho (2 despachos a menos por chamada).
# Só quando o alvo já foi validado (g_ps2_ver_ok); senão, caminho antigo.
def _tabela_despacho():
    d = os.path.join(os.path.dirname(os.path.abspath(ent)), J.EXE + '_dispatch.c')
    t = open(d, encoding='utf-8', errors='replace').read()
    i = t.index('k_psx_game_dispatch[] = {')
    idx = {}
    for k, m in enumerate(re.finditer(r'\{0x([0-9A-F]+)u, 0x([0-9A-F]+)u, \d+u, \d+u, (func_[0-9A-F_]+)\}', t[i:])):
        ad, res, fn = m.group(1), m.group(2), m.group(3)
        if res == '00000000' and fn == 'func_' + ad:
            idx[ad] = k
    return idx
if not ent.endswith('_dispatch.c') and 'CPS jal ->' in s:
    _IDX = _tabela_despacho()
    partes = re.split(r'(?=\n(?:static )?void \w+\(CPUState\*)', s)
    n_jal = 0
    for pi, corpo in enumerate(partes):
        def _troca(m):
            global n_jal
            ini = m.start()
            alvo = m.group(1)
            lk = corpo.rfind('cpu->gpr[31] = 0x', max(0, ini - 4000), ini)
            if lk < 0 or alvo not in _IDX:
                return m.group(0)
            ret = re.match(r'cpu->gpr\[31\] = 0x([0-9A-F]{8})u;', corpo[lk:])
            if not ret:
                return m.group(0)
            r = ret.group(1)
            if ('block_%s:' % r) not in corpo:
                return m.group(0)
            n_jal += 1
            return ('{ if (__builtin_expect(g_ps2_ver_ok[%du] == g_cod_ver, 1)) { uint32_t _v = g_cod_ver; '
                    'cpu->pc = 0; func_%s(cpu); '
                    'if (cpu->pc == 0x%su && g_cod_ver == _v) { cpu->pc = 0; psx_check_interrupts_at(cpu, 0x%su); goto block_%s; } '
                    'return; } cpu->pc = 0x%su; return; }  /* V33 jal direto -> 0x%s */'
                    % (_IDX[alvo], alvo, r, r, r, alvo, alvo))
        partes[pi] = re.sub(r'cpu->pc = 0x([0-9A-F]{8})u; return;  /\* CPS jal -> 0x[0-9A-F]{8} \*/', _troca, corpo)
    s = ''.join(partes)
    sys.stderr.write('transformar_gerado: %d jal diretos\n' % n_jal)

# 9b. 0.54.0 (JALR_DIRETO = True no jogo_transformar.py): "jalr" com retorno em $ra, o mesmo do V33 para
# chamada por ponteiro. O alvo roda ali mesmo, na ordem do laço de despacho do port (ps2_chamar_indireto:
# gancho do jogo ps2_nat_fora, região nativa, função recompilada); se voltou para o endereço de retorno e
# nenhum código foi sobrescrito, segue no bloco seguinte. Alvo que ninguém aqui roda (BIOS, interpretador)
# ou que saiu por outro caminho: volta ao laço de despacho com cpu->pc como está, igual a antes.
# Medido no PS2 real (Crash 3, fase do avião): 1,56 milhão de voltas do laço em 18 s, 360 mil só de um
# "jalr" (8001981C) com o retorno e o salto seguinte.
if J.JALR_DIRETO and not ent.endswith('_dispatch.c') and '/* CPS jalr */' in s:
    partes = re.split(r'(?=\n(?:static )?void \w+\(CPUState\*)', s)
    n_jalr = 0
    for pi, corpo in enumerate(partes):
        def _troca_jalr(m):
            global n_jalr
            ini = m.start()
            lk = corpo.rfind('cpu->gpr[31] = 0x', max(0, ini - 4000), ini)
            if lk < 0:
                return m.group(0)
            ret = re.match(r'cpu->gpr\[31\] = 0x([0-9A-F]{8})u;  /\* jalr link before delay slot \*/', corpo[lk:])
            # o link tem de ser o DESTE jalr: nenhum outro fim de bloco entre os dois
            if not ret or 'return;' in corpo[lk:ini] or ('block_%s:' % ret.group(1)) not in corpo:
                return m.group(0)
            r = ret.group(1)
            n_jalr += 1
            return ('{ uint32_t _v = g_cod_ver; cpu->pc = %s; '
                    'if (ps2_chamar_indireto(cpu, %s) && cpu->pc == 0x%su && g_cod_ver == _v) '
                    '{ cpu->pc = 0; psx_check_interrupts_at(cpu, 0x%su); goto block_%s; } return; }  /* 0.54 jalr direto */'
                    % (m.group(1), m.group(1), r, r, r))
        partes[pi] = re.sub(r'cpu->pc = (_jt_[0-9A-F]{8}); return;  /\* CPS jalr \*/', _troca_jalr, corpo)
    s = ''.join(partes)
    if n_jalr:
        _aj = '''/* 0.54.0: chamada por ponteiro sem o laço de despacho (transformar_gerado.py, JALR_DIRETO) */
extern int ps2_nat_fora(CPUState *cpu, uint32_t alvo) __attribute__((weak));
extern int ps2_nat_regiao(CPUState *cpu, uint32_t alvo);
extern int psx_dispatch_game_compiled(CPUState *cpu, uint32_t addr);
static inline int ps2_chamar_indireto(CPUState *cpu, uint32_t alvo)
{
    return (&ps2_nat_fora && ps2_nat_fora(cpu, alvo)) || ps2_nat_regiao(cpu, alvo) || psx_dispatch_game_compiled(cpu, alvo);
}
'''
        _m = re.search(r'\n(?:static )?void \w+\(CPUState\*', s)
        s = s[:_m.start() + 1] + _aj + s[_m.start() + 1:]
    sys.stderr.write('transformar_gerado: %d jalr diretos\n' % n_jalr)

# 9c. 0.55.0 (JR_LOCAL = True no jogo_transformar.py): "jr" por registrador que não é $ra (o "switch" do
# jogo, por tabela de salto) cujo destino é um bloco DESTA função: goto direto, como o recompilador já faz
# para "j". Antes saía para o laço de despacho, que entrava de novo na mesma função pela entrada "alias";
# e, como a função saía com cpu->pc diferente do endereço de retorno, a chamada direta de quem a chamou
# (V33, 0.54) também se perdia e o "jr $ra" seguinte ia pelo laço. Os destinos aceitos são as entradas
# "alias" da tabela de despacho (endereços que o recompilador achou como ponteiro) que têm bloco nesta
# função; qualquer outro valor sai para o laço de despacho como antes.
# Medido no PS2 real (Crash 3, fase do avião, já com a 0.54): 8001DF80 (destino de tabela) e 80019824 (o
# retorno de quem chamou) com 120 mil voltas do laço cada em 18 s.
if J.JR_LOCAL and not ent.endswith('_dispatch.c') and '/* CPS: jr cpu->gpr[' in s:
    _d = os.path.join(os.path.dirname(os.path.abspath(ent)), J.EXE + '_dispatch.c')
    _alias = set(re.findall(r'\{0x([0-9A-F]{8})u, 0x00000000u, \d+u, \d+u, func_\1\}', open(_d, errors='replace').read()))
    partes = re.split(r'(?=\n(?:static )?void \w+\(CPUState\*)', s)
    n_jr = 0
    for pi, corpo in enumerate(partes):
        if '/* CPS: jr cpu->gpr[' not in corpo:
            continue
        casos = sorted(_alias & set(re.findall(r'\nblock_([0-9A-F]{8}):', corpo)))
        if not casos:
            continue
        _sw = ' '.join('case 0x%su: goto block_%s;' % (c, c) for c in casos)
        def _troca_jr(m):
            global n_jr
            if m.group(2) == '31':
                return m.group(0)
            n_jr += 1
            return ('switch (%s) { %s default: break; }  /* 0.55 jr local */\n    %s'
                    % (m.group(1), _sw, m.group(0)))
        partes[pi] = re.sub(r'cpu->pc = (_jt_[0-9A-F]{8}); return;  /\* CPS: jr cpu->gpr\[(\d+)\] \*/', _troca_jr, corpo)
    s = ''.join(partes)
    sys.stderr.write('transformar_gerado: %d jr locais\n' % n_jr)

if ent.endswith('_dispatch.c'):
    velho = 'static const PsxGameDispatchEntry* psx_game_find_entry(uint32_t addr) {'
    if velho not in s:
        sys.exit('transformar_gerado: busca do despacho nao encontrada')
    s = s.replace(velho, 'static const PsxGameDispatchEntry* psx_game_find_entry_busca(uint32_t addr) {', 1)
    i = s.index('psx_game_find_entry_busca(uint32_t addr) {')
    fim = s.index('\n}\n', i) + 3
    cache = '''
/* ps2: cache direto na frente da busca binária (tools/transformar_gerado.py) */
static const PsxGameDispatchEntry* psx_game_find_entry(uint32_t addr) {
    static struct { uint32_t addr; const PsxGameDispatchEntry* e; } cache[8192];
    uint32_t i = (addr >> 2) & 8191u;
    const PsxGameDispatchEntry* e;
    if (cache[i].e && cache[i].addr == addr) return cache[i].e;
    e = psx_game_find_entry_busca(addr);
    if (e) { cache[i].addr = addr; cache[i].e = e; }
    return e;
}
'''
    s = s[:fim] + cache + s[fim:]

    # 8. V31: despacho mais barato.
    #  - validade do código: cada entrada guarda a "versão" (g_cod_ver) em que
    #    foi conferida; só confere de novo se alguma escrita sujou um grânulo
    #    limpo desde então (ram.h: ps2_cod_marcar sobe a versão);
    #  - sem a chamada de psx_vsync_query_hle_try (no PS2 sempre devolve 0);
    #  - checagem de interrupção em linha (fast_memory.h).
    velho = """    if (entry->range_count == 0 || !dirty_ram_text_native_ok_ranges_from(
            &k_psx_game_code_ranges[entry->range_index].lo, entry->range_count, addr)) return 0;
    psx_check_interrupts_dispatch_entry(cpu, addr);"""
    if velho not in s:
        sys.exit('transformar_gerado: validacao do despacho nao encontrada')
    s = s.replace(velho, """    {
        uint32_t idx = (uint32_t)(entry - k_psx_game_dispatch);
        if (__builtin_expect(g_ps2_ver_ok[idx] != g_cod_ver, 0)) {
            uint32_t v = g_cod_ver;
            if (entry->range_count == 0 || !dirty_ram_text_native_ok_ranges_from(
                    &k_psx_game_code_ranges[entry->range_index].lo, entry->range_count, addr)) return 0;
            g_ps2_ver_ok[idx] = v;
        }
    }
    psx_check_interrupts_at(cpu, addr);""", 1)
    velho = """    {
        extern int psx_vsync_query_hle_try(CPUState* cpu, uint32_t addr);
        if (psx_vsync_query_hle_try(cpu, addr)) return 1;
    }"""
    if velho not in s:
        sys.exit('transformar_gerado: vsync_query do despacho nao encontrado')
    s = s.replace(velho, "    /* (V31: psx_vsync_query_hle_try removido: no PS2 sempre 0) */", 1)
    s = s.replace('/* ps2: cache direto na frente da busca binária', 'uint32_t g_ps2_ver_ok[PSX_GAME_DISPATCH_COUNT];   /* V31/V33 */\n/* ps2: cache direto na frente da busca binária', 1)
    # V56: as faixas de código do despacho dizem quais páginas da RAM têm
    # código compilado (ram.h: g_cod_pag)
    s += '''
/* ps2 (V56): páginas da RAM com código compilado (ver ram.h) */
void ps2_despacho_paginas_de_codigo(void)
{
    extern void ps2_cod_so_codigo(const uint32_t *faixas, uint32_t n);
    /* lida como pares {início, tamanho}, como dirty_ram_text_native_ok_ranges_from */
    _Static_assert(sizeof(k_psx_game_code_ranges[0]) == 2u * sizeof(uint32_t), "faixa = {lo, len}");
    ps2_cod_so_codigo(&k_psx_game_code_ranges[0].lo,
                      (uint32_t)(sizeof(k_psx_game_code_ranges) / sizeof(k_psx_game_code_ranges[0])));
}
'''
    if '#include "fast_memory.h"' not in s:
        s = s.replace('uint32_t g_ps2_ver_ok[', '#include "fast_memory.h"\nuint32_t g_ps2_ver_ok[', 1)

# V59: checagem de interrupção só nos desvios para TRÁS (laços) e nas
# outras saídas (chamadas, saltos por registrador). Nos desvios para a
# frente ela saía em ~82% dos desvios do jogo (~8 instruções cada, ~1,6 MB
# de código): um trecho sem laço termina logo e a interrupção é vista no
# próximo laço.
if not ent.endswith('_dispatch.c') and not ent.endswith('_decls.h'):
    linhas = s.split('\n')
    bloco = None
    tiradas = 0
    chk = re.compile(r'psx_check_interrupts_at\(cpu, 0x([0-9A-Fa-f]{8})u\);\s*')
    for i, l in enumerate(linhas):
        m = re.match(r'\s*block_([0-9A-Fa-f]{8})\s*:', l)
        if m:
            bloco = int(m.group(1), 16)
            continue
        # começo de função (qualquer variação da assinatura): esquece o bloco
        if re.match(r'\s*(?:static\s+)?(?:inline\s+)?void\s+\w+\s*\(\s*CPUState\s*\*', l):
            bloco = None
            continue
        if bloco is None or 'psx_check_interrupts_at' not in l:
            continue
        def _tira(m, i=i, l=l):
            global tiradas
            alvo = m.group(1)
            resto = l[m.end():]
            prox = linhas[i + 1] if i + 1 < len(linhas) else ''
            vai = resto.startswith('goto block_%s;' % alvo) or (not resto.strip() and prox.strip().startswith('goto block_%s;' % alvo))
            # (alvo e rótulo com o mesmo texto: o gerador escreve os dois em maiúsculas)
            if vai and int(alvo, 16) > bloco:
                tiradas += 1
                return ''
            return m.group(0)
        linhas[i] = chk.sub(_tira, l)
    s = '\n'.join(linhas)
    sys.stderr.write('transformar_gerado: %d checagens de interrupcao para a frente tiradas\n' % tiradas)

s = J.antes_r0(s)
# V63: escrita no r0 (ex.: "mfc2 zero, $9" no desenho do Crash 2, 0x80042E08). No R3000 o r0 é
# sempre 0; o código gerado gravava cpu->gpr[0] e tudo que comparava com zero (beqz, move)
# passava a usar lixo: callback de VSync saltando para 0 e ponteiros 0x0F0F0F0F.
_n63 = 0
if J.R0_ZERO:
    s, _n63 = re.subn(r'cpu->gpr\[0\] = ([^;]+);', r'(void)(\1);', s)
if _n63: print('transformar_gerado: V63 %d escritas no r0 removidas' % _n63, file=sys.stderr)

s = J.fim(s)
open(sai, 'w', encoding='utf-8').write(s)
