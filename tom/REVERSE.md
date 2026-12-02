# Sequential Circuits TOM (model 420): reverse-engineering notes

Source material: the Tauntek "TOM16" package. It contains the v1.6 firmware `Tomv16.bin` (16 KB, Z80) and 16 sound cartridge images. `TOM16.bin` is the same carts joined into one 8 Mbit image. No ROM data is in this repository. The app loads the user's own files and keeps them in the browser (IndexedDB).

Each finding is marked:
- **[fw]**: read from the disassembly.
- **[data]**: measured from the ROM contents.
- **[review]**: taken from 1985 magazine reviews (Electronics & Music Maker, International Musician, Electronic Soundmaker, 12T).
- **[est]**: an estimate.

## CPU and I/O [fw]

| Address | Use |
|---|---|
| `0x0000` | Reset: `IM 1`, `SP = 0x82A4`, then the init calls. |
| `0x0038` | IRQ (RST 38): the timer and sequencer tick, plus the LED and display multiplex on ports 0x84, 0xC4 and 0x87. |
| `0x0066` | NMI: MIDI receive. It reads the 6850 ACIA (status `0x4002`, data `0x4003`) into a 128-byte ring buffer at `0x80BC`. Active sensing (`0xFD` after masking) is filtered out. The ACIA control word is `0x95` (÷16, 8N1, RX interrupt), and `0xB5` also enables the TX interrupt for MIDI out. |
| RAM | `0x8000`–`0x82FF`, with the stack at `0x82A4`. |
| Out ports | 0x20, 0x80–0x87, and 0x8E/0x96/0x9E/0xA6/0xAE/0xB6/0xBE (eight strobes on A3–A5). 0x9E selects the sound chip. 0xA6 clears the cart address counter and 0xAE steps it. |
| In ports | 0x81 (switches/status), 0x82 (cart data, low nibble), 0x3A. |

## Cartridge format [fw + data]

The firmware reads the cart header at `0x08C9–0x0954`. Tauntek's v1.6 cart-bank patch is at `0x3724`.

**Layout and header**
- A cart is two 32 KB chips: CS6 (I610), then CS3 (I611).
- The header is read one nibble at a time, from the low nibble of every second byte.
- The first nibble is skipped. Then come `5`, `A` (the magic), then `N`, the number of sounds.
- Each sound then has 9 nibbles: start (4, little-endian), length (4) and flags (1).

**Addressing**
- Addresses count 16-bit words, so a byte address is 2 × word.
- The firmware loops over chips `0xC0`, `0x80`, `0x40` and `0x00` (held at `0x81A2`) and ORs the chip number into bits 14–15 of the start.
- So the single-chip 8-sound carts (TR-909, TR-606, Special FX, Alt) put their data in the second chip and use start words of `0x4080` and up.

**Sample data**
- Each sample is 8-bit sign/magnitude: 3-bit chord plus 4-bit step. This is the AM6070 companding law: `±(((2·step + 33) << chord) − 33)`, 13-bit range, full scale 8031.
- Each sound ends in 0x00 bytes.

**Checks**
- Every start + length lands on the next sound's start, on all 16 carts.
- The internal set is Bass 1500 B, Snare 3037 B, Tom 1 8188 B, Tom 2 8188 B, Open Hat 9468 B, Closed Hat 2044 B, Crash 29692 B and Claps 2812 B.
- The flags nibble (0, 1 or 4) is not decoded yet.

**TOM16.bin slot order** (from `comb.bat`):

| Slot | Cart |
|---|---|
| 0 | Internal |
| 1 | Basic |
| 2 | Latin |
| 3 | Contemporary |
| 4 | Special FX |
| 5 | Drumware Rock |
| 6 | Drumware Tech |
| 7 | Drumware Perc 3 |
| 8 | Drumware Orchestra |
| 9 | Drumware Hip |
| 10 | Drumware 808 (32 KB) + 808 Open Hat (32 KB) |
| 11 | Alt 8 |
| 12 | TR-909 |
| 13 | CR-78 B |
| 14 | CR-78 A |
| 15 | TR-606 |

## Sequencer timing [fw + review]

- **Error Correct** (quantize) table at `0x33B0`. The display values are 2, 4, 6, 8, 12, 16, 24, 32, 48 and 96. The tick counts are 48, 24, 16, 12, 8, 6, 4, 3, 2 and 1. A half note is 48 ticks, so the sequencer runs at **24 PPQ** and its finest step is a 1/96 note. The app and the plugin run their sequencer at 24 PPQ too (older projects saved at 96 PPQ are scaled down when they load).
- **Tempo:** there is a reciprocal tempo table at `0x3000`, and the 7-segment font is at `0x3320`. The tempo range is 40–240 BPM [review].
- **Clock in:** 24, 48 or 96 PPQ. **Clock out:** 0.5, 1, 1.5, 2, 3, 4, 6, 8, 12 or 24 PPQ [review].

## MIDI [fw]

The parser starts at `0x20CC`.

**Note map**
- Note On, notes `0x23–0x3C` (35–60), go through the table at `0x343F`:

| Notes | Voice |
|---|---|
| 35, 36 | Bass |
| 37, 39 | Claps |
| 38, 40 | Snare |
| 41, 43 | Tom 1 |
| 42, 44 | Closed Hat |
| 45, 47 | Tom 2 |
| 46 | Open Hat |
| 49, 51 | Crash |
| 48, 50, 52, 53, 55, 57, 59, 60 | Cart voices 8–15 |

- Note 61 toggles reverse.
- Notes 62–64 set pan. They store `0x40`, `0xC0` or `0x80` at `0x8211`, which looks like two output-enable bits, so the pan is **L / C / R**.
- Notes 65–96 play 32 tunings (`0x23B4`).

**Velocity**
- Level = `vel >> 4`, plus 1 when below 7 (`0x2367`). That gives 8 volume levels.
- The level table at `0x3500` is 8 rows of `L, ¾L, ½L, ¼L`. Row 0 is `0x22`, row 7 is `0xFF`.

**Other messages**
- Program change, pitch bend (tuning), CC, song select `F3`, song position `F2` and SysEx `F0` are all handled.
- Clock `F8`, start `FA`, continue `FB` and stop `FC` are handled at `0x2580–0x25EE`.

## Voice circuit [est + review]

- **What the reviews say:** 8 voices, 32 tuning steps, 8 volume levels, L/C/R pan and reverse. Up to four simultaneous plays of one sound ("Stack"). Stereo outputs only, with no individual outs.
- **Voice clock:** **≈25 kHz** at the default tuning [est]. At that rate the internal kick's fundamental is about 67 Hz, the snare about 180 Hz and the toms 105/120 Hz, and the hats reach almost to Nyquist. The schematic (TM420 service manual) could not be found, so the clock is a setting in the app.
- **Model chain:**
  1. ROM byte.
  2. AM6070 law.
  3. Band-limited zero-order hold at the voice clock.
  4. VCA (level table).
  5. L/C/R summing.
  6. 2-pole reconstruction filter.
  7. 8 Hz coupling high-pass.
  8. Op-amp soft clip.

## Effects (not from the TOM)

- **REV7-style reverb:** a model of the Yamaha REV7's blocks. Pre-delay, early-reflection patterns (hall, room, plate, random, gate, reverse), 4 diffusers, an 8-line Householder FDN with damping set by the RT HIGH ratio, a gate, HPF and LPF, and the wet path band-limited to 12 kHz to stand in for the 31.25 kHz converters.
- **TC 2290-style delay:** stereo or ping-pong delay up to 4 s, tempo sync, modulation, and high/low cut in the feedback. It also has the "dynamic delay" ducker: threshold, amount and release.
- Both are functional models, not copies of those units' code.
