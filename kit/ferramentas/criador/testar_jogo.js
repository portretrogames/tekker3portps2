/* Testes da parte do JOGO no criador comum, iguais para todo port de PS1 (kit 0.52.0):
 *   node kit/ferramentas/criador/testar_jogo.js <pasta criador do port> [arquivos da imagem do disco...]
 * A pasta tem o criador.json e o jogo.js do port. Tudo o que é do jogo (executável, nomes das faixas, pasta,
 * ID da ISO) sai desses dois arquivos: o teste não tem nome de jogo nenhum. Antes cada port tinha uma cópia
 * do teste do Tekken 3, e a do Crash falhava por conferir o disco do Tekken.
 * Com os arquivos do disco (a faixa 1 e, se houver, a 2; ou a imagem num .bin só), confere o jogo de verdade.
 * O núcleo (ZIP, ISO, pasta) tem os testes dele em testar.js. */
'use strict';
const fs = require('fs'), path = require('path'), os = require('os'), { execFileSync } = require('child_process');
const K = require('./nucleo.js');
globalThis.CriadorNucleo = K;
const DIR = path.resolve(process.argv[2] || '');
if (!process.argv[2] || !fs.existsSync(path.join(DIR, 'jogo.js'))) {
  console.log('uso: node testar_jogo.js <pasta criador do port> [arquivos da imagem do disco...]');
  process.exit(2);
}
const N = require(path.join(DIR, 'jogo.js'));
const CFG = JSON.parse(fs.readFileSync(path.join(DIR, 'criador.json'), 'utf8'));
let falhas = 0;
const ok = (cond, msg) => { if (!cond) { falhas++; console.log('FALHOU: ' + msg); } };
const comNome = (blob, name) => ({ name, size: blob.size, slice: (a, b) => blob.slice(a, b) });
const fimExe = (boot) => String(boot).split('\\').pop().toUpperCase() === N.EXE.toUpperCase();

/* Disco sintético no formato da faixa 1 (setores de 2352, dados no byte 24):
   PVD no setor 16, raiz no 18 e, se 'cnf' for dado, o SYSTEM.CNF no 19. */
function discoSintetico(cnf) {
  const S = 2352, setores = 24, d = new Uint8Array(setores * S);
  const dados = (lba) => d.subarray(lba * S + 24, lba * S + 24 + 2048);
  const u32 = (b, o, v) => { b[o] = v & 255; b[o + 1] = (v >> 8) & 255; b[o + 2] = (v >> 16) & 255; b[o + 3] = (v >>> 24) & 255; };
  const pvd = dados(16);
  pvd[0] = 1; pvd.set(Buffer.from('CD001'), 1); pvd[6] = 1;
  u32(pvd, 156 + 2, 18); u32(pvd, 156 + 10, 2048);
  const raiz = dados(18);
  let o = 0;
  const reg = (nome, lba, tam) => {
    const n = Buffer.from(nome), len = 33 + n.length + (n.length % 2 ? 0 : 1);
    raiz[o] = len; u32(raiz, o + 2, lba); u32(raiz, o + 10, tam); raiz[o + 32] = n.length; raiz.set(n, o + 33); o += len;
  };
  reg('\0', 18, 2048); reg('\x01', 18, 2048);
  reg('LEIAME.TXT;1', 20, 10);
  if (cnf) { const t = Buffer.from(cnf); reg('SYSTEM.CNF;1', 19, t.length); dados(19).set(t); }
  const blob = new Blob([d]);
  return { arq: blob, ini: 0, fim: d.length, tamanho: d.length, nome: 'sintetico.bin' };
}

(async () => {
  // 1. reconhecimento pelo tamanho (as faixas 2 e 3 só nos jogos que têm). T1_BYTES = 0: o port aceita qualquer
  //    cópia do jogo (imagem .bin inteira de qualquer tamanho) e quem decide é o SYSTEM.CNF.
  const fake = (name, size) => ({ name, size, slice: () => new Blob([]) });
  const livre = !N.T1_BYTES, T1B = N.T1_BYTES || 1000 * 2352;
  const tem2 = !livre && N.T2_BYTES > 0, tem3 = !livre && N.T3_BYTES > 0;
  let c = N.classificar([fake('a.cue', 300), fake('t1.bin', T1B)]
    .concat(tem2 ? [fake('t2.bin', N.T2_BYTES)] : [], tem3 ? [fake('t3.bin', N.T3_BYTES)] : []));
  ok(c.f1 && c.f1.tamanho === T1B && (!tem2 || (c.f2 && c.f2.tamanho === N.T2_BYTES)), 'faixas separadas');
  ok(c.ignorados.length === 1 + (tem3 ? 1 : 0), 'cue (e faixa 3) ignorados');
  if (tem2 && N.TUDO_BYTES > N.T1_BYTES) {
    c = N.classificar([fake('tudo.bin', N.TUDO_BYTES)]);
    ok(c.f1.ini === 0 && c.f1.fim === N.T1_BYTES && c.f2.ini === N.T1_BYTES && c.f2.fim === N.T1_BYTES + N.T2_BYTES, 'um .bin só');
    try { N.classificar([fake('a.bin', N.T1_BYTES), fake('tudo.bin', N.TUDO_BYTES)]); ok(false, 'duas imagens devia falhar'); }
    catch (e) { ok(e.codigo === 'VARIAS_IMAGENS' && e.nomes.length === 2, 'duas imagens recusadas'); }
  }
  if (livre) {
    try { N.classificar([fake('a.bin', T1B), fake('b.bin', 2 * T1B)]); ok(false, 'duas imagens devia falhar'); }
    catch (e) { ok(e.codigo === 'VARIAS_IMAGENS' && e.nomes.length === 2, 'duas imagens recusadas'); }
  }
  try { N.classificar([fake('jogo.iso', 700e6)]); ok(false, 'ISO devia falhar'); }
  catch (e) { ok(e.codigo === 'SEM_FAIXA1' && e.desconhecidos[0].motivo === 'formato', 'ISO recusada'); }
  try { N.classificar([fake('outro.bin', 123456)]); ok(false, 'tamanho errado devia falhar'); }
  catch (e) { ok(e.codigo === 'SEM_FAIXA1' && e.desconhecidos[0].motivo === 'tamanho', 'tamanho errado recusado'); }

  // 1b. SYSTEM.CNF num disco sintético: o executável deste jogo passa, o de outro não
  const r0 = await N.conferirJogo(discoSintetico('BOOT = cdrom:\\' + CFG.pasta + '\\' + N.EXE + ';1\r\nTCB = 4\r\n'));
  ok(fimExe(r0.boot), 'sintético válido (' + r0.boot + ')');
  const r1 = await N.conferirJogo(discoSintetico('BOOT=cdrom:' + N.EXE.toLowerCase() + ';1\r\n'));
  ok(fimExe(r1.boot), 'sintético válido sem pasta e em minúsculas (' + r1.boot + ')');
  try { await N.conferirJogo(discoSintetico('BOOT = cdrom:\\SLUS_999.99;1\r\n')); ok(false, 'outro jogo devia falhar'); }
  catch (e) { ok(e.codigo === 'OUTRO_JOGO' && e.boot === 'SLUS_999.99', 'outro jogo recusado (' + e.codigo + ')'); }
  try { await N.conferirJogo(discoSintetico(null)); ok(false, 'sem SYSTEM.CNF devia falhar'); }
  catch (e) { ok(e.codigo === 'NAO_E_PS1', 'sem SYSTEM.CNF recusado (' + e.codigo + ')'); }

  // 2. faixa 1 do tamanho certo mas sem disco dentro
  const vazio = { name: 'zeros.bin', size: T1B, slice: (a, b) => new Blob([new Uint8Array(b - a)]) };
  try { await N.conferir([vazio]); ok(false, 'zeros devia falhar'); }
  catch (e) { ok(e.codigo === 'NAO_E_DISCO', 'zeros recusados (' + e.codigo + ')'); }

  // 3. CRC incremental = CRC inteiro
  const amostra = new Uint8Array(100000).map((_, i) => (i * 7) & 255);
  ok(K.crc32(amostra) === K.crc32(amostra.subarray(60000), K.crc32(amostra.subarray(0, 60000))), 'CRC em partes');

  // 4. pasta e ZIP pelo criador do kit com o criador.json do port, conferidos pelo unzip
  const elf = new Uint8Array([0x7F, 0x45, 0x4C, 0x46, 1, 2, 3]);
  const dadosF1 = new Uint8Array(5000).map((_, i) => i & 255);
  const f1 = { arq: new Blob([dadosF1]), ini: 1000, fim: 4000, tamanho: 3000, nome: 'x' };
  const jogo = { arquivos: [{ nome: N.NOME_F1, pedaco: f1, crc: K.crc32(dadosF1.subarray(1000, 4000)) }] };
  const app = 'APPS/' + CFG.pasta + '/';
  const lista = K.arquivosParaGravar({ cfg: CFG, modo: 'app', elf, leiaMe: 'oi', jogo });
  ok(lista.map((a) => a.caminho).join(',') === [N.NOME_F1, CFG.elf, 'title.cfg', 'LEIA-ME.txt'].map((n) => app + n).join(','),
     'lista de arquivos (faixas primeiro): ' + lista.map((a) => a.caminho).join(','));
  const isoL = K.arquivosParaGravar({ cfg: CFG, modo: 'iso', elf, jogo });
  ok(isoL.length === 1 && isoL[0].caminho === 'CD/' + CFG.iso_id + '.' + CFG.iso_nome + '.iso', 'ISO em CD/ com o ID do port: ' + isoL[0].caminho);
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'criador_jogo_'));
  try {
    const zipArq = path.join(tmp, 'teste.zip');
    fs.writeFileSync(zipArq, Buffer.from(await K.gerarZipBlob(lista).arrayBuffer()));
    try { execFileSync('unzip', ['-tq', zipArq]); } catch (e) { ok(false, 'unzip -t: ' + e.stdout); }
    const dentro = execFileSync('unzip', ['-p', zipArq, app + N.NOME_F1]);
    ok(Buffer.compare(dentro, Buffer.from(dadosF1.subarray(1000, 4000))) === 0, 'fatia certa dentro do ZIP');
    ok(execFileSync('unzip', ['-p', zipArq, app + 'title.cfg']).toString() === K.titleCfg(CFG), 'title.cfg');
  } finally { fs.rmSync(tmp, { recursive: true, force: true }); }
  const cfgPacote = path.join(DIR, '../pacote/title.cfg');
  if (fs.existsSync(cfgPacote)) ok(fs.readFileSync(cfgPacote, 'utf8') === K.titleCfg(CFG), 'title.cfg igual ao do pacote');
  // os nomes do criador são os que o runtime procura (jogo.h)
  const jogoHArq = path.join(DIR, '../runtime/jogo.h');
  if (fs.existsSync(jogoHArq)) {
    const jogoH = fs.readFileSync(jogoHArq, 'utf8');
    const define = (nome, valor) => new RegExp('#define\\s+' + nome + '\\s+"' + valor.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '"').test(jogoH);
    ok(define('JOGO_BIN', N.NOME_F1), 'JOGO_BIN do jogo.h = ' + N.NOME_F1);
    ok(define('JOGO_EXE', N.EXE), 'JOGO_EXE do jogo.h = ' + N.EXE);
    ok(define('JOGO_PASTA', CFG.pasta), 'JOGO_PASTA do jogo.h = ' + CFG.pasta);
    if (N.NOME_F2) ok(jogoH.includes('"' + N.NOME_F2 + '"'), 'a faixa 2 (' + N.NOME_F2 + ') está no jogo.h');
  }

  // 5. o disco de verdade (opcional): os arquivos dados na linha de comando
  const arqs = process.argv.slice(3).filter((a) => fs.existsSync(a) && fs.statSync(a).isFile());
  if (arqs.length && typeof fs.openAsBlob === 'function') {
    const blobs = [];
    for (const a of arqs) blobs.push(comNome(await fs.openAsBlob(a), path.basename(a)));
    try {
      const r = await N.conferir(blobs);
      ok(fimExe(r.jogo.boot), 'disco de verdade: executável ' + r.jogo.boot);
      console.log('disco de verdade conferido: ' + r.jogo.boot + ', CRC da faixa 1 ' + K.hex8(r.crc1) +
                  (r.crc1Ok ? ' (a cópia testada no console)' : r.crc1Ok === null ? ' (o port aceita qualquer cópia)' : ' (outra cópia: só aviso)'));
    } catch (e) { ok(false, 'disco de verdade recusado: ' + (e.codigo || e)); }
  } else console.log('(sem os arquivos do disco ou sem fs.openAsBlob: teste do disco de verdade pulado)');

  console.log(falhas ? `criador (jogo): ${falhas} falha(s)` : 'criador (jogo): testes OK');
  process.exit(falhas ? 1 : 0);
})().catch((e) => { console.log('ERRO', e); process.exit(1); });
