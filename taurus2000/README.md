# Taurus 2000

A circuit model of the Moog Taurus bass pedal synthesizer, as a **VST3 plugin** (plus a standalone
app) for Windows, macOS and Linux, and as an **Android app**. Both run the same engine
(`dsp/taurus_dsp.h`) behind a faceplate made from a photo of the panel, with every knob, slider,
switch, button and LED working.

## The sound engine

As on the original:

- **Two sawtooth oscillators** (band-limited), oscillator B tuned by **OSC B FREQ** (±12 semitones) and
  detuned against A by **BEAT** for the famous slow beating, each with a little analog drift.
- **B-MIX-A** balances the two.
- **24 dB/octave transistor ladder filter**: four one-pole stages with the feedback loop solved
  instantaneously and the transistor pairs' soft saturation. **CUTOFF**, **EMPHASIS** (resonance, up to
  self-oscillation), the **FILTER** knob as a master offset, half keyboard tracking, and its own contour:
  **CONTOUR AMOUNT / ATTACK / DECAY**.
- **VCA contour**: **ATTACK**, **SUSTAIN LEVEL**, **DECAY**, with analog-style curves (the attack charges
  toward an overshoot, like an RC circuit).
- **Monophonic, low-note priority, single trigger**: a new contour only when no pedal was down.
- **GLIDE** (button on/off, slider sets the time), **OCTAVE** slide switch (LO / MID / HI), **OCTAVE** button
  (one octave up), **DECAY** button (release follows the decay time, or stops short when off).
- **Voices**: **VARIABLE** plays the sliders; **TAURUS**, **TUBA** and **BASS** are the three fixed voices of
  the original (the sliders' LEDs dim, since they don't apply).
- The pedals sound an octave below their MIDI note, as the Taurus does.

## The effects rack

Press **FX** (next to the preset strip) to flip the panel to the rack, and **PANEL** to flip back.
Two stereo units sit after the synth, patched as on a stage rig: synth → TC DELAY → REV 7.

- **REV 7**: a digital reverberator in the style of the classic early-80s rack reverbs. **TYPE**:
  HALL, ROOM, VOCAL, PLATE (an eight-line feedback delay network with early reflections), EARLY REF,
  GATE and REVERSE (dense reflection bursts that stop dead, or build up and stop). **TIME** is the decay
  (0.3–10 s), or the burst length (60–600 ms) for the last three. **PRE-DELAY** 0–200 ms, **HF DAMP**,
  **MIX**. The wet sound has the gently rolled-off top of the converters of the day.
- **TC DELAY**: a clean digital delay in the style of the famous dynamic studio delays. **TIME**
  10 ms–2 s, **FEEDBACK** (the top of the range holds the repeats forever), **MOD** (sweeps the time for
  chorus and flange), **DUCK** (the repeats step back while you play and bloom when you stop),
  **MIX**, and a **PING-PONG** switch.
- Each unit has an **ON** switch, its own presets (◀ ▶, or tap the display for the list; 16 for the
  reverb, 14 for the delay) and a display that shows each knob's value while you turn it. A `*` after
  the name means you've changed it. Double-click / double-tap a knob to return it to the preset.
- The rack is separate from the synth presets: changing sounds keeps your reverb and delay as they are.

These are our own models, named after the kind of gear they evoke; the project is not affiliated
with Yamaha or TC Electronic.

## RANDOM

**RANDOM** rolls a new playable sound on the VARIABLE sliders (pluck, medium or swell envelopes,
musical oscillator intervals; volume, tune and octave stay put). The strip shows RANDOM SOUND until
you pick a preset.

## 100 presets

`presets/make_presets.py` defines them; 001–004 are the panel voices. Presets named after artists or
records are our own approximations of those well-known Taurus parts, programmed by ear; they are not
official patches. Categories: Panel, Classic, Bass, Swell, Drone, Glide & Lead, Percussion & FX,
Taurus Favourites.

## Using it

- **Knobs**: drag up/down (Shift for fine). **Sliders**: drag or click where you want the cap.
  **Double-click** a knob or slider to return it to the preset's value. Mouse wheel works too.
- **Octave switch**: click its top (HI), middle (MID) or bottom (LO).
- **LCD strip**: ◀ ▶ step through the presets; click the name for the full list. **RANDOM** rolls a
  new sound; **FX** shows the effects rack.
- **LEDs**: MIDI IN flashes on MIDI; GATE lights while a pedal is down; FILTER CV glows with the output.
- **MIDI**: notes, pitch bend (±2 semitones), mod wheel (opens the filter); in the Android app also
  CC 74 cutoff, CC 71 emphasis, CC 7 volume, program change = preset.

### VST3 / standalone
Copy `Taurus 2000.vst3` into your VST3 folder (Windows: `C:\Program Files\Common Files\VST3`;
macOS: `~/Library/Audio/Plug-Ins/VST3`; Linux: `~/.vst3`). The standalone app runs on its own
with your audio and MIDI devices. The 100 presets are the plugin's programs, so your DAW's
preset list shows them too.

### Android
Install `Taurus2000.apk`. Play the 13 on-screen pedals (C to C, multi-touch), or plug in a USB MIDI
keyboard or pedalboard (Bluetooth MIDI works once paired). Landscape; also shows on Android TV.

## Building

- **VST3 / standalone**: `cmake -S plugin -B build -DJUCE_DIR=/path/to/JUCE` then
  `cmake --build build --config Release --target Taurus2000_VST3 Taurus2000_Standalone` (JUCE 8).
- **Android**: `web/build_wasm.sh` (needs clang + wasm-ld), then `gradle -p android assembleRelease`.
- **Faceplate**: `art/make_faceplate.py art/panel-photo.jpg` cleans the photo (removes the slider caps
  and the maker's branding) and writes `faceplate.png` and `layout.json`.
- **Presets**: `presets/make_presets.py` writes `presets.json` and `dsp/presets.h` (the 100 synth
  presets and the rack's presets).
- **Effects**: `dsp/taurus_fx.h`, included by `dsp/taurus_dsp.h`.
- `.github/workflows/taurus2000.yml` builds everything on GitHub's Windows, macOS and Linux machines.

## Licences

The plugin is built with JUCE, used under the GPLv3, so the plugin's source is GPLv3.
Michroma font: SIL Open Font License (`art/OFL-Michroma.txt`). The faceplate is made from the
panel photo supplied for this project; Moog and Taurus are trademarks of their owners, and this
project is not affiliated with them or with the maker of the pictured unit.
