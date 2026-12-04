# The S20 — behaviour spec

An emulation of the Akai S20 16-bit stereo phrase sampler (operator's manual v1.00, Nov 1996). Everything here comes
from that manual; where the manual is silent, the decision taken is marked **[decided]** so it is applied the same way
everywhere. One C++ core (`s20/core/`, freestanding, no libc) runs the whole machine; the Android app runs it as
WebAssembly (`s20/s20.wasm`), the VST3 / standalone runs it natively. Hosts only forward key presses, knobs, audio,
MIDI and disk images, and draw the panel state the core reports on the faceplate photo (`s20/faceplate.jpg`).

## 1. Hardware facts
- 16-bit linear, sampling 32 / 16 / 8 kHz, stereo or mono (mono = LEFT input only). 8 voices; a stereo bank uses 2.
- Memory (user area, in 32 kHz mono seconds): 1 MB standard = 14.0 s = **448,000 words**; +4 MB SIMM = 79.5 s =
  **2,544,000 words**; +16 MB SIMM = 262.1 s = **8,387,200 words**. A word = one 16-bit sample of one channel;
  a stereo frame uses 2 words. 16 kHz uses half the words per second, 8 kHz a quarter.
- ADC: 4th order 64x sigma-delta. DAC: 4th order 64x, 8x interpolation filter. **[decided]** model: the mixer runs at a
  fixed 32 kHz; each voice steps through its sample at `ratio = fs_sample/32000 * pitch` with linear interpolation
  (the period's character), voices are summed, scaled by LEVEL and the MIDI CC7 volume of their channel, clipped to
  16 bits, then the DAC's interpolation filter (steep linear-phase low-pass at ~14.5 kHz, >80 dB stop band by 16 kHz)
  takes it to the host rate; an output coupling high-pass (~7 Hz) and MAIN VOLUME (audio-taper) follow. The input
  goes host rate -> 32 kHz through the ADC's equivalent steep anti-alias filter, REC LEVEL (audio-taper, up to +12 dB),
  16-bit quantisation with TPDF-free truncation; 16 / 8 kHz recordings are decimated from 32 kHz with the same
  steep filter design scaled to the new Nyquist.
- 16 banks, each one sample (mono or stereo) plus its edit parameters. Volatile: power off loses everything.
- Built-in 3.5" floppy (2HD / 2DD). Usable capacity: 2DD holds 12 s mono 32 kHz (**768,000 bytes of sample data**),
  2HD holds 25 s (**1,600,000 bytes**). **[decided]** disk access runs at ~45 KB/s in "real" drive speed (host option
  "Fast disk" makes it instant); the drive LED (host-drawn, under the faceplate) lights while accessing.

## 2. Power on
Display blinks (all segments, 3 x 250 ms), then shows `r 0` / `r 4` / `r16` (SIMM size) for 1.2 s, then the ready
display. Bank 1 is loaded with the **test tone** from ROM (**[decided]** 440 Hz sine, 32 kHz mono, 1.0 s,
-6 dBFS, loop OFF, its MIDI defaults like every bank). If a readable S20 disk with an ALL file is in the drive, `AL 1`
loads automatically instead (and the test tone is not loaded). S-series library disks do not autoload.

**Ready / Play mode display [decided]:** the current MIDI program number in brackets, `[  1]`: digit 0 = `[`
(segments a,d,e,f), digits 1-2 = number right-aligned (1..99; 100..128 use digits 0-2 and drop the `[`), digit 3 = `]`
(a,b,c,d). (The manual prints it as "< 1 >".)

## 3. Keys (front panel)
`BANK 1..16, REC, ERASE(DELETE), HOLD/LOOP(PLAY), STOP, ALL STOP(STOP), REVERSE, SEQ, EDIT, TAP, COARSE(STEREO/MONO),
-, +, UP, DOWN, LEFT, RIGHT`. Knobs: MAIN VOLUME, REC LEVEL. LEDs: REC (red), SEQ, EDIT, 16 bank LEDs, 7 column LEDs
(TRIM LOOP PITCH LEVEL PROG. MIDI DISK), 5 row LEDs (also the LEVEL METER). Display: 4 x 7-segment + decimal points.

- **-/+**: step; auto-repeat after 400 ms at 12/s, accelerating to 40/s after 2 s. Pressing the other of -/+ while one
  is held = fast (x10 per step) in the direction of the FIRST held key ("press [+] while holding [-] decreases rapidly").
- **COARSE + -/+**: changes the first two digits of the display (i.e. +/- 100 display units, see TRIM). COARSE while sampling (record standby) toggles stereo/mono.
- **Cursor keys** in Play and Sequence mode: hold UP = total sampling time in seconds (32 kHz mono, `14.0`, `79.5`,
  `262.1`); hold DOWN/LEFT/RIGHT = remaining free time (same units). Released -> previous display.
  In Edit mode they move the matrix LEDs (column = LEFT/RIGHT, wraps; row = UP/DOWN, wraps).

## 4. Play mode
- Bank LED lit = bank holds a sample. Pressing a lit bank key plays it (bank keys are velocity-less: full level).
- Loop modes (LOOP/ONE SHOT parameter): `on` loops (loop = LOOP LENGTH back from END) while key held, release starts
  RELEASE; `oFF` plays once while held, stops at end or on release (RELEASE env); `HoLd` key press starts looping and it
  keeps looping after release, stop with STOP+bank or ALL STOP; `on-S` one shot, plays to end regardless of release.
- **bank then HOLD/LOOP** (bank held, HOLD/LOOP pressed): that bank's loop latches (keeps playing after release). Only for
  loop modes `on`/`HoLd`; a one-shot / `oFF` bank ignores it.
- **HOLD/LOOP then bank** (HOLD/LOOP held first): all other latched loops stop, this one starts latched ("switching").
- **STOP + bank**: stops that bank (release env). **ALL STOP**: stops every voice immediately (5 ms fade).
- **REVERSE**: while held, voices of banks whose keys are held run backwards from their current position; release
  REVERSE -> forward again from where it is. Bank pressed with REVERSE already held starts at END going backwards.
  Latched loops whose keys are released are not affected.
- **TAP**: tapping sets the current tempo = 60 / mean of the last up-to-4 intervals (reset if a gap > 2 s); display
  shows BPM (`120.0`, one decimal; >999.9 as integer; >9999 as `^^^^`) for 1.5 s. In Edit mode with NEW TEMPO selected
  it writes NEW TEMPO of the edit bank. **TAP + bank**: re-triggers the beginning of the sample every beat at the
  current tap tempo while both are held (stutter); -/+ while held change that tempo by 0.1 BPM (COARSE: 10).
- **ERASE + bank**: clears the bank's sample (and frees its memory; parameters reset to defaults). LED goes off.
- Polyphony 8 (stereo = 2). Stealing when full: oldest voice among banks with PRIORITY `0`, then `1`, then `HiGH`.
  **MONO TRIGGER on**: starting a bank stops every other voice of a bank with MONO TRIGGER on (choke group), and its own
  previous voice.
- MIDI notes play banks as a sound module (section 9); NOTE ASSIGN maps notes to panel keys instead.

## 5. Sampling (from Play mode; EDIT and SEQ LEDs off)
1. Press **REC**: record standby, REC LED blinks (2 Hz); level meter on the 5 row LEDs (bottom = -30, -18, -12, -6,
   top red = -0.5 dBFS, 1.5 s peak hold); display `S 50`: left `S` when stereo (blank when mono), right = trigger level
   0..100 (`S100`). The trigger value **blinks** while the input exceeds the trigger level.
2. Hold **REC**: display shows the sampling frequency `SA32` / `SA16` / `SA 8`; -/+ while REC held changes it. On
   release the standby display returns.
3. **-/+** (REC not held): trigger level 0..100 (default 0). **[decided]** threshold: level n -> -60 + 0.6 n dBFS.
4. **COARSE**: stereo/mono toggle (default mono).
5. **Bank key**: trigger 0 -> recording starts at once (erasing the bank's previous sample first); trigger 1..99 ->
   waits for input above the threshold (REC LED steady; **[decided]** display `----` blinking)
   — REC pressed while waiting starts at once; trigger 100 -> standby for that bank (bank must be clear; a full bank
   shows `uSEd` for 1 s and stays in standby), REC starts. STOP or any cursor key cancels standby.
   Recording: REC LED steady, display counts seconds `0.0`, `1.2`, ...; the bank's LED blinks.
6. **STOP** ends the recording (also auto-stops when memory is full). **HOLD/LOOP** ends it and starts latched loop
   playback of the new sample (if a latched loop was playing, it is replaced by the new one).
   New sample: START 0, LENGTH = whole, LOOP LENGTH = whole, loop mode `on`, sample's fs/stereo as recorded.
   After recording the S20 stays in standby (REC + bank again for the next).
- No free memory: `FuLL` blinks, nothing recorded.
- In standby, **HOLD/LOOP + a bank holding a sample** starts latched playback of it.
- Leave sampling: REC again in standby (no bank pending) -> Play mode.

## 6. Edit mode (EDIT; LED on). Matrix
| row \ col | TRIM | LOOP | PITCH | LEVEL | PROG. | MIDI | DISK |
|---|---|---|---|---|---|---|---|
| 1 | START POINT | LOOP/ONE SHOT | TRANSPOSE | LEVEL | KEYRANGE HIGH | MIDI TRANSPOSE | LOAD |
| 2 | START FINE | DISCARD | SAMPLE TUNE | MIDI VELOCITY | KEYRANGE LOW | MASTER TUNE | SAVE |
| 3 | SAMPLE LENGTH | LOOP LENGTH | CONSTANT PITCH | RELEASE | PROG. NO. | P.CHANGE CHANNEL | DELETE |
| 4 | LENGTH FINE | LOOP FINE | BEND | MONO TRIGGER | MIDI CHANNEL | NOTE ASSIGN | FORMAT |
| 5 | BEAT | SAMPLE TEMPO | NEW TEMPO | RESAMPLE | PRIORITY | OUT/THRU | MASTER TEMPO |

Edit starts at TRIM / START POINT with the last played bank (bank 1 if none) selected; only that bank's LED is lit.
Pressing a bank key selects it **and plays it**. Parameters apply to the selected bank (MIDI column and MASTER TEMPO
are global). A bank without a sample shows `----` for sample parameters (TRIM, LOOP lengths, BEAT/TEMPO, RESAMPLE) and
-/+ do nothing. Values change live.

**TRIM / LOOP points** (in sample frames at the sample's own rate; `end = start + length`, loop start = end - loop):
- START POINT shows `start / 10000` (0..838), START FINE shows `start % 10000` with leading zeros (`0420`). Same for
  SAMPLE LENGTH / LENGTH FINE and LOOP LENGTH / LOOP FINE. -/+ on the high part moves by 10,000 frames, on FINE by 1;
  **[decided]** COARSE changes the display's first two digits: high part +/-100
  (x10,000 frames), FINE part +/-100 frames. Carries/borrows between high and fine are natural (it is one number).
- Clamp: start in [0, total-1]; length in [1, total-start]; loop in [1, length]. Changing start keeps length if it fits.
- With the bank key held: changing START replays from the new start each change; changing LENGTH or LOOP plays from
  0.5 s (16,000 frames at 32 kHz, scaled to fs) before the end.
**LOOP/ONE SHOT**: `on` / `oFF` / `HoLd` / `on-S`. Default `on` for recordings, `oFF` for the test tone.
**DISCARD**: -/+ choose `diSc` (discard outside start..end — if loop > length, keeps end-loop..end too) / `rEuS`
(reverse the sample data, points mirrored) / `CoPy` (copy current bank to the bank pressed) / `InIt` (bank
parameters to defaults, sample kept). Execute: **REC + bank** (for CoPy the bank is the destination; needs free memory,
else `FuLL`). Display `donE` 0.6 s after executing.
**TRANSPOSE** -50..+50 (`-50`, `  0`, ` 12`). **SAMPLE TUNE** 0..99; + from 99 -> 0 and TRANSPOSE +1; - from 0 -> 99
and TRANSPOSE -1 (bounded by TRANSPOSE's range). **CONSTANT PITCH** `on`/`oFF` (default oFF): on = MIDI notes don't
change pitch (TRANSPOSE/TUNE still apply). **BEND** 0..24 semitones (default 2), MIDI only.
**BEAT** `0.5` (1/2), 1..64 (default 4). **SAMPLE TEMPO** = 60 * BEAT * fs / LOOP LENGTH (BPM, display `120.0`; ≥1000
as integer; >9999 `^^^^`); -/+ change it by 0.1 (COARSE 10) and rewrite LOOP LENGTH = round(60*BEAT*fs/tempo)
(clamped). **NEW TEMPO** default = SAMPLE TEMPO (follows it until edited; `----` until the bank has a sample);
range 1.0..9999; playback pitch ratio x= NEW TEMPO * (1 + MASTER TEMPO/100) / SAMPLE TEMPO for bank-key and MIDI
playback (it is a speed change: pitch moves with tempo). TAP writes NEW TEMPO here.
**MASTER TEMPO** (global, DISK row 5) -13.6 .. +15.8 percent in 0.1 steps (`-13.6` shown as `-136` + DP).
**LEVEL** 0..99 (default 99; **[decided]** gain dB = 40*log10(LEVEL/99), 0 = silent).
**MIDI VELOCITY** `on`/`oFF` (default on): velocity curve gain = (vel/127)^1.5. **RELEASE** 0..100 (default 5):
0 = instant (2 ms), 1..99 exponential release, time to -60 dB = 0.01 * 1.0715^RELEASE s (... 99 -> ~9 s),
100 = never releases (sustains until STOP/ALL STOP or it ends). Applies to bank key and MIDI note off.
**MONO TRIGGER** `on`/`oFF` (default oFF). **RESAMPLE**: shows `SA32`/`SA16`/`SA 8`/`SA 4`; each REC halves the
sample's fs (steep low-pass then decimate, points halved, memory freed) down to 4 kHz.
**KEYRANGE HIGH / LOW** 0..127 (default 127 / 0). **PROG. NO.** 1..128 (**[decided]**
default = bank number, so program change n selects bank n chromatically). **MIDI CHANNEL** `on`(omni) or
1..16 (default 1). **PRIORITY** `0`/`1`/`HiGH` (default 1).
**MIDI TRANSPOSE** -24..+24 (global). **MASTER TUNE** 0..99 cents with carry into MIDI TRANSPOSE (global; neither
affects CONSTANT PITCH banks). **P.CHANGE CHANNEL** `on` / 1..16 / `oFF` (default on). **NOTE ASSIGN** display
`F 36` (off) / `n 36` (on) — first character = state (-/+ toggle), right = base note 0..127 (COARSE + -/+ changes it).
**OUT/THRU** `out` / `thru` (default out).
Numbers: right-aligned, negative with `-`. ON/OFF as `on` / `oFF`.

## 7. Disk (Edit mode, DISK column). Codes on the display
Errors: `noFo` no disk / not S20-formatted (for SAVE/DELETE; LOAD also accepts S-series disks), `Prot` write
protected, `FuLL` not enough memory / disk space, `----` no files, `Err` read error.
File list codes (LOAD/DELETE): `AL n` ALL file n; `An.bb` raw sample of bank bb in ALL file n (no parameters; DP after
n); `An.SE` sequence inside ALL file n; `S  n` single sample file; `SE n` sequence file; `S9 n` S900/S950 sample;
`S1 n` S1000/S1100 sample (stereo pairs `-L`/`-R` load into one bank); `S3 n` S2800/S3000/S3200 sample.
(numbers right-aligned; up to 99 / 999 as space allows).
- **LOAD**: REC -> file list (-/+); for one-sample files press the destination **bank** (its LED lights; default =
  edit bank); REC -> the code blinks (EDIT or cursor cancels); REC -> loads (`LoAd`, drive LED). An ALL file replaces
  everything (all banks, parameters incl. global MIDI and sequence). Not enough memory -> `FuLL`, nothing loaded.
  Continued data: at the end of a disk `con` blinks; insert the next disk, REC continues; any other key cancels
  (incomplete sample is discarded). A continued disk can't be loaded first (shows `con`). S01 ALL files: banks with
  no sample get LEVEL 0.
- **SAVE**: REC -> `ALL` / `SA` / `SEq` (-/+); for `SA` press the bank; REC -> `Go`; if the disk already has files,
  -/+ toggles `Go` / `CLEA` (erase disk first); REC -> `SAuE` while saving (the bank LED blinks for samples) -> the new
  file's code (`AL 3`) shown 2 s. Files are numbered per type in save order. Disk full during save: `FuLL` blinks; insert
  another S20-formatted disk and REC -> `CLEA` blinks (it will be erased), REC continues; the last disk ends with `con`
  shown. Any other key cancels.
- **DELETE**: REC -> file list; REC -> blinks; REC -> `dFLP`; REC -> deleted (`donE`). EDIT/cursor cancels. An
  ALL file is deleted whole; files inside ALL can't be deleted alone (**[decided]** `Err`).
- **FORMAT**: REC -> `For` (already S20) / `UnFo` (not) / `Prot`; REC -> `2Hd` / `2dd` (-/+); REC -> `Go` blinking;
  REC -> `ForH` / `Ford` while formatting (real speed ~30 s / ~20 s), then the display goes blank 0.5 s and returns.
  Formatting a 2DD-size image as 2HD is refused (`Err`).
- **MASTER TEMPO** lives in this column (row 5) and is not a disk operation.

## 8. Sequence mode (SEQ; LED on; REC/DELETE/PLAY/STOP labels active)
Song = 4 tracks, ~30,000 steps total (**[decided]** 30,000 events across all tracks; 1 ms time resolution, times
measured from the start of recording; max 65 minutes). Recordable: bank keys (down/up), HOLD/LOOP, REVERSE, STOP,
ALL STOP (**[decided]** TAP / TAP+bank stutter are not recorded).
- Display: track status, digit i = `i` if track i has data, else `-` (`12--`; `----` if none).
- **REC**: recordable (empty) tracks blink; REC held + -/+ selects the track to record (only empty ones; `FuLL` if none).
  Then the first **bank key** starts recording (it is recorded at t=0), or **PLAY (HOLD/LOOP)** starts recording
  silently (other tracks play along). Display while recording: `rEc3` (track number). **REC** stops and stores; STOP
  (ALL STOP) also stops but is recorded first (it will cut the playback there).
- **PLAY (HOLD/LOOP)**: plays all recorded tracks from the start (selected tracks: hold PLAY + -/+ chooses one track
  `1`..`4` or `ALL`; stop first). While playing, the playing tracks' digits show a decimal point. Ends when the last
  event has played. **STOP (ALL STOP)** stops playback (and all voices).
- **DELETE (ERASE)**: hold DELETE + -/+ selects a track (its number blinks). DELETE + REC erases the whole track;
  DELETE + bank (stopped) erases that bank's events in the track; during playback DELETE + bank held erases that bank's
  events while held (punch-out). Releasing DELETE before the bank undoes that partial erase.
- Bank keys keep playing samples in Sequence mode. Leaving with SEQ (stops play/record).

## 9. MIDI (sound module)
Receives: note on/off (vel 1..127), pitch bend (per bank BEND range, 14-bit), CC7 volume (per channel), CC64 sustain,
CC123 all notes off, program change (P.CHANGE CHANNEL), no clock, no SysEx (**[decided]** ignored).
A note on channel c plays every bank with: sample present, (MIDI CHANNEL == c or on), PROG.NO. == current program
(the last program change received; initial 1), KEYRANGE LOW <= note <= HIGH. Pitch: C3 = note 60 = original pitch;
`semis = (CONSTANT PITCH ? 0 : note - 60 + MIDI TRANSPOSE + MASTER TUNE/100) + TRANSPOSE + TUNE/100`.
Loop mode applies (on/oFF/HoLd/on-S) with note-off = key release; RELEASE applies.
**NOTE ASSIGN on**: notes base+offset press/release panel keys instead (offsets: BANK1..16 = 0..15, HOLD/LOOP 18,
STOP 19, ALL STOP 20, REVERSE 21, SEQUENCE 22, TAP 23) on any channel; the sound-module function is off. With OUT/THRU
= out, panel key presses are SENT as notes (channel 1, velocity 127 / note off) (**[decided]** only when NOTE ASSIGN = on). With `thru`, every received byte is echoed to MIDI out.
Transmit channel fixed to 1.

## 10. Host features (around the faceplate, not on it)
Power switch (STANDBY/ON — re-boots, memory lost unless "keep memory" is on), SIMM choice (none / 4 MB / 16 MB, needs
a power cycle), floppy drive (insert/eject, write-protect tab, drive LED, disk box: new blank disk 2HD/2DD, import
`.img` / S20 disk image files, put WAV/AIFF files onto a disk as `S` sample files, export a disk image), audio input
device, MIDI in/out device, "Fast disk", "Keep memory when closed" (plugin state / app storage), input monitor
(the S20 has no input monitoring through OUTPUT: off by default).

## Core decisions
These are choices the manual leaves open, made by the core (`s20/core/S20.h`).

### Numbers and controls
- **Loop length clamp.** LOOP LENGTH is clamped to [1, END], not to [1, LENGTH]. This keeps reachable the DISCARD case where the loop is longer than the length.
- **Display alignment.** Words are left-aligned and values right-aligned.
- **COARSE.** COARSE steps by ×100 display units on numeric parameters. On NOTE ASSIGN it steps the base by ±1. List parameters ignore COARSE.
- **Tempo.** NEW TEMPO steps by 1.0 at or above 1000. Tap and stutter tempo defaults to 120.0, and the stutter period comes from the tap tempo.
- **Knob tapers.**
  - MAIN VOLUME: dB = -60·(1-v), and 0 is mute. Default 1.0.
  - REC LEVEL: dB = -60+72·v, so 0.8333 is unity. Default 0.8333.
  - Both are smoothed.
  - A 7 Hz DC-blocking high-pass sits on the output.
- **Meter.** Decays at 0.067 dB/ms. The peak dot holds for 1.5 s.
- **Message times.** The trigger value blinks over a 100 ms window. FuLL, Err and noFo show for 1.5 s, donE for 0.6 s, and a save code for 2 s.
- **Key repeat.** -/+ auto-repeat starts after 400 ms at 12 steps/s and speeds up to 40 steps/s after 2 s.

### Keys and modes
- **REC in Sampling.** A short REC tap (under 400 ms, with no -/+ used) leaves Sampling. A long hold only shows fs.
- **Sequencer REC standby.**
  - REC enters standby on the first empty track.
  - Holding REC and using -/+ selects the track.
  - A short tap of REC (under 400 ms, with no -/+ while held) cancels standby.
  - A bank key, or PLAY, starts recording.
- **PLAY held.** While PLAY is held the display shows " ALL" or "tr n" (the selection).
  - Pressing PLAY starts playback of the selection.
  - Changing the selection with -/+ while PLAY is held restarts playback with the new selection.
  - Selecting an empty track is silent until a non-empty selection is reached.
  - Playback ends after the last event.

### Voices
- **Stealing.** Voices that are already fading are stolen first, then priority 0, then 1, then HiGH, oldest first.
  - A stolen voice is cut at once.
  - A mono retrigger fades the old voice over 2 ms.
  - ALL STOP fades over 160 samples. RELEASE 0 is a 64-sample fade.
  - RELEASE 1..99 is exponential, reaching -60 dB at 0.01·1.0715^R s. RELEASE 100 sustains.
- **Reverse looping.** It wraps within the loop region only when the play position crosses the loop start.
- **MIDI.**
  - CC7 curve is (v/127)², default 127.
  - Panel-triggered voices use the bank's MIDI channel (omni counts as channel 1).
  - Pitch bend applies even with CONSTANT PITCH.

### Sampling and RESAMPLE
- **Low sample rates.** Recordings at 16 kHz and 8 kHz go through half-band and quarter-band decimators. Their group delay (T/2) is lost at the end of the take.
- **Mono input.** With a mono input (`in_r == NULL`), R is 0.
- **Input quantisation.** Input is truncated (floor).
- **RESAMPLE.**
  - It runs as a chunked job (1024 frames per ms). Keys are ignored while it runs.
  - It needs fs ≥ 8000.
  - A non-standard rate shows as SAnn.

### Disk
- **Idle displays.** LoAd / SAuE / dEL / Frnt.
- **Entry codes.** "A1. 5" (ALL), "S  1" (sample), "SE 1" (sequence), "S9 n" (Akai).
- **Payload formats.**
  - Formats are documented at the top of S20.h: ALL 'S20A', Sample 'S20S', Sequence 'S20Q', Snapshot 'S20M'.
  - In the ALL header, the bank mask is at +6 and the sequence bytes are at +12.
  - Virtual An.bb / An.SE entries open the ALL payload at byte 0.
- **What a load restores.**
  - A sample file keeps its saved parameters, PROG NO included.
  - An.bb loads with default parameters.
  - An Akai load maps start/end/loop points, loop mode and tune.
- **Edge cases.**
  - Copying a bank onto itself shows donE. Copying an empty bank does nothing.
  - An SA save of an empty bank shows "----".
  - Deleting a virtual entry gives Err.
  - A Prot status blocks the REC advance when formatting.
- **S01 LEVEL-0 rule.** Not implemented: the disk layer has no S01 kind.

### Host API
- **Power on.** `s20_create` powers the machine on and runs the boot sequence, autoload included.
- **Snapshots.** Loading a snapshot skips autoload.
- **`s20_disk_put_sample`.**
  - The name is ignored, because the Disk API has no name field.
  - Float input is quantised by rounding.
- **Added exports** (not in s20_api.h):
  - `s20_layout_keys/leds/display/knobs/face` (in s20_layout_api.h).
  - Wasm-only `s20_wasm_arena(size)`, `s20_wasm_buffer(n)` and `s20_panel_size()`.

### DSP
- **Resamplers.** Kaiser windowed-sinc at 90 dB.
  - They use exact polyphase where the rate ratio allows. Otherwise they use 1024 interpolated phases.
  - DAC passband is 14.5 kHz and stopband 16 kHz. Below a 32 kHz host rate the edges become 0.453·R / 0.5·R.
