/* TOM engine: AudioWorklet.
   Signal path, per hit:  cart ROM byte -> AM6070 companding DAC -> sample-and-hold at the voice clock (band-limited
   zero-order hold) -> VCA (firmware level table, 8 steps) -> L / C / R pan -> stereo mix bus
   -> output reconstruction filter (2-pole) -> coupling cap -> op-amp stage (soft clip) -> + REV7 / TC 2290 returns
   -> master volume.
   The voice clock is the sample rate a sound plays at: nominal clock x 2^((tune-16)/16), 32 tunings, 16 = as sampled. */
const LAW = new Float32Array(256);
for (let b = 0; b < 256; b++){ const m = b & 127, ch = m >> 4, st = m & 15; LAW[b] = (b & 128 ? -1 : 1) * ((((2 * st + 33) << ch) - 33) / 8031); }
// level table from the v1.6 firmware at 0x3500 (first column), volume 0..7
const LEVEL = [0x22, 0x43, 0x64, 0x85, 0xa5, 0xc6, 0xe7, 0xff].map(v => v / 255);
const PANS = [[1, 0], [0.7071, 0.7071], [0, 1]];

class Biquad {
  constructor(){ this.b0 = 1; this.b1 = this.b2 = this.a1 = this.a2 = 0; this.z1 = this.z2 = 0; }
  lp(fc, q, sr){ fc = Math.min(fc, sr * 0.45); const w = 2 * Math.PI * fc / sr, c = Math.cos(w), al = Math.sin(w) / (2 * q), a0 = 1 + al;
    this.b0 = (1 - c) / 2 / a0; this.b1 = (1 - c) / a0; this.b2 = this.b0; this.a1 = -2 * c / a0; this.a2 = (1 - al) / a0; return this; }
  hp(fc, q, sr){ const w = 2 * Math.PI * fc / sr, c = Math.cos(w), al = Math.sin(w) / (2 * q), a0 = 1 + al;
    this.b0 = (1 + c) / 2 / a0; this.b1 = -(1 + c) / a0; this.b2 = this.b0; this.a1 = -2 * c / a0; this.a2 = (1 - al) / a0; return this; }
  run(x){ const y = this.b0 * x + this.z1; this.z1 = this.b1 * x - this.a1 * y + this.z2; this.z2 = this.b2 * x - this.a2 * y; return y; }
}
class OnePole { constructor(){ this.a = 0; this.y = 0; } lp(fc, sr){ this.a = Math.exp(-2 * Math.PI * Math.min(fc, sr * 0.49) / sr); return this; } run(x){ return this.y = x + (this.y - x) * this.a; } }

/* ---------------- REV7-style digital reverb ----------------
   Yamaha REV7 (1984): 31.25 kHz converters, early-reflection generator + dense late reverb with HF damping as a ratio
   of the main time (RT HIGH), pre-delay, ER/REV balance, HPF/LPF, gate and reverse-gate programs. This is a
   functional model of those blocks: tapped ER line, 4 input diffusers, 8-line Householder FDN with per-line damping
   and slow modulation, and 12 kHz band-limiting of the wet path to stand in for the 31.25 kHz converters. */
const ER_PATTERNS = {
  hall:   [[7,.84,-.6],[11,.72,.5],[17,.64,-.3],[23,.6,.7],[29,.52,-.8],[37,.44,.2],[43,.4,-.1],[53,.33,.9],[61,.28,-.5],[71,.24,.4],[83,.18,-.7],[97,.14,.6]],
  room:   [[3,.9,.3],[5,.8,-.5],[8,.7,.6],[11,.62,-.4],[13,.55,.1],[17,.48,-.8],[19,.42,.7],[23,.36,-.2],[29,.3,.4],[31,.25,-.6],[37,.2,.8],[41,.16,-.3]],
  plate:  [[1,.9,.1],[2,.85,-.2],[3,.8,.3],[5,.74,-.4],[6,.7,.5],[8,.64,-.6],[9,.6,.6],[11,.55,-.5],[13,.5,.4],[15,.44,-.3],[17,.4,.2],[19,.35,-.1]],
  random: [[4,.7,.9],[9,.85,-.7],[13,.5,.2],[21,.75,-.9],[26,.4,.5],[33,.66,-.3],[38,.55,.8],[47,.36,-.6],[52,.5,.1],[64,.3,-.8],[71,.4,.6],[79,.22,-.2]],
  gate:   [[2,.8,.5],[6,.82,-.5],[10,.8,.4],[14,.82,-.4],[18,.8,.6],[22,.82,-.6],[26,.8,.3],[30,.82,-.3],[34,.8,.7],[38,.82,-.7],[42,.8,.2],[46,.82,-.2]],
  reverse:[[2,.12,.5],[6,.18,-.5],[10,.24,.4],[14,.3,-.4],[18,.38,.6],[22,.46,-.6],[26,.54,.3],[30,.62,-.3],[34,.7,.7],[38,.8,-.7],[42,.9,.2],[46,1,-.2]]
};
class Rev7 {
  constructor(sr){
    this.sr = sr; const S = n => new Float32Array(n);
    this.pre = S(Math.ceil(sr * 0.25) + 4); this.pw = 0;
    this.er = S(Math.ceil(sr * 0.5) + 4); this.ew = 0;
    const base = [1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116];
    this.lines = base.map((b, i) => ({buf:S(Math.ceil(b * sr / 44100 * 2.6) + 64), w:0, len:b, damp:new OnePole(), g:0.8, ph:i * 0.7854}));
    this.base = base;
    this.ap = [142, 107, 379, 277].map(n => ({buf:S(Math.ceil(n * sr / 44100 * 2) + 4), n:Math.round(n * sr / 44100), w:0}));
    this.inHP = new Biquad(); this.inLP = new Biquad(); this.outL = new Biquad(); this.outR = new Biquad();
    this.env = 0; this.gate = 0; this.gateHold = 0; this.lfo = 0;
    this.set({});
  }
  set(p){
    const P = this.p = Object.assign({rt:2.2, hf:0.6, pre:20, size:1, er:0.5, rev:0.7, type:'hall', diff:0.7, hpf:60, lpf:9000, gate:false, thr:-30, hold:180, erScale:1, level:0.8}, this.p || {}, p);
    const sr = this.sr;
    this.preN = Math.max(1, Math.round(P.pre * sr / 1000));
    this.taps = (ER_PATTERNS[P.type] || ER_PATTERNS.hall).map(([ms, g, pan]) => ({d:Math.min(this.er.length - 2, Math.round(ms * P.erScale * sr / 1000)), g, l:Math.sqrt((1 - pan) / 2), r:Math.sqrt((1 + pan) / 2)}));
    for (let i = 0; i < 8; i++){
      const L = this.lines[i]; L.len = Math.min(L.buf.length - 40, Math.round(this.base[i] * P.size * sr / 44100));
      const gdc = Math.pow(10, -3 * L.len / (Math.max(0.1, P.rt) * sr)), r = Math.pow(10, -3 * L.len / (Math.max(0.05, P.rt * P.hf) * sr)) / gdc;
      L.g = gdc; L.damp.a = (1 - r) / (1 + r);
    }
    this.inHP.hp(P.hpf, 0.707, sr); this.inLP.lp(P.lpf, 0.707, sr);
    this.outL.lp(12000, 0.707, sr); this.outR.lp(12000, 0.707, sr);
    this.envA = Math.exp(-1 / (0.001 * sr)); this.envR = Math.exp(-1 / (0.05 * sr));
    this.holdN = Math.round(P.hold * sr / 1000); this.thrLin = Math.pow(10, P.thr / 20);
    this.gateRel = Math.exp(-1 / (0.008 * sr)); this.gateAtk = Math.exp(-1 / (0.0005 * sr));
  }
  run(x, out){
    const P = this.p;
    x = this.inLP.run(this.inHP.run(x));
    // gate detector on the input
    const ax = Math.abs(x); this.env = ax > this.env ? ax + (this.env - ax) * this.envA : ax + (this.env - ax) * this.envR;
    if (P.gate){ if (this.env > this.thrLin) this.gateHold = this.holdN; else if (this.gateHold > 0) this.gateHold--;
      const tgt = this.gateHold > 0 ? 1 : 0; this.gate = tgt + (this.gate - tgt) * (tgt ? this.gateAtk : this.gateRel); } else this.gate = 1;
    // pre-delay
    const pb = this.pre, pl = pb.length; pb[this.pw] = x; let r = this.pw - this.preN; if (r < 0) r += pl; const xd = pb[r]; this.pw = (this.pw + 1) % pl;
    // early reflections
    const eb = this.er, el = eb.length; eb[this.ew] = xd; let erL = 0, erR = 0;
    for (const t of this.taps){ let k = this.ew - t.d; if (k < 0) k += el; const v = eb[k] * t.g; erL += v * t.l; erR += v * t.r; }
    this.ew = (this.ew + 1) % el;
    // diffusion
    let d = xd + 0.25 * (erL + erR);
    for (const a of this.ap){ const b = a.buf, n = a.n; let k = a.w - n; if (k < 0) k += b.length; const z = b[k], g = P.diff; const v = d + g * z; b[a.w] = v; d = z - g * v; a.w = (a.w + 1) % b.length; }
    // FDN (Householder), slow modulation of line lengths
    this.lfo += 0.6 / this.sr; if (this.lfo > 1) this.lfo -= 1;
    const o = this._o || (this._o = new Float32Array(8)); let sum = 0;
    for (let i = 0; i < 8; i++){
      const L = this.lines[i], b = L.buf, bl = b.length;
      const m = L.len + (i & 1 ? 1 : -1) * 6 * Math.sin(2 * Math.PI * this.lfo + L.ph);
      let rp = L.w - m; while (rp < 0) rp += bl; const i0 = rp | 0, f = rp - i0, v = b[i0] + (b[(i0 + 1) % bl] - b[i0]) * f;
      o[i] = L.damp.run(v) * L.g; sum += o[i];
    }
    sum *= 0.25;
    for (let i = 0; i < 8; i++){ const L = this.lines[i]; L.buf[L.w] = o[i] - sum + d * 0.35; L.w = (L.w + 1) % L.buf.length; }
    const revL = o[0] - o[2] + o[4] - o[6], revR = o[1] - o[3] + o[5] - o[7];
    const g = this.gate * P.level;
    out[0] = this.outL.run((erL * P.er + revL * P.rev * 0.6) * g);
    out[1] = this.outR.run((erR * P.er + revR * P.rev * 0.6) * g);
  }
}

/* ---------------- TC 2290-style dynamic delay ----------------
   TC Electronic 2290: long stereo delay with modulation, feedback filters, ping-pong / spatial panning and the
   "dynamic delay" ducker (the repeats drop while the input plays and swell back after the release time). */
class TC2290 {
  constructor(sr){ this.sr = sr; this.n = Math.ceil(sr * 4.1); this.bl = new Float32Array(this.n); this.br = new Float32Array(this.n); this.w = 0; this.ph = 0;
    this.hiL = new OnePole(); this.hiR = new OnePole(); this.loL = new OnePole(); this.loR = new OnePole(); this.env = 0; this.duckG = 1; this.set({}); }
  set(p){
    const P = this.p = Object.assign({timeL:375, timeR:500, sync:'', fb:0.35, pp:false, hicut:6000, locut:120, mdepth:2, mrate:0.6, duck:0.5, thr:-24, release:250, level:0.6, bpm:120}, this.p || {}, p);
    const sr = this.sr; let tl = P.timeL, tr = P.timeR;
    if (P.sync){ const beat = 60000 / P.bpm, m = {'1/4':1, '1/8':.5, '1/8d':.75, '1/16':.25, '1/4d':1.5, '1/8t':1 / 3, '1/2':2, '1/4t':2 / 3}[P.sync] || 1; tl = beat * m; tr = P.pp ? tl : beat * m * 1.5; }
    this.dl = Math.min(this.n - 8, tl * sr / 1000); this.dr = Math.min(this.n - 8, tr * sr / 1000);
    this.hiL.lp(P.hicut, sr); this.hiR.lp(P.hicut, sr); this.loL.lp(P.locut, sr); this.loR.lp(P.locut, sr);
    this.thrLin = Math.pow(10, P.thr / 20); this.relA = Math.exp(-1 / (Math.max(5, P.release) * 0.001 * sr)); this.atkA = Math.exp(-1 / (0.002 * sr));
  }
  rd(b, d){ let rp = this.w - d; while (rp < 0) rp += this.n; const i = rp | 0, f = rp - i, n = this.n;
    const y0 = b[(i - 1 + n) % n], y1 = b[i], y2 = b[(i + 1) % n], y3 = b[(i + 2) % n];
    return y1 + 0.5 * f * (y2 - y0 + f * (2 * y0 - 5 * y1 + 4 * y2 - y3 + f * (3 * (y1 - y2) + y3 - y0))); }
  run(xl, xr, out){
    const P = this.p, sr = this.sr;
    this.ph += P.mrate / sr; if (this.ph > 1) this.ph -= 1;
    const md = P.mdepth * sr / 1000, s = Math.sin(2 * Math.PI * this.ph);
    const yl = this.rd(this.bl, this.dl + md * (1 + s) * 0.5 + 2), yr = this.rd(this.br, this.dr + md * (1 - s) * 0.5 + 2);
    const fl = this.hiL.run(yl), fr = this.hiR.run(yr);
    const cl = fl - this.loL.run(fl), cr = fr - this.loR.run(fr);
    const ins = (xl + xr) * 0.5;
    if (P.pp){ this.bl[this.w] = ins + cr * P.fb; this.br[this.w] = cl * P.fb; }
    else { this.bl[this.w] = xl + cl * P.fb; this.br[this.w] = xr + cr * P.fb; }
    this.w = (this.w + 1) % this.n;
    // ducker
    const a = Math.abs(ins); this.env = a > this.env ? a + (this.env - a) * this.atkA : a + (this.env - a) * this.relA;
    const over = this.env > this.thrLin ? Math.min(1, (20 * Math.log10(this.env / this.thrLin)) / 12) : 0;
    const tgt = 1 - P.duck * over; this.duckG = tgt + (this.duckG - tgt) * (tgt < this.duckG ? this.atkA : this.relA);
    out[0] = Math.tanh(yl * 1.2) / 1.2 * P.level * this.duckG; out[1] = Math.tanh(yr * 1.2) / 1.2 * P.level * this.duckG;
  }
}

class TomProcessor extends AudioWorkletProcessor {
  constructor(opt){
    super();
    const po = (opt && opt.processorOptions) || {};
    this.sr = sampleRate; this.snd = []; this.voices = []; this.queue = [];
    this.P = {clock:25000, master:0.8, outFc:11500, circuit:true, drive:1.4, choke:true, stack:true, revOn:true, tcOn:true, revSend:1, tcSend:1};
    this.outL = new Biquad(); this.outR = new Biquad(); this.dcL = 0; this.dcR = 0; this.dxL = 0; this.dxR = 0;
    this.rev = new Rev7(sampleRate); this.tc = new TC2290(sampleRate); this.tmp = new Float32Array(2); this.tmp2 = new Float32Array(2);
    this.setP({}); this.meter = 0; this.peak = [0, 0]; this.active = 0; this.ipk = {};
    this.ig = new Float32Array(256).fill(1);              // mixer: each sound's channel fader, applied live
    if (po.sounds) po.sounds.forEach((b, i) => { if (b) this.snd[i] = b; });
    if (po.params) this.params(po.params);
    if (po.events) { this.queue = po.events.slice().sort((a, b) => a.f - b.f); }
    this.port.onmessage = e => this.msg(e.data);
  }
  setP(p){ Object.assign(this.P, p); this.outL.lp(this.P.outFc, 0.65, this.sr); this.outR.lp(this.P.outFc, 0.65, this.sr); this.dcA = Math.exp(-2 * Math.PI * 8 / this.sr); }
  params(m){ if (m.engine) this.setP(m.engine); if (m.rev) this.rev.set(m.rev); if (m.tc) this.tc.set(m.tc); if (m.mix) for (let i = 0; i < 256; i++) this.ig[i] = m.mix[i] == null ? 1 : m.mix[i]; }
  msg(m){
    switch (m.type){
      case 'snd': this.snd[m.i] = m.bytes; break;
      case 'hits': for (const h of m.hits) this.insert(h); break;
            case 'params': this.params(m); break;
      case 'panic': this.voices.length = 0; this.queue.length = 0; break;
      case 'flush': this.queue = this.queue.filter(h => h.f < m.f); break;
    }
  }
  insert(h){ const q = this.queue; let i = q.length; while (i > 0 && q[i - 1].f > h.f) i--; q.splice(i, 0, h); }
  start(h){
    const data = this.snd[h.i]; if (!data || !data.length) return;
    const P = this.P;
    // choke: open / closed hats share one channel (instruments 4 and 5)
    for (const v of this.voices){
      if (v.fade) continue;
      if (P.choke && ((h.i === 4 || h.i === 5) && (v.i === 4 || v.i === 5) && v.i !== h.i)) v.fade = 1;
    }
    const same = this.voices.filter(v => v.i === h.i && !v.fade);
    const maxStack = h.stack === false || !P.stack ? 1 : 4;
    while (same.length >= maxStack){ same.shift().fade = 1; }
    const rate = P.clock * Math.pow(2, ((h.tn == null ? 16 : h.tn) - 16) / 16);
    const g = LEVEL[Math.max(0, Math.min(7, h.l == null ? 7 : h.l))] * 0.55, pan = PANS[h.p == null ? 1 : h.p];
    this.voices.push({i:h.i, data, n:data.length, pos:-1, inc:rate / this.sr, rev:!!h.r, hold:0, y1:0, gl:g * pan[0], gr:g * pan[1],
      rs:h.rs || 0, ts:h.ts || 0, fade:0, fg:1, done:0});
  }
  process(_, outputs){
    const out = outputs[0], L = out[0], R = out[1] || out[0], N = L.length, P = this.P;
    const f0 = currentFrame, fadeStep = 1 / (0.002 * this.sr), tmp = this.tmp, tmp2 = this.tmp2;
    for (let k = 0; k < N; k++){
      const f = f0 + k;
      while (this.queue.length && this.queue[0].f <= f){ const h = this.queue.shift(); if (f - h.f < this.sr * 0.05) this.start(h); }
      let bl = 0, br = 0, sr_ = 0, st_ = 0;
      for (let vi = this.voices.length - 1; vi >= 0; vi--){
        const v = this.voices[vi];
        const p0 = v.pos, p1 = p0 + v.inc; let cur = 0, e = Math.floor(p0) + 1;
        while (e <= p1){
          const t = (e - p0) / v.inc;
          let nv = 0; if (e < v.n){ nv = LAW[v.data[v.rev ? v.n - 1 - e : e]]; } else v.done++;
          const d = nv - v.hold;
          if (d !== 0){ v.y1 += d * (1 - t) * (1 - t) * 0.5; cur -= d * t * t * 0.5; }
          v.hold = nv; e++;
        }
        v.pos = p1;
        let y = v.y1; v.y1 = v.hold + cur;
        if (v.fade){ v.fg -= fadeStep; if (v.fg <= 0){ this.voices.splice(vi, 1); continue; } y *= v.fg; }
        y *= this.ig[v.i];                                   // the mixer fader (post-fader sends)
        if (v.done > 2){ this.voices.splice(vi, 1); continue; }
        { const a = Math.abs(y) * (v.gl + v.gr); if (a > (this.ipk[v.i] || 0)) this.ipk[v.i] = a; }
        bl += y * v.gl; br += y * v.gr; const m = y * (v.gl + v.gr) * 0.5; sr_ += m * v.rs; st_ += m * v.ts;
      }
      // output stage
      let ol = bl, or = br;
      if (P.circuit){
        ol = this.outL.run(ol); or = this.outR.run(or);
        const hl = ol - this.dxL + this.dcA * this.dcL; this.dxL = ol; this.dcL = hl;
        const hr = or - this.dxR + this.dcA * this.dcR; this.dxR = or; this.dcR = hr;
        ol = Math.tanh(hl * P.drive) / P.drive; or = Math.tanh(hr * P.drive) / P.drive;
      }
      // FX mixer: the master send to each unit (its return level is the unit's own level)
      sr_ *= P.revSend; st_ *= P.tcSend;
      if (P.revOn){ this.rev.run(sr_, tmp); ol += tmp[0]; or += tmp[1]; }
      if (P.tcOn){ this.tc.run(st_ * 0.7, st_ * 0.7, tmp2); ol += tmp2[0]; or += tmp2[1]; }
      ol *= P.master; or *= P.master;
      // gentle safety limiter
      ol = ol > 0.95 || ol < -0.95 ? Math.tanh(ol) : ol; or = or > 0.95 || or < -0.95 ? Math.tanh(or) : or;
      L[k] = ol; if (R !== L) R[k] = or;
      const al = Math.abs(ol), ar = Math.abs(or); if (al > this.peak[0]) this.peak[0] = al; if (ar > this.peak[1]) this.peak[1] = ar;
    }
    this.meter += N;
    if (this.meter > this.sr / 25){ this.meter = 0; const act = []; for (const v of this.voices) if (!v.fade) act.push(v.i);
      this.port.postMessage({type:'meter', l:this.peak[0], r:this.peak[1], act, pk:this.ipk, f:currentFrame}); this.peak[0] = this.peak[1] = 0; this.ipk = {}; }
    return true;
  }
}
registerProcessor('tom-engine', TomProcessor);
