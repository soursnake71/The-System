// Taurus 2000: the panel, the pedals, presets and MIDI, around the engine in worklet.js.
'use strict';
(async () => {
const $ = (id) => document.getElementById(id);
const [layout, presetFile] = await Promise.all([fetch('layout.json').then(r => r.json()), fetch('presets.json').then(r => r.json())]);
const ORDER = presetFile.order, PRESETS = presetFile.presets;
const P = Object.fromEntries(ORDER.map((k, i) => [k, i]));          // param name -> engine id
const face = new Image(); face.src = 'faceplate.png'; await face.decode();
await document.fonts.load('20px Michroma').catch(() => {});

// ---------- state ----------
const STORE = 't2k-state';
let params = PRESETS[0].params ? ORDER.map(k => PRESETS[0].params[k]) : [];
let presetIndex = 0;
try { const s = JSON.parse(localStorage.getItem(STORE)); if (s && s.params && s.params.length === ORDER.length) { params = s.params; presetIndex = s.preset || 0; } } catch (e) {}
const save = () => { try { localStorage.setItem(STORE, JSON.stringify({ params, preset: presetIndex })); } catch (e) {} };
let meter = { level: 0, gate: 0, activity: 0 }, midiFlash = 0;

// ---------- audio ----------
let ctx = null, node = null;
const send = (m) => node && node.port.postMessage(m);
async function startAudio() {
  ctx = new AudioContext({ latencyHint: 'interactive' });
  await ctx.audioWorklet.addModule('worklet.js');
  node = new AudioWorkletNode(ctx, 'taurus2000', { numberOfInputs: 0, outputChannelCount: [2] });
  node.connect(ctx.destination);
  node.port.onmessage = (e) => { meter = e.data; };
  node.port.postMessage({ wasm: await fetch('t2k.wasm').then(r => r.arrayBuffer()) });
  node.port.postMessage({ params });
  if (ctx.state !== 'running') await ctx.resume();
}
const setParam = (name, v) => { const i = P[name]; params[i] = Math.max(0, Math.min(1, v)); send({ param: [i, params[i]] }); save(); };
function loadPreset(i) {
  presetIndex = (i + PRESETS.length) % PRESETS.length;
  params = ORDER.map(k => PRESETS[presetIndex].params[k]);
  send({ params }); save(); showPreset(); draw();
}
const noteOn = (n, v = 100) => send({ on: [n, v] });
const noteOff = (n) => send({ off: n });

// ---------- the panel ----------
const canvas = $('panel'), g = canvas.getContext('2d');
const W = layout.width, H = layout.height;
let scale = 1;
function fit() {
  const w = document.documentElement.clientWidth;
  // keep room for the pedals: the panel takes at most ~58% of the height
  const maxH = window.innerHeight * 0.58;
  const cssW = Math.min(w, maxH * W / H);
  canvas.style.width = cssW + 'px'; canvas.style.height = cssW * H / W + 'px'; canvas.style.margin = '0 auto';
  const dpr = Math.min(devicePixelRatio || 1, 2);
  canvas.width = Math.round(cssW * dpr); canvas.height = Math.round(cssW * H / W * dpr);
  scale = canvas.width / W;
  draw(); layoutPedals();
}
const mode = () => Math.round(params[P.mode] * 3);
const ANG = (v) => (-135 + 270 * v) * Math.PI / 180;   // 0 = straight up

function drawKnob(k, v) {
  const [x, y] = k.pos, r = k.r;
  g.save(); g.translate(x, y);
  // ribbed black skirt
  g.fillStyle = '#121212'; g.beginPath(); g.arc(0, 0, r, 0, Math.PI * 2); g.fill();
  g.strokeStyle = '#2b2b2b'; g.lineWidth = 1.5;
  for (let i = 0; i < 28; i++) { const a = i / 28 * Math.PI * 2; g.beginPath(); g.moveTo(Math.cos(a) * r * 0.72, Math.sin(a) * r * 0.72); g.lineTo(Math.cos(a) * r * 0.98, Math.sin(a) * r * 0.98); g.stroke(); }
  // brushed aluminium cap
  const cr = r * 0.64, grd = g.createRadialGradient(-cr * 0.3, -cr * 0.35, cr * 0.1, 0, 0, cr);
  grd.addColorStop(0, '#fbfbfb'); grd.addColorStop(0.55, '#d4d4d6'); grd.addColorStop(1, '#8c8c90');
  g.fillStyle = grd; g.beginPath(); g.arc(0, 0, cr, 0, Math.PI * 2); g.fill();
  g.strokeStyle = 'rgba(255,255,255,0.18)'; g.lineWidth = 0.8;
  for (let i = 1; i < 6; i++) { g.beginPath(); g.arc(0, 0, cr * i / 6, 0, Math.PI * 2); g.stroke(); }
  g.strokeStyle = '#555'; g.lineWidth = 1.2; g.beginPath(); g.arc(0, 0, cr, 0, Math.PI * 2); g.stroke();
  // pointer
  const a = ANG(v);
  g.strokeStyle = '#ffffff'; g.lineWidth = Math.max(2, r * 0.09); g.lineCap = 'round';
  g.beginPath(); g.moveTo(Math.sin(a) * r * 0.7, -Math.cos(a) * r * 0.7); g.lineTo(Math.sin(a) * r * 0.95, -Math.cos(a) * r * 0.95); g.stroke();
  g.restore();
}
function drawSlider(s, v, lit) {
  const y = s.bottom - v * (s.bottom - s.top);
  const red = s.led === 'red';
  g.save();
  // the cap
  g.fillStyle = '#1c1c1d'; g.strokeStyle = '#4a4a4c'; g.lineWidth = 1.2;
  roundRect(s.x - 8, y - 11, 16, 22, 3); g.fill(); g.stroke();
  // the LED in it
  const col = red ? [255, 50, 40] : [255, 255, 255], k = lit ? 1 : 0.18;
  const glow = g.createRadialGradient(s.x, y, 0, s.x, y, 13);
  glow.addColorStop(0, `rgba(${col},${0.85 * k})`); glow.addColorStop(1, `rgba(${col},0)`);
  g.fillStyle = glow; g.beginPath(); g.arc(s.x, y, 13, 0, Math.PI * 2); g.fill();
  g.fillStyle = lit ? `rgb(${col})` : '#3a3a3a'; g.beginPath(); g.arc(s.x, y, 4.2, 0, Math.PI * 2); g.fill();
  g.restore();
}
function drawButton(b, on) {
  const [x, y] = b.pos, s = b.size, h = s / 2 - 3;
  g.save();
  if (on) {
    const c = b.color === 'pink' ? '255,120,210' : '170,215,255';
    g.shadowColor = `rgba(${c},0.9)`; g.shadowBlur = 18;
    g.fillStyle = `rgba(${c},0.55)`; roundRect(x - h, y - h, h * 2, h * 2, 3); g.fill();
    g.shadowBlur = 0; g.fillStyle = 'rgba(255,255,255,0.35)'; roundRect(x - h + 4, y - h + 3, h * 2 - 8, h * 0.6, 2); g.fill();
  } else { g.fillStyle = 'rgba(0,0,0,0.42)'; roundRect(x - h, y - h, h * 2, h * 2, 3); g.fill(); }
  g.restore();
}
function drawSwitch(sw, v) {
  const x = sw.x, half = sw.w / 2;
  g.save();
  g.fillStyle = '#111'; g.strokeStyle = '#3c3c3e'; g.lineWidth = 1.2;
  roundRect(x - half, sw.cy - sw.h / 2, sw.w, sw.h, 2); g.fill(); g.stroke();
  const y = v < 0.25 ? sw.stops.lo : v > 0.75 ? sw.stops.hi : sw.stops.mid;
  const grd = g.createLinearGradient(x - half, 0, x + half, 0); grd.addColorStop(0, '#9a9a9c'); grd.addColorStop(0.5, '#e2e2e4'); grd.addColorStop(1, '#8a8a8c');
  g.fillStyle = grd; roundRect(x - half + 2, y - 6, sw.w - 4, 12, 2); g.fill();
  g.restore();
}
function drawLed(pos, k, color = [255, 40, 30]) {
  const [x, y] = pos;
  const glow = g.createRadialGradient(x, y, 0, x, y, 12);
  glow.addColorStop(0, `rgba(${color},${0.9 * k})`); glow.addColorStop(1, `rgba(${color},0)`);
  g.fillStyle = glow; g.beginPath(); g.arc(x, y, 12, 0, Math.PI * 2); g.fill();
  g.fillStyle = k > 0.05 ? `rgba(${color},${0.4 + 0.6 * k})` : '#2a2a2a'; g.beginPath(); g.arc(x, y, 3.2, 0, Math.PI * 2); g.fill();
}
function roundRect(x, y, w, h, r) { g.beginPath(); g.roundRect ? g.roundRect(x, y, w, h, r) : g.rect(x, y, w, h); }

function draw() {
  g.setTransform(scale, 0, 0, scale, 0, 0);
  g.drawImage(face, 0, 0, W, H);
  for (const [name, k] of Object.entries(layout.knobs)) drawKnob(k, params[P[name]]);
  const variable = mode() === 0;
  for (const [name, s] of Object.entries(layout.sliders)) drawSlider(s, params[P[name]], variable || name === 'glide');
  drawSwitch(layout.octaveSwitch, params[P.octave]);
  const B = layout.buttons;
  ['variable', 'taurus', 'tuba', 'bass'].forEach((n, i) => drawButton(B[n], mode() === i));
  for (const n of ['glideon', 'decayon', 'octaveon']) drawButton(B[n], params[P[n]] > 0.5);
  drawLed(layout.leds.midi, midiFlash);
  drawLed(layout.leds.gate, meter.gate ? 1 : 0);
  drawLed(layout.leds.pitchcv, Math.min(1, meter.activity * 2));
  drawLed(layout.leds.filtercv, Math.min(1, meter.level * 2.2), [255, 170, 40]);
}
function animate() {
  midiFlash *= 0.85;
  draw();
  requestAnimationFrame(animate);
}

// A held finger is a long-press: no context menu (and so no buzz from it) anywhere on the page.
window.addEventListener('contextmenu', (e) => e.preventDefault());

// ---------- touching the panel ----------
const toPanel = (e) => { const r = canvas.getBoundingClientRect(); return [(e.clientX - r.left) / r.width * W, (e.clientY - r.top) / r.height * H]; };
function hit(x, y) {
  for (const [n, k] of Object.entries(layout.knobs)) if (Math.hypot(x - k.pos[0], y - k.pos[1]) < k.r * 1.25) return { kind: 'knob', name: n };
  for (const [n, s] of Object.entries(layout.sliders)) if (Math.abs(x - s.x) < 13 && y > s.top - 16 && y < s.bottom + 16) return { kind: 'slider', name: n, s };
  const sw = layout.octaveSwitch;
  if (Math.abs(x - sw.x) < sw.w + 6 && Math.abs(y - sw.cy) < sw.h / 2 + 8) return { kind: 'switch' };
  for (const [n, b] of Object.entries(layout.buttons)) if (Math.abs(x - b.pos[0]) < b.size * 0.75 && Math.abs(y - b.pos[1]) < b.size * 0.75) return { kind: 'button', name: n };
  return null;
}
const drags = new Map();
canvas.addEventListener('pointerdown', (e) => {
  const [x, y] = toPanel(e), h = hit(x, y);
  if (!h) return;
  e.preventDefault(); canvas.setPointerCapture(e.pointerId);
  if (h.kind === 'button') {
    const modes = ['variable', 'taurus', 'tuba', 'bass'];
    if (modes.includes(h.name)) setParam('mode', modes.indexOf(h.name) / 3);
    else setParam(h.name, params[P[h.name]] > 0.5 ? 0 : 1);
  } else if (h.kind === 'switch') {
    const sw = layout.octaveSwitch, v = y < sw.cy - 4 ? 1 : y > sw.cy + 4 ? 0 : 0.5;
    setParam('octave', v === params[P.octave] ? (v === 0.5 ? 1 : 0.5) : v);
  } else if (h.kind === 'slider') {
    setParam(h.name, (h.s.bottom - y) / (h.s.bottom - h.s.top));
    drags.set(e.pointerId, h);
  } else drags.set(e.pointerId, { ...h, y0: y, v0: params[P[h.name]] });
  draw();
});
canvas.addEventListener('pointermove', (e) => {
  const d = drags.get(e.pointerId); if (!d) return;
  const [, y] = toPanel(e);
  if (d.kind === 'slider') setParam(d.name, (d.s.bottom - y) / (d.s.bottom - d.s.top));
  else setParam(d.name, d.v0 + (d.y0 - y) / 180);
  draw();
});
const endDrag = (e) => drags.delete(e.pointerId);
canvas.addEventListener('pointerup', endDrag); canvas.addEventListener('pointercancel', endDrag);
canvas.addEventListener('dblclick', (e) => {   // double-tap a knob or slider: back to its preset value
  const [x, y] = toPanel(e), h = hit(x, y);
  if (h && (h.kind === 'knob' || h.kind === 'slider')) { setParam(h.name, PRESETS[presetIndex].params[h.name]); draw(); }
});

// ---------- presets ----------
function showPreset() {
  const p = PRESETS[presetIndex];
  $('lcd').innerHTML = `${String(presetIndex + 1).padStart(3, '0')} ${p.name.toUpperCase()}<small>${p.category}</small>`;
}
$('prev').onclick = () => loadPreset(presetIndex - 1);
$('next').onclick = () => loadPreset(presetIndex + 1);
$('lcd').onclick = () => {
  const list = document.querySelector('#menu .list'); list.innerHTML = '';
  let cat = '';
  PRESETS.forEach((p, i) => {
    if (p.category !== cat) { cat = p.category; const h = document.createElement('h3'); h.textContent = cat.toUpperCase(); list.appendChild(h); }
    const d = document.createElement('div'); d.className = 'item' + (i === presetIndex ? ' cur' : '');
    d.textContent = `${String(i + 1).padStart(3, '0')}  ${p.name}`;
    d.onclick = () => { loadPreset(i); $('menu').classList.remove('on'); };
    list.appendChild(d);
  });
  $('menu').classList.add('on');
  list.querySelector('.cur')?.scrollIntoView({ block: 'center' });
};
$('menu').onclick = (e) => { if (e.target.id === 'menu') $('menu').classList.remove('on'); };

// ---------- the pedalboard: 13 pedals, C to C, like the original ----------
const pedalsEl = $('pedals');
const pc = document.createElement('canvas'); pc.style.width = '100%'; pc.style.height = '100%'; pc.style.display = 'block'; pedalsEl.appendChild(pc);
const pg = pc.getContext('2d');
const BASE_NOTE = 36;                       // C2 on MIDI; the engine sounds pedals an octave down, as the Taurus does
const NATURAL = [0, 2, 4, 5, 7, 9, 11, 12], SHARP = [1, 3, 6, 8, 10];
const down = new Map();                     // pointerId -> note
const lit = new Set();
let pedalRects = [];
function layoutPedals() {
  const r = pedalsEl.getBoundingClientRect(), dpr = Math.min(devicePixelRatio || 1, 2);
  pc.width = Math.round(r.width * dpr); pc.height = Math.round(r.height * dpr);
  const w = pc.width, h = pc.height, n = NATURAL.length, pw = w / n;
  pedalRects = [];
  NATURAL.forEach((s, i) => pedalRects.push({ note: BASE_NOTE + s, x: i * pw + pw * 0.06, y: h * 0.04, w: pw * 0.88, h: h * 0.92, sharp: false }));
  // sharps sit between the naturals, raised and shorter
  const between = { 1: 1, 3: 2, 6: 4, 8: 5, 10: 6 };
  for (const s of SHARP) { const i = between[s]; pedalRects.push({ note: BASE_NOTE + s, x: i * pw - pw * 0.3, y: h * 0.04, w: pw * 0.6, h: h * 0.55, sharp: true }); }
  drawPedals();
}
function drawPedals() {
  pg.clearRect(0, 0, pc.width, pc.height);
  for (const r of [...pedalRects.filter(p => !p.sharp), ...pedalRects.filter(p => p.sharp)]) {
    const on = lit.has(r.note);
    const grd = pg.createLinearGradient(0, r.y, 0, r.y + r.h);
    if (r.sharp) { grd.addColorStop(0, on ? '#5a3a20' : '#2a1a10'); grd.addColorStop(1, on ? '#3a2410' : '#0e0805'); }
    else { grd.addColorStop(0, on ? '#f0c890' : '#d9a86a'); grd.addColorStop(0.85, on ? '#c89050' : '#a8743c'); grd.addColorStop(1, '#6a4320'); }
    pg.fillStyle = grd; pg.beginPath(); pg.roundRect ? pg.roundRect(r.x, r.y, r.w, r.h, 8) : pg.rect(r.x, r.y, r.w, r.h); pg.fill();
    pg.strokeStyle = '#000'; pg.lineWidth = 2; pg.stroke();
    if (on) { pg.fillStyle = 'rgba(255,180,80,0.25)'; pg.fill(); }
  }
}
const pedalAt = (e) => {
  const r = pc.getBoundingClientRect(), x = (e.clientX - r.left) / r.width * pc.width, y = (e.clientY - r.top) / r.height * pc.height;
  return pedalRects.filter(p => p.sharp).concat(pedalRects.filter(p => !p.sharp)).find(p => x >= p.x && x <= p.x + p.w && y >= p.y && y <= p.y + p.h);
};
pc.addEventListener('pointerdown', (e) => { const p = pedalAt(e); if (!p) return; e.preventDefault(); pc.setPointerCapture(e.pointerId); down.set(e.pointerId, p.note); lit.add(p.note); noteOn(p.note); drawPedals(); });
pc.addEventListener('pointermove', (e) => {
  if (!down.has(e.pointerId)) return;
  const p = pedalAt(e), cur = down.get(e.pointerId);
  if (p && p.note !== cur) { noteOff(cur); lit.delete(cur); down.set(e.pointerId, p.note); lit.add(p.note); noteOn(p.note); drawPedals(); }
});
const pedalUp = (e) => { const n = down.get(e.pointerId); if (n == null) return; down.delete(e.pointerId); if (![...down.values()].includes(n)) { lit.delete(n); noteOff(n); } drawPedals(); };
pc.addEventListener('pointerup', pedalUp); pc.addEventListener('pointercancel', pedalUp);

// computer keyboard: A W S E D F T G Y H U J K = C .. C
const KEYS = 'awsedftgyhujk';
addEventListener('keydown', (e) => { if (e.repeat) return; const i = KEYS.indexOf(e.key.toLowerCase()); if (i >= 0) { lit.add(BASE_NOTE + i); noteOn(BASE_NOTE + i); drawPedals(); } });
addEventListener('keyup', (e) => { const i = KEYS.indexOf(e.key.toLowerCase()); if (i >= 0) { lit.delete(BASE_NOTE + i); noteOff(BASE_NOTE + i); drawPedals(); } });

// ---------- MIDI: Web MIDI where the browser has it, or the Android app's bridge ----------
function midiMessage(st, d1, d2) {
  midiFlash = 1;
  const type = st & 0xf0;
  if (type === 0x90 && d2 > 0) { noteOn(d1, d2); lit.add(d1); drawPedals(); }
  else if (type === 0x80 || (type === 0x90 && d2 === 0)) { noteOff(d1); lit.delete(d1); drawPedals(); }
  else if (type === 0xe0) send({ bend: (((d2 << 7) | d1) - 8192) / 8192 * 2 });
  else if (type === 0xb0) {
    if (d1 === 1) send({ mod: d2 / 127 });
    else if (d1 === 74) { setParam('cutoff', d2 / 127); draw(); }
    else if (d1 === 71) { setParam('emphasis', d2 / 127); draw(); }
    else if (d1 === 7) { setParam('volume', d2 / 127); draw(); }
    else if (d1 === 123 || d1 === 120) { send({ panic: true }); lit.clear(); drawPedals(); }
  } else if (type === 0xc0) loadPreset(d1 % PRESETS.length);
}
window.T2K_midi = midiMessage;                       // called by the Android app
window.T2K_midiStatus = (s) => { $('midi').textContent = s; };
if (navigator.requestMIDIAccess) {
  navigator.requestMIDIAccess().then((acc) => {
    const hook = () => { let n = 0; for (const inp of acc.inputs.values()) { inp.onmidimessage = (m) => midiMessage(m.data[0], m.data[1], m.data[2]); n++; } $('midi').textContent = n ? `MIDI ${n} in` : 'MIDI —'; };
    hook(); acc.onstatechange = hook;
  }).catch(() => {});
}

// ---------- start ----------
showPreset();
addEventListener('resize', fit);
fit();
requestAnimationFrame(animate);
$('go').onclick = async () => { $('start').remove(); await startAudio(); };
window.T2K = { setParam, loadPreset, noteOn, noteOff, params: () => params, preset: () => presetIndex, meter: () => meter };
})();
