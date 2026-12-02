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

  // files: {name: Uint8Array} -> carts [{name, file, sounds}]
  function build(files){
    const byBase = {}; for (const [k, v] of Object.entries(files)){ const b = k.split('/').pop().replace(/\.bin$/i, ''); byBase[b.toLowerCase()] = v; }
    let slots = [];
    const big = byBase['tom16'];
    if (big && big.length >= 0x100000){
      for (let s = 0; s < 16; s++){
        const img = big.subarray(s * 0x10000, (s + 1) * 0x10000);
        if (s === 10){ slots.push({name:'Drumware 808', file:'dw80832k', img:img.subarray(0, 0x8000)}); slots.push({name:'808 Open Hat', file:'TR8OHcs3', img:img.subarray(0x8000)}); }
        else slots.push({name:SLOTS[s][1], file:SLOTS[s][0], img});
      }
    } else {
      for (const [f, nm] of SLOTS){
        if (f.includes('+')){ const [a, b] = f.split('+'); if (byBase[a.toLowerCase()]) slots.push({name:'Drumware 808', file:a, img:byBase[a.toLowerCase()]}); if (byBase[b.toLowerCase()]) slots.push({name:'808 Open Hat', file:b, img:byBase[b.toLowerCase()]}); continue; }
        if (byBase[f.toLowerCase()]) slots.push({name:nm, file:f, img:byBase[f.toLowerCase()]});
      }
      // any other cart-looking images
      for (const [b, img] of Object.entries(byBase)) if (!slots.some(s => s.file.toLowerCase() === b) && (img.length === 0x10000 || img.length === 0x8000) && b !== 'tomv16' && b !== 'tom16') slots.push({name:b, file:b, img});
    }
    const carts = [];
    for (const s of slots){
      // single 32 KB carts holding CS3 only: put the image in the second chip position
      let img = s.img;
      if (img.length === 0x8000 && !chipHeader(img, 0)) continue;
      const sounds = parseCart(img);
      if (sounds.length) carts.push({name:s.name, file:s.file, sounds:sounds.map((x, i) => ({...x, name:s.file === 'TOMinbth' ? INTERNAL[i] || 'Sound ' + (i + 1) : 'Sound ' + (i + 1)}))});
    }
    const fw = byBase['tomv16'] || null;
    return {carts, firmware:fw};
  }

  // IndexedDB persistence of the raw files (never uploaded anywhere)
  const DB = 'tom-roms';
  const idb = () => new Promise((res, rej) => { const r = indexedDB.open(DB, 1); r.onupgradeneeded = () => r.result.createObjectStore('f'); r.onsuccess = () => res(r.result); r.onerror = () => rej(r.error); });
  async function save(files){ const db = await idb(); return new Promise((res, rej) => { const t = db.transaction('f', 'readwrite'); t.objectStore('f').put(files, 'files'); t.oncomplete = res; t.onerror = () => rej(t.error); }); }
  async function load(){ try { const db = await idb(); return await new Promise(res => { const r = db.transaction('f').objectStore('f').get('files'); r.onsuccess = () => res(r.result || null); r.onerror = () => res(null); }); } catch(e){ return null; } }
  async function clear(){ const db = await idb(); return new Promise(res => { const t = db.transaction('f', 'readwrite'); t.objectStore('f').delete('files'); t.oncomplete = res; }); }

  async function fromFileList(list){
    const files = {};
    for (const f of list){
      const buf = await f.arrayBuffer();
      if (/\.zip$/i.test(f.name)) Object.assign(files, await unzip(buf)); else files[f.name] = new Uint8Array(buf);
    }
    return files;
  }
  return {LAW, SLOTS, INTERNAL, parseCart, chipHeader, unzip, build, save, load, clear, fromFileList};
})();
