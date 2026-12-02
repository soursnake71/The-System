/* TOM sound ROMs: zip reader, cartridge header parser, AM6070 companding law.

   Cartridge format (worked out from the v1.6 firmware loader at 0x08C9-0x0954 and checked on all 16 carts):
   - A cart is two 32 KB chips, CS6 (I610) then CS3 (I611). Each chip starts with a header that the CPU reads
     one nibble at a time on D0-D3 (port 0x82, address counter cleared by OUT 0xA6 and stepped by OUT 0xAE), so only
     the low nibble of every second byte counts. The first nibble is skipped by the counter, then:
       5, A            magic
       N               number of sounds in this chip
       N x 9 nibbles   start (4 nibbles, little-endian, word address), length (4 nibbles, words), flags (1 nibble)
   - Word addresses: byte = 2 x word. The firmware ORs the chip number into bits 14-15 (0x81A2 = C0/80/40/00),
     so a chip-1 header that already holds bit 14 (the 8-sound single-chip carts) points into the second chip.
   - Sample data: 8-bit sign/magnitude, 3-bit chord + 4-bit step (AM6070 mu-law companding DAC), so 13-bit range.
     Each sound ends with a run of 0x00 bytes (silence at the DAC). */
const TOMROM = (() => {
  // AM6070: out = sign * (((2*step + 33) << chord) - 33), full scale 8031
  const LAW = new Float32Array(256);
  for (let b = 0; b < 256; b++){ const m = b & 127, ch = m >> 4, st = m & 15; LAW[b] = (b & 128 ? -1 : 1) * ((((2 * st + 33) << ch) - 33) / 8031); }

  // TOM16.bin slot order, from comb.bat in the Tauntek v1.6 package (slot 10 is two 32 KB carts)
  const SLOTS = [
    ['TOMinbth', 'SCI Internal'], ['bas8bth', 'SCI Basic'], ['lat8bth', 'SCI Latin'], ['cntp7bth', 'SCI Contemporary'],
    ['spef8bth', 'SCI Special FX'], ['dwrckbth', 'Drumware Rock'], ['dwtchbth', 'Drumware Tech'], ['dwpc3bth', 'Drumware Perc 3'],
    ['dworcbth', 'Drumware Orchestra'], ['dwhipbth', 'Drumware Hip'], ['dw80832k+TR8OHcs3', 'Drumware 808 + 808 OH'], ['alt8bth', 'Alt 8'],
    ['TR909bth', 'TR-909'], ['cr78Bbth', 'CR-78 B'], ['cr78Abth', 'CR-78 A'], ['TR606bth', 'TR-606']];
  const INTERNAL = ['Bass', 'Snare', 'Tom 1', 'Tom 2', 'Open Hat', 'Closed Hat', 'Crash', 'Claps'];

  function chipHeader(img, base){
    const nib = k => img[base + 1 + 2 * k] & 15;          // skipped nibble at byte 1, magic at 3,5
    if (nib(1) !== 5 || nib(2) !== 10) return null;
    const n = nib(3), out = []; let p = 4;
    for (let i = 0; i < n; i++, p += 9){
      const w = (o, k) => nib(o) | nib(o + 1) << 4 | nib(o + 2) << 8 | nib(o + 3) << 12;
      out.push({start:w(p), len:w(p + 4), flags:nib(p + 8)});
    }
    return out;
  }
  // parse one 64 KB cart image -> [{bytes:Uint8Array, flags, start, len}]
  function parseCart(img){
    const sounds = [];
    for (let chip = 0; chip < 2; chip++){
      const base = chip * 0x8000; if (base >= img.length) break;
      const h = chipHeader(img, base); if (!h) continue;
      for (const e of h){
        const word = e.start | (chip << 14), a = word * 2, len = Math.min(e.len * 2, img.length - a);
        if (a >= img.length || len <= 0) continue;
        let end = len; while (end > 8 && (img[a + end - 1] === 0 || img[a + end - 1] === 0x80)) end--;   // trim the silent tail
        sounds.push({bytes:img.slice(a, a + Math.min(len, end + 4)), flags:e.flags, start:a, len});
      }
    }
    return sounds;
  }

  // minimal zip reader (store + deflate via DecompressionStream)
  async function unzip(buf){
    try { return await unzipRaw(buf); } catch(e){ throw new Error(e.message === 'Not a zip file' ? e.message : 'Damaged zip file (' + e.message + ')'); }
  }
  async function unzipRaw(buf){
    const d = new Uint8Array(buf), dv = new DataView(buf), files = {};
    let e = d.length - 22; while (e >= 0 && dv.getUint32(e, true) !== 0x06054b50) e--;
    if (e < 0) throw new Error('Not a zip file');
    let p = dv.getUint32(e + 16, true); const n = dv.getUint16(e + 10, true);
    for (let i = 0; i < n; i++){
      if (dv.getUint32(p, true) !== 0x02014b50) break;
      const method = dv.getUint16(p + 10, true), csize = dv.getUint32(p + 20, true), nl = dv.getUint16(p + 28, true), xl = dv.getUint16(p + 30, true), cl = dv.getUint16(p + 32, true), lo = dv.getUint32(p + 42, true);
      const name = new TextDecoder().decode(d.subarray(p + 46, p + 46 + nl)); p += 46 + nl + xl + cl;
      const ds = lo + 30 + dv.getUint16(lo + 26, true) + dv.getUint16(lo + 28, true), raw = d.subarray(ds, ds + csize);
      if (name.endsWith('/')) continue;
      if (method === 0) files[name] = raw.slice();
      else if (method === 8){ const s = new Blob([raw]).stream().pipeThrough(new DecompressionStream('deflate-raw')); files[name] = new Uint8Array(await new Response(s).arrayBuffer()); }
    }
    return files;
  }

  // Intel HEX -> bytes (EPROM programmer dumps)
  function parseHex(text){
    const out = []; let base = 0, top = 0;
    for (const line of text.split(/\r?\n/)){
      if (line[0] !== ':' || !/^:([0-9a-f]{2}){5,}\s*$/i.test(line)) continue;      // skip damaged records
      const b = line.trim().slice(1).match(/../g).map(x => parseInt(x, 16)), n = b[0], addr = b[1] << 8 | b[2], ty = b[3];
      if (b.length < n + 5) continue;
      if (ty === 0){ for (let i = 0; i < n; i++){ out[base + addr + i] = b[4 + i]; } top = Math.max(top, base + addr + n); }
      else if (ty === 2) base = (b[4] << 8 | b[5]) << 4; else if (ty === 4) base = (b[4] << 8 | b[5]) << 16; else if (ty === 1) break;
    }
    if (top > 0x400000) throw new Error('HEX file addresses beyond 4 MB');
    const r = new Uint8Array(top).fill(0xFF); out.forEach((v, i) => { if (v != null) r[i] = v; }); return r;
  }
  const isChip = (img, base) => base < img.length && !!chipHeader(img, base);
  // raw headerless companded sound: trim erased (FF) / silent padding at the end
  function rawSound(img){ let e = img.length; while (e > 0 && (img[e - 1] === 0xFF || img[e - 1] === 0x00 || img[e - 1] === 0x80)) e--; return e > 32 ? img.slice(0, e + 4) : null; }

  /* files: {name: Uint8Array | string} -> {carts:[{id, name, file, sounds:[{bytes, name, flags}]}], firmware}
     Accepts: TOM16.bin bank (16 x 64 KB), any multiple of 64 KB (a bank of carts), 64 KB carts (CS6 + CS3),
     single 32 KB chips (paired again when named cs6/cs3 or i610/i611), 8/16 KB chips, Intel HEX, and headerless raw
     sound dumps (8-bit AM6070 data). A '__meta.json' entry holds names for user-built carts. */
  function build(files){
    let meta = {}; try { meta = JSON.parse(files['__meta.json'] || '{}'); } catch(e){}
    const known = {}; for (const [f, nm] of SLOTS) known[f.toLowerCase()] = nm; known['dw80832k'] = 'Drumware 808'; known['tr8ohcs3'] = '808 Open Hat';
    const carts = [], raws = []; let firmware = null;
    const add = (id, name, file, img) => {
      const sounds = parseCart(img); if (!sounds.length) return false;
      const m = meta[id] || {};
      carts.push({id, name:m.name || name, file, user:!!m.user, sounds:sounds.slice(0, 8).map((x, i) => ({...x, name:(m.sounds && m.sounds[i]) || (file === 'TOMinbth' ? INTERNAL[i] : 'Sound ' + (i + 1))}))});
      return true;
    };
    const imgs = [];
    for (const [k, v] of Object.entries(files)){
      if (k === '__meta.json') continue;
      let img = v; if (typeof v === 'string') continue;
      const name = k.split('/').pop(), base = name.replace(/\.(bin|rom|hex|raw|snd|ic\d+|u\d+)$/i, ''), lb = base.toLowerCase();
      if (/\.hex$/i.test(name)) img = parseHex(new TextDecoder().decode(v));
      if (/\.(txt|bat|md|pdf|jpg|png)$/i.test(name)) continue;
      if (lb === 'tomv16' || (img.length === 0x4000 && img[0] === 0xED && img[1] === 0x56)){ firmware = img; continue; }
      imgs.push({key:k, base, lb, img});
    }
    // pair separate chip dumps of one cart
    const chipTag = /[\s_.-]*(cs ?6|cs ?3|i ?610|i ?611)$/i;
    const pairs = {};
    for (const x of imgs) if (x.img.length <= 0x8000 && chipTag.test(x.lb) && !known[x.lb]){ const root = x.lb.replace(chipTag, ''), hi = /3|611/.test(x.lb.match(chipTag)[1]); (pairs[root] = pairs[root] || {})[hi ? 'b' : 'a'] = x; x.paired = root; }
    for (const [root, pr] of Object.entries(pairs)){
      const img = new Uint8Array(0x10000).fill(0xFF); if (pr.a) img.set(pr.a.img.subarray(0, 0x8000)); if (pr.b) img.set(pr.b.img.subarray(0, 0x8000), 0x8000);
      const nm = (pr.a || pr.b).base.replace(chipTag, '');
      if (!add('pair:' + root, known[root] || nm, nm, img)) [pr.a, pr.b].forEach(x => x && (x.paired = null));
    }
    for (const x of imgs){
      if (x.paired) continue;
      const {img, lb, base, key} = x;
      if (img.length >= 0x20000 && img.length % 0x10000 === 0){
        const isTom16 = lb === 'tom16' && img.length === 0x100000;
        for (let s = 0; s < img.length / 0x10000; s++){
          const c = img.subarray(s * 0x10000, (s + 1) * 0x10000);
          if (isTom16 && s === 10){ add(key + '#10a', 'Drumware 808', 'dw80832k', c.subarray(0, 0x8000)); add(key + '#10b', '808 Open Hat', 'TR8OHcs3', c.subarray(0x8000)); continue; }
          add(key + '#' + s, isTom16 ? SLOTS[s][1] : base + ' #' + (s + 1), isTom16 ? SLOTS[s][0] : base, c);
        }
        continue;
      }
      if (isChip(img, 0) || isChip(img, 0x8000)){ add(key, known[lb] || base, base, img); continue; }
      const r = rawSound(img); if (r) raws.push({key, name:base, bytes:r});
    }
    for (let i = 0; i < raws.length; i += 8){
      const grp = raws.slice(i, i + 8);
      carts.push({id:'raw:' + grp[0].key, name:'Raw sounds' + (raws.length > 8 ? ' ' + (i / 8 + 1) : ''), file:'raw', raw:true, sounds:grp.map(r => ({bytes:r.bytes, name:r.name, flags:0}))});
    }
    // internal set first, then the TOM16 order, then the rest as loaded
    const order = c => { const k = SLOTS.findIndex(([f]) => f === c.file || f.startsWith(c.file + '+') || f.endsWith('+' + c.file)); return c.file === 'TOMinbth' ? -1 : k >= 0 ? k : 100 + (c.user ? 50 : 0); };
    const seen = new Set(), uniq = [];
    for (const c of carts.sort((a, b) => order(a) - order(b))){ const sig = c.sounds.map(s => s.bytes.length + ':' + Array.from(s.bytes.subarray(0, 24)).join('.')).join(','); if (seen.has(sig)) continue; seen.add(sig); uniq.push(c); }
    return {carts:uniq, firmware};
  }

  // linear (-1..1) -> AM6070 byte, nearest code
  const SORTED = [...LAW.keys()].sort((a, b) => LAW[a] - LAW[b]);
  function encode(x){
    let lo = 0, hi = 255; while (hi - lo > 1){ const m = (lo + hi) >> 1; if (LAW[SORTED[m]] < x) lo = m; else hi = m; }
    const a = SORTED[lo], b = SORTED[hi]; return Math.abs(LAW[a] - x) <= Math.abs(LAW[b] - x) ? a : b;
  }
  const CHIP_DATA = 0x8000 - 0x100;
  // build a 64 KB cart image (CS6 then CS3) from up to 8 companded sounds, with headers the firmware reads
  function makeCart(list){
    const img = new Uint8Array(0x10000), L = list.slice(0, 8).map(b => ({b, len:Math.min(b.length + (b.length & 1), CHIP_DATA)}));
    const sum = a => a.reduce((x, e) => x + e.len, 0);
    // keep the order (chip 0 then chip 1, as the firmware numbers the voices); reorder only if no split fits
    let chips = null;
    for (let k = L.length; k >= 0 && !chips; k--) if (sum(L.slice(0, k)) <= CHIP_DATA && sum(L.slice(k)) <= CHIP_DATA) chips = [L.slice(0, k), L.slice(k)];
    if (!chips){ chips = [[], []]; for (const e of [...L].sort((x, y) => y.len - x.len)){ const c = sum(chips[0]) + e.len <= CHIP_DATA ? 0 : sum(chips[1]) + e.len <= CHIP_DATA ? 1 : -1; if (c < 0) throw new Error(`Cart full: these sounds take ${sum(L)} bytes, a cart holds ${2 * CHIP_DATA} (2 chips x ${CHIP_DATA}). Swap a long sound for a shorter one.`); chips[c].push(e); } makeCart.reordered = true; } else makeCart.reordered = false;
    for (let c = 0; c < 2; c++){
      const base = c * 0x8000, nib = [0, 5, 10, chips[c].length]; let at = 0x100;
      for (const e of chips[c]){ e.at = at; at += e.len; const w = e.at >> 1, l = e.len >> 1; for (const v of [w, l]) for (let k = 0; k < 4; k++) nib.push(v >> (4 * k) & 15); nib.push(0); }
      nib.forEach((n, k) => { img[base + 1 + 2 * k] = n; });
      for (const e of chips[c]) img.set(e.b.subarray(0, e.len), base + e.at);
    }
    return img;
  }
  // mono Float32Array at the voice clock -> companded bytes, silent tail
  function encodeSound(f32, maxBytes = CHIP_DATA - 8){
    const n = Math.min(f32.length, maxBytes), out = new Uint8Array(n + 4);
    for (let i = 0; i < n; i++) out[i] = encode(Math.max(-1, Math.min(1, f32[i])));
    return out;
  }

  // IndexedDB persistence of the raw files (never uploaded anywhere)
  const DB = 'tom-roms';
  const idb = () => new Promise((res, rej) => { const r = indexedDB.open(DB, 1); r.onupgradeneeded = () => r.result.createObjectStore('f'); r.onsuccess = () => res(r.result); r.onerror = () => rej(r.error); });
  async function save(files){ const db = await idb(); return new Promise((res, rej) => { const t = db.transaction('f', 'readwrite'); t.objectStore('f').put(files, 'files'); t.oncomplete = res; t.onerror = () => rej(t.error); }); }
  async function load(){ try { const db = await idb(); return await new Promise(res => { const r = db.transaction('f').objectStore('f').get('files'); r.onsuccess = () => res(r.result || null); r.onerror = () => res(null); }); } catch(e){ return null; } }
  async function clear(){ const db = await idb(); return new Promise(res => { const t = db.transaction('f', 'readwrite'); t.objectStore('f').delete('files'); t.oncomplete = res; }); }

  const AUDIO = /\.(wav|wave|aif|aiff|aifc|mp3|ogg|oga|opus|flac|m4a|aac|webm|caf)$/i;
  // -> {files: ROM images, audio: [{name, buf}]}
  async function fromFileList(list){
    const files = {}, audio = [];
    for (const f of list){
      const buf = await f.arrayBuffer();
      if (/\.zip$/i.test(f.name)){ for (const [k, v] of Object.entries(await unzip(buf))){ if (AUDIO.test(k)) audio.push({name:k.split('/').pop(), buf:v.buffer.slice(v.byteOffset, v.byteOffset + v.length)}); else files[k] = v; } }
      else if (AUDIO.test(f.name) || (f.type && f.type.startsWith('audio/'))) audio.push({name:f.name, buf});
      else files[f.name] = new Uint8Array(buf);
    }
    return {files, audio};
  }
  return {LAW, SLOTS, INTERNAL, parseCart, chipHeader, unzip, build, save, load, clear, fromFileList, makeCart, encodeSound, encode, parseHex};
})();
