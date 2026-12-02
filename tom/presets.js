/* Presets: kits, REV7 programs, TC 2290 programs, demo patterns and songs (original patterns, written for this app). */
const TOMP = (() => {
  // MIDI note -> voice, from the v1.6 firmware table at 0x343F (notes 35..60; 0xFF = unused)
  const NOTE_MAP = {35:0, 36:0, 37:7, 38:1, 39:7, 40:1, 41:2, 42:5, 43:2, 44:5, 45:3, 46:4, 47:3, 48:8, 49:6, 50:9, 51:6, 52:10, 53:11, 55:12, 57:13, 59:14, 60:15};
  const OUT_NOTE = [36, 38, 41, 45, 46, 42, 49, 39, 48, 50, 52, 53, 55, 57, 59, 60];
  // quantize (Error Correct) values from the firmware at 0x33B0: note divisions and their tick counts at 24 PPQ
  const EC = [2, 4, 6, 8, 12, 16, 24, 32, 48, 96];

  const kitBase = () => Array.from({length:16}, (_, i) => ({tn:16, vol:7, pan:1, rev:false, rs:0, ts:0}));
  const KITS = {
    'Factory': {},
    'Stereo spread': {pan:{2:0, 3:2, 4:2, 5:2, 6:0, 7:0}},
    'Big room': {rs:{0:.08, 1:.45, 2:.35, 3:.35, 7:.4}, ts:{1:.1}, tn:{1:15}},
    'Low and slow': {tn:{0:12, 1:13, 2:12, 3:12, 4:14, 5:14, 6:13, 7:14}},
    'Tight and high': {tn:{0:19, 1:20, 2:20, 3:20, 4:18, 5:18, 6:17, 7:19}, vol:{4:6, 5:6}},
    'Reverse cymbal': {rev:{6:true}, rs:{6:.3}},
    'Dub': {rs:{1:.3, 7:.2}, ts:{1:.45, 7:.5, 5:.15}, tn:{1:14}},
    'Electro': {tn:{0:13, 1:18, 2:22, 3:20, 7:17}, pan:{2:0, 3:2}, ts:{7:.3}},
    'Lo-fi crunch': {tn:{0:10, 1:11, 2:10, 3:11, 4:12, 5:12, 6:11, 7:11}}
  };
  function kit(name){
    const k = kitBase(), d = KITS[name] || {};
    for (const f of ['tn', 'vol', 'pan', 'rev', 'rs', 'ts']) if (d[f]) for (const [i, v] of Object.entries(d[f])) k[i][f] = v;
    for (let i = 0; i < 8; i++) if (!d.rs || d.rs[i] == null) k[i].rs = k[i].rs || ([0, 1, 7].includes(i) ? 0.12 : 0.05);
    return k;
  }

  const REV7 = {
    '1 Rev1 Hall':     {type:'hall', rt:2.6, hf:.55, pre:30, size:1.45, er:.45, rev:.8, diff:.72, hpf:80, lpf:8500, gate:false, erScale:1},
    '2 Rev2 Room':     {type:'room', rt:1.1, hf:.7, pre:8, size:.7, er:.6, rev:.6, diff:.65, hpf:60, lpf:10000, gate:false, erScale:1},
    '3 Rev3 Vocal':    {type:'hall', rt:1.8, hf:.5, pre:25, size:1.05, er:.4, rev:.75, diff:.7, hpf:120, lpf:7500, gate:false, erScale:.8},
    '4 Rev4 Plate':    {type:'plate', rt:2.0, hf:.8, pre:2, size:.9, er:.3, rev:.85, diff:.78, hpf:100, lpf:11000, gate:false, erScale:1},
    '5 Early Ref 1':   {type:'hall', rt:.4, hf:.6, pre:5, size:.6, er:1, rev:.12, diff:.5, hpf:60, lpf:10000, gate:false, erScale:1},
    '6 Early Ref 2':   {type:'random', rt:.5, hf:.6, pre:10, size:.6, er:1, rev:.15, diff:.5, hpf:60, lpf:10000, gate:false, erScale:1.3},
    '7 Gate Reverb':   {type:'gate', rt:1.6, hf:.7, pre:3, size:1.1, er:.9, rev:.7, diff:.75, hpf:80, lpf:10000, gate:true, thr:-34, hold:230, erScale:1},
    '8 Reverse Gate':  {type:'reverse', rt:.3, hf:.7, pre:5, size:.5, er:1, rev:.1, diff:.6, hpf:80, lpf:10000, gate:false, erScale:6},
    '9 Big Snare':     {type:'hall', rt:3.4, hf:.45, pre:40, size:1.8, er:.35, rev:.9, diff:.75, hpf:150, lpf:7000, gate:false, erScale:1.2},
    '10 Ambience':     {type:'room', rt:.6, hf:.8, pre:0, size:.5, er:.8, rev:.4, diff:.6, hpf:60, lpf:12000, gate:false, erScale:.7},
    '11 Tight Gate':   {type:'gate', rt:1.0, hf:.8, pre:0, size:.8, er:1, rev:.6, diff:.7, hpf:100, lpf:11000, gate:true, thr:-30, hold:120, erScale:.6},
    '12 Cathedral':    {type:'hall', rt:7.5, hf:.4, pre:60, size:2.2, er:.3, rev:.95, diff:.8, hpf:60, lpf:6500, gate:false, erScale:1.6}
  };
  for (const v of Object.values(REV7)) v.level = 0.8;
  const TC2290 = {
    'Slapback':        {timeL:95, timeR:110, sync:'', fb:.1, pp:false, hicut:5000, locut:150, mdepth:0, mrate:.5, duck:.2, thr:-24, release:120, level:.45},
    'Dynamic 1/8 dot': {sync:'1/8d', fb:.4, pp:false, hicut:5500, locut:150, mdepth:1.5, mrate:.4, duck:.8, thr:-28, release:350, level:.6},
    'Ping pong 1/8':   {sync:'1/8', fb:.45, pp:true, hicut:6000, locut:200, mdepth:0, mrate:.5, duck:.4, thr:-26, release:250, level:.55},
    'Chorus delay':    {timeL:18, timeR:26, sync:'', fb:.15, pp:false, hicut:9000, locut:80, mdepth:4, mrate:.8, duck:0, thr:-24, release:200, level:.5},
    'Flanger':         {timeL:2, timeR:3, sync:'', fb:.7, pp:false, hicut:12000, locut:40, mdepth:3, mrate:.25, duck:0, thr:-24, release:200, level:.5},
    'Dub 1/4':         {sync:'1/4', fb:.65, pp:true, hicut:3000, locut:300, mdepth:1, mrate:.3, duck:.3, thr:-24, release:500, level:.6},
    'Doubler':         {timeL:28, timeR:41, sync:'', fb:0, pp:false, hicut:10000, locut:100, mdepth:1.2, mrate:1.1, duck:0, thr:-24, release:200, level:.5},
    'Dynamic 1/4':     {sync:'1/4', fb:.35, pp:false, hicut:6500, locut:120, mdepth:.8, mrate:.5, duck:.9, thr:-30, release:600, level:.65},
    'Triplet echo':    {sync:'1/8t', fb:.4, pp:true, hicut:5000, locut:200, mdepth:.6, mrate:.4, duck:.5, thr:-26, release:300, level:.55},
    'Long space':      {timeL:1200, timeR:1600, sync:'', fb:.55, pp:false, hicut:3500, locut:250, mdepth:2, mrate:.2, duck:.6, thr:-26, release:900, level:.5}
  };

  for (const v of Object.values(TC2290)){ if (v.timeL == null) v.timeL = 375; if (v.timeR == null) v.timeR = 500; }
  // pattern helper: rows {voice: 'x..x' strings}; each char one step; digits 1-7 = level, x = 7, o = 5, '.' rest
  function pat(meas, sig, steps, rows){
    const ppm = sig[0] * (96 / sig[1]), stepT = ppm / steps, ev = [];      // 24 PPQ: a whole note is 96 ticks
    for (const [v, s] of Object.entries(rows)){
      const str = s.replace(/\s/g, '');
      for (let k = 0; k < str.length; k++){ const c = str[k]; if (c === '.') continue;
        const l = c === 'x' ? 7 : c === 'o' ? 5 : +c; ev.push({t:Math.round(k * stepT), i:+v, l}); }
    }
    ev.sort((a, b) => a.t - b.t || a.i - b.i);
    return {meas, sig:sig.slice(), ev};
  }
  const B = 0, S = 1, T1 = 2, T2 = 3, OH = 4, CH = 5, CR = 6, CL = 7;
  function demoPatterns(){
    const P = new Array(100).fill(null);
    P[0] = pat(1, [4, 4], 16, {[B]:'x.......x.x.....', [S]:'....x.......x...', [CH]:'x.o.x.o.x.o.x.o.'});
    P[1] = pat(1, [4, 4], 16, {[B]:'x..x..x...x..x..', [S]:'....x..3.3..x...', [CH]:'xooxoxooxooxoxoo', [OH]:'..............x.'});
    P[2] = pat(2, [4, 4], 16, {[B]:'x.....x...x..... x.....x.x.x.....', [S]:'....x.......x... ....x.......x..x', [CH]:'x.x.x.x.x.x.x.x. x.x.x.x.x.x.x...', [OH]:'................ ..............x.', [CL]:'....x.......x... ....x.......x...'});
    P[3] = pat(1, [12, 8], 12, {[B]:'x.....x..x..', [S]:'...x.....x..', [CH]:'x.ox.ox.ox.o'});
    P[4] = pat(1, [4, 4], 16, {[B]:'x...x...x...x...', [S]:'....x.......x...', [OH]:'..x...x...x...x.', [CH]:'x...x...x...x...', [CL]:'....x.......x...'});
    P[5] = pat(1, [4, 4], 16, {[B]:'x.........x.....', [S]:'........x.......', [CH]:'x.x.x.x.x.x.x.x.'});
    P[6] = pat(1, [4, 4], 16, {[B]:'x......x..x.....', [S]:'....x.......x..3', [CH]:'x.o.x.o.x.oxx.o.', [OH]:'.......o........'});
    P[7] = pat(1, [4, 4], 16, {[S]:'....5.5.6.6.xxxx', [T1]:'x.x.............', [T2]:'....x.x.x.x.....', [B]:'x...........x...', [CR]:'................'});
    P[8] = pat(1, [4, 4], 16, {[B]:'x...x...x...x...', [OH]:'..x...x...x...x.', [CL]:'....x.......x...', [CH]:'.x.x.x.x.x.x.x.x'});
    P[9] = pat(1, [4, 4], 16, {[B]:'x..x....x..x....', [8]:'..x..x....x..x..', [9]:'x.....x...x.....', [10]:'....x.......x...', [11]:'x.x.x.x.x.x.x.x.', [CH]:'x.x.x.x.x.x.x.x.'});
    P[10] = pat(1, [4, 4], 16, {[B]:'x.......x.......', [S]:'....x.......x...', [CR]:'x...............', [CH]:'..x...x...x...x.'});
    P[11] = pat(1, [3, 4], 12, {[B]:'x...........', [S]:'....x...x...', [CH]:'x.x.x.x.x.x.'});
    return P;
  }
  function demoSongs(){
    const S = new Array(100).fill(null);
    S[0] = {tempo:112, human:0, steps:[{k:'p', n:10}, {k:'start'}, {k:'p', n:0}, {k:'p', n:0}, {k:'p', n:0}, {k:'p', n:7}, {k:'end', n:2}, {k:'p', n:1}, {k:'p', n:1}, {k:'p', n:1}, {k:'p', n:7}, {k:'p', n:10}]};
    S[1] = {tempo:126, human:10, steps:[{k:'p', n:8}, {k:'p', n:8}, {k:'p', n:4}, {k:'p', n:4}, {k:'tempo', v:128}, {k:'p', n:2}, {k:'p', n:7}, {k:'vol', v:6}, {k:'p', n:8}]};
    S[2] = {tempo:96, human:20, steps:[{k:'start'}, {k:'p', n:6}, {k:'p', n:6}, {k:'p', n:6}, {k:'p', n:5}, {k:'end', n:4}]};
    return S;
  }
  return {NOTE_MAP, OUT_NOTE, EC, KITS, kit, REV7, TC2290, pat, demoPatterns, demoSongs};
})();
