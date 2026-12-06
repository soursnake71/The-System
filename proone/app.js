// Pro One: the app around the engine. The faceplate is the photograph (faceplate.jpg, 1600 x 1000); knobs,
// switches, the gate LED, keys and wheels are drawn over it at the photo's own pixel positions, so they line up at any size.
import { PARAMS, P, NP, defaults } from './params.js';
import { PRESETS, INIT, parseSeq, seqText } from './presets.js';
import { readMidi, notesToSteps, writeMidi, stepsToEvents, openMidi } from './midi.js';

const $ = s => document.querySelector(s), $$ = s => [...document.querySelectorAll(s)];
const store = {get(k, d){ try { const v = localStorage.getItem('proone-' + k); return v == null ? d : JSON.parse(v); } catch (e){ return d; } },
  set(k, v){ try { localStorage.setItem('proone-' + k, JSON.stringify(v)); } catch (e){} }};
const toast = (s, ms = 2500) => { const t = $('#toast'); t.textContent = s; t.style.display = 'block'; clearTimeout(toast.h); toast.h = setTimeout(() => t.style.display = 'none', ms); };

/* ---------------- state ---------------- */
const S = {p: defaults(), seqs: [[], []], preset: -1, name: 'Init', slot: 0, sel: -1, oct: 0, node: null, ctx: null, playing: false,
  user: store.get('user', []), ccMap: null, learn: false, learnParam: -1, rec: null};
const saved = store.get('state', null);
if (saved && saved.p && saved.p.length === NP){ S.p = Float64Array.from(saved.p); S.seqs = saved.seqs || [[], []]; S.name = saved.name || 'Init'; S.preset = saved.preset ?? -1; }
else loadPreset(0, true);
let saveT = 0;
const persist = () => { clearTimeout(saveT); saveT = setTimeout(() => store.set('state', {p: Array.from(S.p), seqs: S.seqs, name: S.name, preset: S.preset}), 400); };
const post = m => S.node && S.node.port.postMessage(m);

function setP(i, v, quiet){
  const d = PARAMS[i]; v = Math.min(d[4], Math.max(d[3], v)); if (d[5]) v = Math.round(v);
  S.p[i] = v; post({t: 'p', i, v}); refresh(i); persist();
  if (!quiet && S.learn){ S.learnParam = i; $('#learnHint').textContent = `Now move a knob on your controller for ${d[1]}`; markLearn(i); }
}
const fmt = (i, v = S.p[i]) => { const d = PARAMS[i]; if (d[7]) return d[7][v | 0]; if (d[0] === 'bpm') return v.toFixed(0); if (d[0] === 'bendRng') return v + ' st'; return (v * 10).toFixed(1); };

/* ---------------- the faceplate ---------------- */
const KNOBS = [['feAmt', 155, 128], ['obAmt', 155, 262], ['lfoAmt', 155, 393], ['aFreq', 373, 130], ['aOct', 463, 132], ['aPW', 643, 128],
  ['mixA', 787, 130], ['mixB', 873, 130], ['mixN', 963, 130], ['cut', 1070, 129, 1], ['res', 1159, 128], ['fenv', 1245, 128], ['fkbd', 1331, 128],
  ['fA', 1070, 262], ['fD', 1158, 262], ['fS', 1245, 262], ['fR', 1331, 262], ['tune', 1438, 262], ['vol', 1438, 393, 1],
  ['bFreq', 373, 262], ['bOct', 466, 262], ['bPW', 685, 262], ['glide', 897, 262], ['lfoRate', 377, 392],
  ['aA', 1070, 393], ['aD', 1155, 393], ['aS', 1243, 393], ['aR', 1330, 393]];
const SWITCHES = [['feWh', 229, 128], ['obWh', 229, 262], ['lfoWh', 229, 393], ['toAF', 287, 110], ['toAPW', 287, 185], ['toBF', 287, 260], ['toBPW', 287, 333], ['toFil', 287, 408],
  ['aSaw', 532, 131], ['aPul', 577, 131], ['sync', 708, 131], ['bSaw', 531, 262], ['bTri', 575, 262], ['bPul', 622, 262], ['bLo', 752, 262], ['bKbd', 797, 262],
  ['glAuto', 962, 262], ['lfoSaw', 447, 392], ['lfoTri', 490, 392], ['lfoSq', 533, 392], ['seq', 612, 392], ['seqRec', 675, 392], ['arp', 758, 392],
  ['retrig', 847, 392], ['repeat', 905, 392], ['drone', 962, 392]];
const face = $('#face'), tip = $('#tip'), ui = {};
face.addEventListener('contextmenu', e => e.preventDefault());
const angle = i => { const d = PARAMS[i], v = S.p[i]; if (d[5] === 4) return -60 + v * 40; return -135 + 270 * (v - d[3]) / (d[4] - d[3]); };

function dragValue(el, i, {onTip, vertical = true, sens = 1} = {}){
  let y0, x0, v0, moved = false, lastTap = 0;
  el.addEventListener('pointerdown', e => {
    e.preventDefault(); el.setPointerCapture(e.pointerId); y0 = e.clientY; x0 = e.clientX; v0 = S.p[i]; moved = false;
    if (S.learn){ setP(i, S.p[i]); }
    const now = Date.now(); if (now - lastTap < 300){ setP(i, PARAMS[i][2]); } lastTap = now;
    onTip && onTip(true);
  });
  el.addEventListener('pointermove', e => {
    if (!el.hasPointerCapture(e.pointerId)) return;
    const d = PARAMS[i], range = d[4] - d[3], scale = el.getBoundingClientRect().height / (el.offsetHeight || 1) || 1;
    const dy = (y0 - e.clientY) / scale + (e.clientX - x0) / scale * .25;
    if (Math.abs(dy) > 2) moved = true;
    let v = v0 + dy / (d[5] ? 40 : 220) * range * sens * (e.shiftKey ? .2 : 1);
    if (d[5]) v = Math.round(v);
    if (v !== S.p[i]) setP(i, v, true);
    onTip && onTip(true);
  });
  const up = () => onTip && onTip(false);
  el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up);
  el.addEventListener('wheel', e => { e.preventDefault(); const d = PARAMS[i]; setP(i, S.p[i] + (e.deltaY < 0 ? 1 : -1) * (d[5] ? 1 : (d[4] - d[3]) / 100), true); }, {passive: false});
}
const showTip = (i, x, y) => on => { if (!on){ tip.style.display = 'none'; return; } tip.style.display = 'block'; tip.style.left = x + 'px'; tip.style.top = (y - 24) + 'px'; tip.textContent = PARAMS[i][1] + '  ' + fmt(i); };
for (const [id, x, y, white] of KNOBS){
  const i = P[id], el = document.createElement('div'); el.className = 'kn' + (white ? ' white' : ''); el.style.left = x + 'px'; el.style.top = y + 'px';
  el.title = PARAMS[i][1]; el.innerHTML = '<i></i>'; face.appendChild(el); ui[i] = el;
  dragValue(el, i, {onTip: showTip(i, x, y)});
}
for (const [id, x, y] of SWITCHES){
  const i = P[id], d = PARAMS[i], el = document.createElement('div'); el.className = 'sw' + (d[5] === 3 ? ' s3' : ''); el.style.left = x + 'px'; el.style.top = y + 'px';
  el.title = d[1] + ': ' + d[7].join(' / '); el.innerHTML = '<b></b>'; face.appendChild(el); ui[i] = el;
  el.addEventListener('pointerdown', e => {
    e.preventDefault(); const r = el.getBoundingClientRect(), f = (e.clientY - r.top) / r.height;
    let v = d[5] === 3 ? (f < .36 ? 0 : f > .64 ? 2 : 1) : (f < .5 ? 0 : 1);
    if (v === S.p[i] && d[5] === 2) v = 1 - v;   // tapping the lit half flips it
    setP(i, v);
    if (id === 'seq' || id === 'seqRec' || id === 'arp') { post({t: 'panic'}); drawSeq(); }
    showTip(i, x, y)(true); setTimeout(() => showTip(i, x, y)(false), 700);
  });
}
const led = document.createElement('div'); led.className = 'led'; led.style.left = '993px'; led.style.top = '392px'; face.appendChild(led);

// keyboard: 37 keys, C to C, over the photo's keys
const KX0 = 313, KW = (1483 - 313) / 22, keyEls = {};
const BLACK = {1: -6, 3: 6, 6: -8, 8: 0, 10: 8};
{ let w = 0;
  for (let k = 0; k <= 36; k++){
    const pc = k % 12, el = document.createElement('div');
    if (pc in BLACK){ el.className = 'key b'; el.style.left = (KX0 + w * KW - 15 + BLACK[pc]) + 'px'; }
    else { el.className = 'key w'; el.style.left = (KX0 + w * KW) + 'px'; el.style.width = KW + 'px'; w++; }
    face.appendChild(el); keyEls[k] = el;
    el.addEventListener('pointerdown', e => { e.preventDefault(); el.releasePointerCapture?.(e.pointerId); keyDown(k, e); });
    el.addEventListener('pointerenter', e => { if (e.buttons && e.pointerType === 'mouse') keyDown(k, e); });
    el.addEventListener('pointerup', () => keyUp(k)); el.addEventListener('pointerleave', () => keyUp(k)); el.addEventListener('pointercancel', () => keyUp(k));
  }
}
const keyBase = () => 48 + S.oct * 12;
const downKeys = new Set();
function keyDown(k, e){
  if (downKeys.has(k)) return; downKeys.add(k); keyEls[k].classList.add('dn');
  let vel = 100; if (e && e.pressure && e.pointerType !== 'mouse') vel = Math.round(60 + 67 * Math.min(1, e.pressure * 1.5));
  noteOn(keyBase() + k, vel, 'ui');
}
function keyUp(k){ if (!downKeys.has(k)) return; downKeys.delete(k); keyEls[k].classList.remove('dn'); noteOff(keyBase() + k, 'ui'); }
const showKey = (n, on) => { const k = n - keyBase(); if (keyEls[k]) keyEls[k].classList.toggle('dn', on); };

// wheels: pitch (springs back) and mod
function wheel(x, kind){
  const el = document.createElement('div'); el.className = 'wheel'; el.style.left = x + 'px'; el.style.width = '38px'; el.innerHTML = '<i></i>'; face.appendChild(el);
  const set = (v) => { el.firstChild.style.top = ((kind === 'bend' ? (1 - (v + 1) / 2) : 1 - v) * 150) + 'px'; };
  el.addEventListener('pointerdown', e => { e.preventDefault(); el.setPointerCapture(e.pointerId); move(e); });
  const move = e => { if (!el.hasPointerCapture(e.pointerId)) return; const r = el.getBoundingClientRect(); let f = 1 - (e.clientY - r.top) / r.height; f = Math.min(1, Math.max(0, f));
    if (kind === 'bend'){ const v = f * 2 - 1; setBend(v); } else setWheel(f); };
  el.addEventListener('pointermove', move);
  const up = () => { if (kind === 'bend') setBend(0); };
  el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up);
  return set;
}
const drawBend = wheel(163, 'bend'), drawMod = wheel(244, 'mod');
function setBend(v, fromMidi){ post({t: 'bend', v}); drawBend(v); if (!fromMidi && $('#midiThru').checked){ const b14 = Math.min(16383, Math.round((v + 1) * 8192)); midiOut([0xe0 | outCh(), b14 & 127, b14 >> 7]); } }
function setWheel(v, fromMidi){ post({t: 'wheel', v}); drawMod(v); if (!fromMidi && $('#midiThru').checked) midiOut([0xb0 | outCh(), 1, Math.round(v * 127)]); }
drawBend(0); drawMod(0);
{ const o = document.createElement('div'); o.id = 'oct'; o.innerHTML = '<button>−</button><span></span><button>+</button>'; face.appendChild(o);
  const [m, s, pl] = o.children; const show = () => s.textContent = 'OCT ' + (S.oct > 0 ? '+' : '') + S.oct;
  m.onclick = () => { S.oct = Math.max(-3, S.oct - 1); show(); }; pl.onclick = () => { S.oct = Math.min(3, S.oct + 1); show(); }; show(); S.showOct = show; }

/* ---------------- layout: nothing ever scrolls ----------------
   The faceplate scales to fit; the panels get what's left: below it on tall screens, beside it on wide ones,
   under a smaller faceplate on tablets, or over it (from the menu button) when the screen is too short for both.
   A panel that is still too big for its space is shrunk to fit; the preset list pages instead of scrolling. */
function layout(){
  const m = $('#main'), W = m.clientWidth, H = m.clientHeight, fw = $('#faceWrap'), pn = $('#panel');
  let fc = [0, 0, W, W / 1.6], pane = null;
  const stackH = H - W / 1.6, sideW = W - 1.6 * H;
  if (stackH >= 220) pane = [0, W / 1.6, W, stackH];
  else if (sideW >= 420) { fc = [0, 0, 1.6 * H, H]; pane = [1.6 * H, 0, sideW, H]; }
  else if (H >= 560) { const ph = Math.max(260, H * .42), fh = Math.min(H - ph, W / 1.6); fc = [(W - fh * 1.6) / 2, 0, fh * 1.6, fh]; pane = [0, fh, W, H - fh]; }
  else { const k = Math.min(W / 1.6, H); fc = [(W - k * 1.6) / 2, (H - k) / 2, k * 1.6, k]; }
  document.body.classList.toggle('overlay', !pane);
  if (!pane) pane = [0, 0, W, H];
  Object.assign(fw.style, {left: fc[0] + 'px', top: fc[1] + 'px', width: fc[2] + 'px', height: fc[3] + 'px'});
  face.style.transform = `scale(${fc[2] / 1600})`;
  Object.assign(pn.style, {left: pane[0] + 'px', top: pane[1] + 'px', width: pane[2] + 'px', height: pane[3] + 'px'});
  refit();
}
// shrink the open panel until it fits its box (never a scrollbar)
let fitQ = 0;
function refit(){ cancelAnimationFrame(fitQ); fitQ = requestAnimationFrame(fitPane); }
function fitPane(){
  const box = $('#panes'), p = $('.pane.on'); if (!p || !box.clientWidth) return;
  const bw = box.clientWidth, bh = box.clientHeight;
  if (p.classList.contains('flex')){ p.style.transform = ''; p.style.width = ''; p.style.height = ''; pagePresets(); return; }
  const fits = k => { p.style.transform = 'none'; p.style.width = (bw / k) + 'px'; p.style.height = 'auto'; return p.scrollHeight * k <= bh + .5 && p.scrollWidth * k <= bw + .5; };
  let k = 1;
  if (!fits(1)){ let lo = .15, hi = 1; for (let it = 0; it < 8; it++){ const mid = (lo + hi) / 2; if (fits(mid)) lo = mid; else hi = mid; } k = lo; }
  p.style.width = (bw / k) + 'px'; p.style.height = (bh / k) + 'px'; p.style.transform = `scale(${k})`;
}
addEventListener('resize', layout); addEventListener('orientationchange', () => setTimeout(layout, 200));
if (window.visualViewport) visualViewport.addEventListener('resize', layout);

/* ---------------- notes ---------------- */
function noteOn(n, vel, src){
  post({t: 'on', n, vel}); showKey(n, true);
  if (src !== 'midi' && $('#midiThru').checked) midiOut([0x90 | outCh(), n, vel]);
  if (S.rec) S.rec.ev.push({t: performance.now() - S.rec.t0, d: [0x90, n, vel]});
}
function noteOff(n, src){
  post({t: 'off', n}); showKey(n, false);
  if (src !== 'midi' && $('#midiThru').checked) midiOut([0x80 | outCh(), n, 0]);
  if (S.rec) S.rec.ev.push({t: performance.now() - S.rec.t0, d: [0x80, n, 0]});
}
// computer keyboard
const KEYMAP = 'awsedftgyhujkolp;'.split('');
addEventListener('keydown', e => {
  if (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA' || e.target.tagName === 'SELECT' || e.repeat || e.metaKey || e.ctrlKey) return;
  const k = KEYMAP.indexOf(e.key.toLowerCase());
  if (k >= 0){ keyDown(k + 12, null); e.preventDefault(); }
  else if (e.key === 'z'){ S.oct = Math.max(-3, S.oct - 1); S.showOct(); } else if (e.key === 'x'){ S.oct = Math.min(3, S.oct + 1); S.showOct(); }
  else if (e.key === ' '){ e.preventDefault(); togglePlay(); }
});
addEventListener('keyup', e => { const k = KEYMAP.indexOf(e.key.toLowerCase()); if (k >= 0) keyUp(k + 12); });

/* ---------------- refreshing what's shown ---------------- */
const panelKnobs = {};
function refresh(i){
  const el = ui[i], d = PARAMS[i];
  if (el){
    if (el.classList.contains('kn')) el.firstChild.style.transform = `rotate(${angle(i)}deg)`;
    else { const b = el.firstChild, v = S.p[i]; b.style.top = (d[5] === 3 ? [3, 14, 25][v] : [3, 17][v]) + 'px'; }
  }
  for (const f of panelKnobs[i] || []) f();
  if (d[0] === 'bpm') $('#bpm').value = Math.round(S.p[i]);
  if (d[0] === 'seq' || d[0] === 'seqRec'){ if (S.p[P.seq] !== 1) S.slot = S.p[P.seq] === 0 ? 0 : 1; drawSeqButtons(); }
}
const refreshAll = () => { for (let i = 0; i < NP; i++) refresh(i); };

/* ---------------- presets ---------------- */
function loadPreset(idx, silent){
  const pr = idx < 0 ? INIT : PRESETS[idx];
  S.p = Float64Array.from(pr.v); S.preset = idx; S.name = pr.name;
  if (pr.seq) S.seqs = pr.seq.map(s => s.map(x => ({...x})));
  if (!silent){ post({t: 'all', v: Array.from(S.p)}); post({t: 'seq', seqs: S.seqs}); refreshAll(); drawSeq(); drawPresets(); persist(); }
  showName();
}
function loadUser(u){
  S.p = Float64Array.from(defaults()); u.v.forEach((v, i) => { if (i < NP) S.p[i] = v; });
  if (u.seqs) S.seqs = u.seqs; S.preset = -1; S.name = u.name;
  post({t: 'all', v: Array.from(S.p)}); post({t: 'seq', seqs: S.seqs}); refreshAll(); drawSeq(); persist(); showName();
}
function showName(){
  const n = S.preset >= 0 ? `${String(S.preset + 1).padStart(3, '0')} ${S.name}` : S.name;
  $('#pname').innerHTML = `${n.replace(/</g, '&lt;')} <small>${S.preset >= 0 ? PRESETS[S.preset].cat : 'user'}</small>`;
}
let cat = 'All', page = 0, shownItems = [];
function drawPresets(){
  const cats = ['All', 'User', ...new Set(PRESETS.map(p => p.cat))], q = $('#psearch').value.toLowerCase();
  if ($('#cats').options.length !== cats.length) $('#cats').innerHTML = cats.map(c => `<option>${c}</option>`).join('');
  $('#cats').value = cat;
  shownItems = [];
  if (cat === 'All' || cat === 'User') S.user.forEach((u, j) => { if (!q || u.name.toLowerCase().includes(q)) shownItems.push(`<div data-u="${j}" title="user">★ ${u.name.replace(/</g, '&lt;')}</div>`); });
  if (cat !== 'User') PRESETS.forEach((p, j) => { if ((cat === 'All' || p.cat === cat) && (!q || p.name.toLowerCase().includes(q))) shownItems.push(`<div data-i="${j}" class="${j === S.preset ? 'on' : ''}" title="${p.cat}">${String(j + 1).padStart(3, '0')} ${p.name}</div>`); });
  pagePresets();
}
// as many presets as fit in the list's box, one page at a time
function perPage(){ const L = $('#plist'); return [Math.max(1, Math.floor((L.clientWidth + 4) / 174)), Math.max(1, Math.floor((L.clientHeight + 4) / 34))]; }
function pagePresets(showCurrent){
  const L = $('#plist'); if (!L.clientWidth) return;
  const [cols, rows] = perPage(), n = cols * rows, pages = Math.max(1, Math.ceil(shownItems.length / n));
  if (showCurrent){ const j = shownItems.findIndex(h => h.includes(`data-i="${S.preset}"`)); if (j >= 0) page = Math.floor(j / n); }
  page = Math.min(Math.max(0, page), pages - 1);
  L.style.gridTemplateColumns = `repeat(${cols}, minmax(0, 1fr))`;
  L.innerHTML = shownItems.slice(page * n, page * n + n).join('');
  $('#pgInfo').textContent = `${page + 1} / ${pages}`;
  $$('#plist div').forEach(d => d.onclick = () => { if (d.dataset.u != null) loadUser(S.user[+d.dataset.u]); else { loadPreset(+d.dataset.i); midiOutProgram(+d.dataset.i); } });
}
$('#cats').onchange = () => { cat = $('#cats').value; page = 0; drawPresets(); };
$('#pgPrev').onclick = () => { page--; pagePresets(); };
$('#pgNext').onclick = () => { page++; pagePresets(); };
$('#plist').addEventListener('wheel', e => { e.preventDefault(); page += e.deltaY > 0 ? 1 : -1; pagePresets(); }, {passive: false});
{ let x0 = null; $('#plist').addEventListener('touchstart', e => { x0 = e.touches[0].clientX; }, {passive: true});
  $('#plist').addEventListener('touchend', e => { if (x0 == null) return; const dx = e.changedTouches[0].clientX - x0; if (Math.abs(dx) > 50){ page += dx < 0 ? 1 : -1; pagePresets(); } x0 = null; }, {passive: true}); }
$('#psearch').oninput = () => { page = 0; drawPresets(); };
$('#prev').onclick = () => loadPreset((S.preset - 1 + PRESETS.length) % PRESETS.length);
$('#next').onclick = () => loadPreset((S.preset + 1) % PRESETS.length);
$('#pname').onclick = () => { $('[data-t=presets]').click(); pagePresets(true); };
$('#pinit').onclick = () => loadPreset(-1);
$('#psave').onclick = () => {
  const name = prompt('Name for this preset', S.name.replace(/ · .*/, '') + ' (mine)'); if (!name) return;
  S.user.push({name, v: Array.from(S.p), seqs: S.seqs}); store.set('user', S.user); S.name = name; S.preset = -1; showName(); cat = 'User'; page = 0; drawPresets(); toast('Saved');
};
$('#pexport').onclick = () => saveFile(new TextEncoder().encode(JSON.stringify({format: 'pro-one', presets: S.user}, null, 1)), 'Pro One user presets.json', 'application/json');
$('#pimport').onclick = () => pickFile(async f => {
  try { const j = JSON.parse(await f.text()); const list = j.presets || j; if (!Array.isArray(list)) throw 0;
    S.user.push(...list.filter(u => u && u.name && Array.isArray(u.v))); store.set('user', S.user); cat = 'User'; drawPresets(); toast(`${list.length} presets imported`); }
  catch (e){ toast('That file is not a preset bank'); }
}, '.json');
$('#prand').onclick = () => {
  // random but playable: osc and filter settings from random presets, FX kept
  const a = PRESETS[Math.random() * PRESETS.length | 0].v, b = PRESETS[Math.random() * PRESETS.length | 0].v;
  for (let i = 0; i < P.bendRng; i++){ const d = PARAMS[i]; if (['seq', 'seqRec', 'arp'].includes(d[0])) continue; S.p[i] = Math.random() < .5 ? a[i] : b[i]; if (!d[5] && Math.random() < .3) S.p[i] = Math.min(1, Math.max(0, S.p[i] + (Math.random() - .5) * .3)); }
  S.p[P.vol] = .7; S.preset = -1; S.name = 'Random'; post({t: 'all', v: Array.from(S.p)}); refreshAll(); showName(); persist();
};

/* ---------------- small knobs for the panels ---------------- */
function mk(id, label){
  const i = P[id], el = document.createElement('div'); el.className = 'mk';
  el.innerHTML = `<div class="c"><i></i></div><em></em><span>${label || PARAMS[i][1]}</span>`;
  const draw = () => { el.querySelector('i').style.transform = `rotate(${angle(i)}deg)`; el.querySelector('em').textContent = fmt(i); };
  (panelKnobs[i] = panelKnobs[i] || []).push(draw); dragValue(el.querySelector('.c'), i); draw(); return el;
}
function sel(elId, id){
  const i = P[id], s = $('#' + elId), d = PARAMS[i];
  s.innerHTML = (d[7] || Array.from({length: d[5]}, (_, j) => String(d[3] + j))).map((c, j) => `<option value="${d[3] + j}">${c}</option>`).join('');
  s.onchange = () => setP(i, +s.value); (panelKnobs[i] = panelKnobs[i] || []).push(() => s.value = String(S.p[i]));
}
function chk(elId, id, onVal){
  const i = P[id], c = $('#' + elId); c.onchange = () => setP(i, c.checked ? onVal : 1 - onVal);
  (panelKnobs[i] = panelKnobs[i] || []).push(() => c.checked = S.p[i] === onVal);
}
function range(elId, id){ const i = P[id], r = $('#' + elId); r.oninput = () => setP(i, +r.value, true); (panelKnobs[i] = panelKnobs[i] || []).push(() => r.value = S.p[i]); }
// FX
sel('revProg', 'revProg');
[['revTime', 'Rev Time'], ['revHigh', 'High Ratio'], ['revPre', 'Delay'], ['revER', 'ER / Rev'], ['revDiff', 'Diffusion'], ['revLPF', 'LPF']].forEach(([id, l]) => $('#revK').appendChild(mk(id, l)));
chk('dlySync', 'dlySync', 1); sel('dlyDiv', 'dlyDiv'); chk('dlyPing', 'dlyPing', 0);
[['dlyTime', 'Time (free)'], ['dlyFb', 'Feedback'], ['dlyMod', 'Mod Depth'], ['dlyRate', 'Mod Rate'], ['dlyHi', 'High Cut'], ['dlyLo', 'Low Cut'], ['dlyDuck', 'Dynamic']].forEach(([id, l]) => $('#dlyK').appendChild(mk(id, l)));
// mixer strips
const meters = [];
function fader(id){
  const i = P[id], f = document.createElement('div'); f.className = 'fader'; f.innerHTML = '<i></i>';
  const draw = () => f.firstChild.style.top = ((1 - S.p[i]) * 140) + 'px'; (panelKnobs[i] = panelKnobs[i] || []).push(draw); draw();
  f.addEventListener('pointerdown', e => { f.setPointerCapture(e.pointerId); mv(e); }); const mv = e => { if (!f.hasPointerCapture(e.pointerId)) return; const r = f.getBoundingClientRect(); setP(i, 1 - (e.clientY - r.top) / r.height, true); };
  f.addEventListener('pointermove', mv); f.addEventListener('dblclick', () => setP(i, PARAMS[i][2]));
  return f;
}
function strip(title, fid, knobs, mute, mIdx){
  const s = document.createElement('div'); s.className = 'strip'; s.innerHTML = `<b>${title}</b>`;
  knobs.forEach(([id, l]) => s.appendChild(mk(id, l)));
  const fm = document.createElement('div'); fm.className = 'fm'; fm.appendChild(fader(fid));
  for (const j of mIdx){ const m = document.createElement('div'); m.className = 'meter'; m.innerHTML = '<i></i>'; fm.appendChild(m); meters[j] = m.firstChild; }
  s.appendChild(fm);
  if (mute){ const b = document.createElement('button'); b.className = 'sm'; b.textContent = 'Mute'; const i = P[mute];
    b.onclick = () => setP(i, 1 - S.p[i]); (panelKnobs[i] = panelKnobs[i] || []).push(() => b.classList.toggle('on', S.p[i] === 1)); s.appendChild(b); }
  $('#mixer').appendChild(s);
}
strip('SYNTH', 'synLvl', [['synPan', 'Pan'], ['synRev', 'Rev Send'], ['synDly', 'Delay Send']], 'synMute', [0]);
strip('2290 RET', 'dlyRet', [['dlyRev', 'To Reverb']], 'dlyMute', [2]);
strip('REV7 RET', 'revRet', [], 'revMute', [1]);
strip('MASTER', 'master', [], null, [3, 4]);
// sequencer controls and settings
sel('clock', 'clock'); sel('clkDiv', 'clkDiv'); range('swing', 'swing'); range('gateLen', 'gateLen'); sel('arpOct', 'arpOct'); sel('prio', 'prio');
{ const i = P.latch, c = $('#latch'); c.onchange = () => setP(i, c.checked ? 1 : 0); (panelKnobs[i] = panelKnobs[i] || []).push(() => c.checked = S.p[i] === 1); }
[['bendRng', 'Bend Range'], ['velAmp', 'Velocity > Amp'], ['velFil', 'Velocity > Filter'], ['drift', 'Analog Drift'], ['accAmt', 'Accent']].forEach(([id, l]) => $('#extK').appendChild(mk(id, l)));
$('#bpm').onchange = () => setP(P.bpm, +$('#bpm').value);

/* ---------------- tabs ---------------- */
$$('#tabs button[data-t]').forEach(b => b.onclick = () => { $$('#tabs button[data-t]').forEach(x => x.classList.toggle('on', x === b)); $$('.pane').forEach(p => p.classList.toggle('on', p.id === 't-' + b.dataset.t)); document.body.classList.add('open'); refit(); });
$('#menu').onclick = () => { document.body.classList.toggle('open'); refit(); };
$('#close').onclick = () => { document.body.classList.toggle('open', false); };

/* ---------------- sequencer editor ---------------- */
function drawSeqButtons(){
  $('#s1').classList.toggle('on', S.p[P.seq] === 0); $('#s2').classList.toggle('on', S.p[P.seq] === 2);
  $('#sPlay').classList.toggle('on', S.p[P.seqRec] === 1 && S.p[P.seq] !== 1); $('#sRec').classList.toggle('on', S.p[P.seqRec] === 0 && S.p[P.seq] !== 1);
}
function drawSeq(){
  drawSeqButtons();
  const s = S.seqs[S.slot] || [], g = $('#grid'); let h = '';
  for (let j = 0; j < s.length; j++){ const x = s[j], N = x.n < 0 ? '·' : seqText([{n: x.n}]);
    h += `<div data-j="${j}" class="${x.n < 0 ? 'rest' : ''} ${x.acc ? 'acc' : ''} ${x.tie ? 'tie' : ''} ${j === S.sel ? 'sel' : ''}">${j + 1}<br>${N}</div>`; }
  if (!s.length) h = '<span class="hint" style="grid-column:1/-1">Empty. Record mode + play the keys, or type below, or import a MIDI file.</span>';
  g.innerHTML = h; $$('#grid div').forEach(d => d.onclick = () => { S.sel = +d.dataset.j === S.sel ? -1 : +d.dataset.j; drawSeq(); });
  $('#seqText').value = seqText(s);
  refit();
}
const pushSeq = () => { post({t: 'seq', seqs: S.seqs}); persist(); drawSeq(); };
$('#s1').onclick = () => { setP(P.seq, 0); S.slot = 0; post({t: 'panic'}); drawSeq(); };
$('#s2').onclick = () => { setP(P.seq, 2); S.slot = 1; post({t: 'panic'}); drawSeq(); };
$('#sPlay').onclick = () => { if (S.p[P.seq] === 1) setP(P.seq, S.slot ? 2 : 0); setP(P.seqRec, 1); post({t: 'panic'}); };
$('#sRec').onclick = () => { if (S.p[P.seq] === 1) setP(P.seq, S.slot ? 2 : 0); setP(P.seqRec, 0); post({t: 'panic'}); toast('Record: play notes, Add rest for gaps'); };
$('#sRest').onclick = () => { const s = S.seqs[S.slot]; if (S.sel >= 0) s[S.sel] = {n: -1, tie: false, acc: false}; else if (s.length < 64) s.push({n: -1, tie: false, acc: false}); pushSeq(); };
$('#sTie').onclick = () => { const s = S.seqs[S.slot], j = S.sel >= 0 ? S.sel : s.length - 1; if (s[j]){ s[j].tie = !s[j].tie; pushSeq(); } };
$('#sAcc').onclick = () => { const s = S.seqs[S.slot], j = S.sel >= 0 ? S.sel : s.length - 1; if (s[j]){ s[j].acc = !s[j].acc; pushSeq(); } };
$('#sDel').onclick = () => { const s = S.seqs[S.slot]; if (S.sel >= 0){ s.splice(S.sel, 1); S.sel = Math.min(S.sel, s.length - 1); } else s.pop(); pushSeq(); };
$('#sIns').onclick = () => { const s = S.seqs[S.slot]; if (s.length >= 64) return; s.splice(S.sel >= 0 ? S.sel : s.length, 0, {n: -1, tie: false, acc: false}); pushSeq(); };
$('#sClear').onclick = () => { if (confirm('Clear this sequence?')){ S.seqs[S.slot] = []; S.sel = -1; pushSeq(); } };
$('#seqApply').onclick = () => { try { const st = parseSeq($('#seqText').value).slice(0, 64); S.seqs[S.slot] = st; pushSeq(); toast(st.length + ' steps'); } catch (e){ toast(e.message); } };
// a selected step takes the next key you play
function stepSet(n){ if (S.sel < 0) return false; const s = S.seqs[S.slot]; if (!s[S.sel]) return false; s[S.sel].n = n; S.sel = (S.sel + 1) % s.length; pushSeq(); return true; }

/* ---------------- transport ---------------- */
function togglePlay(){ S.playing = !S.playing; post({t: 'run', on: S.playing}); if (!S.playing) post({t: 'panic'}); $('#play').classList.toggle('on', S.playing); $('#play').textContent = S.playing ? '■ Stop' : '▶ Play';
  if (S.playing && !(S.p[P.seq] !== 1 && S.p[P.seqRec] === 1) && S.p[P.arp] === 1) toast('Turn a sequence (SEQ 1 / 2, Play) or the arpeggiator on');
  if ($('#clockOut').checked) midiOut([S.playing ? 0xfa : 0xfc]); }
$('#play').onclick = togglePlay;
$('#panic').onclick = () => { post({t: 'panic'}); downKeys.forEach(k => keyUp(k)); for (let c = 0; c < 16; c++) midiOut([0xb0 | c, 123, 0]); if (S.playing) togglePlay(); };
$('#rec').onclick = () => {
  if (!S.rec){ S.rec = {t0: performance.now(), ev: [], bpm: S.p[P.bpm]}; $('#rec').classList.add('on'); $('#rec').textContent = '■ Stop Rec'; toast('Recording MIDI: play'); return; }
  const r = S.rec; S.rec = null; $('#rec').classList.remove('on'); $('#rec').textContent = '● Rec';
  if (!r.ev.length){ toast('Nothing was played'); return; }
  const tpm = 480 * r.bpm / 60000, t0 = r.ev[0].t;
  const ev = r.ev.map(e => ({t: (e.t - t0) * tpm, d: e.d}));
  saveFile(writeMidi(ev, {ppq: 480, bpm: r.bpm, name: 'Pro One take'}), `Pro One take ${new Date().toISOString().slice(0, 16).replace(/[T:]/g, '-')}.mid`, 'audio/midi');
};

/* ---------------- files ---------------- */
function pickFile(then, accept){ const f = $('#file'); f.accept = accept || '*/*'; f.value = ''; f.onchange = () => f.files[0] && then(f.files[0]); f.click(); }
function saveFile(bytes, name, mime){
  if (window.AndroidProOne){ let s = ''; for (let i = 0; i < bytes.length; i += 32768) s += String.fromCharCode.apply(null, bytes.subarray(i, i + 32768));
    toast('Saved to ' + AndroidProOne.save(btoa(s), name, mime)); return; }
  const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([bytes], {type: mime})); a.download = name; document.body.appendChild(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 4000);
}
let midFile = null;
$('#midImport').onclick = () => pickFile(async f => {
  try { midFile = readMidi(await f.arrayBuffer()); }
  catch (e){ toast(e.message); return; }
  $('#midTrack').innerHTML = midFile.tracks.map((t, j) => `<option value="${j}">${j + 1}: ${(t.name || 'track').replace(/</g, '')} (${t.notes.length} notes)</option>`).join('');
  importTrack(); $('#midTrack').onchange = importTrack; $('#midBar').onchange = importTrack;
}, '.mid,.midi,audio/midi,*/*');
function importTrack(){
  if (!midFile || !midFile.tracks.length){ toast('No notes in that file'); return; }
  const tr = midFile.tracks[+$('#midTrack').value || 0];
  const st = notesToSteps(tr, midFile.ppq, {stepQ: [1, .5, .25, .125, 1 / 3, 1 / 6][S.p[P.clkDiv]], fromBar: Math.max(0, (+$('#midBar').value || 1) - 1), max: 64});
  S.seqs[S.slot] = st; setP(P.bpm, Math.round(midFile.bpm)); setP(P.clock, 1);
  if (S.p[P.seq] === 1) setP(P.seq, S.slot ? 2 : 0); setP(P.seqRec, 1);
  pushSeq(); toast(`${st.length} steps into SEQ ${S.slot + 1} at ${Math.round(midFile.bpm)} BPM`);
}
$('#midExport').onclick = () => {
  const s = S.seqs[S.slot]; if (!s.length){ toast('This sequence is empty'); return; }
  const ev = stepsToEvents(s, {ppq: 480, stepQ: [1, .5, .25, .125, 1 / 3, 1 / 6][S.p[P.clkDiv]], gate: S.p[P.gateLen], loops: Math.max(1, +$('#midLoops').value || 1)});
  saveFile(writeMidi(ev, {ppq: 480, bpm: S.p[P.bpm], name: `Pro One SEQ ${S.slot + 1}`}), `${S.name.replace(/[^\w -]+/g, '')} SEQ ${S.slot + 1}.mid`, 'audio/midi');
};

/* ---------------- MIDI ---------------- */
let M = null; const MIDI_DEFAULT = {1: 'wheel', 5: 'glide', 7: 'vol', 71: 'res', 72: 'aR', 73: 'aA', 74: 'cut', 75: 'fenv', 76: 'lfoRate', 77: 'lfoAmt', 78: 'fD', 79: 'aD', 80: 'mixA', 81: 'mixB', 82: 'mixN', 83: 'aPW', 84: 'bPW', 85: 'bFreq', 91: 'synRev', 94: 'synDly', 93: 'dlyFb'};
S.ccMap = store.get('cc', null) || {...MIDI_DEFAULT};
const outCh = () => Math.max(0, (+$('#midiCh').value || 1) - 1);
function midiOut(bytes){ const id = $('#midiOut').value; if (M && id) try { M.send(id, bytes); } catch (e){} }
function midiOutProgram(i){ if ($('#midiThru').checked) midiOut([0xc0 | outCh(), i & 127]); }
function drawCC(){
  $('#ccTable').innerHTML = Object.entries(S.ccMap).sort((a, b) => a[0] - b[0]).map(([cc, id]) => `<div><b>CC ${cc}</b> ${id === 'wheel' ? 'Mod wheel' : PARAMS[P[id]][1]}</div>`).join(''); refit();
}
function markLearn(i){ document.querySelectorAll('.learn').forEach(x => x.classList.remove('learn')); if (i >= 0 && ui[i]) ui[i].classList.add('learn'); }
$('#learn').onclick = () => { S.learn = !S.learn; S.learnParam = -1; $('#learn').classList.toggle('on', S.learn); $('#learnHint').textContent = S.learn ? 'Move a control on screen' : ''; markLearn(-1); };
$('#learnReset').onclick = () => { S.ccMap = {...MIDI_DEFAULT}; store.set('cc', S.ccMap); drawCC(); };
const clk = {last: 0, iv: [], ticks: 0, running: false};
let sustain = false; const sustained = new Set(), heldMidi = new Set();
let bankMsb = 0;
function onMidi(b){
  const st = b[0];
  if (st >= 0xf8){ // realtime
    if (!$('#clockIn').checked) return;
    if (st === 0xf8){ const now = performance.now(); if (clk.last){ clk.iv.push(now - clk.last); if (clk.iv.length > 24) clk.iv.shift(); } clk.last = now;
      clk.ticks++; if (clk.iv.length >= 6 && clk.ticks % 6 === 0){ const avg = clk.iv.reduce((a, c) => a + c) / clk.iv.length, bpm = 60000 / (avg * 24);
        if (Math.abs(bpm - S.p[P.bpm]) > .3) { S.p[P.bpm] = Math.round(bpm * 10) / 10; $('#bpm').value = Math.round(bpm); post({t: 'tempo', bpm}); } }
      if (clk.running && clk.ticks % 24 === 0) post({t: 'nudge', ppq: clk.ticks / 24});
      $('#clkDot').classList.toggle('on', (clk.ticks % 24) < 12); }
    else if (st === 0xfa){ clk.ticks = 0; clk.running = true; post({t: 'host', playing: true, ppq: 0, bpm: S.p[P.bpm]}); }
    else if (st === 0xfb){ clk.running = true; post({t: 'host', playing: true, ppq: clk.ticks / 24, bpm: S.p[P.bpm]}); }
    else if (st === 0xfc){ clk.running = false; post({t: 'host', playing: false, ppq: clk.ticks / 24, bpm: S.p[P.bpm]}); $('#clkDot').classList.remove('on'); }
    return;
  }
  if (st === 0xf2){ clk.ticks = (b[1] | b[2] << 7) * 6; return; }
  const ch = st & 15, hi = st & 0xf0, want = +$('#midiCh').value;
  if (st < 0xf0 && want && ch !== want - 1) return;
  $('#midiDot').classList.add('on'); clearTimeout(onMidi.t); onMidi.t = setTimeout(() => $('#midiDot').classList.remove('on'), 120);
  if (hi === 0x90 && b[2] > 0){ if (stepSet(b[1])) return; sustained.delete(b[1]); heldMidi.add(b[1]); noteOn(b[1], b[2], 'midi'); }
  else if (hi === 0x80 || hi === 0x90){ heldMidi.delete(b[1]); if (sustain) sustained.add(b[1]); else noteOff(b[1], 'midi'); }
  else if (hi === 0xe0) setBend(((b[2] << 7 | b[1]) - 8192) / 8192, true);
  else if (hi === 0xc0){ const i = bankMsb * 128 + b[1]; if (i < PRESETS.length) loadPreset(i); }
  else if (hi === 0xb0){
    const cc = b[1], v = b[2] / 127;
    if (S.learn && S.learnParam >= 0 && cc !== 0 && cc !== 64 && cc < 120){
      for (const k of Object.keys(S.ccMap)) if (S.ccMap[k] === PARAMS[S.learnParam][0]) delete S.ccMap[k];
      S.ccMap[cc] = PARAMS[S.learnParam][0]; store.set('cc', S.ccMap); drawCC(); toast(`CC ${cc} → ${PARAMS[S.learnParam][1]}`);
      S.learn = false; $('#learn').classList.remove('on'); $('#learnHint').textContent = ''; markLearn(-1); return;
    }
    if (cc === 0){ bankMsb = b[2]; return; }
    if (cc === 64){ sustain = b[2] >= 64; if (!sustain){ sustained.forEach(n => { if (!heldMidi.has(n)) noteOff(n, 'midi'); }); sustained.clear(); } return; }
    if (cc === 123 || cc === 120){ post({t: 'panic'}); return; }
    const id = S.ccMap[cc]; if (!id) return;
    if (id === 'wheel'){ setWheel(v, true); return; }
    const i = P[id], d = PARAMS[i]; setP(i, d[3] + v * (d[4] - d[3]), true);
  }
}
async function initMidi(){
  M = await openMidi();
  const fill = () => {
    const ins = M.inputs(), outs = M.outputs(), si = $('#midiIn').value, so = $('#midiOut').value;
    $('#midiIn').innerHTML = '<option value="all">All inputs</option>' + ins.map(i => `<option value="${i.id}">${i.name}</option>`).join('');
    $('#midiOut').innerHTML = '<option value="">None</option>' + outs.map(o => `<option value="${o.id}">${o.name}</option>`).join('');
    $('#midiIn').value = si && [...$('#midiIn').options].some(o => o.value === si) ? si : 'all';
    $('#midiOut').value = so && [...$('#midiOut').options].some(o => o.value === so) ? so : (store.get('midiOut', '') || '');
    ins.forEach(i => M.listen(i.id));
  };
  M.onmessage((bytes, id) => { const want = $('#midiIn').value; if (want !== 'all' && want !== id) return; onMidi(bytes); });
  M.onchange(fill); fill();
  if (!M.ok) $('#learnHint').textContent = 'No MIDI in this browser (Chrome on Android and desktop has it).';
}
$('#midiCh').innerHTML = '<option value="0">Omni</option>' + Array.from({length: 16}, (_, j) => `<option value="${j + 1}">${j + 1}</option>`).join('');
$('#midiOut').onchange = () => store.set('midiOut', $('#midiOut').value);
// clock out: 24 per quarter, scheduled ahead with timestamps where the browser allows
let clockT = 0, nextTick = 0;
function clockOut(){
  if ($('#clockOut').checked && S.playing && M && $('#midiOut').value){
    const now = performance.now(), per = 60000 / S.p[P.bpm] / 24; if (!nextTick || nextTick < now - 100) nextTick = now;
    const id = $('#midiOut').value;
    while (nextTick < now + 60){ try { if (M.kind === 'web') M.send(id, [0xf8], nextTick); else M.send(id, [0xf8]); } catch (e){} nextTick += per; }
  } else nextTick = 0;
}

/* ---------------- audio ---------------- */
async function start(){
  $('#start').style.display = 'none';
  try {
    S.ctx = new AudioContext({latencyHint: 'interactive'});
    await S.ctx.audioWorklet.addModule('worklet.js');
    S.node = new AudioWorkletNode(S.ctx, 'proone', {numberOfInputs: 0, outputChannelCount: [2]});
    S.node.connect(S.ctx.destination);
    S.node.port.onmessage = e => status(e.data);
    post({t: 'all', v: Array.from(S.p)}); post({t: 'seq', seqs: S.seqs});
    if (S.ctx.state !== 'running') await S.ctx.resume();
  } catch (e){ toast('Audio could not start: ' + e.message, 6000); }
  initMidi();
  clockT = setInterval(clockOut, 20);
}
document.addEventListener('visibilitychange', () => { if (!document.hidden && S.ctx && S.ctx.state !== 'running') S.ctx.resume(); });
document.addEventListener('pointerdown', () => { if (S.ctx && S.ctx.state !== 'running') S.ctx.resume(); }, true);
$('#go').onclick = start;
let lastStep = -2;
function status(m){
  if (m.t !== 'st') return;
  led.classList.toggle('on', m.led);
  if (m.rec){ S.seqs = m.rec; persist(); drawSeq(); }
  if (m.step !== lastStep){ $$('#grid div.play').forEach(d => d.classList.remove('play')); if (m.step >= 0 && S.p[P.seq] === (S.slot ? 2 : 0)) $(`#grid div[data-j="${m.step}"]`)?.classList.add('play'); lastStep = m.step; }
  const dbh = v => Math.max(0, Math.min(1, (20 * Math.log10(v + 1e-6) + 48) / 54)) * 100 + '%';
  m.meter.forEach((v, j) => { if (meters[j]) meters[j].style.height = dbh(v); });
}

/* ---------------- go ---------------- */
layout(); refreshAll(); drawPresets(); drawSeq(); drawCC(); showName(); $('#bpm').value = Math.round(S.p[P.bpm]);
// on-screen keys fill a selected step instead of playing it into the sequence
for (const k in keyEls) keyEls[k].addEventListener('pointerdown', () => { if (S.sel >= 0 && $('#t-seq').classList.contains('on')) stepSet(keyBase() + +k); }, true);
