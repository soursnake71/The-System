/* Pro One presets. Each is the default panel (params.js) with the changes listed; on/off switches take true / false
   here (stored as 0 = on, the top position). Names marked (style) are sounds in the manner of well-known records and players,
   made from scratch on this model: they are not copies of anyone's patches or transcriptions of their parts.
   Each sound also comes with FX variants (bank B), and some carry a sequence (seq: two lists of steps,
   'C2' note, '.' rest, '!' accent, '~' tie into the next step) and a tempo.
   tools/gen.mjs turns this list into plugins/proone/Presets.inc for the VST3. */
import { PARAMS, P, defaults } from './params.js';

const ROUTE = {wh: 0, off: 1, dir: 2};

// short names used below
const saw = {aSaw: true, aPul: false}, sq = {aSaw: false, aPul: true, aPW: .5}, both = {aSaw: true, aPul: true};
const bsaw = {bSaw: true, bTri: false, bPul: false}, btri = {bSaw: false, bTri: true, bPul: false}, bsq = {bSaw: false, bTri: false, bPul: true};
const lfoTri = {lfoSaw: false, lfoTri: true, lfoSq: false}, lfoSq = {lfoSaw: false, lfoTri: false, lfoSq: true}, lfoSaw = {lfoSaw: true, lfoTri: false, lfoSq: false};
const pluck = {fA: 0, fS: 0, aA: 0, aS: 0};
const R = (...o) => Object.assign({}, ...o);

/* [name, category, settings, extra] */
const LIST = [
  // ---------------- BASS ----------------
  ['Pro Bass', 'Bass', R(saw, bsq, {aOct: 1, bOct: 0, mixA: .8, mixB: .6, cut: .28, res: .3, fenv: .5, fD: .35, fS: .15, aD: .5, aS: .8, aR: .15})],
  ['Fat Sub Square', 'Bass', R(sq, bsq, {aOct: 0, bOct: 1, bFreq: .503, mixA: .9, mixB: .7, cut: .22, res: .1, fenv: .3, fD: .4, fS: .4})],
  ['Pluck Bass', 'Bass', R(saw, pluck, {aOct: 1, cut: .2, res: .45, fenv: .62, fD: .22, aD: .35, aR: .1})],
  ['Rubber Band', 'Bass', R(saw, bsaw, {aOct: 1, bOct: 1, bFreq: .51, mixB: .7, cut: .18, res: .62, fenv: .55, fD: .3, fS: .1, glide: .25, glAuto: true})],
  ['Sync Punch Bass', 'Bass', R(saw, bsaw, {sync: true, aOct: 2, aFreq: .62, bOct: 1, mixA: .9, mixB: .3, cut: .3, res: .3, fenv: .5, fD: .25, fS: .1, feAmt: .55, toAF: 'dir', feWh: false})],
  ['Electro Thump', 'Bass', R(sq, pluck, {aOct: 0, aPW: .35, cut: .25, res: .5, fenv: .7, fD: .18, aD: .4, aR: .08, mixN: .05})],
  ['Acid Pro', 'Bass', R(saw, pluck, {aOct: 1, cut: .2, res: .82, fenv: .6, fD: .28, aD: .4, glide: .2, glAuto: true, retrig: false})],
  ['Deep Round', 'Bass', R(btri, {aSaw: false, aPul: false, mixA: 0, bOct: 0, bKbd: true, mixB: 1, cut: .3, res: .05, fenv: .1, aD: .6, aS: .9})],
  ['Funk Finger', 'Bass', R(sq, {aOct: 1, aPW: .3, cut: .3, res: .2, fenv: .4, fD: .25, fS: .2, aD: .35, aS: .4, aR: .1})],
  ['Growl Bass', 'Bass', R(saw, bsaw, {aOct: 1, bOct: 1, bFreq: .48, mixB: .8, cut: .24, res: .55, fenv: .35, fS: .5, lfoAmt: .35, lfoRate: .55, toFil: 'wh', lfoWh: true})],
  ['Wobble Wheel', 'Bass', R(saw, bsq, {aOct: 1, bOct: 0, mixB: .6, cut: .22, res: .6, fenv: .2, fS: .6, lfoAmt: .6, lfoRate: .5, ...lfoTri, toFil: 'wh', lfoWh: true})],
  ['Squelch', 'Bass', R(saw, pluck, {aOct: 1, cut: .15, res: .9, fenv: .75, fD: .3, aD: .4})],
  ['Moog-ish Bottom', 'Bass', R(saw, bsaw, {aOct: 0, bOct: 0, bFreq: .505, mixB: .9, cut: .26, res: .2, fenv: .45, fD: .45, fS: .3})],
  ['Short Blip Bass', 'Bass', R(sq, pluck, {aOct: 1, cut: .35, res: .3, fenv: .5, fD: .12, aD: .2, aR: .05})],
  ['Noise Kick Bass', 'Bass', R(sq, pluck, {aOct: 0, mixN: .3, cut: .3, res: .6, fenv: .8, fD: .15, aD: .3, feAmt: .4, toAF: 'dir', feWh: false})],
  ['PWM Bass', 'Bass', R(sq, bsaw, {bLo: true, bFreq: .35, bOct: 1, aOct: 1, aPW: .4, obAmt: .45, toAPW: 'dir', obWh: false, cut: .3, res: .25, fenv: .4, fD: .3, fS: .3})],
  ['Hollow Bass', 'Bass', R(sq, btri, {aOct: 1, aPW: .12, bOct: 0, mixB: .5, cut: .32, res: .15, fenv: .3, fD: .3, fS: .3})],
  ['Slide Bass', 'Bass', R(saw, {aOct: 1, cut: .25, res: .5, fenv: .45, fD: .35, fS: .2, glide: .35, glAuto: true})],
  ['Dark Electro Bass', 'Bass', R(saw, bsq, {aOct: 1, bOct: 0, mixB: .5, cut: .16, res: .4, fenv: .35, fD: .5, fS: .2})],
  ['Saw Stack Bass', 'Bass', R(both, bsaw, {aOct: 1, bOct: 1, bFreq: .515, mixB: .85, cut: .3, res: .2, fenv: .4, fD: .35, fS: .3})],
  ['Tight 80s Bass', 'Bass', R(sq, {aOct: 1, aPW: .25, cut: .26, res: .35, fenv: .5, fD: .2, fS: .05, aD: .3, aS: .2, aR: .08})],
  ['Talking Bass', 'Bass', R(saw, {aOct: 1, cut: .2, res: .7, fenv: .2, fS: .5, feAmt: 0, lfoAmt: .5, ...lfoSq, lfoRate: .5, toFil: 'wh', lfoWh: true})],
  ['Bouncy Octave', 'Bass', R(sq, bsq, {aOct: 1, bOct: 2, mixB: .5, cut: .3, res: .3, fenv: .45, fD: .25, fS: .1, aD: .35, aS: .4})],
  ['FM Clank Bass', 'Bass', R(sq, bsq, {aOct: 1, bOct: 2, bFreq: .62, obAmt: .45, obWh: false, toAF: 'dir', cut: .35, res: .2, fenv: .4, fD: .25, fS: 0, aD: .3, aS: 0})],
  ['Detroit Bass', 'Bass', R(saw, bsaw, {aOct: 1, bOct: 1, bFreq: .51, mixB: .6, cut: .22, res: .58, fenv: .5, fD: .3, fS: .15, glide: .1, glAuto: true})],
  ['Minimal Pulse', 'Bass', R(sq, pluck, {aOct: 1, aPW: .2, cut: .3, res: .2, fenv: .3, fD: .15, aD: .25})],
  ['Bass Drum Bass', 'Bass', R(btri, {aSaw: false, aPul: false, mixA: 0, mixB: 1, bOct: 0, cut: .4, res: .1, fenv: .3, fD: .2, fS: 0, aD: .3, aS: 0, feAmt: .5, toBF: 'dir', feWh: false})],
  ['Reese-ish', 'Bass', R(saw, bsaw, {aOct: 1, bOct: 1, bFreq: .523, mixB: .9, cut: .3, res: .15, fenv: .1, fS: .9, aS: 1})],
  ['Pitch Drop Bass', 'Bass', R(saw, pluck, {aOct: 1, cut: .3, res: .4, fenv: .5, fD: .3, aD: .4, feAmt: .35, toAF: 'dir', feWh: false})],
  ['Unison Wall', 'Bass', R(both, bsaw, {aOct: 0, bOct: 0, bFreq: .51, mixB: 1, cut: .35, res: .1, fenv: .3, fD: .5, fS: .5, drift: .7})],

  // ---------------- LEAD ----------------
  ['Classic Lead', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .7, cut: .45, res: .3, fenv: .35, fD: .45, fS: .5, glide: .12, glAuto: true, lfoAmt: .15, toAF: 'wh', lfoWh: true, ...lfoTri, lfoRate: .55})],
  ['Square Lead', 'Lead', R(sq, {aOct: 2, cut: .55, res: .2, fenv: .2, fS: .7, glide: .1, glAuto: true})],
  ['Hollow Flute', 'Lead', R(sq, {aOct: 3, aPW: .12, cut: .4, res: .1, fenv: .15, aA: .25, aS: .9, aR: .35, lfoAmt: .1, ...lfoTri, lfoRate: .55, toAF: 'wh', lfoWh: true, mixN: .04})],
  ['Screaming Lead', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .505, mixB: .8, cut: .5, res: .65, fenv: .3, fS: .7, glide: .15, glAuto: true})],
  ['Soft Sine-ish', 'Lead', R(btri, {aSaw: false, aPul: false, mixA: 0, bKbd: true, bOct: 2, mixB: 1, cut: .4, res: 0, fenv: 0, aA: .1, aR: .3})],
  ['Whistle', 'Lead', R({aSaw: false, aPul: false, mixA: 0, mixN: 0, res: 1, cut: .62, fkbd: 1, fenv: 0, aA: .2, aR: .3, glide: .15, glAuto: true})],
  ['Pulse Solo', 'Lead', R(sq, {aOct: 2, aPW: .3, lfoAmt: .25, ...lfoTri, lfoRate: .45, toAPW: 'dir', lfoWh: false, cut: .5, res: .25, fenv: .25, fS: .6})],
  ['Brass Lead', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .512, mixB: .7, cut: .3, res: .1, fenv: .5, fA: .25, fD: .5, fS: .5, aA: .1, aS: .9})],
  ['Wikki Lead', 'Lead', R(sq, bsaw, {aOct: 2, aPW: .3, bOct: 2, bFreq: .55, mixB: .6, cut: .55, res: .4, fenv: .4, fD: .4, fS: .5, glide: .18, glAuto: true, lfoAmt: .2, ...lfoTri, lfoRate: .55, toAF: 'dir', toBF: 'dir', lfoWh: false})],
  ['Vibrato Lead', 'Lead', R(saw, {aOct: 2, cut: .5, res: .3, fenv: .3, fS: .6, lfoAmt: .18, ...lfoTri, lfoRate: .55, toAF: 'dir', lfoWh: false})],
  ['Bright Saw Lead', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 3, mixB: .4, cut: .7, res: .2, fenv: .2, fS: .8})],
  ['Funky Lead', 'Lead', R(sq, {aOct: 2, aPW: .2, cut: .35, res: .5, fenv: .6, fD: .25, fS: .2, aS: .7})],
  ['Detuned Lead', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .52, mixB: .85, cut: .55, res: .2, fenv: .25, fS: .7, drift: .7})],
  ['Fifth Lead', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .5 + 7 / 14, mixB: .6, cut: .5, res: .25, fenv: .3, fS: .6, glide: .1, glAuto: true})],
  ['Bell Lead', 'Lead', R(sq, bsq, {aOct: 3, bOct: 3, bFreq: .9, obAmt: .55, obWh: false, toAF: 'dir', cut: .6, res: .1, fenv: .2, ...pluck, aD: .55, aR: .45})],
  ['Ghost Lead', 'Lead', R(btri, {aSaw: false, aPul: false, mixA: 0, bOct: 2, bKbd: true, mixB: .9, mixN: .15, cut: .45, res: .5, fenv: .1, aA: .35, aR: .5, lfoAmt: .1, ...lfoTri, toAF: 'dir', lfoWh: false})],
  ['Prog Solo', 'Lead', R(saw, bsq, {aOct: 2, bOct: 2, bFreq: .505, mixB: .6, cut: .4, res: .45, fenv: .45, fA: .15, fD: .55, fS: .5, glide: .2, glAuto: true})],
  ['Nasal Lead', 'Lead', R(sq, {aOct: 2, aPW: .08, cut: .5, res: .55, fenv: .2, fS: .7})],
  ['Retro Game', 'Lead', R(sq, {aOct: 3, aPW: .25, cut: 1, res: 0, fenv: 0, aD: .3, aS: .6, aR: .08, glide: .05})],
  ['Electro Solo', 'Lead', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .6, cut: .5, res: .4, fenv: .35, fS: .6, lfoAmt: .2, ...lfoTri, lfoRate: .58, toAF: 'wh', lfoWh: true})],

  // ---------------- SYNC ----------------
  ['Sync Sweep', 'Sync', R(saw, bsaw, {sync: true, aOct: 2, bOct: 1, mixA: 1, mixB: 0, cut: .65, res: .2, fenv: .2, fS: .8, feAmt: .7, feWh: false, toAF: 'dir', fA: .3, fD: .55, fS: .3})],
  ['Sync Scream Solo', 'Sync', R(saw, bsaw, {sync: true, aOct: 3, bOct: 2, mixA: 1, mixB: 0, cut: .7, res: .4, fenv: .2, fS: .7, feAmt: .55, feWh: false, toAF: 'dir', glide: .15, glAuto: true})],
  ['Wheel Sync', 'Sync', R(saw, bsaw, {sync: true, aOct: 2, bOct: 1, mixA: 1, mixB: 0, cut: .7, res: .2, fenv: .1, fS: .8, feAmt: .9, feWh: true, toAF: 'wh'})],
  ['LFO Sync Growl', 'Sync', R(saw, bsaw, {sync: true, aOct: 2, bOct: 1, mixA: 1, mixB: 0, cut: .6, res: .3, fenv: .2, fS: .8, lfoAmt: .55, ...lfoTri, lfoRate: .35, lfoWh: false, toAF: 'dir'})],
  ['Sync Stab', 'Sync', R(sq, bsaw, {sync: true, aOct: 2, aPW: .4, bOct: 1, mixA: 1, mixB: .3, cut: .5, res: .3, fenv: .4, ...pluck, fD: .3, aD: .35, feAmt: .6, feWh: false, toAF: 'dir'})],
  ['Electro Bass (sync)', 'Sync', R(saw, bsaw, {sync: true, aOct: 2, aFreq: .55, bOct: 1, mixA: .9, mixB: .3, cut: .3, res: .35, fenv: .55, fkbd: .5, fD: .3, fS: .1, aD: .45, aS: .6, feAmt: .55, feWh: false, toAF: 'dir'})],
  ['Tearing Sync', 'Sync', R(saw, bsaw, {sync: true, aOct: 3, bOct: 1, mixA: 1, mixB: .2, cut: .65, res: .5, fenv: .3, fS: .7, feAmt: .8, feWh: false, toAF: 'dir', fD: .7, fS: .2})],
  ['Sync Vowel', 'Sync', R(sq, bsaw, {sync: true, aOct: 2, aPW: .35, bOct: 1, mixA: 1, mixB: 0, cut: .5, res: .55, fenv: .3, fS: .6, lfoAmt: .35, ...lfoTri, lfoRate: .4, lfoWh: false, toAF: 'dir', toFil: 'dir'})],
  ['Sync Arp Lead', 'Sync', R(saw, bsaw, {sync: true, aOct: 3, bOct: 2, mixA: 1, mixB: 0, cut: .6, res: .3, fenv: .3, ...pluck, fD: .35, aD: .4, feAmt: .5, feWh: false, toAF: 'dir', arp: 0, clock: 1, clkDiv: 2, arpOct: 2})],
  ['Sync Bend Wheel', 'Sync', R(saw, bsaw, {sync: true, aOct: 2, bOct: 1, mixA: 1, mixB: 0, cut: .6, res: .25, fS: .8, feAmt: 0, obAmt: 0, lfoAmt: .9, ...lfoSaw, lfoRate: .1, lfoWh: true, toAF: 'wh'})],

  // ---------------- ARP / SEQ ----------------
  ['Up Arp Pluck', 'Arp', R(sq, pluck, {aOct: 2, aPW: .3, cut: .35, res: .45, fenv: .6, fD: .2, aD: .25, aR: .15, arp: 0, clock: 1, clkDiv: 2, arpOct: 2})],
  ['Up/Down Glass', 'Arp', R(sq, btri, {aOct: 3, aPW: .15, bOct: 3, mixB: .4, cut: .5, res: .3, fenv: .3, ...pluck, fD: .3, aD: .4, aR: .3, arp: 2, clock: 1, clkDiv: 2, arpOct: 2})],
  ['LFO Clock Arp', 'Arp', R(saw, pluck, {aOct: 2, cut: .35, res: .5, fenv: .55, fD: .2, aD: .3, arp: 0, clock: 0, lfoRate: .55, ...lfoSq})],
  ['Space Arp', 'Arp', R(saw, bsq, {aOct: 2, bOct: 2, bFreq: .52, bPW: .35, mixB: .6, cut: .35, res: .55, fenv: .6, fD: .22, fS: 0, aD: .3, aS: 0, aR: .25, arp: 2, clock: 1, clkDiv: 2, arpOct: 2})],
  ['Triplet Arp', 'Arp', R(sq, pluck, {aOct: 2, aPW: .45, cut: .4, res: .35, fenv: .5, fD: .18, aD: .2, arp: 0, clock: 1, clkDiv: 5, arpOct: 3})],
  ['Electro Arp', 'Arp', R(sq, pluck, {aOct: 3, aPW: .25, cut: .3, res: .6, fenv: .7, fD: .15, aD: .2, aR: .15, arp: 0, clock: 1, clkDiv: 2, arpOct: 1})],
  ['Bubbles', 'Arp', R(btri, {aSaw: false, aPul: false, mixA: 0, bKbd: true, bOct: 3, mixB: 1, cut: .4, res: .75, fenv: .5, ...pluck, fD: .15, aD: .2, arp: 2, clock: 1, clkDiv: 3, arpOct: 3})],
  ['Latch Arp Pad', 'Arp', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .6, cut: .4, res: .3, fenv: .3, fD: .4, fS: .3, aD: .5, aS: .5, aR: .4, arp: 2, clock: 1, clkDiv: 1, arpOct: 2, latch: 1})],
  ['Repeat Gate', 'Arp', R(sq, {aOct: 2, cut: .4, res: .4, fenv: .5, ...pluck, fD: .18, aD: .2, repeat: true, lfoRate: .55, ...lfoSq})],
  ['Ratchet Repeat', 'Arp', R(saw, {aOct: 1, cut: .3, res: .5, fenv: .6, ...pluck, fD: .12, aD: .15, repeat: true, lfoRate: .7, ...lfoSq})],

  // ---------------- KEYS / BRASS / PADS ----------------
  ['Brass Stab', 'Brass', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .8, cut: .3, res: .15, fenv: .6, fA: .08, fD: .35, fS: .4, aA: .05, aD: .4, aS: .7, aR: .2})],
  ['Soft Brass', 'Brass', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .7, cut: .28, res: .1, fenv: .45, fA: .35, fD: .5, fS: .5, aA: .25, aS: .9, aR: .3})],
  ['Horn Swell', 'Brass', R(saw, {aOct: 2, cut: .25, res: .15, fenv: .5, fA: .5, fD: .6, fS: .6, aA: .4, aS: .9, aR: .35})],
  ['Clav Pluck', 'Keys', R(sq, pluck, {aOct: 2, aPW: .15, cut: .35, res: .4, fenv: .5, fD: .18, aD: .25, aR: .1})],
  ['Organ-ish', 'Keys', R(sq, bsq, {aOct: 2, bOct: 3, mixB: .6, cut: .55, res: 0, fenv: 0, aS: 1, aR: .1})],
  ['E-Piano-ish', 'Keys', R(btri, {aSaw: false, aPul: true, aPW: .5, aOct: 2, bOct: 3, mixA: .3, mixB: .8, cut: .35, res: .05, fenv: .3, ...pluck, fD: .45, aD: .6, aR: .35})],
  ['Harpsichord', 'Keys', R(sq, bsaw, {aOct: 2, aPW: .1, bOct: 3, mixB: .5, cut: .55, res: .2, fenv: .4, ...pluck, fD: .3, aD: .45, aR: .2})],
  ['Mono Strings', 'Pad', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .515, mixB: .9, cut: .42, res: .05, fenv: .1, aA: .45, aS: 1, aR: .5, lfoAmt: .08, ...lfoTri, toAF: 'dir', lfoWh: false, drift: .7})],
  ['Drone Pad', 'Pad', R(saw, bsaw, {aOct: 1, bOct: 2, bFreq: .51, mixB: .8, cut: .3, res: .5, fenv: 0, drone: true, lfoAmt: .3, ...lfoTri, lfoRate: .15, lfoWh: false, toFil: 'dir'})],
  ['Slow Filter Pad', 'Pad', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .8, cut: .2, res: .4, fenv: .55, fA: .7, fD: .7, fS: .5, aA: .5, aS: 1, aR: .6})],

  // ---------------- FX / PERCUSSION ----------------
  ['Laser Zap', 'FX', R(sq, pluck, {aOct: 3, cut: .5, res: .6, fenv: .9, fD: .18, aD: .2, feAmt: 1, feWh: false, toAF: 'dir'})],
  ['Siren', 'FX', R(sq, btri, {aOct: 2, bLo: true, bOct: 1, bFreq: .35, mixB: 0, obAmt: .55, obWh: false, toAF: 'dir', cut: .6, res: .5, aS: 1})],
  ['Noise Sweep', 'FX', R({aSaw: false, aPul: false, mixA: 0, mixN: 1, cut: .2, res: .85, fenv: .9, fA: .6, fD: .7, fS: .2, aA: .3, aD: .8, aS: .5, aR: .6})],
  ['Wind', 'FX', R({aSaw: false, aPul: false, mixA: 0, mixN: 1, cut: .35, res: .8, fenv: 0, drone: true, lfoAmt: .4, ...lfoTri, lfoRate: .1, lfoWh: false, toFil: 'dir'})],
  ['Robot Burble', 'FX', R(sq, bsq, {aOct: 2, bLo: true, bOct: 3, bFreq: .6, obAmt: .5, obWh: false, toAF: 'dir', toFil: 'dir', cut: .4, res: .6, aS: 1})],
  ['UFO', 'FX', R(btri, {aSaw: false, aPul: false, mixA: 0, bOct: 3, bKbd: true, mixB: 1, lfoAmt: .7, ...lfoTri, lfoRate: .5, lfoWh: false, toBF: 'dir', cut: .6, res: .3, aS: 1})],
  ['Electro Snare', 'Perc', R({aSaw: false, aPul: false, mixA: 0, mixN: 1, cut: .65, res: .2, fenv: .3, ...pluck, fD: .15, aD: .18, aR: .1})],
  ['Zap Tom', 'Perc', R(btri, {aSaw: false, aPul: false, mixA: 0, bKbd: true, bOct: 1, mixB: 1, cut: .5, res: .2, fenv: .2, ...pluck, fD: .25, aD: .3, feAmt: .6, feWh: false, toBF: 'dir'})],
  ['Hi-Hat', 'Perc', R({aSaw: false, aPul: false, mixA: 0, mixN: 1, cut: .92, res: .4, fenv: 0, ...pluck, aD: .08, aR: .05})],
  ['Kick Drum', 'Perc', R({aSaw: false, aPul: false, mixA: 0, res: 1, cut: .3, fkbd: 0, fenv: .25, ...pluck, fD: .15, aD: .35, aR: .2})],
  ['Clap Burst', 'Perc', R({aSaw: false, aPul: false, mixA: 0, mixN: 1, cut: .6, res: .4, fenv: .1, ...pluck, aD: .2, aR: .15, repeat: true, lfoRate: .8, ...lfoSq})],
  ['Cowbell', 'Perc', R(sq, bsq, {aOct: 3, bOct: 3, bFreq: .5 + 5.3 / 14, mixB: .9, cut: .55, res: .4, fenv: .1, ...pluck, aD: .25, aR: .15})],
  ['Metal Hit', 'Perc', R(sq, bsq, {aOct: 3, bOct: 3, bFreq: .83, obAmt: .7, obWh: false, toAF: 'dir', cut: .7, res: .3, ...pluck, aD: .35, aR: .3})],
  ['Pew', 'FX', R(sq, pluck, {aOct: 3, cut: .7, res: .4, fenv: .2, aD: .3, feAmt: .8, feWh: false, toAF: 'dir', fD: .2})],
  ['Ring Mod-ish', 'FX', R(sq, bsq, {aOct: 2, bOct: 2, bFreq: .73, obAmt: .8, obWh: false, toAF: 'dir', mixB: .2, cut: .55, res: .2, aS: .9})],
];

/* famous-style user presets: sounds in the manner of records and players known for the Pro-One and its era */
const STYLE = [
  // Latch is on in both Jam On It presets: one tap starts the loop and it keeps going after you let go (Panic or Stop ends it).
  // measured from the record (Jam On It, Bonus Beats and Sample Elements): a saw through a gently swept filter, instant attack,
  // notes cut after about three 16ths, the whole thing 12 cents flat, 115.7 BPM; the line repeats every 32 steps
  ['Jam On It Bass', 'Electro', R(saw, {aOct: 2, mixA: 1, mixB: 0, cut: .331, res: .116, fenv: .159, fkbd: .276, fD: .73, fS: .011, aA: 0, aD: .648, aS: .022, aR: .503,
      glide: 0, retrig: true, tune: .44, drift: .1, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 115.7, swing: 0, gateLen: .2, accAmt: 1, velAmp: 1, synRev: 0, synDly: 0, latch: 1}),
    {bpm: 115.7, seq: ['!A1 A1 !A1 !A2 A#2 !A1~ A1 !B1~ B1 !C#2~ C#2~ C#2 . !E2~ E2~ E2 . !C#2~ C#2~ C#2 . !B1~ B1~ B1 . . . . . . . .', '']}],
  // the square-wave line from Sample Elements: resonant square, short decay, quarter-note ping-pong echo about 20 dB down;
  // 16 steps, looping with no gap
  ['Jam On It 303 Line', 'Electro', R(sq, {aOct: 2, aPW: .514, mixA: 1, mixB: 0, cut: .555, res: .728, fenv: .595, fkbd: .159, fD: .459, fS: .246, aA: 0, aD: .315, aS: .445, aR: .31,
      glide: 0, retrig: true, tune: .5, drift: .1, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 115.7, gateLen: .338, synRev: 0, latch: 1,
      synDly: .15, dlyRet: .5, dlySync: 1, dlyDiv: 7, dlyPing: true, dlyFb: .1, dlyHi: .768, dlyMod: 0, dlyLo: .1, dlyDuck: 0, dlyRev: 0}),
    {bpm: 115.7, seq: ['E4 C#4 C#4 E4 C#4 E3 E3 E4 C#3 C#3 E3 E4 E4 E4 C#4 C#4', '']}],   // loops straight round, no rest bar
  ['Computer Age Sync (style)', 'Electro', R(saw, bsaw, {sync: true, aOct: 2, aFreq: .55, bOct: 1, mixA: .9, mixB: .3, cut: .3, res: .35, fenv: .55, fD: .3, fS: .1, aD: .45, aS: .6, feAmt: .55, feWh: false, toAF: 'dir', seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 112}),
    {bpm: 112, seq: ['!E1 . E2 . . E1 . E1 . . G1 . A1 . B1 .', '!E1 . E2 . . E1 . E1 . . D2 . B1 . G1 .']}],
  ['Planet Rock Stab (style)', 'Electro', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .512, mixB: .8, cut: .32, res: .2, fenv: .6, fA: .02, fD: .3, fS: .2, aD: .35, aS: .3, aR: .2, synRev: .35, revProg: 0})],
  ['Electro Funk Bass (style)', 'Electro', R(sq, bsaw, {aOct: 1, aPW: .35, bOct: 1, bFreq: .51, mixB: .5, cut: .25, res: .5, fenv: .6, fD: .2, fS: .05, aD: .3, aS: .3, glide: .1, glAuto: true,
      seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 118}), {bpm: 118, seq: ['!G1 . G1 G2 . G1 . !A#1 . . C2 . G1 . F1 .', '!D#1 . D#1 D#2 . D#1 . !F1 . . G1 . D#1 . D1 .']}],
  ['Synth-Pop Lead (style)', 'Synth-Pop', R(sq, bsaw, {aOct: 2, aPW: .3, bOct: 2, bFreq: .51, mixB: .5, cut: .5, res: .3, fenv: .3, fS: .6, lfoAmt: .15, ...lfoTri, lfoRate: .55, toAF: 'wh', lfoWh: true, synDly: .25, dlyDiv: 5})],
  ['Basildon Sequence (style)', 'Synth-Pop', R(sq, pluck, {aOct: 2, aPW: .3, cut: .4, res: .35, fenv: .5, fD: .2, aD: .25, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 128, synDly: .2, dlyDiv: 5}),
    {bpm: 128, seq: ['C3 G3 C4 G3 D#3 G3 D#4 G3 C3 G3 C4 G3 A#2 F3 A#3 F3', 'G#2 D#3 G#3 D#3 G2 D3 G3 D3 C3 G3 C4 G3 A#2 F3 A#3 F3']}],
  ['Duo Pop Bass (style)', 'Synth-Pop', R(saw, bsq, {aOct: 1, bOct: 0, mixB: .5, cut: .25, res: .35, fenv: .5, fD: .25, fS: .1, aD: .35, aS: .6, seq: 0, seqRec: 1, clock: 1, clkDiv: 1, bpm: 124}),
    {bpm: 124, seq: ['A1 A1 A2 A1 G1 G1 G2 G1', 'F1 F1 F2 F1 E1 E1 E2 G1']}],
  ['Tainted Pulse (style)', 'Synth-Pop', R(sq, {aOct: 2, aPW: .2, cut: .45, res: .3, fenv: .3, fD: .3, fS: .4, aS: .8, synRev: .25})],
  ['Minimal Wave Lead (style)', 'Synth-Pop', R(sq, btri, {aOct: 3, aPW: .25, bOct: 3, mixB: .4, cut: .5, res: .2, fenv: .2, fS: .6, glide: .08, glAuto: true, synDly: .3, dlyDiv: 5, dlyFb: .45})],
  ['Hi-NRG Octave Bass (style)', 'Hi-NRG', R(saw, pluck, {aOct: 1, cut: .3, res: .35, fenv: .55, fD: .18, aD: .28, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 130}),
    {bpm: 130, seq: ['C2 C3 C2 C3 C2 C3 C2 C3 A#1 A#2 A#1 A#2 G#1 G#2 G1 G2', 'F1 F2 F1 F2 F1 F2 F1 F2 G1 G2 G1 G2 G1 G2 G1 G2']}],
  ['Italo Arp (style)', 'Hi-NRG', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .6, cut: .35, res: .4, fenv: .5, fD: .2, fS: 0, aD: .25, aS: 0, arp: 0, clock: 1, clkDiv: 2, arpOct: 2, synDly: .25, dlyDiv: 5})],
  ['Moroder Pulse (style)', 'Hi-NRG', R(saw, pluck, {aOct: 1, cut: .28, res: .3, fenv: .5, fD: .16, aD: .2, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 126, synDly: .35, dlySync: 1, dlyDiv: 5, dlyFb: .3}),
    {bpm: 126, seq: ['A1 A2 A1 A2 A1 A2 A1 A2 A1 A2 A1 A2 A1 A2 A1 A2', 'F1 F2 F1 F2 F1 F2 F1 F2 G1 G2 G1 G2 G1 G2 G1 G2']}],
  ['Acid House Line (style)', 'House', R(saw, pluck, {aOct: 1, cut: .18, res: .85, fenv: .65, fD: .3, aD: .4, glide: .18, glAuto: true, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 124, accAmt: .8}),
    {bpm: 124, seq: ['!C2 C2 C3 . D#2~ F2 . !C2 . G1 . C2 !D#2 . C3 .', '!A#1 A#1 A#2 . C2~ D#2 . !A#1 . F1 . A#1 !C2 . A#2 .']}],
  ['Chicago Jack Bass (style)', 'House', R(sq, bsq, {aOct: 1, aPW: .4, bOct: 0, mixB: .6, cut: .24, res: .45, fenv: .5, fD: .22, fS: .05, aD: .3, aS: .2})],
  ['Detroit Strings (style)', 'House', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .515, mixB: .9, cut: .45, res: .1, fenv: .1, aA: .35, aS: 1, aR: .45, synRev: .4, revProg: 0, revTime: .55})],
  ['Old School Rap Bass (style)', 'Hip-Hop', R(btri, {aSaw: false, aPul: true, aPW: .5, aOct: 0, bOct: 0, bKbd: true, mixA: .6, mixB: .8, cut: .22, res: .2, fenv: .35, fD: .35, fS: .3, aD: .6, aS: .7, glide: .08, glAuto: true})],
  ['Boom Bap Sub (style)', 'Hip-Hop', R(btri, {aSaw: false, aPul: false, mixA: 0, bOct: 0, bKbd: true, mixB: 1, cut: .35, res: 0, fenv: .1, aD: .7, aS: .5, aR: .25, glide: .12, glAuto: true})],
  ['West Coast Whine (style)', 'Hip-Hop', R(sq, {aOct: 3, aPW: .5, cut: .55, res: .1, fenv: 0, fS: 1, glide: .35, glAuto: false, lfoAmt: .12, ...lfoTri, lfoRate: .58, toAF: 'dir', lfoWh: false, aA: .05, aR: .25})],
  ['G-Funk Lead (style)', 'Hip-Hop', R(btri, {aSaw: false, aPul: false, mixA: 0, bKbd: true, bOct: 3, mixB: 1, cut: .5, res: .2, fenv: 0, glide: .4, glAuto: false, lfoAmt: .15, ...lfoTri, lfoRate: .58, toBF: 'dir', lfoWh: false})],
  ['Miami Bass Boom (style)', 'Hip-Hop', R(btri, {aSaw: false, aPul: false, mixA: 0, bOct: 0, bKbd: true, mixB: 1, cut: .4, res: .1, fenv: .1, ...pluck, aD: .8, aR: .5, feAmt: .3, feWh: false, toBF: 'dir', fD: .2})],
  ['Funk Synth Bass (style)', 'Funk', R(saw, bsq, {aOct: 1, bOct: 0, mixB: .6, cut: .26, res: .55, fenv: .55, fD: .22, fS: .1, aD: .3, aS: .5, glide: .1, glAuto: true})],
  ['Minneapolis Stab (style)', 'Funk', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .515, mixB: .9, cut: .38, res: .15, fenv: .45, fD: .3, fS: .3, aD: .35, aS: .5, aR: .2, synRev: .3, revProg: 3})],
  ['Boogie Bass (style)', 'Funk', R(sq, bsaw, {aOct: 1, aPW: .3, bOct: 1, bFreq: .507, mixB: .5, cut: .27, res: .45, fenv: .5, fD: .25, fS: .1, aD: .35, aS: .4, glide: .08, glAuto: true,
      seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 112}), {bpm: 112, seq: ['!E1 . . E2 . E1 G1 . A1 . . A2 . G1 . D2', '!C2 . . C3 . C2 B1 . A1 . . A2 . G1 . B1']}],
  ['Talk Box-ish (style)', 'Funk', R(saw, {aOct: 2, cut: .3, res: .75, fenv: .5, fA: .2, fD: .35, fS: .3, aS: .9, glide: .1, glAuto: true, lfoAmt: .5, ...lfoTri, lfoRate: .35, toFil: 'wh', lfoWh: true})],
  ['New Wave Arp (style)', 'New Wave', R(sq, pluck, {aOct: 2, aPW: .25, cut: .45, res: .3, fenv: .4, fD: .2, aD: .25, arp: 0, clock: 1, clkDiv: 2, arpOct: 2, synRev: .25})],
  ['Post-Punk Drone (style)', 'New Wave', R(saw, bsaw, {aOct: 1, bOct: 1, bFreq: .5 + 7 / 14, mixB: .7, cut: .35, res: .35, fenv: 0, drone: true, synRev: .4, revProg: 9})],
  ['Industrial Clank (style)', 'Industrial', R(sq, bsq, {aOct: 2, bOct: 3, bFreq: .77, obAmt: .7, obWh: false, toAF: 'dir', mixN: .2, cut: .45, res: .5, ...pluck, fD: .2, aD: .25, synRev: .3, revProg: 6})],
  ['EBM Sequence (style)', 'Industrial', R(saw, pluck, {aOct: 1, cut: .25, res: .5, fenv: .55, fD: .15, aD: .2, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 122}),
    {bpm: 122, seq: ['!A1 A1 A2 A1 !A1 A1 A2 A1 !G1 G1 G2 G1 !C2 C2 C3 C2', '!F1 F1 F2 F1 !F1 F1 F2 F1 !E1 E1 E2 E1 !E1 E1 E2 G1']}],
  ['Krautrock Motorik (style)', 'Kosmische', R(sq, pluck, {aOct: 2, aPW: .35, cut: .35, res: .4, fenv: .5, fD: .18, aD: .2, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 138, synDly: .3, dlyDiv: 5}),
    {bpm: 138, seq: ['E2 E2 E3 E2 B2 E2 D3 E2', 'D2 D2 D3 D2 A2 D2 C3 D2']}],
  ['Berlin School (style)', 'Kosmische', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .508, mixB: .7, cut: .3, res: .55, fenv: .5, fD: .2, fS: 0, aD: .25, aS: 0, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 120, synDly: .35, dlyDiv: 5, synRev: .3}),
    {bpm: 120, seq: ['A2 C3 E3 A3 G3 E3 C3 E3 A2 C3 E3 B3 G3 E3 D3 E3', 'F2 A2 C3 F3 E3 C3 A2 C3 G2 B2 D3 G3 F3 D3 B2 D3']}],
  ['Cosmic Sweep (style)', 'Kosmische', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .8, cut: .15, res: .7, fenv: .7, fA: .8, fD: .8, fS: .6, aA: .5, aS: 1, aR: .7, synRev: .5, revProg: 9, revTime: .7})],
  ['Prog Rock Lead (style)', 'Rock', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .51, mixB: .7, cut: .45, res: .45, fenv: .4, fA: .1, fD: .5, fS: .5, glide: .2, glAuto: true, lfoAmt: .2, ...lfoTri, lfoRate: .55, toAF: 'wh', lfoWh: true, synDly: .2, synRev: .3})],
  ['Arena Synth Lead (style)', 'Rock', R(saw, bsq, {sync: true, aOct: 2, bOct: 1, mixA: 1, mixB: .3, cut: .6, res: .3, fenv: .3, fS: .7, feAmt: .45, feWh: false, toAF: 'dir', glide: .1, glAuto: true, synRev: .35, revProg: 0})],
  ['Reggae Synth Bubble (style)', 'Reggae', R(sq, pluck, {aOct: 2, aPW: .45, cut: .3, res: .3, fenv: .4, fD: .12, aD: .15, synDly: .3, dlyDiv: 5, dlyFb: .5, dlyPing: true})],
  ['Dub Siren (style)', 'Reggae', R(sq, btri, {aOct: 2, bLo: true, bOct: 1, bFreq: .3, obAmt: .6, obWh: false, toAF: 'dir', cut: .6, res: .4, aS: 1, synDly: .5, dlyDiv: 5, dlyFb: .7, synRev: .3, revProg: 9})],
  ['Techno Stab (style)', 'Techno', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .5 + 7 / 14, mixB: .8, cut: .3, res: .45, fenv: .55, ...pluck, fD: .2, aD: .25, synDly: .3, dlyDiv: 5, synRev: .3, revProg: 0})],
  ['Hoover-ish (style)', 'Techno', R(saw, bsaw, {aOct: 1, bOct: 1, bFreq: .53, mixB: 1, cut: .55, res: .2, fenv: .2, fS: .8, lfoAmt: .25, ...lfoTri, lfoRate: .45, toAPW: 'dir', toBF: 'dir', lfoWh: false, glide: .25, glAuto: false})],
  ['Electroclash Bass (style)', 'Techno', R(saw, bsq, {aOct: 1, bOct: 1, mixB: .7, cut: .3, res: .5, fenv: .5, fD: .2, fS: .2, aD: .3, aS: .5, mixN: .05})],
  ['Video Game Hero (style)', 'Chip', R(sq, {aOct: 3, aPW: .25, cut: 1, res: 0, fenv: 0, aS: .7, aR: .08, arp: 0, clock: 1, clkDiv: 3, arpOct: 1})],
  ['Chip Bass (style)', 'Chip', R(btri, {aSaw: false, aPul: false, mixA: 0, bOct: 1, bKbd: true, mixB: 1, cut: 1, res: 0, fenv: 0, aS: 1, aR: .05})],
  ['Film Score Drone (style)', 'Soundtrack', R(saw, bsaw, {aOct: 0, bOct: 1, bFreq: .51, mixB: .8, cut: .25, res: .5, fenv: 0, drone: true, lfoAmt: .25, ...lfoTri, lfoRate: .08, lfoWh: false, toFil: 'dir', synRev: .6, revProg: 9, revTime: .8})],
  ['80s Horror Arp (style)', 'Soundtrack', R(sq, btri, {aOct: 2, aPW: .3, bOct: 2, mixB: .5, cut: .35, res: .4, fenv: .4, fD: .25, aD: .3, aS: 0, arp: 0, clock: 1, clkDiv: 4, arpOct: 2, synDly: .3, dlyDiv: 5, synRev: .4})],
  ['Synthwave Bass (style)', 'Synthwave', R(saw, pluck, {aOct: 1, cut: .25, res: .25, fenv: .5, fD: .2, aD: .25, seq: 0, seqRec: 1, clock: 1, clkDiv: 2, bpm: 100}),
    {bpm: 100, seq: ['A1 A2 A1 A2 A1 A2 A1 A2 F1 F2 F1 F2 G1 G2 G1 G2', 'D2 D3 D2 D3 D2 D3 D2 D3 C2 C3 C2 C3 E2 E3 E2 E3']}],
  ['Synthwave Lead (style)', 'Synthwave', R(saw, bsaw, {aOct: 2, bOct: 2, bFreq: .512, mixB: .8, cut: .5, res: .2, fenv: .2, fS: .7, glide: .08, glAuto: true, synDly: .3, dlyDiv: 5, synRev: .4, revProg: 0, revTime: .6})],
];

/* the panel-and-FX variants that make bank B */
const VARIANTS = {
  Bass: ['Dub Echo', {synDly: .3, dlySync: 1, dlyDiv: 5, dlyFb: .45, dlyHi: .45, dlyDuck: .4}],
  Lead: ['Hall', {synRev: .4, revProg: 0, revTime: .6, synDly: .15, dlyDiv: 4}],
  Sync: ['Plate', {synRev: .35, revProg: 3, revTime: .45}],
  Arp: ['Ping-Pong', {synDly: .35, dlySync: 1, dlyDiv: 5, dlyFb: .45, dlyPing: 0, synRev: .2}],
  Brass: ['Room', {synRev: .3, revProg: 1, revTime: .35}],
  Keys: ['Chorus Echo', {synDly: .25, dlyDiv: 0, dlyFb: .1, dlyMod: .5, dlyRate: .35, synRev: .2}],
  Pad: ['Tunnel', {synRev: .55, revProg: 9, revTime: .75}],
  FX: ['Gated', {synRev: .5, revProg: 6, revTime: .4}],
  Perc: ['Gate Verb', {synRev: .45, revProg: 6, revTime: .3}],
};

function resolve(set){
  const v = defaults();
  for (const [k, x] of Object.entries(set)){
    const i = P[k]; if (i == null) throw new Error('unknown parameter ' + k);
    if (typeof x === 'boolean') v[i] = x ? 0 : 1;
    else if (typeof x === 'string') v[i] = ROUTE[x];
    else v[i] = x;
  }
  return v;
}
// '!C2 . C3~ ...' -> steps
export function parseSeq(s){
  const NAMES = {C: 0, D: 2, E: 4, F: 5, G: 7, A: 9, B: 11};
  return s.trim().split(/\s+/).filter(Boolean).map(t => {
    if (t === '.') return {n: -1, tie: false, acc: false};
    const acc = t.startsWith('!'), tie = t.endsWith('~'), m = t.replace(/[!~]/g, '').match(/^([A-G])(#|b)?(-?\d)$/);
    if (!m) throw new Error('bad step ' + t);
    return {n: 12 * (+m[3] + 1) + NAMES[m[1]] + (m[2] === '#' ? 1 : m[2] === 'b' ? -1 : 0), tie, acc};
  });
}
export function seqText(steps){
  const N = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
  return steps.map(s => s.n < 0 ? '.' : (s.acc ? '!' : '') + N[s.n % 12] + (Math.floor(s.n / 12) - 1) + (s.tie ? '~' : '')).join(' ');
}

export const PRESETS = [];
const add = (name, cat, set, extra) => {
  const pr = {name, cat, v: resolve(set)};
  if (extra && extra.seq) pr.seq = extra.seq.map(t => t ? parseSeq(t) : []);
  PRESETS.push(pr);
};
for (const [n, c, s, x] of STYLE) add(n, c, s, x);
for (const [n, c, s, x] of LIST) add(n, c, s, x);
// bank B: every sound again with its FX variant
for (const [n, c, s, x] of [...STYLE, ...LIST]){
  const cat = VARIANTS[c] ? c : (c.match(/Bass|Electro|Hip-Hop|Funk|House|Reggae/) ? 'Bass' : c.match(/Pad|Soundtrack|Kosmische/) ? 'Pad' : 'Lead');
  const vr = VARIANTS[cat] || VARIANTS.Lead;
  add(`${n} · ${vr[0]}`, c, Object.assign({}, s, vr[1]), x);
}
export const INIT = {name: 'Init', cat: 'Init', v: defaults()};
