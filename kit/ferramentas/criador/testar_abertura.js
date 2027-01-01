#!/usr/bin/env node
/* Testes da abertura em 640x448 do criador (kit 0.72.0), sem jogo e sem placa de vídeo:
 *   node ferramentas/criador/testar_abertura.js
 * Um STR sintético é lido, convertido (mpeg2.js) e gravado; a ferramenta em C (ps1/ferramentas/troca_video640.c), com o mesmo
 * vídeo, tem de dar o mesmo disco byte a byte. Com o ffmpeg instalado, confere também a imagem que sai do MPEG-2. */
'use strict';
const fs = require('fs'), os = require('os'), path = require('path'), { execFileSync, spawnSync } = require('child_process');
const D = require('./abertura/disco.js'), Mpeg2 = require('./abertura/mpeg2.js');
const SETOR = 2352, INI = 20, NQ = 40, W = 640, H = 448, B = W * H, V = { inicio: INI, quadros: NQ, largura: 256, altura: 224, adiante: 1800 * 1024 };
let falhas = 0; const ok = (c, m) => { if (!c) { falhas++; console.log('FALHOU: ' + m); } };

(async () => {
  /* disco: cada quadro em 10 setores, um setor de áudio a cada 8 */
  const partes = []; let n = 0;
  const poe = (f) => { const s = new Uint8Array(SETOR); f(s, new DataView(s.buffer)); D.fechaSetor(s); partes.push(s); n++; };
  for (let i = 0; i < INI; i++) poe(() => {});
  n = 0;
  for (let q = 1; q <= NQ; q++) for (let k = 0; k < 10; k++) {
    if (n % 8 === 7) poe((s) => { s[18] = s[22] = 0x64; });
    poe((s, v) => {
      s[18] = s[22] = 0x48;
      [0x160, 0x8001, k, 10].forEach((x, i) => v.setUint16(24 + i * 2, x, true)); v.setUint32(32, q, true); v.setUint32(36, 20160, true);
      v.setUint16(40, 256, true); v.setUint16(42, 224, true); if (!k) s.set(D.quadroMdec(q), 56);
    });
  }
  const bin = new Blob(partes), disco = await D.abre(bin, V);
  ok(disco.quadros.length === NQ && disco.quadros.every((q) => q.lista.length === 10), 'leitura do STR');
  /* Um quadro de 16x16 (versão 2, passo 1) com um só coeficiente: a segunda linha da tabela de quantização vale 16 e fica na
     posição 2 do zigue-zague (a tabela é por posição na imagem, não por ordem de leitura). */
  {
    const z = (x, k) => x.toString(2).padStart(k, '0'), vazio = z(0, 10) + '10', bits = vazio + vazio + z(0, 10) + '000001' + z(1, 6) + z(40, 10) + '10' + vazio.repeat(3);
    const d = new Uint8Array(64), v = new DataView(d.buffer); [32, 0x3800, 1, 2].forEach((x, i) => v.setUint16(i * 2, x, true));
    for (let i = 0; i < bits.length; i += 16) v.setUint16(8 + i / 8, parseInt(bits.slice(i, i + 16).padEnd(16, '0'), 2), true);
    const im = D.decodifica(d, 16, 16), esp = (y) => 128 + 80 * Math.SQRT1_2 / 2 * Math.cos((2 * y + 1) * Math.PI / 16) / 2;
    ok([0, 3, 7].every((y) => Math.abs(im[y * 64] - esp(y)) <= 1 && im[y * 64] === im[y * 64 + 28]), 'tabela de quantização do MDEC');
  }
  /* uma mancha que anda sobre um degradê, com cor */
  const im = (i) => {
    const t = new Uint8Array(B * 4); i = Math.min(i, NQ - 1);
    for (let y = 0, o = 0; y < H; y++) for (let x = 0; x < W; x++, o += 4) {
      const m = (x - 100 - i * 7) ** 2 + (y - 200 - i * 3) ** 2 < 3600; t[o] = m ? 220 : x / 4; t[o + 1] = m ? 60 : y / 3; t[o + 2] = m ? 40 : 90; t[o + 3] = 255;
    }
    return t;
  };
  const conv = Mpeg2(H), imagens = async (i) => conv.yuv(im(i));
  const r = await conv.converte(disco, D, imagens, NQ + 1, () => {});
  const g = D.grava(bin, disco, r.fluxo, r.inicios, r.fins), js = Buffer.from(await g.bin.arrayBuffer());
  ok(js.length === bin.size && g.folga >= 0, 'tamanho do disco e folga');
  let recusa = ''; try { await D.abre(g.bin, V); } catch (e) { recusa = e.message; }
  ok(/trocada/.test(recusa), 'disco já trocado é recusado');
  recusa = ''; try { await D.abre(bin, { ...V, largura: 320 }); } catch (e) { recusa = e.message; }
  ok(/esperado/.test(recusa), 'vídeo de outro tamanho é recusado');

  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'abertura_')), a = (f) => path.join(dir, f);
  try {
    fs.writeFileSync(a('disco.bin'), Buffer.from(await bin.arrayBuffer())); fs.writeFileSync(a('v.m2v'), r.fluxo);
    execFileSync('cc', ['-O2', '-o', a('troca'), path.join(__dirname, '../../ps1/ferramentas/troca_video640.c')]);
    execFileSync(a('troca'), [a('disco.bin'), String(INI), String(NQ), a('v.m2v'), '1800']);
    ok(js.equals(fs.readFileSync(a('disco.bin'))), 'mesmo disco que o troca_video640.c');
    const f = spawnSync('ffmpeg', ['-nostdin', '-v', 'error', '-i', a('v.m2v'), '-pix_fmt', 'yuv420p', '-f', 'rawvideo', '-'], { maxBuffer: 1 << 28 });
    if (f.error) console.log('(sem ffmpeg: a imagem do MPEG-2 não foi conferida)');
    else {
      ok(!f.stderr.length && f.stdout.length === (NQ + 1) * B * 3 / 2, 'o ffmpeg lê o MPEG-2 inteiro, sem erro');
      for (const i of [0, 17, NQ]) {
        const [y] = await imagens(i); let s = 0; for (let k = 0; k < B; k++) s += (f.stdout[i * B * 3 / 2 + k] - y[k]) ** 2;
        ok(10 * Math.log10(65025 * B / s) > 38, 'qualidade da imagem ' + i);
      }
    }
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
  console.log(falhas ? falhas + ' falha(s)' : 'abertura: testes OK'); process.exit(falhas ? 1 : 0);
})().catch((e) => { console.log('FALHOU', e); process.exit(1); });
