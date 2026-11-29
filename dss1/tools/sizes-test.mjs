// The owner's phone sizes, both orientations: no overflow, every page shows, rail fits. node sizes-test.mjs <rom zip> <out>
import { createRequire } from 'module';
const { chromium } = createRequire(import.meta.url)('playwright');
import http from 'http'; import fs from 'fs'; import path from 'path';
const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), '..'), zip = process.argv[2], out = process.argv[3] || '.';
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.jpg': 'image/jpeg', '.png': 'image/png' };
const srv = http.createServer((q, r) => { let p = path.join(root, decodeURIComponent(q.url.split('?')[0])); if (p.endsWith('/')) p += 'index.html'; fs.readFile(p, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'content-type': types[path.extname(p)] || 'application/octet-stream' }); r.end(d); }); }).listen(8766);
const b = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
const page = await b.newPage({ viewport: { width: 360, height: 780 }, hasTouch: true });
const errs = []; page.on('pageerror', e => errs.push(e.message));
await page.goto('http://localhost:8766/'); await page.click('#go'); await page.waitForTimeout(800);
const [fc] = await Promise.all([page.waitForEvent('filechooser'), page.evaluate(() => document.getElementById('uRoms').click())]);
await fc.setFiles(zip); await page.waitForTimeout(7000);
for (const [w, h] of [[360, 780], [360, 708], [780, 360], [889, 415], [732, 336]]) {
  await page.setViewportSize({ width: w, height: h }); await page.waitForTimeout(300);
  for (const v of ['machine', 'program', 'seq', 'mixer', 'fx', 'random', 'disk', 'midi', 'setup', 'help']) {
    await page.evaluate(v => Lay.show(v), v); await page.waitForTimeout(150);
    const bad = await page.evaluate(() => {
      const r = []; if (document.documentElement.scrollWidth > innerWidth + 1 || document.documentElement.scrollHeight > innerHeight + 1) r.push('document overflow');
      for (const el of document.querySelectorAll('#rail button, .page.show .sheet:not(.hide) button')) { const b = el.getBoundingClientRect(); if (b.width && (b.right > innerWidth + 1 || b.bottom > innerHeight + 1)) { r.push('off screen: ' + el.textContent.slice(0, 20)); break; } }
      const f = document.getElementById('face').getBoundingClientRect(); if (getComputedStyle(document.getElementById('face')).display !== 'none' && (f.width < 50 || f.right > innerWidth + 1)) r.push('face ' + Math.round(f.width));
      return r;
    });
    if (bad.length) console.log(`${w}x${h} ${v}: ${bad.join('; ')}`);
    if (v === 'machine' || v === 'mixer') await page.screenshot({ path: `${out}/${w}x${h}-${v}.png` });
    if (v === 'machine' && w > h) { await page.click('#fR'); await page.waitForTimeout(200); await page.screenshot({ path: `${out}/${w}x${h}-right.png` }); await page.click('#fW'); await page.waitForTimeout(250); await page.screenshot({ path: `${out}/${w}x${h}-full.png` }); await page.click('#fW'); await page.waitForTimeout(150); }
  }
}
console.log('done, errors:', errs.slice(0, 3));
await b.close(); srv.close();
