# The Omega System

A small phone DAW: 16-pad drum rack with MPC-style real-time recording, sample chopping, instrument tracks with an in-key grid, warped audio tracks from a USB-C interface, scenes and song mode, MIDI clock sync with an MPC, automation, effects (EQ, filter, compressor, saturator, redux, chorus, auto pan, sidechain duck, reverb, delay), SP-1200 12-bit mode, drum machine kits (TR-909, TR-505, LinnDrum LM-2, Oberheim DMX, Boss DR-110, Simmons SDS-V), a master EQ with EQ matching, a talking-machine text-to-speech for the Star Screamer 350 vocoder, the Wheel of Steel turntable with touch and MIDI scratching, an FX rack (Lexicon PrimeTime, Deltalab Effectron, Eventide H910, MXR 113, Lexicon 224 / AMS RMX16), a Prophet-5 model, a TB-303 model, a Moog Taurus model, a Solina String Ensemble model, an SVC-350 vocoder model, stem separation and WAV export.

## Put it online with GitHub Pages
1. Create a GitHub repo and upload these files to it (or push them).
2. In the repo, open Settings, then Pages. Under "Branch", pick `main` and `/ (root)`, then Save.
3. After a minute, open `https://<your-username>.github.io/<repo>/` in Chrome on your phone.
4. In Chrome's menu, tap "Add to Home screen".

## Jam-On Rig (`/jamon/`)
A separate app with the gear from Newcleus's *Jam On Revenge*: TR-808, Oberheim DMX, TB-303, Sequential Pro-One, SH-101, Juno-60, Roland RS-09, a Fender Precision bass (physical model) and an Electro-Harmonix vocoder (EH-0300 model) driven by text to speech or a live mic. Open `https://<your-username>.github.io/<repo>/jamon/` in Chrome and Add to Home screen.
- Seven arrangements in the style of the album's tracks (original patterns, not transcriptions), presets per machine, arpeggiators, a step grid / piano roll per machine.
- MIDI in (USB or Bluetooth keyboards, by channel or to the machine on screen), MIDI file import and export, WAV export and live recording.
- Mix FX: Lexicon PrimeTime, Deltalab Effectron, Eventide H910, Lexicon 224 / AMS RMX16 and a gated room as sends; MXR Phase 90, EHX Small Stone, EHX Electric Mistress, A/DA Flanger and UREI 1176 as inserts; a cymbal bus; dub throws and drops.
- Full MIDI: notes, velocity, sustain, pitch bend, mod wheel, CC7 / CC10, program change, all notes off, MIDI Learn for every control, clock in (tempo, start, stop, continue, song position), clock and notes out.
- Pictures for the About screen go in `jamon/art/` (cover.jpg, band.jpg).
- Band centres for the vocoder are the published EH-0300 list; 808 voice frequencies follow published circuit analyses (Werner, Abel & Smith, DAFx-14, and others).

## Omega Twelve (`/twelve/`): 12-bit sampler emulator
A vintage sampler in your phone or your DAW. Import any audio or video file, pick part of it, and run it through the E-mu SP-1200 or SP-12 simulated at circuit level (the service-manual circuits for the anti-alias filter, outputs 3-6, the SSM2044 and the network that sweeps it, plus the 8-channel DAC timing and the 7-bit pitch counter), checked against recordings of a real SP-12 (`twelve/VALIDATION.md`), or 16 other samplers (MPC60, MPC3000, S612, S950, S1000, RZ-1, SK-1, Emax, EPS, EPS 16+, Mirage, DSS-1, S-550, SU700, TX16W, Clean) with 16 filter models, a driven preamp, alias in semitones on any machine, filter on/off, input/output link, bypass and VU meters.
- Full MIDI (notes, velocity, pitch bend, program change, MIDI learn for every control, clock), and a live TV screen (Cast, or a TV window).
- 540 presets in 27 families, plus a random settings generator and your own presets.
- Tuning (semitones, cents, A4 reference, transpose to a key), lo-fi (vinyl crackle, tape hiss, wow, flutter, tape saturation, vinyl age, mains hum).
- Tempo and key detection, warp to a BPM (stretch keeping pitch, or speed it like the hardware), timestretch: smooth, or cyclic S950 / S1000 style in Classic (stretched, synced to the bar in the plugin) or Warp (length kept, cycles pitched up), with grain down to half a millisecond; the plugin does it live on its input too.
- Select, zoom, truncate, normalize, reverse, undo, resample (bounce what you hear back in, no export needed), 16 multi-pitch pads and MIDI, STOP ALL.
- Master out: EQ matching to a reference track (or a typical mix), 5-band parametric EQ, compressor, gain, look-ahead limiter, Auto master to a loudness target.
- Export WAV (16/24/32-bit float), AIFF, FLAC, MP3, and Opus/OGG/M4A via the device codec.
- Android app: the `twelve-latest` release (`omega-twelve.apk`, built by `.github/workflows/twelve-apk.yml`). Web: `https://<your-username>.github.io/<repo>/twelve/`.
- VST3 (and AU on Mac, plus a standalone app): Omega Twelve (effect: live input through the sampler, and samples from MIDI) and Omega Twelve Instrument, in the `vst3-latest` release. The plugin's engine (`plugins/twelve/Twelve.h`) is a line-for-line port of `twelve/engine.js`; `twelve/tools/compare.mjs` checks they render the same samples.

## Sequential Tom (`/tom/`): Sequential Circuits TOM model
A model of the 1985 Sequential TOM drum machine, worked out from its v1.6 firmware and cart ROMs (`tom/REVERSE.md`).
- The faceplate is the real panel: Pattern / Song / Control, Function Select, the 13-row function list, the keypad with Press 0 to Execute, Tempo, Reverse, Cartridge, Start/Stop and the 8 pads. The 2-digit display uses the firmware's own 7-segment font.
- No synthesized sounds: everything, the metronome included, plays from cartridge ROM data. Import original carts in any dump form: the TOM v1.6 zip, TOM16.bin, 64 KB carts, separate CS6/CS3 chip dumps, multi-cart banks, Intel HEX or raw sound dumps. Your own samples (WAV, AIFF, MP3, FLAC…) are converted into real cart images: resampled to the voice clock and encoded with the AM6070 law. All cartridges are loaded at once as banks (bank 00 internal, 01.. each cart, up to 32 banks): the Cartridge button, Control → Options or MIDI CC0 picks the bank on the pads, patterns can mix sounds from every bank, and MIDI can put bank n on channel n + 1. Any sound from any cart can go on any pad. Carts can be exported as burnable 64 KB images. Files stay in the browser, and no ROM data is in this repo.
- Voice-circuit model: AM6070 companding DAC, band-limited sample-and-hold at the voice clock (32 tunings), the firmware level table, L/C/R pan, reverse, 4-deep stack, hat choke, and the output filter, coupling and op-amp stage.
- Sequencer: 24 PPQ, as the TOM's firmware runs (one tick = a 1/96 note; Error Correct 2-96 = 48 to 1 ticks). Up to 99 measures in any time signature, 100 patterns and 100 songs. Real-time and single-step recording, metronome, Improv, Stack, Reframe, Copy/Append, auto repeat and Human Factor. Songs support repeats, sub songs, tempo and volume changes.
- MIDI: the firmware note map (35-60), 32 tunings on notes 65-96, reverse and pan keys, velocity to level, pitch bend, program change, clock in (24/48/96 PPQ), clock out, start/stop/continue/song position, SysEx data dump, footswitch, MIDI learn and thru.
- MIDI file import (any PPQ, long files split into patterns plus a song) and export (24-960 PPQ, type 0/1, track per sound). WAV export at 22.05-192 kHz in 16/24/32-bit float.
- Effects: a Yamaha REV7-style reverb (12 programs: hall, room, vocal, plate, early reflections, gate, reverse gate and more) and a TC 2290-style dynamic delay (10 presets).
- Mixer and FX mixer (as on the Omega XR10): a strip per pad (level, pan, REV7 / TC sends, mute, solo, meter), the master send into each effect, its return, and main volume.
- RANDOM: roll a kit from the loaded carts' ROM sounds (keep drum roles, tuning spread, levels, pan, reverse, sends) and REV7 / TC 2290 settings, with undo. ZOOM: the Omega loupe magnifies whatever your finger is on, in the app and the plugin. Nothing scrolls (built for a Galaxy S23, landscape and portrait): a rail of keys beside or under the TOM opens one page at a time, and long pages are split onto numbered pages (◀ ▶ or swipe). The faceplate photo is straightened (perspective-corrected). FOLD (as on the DSS-1 / XR10) shows only the TOM, the whole faceplate fitted to the screen or window; EXPAND brings the rest back.
- Presets: 9 kits, demo patterns and songs. Open `https://<your-username>.github.io/<repo>/tom/`.
- Android app: `sequential-tom.apk` in the `tom-latest` release (built by `.github/workflows/tom-release.yml`). It carries the app inside and works offline, with USB / Bluetooth MIDI. Exports go to Download/Sequential Tom.
- VST3 (plus a standalone app; Windows and Linux): Sequential Tom, in the same release. It is an instrument with the same engine: `plugins/tom/TomEngine.h` is a line-for-line port of `tom/worklet.js`, and `tom/tools/compare.mjs` checks they render the same samples. It plays the firmware's MIDI note map, and the app's patterns and songs follow the host's transport. Load a project .json saved by the app. Carts and samples are imported the same way and saved inside your song.

## Using a USB-C interface
Plug it in, open the Audio tab and tap Enable input. When Chrome asks, allow the microphone. Pick the interface under Setup, then Device if it isn't the default.

## Credits
- SP-1200 audio path data (filter prototypes, pitch table, converter behaviour) from [libmd12](https://github.com/Mudb0y/libmd12) (MIT).
- SVC-350 vocoder modeled from the Roland SVC-350 service notes (Dec. 8, 1979), [archive.org](https://archive.org/details/roland_SVC-350_SERVICE_NOTES).
- Solina String Ensemble modeled from the Eminent/ARP Solina schematic set, [archive.org](https://archive.org/details/ARP_Solina_Schematics).
- Prophet-5 modeled from the Sequential Circuits Prophet-5 Rev 3 service and owner's manuals, [archive.org](https://archive.org/details/synthmanual-sequential-circuits-prophet-5-service-manual).
- TB-303 stock-circuit behaviour from Robin Whittle's Devil Fish documentation, [firstpr.com.au](https://www.firstpr.com.au/rwi/dfish/).
- Moog Taurus modeled from the Taurus Model 205A owner's & service manual and schematic, [archive.org](https://archive.org/details/Moog_Taurus_Model_205A_Owner_s_Service_Manual).
- Drum kits and FX rack modeled from published circuit analyses and service documentation (Electric Druid, Sound On Sound, MAME's LinnDrum and DMX drivers, the PrimeTime, Effectron II, H910, MXR 113 and RMX16 manuals, Dattorro 1997). No factory samples are included.
