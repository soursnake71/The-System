// Checks the C++ engine (plugins/tom/TomEngine.h) against the web app's AudioWorklet (tom/worklet.js):
// both render the same hits from a cart image with several settings; the difference has to stay tiny.
// usage: node tom/tools/compare.mjs <build>/tom_test <cart.bin | --fixture> <tmpdir>
import fs from 'fs'; import path from 'path'; import vm from 'vm'; import {execFileSync} from 'child_process';
import {fileURLToPath} from 'url';
const here = path.dirname(fileURLToPath(import.meta.url));
const [bin, cartPath, tmp = '.'] = process.argv.slice(2);
if (!bin || !cartPath){ console.log('usage: compare.mjs tom_test cart.bin [tmpdir]'); process.exit(2); }
const SR = 48000, FRAMES = SR * 3;

// the web app's cart parser
const romCtx = {console, TextDecoder, TextEncoder, Blob, Response, DecompressionStream, indexedDB:undefined};
vm.createContext(romCtx); vm.runInContext(fs.readFileSync(path.join(here, '..', 'rom.js'), 'utf8') + '\n;this.TOMROM = TOMROM;', romCtx);
// '--fixture': CI has no ROMs, so build a test cart (decaying tones and noise, encoded like a real cart) for the check only
let img;
if (cartPath === '--fixture'){
  let z = 7; const nz = () => (z = (z * 16807) % 2147483647) / 2147483647 * 2 - 1;
  const tone = (n, f, d, noise) => { const x = new Float32Array(n); for (let i = 0; i < n; i++){ const e = Math.exp(-i / d); x[i] = (Math.sin(2 * Math.PI * f * i / 25000) * (1 - noise) + nz() * noise) * e * 0.9; } return romCtx.TOMROM.encodeSound(x); };
  img = romCtx.TOMROM.makeCart([tone(1500, 60, 400, 0), tone(3000, 180, 700, 0.6), tone(8000, 100, 2500, 0.05), tone(8000, 130, 2500, 0.05), tone(9000, 0, 3000, 1), tone(2000, 0, 300, 1), tone(16000, 0, 6000, 1), tone(2800, 0, 500, 0.9)]);
  fs.writeFileSync(path.join(tmp, 'fixture.bin'), img);
} else img = new Uint8Array(fs.readFileSync(cartPath));
const cartFile = cartPath === '--fixture' ? path.join(tmp, 'fixture.bin') : cartPath;
const sounds = romCtx.TOMROM.parseCart(img).map(s => s.bytes);

// run worklet.js with a minimal AudioWorkletGlobalScope
function renderJS(engine, rev, tc, hits){
  const g = {sampleRate:SR, currentFrame:0, Math, Float32Array, console};
  g.AudioWorkletProcessor = class { constructor(){ this.port = {postMessage(){}, onmessage:null}; } };
  g.registerProcessor = (n, c) => { g.Proc = c; };
  vm.createContext(g); vm.runInContext(fs.readFileSync(path.join(here, '..', 'worklet.js'), 'utf8'), g);
  const p = new g.Proc({processorOptions:{sounds, params:{engine, rev, tc, mix:engine.mix}, events:hits.map(h => ({f:h.f, i:h.i, l:h.l, tn:h.tn, p:h.p, r:h.r, rs:h.rs, ts:h.ts}))}});
  const L = new Float32Array(FRAMES), R = new Float32Array(FRAMES), B = 128;
  for (let f = 0; f < FRAMES; f += B){ g.currentFrame = f; const l = new Float32Array(B), r = new Float32Array(B); p.process([], [[l, r]]); L.set(l.subarray(0, Math.min(B, FRAMES - f)), f); R.set(r.subarray(0, Math.min(B, FRAMES - f)), f); }
  return [L, R];
}
function renderCpp(engine, rev, tc, hits, tag){
  const cfg = [];
  for (const [k, v] of Object.entries(engine)) if (k !== 'mix') cfg.push('engine.' + k + ' ' + v);
  if (engine.mix) engine.mix.forEach((v, i) => cfg.push('mix.' + i + ' ' + v));
  for (const [k, v] of Object.entries(rev)) cfg.push('rev.' + k + ' ' + v);
  for (const [k, v] of Object.entries(tc)) cfg.push('tc.' + k + ' ' + (k === 'sync' && !v ? '-' : v));
  const c = path.join(tmp, tag + '.cfg'), h = path.join(tmp, tag + '.hits'), o = path.join(tmp, tag + '.f32');
  fs.writeFileSync(c, cfg.join('\n') + '\n');
  fs.writeFileSync(h, hits.map(x => [x.f, x.i, x.l, x.tn, x.p, x.r ? 1 : 0, x.rs, x.ts].join(' ')).join('\n') + '\n');
  execFileSync(bin, [cartFile, c, h, String(FRAMES), String(SR), o]);
  const d = new Float32Array(fs.readFileSync(o).buffer.slice(0)), L = new Float32Array(FRAMES), R = new Float32Array(FRAMES);
  for (let i = 0; i < FRAMES; i++){ L[i] = d[2 * i]; R[i] = d[2 * i + 1]; }
  return [L, R];
}
// a fixed pseudo-random pattern over every sound, level, tuning, pan, reverse and both sends
let seed = 1; const rnd = () => (seed = (seed * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff;
const hits = [];
for (let k = 0; k < 40; k++) hits.push({f:Math.floor(k * SR * 0.06 + rnd() * 500), i:Math.floor(rnd() * sounds.length), l:Math.floor(rnd() * 8), tn:Math.floor(rnd() * 32), p:Math.floor(rnd() * 3), r:rnd() < 0.2, rs:+(rnd() * 0.6).toFixed(2), ts:+(rnd() * 0.5).toFixed(2)});
hits.sort((a, b) => a.f - b.f);
const configs = [
  ['dry circuit', {revOn:false, tcOn:false}, {}, {}],
  ['no circuit', {revOn:false, tcOn:false, circuit:false}, {}, {}],
  ['hall + dynamic delay', {}, {type:'hall', rt:2.6, hf:0.55, pre:30, size:1.45, er:0.45, rev:0.8}, {sync:'1/8d', fb:0.4, duck:0.8, thr:-28, release:350, bpm:118}],
  ['gate reverb + ping-pong', {clock:23000, drive:2.2, outFc:8000}, {type:'gate', gate:true, thr:-34, hold:230, rt:1.6}, {sync:'1/8', pp:true, fb:0.45}],
  ['reverse gate + flanger', {choke:false}, {type:'reverse', erScale:6, er:1, rev:0.1}, {timeL:2, timeR:3, fb:0.7, mdepth:3, mrate:0.25, duck:0}],
  ['FX mixer sends 0.4 / 1.3', {revSend:0.4, tcSend:1.3}, {type:'plate', rt:2}, {sync:'1/4', fb:0.5}],
  ['mixer faders', {mix:[0.2, 1.4, 0, 0.7, 1, 0.5, 1.2, 0.33]}, {type:'room'}, {sync:'1/8', fb:0.3}]
];
let ok = true;
for (const [name, e, r, t] of configs){
  const engine = {clock:25000, master:0.8, outFc:11500, circuit:true, drive:1.4, choke:true, revOn:true, tcOn:true, revSend:1, tcSend:1, ...e};
  const rev = {type:'hall', rt:2.2, hf:0.6, pre:20, size:1, er:0.5, rev:0.7, diff:0.7, hpf:60, lpf:9000, gate:false, thr:-30, hold:180, erScale:1, level:0.8, ...r};
  const tc = {timeL:375, timeR:500, sync:'', fb:0.35, pp:false, hicut:6000, locut:120, mdepth:2, mrate:0.6, duck:0.5, thr:-24, release:250, level:0.6, bpm:120, ...t};
  const [jl, jr] = renderJS(engine, rev, tc, hits), [cl, cr] = renderCpp(engine, rev, tc, hits, name.replace(/\W+/g, '_'));
  let maxd = 0, rms = 0, pk = 0;
  for (let i = 0; i < FRAMES; i++){ for (const [a, b] of [[jl[i], cl[i]], [jr[i], cr[i]]]){ maxd = Math.max(maxd, Math.abs(a - b)); rms += a * a; pk = Math.max(pk, Math.abs(a)); } }
  rms = Math.sqrt(rms / (2 * FRAMES));
  const good = maxd < 1e-4 && rms > 1e-3;
  console.log(`${name.padEnd(26)} rms ${rms.toFixed(4)} peak ${pk.toFixed(3)} max diff ${maxd.toExponential(2)} ${good ? 'ok' : 'BAD'}`);
  ok &&= good;
}
console.log(ok ? 'PASS' : 'FAIL'); process.exit(ok ? 0 : 1);
