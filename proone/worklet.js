// The Pro-One engine in an AudioWorklet. Messages in: {t:'p', i, v} parameter, {t:'all', v} every parameter,
// {t:'on', n, vel}, {t:'off', n}, {t:'panic'}, {t:'wheel', v}, {t:'bend', v}, {t:'run', on}, {t:'seq', seqs},
// {t:'host', playing, ppq, bpm} (MIDI clock start / stop / song position), {t:'tempo', bpm}, {t:'nudge', ppq}.
// Out (about 30 times a second): {t:'st', led, step, arp, meter[5], rec?:seqs, running}.
import { ProOne, P } from './engine.js';

class ProOneProc extends AudioWorkletProcessor {
  constructor(){
    super();
    this.e = new ProOne(sampleRate, (Math.random() * 4294967295) >>> 0);
    this.L = new Float64Array(128); this.R = new Float64Array(128); this.n = 0; this.step = -1; this.arp = -1;
    this.port.onmessage = ev => {
      const d = ev.data, e = this.e;
      switch (d.t){
        case 'p': e.p[d.i] = d.v; if (d.i === P.bpm && !e.hostSync) e.bpm = d.v; break;
        case 'all': e.p.set(d.v); if (!e.hostSync) e.bpm = e.p[P.bpm]; break;
        case 'on': e.noteOn(d.n, d.vel); break;
        case 'off': e.noteOff(d.n); break;
        case 'panic': e.allOff(); break;
        case 'wheel': e.setWheel(d.v); break;
        case 'bend': e.setBend(d.v); break;
        case 'run': e.run(d.on); break;
        case 'seq': e.seqs = d.seqs.map(s => s.map(x => ({n: x.n, tie: !!x.tie, acc: !!x.acc}))); e.seqPos = -1; break;
        case 'host': e.setTransport(d.playing, d.ppq, d.bpm); break;
        case 'tempo': e.bpm = d.bpm; break;
        case 'nudge': if (e.hostSync) e.ppq = d.ppq; break;
      }
    };
  }
  process(_, outs){
    const o = outs[0], L = o[0], R = o[1] || o[0], N = L.length, e = this.e;
    if (this.L.length < N){ this.L = new Float64Array(N); this.R = new Float64Array(N); }
    e.render(this.L, this.R, 0, N);
    for (let i = 0; i < N; i++){ L[i] = this.L[i]; R[i] = this.R[i]; }
    let rec = false;
    for (const x of e.events){ if ('step' in x) this.step = x.step; else if ('arp' in x) this.arp = x.arp; else if ('rec' in x) rec = true; }
    e.events.length = 0;
    if ((this.n += N) >= sampleRate / 30 || rec){
      this.n = 0;
      const m = Array.from(e.meter); e.meter.fill(0);
      const msg = {t: 'st', led: e.gateLed, step: e.patterned() && (e.seqPos >= 0) ? e.seqPos : -1, arp: this.arp, meter: m, running: e.running || e.hostSync, ppq: e.ppq};
      if (rec) msg.rec = e.seqs.map(s => s.map(x => ({...x})));
      this.port.postMessage(msg);
    }
    return true;
  }
}
registerProcessor('proone', ProOneProc);
