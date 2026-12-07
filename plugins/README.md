# Omega plugins

The Omega System's instruments and effects as separate VST3 plugins (AU too on Mac), for any desktop DAW.
The sound engines are line-for-line C++ ports of the web app's own code (`index.html`); `tools/compare.mjs` runs the
app's code in Node and the C++ in `tools/dsp_test.cpp` on the same signal, and their levels match.

| Plugin | Type |
|---|---|
| Omega Prophet-5 | instrument |
| Omega Vox (Prophet-5 + vocoder + talking machine) | instrument |
| Omega Speech (talking machine) | instrument |
| Omega Vocoder 350 | effect (MIDI or sidechain carrier) |
| Omega Lexicon 224, PrimeTime, Effectron, DP4, Microverb, ADA Flanger, 1176, Phil Collins Sim, H910, MXR 113 | effects |
| Omega Bus Compressor, Resonance Tamer, Gate Stepper | effects |
| Omega Twelve (12-bit sampler emulator, also a standalone app) | effect with MIDI in: live input through the sampler, samples played from MIDI |
| Omega Twelve Instrument | instrument (same, for hosts that only send MIDI to instruments) |
| Sequential Tom (Sequential Circuits TOM model, also a standalone app) | instrument: cartridge ROMs and imported samples, the firmware's MIDI map, patterns and songs synced to the host, REV7 / TC 2290 |

Download: the `vst3-latest` release has a zip for Windows, Mac and Linux, built by `.github/workflows/vst3.yml`.

Build yourself: `cmake -S plugins -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`.
Parameter tables come from the app: `node plugins/tools/gen.mjs` regenerates `gen/tables.inc`.

Omega Twelve lives in `twelve/` and doesn't use the shared Spec/Editor: it has its own sample editor, presets (generated from the
app by `node twelve/tools/gen.mjs`), master chain and file export. Tests: `twelve_test` + `node twelve/tools/compare.mjs`
(C++ against the app's engine), `twelve_proc_test` (sampler, MIDI, exports, analysis, state), and `tools/hosttest` (`twelve_host_test`
loads the built .vst3 like a DAW).

Sequential Tom lives in `tom/`. `TomEngine.h` is a line-for-line port of the app's `tom/worklet.js`, `TomRom.h` of `tom/rom.js` (cart formats, AM6070 encode, cart images),
and `Presets.inc` is generated from `tom/presets.js` by `node tom/tools/genpresets.mjs`. Tests: `node tom/tools/compare.mjs <build>/tom_test <cart.bin | --fixture> <dir>`
(C++ against the worklet: bit-identical dry, within 3e-8 with the effects), `tom_proc_test` (imports, MIDI, sequencer, state), and `tools/hosttest` (`tom_host_test` loads the built .vst3).
It ships with no sounds: it plays only the cartridges and samples you import. Every imported cartridge is a bank (00 internal, 01.. carts, up to 32): Cartridge, the Bank menu or MIDI CC0 picks the bank on the pads, the `bankCh` parameter puts bank n on MIDI channel n + 1, and web-app projects find their banks' carts by id or name. Builds and the Android APK: `.github/workflows/tom-release.yml`, release `tom-latest`.
