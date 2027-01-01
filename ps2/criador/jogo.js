/* Criador Tekken 3 PS2 — a parte do jogo (V62, criador comum do ps2-port-kit 0.13.0).
 * Reconhece a imagem do disco do usuário, confere se é o Tekken 3 americano (SLUS-00402) e separa as
 * faixas que o port usa. O resto (pasta APPS/TEKKEN3, ISO para o OPL, ZIP, gravar no pendrive) é do
 * kit: kit/ferramentas/criador (nucleo.js + modelo.html na página; criar.js no PC).
 * Usa CriadorNucleo (o núcleo do kit: no navegador vem antes deste arquivo; no Node o criar.js e os
 * testes põem em globalThis). Os arquivos grandes nunca são copiados inteiros para a memória. */
const JogoCriador = (() => {
  'use strict';
  const N = () => CriadorNucleo;   /* na hora do uso: no Node é posto depois do require deste arquivo */

  /* Faixas do disco como o port espera (kit/ps1/cdrom.c). A faixa 2 começa com a pausa de 2 s
     (150 setores, INDEX 00), como na imagem redump. */
  const SETOR = 2352;
  const T1 = 268934, T2 = 11778, T3 = 11923;
  const T1_BYTES = T1 * SETOR, T2_BYTES = T2 * SETOR, T3_BYTES = T3 * SETOR;
  const TUDO_BYTES = T1_BYTES + T2_BYTES + T3_BYTES;   /* imagem num .bin só */
  /* CRC32 da imagem testada no console (redump). Diferente não impede: só avisa que aquela cópia não
     foi testada. */
  const T1_CRC = 0x8131AF42, T2_CRC = 0x28D8F221;
  const EXE = 'SLUS_004.02';
  const NOME_F1 = 'TEKKEN3.BIN', NOME_F2 = 'TEKKEN3_2.BIN';   /* = JOGO_BIN e o 3º de JOGO_CDDA_NOMES (jogo.h) */
  const dec = new TextDecoder();

  class ErroDisco extends Error {
    constructor(codigo, detalhe) { super(codigo); this.codigo = codigo; Object.assign(this, detalhe || {}); }
  }

  /* ----------------------------------------------- reconhecer os arquivos
     arquivos: lista de File (ou {name, size, slice}). Reconhece pelo tamanho: faixa 1, faixa 2,
     faixa 3 (não usada) ou a imagem inteira num .bin só. */
  function classificar(arquivos) {
    const c1 = [], c2 = [];
    const ignorados = [], desconhecidos = [];
    for (const a of arquivos) {
      const nome = a.name || '';
      if (/\.cue$/i.test(nome)) { ignorados.push({ nome, motivo: 'cue' }); continue; }
      if (/\.(iso|img|mdf|ecm|chd|7z|zip|rar)$/i.test(nome)) { desconhecidos.push({ nome, tamanho: a.size, motivo: 'formato' }); continue; }
      if (a.size === T1_BYTES) c1.push(N().pedaco(a, 0, T1_BYTES));
      else if (a.size === T2_BYTES) c2.push(N().pedaco(a, 0, T2_BYTES));
      else if (a.size === T3_BYTES) ignorados.push({ nome, motivo: 'faixa3' });
      else if (a.size === TUDO_BYTES) {
        c1.push(N().pedaco(a, 0, T1_BYTES));
        c2.push(N().pedaco(a, T1_BYTES, T1_BYTES + T2_BYTES));
      } else desconhecidos.push({ nome, tamanho: a.size, motivo: 'tamanho' });
    }
    /* Duas faixas 1 (ou 2) = arquivos de mais de uma imagem: não dá para saber qual usar sem arriscar
       misturar discos. */
    if (c1.length > 1 || c2.length > 1)
      throw new ErroDisco('VARIAS_IMAGENS', { nomes: [...new Set([...c1, ...c2].map((p) => p.nome))] });
    if (!c1.length) throw new ErroDisco('SEM_FAIXA1', { desconhecidos });
    return { f1: c1[0], f2: c2[0] || null, ignorados, desconhecidos };
  }

  /* ----------------------------------------- conferir o jogo (SYSTEM.CNF)
     Lê o ISO9660 da faixa 1 (setores de 2352 bytes, modo 2: os 2048 bytes de dados começam no byte 24)
     e procura o SYSTEM.CNF na raiz. */
  const u32 = (d, i) => (d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (d[i + 3] << 24)) >>> 0;
  const dadosSetor = async (p, lba, n) => {
    const bruto = await N().ler(p, lba * SETOR, (n || 1) * SETOR);
    const s = new Uint8Array((n || 1) * 2048);
    for (let k = 0; k < (n || 1); k++) s.set(bruto.subarray(k * SETOR + 24, k * SETOR + 24 + 2048), k * 2048);
    return s;
  };
  async function conferirJogo(f1) {
    const pvd = await dadosSetor(f1, 16);
    const id = dec.decode(pvd.subarray(1, 6));
    if (pvd[0] !== 1 || id !== 'CD001') throw new ErroDisco('NAO_E_DISCO');
    const raizLba = u32(pvd, 156 + 2), raizTam = u32(pvd, 156 + 10);
    const raiz = await dadosSetor(f1, raizLba, Math.min(8, Math.ceil(raizTam / 2048)));
    let cnf = null;
    for (let o = 0; o < raiz.length;) {
      const len = raiz[o];
      if (!len) { o = (Math.floor(o / 2048) + 1) * 2048; continue; }
      const nlen = raiz[o + 32];
      const nome = dec.decode(raiz.subarray(o + 33, o + 33 + nlen)).toUpperCase();
      if (nome === 'SYSTEM.CNF;1' || nome === 'SYSTEM.CNF') { cnf = { lba: u32(raiz, o + 2), tam: u32(raiz, o + 10) }; break; }
      o += len;
    }
    if (!cnf) throw new ErroDisco('NAO_E_PS1');
    const texto = dec.decode((await dadosSetor(f1, cnf.lba)).subarray(0, Math.min(cnf.tam, 2048)));
    /* BOOT = cdrom:\TEKKEN3\SLUS_004.02;1 — vale o nome do arquivo, a pasta não */
    const boot = (texto.match(/BOOT\s*=\s*cdrom:\\?([^;\s]+)/i) || [])[1] || '';
    if (boot.split('\\').pop().toUpperCase() !== EXE) throw new ErroDisco('OUTRO_JOGO', { boot: boot || '?' });
    return { boot };
  }

  const esc0 = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

  /* Tudo de uma vez: reconhece, confere o jogo e calcula os CRCs. progresso(texto, fração 0..1).
     Devolve o que o criador do kit grava ({arquivos}) e as linhas para a tela ({itens}). */
  async function conferir(arquivos, progresso) {
    const c = classificar(arquivos);
    const jogo = await conferirJogo(c.f1);
    const total = c.f1.tamanho + (c.f2 ? c.f2.tamanho : 0);
    const crc1 = await N().crcPedaco(c.f1, (f) => progresso && progresso('Conferindo a faixa 1', f / total));
    const crc2 = c.f2 ? await N().crcPedaco(c.f2, (f) => progresso && progresso('Conferindo a faixa 2', (c.f1.tamanho + f) / total)) : null;
    const r = { ...c, jogo, crc1, crc1Ok: crc1 === T1_CRC, crc2, crc2Ok: c.f2 ? crc2 === T2_CRC : null };
    const h = N().hex8;
    r.arquivos = [{ nome: NOME_F1, pedaco: c.f1, crc: crc1 }];
    if (c.f2) r.arquivos.push({ nome: NOME_F2, pedaco: c.f2, crc: crc2 });
    r.itens = [
      { classe: 'ok', html: `Tekken 3 americano (<code>${esc0(jogo.boot)}</code>)` },
      r.crc1Ok ? { classe: 'ok', html: `Faixa 1 (dados): ${esc0(c.f1.nome)} · conferida, igual à cópia testada no console` }
               : { classe: 'warn', html: `Faixa 1 (dados): ${esc0(c.f1.nome)} · CRC ${h(crc1)} diferente da cópia testada (${h(T1_CRC)}). Pode funcionar, mas essa cópia não foi testada; se der erro, tente outra imagem do seu disco.` },
      c.f2 ? (r.crc2Ok ? { classe: 'ok', html: `Faixa 2 (música em CD): ${esc0(c.f2.nome)} · conferida` }
                       : { classe: 'warn', html: `Faixa 2 (música em CD): ${esc0(c.f2.nome)} · CRC ${h(crc2)} diferente da cópia testada` })
           : { classe: 'warn', html: 'Faixa 2 (música em CD) não encontrada: o jogo roda igual, só esse trecho de música fica em silêncio.' },
    ];
    return r;
  }

  const mb = (n) => (n / 1048576).toFixed(0) + ' MB';
  function explicaErro(e, esc) {
    esc = esc || esc0;
    if (e.codigo === 'SEM_FAIXA1') {
      const linhas = (e.desconhecidos || []).map((d) => `<li><code>${esc(d.nome)}</code>: ${d.motivo === 'formato'
        ? 'formato não aceito (use .bin/.cue; extraia .zip/.7z antes; .iso, .chd e .ecm não servem)'
        : 'tamanho diferente do Tekken 3 americano (' + mb(d.tamanho) + '): pode ser outra versão (europeia, japonesa) ou uma imagem incompleta'}</li>`).join('');
      return 'Não achei a faixa 1 do Tekken 3 americano entre os arquivos escolhidos.' + (linhas ? `<ul>${linhas}</ul>` : ' ') +
        'A faixa 1 tem exatamente ' + T1_BYTES.toLocaleString('pt-BR') + ' bytes.';
    }
    if (e.codigo === 'VARIAS_IMAGENS') return 'Há arquivos de mais de uma imagem do disco na seleção (' +
      e.nomes.map((n) => `<code>${esc(n)}</code>`).join(', ') + '). Escolha os arquivos de uma imagem só.';
    if (e.codigo === 'NAO_E_DISCO' || e.codigo === 'NAO_E_PS1') return 'O arquivo tem o tamanho certo, mas não parece uma imagem de disco de PS1. Confira se é a imagem .bin original.';
    if (e.codigo === 'OUTRO_JOGO') return `Esta imagem é de outro jogo (executável <code>${esc(e.boot)}</code>). O port precisa do Tekken 3 americano (<code>SLUS_004.02</code>).`;
    return 'Não consegui ler os arquivos: ' + esc(e.message || e);
  }

  const textoEscolha = 'Tekken 3 americano (SLUS-00402) em <code>.bin</code>/<code>.cue</code>: as faixas separadas ' +
    '(selecione todas juntas) ou a imagem num <code>.bin</code> só. Arquivos <code>.zip</code>/<code>.7z</code> precisam ser extraídos antes.';

  return { conferir, explicaErro, textoEscolha, aceitar: '.bin,.cue,.BIN,.CUE',
           SETOR, T1, T2, T3, T1_BYTES, T2_BYTES, T3_BYTES, TUDO_BYTES, T1_CRC, T2_CRC, EXE, NOME_F1, NOME_F2,
           ErroDisco, classificar, conferirJogo };
})();

if (typeof module !== 'undefined') module.exports = JogoCriador;
