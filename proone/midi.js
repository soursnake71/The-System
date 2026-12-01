// MIDI for Omega Pro-One: Standard MIDI File reading and writing, and the ports (Web MIDI in Chrome, or the
// AndroidMidi bridge inside the Android app, which has no Web MIDI).

/* ---------------- Standard MIDI Files ---------------- */
// -> {ppq, bpm, tracks: [{name, notes: [{n, vel, t, len, ch}] (t, len in ticks)}]}
export function readMidi(buf){
  const b = new Uint8Array(buf); let p = 0;
  const u32 = () => (b[p++] << 24 | b[p++] << 16 | b[p++] << 8 | b[p++]) >>> 0, u16 = () => b[p++] << 8 | b[p++];
  const vlq = () => { let v = 0, c; do { c = b[p++]; v = (v << 7) | (c & 127); } while (c & 128 && p < b.length); return v; };
  const tag = () => String.fromCharCode(b[p++], b[p++], b[p++], b[p++]);
  if (tag() !== 'MThd') throw new Error('Not a MIDI file');
  const hl = u32(), fmt = u16(), nt = u16(), div = u16(); p += hl - 6;
  if (div & 0x8000) throw new Error('SMPTE-timed MIDI files are not supported');
  const out = {ppq: div, bpm: 0, format: fmt, tracks: []};
  for (let k = 0; k < nt && p < b.length; k++){
    if (tag() !== 'MTrk'){ break; }
    const len = u32(), end = p + len; let t = 0, run = 0; const open = {}, tr = {name: '', notes: []};
    while (p < end){
      t += vlq(); let s = b[p];
      if (s & 0x80){ p++; if (s < 0xf0) run = s; } else s = run;
      if (s === 0xff){ const ty = b[p++], l = vlq();
        if (ty === 0x51 && !out.bpm) out.bpm = 60e6 / (b[p] << 16 | b[p + 1] << 8 | b[p + 2]);
        if (ty === 0x03) tr.name = new TextDecoder().decode(b.subarray(p, p + l));
        p += l; continue; }
      if (s === 0xf0 || s === 0xf7){ p += vlq(); continue; }
      const hi = s & 0xf0, ch = s & 15, d1 = b[p++], d2 = (hi === 0xc0 || hi === 0xd0) ? 0 : b[p++];
      const key = ch * 128 + d1;
      if (hi === 0x90 && d2 > 0){ if (open[key]) close(open[key], t); open[key] = {n: d1, vel: d2, t, ch}; }
      else if (hi === 0x80 || (hi === 0x90 && d2 === 0)){ if (open[key]){ close(open[key], t); delete open[key]; } }
    }
    for (const k2 in open) close(open[k2], t);
    function close(o, t2){ tr.notes.push({n: o.n, vel: o.vel, t: o.t, len: Math.max(1, t2 - o.t), ch: o.ch}); }
    p = end;
    tr.notes.sort((a, c) => a.t - c.t || c.n - a.n);
    if (tr.notes.length) out.tracks.push(tr);
  }
  out.bpm = out.bpm || 120;
  return out;
}
// a track's notes onto a step sequence (16ths by default): monophonic (the highest note starting on each step),
// long notes become ties, velocity 112+ becomes an accent. Starts at bar `fromBar`, up to `max` steps.
export function notesToSteps(tr, ppq, {stepQ = .25, fromBar = 0, max = 64} = {}){
  const sTicks = ppq * stepQ, start = fromBar * ppq * 4, steps = [];
  const notes = tr.notes.filter(x => x.t >= start - sTicks / 2);
  let last = 0;
  for (const x of notes) last = Math.max(last, Math.round((x.t - start) / sTicks) + Math.max(1, Math.round(x.len / sTicks)));
  const n = Math.min(max, Math.max(1, Math.ceil(last / 16) * 16));
  for (let i = 0; i < n; i++) steps.push({n: -1, tie: false, acc: false});
  for (const x of notes){
    const i = Math.round((x.t - start) / sTicks); if (i < 0 || i >= n) continue;
    if (steps[i].n >= 0 && steps[i].n >= x.n && !steps[i]._cont) continue;
    const L = Math.max(1, Math.round(x.len / sTicks));
    steps[i] = {n: x.n, tie: false, acc: x.vel >= 112};
    for (let j = 1; j < L && i + j < n; j++){ steps[i + j - 1].tie = true; steps[i + j] = {n: x.n, tie: false, acc: false, _cont: true}; }
  }
  return steps.map(s => ({n: s.n, tie: s.tie, acc: s.acc}));
}
const vlqBytes = v => { const a = [v & 127]; while ((v >>= 7)) a.unshift((v & 127) | 128); return a; };
// events: [{t (ticks), d: [bytes]}] -> a format-0 file
export function writeMidi(events, {ppq = 480, bpm = 120, name = 'Omega Pro-One'} = {}){
  const ev = events.slice().sort((a, b) => a.t - b.t || (a.d[0] & 0xf0) - (b.d[0] & 0xf0));
  const us = Math.round(60e6 / bpm), nm = new TextEncoder().encode(name);
  const body = [0, 0xff, 0x03, ...vlqBytes(nm.length), ...nm, 0, 0xff, 0x51, 3, us >> 16 & 255, us >> 8 & 255, us & 255, 0, 0xff, 0x58, 4, 4, 2, 24, 8];
  let t = 0;
  for (const e of ev){ body.push(...vlqBytes(Math.max(0, Math.round(e.t - t))), ...e.d); t = Math.max(t, Math.round(e.t)); }
  body.push(0, 0xff, 0x2f, 0);
  const head = [0x4d, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 0, 0, 1, ppq >> 8, ppq & 255];
  const L = body.length;
  return new Uint8Array([...head, 0x4d, 0x54, 0x72, 0x6b, L >>> 24 & 255, L >> 16 & 255, L >> 8 & 255, L & 255, ...body]);
}
// a step sequence -> note events (ties joined), looped `loops` times
export function stepsToEvents(steps, {ppq = 480, stepQ = .25, gate = .55, ch = 0, loops = 1} = {}){
  const out = [], st = ppq * stepQ, total = steps.length;
  for (let l = 0; l < loops; l++) for (let i = 0; i < total; i++){
    const s = steps[i]; if (s.n < 0) continue;
    if (i > 0 && steps[i - 1].tie && steps[i - 1].n >= 0) continue;   // continuation of a tie
    let j = i; while (steps[j].tie && j + 1 < total && steps[j + 1].n >= 0) j++;
    const t = (l * total + i) * st, len = (j - i) * st + gate * st, vel = s.acc ? 127 : 100;
    out.push({t, d: [0x90 | ch, s.n, vel]}, {t: t + len, d: [0x80 | ch, s.n, 0]});
  }
  return out;
}

/* ---------------- ports ---------------- */
// {ok, inputs(): [{id, name}], outputs(): [{id, name}], listen(id), send(id, bytes), onmessage(cb(bytes, id)), onchange(cb)}
export async function openMidi(){
  const cbs = [], chg = [];
  if (window.AndroidMidi && AndroidMidi.available()){
    const list = () => { try { return JSON.parse(AndroidMidi.list()); } catch (e){ return []; } };
    window.__poMidi = (id, bytes) => cbs.forEach(f => f(bytes, id));
    window.__poMidiChanged = () => chg.forEach(f => f());
    return {ok: true, kind: 'android',
      inputs: () => list().filter(x => x.kind === 'input'), outputs: () => list().filter(x => x.kind === 'output'),
      listen: id => AndroidMidi.listen(id), send: (id, b) => AndroidMidi.send(id, b.join(',')),
      onmessage: f => cbs.push(f), onchange: f => chg.push(f)};
  }
  if (!navigator.requestMIDIAccess) return {ok: false, inputs: () => [], outputs: () => [], listen(){}, send(){}, onmessage(){}, onchange(){}};
  let acc;
  try { acc = await navigator.requestMIDIAccess({sysex: false}); }
  catch (e){ return {ok: false, error: e.message, inputs: () => [], outputs: () => [], listen(){}, send(){}, onmessage(){}, onchange(){}}; }
  const listening = new Set();
  acc.onstatechange = () => chg.forEach(f => f());
  return {ok: true, kind: 'web',
    inputs: () => [...acc.inputs.values()].map(i => ({id: i.id, name: i.name})),
    outputs: () => [...acc.outputs.values()].map(o => ({id: o.id, name: o.name})),
    listen: id => { const i = acc.inputs.get(id); if (!i || listening.has(id)) return; listening.add(id); i.onmidimessage = m => cbs.forEach(f => f(Array.from(m.data), id)); },
    send: (id, b) => { const o = acc.outputs.get(id); if (o) o.send(b); },
    onmessage: f => cbs.push(f), onchange: f => chg.push(f)};
}
