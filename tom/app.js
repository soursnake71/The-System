/* Sequential Tom: faceplate, sequencer (24 PPQ, as the TOM's firmware runs), song mode, MIDI, file I/O. */
(() => {
'use strict';
const $ = s => document.querySelector(s), h = (tag, attrs = {}, ...kids) => { const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)){ if (k === 'on') for (const [ev, f] of Object.entries(v)) e.addEventListener(ev, f); else if (k === 'style') e.style.cssText = v; else if (k in e && k !== 'list') e[k] = v; else e.setAttribute(k, v); }
  for (const c of kids.flat()) if (c != null) e.append(c.nodeType ? c : String(c)); return e; };
const toast = (m, ms = 1800) => { const t = $('#toast'); t.textContent = m; t.classList.add('show'); clearTimeout(toast.t); toast.t = setTimeout(() => t.classList.remove('show'), ms); };
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
// the TOM's sequencer clock: 24 ticks a quarter note, so its finest step (Error Correct 96) is one tick
const PPQ = 24, WHOLE = PPQ * 4;
const INST_NAMES = ['Bass', 'Snare', 'Tom 1', 'Tom 2', 'Open Hat', 'Closed Hat', 'Crash', 'Claps'];

/* ---------------- Android app: native MIDI shaped like Web MIDI (TomActivity) ---------------- */
if (window.AndroidMidi && AndroidMidi.available()){
  const access = {inputs:new Map(), outputs:new Map(), onstatechange:null, sysexEnabled:true};
  const scan = () => {
    const seen = new Set();
    for (const d of JSON.parse(AndroidMidi.list())){
      seen.add(d.id);
      if (d.kind === 'input' && !access.inputs.has(d.id)){
        const port = {id:d.id, name:d.name, type:'input', _h:null};
        Object.defineProperty(port, 'onmidimessage', {get(){ return this._h; }, set(fn){ this._h = fn; if (fn) AndroidMidi.listen(d.id); }});
        access.inputs.set(d.id, port);
      } else if (d.kind === 'output' && !access.outputs.has(d.id)) access.outputs.set(d.id, {id:d.id, name:d.name, type:'output', send:bytes => AndroidMidi.send(d.id, Array.from(bytes).join(','))});
    }
    for (const m of [access.inputs, access.outputs]) for (const id of [...m.keys()]) if (!seen.has(id)) m.delete(id);
  };
  // Android hands MIDI over in packets that can hold several messages: split them before the parser sees them
  const split = bytes => { const out = []; let i = 0;
    while (i < bytes.length){ const b = bytes[i];
      if (b === 0xF0){ let j = i; while (j < bytes.length && bytes[j] !== 0xF7) j++; out.push(bytes.slice(i, j + 1)); i = j + 1; continue; }
      const n = b >= 0xF8 ? 1 : (b & 0xF0) === 0xC0 || (b & 0xF0) === 0xD0 || b === 0xF3 || b === 0xF1 ? 2 : b === 0xF6 ? 1 : 3;
      out.push(bytes.slice(i, i + n)); i += n; }
    return out; };
  window.__tomMidi = (id, bytes) => { const p = access.inputs.get(id); if (p && p._h) for (const m of split(bytes)) p._h({data:Uint8Array.from(m), target:p}); };
  window.__tomMidiChanged = () => { scan(); if (access.onstatechange) access.onstatechange({}); };
  scan();
  navigator.requestMIDIAccess = () => Promise.resolve(access);
}

/* ---------------- project state ---------------- */
const MAXB = 32;                                   // up to 32 banks = 256 sounds
function freshProject(){
  // v2: instruments are bank * 8 + pad; bank 0 is the internal set, banks 1.. are the cartridges listed in PJ.banks
  return {v:2, tpq:24, tempo:120, pat:0, song:0, banks:[], bank:0, cartBank:1, kitName:'Factory', kit:TOMP.kit('Factory'),
    patterns:TOMP.demoPatterns(), songs:TOMP.demoSongs(),
    rec:{ec:5, metro:true, improv:0, stack:false, autoRepeat:false, quant:true, clickInst:5},
    mix:{mute:{}, solo:{}},
    fx:{revName:'1 Rev1 Hall', rev:{...TOMP.REV7['1 Rev1 Hall']}, tcName:'Dynamic 1/8 dot', tc:{...TOMP.TC2290['Dynamic 1/8 dot']}, revOn:true, tcOn:true},
    engine:{clock:25000, outFc:11500, circuit:true, drive:1.4, choke:true, master:0.8, revSend:1, tcSend:1},
    midi:{ch:1, mode:1, inId:'all', outId:'', notesOut:true, bankCh:false, clockIn:0, clockOut:24, thru:false, learn:{}},
    foot:0, sr:'auto', songLoop:false};
}
/* Every project that comes in (saved state, .json, SysEx dump) is checked field by field against a fresh one: wrong types
   take the default, numbers are clamped to their ranges, broken patterns / songs / kit entries are dropped. A bad file
   can't break the app or get saved and break the next start. */
function sanitizeProject(src){
  const f = freshProject(), o = src && typeof src === 'object' && !Array.isArray(src) ? src : {};
  const num = (v, lo, hi, d) => typeof v === 'number' && isFinite(v) ? Math.min(hi, Math.max(lo, v)) : d;
  const int = (v, lo, hi, d) => { const n = num(v, lo, hi, d); return n === d ? d : Math.round(n); };
  const isObj = v => v && typeof v === 'object' && !Array.isArray(v);
  // same shape as the default: keep a value only if it has the default's type (objects recurse)
  const like = (def, v) => {
    if (!isObj(def)) return v !== undefined && v !== null && typeof v === typeof def && (typeof v !== 'number' || isFinite(v)) && Array.isArray(v) === Array.isArray(def) ? v : def;
    const out = {}; const vv = isObj(v) ? v : {};
    for (const k of Object.keys(def)) out[k] = like(def[k], vv[k]);
    for (const k of Object.keys(vv)) if (!(k in def) && k !== '__proto__' && k !== 'constructor' && k !== 'prototype') out[k] = vv[k];
    return out;
  };
  const pj = {};
  for (const k of Object.keys(f)) pj[k] = f[k];
  pj.v = o.v === 1 ? 1 : 2; pj.tpq = o.tpq === 24 ? 24 : 0;
  pj.tempo = int(o.tempo, 40, 240, 120);
  pj.kitName = typeof o.kitName === 'string' ? o.kitName : f.kitName;
  if (typeof o.cartId === 'string') pj.cartId = o.cartId;
  pj.banks = Array.isArray(o.banks) ? o.banks.slice(0, MAXB).map(b => typeof b === 'string' ? b : '') : [];
  pj.bank = int(o.bank, 0, MAXB - 1, 0); pj.cartBank = int(o.cartBank, 0, MAXB - 1, 1);
  pj.pat = int(o.pat, 0, 99, 0); pj.song = int(o.song, 0, 99, 0);
  pj.foot = int(o.foot, 0, 99, 0); pj.songLoop = !!o.songLoop;
  pj.sr = o.sr === 'auto' || (typeof o.sr === 'number' && o.sr >= 8000 && o.sr <= 192000) ? o.sr : 'auto';
  // patterns: {meas 1..99, sig [n, d], ev:[{t, i, l, tn?, p?, r?}]}
  const ev = e => { if (!isObj(e) || typeof e.t !== 'number' || !isFinite(e.t) || e.t < 0) return null;
    const x = {t:Math.round(e.t), i:int(e.i, 0, MAXB * 8 - 1, 0), l:int(e.l, 0, 7, 7)};
    if (e.tn != null) x.tn = int(e.tn, 0, 31, 16); if (e.p != null) x.p = int(e.p, 0, 2, 1); if (e.r != null) x.r = !!e.r; return x; };
  const pat = p => { if (!isObj(p)) return null; const sig = Array.isArray(p.sig) && [1, 2, 4, 8, 16, 32].includes(p.sig[1]) ? [int(p.sig[0], 1, 32, 4), p.sig[1]] : [4, 4];
    const e = Array.isArray(p.ev) ? p.ev.map(ev).filter(Boolean) : []; e.sort((a, b) => a.t - b.t);
    return {...like({}, p), meas:int(p.meas, 1, 99, 1), sig, ev:e}; };
  const list = (v, fn, d) => Array.isArray(v) ? Array.from({length:Math.min(100, Math.max(v.length, 0))}, (_, k) => fn(v[k])) : d;
  pj.patterns = list(o.patterns, pat, f.patterns);
  const KINDS = ['p', 'sub', 'start', 'end', 'tempo', 'vol'];
  const step = x => { if (!isObj(x) || !KINDS.includes(x.k)) return null; const y = {k:x.k};
    if (x.k === 'p' || x.k === 'sub' || x.k === 'end') y.n = int(x.n, 0, 99, 0); if (x.k === 'tempo') y.v = int(x.v, 40, 240, 120); if (x.k === 'vol') y.v = int(x.v, 0, 7, 7); return y; };
  const song = x => isObj(x) ? {tempo:int(x.tempo, 40, 240, 120), human:num(x.human, 0, 99, 0), steps:Array.isArray(x.steps) ? x.steps.map(step).filter(Boolean) : []} : null;
  pj.songs = list(o.songs, song, f.songs);
  // kit: one entry per instrument
  const kd = f.kit[0];
  const kitE = k => { if (!isObj(k)) return null; const x = {tn:int(k.tn, 0, 31, kd.tn), vol:int(k.vol, 0, 7, kd.vol), pan:int(k.pan, 0, 2, kd.pan), rev:!!k.rev, rs:num(k.rs, 0, 1, 0), ts:num(k.ts, 0, 1, 0)};
    if (k.mix != null) x.mix = num(k.mix, 0, 1.5, 1); if (typeof k.src === 'string' && k.src.includes('/')) x.src = k.src; return x; };
  pj.kit = Array.isArray(o.kit) ? Array.from({length:Math.min(MAXB * 8, o.kit.length)}, (_, i) => kitE(o.kit[i])) : f.kit;
  const flags = v => { const r = {}; if (isObj(v)) for (const [k, b] of Object.entries(v)) if (/^\d+$/.test(k) && +k < MAXB * 8) r[k] = !!b; return r; };
  pj.mix = {mute:flags(o.mix && o.mix.mute), solo:flags(o.mix && o.mix.solo)};
  pj.rec = like(f.rec, o.rec); pj.rec.ec = int(pj.rec.ec, 0, 9, 5); pj.rec.clickInst = int(pj.rec.clickInst, 0, 7, 5);
  pj.midi = like(f.midi, o.midi); pj.midi.ch = int(pj.midi.ch, 1, 16, 1); if (!isObj(pj.midi.learn)) pj.midi.learn = {};
  if (o.midi && typeof o.midi.clockOut === 'number' && isFinite(o.midi.clockOut)) pj.midi.clockOut = o.midi.clockOut;
  const e = pj.engine = like(f.engine, o.engine);
  e.clock = num(e.clock, 5000, 50000, 25000); e.outFc = num(e.outFc, 1000, 20000, 11500); e.drive = num(e.drive, 0.1, 10, 1.4);
  e.master = num(e.master, 0, 2, 0.8); e.revSend = num(e.revSend, 0, 2, 1); e.tcSend = num(e.tcSend, 0, 2, 1);
  const fx = isObj(o.fx) ? o.fx : {};
  pj.fx = like(f.fx, fx);
  pj.fx.rev = like(f.fx.rev, fx.rev); pj.fx.tc = like(f.fx.tc, fx.tc);
  if (typeof fx.tc?.sync === 'string') pj.fx.tc.sync = fx.tc.sync;
  return pj;
}
let PJ;
try { PJ = JSON.parse(localStorage.getItem('tom-project') || 'null'); } catch(e){ PJ = null; }
if (!PJ || (PJ.v !== 1 && PJ.v !== 2)) PJ = freshProject();
try { PJ = sanitizeProject(PJ); } catch(e){ console.error(e); PJ = freshProject(); }
// projects saved before the sequencer ran at 24 PPQ kept 96 ticks a quarter: scale them down
function to24(pj){ if (pj.tpq === 24) return; for (const p of pj.patterns || []) if (p) { for (const e of p.ev) e.t = Math.round(e.t / 4); } pj.tpq = 24; }
to24(PJ);
let saveT = 0; const save = () => { clearTimeout(saveT); saveT = setTimeout(() => { try { localStorage.setItem('tom-project', JSON.stringify(PJ)); } catch(e){} }, 400); };

/* ---------------- ROMs ---------------- */
let ROM = {carts:[], firmware:null}, FILES = {}, SND = [], SNDNAME = [];
function internalCart(){ return ROM.carts.find(c => c.file === 'TOMinbth') || ROM.carts[0]; }
const cartById = id => ROM.carts.find(c => c.id === id);
const NB = () => Math.max(1, PJ.banks.length);
const bankCart = b => b === 0 ? internalCart() : cartById(PJ.banks[b]);
const bankOf = id => { const ic = internalCart(); if (ic && id === ic.id) return 0; const b = PJ.banks.indexOf(id); return b > 0 ? b : -1; };
const bankName = b => { if (b === 0) return 'Internal'; const c = bankCart(b); return c ? c.name : (PJ.banks[b] ? 'missing cart' : 'empty'); };
function curCart(){ return PJ.bank > 0 ? bankCart(PJ.bank) || null : null; }
// the kit has one entry per instrument; banks above 0 start from the preset's cartridge pads
function kitOf(i){
  if (!PJ.kit[i]){ const t = TOMP.kit(PJ.kitName || 'Factory')[i < 8 ? i : 8 + (i & 7)]; PJ.kit[i] = {...t}; }
  return PJ.kit[i];
}
// every loaded cartridge gets a bank, in a fixed order saved with the project (so patterns keep their sounds)
function syncBanks(){
  const ic = internalCart();
  if (!PJ.banks.length) PJ.banks = [ic ? ic.id : ''];
  if (ic) PJ.banks[0] = ic.id;
  for (const c of ROM.carts) if (c !== ic && !PJ.banks.includes(c.id) && PJ.banks.length < MAXB) PJ.banks.push(c.id);
  if (!(PJ.bank < NB())) PJ.bank = 0;
  if (!(PJ.cartBank >= 1 && PJ.cartBank < NB())) PJ.cartBank = 1;
}
// projects saved before banks: cart pads 8-15 played the one selected cartridge; give them that cartridge's bank
function migrate(){
  if (PJ.v !== 1) return;
  syncBanks();
  const b = PJ.cartId ? bankOf(PJ.cartId) : 1;
  if (b > 1){
    for (const p of PJ.patterns) if (p) for (const e of p.ev) if (e.i >= 8 && e.i < 16) e.i = b * 8 + (e.i - 8);
    for (let k = 0; k < 8; k++){ PJ.kit[b * 8 + k] = PJ.kit[8 + k]; PJ.kit[8 + k] = null; }
  }
  if (b > 0) PJ.cartBank = b;
  PJ.bank = 0; delete PJ.cartId; PJ.v = 2; save();
}
// a slot's sound: the kit's own choice ('cartId/index'), else pad (i & 7) of bank (i >> 3)
function slotSound(i){
  const src = kitOf(i).src;
  if (src){ const k = src.lastIndexOf('/'), c = cartById(src.slice(0, k)), sn = c && c.sounds[+src.slice(k + 1)]; if (sn) return {bytes:sn.bytes, name:sn.name, cart:c}; }
  const b = i >> 3, c = bankCart(b), sn = c && c.sounds[i & 7];
  return sn ? {bytes:sn.bytes, name:b === 0 || c.user || c.raw ? sn.name : c.name.replace(/^(SCI|Drumware) /, '') + ' ' + ((i & 7) + 1), cart:c} : null;
}
const slotLabel = i => SNDNAME[i] || (i < 8 ? INST_NAMES[i] : 'B' + String(i >> 3).padStart(2, '0') + ' pad ' + ((i & 7) + 1));
function assignSounds(){
  const n = NB() * 8, old = SND.length;
  SND = new Array(n).fill(null); SNDNAME = new Array(n).fill('');
  for (let i = 0; i < n; i++){ const x = slotSound(i); SND[i] = x ? x.bytes : null; SNDNAME[i] = x ? x.name : ''; }
  if (node) for (let i = 0; i < Math.max(n, old); i++) node.port.postMessage({type:'snd', i, bytes:SND[i] || new Uint8Array(0)});
  $('#romgate').classList.toggle('show', !ROM.carts.length);
}
async function rebuild(persist){
  ROM = TOMROM.build(FILES);
  if (persist) try { await TOMROM.save(FILES); } catch(e){ toast('Could not store the ROMs in this browser'); }
  if (ROM.carts.length){ migrate(); syncBanks(); save(); }
  assignSounds(); render();
}
async function importFiles(list){
  const {files, audio} = await TOMROM.fromFileList(list);
  const before = ROM.carts.length;
  if (Object.keys(files).length){ Object.assign(FILES, files); await rebuild(true); }
  let msg = '';
  if (Object.keys(files).length){ const n = ROM.carts.length - before; msg = n > 0 ? n + ' cartridge' + (n > 1 ? 's' : '') + ' added' : 'No new cartridges in those files'; }
  if (audio.length){ const n = await importAudio(audio); msg += (msg ? ', ' : '') + n + ' sound' + (n !== 1 ? 's' : '') + ' converted to a user cart'; }
  if (!msg) msg = 'Nothing usable in those files';
  toast(msg + (ROM.firmware ? ' · firmware found' : ''), 2600);
}
const meta = () => { try { return JSON.parse(FILES['__meta.json'] || '{}'); } catch(e){ return {}; } };
const setMeta = m => { FILES['__meta.json'] = JSON.stringify(m); };
/* sampled audio -> resampled to the voice clock -> AM6070 bytes -> stored as real 64 KB cart images (8 sounds each) */
async function importAudio(list){
  const m = meta(); let n = 0;
  let cartKey = Object.keys(FILES).filter(k => /^User cart \d+\.bin$/.test(k)).sort((a, b) => parseInt(a.match(/\d+/)) - parseInt(b.match(/\d+/))).pop();
  const rate = PJ.engine.clock;
  for (const a of list){
    let ab; try { const dc = new OfflineAudioContext(1, 1, 44100); ab = await dc.decodeAudioData(a.buf.slice(0)); } catch(e){ toast('Could not decode ' + a.name); continue; }
    const len = Math.min(Math.ceil(ab.duration * rate), 32000);
    const oc = new OfflineAudioContext(1, Math.max(1, len), rate), src = oc.createBufferSource(); src.buffer = ab; src.connect(oc.destination); src.start();
    const x = (await oc.startRendering()).getChannelData(0);
    // normalise, trim the silent tail
    let pk = 0; for (const v of x) pk = Math.max(pk, Math.abs(v)); const g = pk > 0 ? 0.98 / pk : 1;
    let e = x.length; while (e > 1 && Math.abs(x[e - 1]) * g < 0.002) e--;
    const bytes = TOMROM.encodeSound(x.subarray(0, e).map(v => v * g));
    // add to the newest user cart, or start a new one
    let sounds = [], names = [];
    if (cartKey){ const c = ROM.carts.find(c => c.id === cartKey); if (c){ sounds = c.sounds.map(s => s.bytes); names = c.sounds.map(s => s.name); } }
    const fits = list2 => { try { TOMROM.makeCart(list2); return true; } catch(err){ return false; } };
    if (!cartKey || sounds.length >= 8 || !fits([...sounds, bytes])){ const k = Object.keys(FILES).filter(k => /^User cart \d+\.bin$/.test(k)).length + 1; cartKey = 'User cart ' + k + '.bin'; sounds = []; names = []; }
    sounds.push(bytes); names.push(a.name.replace(/\.[^.]+$/, '').slice(0, 24));
    FILES[cartKey] = TOMROM.makeCart(sounds);
    m[cartKey] = {name:cartKey.replace(/\.bin$/, ''), user:true, sounds:names}; setMeta(m);
    ROM = TOMROM.build(FILES); n++;
  }
  if (n){ await rebuild(true); const b = bankOf(cartKey); if (b > 0){ PJ.bank = PJ.cartBank = b; save(); render(); } }
  return n;
}
async function removeCart(c){
  const key = c.id.replace(/#.*$/, '').replace(/^(raw|pair):/, '');
  if (c.id.startsWith('pair:')){ for (const k of Object.keys(FILES)) if (k.toLowerCase().split('/').pop().replace(/\.\w+$/, '').replace(/[\s_.-]*(cs ?6|cs ?3|i ?610|i ?611)$/i, '') === key) delete FILES[k]; }
  else if (c.raw){ for (const s of c.sounds) for (const k of Object.keys(FILES)) if (k.split('/').pop().replace(/\.\w+$/, '') === s.name) delete FILES[k]; }
  else delete FILES[key];
  const m = meta(); delete m[key]; setMeta(m);
  await rebuild(true);
}
function exportCart(slots, name){
  const list = slots.map(i => SND[i]).filter(Boolean);
  if (!list.length){ toast('No sounds in those pads'); return; }
  try { const img = TOMROM.makeCart(list); download((name || 'tom-cart') + '.bin', img, 'application/octet-stream'); toast('Cart image saved: 64 KB, CS6 = first 32 KB, CS3 = second' + (TOMROM.makeCart.reordered ? ' (sounds reordered to fit)' : '')); } catch(e){ toast(e.message); }
}
$('#fRom').onchange = async e => { const l = [...e.target.files]; e.target.value = ''; try { await importFiles(l); } catch(err){ toast('Could not read: ' + err.message); } };
$('#gateLoad').onclick = () => { ensureAudio(); $('#fRom').click(); };
// drag and drop anywhere: carts, chips, zips, HEX, raw dumps, audio
document.addEventListener('dragover', e => { e.preventDefault(); });
document.addEventListener('drop', e => { e.preventDefault(); const l = [...(e.dataTransfer.files || [])]; if (l.length){ ensureAudio(); importFiles(l).catch(err => toast(err.message)); } });

/* ---------------- audio ---------------- */
let ctx = null, node = null, meterMask = 0;
// the mixer's channel faders: one gain per sound (bank * 8 + pad), 1 = unity; applied live in the engine
function mixGains(){ const g = new Array(256).fill(1); PJ.kit.forEach((k, i) => { if (k && k.mix != null && i < 256) g[i] = k.mix; }); return g; }
function engineMsg(){ return {type:'params', engine:{...PJ.engine, choke:PJ.engine.choke, stack:true, revOn:PJ.fx.revOn, tcOn:PJ.fx.tcOn}, rev:PJ.fx.rev, tc:{...PJ.fx.tc, bpm:PJ.tempo}, mix:mixGains()}; }
const pushParams = () => { if (node) node.port.postMessage(engineMsg()); save(); };
async function ensureAudio(){
  if (ctx){ if (ctx.state !== 'running') await ctx.resume(); return; }
  const opt = {latencyHint:'interactive'}; if (PJ.sr !== 'auto') opt.sampleRate = +PJ.sr;
  try { ctx = new AudioContext(opt); } catch(e){ ctx = new AudioContext(); }
  await ctx.audioWorklet.addModule('worklet.js');
  node = new AudioWorkletNode(ctx, 'tom-engine', {numberOfInputs:0, outputChannelCount:[2]});
  node.connect(ctx.destination);
  node.port.onmessage = e => { const m = e.data; if (m.type === 'meter'){ $('#mL').style.width = Math.min(100, m.l * 100) + '%'; $('#mR').style.width = Math.min(100, m.r * 100) + '%'; meterMask = m.act || []; UI.ipk = m.pk || {}; if (UI.tab === 'mixer') mixMeters(); } };
  node.port.postMessage(engineMsg());
  assignSounds(); status();
}
async function restartAudio(){ const was = seq.playing; stop(); if (ctx){ try { await ctx.close(); } catch(e){} } ctx = null; node = null; await ensureAudio(); if (was) play(); }
document.addEventListener('pointerdown', () => { if (!ctx) ensureAudio(); }, {once:true});

/* hits: {i, l, tn, p, r} -> worklet at context time t */
function hitParams(i, ov = {}){
  const k = kitOf(i);
  return {i, l:ov.l != null ? ov.l : k.vol, tn:ov.tn != null ? ov.tn : k.tn, p:ov.p != null ? ov.p : k.pan, r:ov.r != null ? ov.r : k.rev, rs:k.rs, ts:k.ts};
}
// mixer: muted (or not soloed while something is) instruments don't sound; the metronome always does
const muted = i => { const M = PJ.mix || {mute:{}, solo:{}}; return !!M.mute[i] || (Object.values(M.solo).some(Boolean) && !M.solo[i]); };
function sendHits(list){ if (!node) return; list = list.filter(x => x.h.click || !muted(x.h.i)); if (!list.length) return; node.port.postMessage({type:'hits', hits:list.map(x => ({...x.h, f:Math.round(x.t * ctx.sampleRate)}))}); }
function playNow(i, ov){ if (!ctx) return; const hp = hitParams(i, ov); sendHits([{t:ctx.currentTime + 0.003, h:hp}]); midiNote(i, hp.l, 0); flashPad(i); }

/* ---------------- sequencer ---------------- */
const ecTicks = () => WHOLE / TOMP.EC[PJ.rec.ec];             // Error Correct in ticks: 48, 24, 16, 12, 8, 6, 4, 3, 2, 1 (the firmware's table)
const patLen = p => p.meas * p.sig[0] * (WHOLE / p.sig[1]);
const getPat = n => PJ.patterns[n] || (PJ.patterns[n] = {meas:1, sig:[4, 4], ev:[]});
const seq = {playing:false, rec:false, mode:'pattern', tick:0, nextT:0, plan:[], planI:0, cur:null, vol:7, bpm:120, pass:0, timer:0, extPeriod:0.02, lastClk:0, held:new Set(), ticksLog:[]};

// song -> flat list of {pat, tempo?, vol?}
function expandSong(n, depth = 0, out = []){
  const s = PJ.songs[n]; if (!s || depth > 3) return out;
  const st = s.steps; let i = 0; const stack = [];
  let guard = 0;
  while (i < st.length && guard++ < 20000 && out.length < 4000){
    const x = st[i];
    if (x.k === 'p') out.push({pat:x.n});
    else if (x.k === 'tempo') out.push({tempo:x.v});
    else if (x.k === 'vol') out.push({vol:x.v});
    else if (x.k === 'sub') expandSong(x.n, depth + 1, out);
    else if (x.k === 'start') stack.push({at:i, left:null});
    else if (x.k === 'end'){ const top = stack[stack.length - 1];
      if (top){ if (top.left == null) top.left = (x.n || 1) - 1; if (top.left > 0){ top.left--; i = top.at + 1; continue; } stack.pop(); } }
    i++;
  }
  return out;
}
function buildPlan(){
  if (seq.mode === 'song'){
    const s = PJ.songs[PJ.song]; seq.plan = expandSong(PJ.song); seq.bpm = s ? s.tempo : PJ.tempo;
  } else seq.plan = [{pat:PJ.pat}];
  seq.planI = 0;
}
function nextSegment(){
  while (seq.planI < seq.plan.length){
    const x = seq.plan[seq.planI++];
    if (x.tempo){ seq.bpm = x.tempo; PJ.tempo = x.tempo; $('#hTempo').value = x.tempo; continue; }
    if (x.vol != null){ seq.vol = x.vol; continue; }
    return x.pat;
  }
  if (seq.mode === 'pattern'){ seq.planI = 0; return seq.plan[0].pat; }
  if (PJ.songLoop && seq.plan.length){ seq.planI = 0; return nextSegment(); }
  return null;
}
function startPattern(n){
  const p = getPat(n), len = patLen(p), at = new Map();
  let ev = p.ev;
  const imp = seq.mode === 'pattern' ? PJ.rec.improv : 0;
  if (imp && Math.random() * 100 < imp){        // Improv: a fill over the last half-measure
    const ml = len / p.meas, from = len - ml / 2, g = Math.max(ecTicks(), WHOLE / 16);
    ev = ev.filter(e => e.t < from || ![1, 2, 3].includes(e.i));
    for (let t = from; t < len; t += g) if (Math.random() < 0.6) ev.push({t, i:[1, 2, 3, 2, 3][Math.random() * 5 | 0], l:4 + (Math.random() * 4 | 0)});
  }
  for (const e of ev){ if (!at.has(e.t)) at.set(e.t, []); at.get(e.t).push(e); }
  seq.cur = {n, p, len, at}; seq.tick = 0; seq.pass++;
  if (UI.tab === 'pattern') renderPanel();
}
function tickDur(){ return 60 / (seq.bpm * PPQ); }
function processTick(t){
  const c = seq.cur; if (!c) return;
  const hits = [], human = seq.mode === 'song' && PJ.songs[PJ.song] ? PJ.songs[PJ.song].human : 0;
  const list = c.at.get(seq.tick);
  if (list) for (const e of list){
    if (e._skip === seq.pass) continue;
    let l = e.l, tn = e.tn != null ? e.tn : kitOf(e.i).tn;
    if (seq.vol < 7) l = Math.round(l * (seq.vol + 1) / 8);
    if (human && Math.random() * 100 < human){ tn = clamp(tn + (Math.random() < .5 ? -1 : 1), 0, 31); l = clamp(l + (Math.random() < .5 ? -1 : 1), 0, 7); }
    const hp = hitParams(e.i, {l, tn, p:e.p, r:e.r}); hits.push({t, h:hp}); midiNote(e.i, hp.l, t);
  }
  // auto repeat of held pads on the Error Correct grid
  if (PJ.rec.autoRepeat && seq.held.size && seq.tick % ecTicks() === 0) for (const i of seq.held){ const hp = hitParams(i); hits.push({t, h:hp}); midiNote(i, hp.l, t); if (seq.rec) addNote(i, seq.tick, hp, true); }
  // metronome
  const beat = WHOLE / c.p.sig[1];
  if (PJ.rec.metro && (seq.rec || UI.metroAlways) && seq.tick % beat === 0){ const ci = PJ.rec.clickInst, acc = seq.tick % (beat * c.p.sig[0]) === 0;
    if (SND[ci]) hits.push({t, h:{...hitParams(ci, {l:acc ? 7 : 3, tn:acc ? 20 : 16, p:1}), rs:0, ts:0, stack:true, click:true}}); }
  // MIDI clock out: one clock (24 PPQ) every tick, and clock-out pulses
  midiClock(t);
  sendHits(hits);
  seq.ticksLog.push({t, tick:seq.tick, n:c.n}); if (seq.ticksLog.length > 400) seq.ticksLog.splice(0, 200);
  seq.tick++;
  if (seq.tick >= c.len){ const n = nextSegment(); if (n == null){ seq.cur = null; setTimeout(stop, Math.max(0, (t - ctx.currentTime) * 1000)); return; } startPattern(n); }
}
function schedule(){
  if (!seq.playing || PJ.midi.clockIn) return;
  const ahead = ctx.currentTime + 0.12;
  while (seq.nextT < ahead && seq.playing && seq.cur){ processTick(seq.nextT); seq.nextT += tickDur(); }
}
async function play(fromSong){
  await ensureAudio();
  if (seq.playing) return;
  seq.mode = fromSong != null ? (fromSong ? 'song' : 'pattern') : (UI.mode === 'song' ? 'song' : 'pattern');
  seq.bpm = PJ.tempo; seq.vol = 7; buildPlan();
  const n = nextSegment(); if (n == null){ toast('Empty song'); return; }
  startPattern(n); seq.playing = true; seq.nextT = ctx.currentTime + 0.06;
  midiSys(0xFA, seq.nextT);
  if (!PJ.midi.clockIn){ clearInterval(seq.timer); seq.timer = setInterval(schedule, 20); schedule(); }
  status(); fpRender();
}
function stop(){
  if (!seq.playing && !seq.rec) { if (node) node.port.postMessage({type:'panic'}); return; }
  seq.playing = false; seq.rec = false; clearInterval(seq.timer); seq.cur = null;
  if (node && ctx) node.port.postMessage({type:'flush', f:Math.round((ctx.currentTime + 0.01) * ctx.sampleRate)});
  midiSys(0xFC, 0); status(); fpRender(); if (UI.tab === 'pattern') renderPanel();
}
function nowTick(){
  // position in the current pattern at the moment we hear it
  if (!ctx || !seq.ticksLog.length) return 0;
  const now = ctx.currentTime + (ctx.outputLatency || 0) * 0;
  const L = seq.ticksLog; let k = L.length - 1; while (k > 0 && L[k].t > now) k--;
  const e = L[k]; return e.tick + (now - e.t) / tickDur();
}
function addNote(i, tick, hp, exact){
  const c = seq.cur; if (!c) return;
  let t = tick;
  if (!exact && PJ.rec.quant){ const g = ecTicks(); t = Math.round(t / g) * g; } else t = Math.round(t);   // unquantized: the nearest tick (24 PPQ)
  t = ((t % c.len) + c.len) % c.len;
  const p = c.p;
  if (!PJ.rec.stack) p.ev = p.ev.filter(e => !(e.t === t && e.i === i));
  const e = {t, i, l:hp.l}; if (hp.tn !== kitOf(i).tn) e.tn = hp.tn; if (hp.p !== kitOf(i).pan) e.p = hp.p; if (hp.r !== kitOf(i).rev) e.r = hp.r;
  if (t >= seq.tick || t < seq.tick - 2) e._skip = seq.pass;        // already heard live this pass
  p.ev.push(e); p.ev.sort((a, b) => a.t - b.t);
  if (!c.at.has(t)) c.at.set(t, []); c.at.get(t).push(e);
  save(); if (UI.tab === 'pattern') renderPanel();
}
function padHit(i, ov){
  if (!SND[i] && i >= 8) triggerOut();             // an empty cart pad works as Trigger Out
  if (UI.reverseArm){ kitOf(i).rev = !kitOf(i).rev; UI.reverseArm = false; toast((SNDNAME[i] || 'Sound') + (kitOf(i).rev ? ' reversed' : ' forward')); save(); fpRender(); }
  UI.inst = i;
  if (UI.mode === 'pattern' && UI.row === 3){ const p = getPat(PJ.pat); p.ev = p.ev.filter(e => e.i !== i); if (seq.cur && seq.cur.n === PJ.pat) startPatternKeep(); toast('Erased ' + (SNDNAME[i] || 'instrument')); save(); renderPanel(); }
  if (UI.mode === 'pattern' && (UI.row === 7 || UI.row === 8) && !seq.playing){ stepEdit(i, UI.row === 7); }
  const hp = hitParams(i, ov);
  playNow(i, ov);
  if (seq.rec && seq.playing && !(UI.mode === 'pattern' && UI.row === 3)) addNote(i, nowTick(), hp);
  fpRender();
}
function startPatternKeep(){ const t = seq.tick; startPattern(seq.cur.n); seq.tick = Math.min(t, seq.cur.len - 1); }
function stepEdit(i, insert){
  const p = getPat(PJ.pat), g = ecTicks(), t = (UI.step * g) % patLen(p);
  if (insert){ if (!p.ev.some(e => e.t === t && e.i === i)) p.ev.push({t, i, l:kitOf(i).vol}); p.ev.sort((a, b) => a.t - b.t); }
  else p.ev = p.ev.filter(e => !(e.t === t && e.i === i));
  save(); renderPanel();
}
function triggerOut(){ midiOutNote(PJ.midi.trigNote || 37, 127, 0); }

/* ---------------- MIDI ---------------- */
let midi = null;
const outPort = () => midi && PJ.midi.outId ? midi.outputs.get(PJ.midi.outId) : null;
function perfTime(t){ if (!ctx || !t) return performance.now(); return performance.now() + (t - ctx.currentTime) * 1000; }
function midiOutNote(n, v, t, chan){ const o = outPort(); if (!o) return; const ch = (chan != null ? chan : PJ.midi.ch - 1) & 15, ts = perfTime(t); try { o.send([0x90 | ch, n, v], ts); o.send([0x80 | ch, n, 0], ts + 30); } catch(e){} }
// out: internal pads on their firmware notes, cart pads on the cart notes (48-60); with banks on channels, bank n is channel n + 1
const outNote = i => TOMP.OUT_NOTE[i < 8 ? i : 8 + (i & 7)];
function midiNote(i, l, t){ if (PJ.midi.notesOut) midiOutNote(outNote(i), Math.min(127, (l + 1) * 16 - 1), t, PJ.midi.bankCh ? (i >> 3) : null); }
let clkDiv = 0;
function midiClock(t){
  const o = outPort(); if (!o) return;
  const co = PJ.midi.clockOut;
  if (co === 24){ try { o.send([0xF8], perfTime(t)); } catch(e){} }
  else if (co > 0){ const every = 24 / co; clkDiv++; if (clkDiv >= every){ clkDiv -= every; try { o.send([0x99, PJ.midi.pulseNote || 75, 100], perfTime(t)); o.send([0x89, PJ.midi.pulseNote || 75, 0], perfTime(t) + 10); } catch(e){} } }
}
function midiSys(b, t){ const o = outPort(); if (!o || PJ.midi.clockOut !== 24) return; try { o.send([b], perfTime(t)); } catch(e){} }
async function midiEnable(){
  if (!navigator.requestMIDIAccess){ toast('This browser has no Web MIDI (use Chrome or Edge)'); return; }
  try { midi = await navigator.requestMIDIAccess({sysex:true}); } catch(e){ try { midi = await navigator.requestMIDIAccess(); } catch(e2){ toast('MIDI was not allowed'); return; } }
  const hook = () => { midi.inputs.forEach(inp => { inp.onmidimessage = e => { if (PJ.midi.inId === 'all' || PJ.midi.inId === inp.id) onMidi(e.data); }; }); status(); if (UI.tab === 'midi') renderPanel(); };
  midi.onstatechange = hook; hook(); toast('MIDI on: ' + midi.inputs.size + ' in, ' + midi.outputs.size + ' out');
}
let rpn = {}, extClk = {last:0, period:0.02};
function onMidi(d){
  const st = d[0];
  if (st >= 0xF8){ realtime(st); return; }
  if (st === 0xF0){ const obj = SMF.sysexUnpack(d); if (obj) loadDump(obj); return; }
  if (st === 0xF2){ const pos = d[1] | d[2] << 7; if (seq.cur){ seq.tick = Math.min(seq.cur.len - 1, (pos * PPQ / 4) % seq.cur.len); } return; }      // song position counts 16ths
  if (st === 0xF3){ PJ.song = clamp(d[1], 0, 99); fpRender(); return; }
  if (st >= 0xF0) return;
  const hi = st & 0xF0, ch = (st & 15) + 1;
  if (PJ.midi.mode === 3) return;                                         // MIDI off
  const byCh = PJ.midi.bankCh && (hi === 0x90 || hi === 0x80);
  if (PJ.midi.mode === 2 && ch !== PJ.midi.ch && !byCh) return;            // channel mode; mode 1 = omni
  if (PJ.midi.thru){ const o = outPort(); if (o) try { o.send(d); } catch(e){} }
  if (hi === 0x90 && d[2] > 0){
    const n = d[1], v = d[2];
    // firmware 0x2367: level = vel >> 4, +1 below 7
    let l = (v >> 4) & 7; if (l < 7) l++;
    if (n in TOMP.NOTE_MAP){
      // firmware voices 0-7 are the internal set, 8-15 the cartridge: here the bank on the pads (or bank n on channel n + 1)
      const v = TOMP.NOTE_MAP[n], b = byCh ? ch - 1 : v < 8 ? 0 : PJ.cartBank, i = byCh ? b * 8 + (v & 7) : v < 8 ? v : b * 8 + (v - 8);
      if (b < NB()){ ensureAudio(); padHitMidi(i, {l}); }
      return; }
    if (n === 61){ kitOf(UI.inst).rev = !kitOf(UI.inst).rev; save(); return; }            // reverse key
    if (n >= 62 && n <= 64){ kitOf(UI.inst).pan = n - 62; save(); renderIfTab('kit'); return; }   // pan L / C / R
    if (n >= 65 && n <= 96){ ensureAudio(); padHitMidi(UI.inst, {l, tn:n - 65}); return; }     // 32 tunings on 32 keys
    return;
  }
  if (hi === 0xC0){ if (UI.mode === 'song') PJ.song = d[1] % 100; else PJ.pat = d[1] % 100; fpRender(); renderPanel(); return; }
  if (hi === 0xE0){ const b = d[1] | d[2] << 7; kitOf(UI.inst).tn = clamp(Math.round(b / 16383 * 31), 0, 31); save(); renderIfTab('kit'); return; }
  if (hi === 0xB0){
    const cc = d[1], v = d[2];
    if (UI.learn){ PJ.midi.learn[cc] = UI.learn; toast('CC ' + cc + ' → ' + UI.learn); UI.learn = null; save(); renderPanel(); return; }
    if (PJ.midi.learn[cc]){ setLearn(PJ.midi.learn[cc], v / 127); return; }
    if (cc === 0 || cc === 32){ if (v < NB()){ PJ.bank = v; if (v > 0) PJ.cartBank = v; save(); fpRender(); renderIfTab('kit'); } }      // bank select
    else if (cc === 7){ PJ.engine.master = v / 127; pushParams(); knobDraw(); }
    else if (cc === 64 && v >= 64) footswitch();
    else if (cc === 120 || cc === 123){ if (node) node.port.postMessage({type:'panic'}); }
  }
}
function padHitMidi(i, ov){ const keep = UI.reverseArm; UI.reverseArm = false; padHit(i, ov); UI.reverseArm = keep; }
function realtime(b){
  const ext = PJ.midi.clockIn;
  if (b === 0xFA){ if (ext){ stop(); extStart(true); } return; }
  if (b === 0xFB){ if (ext) extStart(false); return; }
  if (b === 0xFC){ if (ext) stop(); return; }
  if (b === 0xF8 && ext && seq.playing && ctx){
    const now = ctx.currentTime; if (extClk.last) extClk.period = extClk.period * 0.8 + Math.min(0.2, now - extClk.last) * 0.2; extClk.last = now;
    // 24 PPQ in: a tick per clock; 48 / 96 PPQ in: a tick every 2 / 4 clocks
    seq.bpm = 60 / (extClk.period * ext);
    extClk.acc = (extClk.acc || 0) + PPQ / ext;
    while (extClk.acc >= 1 && seq.cur){ extClk.acc -= 1; processTick(now + 0.02); }
  }
}
async function extStart(reset){
  await ensureAudio(); seq.mode = UI.mode === 'song' ? 'song' : 'pattern'; seq.vol = 7;
  if (reset || !seq.cur){ buildPlan(); const n = nextSegment(); if (n == null) return; startPattern(n); }
  seq.playing = true; extClk.last = 0; status(); fpRender();
}
function footswitch(){
  switch (PJ.foot){
    case 0: seq.playing ? stop() : play(); break;
    case 1: PJ.pat = (PJ.pat + 1) % 100; break;
    case 2: nextBank(1); break;
    case 3: PJ.song = (PJ.song + 1) % 100; break;
    case 4: setTempo(PJ.tempo + 1); break;
    case 5: setTempo(PJ.tempo - 1); break;
  }
  fpRender();
}
// MIDI learn registry
const LEARN = {
  'Master volume': v => { PJ.engine.master = v; pushParams(); knobDraw(); },
  'Tempo': v => setTempo(Math.round(40 + v * 200)),
  'REV7 level': v => { PJ.fx.rev.level = v; pushParams(); },
  'REV7 time': v => { PJ.fx.rev.rt = 0.3 + v * 9.7; pushParams(); },
  'TC 2290 level': v => { PJ.fx.tc.level = v; pushParams(); },
  'TC 2290 feedback': v => { PJ.fx.tc.fb = v * 0.95; pushParams(); },
  'TC 2290 duck': v => { PJ.fx.tc.duck = v; pushParams(); },
  'Output filter': v => { PJ.engine.outFc = Math.round(3000 + v * 15000); pushParams(); },
  'Random kit (CC ≥ 64)': v => { if (v >= 0.5) randomKit(); },
  'Random effects (CC ≥ 64)': v => { if (v >= 0.5) randomFx(); }
};
for (let i = 0; i < 8; i++){
  LEARN[INST_NAMES[i] + ' tune'] = v => { kitOf(i).tn = Math.round(v * 31); save(); };
  LEARN[INST_NAMES[i] + ' volume'] = v => { kitOf(i).vol = Math.round(v * 7); save(); };
  LEARN[INST_NAMES[i] + ' REV7 send'] = v => { kitOf(i).rs = v; pushParams(); };
  LEARN[INST_NAMES[i] + ' TC send'] = v => { kitOf(i).ts = v; pushParams(); };
}
function setLearn(k, v){ if (LEARN[k]) LEARN[k](v); clearTimeout(setLearn.t); setLearn.t = setTimeout(() => renderPanel(), 120); }

/* ---------------- faceplate ---------------- */
const UI = {mode:'pattern', row:0, buf:'', inst:0, reverseArm:false, tab:'pattern', step:0, learn:null, dispOverride:null, res:16, lvl:7, songStep:0, metroAlways:false};
const ROWS = {
  pattern:['Pattern Number', 'Metronome', 'Error Correct', 'Erase Instrument', 'Improv', 'Stack', 'Reframe', 'Insert', 'Delete', 'Number of Measures', 'Time Signature', 'Copy/Append to', 'Erase Pattern'],
  song:['Song Number', 'Pattern Number', 'Sub Song Number', 'Start Repeat', 'End Repeat/Number', 'Tempo Change', 'Volume Change', 'Step Number', 'Delete', 'Initial Tempo', 'Human Factor', 'Copy/Append to', 'Erase Song'],
  control:['Instrument Tuning', 'Instrument Volume', 'Instrument Pan', 'Auto Repeat', 'Memory Status', 'Programmable Footswitch', 'Tape Load/Save', 'External Clock In', 'Clock Out', 'MIDI Channel Select', 'MIDI Mode', 'Data Dump', 'Options (bank)']};
const EXEC = {pattern:[3, 11, 12], song:[3, 8, 11, 12], control:[6, 11]};
const CLK_IN = [0, 24, 48, 96], CLK_OUT = [0, 0.5, 1, 1.5, 2, 3, 4, 6, 8, 12, 24];
// 7-segment codes from the firmware font at 0x3320 (gfedcba): 0-9, blank, n, o, P, -, F, i, L, r, C, ...
const SEG = {'0':0x3f, '1':0x06, '2':0x5b, '3':0x4f, '4':0x66, '5':0x6d, '6':0x7d, '7':0x07, '8':0x7f, '9':0x6f, ' ':0, 'n':0x54, 'o':0x5c, 'P':0x73, '-':0x40, 'F':0x71, 'i':0x04, 'L':0x38, 'r':0x50, 'C':0x39, 'U':0x3e, 'E':0x79, 'd':0x5e, 'y':0x6e, 'H':0x76, 'A':0x77, 'S':0x6d, 't':0x78, 'c':0x58, 'b':0x7c};
function rowValue(){
  const m = UI.mode, r = UI.row, p = getPat(PJ.pat);
  if (m === 'pattern') return [PJ.pat, PJ.rec.metro ? 1 : 0, TOMP.EC[PJ.rec.ec], 'E ', PJ.rec.improv, PJ.rec.stack ? 1 : 0, (UI.reframe || 0), UI.step + 1, UI.step + 1, p.meas, p.sig[0], UI.target != null ? UI.target : '--', 'E '][r];
  if (m === 'song'){ const s = PJ.songs[PJ.song], st = s && s.steps[UI.songStep];
    return [PJ.song, st && st.k === 'p' ? st.n : '--', st && st.k === 'sub' ? st.n : '--', 'E ', st && st.k === 'end' ? st.n : '--', st && st.k === 'tempo' ? st.v : '--', st && st.k === 'vol' ? st.v : '--', UI.songStep + 1, 'E ', s ? s.tempo : PJ.tempo, s ? s.human : 0, UI.target != null ? UI.target : '--', 'E '][r]; }
  const k = kitOf(UI.inst);
  return [k.tn, k.vol, ['L ', 'C ', 'r '][k.pan], PJ.rec.autoRepeat ? 1 : 0, Math.min(99, Math.round(memUsed() / 2300 * 100)), PJ.foot, 'tP', PJ.midi.clockIn, PJ.midi.clockOut === 0.5 ? '.5' : PJ.midi.clockOut === 1.5 ? '1.' : PJ.midi.clockOut, PJ.midi.ch, PJ.midi.mode, 'd ', PJ.bank][r];
}
function memUsed(){ return PJ.patterns.reduce((a, p) => a + (p ? p.ev.length : 0), 0) + PJ.songs.reduce((a, s) => a + (s ? s.steps.length : 0), 0); }
function dispText(){
  if (UI.dispOverride) return UI.dispOverride;
  if (UI.buf) return UI.buf.length === 1 ? ' ' + UI.buf : UI.buf.slice(-2);
  let v = rowValue(); if (typeof v === 'number'){ const big = v >= 100; v = String(v % 100).padStart(2, '0'); return big ? v + '.' : v; }
  return String(v).padEnd(2, ' ').slice(0, 3);
}
function segSvg(ch, dp){
  const c = SEG[ch] != null ? SEG[ch] : 0, on = b => c >> b & 1 ? '#ff2a14' : 'rgba(110,8,0,.28)';
  // a, b, c, d, e, f, g segments (bold, slightly slanted like the TOM LEDs)
  const P = ['M5,2 h11 l-2.5,3 h-6z', 'M17,3 l-1,11 l-2.6,-1.6 l.8,-7z', 'M15.8,16 l-1,11 l-2.8,-3 l.7,-6.4z', 'M3,28 h11 l-2.5,-3 h-6z', 'M3.2,16 l-1,11 l2.8,-3 l.7,-6.4z', 'M4.4,3 l-1,11 l2.6,-1.6 l.8,-7z', 'M4.6,15 l2.2,-1.6 h7 l1.8,1.6 l-2.2,1.6 h-7z'];
  return `<svg viewBox="0 0 22 31" preserveAspectRatio="none"><rect width="22" height="31" fill="#1a0201"/>${P.map((d, b) => `<path d="${d}" fill="${on(b)}"/>`).join('')}<circle cx="19.6" cy="28.4" r="1.5" fill="${dp ? '#ff2a14' : 'rgba(110,8,0,.28)'}"/></svg>`;
}
const FP = {
  pattern:[175, 66, 18, 16], song:[261, 66, 18, 16], control:[345, 69, 18, 16], up:[83, 144, 18, 17], down:[83, 172, 18, 17],
  reverse:[123, 235, 17, 16], cart:[172, 235, 17, 16], start:[79, 262, 26, 26], tup:[518, 147, 16, 15], tdown:[518, 173, 16, 15]};
const LEDS = {pattern:[175, 52], song:[261, 52], control:[345, 54], cart:[188, 235], rec:[80, 235], exec:[435, 195]};
const ROWY = [91, 100, 109, 118, 127, 136, 146, 155, 164, 174, 183, 193, 202];
const PADX = [227, 268, 312, 353, 395, 438, 480, 523];
const KEYS = [['1', 405, 91], ['2', 434, 91], ['3', 462, 91], ['4', 405, 118], ['5', 434, 118], ['6', 462, 118], ['7', 405, 146], ['8', 434, 146], ['9', 462, 146], ['<', 405, 173], ['0', 434, 173], ['>', 462, 173]];
// The faceplate photo was straightened (perspective-corrected and cropped to the housing). Every position on it is
// written in the original photo's 600 x 331 units and goes through the same homography to the straight image.
const FACE = {w:1800, h:916, H:[[0.001801397422, 8.7809512e-05, -0.048019708641], [-3.0839399e-05, 0.003664863858, -0.069696448602], [-3.0839399e-05, 0.000180510605, 1.0]]};
function warp(x, y){ const m = FACE.H, d = m[2][0] * x + m[2][1] * y + m[2][2]; return [(m[0][0] * x + m[0][1] * y + m[0][2]) / d, (m[1][0] * x + m[1][1] * y + m[1][2]) / d]; }
// sizes: the straight image spans about 562 x 286 of those units
const SX = 100 / 562, SY = 100 / 286;
const pct = (x, y) => { const [u, v] = warp(x, y); return `left:${(u * 100).toFixed(3)}%;top:${(v * 100).toFixed(3)}%`; };
function buildFP(){
  const fp = $('#fp');
  { // the 2-digit display (photo units 404..463 x 54..73) and the Master Volume knob (518, 87)
    const [a0, b0] = warp(404, 54), [a1, b1] = warp(463, 73), [kx, ky] = warp(518, 87), d = $('#disp').style, k = $('#knob').style;
    Object.assign(d, {left:a0 * 100 + '%', top:b0 * 100 + '%', width:(a1 - a0) * 100 + '%', height:(b1 - b0) * 100 + '%'});
    Object.assign(k, {left:kx * 100 + '%', top:ky * 100 + '%', width:22 * SX * 1.4 + '%'}); }
  const hs = (name, [x, y, w, hgt], fn, cls = '') => { const e = h('div', {className:'hs ' + cls, title:name, style:`${pct(x, y)};width:${w * SX}%;height:${hgt * SY}%`});
    let rep = 0;
    e.addEventListener('pointerdown', ev => { ev.preventDefault(); e.classList.add('dn'); ensureAudio(); fn(ev, true); if (/tempo/i.test(name)){ rep = setTimeout(function r(){ fn(ev, true); rep = setTimeout(r, 70); }, 400); } });
    const up = ev => { e.classList.remove('dn'); clearTimeout(rep); fn(ev, false); };
    e.addEventListener('pointerup', up); e.addEventListener('pointerleave', () => { e.classList.remove('dn'); clearTimeout(rep); });
    fp.append(e); return e; };
  hs('Pattern', FP.pattern, (e, d) => d && setMode('pattern'));
  hs('Song', FP.song, (e, d) => d && setMode('song'));
  hs('Control', FP.control, (e, d) => d && setMode('control'));
  hs('Function select up', FP.up, (e, d) => d && moveRow(-1));
  hs('Function select down', FP.down, (e, d) => d && moveRow(1));
  hs('Reverse', FP.reverse, (e, d) => { if (d){ UI.reverseArm = !UI.reverseArm; toast(UI.reverseArm ? 'Reverse: press a pad' : 'Reverse off'); } });
  // Cartridge steps through the banks: 00 internal, 01.. the loaded cartridges (all loaded at once)
  hs('Cartridge', FP.cart, (e, d) => { if (d) nextBank(1); });
  hs('Start/Stop', FP.start, (e, d) => d && startStop(), 'pad');
  hs('Tempo up', FP.tup, (e, d) => d && setTempo(PJ.tempo + 1, true));
  hs('Tempo down', FP.tdown, (e, d) => d && setTempo(PJ.tempo - 1, true));
  PADX.forEach((x, k) => { const el = hs('Pad ' + (k + 1), [x, 262, 26, 26], (e, d) => { const i = PJ.bank * 8 + k; if (d){ padHit(i); if (PJ.rec.autoRepeat) seq.held.add(i); } else seq.held.delete(i); }, 'pad'); el.dataset.pad = k; });
  KEYS.forEach(([k, x, y]) => hs('Key ' + k, [x, y, 17, 15], (e, d) => d && key(k)));
  for (const [k, [x, y]] of Object.entries(LEDS)) fp.append(h('i', {className:'led', id:'led-' + k, style:pct(x, y)}));
  ROWY.forEach((y, r) => fp.append(h('i', {className:'led', id:'row-' + r, style:pct(126, y)})));
  // knob
  const kn = $('#knob'); let sy = 0, sv = 0;
  kn.addEventListener('pointerdown', e => { kn.setPointerCapture(e.pointerId); sy = e.clientY; sv = PJ.engine.master; });
  kn.addEventListener('pointermove', e => { if (!kn.hasPointerCapture(e.pointerId)) return; PJ.engine.master = clamp(sv + (sy - e.clientY) / 150, 0, 1); knobDraw(); pushParams(); });
  kn.addEventListener('wheel', e => { e.preventDefault(); PJ.engine.master = clamp(PJ.engine.master - Math.sign(e.deltaY) * 0.03, 0, 1); knobDraw(); pushParams(); }, {passive:false});
  knobDraw();
  // big touch pads for phones
  const bp = $('#bigpads');
  for (let k = 0; k < 8; k++){ const bt = h('button', {}, ''); bt.dataset.big = k;
    bt.addEventListener('pointerdown', e => { e.preventDefault(); ensureAudio(); const i = PJ.bank * 8 + k; padHit(i); if (PJ.rec.autoRepeat) seq.held.add(i); bt.classList.add('hit'); });
    const up = () => { seq.held.delete(PJ.bank * 8 + k); bt.classList.remove('hit'); }; bt.addEventListener('pointerup', up); bt.addEventListener('pointerleave', up);
    bp.append(bt); }
}
function knobDraw(){ $('#knobI').style.transform = `rotate(${180 + (-135 + PJ.engine.master * 270)}deg)`; }
function setMode(m){ UI.mode = m; UI.row = 0; UI.buf = ''; UI.target = null; fpRender(); }
function moveRow(d){ UI.row = (UI.row + d + 13) % 13; UI.buf = ''; UI.target = null; fpRender(); }
function setTempo(v, show){ PJ.tempo = clamp(Math.round(v) || 120, 40, 240); seq.bpm = PJ.tempo; $('#hTempo').value = PJ.tempo; pushParams();
  if (show){ UI.dispOverride = String(PJ.tempo % 100).padStart(2, '0') + (PJ.tempo >= 100 ? '.' : ''); clearTimeout(setTempo.t); setTempo.t = setTimeout(() => { UI.dispOverride = null; fpRender(); }, 1200); }
  fpRender(); }
function startStop(){
  if (seq.playing){ stop(); return; }
  if (UI.mode === 'pattern' && UI.row >= 1 && UI.row <= 6){ seq.rec = true; }
  play(UI.mode === 'song');
}
function key(k){
  const m = UI.mode, r = UI.row, isExec = EXEC[m].includes(r);
  if (k === '<' || k === '>'){ nudge(k === '>' ? 1 : -1); fpRender(); return; }
  if (isExec && k === '0' && (UI.buf.length === 0 || UI.buf.length >= 2 || r !== 11)){ execute(); return; }
  if (isExec && r !== 11) return;
  UI.buf += k; if (UI.buf.length > digits()) UI.buf = k;
  const v = +UI.buf, n = digits();
  const done = UI.buf.length >= n || (n === 3 && UI.buf.length === 2 && v > 24);
  if (r === 11 && isExec){ UI.target = clamp(v, 0, 99); if (UI.buf.length >= 2) UI.buf = ''; fpRender(); return; }
  if (done){ setValue(v); UI.buf = ''; }
  fpRender();
}
// digits a row takes: tempo rows take 3, rows with a single-digit range take 1, the rest 2
function digits(){
  const m = UI.mode, r = UI.row;
  if (m === 'song' && (r === 9 || r === 5)) return 3;
  if (m === 'pattern' && (r === 1 || r === 5)) return 1;
  if (m === 'song' && r === 6) return 1;
  if (m === 'control' && [1, 2, 3, 5, 10].includes(r)) return 1;
  return 2;
}
function setValue(v){
  const m = UI.mode, r = UI.row, p = getPat(PJ.pat);
  if (m === 'pattern'){
    if (r === 0){ PJ.pat = clamp(v, 0, 99); if (seq.playing && seq.mode === 'pattern'){ seq.plan = [{pat:PJ.pat}]; seq.planI = 1; } }
    else if (r === 1) PJ.rec.metro = !!v; else if (r === 2){ const k = TOMP.EC.indexOf(v); if (k >= 0) PJ.rec.ec = k; }
    else if (r === 4) PJ.rec.improv = clamp(v, 0, 99); else if (r === 5) PJ.rec.stack = !!v;
    else if (r === 7 || r === 8) UI.step = Math.max(0, v - 1);
    else if (r === 9) resizePattern(p, clamp(v, 1, 99), p.sig);
    else if (r === 10) resizePattern(p, p.meas, [clamp(v, 1, 16), p.sig[1]]);
  } else if (m === 'song'){
    const s = PJ.songs[PJ.song] || (PJ.songs[PJ.song] = {tempo:PJ.tempo, human:0, steps:[]});
    const put = st => { if (UI.songStep >= s.steps.length){ s.steps.push(st); UI.songStep = s.steps.length - 1; } else s.steps[UI.songStep] = st; };
    if (r === 0) PJ.song = clamp(v, 0, 99);
    else if (r === 1) put({k:'p', n:clamp(v, 0, 99)}); else if (r === 2) put({k:'sub', n:clamp(v, 0, 99)});
    else if (r === 4) put({k:'end', n:clamp(v, 0, 99)}); else if (r === 5) put({k:'tempo', v:clamp(v, 40, 240)});
    else if (r === 6) put({k:'vol', v:clamp(v, 0, 7)}); else if (r === 7) UI.songStep = clamp(v - 1, 0, s.steps.length);
    else if (r === 9) s.tempo = clamp(v, 40, 240); else if (r === 10) s.human = clamp(v, 0, 99);
  } else {
    const k = kitOf(UI.inst);
    if (r === 0) k.tn = clamp(v, 0, 31); else if (r === 1) k.vol = clamp(v, 0, 7); else if (r === 2) k.pan = clamp(v, 0, 2);
    else if (r === 3) PJ.rec.autoRepeat = !!v; else if (r === 5) PJ.foot = clamp(v, 0, 5);
    else if (r === 7){ if (CLK_IN.includes(v)) PJ.midi.clockIn = v; } else if (r === 8){ if (CLK_OUT.includes(v)) PJ.midi.clockOut = v; }
    else if (r === 9) PJ.midi.ch = clamp(v, 1, 16); else if (r === 10) PJ.midi.mode = clamp(v, 1, 3);
    else if (r === 12 && v < NB()){ PJ.bank = v; if (v > 0) PJ.cartBank = v; toast('Bank ' + v + ': ' + bankName(v)); }
    if (r <= 2) playNow(UI.inst);
  }
  save(); pushParams(); renderPanel();
}
function nudge(d){
  const m = UI.mode, r = UI.row;
  if (m === 'pattern'){
    if (r === 2){ PJ.rec.ec = clamp(PJ.rec.ec + d, 0, TOMP.EC.length - 1); }
    else if (r === 6){ reframe(getPat(PJ.pat), d * ecTicks()); UI.reframe = (UI.reframe || 0) + d; }
    else if (r === 7 || r === 8){ const n = patLen(getPat(PJ.pat)) / ecTicks(); UI.step = (UI.step + d + n) % n; }
    else if (r === 10){ const p = getPat(PJ.pat); resizePattern(p, p.meas, [p.sig[0], p.sig[1] === 4 ? 8 : p.sig[1] === 8 ? 16 : 4]); toast('Time signature ' + p.sig.join('/')); }
    else if (r === 11) UI.target = clamp((UI.target == null ? PJ.pat : UI.target) + d, 0, 99);
    else { const v = rowValue(); if (typeof v === 'number') setValue(v + d); return; }
  } else if (m === 'song'){
    if (r === 7){ const s = PJ.songs[PJ.song]; UI.songStep = clamp(UI.songStep + d, 0, s ? s.steps.length : 0); }
    else if (r === 11) UI.target = clamp((UI.target == null ? PJ.song : UI.target) + d, 0, 99);
    else { const v = rowValue(); setValue((typeof v === 'number' ? v : 0) + d); return; }
  } else {
    if (r === 7){ PJ.midi.clockIn = CLK_IN[(CLK_IN.indexOf(PJ.midi.clockIn) + d + 4) % 4]; }
    else if (r === 8){ const k = CLK_OUT.indexOf(PJ.midi.clockOut); PJ.midi.clockOut = CLK_OUT[clamp(k + d, 0, CLK_OUT.length - 1)]; }
    else if (r === 12) nextBank(d);
    else { const v = kitOf(UI.inst), cur = [v.tn, v.vol, v.pan][r]; if (r <= 2){ setValue(cur + d); return; } const rv = rowValue(); if (typeof rv === 'number') setValue(rv + d); return; }
  }
  save(); renderPanel();
}
function execute(){
  const m = UI.mode, r = UI.row;
  if (m === 'pattern'){
    if (r === 3) toast('Erase Instrument: press the pad to erase');
    if (r === 11){ const t = UI.target; if (t == null || t === PJ.pat){ toast('Enter a target pattern number first'); return; } copyAppendPattern(PJ.pat, t); }
    if (r === 12){ PJ.patterns[PJ.pat] = {meas:1, sig:[4, 4], ev:[]}; toast('Pattern ' + PJ.pat + ' erased'); }
  } else if (m === 'song'){
    const s = PJ.songs[PJ.song] || (PJ.songs[PJ.song] = {tempo:PJ.tempo, human:0, steps:[]});
    if (r === 3){ s.steps.splice(UI.songStep, 0, {k:'start'}); toast('Start repeat inserted'); }
    if (r === 8){ s.steps.splice(UI.songStep, 1); toast('Step deleted'); }
    if (r === 11){ const t = UI.target; if (t == null || t === PJ.song){ toast('Enter a target song first'); return; } const src = JSON.parse(JSON.stringify(s)); if (PJ.songs[t]){ PJ.songs[t].steps.push(...src.steps); toast('Appended to song ' + t); } else { PJ.songs[t] = src; toast('Copied to song ' + t); } }
    if (r === 12){ PJ.songs[PJ.song] = null; UI.songStep = 0; toast('Song ' + PJ.song + ' erased'); }
  } else {
    if (r === 6) saveProjectFile();
    if (r === 11) sendDump();
  }
  UI.buf = ''; UI.target = null; save(); fpRender(); renderPanel();
}
function copyAppendPattern(a, b){
  const src = getPat(a), dst = PJ.patterns[b];
  if (!dst || !dst.ev.length){ PJ.patterns[b] = JSON.parse(JSON.stringify(src)); toast('Copied to pattern ' + b); return; }
  if (dst.sig[0] !== src.sig[0] || dst.sig[1] !== src.sig[1]){ toast('Time signatures differ'); return; }
  const off = patLen(dst), m = clamp(dst.meas + src.meas, 1, 99); dst.ev = dst.ev.concat(src.ev.map(e => ({...e, t:e.t + off}))); dst.meas = m; dst.ev = dst.ev.filter(e => e.t < patLen(dst));
  toast('Appended to pattern ' + b);
}
function resizePattern(p, meas, sig){ p.meas = meas; p.sig = sig; const L = patLen(p); p.ev = p.ev.filter(e => e.t < L); }
function reframe(p, d){ const L = patLen(p); p.ev.forEach(e => e.t = ((e.t + d) % L + L) % L); p.ev.sort((a, b) => a.t - b.t); }
function nextBank(d){
  PJ.bank = (PJ.bank + d + NB()) % NB(); if (PJ.bank > 0) PJ.cartBank = PJ.bank; save();
  UI.dispOverride = String(PJ.bank).padStart(2, '0'); clearTimeout(nextBank.t); nextBank.t = setTimeout(() => { UI.dispOverride = null; fpRender(); }, 1200);
  toast('Bank ' + String(PJ.bank).padStart(2, '0') + ': ' + bankName(PJ.bank)); fpRender(); renderIfTab('kit');
}
let padFlash = new Array(8).fill(0);
function flashPad(i){ const k = i & 7; if ((i >> 3) !== PJ.bank) return; const el = document.querySelector(`#fp [data-pad="${k}"]`); if (!el) return; el.classList.add('hit'); clearTimeout(padFlash[k]); padFlash[k] = setTimeout(() => el.classList.remove('hit'), 90); }
function fpRender(){
  const L = (id, on) => { const e = document.getElementById(id); if (e) e.classList.toggle('on', !!on); };
  L('led-pattern', UI.mode === 'pattern'); L('led-song', UI.mode === 'song'); L('led-control', UI.mode === 'control');
  L('led-cart', PJ.bank > 0); L('led-rec', seq.rec || (seq.playing && Math.floor((seq.tick || 0) / PPQ) % 2 === 0)); L('led-exec', EXEC[UI.mode].includes(UI.row));
  for (let r = 0; r < 13; r++) L('row-' + r, r === UI.row);
  const t = dispText(); const chars = []; for (const c of t){ if (c === '.' && chars.length) chars[chars.length - 1].dp = true; else chars.push({c, dp:false}); }
  while (chars.length < 2) chars.unshift({c:' ', dp:false});
  $('#disp').innerHTML = chars.slice(-2).map(x => segSvg(x.c, x.dp)).join('');
  const inst = slotLabel(UI.inst);
  document.querySelectorAll('#bigpads button').forEach((b, k) => { const i = PJ.bank * 8 + k; b.textContent = SNDNAME[i] || (PJ.bank > 0 ? 'Trigger Out' : INST_NAMES[i]); });
  $('#fpinfo').innerHTML = `<span><b>${UI.mode.toUpperCase()}</b> · ${ROWS[UI.mode][UI.row]}</span><span>Pattern <b>${PJ.pat}</b></span><span>Song <b>${PJ.song}</b></span><span>Instrument <b>${inst}</b></span><span>Bank <b>${String(PJ.bank).padStart(2, '0')} ${bankName(PJ.bank)}</b> of ${NB()}</span>` + (UI.reverseArm ? '<span><b>REVERSE armed</b></span>' : '');
  $('#bPlay').classList.toggle('on', seq.playing); $('#bPlay').textContent = seq.playing ? '■' : '▶'; $('#bRec').classList.toggle('on', seq.rec);
}
function status(){ $('#stat').textContent = (ctx ? (ctx.sampleRate / 1000).toFixed(1) + ' kHz' : 'audio off') + ' · ' + (midi ? 'MIDI ' + midi.inputs.size + '/' + midi.outputs.size : 'MIDI off') + (PJ.midi.clockIn ? ' · ext clock' : ''); }
setInterval(() => { if (seq.playing){ fpRender(); if (UI.tab === 'pattern') drawPlayhead(); } }, 60);

/* ---------------- keyboard ---------------- */
document.addEventListener('keydown', e => {
  if (e.target.matches('input,select,textarea') || e.repeat && !/Arrow/.test(e.key)) return;
  const pads = 'asdfghjk'.indexOf(e.key.toLowerCase());
  if (pads >= 0){ ensureAudio(); padHit(PJ.bank * 8 + pads); return; }
  if (e.key === ' '){ e.preventDefault(); ensureAudio(); startStop(); }
  else if (/^[0-9]$/.test(e.key)) key(e.key);
  else if (e.key === 'ArrowLeft') key('<'); else if (e.key === 'ArrowRight') key('>');
  else if (e.key === 'ArrowUp'){ e.preventDefault(); moveRow(-1); } else if (e.key === 'ArrowDown'){ e.preventDefault(); moveRow(1); }
  else if (e.key === 'r'){ seq.rec = !seq.rec; fpRender(); }
});

/* ---------------- file I/O ---------------- */
function download(name, data, type){
  const blob = new Blob([data], {type});
  if (window.AndroidTom){
    // the Android app has no browser downloads: hand the file over, it goes to Downloads/Sequential Tom
    const r = new FileReader(); r.onload = () => { const where = AndroidTom.save(String(r.result).split(',')[1], name, type || 'application/octet-stream'); toast(where.startsWith('error') ? 'Save failed: ' + where.slice(7) : 'Saved to ' + where, 4000); }; r.readAsDataURL(blob); return;
  }
  const a = h('a', {href:URL.createObjectURL(blob), download:name}); document.body.append(a); a.click(); setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 2000); }
function exportable(){ const o = JSON.parse(JSON.stringify(PJ)); for (const p of o.patterns) if (p) p.ev.forEach(e => delete e._skip);
  o.bankNames = PJ.banks.map((id, b) => bankName(b));        // lets the plugin find the same carts by name
  return o; }
function saveProjectFile(){ download('tom-project.json', JSON.stringify(exportable()), 'application/json'); toast('Project saved'); }
function loadDump(obj){
  if (!obj || !Array.isArray(obj.patterns) || !Array.isArray(obj.songs)){ toast('Not a TOM project'); return; }
  let np; try { np = sanitizeProject({v:1, ...obj}); to24(np); } catch(e){ toast('Bad project file'); return; }
  const old = PJ; PJ = np;
  try { if (ROM.carts.length){ migrate(); syncBanks(); } pushParams(); assignSounds(); render(); }
  catch(e){ console.error(e); PJ = old; pushParams(); assignSounds(); render(); toast('Could not load that project: ' + e.message); return; }
  save(); toast('Data loaded');
}
function sendDump(){
  const syx = SMF.sysexPack({...exportable(), midi:undefined});
  const o = outPort(); if (o){ try { o.send(syx); toast('Data dump sent (' + syx.length + ' bytes)'); } catch(e){ toast('Dump failed: ' + e.message); } }
  else { download('tom-dump.syx', syx, 'application/octet-stream'); toast('No MIDI out: saved tom-dump.syx'); }
}
$('#fProj').onchange = async e => { const f = e.target.files[0]; e.target.value = ''; if (!f) return; const b = new Uint8Array(await f.arrayBuffer());
  if (b[0] === 0xF0){ const o = SMF.sysexUnpack(b); if (o) loadDump(o); else toast('Not a TOM web dump'); } else { try { loadDump(JSON.parse(new TextDecoder().decode(b))); } catch(err){ toast('Bad project file'); } } };

// timeline: pattern (loops) or song -> {hits:[{tick, t, i, l, tn, p, r}], tempos:[{tick, bpm}], sigs, len, secs}
function timeline(scope, loops){
  let plan; if (scope === 'song') plan = expandSong(PJ.song); else plan = Array.from({length:loops}, () => ({pat:PJ.pat}));
  let bpm = scope === 'song' && PJ.songs[PJ.song] ? PJ.songs[PJ.song].tempo : PJ.tempo, vol = 7, tick = 0, sec = 0;
  const hits = [], tempos = [{tick:0, bpm}], sigs = []; let lastSig = '';
  for (const x of plan){
    if (x.tempo){ bpm = x.tempo; tempos.push({tick, bpm}); continue; }
    if (x.vol != null){ vol = x.vol; continue; }
    const p = getPat(x.pat), L = patLen(p), sg = p.sig.join('/');
    if (sg !== lastSig){ sigs.push({tick, n:p.sig[0], d:p.sig[1]}); lastSig = sg; }
    const dt = 60 / (bpm * PPQ);
    for (const e of p.ev){ let l = e.l; if (vol < 7) l = Math.round(l * (vol + 1) / 8); hits.push({tick:tick + e.t, t:sec + e.t * dt, ...hitParams(e.i, {l, tn:e.tn, p:e.p, r:e.r})}); }
    tick += L; sec += L * dt;
  }
  return {hits, tempos, sigs, len:tick, secs:sec};
}
function exportMidi(scope, loops, ppq, format, perInst){
  const tl = timeline(scope, loops), k = ppq / PPQ, tracks = [];
  const mk = (name, filter) => ({name, ch:9, notes:tl.hits.filter(filter).map(x => ({t:Math.round(x.tick * k), d:Math.max(1, Math.round(ppq / 8)), n:outNote(x.i), v:Math.min(127, (x.l + 1) * 16 - 1)}))});
  if (perInst && format === 1){ for (const i of [...new Set(tl.hits.map(x => x.i))].sort((a, b) => a - b)){ const tr = mk('B' + String(i >> 3).padStart(2, '0') + ' ' + slotLabel(i), x => x.i === i); tr.ch = PJ.midi.bankCh ? (i >> 3) & 15 : 9; tracks.push(tr); } }
  else tracks.push(mk('TOM drums', () => true));
  const bytes = SMF.write({ppq, format, title:'TOM ' + (scope === 'song' ? 'song ' + PJ.song : 'pattern ' + PJ.pat), tempos:tl.tempos.map(x => ({t:Math.round(x.tick * k), bpm:x.bpm})), sigs:tl.sigs.map(x => ({t:Math.round(x.tick * k), n:x.n, d:x.d})), tracks});
  download(`tom-${scope}-${scope === 'song' ? PJ.song : PJ.pat}-${ppq}ppq.mid`, bytes, 'audio/midi'); toast('MIDI file saved (' + ppq + ' PPQ, format ' + format + ')');
}
function importMidi(buf, opts){
  const m = SMF.read(buf), k = PPQ / m.ppq, notes = [];
  for (const tr of m.tracks) for (const n of tr.notes){
    // tracks exported per sound are named 'Bnn ...': that keeps the bank, beyond the 16 MIDI channels
    const tb = /^B(\d\d) /.exec(tr.name || ''), forced = tb ? +tb[1] : null;
    let v = TOMP.NOTE_MAP[n.n];
    if (v == null && opts.chromatic){ v = n.n % 8; }
    if (v == null) continue;
    // banks on channels: channel n + 1 is bank n; otherwise cart voices go to the bank on the pads
    const byBank = forced != null || PJ.midi.bankCh, b = forced != null ? forced : PJ.midi.bankCh ? n.ch : v < 8 ? 0 : PJ.cartBank;
    if (b >= NB()) continue;
    const i = byBank ? b * 8 + (v & 7) : v < 8 ? v : b * 8 + (v - 8);
    let l = (n.v >> 4) & 7; if (l < 7) l++;
    notes.push({t:n.t * k, i, l});
  }
  if (!notes.length){ toast('No drum notes found (GM drum notes 35-60 map to the TOM voices)'); return; }
  const sig = m.sigs[0] ? [m.sigs[0].n, m.sigs[0].d] : [4, 4], ml = sig[0] * WHOLE / sig[1];
  const g = opts.quant ? ecTicks() : 1;
  notes.forEach(n => n.t = Math.round(n.t / g) * g);
  const total = Math.max(1, Math.ceil((notes.reduce((a, n) => Math.max(a, n.t), 0) + 1) / ml));
  if (m.tempos[0]) setTempo(m.tempos[0].bpm);
  if (opts.asSong && total > opts.chunk){
    const chunk = opts.chunk, need = Math.ceil(total / chunk), free = [];
    for (let p = PJ.pat; p < 100 && free.length < need; p++) if (!PJ.patterns[p] || !PJ.patterns[p].ev.length) free.push(p);
    if (free.length < need){ toast('Not enough empty patterns from ' + PJ.pat); return; }
    let si = PJ.songs.findIndex(s => !s); if (si < 0) si = PJ.song;
    const steps = [];
    free.forEach((pn, c) => { const from = c * chunk * ml, to = from + chunk * ml; PJ.patterns[pn] = {meas:Math.min(chunk, total - c * chunk), sig, ev:notes.filter(n => n.t >= from && n.t < to).map(n => ({...n, t:n.t - from}))}; steps.push({k:'p', n:pn}); });
    PJ.songs[si] = {tempo:PJ.tempo, human:0, steps}; PJ.song = si;
    toast(`Imported ${notes.length} notes into patterns ${free[0]}-${free[free.length - 1]} and song ${si}`);
  } else {
    const meas = Math.min(99, total);
    PJ.patterns[PJ.pat] = {meas, sig, ev:notes.filter(n => n.t < meas * ml).sort((a, b) => a.t - b.t)};
    toast(`Imported ${notes.length} notes into pattern ${PJ.pat} (${meas} measures)`);
  }
  save(); render();
}
async function renderWav(scope, loops, rate, bits, tail){
  const tl = timeline(scope, loops); if (!tl.hits.length){ toast('Nothing to render'); return; }
  const frames = Math.ceil((tl.secs + tail) * rate);
  toast('Rendering…', 4000);
  const oc = new OfflineAudioContext(2, frames, rate);
  await oc.audioWorklet.addModule('worklet.js');
  const em = engineMsg();
  const nd = new AudioWorkletNode(oc, 'tom-engine', {numberOfInputs:0, outputChannelCount:[2], processorOptions:{sounds:SND.map(s => s || new Uint8Array(0)), params:em, events:tl.hits.map(x => ({f:Math.round(x.t * rate), i:x.i, l:x.l, tn:x.tn, p:x.p, r:x.r, rs:x.rs, ts:x.ts}))}});
  nd.connect(oc.destination);
  const buf = await oc.startRendering();
  download(`tom-${scope}-${rate}-${bits}.wav`, wav(buf, bits), 'audio/wav'); toast('WAV saved (' + rate + ' Hz, ' + bits + (bits === 32 ? '-bit float' : '-bit') + ')');
}
function wav(buf, bits){
  const ch = buf.numberOfChannels, n = buf.length, bps = bits / 8, fl = bits === 32, data = new ArrayBuffer(44 + n * ch * bps), v = new DataView(data);
  const w = (o, s) => [...s].forEach((c, i) => v.setUint8(o + i, c.charCodeAt(0)));
  w(0, 'RIFF'); v.setUint32(4, 36 + n * ch * bps, true); w(8, 'WAVE'); w(12, 'fmt '); v.setUint32(16, 16, true); v.setUint16(20, fl ? 3 : 1, true); v.setUint16(22, ch, true);
  v.setUint32(24, buf.sampleRate, true); v.setUint32(28, buf.sampleRate * ch * bps, true); v.setUint16(32, ch * bps, true); v.setUint16(34, bits, true); w(36, 'data'); v.setUint32(40, n * ch * bps, true);
  const C = [...Array(ch)].map((_, c) => buf.getChannelData(c)); let o = 44;
  for (let i = 0; i < n; i++) for (let c = 0; c < ch; c++){ const s = clamp(C[c][i], -1, 1);
    if (fl) v.setFloat32(o, s, true); else if (bits === 16) v.setInt16(o, Math.round(s * 32767), true); else { const x = Math.round(s * 8388607); v.setUint8(o, x & 255); v.setUint8(o + 1, x >> 8 & 255); v.setUint8(o + 2, x >> 16 & 255); }
    o += bps; }
  return data;
}
function cartWav(si){
  // export one ROM sound as a WAV at its native clock (decoded through the AM6070 law)
  const b = SND[si]; if (!b) return; const rate = Math.round(PJ.engine.clock * Math.pow(2, (kitOf(si).tn - 16) / 16));
  const fake = {numberOfChannels:1, length:b.length, sampleRate:rate, getChannelData:() => Float32Array.from(b, x => TOMROM.LAW[x])};
  download((SNDNAME[si] || 'sound').replace(/\W+/g, '_') + '.wav', wav(fake, 16), 'audio/wav');
}

/* ---------------- panels ---------------- */
const TABS = [['pattern', 'Pattern'], ['song', 'Song'], ['kit', 'Kit'], ['mixer', 'Mixer'], ['fx', 'FX'], ['random', 'Random'], ['midi', 'MIDI'], ['files', 'Files'], ['about', 'Info']];
function render(){ fpRender(); renderTabs(); renderPanel(); status(); $('#hTempo').value = PJ.tempo; knobDraw(); }
function renderTabs(){ if (window.Lay) Lay.keys(); }
function renderIfTab(t){ if (UI.tab === t) renderPanel(); }
const sel = (opts, val, onch) => { const s = h('select', {on:{change:e => onch(e.target.value)}}); for (const o of opts){ const [v, t] = Array.isArray(o) ? o : [o, o]; s.append(h('option', {value:v, selected:String(v) === String(val)}, t)); } return s; };
// number fields: integers unless the step says otherwise; empty or junk input puts the old value back
const num = (val, min, max, onch, step = 1) => h('input', {type:'number', min, max, step, value:val, on:{change:e => {
  let v = parseFloat(e.target.value); if (!isFinite(v)){ e.target.value = val; return; }
  v = clamp(step >= 1 ? Math.round(v) : Math.round(v / step) * step, min, max); val = v; e.target.value = v; onch(v); }}});
const rng = (label, val, min, max, step, onch, fmt = v => v) => { const sp = h('span', {}, fmt(val));
  return h('label', {}, label + ' ', sp, h('input', {type:'range', min, max, step, value:val, on:{input:e => { sp.textContent = fmt(+e.target.value); onch(+e.target.value); }}})); };
const chk = (label, val, onch) => h('label', {}, h('input', {type:'checkbox', checked:!!val, on:{change:e => onch(e.target.checked)}}), label);
const btn = (t, f, on) => h('button', {className:on ? 'on' : '', on:{click:f}}, t);
function renderPanel(){
  const P = $('#panel'); P.innerHTML = '';
  ({pattern:panelPattern, song:panelSong, kit:panelKit, fx:panelFx, random:panelRandom, mixer:panelMixer, midi:panelMidi, files:panelFiles, about:panelAbout})[UI.tab](P);
  if (window.Lay) Lay.paginate();             // no scrolling: pour the page onto numbered pages
}
let gridCells = null;
function panelPattern(P){
  const p = getPat(PJ.pat), L = patLen(p);
  P.append(h('div', {className:'row'},
    h('label', {}, 'Pattern', num(PJ.pat, 0, 99, v => { PJ.pat = v; if (seq.playing && seq.mode === 'pattern'){ seq.plan = [{pat:v}]; seq.planI = 1; } save(); render(); })),
    h('label', {}, 'Measures', num(p.meas, 1, 99, v => { resizePattern(p, v, p.sig); save(); renderPanel(); })),
    h('label', {}, 'Time sig', num(p.sig[0], 1, 16, v => { resizePattern(p, p.meas, [v, p.sig[1]]); save(); renderPanel(); }), '/', sel([2, 4, 8, 16], p.sig[1], v => { resizePattern(p, p.meas, [p.sig[0], +v]); save(); renderPanel(); })),
    h('label', {}, 'Error correct 1/', sel(TOMP.EC.map((v, i) => [i, v]), PJ.rec.ec, v => { PJ.rec.ec = +v; save(); fpRender(); })),
    h('label', {}, 'Grid', sel([[8, '1/8'], [12, '1/8T'], [16, '1/16'], [24, '1/16T'], [32, '1/32'], [48, '1/32T'], [96, '1/96']], UI.res, v => { UI.res = +v; renderPanel(); })),
    h('label', {}, 'Level', sel([7, 6, 5, 4, 3, 2, 1, 0], UI.lvl, v => UI.lvl = +v))));
  P.append(h('div', {className:'row'},
    chk('Metronome', PJ.rec.metro, v => { PJ.rec.metro = v; save(); }), h('label', {}, 'Click', sel([...SND.keys()].filter(i => SND[i]).map(i => [i, slotLabel(i)]), PJ.rec.clickInst, v => { PJ.rec.clickInst = +v; save(); })), chk('Click on play', UI.metroAlways, v => UI.metroAlways = v),
    chk('Quantize', PJ.rec.quant, v => { PJ.rec.quant = v; save(); }), chk('Stack', PJ.rec.stack, v => { PJ.rec.stack = v; save(); }), chk('Auto repeat', PJ.rec.autoRepeat, v => { PJ.rec.autoRepeat = v; save(); }),
    h('label', {}, 'Improv %', num(PJ.rec.improv, 0, 99, v => { PJ.rec.improv = v; save(); }))));
  P.append(h('div', {className:'row'},
    btn('◀ Reframe', () => { reframe(p, -ecTicks()); save(); renderPanel(); }), btn('Reframe ▶', () => { reframe(p, ecTicks()); save(); renderPanel(); }),
    btn('Copy/Append to…', () => { const t = prompt('Target pattern (0-99)'); if (t != null && t !== '') { copyAppendPattern(PJ.pat, clamp(+t, 0, 99)); save(); renderPanel(); } }),
    btn('Double', () => { const ev = p.ev.map(e => ({...e, t:e.t + L})); if (p.meas * 2 <= 99){ p.meas *= 2; p.ev = p.ev.concat(ev); save(); renderPanel(); } }),
    btn('Erase pattern', () => { if (confirm('Erase pattern ' + PJ.pat + '?')){ PJ.patterns[PJ.pat] = {meas:1, sig:[4, 4], ev:[]}; save(); renderPanel(); } })));
  // grid
  const step = WHOLE / UI.res, cols = Math.round(L / step), beat = WHOLE / p.sig[1], ml = L / p.meas;
  const tbl = h('table'); gridCells = [];
  // rows: the internal set, the bank on the pads, and every bank this pattern uses
  const used = new Set(p.ev.map(e => e.i)), banks = new Set([0, PJ.bank, PJ.cartBank, ...[...used].map(i => i >> 3)].filter(b => b < NB()));
  const rows = []; for (const b of [...banks].sort((x, y) => x - y)) for (let k = 0; k < 8; k++){ const i = b * 8 + k; if (b === 0 || SND[i] || used.has(i)) rows.push(i); }
  for (const i of rows){
    const tr = h('tr'); tr.append(h('th', {className:UI.inst === i ? 'sel' : '', on:{click:() => { UI.inst = i; playNow(i); renderPanel(); fpRender(); }}}, (i >= 8 ? String(i >> 3).padStart(2, '0') + ' ' : '') + slotLabel(i)));
    for (let c = 0; c < cols; c++){
      const t0 = c * step, t1 = t0 + step, ev = p.ev.filter(e => e.i === i && e.t >= t0 && e.t < t1);
      const td = h('td', {className:(t0 % beat === 0 ? 'beat ' : '') + (t0 % ml === 0 && c ? 'bar ' : '') + (ev.length ? 'n' : '')});
      if (ev.length) td.style.opacity = 0.35 + ev[0].l / 7 * 0.65;
      td.title = ev.length ? `level ${ev[0].l}${ev[0].tn != null ? ', tune ' + ev[0].tn : ''}` : '';
      td.onclick = e => { if (ev.length && !e.shiftKey) p.ev = p.ev.filter(x => !ev.includes(x)); else if (ev.length) ev[0].l = (ev[0].l + 6) % 8; else { p.ev.push({t:t0, i, l:UI.lvl}); p.ev.sort((a, b) => a.t - b.t); ensureAudio(); playNow(i, {l:UI.lvl}); }
        if (seq.cur && seq.cur.n === PJ.pat) startPatternKeep(); save(); renderPanel(); };
      tr.append(td); gridCells.push({td, c});
    }
    tbl.append(tr);
  }
  P.append(h('div', {className:'grid'}, tbl));
  P.append(h('p', {className:'muted'}, `${p.ev.length} notes · ${p.meas} × ${p.sig.join('/')} · ${L} ticks at 24 PPQ (one tick = a 1/96 note, the TOM's finest step). Click adds, click again removes, shift-click changes the level. Keys A S D F G H J K play the pads, space starts, R toggles record.`));
  gridCells.step = step;
}
function drawPlayhead(){
  if (!gridCells || !seq.cur || seq.cur.n !== PJ.pat) return;
  const c = Math.floor(nowTick() / gridCells.step);
  for (const g of gridCells) g.td.classList.toggle('ph', g.c === c);
}
function panelSong(P){
  const s = PJ.songs[PJ.song];
  P.append(h('div', {className:'row'},
    h('label', {}, 'Song', num(PJ.song, 0, 99, v => { PJ.song = v; UI.songStep = 0; save(); render(); })),
    s ? h('label', {}, 'Initial tempo', num(s.tempo, 40, 240, v => { s.tempo = v; save(); })) : null,
    s ? h('label', {}, 'Human factor %', num(s.human, 0, 99, v => { s.human = v; save(); })) : null,
    chk('Loop song', PJ.songLoop, v => { PJ.songLoop = v; save(); }),
    btn('▶ Play song', () => { stop(); UI.mode = 'song'; play(true); }),
    s ? btn('Erase song', () => { if (confirm('Erase song ' + PJ.song + '?')){ PJ.songs[PJ.song] = null; save(); renderPanel(); } }) : btn('New song', () => { PJ.songs[PJ.song] = {tempo:PJ.tempo, human:0, steps:[]}; save(); renderPanel(); })));
  if (!s) return;
  const list = h('div', {className:'steps'});
  const desc = x => ({p:'Pattern ' + x.n + (PJ.patterns[x.n] ? ` (${PJ.patterns[x.n].meas} meas)` : ' (empty)'), sub:'Sub song ' + x.n, start:'Start repeat', end:'End repeat × ' + (x.n || '∞'), tempo:'Tempo → ' + x.v, vol:'Volume → ' + x.v})[x.k];
  s.steps.forEach((x, k) => list.append(h('div', {className:UI.songStep === k ? 'cur' : '', on:{click:() => { UI.songStep = k; renderPanel(); }}},
    h('b', {}, String(k + 1).padStart(2, '0')), h('span', {}, desc(x)),
    x.k !== 'start' ? num(x.n != null ? x.n : x.v, x.k === 'tempo' ? 40 : 0, x.k === 'tempo' ? 240 : x.k === 'vol' ? 7 : 99, v => { if (x.n != null) x.n = v; else x.v = v; save(); }) : null,
    btn('↑', e => { e.stopPropagation(); if (k){ s.steps.splice(k - 1, 0, s.steps.splice(k, 1)[0]); save(); renderPanel(); } }),
    btn('✕', e => { e.stopPropagation(); s.steps.splice(k, 1); save(); renderPanel(); }))));
  P.append(list);
  const ins = st => { s.steps.splice(Math.min(UI.songStep + 1, s.steps.length), 0, st); UI.songStep = Math.min(UI.songStep + 1, s.steps.length - 1); save(); renderPanel(); };
  P.append(h('div', {className:'row'}, h('span', {className:'muted'}, 'Insert after the selected step:'),
    btn('+ Pattern', () => ins({k:'p', n:PJ.pat})), btn('+ Start repeat', () => ins({k:'start'})), btn('+ End repeat', () => ins({k:'end', n:2})),
    btn('+ Tempo', () => ins({k:'tempo', v:PJ.tempo})), btn('+ Volume', () => ins({k:'vol', v:7})), btn('+ Sub song', () => ins({k:'sub', n:0}))));
  const tl = timeline('song', 1); P.append(h('p', {className:'muted'}, `${s.steps.length} steps · plays ${tl.len / PPQ} beats, ${tl.secs.toFixed(1)} s`));
}
function soundSelect(i){
  const s = h('select', {on:{change:e => { kitOf(i).src = e.target.value; assignSounds(); save(); renderPanel(); fpRender(); ensureAudio().then(() => playNow(i)); }}});
  const def = i < 8 ? 'Internal ' + (i + 1) : 'bank ' + (i >> 3) + ' pad ' + ((i & 7) + 1);
  s.append(h('option', {value:'', selected:!kitOf(i).src}, 'Default (' + def + ')'));
  for (const c of ROM.carts){ const g = h('optgroup', {label:c.name});
    c.sounds.forEach((sn, k) => g.append(h('option', {value:c.id + '/' + k, selected:kitOf(i).src === c.id + '/' + k}, sn.name + ' · ' + sn.bytes.length + ' B'))); s.append(g); }
  return s;
}
function panelKit(P){
  const kb = UI.kitBank != null && UI.kitBank < NB() ? UI.kitBank : PJ.bank;
  P.append(h('div', {className:'row'},
    h('label', {}, 'Kit preset', sel(Object.keys(TOMP.KITS), PJ.kitName, v => { PJ.kitName = v; const src = PJ.kit.map(k => k && k.src); PJ.kit = []; src.forEach((x, i) => { if (x) kitOf(i).src = x; }); assignSounds(); pushParams(); renderPanel(); })),
    h('label', {}, 'Bank', sel([...Array(NB()).keys()].map(b => [b, String(b).padStart(2, '0') + ' ' + bankName(b) + (b === PJ.bank ? '  (on the pads)' : '')]), kb, v => { UI.kitBank = +v; renderPanel(); })),
    kb !== PJ.bank ? btn('Put this bank on the pads', () => { PJ.bank = kb; if (kb > 0) PJ.cartBank = kb; save(); fpRender(); renderPanel(); }) : null));
  const t = h('table', {className:'kit'});
  t.append(h('tr', {}, ...['Pad', 'Sound', 'Tune (0-31)', 'Vol', 'Pan', 'Rev', 'REV7', 'TC', ''].map(x => h('th', {}, x))));
  for (let k8 = 0; k8 < 8; k8++){
    const i = kb * 8 + k8, k = kitOf(i), rate = Math.round(PJ.engine.clock * Math.pow(2, (k.tn - 16) / 16));
    const rl = h('span', {className:'muted'}, ' ' + (rate / 1000).toFixed(1) + 'k');
    t.append(h('tr', {},
      h('td', {}, h('b', {}, String(kb).padStart(2, '0') + '·' + (k8 + 1)), h('div', {className:'muted'}, kb === 0 ? INST_NAMES[k8] : 'cart pad')),
      h('td', {}, soundSelect(i), h('div', {className:'muted'}, SND[i] ? SND[i].length + ' bytes' : 'empty')),
      h('td', {}, h('input', {type:'range', min:0, max:31, value:k.tn, on:{input:e => { k.tn = +e.target.value; rl.textContent = ' ' + (PJ.engine.clock * Math.pow(2, (k.tn - 16) / 16) / 1000).toFixed(1) + 'k'; save(); }, change:() => playNow(i)}}), rl),
      h('td', {}, sel([0, 1, 2, 3, 4, 5, 6, 7], k.vol, v => { k.vol = +v; save(); playNow(i); })),
      h('td', {}, sel([[0, 'L'], [1, 'C'], [2, 'R']], k.pan, v => { k.pan = +v; save(); playNow(i); })),
      h('td', {}, h('input', {type:'checkbox', checked:k.rev, on:{change:e => { k.rev = e.target.checked; save(); playNow(i); }}})),
      h('td', {}, h('input', {type:'range', min:0, max:1, step:0.01, value:k.rs, on:{input:e => { k.rs = +e.target.value; save(); }}})),
      h('td', {}, h('input', {type:'range', min:0, max:1, step:0.01, value:k.ts, on:{input:e => { k.ts = +e.target.value; save(); }}})),
      h('td', {}, btn('▶', () => { ensureAudio(); playNow(i); }), btn('WAV', () => cartWav(i)))));
  }
  P.append(t);
  P.append(h('div', {className:'row'}, btn('Import sounds or carts…', () => { ensureAudio(); $('#fRom').click(); }), btn('This bank → cart image', () => exportCart([0, 1, 2, 3, 4, 5, 6, 7].map(k => kb * 8 + k), 'tom-bank-' + kb))));
  P.append(h('p', {className:'muted'}, `All ${NB()} banks are loaded at once: bank 00 is the internal set, banks 01-${String(NB() - 1).padStart(2, '0')} are the cartridges, so patterns can use sounds from every cart. The Cartridge button (or Control → Options, MIDI CC0) changes the bank on the pads. Any pad can also take any sound from any cart. Tune sets the voice clock (the rate the ROM plays at), 32 steps, 16 = as sampled. Open and closed hat choke each other.`));
}
function panelFx(P){
  const fx = PJ.fx, r = fx.rev, t = fx.tc, E = PJ.engine;
  const upd = () => pushParams();
  P.append(h('h3', {}, 'Yamaha REV7-style reverb'));
  P.append(h('div', {className:'row'}, chk('On', fx.revOn, v => { fx.revOn = v; upd(); }),
    h('label', {}, 'Program', sel(Object.keys(TOMP.REV7), fx.revName, v => { fx.revName = v; fx.rev = {...TOMP.REV7[v], level:r.level != null ? r.level : 0.8}; upd(); renderPanel(); }))));
  P.append(h('div', {className:'knobs'},
    rng('Reverb time', r.rt, 0.3, 10, 0.1, v => { r.rt = v; upd(); }, v => v.toFixed(1) + ' s'),
    rng('HF ratio (RT HIGH)', r.hf, 0.1, 1, 0.05, v => { r.hf = v; upd(); }, v => v.toFixed(2)),
    rng('Pre-delay', r.pre, 0, 200, 1, v => { r.pre = v; upd(); }, v => v + ' ms'),
    rng('Room size', r.size, 0.3, 2.4, 0.05, v => { r.size = v; upd(); }, v => v.toFixed(2)),
    rng('ER level', r.er, 0, 1, 0.01, v => { r.er = v; upd(); }, v => v.toFixed(2)),
    rng('Reverb level', r.rev, 0, 1, 0.01, v => { r.rev = v; upd(); }, v => v.toFixed(2)),
    rng('ER spacing', r.erScale, 0.3, 8, 0.1, v => { r.erScale = v; upd(); }, v => v.toFixed(1) + '×'),
    rng('Diffusion', r.diff, 0.3, 0.85, 0.01, v => { r.diff = v; upd(); }, v => v.toFixed(2)),
    rng('High-pass', r.hpf, 20, 1000, 5, v => { r.hpf = v; upd(); }, v => v + ' Hz'),
    rng('Low-pass', r.lpf, 2000, 14000, 100, v => { r.lpf = v; upd(); }, v => v + ' Hz'),
    h('label', {}, 'ER type', sel(['hall', 'room', 'plate', 'random', 'gate', 'reverse'], r.type, v => { r.type = v; upd(); })),
    chk('Gate', r.gate, v => { r.gate = v; upd(); }),
    rng('Gate threshold', r.thr || -30, -60, 0, 1, v => { r.thr = v; upd(); }, v => v + ' dB'),
    rng('Gate hold', r.hold || 180, 20, 800, 5, v => { r.hold = v; upd(); }, v => v + ' ms'),
    rng('Return level', r.level, 0, 1.5, 0.01, v => { r.level = v; upd(); }, v => v.toFixed(2))));
  P.append(h('h3', {}, 'TC Electronic 2290-style delay'));
  P.append(h('div', {className:'row'}, chk('On', fx.tcOn, v => { fx.tcOn = v; upd(); }),
    h('label', {}, 'Preset', sel(Object.keys(TOMP.TC2290), fx.tcName, v => { fx.tcName = v; fx.tc = {timeL:375, timeR:500, ...TOMP.TC2290[v]}; upd(); renderPanel(); })),
    h('label', {}, 'Sync', sel([['', 'free (ms)'], '1/2', '1/4', '1/4d', '1/4t', '1/8', '1/8d', '1/8t', '1/16'], t.sync, v => { t.sync = v; upd(); })),
    btn('Tap', () => { const n = performance.now(); if (UI.tap && n - UI.tap < 2000){ t.sync = ''; t.timeL = Math.round(n - UI.tap); t.timeR = t.pp ? t.timeL : Math.round(t.timeL * 1.5); upd(); renderPanel(); } UI.tap = n; })));
  P.append(h('div', {className:'knobs'},
    rng('Delay L', t.timeL || 375, 1, 4000, 1, v => { t.timeL = v; upd(); }, v => v + ' ms'),
    rng('Delay R', t.timeR || 500, 1, 4000, 1, v => { t.timeR = v; upd(); }, v => v + ' ms'),
    rng('Feedback', t.fb, 0, 0.95, 0.01, v => { t.fb = v; upd(); }, v => Math.round(v * 100) + '%'),
    chk('Ping-pong', t.pp, v => { t.pp = v; upd(); }),
    rng('Mod depth', t.mdepth, 0, 10, 0.1, v => { t.mdepth = v; upd(); }, v => v.toFixed(1) + ' ms'),
    rng('Mod speed', t.mrate, 0.05, 5, 0.05, v => { t.mrate = v; upd(); }, v => v.toFixed(2) + ' Hz'),
    rng('High cut', t.hicut, 1000, 16000, 100, v => { t.hicut = v; upd(); }, v => v + ' Hz'),
    rng('Low cut', t.locut, 20, 1000, 5, v => { t.locut = v; upd(); }, v => v + ' Hz'),
    rng('Dynamic (duck)', t.duck, 0, 1, 0.01, v => { t.duck = v; upd(); }, v => Math.round(v * 100) + '%'),
    rng('Duck threshold', t.thr, -60, 0, 1, v => { t.thr = v; upd(); }, v => v + ' dB'),
    rng('Release', t.release, 10, 2000, 10, v => { t.release = v; upd(); }, v => v + ' ms'),
    rng('Return level', t.level, 0, 1.5, 0.01, v => { t.level = v; upd(); }, v => v.toFixed(2))));
  P.append(h('h3', {}, 'TOM circuit'));
  P.append(h('div', {className:'knobs'},
    rng('Voice clock (tune 16)', E.clock, 18000, 32000, 50, v => { E.clock = v; upd(); }, v => (v / 1000).toFixed(2) + ' kHz'),
    rng('Output filter', E.outFc, 3000, 18000, 100, v => { E.outFc = v; upd(); }, v => (v / 1000).toFixed(1) + ' kHz'),
    rng('Output drive', E.drive, 0.5, 4, 0.05, v => { E.drive = v; upd(); }, v => v.toFixed(2)),
    rng('Master', E.master, 0, 1, 0.01, v => { E.master = v; upd(); knobDraw(); }, v => Math.round(v * 100) + '%'),
    chk('Output stage (filter, coupling, op-amp)', E.circuit, v => { E.circuit = v; upd(); }),
    chk('Hat choke', E.choke, v => { E.choke = v; upd(); })));
  P.append(h('div', {className:'row'}, h('label', {}, 'Audio sample rate', sel([['auto', 'Device default'], 44100, 48000, 88200, 96000], PJ.sr, v => { PJ.sr = v; save(); restartAudio().then(status); }))));
}
/* ---------------- mixer and FX mixer (as on the Omega XR10) ---------------- */
// a strip per pad of the bank on the pads (level, pan, REV7 send, TC send, mute, solo, meter), then the FX mixer:
// the master send into each unit, its return, on / off, and the main volume
function panelMixer(P){
  if (!PJ.mix) PJ.mix = {mute:{}, solo:{}};
  const M = PJ.mix, E = PJ.engine, fx = PJ.fx, b = PJ.bank;
  P.append(h('div', {className:'row'}, h('label', {}, 'Bank', sel([...Array(NB()).keys()].map(k => [k, String(k).padStart(2, '0') + ' ' + bankName(k)]), b, v => { PJ.bank = +v; if (+v > 0) PJ.cartBank = +v; save(); fpRender(); renderPanel(); })),
    btn('Clear mutes / solos', () => { PJ.mix = {mute:{}, solo:{}}; save(); renderPanel(); })));
  const strips = h('div', {className:'mixer'});
  const vfader = (val, min, max, step, onch) => h('input', {type:'range', min, max, step, value:val, className:'vf', on:{input:e => onch(+e.target.value)}});
  for (let k = 0; k < 8; k++){
    const i = b * 8 + k, e = kitOf(i);
    const db = g => g <= 0.001 ? '-inf' : (20 * Math.log10(g) >= 0 ? '+' : '') + (20 * Math.log10(g)).toFixed(1);
    const lv = h('span', {className:'v'}, db(e.mix ?? 1));
    strips.append(h('div', {className:'strip' + (muted(i) ? ' off' : '')},
      h('div', {className:'nm', title:slotLabel(i), on:{click:() => { ensureAudio(); playNow(i); }}}, (k + 1) + ' ' + slotLabel(i)),
      h('div', {className:'mt'}, h('i', {id:'mt' + i})),
      // the channel fader (dB): everything this sound plays, live; the TOM's own 8-step level is under it
      vfader(e.mix ?? 1, 0, 1.5, 0.01, v => { e.mix = v; lv.textContent = db(v); pushParams(); }), lv,
      h('label', {}, 'TOM level', sel([0, 1, 2, 3, 4, 5, 6, 7], e.vol, v => { e.vol = +v; save(); })),
      sel([[0, 'L'], [1, 'C'], [2, 'R']], e.pan, v => { e.pan = +v; save(); }),
      h('label', {}, 'REV7', h('input', {type:'range', min:0, max:1, step:0.01, value:e.rs, on:{input:ev => { e.rs = +ev.target.value; save(); }}})),
      h('label', {}, 'TC', h('input', {type:'range', min:0, max:1, step:0.01, value:e.ts, on:{input:ev => { e.ts = +ev.target.value; save(); }}})),
      h('div', {className:'ms'}, btn('M', () => { M.mute[i] = !M.mute[i]; save(); renderPanel(); }, M.mute[i]), btn('S', () => { M.solo[i] = !M.solo[i]; save(); renderPanel(); }, M.solo[i]))));
  }
  // the FX mixer and master
  const upd = () => pushParams();
  strips.append(h('div', {className:'strip fxm'},
    h('div', {className:'nm'}, 'FX MIXER'),
    h('label', {}, 'REV7 send', vfader(E.revSend ?? 1, 0, 1.5, 0.01, v => { E.revSend = v; upd(); })),
    h('label', {}, 'REV7 return', vfader(fx.rev.level, 0, 1.5, 0.01, v => { fx.rev.level = v; upd(); })),
    btn('REV7 ' + (fx.revOn ? 'on' : 'off'), () => { fx.revOn = !fx.revOn; upd(); renderPanel(); }, fx.revOn)));
  strips.append(h('div', {className:'strip fxm'},
    h('div', {className:'nm'}, ' '),
    h('label', {}, 'TC send', vfader(E.tcSend ?? 1, 0, 1.5, 0.01, v => { E.tcSend = v; upd(); })),
    h('label', {}, 'TC return', vfader(fx.tc.level, 0, 1.5, 0.01, v => { fx.tc.level = v; upd(); })),
    btn('TC ' + (fx.tcOn ? 'on' : 'off'), () => { fx.tcOn = !fx.tcOn; upd(); renderPanel(); }, fx.tcOn)));
  strips.append(h('div', {className:'strip fxm'},
    h('div', {className:'nm'}, 'MAIN'),
    h('div', {className:'mt'}, h('i', {id:'mtL'})), h('div', {className:'mt'}, h('i', {id:'mtR'})),
    h('label', {}, 'Volume', vfader(E.master, 0, 1, 0.01, v => { E.master = v; upd(); knobDraw(); }))));
  P.append(strips);
  P.append(h('p', {className:'muted'}, 'Each fader is that sound\'s channel fader: it sets the volume of everything the sound plays (pads, patterns, songs, MIDI), live, and its effect sends follow it. TOM level is the TOM\'s own 8-step volume (the firmware level table), used when you play a pad. Pan is the TOM\'s L / C / R. M mutes a sound, S solos it (the metronome always plays). The FX mixer sets how much of all the sends reaches each unit and how much of each comes back.'));
}
function mixMeters(){
  const pk = UI.ipk || {}, hold = UI.mhold || (UI.mhold = {});
  for (let k = 0; k < 8; k++){ const i = PJ.bank * 8 + k, el = document.getElementById('mt' + i);
    hold[i] = Math.max(pk[i] || 0, (hold[i] || 0) * 0.82);                // falls back like a meter
    if (el) el.style.height = Math.min(100, hold[i] * 160).toFixed(1) + '%'; }
  const l = document.getElementById('mtL'), r = document.getElementById('mtR');
  if (l) l.style.height = $('#mL').style.width; if (r) r.style.height = $('#mR').style.width;
}
/* ---------------- random kit and effects ---------------- */
// RANDOM: rolls a kit (ROM sounds from the loaded carts, tunings, levels, pan, reverse, sends) or the effects
// (REV7 program + TC 2290 settings), always in ranges that stay musical; UNDO puts back what was there before.
const RND = {sounds:true, roles:true, tune:true, spread:4, levels:true, pan:true, rev:false, sends:true, scope:'bank'};
const rint = (a, b) => a + Math.floor(Math.random() * (b - a + 1)), rr = (a, b) => a + Math.random() * (b - a), pick = a => a[Math.floor(Math.random() * a.length)];
let undoKit = null, undoFx = null;
function randomKit(o = RND){
  if (!ROM.carts.length){ toast('Import cartridges first: the random kit picks ROM sounds'); return; }
  undoKit = JSON.stringify({kit:PJ.kit});
  const banks = o.scope === 'all' ? [...Array(NB()).keys()] : [PJ.bank];
  const all = []; for (const c of ROM.carts) c.sounds.forEach((sn, k) => all.push({id:c.id + '/' + k, k}));
  for (const b of banks) for (let k = 0; k < 8; k++){
    const i = b * 8 + k, e = kitOf(i);
    if (o.sounds && all.length){
      // keep drum roles: pad k takes pad k of some cart (carts keep their sounds in a similar order); else any sound
      const same = all.filter(x => x.k === k);
      e.src = pick(o.roles && same.length ? same : all).id;
    }
    if (o.tune) e.tn = clamp(16 + rint(-o.spread, o.spread), 0, 31);
    if (o.levels) e.vol = rint(4, 7);
    if (o.pan) e.pan = Math.random() < 0.5 ? 1 : pick([0, 2]);
    if (o.rev) e.rev = Math.random() < 0.15;
    if (o.sends){ e.rs = +(Math.random() < 0.6 ? rr(0, 0.45) : 0).toFixed(2); e.ts = +(Math.random() < 0.3 ? rr(0, 0.4) : 0).toFixed(2); }
  }
  assignSounds(); pushParams(); render(); toast('Random kit: ' + (banks.length > 1 ? 'all ' + banks.length + ' banks' : 'bank ' + String(PJ.bank).padStart(2, '0')));
  ensureAudio().then(() => { for (let k = 0; k < 4; k++) setTimeout(() => playNow(banks[0] * 8 + [0, 1, 5, 7][k]), k * 180); });
}
function randomFx(){
  undoFx = JSON.stringify(PJ.fx);
  const fx = PJ.fx, type = pick(['hall', 'room', 'plate', 'random', 'gate', 'reverse']);
  const gate = type === 'gate' || (type !== 'reverse' && Math.random() < 0.1);
  fx.revName = 'Random'; fx.rev = {type, rt:+rr(type === 'room' ? 0.4 : 0.8, type === 'hall' ? 5 : 3).toFixed(1), hf:+rr(0.35, 0.9).toFixed(2), pre:rint(0, 60), size:+rr(0.5, 2).toFixed(2),
    er:+rr(0.2, 1).toFixed(2), rev:+rr(type === 'reverse' ? 0.05 : 0.4, 0.95).toFixed(2), diff:+rr(0.55, 0.8).toFixed(2), hpf:rint(40, 200), lpf:rint(5000, 12000),
    gate, thr:rint(-40, -24), hold:rint(100, 350), erScale:type === 'reverse' ? +rr(3, 7).toFixed(1) : +rr(0.6, 1.6).toFixed(1), level:+rr(0.5, 0.9).toFixed(2)};
  const sync = Math.random() < 0.7;
  fx.tcName = 'Random'; fx.tc = {sync:sync ? pick(['1/4', '1/8', '1/8d', '1/16', '1/4d', '1/8t', '1/2']) : '', timeL:rint(20, 700), timeR:rint(20, 900), fb:+rr(0.1, 0.7).toFixed(2), pp:Math.random() < 0.4,
    hicut:rint(2500, 9000), locut:rint(60, 400), mdepth:+rr(0, 3).toFixed(1), mrate:+rr(0.1, 1.5).toFixed(2), duck:+rr(0, 0.9).toFixed(2), thr:rint(-36, -18), release:rint(100, 800), level:+rr(0.35, 0.75).toFixed(2)};
  fx.revOn = true; fx.tcOn = Math.random() < 0.85;
  pushParams(); render(); toast('Random effects: REV7 ' + type + (gate ? ' gate' : '') + ', TC ' + (fx.tcOn ? (sync ? fx.tc.sync : fx.tc.timeL + ' ms') : 'off'));
}
function panelRandom(P){
  P.append(h('h3', {}, 'Random kit'));
  P.append(h('div', {className:'row'},
    h('label', {}, 'Roll', sel([['bank', 'the bank on the pads (' + String(PJ.bank).padStart(2, '0') + ' ' + bankName(PJ.bank) + ')'], ['all', 'every bank']], RND.scope, v => RND.scope = v)),
    btn('🎲 Random kit', () => randomKit()), btn('Undo', () => { if (!undoKit) return; PJ.kit = JSON.parse(undoKit).kit; undoKit = null; assignSounds(); pushParams(); render(); toast('Kit restored'); })));
  P.append(h('div', {className:'row'},
    chk('Sounds (from every loaded cart)', RND.sounds, v => RND.sounds = v), chk('Keep drum roles', RND.roles, v => RND.roles = v),
    chk('Tuning', RND.tune, v => RND.tune = v), h('label', {}, '± steps', num(RND.spread, 0, 15, v => RND.spread = v)),
    chk('Levels', RND.levels, v => RND.levels = v), chk('Pan', RND.pan, v => RND.pan = v), chk('Reverse', RND.rev, v => RND.rev = v), chk('Sends', RND.sends, v => RND.sends = v)));
  P.append(h('p', {className:'muted'}, 'Every sound is ROM data from your carts: the roll picks which cart sound each pad plays (with "Keep drum roles", pad n takes pad n of some cart), and its tuning, level, pan and effect sends. Nothing is synthesized.'));
  P.append(h('h3', {}, 'Random effects'));
  P.append(h('div', {className:'row'}, btn('🎲 Random REV7 + TC 2290', randomFx),
    btn('Undo', () => { if (!undoFx) return; PJ.fx = JSON.parse(undoFx); undoFx = null; pushParams(); render(); toast('Effects restored'); })));
  P.append(h('p', {className:'muted'}, 'A REV7 program (hall, room, plate, random, gate or reverse early reflections, with time, damping, pre-delay, size, levels and filters) and TC 2290 settings (synced or free delay, feedback, ping-pong, modulation, filters, ducking), kept in useful ranges. The 🎲 key at the top rolls both.'));
}
function panelMidi(P){
  const M = PJ.midi;
  P.append(h('div', {className:'row'}, btn(midi ? 'MIDI on' : 'Enable MIDI', midiEnable, !!midi),
    midi ? h('label', {}, 'In', sel([['all', 'All inputs'], ...[...midi.inputs.values()].map(p => [p.id, p.name])], M.inId, v => { M.inId = v; save(); })) : null,
    midi ? h('label', {}, 'Out', sel([['', 'None'], ...[...midi.outputs.values()].map(p => [p.id, p.name])], M.outId, v => { M.outId = v; save(); })) : null));
  P.append(h('div', {className:'row'},
    h('label', {}, 'Channel', num(M.ch, 1, 16, v => { M.ch = v; save(); fpRender(); })),
    h('label', {}, 'Mode', sel([[1, '1 Omni'], [2, '2 Channel'], [3, '3 Off']], M.mode, v => { M.mode = +v; save(); })),
    h('label', {}, 'Clock in', sel([[0, 'Internal'], [24, 'MIDI 24 PPQ'], [48, '48 PPQ'], [96, '96 PPQ']], M.clockIn, v => { M.clockIn = +v; save(); status(); })),
    h('label', {}, 'Clock out', sel(CLK_OUT.map(v => [v, v === 0 ? 'Off' : v === 24 ? 'MIDI clock 24 PPQ' : v + ' PPQ pulses']), M.clockOut, v => { M.clockOut = +v; save(); })),
    chk('Notes out', M.notesOut, v => { M.notesOut = v; save(); }), chk('Banks on channels (ch n + 1 = bank n)', M.bankCh, v => { M.bankCh = v; save(); }), chk('Thru', M.thru, v => { M.thru = v; save(); })));
  P.append(h('div', {className:'row'}, btn('Send data dump (SysEx)', sendDump), btn('Load dump / project…', () => $('#fProj').click()),
    h('label', {}, 'Footswitch (CC64)', sel([[0, 'Start/Stop'], [1, 'Pattern +'], [2, 'Cartridge'], [3, 'Song +'], [4, 'Tempo +'], [5, 'Tempo −']], PJ.foot, v => { PJ.foot = +v; save(); }))));
  P.append(h('h3', {}, 'Note map (from the firmware table at 0x343F)'));
  const t = h('table', {className:'kit'}); t.append(h('tr', {}, h('th', {}, 'Note'), h('th', {}, 'Voice')));
  for (const [n, v] of Object.entries(TOMP.NOTE_MAP)) t.append(h('tr', {}, h('td', {}, n), h('td', {}, v < 8 ? slotLabel(v) : 'Pad ' + (v - 7) + ' of the cartridge bank (bank ' + PJ.cartBank + ': ' + bankName(PJ.cartBank) + ')')));
  t.append(h('tr', {}, h('td', {}, 'CC0 / CC32'), h('td', {}, 'Bank select (0 = internal, 1.. cartridges)')));
  t.append(h('tr', {}, h('td', {}, '61'), h('td', {}, 'Reverse the current instrument')));
  t.append(h('tr', {}, h('td', {}, '62 / 63 / 64'), h('td', {}, 'Pan the current instrument L / C / R')));
  t.append(h('tr', {}, h('td', {}, '65 – 96'), h('td', {}, 'Current instrument at tunings 0 – 31')));
  t.append(h('tr', {}, h('td', {}, 'Velocity'), h('td', {}, 'Level = vel ÷ 16, +1 below 7 (firmware 0x2367)')));
  t.append(h('tr', {}, h('td', {}, 'Pitch bend · Program · CC7 · CC64'), h('td', {}, 'Tuning · Pattern/Song number · Master · Footswitch')));
  P.append(t);
  P.append(h('h3', {}, 'MIDI learn (CC)'));
  const L = h('div', {className:'knobs'});
  for (const k of Object.keys(LEARN)){ const cc = Object.keys(M.learn).find(c => M.learn[c] === k);
    L.append(h('label', {}, k, h('span', {}, cc != null ? 'CC ' + cc : '—'), h('div', {}, btn(UI.learn === k ? 'Move a control…' : 'Learn', () => { UI.learn = UI.learn === k ? null : k; renderPanel(); }, UI.learn === k), cc != null ? btn('✕', () => { delete M.learn[cc]; save(); renderPanel(); }) : null))); }
  P.append(L);
}
function panelFiles(P){
  P.append(h('h3', {}, 'Cartridges and sounds'));
  P.append(h('div', {className:'row'}, btn('Import carts / chips / sounds…', () => { ensureAudio(); $('#fRom').click(); }),
    ROM.carts.length ? btn('Forget all', async () => { if (!confirm('Remove every cartridge and sound from this browser?')) return; await TOMROM.clear(); FILES = {}; PJ.banks = []; await rebuild(false); }) : null));
  P.append(h('p', {className:'muted'}, 'Accepted: the TOM v1.6 zip, TOM16.bin, 64 KB cart dumps (CS6 + CS3), single 32 KB chip dumps (name them …cs6 / …cs3 to pair them), banks of several 64 KB carts, Intel HEX, headerless raw sound dumps, and sampled audio (WAV, AIFF, MP3, FLAC, OGG…). Audio is resampled to the voice clock and encoded with the AM6070 law into a real cart image, so it plays exactly like a ROM sound. Drag files anywhere onto the page too.'));
  if (ROM.carts.length){
    const t = h('table', {className:'kit'}); t.append(h('tr', {}, ...['#', 'Cartridge', 'Sounds', ''].map(x => h('th', {}, x))));
    ROM.carts.forEach((c, i) => t.append(h('tr', {}, h('td', {}, bankOf(c.id) >= 0 ? 'bank ' + String(bankOf(c.id)).padStart(2, '0') : '—'),
      h('td', {}, h('b', {}, c.name), h('div', {className:'muted'}, c.user ? 'user cart (converted audio)' : c.raw ? 'raw sound dumps' : c.file)),
      h('td', {className:'muted'}, c.sounds.map(sn => sn.name + ' ' + sn.bytes.length).join(' · ')),
      h('td', {}, btn('Pads', () => { const b = bankOf(c.id); if (b >= 0){ PJ.bank = b; if (b > 0) PJ.cartBank = b; save(); render(); toast('Bank ' + b + ' on the pads: ' + c.name); } }),
        btn('.bin', () => { try { download(c.name.replace(/\W+/g, '_') + '.bin', TOMROM.makeCart(c.sounds.map(x => x.bytes)), 'application/octet-stream'); } catch(e){ toast(e.message); } }),
        c.user ? btn('Rename', async () => { const n = prompt('Cart name', c.name); if (n){ const m = meta(), k = c.id; m[k] = m[k] || {user:true, sounds:c.sounds.map(x => x.name)}; m[k].name = n; setMeta(m); await rebuild(true); } }) : null,
        btn('✕', async () => { if (confirm('Remove ' + c.name + '?')) await removeCart(c); })))));
    P.append(t);
    if (ROM.firmware) P.append(h('p', {className:'muted'}, 'Firmware image found: ' + ROM.firmware.length + ' bytes (v1.6). Used for reference only.'));
  } else P.append(h('p', {className:'muted'}, 'Nothing loaded. The TOM makes no sound until you import cartridges or sounds: everything plays from ROM data, nothing is synthesized. Files stay in this browser.'));
  const ex = {scope:'pattern', loops:1, ppq:96, format:1, per:true, rate:44100, bits:16, tail:2};
  P.append(h('h3', {}, 'Export'));
  P.append(h('div', {className:'row'},
    h('label', {}, 'What', sel([['pattern', 'Current pattern'], ['song', 'Current song']], ex.scope, v => ex.scope = v)),
    h('label', {}, 'Loops', num(1, 1, 64, v => ex.loops = v))));
  P.append(h('div', {className:'row'},
    h('label', {}, 'PPQ', sel([24, 48, 96, 120, 192, 240, 384, 480, 960], 96, v => ex.ppq = +v)),
    h('label', {}, 'Format', sel([[1, 'Type 1'], [0, 'Type 0']], 1, v => ex.format = +v)),
    chk('Track per sound', true, v => ex.per = v),
    btn('Export MIDI', () => exportMidi(ex.scope, ex.loops, ex.ppq, ex.format, ex.per))));
  P.append(h('div', {className:'row'},
    h('label', {}, 'Sample rate', sel([22050, 25000, 32000, 44100, 48000, 88200, 96000, 192000], 44100, v => ex.rate = +v)),
    h('label', {}, 'Bits', sel([[16, '16'], [24, '24'], [32, '32 float']], 16, v => ex.bits = +v)),
    h('label', {}, 'Tail s', num(2, 0, 20, v => ex.tail = v)),
    btn('Export WAV', () => renderWav(ex.scope, ex.loops, ex.rate, ex.bits, ex.tail))));
  const im = {quant:true, asSong:true, chunk:4, chromatic:false};
  P.append(h('h3', {}, 'Import MIDI file'));
  P.append(h('div', {className:'row'}, chk('Quantize to Error Correct', true, v => im.quant = v), chk('Long files → patterns + song', true, v => im.asSong = v),
    h('label', {}, 'Measures per pattern', num(4, 1, 99, v => im.chunk = v)), chk('Map non-drum notes', false, v => im.chromatic = v),
    btn('Import…', () => { $('#fMid').onchange = async e => { const f = e.target.files[0]; e.target.value = ''; if (f) try { importMidi(await f.arrayBuffer(), im); } catch(err){ toast(err.message); } }; $('#fMid').click(); })));
  P.append(h('p', {className:'muted'}, 'Imports into pattern ' + PJ.pat + ' (or the empty patterns from there on). Any PPQ is converted to the TOM\'s 24 PPQ.'));
  P.append(h('h3', {}, 'Project'));
  P.append(h('div', {className:'row'}, btn('Save project (.json)', saveProjectFile), btn('Load project / .syx…', () => $('#fProj').click()),
    btn('Reset to factory', () => { if (confirm('Replace all patterns, songs and settings with the factory demo?')){ PJ = freshProject(); save(); pushParams(); assignSounds(); render(); } })));
}
function panelAbout(P){
  P.innerHTML = `<h3>What this is</h3>
<p>A model of the Sequential Circuits TOM (model 420, 1985) built from its v1.6 firmware and cart ROMs. The sounds are the real ROM bytes, played through a model of the voice circuit. The firmware supplied the sequencer timing, the MIDI note map, the velocity curve, the level table and the 7-segment font on the display.</p>
<ul>
<li><b>Carts:</b> two 32 KB chips. Each chip has a nibble-wide header: magic 5, A, then the sound count, then a start, length and flags for each sound, in 16-bit words. Samples are 8-bit sign/magnitude, decoded with the AM6070 mu-law companding DAC law (13-bit range).</li>
<li><b>Sequencer:</b> the Error Correct table in the firmware (2, 4, 6, 8, 12, 16, 24, 32, 48, 96 with 48…1 ticks) puts the TOM's sequencer at 24 PPQ (one tick = a 1/96 note). This app runs at 24 PPQ too.</li>
<li><b>MIDI:</b> the receive interrupt is on NMI (6850 ACIA at 0x4000). Notes 35–60 go to the voices through the table at 0x343F, notes 65–96 give 32 tunings, 61 is reverse and 62–64 pan. Clock (F8), start (FA), continue (FB), stop (FC), song position and song select are parsed.</li>
<li><b>Voice clock:</b> the nominal 25 kHz at tuning 16 is an estimate from the ROM audio (kick ~65 Hz, snare ~180 Hz, hats reaching Nyquist). The real clock circuit is in the TM420 service manual, which I couldn't find. You can change it under FX → TOM circuit.</li>
<li><b>No synthesized sounds:</b> every sound, the metronome included, is ROM data played through the voice model. Your own samples are converted into real cart images first.</li>
<li><b>REV7 and TC 2290:</b> functional models of those units' controls and character, not ROM-accurate copies.</li></ul>
<p class="muted">Full notes: REVERSE.md in this folder. No ROM data is stored in this app; you load your own files, and they stay in this browser.</p>`;
}

/* ---------------- header ---------------- */
$('#bPlay').onclick = () => { ensureAudio(); seq.playing ? stop() : play(); };
$('#bDice').onclick = () => { ensureAudio(); randomKit(); randomFx(); };
$('#bRec').onclick = () => { ensureAudio(); seq.rec = !seq.rec; if (seq.rec && !seq.playing) play(false); fpRender(); };
$('#hTempo').onchange = e => setTempo(+e.target.value);

/* ---------------- boot ---------------- */
window.TOMAPP = {warp, FACE, get PJ(){ return PJ; }, onMidi, seq, UI, timeline, padHit};
// the layout (layout.js): the rail's view keys open the pages; 'machine' is the TOM itself
if (window.Lay){ if (Lay.view !== 'machine') UI.tab = Lay.view; Lay.onShow = v => { if (v !== 'machine'){ UI.tab = v; renderPanel(); } fpRender(); }; }
buildFP(); render(); if (window.Lay){ Lay.layout(); renderPanel(); }
// ZOOM: the same magnifier as the other Omega apps (loupe.js): tap the faceplate or a page to see it 3x and use it there
// FOLD: only the TOM, fitted to the screen (remembered); EXPAND brings the rest back. ZOOM works folded too.
function setFold(on){ document.body.classList.toggle('folded', on); try { localStorage.setItem('tom-fold', on ? '1' : '0'); } catch(e){} if (window.OmegaLoupe) OmegaLoupe.close(); dispatchEvent(new Event('resize')); }
$('#bFold').onclick = () => setFold(true);
$('#bExpand').onclick = () => setFold(false);
// on the finger lifting: ZOOM swallows taps outside the lens, but not this
$('#bZoomF').addEventListener('pointerup', e => { e.preventDefault(); if (window.OmegaLoupe) OmegaLoupe.setActive(!OmegaLoupe.active); });
try { if (localStorage.getItem('tom-fold') === '1') document.body.classList.add('folded'); } catch(e){}
// everything under the top bar can be magnified: the faceplate, the big pads, the tabs and the open page
if (window.OmegaLoupe) OmegaLoupe.attach({button:$('#bZoom'), root:$('#stage'), avoid:$('#rail'),
  onChange:on => $('#bZoomF').classList.toggle('on', on),
  pick:e => $('#stage').contains(e.target) ? $('#stage') : null});
(async () => { const files = await TOMROM.load(); if (files) try { FILES = files; await rebuild(false); } catch(e){} if (!ROM.carts.length) $('#romgate').classList.add('show'); })();
if ('serviceWorker' in navigator && !window.AndroidTom) navigator.serviceWorker.register('sw.js').catch(() => {});
})();
