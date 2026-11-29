// Boots the WebAssembly machine in Node with the ROMs from a folder and reports speed and the LCD.
// node dss1/tools/node-test.mjs <rom dir> [seconds]
import fs from 'fs';
const dir = process.argv[2], secs = +(process.argv[3] || 8);
const mod = await WebAssembly.compile(fs.readFileSync(new URL('../dss1.wasm', import.meta.url)));
const imports = {}; for (const im of WebAssembly.Module.imports(mod)) (imports[im.module] ??= {})[im.name] = () => 0;
const x = (await WebAssembly.instantiate(mod, imports)).exports;
x._initialize?.();
x.ds_init(48000);
const s = new Uint8Array(x.memory.buffer, x.ds_scratch(), 0x16000);
const f = n => fs.readFileSync(`${dir}/${n}`);
s.set(f('860336.ic19'), 0); s.set(f('860436.ic18'), 0x8000); s.set(f('860536.ic12'), 0x10000); s.set(f('860236.ic15'), 0x12000);
x.ds_load_roms();
const str = (p, n) => { const m = new Uint8Array(x.memory.buffer); let r = ''; for (let i = 0; i < n && m[p + i]; i++) r += String.fromCharCode(m[p + i]); return r; };
const t0 = performance.now();
for (let i = 0; i < secs * 48000 / 128; i++) x.ds_process(128, 0);
const dt = (performance.now() - t0) / 1000;
console.log(`${secs}s of audio in ${dt.toFixed(2)}s (${(secs / dt).toFixed(1)}x real time)`);
const l = str(x.ds_lcd(), 40); console.log('[' + l.slice(0, 20) + '|' + l.slice(20) + ']', str(x.ds_version(), 20));
