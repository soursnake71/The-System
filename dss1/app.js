// Omega DSS-1: the app. The faceplate is the owner's photo with its controls made to work (keys, sliders, keyboard,
// joystick, the LCD drawn from the emulated display), the fold-out pages (PLUGIN-LAYOUT.md) hold the program
// editor, sequencer, mixer, effects rack, random generator, disk drive, MIDI and setup.
'use strict';
const BUILD = 16;
const $ = id => document.getElementById(id);
let lastStatus = 0;
let ctx = null, node = null, S = null, info = null, roms = null, inputOn = false;
const send = m => node && node.port.postMessage(m);
function toast(t, ms) { const e = $('toast'); e.textContent = t; e.style.display = 'block'; clearTimeout(toast.t); toast.t = setTimeout(() => e.style.display = 'none', ms || 2600); }

// ------------------------------------------------------------------ files
function pick(accept, multiple) {
  return new Promise(ok => { const f = $('file'); f.accept = accept || ''; f.multiple = !!multiple; f.value = ''; f.onchange = () => ok([...f.files]); f.click(); });
}
function download(bytes, name, mime) {
  if (window.AndroidDSS1) {
    let bin = ''; for (let i = 0; i < bytes.length; i += 8192) bin += String.fromCharCode.apply(null, bytes.subarray(i, i + 8192));
    toast('Saved to ' + AndroidDSS1.save(btoa(bin), name, mime || 'application/octet-stream'), 4000); return;
  }
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([bytes])); a.download = name; a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 4000);
}
const DB = () => new Promise((ok, no) => { const r = indexedDB.open('omega-dss1', 1); r.onupgradeneeded = () => r.result.createObjectStore('s'); r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); });
async function dbPut(k, v) { try { const d = await DB(); d.transaction('s', 'readwrite').objectStore('s').put(v, k); } catch (e) { } }
async function dbGet(k) { try { const d = await DB(); return await new Promise(ok => { const r = d.transaction('s').objectStore('s').get(k); r.onsuccess = () => ok(r.result); r.onerror = () => ok(null); }); } catch (e) { return null; } }

// ------------------------------------------------------------------ ROMs: the owner's zip or the four files
async function unzip(buf) {   // stored and deflated entries
  const d = new Uint8Array(buf), out = {}, dv = new DataView(buf);
  for (let p = 0; p + 30 < d.length;) {
    if (dv.getUint32(p, true) !== 0x04034b50) { p++; continue; }
    const method = dv.getUint16(p + 8, true), csize = dv.getUint32(p + 18, true), nl = dv.getUint16(p + 26, true), xl = dv.getUint16(p + 28, true);
    const name = new TextDecoder().decode(d.subarray(p + 30, p + 30 + nl)), start = p + 30 + nl + xl;
    const raw = d.subarray(start, start + csize);
    if (method === 0) out[name] = raw.slice();
    else if (method === 8) out[name] = new Uint8Array(await new Response(new Blob([raw]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer());
    p = start + csize;
  }
  return out;
}
// group the files by OS version: names 8602vv.ic15, 8603vv.ic19, 8604vv.ic18, 8605vv.ic12 (or anything with ic12/15/18/19)
function romSets(files) {
  const sets = {};
  for (const [name, b] of Object.entries(files)) {
    const n = name.toLowerCase().split('/').pop(), m = n.match(/ic(12|15|18|19)/); if (!m) continue;
    const v = (n.match(/860\d(\d\d)/) || [0, 'xx'])[1];
    (sets[v] ??= {})[m[1]] = b;
  }
  for (const v of Object.keys(sets)) { const s = sets[v]; if (!(s[12]?.length >= 8192 && s[15]?.length >= 16384 && s[18]?.length >= 32768 && s[19]?.length >= 32768)) delete sets[v]; }
  return sets;
}
function packRoms(s) { const b = new Uint8Array(0x16000); b.set(s[19].subarray(0, 0x8000), 0); b.set(s[18].subarray(0, 0x8000), 0x8000); b.set(s[12].subarray(0, 0x2000), 0x10000); b.set(s[15].subarray(0, 0x4000), 0x12000); return b; }
async function chooseRoms() {
  const fs = await pick('.zip,.bin,.rom,.ic12,.ic15,.ic18,.ic19,*', true);
  if (!fs.length) return;
  const files = {};
  for (const f of fs) { const b = await f.arrayBuffer(); if (/\.zip$/i.test(f.name) || new DataView(b).getUint32(0, true) === 0x04034b50) Object.assign(files, await unzip(b)); else files[f.name] = new Uint8Array(b); }
  const sets = romSets(files), vs = Object.keys(sets).sort();
  if (!vs.length) { toast('No complete DSS-1 ROM set (IC12, IC15, IC18, IC19) in those files', 5000); return; }
  const all = {}; for (const v of vs) all[v] = packRoms(sets[v]);
  await dbPut('roms', all);
  const pickV = vs[vs.length - 1];
  try { localStorage.dss1os = pickV; } catch (e) { }
  roms = all; useRoms(pickV);
  toast('Firmware loaded: OS ' + vs.map(v => v[0] + '.' + v[1]).join(', '), 3500);
}
function useRoms(v) {
  if (!roms || !roms[v]) return;
  try { localStorage.dss1os = v; } catch (e) { }
  if (node) { send({ t: 'roms', roms: roms[v].slice().buffer }); if (!S || !S.disk) firstSounds(); }
  drawVers();
}
function drawVers() {
  const el = $('uVers'); el.innerHTML = '';
  if (!roms) return;
  let cur = ''; try { cur = localStorage.dss1os || ''; } catch (e) { }
  for (const v of Object.keys(roms).sort()) { const b = document.createElement('button'); b.textContent = 'OS ' + v[0] + '.' + v[1]; if (v === cur) b.className = 'on'; b.onclick = () => useRoms(v); el.appendChild(b); }
}

// ------------------------------------------------------------------ start
async function start() {
  $('start').style.display = 'none';
  ctx = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: 'interactive', sampleRate: 48000 });
  await ctx.audioWorklet.addModule('worklet.js');
  node = new AudioWorkletNode(ctx, 'dss1', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2] });
  node.connect(ctx.destination);
  node.port.onmessage = e => onMsg(e.data);
  const wasm = await (await fetch('dss1.wasm')).arrayBuffer();
  roms = await dbGet('roms');
  let v = ''; try { v = localStorage.dss1os || ''; } catch (e) { }
  if (roms && !roms[v]) v = Object.keys(roms).sort().pop();
  let snap = null; try { if (localStorage.dss1keep !== '0') snap = await dbGet('snap'); } catch (e) { }
  restored = !!(snap && roms);
  send({ t: 'wasm', bytes: wasm, roms: roms && roms[v] ? roms[v].slice().buffer : null, snap: snap && roms ? snap : null });
  if (!roms) { Lay.show('setup'); toast('Load your DSS-1 ROMs (the zip, or IC12 IC15 IC18 IC19) in SETUP', 6000); }
  drawVers();
  setInterval(() => { if (roms && keep()) send({ t: 'save', why: 'auto' }); }, 8000);
  // Android pauses web audio when the screen goes off or the app goes behind another: start it again on the next
  // touch, when the app comes back, and whenever the machine has stopped sending its status
  const wake = () => { if (ctx && ctx.state !== 'running' && ctx.state !== 'closed') ctx.resume().catch(() => { }); };
  addEventListener('pointerdown', wake, true); addEventListener('focus', wake);
  document.addEventListener('visibilitychange', () => { if (!document.hidden) wake(); });
  setInterval(() => { if (!document.hidden && Date.now() - lastStatus > 1500) wake(); }, 1000);
  addEventListener('pagehide', () => { if (roms && keep()) send({ t: 'save', why: 'auto' }); });
}
const keep = () => { try { return localStorage.dss1keep !== '0'; } catch (e) { return true; } };
$('go').onclick = () => start().catch(e => { $('start').style.display = ''; $('startNote').textContent = 'Could not start audio: ' + e.message; });

function onMsg(m) {
  switch (m.t) {
    case 'ready': info = m; $('uVer').textContent = roms ? m.version : 'no ROMs loaded'; buildRack(); send({ t: 'diskList' }); send({ t: 'rackDescribe' }); setTimeout(() => { send({ t: 'readProgram' }); send({ t: 'names' }); }, 9000);
      if (roms && !restored) firstSounds(); break;
    case 'version': $('uVer').textContent = m.version; break;
    case 'error': toast('Engine error: ' + m.msg, 8000); break;
    case 'status': S = m; lastStatus = Date.now(); status(m); break;
    case 'diskIn': toast(m.ok ? (m.name ? 'Disk in: ' + m.name : 'Disk ejected') : 'That is not a DSS-1 disk image', 3000); break;
    case 'diskList': drawFiles(m); break;
    case 'diskImage': if (m.bytes) download(m.bytes, (diskName || 'dss1-disk') + (m.hfe ? '.hfe' : '.img')); else toast('No disk in the drive'); break;
    case 'rackDescribed': rackDesc[m.slot] = m; drawRackSlot(m.slot); break;
    case 'midiFile': download(m.bytes, 'dss1-' + (midiSong ? 'song' : 'pattern') + '.mid', 'audio/midi'); break;
    case 'midiImported': toast(m.r ? `MIDI file in: ${m.r} pattern${m.r > 1 ? 's' : ''} (and a song)` : 'No notes in that MIDI file', 3500); break;
    case 'syx': if (m.bytes.length) download(m.bytes, 'dss1-dump.syx', 'application/octet-stream'); else toast('The DSS-1 has not sent any SysEx yet: ask it with the buttons above'); break;
    case 'saved': if (m.bytes) { if (m.why === 'file') download(m.bytes, 'omega-dss1.dss1mem'); else dbPut('snap', m.bytes); } break;
    case 'loaded': toast(m.ok ? 'Memory file loaded' : 'Not an Omega DSS-1 memory file'); break;
  }
}

// ------------------------------------------------------------------ the faceplate
// positions in the photo (fractions of its width / height, measured on the 4116 x 1520 original)
// (faceplate.jpg is that photo cropped to the machine: 4056 x 1480 from 30, 20)
const X0 = 30, Y0 = 20, PW = 4056, PH = 1480;
const R = (x0, y0, x1, y1) => [(x0 - X0) / PW, (y0 - Y0) / PH, (x1 - x0) / PW, (y1 - y0) / PH];
// panel switch matrix codes (column * 8 + row, read by CPU 1 through the 8255) and their places
const PANEL = [
  [0, 'DATA ENTRY A ▲', R(1495, 640, 1562, 675)], [1, 'DATA ENTRY A ▼', R(1495, 710, 1562, 745)],
  [2, 'DATA ENTRY B ▲', R(1783, 640, 1850, 675)], [3, 'DATA ENTRY B ▼', R(1783, 710, 1850, 745)],
  [8, 'DEL/CANCEL', R(1938, 640, 2002, 675)], [9, '7', R(2033, 640, 2093, 675)], [10, '8', R(2095, 640, 2157, 675)], [11, '9', R(2159, 640, 2222, 675)],
  [16, 'COMPARE', R(1938, 712, 2002, 745)], [17, '4', R(2033, 712, 2093, 745)], [18, '5', R(2095, 712, 2157, 745)], [19, '6', R(2159, 712, 2222, 745)],
  [24, '0', R(1938, 780, 2002, 815)], [25, '1', R(2033, 780, 2093, 815)], [26, '2', R(2095, 780, 2157, 815)], [27, '3', R(2159, 780, 2222, 815)],
  [12, 'ENTER', R(2346, 640, 2410, 675)], [20, '◀ NO', R(2315, 780, 2376, 815)], [22, 'YES ▶', R(2378, 780, 2440, 815)],
  [13, 'SAMPLE', R(2533, 499, 2603, 533)], [14, 'EDIT SAMPLE', R(2533, 570, 2603, 603)], [15, 'CREATE WAVEFORM', R(2533, 640, 2603, 674)],
  [21, 'MULTI SOUND', R(2533, 712, 2603, 744)], [28, 'MIDI', R(2533, 781, 2603, 815)],
  [31, 'SYSTEM', R(3104, 495, 3175, 531)], [30, 'DISK UTILITY', R(3104, 568, 3175, 603)], [29, 'PROGRAM PARAMETER', R(3104, 639, 3175, 674)],
];
// LEDs (CPU 1's LED byte): column-1 mode keys when bit 6 is set, column-2 keys when bit 7 is set
const LED = { 13: [0x40, 0x10], 14: [0x40, 0x08], 15: [0x40, 0x04], 21: [0x40, 0x02], 28: [0x40, 0x01], 29: [0x80, 0x04], 30: [0x80, 0x02], 31: [0x80, 0x01] };
const SLIDERS = [['vol', R(1020, 600, 1080, 790)], ['tune', R(1202, 600, 1262, 790), 2], ['a', R(1388, 600, 1448, 790), 3], ['b', R(1678, 600, 1738, 790), 4]];
const LCDR = R(1940, 506, 2232, 570), KB = R(952, 976, 3975, 1480), JOY = R(213, 1140, 383, 1310), SLOT = R(440, 1380, 900, 1490);
const face = $('fi'), faceBox = $('face'), hot = {};
// every working part is placed in the photo's coordinates and mapped into the view on show (the whole photo, or the
// panel's left or right half big on top with the joystick and keyboard in a row under it)
const PLACED = new Map();
function place(el, r) { PLACED.set(el, r); placeOne(el, r); }
function placeOne(el, r) {
  const m = mapRect(r);
  if (!m) { el.style.display = 'none'; return; }
  el.style.display = '';
  Object.assign(el.style, { left: m[0] * 100 + '%', top: m[1] * 100 + '%', width: m[2] * 100 + '%', height: m[3] * 100 + '%' });
}
for (const [k, name, r] of PANEL) {
  const b = document.createElement('div'); b.className = 'hot'; b.title = name; place(b, r); face.appendChild(b); hot[k] = b;
  const up = () => { b.classList.remove('down'); send({ t: 'panel', k, d: 0 }); };
  b.addEventListener('pointerdown', e => { e.preventDefault(); b.setPointerCapture(e.pointerId); b.classList.add('down'); send({ t: 'panel', k, d: 1 }); if (window.foldOut) foldOut(k); });
  b.addEventListener('pointerup', up); b.addEventListener('pointercancel', up);
}
const slider = {};
let sliderVals = { vol: 0.8, tune: 0.5, a: 0.5, b: 0.5 };
try { Object.assign(sliderVals, JSON.parse(localStorage.dss1sliders || '{}')); } catch (e) { }
function setSlider(id, v) {
  v = Math.max(0, Math.min(1, v)); sliderVals[id] = v;
  const s = SLIDERS.find(x => x[0] === id); slider[id].firstChild.style.top = ((1 - v) * 86) + '%';
  if (id === 'vol') send({ t: 'mix', v: 8, w: 0, x: v * v * 1.2 }); else send({ t: 'analog', ch: s[2], v });
  try { localStorage.dss1sliders = JSON.stringify(sliderVals); } catch (e) { }
}
for (const [id, r] of SLIDERS) {
  const el = document.createElement('div'); el.className = 'slider'; el.title = { vol: 'MASTER VOLUME', tune: 'MASTER TUNE', a: 'DATA ENTRY A', b: 'DATA ENTRY B' }[id];
  place(el, r); el.appendChild(document.createElement('i')); face.appendChild(el); slider[id] = el;
  let y0 = 0, v0 = 0;
  el.addEventListener('pointerdown', e => { e.preventDefault(); el.setPointerCapture(e.pointerId); y0 = e.clientY; v0 = sliderVals[id]; });
  el.addEventListener('pointermove', e => { if (!el.hasPointerCapture(e.pointerId)) return; setSlider(id, v0 - (e.clientY - y0) / el.getBoundingClientRect().height); });
  el.addEventListener('dblclick', () => setSlider(id, id === 'vol' ? 0.8 : 0.5));
}
// the keyboard: 61 keys C2..C7 (keys 0..60 = MIDI 36..96), white keys from the photo, black keys on top
const WHITE = [0, 2, 4, 5, 7, 9, 11], keyEl = [];
(function () {
  const kb = document.createElement('div'); place(kb, KB); kb.style.position = 'absolute'; kb.style.touchAction = 'none'; face.appendChild(kb);
  // where each key really is on the photo (measured from it: the gaps between the white keys low down, and the
  // black keys' edges; the photo is a little narrower at the right, so the keys are not evenly spaced)
  const KEYW = [952, 1037, 1122, 1206, 1291, 1377, 1461, 1546, 1630, 1717, 1799, 1882, 1967, 2050, 2134, 2219, 2301, 2386, 2469, 2553, 2638, 2722, 2807, 2889, 2974, 3057, 3141, 3226, 3310, 3393, 3478, 3560, 3645, 3728, 3811, 3893, 3975];
  const KEYB = [[1009, 1059], [1118, 1167], [1264, 1313], [1360, 1409], [1455, 1505], [1600, 1651], [1703, 1757], [1848, 1899], [1943, 1992], [2038, 2088], [2181, 2232], [2283, 2335], [2430, 2479], [2523, 2573], [2617, 2670], [2763, 2815], [2868, 2922], [3018, 3065], [3111, 3160], [3206, 3258], [3349, 3402], [3454, 3506], [3599, 3653], [3692, 3748], [3787, 3843]];
  const kx = x => (x - 952) / (3975 - 952) * 100;
  let w = 0, bi = 0;
  for (let k = 0; k <= 60; k++) {
    const pc = k % 12, isW = WHITE.includes(pc), el = document.createElement('div');
    if (isW) { el.className = 'wkey'; Object.assign(el.style, { left: kx(KEYW[w]) + '%', width: kx(KEYW[w + 1]) - kx(KEYW[w]) + '%', top: '0', height: '100%' }); w++; }
    else { const [l, r] = KEYB[bi++]; el.className = 'bkey'; Object.assign(el.style, { left: kx(l) + '%', width: kx(r) - kx(l) + '%', top: '0', height: '65%', zIndex: 2 }); }
    el.dataset.k = k; kb.appendChild(el); keyEl[k] = el;
  }
  const active = new Map();   // pointer -> key
  const keyAt = (x, y) => { const el = document.elementFromPoint(x, y); return el && el.dataset && el.dataset.k !== undefined && kb.contains(el) ? +el.dataset.k : -1; };
  const velFrom = (e, k) => { const r = keyEl[k].getBoundingClientRect(); const f = (e.clientY - r.top) / r.height; return Math.max(20, Math.min(127, Math.round(40 + f * 100))); };
  const down = (id, k, e) => { if (k < 0) return; active.set(id, k); keyEl[k].classList.add('down'); send({ t: 'key', k, v: velFrom(e, k), d: 1 }); };
  const up = id => { const k = active.get(id); if (k === undefined) return; active.delete(id); keyEl[k].classList.remove('down'); send({ t: 'key', k, d: 0 }); };
  kb.addEventListener('pointerdown', e => { e.preventDefault(); kb.setPointerCapture(e.pointerId); down(e.pointerId, keyAt(e.clientX, e.clientY), e); });
  kb.addEventListener('pointermove', e => { if (!active.has(e.pointerId)) return; const k = keyAt(e.clientX, e.clientY); if (k >= 0 && k !== active.get(e.pointerId)) { up(e.pointerId); down(e.pointerId, k, e); } });
  kb.addEventListener('pointerup', e => up(e.pointerId)); kb.addEventListener('pointercancel', e => up(e.pointerId));
})();
// the joystick: X bends pitch (ADC 0), +Y is OSC MG, -Y is VCF MG (ADC 1); it springs back
(function () {
  const j = $('joy') || document.createElement('div'); j.id = 'joy'; place(j, JOY); j.appendChild(document.createElement('i')); face.appendChild(j);
  const setp = (x, y) => { j.firstChild.style.transform = `translate(${x * 60}%, ${-y * 60}%)`; send({ t: 'analog', ch: 0, v: 0.5 + x / 2 }); send({ t: 'analog', ch: 1, v: 0.5 + y / 2 }); };
  j.addEventListener('pointerdown', e => { e.preventDefault(); j.setPointerCapture(e.pointerId); });
  j.addEventListener('pointermove', e => { if (!j.hasPointerCapture(e.pointerId)) return; const r = j.getBoundingClientRect(); setp(Math.max(-1, Math.min(1, (e.clientX - r.left) / r.width * 2 - 1)), Math.max(-1, Math.min(1, 1 - (e.clientY - r.top) / r.height * 2))); });
  const rel = () => setp(0, 0); j.addEventListener('pointerup', rel); j.addEventListener('pointercancel', rel);
})();
// the disk slot: a tap opens the DISK page
const slot = document.createElement('div'); slot.id = 'slot'; slot.title = 'Disk drive'; place(slot, SLOT); face.appendChild(slot); slot.onclick = () => Lay.show('disk');
// the LCD
const lcdc = $('lcdc'); place(lcdc, LCDR);
const FONT = [0,0,0,0,0,0,0,0,4,4,4,4,0,0,4,0,10,10,10,0,0,0,0,0,10,10,31,10,31,10,10,0,4,15,20,14,5,30,4,0,24,25,2,4,8,19,3,0,12,18,20,8,21,18,13,0,12,4,8,0,0,0,0,0,2,4,8,8,8,4,2,0,8,4,2,2,2,4,8,0,0,4,21,14,21,4,0,0,0,4,4,31,4,4,0,0,0,0,0,0,12,4,8,0,0,0,0,31,0,0,0,0,0,0,0,0,0,12,12,0,0,1,2,4,8,16,0,0,14,17,19,21,25,17,14,0,4,12,4,4,4,4,14,0,14,17,1,2,4,8,31,0,31,2,4,2,1,17,14,0,2,6,10,18,31,2,2,0,31,16,30,1,1,17,14,0,6,8,16,30,17,17,14,0,31,1,2,4,8,8,8,0,14,17,17,14,17,17,14,0,14,17,17,15,1,2,12,0,0,12,12,0,12,12,0,0,0,12,12,0,12,4,8,0,2,4,8,16,8,4,2,0,0,0,31,0,31,0,0,0,8,4,2,1,2,4,8,0,14,17,1,2,4,0,4,0,14,17,1,13,21,21,14,0,14,17,17,17,31,17,17,0,30,17,17,30,17,17,30,0,14,17,16,16,16,17,14,0,28,18,17,17,17,18,28,0,31,16,16,30,16,16,31,0,31,16,16,30,16,16,16,0,14,17,16,23,17,17,15,0,17,17,17,31,17,17,17,0,14,4,4,4,4,4,14,0,7,2,2,2,2,18,12,0,17,18,20,24,20,18,17,0,16,16,16,16,16,16,31,0,17,27,21,21,17,17,17,0,17,17,25,21,19,17,17,0,14,17,17,17,17,17,14,0,30,17,17,30,16,16,16,0,14,17,17,17,21,18,13,0,30,17,17,30,20,18,17,0,15,16,16,14,1,1,30,0,31,4,4,4,4,4,4,0,17,17,17,17,17,17,14,0,17,17,17,17,17,10,4,0,17,17,17,21,21,21,10,0,17,17,10,4,10,17,17,0,17,17,17,10,4,4,4,0,31,1,2,4,8,16,31,0,14,8,8,8,8,8,14,0,17,10,31,4,31,4,4,0,14,2,2,2,2,2,14,0,4,10,17,0,0,0,0,0,0,0,0,0,0,0,31,0,8,4,2,0,0,0,0,0,0,0,14,1,15,17,15,0,16,16,22,25,17,17,30,0,0,0,14,16,16,17,14,0,1,1,13,19,17,17,15,0,0,0,14,17,31,16,14,0,6,9,8,28,8,8,8,0,0,15,17,17,15,1,14,0,16,16,22,25,17,17,17,0,4,0,12,4,4,4,14,0,2,0,6,2,2,18,12,0,16,16,18,20,24,20,18,0,12,4,4,4,4,4,14,0,0,0,26,21,21,17,17,0,0,0,22,25,17,17,17,0,0,0,14,17,17,17,14,0,0,0,30,17,30,16,16,0,0,0,13,19,15,1,1,0,0,0,22,25,16,16,16,0,0,0,14,16,14,1,30,0,8,8,28,8,8,9,6,0,0,0,17,17,17,19,13,0,0,0,17,17,17,10,4,0,0,0,17,21,21,21,10,0,0,0,17,10,4,10,17,0,0,0,17,17,15,1,14,0,0,0,31,2,4,8,31,0,2,4,4,8,4,4,2,0,4,4,4,4,4,4,4,0,8,4,4,2,4,4,8,0,0,4,2,31,2,4,0,0,0,4,8,31,8,4,0,0];   // the LCD's 5 x 8 glyphs, 0x20..0x7F (from core/lcd.h)
let lastLcd = '', lastLcdDraw = 0, loadAvg = 0;
function drawLcdTo(cv, text, cur, cg) {
  const W = 20 * 6 + 1, H = 2 * 9 + 1;
  if (cv.width !== W * 4) { cv.width = W * 4; cv.height = H * 4; }
  const g = cv.getContext('2d'); g.fillStyle = '#9fd7cf'; g.fillRect(0, 0, cv.width, cv.height);
  for (let i = 0; i < 40; i++) {
    const c = text.charCodeAt(i) || 32, x0 = (i % 20) * 6 + 1, y0 = Math.floor(i / 20) * 9 + 1;
    for (let r = 0; r < 8; r++) {
      let bits = c < 8 ? (cg[(c & 7) * 8 + r] | 0) : (c >= 32 && c < 128 ? FONT[(c - 32) * 8 + r] : (c >= 0xA0 ? 0x1F * (r === 7 ? 0 : 0) : 0));
      if (i === cur && r === 7) bits = 31;
      for (let b = 0; b < 5; b++) { g.fillStyle = bits & (16 >> b) ? '#1c3a40' : '#8cc8bf'; g.fillRect((x0 + b) * 4, (y0 + r) * 4, 3.6, 3.6); }
    }
  }
}
function drawLcd() { if (!S) return; drawLcdTo(lcdc, S.lcd, S.cur, S.cg); }

// ------------------------------------------------------------------ status from the machine
let lastProgSeq = -1, prog = null, midiOuts = [];
function status(m) {
  const key = m.lcd + m.cur + m.cg.join();
  if (key !== lastLcd || Date.now() - lastLcdDraw > 1000) { lastLcd = key; lastLcdDraw = Date.now(); drawLcd(); const p = $('plcd'); if (p) p.textContent = m.lcd.slice(0, 20) + '\n' + m.lcd.slice(20); }
  for (const [k, [g, b]] of Object.entries(LED)) hot[k].classList.toggle('lit', (m.leds & g) !== 0 && (m.leds & b) !== 0);
  slot.classList.toggle('has', m.disk > 0); slot.classList.toggle('busy', !!m.busy);
  if (m.prog) { prog = m.prog; drawParams(); drawDdl(); }
  if (m.midiOut && midiOuts.length) for (const o of midiOuts) try { o.send(m.midiOut); } catch (e) { }
  const v = Lay.view;
  if (v === 'mixer') drawMeters(); if (v === 'seq') drawSeqLive(); if (v === 'fx') drawRackPeaks();
  $('xInfo').textContent = m.sxPending ? `sending… (${m.sxPending} left)` : `loads completed ${m.sxOk}, errors ${m.sxErr}`;
  loadAvg = loadAvg * 0.95 + (m.load || 0) * 0.05;
  if (Lay.view === 'setup') $('uDiag').textContent = `audio ${ctx ? ctx.state : '-'} ${ctx ? ctx.sampleRate : ''} Hz · machine load ${Math.round(loadAvg * 100)}% · LCD "${m.lcd.slice(0, 20).trim()} | ${m.lcd.slice(20).trim()}" · LEDs ${m.leds.toString(16)} · build ${BUILD}`;
  if (m.progNames) { progNames = m.progNames; msNames = m.msNames; }
  soundsTick(m);
  const d = $('dStatus'); d.textContent = m.disk ? (diskName || 'disk') + (m.disk & 2 ? ' (changed: save it to keep it)' : '') + (m.busy ? ' — drive busy' : '') : 'no disk in the drive';
}
let onLayout = pg => { placeFace(); if (S) drawLcd(); };

// ------------------------------------------------------------------ portrait panel: the LCD and every key, big
(function () {
  const g = $('pkeys');
  const order = [31, 30, 29, 13, 14, 15, 21, 28, 0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27, 12, 20, 22];
  for (const k of order) {
    const [, name] = PANEL.find(p => p[0] === k), b = document.createElement('button'); b.textContent = name.replace('DATA ENTRY ', ''); Object.assign(b.style, { minHeight: '0', height: 'clamp(30px, 5.2vh, 42px)', padding: '2px', fontSize: '12px', overflow: 'hidden', lineHeight: '1.1' });
    b.addEventListener('pointerdown', e => { e.preventDefault(); send({ t: 'panel', k, d: 1 }); });
    const up = () => send({ t: 'panel', k, d: 0 }); b.addEventListener('pointerup', up); b.addEventListener('pointercancel', up);
    g.appendChild(b);
  }
})();

// ---- bigger: views made of slices of the photo (crop pixels): src rect -> dst rect in the view
const PANELS_INIT = { A: [360, 410, 1510, 450], B: [1870, 410, 1430, 450], C: [3150, 410, 906, 450] };
function makeView(panel, tall) {
  const W = panel[2], Hb = W / (320 / 340 + 2999 / 504), jw = 320 * Hb / 340, Hp = panel[3] * (tall || 1);   // the buttons may grow taller to fill the screen
  return { W, H: Hp + Hb, slices: [
    { s: panel, d: [0, 0, W, Hp] },
    { s: [120, 1040, 320, 340], d: [0, Hp, jw, Hb] },
    { s: [933, 956, 2999, 504], d: [jw, Hp, W - jw, Hb] }] };
}
const SPLIT = 2455;
function portView() {
  const L = [360, 410, SPLIT - 360, 450], Rt = [SPLIT, 410, 4056 - SPLIT, 450], W = L[2];
  const n = makeView([0, 0, W, 0]), Hb = n.H, jw = n.slices[1].d[2], Hp = 450;
  return { W, H: 2 * Hp + Hb, slices: [
    { s: L, d: [0, 0, W, Hp] }, { s: Rt, d: [(W - Rt[2]) / 2, Hp, Rt[2], Hp] },
    { s: [120, 1040, 320, 340], d: [0, 2 * Hp, jw, Hb] }, { s: [933, 956, 2999, 504], d: [jw, 2 * Hp, W - jw, Hb] }] };
}
const smallView = v => v === 'whole' || v === 'port';
// WHOLE leaves out the plain lid above the panel
var VIEWS = { whole: { W: PW, H: PH - 380, slices: [{ s: [0, 380, PW, PH - 380], d: [0, 0, PW, PH - 380] }] },
  port: portView(), A: makeView(PANELS_INIT.A), B: makeView(PANELS_INIT.B), C: makeView(PANELS_INIT.C) };
var fview = 'auto', shownView = '';
try { fview = localStorage.dss1fview || 'auto'; } catch (e) { }
function curView() {
  if (innerWidth <= innerHeight) return 'port';    // portrait: the machine on top (its panel in two rows), the big panel page under it
  if (fview && fview !== 'auto' && VIEWS[fview]) return fview;
  const w = faceBox.parentNode.clientWidth || innerWidth;   // the whole photo only on a big screen
  return w >= 1600 ? 'whole' : 'B';
}
// the panel in three closer views, each with the joystick and keyboard as a slim row under it (the keys keep their
// own proportions; the room goes to the buttons)
const PANELS = { A: [360, 410, 1510, 450], B: [1870, 410, 1430, 450], C: [3150, 410, 906, 450] }, ORDER = ['A', 'B', 'C'];
// the DSS-1 logo (from the photo) shown on the views that do not have it in place: [view, x, y, height] in view units
const LOGO = [360, 420, 560, 190], LOGO_AT = { B: [290, 4, 64], C: [16, 2, 52] };
function fitViews() {
  const land = innerWidth > innerHeight, rail = document.body.classList.contains('folded') ? 0 : Math.max(64, Math.min(96, innerWidth * 0.085));
  for (const k of ORDER) {
    const n = makeView(PANELS[k]); let t = 1;
    if (land) { const want = n.W * innerHeight / (innerWidth - rail); t = Math.max(1, Math.min(1.3, (want - (n.H - PANELS[k][3])) / PANELS[k][3])); }
    VIEWS[k] = makeView(PANELS[k], t);
    const L = LOGO_AT[k]; if (L) VIEWS[k].slices.push({ s: LOGO, d: [L[0], L[1], L[2] * LOGO[2] / LOGO[3], L[2]], logo: true });
  }
  // FULL VIEW: the spare height goes to the control panel (up to 2.4x taller), the keys keep their shape (at most 1.25x)
  const top = 580, kb = 500; let pt = 1, st = 1;
  if (land) {
    const want = PW * innerHeight / (innerWidth - rail);
    pt = Math.max(1, Math.min(2.4, (want - kb * 1.2) / top));
    st = Math.max(1, Math.min(1.25, (want - top * pt) / kb));
  }
  // PORTRAIT: the panel cut in two at the gap after CURSOR (left half over right half), then the joystick and keys
  VIEWS.port = portView();
  VIEWS.whole = { W: PW, H: top * pt + kb * st, slices: [{ s: [0, 380, PW, top], d: [0, 0, PW, top * pt] }, { s: [0, 380 + top, PW, kb], d: [0, top * pt, PW, kb * st] }] };
}
function mapRect(r) {
  if (!VIEWS) return r;   // (before the views are set up: placed again by placeFace)
  const V = VIEWS[curView()], x = r[0] * PW, y = r[1] * PH, w = r[2] * PW, h = r[3] * PH, cx = x + w / 2, cy = y + h / 2;
  for (const { s, d, logo } of V.slices) {
    if (logo) continue;
    if (cx < s[0] || cx > s[0] + s[2] || cy < s[1] || cy > s[1] + s[3]) continue;
    const kx = d[2] / s[2], ky = d[3] / s[3];
    return [(d[0] + (x - s[0]) * kx) / V.W, (d[1] + (y - s[1]) * ky) / V.H, w * kx / V.W, h * ky / V.H];
  }
  return null;
}
window.faceView = () => { fitViews(); const V = VIEWS[curView()]; return [V.W, V.H]; };
const photo = new Image(); photo.src = 'faceplate.jpg'; photo.onload = () => { shownView = ''; placeFace(); };
let shownH = 0;
function placeFace() {
  const v = curView(), V = VIEWS[v];
  if (V.H !== shownH) { shownH = V.H; shownView = ''; }
  Object.assign(face.style, { width: '100%', height: '100%', left: 0, top: 0 });
  if (v !== shownView && photo.complete && photo.naturalWidth) {
    shownView = v;
    const cv = $('faceimg'), k = Math.min(1, 2400 / V.W); cv.width = Math.round(V.W * k); cv.height = Math.round(V.H * k);
    const g = cv.getContext('2d'), f = photo.naturalWidth / PW;
    for (const { s, d } of V.slices) g.drawImage(photo, s[0] * f, s[1] * f, s[2] * f, s[3] * f, d[0] * k, d[1] * k, d[2] * k, d[3] * k);
    for (const [el, r] of PLACED) placeOne(el, r);
  }
  $('fnav').style.display = innerWidth <= innerHeight ? 'none' : '';
  $('fW').classList.toggle('on', v === 'whole'); $('fL').disabled = v === 'A'; $('fR').disabled = v === 'C';
  // FULL VIEW: the LCD drawn bigger, over the blank panel around it, so its text can be read
  const m = mapRect(v === 'whole' ? R(1775, 450, 2430, 640) : LCDR);
  if (m) {
    // the display keeps the real glass's shape (as on the photo: 292 x 64) inside the space it is given, never stretched
    const fw = face.offsetWidth || 1, fh = face.offsetHeight || 1, A = 292 / 64;
    let w = m[2] * fw, h = m[3] * fh; if (w / h > A) w = h * A; else h = w / A;
    const x = m[0] * fw + (m[2] * fw - w) / 2, y = m[1] * fh + (m[3] * fh - h) / 2;
    Object.assign(lcdc.style, { left: x / fw * 100 + '%', top: y / fh * 100 + '%', width: w / fw * 100 + '%', height: h / fh * 100 + '%', zIndex: smallView(v) ? 4 : '' });
  } else placeOne(lcdc, LCDR);
  sizeLabels();
}
function setView(v) { fview = v; try { localStorage.dss1fview = v; } catch (e) { } Lay.layout(); }
const step = d => { const v = curView(), i = v === 'whole' ? 1 : ORDER.indexOf(v); setView(ORDER[Math.max(0, Math.min(2, i + d))]); };
$('fL').onclick = () => step(-1); $('fR').onclick = () => step(1); $('fW').onclick = () => setView(curView() === 'whole' ? 'B' : 'whole');
// swipe on the photo (not on a control) moves between the halves
let swx = null;
faceBox.addEventListener('pointerdown', e => { swx = (e.target === face || e.target === faceBox || e.target.id === 'faceimg') ? e.clientX : null; });
faceBox.addEventListener('pointerup', e => { if (swx === null) return; const dx = e.clientX - swx; swx = null; if (Math.abs(dx) > 50 && curView() !== 'whole') step(dx < 0 ? 1 : -1); });

// ---- the writing, printed again so it can be read (the photo's own lettering is too small and soft)
const LABELS = [];
// each label also has a short form for FULL VIEW, where the machine is small: short words printed big enough to read
const SHORT = { 'DEL/CANCEL': 'DEL', COMPARE: 'CMP', ENTER: 'ENT', 'SAMPLE': 'SMPL', 'EDIT SAMPLE': 'EDIT', 'CREATE WAVE': 'WAVE', 'MULTI SOUND': 'M.SND',
  SYSTEM: 'SYS', 'DISK UTILITY': 'DISK', 'PROG. PARAM.': 'PROG', 'MASTER VOLUME': 'VOL', 'MASTER TUNE': 'TUNE', 'DATA ENTRY A': 'A', 'DATA ENTRY B': 'B', CURSOR: '', NO: '◀', YES: '▶' };
function label(text, r, cls) { const d = document.createElement('div'); d.className = 'lbl' + (cls ? ' ' + cls : ''); d.textContent = text; place(d, r); face.appendChild(d); LABELS.push([d, r, text]); }
const LBLN = { 0: '', 1: '', 2: '', 3: '', 20: 'NO', 22: 'YES', 13: 'SAMPLE', 14: 'EDIT SAMPLE', 15: 'CREATE WAVE', 21: 'MULTI SOUND', 28: 'MIDI', 31: 'SYSTEM', 30: 'DISK UTILITY', 29: 'PROG. PARAM.' };
for (const [k, name, r] of PANEL) {
  const t = k in LBLN ? LBLN[k] : name; if (!t) continue;
  const wide = k >= 13 && [13, 14, 15, 21, 28, 29, 30, 31].includes(k);
  const w = r[2] * (wide ? 2.3 : [8, 16].includes(k) ? 1.55 : 1.25), h = r[3] * 0.62;
  label(t, [r[0] + r[2] / 2 - w / 2, r[1] - h - r[3] * 0.08, w, h]);
}
const SL_NAMES = ['MASTER VOLUME', 'MASTER TUNE', 'DATA ENTRY A', 'DATA ENTRY B'];
SLIDERS.forEach(([, r], i) => { const w = r[2] * 2.8, h = (40 / PH); label(SL_NAMES[i], [r[0] + r[2] / 2 - w / 2, (465 - Y0) / PH, w, h], 'blue'); });
label('CURSOR', R(2318, 716, 2440, 740));
// labels shrink until they fit their place; if that is too small to read they step aside (the photo shows through)
function sizeLabels() {
  for (const [d, r] of LABELS) {
    if (!mapRect(r)) continue;
    d.style.marginLeft = ''; d.style.transform = '';
    if (smallView(curView())) {   // short words, at least 9 px, allowed to spill over their place a little
      const t = LABELS.find(x => x[0] === d)[2], sh = t in SHORT ? SHORT[t] : t;
      if (!sh) { d.style.visibility = 'hidden'; continue; }
      d.textContent = sh; d.style.visibility = ''; d.style.overflow = 'visible';
      const hpx = d.offsetHeight; d.style.fontSize = Math.max(9, Math.min(14, hpx * 1.1)) + 'px';
      continue;
    }
    { const t = LABELS.find(x => x[0] === d)[2]; if (d.textContent !== t) d.textContent = t; d.style.overflow = ''; }
    d.style.visibility = ''; const hpx = d.offsetHeight; if (!hpx) continue;
    let f = Math.min(16, hpx * 0.9); d.style.fontSize = f + 'px';
    d.style.transform = '';
    while (f > 8 && d.scrollWidth > d.clientWidth + 0.5) { f -= 0.5; d.style.fontSize = f + 'px'; }
    if (d.scrollWidth > d.clientWidth + 0.5) { const k = d.clientWidth / d.scrollWidth; if (k < 0.6) d.style.visibility = 'hidden'; else { d.style.fontSize = f / k * k + 'px'; d.style.transform = `scaleX(${k.toFixed(3)})`; d.style.width = d.scrollWidth + 'px'; d.style.marginLeft = (-(d.scrollWidth - d.clientWidth) / 2) + 'px'; } }
  }
  // FULL VIEW: no word may sit on another one (smaller first, then the later one goes)
  if (smallView(curView())) {
    const shown = LABELS.map(x => x[0]).filter(d => d.style.visibility !== 'hidden' && d.textContent);
    const box = d => { const r = d.getBoundingClientRect(), t = d.firstChild && document.createRange(); if (t) { t.selectNodeContents(d); const q = t.getBoundingClientRect(); if (q.width) return q; } return r; };
    const hit = (a, b) => a.left < b.right - 1 && b.left < a.right - 1 && a.top < b.bottom - 1 && b.top < a.bottom - 1;
    const lcdBox = lcdc.getBoundingClientRect();
    for (let i = 0; i < shown.length; i++) {
      const d = shown[i];
      for (let f = parseFloat(d.style.fontSize) || 9; ; f -= 0.5) {
        const a = box(d), bad = hit(a, lcdBox) || shown.slice(0, i).some(o => o.style.visibility !== 'hidden' && hit(a, box(o)));
        if (!bad) break;
        if (f <= 8) { d.style.visibility = 'hidden'; break; }
        d.style.fontSize = (f - 0.5) + 'px';
      }
    }
  }
  // each legend box: readable lettering first, then as many lines as fit; too small boxes stay plain (tap still opens)
  for (const g of LEGS) {
    if (!mapRect(g.r)) continue;
    const hpx = g.el.offsetHeight; if (!hpx) continue;
    if (hpx < 13 || (smallView(curView()) && LEGS.some(x => x.el.offsetHeight < 30))) { g.el.innerHTML = ""; g.el.style.background = "transparent"; continue; }   // all or none, so WHOLE stays tidy
    g.el.style.background = '';
    const f = Math.max(8, Math.min(13, hpx / 3.4)), rows = Math.max(1, Math.floor(hpx / (f * 1.2)));
    g.el.style.fontSize = Math.min(f, hpx / 1.25) + 'px';
    const n = rows - 1, shown = n <= 0 ? 0 : (g.list.length > n ? Math.max(0, n - 1) : n);
    g.el.innerHTML = `<span><b>${g.title}</b></span>` + g.list.slice(0, shown).map(([k, t]) => `<span>${k} ${t}</span>`).join('') + (n > 0 && g.list.length > shown ? `<span>▸ tap: all ${g.list.length}</span>` : '');
  }
}
// ---- the function legend beside the mode keys: a tap shows it big, a tap on a line runs it
const NUMKEY = { 0: 24, 1: 25, 2: 26, 3: 27, 4: 17, 5: 18, 6: 19, 7: 9, 8: 10, 9: 11 };
const LEGEND = [
  [13, 'SAMPLE', R(2640, 490, 3060, 545), [['', 'Choose the rate (16, 24, 32, 48 kHz) with DATA ENTRY, set the level, ENTER to sample']]],
  [14, 'EDIT SAMPLE', R(2640, 560, 3060, 615), [['1', 'Select sample from'], ['2', 'Auto repeat']]],
  [15, 'CREATE WAVEFORM', R(2640, 630, 3060, 685), [['1', 'Draw with slider A'], ['2', 'Harmonic synth']]],
  [21, 'MULTI SOUND', R(2640, 700, 3060, 755), [['0', 'Get sounds (then 1–9 work on the multisound)']]],
  [28, 'MIDI', R(2640, 770, 3060, 830), [['1', 'Channel select'], ['2', 'PGM change / mod / after touch'], ['3', 'Omni mode'], ['4', 'Local control'], ['5', 'Save MIDI parameters']]],
  [31, 'SYSTEM', R(3220, 485, 4040, 545), [['1', 'Get system'], ['2', 'Save system'], ['3', 'Program directory'], ['4', 'Get program'], ['5', 'Get all programs'], ['6', 'Save all programs'], ['7', 'Multisound directory'], ['8', 'Erase multisound'], ['9', 'Get multisound']]],
  [30, 'DISK UTILITY', R(3220, 556, 4040, 615), [['0', 'Format disk'], ['1', 'Protect disk'], ['2', 'Program directory'], ['3', 'Multisound directory'], ['4', 'Sound directory'], ['5', 'Delete sound'], ['6', 'Delete multisound'], ['7', 'Disk status']]],
  [29, 'PROGRAM PARAMETER', R(3220, 628, 4040, 840), null],
];
const LEGS = [];
function buildLegend() {
for (const [k, title, r, list0] of LEGEND) {
  const list = list0 || [['00', 'Init parameters'], ...PARAMS.filter(p => p.length > 1).reduce((a, p) => { const f = p[2].slice(1); if (!a.some(x => x[0] === f)) a.push([f, p[3]]); else a.find(x => x[0] === f)[1] += ' / ' + p[3].replace(/^(OSC|VCF|VCA|DDL-\d|Vel →|AT →) ?/, ''); return a; }, [])];
  const el = document.createElement('div'); el.className = 'leg'; place(el, r);
  el.innerHTML = `<span><b>${title}</b></span>` + list.slice(0, 6).map(([n, t]) => `<span>${n} ${t}</span>`).join('') + (list.length > 6 ? `<span>… ${list.length - 6} more</span>` : '');
  el.addEventListener('click', () => openLegend(k, title, list));
  face.appendChild(el); LEGS.push({ el, r, title, list });
}
}
const tap = (k, ms) => new Promise(ok => { send({ t: 'panel', k, d: 1 }); setTimeout(() => { send({ t: 'panel', k, d: 0 }); setTimeout(ok, ms || 260); }, 140); });
function openLegend(k, title, list) {
  $('legT').textContent = title; const g = $('legL'); g.innerHTML = '';
  for (const [n, t] of list) {
    const b = document.createElement('button'); b.innerHTML = `<b>${n ? (k === 29 ? 'F' : '') + n : '▶'}</b>${t}`;
    b.onclick = async () => { $('legpop').style.display = 'none'; await tap(k, 350); for (const ch of n) if (ch in NUMKEY) await tap(NUMKEY[ch]); };
    g.appendChild(b);
  }
  $('legpop').style.display = 'flex';
  let f = 15; g.style.setProperty('--lf', f + 'px');   // shrink until every line shows (no scrolling)
  while (f > 10 && g.scrollHeight > g.clientHeight + 1) { f -= 0.5; g.style.setProperty('--lf', f + 'px'); g.querySelectorAll('button').forEach(b => b.style.padding = f < 13 ? '4px 7px' : ''); }
}
$('legX').onclick = () => $('legpop').style.display = 'none';
// in landscape a mode key opens its function list over the keyboard row (tap a line to run it, ✕ to close)
window.foldOut = k => {
  const L = LEGEND.find(x => x[0] === k), box = $('fold');
  if (!L || innerWidth <= innerHeight) return;
  const g = LEGS.find(x => x.el && x.title === L[1]); const list = g ? g.list : L[3];
  box.innerHTML = `<div class="fh"><b>${L[1]}</b><span>tap a function</span><button>✕</button></div><div class="fl"></div>`;
  box.querySelector('button').onclick = () => box.style.display = 'none';
  const fl = box.querySelector('.fl');
  for (const [n, t] of list) {
    const b = document.createElement('button'); b.innerHTML = `<b>${n ? (k === 29 ? 'F' : '') + n : '▶'}</b> ${t}`;
    b.onclick = async () => { for (const ch of n) if (ch in NUMKEY) await tap(NUMKEY[ch]); };
    fl.appendChild(b);
  }
  // the keyboard row of the view: the panel slice's bottom down to the end
  // short lists over the keyboard row, long ones (PROGRAM PARAMETER) over the whole machine
  const V = VIEWS[curView()], top = list.length > 12 ? 0 : V.slices[0].d[3] / V.H;
  Object.assign(box.style, { display: 'flex', top: top * 100 + '%' });
  let f = 14; fl.style.setProperty('--ff', f + 'px');
  const fit = () => { while (f > 9 && fl.scrollHeight > fl.clientHeight + 1) { f -= 0.5; fl.style.setProperty('--ff', f + 'px'); } };
  fit(); requestAnimationFrame(fit);
};

// portrait: the four sliders as bars and a two-octave keyboard under the keys
(function () {
  const box = $('psl');
  for (const [id, , , lbl] of [['vol', 0, 0, 'VOLUME'], ['tune', 0, 0, 'TUNE'], ['a', 0, 0, 'DATA A'], ['b', 0, 0, 'DATA B']]) {
    const el = document.createElement('div'); el.className = 'ps'; el.innerHTML = `<i></i><span>${lbl}</span>`; box.appendChild(el);
    const draw = () => el.firstChild.style.width = sliderVals[id] * 100 + '%';
    const mv = e => { const r = el.getBoundingClientRect(); setSlider(id, (e.clientX - r.left) / r.width); draw(); };
    el.addEventListener('pointerdown', e => { e.preventDefault(); el.setPointerCapture(e.pointerId); mv(e); });
    el.addEventListener('pointermove', e => { if (el.hasPointerCapture(e.pointerId)) mv(e); });
    el.addEventListener('dblclick', () => { setSlider(id, id === 'vol' ? 0.8 : 0.5); draw(); });
    el._draw = draw; setTimeout(draw, 0);
  }
  const kb = $('pkb'); let base = 12;   // key number of the left C (0 = C2)
  const els = [];
  const build = () => {
    kb.innerHTML = ''; els.length = 0;
    const WN = [0, 2, 4, 5, 7, 9, 11], ww = 100 / 15;
    for (let i = 0; i < 15; i++) { const k = base + Math.floor(i / 7) * 12 + WN[i % 7]; if (k > 60) break; const d = document.createElement('div'); d.className = 'w'; Object.assign(d.style, { left: i * ww + '%', width: ww + '%' }); d.dataset.k = k; kb.appendChild(d); els.push(d); }
    for (let i = 0; i < 14; i++) { const pc = WN[i % 7]; if (pc === 4 || pc === 11) continue; const k = base + Math.floor(i / 7) * 12 + pc + 1; if (k > 60) continue; const d = document.createElement('div'); d.className = 'b'; Object.assign(d.style, { left: (i + 1) * ww - ww * 0.3 + '%', width: ww * 0.6 + '%' }); d.dataset.k = k; kb.appendChild(d); els.push(d); }
    const n = k => ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][k % 12] + (Math.floor(k / 12) + 2);
    $('pkOct').textContent = n(base) + ' – ' + n(Math.min(60, base + 24));
  };
  build();
  const act = new Map();
  const at = (x, y) => { const e = document.elementFromPoint(x, y); return e && e.parentNode === kb ? +e.dataset.k : -1; };
  const on = (id, k, e) => { if (k < 0) return; act.set(id, k); const el = els.find(d => +d.dataset.k === k); el && el.classList.add('down'); const r = kb.getBoundingClientRect(); send({ t: 'key', k, v: Math.max(30, Math.min(127, Math.round(40 + (e.clientY - r.top) / r.height * 100))), d: 1 }); };
  const off = id => { const k = act.get(id); if (k === undefined) return; act.delete(id); const el = els.find(d => +d.dataset.k === k); el && el.classList.remove('down'); send({ t: 'key', k, d: 0 }); };
  kb.addEventListener('pointerdown', e => { e.preventDefault(); kb.setPointerCapture(e.pointerId); on(e.pointerId, at(e.clientX, e.clientY), e); });
  kb.addEventListener('pointermove', e => { if (!act.has(e.pointerId)) return; const k = at(e.clientX, e.clientY); if (k >= 0 && k !== act.get(e.pointerId)) { off(e.pointerId); on(e.pointerId, k, e); } });
  kb.addEventListener('pointerup', e => off(e.pointerId)); kb.addEventListener('pointercancel', e => off(e.pointerId));
  $('pkOctD').onclick = () => { base = Math.max(0, base - 12); build(); }; $('pkOctU').onclick = () => { base = Math.min(36, base + 12); build(); };
})();

// ------------------------------------------------------------------ PROGRAM: every parameter (service manual's map)
// [param no, offset, F code, name, min, max, labels or formatter]
const PARAMS = [
  ['OSC'], [63, 65, 'F11', 'OSC 1 octave', 0, 2, ["16'", "8'", "4'"]], [64, 66, 'F11', 'OSC 2 octave', 0, 2, ["16'", "8'", "4'"]],
  [58, 60, 'F12', 'OSC 1 multisound', 0, 15, v => 'M.SOUND ' + (v + 1)], [59, 61, 'F13', 'OSC 2 multisound', 0, 15, v => 'M.SOUND ' + (v + 1)],
  [0, 0, 'F14', 'OSC 1 mix ratio', 0, 100, v => v + '%'], [1, 1, 'F14', 'OSC 2 mix ratio', 0, 100, v => v + '%'],
  [65, 67, 'F15', 'OSC 2 detune', 0, 63], [66, 68, 'F15', 'OSC 2 interval', 0, 11], [61, 63, 'F16', 'Sync', 0, 1, ['OFF', 'ON']],
  [62, 64, 'F16', 'D/A resolution', 0, 4, ['6 bit', '7 bit', '8 bit', '10 bit', '12 bit']],
  [67, 69, 'F17', 'OSC MG select', 0, 3, ['OFF', 'OSC1', 'OSC2', 'BOTH']], [68, 70, 'F17', 'OSC MG frequency', 0, 31], [69, 71, 'F17', 'OSC MG intensity', 0, 15], [70, 72, 'F17', 'OSC MG delay', 0, 15],
  [71, 73, 'F18', 'Auto bend select', 0, 3, ['OFF', 'OSC1', 'OSC2', 'BOTH']], [72, 74, 'F18', 'Auto bend polarity', 0, 1, ['DOWN', 'UP']], [73, 75, 'F19', 'Auto bend time', 0, 31], [2, 2, 'F19', 'Auto bend intensity', 0, 127],
  [3, 3, 'F21', 'Noise level', 0, 63],
  ['VCF'], [4, 4, 'F31', 'VCF mode', 0, 1, ['12 dB', '24 dB']], [5, 5, 'F31', 'VCF EG polarity', 0, 1, ['−', '+']], [6, 6, 'F32', 'Cutoff', 0, 127], [7, 7, 'F32', 'EG intensity', 0, 63],
  [8, 8, 'F33', 'Resonance', 0, 63], [9, 9, 'F33', 'Keyboard track', 0, 63], [10, 10, 'F34', 'VCF MG frequency', 0, 63], [11, 11, 'F34', 'VCF MG delay', 0, 63], [12, 12, 'F34', 'VCF MG intensity', 0, 63],
  [13, 13, 'F35', 'VCF EG attack', 0, 63], [14, 14, 'F35', 'VCF EG decay', 0, 63], [15, 15, 'F35', 'VCF EG break point', 0, 63], [16, 16, 'F35', 'VCF EG slope', 0, 63], [17, 17, 'F35', 'VCF EG sustain', 0, 63], [18, 18, 'F35', 'VCF EG release', 0, 63],
  ['VCA'], [20, 20, 'F36', 'Total level', 0, 63], [19, 19, 'F37', 'VCA decay key track', 0, 127, v => v < 64 ? '+' + v : '−' + (v - 64)],
  [21, 21, 'F38', 'VCA EG attack', 0, 63], [22, 22, 'F38', 'VCA EG decay', 0, 63], [23, 23, 'F38', 'VCA EG break point', 0, 63], [24, 24, 'F38', 'VCA EG slope', 0, 63], [25, 25, 'F38', 'VCA EG sustain', 0, 63], [26, 26, 'F38', 'VCA EG release', 0, 63],
  ['VELOCITY / AFTER TOUCH'], [27, 27, 'F41', 'Vel → auto bend', 0, 63], [28, 28, 'F42', 'Vel → cutoff', 0, 63], [29, 29, 'F43', 'Vel → VCF attack', 0, 63], [30, 30, 'F43', 'Vel → VCF decay', 0, 63], [31, 31, 'F43', 'Vel → VCF slope', 0, 63],
  [32, 32, 'F44', 'Vel → VCA level', 0, 63], [33, 33, 'F45', 'Vel → VCA attack', 0, 63], [34, 34, 'F45', 'Vel → VCA decay', 0, 63], [35, 35, 'F45', 'Vel → VCA slope', 0, 63], [75, 77, 'F46', 'Vel → OSC change', 0, 31],
  [36, 36, 'F51', 'AT → OSC MG', 0, 15], [37, 37, 'F52', 'AT → VCF', 0, 15], [38, 38, 'F52', 'AT VCF target', 0, 1, ['MG', 'CUTOFF']], [39, 39, 'F53', 'AT → VCA level', 0, 15],
  ['JOYSTICK / KEYS'], [40, 40, 'F61', 'Bend range', 0, 12], [41, 41, 'F62', 'Joystick VCF sweep', 0, 1, ['OFF', 'ON']], [76, 78, 'F63', 'Key assign', 0, 2, ['POLY 2', 'POLY 1', 'UNISON']],
  [77, 79, 'F64', 'Unison voices', 0, 3, ['2', '4', '6', '8']], [74, 76, 'F64', 'Unison detune', 0, 7, v => v + 1],
  ['EQ / DDL'], [42, 42, 'F65', 'EQ treble', 0, 12, v => (v - 4 > 0 ? '+' : '') + (v - 4)], [43, 43, 'F65', 'EQ bass', 0, 12, v => (v - 4 > 0 ? '+' : '') + (v - 4)],
  [44, 44, 'F71', 'DDL MG-A frequency', 0, 63], [45, 45, 'F71', 'DDL MG-B frequency', 0, 63],
  [46, 46, 'F81', 'DDL-1 time', 0, 500, v => v + ' ms'], [47, 48, 'F82', 'DDL-1 feedback', 0, 15], [48, 49, 'F83', 'DDL-1 effect level', 0, 15], [49, 50, 'F84', 'DDL-1 MG-A', 0, 63], [50, 51, 'F84', 'DDL-1 MG-B', 0, 63],
  [51, 52, 'F91', 'DDL-2 input', 0, 1, ['DIRECT', 'DDL-1']], [52, 53, 'F92', 'DDL-2 time', 0, 500, v => v + ' ms'], [53, 55, 'F93', 'DDL-2 feedback', 0, 15], [54, 56, 'F94', 'DDL-2 effect level', 0, 15],
  [55, 57, 'F95', 'DDL-2 MG-A', 0, 63], [56, 58, 'F95', 'DDL-2 MG-B', 0, 63], [57, 59, 'F96', 'DDL-2 mod invert', 0, 1, ['NORMAL', 'INVERT']],
];
const pval = (p, off) => (p[0] === 46 || p[0] === 52) ? (prog[off] | (prog[off + 1] << 7)) : prog[off];
const pfmt = (p, v) => typeof p[6] === 'function' ? p[6](v) : Array.isArray(p[6]) ? (p[6][v] ?? v) : String(v);
const pEls = {};
(function buildParams() {
  const box = $('params'); let sec = null;
  for (const p of PARAMS) {
    if (p.length === 1) { sec = document.createElement('section'); sec.className = 'two'; sec.setAttribute('data-split', ''); sec.innerHTML = `<h3>${p[0]}</h3>`; box.appendChild(sec); continue; }
    const row = document.createElement('div'); row.className = 'prow';
    row.innerHTML = `<span class="fn">${p[2]}</span><span class="nm">${p[3]}</span><span class="val">–</span><button>−</button><button>+</button>`;
    const valEl = row.children[2];
    const step = d => { if (!prog) return; let v = pval(p, p[1]) + d * (p[5] > 100 ? 10 : 1); v = Math.max(p[4], Math.min(p[5], v)); setParam(p, v); };
    let rep = 0;
    for (const [b, d] of [[row.children[3], -1], [row.children[4], 1]]) {
      b.addEventListener('pointerdown', e => { e.preventDefault(); step(d); clearInterval(rep); const t0 = Date.now(); rep = setInterval(() => { if (Date.now() - t0 > 350) step(d); }, 90); });
      const stop = () => clearInterval(rep); b.addEventListener('pointerup', stop); b.addEventListener('pointercancel', stop); b.addEventListener('pointerleave', stop);
    }
    pEls[p[0]] = valEl; sec.appendChild(row);
  }
})();
function setParam(p, v) {
  if (p[0] === 46 || p[0] === 52) { prog[p[1]] = v & 0x7F; prog[p[1] + 1] = v >> 7; } else prog[p[1]] = v;
  if (p[0] === 0) prog[1] = 100 - v; if (p[0] === 1) prog[0] = 100 - v;   // OSC1 + OSC2 = 100
  send({ t: 'param', n: p[0], v });
  if (p[0] === 0) send({ t: 'param', n: 1, v: 100 - v }); if (p[0] === 1) send({ t: 'param', n: 0, v: 100 - v });
  drawParams(); drawDdl();
}
function drawParams() { if (!prog) return; for (const p of PARAMS) if (p.length > 1) pEls[p[0]].textContent = pfmt(p, pval(p, p[1])); $('pInfo').textContent = 'edit buffer read from the DSS-1'; }
$('pRead').onclick = () => send({ t: 'readProgram' });
$('pRand').onclick = () => rollSound();
$('pSendName').onclick = () => { if (!prog) return; const n = ($('pName').value.toUpperCase() + '        ').slice(0, 8).replace(/["*?]/g, ' '); const b = [0xF0, 0x42, 0x30 | chan, 0x0B, 0x40, ...prog, ...[...n].map(c => c.charCodeAt(0) & 0x7F), 0xF7]; send({ t: 'sysex', bytes: new Uint8Array(b) }); toast('Name sent to the edit buffer'); };
$('pWrite').onclick = () => { const n = Math.max(1, Math.min(32, +$('pWriteNo').value || 1)); send({ t: 'request', fn: 0x11, arg: n - 1 }); toast('Written to P' + String(n).padStart(2, '0') + ' of the current system'); };

// ------------------------------------------------------------------ RANDOM
let undoProg = null;
function rollSound() { if (prog) undoProg = prog.slice(); send({ t: 'random', seed: (Math.random() * 2 ** 31) | 1, nms: 16 }); setTimeout(() => send({ t: 'readProgram' }), 600); toast('🎲 new sound'); }
function rollFx() { if (prog) undoProg = prog.slice(); send({ t: 'randomFx', seed: (Math.random() * 2 ** 31) | 1 }); setTimeout(() => send({ t: 'readProgram' }), 600); toast('🎲 new effects'); }
$('rSound').onclick = rollSound; $('rFx').onclick = rollFx; $('fxRand').onclick = rollFx;
$('rBoth').onclick = () => { rollSound(); setTimeout(rollFx, 400); };
$('rUndo').onclick = () => { if (!undoProg) return; send({ t: 'sysex', bytes: new Uint8Array([0xF0, 0x42, 0x30 | chan, 0x0B, 0x40, ...undoProg, 0xF7]) }); setTimeout(() => send({ t: 'readProgram' }), 500); };
$('rWrite').onclick = () => { const n = Math.max(1, Math.min(32, +$('rWriteNo').value || 32)); send({ t: 'request', fn: 0x11, arg: n - 1 }); toast('Written to P' + String(n).padStart(2, '0')); };

// ------------------------------------------------------------------ MIXER: a strip per voice, and the master
const mixEls = [];
function knob(label, get, set, min, max, fmt, def) {
  const w = document.createElement('div'); w.style.textAlign = 'center';
  w.innerHTML = `<div class="kv">${label}</div><div class="mknob"><i></i></div><div class="kv">0</div>`;
  const k = w.children[1], v = w.children[2];
  const draw = () => { const x = get(); k.firstChild.style.transform = `rotate(${-135 + 270 * (x - min) / (max - min)}deg)`; v.textContent = fmt(x); };
  let y0 = 0, x0 = 0;
  k.addEventListener('pointerdown', e => { e.preventDefault(); k.setPointerCapture(e.pointerId); y0 = e.clientY; x0 = get(); });
  k.addEventListener('pointermove', e => { if (!k.hasPointerCapture(e.pointerId)) return; set(Math.max(min, Math.min(max, x0 - (e.clientY - y0) / 120 * (max - min)))); draw(); });
  k.addEventListener('dblclick', () => { set(def); draw(); });
  w.draw = draw; return w;
}
function fader(get, set) {
  const f = document.createElement('div'); f.className = 'fader'; f.innerHTML = '<i></i>';
  const draw = () => { f.firstChild.style.top = `calc(${(1 - get() / 1.25) * 100}% - 7px)`; };
  f.addEventListener('pointerdown', e => { e.preventDefault(); f.setPointerCapture(e.pointerId); mv(e); });
  const mv = e => { const r = f.getBoundingClientRect(); set(Math.max(0, Math.min(1.25, (1 - (e.clientY - r.top) / r.height) * 1.25))); draw(); };
  f.addEventListener('pointermove', e => { if (f.hasPointerCapture(e.pointerId)) mv(e); });
  f.addEventListener('dblclick', () => { set(0.8); draw(); });
  f.draw = draw; return f;
}
const mix = Array.from({ length: 9 }, (_, v) => v < 8 ? { vol: 0.8, pan: (v - 3.5) / 3.5 * 0.6, rev: 0.15, dly: 0, mute: 0, solo: 0 } : { vol: 0.85, fx: 1, rack: 0.8, on: 1 });
function buildConsole() {
  const c = $('console'); c.innerHTML = '';
  for (let v = 0; v < 9; v++) {
    const st = document.createElement('div'); st.className = 'strip'; const m = mix[v];
    if (v < 8) {
      st.innerHTML = `<div class="lbl">VOICE<br>${v + 1}</div>`;
      const row = document.createElement('div'); row.className = 'row'; row.style.margin = '0';
      for (const [t, w] of [['M', 4], ['S', 5]]) { const b = document.createElement('button'); b.textContent = t; const key = w === 4 ? 'mute' : 'solo'; b.onclick = () => { m[key] = m[key] ? 0 : 1; b.classList.toggle('on', !!m[key]); send({ t: 'mix', v, w, x: m[key] }); }; row.appendChild(b); }
      st.appendChild(row);
      for (const [t, key, w, mn, mx, fmt, def] of [['PAN', 'pan', 1, -1, 1, x => x < -0.05 ? 'L' + Math.round(-x * 50) : x > 0.05 ? 'R' + Math.round(x * 50) : 'C', 0], ['REV', 'rev', 2, 0, 1, x => Math.round(x * 100), 0.15], ['DLY', 'dly', 3, 0, 1, x => Math.round(x * 100), 0]])
        st.appendChild(knob(t, () => m[key], x => { m[key] = x; send({ t: 'mix', v, w, x }); }, mn, mx, fmt, def));
      const fw = document.createElement('div'); fw.className = 'fwrap';
      const f = fader(() => m.vol, x => { m.vol = x; send({ t: 'mix', v, w: 0, x }); });
      const mt = document.createElement('div'); mt.className = 'meter'; mt.innerHTML = '<i></i>';
      fw.append(f, mt); st.appendChild(fw); mixEls[v] = { f, mt };
    } else {
      st.innerHTML = '<div class="lbl">MASTER</div>';
      const b = document.createElement('button'); b.textContent = 'MIXER IN'; b.className = m.on ? 'on' : ''; b.onclick = () => { m.on = m.on ? 0 : 1; b.classList.toggle('on', !!m.on); send({ t: 'mix', v: 8, w: 3, x: m.on }); }; st.appendChild(b);
      st.appendChild(knob('DDL', () => m.fx, x => { m.fx = x; send({ t: 'mix', v: 8, w: 1, x }); }, 0, 1.5, x => Math.round(x * 100), 1));
      st.appendChild(knob('RACK', () => m.rack, x => { m.rack = x; send({ t: 'mix', v: 8, w: 2, x }); }, 0, 1.5, x => Math.round(x * 100), 0.8));
      const fw = document.createElement('div'); fw.className = 'fwrap';
      const f = fader(() => m.vol, x => { m.vol = x; send({ t: 'mix', v: 8, w: 0, x }); });
      const a = document.createElement('div'); a.className = 'meter'; a.innerHTML = '<i></i>'; const b2 = document.createElement('div'); b2.className = 'meter'; b2.innerHTML = '<i></i>';
      fw.append(f, a, b2); st.appendChild(fw); mixEls[8] = { f, mt: a, mt2: b2 };
    }
    c.appendChild(st);
  }
  requestAnimationFrame(() => { for (const e of mixEls) e.f.draw(); c.querySelectorAll('.mknob').forEach(k => k.parentNode.draw && k.parentNode.draw()); });
}
buildConsole();
const lvl = x => Math.max(0, Math.min(100, (Math.log10(Math.max(x, 1e-5)) * 20 + 54) / 60 * 100));
function drawMeters() { if (!S) return; for (let v = 0; v < 8; v++) mixEls[v].mt.firstChild.style.height = lvl(S.meters[v] * 4) + '%'; mixEls[8].mt.firstChild.style.height = lvl(S.out[0]) + '%'; mixEls[8].mt2.firstChild.style.height = lvl(S.out[1]) + '%'; }

// ------------------------------------------------------------------ FX: the DDLs of the program, and the rack
function drawDdl() {
  if (!prog) return;
  const t1 = prog[46] | prog[47] << 7, t2 = prog[53] | prog[54] << 7;
  $('ddl').innerHTML = `<div class="row"><span class="lcdbox">DDL-1 ${t1} ms  FB ${prog[48]}  LEVEL ${prog[49]}</span><span class="lcdbox">DDL-2 ${t2} ms  FB ${prog[55]}  LEVEL ${prog[56]}  ${prog[52] ? 'from DDL-1' : 'direct'}</span><span class="lcdbox">EQ bass ${prog[43] - 4} treble ${prog[42] - 4}</span></div><p class="note">Edit them on the PROGRAM page (F65 to F96) or the machine.</p>`;
}
const rackDesc = [];
function buildRack() {
  const box = $('rack'); box.innerHTML = '';
  for (let i = 0; i < 4; i++) { const s = document.createElement('section'); s.id = 'slot' + i; s.setAttribute('data-split', ''); box.appendChild(s); }
}
function drawRackSlot(i) {
  const s = $('slot' + i), d = rackDesc[i]; if (!s || !d || !info) return;
  const lines = d.text.split('\n'), name = lines[0];
  s.innerHTML = `<h3>Slot ${i + 1}: ${d.type < 0 ? 'empty' : name} <span class="note" id="rp${i}"></span></h3>`;
  const types = document.createElement('div'); types.className = 'pick';
  [[-1, '— empty —'], ...info.rackUnits.map((n, k) => [k, n])].forEach(([k, n]) => { const b = document.createElement('button'); b.textContent = n; if (k === d.type) b.className = 'on'; b.onclick = () => send({ t: 'rackType', slot: i, type: k }); types.appendChild(b); });
  s.appendChild(types);
  if (d.type < 0) { Lay.soon('fx'); return; }
  const fl = document.createElement('div'); fl.className = 'row';
  const by = document.createElement('button'); by.textContent = 'BYPASS'; if (d.flags & 1) by.className = 'on'; by.onclick = () => { d.flags ^= 1; by.classList.toggle('on'); send({ t: 'rackBypass', slot: i, on: d.flags & 1 }); };
  const pa = document.createElement('button'); pa.textContent = 'ON THE SEND (parallel)'; if (d.flags & 2) pa.className = 'on'; pa.onclick = () => { d.flags ^= 2; pa.classList.toggle('on'); send({ t: 'rackParallel', slot: i, on: (d.flags & 2) >> 1 }); };
  fl.append(by, pa); s.appendChild(fl);
  const pr = lines.find(l => l.startsWith('presets')); const presets = pr ? pr.split('|').slice(1) : [];
  if (presets.length) { const pp = document.createElement('div'); pp.className = 'row'; presets.forEach((n, k) => { const b = document.createElement('button'); b.textContent = n; b.onclick = () => send({ t: 'rackPreset', slot: i, k }); pp.appendChild(b); }); s.appendChild(pp); }
  lines.slice(1).filter(l => l && !l.startsWith('presets')).forEach((l, p) => {
    const [id, nm, mn, mx, st, val, ch] = l.split('|'); let v = +val;
    const row = document.createElement('div'); row.className = 'prow';
    const choices = ch ? ch.split(';').map(c => c.split('=')) : null;
    const fmt = x => choices ? ((choices.find(c => +c[1] === x) || [x])[0]) : (+st >= 1 ? Math.round(x) : x.toFixed(2));
    row.innerHTML = `<span class="fn"></span><span class="nm">${nm}</span><span class="val">${fmt(v)}</span><button>−</button><button>+</button>`;
    const go = d2 => {
      if (choices) { let k = choices.findIndex(c => +c[1] === v); k = Math.max(0, Math.min(choices.length - 1, k + d2)); v = +choices[k][1]; }
      else v = Math.max(+mn, Math.min(+mx, +(v + d2 * (+st || (mx - mn) / 50)).toFixed(4)));
      row.children[2].textContent = fmt(v); send({ t: 'rackParam', slot: i, p, v });
    };
    row.children[3].onclick = () => go(-1); row.children[4].onclick = () => go(1);
    s.appendChild(row);
  });
  Lay.soon('fx');
}
function drawRackPeaks() { if (!S) return; for (let i = 0; i < 4; i++) { const e = $('rp' + i); if (e) e.textContent = S.rack[i].type >= 0 ? '▮'.repeat(Math.round(lvl(S.rack[i].peak) / 12)) : ''; } }

// ------------------------------------------------------------------ SEQUENCER
let oct = 48, bar = 0, noteLen = 1, midiSong = false;
const NN = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
function buttons(el, items, cur, onpick) { el.innerHTML = ''; for (const [v, t] of items) { const b = document.createElement('button'); b.textContent = t; if (v === cur) b.className = 'on'; b.onclick = () => onpick(v); el.appendChild(b); } }
function drawSeqStatic() {
  if (!S) return; const q = S.seq;
  buttons($('sPats'), Array.from({ length: 16 }, (_, i) => [i, String(i + 1)]), q.pat, v => { send({ t: 'seq', w: 3, v }); bar = 0; setTimeout(drawSeqStatic, 60); });
  buttons($('sSteps'), [[16, '16'], [32, '32'], [48, '48'], [64, '64']], q.steps, v => { send({ t: 'seq', w: 4, v }); setTimeout(drawSeqStatic, 60); });
  buttons($('sQuant'), [[4, '1/16'], [2, '1/8'], [1, '1/4']], q.quant, v => { send({ t: 'seq', w: 8, v }); setTimeout(drawSeqStatic, 60); });
  buttons($('sSwing'), [[0, '0'], [0.2, '20'], [0.4, '40']], q.swing, v => { send({ t: 'seq', w: 6, v }); setTimeout(drawSeqStatic, 60); });
  const bars = Math.ceil(q.steps / 16); if (bar >= bars) bar = 0;
  buttons($('sBars'), Array.from({ length: bars }, (_, i) => [i, String(i + 1)]), bar, v => { bar = v; drawRoll(); drawSeqStatic(); });
  buttons($('sLen'), [[1, '1'], [2, '2'], [4, '4'], [8, '8'], [16, '16']], noteLen, v => { noteLen = v; drawSeqStatic(); });
  $('sSong').classList.toggle('on', !!q.song);
  const sl = $('sSongList'); sl.innerHTML = S.songList.length ? S.songList.map((p, i) => `<span class="lcdbox" style="${i === q.songPos && q.playing && q.song ? 'outline:2px solid var(--accent)' : ''}">${p + 1}</span>`).join('') : '<span class="note">empty: add patterns, then press SONG</span>';
  $('sOct').textContent = NN[oct % 12] + (Math.floor(oct / 12) - 1) + ' – ' + NN[(oct + 23) % 12] + (Math.floor((oct + 23) / 12) - 1);
  drawRoll();
}
function drawRoll() {
  if (!S) return;
  const g = $('grid'); const rows = 24, cols = 16;
  g.style.gridTemplateColumns = `34px repeat(${cols}, 1fr)`;
  const on = new Map(); for (let i = 0; i + 3 < S.notes.length; i += 4) { const st = S.notes[i], n = S.notes[i + 1], len = S.notes[i + 2]; for (let k = 0; k < len; k++) on.set((st + k) + ':' + n, k === 0 ? 'on' : 'tail'); }
  let h = '';
  for (let r = rows - 1; r >= 0; r--) {
    const n = oct + r, bk = [1, 3, 6, 8, 10].includes(n % 12);
    h += `<div class="k">${NN[n % 12]}${Math.floor(n / 12) - 1}</div>`;
    for (let c = 0; c < cols; c++) { const st = bar * 16 + c, cl = on.get(st + ':' + n); h += `<div class="c${bk ? ' bk' : ''}${cl ? ' ' + cl : ''}" data-s="${st}" data-n="${n}"></div>`; }
  }
  g.innerHTML = h;
  Lay.soon('seq');
}
$('grid').addEventListener('click', e => { const c = e.target.closest('.c'); if (!c) return; send({ t: 'seqToggle', step: +c.dataset.s, note: +c.dataset.n, len: noteLen, vel: 100 }); setTimeout(drawRoll, 80); });
let lastStep = -1;
function drawSeqLive() {
  if (!S) return; const q = S.seq;
  $('sPlay').classList.toggle('on', !!q.playing); $('sRec').classList.toggle('on', !!q.rec); $('sTempo').textContent = Math.round(q.bpm) + ' BPM';
  const step = q.playing ? Math.floor(q.pos * 4) : -1;
  if (step !== lastStep) { lastStep = step; document.querySelectorAll('#grid .c.now').forEach(c => c.classList.remove('now')); if (step >= 0) document.querySelectorAll(`#grid .c[data-s="${step}"]`).forEach(c => c.classList.add('now')); if (q.rec && step === 0) drawRoll(); }
}
$('sPlay').onclick = () => { send({ t: 'seq', w: 0, v: S && S.seq.playing ? 0 : 1 }); };
$('sRec').onclick = () => { send({ t: 'seq', w: 1, v: S && S.seq.rec ? 0 : 1 }); };
$('sTempoD').onclick = () => send({ t: 'seq', w: 2, v: (S ? S.seq.bpm : 120) - 1 }); $('sTempoU').onclick = () => send({ t: 'seq', w: 2, v: (S ? S.seq.bpm : 120) + 1 });
$('sSong').onclick = () => { send({ t: 'seq', w: 5, v: S && S.seq.song ? 0 : 1 }); setTimeout(drawSeqStatic, 80); };
$('sClear').onclick = () => { send({ t: 'seq', w: 7, v: 0 }); setTimeout(drawRoll, 80); };
$('sOctD').onclick = () => { oct = Math.max(24, oct - 12); drawSeqStatic(); }; $('sOctU').onclick = () => { oct = Math.min(96, oct + 12); drawSeqStatic(); };
$('sSongAdd').onclick = () => { send({ t: 'song', list: [...S.songList, S.seq.pat] }); setTimeout(drawSeqStatic, 80); };
$('sSongDel').onclick = () => { send({ t: 'song', list: S.songList.slice(0, -1) }); setTimeout(drawSeqStatic, 80); };
$('sSongClr').onclick = () => { send({ t: 'song', list: [] }); setTimeout(drawSeqStatic, 80); };
async function midiFileIn() { const [f] = await pick('.mid,.midi,audio/midi'); if (f) { send({ t: 'midiImport', bytes: await f.arrayBuffer() }); setTimeout(drawSeqStatic, 300); } }
$('sMidiIn').onclick = $('mfIn').onclick = midiFileIn;
$('sMidiOut').onclick = $('mfOut').onclick = () => { midiSong = false; send({ t: 'midiExport', song: 0 }); };
$('sMidiSong').onclick = $('mfSong').onclick = () => { midiSong = true; send({ t: 'midiExport', song: 1 }); };
// the mixer in pages when the strips don't fit side by side (at least 56 px each)
let mixPage = 0;
function pageMixer() {
  const c = $('console'), strips = [...c.children], w = c.getBoundingClientRect().width || innerWidth;
  const per = Math.max(3, Math.min(9, Math.floor(w / 58))), pages = Math.ceil(9 / per);
  if (mixPage >= pages) mixPage = 0;
  strips.forEach((s, i) => s.style.display = Math.floor(i / per) === mixPage ? '' : 'none');
  const nav = $('pg-mixer').querySelector('.ph .nav'); nav.innerHTML = '';
  if (pages > 1) for (let k = 0; k < pages; k++) { const b = document.createElement('button'); b.textContent = k + 1; if (k === mixPage) b.className = 'on'; b.onclick = () => { mixPage = k; pageMixer(); }; nav.appendChild(b); }
  requestAnimationFrame(() => { mixEls.forEach(e => e.f.draw()); c.querySelectorAll('.mknob').forEach(k => k.parentNode.draw && k.parentNode.draw()); });
}
const _onLayout = onLayout; onLayout = pg => { _onLayout(pg); if (pg && pg.id === 'pg-seq') drawSeqStatic(); if (pg && pg.id === 'pg-mixer') pageMixer(); };

// ------------------------------------------------------------------ DISK
let diskName = '';
$('dLoad').onclick = async () => { const [f] = await pick('.img,.dd,.dsk,.hfe,.ima,*'); if (!f) return; diskName = f.name.replace(/\.[^.]+$/, ''); send({ t: 'disk', bytes: await f.arrayBuffer(), name: f.name }); };
async function presetsIn(quiet) { const b = await (await fetch('presets/OMEGA.img')).arrayBuffer(); diskName = 'OMEGA'; send({ t: 'disk', bytes: b, name: quiet ? '' : 'Omega presets (4 systems)' }); }
$('dPresets').onclick = async () => { await presetsIn(); toast('Omega presets disk in: pick a system under SOUNDS (or on the machine: SYSTEM, 1, ENTER, YES)', 5000); };
$('dBlank').onclick = () => { diskName = 'new'; send({ t: 'blank' }); toast('A blank disk: format it with DISK UTILITY 0', 4000); };
$('dEject').onclick = () => send({ t: 'eject' });
let prot = false; $('dProt').onclick = () => { prot = !prot; $('dProt').classList.toggle('on', prot); send({ t: 'protect', on: prot ? 1 : 0 }); };
$('dSave').onclick = () => send({ t: 'diskGet', hfe: 0 }); $('dSaveH').onclick = () => send({ t: 'diskGet', hfe: 1 });
// ------------------------------------------------------------------ SOUNDS: what is playing and where it comes from
let restored = false, diskFiles = [], progNames = null, msNames = [], sndKey = '', loaderWas = 0, loadingSys = '';
const SYSDESC = { OMEGA: ['analog waves', 'keys, bells, mallets', 'strings, pads, choirs', 'bass, leads, drums, fx'] };
// a fresh start (no memory kept): the presets disk goes in and its first system is loaded, so there is something to play
function firstSounds() { setTimeout(async () => { if (S && S.disk) return; await presetsIn(true); setTimeout(() => loadSystem(0), 800); }, 7000); }
function loadSystem(i) { loadingSys = String.fromCharCode(65 + i); send({ t: 'loadSystem', letter: i }); toast('Loading system ' + loadingSys + ' from the disk… (about 10 seconds)', 4000); drawSounds(true); }
function lcdNow() {
  if (!S) return null; const t = S.lcd.slice(0, 20);
  let m = /^SYS([A-Z]) P(\d{1,2}) ?:(.*)$/.exec(t); if (m) return { sys: m[1], prog: +m[2] - 1, name: m[3].trim() };
  m = /^PLAY SOUND:(.*)$/.exec(t); if (m) return { host: true, name: m[1].trim() };
  return null;
}
const sysLetters = () => diskFiles.filter(n => /\.SPG$/.test(n)).map((n, i) => { const d = /^SYS(\d+)/.exec(n); return d ? +d[1] - 1 : i; }).sort((a, b) => a - b);
function pickProgram(n) {
  n = (n + 32) % 32;
  const inSystem = S && (S.leds & 0x80) && (S.leds & 0x01);
  if (inSystem) { send({ t: 'panel', k: 31, d: 1 }); setTimeout(() => send({ t: 'panel', k: 31, d: 0 }), 120); }
  setTimeout(() => { send({ t: 'progChange', n }); setTimeout(() => send({ t: 'readProgram' }), 500); }, inSystem ? 700 : 0);
}
$('snPrev').onclick = () => { const c = lcdNow(); pickProgram(c && !c.host ? c.prog - 1 : 0); };
$('snNext').onclick = () => { const c = lcdNow(); pickProgram(c && !c.host ? c.prog + 1 : 0); };
function soundsTick(m) {
  const busy = m.loader ? m.loader[0] : 0, res = m.loader ? m.loader[1] : 0;
  if (loaderWas && !busy) { loadingSys = '';
    if (res === 2) toast('System loaded: tap a program under SOUNDS, or play', 3000);
    else if (res === -1) toast(m.disk ? 'That system is not on this disk' : 'No disk in the drive', 3500);
    else if (res === -2) toast('The disk could not be read', 3500); }
  loaderWas = busy;
  const c = lcdNow(); if (c && c.sys && c.sys !== soundsTick.sys) { soundsTick.sys = c.sys; send({ t: 'names' }); }
  if (Lay.view === 'disk') drawSounds();
}
function drawSounds(force) {
  const c = lcdNow(), sys = sysLetters(), key = JSON.stringify([c, sys, progNames, msNames, loadingSys, diskName, S && S.disk, prog && [prog[60], prog[61]]]);
  if (!force && key === sndKey) return; sndKey = key;
  const desc = SYSDESC[diskName] || [], ms = i => (msNames[i] || '').trim();
  // where it comes from
  let w;
  if (loadingSys) w = `Loading system ${loadingSys} from the disk into the machine's memory…`;
  else if (c && c.host) w = `<b>${c.name}</b> — made here (random or sent by SysEx), not stored in the machine. Keep it: RANDOM ▸ Write to program, then save the system to disk.`;
  else if (c) {
    const sp = prog ? [ms(prog[60]), ms(prog[61])].filter(Boolean) : [];
    const ds = desc[c.sys.charCodeAt(0) - 65];
    w = `From <b>system ${c.sys}</b>${ds ? ' (' + ds + ')' : ''}, in the machine's memory${S && S.disk ? ', loaded from the disk ' + (diskName === 'OMEGA' ? '“Omega presets”' : diskName ? '“' + diskName + '”' : 'in the drive') : ''}` +
      (sp.length ? ` · plays multisound${sp.length > 1 && sp[0] !== sp[1] ? 's <b>' + sp.join(' + ') : ' <b>' + sp[0]}</b>` : '') + '.';
  } else w = S && (S.leds & 0x80) && (S.leds & 0x01) ? 'The machine is in SYSTEM mode. Load a system below, or tap a program (that goes back to PLAY).' : 'The machine is in an edit or utility mode: tap a program to go back to playing.';
  $('snWhere').innerHTML = w;
  $('snCur').textContent = c ? (c.host ? c.name : `${c.sys}  ${String(c.prog + 1).padStart(2, '0')}  ${c.name}`) : '—';
  // the systems on the disk
  const sEl = $('snSys'); sEl.innerHTML = '';
  if (!S || !S.disk) { const b = document.createElement('button'); b.className = 'big on'; b.textContent = 'Put in the Omega presets disk'; b.onclick = async () => { await presetsIn(); }; sEl.appendChild(b); $('snSysNote').textContent = 'Or your own disk: Insert disk file below.'; }
  else if (!sys.length) $('snSysNote').textContent = 'No systems on this disk (it may hold only programs or multisounds: load those on the machine with SYSTEM 4 / 5 / 7).';
  else {
    for (const i of sys) { const L = String.fromCharCode(65 + i), b = document.createElement('button'); b.className = 'big' + (c && c.sys === L ? ' on' : ''); b.innerHTML = `System ${L}${desc[i] ? '<br><small>' + desc[i] + '</small>' : ''}`; b.onclick = () => loadSystem(i); if (loadingSys) b.disabled = true; sEl.appendChild(b); }
    $('snSysNote').textContent = 'Loading a system replaces all 32 programs and the multisounds in the machine’s memory (as SYSTEM 1 does on the real one).';
  }
  // the 32 programs
  $('snProgH').textContent = c && c.sys ? `Programs in memory (system ${c.sys})` : 'Programs in memory';
  const g = $('snProgs'); g.innerHTML = '';
  for (let i = 0; i < 32; i++) { const b = document.createElement('button'); const n = progNames ? progNames[i].trim() : ''; b.textContent = String(i + 1).padStart(2, '0') + ' ' + (n || '·'); if (c && !c.host && c.prog === i) b.className = 'cur'; b.onclick = () => pickProgram(i); g.appendChild(b); }
  // the multisounds
  const used = prog ? [prog[60], prog[61]] : [];
  $('snMs').innerHTML = msNames.length ? msNames.map((n, i) => `<span class="chip${used.includes(i) ? ' used' : ''}">${i + 1} ${n.trim()}</span>`).join('') : '<span class="note">not known yet (load a system)</span>';
  Lay.soon('disk');
}
function drawFiles(m) {
  const el = $('dFiles');
  if (!m.present) { el.textContent = 'no disk'; diskFiles = []; drawSounds(true); return; }
  const rows = m.text.trim().split('\n').filter(Boolean).map(r => { const k = r.lastIndexOf(' '); return [r.slice(0, k).replace(/ +\./, '.'), r.slice(k + 1)]; });
  diskFiles = rows.map(r => r[0]); drawSounds(true);
  el.innerHTML = rows.length ? rows.map(([n, s]) => `<span class="lcdbox" style="display:inline-block;margin:2px">${n} · ${s}K</span>`).join('') : 'empty (or not formatted)';
  Lay.soon('disk');
}
let iFs = 0, iLoop = false;
const RATES = [[3, '48k'], [0, '32k'], [1, '24k'], [2, '16k']], HZ = { 3: 48000, 0: 32000, 1: 24000, 2: 16000 };
function drawRates() { buttons($('iRate'), RATES, iFs, v => { iFs = v; drawRates(); }); }
drawRates();
$('iLoop').onclick = () => { iLoop = !iLoop; $('iLoop').classList.toggle('on', iLoop); };
$('iWav').onclick = async () => {
  const [f] = await pick('audio/*,.wav,.aif,.aiff'); if (!f || !ctx) return;
  try {
    const ab = await ctx.decodeAudioData(await f.arrayBuffer());
    // the DSS-1's real rates with TUNE centred (measured from its pitch dividers: 32 MHz / (8 N + halt))
    const rate = { 0: 31189.1, 1: 23774.1, 2: 15594.5, 3: 47548.3 }[iFs], ratio = ab.sampleRate / rate;
    const n = Math.min(Math.floor(ab.length / ratio), 200000), out = new Float32Array(n);
    for (let c = 0; c < ab.numberOfChannels; c++) { const d = ab.getChannelData(c); for (let i = 0; i < n; i++) { const x = i * ratio, k = Math.floor(x), fr = x - k; out[i] += ((d[k] || 0) * (1 - fr) + (d[k + 1] || 0) * fr) / ab.numberOfChannels; } }
    let pk = 0; for (const v of out) pk = Math.max(pk, Math.abs(v)); if (pk > 0) for (let i = 0; i < n; i++) out[i] /= pk;
    send({ t: 'importSample', data: out, orig: +$('iKey').value || 60, fs: iFs, loop: iLoop, loopStart: Math.floor(n * 0.5) });
    toast(`Sending ${f.name} to the DSS-1 (${(n / rate).toFixed(2)} s)…`, 4000);
  } catch (e) { toast('Could not read that audio file'); }
};

// ------------------------------------------------------------------ MIDI devices, SysEx
let chan = 0, midiIns = [], midiAccessObj = null, inSel = new Set(), outSel = new Set();
try { chan = +(localStorage.dss1ch || 0); } catch (e) { }
buttons($('mCh'), Array.from({ length: 16 }, (_, i) => [i, String(i + 1)]), chan, function pickCh(v) { chan = v; try { localStorage.dss1ch = v; } catch (e) { } send({ t: 'channel', ch: v }); buttons($('mCh'), Array.from({ length: 16 }, (_, i) => [i, String(i + 1)]), chan, pickCh); });
async function midiAccess() {
  if (window.AndroidMidi && AndroidMidi.available()) {
    const access = { inputs: new Map(), outputs: new Map(), onstatechange: null };
    const scan = () => {
      for (const d of JSON.parse(AndroidMidi.list())) {
        if (d.kind === 'input' && !access.inputs.has(d.id)) { const port = { id: d.id, name: d.name, _h: null }; Object.defineProperty(port, 'onmidimessage', { get() { return this._h; }, set(h) { this._h = h; if (h) AndroidMidi.listen(d.id); } }); access.inputs.set(d.id, port); }
        if (d.kind === 'output' && !access.outputs.has(d.id)) access.outputs.set(d.id, { id: d.id, name: d.name, send: bytes => AndroidMidi.send(d.id, Array.from(bytes).join(',')) });
      }
    };
    window.__twMidi = (id, bytes) => { const p = access.inputs.get(id); if (p && p._h) p._h({ data: new Uint8Array(bytes) }); };
    window.__twMidiChanged = () => { scan(); access.onstatechange && access.onstatechange(); };
    scan(); return access;
  }
  if (!navigator.requestMIDIAccess) throw new Error('No MIDI on this browser');
  return navigator.requestMIDIAccess({ sysex: true });
}
async function midiSetup() {
  try {
    const a = midiAccessObj = await midiAccess();
    const draw = () => {
      const ins = [...a.inputs.values()], outs = [...a.outputs.values()];
      $('mIns').innerHTML = ''; $('mOuts').innerHTML = '';
      for (const p of ins) { const b = document.createElement('button'); b.textContent = p.name; b.className = inSel.has(p.id) ? 'on' : ''; b.onclick = () => { inSel.has(p.id) ? inSel.delete(p.id) : inSel.add(p.id); hook(); draw(); }; $('mIns').appendChild(b); }
      for (const p of outs) { const b = document.createElement('button'); b.textContent = p.name; b.className = outSel.has(p.id) ? 'on' : ''; b.onclick = () => { outSel.has(p.id) ? outSel.delete(p.id) : outSel.add(p.id); hook(); draw(); }; $('mOuts').appendChild(b); }
      if (!ins.length && !outs.length) $('mIns').textContent = 'no MIDI devices yet (plug one in)';
    };
    const hook = () => {
      for (const p of a.inputs.values()) p.onmidimessage = inSel.has(p.id) ? e => { const d = e.data; if (d[0] >= 0xF8 && d[0] !== 0xFA && d[0] !== 0xFC) return; send({ t: 'midi', bytes: new Uint8Array(d) }); } : null;
      midiOuts = [...a.outputs.values()].filter(p => outSel.has(p.id));
    };
    for (const p of a.inputs.values()) inSel.add(p.id);
    a.onstatechange = () => { draw(); hook(); };
    draw(); hook();
    $('mNote').textContent = 'Inputs play the DSS-1 (notes, bend, mod, after touch, damper, program change, SysEx). What the DSS-1 sends goes to the outputs you pick.';
  } catch (e) { $('mNote').textContent = e.message; }
}
$('xSend').onclick = async () => { const [f] = await pick('.syx,*'); if (f) { send({ t: 'sysex', bytes: new Uint8Array(await f.arrayBuffer()) }); toast('Sending ' + f.name + ' (paced, as the DSS-1 asks)', 3500); } };
$('xSave').onclick = () => send({ t: 'syxCaptured' });
$('xProg').onclick = () => send({ t: 'readProgram' });
$('xNames').onclick = () => send({ t: 'request', fn: 0x17 }); $('xMs').onclick = () => send({ t: 'request', fn: 0x16 });
$('xMsP').onclick = () => send({ t: 'request', fn: 0x15, arg: 0 }); $('xMode').onclick = () => send({ t: 'request', fn: 0x12 });
$('xPcm').onclick = () => { send({ t: 'requestPcm', a: 0, b: 261886 }); toast('The whole sample memory comes out over MIDI: that takes a few minutes, as on the real one', 5000); };

// ------------------------------------------------------------------ SETUP
$('uRoms').onclick = chooseRoms;
$('uReset').onclick = () => { send({ t: 'reset' }); toast('Power cycled: the DSS-1 boots again'); };
$('uSave').onclick = () => send({ t: 'save', why: 'file' });
$('uLoad').onclick = async () => { const [f] = await pick('.dss1mem,*'); if (f) send({ t: 'load', bytes: await f.arrayBuffer() }); };
const drawKeep = () => $('uAuto').classList.toggle('on', keep()); drawKeep();
$('uAuto').onclick = () => { try { localStorage.dss1keep = keep() ? '0' : '1'; } catch (e) { } drawKeep(); };
$('uTheme').onclick = () => { const r = document.documentElement, t = r.dataset.theme === 'light' ? 'dark' : 'light'; r.dataset.theme = t; try { localStorage.dss1theme = t; } catch (e) { } };
try { if (localStorage.dss1theme) document.documentElement.dataset.theme = localStorage.dss1theme; } catch (e) { }
let damp = false, pup = false;
$('uDamp').onclick = () => { damp = !damp; $('uDamp').classList.toggle('on', damp); send({ t: 'pedal', damper: damp ? 1 : 0, up: pup ? 1 : 0 }); };
$('uUp').addEventListener('pointerdown', () => { pup = true; send({ t: 'pedal', damper: damp ? 1 : 0, up: 1 }); });
$('uUp').addEventListener('pointerup', () => { pup = false; send({ t: 'pedal', damper: damp ? 1 : 0, up: 0 }); });
let inGain = 1, micNode = null, gainNode = null;
buttons($('uGain'), [[0.5, '−6 dB'], [1, '0 dB'], [2, '+6 dB'], [4, '+12 dB']], inGain, function g(v) { inGain = v; if (gainNode) gainNode.gain.value = v; buttons($('uGain'), [[0.5, '−6 dB'], [1, '0 dB'], [2, '+6 dB'], [4, '+12 dB']], inGain, g); });
$('uIn').onclick = async () => {
  if (!ctx) return;
  if (inputOn) { micNode && micNode.disconnect(); inputOn = false; $('uIn').classList.remove('on'); return; }
  try {
    const st = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false } });
    micNode = ctx.createMediaStreamSource(st); gainNode = ctx.createGain(); gainNode.gain.value = inGain; micNode.connect(gainNode).connect(node);
    inputOn = true; $('uIn').classList.add('on'); toast('Input on: SAMPLE mode on the machine records it at the DSS-1\'s own rates');
  } catch (e) { toast('No audio input: ' + e.message); }
};

// ------------------------------------------------------------------ computer keyboard and drag & drop
const KMAP = 'zsxdcvgbhnjmq2w3er5t6y7ui9o0p';
addEventListener('keydown', e => { if (e.repeat || e.target.tagName === 'INPUT') return; const i = KMAP.indexOf(e.key); if (i >= 0) { send({ t: 'key', k: 24 + i, v: 100, d: 1 }); keyEl[24 + i]?.classList.add('down'); } });
addEventListener('keyup', e => { const i = KMAP.indexOf(e.key); if (i >= 0) { send({ t: 'key', k: 24 + i, d: 0 }); keyEl[24 + i]?.classList.remove('down'); } });
document.addEventListener('dragover', e => e.preventDefault());
document.addEventListener('drop', async e => {
  e.preventDefault(); if (!node) return;
  for (const f of e.dataTransfer.files) {
    const b = await f.arrayBuffer();
    if (/\.midi?$/i.test(f.name)) send({ t: 'midiImport', bytes: b });
    else if (/\.syx$/i.test(f.name)) send({ t: 'sysex', bytes: new Uint8Array(b) });
    else if (/\.dss1mem$/i.test(f.name)) send({ t: 'load', bytes: b });
    else if (/\.zip$/i.test(f.name)) { const sets = romSets(await unzip(b)), vs = Object.keys(sets).sort(); if (vs.length) { const all = {}; for (const v of vs) all[v] = packRoms(sets[v]); await dbPut('roms', all); roms = all; useRoms(vs[vs.length - 1]); toast('Firmware loaded'); } }
    else { diskName = f.name.replace(/\.[^.]+$/, ''); send({ t: 'disk', bytes: b, name: f.name }); }
  }
});
$('pg-help').innerHTML = (window.HELP_HTML || '');
midiSetup();
for (const [id] of SLIDERS) setSlider(id, sliderVals[id]);
if ('serviceWorker' in navigator && location.protocol === 'https:' && !window.AndroidDSS1) navigator.serviceWorker.register('sw.js').catch(() => { });
buildLegend();
