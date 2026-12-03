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
  node.port.onmessage = (e) => {
    const m = e.data;
    if (m.midi) midiOut(m.midi);                       // the sequencer's notes and clock
    if (m.rec) applyRec(m.rec, m.cursor);              // steps it recorded
    if (m.level !== undefined) { meter = m; if (m.seq) seqLive = m.seq; }
  };
  node.port.postMessage({ wasm: await fetch('t2k.wasm').then(r => r.arrayBuffer()) });
  node.port.postMessage({ params });
  syncEngine();
  if (ctx.state !== 'running') await ctx.resume();
}
// fromMidi: moved by an incoming CC, so it isn't echoed back out
const setParam = (name, v, fromMidi) => {
  const i = P[name]; params[i] = Math.max(0, Math.min(1, v)); send({ param: [i, params[i]] }); save();
  if (!fromMidi) ccOut(name, params[i]);
};
// a synth preset sets the synth only: the effects rack stays as it is
function loadPreset(i, fromMidi) {
  presetIndex = (i + PRESETS.length) % PRESETS.length; randomSound = false;
  ORDER.forEach((k, j) => { params[j] = PRESETS[presetIndex].params[k]; });
  send({ params }); save(); showPreset(); draw();
  if (!fromMidi && midiCfg.out && midiCfg.ccOut) midiOut([0xC0 | outCh(), presetIndex & 127]);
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
  ORDER.forEach(k => ccOut(k, params[P[k]]));
}
// notes played here (pedals, computer keyboard) also go to MIDI OUT, unless they only transpose the sequencer
const noteOn = (n, v = 100) => { send({ on: [n, v] }); if (!(seq.key && seqLive.playing && !seq.rec)) midiOut([0x90 | outCh(), n, v]); };
const noteOff = (n) => { send({ off: n }); midiOut([0x80 | outCh(), n, 0]); };

// ---------- the panel ----------
const canvas = $('panel'), g = canvas.getContext('2d');
const W = layout.width, H = layout.height;
let scale = 1;
// Upright phone: each page is cut in two where no control sits and the halves are stacked, so the
// controls stay as big as they are sideways. (Panel: between ATTACK and SUSTAIN; the rack and the
// sequencer down the middle; the MIDI page between the settings and the CC map.)
let portrait = false;
const SPLIT = { panel: 680, rack: 750, seq: 750, midi: 690 };
const split = () => SPLIT[page] || 750;
const viewW = () => portrait ? Math.max(split(), W - split()) : W;   // the canvas, in panel units
const viewH = () => portrait ? H * 2 : H;
function fit() {
  const w = document.documentElement.clientWidth;
  portrait = window.innerHeight > window.innerWidth;
  document.body.classList.toggle('portrait', portrait);
  // keep room for the pedals: the panel takes at most ~58% of the height (60% upright)
  const maxH = window.innerHeight * (portrait ? 0.6 : 0.58);
  const VW = viewW(), VH = viewH();
  const cssW = Math.min(w, maxH * VW / VH);
  canvas.style.width = cssW + 'px'; canvas.style.height = cssW * VH / VW + 'px'; canvas.style.margin = '0 auto';
  const dpr = Math.min(devicePixelRatio || 1, 2);
  canvas.width = Math.round(cssW * dpr); canvas.height = Math.round(cssW * VH / VW * dpr);
  scale = canvas.width / VW;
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
  if (!portrait) { g.setTransform(scale, 0, 0, scale, 0, 0); drawScene(); return; }
  const s = split();
  g.setTransform(1, 0, 0, 1, 0, 0); g.fillStyle = '#0d0d0e'; g.fillRect(0, 0, canvas.width, canvas.height);
  g.save(); g.setTransform(scale, 0, 0, scale, 0, 0); g.beginPath(); g.rect(0, 0, s, H); g.clip(); drawScene(); g.restore();
  g.save(); g.setTransform(scale, 0, 0, scale, -s * scale, H * scale); g.beginPath(); g.rect(s, 0, W - s, H); g.clip(); drawScene(); g.restore();
}
function drawScene() {
  if (page === 'rack') { drawRack(); return; }
  if (page === 'seq') { drawSeq(); return; }
  if (page === 'midi') { drawMidi(); return; }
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

// ---------- MIDI settings (MIDI page) ----------
const MIDI_STORE = 't2k-midi';
const VEL = [0, 0.25, 0.5, 0.75, 1], VEL_NAMES = ['OFF', 'LIGHT', 'MEDIUM', 'STRONG', 'FULL'];
const midiCfg = Object.assign({ inCh: 0, progIn: true, bend: 2, vel: 1, out: false, outCh: 1, thru: false, ccOut: false, clockOut: false },
  (() => { try { return JSON.parse(localStorage.getItem(MIDI_STORE)) || {}; } catch (e) { return {}; } })());
const saveMidi = () => { try { localStorage.setItem(MIDI_STORE, JSON.stringify(midiCfg)); } catch (e) {} };
const CC = presetFile.cc, PNAMES = presetFile.names, PSTEPS = presetFile.steps;
const CC_TO = {}; for (const [k, c] of Object.entries(CC)) CC_TO[c] = k;
let midiOutFlash = 0, midiStatusText = 'No MIDI devices';
let webMidiOut = [];

// ---------- sequencer state (SEQ page) ----------
const SEQ_STORE = 't2k-seq';
const FACTORY = presetFile.patterns;
const copyPat = (p) => JSON.parse(JSON.stringify(p));
const seq = { patterns: FACTORY.map(copyPat), cur: 0, tempo: 120, sync: 0, key: false, rec: false, view: 0 };
try {
  const s = JSON.parse(localStorage.getItem(SEQ_STORE));
  if (s && Array.isArray(s.patterns) && s.patterns.length === 16) Object.assign(seq, { patterns: s.patterns, cur: s.cur || 0, tempo: s.tempo || 120, sync: s.sync || 0, key: !!s.key });
} catch (e) {}
const saveSeq = () => { try { localStorage.setItem(SEQ_STORE, JSON.stringify({ patterns: seq.patterns, cur: seq.cur, tempo: seq.tempo, sync: seq.sync, key: seq.key })); } catch (e) {} };
let seqLive = { playing: 0, step: -1, cursor: 0, transpose: 0 };
let seqMsg = { text: '', until: 0 };
const pat = () => seq.patterns[seq.cur];
const sendPattern = () => send({ pattern: pat() });
const sendSeqOpts = () => send({ seqOpts: { sync: seq.sync, key: seq.key, clock: midiCfg.out && midiCfg.clockOut, notes: midiCfg.out, channel: midiCfg.outCh - 1, rec: seq.rec } });
function syncEngine() { sendPattern(); send({ tempo: seq.tempo }); sendSeqOpts(); send({ velSens: VEL[midiCfg.vel] }); }
const seqEdited = () => { saveSeq(); sendPattern(); draw(); };
const flash = (t) => { seqMsg = { text: t, until: performance.now() + 2500 }; draw(); };
const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const noteName = (n) => NOTE_NAMES[n % 12] + (Math.floor(n / 12) - 1);
const RES_NAMES = ['1/16', '1/8', '1/16T', '1/8T'], SYNC_NAMES = ['INT CLOCK', 'MIDI CLOCK'];
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// ---------- MIDI out: Web MIDI outputs, and the Android app's USB / Bluetooth devices ----------
function midiOut(bytes) {
  if (!midiCfg.out || !bytes.length) return;
  midiOutFlash = 1;
  for (const o of webMidiOut) try { o.send(bytes); } catch (e) {}
  if (window.T2KAndroid && T2KAndroid.send) T2KAndroid.send(bytes.join(','));
}
const outCh = () => midiCfg.outCh - 1;
// a knob moved on screen sends its CC (KNOBS SEND CC on the MIDI page)
function ccOut(name, v) { if (midiCfg.out && midiCfg.ccOut && CC[name] != null) midiOut([0xB0 | outCh(), CC[name], Math.round(v * 127)]); }

// ---------- MIDI in ----------
function midiIn(st, d1 = 0, d2 = 0) {
  if (st >= 0xF8) {      // real time: clock, start, continue, stop
    if (st === 0xFA || st === 0xFB || st === 0xFC) midiFlash = 1;
    if (seq.sync === 1 && st >= 0xF8 && st <= 0xFC) send({ rt: st });
    return;
  }
  if (st === 0xF2) { if (seq.sync === 1) send({ spp: d1 | (d2 << 7) }); return; }
  if (st >= 0xF0) return;
  const type = st & 0xF0, ch = st & 15;
  if (midiCfg.inCh && ch !== midiCfg.inCh - 1) return;
  midiFlash = 1;
  if (midiCfg.thru) midiOut(type === 0xC0 || type === 0xD0 ? [st, d1] : [st, d1, d2]);
  if (type === 0x90 && d2 > 0) { send({ on: [d1, d2] }); lit.add(d1); drawPedals(); }
  else if (type === 0x80 || type === 0x90) { send({ off: d1 }); lit.delete(d1); drawPedals(); }
  else if (type === 0xE0) send({ bend: (((d2 << 7) | d1) - 8192) / 8192 * midiCfg.bend });
  else if (type === 0xD0) send({ pressure: d1 / 127 });
  else if (type === 0xC0) { if (midiCfg.progIn) loadPreset(d1 % PRESETS.length, true); }
  else if (type === 0xB0) {
    if (d1 === 1) send({ mod: d2 / 127 });
    else if (d1 === 64) send({ sustain: d2 >= 64 ? 1 : 0 });
    else if (d1 === 120 || d1 === 123) { send({ panic: true }); lit.clear(); drawPedals(); }
    else if (d1 === 121) send({ resetCtl: true });
    else if (CC_TO[d1]) {
      const k = CC_TO[d1], steps = PSTEPS[k];
      let v = d2 / 127;
      if (steps === 2) v = d2 >= 64 ? 1 : 0; else if (steps > 2) v = Math.round(v * (steps - 1)) / (steps - 1);
      setParam(k, v, true);
    }
  }
}
window.T2K_midi = midiIn;                                    // called by the Android app
window.T2K_midiStatus = (s) => { midiStatusText = s; $('midi').textContent = s.length > 26 ? s.slice(0, 25) + '…' : s; };
if (navigator.requestMIDIAccess) {
  navigator.requestMIDIAccess().then((acc) => {
    const hook = () => {
      const ins = [...acc.inputs.values()], outs = [...acc.outputs.values()];
      ins.forEach(inp => { inp.onmidimessage = (m) => midiIn(m.data[0], m.data[1], m.data[2]); });
      webMidiOut = outs;
      window.T2K_midiStatus(ins.length || outs.length ? `IN: ${ins.map(i => i.name).join(', ') || '—'} · OUT: ${outs.map(o => o.name).join(', ') || '—'}` : 'No MIDI devices');
    };
    hook(); acc.onstatechange = hook;
  }).catch(() => {});
}

// ---------- the sequencer page ----------
const SQ = {
  display: [20, 14, 500, 70], prev: [20, 92, 70, 50], next: [100, 92, 70, 50], play: [190, 92, 110, 50], rec: [310, 92, 110, 50], rest: [430, 92, 90, 50],
  knobs: [['tempo', 'TEMPO', 600], ['swing', 'SWING', 710], ['gate', 'GATE', 820]], knobY: 58, knobR: 32,
  lenDown: [900, 40, 46, 46], lenUp: [1004, 40, 46, 46], res: [900, 96, 150, 46],
  key: [1070, 40, 130, 46], sync: [1070, 96, 130, 46], clear: [1220, 40, 120, 46], factory: [1220, 96, 120, 46],
  imp: [1360, 40, 120, 46], exp: [1360, 96, 120, 46],
  tabY: 152, tabH: 28, cellY: 190, cellH: 205, stripY: 401, stripH: 57, cellW: 85,
};
const cellX = (i) => 20 + i * 91.25;
const SEQ_BUTTONS = ['prev', 'next', 'play', 'rec', 'rest', 'lenDown', 'lenUp', 'res', 'key', 'sync', 'clear', 'factory', 'imp', 'exp', 'display'];
const seqView = () => {
  const pages = Math.ceil(pat().length / 16);
  const v = seqLive.playing && seqLive.step >= 0 ? Math.floor(seqLive.step / 16) : seq.view;
  return Math.min(v, pages - 1);
};
function pbtn(r, label, lit, col = [255, 179, 71], size = 14, dim = false) {
  g.fillStyle = lit ? `rgba(${col},0.3)` : dim ? '#161618' : '#232326'; roundRect(r[0], r[1], r[2], r[3], 5); g.fill();
  g.strokeStyle = lit ? `rgba(${col},0.95)` : '#47474b'; g.lineWidth = 1.2; g.stroke();
  g.fillStyle = lit ? `rgb(${col})` : dim ? '#4a4a4e' : '#dcdcdc'; g.font = `${size}px Michroma, sans-serif`;
  g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(label, r[0] + r[2] / 2, r[1] + r[3] / 2 + 1); g.textBaseline = 'alphabetic';
}
const clip = (text, w) => { let t = text; while (t.length > 3 && g.measureText(t).width > w) t = t.slice(0, -2) + '…'; return t; };
function drawSeq() {
  g.fillStyle = '#0c0c0d'; g.fillRect(0, 0, W, H);
  const p = pat(), now = performance.now(), view = seqView();
  // display
  const [dx, dy, dw, dh] = SQ.display;
  g.fillStyle = '#1a0d05'; roundRect(dx, dy, dw, dh, 4); g.fill(); g.strokeStyle = '#000'; g.lineWidth = 2; g.stroke();
  g.save(); g.shadowColor = 'rgba(255,160,60,.6)'; g.shadowBlur = 8; g.fillStyle = '#ffb347'; g.textAlign = 'left';
  g.font = '22px Michroma, sans-serif'; g.fillText(clip(`P${String(seq.cur + 1).padStart(2, '0')} ${p.name.toUpperCase()}`, dw - 28), dx + 14, dy + 32);
  g.font = '12px Michroma, sans-serif'; g.fillStyle = '#d08a3a';
  const tr = seqLive.transpose ? ` · KEY ${seqLive.transpose > 0 ? '+' : ''}${seqLive.transpose}` : '';
  const info = now < seqMsg.until ? seqMsg.text
    : `${seq.sync === 1 ? 'MIDI CLOCK' : seq.tempo + ' BPM'} · ${p.length} STEPS · ${RES_NAMES[p.res]} · SWING ${Math.round(50 + 25 * p.swing)}%${tr}`;
  g.fillText(clip(info, dw - 28), dx + 14, dy + 56);
  g.restore();
  pbtn(SQ.prev, '<', false); pbtn(SQ.next, '>', false);
  pbtn(SQ.play, seqLive.playing ? 'STOP' : 'PLAY', !!seqLive.playing, [90, 255, 140]);
  pbtn(SQ.rec, 'REC', seq.rec, [255, 70, 60]);
  pbtn(SQ.rest, 'REST', false, undefined, 14, !(seq.rec && !seqLive.playing));
  const kv = { tempo: (seq.tempo - 40) / 200, swing: p.swing, gate: p.gate };
  for (const [name, label, x] of SQ.knobs) {
    drawKnob({ pos: [x, SQ.knobY], r: SQ.knobR }, kv[name]);
    g.fillStyle = '#b8b8bc'; g.font = '12px Michroma, sans-serif'; g.textAlign = 'center'; g.fillText(label, x, SQ.knobY + 56);
  }
  g.fillStyle = '#8a8a8e'; g.font = '11px Michroma, sans-serif'; g.textAlign = 'center'; g.fillText('LENGTH', 975, 30);
  pbtn(SQ.lenDown, '-', false, undefined, 20); pbtn(SQ.lenUp, '+', false, undefined, 20);
  g.fillStyle = '#ffb347'; g.font = '20px Michroma, sans-serif'; g.fillText(String(p.length), 975, 71);
  pbtn(SQ.res, 'STEP ' + RES_NAMES[p.res], false, undefined, 13);
  pbtn(SQ.key, 'KEY TRANSP', seq.key, undefined, 12); pbtn(SQ.sync, SYNC_NAMES[seq.sync], seq.sync === 1, [120, 200, 255], 12);
  pbtn(SQ.clear, 'CLEAR', false, undefined, 13); pbtn(SQ.factory, 'FACTORY', false, undefined, 13);
  pbtn(SQ.imp, 'IMPORT', false, undefined, 13); pbtn(SQ.exp, 'EXPORT', false, undefined, 13);
  // page tabs (16 steps each)
  const pages = Math.ceil(p.length / 16);
  for (let t = 0; t < 4; t++) pbtn([20 + t * 120, SQ.tabY, 110, SQ.tabH], `${t * 16 + 1}-${t * 16 + 16}`, t === view, undefined, 11, t >= pages);
  g.fillStyle = '#6a6a6e'; g.font = '11px Michroma, sans-serif'; g.textAlign = 'left';
  if (!portrait) g.fillText('TAP A STEP: ON / OFF  ·  DRAG UP / DOWN: NOTE  ·  ACCENT / TIE UNDER EACH STEP', 515, SQ.tabY + 19);
  // the steps
  for (let i = 0; i < 16; i++) {
    const s = view * 16 + i, x = cellX(i), active = s < p.length, [note, f] = p.steps[s];
    const on = active && (f & 1), acc = f & 2, tie = f & 4;
    if (on) {
      const grd = g.createLinearGradient(0, SQ.cellY, 0, SQ.cellY + SQ.cellH);
      grd.addColorStop(0, acc ? '#ffd9a0' : '#d9a86a'); grd.addColorStop(1, acc ? '#d0803c' : '#8a5a2c');
      g.fillStyle = grd;
    } else g.fillStyle = active ? '#242427' : '#111112';
    roundRect(x, SQ.cellY, SQ.cellW, SQ.cellH, 6); g.fill(); g.strokeStyle = '#000'; g.lineWidth = 1.5; g.stroke();
    if (seqLive.playing && s === seqLive.step) {
      g.save(); g.shadowColor = 'rgba(255,255,255,0.9)'; g.shadowBlur = 14; g.strokeStyle = '#fff'; g.lineWidth = 3; roundRect(x, SQ.cellY, SQ.cellW, SQ.cellH, 6); g.stroke(); g.restore();
    } else if (seq.rec && !seqLive.playing && active && s === seqLive.cursor % p.length) {
      g.strokeStyle = '#ff463c'; g.lineWidth = 3; roundRect(x, SQ.cellY, SQ.cellW, SQ.cellH, 6); g.stroke();
    }
    g.textAlign = 'left'; g.font = '11px Michroma, sans-serif'; g.fillStyle = on ? '#4a2c10' : '#5a5a5e'; g.fillText(String(s + 1), x + 8, SQ.cellY + 18);
    g.textAlign = 'center'; g.font = '19px Michroma, sans-serif'; g.fillStyle = on ? '#1a0d05' : active ? '#4a4a4e' : '#2a2a2c';
    g.fillText(on ? noteName(note) : '–', x + SQ.cellW / 2, SQ.cellY + SQ.cellH / 2 + 8);
    if (on && tie) { g.fillStyle = '#ffb347'; g.fillRect(x + SQ.cellW - 6, SQ.cellY + SQ.cellH / 2 - 3, 18, 6); }
    pbtn([x, SQ.stripY, SQ.cellW / 2 - 2, SQ.stripH], 'ACC', active && !!acc, [255, 179, 71], 10, !active);
    pbtn([x + SQ.cellW / 2 + 2, SQ.stripY, SQ.cellW / 2 - 2, SQ.stripH], 'TIE', active && !!tie, [255, 179, 71], 10, !active);
  }
}
const inRect = (r, x, y) => x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3];
function seqHit(x, y) {
  for (const k of SEQ_BUTTONS) if (inRect(SQ[k], x, y)) return { kind: 'sbtn', name: k };
  for (const [name, , kx] of SQ.knobs) if (Math.hypot(x - kx, y - SQ.knobY) < SQ.knobR * 1.4) return { kind: 'sknob', name };
  if (y >= SQ.tabY && y <= SQ.tabY + SQ.tabH) { const t = Math.floor((x - 20) / 120); if (t >= 0 && t < 4 && x - 20 - t * 120 <= 110) return { kind: 'tab', t }; }
  const i = Math.floor((x - 20) / 91.25);
  if (i >= 0 && i < 16 && x - cellX(i) <= SQ.cellW) {
    const s = seqView() * 16 + i;
    if (s >= pat().length) return null;
    if (y >= SQ.cellY && y <= SQ.cellY + SQ.cellH) return { kind: 'cell', s };
    if (y >= SQ.stripY && y <= SQ.stripY + SQ.stripH) return { kind: x - cellX(i) < SQ.cellW / 2 ? 'acc' : 'tie', s };
  }
  return null;
}
let confirmState = { what: '', until: 0 };
const confirmed = (what, text) => {
  if (confirmState.what === what && performance.now() < confirmState.until) { confirmState.what = ''; return true; }
  confirmState = { what, until: performance.now() + 3000 }; flash(text); return false;
};
function seqButton(name) {
  const p = pat();
  switch (name) {
    case 'prev': case 'next': seq.cur = (seq.cur + (name === 'next' ? 1 : 15)) % 16; seq.view = 0; seqEdited(); break;
    case 'play':
      if (seq.sync === 1) { flash('FOLLOWING MIDI CLOCK: START IT FROM YOUR MIDI GEAR'); break; }
      send(seqLive.playing ? { stop: true } : { play: true }); seqLive.playing = seqLive.playing ? 0 : 1; break;
    case 'rec': seq.rec = !seq.rec; sendSeqOpts(); flash(seq.rec ? (seqLive.playing ? 'REC: PLAY ALONG TO RECORD' : 'REC: PLAY A PEDAL FOR EACH STEP, REST TO SKIP') : 'REC OFF'); break;
    case 'rest':
      if (!(seq.rec && !seqLive.playing)) { flash('REST: TURN ON REC WHILE STOPPED TO STEP-RECORD'); break; }
      { const c = seqLive.cursor % p.length; p.steps[c][1] = 0; seqLive.cursor = (c + 1) % p.length; send({ cursor: seqLive.cursor }); seqEdited(); }
      break;
    case 'lenDown': p.length = Math.max(1, p.length - 1); seqEdited(); break;
    case 'lenUp': p.length = Math.min(64, p.length + 1); seqEdited(); break;
    case 'res': p.res = (p.res + 1) % 4; seqEdited(); break;
    case 'key': seq.key = !seq.key; if (!seq.key) send({ transpose: 0 }); sendSeqOpts(); saveSeq(); flash(seq.key ? 'KEY TRANSPOSE: PRESS A PEDAL WHILE IT PLAYS' : 'KEY TRANSPOSE OFF'); break;
    case 'sync': setSync(seq.sync ? 0 : 1); break;
    case 'clear': if (confirmed('clear', 'TAP CLEAR AGAIN TO CLEAR THIS PATTERN')) { p.steps = p.steps.map(([n]) => [n, 0]); seqEdited(); flash('CLEARED'); } break;
    case 'factory': if (confirmed('factory', 'TAP FACTORY AGAIN TO RESTORE THIS SLOT')) { seq.patterns[seq.cur] = copyPat(FACTORY[seq.cur]); seqEdited(); flash('FACTORY PATTERN RESTORED'); } break;
    case 'imp': $('midifile').click(); break;
    case 'exp': exportMidi(); break;
    case 'display': openPatternMenu(); break;
  }
  draw();
}
function setSync(v) {
  if (seqLive.playing) { send({ stop: true }); seqLive.playing = 0; }
  seq.sync = v; sendSeqOpts(); saveSeq();
  flash(v ? 'FOLLOWING MIDI CLOCK IN' : 'INTERNAL CLOCK');
}
function setSeqKnob(name, v) {
  v = clamp(v, 0, 1);
  const p = pat();
  if (name === 'tempo') { seq.tempo = Math.round(40 + v * 200); send({ tempo: seq.tempo }); saveSeq(); flash(`TEMPO ${seq.tempo} BPM`); }
  else if (name === 'swing') { p.swing = v; seqEdited(); flash(`SWING ${Math.round(50 + 25 * v)}%`); }
  else { p.gate = v; seqEdited(); flash(`GATE ${Math.round(100 * (0.05 + 0.95 * v))}%`); }
}
function seqDown(e, x, y) {
  const h = seqHit(x, y);
  if (!h) return false;
  const p = pat();
  if (h.kind === 'sbtn') seqButton(h.name);
  else if (h.kind === 'tab') { if (h.t < Math.ceil(p.length / 16)) seq.view = h.t; }
  else if (h.kind === 'acc' || h.kind === 'tie') { p.steps[h.s][1] ^= h.kind === 'acc' ? 2 : 4; seqEdited(); }
  else if (h.kind === 'sknob') drags.set(e.pointerId, { seq: true, kind: 'sknob', name: h.name, y0: y, v0: h.name === 'tempo' ? (seq.tempo - 40) / 200 : p[h.name] });
  else if (h.kind === 'cell') drags.set(e.pointerId, { seq: true, kind: 'cell', s: h.s, y0: y, n0: p.steps[h.s][0], moved: false });
  draw();
  return true;
}
function seqMove(d, x, y) {
  if (d.kind === 'sknob') setSeqKnob(d.name, d.v0 + (d.y0 - y) / 180);
  else if (d.kind === 'cell') {
    const semis = Math.round((d.y0 - y) / 12);
    if (semis === 0 && !d.moved) return;
    d.moved = true;
    const st = pat().steps[d.s];
    st[0] = clamp(d.n0 + semis, 12, 96); st[1] |= 1;
    seqEdited(); flash(`STEP ${d.s + 1}: ${noteName(st[0])}`);
  }
}
function seqUp(d) {
  if (d.kind !== 'cell' || d.moved) return;
  const st = pat().steps[d.s];
  st[1] = st[1] & 1 ? 0 : (st[1] | 1);
  seqLive.cursor = d.s; send({ cursor: d.s });
  seqEdited();
}
function applyRec(a, cursor) {
  const p = pat();
  for (let i = 0; i < a.length; i += 3) p.steps[a[i]] = [a[i + 1], a[i + 2]];
  if (cursor != null) seqLive.cursor = cursor;
  saveSeq(); draw();
}
function openPatternMenu() {
  const list = document.querySelector('#menu .list'); list.innerHTML = '';
  const h = document.createElement('h3'); h.textContent = 'SEQUENCER PATTERNS'; list.appendChild(h);
  seq.patterns.forEach((p, i) => {
    const d = document.createElement('div'); d.className = 'item' + (i === seq.cur ? ' cur' : '');
    d.textContent = `P${String(i + 1).padStart(2, '0')}  ${p.name}  ·  ${p.length} steps`;
    d.onclick = () => { seq.cur = i; seq.view = 0; seqEdited(); $('menu').classList.remove('on'); };
    list.appendChild(d);
  });
  $('menu').classList.add('on');
}

// ---------- MIDI files: the engine's own reader / writer (t2k.wasm), on this thread ----------
let fileWasm = null;
async function fileEngine() {
  if (!fileWasm) fileWasm = (await WebAssembly.instantiate(await fetch('t2k.wasm').then(r => r.arrayBuffer()), {})).instance.exports;
  return fileWasm;
}
async function importMidi(buf, name) {
  const e = await fileEngine(), bytes = new Uint8Array(buf);
  if (bytes.length > e.fileBufferSize()) { flash('THAT FILE IS TOO BIG'); return; }
  new Uint8Array(e.memory.buffer, e.fileBuffer(), bytes.length).set(bytes);
  const p = pat(), r = e.fileImport(bytes.length, p.res);
  if (r < 0) { flash(r === -2 ? 'SMPTE-TIMED MIDI FILES AREN\'T SUPPORTED' : r === -3 ? 'NO NOTES IN THAT FILE' : 'THAT ISN\'T A MIDI FILE'); return; }
  const steps = [];
  for (let i = 0; i < 64; i++) { const v = e.filePatStep(i); steps.push([v & 255, v >> 8]); }
  seq.patterns[seq.cur] = { name: name.replace(/\.(mid|midi|smf|kar)$/i, '').slice(0, 24) || 'Imported', length: e.filePatLength(), res: p.res, swing: 0, gate: p.gate, steps };
  if (seq.sync === 0) { seq.tempo = Math.round(clamp(e.fileBpm(), 40, 240)); send({ tempo: seq.tempo }); }
  seq.view = 0; seqEdited();
  flash(`IMPORTED ${r} NOTES · ${e.filePatLength()} STEPS · ${seq.tempo} BPM`);
}
async function exportMidi() {
  const e = await fileEngine(), p = pat();
  e.fileSetPattern(p.length, p.res, p.swing, p.gate);
  p.steps.forEach(([n, f], i) => e.fileSetStep(i, n, f));
  const ascii = p.name.replace(/[^\x20-\x7e]/g, '').slice(0, 100);
  const nm = new Uint8Array(e.memory.buffer, e.fileNameBuffer(), 128); nm.fill(0);
  for (let i = 0; i < ascii.length; i++) nm[i] = ascii.charCodeAt(i);
  const n = e.fileExport(seq.tempo, midiCfg.outCh - 1);
  if (n <= 0) { flash('EXPORT FAILED'); return; }
  const bytes = new Uint8Array(e.memory.buffer, e.fileBuffer(), n).slice();
  const file = `Taurus2000 ${ascii.replace(/[\\/:*?"<>|]/g, '').trim() || 'pattern'}.mid`;
  if (window.T2KAndroid && T2KAndroid.saveFile) {
    let bin = ''; bytes.forEach(b => { bin += String.fromCharCode(b); });
    T2KAndroid.saveFile(file, btoa(bin)); flash('CHOOSE WHERE TO SAVE IT');
  } else {
    const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([bytes], { type: 'audio/midi' })); a.download = file;
    document.body.appendChild(a); a.click(); a.remove(); flash('SAVED ' + file.toUpperCase());
  }
  window.T2K_lastExport = bytes;
}
window.T2K_saved = (ok, name) => flash(ok ? 'SAVED ' + String(name).toUpperCase() : 'NOT SAVED');
$('midifile').onchange = async (ev) => {
  const f = ev.target.files && ev.target.files[0];
  if (f) await importMidi(await f.arrayBuffer(), f.name);
  ev.target.value = '';
};

// ---------- the MIDI page ----------
const onoff = (b) => b ? 'ON' : 'OFF';
const MROWS = [
  ['MIDI IN CHANNEL', () => midiCfg.inCh ? String(midiCfg.inCh) : 'OMNI', (d) => { midiCfg.inCh = (midiCfg.inCh + d + 17) % 17; }],
  ['PROGRAM CHANGE IN', () => onoff(midiCfg.progIn), () => { midiCfg.progIn = !midiCfg.progIn; }],
  ['PITCH BEND RANGE', () => '± ' + midiCfg.bend, (d) => { midiCfg.bend = clamp(midiCfg.bend + d, 1, 12); }],
  ['VELOCITY', () => VEL_NAMES[midiCfg.vel], (d) => { midiCfg.vel = clamp(midiCfg.vel + d, 0, 4); send({ velSens: VEL[midiCfg.vel] }); }],
  ['MIDI OUT', () => onoff(midiCfg.out), () => { midiCfg.out = !midiCfg.out; sendSeqOpts(); }],
  ['OUT CHANNEL', () => String(midiCfg.outCh), (d) => { midiCfg.outCh = (midiCfg.outCh - 1 + d + 16) % 16 + 1; sendSeqOpts(); }],
  ['MIDI THRU', () => onoff(midiCfg.thru), () => { midiCfg.thru = !midiCfg.thru; }],
  ['KNOBS SEND CC', () => onoff(midiCfg.ccOut), () => { midiCfg.ccOut = !midiCfg.ccOut; }],
  ['SEND CLOCK', () => onoff(midiCfg.clockOut), () => { midiCfg.clockOut = !midiCfg.clockOut; sendSeqOpts(); }],
  ['SEQUENCER SYNC', () => SYNC_NAMES[seq.sync], () => setSync(seq.sync ? 0 : 1)],
];
const mrow = (i) => { const y = 20 + i * 40; return { prev: [380, y, 50, 34], val: [436, y, 170, 34], next: [612, y, 50, 34], y }; };
const PANIC = [36, 428, 150, 38];
const CC_LIST = (() => {
  const a = Object.keys(CC).map(k => [CC[k], PNAMES[k]]);
  a.push([1, 'Mod wheel: filter'], [64, 'Sustain pedal'], [120, 'All sound off'], [121, 'Reset controllers'], [123, 'All notes off']);
  a.sort((p, q) => p[0] - q[0]);
  return a.concat([['PB', 'Pitch bend'], ['AT', 'Aftertouch: filter'], ['PC', 'Program change: preset']]);
})();
function drawMidi() {
  g.fillStyle = '#0c0c0d'; g.fillRect(0, 0, W, H);
  MROWS.forEach(([label, val], i) => {
    const r = mrow(i);
    g.fillStyle = '#c8c8cc'; g.font = '15px Michroma, sans-serif'; g.textAlign = 'left'; g.textBaseline = 'middle';
    g.fillText(label, 36, r.y + 18); g.textBaseline = 'alphabetic';
    pbtn(r.prev, '<', false); pbtn(r.next, '>', false);
    const v = val(), lit = v !== 'OFF';
    g.fillStyle = '#1a0d05'; roundRect(r.val[0], r.val[1], r.val[2], r.val[3], 4); g.fill(); g.strokeStyle = '#000'; g.lineWidth = 1.5; g.stroke();
    g.fillStyle = lit ? '#ffb347' : '#7a5a3a'; g.font = '15px Michroma, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    g.fillText(v, r.val[0] + r.val[2] / 2, r.val[1] + r.val[3] / 2 + 1); g.textBaseline = 'alphabetic';
  });
  pbtn(PANIC, 'ALL NOTES OFF', false, undefined, 12);
  drawLed([222, 447], Math.min(1, midiFlash), [255, 60, 40]); drawLed([290, 447], Math.min(1, midiOutFlash), [90, 255, 140]);
  g.fillStyle = '#8a8a8e'; g.font = '11px Michroma, sans-serif'; g.textAlign = 'left'; g.fillText('IN', 234, 451); g.fillText('OUT', 302, 451);
  g.fillText(clip(midiStatusText, 300), 350, 451);
  // the CC map
  g.fillStyle = '#141416'; roundRect(700, 14, 780, 452, 6); g.fill(); g.strokeStyle = '#2c2c30'; g.lineWidth = 1.2; g.stroke();
  g.fillStyle = '#ffb347'; g.font = '15px Michroma, sans-serif'; g.textAlign = 'left'; g.fillText('CC MAP  ·  IN, AND OUT WITH KNOBS SEND CC', 722, 44);
  CC_LIST.forEach(([cc, name], i) => {
    const c = Math.floor(i / 14), r = i % 14, x = 722 + c * 255, y = 76 + r * 27.5;
    g.fillStyle = '#ffb347'; g.font = '11px Michroma, sans-serif'; g.fillText(String(cc), x, y);
    g.fillStyle = '#b8b8bc'; g.fillText(clip(name.toUpperCase(), 205), x + 38, y);
  });
}
function midiDown(e, x, y) {
  if (inRect(PANIC, x, y)) { send({ panic: true }); lit.clear(); drawPedals(); midiOut([0xB0 | outCh(), 123, 0]); draw(); return true; }
  for (let i = 0; i < MROWS.length; i++) {
    const r = mrow(i), act = MROWS[i][2];
    if (inRect(r.prev, x, y)) { act(-1); saveMidi(); draw(); return true; }
    if (inRect(r.next, x, y) || inRect(r.val, x, y)) { act(1); saveMidi(); draw(); return true; }
  }
  return false;
}

function animate() {
  midiFlash *= 0.85; midiOutFlash *= 0.85;
  draw();
  requestAnimationFrame(animate);
}

// A held finger is a long-press: no context menu (and so no buzz from it) anywhere on the page.
window.addEventListener('contextmenu', (e) => e.preventDefault());

// ---------- touching the panel ----------
// screen -> panel units. Upright, the lower half is the panel's right-hand part; a drag keeps the
// half it started in, so a knob turned past the middle doesn't jump.
const pointerHalf = new Map();
const toPanel = (e, half) => {
  const r = canvas.getBoundingClientRect();
  const x = (e.clientX - r.left) / r.width * viewW(), y = (e.clientY - r.top) / r.height * viewH();
  if (!portrait) return [x, y];
  const s = split();
  if (half == null) half = y < H ? 0 : 1;
  if (half === 0) return [x <= s ? x : -9999, y];
  return [x + s, y - H];
};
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
  if (portrait) { const r = canvas.getBoundingClientRect(); pointerHalf.set(e.pointerId, (e.clientY - r.top) / r.height * viewH() < H ? 0 : 1); }
  if (page === 'seq' || page === 'midi') {
    const [x, y] = toPanel(e);
    if ((page === 'seq' ? seqDown : midiDown)(e, x, y)) { e.preventDefault(); canvas.setPointerCapture(e.pointerId); }
    return;
  }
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
  const [x, y] = toPanel(e, pointerHalf.get(e.pointerId));
  if (d.seq) { seqMove(d, x, y); return; }
  if (d.kind === 'slider') setParam(d.name, (d.s.bottom - y) / (d.s.bottom - d.s.top));
  else if (d.u) setFx(d, d.v0 + (d.y0 - y) / 180);
  else setParam(d.name, d.v0 + (d.y0 - y) / 180);
  draw();
});
const endDrag = (e) => { const d = drags.get(e.pointerId); drags.delete(e.pointerId); pointerHalf.delete(e.pointerId); if (d && d.seq && e.type === 'pointerup') seqUp(d); };
canvas.addEventListener('pointerup', endDrag); canvas.addEventListener('pointercancel', endDrag);
canvas.addEventListener('dblclick', (e) => {   // double-tap a knob or slider: back to its preset value
  const [x, y] = toPanel(e);
  if (page === 'seq' || page === 'midi') return;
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
// the page buttons: FX (effects rack), SEQ (sequencer), MIDI; tap the lit one to go back to the panel
const TABS = [['fx', 'rack'], ['seqb', 'seq'], ['midib', 'midi']];
function setPage(pg) { page = page === pg ? 'panel' : pg; for (const [id, q] of TABS) $(id).classList.toggle('on', page === q); if (portrait) fit(); else draw(); }
for (const [id, q] of TABS) $(id).onclick = () => setPage(q);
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
    else { grd.addColorStop(0, on ? '#e4e4e4' : '#ffffff'); grd.addColorStop(0.85, on ? '#cdcdcd' : '#ececec'); grd.addColorStop(1, on ? '#9a9a9a' : '#b8b8b8'); }   // white naturals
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
addEventListener('keydown', (e) => { if (e.code === 'Space') { e.preventDefault(); if (!e.repeat) seqButton('play'); return; } if (e.repeat) return; const i = KEYS.indexOf(e.key.toLowerCase()); if (i >= 0) { lit.add(BASE_NOTE + i); noteOn(BASE_NOTE + i); drawPedals(); } });
addEventListener('keyup', (e) => { const i = KEYS.indexOf(e.key.toLowerCase()); if (i >= 0) { lit.delete(BASE_NOTE + i); noteOff(BASE_NOTE + i); drawPedals(); } });

// ---------- start ----------
showPreset();
addEventListener('resize', fit);
fit();
requestAnimationFrame(animate);
$('go').onclick = async () => { $('start').remove(); await startAudio(); };
window.T2K = { setParam, loadPreset, randomize, midiIn, seq: () => seq, seqLive: () => seqLive, midiCfg: () => midiCfg, setPage, seqButton, importMidi, exportMidi, applyFx: (k, i) => applyFx(UNITS.find(u => u.key === k), i), noteOn, noteOff,
  params: () => params, preset: () => presetIndex, meter: () => meter, page: () => page };
})();
