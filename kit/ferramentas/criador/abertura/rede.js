/* Roda na placa de vídeo (WebGPU) uma rede no formato do ncnn, sem biblioteca. Veio do criador do Yu-Gi-Oh, só com as
 * operações que a realesr-general-x4v3 (BSD-3, Xintao Wang) usa. Cada valor é um vetor de vec4: [y][x][canal / 4].
 * misto(): a imagem original ampliada com o detalhe fino da rede por cima. */
const Rede = (() => {
  async function placa() {
    if (!navigator.gpu) return null;
    const a = await navigator.gpu.requestAdapter({ powerPreference: "high-performance" }); if (!a) return null;
    const i = a.info || {}; if (a.isFallbackAdapter || i.isFallbackAdapter || /swiftshader|llvmpipe|basic render/i.test(`${i.architecture} ${i.description}`)) return null; /* só o processador: levaria horas */
    const f16 = a.features.has("shader-f16"), L = a.limits, dev = await a.requestDevice({ requiredFeatures: f16 ? ["shader-f16"] : [],
      requiredLimits: { maxStorageBufferBindingSize: L.maxStorageBufferBindingSize, maxBufferSize: L.maxBufferSize } }); /* a saída 4x passa dos 128 MB do padrão */
    dev.f16 = f16; dev.nome = `${i.vendor || ""} ${i.architecture || ""}`.trim(); dev.falha = null;
    dev.onuncapturederror = (e) => { dev.falha ??= e.error.message; }; dev.lost.then((l) => { if (l.reason !== "destroyed") dev.falha ??= "a placa de vídeo parou: " + l.message; });
    return dev;
  }
  const meio = (h) => { const s = h >> 15 ? -1 : 1, e = (h >> 10) & 31, m = h & 1023; return e ? s * 2 ** (e - 15) * (1 + m / 1024) : s * 2 ** -14 * m / 1024; };

  /* param, bin: a rede; formas: { entrada: [largura, altura, canais] }; f16: conta com meia precisão */
  function monta(dev, param, bin, formas, f16) {
    f16 &&= dev.f16;
    const U = GPUBufferUsage, tipo = f16 ? "f16" : "f32", V = `vec4<${tipo}>`, MT = `mat4x4<${tipo}>`, TB = f16 ? 8 : 16;
    const dv = new DataView(bin.buffer, bin.byteOffset, bin.byteLength); let pos = 0;
    const pesos = (n) => {
      const o = new Float32Array(n), m = dv.getUint32(pos, true); pos += 4;
      if (m === 0x01306b47) { for (let i = 0; i < n; i++, pos += 2) o[i] = meio(dv.getUint16(pos, true)); pos = (pos + 3) & ~3; }
      else if (m === 0) for (let i = 0; i < n; i++, pos += 4) o[i] = dv.getFloat32(pos, true); else throw new Error("pesos em formato desconhecido");
      return o;
    };
    const soltos = (n) => { const o = new Float32Array(n); for (let i = 0; i < n; i++, pos += 4) o[i] = dv.getFloat32(pos, true); return o; };
    const manda = (a) => {
      let d = a; if (f16) { d = new Uint16Array(a.length); for (let i = 0; i < a.length; i++) d[i] = para16(a[i]); }
      const b = dev.createBuffer({ size: (d.byteLength + 3) & ~3, usage: U.STORAGE, mappedAtCreation: true }); new d.constructor(b.getMappedRange()).set(d); b.unmap(); return b;
    };
    const nos = param.trim().split("\n").slice(2).map((l) => {
      const [op, nome, ne, ns, ...r] = l.trim().split(/\s+/); const p = {};
      for (const x of r.slice(+ne + +ns)) { const [k, v] = x.split("="); const n = v.split(",").map(Number); +k <= -23300 ? (p[-k - 23300] = n.slice(1)) : (p[k] = n[0]); }
      return { op, nome, e: r.slice(0, +ne), s: r.slice(+ne, +ne + +ns), p };
    });
    /* Quem usa cada valor por último, para reaproveitar a memória da placa. */
    const raiz = {}, acha = (x) => (raiz[x] ? acha(raiz[x]) : x);
    for (const n of nos) if (n.op === "Split") for (const s of n.s) raiz[s] = n.e[0];
    const ops = nos.filter((n) => n.op !== "Split" && n.op !== "Input"); for (const n of ops) n.e = n.e.map(acha);
    const ultimo = {}; ops.forEach((n, i) => n.e.forEach((x) => { ultimo[x] = i; }));
    const val = {}, livres = [], passos = [], feitos = {}, todos = [];
    const novo = (w, h, c) => {
      const t = w * h * Math.ceil(c / 4) * TB; let k = livres.findIndex((b) => b.size >= t && b.size < t * 2), b;
      if (k >= 0) b = livres.splice(k, 1)[0]; else { b = dev.createBuffer({ size: t, usage: U.STORAGE | U.COPY_DST | U.COPY_SRC }); todos.push(b); }
      return { b, w, h, c };
    };
    for (const k in formas) val[k] = novo(...formas[k]), val[k].fixo = true;
    const roda = (codigo, ent, sai, extra = []) => {
      const cab = `${f16 ? "enable f16;\n" : ""}` + ent.map((e, i) => `@group(0) @binding(${i}) var<storage,read> e${i}:array<${V}>;`).join("") +
        `@group(0) @binding(${ent.length}) var<storage,read_write> s:array<${V}>;` + extra.map(([, t], i) => `@group(0) @binding(${ent.length + 1 + i}) var<storage,read> x${i}:array<${t}>;`).join("") + "\n";
      const txt = cab + codigo, pl = (feitos[txt] ??= dev.createComputePipeline({ layout: "auto", compute: { module: dev.createShaderModule({ code: txt }), entryPoint: "main" } }));
      const g = dev.createBindGroup({ layout: pl.getBindGroupLayout(0), entries: [...ent.map((e) => e.b), sai.b, ...extra.map((x) => x[0])].map((buffer, binding) => ({ binding, resource: { buffer } })) });
      passos.push([pl, g, Math.ceil(sai.w / 8), Math.ceil(sai.h / 8), Math.ceil(sai.c / 4)]);
    };
    const INI = "@compute @workgroup_size(8,8,1) fn main(@builtin(global_invocation_id) g:vec3u){ let x=i32(g.x); let y=i32(g.y); let o=i32(g.z);";
    const lim = (s) => `if(x>=${s.w}||y>=${s.h}){return;}`, grava = (s, v) => `s[(y*${s.w}+x)*${Math.ceil(s.c / 4)}+o]=${v}; }`;
    const um = (i, e, c, q) => `e${i}[(${q})*${Math.ceil(e.c / 4)}+(${c})/4][(${c})%4]`; /* um canal */
    ops.forEach((n, i) => {
      const e = n.e.map((x) => val[x]), a = e[0], p = n.p; let s;
      const C4 = (v) => Math.ceil(v.c / 4), igual = () => (s = novo(a.w, a.h, a.c));
      if (n.op === "Convolution") {
        const st = p[3] || 1, out = p[0], ci = C4(a), co = Math.ceil(out / 4); if (p[1] !== 3 || p[4] !== 1) throw new Error("convolução inesperada");
        const w = pesos(p[6]), b = p[5] ? soltos(out) : new Float32Array(out), W = new Float32Array(co * 9 * ci * 16);
        for (let q = 0, k = 0; q < out; q++) for (let c = 0; c < a.c; c++) for (let j = 0; j < 9; j++) W[(((q >> 2) * 9 + j) * ci + (c >> 2)) * 16 + (c & 3) * 4 + (q & 3)] = w[k++];
        s = novo(Math.ceil(a.w / st), Math.ceil(a.h / st), out);
        roda(`${INI}${lim(s)} var a=x1[o]; for(var k=0;k<9;k++){ let u=x*${st}+k%3-1; let v=y*${st}+k/3-1; if(u<0||v<0||u>=${a.w}||v>=${a.h}){continue;}
          let q=(v*${a.w}+u)*${ci}; let r=(o*9+k)*${ci}; for(var i=0;i<${ci};i++){ a+=x0[r+i]*e0[q+i]; } }
          ${p[9] === 2 ? `a=select(a,a*${tipo}(${p[10][0]}),a<${V}(0));` : ""} ${grava(s, "a")}`, [a], s, [[manda(W), MT], [manda(b), V]]);
      } else if (n.op === "PReLU") { const b = soltos(p[0]); igual(); roda(`${INI}${lim(s)} let v=e0[(y*${s.w}+x)*${C4(s)}+o]; ${grava(s, `select(v,v*x0[o],v<${V}(0))`)}`, [a], s, [[manda(b), V]]);
      } else if (n.op === "BinaryOp") {
        if (p[0]) throw new Error("conta inesperada"); igual(); const q = `(y*${a.w}+x)*${C4(a)}+o`;
        roda(`${INI}${lim(s)} ${grava(s, `e0[${q}]+e1[${q}]`)}`, e, s);
      } else if (n.op === "PixelShuffle") {
        const r = p[0]; s = novo(a.w * r, a.h * r, a.c / r / r);
        roda(`${INI}${lim(s)} var v=${V}(0); let q=(y/${r})*${a.w}+x/${r}; for(var i=0;i<4;i++){ let c=o*4+i; if(c<${s.c}){ let d=c*${r * r}+(y%${r})*${r}+x%${r}; v[i]=${um(0, a, "d", "q")}; } } ${grava(s, "v")}`, [a], s);
      } else if (n.op === "Interp") {
        const f = p[1]; if (p[0] !== 1 || f !== p[2]) throw new Error("ampliação inesperada"); s = novo(a.w * f, a.h * f, a.c);
        roda(`${INI}${lim(s)} ${grava(s, `e0[((y/${f})*${a.w}+x/${f})*${C4(a)}+o]`)}`, [a], s);
      } else throw new Error("operação desconhecida: " + n.op);
      val[n.s[0]] = s;
      for (const x of new Set(n.e)) if (ultimo[x] === i && !val[x].fixo) livres.push(val[x].b);
    });
    if (pos !== bin.byteLength) throw new Error(`sobraram pesos: ${pos} de ${bin.byteLength}`);
    const ent = Object.fromEntries(Object.keys(formas).map((k) => [k, val[k]]));
    return { ent, sai: s_(ops, val), f16, tipo, roda: (ps) => { for (const [pl, g, x, y, z] of passos) { ps.setPipeline(pl); ps.setBindGroup(0, g); ps.dispatchWorkgroups(x, y, z); } }, fim: () => todos.forEach((b) => b.destroy()) };
  }
  const s_ = (ops, val) => val[ops[ops.length - 1].s[0]];
  const f1 = new Float32Array(1), u1 = new Uint32Array(f1.buffer);
  function para16(v) { f1[0] = v; const x = u1[0], s = (x >>> 16) & 0x8000, e = ((x >>> 23) & 255) - 112, m = x & 0x7fffff; if (e <= 0) return e < -10 ? s : s | (((m | 0x800000) >> (1 - e)) + 0x1000) >> 13; if (e > 30) return s | 0x7bff; return s + ((e << 10) | (m >> 13)) + ((m >> 12) & 1); }

  /* Pesos do filtro de Lanczos para levar n pontos a m, e da suavização (gaussiana). */
  function lanczos(n, m) {
    const r = n / m, e = Math.max(1, r), k = Math.ceil(6 * e), ini = new Int32Array(m), w = new Float32Array(m * k);
    const f = (x) => (x ? (Math.abs(x) < 3 ? 3 * Math.sin(Math.PI * x) * Math.sin(Math.PI * x / 3) / (Math.PI * x) ** 2 : 0) : 1);
    for (let i = 0; i < m; i++) {
      const c = (i + .5) * r - .5; ini[i] = Math.ceil(c - 3 * e); let soma = 0;
      for (let j = 0; j < k; j++) soma += w[i * k + j] = f((ini[i] + j - c) / e);
      for (let j = 0; j < k; j++) w[i * k + j] /= soma;
    }
    return { n, m, k, ini, w };
  }
  function suave(n, sigma) {
    const R = Math.ceil(sigma * 3), k = 2 * R + 1, ini = Int32Array.from({ length: n }, (_, i) => i - R), w = new Float32Array(n * k);
    const g = Array.from({ length: k }, (_, j) => Math.exp(-((j - R) ** 2) / (2 * sigma * sigma))), s = g.reduce((a, b) => a + b);
    for (let i = 0; i < n * k; i++) w[i] = g[i % k] / s;
    return { n, m: n, k, ini, w };
  }

  /* Uma função que leva uma imagem RGBA (w x h) a RGBA (W x H): a original ampliada mais `forca` do detalhe fino que
   * a rede acrescenta. O tom (o que é mais largo que `sigma` pontos) continua sendo o da original. */
  function misto(dev, rede, w, h, W, H, forca = .6, sigma = 4) {
    const U = GPUBufferUsage, soltar = [], passos = [], V = `vec4<${rede.tipo}>`, n = W * H;
    const buf = (size, usage) => { const b = dev.createBuffer({ size, usage }); soltar.push(b); return b; };
    const dado = (a) => { const b = buf(a.byteLength, U.STORAGE | U.COPY_DST); dev.queue.writeBuffer(b, 0, a); return b; };
    /* tipos: o de cada buffer; x e y vão até lx e ly */
    const passo = (corpo, bufs, tipos, lx, ly) => {
      const code = `${rede.f16 ? "enable f16;\n" : ""}${tipos.map((t, i) => `@group(0) @binding(${i}) var<storage,${i === tipos.length - 1 ? "read_write" : "read"}> b${i}:array<${t}>;`).join("")}
        @compute @workgroup_size(8,8) fn main(@builtin(global_invocation_id) g:vec3u){ let x=i32(g.x); let y=i32(g.y); if(x>=${lx}||y>=${ly}){return;} ${corpo} }`;
      const pl = dev.createComputePipeline({ layout: "auto", compute: { module: dev.createShaderModule({ code }), entryPoint: "main" } });
      const g = dev.createBindGroup({ layout: pl.getBindGroupLayout(0), entries: bufs.map((buffer, binding) => ({ binding, resource: { buffer } })) });
      passos.push((ps) => { ps.setPipeline(pl); ps.setBindGroup(0, g); ps.dispatchWorkgroups(Math.ceil(lx / 8), Math.ceil(ly / 8)); });
    };
    const novo = (a, b) => buf(a * b * 16, U.STORAGE), F = "vec4f";
    const filtra = (de, tipo, lw, lh, f, deitado) => { /* um sentido por vez */
      const ow = deitado ? f.m : lw, oh = deitado ? lh : f.m, s = novo(ow, oh), i = deitado ? "x" : "y", p = `clamp(b1[${i}]+k,0,${f.n - 1})`;
      passo(`var v=vec4f(0); for(var k=0;k<${f.k};k++){ v+=b2[${i}*${f.k}+k]*vec4f(b0[${deitado ? `y*${lw}+${p}` : `${p}*${lw}+x`}]); } b3[y*${ow}+x]=v;`, [de, dado(f.ini), dado(f.w), s], [tipo, "i32", "f32", F], ow, oh);
      return s;
    };
    const ent = buf(w * h * 4, U.STORAGE | U.COPY_DST), o0 = novo(w, h);
    passo(`let v=vec4f(unpack4x8unorm(b0[y*${w}+x]).xyz,0); b1[y*${w}+x]=v;`, [ent, o0], ["u32", F], w, h);
    passo(`b1[y*${w}+x]=${V}(b0[y*${w}+x]);`, [o0, rede.ent.data.b], [F, V], w, h);
    passos.push((ps) => rede.roda(ps));
    const o = filtra(filtra(o0, F, w, h, lanczos(w, W), true), F, W, h, lanczos(h, H), false), { w: rw, h: rh } = rede.sai;
    const r = filtra(filtra(rede.sai.b, V, rw, rh, lanczos(rw, W), true), F, W, rh, lanczos(rh, H), false), d = novo(W, H);
    passo(`let i=y*${W}+x; b2[i]=b0[i]-b1[i];`, [r, o, d], [F, F, F], W, H);
    const m = filtra(filtra(d, F, W, H, suave(W, sigma), true), F, W, H, suave(H, sigma), false), sai = buf(n * 4, U.STORAGE | U.COPY_SRC), livres = [];
    passo(`let i=y*${W}+x; b3[i]=pack4x8unorm(vec4f((b0[i]+${forca}*(b1[i]-b2[i])).xyz,1));`, [o, d, m, sai], [F, F, F, "u32"], W, H);
    const f = async (img) => {
      dev.queue.writeBuffer(ent, 0, img.buffer, img.byteOffset, img.byteLength);
      const ler = livres.pop() || buf(n * 4, U.COPY_DST | U.MAP_READ), c = dev.createCommandEncoder(), ps = c.beginComputePass();
      passos.forEach((p) => p(ps)); ps.end(); c.copyBufferToBuffer(sai, 0, ler, 0, n * 4); dev.queue.submit([c.finish()]);
      await ler.mapAsync(GPUMapMode.READ); const t = new Uint8Array(ler.getMappedRange()).slice(); ler.unmap(); livres.push(ler);
      if (dev.falha) throw new Error(dev.falha); return t;
    };
    f.fim = () => { soltar.forEach((b) => b.destroy()); rede.fim(); };
    return f;
  }
  return { placa, monta, misto };
})();
