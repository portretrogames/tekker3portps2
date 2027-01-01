#!/usr/bin/env python3
"""compara_asm.py: o que mudou no código de máquina do EE entre duas compilações.

  compara_asm.py ANTES DEPOIS            tabela: funções que mudaram, da maior diferença para a menor
  compara_asm.py ANTES DEPOIS FUNCAO     essa função lado a lado (só os trechos diferentes, com 3 linhas em volta)

ANTES e DEPOIS: dois .o (melhor: endereço não atrapalha) ou dois ELF com símbolos, do mesmo compilador.
Em ELF, um endereço que andou aparece como número diferente; por isso "só números" sai num grupo à parte.
Uma constante trocada também cai nesse grupo: na dúvida, comparar os .o.
A nota é do asm-differ (0 = igual); em "só números", o que sai é quantas linhas mudaram. NÃO mede velocidade: para isso, só o PS2.
Usa o diff.py do asm-differ (domínio público) já instalado; outro lugar: ASM_DIFFER=/caminho/diff.py
"""
import os, re, subprocess, sys, types
sys.dont_write_bytecode = True      # não deixar __pycache__ na pasta do asm-differ
DIFF = os.environ.get('ASM_DIFFER') or os.path.expanduser('~/estudos/testes/decomp-teste/tools/asm-differ/diff.py')
OBJDUMP = os.path.expanduser('~/ps2dev/ps2dev/ee/bin/mips64r5900el-ps2-elf-objdump')

if len(sys.argv) not in (3, 4):
    sys.exit(__doc__)
antes, depois = sys.argv[1:3]
funcao = sys.argv[3] if len(sys.argv) == 4 else None

# O diff.py exige o watchdog (só usado no modo -w) e um diff_settings.py: os dois entram vazios.
for m in ('watchdog', 'diff_settings'):
    sys.modules.setdefault(m, types.ModuleType(m))
sys.path.insert(0, os.path.dirname(DIFF))
import diff
sys.argv = ['diff.py', 'x', '--format', 'plain', '--max-size', '100000', '-U', '3']
if not getattr(diff, 'parser', None):
    diff.main_early()
cfg = diff.create_config(diff.parser.parse_args(), diff.create_project_settings(
    {'arch': 'mipsee', 'objdump_executable': OBJDUMP, 'show_line_numbers_default': False}))


def funcoes(arq):
    """nome -> texto do objdump; nomes repetidos (static) viram nome#2, nome#3"""
    r = subprocess.run([OBJDUMP, '-m', 'mips:5900', '-d', '-rz', '-j', '.text', arq], capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stderr)
    f, vezes = {}, {}
    for bloco in re.split(r'\n(?=[0-9a-f]+ <[^\n]*>:\n)', r.stdout)[1:]:
        cab, _, corpo = bloco.partition('\n')
        nome = re.match(r'\S+ <(.*)>:', cab)[1]
        n = vezes[nome] = vezes.get(nome, 0) + 1
        # Endereço de 8 dígitos sai sem espaço na frente e o asm-differ pularia a linha (daria "tudo igual").
        f[nome if n == 1 else f'{nome}#{n}'] = re.sub(r'(?m)^(?=[0-9a-f]+:\t)', ' ', corpo.rstrip('\n'))
    if not f:
        sys.exit(f'{arq}: nenhuma função (ELF sem símbolos?)')
    return f


OBJETO = open(antes, 'rb').read(17)[16] == 1       # .o (e não ELF ligado)
A, B = funcoes(antes), funcoes(depois)
if funcao:
    for nome, f in ((antes, A), (depois, B)):
        if funcao not in f:
            sys.exit(f'{funcao}: não existe em {nome}')
    print(diff.Display(A[funcao], B[funcao], cfg).run_diff()[0])
    sys.exit()



def forma(texto, sem_numeros):
    """código sem a coluna do endereço (nem o deslocamento da relocação); sem_numeros: também sem constantes e endereços"""
    t = []
    for l in texto.split('\n'):
        c = l.split('\t')
        if 'R_MIPS_' in l:
            r = l.split(':', 1)[1].strip()
            if 'R_MIPS_26' not in r:            # o destino do j/jal já entra pelo nome, abaixo
                t.append(re.sub(r'\+0x[0-9a-f]+$', '', r) if sem_numeros else r)
        elif len(c) >= 3:
            nome, args = c[2].strip(), '\t'.join(c[3:])
            if nome in ('j', 'jal'):            # destino pelo nome da função: o endereço dela pode andar
                m = re.search(r'<(.*)>', args)
                t.append(f'{nome} {m[1] if m else args}')
            elif not sem_numeros:
                t.append(c[1])
            else:                               # mnemônico e registradores, sem constantes
                args = re.sub(r'\s*<.*>', '', args)
                if nome in diff.MIPS_SETTINGS.instructions_with_address_immediates:
                    args = re.sub(r'(0x)?[0-9a-f]+$', '#', args)
                t.append(nome + ' ' + re.sub(r'(?<![\w$.])-?(0x[0-9a-f]+|[0-9]+)\b', '#', args))
    while t and t[-1].strip() in ('nop', '00000000'):       # enchimento entre funções
        t.pop()
    return t


iguais, codigo, numeros = 0, [], []
for nome in A.keys() & B.keys():
    if forma(A[nome], False) == forma(B[nome], False):
        iguais += 1
        continue
    if OBJETO and not diff.do_diff(diff.process(A[nome], cfg), diff.process(B[nome], cfg), cfg).score:
        iguais += 1         # só mudou a posição das variáveis (.bss+0x4c0), sempre do mesmo jeito
        continue
    x, y = forma(A[nome], True), forma(B[nome], True)
    if x == y:
        numeros.append((sum(a != b for a, b in zip(forma(A[nome], False), forma(B[nome], False))), nome, len(x), len(y)))
        continue
    x, y = diff.process(A[nome], cfg), diff.process(B[nome], cfg)
    codigo.append((diff.do_diff(x, y, cfg).score, nome, len(x), len(y)))
print(f'{iguais} iguais, {len(codigo)} com código diferente, {len(numeros)} só com números diferentes')
for titulo, a, b in (('Só no antes', A, B), ('Só no depois', B, A)):
    if a.keys() - b.keys():
        print(f'{titulo}: ' + ', '.join(sorted(a.keys() - b.keys())))
for titulo, lista in (('Código diferente', codigo), ('Só números', numeros)):
    if lista:
        print(f'\n{titulo}:\n{"   nota" if lista is codigo else "  linhas"}  instruções     função')
    for nota, nome, x, y in sorted(lista, reverse=True)[:40]:
        print(f'{nota:7}  {x:5} -> {y:<5} {nome}')
    if len(lista) > 40:
        print(f'         ... e mais {len(lista) - 40}')
