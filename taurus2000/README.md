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

## The sequencer

Press **SEQ** for the step sequencer: 16 pattern slots (10 factory patterns, 6 empty), each up to 64 steps.

- **Steps**: click / tap a step to switch it on or off; drag it up or down to change its note. Under each
  step, **ACC** (accent: full velocity) and **TIE** (hold into the next step: the same note keeps
  sounding, a different note slides there without a new trigger, glide included if GLIDE is on).
- **PLAY / STOP**, **TEMPO** (40–240 BPM), **SWING** (50–75 %), **GATE** (how long each note sounds),
  **LENGTH** (1–64 steps; the tabs show 16 at a time and follow the playhead), **STEP** size
  (1/16, 1/8, 1/16 triplets, 1/8 triplets).
- **REC**: while it plays, what you play is recorded onto the nearest step; while stopped, each note
  you play fills the next step (the red cursor; click a step to move it) and **REST** skips one.
- **KEY TRANSP**: while it plays, a pedal (or MIDI note) transposes the pattern instead of sounding:
  C is the original key.
- **Sync**: **INT CLOCK** (its own tempo), **MIDI CLOCK** (follows incoming clock, start / stop /
  continue and song position), and in the plugin **HOST SYNC** (follows your DAW's tempo and transport,
  locked to its bars; the plugin's default).
- **IMPORT / EXPORT**: read a MIDI file into the current slot (every note of every track, lowest note
  wins where two start together, as on the Taurus; quantised to the step size from the bar holding the
  first note; long notes become ties; velocity 110+ becomes an accent; the file's tempo comes too), or
  write the pattern as a MIDI file (one pass, with its tempo, swing and gate as it plays). On Android
  these use the system file picker and "save as".
- **CLEAR** and **FACTORY** (restore the slot's factory pattern) ask for a second tap. The space bar
  starts and stops it on a computer keyboard.
- The patterns are saved with the app, and with your DAW session in the plugin.

## MIDI

Press **MIDI** for the settings and the CC map.

- **In**: notes with velocity (**VELOCITY** sets how much it matters, for level and filter), **MIDI IN
  CHANNEL** (omni or 1–16), pitch bend (**PITCH BEND RANGE** ±1–12), mod wheel and channel aftertouch
  (open the filter), sustain pedal (CC 64), program change (preset, if **PROGRAM CHANGE IN** is on),
  all notes off / all sound off / reset controllers, MIDI clock with start / stop / continue and song
  position (for the sequencer), and a CC for every control (below).
- **Out** (switch **MIDI OUT** on, pick the **OUT CHANNEL**): the sequencer's notes, the notes you play
  on screen, **MIDI THRU** (what comes in goes out), **KNOBS SEND CC** (every control you move sends
  its CC; choosing a preset sends a program change) and **SEND CLOCK** (24 per quarter note with start /
  stop while the sequencer runs on its own clock or the host's).
- Android: USB and Bluetooth MIDI devices are used both ways as soon as they're connected.
  Plugin: MIDI in and out go through your DAW (the standalone app picks devices under Options).

| CC | Control |
|---:|---|
| 5 | Glide |
| 7 | Volume |
| 9 | Tune |
| 12 | Beat |
| 13 | Octave |
| 14 | B-Mix-A |
| 15 | Osc B Freq |
| 16 | Sustain Level |
| 17 | Contour Amount |
| 18 | Contour Attack |
| 19 | Contour Decay |
| 20 | Filter |
| 21 | Decay On |
| 22 | Octave Up |
| 23 | Preset Voice |
| 24 | Reverb On |
| 25 | Reverb Type |
| 26 | Reverb Time |
| 27 | Reverb Pre-Delay |
| 28 | Reverb HF Damp |
| 30 | Delay On |
| 31 | Delay Time |
| 65 | Glide On |
| 71 | Emphasis |
| 72 | Decay |
| 73 | Attack |
| 74 | Cutoff |
| 75 | Delay Feedback |
| 76 | Delay Mod |
| 77 | Delay Duck |
| 78 | Delay Mix |
| 79 | Delay Ping-Pong |
| 91 | Reverb Mix |
| 1 | Mod wheel: opens the filter |
| 64 | Sustain pedal |
| 120 / 123 | All sound off / all notes off |
| 121 | Reset controllers |

Switches respond to 0–63 off, 64–127 on; stepped controls (octave, voice, osc B, reverb type) snap
to their positions.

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
  new sound; **FX**, **SEQ** and **MIDI** show the effects rack, the sequencer and the MIDI page
  (press the lit one again for the panel).
- **LEDs**: MIDI IN flashes on MIDI; GATE lights while a pedal is down; FILTER CV glows with the output.
- **MIDI**: everything in the MIDI section above, in both the plugin and the Android app.

### VST3 / standalone
Copy `Taurus 2000.vst3` into your VST3 folder (Windows: `C:\Program Files\Common Files\VST3`;
macOS: `~/Library/Audio/Plug-Ins/VST3`; Linux: `~/.vst3`). The standalone app runs on its own
with your audio and MIDI devices. The 100 presets are the plugin's programs, so your DAW's
preset list shows them too.

### Android
Install `Taurus2000.apk`. Play the 13 on-screen pedals (C to C, multi-touch), or plug in a USB MIDI
keyboard or pedalboard (Bluetooth MIDI works once paired). Turn the phone either way: upright, the panel is shown whole across the width with tall pedals underneath (the FX, SEQ and MIDI pages stack their two parts). Also shows on Android TV.

## Building

- **VST3 / standalone**: `cmake -S plugin -B build -DJUCE_DIR=/path/to/JUCE` then
  `cmake --build build --config Release --target Taurus2000_VST3 Taurus2000_Standalone` (JUCE 8).
- **Android**: `web/build_wasm.sh` (needs clang + wasm-ld), then `gradle -p android assembleRelease`.
- **Faceplate**: `art/make_faceplate.py art/panel-photo.jpg` cleans the photo (removes the slider caps
  and the maker's branding) and writes `faceplate.png` and `layout.json`.
- **Presets**: `presets/make_presets.py` writes `presets.json` and `dsp/presets.h` (the 100 synth
  presets and the rack's presets).
- **Effects**: `dsp/taurus_fx.h`; **sequencer and MIDI files**: `dsp/taurus_seq.h`; both included by
  `dsp/taurus_dsp.h`. The CC map and factory patterns are in `presets/make_presets.py`.
- `.github/workflows/taurus2000.yml` builds everything on GitHub's Windows, macOS and Linux machines.

## Licences

The plugin is built with JUCE, used under the GPLv3, so the plugin's source is GPLv3.
Michroma font: SIL Open Font License (`art/OFL-Michroma.txt`). The faceplate is made from the
panel photo supplied for this project; Moog and Taurus are trademarks of their owners, and this
project is not affiliated with them or with the maker of the pictured unit.
