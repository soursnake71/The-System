#!/bin/sh
# Builds and runs the floppy drive test: S-series images from make-akai-img.py (independent of the C++),
# the native test (ASan/UBSan), then validates the S20 images the C++ wrote with the Python checker.
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$(mktemp -d)}
mkdir -p "$OUT"
python3 -I "$HERE/tools/make-akai-img.py" make "$OUT"
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I"$HERE/core" "$HERE/core/disktest.cpp" -o "$OUT/disktest"
"$OUT/disktest" "$OUT"
for f in s20dd s20cont1 s20cont2; do python3 -I "$HERE/tools/make-akai-img.py" check "$OUT/$f.img"; done
clang++ --target=wasm32 -nostdlib -ffreestanding -fno-exceptions -fno-rtti -std=c++17 -O2 -Wall -Wextra \
  -I"$HERE/core" -x c++ -c - -o "$OUT/disk.wasm.o" <<'CPP'
#include "S20Disk.h"
extern "C" int s20_disktest_probe(s20::Disk* d, s20::DiskEntry* e) { return d->list(e, 4) + (int)d->freeBytes(); }
CPP
echo "disk test: all passed"
