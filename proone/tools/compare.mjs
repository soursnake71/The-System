// Renders one score with the app's engine (engine.js) and the plugin's (plugins/proone/Engine.h, built as proone_test)
// and checks they make the same samples.   node proone/tools/compare.mjs <path to proone_test> [work dir]
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { ProOne, P } from '../engine.js';
import { PRESETS } from '../presets.js';
const bin = process.argv[2], dir = process.argv[3] || mkdtempSync(join(tmpdir(), 'proone-'));
const fs = 48000, seed = 12345, S = [];
let t = 0; const at = (dt, s) => { t += Math.round(dt * fs); S.push(`${t} ${s}`); };
const find = n => PRESETS.findIndex(p => p.name === n);
// a tour: plain keys, glide, sync, LFO, wheel, bend, repeat, arp on the LFO and on tempo, both sequencers, host sync, every reverb program and delay mode
for (const name of ['Pro Bass', 'Sync Sweep', 'Wikki Lead', 'Noise Sweep', 'Siren', 'Kick Drum', 'Wheel Sync', 'Robot Burble']){
  at(.01, `preset ${find(name)}`); at(.01, 'on 48 100'); at(.15, 'on 55 90'); at(.1, 'wheel 0.7'); at(.1, 'bend 0.5'); at(.15, 'off 55'); at(.1, 'off 48'); at(.01, 'bend 0'); at(.2, 'wheel 0');
}
at(.01, `preset ${find('Repeat Gate')}`); at(.01, 'on 60 100'); at(.6, 'off 60');
at(.01, `preset ${find('LFO Clock Arp')}`); at(.01, 'on 48 100'); at(.01, 'on 52 100'); at(.01, 'on 55 100'); at(.8, 'off 52'); at(.3, 'off 48'); at(.01, 'off 55');
at(.3, `preset ${find('Up/Down Glass')}`); at(.01, 'on 60 100'); at(.01, 'on 64 100'); at(.01, 'on 67 100'); at(1, 'off 60'); at(.01, 'off 64'); at(.01, 'off 67');
at(.2, `preset ${find('Jam On It Bass')}`); at(.01, 'run 1'); at(1.5, 'on 53 100'); at(.6, 'off 53'); at(.5, 'run 0');
at(.2, `preset ${find('Acid House Line (style)')}`); at(.01, 'host 1 0 124'); at(.5, 'host 1 1.0 124'); at(.5, 'host 1 4 124'); at(.5, 'host 0 0 124');
for (let r = 0; r < 10; r++){ at(.05, `p ${P.revProg} ${r}`); at(.01, `p ${P.synRev} 0.6`); at(.01, `p ${P.dlyPing} ${r & 1}`); at(.01, `p ${P.dlySync} ${r & 1}`); at(.01, `p ${P.dlyDuck} ${r / 10}`); at(.01, 'on 60 120'); at(.12, 'off 60'); }
at(.01, `p ${P.seq} 2`); at(.01, `p ${P.seqRec} 0`); at(.01, 'on 50 100'); at(.05, 'off 50'); at(.01, 'on 53 120'); at(.05, 'off 53'); at(.01, `p ${P.seqRec} 1`); at(.01, 'on 48 100'); at(.6, 'off 48');
at(1, 'end');
const score = `fs ${fs} ${seed}\n` + S.join('\n') + '\n';
writeFileSync(join(dir, 'score.txt'), score);
execFileSync(bin, [join(dir, 'score.txt'), join(dir, 'cpp.f32')]);
const cpp = new Float32Array(readFileSync(join(dir, 'cpp.f32')).buffer.slice(0));
// JS render
const e = new ProOne(fs, seed), js = [];
let pos = 0;
const renderTo = f => { if (f <= pos) return; const n = f - pos, L = new Float64Array(n), R = new Float64Array(n); e.render(L, R, 0, n); for (let i = 0; i < n; i++) js.push(Math.fround(L[i]), Math.fround(R[i])); pos = f; };
for (const line of S){
  const [f, cmd, ...a] = line.split(' '); renderTo(+f);
  if (cmd === 'preset'){ const pr = PRESETS[+a[0]]; e.p.set(pr.v); e.seqs = pr.seq ? pr.seq.map(s => s.map(x => ({...x}))) : [[], []]; e.bpm = e.p[P.bpm]; }
  else if (cmd === 'p') e.p[+a[0]] = +a[1];
  else if (cmd === 'on') e.noteOn(+a[0], +a[1]);
  else if (cmd === 'off') e.noteOff(+a[0]);
  else if (cmd === 'run') e.run(+a[0] !== 0);
  else if (cmd === 'wheel') e.setWheel(+a[0]);
  else if (cmd === 'bend') e.setBend(+a[0]);
  else if (cmd === 'host') e.setTransport(+a[0] !== 0, +a[1], +a[2]);
}
if (js.length !== cpp.length){ console.error('length differs', js.length, cpp.length); process.exit(1); }
let worst = 0, at2 = 0, peak = 0, energy = 0;
for (let i = 0; i < js.length; i++){ const d = Math.abs(js[i] - cpp[i]); if (d > worst){ worst = d; at2 = i; } peak = Math.max(peak, Math.abs(js[i])); energy += js[i] * js[i]; }
console.log(`${(js.length / 2 / fs).toFixed(1)} s rendered, peak ${peak.toFixed(3)}, rms ${Math.sqrt(energy / js.length).toFixed(4)}, largest difference ${worst.toExponential(2)} at ${(at2 / 2 / fs).toFixed(3)} s`);
if (worst > 1e-4 || peak < .05){ console.error('FAIL: the C++ engine does not match engine.js'); process.exit(1); }
console.log('OK: the plugin engine matches the app engine');
