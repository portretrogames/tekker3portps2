#!/usr/bin/env python3
"""
conferir_boot.py — o port chegou no jogo? Lê o log do ELF de diagnóstico (linhas "DIAG:") e dá o veredito pelo
estado do jogo, não pela foto (kit 0.57.0). O "TELA: PASSA" do rgforge passa até com o navegador do PS2.

Uso: conferir_boot.py <log> [--seg 10] [--estado VALOR[,VALOR...]] [--mascara FF] [--firme 3] [--tela-parada]
  --seg N       segundos de jogo que o log precisa ter (padrão 10)
  --estado V    a palavra JOGO_DIAG_ESTADO (runtime/jogo.h) tem de passar por estes valores, nesta ordem, e ficar
                no último. Ex.: --estado 1,3 (logotipo, depois título)
  --mascara M   só estes bits da palavra (estado que é um byte só: FF)
  --firme N     por quantas linhas seguidas (2 s cada) o último valor tem de ficar (padrão 3)
  --tela-parada aceita imagem parada no fim (menu sem animação)

Última linha e código de saída:
  BOOT: PASSA  0  rodou e chegou ao estado pedido
  BOOT: FALHA  1  não chegou ao jogo, parou, tela parada ou estado diferente
  BOOT: VIVO   3  rodou, mas sem --estado não dá para dizer que chegou: olhe a foto
(2 = erro de uso.) A foto continua necessária: o estado pode dizer "título" com o vídeo ainda na tela.
"""
import argparse
import re
import sys


def julgar(texto, seg=10, estado=None, firme=3, tela_parada=False, mascara=0xFFFFFFFF):
    """Devolve (veredito, motivo, avisos)."""
    linhas = texto.replace('\r', '').split('\n')
    avisos = {}
    for l in linhas:
        m = re.search(r'(BIOS: .*? sem tratamento|MEM: acesso fora do mapa.*? em [0-9a-fA-F]{8}|função não achada \S+)', l)
        if m:
            avisos[m.group(1)] = avisos.get(m.group(1), 0) + 1
    ini = next((i for i, l in enumerate(linhas) if 'DIAG: EXE ok' in l), None)
    if ini is None:
        if not any('DIAG:' in l for l in linhas):
            return 'FALHA', 'nenhuma linha "DIAG:" no log: o ELF não é o de diagnóstico, ou saiu antes de abrir o jogo', avisos
        return 'FALHA', 'o executável do jogo não foi carregado (falta "DIAG: EXE ok")', avisos
    jogo = linhas[ini:]
    for l in jogo:
        m = re.search(r'DIAG: (ABORT chamado.*|EXIT\(.*|parou em pc=.*)', l)
        if m:
            return 'FALHA', 'o jogo parou: ' + m.group(1).strip(), avisos
    am = []
    for l in jogo:
        m = re.search(r'DIAG: fps .*?\(trocas=(\d+) em 2s\)(?:.*?estado=([0-9a-fA-F]{8}))?', l)
        if m:
            am.append((int(m.group(1)), None if m.group(2) is None else int(m.group(2), 16) & mascara))
    if len(am) * 2 < seg:
        return 'FALHA', 'só %d s de jogo no log (pedidos %d): parou no começo ou o teste foi curto' % (len(am) * 2, seg), avisos
    fim = am[-max(1, seg // 2):]
    if not tela_parada and sum(1 for t, _ in fim if t) * 2 < len(fim):
        return 'FALHA', 'tela parada: sem quadro novo na maior parte dos últimos %d s' % (len(fim) * 2), avisos
    media = sum(t for t, _ in fim) / (2.0 * len(fim))
    if not estado:
        return 'VIVO', '%d s de jogo, %.1f quadros por segundo no fim; sem --estado não dá para dizer onde ele está' % (len(am) * 2, media), avisos
    vals = [e for _, e in am]
    if None in vals:
        return 'FALHA', 'o log não traz "estado=": defina JOGO_DIAG_ESTADO no runtime/jogo.h', avisos
    # a ordem dos valores, sem contar repetição; o último tem de ser o do fim
    pos = 0
    for v in vals:
        if pos < len(estado) and v == estado[pos]:
            pos += 1
    vistos = []
    for v in vals:
        if not vistos or vistos[-1] != v:
            vistos.append(v)
    caminho = ' > '.join('%X' % v for v in vistos[:12])
    if pos < len(estado):
        return 'FALHA', 'não passou pelo estado %X (visto: %s)' % (estado[pos], caminho), avisos
    if len(vals) < firme or any(v != estado[-1] for v in vals[-firme:]):
        return 'FALHA', 'não ficou no estado %X nos últimos %d s (visto: %s)' % (estado[-1], firme * 2, caminho), avisos
    return 'PASSA', 'estado %X firme, %.1f quadros por segundo no fim' % (estado[-1], media), avisos


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--seg', type=int, default=10)
    ap.add_argument('--estado', type=lambda s: [int(x, 16) for x in s.split(',')], help='em hexadecimal')
    ap.add_argument('--mascara', type=lambda s: int(s, 16), default=0xFFFFFFFF)
    ap.add_argument('--firme', type=int, default=3)
    ap.add_argument('--tela-parada', action='store_true')
    a = ap.parse_args()
    v, motivo, avisos = julgar(open(a.log, errors='replace').read(), a.seg, a.estado, a.firme, a.tela_parada, a.mascara)
    for t, n in sorted(avisos.items()):
        print('aviso (%dx): %s' % (n, t))
    print('BOOT: %s | %s' % (v, motivo))
    return {'PASSA': 0, 'FALHA': 1, 'VIVO': 3}[v]


if __name__ == '__main__':
    sys.exit(main())
