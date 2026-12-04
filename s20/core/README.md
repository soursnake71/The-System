# S20 core

The S20 machine in freestanding C++17: no libc, no STL, no heap, no exceptions or RTTI, and no static constructors. The same sources build the wasm module and link into the VST3.

| File | Role |
|---|---|
| `S20Base.h` | Integer types, math, arena |
| `S20.h` | `s20::Machine`: panel, voices, sampling, edit, sequencer, disk menus, MIDI, DSP, snapshot |
| `S20Disk.h`, `S20DiskImpl.h` | Floppy image (owned by the disk agent) |
| `s20_api.h` | Public C ABI |
| `s20_layout_api.h` | Faceplate geometry exports (`s20_layout_*`) |
| `s20_c.cpp` | C ABI forwarders, plus the wasm arena and buffer helpers |
| `test.cpp` | Native test harness, driven only through the C ABI |
| `build-wasm.sh` | Builds `../s20.wasm` |

## Build

    ./build-wasm.sh                                   # -> s20/s20.wasm (no imports)
    g++ -O2 -std=c++17 -I. test.cpp s20_c.cpp -o s20test
    ./s20test [--only=boot,tone,sampling,edit,trim,discard,voices,tap,midi,seq,disk,snapshot,filters] [wav-dir]

The test harness writes WAVs into `wav-dir`, so their spectra can be checked offline.

## Behaviour

- All memory comes from one arena of `s20_memory_needed()` bytes. Rendering is real-time safe.
- The internal clock is 32 kHz. Every timer counts in audio frames.
- Kaiser polyphase resamplers connect the internal clock to any host rate from 8 kHz to 192 kHz.

Decisions not covered by the spec are listed in `../SPEC.md` under "Core decisions".
