/* Omega Pro-One engine: a circuit-level model of the Sequential Circuits Pro-One (Model 101, 1981) with its sequencer and
   arpeggiator, a REV7-style reverb, a TC 2290-style delay and the FX mixer. Plain JavaScript with no browser APIs, so the
   same code runs in the AudioWorklet (worklet.js), in Node for tests (tools/render.mjs), and line for line in C++ in the
   plugin (plugins/proone/Engine.h; tools/compare.mjs checks the two render the same samples).

   The circuit, from the Pro-One service manual and the Curtis data sheets:
   - Two CEM3340 VCOs. Each is an exponential converter driving a capacitor-reset sawtooth core; the triangle comes from the
     saw by a full-wave fold and the pulse from a comparator against the PW voltage. A is hard-synced to B (B's reset pulse
     discharges A's core). The waveform switches sum the outputs. Per-unit tuning offsets and slow thermal drift.
   - OSC B LO FREQ drops B to 0.1-25 Hz as a modulation source; KYBD off frees it from the keyboard.
   - Mixer into the CEM3320 4-pole OTA low-pass. Each pole is a transconductor (tanh) charging a capacitor; resonance is
     global feedback from pole 4 with the chip's loss of bass as it rises and self-oscillation at the top of the pot.
     Oscillators and filter run at twice the sample rate.
   - Two CEM3310 envelopes: the attack charges toward an overshoot (1.3x) and stops at full, decay and release are
     exponential, so the attack is close to linear and the tails are RC curves.
   - The VCA (CA3080) saturates gently; the output is AC-coupled.
   - MODULATION: Filter Env (unipolar), Osc B and the LFO (bipolar) each go to the WHEEL bus (scaled by the mod wheel) or
     the DIRECT bus; each destination (Freq A, PW A, Freq B, PW B, Filter) reads WHEEL, OFF or DIRECT.
   - LFO saw / triangle / square (summed when more than one is on), 0.08-30 Hz. It is also the clock for the sequencer
     and arpeggiator; REPEAT retriggers the envelopes on every LFO cycle while a key is held.
   - Keyboard: mono, last-note priority (low / high selectable), NORMAL = single trigger legato, RETRIG = every key.
     GLIDE is an RC lag on the pitch CV; AUTO glides only between legato notes. DRONE holds the VCA open.
   - SEQUENCER: two sequences (the hardware holds 40 notes in all; here 64 steps each) with rests, ties and accents,
     recorded from the keys, played transposed by the key you hold. ARPEGGIATE: up or up/down over the held keys.
   Switch values: 0 is the top position printed on the panel (so 0 = ON for the on/off switches). */
import { PARAMS, P, NP, defaults } from './params.js';
export { PARAMS, P, NP, defaults };

export const MAXSTEPS = 64;
const TWO_PI = 2 * Math.PI, LN2 = Math.LN2;
const tanh = x => { if (x > 3) return 1; if (x < -3) return -1; const x2 = x * x; return x * (27 + x2) / (27 + 9 * x2); };
const clamp = (x, a, b) => x < a ? a : x > b ? b : x;
const blep = (t, dt) => { if (t < dt){ const x = t / dt; return x + x - x * x - 1; } if (t > 1 - dt){ const x = (t - 1) / dt; return x * x + x + x + 1; } return 0; };
const CLK_Q = [1, .5, .25, .125, 1 / 3, 1 / 6];                       // clock division in quarter notes
const DLY_Q = [.125, .25, .375, 1 / 3, .5, .75, 2 / 3, 1, 1.5];       // delay division in quarter notes
const SUB = 32;                                                         // coefficients are updated every 32 samples

/* ---------------- REV7-style reverb ----------------
   The Yamaha REV7 (1983): early reflections from a tapped delay, then a dense recirculating late field, a 10-12 kHz
   bandwidth, a HIGH ratio that shortens the treble decay, and gated / reverse-gated programs. Modeled as: pre-delay,
   input band-limit, 12-tap early reflection pattern per program, four series diffusers, an 8-line feedback delay
   network (Hadamard matrix) with per-line damping set from RT and the HIGH ratio, slow modulation on two lines. */
const REV_PROG = [   // size, ER spacing (ms), ER level, late level, gate (0 none, 1 gate, 2 reverse), diffusion scale, lo cut Hz
  [1.6, 9, .7, 1, 0, 1, 40], [0.8, 4.5, .9, .9, 0, .9, 60], [1.1, 6, .8, 1, 0, 1, 120], [1.25, 2.5, .35, 1.1, 0, 1.15, 50],
  [1.0, 7, 1.3, .15, 0, .6, 40], [0.6, 3.5, 1.3, .15, 0, .6, 40], [0.9, 3, .6, 1.1, 1, 1.1, 40], [0.9, 5, 1.2, .2, 2, .9, 40],
  [0.7, 2, .5, 1, 0, 1.2, 80], [2.2, 14, .9, 1.1, 0, .8, 30]];
const FDN_MS = [29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1], DIF_MS = [4.71, 3.59, 12.73, 9.31];

export class Rev7 {
  constructor(fs){
    this.fs = fs; const ms = n => Math.ceil(n * fs / 1000);
    this.preN = ms(600); this.pre = new Float64Array(this.preN); this.pw = 0;
    this.lines = FDN_MS.map(m => new Float64Array(ms(m * 2.3) + 8)); this.lw = new Int32Array(8); this.lp = new Float64Array(8);
    this.difs = DIF_MS.map(m => new Float64Array(ms(m * 2.3) + 2)); this.dw = new Int32Array(4);
    this.bw1 = 0; this.bw2 = 0; this.hp = 0; this.hpx = 0; this.mph = 0; this.gEnv = 0; this.gHold = 0; this.gGain = 0;
    this.len = new Float64Array(8); this.g = new Float64Array(8); this.damp = new Float64Array(8); this.dlen = new Int32Array(4);
    this.tapT = new Float64Array(12); this.tapG = new Float64Array(12); this.x = new Float64Array(8);
  }
  setup(p){
    const fs = this.fs, pr = REV_PROG[p[P.revProg] | 0], size = pr[0];
    let rt = .3 * Math.pow(100, p[P.revTime]); if (pr[4]) rt = Math.min(rt, 1.6);
    const hi = .1 + .9 * p[P.revHigh];
    for (let i = 0; i < 8; i++){
      const L = Math.min(this.lines[i].length - 4, FDN_MS[i] * size * fs / 1000); this.len[i] = L;
      this.g[i] = Math.pow(10, -3 * L / (rt * fs));
      const r = Math.pow(10, -3 * L / (rt * hi * fs)) / this.g[i];   // treble / bass loop gain
      this.damp[i] = (1 - r) / (1 + r);
    }
    for (let i = 0; i < 4; i++) this.dlen[i] = Math.max(1, Math.min(this.difs[i].length - 1, Math.round(DIF_MS[i] * size * fs / 1000)));
    this.difK = Math.min(.78, (.45 + .3 * p[P.revDiff]) * pr[5]);
    this.preD = Math.max(1, Math.round(p[P.revPre] * p[P.revPre] * .2 * fs));   // 0-200 ms
    for (let i = 0; i < 12; i++){
      let t, g;
      if (pr[4] === 2){ t = (i + 1) * (40 + 400 * p[P.revTime]) / 12; g = .15 + .85 * (i + 1) / 12; }   // reverse: rising taps
      else { t = pr[1] * Math.pow(i + 1, 1.15) * (1 + .18 * Math.sin(i * 2.7)); g = Math.pow(.84, i) * (i & 1 ? .9 : 1); }
      this.tapT[i] = Math.min(this.preN - this.preD - 2, Math.round(t * fs / 1000)); this.tapG[i] = g * .35;
    }
    this.erL = pr[2] * (.3 + 1.1 * p[P.revER]); this.ltL = pr[3] * (1.3 - p[P.revER]);
    this.gate = pr[4]; this.gateT = (.08 + .6 * p[P.revTime]) * fs;
    const bw = 2000 * Math.pow(8, p[P.revLPF]); this.bwK = 1 - Math.exp(-TWO_PI * Math.min(bw, .45 * fs) / fs);
    this.hpK = 1 - Math.exp(-TWO_PI * pr[6] / fs); this.mInc = .7 / fs;
  }
  // mono in, stereo out into o[0], o[1]
  tick(x, o){
    // input conditioning: low cut, band-limit (two poles), pre-delay
    this.hp += (x - this.hp) * this.hpK; x -= this.hp;
    this.bw1 += (x - this.bw1) * this.bwK; this.bw2 += (this.bw1 - this.bw2) * this.bwK; x = this.bw2;
    const pre = this.pre, N = this.preN; pre[this.pw] = x;
    const base = this.pw - this.preD; this.pw = (this.pw + 1) % N;
    let eL = 0, eR = 0;
    for (let i = 0; i < 12; i++){ const v = pre[((base - this.tapT[i]) % N + N) % N] * this.tapG[i]; if (i & 1) eR += v; else eL += v; }
    let d = pre[(base % N + N) % N];
    // gate detector (on the dry input)
    const a = Math.abs(x); this.gEnv = Math.max(a, this.gEnv * .9995);
    if (this.gEnv > .02) this.gHold = this.gateT;
    // series allpass diffusers
    for (let i = 0; i < 4; i++){
      const b = this.difs[i], w = this.dw[i], L = b.length, r = b[(w - this.dlen[i] + L) % L], v = d + this.difK * r;
      b[w] = v; d = r - this.difK * v; this.dw[i] = (w + 1) % L;
    }
    // 8-line FDN
    this.mph += this.mInc; if (this.mph >= 1) this.mph -= 1;
    const m = Math.sin(TWO_PI * this.mph), X = this.x;
    for (let i = 0; i < 8; i++){
      const b = this.lines[i], L = b.length;
      let dl = this.len[i]; if (i === 0) dl += 12 * m; else if (i === 5) dl -= 9 * m;
      const rp = this.lw[i] - dl, i0 = Math.floor(rp), fr = rp - i0, j0 = ((i0 % L) + L) % L, j1 = (j0 + 1) % L;
      const y = b[j0] + (b[j1] - b[j0]) * fr;
      this.lp[i] = y + (this.lp[i] - y) * this.damp[i];
      X[i] = this.lp[i] * this.g[i];
    }
    // Hadamard 8 (fast Walsh-Hadamard, scaled)
    for (let h = 1; h < 8; h <<= 1) for (let i = 0; i < 8; i += h << 1) for (let j = i; j < i + h; j++){ const u = X[j], v = X[j + h]; X[j] = u + v; X[j + h] = u - v; }
    const s = .35355339059327373;
    let lL = 0, lR = 0;
    for (let i = 0; i < 8; i++){
      const b = this.lines[i], L = b.length, v = X[i] * s + d * (i & 1 ? -.5 : .5);
      b[this.lw[i]] = v; this.lw[i] = (this.lw[i] + 1) % L;
      if (i & 1) lR += this.lp[i]; else lL += this.lp[i];
    }
    let gl = 1;
    if (this.gate === 1){ if (this.gHold > 0){ this.gHold--; this.gGain += (1 - this.gGain) * .01; } else this.gGain *= .996; gl = this.gGain; }
    o[0] = (eL * this.erL + lL * .5 * this.ltL) * gl; o[1] = (eR * this.erL + lR * .5 * this.ltL) * gl;
  }
}

/* ---------------- TC 2290-style delay ----------------
   The TC Electronic 2290 (1985): a clean 20 kHz digital delay with modulation (chorus / flange), feedback through high and
   low cut, ping-pong panning and "dynamic delay" that ducks the echoes while you play and lets them bloom in the gaps.
   Delay time glides when changed (no clicks); feedback is soft-limited. */
export class TC2290 {
  constructor(fs){
    this.fs = fs; this.N = Math.ceil(fs * 2.2) + 16; this.bl = new Float64Array(this.N); this.br = new Float64Array(this.N); this.w = 0;
    this.dSm = -1; this.ph = 0; this.hiL = 0; this.hiR = 0; this.loL = 0; this.loR = 0; this.env = 0; this.duck = 1;
  }
  setup(p, bpm){
    const fs = this.fs;
    let ms = p[P.dlySync] === 1 ? 60000 / bpm * DLY_Q[p[P.dlyDiv] | 0] : 1 + 1999 * p[P.dlyTime] * p[P.dlyTime];
    this.dT = clamp(ms, 1, 2000) * fs / 1000; if (this.dSm < 0) this.dSm = this.dT;
    this.fb = p[P.dlyFb]; this.depth = p[P.dlyMod] * p[P.dlyMod] * .006 * fs; this.rate = .05 * Math.pow(200, p[P.dlyRate]) / fs;
    this.hiK = 1 - Math.exp(-TWO_PI * Math.min(1000 * Math.pow(18, p[P.dlyHi]), .45 * fs) / fs);
    this.loK = 1 - Math.exp(-TWO_PI * 20 * Math.pow(40, p[P.dlyLo]) / fs);
    this.duckAmt = p[P.dlyDuck]; this.ping = p[P.dlyPing] === 0;
    this.aK = 1 - Math.exp(-1 / (.005 * fs)); this.rK = 1 - Math.exp(-1 / (.3 * fs));
  }
  read(b, pos){ const N = this.N, i0 = Math.floor(pos), fr = pos - i0, j0 = ((i0 % N) + N) % N, j1 = (j0 + 1) % N; return b[j0] + (b[j1] - b[j0]) * fr; }
  tick(xl, xr, o){
    this.dSm += (this.dT - this.dSm) * .0004;
    this.ph += this.rate; if (this.ph >= 1) this.ph -= 1;
    const mL = this.depth * (1 + Math.sin(TWO_PI * this.ph)), mR = this.depth * (1 + Math.cos(TWO_PI * this.ph));
    let yl = this.read(this.bl, this.w - this.dSm - mL), yr = this.read(this.br, this.w - this.dSm - mR);
    // feedback path: high cut, low cut, soft limit
    this.hiL += (yl - this.hiL) * this.hiK; this.hiR += (yr - this.hiR) * this.hiK;
    this.loL += (this.hiL - this.loL) * this.loK; this.loR += (this.hiR - this.loR) * this.loK;
    const fl = tanh((this.hiL - this.loL) * this.fb), fr = tanh((this.hiR - this.loR) * this.fb);
    if (this.ping){ const m = (xl + xr) * .5; this.bl[this.w] = m + fr; this.br[this.w] = fl; }
    else { this.bl[this.w] = xl + fl; this.br[this.w] = xr + fr; }
    this.w = (this.w + 1) % this.N;
    // dynamic delay: an envelope follower on the input ducks the echoes
    const a = Math.abs(xl) + Math.abs(xr); this.env += (a - this.env) * (a > this.env ? this.aK : this.rK);
    const dg = 1 - this.duckAmt * Math.min(1, this.env * 6); this.duck += (dg - this.duck) * .002;
    o[0] = yl * this.duck; o[1] = yr * this.duck;
  }
}

/* ---------------- the synthesizer and everything around it ---------------- */
export class ProOne {
  constructor(fs, seed = 1){
    this.fs = fs; this.p = defaults(); this.rs = (seed >>> 0) || 1;
    this.seqs = [[], []];            // steps: {n: MIDI note or -1 rest, tie: bool, acc: bool}
    this.held = []; this.latched = []; this.vel = 100; this.wheel = 0; this.bendV = 0;
    // voice
    this.vNote = 60; this.pitch = -1; this.gate = false; this.trig = false; this.legato = false; this.vVel = 100; this.vAcc = false;
    this.pa = this.rnd(); this.pb = this.rnd(); this.lad = [0, 0, 0, 0]; this.fe = 0; this.fst = 0; this.ae = 0; this.ast = 0;
    this.offA = (this.rnd() - .5) * 8; this.offB = (this.rnd() - .5) * 8; this.drA = 0; this.drB = 0;
    this.lfoP = 0; this.lfoPrev = 0; this.ob = 0; this.dc = 0; this.dcx = 0; this.repGate = false;
    // clock, sequencer, arpeggiator
    this.ppq = 0; this.bpm = 120; this.hostSync = false; this.running = false; this.k = 0; this.tickOn = false; this.offAt = -1;
    this.seqPos = -1; this.arpPos = -1; this.arpDir = 1; this.stepGateOff = false; this.clkActive = false; this.lastStepNote = -1;
    // fx and mixer
    this.rev = new Rev7(fs); this.dly = new TC2290(fs); this.ro = [0, 0]; this.dout = [0, 0]; this.dPrev = [0, 0];
    this.sub = 0; this.meter = new Float64Array(5); this.gateLed = false; this.events = [];
    this.coef();
  }
  rnd(){ let x = this.rs; x ^= x << 13; x >>>= 0; x ^= x >>> 17; x ^= x << 5; x >>>= 0; this.rs = x; return x / 4294967296; }
  set(i, v){ this.p[i] = v; }
  ev(o){ if (this.events.length < 256) this.events.push(o); }
  on(id){ return this.p[P[id]] === 0; }

  /* ---------- keys ---------- */
  noteOn(n, vel = 100){
    this.vel = vel;
    const seqSel = this.p[P.seq], rec = seqSel !== 1 && this.p[P.seqRec] === 0;
    if (rec){
      const s = this.seqs[seqSel === 0 ? 0 : 1];
      if (s.length < MAXSTEPS){ s.push({n, tie: false, acc: vel >= 112}); this.ev({rec: seqSel === 0 ? 0 : 1, len: s.length}); }
    }
    const wasEmpty = this.held.length === 0;
    this.held = this.held.filter(x => x !== n); this.held.push(n);
    if (this.patterned()){
      if (this.p[P.latch] === 1 && wasEmpty) this.latched = [];
      if (this.p[P.latch] === 1 && !this.latched.includes(n)) this.latched.push(n);
      if (wasEmpty && !this.running && !this.hostSync && !this.clkActive) this.startClock();
      return;
    }
    this.keyVoice(true);
  }
  noteOff(n){
    this.held = this.held.filter(x => x !== n);
    if (this.patterned()) return;
    this.keyVoice(false);
  }
  allOff(){ this.held = []; this.latched = []; this.gate = false; this.clkActive = false; }
  setWheel(v){ this.wheel = clamp(v, 0, 1); }
  setBend(v){ this.bendV = clamp(v, -1, 1); }
  patterned(){ const s = this.p[P.seq]; return (s !== 1 && this.p[P.seqRec] === 1) || this.p[P.arp] !== 1; }
  pick(){   // key priority
    const h = this.held, pr = this.p[P.prio]; if (!h.length) return -1;
    if (pr === 1) return Math.min(...h); if (pr === 2) return Math.max(...h); return h[h.length - 1];
  }
  keyVoice(isOn){
    const n = this.pick();
    if (n < 0){ this.gate = false; return; }
    const was = this.gate; this.vNote = n; this.vVel = this.vel; this.vAcc = false;
    if (!was || (isOn && this.p[P.retrig] === 0)) this.trig = true;
    this.legato = was; this.gate = true;
    if (this.pitch < 0) this.pitch = n;
  }
  voiceStep(n, acc, legato){
    this.vNote = n; this.vAcc = acc; this.vVel = acc ? 127 : 100;
    if (!legato || !this.gate || this.p[P.retrig] === 0) this.trig = true;
    this.legato = legato && this.gate; this.gate = true;
    if (this.pitch < 0) this.pitch = n;
  }

  /* ---------- clock ---------- */
  stepQ(){ return CLK_Q[this.p[P.clkDiv] | 0]; }
  tickPpq(k){ const q = this.stepQ(); return k * q + ((k & 1) ? this.p[P.swing] * q : 0); }
  startClock(){ const q = this.stepQ(); this.k = Math.ceil(this.ppq / q - 1e-9); this.ppq = this.k * q; this.clkActive = true; this.seqPos = -1; this.arpPos = -1; this.arpDir = 1;
    if (this.p[P.clock] === 0) this.lfoP = .9999999; }   // the LFO clock steps at once too
  // the host's (or MIDI clock's) position at the start of a block
  setTransport(playing, ppq, bpm){
    if (bpm > 0) this.bpm = bpm;
    if (playing){
      if (!this.hostSync || Math.abs(ppq - this.ppq) > 1e-3){ this.ppq = ppq; const q = this.stepQ(); this.k = Math.ceil(ppq / q - 1e-9); if (!this.hostSync){ this.seqPos = -1; this.arpPos = -1; } }
      this.hostSync = true;
    } else if (this.hostSync){ this.hostSync = false; this.gate = this.patterned() ? false : this.gate; }
  }
  run(on){ if (on && !this.running){ this.running = true; this.ppq = 0; this.k = 0; this.seqPos = -1; this.arpPos = -1; } else if (!on && this.running){ this.running = false; if (this.patterned()) this.gate = false; } }
  // one step of the sequencer or arpeggiator
  step(){
    const seqSel = this.p[P.seq];
    const keys = this.held.length ? this.held : (this.p[P.latch] === 1 ? this.latched : []);
    if (seqSel !== 1 && this.p[P.seqRec] === 1){
      const s = this.seqs[seqSel === 0 ? 0 : 1];
      const go = keys.length || this.running || this.hostSync || this.p[P.drone] === 0;
      if (!s.length || !go){ this.gate = false; this.seqPos = -1; return; }
      this.seqPos = (this.seqPos + 1) % s.length;
      const st = s[this.seqPos], prev = s[(this.seqPos + s.length - 1) % s.length];
      this.ev({step: this.seqPos});
      if (st.n < 0){ this.gate = false; this.stepGateOff = false; return; }
      let root = -1; for (const x of s) if (x.n >= 0){ root = x.n; break; }
      const tr = keys.length ? keys[keys.length - 1] - root : 0;
      this.voiceStep(st.n + tr, st.acc, prev.tie && prev.n >= 0 && this.seqPos > 0);
      this.stepGateOff = !st.tie;
      return;
    }
    if (this.p[P.arp] !== 1){
      if (!keys.length){ this.gate = false; this.arpPos = -1; return; }
      const base = keys.slice().sort((a, b) => a - b), oct = this.p[P.arpOct] | 0, list = [];
      for (let o = 0; o < oct; o++) for (const n of base) list.push(n + 12 * o);
      const L = list.length;
      if (this.p[P.arp] === 0 || L < 2){ this.arpPos = (this.arpPos + 1) % L; }
      else {
        if (this.arpPos < 0){ this.arpPos = 0; this.arpDir = 1; }
        else { let nx = this.arpPos + this.arpDir; if (nx >= L){ this.arpDir = -1; nx = L - 2; } else if (nx < 0){ this.arpDir = 1; nx = 1; } this.arpPos = nx; }
      }
      this.arpPos = Math.min(this.arpPos, L - 1);
      this.voiceStep(list[this.arpPos], false, false); this.stepGateOff = true;
      this.ev({arp: this.arpPos});
    }
  }

  /* ---------- per-block coefficients (every SUB samples) ---------- */
  envT(x, lo, hi){ return lo * Math.pow(hi / lo, x); }
  coef(){
    const p = this.p, fs = this.fs, c = this.c || (this.c = {});
    c.fa = Math.exp(-1.466 / (this.envT(p[P.fA], .002, 10) * fs)); c.fd = Math.exp(-3 / (this.envT(p[P.fD], .004, 12) * fs));
    c.fr = Math.exp(-3 / (this.envT(p[P.fR], .004, 12) * fs));
    c.aa = Math.exp(-1.466 / (this.envT(p[P.aA], .002, 10) * fs)); c.ad = Math.exp(-3 / (this.envT(p[P.aD], .004, 12) * fs));
    c.ar = Math.exp(-3 / (this.envT(p[P.aR], .004, 12) * fs));
    c.glideK = p[P.glide] > .003 ? 1 - Math.exp(-1 / ((.001 + p[P.glide] * p[P.glide] * 2.5) * fs)) : 1;
    c.lfoHz = .08 * Math.pow(375, p[P.lfoRate]);
    const r = p[P.res]; c.k = r < .8 ? 4.1 * r / .8 : 4.1 + (r - .8) * 2.5;
    c.loHz = .1 * Math.pow(2, p[P.bOct] * 1.6 + p[P.bFreq] * 3.2);
    c.vol = p[P.vol] * p[P.vol] * 1.6;
    // drift: slow random walks, a few cents
    this.drA = (this.drA + (this.rnd() - .5) * .08) * .9995; this.drB = (this.drB + (this.rnd() - .5) * .08) * .9995;
    const dr = p[P.drift] * 6; c.dA = this.offA * p[P.drift] + this.drA * dr; c.dB = this.offB * p[P.drift] + this.drB * dr;
    this.rev.setup(p); this.dly.setup(p, this.bpm);
  }
  env(e, st, a, d, s, r, gate){   // CEM3310
    if (!gate && st && st < 4) st = 4;
    if (st === 1){ e = 1.3 - (1.3 - e) * a; if (e >= 1){ e = 1; st = 2; } }
    else if (st === 2) e = s + (e - s) * d;
    else if (st === 4){ e *= r; if (e < 1e-6){ e = 0; st = 0; } }
    this._st = st; return e;
  }

  /* ---------- audio ---------- */
  render(L, R, off, n){
    const p = this.p, fs = this.fs, fos = fs * 2, meter = this.meter;
    const amtFE = p[P.feAmt] * p[P.feAmt], amtOB = p[P.obAmt] * p[P.obAmt], amtLFO = p[P.lfoAmt] * p[P.lfoAmt];
    for (let i = off; i < off + n; i++){
      if (this.sub === 0) this.coef();
      this.sub = (this.sub + 1) % SUB;
      const c = this.c;
      // ---- LFO (also the clock) ----
      const lfoWas = this.lfoP; this.lfoP += c.lfoHz / fs; let lfoWrap = false; if (this.lfoP >= 1){ this.lfoP -= 1; lfoWrap = true; }
      const ph = this.lfoP, sh = (p[P.lfoSaw] === 0) + (p[P.lfoTri] === 0) + (p[P.lfoSq] === 0);
      const lfo = sh ? ((p[P.lfoSaw] === 0 ? 2 * ph - 1 : 0) + (p[P.lfoTri] === 0 ? 1 - 4 * Math.abs(ph - .5) : 0) + (p[P.lfoSq] === 0 ? (ph < .5 ? 1 : -1) : 0)) / sh : 0;
      // ---- clock: sequencer / arpeggiator ----
      if (this.patterned()){
        if (p[P.clock] === 0){
          if (lfoWrap) this.step();
          if (this.stepGateOff && lfoWas < p[P.gateLen] && this.lfoP >= p[P.gateLen]){ this.gate = false; this.stepGateOff = false; }
        } else {
          const active = this.hostSync || this.running || this.clkActive;
          if (active){
            while (this.ppq >= this.tickPpq(this.k) - 1e-9){ this.offAt = this.tickPpq(this.k) + p[P.gateLen] * this.stepQ(); this.k++; this.step(); }
            if (this.stepGateOff && this.ppq >= this.offAt){ this.gate = false; this.stepGateOff = false; }
          }
        }
        if (this.clkActive && !this.held.length && !(p[P.latch] === 1 && this.latched.length) && !this.gate) this.clkActive = false;
      } else if (this.stepGateOff){ this.stepGateOff = false; this.keyVoice(false); }
      this.ppq += this.bpm / 60 / fs;
      // ---- repeat: the LFO re-gates the envelopes while a key is held ----
      let egGate = this.gate, trig = this.trig; this.trig = false;
      if (p[P.repeat] === 0 && this.gate){ egGate = this.lfoP < .5; if (lfoWrap) trig = true; }
      if (trig){ this.fst = 1; this.ast = 1; }
      this.gateLed = egGate;
      // ---- envelopes ----
      this.fe = this.env(this.fe, this.fst, c.fa, c.fd, p[P.fS], c.fr, egGate); this.fst = this._st;
      this.ae = this.env(this.ae, this.ast, c.aa, c.ad, p[P.aS], c.ar, egGate); this.ast = this._st;
      // ---- pitch CV with glide ----
      if (this.pitch < 0){ L[i] = R[i] = 0; continue; }
      const gk = (p[P.glAuto] === 0 && !this.legato) ? 1 : c.glideK;
      this.pitch += (this.vNote - this.pitch) * gk;
      const kb = (this.pitch - 60) / 12 + this.bendV * p[P.bendRng] / 12 + (p[P.tune] - .5) * 2 / 12;
      // ---- modulation buses ----
      const wh = this.wheel;
      let bW = 0, bD = 0;
      const sFE = amtFE * this.fe, sOB = amtOB * this.ob, sLF = amtLFO * lfo;
      if (p[P.feWh] === 0) bW += sFE; else bD += sFE;
      if (p[P.obWh] === 0) bW += sOB; else bD += sOB;
      if (p[P.lfoWh] === 0) bW += sLF; else bD += sLF;
      bW *= wh;
      const dst = s => s === 0 ? bW : s === 2 ? bD : 0;
      const mAF = dst(p[P.toAF]) * 4, mAPW = dst(p[P.toAPW]) * .48, mBF = dst(p[P.toBF]) * 4, mBPW = dst(p[P.toBPW]) * .48, mFil = dst(p[P.toFil]) * 6;
      // ---- oscillator frequencies (octaves re C4) ----
      const lo = p[P.bLo] === 0;
      const eA = Math.log2(261.6256) + kb + (p[P.aOct] - 2) + (p[P.aFreq] - .5) * 14 / 12 + c.dA / 1200 + mAF;
      const kbB = p[P.bKbd] === 0 ? kb : (p[P.tune] - .5) * 2 / 12;
      const eB = lo ? Math.log2(c.loHz) + (p[P.bKbd] === 0 ? kb : 0) + mBF : Math.log2(261.6256) + kbB + (p[P.bOct] - 2) + (p[P.bFreq] - .5) * 14 / 12 + c.dB / 1200 + mBF;
      const dA = Math.min(.45, Math.exp(eA * LN2) / fos), dB = Math.min(.45, Math.exp(eB * LN2) / fos);
      const pwA = clamp(p[P.aPW] * .96 + .02 + mAPW, .02, .98), pwB = clamp(p[P.bPW] * .96 + .02 + mBPW, .02, .98);
      const aSaw = p[P.aSaw] === 0, aPul = p[P.aPul] === 0, bSaw = p[P.bSaw] === 0, bTri = p[P.bTri] === 0, bPul = p[P.bPul] === 0;
      const nb = (bSaw ? 1 : 0) + (bTri ? 1 : 0) + (bPul ? 1 : 0);
      // ---- filter cutoff (octaves above 16.35 Hz) ----
      const vel = this.vVel / 127;
      const fO = p[P.cut] * 10.3 + p[P.fenv] * 8 * this.fe + p[P.fkbd] * ((this.pitch - 60) / 12) + mFil
        + p[P.velFil] * (vel - .75) * 3 + (this.vAcc ? p[P.accAmt] * 1.5 * this.fe : 0);
      const fc = Math.min(.23 * fos, 16.35 * Math.exp(fO * LN2)), g = 1 - Math.exp(-TWO_PI * fc / fos), k = c.k;
      let out = 0;
      for (let s = 0; s < 2; s++){
        // OSC B (CEM3340) — runs in LO FREQ too, as the modulation source
        let pB = this.pb + dB, wrap = false; if (pB >= 1){ pB -= 1; wrap = true; } this.pb = pB;
        let oB = 0;
        if (bSaw) oB += 2 * pB - 1 - blep(pB, dB);
        if (bTri) oB += 1 - 4 * Math.abs(pB - .5);
        if (bPul) oB += (pB < pwB ? 1 : -1) + blep(pB, dB) - blep((pB - pwB + 1) % 1, dB);
        this.ob = nb ? oB / nb : 0;
        // OSC A, its core reset by B's when SYNC is on
        let pA = this.pa + dA;
        if (p[P.sync] === 0 && wrap && !lo) pA = pB / dB * dA; else if (pA >= 1) pA -= 1;
        this.pa = pA;
        let oA = 0;
        if (aSaw) oA += 2 * pA - 1 - blep(pA, dA);
        if (aPul) oA += (pA < pwA ? 1 : -1) + blep(pA, dA) - blep((pA - pwA + 1) % 1, dA);
        // MIXER (noise is the 2N5089 junction: white) into the CEM3320
        const x = p[P.mixA] * .6 * oA + (lo ? 0 : p[P.mixB] * .6 * oB) + p[P.mixN] * .5 * (this.rnd() * 2 - 1);
        const l = this.lad, u = tanh(x * (1 + .25 * k) - k * l[3]);
        const t0 = tanh(l[0]), t1 = tanh(l[1]), t2 = tanh(l[2]);
        l[0] += g * (u - t0); l[1] += g * (t0 - t1); l[2] += g * (t1 - t2); l[3] += g * (t2 - tanh(l[3]));
        out += l[3] * .5;
      }
      if (!(Math.abs(out) < 50)){ out = 0; this.lad.fill(0); }
      // ---- VCA, output coupling ----
      let amp = p[P.drone] === 0 ? 1 : this.ae;
      amp *= 1 - p[P.velAmp] * (1 - vel); if (this.vAcc) amp *= 1 + p[P.accAmt] * .35;
      let y = tanh(out * 1.6 * amp) * .5 * c.vol;
      this.dc += (y - this.dc) * (TWO_PI * 6 / fs); y -= this.dc;
      // ---- FX mixer: synth channel, TC 2290 and REV7 sends, returns, master ----
      const syn = p[P.synMute] === 1 ? 0 : y;
      const pan = p[P.synPan] * Math.PI / 2, gL = Math.cos(pan) * Math.SQRT2, gR = Math.sin(pan) * Math.SQRT2;
      const dIn = syn * p[P.synDly];
      this.dly.tick(dIn * gL, dIn * gR, this.dout);
      const rIn = syn * p[P.synRev] + (this.dout[0] + this.dout[1]) * .5 * p[P.dlyRev];
      this.rev.tick(rIn, this.ro);
      const rv = p[P.revMute] === 1 ? 0 : p[P.revRet], dv = p[P.dlyMute] === 1 ? 0 : p[P.dlyRet], mg = 2 * p[P.master] * p[P.master];
      const oL = (syn * p[P.synLvl] * gL + this.ro[0] * rv + this.dout[0] * dv) * mg;
      const oR = (syn * p[P.synLvl] * gR + this.ro[1] * rv + this.dout[1] * dv) * mg;
      L[i] = oL; R[i] = oR;
      const a0 = Math.abs(syn), a1 = Math.abs(this.ro[0]) + Math.abs(this.ro[1]), a2 = Math.abs(this.dout[0]) + Math.abs(this.dout[1]);
      if (a0 > meter[0]) meter[0] = a0; if (a1 * .5 > meter[1]) meter[1] = a1 * .5; if (a2 * .5 > meter[2]) meter[2] = a2 * .5;
      if (Math.abs(oL) > meter[3]) meter[3] = Math.abs(oL); if (Math.abs(oR) > meter[4]) meter[4] = Math.abs(oR);
    }
  }
}
