#!/usr/bin/env python3
"""psyq_lista.py — escreve o tools/psyq.txt de um port de recompilação (kit 0.42.0; 0.43.0: LIBGTE/LIBGPU).

Liga as funções da Psy-Q achadas pelo rg_psyq no executável do jogo à camada
nativa do kit (kit/ps1/psyq.c), no modelo da Mega Man X Collection: a troca é
por NOME de função da biblioteca, a mesma em todos os jogos.

  psyq_lista.py <EXE ou .bin> <relatório do rg_psyq (.csv)> -o tools/psyq.txt
  psyq_lista.py --exe <.bin> -o jogo.exe        (só tira o executável; teste do make test)

Só entra a função cujo corpo (até o "jr ra" e o slot de atraso, com os alvos
de j/jal zerados) é um dos corpos conferidos para aquela nativa (CORPOS, abaixo:
hash do corpo, não os bytes). Corpo diferente = outra versão da biblioteca: fica
de fora e é avisado; conferir com o psyq_test antes de acrescentar o hash.
O relatório vem do rg_psyq: `rg_psyq.py completo ...` (colunas endereco,nome)
ou `rg_psyq.py identificar ...` (endereco,tamanho,nome,...).
"""
import csv, hashlib, os, re, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nativo import ler_exe   # .bin ou PS-X EXE

# nome -> hashes (sha1 dos 8 primeiros hex) dos corpos conferidos com o psyq_test
CORPOS = {
    # LIBC2 (Tekken 3, 1997)
    'memset': ('1d7d824e',), 'bzero': ('8b2c0ed5',), 'memcpy': ('6beae879',), 'strlen': ('4704b3f2',),
    'strcpy': ('c78b2f67',), 'strcmp': ('af005279',), 'strncmp': ('8d140432',),
    # LIBGTE (mesmo corpo no Tekken 3 e nos Crash 1/2/3)
    'SetRotMatrix': ('d99a7e99',), 'SetTransMatrix': ('f0f42229',), 'SetGeomOffset': ('97e44469',),
    'RotTransPers': ('302802c2',),
    # kit 0.43 — LIBGTE (matrizes), conferidas no Tekken 3 e nos Crash 1/2/3
    'MulMatrix0': ('80a5599e',), 'ApplyRotMatrix': ('002dd27b',), 'ReadLightMatrix': ('35174e03',),
    'MulMatrix': ('95870b03',), 'MulMatrix2': ('a9d30abc',), 'ApplyMatrix': ('23804ca8',),
    'ScaleMatrix': ('018c921d', '4b6c0f35'), 'SetLightMatrix': ('a32114cf',), 'SetColorMatrix': ('db638625',),
    'SetBackColor': ('d0a3836f',), 'SetFarColor': ('8f67004e',), 'NormalClip': ('40a20de1',),
    'TransposeMatrix': ('1f08367e',), 'TransMatrix': ('e32675c1',), 'RotTrans': ('c8c27c5d',),
    # kit 0.43 — LIBGPU (primitivas na RAM). ClearOTag: o corpo tem os endereços do jogo (um hash por jogo)
    'GetTPage': ('7aa74b14',), 'GetClut': ('26297ec7',), 'NextPrim': ('ca159e5b',),
    'IsEndPrim': ('b373b920',), 'AddPrim': ('3b7abdd0',), 'AddPrims': ('6654c26d',), 'CatPrim': ('6b90b43b',),
    'TermPrim': ('98d7b251',), 'SetSemiTrans': ('3e6e2289',), 'SetShadeTex': ('db2b885f',),
    'SetPolyF3': ('3d400566', '435853db'), 'SetPolyFT3': ('9639ca47', 'f07e2503'),
    'SetPolyG3': ('d2c53800', 'f535fdcc'), 'SetPolyGT3': ('8c427a4e', 'd1789a6d'),
    'SetPolyF4': ('bd4bd6f5', 'f94b5600'), 'SetPolyFT4': ('2e7a1504', 'dbfecb54'),
    'SetPolyG4': ('2207569b', '408d38de'), 'SetPolyGT4': ('e7a53072', 'f0033c87'),
    'SetSprt8': ('ae52954a', 'bfb24859'), 'SetTile': ('e2595b2f', 'f8d14c82'),
    'ClearOTag': ('2f0310e2', '60951d04'), 'SetSprt16': ('f4dc130a', 'eeac23dd'), 'SetSprt': ('27a5434b', '9917f897'),
    'SetTile1': ('eb91f9e9', 'a3a6abfc'), 'SetTile8': ('41d891e6', '593511c5'), 'SetTile16': ('f721d7ef', 'd774f9c4'),
    'SetLineF2': ('e06142cb', 'e7d9c3e4'), 'SetLineG2': ('d9a156ae', '8eb0eee4'), 'SetLineF3': ('f1609c64', 'bff1896f'),
    'SetLineG3': ('a3923a21', '0b71176e'), 'SetLineF4': ('e9db7433', '6bde2bc4'), 'SetLineG4': ('bbf1df62', '5f0eb3fc'),
    # kit 0.61 — LIBGTE e LIBGPU que faltavam (psyq_ia.py); conferidas no SOTN, no Yu-Gi-Oh, no Tekken 3 e nos Crash
    'SetVertex0': ('ec82e220',), 'SetVertex1': ('6f8fbb96',), 'SetVertex2': ('a2300884',), 'AverageSZ3': ('d1ad3948',),
    'SetBlockFill': ('ff1fef6e',), 'SetRGBfifo': ('f517d63f',), 'SetIR123': ('59ce1172',), 'SetSZfifo3': ('3ac6eed5',),
    'SetSXSYfifo': ('c5460cfc',), 'SetRii': ('1aa18970',), 'SetMAC123': ('4c94175e',), 'SetSZfifo4': ('8a494bb9',),
    'DpqColor': ('a919e33a',), 'NormalColor': ('5850a1ac',), 'AverageSZ4': ('2399b3b7',), 'ReadSZfifo3': ('6f482c6c',),
    'SetVertexTri': ('c1c84cba',), 'ReadSZfifo4': ('d411d625',), 'NormalColorCol': ('d316b190',),
    'AverageZ3': ('b87e9049',), 'LocalLight': ('653b9858',), 'NormalColorDpq': ('90549ae5',),
    'ColorCol': ('b0c7b3bc',), 'ColorDpq': ('6e95650c',), 'Square0': ('f4a4e011',), 'AverageZ4': ('99f1e85d',),
    'RotTransSV': ('51c7937e',), 'NormalColor3': ('1f25ca1e',), 'RotAverageNclip3_nom': ('3c5f9e7c',),
    'ReadColorMatrix': ('a3c0be9c',), 'ReadRotMatrix': ('e0b65db9',), 'RotTransPers3': ('8bb35b3b',),
    'RotAverage3': ('bc58334f',), 'SetDrawStp': ('aa20d096',), 'SetPriority': ('18692b38', 'ff471c0c', 'd9a86ec6',),
    'SetDefDispEnv': ('664a2c02',), 'NormalColorCol3': ('abdfbb4e',), 'RotAverage4': ('d41bad78',),
    'MulRotMatrix0': ('a9298c83',), 'SetMulMatrix': ('68aca911',),
    # kit 0.62 — conferidas no Tekken 3, Crash 2 e 3, SOTN e Yu-Gi-Oh (o SetDrawTPage do Crash 1 é outro corpo: fica de fora)
    'SetDrawTPage': ('b1982030',), 'ReadGeomOffset': ('2d921d66',), 'NormalColorDpq3': ('bf018c22',),
    'RotColorDpq': ('55e6722d',), 'ApplyMatrixSV': ('cb189d4e',), 'SetMulRotMatrix': ('e1214c0e',),
    # kit 0.63 — bcopy conferido no Yu-Gi-Oh (nos Crash é chamada da BIOS), MulRotMatrix no SOTN
    'bcopy': ('67252cfb',), 'MulRotMatrix': ('3cb449a2',),
    # kit 0.64 — onde há mais de um corpo, muda só o endereço do jogo (GetDrawEnv, get_cs, get_ofs, RotMatrixX/Z) ou a compilação
    'memchr': ('5411282d',), 'memmove': ('0f1fe652', 'b1dd13ad'), 'strncpy': ('d3379b8b',), 'MargePrim': ('6ddbfc63', '6e062451', '59871f04'),
    'SetDrawMove': ('cd3cfaa7',), 'GetDrawEnv': ('127d8b2b',), 'get_cs': ('bbfa2ef1', '70a3add8'), 'get_ofs': ('9ba2da95', '2221e220'),
    'get_tw': ('dadf91eb', '8b99c359'), 'gte_scale_matrix': ('fb98e1e6',), 'ScaleMatrixL': ('1bd16e99',),
    'RotMatrixX': ('93a68dca', '3d291b52'), 'RotMatrixZ': ('3b70657a', '8babb5c0'), 'RotTransPersN': ('e48a4015',),
    # kit 0.65 — onde há mais de um corpo, muda só o endereço do jogo (ou a versão: get_mode, get_ce, ApplyMatrixLV, CdIntToPos)
    'toupper': ('a8eca5db',), 'tolower': ('c07f7a00',), 'SetDrawLoad': ('b81a345c',), 'SetDrawMode': ('a0803f93',),
    'get_mode': ('3bf65c5c', 'cf54c16e'),
    'get_ce': ('0ee52bf4', '0056a039', 'c95f70a3', 'a1c2b120', 'daee5440', 'c4550711'),
    'gte_read_lc': ('2801dc6d', 'b9d91885'), 'gte_apply_matrixl': ('85e5fe66',), 'gte_apply_matrixll': ('9574114c',),
    'SquareRoot0': ('eb83a36b', 'd40f6c42', '525fda04', '92e6cff5'), 'ApplyMatrixLV': ('25e635ec', '865ef0fa'),
    'ApplyRotMatrixLV': ('2d2cab78',), 'ColorMatCol': ('585da6a2',), 'CdIntToPos': ('85b033a1', '1b70d3bd'),
    'CdPosToInt': ('9bdfaaae',), 'mem2mem': ('fd489bda', '0e4f6b44'), '_spu_2pitch': ('546da1f8',),
    '_spu_note2pitch': ('8ed80f45',), '_spu_pitch2note': ('efdf2284',), 'parcpy': ('43ebec94',), 'rescpy': ('bec584af',),
    'DsIntToPos': ('85b033a1',), 'DsPosToInt': ('9bdfaaae',), 'sin_1': ('417b753b', 'dd79e53d'),
    'rcos': ('3f448f8f', '603ebd90'), 'csincos': ('4297cfbc',), 'catan': ('ef6f41e4',), 'gteMIMefunc': ('167870ae',),
    'RotTransPers4': ('f9dd6c3c',), 'RotAverageNclip3': ('2eb2c81b',), 'RotAverageNclip4': ('f83ff4a0',),
    'RotMatrix': ('a09484ec', '3a9f9493'), 'RotMatrixYXZ': ('970bf478', '1171566e'), 'RotMatrixZYX': ('216839fc',),
    'RotMatrixY': ('aa5f03a5', 'b7a8b2a4'), 'RotMatrixZXY': ('2beeff71',), 'RotMatrixZYX_gte': ('ad279ec0',),
    'RotMatrix_gte': ('51067c20',), 'RotMatrixYXZ_gte': ('1e60d586',), 'SetDQA': ('86d176f9',), 'SetDQB': ('df7a5ec0',),
    'InvSquareRoot': ('5c835277',), 'SquareRoot12': ('a10f1f4f',), 'CompMatrix': ('eee6e413',), 'SetIR0': ('559c57a8',),
    'SetData32': ('bcac452a',), 'NormalClipS': ('9c82d1ca',), 'RotAverageNclipColorCol3': ('1abde459',),
    '_SsUtResolveADSR': ('1235a71c',), '_SsUtBuildADSR': ('13ffd4d0',),
}


def corpo(exe, end):
    t_addr = struct.unpack('<I', exe[0x18:0x1C])[0]
    o = 0x800 + end - t_addr
    pal = []
    for k in range(400):
        if o + 4 * k + 4 > len(exe):
            return None
        w = struct.unpack('<I', exe[o + 4 * k:o + 4 * k + 4])[0]
        if (w >> 26) in (2, 3):
            w &= 0xFC000000          # j/jal: alvo depende do endereço
        pal.append(w)
        if len(pal) >= 2 and pal[-2] == 0x03E00008:
            return pal
    return None


def stub_bios(exe, end):
    """li t2, 0xA0/0xB0/0xC0; jr t2 (função da LIBC.LIB que só chama a BIOS)"""
    t_addr = struct.unpack('<I', exe[0x18:0x1C])[0]
    o = 0x800 + end - t_addr
    w0, w1 = struct.unpack('<2I', exe[o:o + 8])
    return w0 in (0x240A00A0, 0x240A00B0, 0x240A00C0) and w1 == 0x01400008


def assinatura(pal):
    return hashlib.sha1(struct.pack('<%dI' % len(pal), *pal)).hexdigest()[:8]


def nomes_do_kit():
    c = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'psyq.c')
    return re.findall(r'\{ "(\w+)",\s+ps2_psyq_\1,', open(c, encoding='utf-8').read())


def main():
    a = sys.argv[1:]
    if '-o' not in a:
        sys.exit(__doc__)
    i = a.index('-o')
    saida = a[i + 1]
    del a[i:i + 2]
    descobrir = '--descobrir' in a      # liga todos os nomes do kit, conferidos ou não (só para o psyq_test achar os corpos novos)
    if descobrir:
        a.remove('--descobrir')
    if a[0] == '--exe':
        open(saida, 'wb').write(ler_exe(a[1]))
        return
    exe = ler_exe(a[0])
    kit = nomes_do_kit()
    # rotina já traduzida em tools/nativas.txt (ao lado da saída) fica com a tradução
    nativas = set()
    lista = os.path.join(os.path.dirname(os.path.abspath(saida)), 'nativas.txt')
    if os.path.exists(lista):
        for l in open(lista):
            l = l.split('#')[0].strip()
            if l.startswith('O ') or l.startswith('E '):        # 0.53.0: opção do nativo.py (ex.: "O chamada_direta")
                continue
            if l.startswith('R '):
                nativas.update(e.strip().upper() for e in l.split('>')[1].replace(',', ' ').split())
            elif l:
                nativas.add(l.split(':')[0].strip().upper())
    linhas, fora = [], []
    vistos = set()
    for r in csv.DictReader(open(a[1], encoding='utf-8')):
        nome = r.get('nome', '')
        if nome not in kit:
            continue
        end = int(r['endereco'], 16)
        if end in vistos:
            continue
        vistos.add(end)
        if '%08X' % end in nativas:
            print('psyq_lista: %08X %s já está em nativas.txt (fica a tradução)' % (end, nome))
            continue
        pal = corpo(exe, end)
        if pal is None and stub_bios(exe, end):
            continue                 # LIBC.LIB: chama a BIOS (A0/B0/C0), que já é nativa (bios_hle.c)
        h = assinatura(pal) if pal else '?'
        if h in CORPOS.get(nome, ()):
            linhas.append('%08X %s' % (end, nome))
        elif descobrir and pal:
            linhas.append('%08X %s # corpo %s' % (end, nome, h))
        else:
            fora.append('%08X %s (corpo %s)' % (end, nome, h))
    with open(saida, 'w') as f:
        f.write('# Funções Psy-Q que rodam na camada nativa do kit (kit/ps1/psyq.c).\n'
                '# Gerado por kit/ps1/ferramentas/psyq_lista.py a partir do rg_psyq; conferido pelo psyq_test (make test).\n')
        for l in sorted(linhas):
            f.write(l + '\n')
    print('psyq_lista: %d funções ligadas em %s' % (len(linhas), saida))
    for l in fora:
        print('psyq_lista: fora (corpo não conferido): ' + l)


if __name__ == '__main__':
    main()
