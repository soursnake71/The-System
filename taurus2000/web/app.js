// Taurus 2000: the panel, the pedals, presets and MIDI, around the engine in worklet.js.
'use strict';
(async () => {
const $ = (id) => document.getElementById(id);
const [layout, presetFile] = await Promise.all([fetch('layout.json').then(r => r.json()), fetch('presets.json').then(r => r.json())]);
const ORDER = presetFile.order, PRESETS = presetFile.presets;      // the synth's parameters and its 100 presets
const FX = presetFile.fx;                                          // the effects rack: its parameters and presets
const NAMES = ORDER.concat(FX.order);                              // every engine parameter, in engine order
const P = Object.fromEntries(NAMES.map((k, i) => [k, i]));          // param name -> engine id
const face = new Image(); face.src = 'faceplate.png'; await face.decode();
await document.fonts.load('20px Michroma').catch(() => {});

// ---------- state ----------
const STORE = 't2k-state';
const FX_DEFAULTS = FX.order.map(k => FX.defaults[k]);
let params = ORDER.map(k => PRESETS[0].params[k]).concat(FX_DEFAULTS);
let presetIndex = 0, randomSound = false;
const fxPreset = { rev: 0, dly: 0 };
try {
  const s = JSON.parse(localStorage.getItem(STORE));
  if (s && s.params && (s.params.length === ORDER.length || s.params.length === NAMES.length)) {
    params = s.params.length === NAMES.length ? s.params : s.params.concat(FX_DEFAULTS);   // saved before the rack existed
    presetIndex = s.preset || 0; randomSound = !!s.random;
    if (s.fx) { fxPreset.rev = s.fx.rev || 0; fxPreset.dly = s.fx.dly || 0; }
  }
} catch (e) {}
const save = () => { try { localStorage.setItem(STORE, JSON.stringify({ params, preset: presetIndex, random: randomSound, fx: fxPreset })); } catch (e) {} };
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
// a synth preset sets the synth only: the effects rack stays as it is
function loadPreset(i) {
  presetIndex = (i + PRESETS.length) % PRESETS.length; randomSound = false;
  ORDER.forEach((k, j) => { params[j] = PRESETS[presetIndex].params[k]; });
  send({ params }); save(); showPreset(); draw();
}
// RANDOM: a new playable sound on the VARIABLE sliders (volume, tune and octave stay where they are)
function randomize() {
  const r = Math.random, rng = (a, b) => a + (b - a) * r(), pick = (a) => a[Math.floor(r() * a.length)];
  const v = { mode: 0, beat: rng(0.5, 7), mix: rng(2, 8), oscb: pick([0, 0, 0, 0, 12, -12, 7, -5, 5]),
    cutoff: rng(2.2, 6), emphasis: r() < 0.2 ? rng(5, 8) : rng(0.5, 5), filter: rng(4, 6),
    glideon: r() < 0.2 ? 1 : 0, glide: rng(2, 5), decayon: r() < 0.85 ? 1 : 0 };
  const kind = pick(['pluck', 'pluck', 'mid', 'mid', 'swell']);
  if (kind === 'pluck') Object.assign(v, { attack: rng(0, 0.3), sustain: rng(3, 8), decay: rng(2, 5.5), cattack: rng(0, 0.3), cdecay: rng(1.8, 4.5), camount: rng(4, 8.5) });
  else if (kind === 'mid') Object.assign(v, { attack: rng(0.2, 1.5), sustain: rng(7, 10), decay: rng(3.5, 7), cattack: rng(0.2, 2), cdecay: rng(3, 7), camount: rng(3, 7) });
  else Object.assign(v, { attack: rng(2, 5.5), sustain: rng(9, 10), decay: rng(5.5, 9), cattack: rng(2, 6), cdecay: rng(5, 9), camount: rng(2, 6) });
  for (const [k, x] of Object.entries(v)) params[P[k]] = k === 'oscb' ? (x + 12) / 24 : k === 'mode' || k.endsWith('on') ? x : x / 10;
  randomSound = true;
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
  if (page === 'rack') { drawRack(); return; }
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
// ---------- the effects rack: REV 7 and TC DELAY, on a page of their own (FX button) ----------
let page = 'panel';
const UNIT_W = 730, UNIT_H = 440, UNIT_Y = 18;
const UNITS = [
  { key: 'rev', x: 12, title: 'REV 7', sub: 'DIGITAL REVERBERATOR', on: 'revon', presets: FX.reverb,
    knobs: [['revtype', 'TYPE'], ['revtime', 'TIME'], ['revpre', 'PRE-DELAY'], ['revhf', 'HF DAMP'], ['revmix', 'MIX']],
    face: ['#30343a', '#1c1f23'], screen: '#04130d', ink: [90, 255, 175] },
  { key: 'dly', x: 758, title: 'TC DELAY', sub: 'DYNAMIC DIGITAL DELAY', on: 'dlyon', presets: FX.delay, extra: ['dlypp', 'PING-PONG'],
    knobs: [['dlytime', 'TIME'], ['dlyfdbk', 'FEEDBACK'], ['dlymod', 'MOD'], ['dlyduck', 'DUCK'], ['dlymix', 'MIX']],
    face: ['#191919', '#0b0b0b'], screen: '#170404', ink: [255, 64, 48] },
];
const UNIT_ORDER = { rev: FX.order.filter(k => k.startsWith('rev')), dly: FX.order.filter(k => k.startsWith('dly')) };
// where everything sits on a unit (the plugin's editor uses the same numbers)
const geo = (u) => {
  const x = u.x, y = UNIT_Y;
  return { onBtn: [x + UNIT_W - 82, y + 62], display: [x + 40, y + 122, UNIT_W - 80, 84],
    prev: [x + 40, y + 228, 84, 54], next: [x + 134, y + 228, 84, 54], extra: [x + UNIT_W - 230, y + 228, 190, 54],
    knob: (i) => [x + 95 + i * 135, y + 352], r: 40 };
};
const readout = { rev: { until: 0, text: '' }, dly: { until: 0, text: '' } };
const revShort = () => Math.round(params[P.revtype] * 6) >= 4;
// a knob's value as the display shows it (the same curves as taurus_fx.h)
function fxText(name, v) {
  switch (name) {
    case 'revtype': return FX.revTypes[Math.round(v * 6)];
    case 'revtime': return revShort() ? Math.round(60 * 2 ** (v * 3.3219)) + ' MS' : (0.3 * 2 ** (v * 5.0589)).toFixed(1) + ' S';
    case 'revpre': return Math.round(v * 200) + ' MS';
    case 'revhf': return (16 * 2 ** (-v * 3.415)).toFixed(1) + ' KHZ';
    case 'dlytime': { const ms = 10 * 2 ** (v * 7.6439); return ms < 1000 ? Math.round(ms) + ' MS' : (ms / 1000).toFixed(2) + ' S'; }
    default: return Math.round(v * 100) + '%';
  }
}
const fxEdited = (u) => { const p = u.presets[fxPreset[u.key]].params; return UNIT_ORDER[u.key].some(k => k !== u.on && Math.abs(p[k] - params[P[k]]) > 0.002); };
function applyFx(u, i) {
  fxPreset[u.key] = (i + u.presets.length) % u.presets.length;
  const p = u.presets[fxPreset[u.key]].params;
  for (const k of UNIT_ORDER[u.key]) setParam(k, p[k]);
  draw();
}
function drawRack() {
  g.fillStyle = '#070708'; g.fillRect(0, 0, W, H);
  for (const x of [4, W - 4]) { g.fillStyle = '#1d1d1f'; g.fillRect(x - 4, 0, 8, H); }
  for (const u of UNITS) drawUnit(u);
}
function drawUnit(u) {
  const q = geo(u), x = u.x, y = UNIT_Y, on = params[P[u.on]] > 0.5, ink = u.ink;
  const grd = g.createLinearGradient(0, y, 0, y + UNIT_H); grd.addColorStop(0, u.face[0]); grd.addColorStop(1, u.face[1]);
  g.fillStyle = grd; roundRect(x, y, UNIT_W, UNIT_H, 8); g.fill();
  g.strokeStyle = 'rgba(255,255,255,0.12)'; g.lineWidth = 1.5; g.stroke();
  for (const [sx, sy] of [[x + 18, y + 18], [x + UNIT_W - 18, y + 18], [x + 18, y + UNIT_H - 18], [x + UNIT_W - 18, y + UNIT_H - 18]]) {
    g.fillStyle = '#6d6d70'; g.beginPath(); g.arc(sx, sy, 6, 0, Math.PI * 2); g.fill();
    g.strokeStyle = '#2a2a2c'; g.lineWidth = 1.5; g.beginPath(); g.moveTo(sx - 4, sy); g.lineTo(sx + 4, sy); g.stroke();
  }
  g.textBaseline = 'alphabetic'; g.textAlign = 'left';
  g.fillStyle = '#ececec'; g.font = '38px Michroma, sans-serif'; g.fillText(u.title, x + 40, y + 72);
  g.fillStyle = `rgb(${ink})`; g.fillRect(x + 40, y + 84, 56, 3);
  g.fillStyle = '#9a9a9e'; g.font = '12px Michroma, sans-serif'; g.fillText(u.sub, x + 106, y + 90);
  // ON switch with its LED
  const [bx, by] = q.onBtn;
  g.fillStyle = '#2a2a2d'; roundRect(bx - 28, by - 26, 56, 52, 5); g.fill(); g.strokeStyle = '#4a4a4e'; g.lineWidth = 1.2; g.stroke();
  drawLed([bx, by], on ? 1 : 0, ink);
  g.fillStyle = '#9a9a9e'; g.font = '11px Michroma, sans-serif'; g.textAlign = 'center'; g.fillText(on ? 'ON' : 'BYPASS', bx, by + 44);
  // the display: preset number and name, and the type / time, or the knob being turned
  const [dx, dy, dw, dh] = q.display;
  g.fillStyle = u.screen; roundRect(dx, dy, dw, dh, 4); g.fill(); g.strokeStyle = '#000'; g.lineWidth = 2; g.stroke();
  const glow = (a) => { g.shadowColor = `rgba(${ink},${0.7 * a})`; g.shadowBlur = 10; g.fillStyle = `rgba(${ink},${a})`; };
  const pr = u.presets[fxPreset[u.key]];
  g.save(); glow(on ? 1 : 0.35); g.textAlign = 'left'; g.font = '27px Michroma, sans-serif';
  g.fillText(String(fxPreset[u.key] + 1).padStart(2, '0') + ' ' + pr.name.toUpperCase() + (fxEdited(u) ? '*' : ''), dx + 18, dy + 54);
  const ro = readout[u.key], live = performance.now() < ro.until;
  const right = !on ? 'BYPASS' : live ? ro.text : u.key === 'rev' ? FX.revTypes[Math.round(params[P.revtype] * 6)] : fxText('dlytime', params[P.dlytime]) + (params[P.dlypp] > 0.5 ? ' P-P' : '');
  g.textAlign = 'right'; g.font = (live ? 17 : 14) + 'px Michroma, sans-serif'; glow(on ? (live ? 1 : 0.7) : 0.35);
  g.fillText(right, dx + dw - 16, dy + 52);
  g.restore();
  // preset buttons (and the delay's ping-pong switch)
  const btn = (r, label, lit) => {
    g.fillStyle = lit ? `rgba(${ink},0.28)` : '#26262a'; roundRect(r[0], r[1], r[2], r[3], 5); g.fill();
    g.strokeStyle = lit ? `rgba(${ink},0.9)` : '#48484c'; g.lineWidth = 1.2; g.stroke();
    g.fillStyle = '#dedede'; g.font = '15px Michroma, sans-serif'; g.textAlign = 'center'; g.fillText(label, r[0] + r[2] / 2, r[1] + r[3] / 2 + 6);
  };
  btn(q.prev, '<', false); btn(q.next, '>', false);
  g.fillStyle = '#7a7a7e'; g.font = '11px Michroma, sans-serif'; g.textAlign = 'left'; g.fillText('PRESET', x + 232, y + 261);
  if (u.extra) btn(q.extra, u.extra[1], params[P[u.extra[0]]] > 0.5);
  u.knobs.forEach(([name, label], i) => {
    const [kx, ky] = q.knob(i);
    drawKnob({ pos: [kx, ky], r: q.r }, params[P[name]]);
    g.fillStyle = '#b8b8bc'; g.font = '13px Michroma, sans-serif'; g.textAlign = 'center'; g.fillText(label, kx, ky + 66);
  });
}
function rackHit(x, y) {
  const inR = (r) => x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3];
  for (const u of UNITS) {
    const q = geo(u);
    for (let i = 0; i < u.knobs.length; i++) { const [kx, ky] = q.knob(i); if (Math.hypot(x - kx, y - ky) < q.r * 1.3) return { kind: 'knob', name: u.knobs[i][0], label: u.knobs[i][1], u }; }
    if (Math.abs(x - q.onBtn[0]) < 40 && Math.abs(y - q.onBtn[1]) < 40) return { kind: 'button', name: u.on, u };
    if (u.extra && inR(q.extra)) return { kind: 'button', name: u.extra[0], u };
    if (inR(q.prev)) return { kind: 'fxstep', d: -1, u };
    if (inR(q.next)) return { kind: 'fxstep', d: 1, u };
    if (inR(q.display)) return { kind: 'fxlist', u };
  }
  return null;
}
function setFx(h, v) {
  if (h.name === 'revtype') v = Math.round(Math.max(0, Math.min(1, v)) * 6) / 6;   // a stepped switch
  setParam(h.name, v);
  readout[h.u.key] = { until: performance.now() + 1500, text: h.label + ' ' + fxText(h.name, params[P[h.name]]) };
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
  const [x, y] = toPanel(e), h = page === 'rack' ? rackHit(x, y) : hit(x, y);
  if (!h) return;
  e.preventDefault(); canvas.setPointerCapture(e.pointerId);
  if (h.u) {   // the rack
    if (h.kind === 'knob') drags.set(e.pointerId, { ...h, y0: y, v0: params[P[h.name]] });
    else if (h.kind === 'button') setParam(h.name, params[P[h.name]] > 0.5 ? 0 : 1);
    else if (h.kind === 'fxstep') applyFx(h.u, fxPreset[h.u.key] + h.d);
    else if (h.kind === 'fxlist') openFxMenu(h.u);
  } else if (h.kind === 'button') {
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
  else if (d.u) setFx(d, d.v0 + (d.y0 - y) / 180);
  else setParam(d.name, d.v0 + (d.y0 - y) / 180);
  draw();
});
const endDrag = (e) => drags.delete(e.pointerId);
canvas.addEventListener('pointerup', endDrag); canvas.addEventListener('pointercancel', endDrag);
canvas.addEventListener('dblclick', (e) => {   // double-tap a knob or slider: back to its preset value
  const [x, y] = toPanel(e);
  if (page === 'rack') { const h = rackHit(x, y); if (h && h.kind === 'knob') { setFx(h, h.u.presets[fxPreset[h.u.key]].params[h.name]); draw(); } return; }
  const h = hit(x, y);
  if (h && (h.kind === 'knob' || h.kind === 'slider')) { setParam(h.name, PRESETS[presetIndex].params[h.name]); draw(); }
});

// ---------- presets ----------
function showPreset() {
  const p = PRESETS[presetIndex];
  $('lcd').innerHTML = randomSound ? '--- RANDOM SOUND<small>tap RANDOM again for another</small>'
    : `${String(presetIndex + 1).padStart(3, '0')} ${p.name.toUpperCase()}<small>${p.category}</small>`;
}
$('rnd').onclick = randomize;
$('fx').onclick = () => { page = page === 'rack' ? 'panel' : 'rack'; $('fx').textContent = page === 'rack' ? 'PANEL' : 'FX'; $('fx').classList.toggle('on', page === 'rack'); draw(); };
function openFxMenu(u) {
  const list = document.querySelector('#menu .list'); list.innerHTML = '';
  const h = document.createElement('h3'); h.textContent = u.title + ' PRESETS'; list.appendChild(h);
  u.presets.forEach((p, i) => {
    const d = document.createElement('div'); d.className = 'item' + (i === fxPreset[u.key] ? ' cur' : '');
    d.textContent = `${String(i + 1).padStart(2, '0')}  ${p.name}`;
    d.onclick = () => { applyFx(u, i); $('menu').classList.remove('on'); };
    list.appendChild(d);
  });
  $('menu').classList.add('on');
}
$('prev').onclick = () => loadPreset(presetIndex - 1);
$('next').onclick = () => loadPreset(presetIndex + 1);
$('lcd').onclick = () => {
  const list = document.querySelector('#menu .list'); list.innerHTML = '';
  let cat = '';
  PRESETS.forEach((p, i) => {
    if (p.category !== cat) { cat = p.category; const h = document.createElement('h3'); h.textContent = cat.toUpperCase(); list.appendChild(h); }
    const d = document.createElement('div'); d.className = 'item' + (i === presetIndex && !randomSound ? ' cur' : '');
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
window.T2K = { setParam, loadPreset, randomize, applyFx: (k, i) => applyFx(UNITS.find(u => u.key === k), i), noteOn, noteOff,
  params: () => params, preset: () => presetIndex, meter: () => meter, page: () => page };
})();
