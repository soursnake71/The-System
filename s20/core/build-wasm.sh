#!/bin/sh
# Builds s20/s20.wasm: the whole S20 core (s20_c.cpp + S20.h + the disk code), freestanding, no libc.
# Needs clang (>= 15) with the wasm32 target and wasm-ld. Exports every s20_* function plus `memory`.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/../s20.wasm}"
CXX="${CXX:-clang++}"
"$CXX" --target=wasm32 -O2 -nostdlib -ffreestanding -fno-exceptions -fno-rtti -std=c++17 \
  -mbulk-memory -mnontrapping-fptoint -msign-ext -fvisibility=hidden \
  -Wl,--no-entry -Wl,--export-dynamic -Wl,--export=__heap_base -Wl,-z,stack-size=1048576 -Wl,--strip-debug \
  -I"$HERE" -o "$OUT" "$HERE/s20_c.cpp"
echo "built $OUT ($(wc -c < "$OUT") bytes)"
