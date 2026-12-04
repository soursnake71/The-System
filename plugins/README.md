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

Download: the `vst3-latest` release has a zip for Windows, Mac and Linux, built by `.github/workflows/vst3.yml`.

Build yourself: `cmake -S plugins -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`.
Parameter tables come from the app: `node plugins/tools/gen.mjs` regenerates `gen/tables.inc`.

Omega Twelve lives in `twelve/` and doesn't use the shared Spec/Editor: it has its own sample editor, presets (generated from the
app by `node twelve/tools/gen.mjs`), master chain and file export. Tests: `twelve_test` + `node twelve/tools/compare.mjs`
(C++ against the app's engine), `twelve_proc_test` (sampler, MIDI, exports, analysis, state), and `tools/hosttest` (`twelve_host_test`
loads the built .vst3 like a DAW).

## The S20
The S20 (`s20/` in the app) is an emulation of the Akai S20 phrase sampler. The whole machine is the freestanding C++ core in
`s20/core` (C API `s20_api.h`, the same code the Android app runs as WebAssembly); `plugins/s20/` is only the host: the
faceplate photo with the LEDs, display and knobs drawn live on it, keys you click (Shift-click / right-click latches one
for combinations) or play from the computer keyboard (the ? button shows the map), and a strip with power, SIMM, the
floppy drive and its disk box (blank 2HD / 2DD disks, `.img` files, audio files put on a disk as samples, export),
Fast disk and "Keep memory with project" (the S20's RAM is saved in the project).
It is an instrument with a side-chain input (route a track into it to sample), MIDI in and MIDI out, plus a standalone app.
Build just it: `cmake -S plugins -B build -DCMAKE_BUILD_TYPE=Release -DOMEGA_ONLY=S20`. Tests: `s20_proc_test <dir>`
(boot, keys, MIDI at sample offsets, sampling from the input, FORMAT and disks, state round trip, a picture of the
editor) and `s20_host_test "<The S20.vst3>" <dir>` (loads the built plugin like a DAW). Installers and the APK:
`.github/workflows/s20-release.yml`, release `the-s20`.
