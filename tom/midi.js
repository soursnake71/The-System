/* Standard MIDI File read/write (format 0 and 1, any PPQ, tempo maps) and SysEx data dump packing. */
const SMF = (() => {
  function readVar(d, p){ let v = 0, b; do { b = d[p.i++]; v = (v << 7) | (b & 127); } while (b & 128 && p.i < d.length); return v; }
  // -> {ppq, format, tempos:[{t, bpm}], sigs:[{t, n, d}], tracks:[{name, notes:[{t, d, n, v, ch}]}]}
  function read(buf){
    const d = new Uint8Array(buf), p = {i:0}, str = n => { let s = ''; for (let k = 0; k < n; k++) s += String.fromCharCode(d[p.i++]); return s; };
    const u32 = () => (d[p.i++] << 24 | d[p.i++] << 16 | d[p.i++] << 8 | d[p.i++]) >>> 0, u16 = () => d[p.i++] << 8 | d[p.i++];
    let id = str(4);
    if (id === 'RIFF'){ p.i = 20; id = str(4); }                 // RMID wrapper
    if (id !== 'MThd') throw new Error('Not a MIDI file');
    const hl = u32(), fmt = u16(), nt = u16(), div = u16(); p.i += hl - 6;
    if (div & 0x8000) throw new Error('SMPTE-timed MIDI files are not supported');
    if (!div) throw new Error('Broken MIDI file (0 ticks per quarter)');
    const out = {ppq:div, format:fmt, tempos:[], sigs:[], tracks:[]};
    for (let t = 0; t < nt && p.i < d.length; t++){
      const tid = str(4), len = u32(), end = Math.min(d.length, p.i + len);
      if (tid !== 'MTrk'){ p.i = end; continue; }
      const tr = {name:'', notes:[]}, open = new Map(); let tick = 0, run = 0;
      while (p.i < end){
        tick += readVar(d, p);
        let st = d[p.i];
        if (st & 128) p.i++; else st = run;
        if (st === 0xFF){ const ty = d[p.i++], l = readVar(d, p), s0 = p.i;
          if (ty === 0x03 && !tr.name) tr.name = str(l);
          else if (ty === 0x51 && l === 3) { const us = d[s0] << 16 | d[s0 + 1] << 8 | d[s0 + 2]; if (us > 0) out.tempos.push({t:tick, bpm:60e6 / us}); }
          else if (ty === 0x58 && l >= 2) { if (d[s0] > 0 && d[s0 + 1] <= 6) out.sigs.push({t:tick, n:d[s0], d:1 << d[s0 + 1]}); }
          p.i = s0 + l; continue; }
        if (st === 0xF0 || st === 0xF7){ p.i += readVar(d, p); continue; }
        run = st; const hi = st & 0xF0, ch = st & 15;
        if (hi === 0x80 || hi === 0x90){ const n = d[p.i++], v = d[p.i++], k = ch * 128 + n;
          if (hi === 0x90 && v > 0){ if (!open.has(k)) open.set(k, []); open.get(k).push({t:tick, n, v, ch}); }
          else { const a = open.get(k); if (a && a.length){ const o = a.shift(); o.d = Math.max(1, tick - o.t); tr.notes.push(o); } } }
        else if (hi === 0xC0 || hi === 0xD0) p.i += 1; else p.i += 2;
      }
      for (const a of open.values()) for (const o of a){ o.d = Math.max(1, tick - o.t); tr.notes.push(o); }
      tr.notes.sort((a, b) => a.t - b.t); out.tracks.push(tr); p.i = end;
    }
    out.tempos.sort((a, b) => a.t - b.t); out.sigs.sort((a, b) => a.t - b.t);
    return out;
  }
  const vlq = v => { v = Math.max(0, Math.round(v)); const b = [v & 127]; while ((v >>= 7)) b.unshift((v & 127) | 128); return b; };
  const chunk = (id, bytes) => [...id].map(c => c.charCodeAt(0)).concat([bytes.length >>> 24 & 255, bytes.length >> 16 & 255, bytes.length >> 8 & 255, bytes.length & 255], bytes);
  const text = (ty, s) => { const b = [...(s || '')].map(c => c.charCodeAt(0) & 127); return [0xFF, ty, ...vlq(b.length), ...b]; };
  /* opts: {ppq, format 0|1, title, tempos:[{t, bpm}], sigs:[{t, n, d}], tracks:[{name, ch, notes:[{t, d, n, v}]}]}  (t, d in ppq ticks) */
  function write(o){
    const ppq = o.ppq || 96, meta = [];
    meta.push({t:0, k:0, b:text(3, o.title || 'TOM')});
    for (const s of (o.sigs && o.sigs.length ? o.sigs : [{t:0, n:4, d:4}])) meta.push({t:s.t, k:1, b:[0xFF, 0x58, 4, s.n, Math.round(Math.log2(s.d)), 24, 8]});
    for (const tm of (o.tempos && o.tempos.length ? o.tempos : [{t:0, bpm:120}])){ const us = Math.round(60e6 / tm.bpm); meta.push({t:tm.t, k:1, b:[0xFF, 0x51, 3, us >> 16 & 255, us >> 8 & 255, us & 255]}); }
    const evs = tr => { const e = [];
      for (const n of tr.notes){ e.push({t:n.t, k:3, b:[0x90 | tr.ch, n.n & 127, Math.max(1, Math.min(127, n.v | 0))]}); e.push({t:n.t + Math.max(1, n.d), k:2, b:[0x80 | tr.ch, n.n & 127, 0]}); }
      return e; };
    const ser = list => { list.sort((a, b) => a.t - b.t || a.k - b.k); const bytes = []; let last = 0;
      for (const e of list){ bytes.push(...vlq(e.t - last), ...e.b); last = e.t; } bytes.push(0, 0xFF, 0x2F, 0); return bytes; };
    let out;
    if (o.format === 0){
      const all = meta.slice(); for (const tr of o.tracks) for (const e of evs(tr)) all.push(e);
      out = chunk('MThd', [0, 0, 0, 1, ppq >> 8, ppq & 255]).concat(chunk('MTrk', ser(all)));
    } else {
      out = chunk('MThd', [0, 1, 0, o.tracks.length + 1, ppq >> 8, ppq & 255]).concat(chunk('MTrk', ser(meta)));
      for (const tr of o.tracks) out = out.concat(chunk('MTrk', ser([{t:0, k:0, b:text(3, tr.name)}].concat(evs(tr)))));
    }
    return new Uint8Array(out);
  }
  // SysEx: F0 01 (Sequential) 7D (TOM web) 01 <7-bit packed UTF-8 JSON> F7
  function sysexPack(obj){
    const raw = new TextEncoder().encode(JSON.stringify(obj)), out = [0xF0, 0x01, 0x7D, 0x01];
    for (let i = 0; i < raw.length; i += 7){ let hi = 0; const g = raw.subarray(i, i + 7); g.forEach((b, k) => { if (b & 128) hi |= 1 << k; }); out.push(hi, ...[...g].map(b => b & 127)); }
    out.push(0xF7); return new Uint8Array(out);
  }
  function sysexUnpack(d){
    if (d[0] !== 0xF0 || d[1] !== 0x01 || d[2] !== 0x7D || d[3] !== 0x01) return null;
    const raw = []; let i = 4;
    while (i < d.length && d[i] !== 0xF7){ const hi = d[i++]; for (let k = 0; k < 7 && i < d.length && d[i] !== 0xF7; k++) raw.push(d[i++] | (hi >> k & 1) << 7); }
    try { return JSON.parse(new TextDecoder().decode(new Uint8Array(raw))); } catch(e){ return null; }
  }
  return {read, write, sysexPack, sysexUnpack};
})();
