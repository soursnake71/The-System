// Headless check of the app: start, load the ROMs, insert the presets disk, load system A, play, screenshots at the
// owner's phone sizes. node dss1/tools/ui-test.mjs <rom zip> <out dir>
import { createRequire } from 'module';
const { chromium } = createRequire(import.meta.url)('playwright');
import http from 'http'; import fs from 'fs'; import path from 'path';
const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), '..'), zip = process.argv[2], out = process.argv[3] || '.';
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.jpg': 'image/jpeg', '.png': 'image/png', '.img': 'application/octet-stream', '.webmanifest': 'application/json' };
const srv = http.createServer((q, r) => { let p = path.join(root, decodeURIComponent(q.url.split('?')[0])); if (p.endsWith('/')) p += 'index.html'; fs.readFile(p, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'content-type': types[path.extname(p)] || 'application/octet-stream' }); r.end(d); }); }).listen(8765);
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
const page = await browser.newPage({ viewport: { width: 780, height: 360 }, deviceScaleFactor: 1 });
const errs = []; page.on('pageerror', e => errs.push(e.message)); page.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
await page.goto('http://localhost:8765/');
await page.click('#go');
await page.waitForFunction(() => window.info !== undefined || true);
await page.waitForTimeout(800);
// ROMs through SETUP's file chooser
const [fc] = await Promise.all([page.waitForEvent('filechooser'), page.evaluate(() => document.getElementById('uRoms').click())]);
await fc.setFiles(zip);
await page.waitForTimeout(1500);
const lcd = () => page.evaluate(() => S ? S.lcd.slice(0, 20) + '|' + S.lcd.slice(20) : '-');
await page.evaluate(() => Lay.show('machine'));
await page.waitForTimeout(9000);
console.log('after boot:', await lcd());
await page.evaluate(() => document.getElementById('dPresets').click());
await page.waitForTimeout(500);
const press = async k => { await page.evaluate(k => { const el = [...document.querySelectorAll('.hot')].find(h => h.title === k); const r = el.getBoundingClientRect(); const o = { bubbles: true, clientX: r.x + r.width / 2, clientY: r.y + r.height / 2, pointerId: 1 }; el.dispatchEvent(new PointerEvent('pointerdown', o)); setTimeout(() => el.dispatchEvent(new PointerEvent('pointerup', o)), 150); }, k); await page.waitForTimeout(450); };
await press('1'); await press('ENTER'); await press('YES ▶');
for (let i = 0; i < 40; i++) { await page.waitForTimeout(1000); const l = await lcd(); if (/Completed|Incomplete|ERROR|Not/i.test(l)) { console.log('load:', l, i + 's'); break; } }
await press('SYSTEM');
await page.waitForTimeout(800);
console.log('play mode:', await lcd());
await page.evaluate(() => { send({ t: 'key', k: 24, v: 100, d: 1 }); send({ t: 'key', k: 28, v: 100, d: 1 }); send({ t: 'key', k: 31, v: 100, d: 1 }); });
await page.waitForTimeout(900);
console.log('meters while playing:', await page.evaluate(() => S.meters.map(x => x.toFixed(3)).join(' ')), 'out', await page.evaluate(() => S.out.map(x => x.toFixed(3)).join(' ')));
await page.screenshot({ path: out + '/land-machine.png' });
for (const v of ['program', 'mixer', 'seq', 'fx', 'disk', 'random', 'help']) { await page.evaluate(v => Lay.show(v), v); await page.waitForTimeout(400); await page.screenshot({ path: `${out}/land-${v}.png` }); }
await page.evaluate(() => { send({ t: 'key', k: 24, d: 0 }); send({ t: 'key', k: 28, d: 0 }); send({ t: 'key', k: 31, d: 0 }); });
await page.setViewportSize({ width: 360, height: 780 });
for (const v of ['machine', 'program', 'mixer']) { await page.evaluate(v => Lay.show(v), v); await page.waitForTimeout(500); await page.screenshot({ path: `${out}/port-${v}.png` }); }
const over = await page.evaluate(() => [document.documentElement.scrollWidth > innerWidth, document.documentElement.scrollHeight > innerHeight]);
console.log('overflow:', over, 'errors:', errs.slice(0, 5));
await browser.close(); srv.close();
