/* A abertura em 640x448, feita no navegador a partir do disco do próprio jogador: lê o vídeo (disco.js), melhora na
 * placa de vídeo (rede.js), converte para o formato do PS2 (mpeg2.js) e devolve o disco novo. Nada é gravado no arquivo
 * do jogador. Só serve para port compilado com KIT_VIDEO640. */
const Abertura = (() => {
  const LARG = 640, ALT = 448;
  /* video: o do jogo.js (abertura); modelo: { param, bin }; avisa(fração, texto); para.agora: o jogador desistiu */
  async function melhora(bin, video, modelo, avisa, para = {}) {
    const checa = () => { if (para.agora) { const e = new Error("cancelado"); e.cancelado = true; throw e; } };
    avisa(0, "Lendo a abertura do disco…");
    const disco = await AberturaDisco.abre(bin, video), { largura: w, altura: h } = video, nq = disco.quadros.length, B = LARG * ALT, conv = Mpeg2(ALT);
    const dev = await Rede.placa(); if (!dev) throw new Error("este navegador não usa a placa de vídeo");
    let img = null;
    try {
      img = Rede.misto(dev, Rede.monta(dev, modelo.param, modelo.bin, { data: [w, h, 3] }, true), w, h, LARG, ALT);
      /* As imagens são feitas na ordem, um pouco antes de o conversor pedir; ficam em Blobs, que o navegador pode pôr em
       * disco, para a segunda passada. Duas de cada vez, para a placa não esperar o processador. */
      const prontas = []; let pedidas = 0;
      const pede = (n) => {
        for (; pedidas <= Math.min(n, nq - 1); pedidas++) {
          const q = pedidas, antes = q > 1 ? prontas[q - 2] : Promise.resolve();
          prontas.push(antes.then(async () => {
            checa(); const [y, b, r] = conv.yuv(await img(AberturaDisco.decodifica(disco.quadros[q].dados, w, h)));
            const t = new Uint8Array(B * 3 / 2); t.set(y); t.set(b, B); t.set(r, B * 5 / 4); return new Blob([t]);
          }));
          prontas[q].catch(() => {}); /* o erro sai em quem espera */
        }
      };
      const le = async (n) => {
        checa(); pede(n + 6);
        const t = new Uint8Array(await (await prontas[Math.min(n, nq - 1)]).arrayBuffer());
        return [t.subarray(0, B), t.subarray(B, B * 5 / 4), t.subarray(B * 5 / 4)];
      };
      const t0 = Date.now();
      const r = await conv.converte(disco, AberturaDisco, le, nq + 1, (p) => {
        const s = (Date.now() - t0) / 1000, falta = p > .03 ? s / p * (1 - p) : 0;
        avisa(p, `Melhorando a abertura… ${Math.round(p * 100)}%${falta ? ` · falta${falta < 90 ? `m uns ${Math.max(5, Math.ceil(falta / 5) * 5)} segundos` : `m uns ${Math.ceil(falta / 60)} minutos`}` : ""}`);
      });
      checa();
      const g = AberturaDisco.grava(bin, disco, r.fluxo, r.inicios, r.fins);
      return { bin: g.bin, folga: g.folga, passos: r.passos, segundos: (Date.now() - t0) / 1000, placa: dev.nome };
    } finally { para.agora = true; if (img) img.fim(); dev.destroy(); }
  }
  const pode = async () => { try { const d = await Rede.placa(); if (!d) return false; d.destroy(); return true; } catch { return false; } };
  return { melhora, pode };
})();
