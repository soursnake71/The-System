// Omega DSS-1 audio: the emulated machine (dss1.wasm) runs inside an AudioWorklet and talks to the page by messages.
class DSS1Processor extends AudioWorkletProcessor {
  constructor() { super(); this.x = null; this.tick = 0; this.port.onmessage = e => this.msg(e.data); }
  async msg(m) {
    if (m.t === 'wasm') {
      try {
        const mod = await WebAssembly.compile(m.bytes), imports = {};
        for (const im of WebAssembly.Module.imports(mod)) (imports[im.module] ??= {})[im.name] = im.kind === 'function' ? () => 0 : undefined;
        const x = this.x = (await WebAssembly.instantiate(mod, imports)).exports;
        if (x._initialize) x._initialize(); else if (x.__wasm_call_ctors) x.__wasm_call_ctors();
        x.ds_init(sampleRate);
        this.rackUnits = []; for (let i = 0; i < x.ds_rack_units(); i++) this.rackUnits.push(this.str(x.ds_rack_unit_name(i), 120));
        if (m.roms) this.loadRoms(m.roms);
        if (m.snap) { this.put(m.snap); x.ds_load(m.snap.byteLength); }
        this.port.postMessage({ t: 'ready', rackUnits: this.rackUnits, version: this.str(x.ds_version(), 20), rate: sampleRate });
      } catch (e) { this.x = null; this.port.postMessage({ t: 'error', msg: String(e && e.message || e) }); }
      return;
    }
    if (this.x) this.handle(m);
  }
  put(buf) { const b = new Uint8Array(buf); new Uint8Array(this.x.memory.buffer, this.x.ds_scratch(), b.length).set(b); return b.length; }
  get(n) { return new Uint8Array(this.x.memory.buffer, this.x.ds_scratch(), n).slice(); }
  str(p, n) { const m = new Uint8Array(this.x.memory.buffer); let s = ''; for (let i = 0; i < n && m[p + i]; i++) s += String.fromCharCode(m[p + i]); return s; }
  loadRoms(roms) { this.put(roms); this.x.ds_load_roms(); }
  handle(m) {
    const x = this.x;
    switch (m.t) {
      case 'roms': this.loadRoms(m.roms); this.port.postMessage({ t: 'version', version: this.str(x.ds_version(), 20) }); break;
      case 'reset': x.ds_reset(); break;
      case 'panel': x.ds_panel(m.k, m.d); break;
      case 'key': x.ds_key(m.k, m.v | 0, m.d); break;
      case 'analog': x.ds_analog(m.ch, m.v); break;
      case 'pedal': x.ds_pedal(m.damper | 0, m.up | 0); break;
      case 'midi': this.put(m.bytes); x.ds_midi_in(m.bytes.length); break;
      case 'sysex': { const n = this.put(m.bytes); x.ds_sysex_send(n); break; }
      case 'request': x.ds_request(m.fn, m.arg ?? -1); break;
      case 'requestPcm': x.ds_request_pcm(m.a, m.b); break;
      case 'param': x.ds_set_param(m.n, m.v); break;
      case 'readProgram': x.ds_request_program(); break;
      case 'random': x.ds_random_sound(m.seed, m.nms || 16); break;
      case 'randomFx': x.ds_random_fx(m.seed); this.describeAll(); break;
      case 'channel': x.ds_set_channel(m.ch); break;
      case 'progChange': x.ds_program_change(m.n); break;
      case 'loadSystem': x.ds_load_system(m.letter); break;
      case 'names': x.ds_request_names(); break;
      case 'disk': { const n = this.put(m.bytes); const ok = x.ds_disk_insert(n); this.port.postMessage({ t: 'diskIn', ok, name: m.name }); this.list(); break; }
      case 'blank': x.ds_disk_blank(); this.port.postMessage({ t: 'diskIn', ok: 1, name: 'blank disk' }); this.list(); break;
      case 'eject': x.ds_disk_eject(); this.port.postMessage({ t: 'diskIn', ok: 1, name: '' }); break;
      case 'protect': x.ds_disk_protect(m.on); break;
      case 'diskGet': { const n = x.ds_disk_get(m.hfe ? 1 : 0); this.port.postMessage({ t: 'diskImage', bytes: n > 0 ? this.get(n) : null, hfe: m.hfe, why: m.why }); break; }
      case 'diskList': this.list(); break;
      case 'importSample': { const f = new Float32Array(this.x.memory.buffer, x.ds_scratch(), m.data.length); f.set(m.data); x.ds_import_sample(m.data.length, m.orig, m.fs, m.loop ? 1 : 0, m.loopStart | 0); break; }
      case 'mix': x.ds_mix(m.v, m.w, m.x); break;
      case 'rackType': x.ds_rack_set_type(m.slot, m.type); this.describe(m.slot); break;
      case 'rackParam': x.ds_rack_set_param(m.slot, m.p, m.v); break;
      case 'rackPreset': x.ds_rack_preset(m.slot, m.k); this.describe(m.slot); break;
      case 'rackBypass': x.ds_rack_bypass(m.slot, m.on); break;
      case 'rackParallel': x.ds_rack_parallel(m.slot, m.on); break;
      case 'rackDescribe': this.describeAll(); break;
      case 'seq': x.ds_seq(m.w, m.v); break;
      case 'seqToggle': x.ds_seq_toggle(m.step, m.note, m.len, m.vel); break;
      case 'song': { const b = new Uint8Array(m.list); this.put(b); x.ds_song_set(b.length); break; }
      case 'midiExport': { const n = x.ds_midi_export(m.song ? 1 : 0); this.port.postMessage({ t: 'midiFile', bytes: this.get(n) }); break; }
      case 'midiImport': { const n = this.put(m.bytes); const r = x.ds_midi_import(n); this.port.postMessage({ t: 'midiImported', r }); break; }
      case 'syxCaptured': { const n = x.ds_sysex_captured(); this.port.postMessage({ t: 'syx', bytes: this.get(n) }); break; }
      case 'save': { const n = x.ds_save(); this.port.postMessage({ t: 'saved', bytes: n > 0 ? this.get(n) : null, why: m.why }); break; }
      case 'load': { const n = this.put(m.bytes); this.port.postMessage({ t: 'loaded', ok: x.ds_load(n) }); this.describeAll(); break; }
    }
  }
  list() { const n = this.x.ds_disk_list(); this.port.postMessage({ t: 'diskList', text: this.str(this.x.ds_text(), n), present: this.x.ds_disk_present() }); }
  describe(slot) { const n = this.x.ds_rack_describe(slot); this.port.postMessage({ t: 'rackDescribed', slot, text: this.str(this.x.ds_text(), n), type: this.x.ds_rack_type(slot), flags: this.x.ds_rack_flags(slot) }); }
  describeAll() { for (let i = 0; i < 4; i++) this.describe(i); }
  snapshot() {
    const x = this.x, b = x.memory.buffer;
    const s = { t: 'status', lcd: this.str(x.ds_lcd(), 40), cur: x.ds_lcd_cursor(), leds: x.ds_leds(), cg: Array.from(new Uint8Array(b, x.ds_cgram(), 64)) };
    s.meters = Array.from(new Float32Array(b, x.ds_meters(), 8)); s.out = Array.from(new Float32Array(b, x.ds_out_peaks(), 2));
    s.fx = x.ds_mix_get(8, 4); s.voices = []; for (let v = 0; v < 8; v++) s.voices.push(x.ds_voice_active(v));
    s.disk = x.ds_disk_present(); s.busy = x.ds_busy(); s.sxPending = x.ds_sysex_pending(); s.sxOk = x.ds_sysex_ok(); s.sxErr = x.ds_sysex_err();
    s.progSeq = x.ds_program_seq(); if (s.progSeq !== this.lastProg) { this.lastProg = s.progSeq; s.prog = Array.from(new Uint8Array(b, x.ds_program(), 80)); }
    s.seq = { playing: x.ds_seq_get(0), rec: x.ds_seq_get(1), bpm: x.ds_seq_get(2), pat: x.ds_seq_get(3), steps: x.ds_seq_get(4), song: x.ds_seq_get(5), swing: x.ds_seq_get(6), pos: x.ds_seq_get(7), quant: x.ds_seq_get(8), songPos: x.ds_seq_get(9) };
    const nn = x.ds_seq_notes(); s.notes = Array.from(new Uint8Array(b, x.ds_scratch(), nn * 4));
    const sl = x.ds_song_get(); s.songList = Array.from(new Uint8Array(b, x.ds_scratch(), sl));
    s.mix = []; for (let v = 0; v < 9; v++) { const r = []; for (let w = 0; w < 6; w++) r.push(x.ds_mix_get(v, w)); s.mix.push(r); }
    s.rack = []; for (let i = 0; i < 4; i++) s.rack.push({ type: x.ds_rack_type(i), flags: x.ds_rack_flags(i), peak: x.ds_rack_peak(2 + i) });
    s.loader = [x.ds_loader_busy(), x.ds_loader_result()];
    const ns = x.ds_names_seq(); if (ns !== this.lastNames) { this.lastNames = ns; const pn = x.ds_prog_names(), mn = x.ds_ms_names(); s.progNames = []; for (let i = 0; i < 32; i++) s.progNames.push(this.str(pn + i * 9, 8)); s.msNames = []; for (let i = 0; i < Math.max(0, x.ds_ms_count()); i++) s.msNames.push(this.str(mn + i * 9, 8)); }
    const mo = x.ds_midi_out(); if (mo > 0) s.midiOut = Array.from(new Uint8Array(b, x.ds_scratch(), mo));
    return s;
  }
  process(inputs, outputs) {
    const out = outputs[0], x = this.x;
    if (!x) return true;
    const n = out[0].length, inp = inputs[0] && inputs[0][0];
    if (inp) new Float32Array(x.memory.buffer, x.ds_in(), n).set(inp);
    const t0 = Date.now(); x.ds_process(n, inp ? 1 : 0); this.spent = (this.spent || 0) + Date.now() - t0;
    const b = x.memory.buffer;
    out[0].set(new Float32Array(b, x.ds_out_l(), n));
    if (out[1]) out[1].set(new Float32Array(b, x.ds_out_r(), n));
    if (++this.tick % 6 === 0) { const s = this.snapshot(); s.load = this.spent / (6 * n / sampleRate * 1000); this.spent = 0; this.port.postMessage(s); }
    return true;
  }
}
registerProcessor('dss1', DSS1Processor);
