/* The S20: the machine runs here, inside the AudioWorklet. s20.wasm (the C++ core, s20/core) is instantiated in this
   scope and driven block by block: s20_process per 128 frames with the line input, key / knob / MIDI / disk events from
   the page applied between blocks, and the panel state (display, LEDs) posted back whenever its serial changes. */
'use strict';

const BLOCK = 128;
const IMG_MAX = 1638400;   // a 2HD image

class S20Processor extends AudioWorkletProcessor {
  constructor(){
    super();
    this.ex = null; this.m = 0; this.module = null;
    this.serial = -1; this.lastPost = 0; this.dirtyCheck = 0;
    this.port.onmessage = e => this.onMessage(e.data);
  }

  /* ---------- wasm plumbing ---------- */
  instantiate(module){
    // the core is freestanding; give any import it might still ask for a harmless stand-in
    const imports = {};
    for (const im of WebAssembly.Module.imports(module)){
      const ns = imports[im.module] || (imports[im.module] = {});
      if (im.kind === 'function') ns[im.name] = typeof Math[im.name] === 'function' ? Math[im.name] : () => 0;
      else if (im.kind === 'memory') ns[im.name] = new WebAssembly.Memory({initial:256});
      else if (im.kind === 'table') ns[im.name] = new WebAssembly.Table({initial:16, element:'anyfunc'});
      else if (im.kind === 'global') ns[im.name] = new WebAssembly.Global({value:'i32', mutable:true}, 0);
    }
    const inst = new WebAssembly.Instance(module, imports);
    this.ex = inst.exports;
    this.mem = this.ex.memory || Object.values(imports).map(n => Object.values(n).find(v => v instanceof WebAssembly.Memory)).find(Boolean);
  }
  // linear memory past everything the core has taken: only used when the core has no s20_wasm_buffer export
  grow(bytes){
    const have = this.mem.buffer.byteLength;
    this.mem.grow(Math.ceil(bytes / 65536));
    return have;
  }
  u8(){ return new Uint8Array(this.mem.buffer); }
  f32(p, n){ return new Float32Array(this.mem.buffer, p, n); }

  boot(o){
    // a fresh instance each time the machine is (re)built: SIMM changes need a different arena size
    let disk = null;
    if (this.ex && this.m && this.ex.s20_disk_present(this.m)) disk = {image:this.diskImage(), wp:this.wp};
    this.instantiate(this.module);
    const ex = this.ex;
    this.simm = o.simm | 0;
    const need = Number(ex.s20_memory_needed(this.simm));
    // one arena (s20_wasm_arena is called once): the machine first, then our own small I/O buffers in its tail
    const IO = BLOCK * 4 * 4 + 16 + 1024 + 16;
    const total = need + 16 + IO;
    let arena = typeof ex.s20_wasm_arena === 'function' ? ex.s20_wasm_arena(total) >>> 0 : 0;
    if (!arena) arena = this.grow(total);
    const base = (arena + 15) & ~15;
    this.m = ex.s20_create(base, need, this.simm, sampleRate) >>> 0;
    if (!this.m) throw new Error('s20_create failed');
    let io = (base + need + 15) & ~15;
    const take = n => { const p = io; io += (n + 15) & ~15; return p; };
    this.inL = take(BLOCK * 4); this.inR = take(BLOCK * 4); this.outL = take(BLOCK * 4); this.outR = take(BLOCK * 4);
    this.panelP = take(16); this.midiP = take(1024); this.lenP = take(8);
    this.xfer = 0; this.xferSize = 0;
    ex.s20_set_fast_disk(this.m, o.fast ? 1 : 0);
    if (o.knobs) o.knobs.forEach((v, i) => ex.s20_knob(this.m, i, v));
    if (o.disk) disk = o.disk;
    if (disk) this.insert(disk.image, disk.wp);
    this.serial = -1;
    if (o.power){
      ex.s20_power(this.m, 1);
      if (o.snapshot) this.port.postMessage({type:'restored', ok:this.loadSnap(o.snapshot) === 0});
    }
  }
  // a scratch buffer for disk images, snapshots and samples (the core's s20_wasm_buffer when it has one)
  buffer(bytes){
    if (bytes > this.xferSize){
      const ex = this.ex;
      this.xfer = typeof ex.s20_wasm_buffer === 'function' ? ex.s20_wasm_buffer(bytes) >>> 0 : this.grow(bytes);
      if (!this.xfer) throw new Error('out of memory');
      this.xferSize = bytes;
    }
    return this.xfer;
  }
  insert(image, wp){
    const b = new Uint8Array(image);
    const p = this.buffer(Math.max(b.length, 16));
    this.u8().set(b, p);
    this.wp = !!wp;
    return this.ex.s20_disk_insert(this.m, p, b.length, wp ? 1 : 0);
  }
  diskImage(){
    const p = this.ex.s20_disk_image(this.m, this.lenP) >>> 0;
    const len = new Uint32Array(this.mem.buffer, this.lenP, 1)[0];
    if (!p || !len) return null;
    return this.u8().slice(p, p + Math.min(len, IMG_MAX * 2)).buffer;
  }
  saveSnap(){
    const n = Number(this.ex.s20_snapshot_size(this.m));
    if (!n) return null;
    const p = this.buffer(n);
    const got = Number(this.ex.s20_snapshot_save(this.m, p, n));
    return got ? this.u8().slice(p, p + got).buffer : null;
  }
  loadSnap(data){
    const b = new Uint8Array(data), p = this.buffer(b.length);
    this.u8().set(b, p);
    return this.ex.s20_snapshot_load(this.m, p, b.length);
  }
  putSample(o){
    const n = o.left.length, bytes = n * 4;
    const base = this.buffer(bytes * (o.right ? 2 : 1) + 64);
    this.f32(base, n).set(o.left);
    let pr = 0;
    if (o.right){ pr = base + bytes; this.f32(pr, n).set(o.right); }
    const pn = base + bytes * (o.right ? 2 : 1);
    const name = String(o.name || 'SAMPLE').slice(0, 12), u = this.u8();
    for (let i = 0; i < name.length; i++) u[pn + i] = name.charCodeAt(i) & 0x7f;
    u[pn + name.length] = 0;
    return this.ex.s20_disk_put_sample(this.m, base, pr, n, o.rate, pn);
  }

  onMessage(d){
    try {
      if (d.type === 'init'){ this.module = d.module || new WebAssembly.Module(d.bytes); this.boot(d); this.port.postMessage({type:'ready'}); return; }
      if (!this.ex) return;
      const ex = this.ex, m = this.m;
      switch (d.type){
        case 'key': ex.s20_key(m, d.k, d.d ? 1 : 0); break;
        case 'knob': ex.s20_knob(m, d.k, d.v); break;
        case 'midi': {
          const b = d.bytes, p = this.midiP;
          for (let o = 0; o < b.length; o += 1024){ const c = b.subarray(o, o + 1024); this.u8().set(c, p); ex.s20_midi_in(m, p, c.length); }
          break;
        }
        case 'power': ex.s20_power(m, d.on ? 1 : 0);
          if (d.on && d.snapshot) this.port.postMessage({type:'restored', ok:this.loadSnap(d.snapshot) === 0});
          break;
        case 'simm': this.boot(d); break;
        case 'fast': ex.s20_set_fast_disk(m, d.on ? 1 : 0); break;
        case 'insert': this.reply(d, this.insert(d.image, d.wp)); break;
        case 'eject': {
          const img = ex.s20_disk_present(m) ? this.diskImage() : null;
          ex.s20_disk_eject(m);
          this.reply(d, img, img ? [img] : []);
          break;
        }
        case 'image': { const img = ex.s20_disk_present(m) ? this.diskImage() : null; this.reply(d, img, img ? [img] : []); break; }
        case 'put': this.reply(d, this.putSample(d)); this.checkDirty(); break;
        case 'snapshot': { const s = this.saveSnap(); this.reply(d, s, s ? [s] : []); break; }
        case 'restore': this.reply(d, this.loadSnap(d.data)); break;
      }
    } catch (err){
      this.port.postMessage({type:'error', message:String(err && err.message || err)});
      if (d && d.id) this.reply(d, null);
    }
  }
  reply(d, result, transfer){ if (d.id) this.port.postMessage({type:'reply', id:d.id, result}, transfer || []); }

  checkDirty(){
    const ex = this.ex;
    if (ex.s20_disk_dirty(this.m)){
      const img = this.diskImage();
      if (img) this.port.postMessage({type:'disk', image:img}, [img]);
    }
  }

  process(inputs, outputs){
    const out = outputs[0];
    if (!this.ex){ return true; }
    const ex = this.ex, m = this.m, n = out[0].length;
    const inp = inputs[0] || [];
    let pl = 0, pr = 0;
    if (inp.length){
      this.f32(this.inL, n).set(inp[0]); pl = this.inL;
      if (inp.length > 1){ this.f32(this.inR, n).set(inp[1]); pr = this.inR; }
    }
    ex.s20_process(m, pl, pr, this.outL, this.outR, n);
    out[0].set(this.f32(this.outL, n));
    if (out[1]) out[1].set(this.f32(this.outR, n));

    // MIDI out
    const k = ex.s20_midi_out(m, this.midiP, 1024);
    if (k > 0) this.port.postMessage({type:'midi', bytes:this.u8().slice(this.midiP, this.midiP + k)});

    // panel: the core applies blinking itself; post when it changed (at most ~120 times a second)
    ex.s20_panel(m, this.panelP);
    const pv = new DataView(this.mem.buffer, this.panelP, 12);
    const serial = pv.getUint32(8, true);
    if (serial !== this.serial && currentTime - this.lastPost > 0.008){
      this.serial = serial; this.lastPost = currentTime;
      this.port.postMessage({type:'panel', d:[pv.getUint8(0), pv.getUint8(1), pv.getUint8(2), pv.getUint8(3)], l:pv.getUint32(4, true), s:serial});
    }
    // the drive wrote to the disk: hand the image to the page so the disk box keeps it
    if ((this.dirtyCheck += n) >= sampleRate / 4){ this.dirtyCheck = 0; this.checkDirty(); }
    return true;
  }
}
registerProcessor('s20', S20Processor);
