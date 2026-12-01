// Runs the Taurus 2000 engine (t2k.wasm) on the audio thread.
// The page sends: {wasm: ArrayBuffer} once, then {param:[id, v]}, {on:[note, vel]}, {off:note},
// {bend:semis}, {mod:v}, {panic:true}. It receives {level, gate, activity} about 30 times a second.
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
    if (m.panic) e.allNotesOff();
  }
  process(inputs, outputs) {
    const out = outputs[0];
    if (!this.e || !out.length) return true;
    const n = out[0].length;
    const ptr = this.e.render(n);
    out[0].set(new Float32Array(this.e.memory.buffer, ptr, n));
    if (out.length > 1) out[1].set(new Float32Array(this.e.memory.buffer, ptr + 4096, n));   // right channel
    if (++this.tick % 12 === 0) this.port.postMessage({ level: this.e.level(), gate: this.e.gate(), activity: this.e.activity() });
    return true;
  }
}
registerProcessor('taurus2000', Taurus2000);
