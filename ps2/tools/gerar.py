#!/usr/bin/env python3
"""gerar.py — refaz o C do jogo (../gerado, fora do git) com as sementes e o corte guardados no git.

  python3 tools/gerar.py            grava em ../gerado (o que havia lá vai para ../gerado.antes)
  python3 tools/gerar.py --so-ver   gera numa pasta temporária e só diz o que mudaria

Usa o gerador já compilado de referencia/ sem mexer em nada de lá: o game.toml é lido, ajustado numa pasta temporária e
descartado. Entradas a mais: tools/sementes_ponteiros.txt. Depois: make clean && make."""
import filecmp, pathlib, re, shutil, subprocess, sys, tempfile

PS2 = pathlib.Path(__file__).resolve().parent.parent
COD = PS2.parent
REF = COD / 'referencia/Tekken3Recompiled'
PSXR = REF / 'psxrecomp'
EXE = COD / 'referencia/exe/SLUS_004.02'
SAIDA = COD / 'gerado'
# O código acaba em 80095278 e tem mais um bloco em 800B0548-800B2000 (não cortar antes). Daí para cima o executável só tem
# zeros e dados, que o gerador lia como 17.858 "funções". As chamadas do jogo para 800B2658 em diante são para código que
# vem do CD: passam pelo despacho do mesmo jeito. Conferido em 31/12/2026: ps2/docs/CORTE-DO-GERADO.md.
TEXT_SIZE = '0x000A2000'


def main():
    toml = (REF / 'game.toml').read_text(encoding='utf-8')
    extras = re.findall(r'^\s*(0x[0-9A-Fa-f]{8})', (PS2 / 'tools/sementes_ponteiros.txt').read_text(encoding='utf-8'), re.M)
    with tempfile.TemporaryDirectory(prefix='gerar_', dir=pathlib.Path.home() / '.cache') as t:
        t = pathlib.Path(t)
        (t / 'seeds.txt').write_text((REF / 'seeds/ghidra_funcs.txt').read_text().rstrip('\n') + '\n' + '\n'.join(extras) + '\n')
        troca = {'exe': EXE, 'seeds': t / 'seeds.txt', 'text_size': TEXT_SIZE}
        for k, v in troca.items():
            if v:
                toml, n = re.subn(rf'^{k}\s*=.*$', lambda m: f'{k} = "{v}"', toml, count=1, flags=re.M)
                if n != 1:
                    sys.exit(f'gerar: não achei "{k}" no game.toml')
        i = toml.index('[recompiler]')
        toml = toml[:i] + re.sub(r'^out_dir\s*=.*$', lambda m: f'out_dir = "{t}/generated"', toml[i:], count=1, flags=re.M)
        (t / 'game.toml').write_text(toml, encoding='utf-8')
        (t / 'generated').mkdir()
        r = subprocess.run([str(PSXR / 'recompiler/build/psxrecomp-game'), '--config', 'game.toml', '--project-root', str(PSXR.parent)],
                           cwd=t, capture_output=True, text=True)
        novos = sorted((t / 'generated').glob('*_full_*.c'))
        if r.returncode or not novos:
            sys.exit('gerar: o gerador falhou\n' + (r.stdout + r.stderr)[-2000:])
        atual = {p.name for p in SAIDA.iterdir()} if SAIDA.is_dir() else set()
        novo = {p.name for p in (t / 'generated').iterdir()}
        muda = [n for n in sorted(atual | novo) if n not in atual or n not in novo or not filecmp.cmp(SAIDA / n, t / 'generated' / n, False)]
        print(f'gerar: {len(novos)} arquivos de código; mudam {len(muda)} arquivos')
        if '--so-ver' in sys.argv or not muda:
            return
        antes = SAIDA.with_name(SAIDA.name + '.antes')
        if SAIDA.exists():
            if antes.exists():
                sys.exit(f'gerar: {antes} já existe; confira e tire do caminho antes')
            SAIDA.rename(antes)
        shutil.copytree(t / 'generated', SAIDA)
        print(f'gerar: pronto em {SAIDA}' + (f'; o de antes ficou em {antes}' if atual else ''))


if __name__ == '__main__':
    main()
