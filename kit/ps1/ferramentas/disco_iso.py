"""disco_iso.py — lê a faixa de dados de um disco de PS1 (.bin de 2352 bytes por setor), só leitura (kit 0.70.0).

Um leitor só para todas as ferramentas; até a 0.69.0 havia quatro iguais (nativo, achar_base, disco_ps1 e ler_disco).
"""
import re
import struct
import sys

SETOR = 2352
SINC = b'\0' + b'\xff' * 10 + b'\0'


class Disco:
    """arq = [(caminho, lba, bytes, é pasta, posição do registro no .bin)], na ordem do disco; fs = setores das pastas."""

    def __init__(self, nome, listar=True):
        self.nome, self.f = nome, open(nome, 'rb')
        self.n = self.f.seek(0, 2) // SETOR
        self.arq, self.fs = [], {16, 17}
        if listar:
            self._listar()

    def _listar(self):
        self.pvd = pvd = self.dados(16)
        if pvd[1:6] != b'CD001':
            sys.exit('disco: %s não tem o ISO9660 no setor 16 (use o .bin da faixa 1, com 2352 bytes por setor)' % self.nome)
        fila, vistos = [('', *struct.unpack('<I', pvd[158:162]), *struct.unpack('<I', pvd[166:170]))], set()
        while fila:
            pasta, lba, tam = fila.pop()
            if lba in vistos:
                continue
            vistos.add(lba)
            for s in range(lba, lba + (tam + 2047) // 2048):
                d, o = self.dados(s), 0
                self.fs.add(s)
                while o + 33 < len(d) and d[o]:
                    nome = d[o + 33:o + 33 + d[o + 32]]
                    if nome not in (b'\0', b'\1'):
                        c = pasta + nome.decode('latin1').split(';')[0]
                        l, b = struct.unpack('<I', d[o + 2:o + 6])[0], struct.unpack('<I', d[o + 10:o + 14])[0]
                        eh = bool(d[o + 25] & 2)
                        self.arq.append((c, l, b, eh, s * SETOR + self.inicio(self.cru(s)) + o))
                        if eh:
                            fila.append((c + '/', l, b))
                    o += d[o]
        self.arq.sort(key=lambda e: e[1])

    @staticmethod
    def inicio(s):
        """onde começam os 2048 bytes de dados do setor (modo 2 ou modo 1)"""
        return 24 if s[15] == 2 else 16

    def cru(self, lba):
        self.f.seek(lba * SETOR)
        return self.f.read(SETOR)

    def dados(self, lba):
        """os 2048 bytes do setor; vazio se não for um setor de dados (faixa de áudio, fim do disco)"""
        s = self.cru(lba)
        return s[self.inicio(s):][:2048] if len(s) == SETOR and s[:12] == SINC else b''

    def ler(self, lba, tam):
        return b''.join(self.dados(lba + i) for i in range((tam + 2047) // 2048))[:tam]

    def achar(self, caminho, pasta=False):
        """o registro do arquivo (maiúsculas e minúsculas iguais) ou None"""
        caminho = caminho.replace('\\', '/').strip('/').upper()
        return next((a for a in self.arq if a[0].upper() == caminho and a[3] == pasta), None)

    def executavel(self):
        """(caminho, bytes) do programa do BOOT do SYSTEM.CNF"""
        cnf = self.achar('SYSTEM.CNF')
        if not cnf:
            sys.exit('disco: SYSTEM.CNF não está na raiz de %s' % self.nome)
        m = re.search(r'BOOT\s*=\s*cdrom:([^;\s]+)', self.ler(*cnf[1:3]).decode('latin1'), re.I)
        if not m:
            sys.exit('disco: linha BOOT não achada no SYSTEM.CNF')
        e = self.achar(m.group(1))
        if not e:
            sys.exit('disco: %s (do SYSTEM.CNF) não está no disco' % m.group(1))
        return e[0], self.ler(*e[1:3])
