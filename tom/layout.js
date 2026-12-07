/* Sequential Tom layout: nothing ever scrolls (the rule for the S23, 780 x 360 / 360 x 780). Every box is placed here.
   Landscape: the rail of keys down the left; beside it the TOM (with the info strip) or one page.
   Portrait: the TOM across the top, the info strip, the rail as rows under it, then the page or the big pads.
   FOLD: only the TOM, fitted to the screen.
   A page that doesn't fit is poured onto numbered pages (◀ 2 / 3 ▶, or swipe): tables, the pattern grid and lists split
   by rows, mixer strips by width; what is still too wide or tall is scaled down to fit. */
'use strict';
(function(){
  const $ = s => document.querySelector(s);
  const rail = $('#rail'), stage = $('#stage'), fp = $('#fp'), strip = $('#strip'), pads = $('#bigpads'), head = $('#pagehead'), panel = $('#panel');
  const A = () => (window.TOMAPP && TOMAPP.FACE) ? TOMAPP.FACE.w / TOMAPP.FACE.h : 1800 / 916;
  const VIEWS = [['machine', 'TOM'], ['pattern', 'PATTERN'], ['song', 'SONG'], ['kit', 'KIT'], ['mixer', 'MIXER'], ['fx', 'FX'], ['random', 'RANDOM'], ['midi', 'MIDI'], ['files', 'FILES'], ['about', 'INFO']];
  let view = 'machine', land = true;
  try { view = localStorage.getItem('tom-view') || 'machine'; } catch(e){}
  if (!VIEWS.some(v => v[0] === view)) view = 'machine';
  const pageOf = {};                       // numbered page shown, per view
  const box = (el, x, y, w, h) => { Object.assign(el.style, {left:Math.round(x) + 'px', top:Math.round(y) + 'px', width:Math.max(0, Math.round(w)) + 'px', height:Math.max(0, Math.round(h)) + 'px'}); };
  const show = (el, on) => { el.style.display = on ? '' : 'none'; };

  // the view keys, between the transport keys and FOLD / ZOOM / dice
  function keys(){
    for (const b of [...rail.querySelectorAll('button[data-v]')]) b.remove();
    const before = $('#bFold');
    for (const [k, t] of VIEWS){
      const b = document.createElement('button'); b.textContent = t; b.dataset.v = k; b.className = k === view ? 'on' : '';
      b.onclick = () => go(k); rail.insertBefore(b, before);
    }
  }
  function go(k){
    view = k; try { localStorage.setItem('tom-view', k); } catch(e){}
    for (const b of rail.querySelectorAll('button[data-v]')) b.classList.toggle('on', b.dataset.v === view);
    if (window.OmegaLoupe) OmegaLoupe.close();
    layout(); if (Lay.onShow) Lay.onShow(view);
  }

  function fitFace(x, y, w, h, center){
    const a = A(); let fw = w, fh = w / a; if (fh > h){ fh = h; fw = h * a; }
    box(fp, x + (w - fw) / 2, center ? y + (h - fh) / 2 : y, fw, fh); return [fw, fh];
  }
  function layout(){
    if (window.OmegaLoupe && OmegaLoupe.open) return;
    const vw = innerWidth, vh = innerHeight, folded = document.body.classList.contains('folded');
    land = vw >= vh * 1.05;
    document.body.classList.toggle('port', !land);
    if (folded){
      box(stage, 0, 0, vw, vh); show(fp, true); fitFace(0, 0, vw, vh, true);
      for (const el of [strip, pads, head, panel]) show(el, false);
      return;
    }
    const nk = rail.children.length;
    if (land){
      const cols = 2, rows = Math.ceil(nk / cols), rw = Math.max(124, Math.min(160, Math.round(vw * 0.16)));
      box(rail, 0, 0, rw, vh); rail.style.gridTemplateColumns = `repeat(${cols}, 1fr)`; rail.style.gridTemplateRows = `repeat(${rows}, 1fr)`;
      const sw = vw - rw; box(stage, rw, 0, sw, vh);
      const sh = 28;
      if (view === 'machine'){
        show(fp, true); show(strip, true); show(head, false); show(panel, false);
        const [, fh] = fitFace(0, 0, sw, vh - sh, false);
        box(strip, 0, fh, sw, sh);
        const left = vh - fh - sh; show(pads, left >= 56); if (left >= 56) box(pads, 6, fh + sh, sw - 12, left - 6);
      } else {
        show(fp, false); show(pads, false); show(strip, true); show(head, true); show(panel, true);
        box(head, 0, 0, sw, 32); box(panel, 0, 32, sw, vh - 32 - sh); box(strip, 0, vh - sh, sw, sh);
      }
    } else {
      box(stage, 0, 0, vw, vh);
      show(fp, true); show(strip, true);
      const fh = vw / A(); box(fp, 0, 0, vw, fh);
      const sh = 28; box(strip, 0, fh, vw, sh);
      const rows = vw < 520 ? 3 : 2, cols = Math.ceil(nk / rows), rh = rows * 36 + 8;
      box(rail, 0, fh + sh, vw, rh); rail.style.gridTemplateColumns = `repeat(${cols}, 1fr)`; rail.style.gridTemplateRows = `repeat(${rows}, 1fr)`;
      const y0 = fh + sh + rh, rest = vh - y0;
      if (view === 'machine'){
        show(head, false); show(panel, false); show(pads, true); box(pads, 6, y0 + 6, vw - 12, rest - 12);
      } else {
        show(pads, false); show(head, true); show(panel, true); box(head, 0, y0, vw, 32); box(panel, 0, y0 + 32, vw, rest - 32);
      }
    }
    const t = VIEWS.find(v => v[0] === view); head.querySelector('.tt').textContent = t ? t[1] : '';
  }

  // ---------------- numbered pages ----------------
  const PAD = 12;
  const outerH = el => { const r = el.getBoundingClientRect(), cs = getComputedStyle(el); return r.height + parseFloat(cs.marginTop) + parseFloat(cs.marginBottom); };
  // split one tall block into several, moving its rows (so every control keeps its handlers)
  function splitRows(el, H, first){
    let lim = first || H;
    let table = el.tagName === 'TABLE' ? el : el.querySelector(':scope > table');
    let holderOf = () => el.cloneNode(false), rowsOf, put;
    if (table){
      const rows = [...table.rows], hdr = rows[0] && rows[0].querySelector('th') && !rows[0].querySelector('td') ? rows[0] : null;
      rowsOf = rows.filter(r => r !== hdr);
      put = () => { const t = table.cloneNode(false); if (hdr) t.append(hdr.cloneNode(true)); if (el === table) return {outer:t, inner:t}; const o = el.cloneNode(false); o.append(t); return {outer:o, inner:t}; };
    } else {
      rowsOf = [...el.children];
      put = () => { const o = holderOf(); return {outer:o, inner:o}; };
    }
    if (rowsOf.length < 2) return [el];
    const parts = []; let cur = put(); panel.insertBefore(cur.outer, el); parts.push(cur.outer);
    for (const r of rowsOf){
      cur.inner.append(r);
      if (outerH(cur.outer) > lim && cur.inner.children.length > (table && cur.inner.rows && cur.inner.rows[0] && cur.inner.rows[0].querySelector('th') ? 2 : 1)){
        cur = put(); panel.insertBefore(cur.outer, el); parts.push(cur.outer); cur.inner.append(r); lim = H;
      }
    }
    el.remove(); return parts;
  }
  // mixer strips: as many per page as fit the width
  function splitWidth(el, W){
    const kids = [...el.children]; if (kids.length < 2) return [el];
    const parts = []; let cur = el.cloneNode(false); panel.insertBefore(cur, el); parts.push(cur);
    for (const k of kids){ cur.append(k); if (cur.scrollWidth > W + 1 && cur.children.length > 1){ cur = el.cloneNode(false); panel.insertBefore(cur, el); parts.push(cur); cur.append(k); } }
    el.remove(); return parts;
  }
  function paginate(){
    if (panel.style.display === 'none' || !panel.clientHeight) return;
    const H = panel.clientHeight - PAD, W = panel.clientWidth - 16;
    let blocks = [...panel.children];
    for (const b of blocks) b.classList.remove('pgx');
    const out = [];
    for (const b of blocks){
      if (b.classList.contains('mixer') && b.scrollWidth > W + 1){ out.push(...splitWidth(b, W)); continue; }
      out.push(b);
    }
    // pour into numbered pages; a long table / grid / list is split so its first part fills the rest of the page
    const splittable = b => b.tagName === 'TABLE' || b.classList.contains('grid') || b.classList.contains('knobs') || b.classList.contains('steps');
    let pg = 0, used = 0;
    const place = b => { const hgt = outerH(b); if (used > 0 && used + hgt > H){ pg++; used = 0; } if (hgt > H){ b.style.zoom = Math.max(0.4, (parseFloat(b.style.zoom) || 1) * H / hgt).toFixed(3); } b.dataset.pg = pg; used += outerH(b); };
    for (const b of out){
      // too wide: shrink until it fits (a table's minimum width changes with its zoom, so measure again)
      if (!b.classList.contains('row')) for (let k = 0; k < 4; k++){
        const w = Math.max(b.scrollWidth * (parseFloat(b.style.zoom) || 1), b.getBoundingClientRect().width);
        if (w <= W + 1) break; b.style.zoom = Math.max(0.4, (parseFloat(b.style.zoom) || 1) * W / w).toFixed(3);
      }
      const hgt = outerH(b);
      if (used + hgt > H && splittable(b)){
        const room = H - used, parts = splitRows(b, H, room >= 70 ? room : H);
        if (room < 70 && used > 0){ pg++; used = 0; }
        for (const part of parts) place(part);
      } else place(b);
    }
    Lay.pages = pg + 1;
    pageOf[view] = Math.min(pageOf[view] || 0, pg);
    applyPage();
  }
  function applyPage(){
    const n = Lay.pages || 1, p = pageOf[view] || 0;
    for (const b of panel.children) b.classList.toggle('pgx', +(b.dataset.pg || 0) !== p);
    $('#pgNum').textContent = n > 1 ? (p + 1) + ' / ' + n : '';
    $('#pgPrev').style.visibility = $('#pgNext').style.visibility = n > 1 ? 'visible' : 'hidden';
  }
  function turn(d){ const n = Lay.pages || 1; pageOf[view] = Math.max(0, Math.min(n - 1, (pageOf[view] || 0) + d)); applyPage(); }
  $('#pgPrev').onclick = () => turn(-1); $('#pgNext').onclick = () => turn(1);
  // swipe between numbered pages (not on a control)
  let sx = null, sy = 0;
  panel.addEventListener('pointerdown', e => { sx = e.target.closest('button,input,select,textarea,td,th,.vf,.strip') ? null : e.clientX; sy = e.clientY; });
  panel.addEventListener('pointerup', e => { if (sx === null) return; const dx = e.clientX - sx; sx = null; if (Math.abs(dx) > 50 && Math.abs(dx) > Math.abs(e.clientY - sy)) turn(dx < 0 ? 1 : -1); });

  // while ZOOM is on the lens swallows clicks outside it: the rail's keys still work, on the finger lifting
  rail.addEventListener('pointerup', e => {
    if (!(window.OmegaLoupe && OmegaLoupe.active)) return;
    const b = e.target.closest('button'); if (b && b.id !== 'bZoom' && b.onclick) b.onclick(e);
  });
  let rt = 0;
  const onResize = () => { clearTimeout(rt); rt = setTimeout(() => { layout(); if (Lay.onShow) Lay.onShow(view); }, 60); };
  addEventListener('resize', onResize);
  addEventListener('orientationchange', () => setTimeout(onResize, 250));
  if (window.visualViewport) visualViewport.addEventListener('resize', onResize);
  window.Lay = {layout, paginate, keys, go, turn, get view(){ return view; }, pages:1, onShow:null};
})();
