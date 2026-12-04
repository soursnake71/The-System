/* The S20: the page. The machine itself (keys, display, LEDs, sampling, sequencer, disk drive) runs in s20.wasm inside
   the AudioWorklet (worklet.js); this page only forwards touches, knobs, audio input, MIDI and disk images to it and
   draws what it reports (display digits, LEDs) on top of the faceplate photo. Host things around the photo: power,
   SIMM, the floppy drive and its disk box (IndexedDB), audio / MIDI setup. */
'use strict';

/* ---------------- where everything is on faceplate.jpg (1274 x 852): a copy of core/S20Layout.h ---------------- */
const FACE_W = 1274, FACE_H = 852;
const K = {REC:16, ERASE:17, HOLD:18, STOP:19, ALLSTOP:20, REVERSE:21, SEQ:22, EDIT:23, TAP:24, COARSE:25, MINUS:26, PLUS:27, UP:28, DOWN:29, LEFT:30, RIGHT:31};
const KEYS = [
  [0, 166, 539, 98, 54], [1, 301, 539, 98, 54], [2, 436, 539, 98, 54], [3, 570, 538, 98, 54],
  [4, 705, 538, 98, 54], [5, 838, 538, 98, 54], [6, 972, 538, 98, 54], [7, 1108, 538, 98, 54],
  [8, 158, 647, 98, 54], [9, 296, 647, 98, 54], [10, 433, 647, 98, 54], [11, 570, 647, 98, 54],
  [12, 706, 647, 98, 54], [13, 843, 647, 98, 54], [14, 980, 647, 98, 54], [15, 1116, 647, 98, 54],
  [K.REC, 150, 419, 50, 25], [K.ERASE, 307, 418, 52, 26], [K.HOLD, 418, 418, 52, 26],
  [K.STOP, 528, 418, 52, 26], [K.ALLSTOP, 637, 418, 52, 26], [K.REVERSE, 745, 418, 52, 26],
  [K.SEQ, 855, 418, 52, 26], [K.EDIT, 965, 418, 52, 26], [K.TAP, 1097, 411, 96, 50],
  [K.COARSE, 294, 228, 52, 26], [K.MINUS, 370, 228, 52, 26], [K.PLUS, 444, 228, 52, 26],
  [K.UP, 367, 281, 52, 26], [K.LEFT, 290, 309, 52, 26], [K.RIGHT, 442, 309, 52, 26], [K.DOWN, 365, 338, 52, 26],
].map(([key, cx, cy, w, h]) => ({key, cx, cy, w, h}));
const AMBER = '#ffb020', GREEN = '#40ff60', RED = '#ff2020';
const L_REC = 16, L_SEQ = 17, L_EDIT = 18, L_COL = 19, L_ROW = 26, L_DRIVE = 31;
const LEDS = [
  [0, 146, 493, 6, AMBER], [1, 281, 493, 6, AMBER], [2, 416, 492, 6, AMBER], [3, 549, 492, 6, AMBER],
  [4, 681, 492, 6, AMBER], [5, 813, 492, 6, AMBER], [6, 946, 492, 6, AMBER], [7, 1080, 492, 6, AMBER],
  [8, 138, 600, 6, AMBER], [9, 275, 600, 6, AMBER], [10, 411, 599, 6, AMBER], [11, 548, 598, 6, AMBER],
  [12, 683, 598, 6, AMBER], [13, 817, 598, 6, AMBER], [14, 954, 598, 6, AMBER], [15, 1089, 598, 6, AMBER],
  [L_REC, 154, 377, 6, RED], [L_SEQ, 853, 376, 6, GREEN], [L_EDIT, 961, 376, 6, GREEN],
  [L_COL + 0, 580, 110, 6, GREEN], [L_COL + 1, 660, 110, 6, GREEN], [L_COL + 2, 740, 110, 6, GREEN],
  [L_COL + 3, 821, 110, 6, GREEN], [L_COL + 4, 901, 110, 6, GREEN], [L_COL + 5, 982, 110, 6, GREEN],
  [L_COL + 6, 1062, 110, 6, GREEN],
  [L_ROW + 0, 546, 141, 6, GREEN], [L_ROW + 1, 546, 179, 6, GREEN], [L_ROW + 2, 546, 216, 6, GREEN],
  [L_ROW + 3, 546, 254, 6, GREEN], [L_ROW + 4, 546, 291, 6, GREEN],
].map(([bit, cx, cy, r, color]) => ({bit, cx, cy, r, color}));
const DISPLAY = {x:260, y:101, w:228, h:75, digitX:[287.6, 337.1, 386.6, 436.1], digitY:120, digitW:23.5, digitH:38, slant:7.5};
const KNOBS = [
  {knob:0, cx:156.5, cy:118, r:17.5, angMin:-2.6, angMax:2.6, photoAng:-1.47},
  {knob:1, cx:146, cy:235.5, r:17, angMin:-2.6, angMax:2.6, photoAng:-1.30},
];
const KNOB_RY = 0.86;
const KNOB_PATCH = [[130, 111, 10, 9, 8], [120, 224, 10, 9, 8]];   // x, y, w, h, source offset up   // the cap faces are ellipses on the photo (seen from above the front)

/* ---------------- settings (small things in localStorage; disks and memory in IndexedDB) ---------------- */
const SKEY = 'the-s20-settings';
const S = {power:true, simm:0, fast:false, keep:true, monitor:false, inDev:'default', midiIn:'all', midiOut:'', knobs:[0.7, 0.5], disk:null, orient:'landscape'};
try { Object.assign(S, JSON.parse(localStorage.getItem(SKEY) || '{}')); } catch (e) {}
const saveS = () => { try { localStorage.setItem(SKEY, JSON.stringify(S)); } catch (e) {} };

const $ = id => document.getElementById(id);
let toastT = 0;
function toast(msg, ms = 2600){ const t = $('toast'); t.textContent = msg; t.classList.add('on'); clearTimeout(toastT); toastT = setTimeout(() => t.classList.remove('on'), ms); }

/* ---------------- IndexedDB: the disk box and the "keep memory" snapshot ---------------- */
const DB = {
  db: null,
  open(){
    if (this.db) return Promise.resolve(this.db);
    return new Promise((res, rej) => {
      const r = indexedDB.open('the-s20', 1);
      r.onupgradeneeded = () => { const d = r.result; d.createObjectStore('disks', {keyPath:'id', autoIncrement:true}); d.createObjectStore('kv'); };
      r.onsuccess = () => { this.db = r.result; res(this.db); };
      r.onerror = () => rej(r.error);
    });
  },
  async tx(store, mode, fn){
    const d = await this.open();
    return new Promise((res, rej) => {
      const t = d.transaction(store, mode), s = t.objectStore(store);
      const r = fn(s);
      t.oncomplete = () => res(r && 'result' in r ? r.result : undefined);
      t.onerror = () => rej(t.error); t.onabort = () => rej(t.error);
    });
  },
  get(store, key){ return this.tx(store, 'readonly', s => s.get(key)); },
  all(store){ return this.tx(store, 'readonly', s => s.getAll()); },
  put(store, val, key){ return this.tx(store, 'readwrite', s => key === undefined ? s.put(val) : s.put(val, key)); },
  del(store, key){ return this.tx(store, 'readwrite', s => s.delete(key)); },
};

/* ---------------- Android app: native MIDI shaped like Web MIDI (S20Activity's AndroidMidi bridge) ---------------- */
if (window.AndroidMidi && AndroidMidi.available()){
  const access = {inputs:new Map(), outputs:new Map(), onstatechange:null, sysexEnabled:false};
  const scan = () => {
    const seen = new Set();
    for (const d of JSON.parse(AndroidMidi.list())){
      seen.add(d.id);
      if (d.kind === 'input' && !access.inputs.has(d.id)){
        const port = {id:d.id, name:d.name, type:'input', _h:null};
        Object.defineProperty(port, 'onmidimessage', {get(){ return this._h; }, set(h){ this._h = h; if (h) AndroidMidi.listen(d.id); }});
        access.inputs.set(d.id, port);
      } else if (d.kind === 'output' && !access.outputs.has(d.id)) access.outputs.set(d.id, {id:d.id, name:d.name, type:'output', send:bytes => AndroidMidi.send(d.id, Array.from(bytes).join(','))});
    }
    for (const m of [access.inputs, access.outputs]) for (const id of [...m.keys()]) if (!seen.has(id)) m.delete(id);
  };
  window.__s20Midi = (id, bytes) => { const p = access.inputs.get(id); if (p && p._h) p._h({data:Uint8Array.from(bytes), target:p}); };
  window.__s20MidiChanged = () => { scan(); if (access.onstatechange) access.onstatechange({}); };
  scan();
  navigator.requestMIDIAccess = () => Promise.resolve(access);
}

/* ---------------- audio: the worklet running the core ---------------- */
let ctx = null, node = null, ready = false, started = false, inStream = null, inSrc = null, monGain = null;
let reqId = 0;
const pending = new Map();
function call(type, payload = {}, transfer = []){
  return new Promise(res => {
    if (!node){ res(null); return; }
    const id = ++reqId; pending.set(id, res);
    node.port.postMessage(Object.assign({type, id}, payload), transfer);
  });
}
const post = (msg, transfer) => { if (node) node.port.postMessage(msg, transfer || []); };

const panel = {d:[0, 0, 0, 0], l:0, s:-1};
let dirty = true;

async function loadSnapshot(){
  if (!S.keep) return null;
  try { const s = await DB.get('kv', 'snapshot'); return s && s.simm === S.simm ? s.data : null; } catch (e) { return null; }
}
async function storeSnapshot(){
  if (!S.keep || !S.power || !ready) return;
  const data = await call('snapshot');
  if (data) try { await DB.put('kv', {simm:S.simm, data, t:Date.now()}, 'snapshot'); } catch (e) {}
}

async function setupAudio(){
  ctx = new (window.AudioContext || window.webkitAudioContext)({latencyHint:'interactive'});
  const [bytes] = await Promise.all([fetch('s20.wasm').then(r => { if (!r.ok) throw new Error('s20.wasm missing'); return r.arrayBuffer(); }), ctx.audioWorklet.addModule('worklet.js')]);
  readLayout(bytes);
  node = new AudioWorkletNode(ctx, 's20', {numberOfInputs:1, numberOfOutputs:1, outputChannelCount:[2], channelCount:2, channelCountMode:'explicit', channelInterpretation:'discrete'});
  node.connect(ctx.destination);
  monGain = ctx.createGain(); monGain.gain.value = S.monitor ? 1 : 0; monGain.connect(ctx.destination);
  node.port.onmessage = e => onCore(e.data);
  const disk = await diskForBoot();
  const snapshot = S.power ? await loadSnapshot() : null;
  const tr = [bytes];
  if (disk) tr.push(disk.image);
  if (snapshot) tr.push(snapshot);
  node.port.postMessage({type:'init', bytes, simm:S.simm, power:S.power, fast:S.fast, knobs:S.knobs, disk, snapshot}, tr);
  if (ctx.state === 'running') onStarted();
  ctx.onstatechange = () => { if (ctx.state === 'running') onStarted(); };
}
// the core exports the same layout tables (s20_layout_*, from core/S20Layout.h): when it does, they win over the copy above
async function readLayout(bytes){
  try {
    const mod = await WebAssembly.compile(bytes), imports = {};
    for (const im of WebAssembly.Module.imports(mod)){
      const ns = imports[im.module] || (imports[im.module] = {});
      if (im.kind === 'function') ns[im.name] = () => 0;
      else if (im.kind === 'memory') ns[im.name] = new WebAssembly.Memory({initial:256});
      else return;
    }
    const ex = (await WebAssembly.instantiate(mod, imports)).exports;
    if (typeof ex.s20_layout_keys !== 'function' || typeof ex.s20_wasm_buffer !== 'function') return;
    const p = ex.s20_wasm_buffer(4096) >>> 0, f = () => new Float32Array(ex.memory.buffer, p, 1024);
    let n = ex.s20_layout_keys(p), a = f();
    if (n === KEYS.length) for (let i = 0; i < n; i++){ const k = KEY_BY[a[i * 5]]; if (k) Object.assign(k, {cx:a[i * 5 + 1], cy:a[i * 5 + 2], w:a[i * 5 + 3], h:a[i * 5 + 4]}); }
    n = ex.s20_layout_leds(p); a = f();
    if (n === LEDS.length) for (let i = 0; i < n; i++){ const l = LEDS.find(x => x.bit === a[i * 5]); if (l) Object.assign(l, {cx:a[i * 5 + 1], cy:a[i * 5 + 2], r:a[i * 5 + 3]}); }
    ex.s20_layout_display(p); a = f();
    Object.assign(DISPLAY, {x:a[0], y:a[1], w:a[2], h:a[3], digitX:[a[4], a[5], a[6], a[7]], digitY:a[8], digitW:a[9], digitH:a[10], slant:a[11]});
    SEGS.splice(0, 7, ...segPolys());
    n = ex.s20_layout_knobs(p); a = f();
    if (n === KNOBS.length) for (let i = 0; i < n; i++){ const k = KNOBS.find(x => x.knob === a[i * 7]); if (k) Object.assign(k, {cx:a[i * 7 + 1], cy:a[i * 7 + 2], r:a[i * 7 + 3], angMin:a[i * 7 + 4], angMax:a[i * 7 + 5], photoAng:a[i * 7 + 6]}); }
    dirty = true;
  } catch (e) {}
}
function onStarted(){
  if (started) return;
  started = true;
  $('hint').remove();
  startInput();
}
// first touch: browsers only let audio start from a gesture
function wake(){ if (ctx && ctx.state !== 'running') ctx.resume().catch(() => {}); }

function onCore(m){
  switch (m.type){
    case 'ready': ready = true; break;
    case 'panel': panel.d = m.d; panel.l = m.l >>> 0; panel.s = m.s; dirty = true; driveLed(); break;
    case 'midi': midiSend(m.bytes); break;
    case 'disk': diskWritten(m.image); break;
    case 'reply': { const r = pending.get(m.id); if (r){ pending.delete(m.id); r(m.result); } break; }
    case 'restored': if (!m.ok) toast('Memory could not be restored'); break;
    case 'error': console.warn('S20 core:', m.message); break;
  }
}

async function startInput(){
  if (!ctx) return;
  if (inStream){ inStream.getTracks().forEach(t => t.stop()); inStream = null; }
  if (inSrc){ inSrc.disconnect(); inSrc = null; }
  if (S.inDev === 'none' || !navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) return;
  const audio = {echoCancellation:false, noiseSuppression:false, autoGainControl:false, channelCount:{ideal:2}};
  if (S.inDev && S.inDev !== 'default') audio.deviceId = {exact:S.inDev};
  try {
    inStream = await navigator.mediaDevices.getUserMedia({audio});
  } catch (e){
    if (audio.deviceId){ delete audio.deviceId; try { inStream = await navigator.mediaDevices.getUserMedia({audio}); } catch (e2){} }
    if (!inStream){ toast('No audio input: allow the microphone / line in to sample'); return; }
  }
  inSrc = ctx.createMediaStreamSource(inStream);
  inSrc.connect(node);
  inSrc.connect(monGain);
  fillInputs();
}

/* ---------------- MIDI ---------------- */
let midi = null;
async function setupMidi(){
  if (!navigator.requestMIDIAccess) return;
  try { midi = await navigator.requestMIDIAccess({sysex:false}); } catch (e){ return; }
  midi.onstatechange = () => { bindMidi(); fillMidi(); };
  bindMidi(); fillMidi();
}
function bindMidi(){
  if (!midi) return;
  for (const inp of midi.inputs.values()){
    const on = S.midiIn === 'all' || S.midiIn === inp.id;
    if (on && !inp.__s20){ inp.__s20 = true; inp.onmidimessage = e => { const b = e.data; if (b.length && b[0] !== 0xf8 && b[0] !== 0xfe) post({type:'midi', bytes:new Uint8Array(b)}); }; }
    else if (!on && inp.__s20){ inp.__s20 = false; inp.onmidimessage = null; }
  }
}
function midiSend(bytes){
  if (!midi || !S.midiOut) return;
  const o = midi.outputs.get(S.midiOut);
  if (o) try { o.send(Array.from(bytes)); } catch (e) {}
}

/* ---------------- the faceplate: drawing ---------------- */
const cv = $('cv'), g = cv.getContext('2d'), photo = $('photo');
let scale = 1;
const keyDown = new Map();   // key -> Set of pointer ids
const knobVal = S.knobs.slice();

// 7-segment shapes in a unit cell (u across, v down); the cell is slanted on the photo
const T = 0.155;                         // stroke as a fraction of the cell width
function segPolys(){
  const tv = T * DISPLAY.digitW / DISPLAY.digitH, tu = T, gu = 0.035, gv = gu * DISPLAY.digitW / DISPLAY.digitH;
  const H = (v) => [[gu + tu * 0.5, v], [gu + tu, v - tv / 2], [1 - gu - tu, v - tv / 2], [1 - gu - tu * 0.5, v], [1 - gu - tu, v + tv / 2], [gu + tu, v + tv / 2]];
  const V = (u, v0, v1) => [[u, v0 + gv], [u + tu / 2, v0 + gv + tv / 2], [u + tu / 2, v1 - gv - tv / 2], [u, v1 - gv], [u - tu / 2, v1 - gv - tv / 2], [u - tu / 2, v0 + gv + tv / 2]];
  const top = tv / 2, mid = 0.5, bot = 1 - tv / 2, l = tu / 2, r = 1 - tu / 2;
  return [H(top), V(r, top, mid), V(r, mid, bot), H(bot), V(l, mid, bot), V(l, top, mid), H(mid)];
}
const SEGS = segPolys();
function cellPt(i, u, v){ return [DISPLAY.digitX[i] + DISPLAY.slant * (1 - v) + u * DISPLAY.digitW, DISPLAY.digitY + v * DISPLAY.digitH]; }

function drawDigit(i, bits){
  for (let s = 0; s < 7; s++){
    if (!(bits & (1 << s))) continue;
    g.beginPath();
    SEGS[s].forEach(([u, v], j) => { const [x, y] = cellPt(i, u, v); j ? g.lineTo(x, y) : g.moveTo(x, y); });
    g.closePath(); g.fill();
  }
  if (bits & 0x80){ const [x, y] = cellPt(i, 1, 1); g.beginPath(); g.arc(x + 4.6, y - 1.8, 1.9, 0, Math.PI * 2); g.fill(); }
}
function drawDisplay(){
  // a touch of smoked glass so the photo's dark segments read as unlit ghosts behind the lit ones
  g.save();
  g.fillStyle = 'rgba(0,10,4,0.38)';
  g.fillRect(DISPLAY.digitX[0] - 4, DISPLAY.digitY - 4, DISPLAY.digitX[3] + DISPLAY.digitW + DISPLAY.slant + 10 - DISPLAY.digitX[0], DISPLAY.digitH + 8);
  g.globalCompositeOperation = 'lighter';
  // glow pass, then the bright segments
  g.shadowColor = 'rgba(70,255,110,0.9)'; g.shadowBlur = 9 * scale * devicePixelRatio;
  g.fillStyle = 'rgba(70,230,100,0.55)';
  for (let i = 0; i < 4; i++) drawDigit(i, panel.d[i]);
  g.shadowBlur = 2.5 * scale * devicePixelRatio;
  g.fillStyle = '#a8ff9c';
  for (let i = 0; i < 4; i++) drawDigit(i, panel.d[i]);
  g.restore();
}
function drawLed(l){
  const {cx, cy, r, color} = l;
  g.save();
  g.globalCompositeOperation = 'lighter';
  let gr = g.createRadialGradient(cx, cy, 0, cx, cy, r * 3.2);
  gr.addColorStop(0, color + 'aa'); gr.addColorStop(0.35, color + '44'); gr.addColorStop(1, color + '00');
  g.fillStyle = gr; g.beginPath(); g.arc(cx, cy, r * 3.2, 0, Math.PI * 2); g.fill();
  g.globalCompositeOperation = 'source-over';
  gr = g.createRadialGradient(cx - r * 0.25, cy - r * 0.3, 0, cx, cy, r * 1.05);
  gr.addColorStop(0, '#ffffff'); gr.addColorStop(0.3, mix(color, '#ffffff', 0.55)); gr.addColorStop(0.8, color); gr.addColorStop(1, mix(color, '#000000', 0.35));
  g.fillStyle = gr; g.beginPath(); g.arc(cx, cy, r * 1.05, 0, Math.PI * 2); g.fill();
  g.restore();
}
function mix(a, b, t){
  const p = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)), A = p(a), B = p(b);
  return '#' + A.map((v, i) => Math.round(v + (B[i] - v) * t).toString(16).padStart(2, '0')).join('');
}
// the knob's cap face (an ellipse seen from the camera) repainted with its pointer at the current value
function drawKnob(k){
  const v = knobVal[k.knob], ang = k.angMin + v * (k.angMax - k.angMin), r = k.r, ry = KNOB_RY;
  const c = k.knob ? ['#ffc9ae', '#fbab86', '#e88550'] : ['#fffde0', '#fbf2b8', '#efdc98'];
  // the photo's own pointer overhangs the cap on the left: patch that bit with the panel just above it
  if (photo.complete && photo.naturalWidth){ const [sx, sy, w, h, dy] = KNOB_PATCH[k.knob]; g.drawImage(photo, sx, sy - dy, w, h, sx, sy, w, h); }
  g.save();
  g.translate(k.cx, k.cy); g.scale(1, ry);
  g.beginPath(); g.arc(0, 0, r + 0.6, 0, Math.PI * 2); g.clip();
  const gr = g.createLinearGradient(-r * 0.6, -r, r * 0.7, r);
  gr.addColorStop(0, c[0]); gr.addColorStop(0.5, c[1]); gr.addColorStop(1, c[2]);
  g.fillStyle = gr; g.fillRect(-r - 2, -r - 2, r * 2 + 4, r * 2 + 4);
  const sh = g.createRadialGradient(-r * 0.2, -r * 0.25, r * 0.5, 0, 0, r * 1.05);
  sh.addColorStop(0, 'rgba(0,0,0,0)'); sh.addColorStop(1, 'rgba(120,80,20,0.16)');
  g.fillStyle = sh; g.fillRect(-r - 2, -r - 2, r * 2 + 4, r * 2 + 4);
  // the pointer: a raised cream bar from the centre to the edge, outlined like the photo's
  g.rotate(ang);
  const w = r * 0.27;
  g.beginPath(); g.moveTo(-w / 2, r * 0.12); g.lineTo(-w / 2, -r * 0.8); g.arcTo(-w / 2, -r * 0.8 - w / 2, 0, -r * 0.8 - w / 2, w / 2);
  g.arcTo(w / 2, -r * 0.8 - w / 2, w / 2, -r * 0.8, w / 2); g.lineTo(w / 2, r * 0.12); g.arc(0, r * 0.12, w / 2, 0, Math.PI); g.closePath();
  g.fillStyle = '#fdfbee'; g.fill();
  g.lineWidth = 1; g.strokeStyle = 'rgba(95,80,55,0.75)'; g.stroke();
  g.restore();
}
function drawKeys(){
  for (const [key, set] of keyDown){
    if (!set.size) continue;
    const k = KEY_BY[key];
    g.save();
    g.fillStyle = 'rgba(0,0,0,0.22)';
    roundRect(k.cx - k.w / 2 + 1, k.cy - k.h / 2 + 1, k.w - 2, k.h - 2, Math.min(k.w, k.h) * 0.12);
    g.fill();
    g.restore();
  }
}
function roundRect(x, y, w, h, r){ g.beginPath(); g.moveTo(x + r, y); g.arcTo(x + w, y, x + w, y + h, r); g.arcTo(x + w, y + h, x, y + h, r); g.arcTo(x, y + h, x, y, r); g.arcTo(x, y, x + w, y, r); g.closePath(); }
const KEY_BY = Object.fromEntries(KEYS.map(k => [k.key, k]));

function draw(){
  dirty = false;
  const dpr = devicePixelRatio || 1;
  g.setTransform(1, 0, 0, 1, 0, 0);
  g.clearRect(0, 0, cv.width, cv.height);
  g.setTransform(scale * dpr, 0, 0, scale * dpr, 0, 0);
  for (const k of KNOBS) drawKnob(k);
  drawKeys();
  drawDisplay();
  for (const l of LEDS) if (panel.l & (1 << l.bit)) drawLed(l);
}
function frame(){ if (dirty) draw(); requestAnimationFrame(frame); }

/* ---------------- layout: the photo as big as it goes; host strip beside it (landscape) or below (portrait) ---------------- */
function layout(){
  const W = innerWidth, H = innerHeight, strip = $('strip'), face = $('face');
  const SIDE = 170, PAD = 6;
  // how tall the strip is when it runs along the bottom at about the photo's width
  strip.className = 'bottom';
  Object.assign(strip.style, {width:Math.min(W - PAD * 2, (H - 70) * FACE_W / FACE_H) + 'px', height:'auto', minHeight:'0'});
  const BOT = strip.offsetHeight;
  const sSide = Math.min((W - SIDE - PAD * 3) / FACE_W, (H - PAD * 2) / FACE_H);
  const sBot = Math.min((W - PAD * 2) / FACE_W, (H - BOT - PAD * 3) / FACE_H);
  const side = sSide > sBot;
  scale = Math.max(0.1, side ? sSide : sBot);
  const fw = FACE_W * scale, fh = FACE_H * scale;
  strip.className = side ? 'side' : 'bottom';
  if (side){
    const total = fw + PAD + SIDE, x0 = Math.max(PAD, (W - total) / 2), y0 = (H - fh) / 2;
    Object.assign(face.style, {left:x0 + 'px', top:y0 + 'px', width:fw + 'px', height:fh + 'px'});
    Object.assign(strip.style, {left:(x0 + fw + PAD) + 'px', top:y0 + 'px', width:SIDE + 'px', height:fh + 'px'});
  } else {
    const total = fh + PAD + BOT, y0 = Math.max(PAD, (H - total) / 2), x0 = (W - fw) / 2;
    Object.assign(face.style, {left:x0 + 'px', top:y0 + 'px', width:fw + 'px', height:fh + 'px'});
    Object.assign(strip.style, {left:x0 + 'px', top:(y0 + fh + PAD) + 'px', width:fw + 'px', height:'auto'});
  }
  const dpr = devicePixelRatio || 1;
  cv.width = Math.round(fw * dpr); cv.height = Math.round(fh * dpr);
  dirty = true;
}

/* ---------------- touch: keys (multi-touch, press/release as fingers go down/up) and knobs ---------------- */
const ptr = new Map();   // pointerId -> {key} | {knob, y, x, v}
function toFace(e){ const r = cv.getBoundingClientRect(); return [(e.clientX - r.left) / scale, (e.clientY - r.top) / scale]; }
function hitKey(x, y, slack){
  let best = null, bd = 1e9;
  for (const k of KEYS){
    const mx = k.w / 2 + slack * Math.min(k.w, k.h) * 0.35, my = k.h / 2 + slack * Math.min(k.w, k.h) * 0.35;
    const dx = Math.abs(x - k.cx), dy = Math.abs(y - k.cy);
    if (dx <= mx && dy <= my){ const d = dx / mx + dy / my; if (d < bd){ bd = d; best = k; } }
  }
  return best;
}
function hitKnob(x, y){
  for (const k of KNOBS){ const bx = k.cx + k.r * 0.6, by = k.cy + k.r * 0.8; if (Math.hypot(x - bx, y - by) < k.r * 2.6) return k; }
  return null;
}
function press(key, id){
  let s = keyDown.get(key); if (!s){ s = new Set(); keyDown.set(key, s); }
  if (!s.size) post({type:'key', k:key, d:1});
  s.add(id); dirty = true;
}
function release(key, id){
  const s = keyDown.get(key); if (!s || !s.has(id)) return;
  s.delete(id);
  if (!s.size) post({type:'key', k:key, d:0});
  dirty = true;
}
function setKnob(i, v){
  v = Math.min(1, Math.max(0, v));
  if (v === knobVal[i]) return;
  knobVal[i] = v; S.knobs[i] = v; post({type:'knob', k:i, v}); dirty = true;
}
cv.addEventListener('pointerdown', e => {
  e.preventDefault(); wake();
  const [x, y] = toFace(e);
  const key = hitKey(x, y, 1);
  if (key){ cv.setPointerCapture(e.pointerId); ptr.set(e.pointerId, {key:key.key}); press(key.key, e.pointerId); return; }
  const kn = hitKnob(x, y);
  if (kn){ cv.setPointerCapture(e.pointerId); ptr.set(e.pointerId, {knob:kn.knob, x:e.clientX, y:e.clientY, v:knobVal[kn.knob]}); }
});
cv.addEventListener('pointermove', e => {
  const p = ptr.get(e.pointerId); if (!p) return;
  if (p.key !== undefined){
    // sliding off a key releases it (a little slack so a wobbling finger doesn't chatter)
    const [x, y] = toFace(e), k = KEY_BY[p.key];
    const sl = Math.min(k.w, k.h) * 0.55;
    if (Math.abs(x - k.cx) > k.w / 2 + sl || Math.abs(y - k.cy) > k.h / 2 + sl){ release(p.key, e.pointerId); ptr.delete(e.pointerId); }
  } else {
    // up / right turns it up; a full turn is ~ 2.4 knob heights of drag
    const span = KNOBS[p.knob].r * 2 * scale * 6;
    setKnob(p.knob, p.v + ((p.y - e.clientY) + (e.clientX - p.x) * 0.6) / span);
  }
});
function up(e){
  const p = ptr.get(e.pointerId); if (!p) return;
  ptr.delete(e.pointerId);
  if (p.key !== undefined) release(p.key, e.pointerId); else saveS();
}
cv.addEventListener('pointerup', up);
cv.addEventListener('pointercancel', up);
cv.addEventListener('lostpointercapture', up);
cv.addEventListener('wheel', e => {
  const [x, y] = toFace(e), kn = hitKnob(x, y);
  if (kn){ e.preventDefault(); setKnob(kn.knob, knobVal[kn.knob] - Math.sign(e.deltaY) * 0.02); saveS(); }
}, {passive:false});
document.addEventListener('contextmenu', e => e.preventDefault());
document.addEventListener('pointerdown', wake, true);

/* ---------------- power and SIMM ---------------- */
function powerUi(){ $('pled').classList.toggle('on', S.power); $('power').classList.toggle('dn', S.power); }
$('power').onclick = async () => {
  if (S.power){ await storeSnapshot(); S.power = false; post({type:'power', on:0}); }
  else { S.power = true; const snapshot = await loadSnapshot(); post({type:'power', on:1, snapshot}, snapshot ? [snapshot] : []); }
  saveS(); powerUi();
};
$('simm').value = String(S.simm);
$('simm').onchange = async e => {
  await storeSnapshot();
  S.simm = +e.target.value; saveS();
  const snapshot = S.power ? await loadSnapshot() : null;
  post({type:'simm', simm:S.simm, power:S.power, fast:S.fast, knobs:S.knobs, snapshot}, snapshot ? [snapshot] : []);
  toast(`SIMM: ${S.simm ? S.simm + ' MB' : 'none'} (power cycled)`);
};

/* ---------------- the floppy drive ---------------- */
let inserted = null;     // the disk record in the drive
const SIZE = {'2HD':1638400, '2DD':819200};
const kindOf = n => n === SIZE['2HD'] ? '2HD' : n === SIZE['2DD'] ? '2DD' : null;
async function diskForBoot(){
  if (S.disk == null) return null;
  try {
    const rec = await DB.get('disks', S.disk);
    if (!rec){ S.disk = null; saveS(); return null; }
    inserted = rec; driveUi();
    return {image:rec.data.slice(0), wp:!!rec.wp};
  } catch (e){ return null; }
}
function driveUi(){
  $('slot').classList.toggle('empty', !inserted);
  $('dname').textContent = inserted ? inserted.name : 'NO DISK';
  $('dwp').textContent = inserted && inserted.wp ? 'PROT' : '';
  $('eject').disabled = !inserted;
  $('wp').disabled = !inserted;
  $('wp').classList.toggle('dn', !!(inserted && inserted.wp));
  $('addAudio').disabled = !inserted || inserted.wp;
}
function driveLed(){ $('dled').classList.toggle('on', !!(panel.l & (1 << L_DRIVE))); }
async function insertDisk(id){
  if (inserted) await ejectDisk();
  const rec = await DB.get('disks', id);
  if (!rec) return;
  const r = await call('insert', {image:rec.data.slice(0), wp:!!rec.wp});
  if (r !== null && r < 0){ toast('Not a floppy image this drive can read'); return; }
  inserted = rec; S.disk = rec.id; saveS(); driveUi(); renderBox();
}
async function ejectDisk(){
  if (!inserted) return;
  const img = await call('eject');
  if (img && !inserted.wp){ inserted.data = img; inserted.modified = Date.now(); await DB.put('disks', inserted).catch(() => {}); }
  inserted = null; S.disk = null; saveS(); driveUi(); renderBox();
}
async function diskWritten(image){
  if (!inserted || !image) return;
  inserted.data = image; inserted.modified = Date.now();
  try { await DB.put('disks', inserted); } catch (e){ toast('Could not store the disk: ' + e.message); }
  renderBox();
}
$('eject').onclick = () => ejectDisk();
$('wp').onclick = async () => {
  // the write-protect tab: re-seat the disk with the tab flipped
  if (!inserted) return;
  const rec = inserted;
  await ejectDisk();
  rec.wp = !rec.wp; await DB.put('disks', rec);
  await insertDisk(rec.id);
  toast(rec.wp ? 'Write protected' : 'Write enabled');
};
$('slot').onclick = () => openBox();

/* ---------------- disk box ---------------- */
async function openBox(){ await renderBox(); $('boxDlg').showModal(); }
async function renderBox(){
  const ul = $('disks');
  let list = [];
  try { list = await DB.all('disks'); } catch (e) {}
  ul.textContent = '';
  if (!list.length){ const li = document.createElement('li'); li.className = 'empty-note'; li.textContent = 'No disks yet: make a new one or import an .img'; ul.append(li); return; }
  list.sort((a, b) => b.modified - a.modified);
  for (const d of list){
    const isIn = inserted && inserted.id === d.id;
    const li = document.createElement('li'); if (isIn) li.className = 'in';
    ul.append(li);
    const dn = document.createElement('div'); dn.className = 'dn';
    const b = document.createElement('b'); b.textContent = d.name;
    const sm = document.createElement('small'); sm.textContent = `${kindOf(d.data.byteLength) || '?'}${d.wp ? ' · protected' : ''}${isIn ? ' · in the drive' : ''}`;
    dn.append(b, sm); li.append(dn);
    const btn = (t, f) => { const x = document.createElement('button'); x.className = 'k'; x.textContent = t; x.onclick = f; li.append(x); return x; };
    if (isIn) btn('Eject', () => ejectDisk()); else btn('Insert', () => insertDisk(d.id));
    btn('Name', async () => { const n = prompt('Disk label', d.name); if (n){ d.name = n.slice(0, 40); await DB.put('disks', d); if (isIn){ inserted.name = d.name; driveUi(); } renderBox(); } });
    btn('Export', () => exportDisk(d));
    btn('Delete', async () => { if (isIn){ toast('Eject it first'); return; } if (confirm(`Delete "${d.name}"?`)){ await DB.del('disks', d.id); renderBox(); } });
  }
}
async function newDisk(kind, data, name){
  const rec = {name:name || `${kind} DISK ${new Date().toISOString().slice(0, 10)}`, wp:false, data:data || new ArrayBuffer(SIZE[kind]), modified:Date.now()};
  rec.id = await DB.put('disks', rec);
  return rec;
}
$('new2hd').onclick = async () => { const r = await newDisk('2HD'); await renderBox(); toast(`New blank 2HD disk (format it in EDIT > DISK > FORMAT)`); return r; };
$('new2dd').onclick = async () => { await newDisk('2DD'); await renderBox(); toast(`New blank 2DD disk`); };
$('imp').onclick = () => $('fileImg').click();
$('fileImg').onchange = async e => {
  for (const f of e.target.files){
    const buf = await f.arrayBuffer();
    if (!kindOf(buf.byteLength)){ toast(`${f.name}: not an 800 KB / 1.6 MB Akai floppy image`); continue; }
    await newDisk(kindOf(buf.byteLength), buf, f.name.replace(/\.[^.]+$/, ''));
  }
  e.target.value = ''; renderBox();
};
$('addAudio').onclick = () => { if (!inserted) toast('Insert a disk first'); else if (inserted.wp) toast('The disk is write protected'); else $('fileAudio').click(); };
$('fileAudio').onchange = async e => {
  for (const f of e.target.files){
    try {
      const a = await decodeAudio(await f.arrayBuffer());
      const name = f.name.replace(/\.[^.]+$/, '').toUpperCase().replace(/[^A-Z0-9 #+\-.]/g, ' ').slice(0, 12);
      const r = await call('put', {left:a.left, right:a.right || null, rate:a.rate, name}, []);
      if (r > 0) toast(`${f.name} -> S ${r}`); else toast(`${f.name}: ${r === null ? 'failed' : 'disk full or protected'}`);
    } catch (err){ toast(`${f.name}: ${err.message}`); }
  }
  e.target.value = '';
};
async function exportDisk(d){
  let data = d.data;
  if (inserted && inserted.id === d.id){ const img = await call('image'); if (img) data = img; }
  const name = d.name.replace(/[\\/:*?"<>|]/g, '_') + '.img';
  const blob = new Blob([data], {type:'application/octet-stream'});
  if (window.AndroidS20){
    // the Android app: no browser downloads, the app writes it to Downloads/The S20
    const b64 = await new Promise(res => { const r = new FileReader(); r.onload = () => res(String(r.result).split(',')[1]); r.readAsDataURL(blob); });
    const where = AndroidS20.save(b64, name, 'application/octet-stream');
    toast(where.startsWith('error') ? 'Export failed: ' + where.slice(7) : `Saved to ${where}`, 4000);
    return;
  }
  const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = name; document.body.append(a); a.click();
  setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 4000);
}

/* audio files -> PCM at their own rate (WAV / AIFF parsed here so 32 / 16 / 8 kHz stay as they are; the rest decoded) */
async function decodeAudio(buf){
  const v = new DataView(buf), tag = o => String.fromCharCode(v.getUint8(o), v.getUint8(o + 1), v.getUint8(o + 2), v.getUint8(o + 3));
  try {
    if (buf.byteLength > 12 && tag(0) === 'RIFF' && tag(8) === 'WAVE'){ const r = parseWav(v, tag); if (r) return r; }
    if (buf.byteLength > 12 && tag(0) === 'FORM' && (tag(8) === 'AIFF' || tag(8) === 'AIFC')){ const r = parseAiff(v, tag); if (r) return r; }
  } catch (e) {}
  const oc = new OfflineAudioContext(2, 1, 32000);
  const ab = await oc.decodeAudioData(buf.slice(0));
  return {left:ab.getChannelData(0), right:ab.numberOfChannels > 1 ? ab.getChannelData(1) : null, rate:ab.sampleRate};
}
function pcm(v, off, frames, chans, bits, le, float){
  const L = new Float32Array(frames), R = chans > 1 ? new Float32Array(frames) : null, bps = bits / 8;
  for (let i = 0; i < frames; i++){
    for (let c = 0; c < Math.min(chans, 2); c++){
      const o = off + (i * chans + c) * bps;
      let x;
      if (float) x = bits === 64 ? v.getFloat64(o, le) : v.getFloat32(o, le);
      else if (bits === 8) x = le ? (v.getUint8(o) - 128) / 128 : v.getInt8(o) / 128;
      else if (bits === 16) x = v.getInt16(o, le) / 32768;
      else if (bits === 24){ const b0 = v.getUint8(o), b1 = v.getUint8(o + 1), b2 = v.getUint8(o + 2); let n = le ? (b2 << 16 | b1 << 8 | b0) : (b0 << 16 | b1 << 8 | b2); if (n & 0x800000) n -= 0x1000000; x = n / 8388608; }
      else x = v.getInt32(o, le) / 2147483648;
      (c ? R : L)[i] = x;
    }
  }
  return {left:L, right:R};
}
function parseWav(v, tag){
  let o = 12, fmt = null;
  while (o + 8 <= v.byteLength){
    const id = tag(o), n = v.getUint32(o + 4, true), b = o + 8;
    if (id === 'fmt '){ let f = v.getUint16(b, true); if (f === 0xfffe && n >= 26) f = v.getUint16(b + 24, true); fmt = {f, ch:v.getUint16(b + 2, true), rate:v.getUint32(b + 4, true), bits:v.getUint16(b + 14, true)}; }
    else if (id === 'data' && fmt){
      if (fmt.f !== 1 && fmt.f !== 3) return null;
      const len = Math.min(n, v.byteLength - b), frames = Math.floor(len / (fmt.ch * fmt.bits / 8));
      return Object.assign(pcm(v, b, frames, fmt.ch, fmt.bits, true, fmt.f === 3), {rate:fmt.rate});
    }
    o = b + n + (n & 1);
  }
  return null;
}
function parseAiff(v, tag){
  let o = 12, c = null; const aifc = tag(8) === 'AIFC';
  while (o + 8 <= v.byteLength){
    const id = tag(o), n = v.getUint32(o + 4, false), b = o + 8;
    if (id === 'COMM'){
      // sample rate is an 80-bit IEEE extended float
      const e = v.getUint16(b + 8, false), hi = v.getUint32(b + 10, false), lo = v.getUint32(b + 14, false);
      const rate = (hi * 4294967296 + lo) * Math.pow(2, (e & 0x7fff) - 16383 - 63);
      c = {ch:v.getInt16(b, false), bits:v.getInt16(b + 6, false), rate:Math.round(rate), comp:aifc ? tag(b + 18) : 'NONE'};
    } else if (id === 'SSND' && c){
      const off = v.getUint32(b, false), start = b + 8 + off, bps = Math.ceil(c.bits / 8) * 8;
      const le = c.comp === 'sowt', fl = c.comp === 'fl32' || c.comp === 'FL32';
      if (!['NONE', 'sowt', 'twos', 'fl32', 'FL32'].includes(c.comp)) return null;
      const frames = Math.floor((Math.min(n - 8 - off, v.byteLength - start)) / (c.ch * bps / 8));
      return Object.assign(pcm(v, start, frames, c.ch, fl ? 32 : bps, le, fl), {rate:c.rate});
    }
    o = b + n + (n & 1);
  }
  return null;
}

/* ---------------- setup dialog ---------------- */
async function fillInputs(){
  const sel = $('inDev'); sel.textContent = '';
  const add = (v, t) => { const o = document.createElement('option'); o.value = v; o.textContent = t; sel.append(o); };
  add('default', 'Default input'); add('none', 'No input');
  try {
    for (const d of await navigator.mediaDevices.enumerateDevices()) if (d.kind === 'audioinput' && d.deviceId !== 'default' && d.deviceId) add(d.deviceId, d.label || 'Input ' + (sel.length - 1));
  } catch (e) {}
  sel.value = [...sel.options].some(o => o.value === S.inDev) ? S.inDev : 'default';
}
function fillMidi(){
  const a = $('midiIn'), b = $('midiOut');
  a.textContent = ''; b.textContent = '';
  const add = (sel, v, t) => { const o = document.createElement('option'); o.value = v; o.textContent = t; sel.append(o); };
  add(a, 'all', 'All inputs'); add(a, 'none', 'None');
  add(b, '', 'None');
  if (midi){ for (const p of midi.inputs.values()) add(a, p.id, p.name); for (const p of midi.outputs.values()) add(b, p.id, p.name); }
  else { add(a, 'n/a', 'No MIDI on this device'); }
  a.value = [...a.options].some(o => o.value === S.midiIn) ? S.midiIn : 'all';
  b.value = [...b.options].some(o => o.value === S.midiOut) ? S.midiOut : '';
}
$('setup').onclick = () => {
  fillInputs(); fillMidi();
  $('fast').checked = S.fast; $('keep').checked = S.keep; $('monitor').checked = S.monitor;
  $('info').textContent = ctx ? `Audio ${ctx.sampleRate} Hz, ${ctx.state}${ctx.baseLatency ? `, ${Math.round(ctx.baseLatency * 1000)} ms buffer` : ''}. The S20 has no input monitoring through its output; switch it on here to hear the input.` : '';
  $('setDlg').showModal();
};
$('inDev').onchange = e => { S.inDev = e.target.value; saveS(); startInput(); };
$('monitor').onchange = e => { S.monitor = e.target.checked; saveS(); if (monGain) monGain.gain.value = S.monitor ? 1 : 0; };
$('midiIn').onchange = e => { S.midiIn = e.target.value; saveS(); bindMidi(); };
$('midiOut').onchange = e => { S.midiOut = e.target.value; saveS(); };
$('fast').onchange = e => { S.fast = e.target.checked; saveS(); post({type:'fast', on:S.fast ? 1 : 0}); };
$('keep').onchange = e => { S.keep = e.target.checked; saveS(); if (!S.keep) DB.del('kv', 'snapshot').catch(() => {}); };
$('box').onclick = () => openBox();
// Android app: landscape by default, or follow the sensor; and the microphone permission arriving after start
if (window.AndroidS20){
  for (const e of document.querySelectorAll('.andr')) e.hidden = false;
  $('orient').value = S.orient;
  $('orient').onchange = e => { S.orient = e.target.value; saveS(); AndroidS20.setOrientation(S.orient); };
  if (S.orient !== 'landscape') AndroidS20.setOrientation(S.orient);
  window.__s20MicGranted = () => { if (started) startInput(); };
}
for (const b of document.querySelectorAll('[data-close]')) b.onclick = () => b.closest('dialog').close();
for (const d of document.querySelectorAll('dialog')) d.addEventListener('click', e => { if (e.target === d) d.close(); });

/* ---------------- keep memory when closed ---------------- */
function releaseAll(){ for (const [id, p] of ptr) if (p.key !== undefined) release(p.key, id); ptr.clear(); }
document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden'){ releaseAll(); storeSnapshot(); } });
addEventListener('blur', releaseAll);
addEventListener('pagehide', () => storeSnapshot());

/* ---------------- go ---------------- */
addEventListener('resize', layout);
photo.addEventListener('load', () => { dirty = true; });
layout(); powerUi(); driveUi(); requestAnimationFrame(frame);
setupAudio().catch(e => toast('Audio: ' + e.message, 6000));
setupMidi();
if ('serviceWorker' in navigator && location.protocol === 'https:' && !window.AndroidS20) navigator.serviceWorker.register('sw.js').catch(() => {});
window.S20 = {panel, post, call, S, keyDown, renderBox, redraw(){ dirty = true; }, get ctx(){ return ctx; }, get node(){ return node; }};   // for tests and the curious
