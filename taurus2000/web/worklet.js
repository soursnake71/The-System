// Runs the Taurus 2000 engine (t2k.wasm) on the audio thread, sequencer included.
// The page sends: {wasm: ArrayBuffer} once, then {param:[id, v]}, {params:[...]}, {on:[note, vel]}, {off:note},
// {bend:semis}, {mod:v}, {sustain:0|1}, {pressure:v}, {resetCtl:true}, {velSens:v}, {panic:true},
// and for the sequencer {pattern:{length,res,swing,gate,steps}}, {tempo:bpm}, {seqOpts:{...}},
// {cursor:i}, {transpose:n}, {play:true}, {stop:true}, {rt:status} (MIDI clock / start / stop), {spp:n}.
// It sends back {level, gate, activity, seq:{playing, step, cursor, transpose}} about 30 times a
// second, and {midi:[status, d1, d2, ...], rec:[step, note, flags, ...]} as soon as there are any.
class Taurus2000 extends AudioWorkletProcessor {
  constructor() {
    super();
    this.e = null; this.pending = []; this.tick = 0;
    this.port.onmessage = (ev) => {
      const m = ev.data;
      if (m.wasm) {
        const inst = new WebAssembly.Instance(new WebAssembly.Module(m.wasm), {});
        this.e = inst.exports; this.e.init(sampleRate);
        for (const p of this.pending) this.handle(p);
        this.pending = [];
        return;
      }
      if (!this.e) this.pending.push(m); else this.handle(m);
    };
  }
  handle(m) {
    const e = this.e;
    if (m.param) e.setParam(m.param[0], m.param[1]);
    if (m.params) m.params.forEach((v, i) => e.setParam(i, v));
    if (m.on) e.noteOn(m.on[0], m.on[1]);
    if (m.off != null) e.noteOff(m.off);
    if (m.bend != null) e.pitchBend(m.bend);
    if (m.mod != null) e.modWheel(m.mod);
    if (m.sustain != null) e.sustain(m.sustain ? 1 : 0);
    if (m.pressure != null) e.pressure(m.pressure);
    if (m.resetCtl) e.resetControllers();
    if (m.velSens != null) e.velSens(m.velSens);
    if (m.panic) e.allNotesOff();
    if (m.pattern) {
      const p = m.pattern;
      e.seqPattern(p.length, p.res, p.swing, p.gate);
      p.steps.forEach(([n, f], i) => e.seqStep(i, n, f));
    }
    if (m.tempo != null) e.seqTempo(m.tempo);
    if (m.seqOpts) { const o = m.seqOpts; e.seqOptions(o.sync, o.key ? 1 : 0, o.clock ? 1 : 0, o.notes ? 1 : 0, o.channel, o.rec ? 1 : 0); }
    if (m.cursor != null) e.seqCursor(m.cursor);
    if (m.transpose != null) e.seqTranspose(m.transpose);
    if (m.play) e.seqPlay();
    if (m.stop) e.seqStop();
    if (m.rt != null) e.seqRealtime(m.rt);
    if (m.spp != null) e.seqSongPos(m.spp);
  }
  process(inputs, outputs) {
    const out = outputs[0];
    if (!this.e || !out.length) return true;
    const e = this.e, n = out[0].length;
    const ptr = e.render(n);
    out[0].set(new Float32Array(e.memory.buffer, ptr, n));
    if (out.length > 1) out[1].set(new Float32Array(e.memory.buffer, ptr + 4096, n));   // right channel
    // what the sequencer sent and recorded during this block
    const no = e.seqOutCount(), nr = e.seqRecCount();
    if (no || nr) {
      const msg = {};
      if (no) { const b = new Uint8Array(e.memory.buffer, e.seqOutPtr(), no * 8), a = []; for (let i = 0; i < no; i++) a.push(b[i * 8 + 4], b[i * 8 + 5], b[i * 8 + 6]); msg.midi = a; }
      if (nr) {
        const b = new DataView(e.memory.buffer, e.seqRecPtr(), nr * 8), a = [];
        for (let i = 0; i < nr; i++) a.push(b.getInt32(i * 8, true), b.getUint8(i * 8 + 4), b.getUint8(i * 8 + 5));
        msg.rec = a; msg.cursor = e.seqGetCursor();
      }
      e.seqClear();
      this.port.postMessage(msg);
    }
    if (++this.tick % 12 === 0) this.port.postMessage({ level: e.level(), gate: e.gate(), activity: e.activity(),
      seq: { playing: e.seqPlaying(), step: e.seqPlayStep(), cursor: e.seqGetCursor(), transpose: e.seqGetTranspose() } });
    return true;
  }
}
registerProcessor('taurus2000', Taurus2000);
