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
// SOUNDS: a fresh start loads the presets' system A by itself; then programs, another system, random sound
const lcd = () => page.evaluate(() => S ? S.lcd.slice(0, 20) + '|' + S.lcd.slice(20) : '-');
const until = async (f, ms) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (await page.evaluate(f)) return true; await page.waitForTimeout(300); } return false; };
const fail = []; const check = (ok, what) => { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fail.push(what); };
check(await until(() => S && /^SYSA P/.test(S.lcd), 40000), 'first start: system A loaded by itself · ' + await lcd());
await page.evaluate(() => Lay.show('disk')); await page.waitForTimeout(500);
check(await until(() => progNames && progNames[0].trim() === 'SAW LEAD', 8000), 'program names: ' + await page.evaluate(() => progNames && progNames.slice(0, 4).join(',')));
await page.screenshot({ path: out + '/sounds-780.png' });
await page.evaluate(() => [...document.querySelectorAll('#snProgs button')][4].click());
check(await until(() => /^SYSA P05/.test(S.lcd), 5000), 'tap program 5 · ' + await lcd());
await page.click('#snNext'); check(await until(() => /^SYSA P06/.test(S.lcd), 5000), 'program ▶ · ' + await lcd());
await page.evaluate(() => { for (let i = 0; i < 9; i++) Lay.go('disk', 0); }); await page.waitForTimeout(300);
await page.evaluate(() => [...document.querySelectorAll('#snSys button')].find(b => b.textContent.startsWith('System C')).click());
check(await until(() => /^SYSC P/.test(S.lcd), 40000), 'load system C · ' + await lcd());
check(await until(() => progNames && progNames[1].trim() === 'CHOIR AH', 8000), 'names of C: ' + await page.evaluate(() => progNames.slice(0, 3).join(',')));
console.log('where:', await page.evaluate(() => document.getElementById('snWhere').textContent));
await page.evaluate(() => rollSound()); check(await until(() => /RANDOM/.test(S.lcd), 8000), 'random sound · ' + await lcd());
console.log('where:', await page.evaluate(() => document.getElementById('snWhere').textContent));
await page.evaluate(() => [...document.querySelectorAll('#snProgs button')][0].click());
check(await until(() => /^SYSC P01/.test(S.lcd), 5000), 'back to program 1 · ' + await lcd());
for (const [w, h] of [[360, 780], [780, 360]]) { await page.setViewportSize({ width: w, height: h }); await page.waitForTimeout(600); await page.screenshot({ path: `${out}/sounds-${w}.png` });
  console.log(w, 'pages', await page.evaluate(() => Lay.pages('disk')), await page.evaluate(() => { const g = document.getElementById('snProgs'), sec = g.parentNode, sh = sec.closest('.sheet'); return JSON.stringify({ grid: g.getBoundingClientRect().height, gw: g.getBoundingClientRect().width, sec: sec.getBoundingClientRect().height, sheet: sh && sh.clientHeight, sheetIdx: sh && [...sh.parentNode.children].indexOf(sh), zoom: sec.style.zoom }); })); }
console.log('errors', errs, 'failed', fail); await browser.close(); srv.close(); process.exit(fail.length || errs.length ? 1 : 0);
