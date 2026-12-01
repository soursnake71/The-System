#!/bin/sh
# Compile the engine to WebAssembly with plain clang + wasm-ld (no Emscripten needed).
set -e
cd "$(dirname "$0")"
clang++ --target=wasm32 -O3 -std=c++17 -nostdlib -ffreestanding -fno-exceptions -fno-rtti -fno-builtin \
  -Wl,--no-entry -Wl,--export-dynamic -Wl,--strip-all -Wl,-z,stack-size=65536 \
  -o t2k.wasm wasm_api.cpp
ls -l t2k.wasm
