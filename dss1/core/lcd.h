// HD44780-type 2 x 20 character LCD as used on the DSS-1 front panel (driven by the 8155 on KLM-780:
// port A = data bus, port C bit 0 = E, bit 1 = R/W, bit 2 = RS). The font is the A00 ROM's 5 x 8 set for ASCII,
// with eight user characters in CGRAM.
#pragma once
#include <cstdint>
#include <cstring>

namespace dss {

struct Lcd {
  uint8_t ddram[128] = {};
  uint8_t cgram[64] = {};
  uint8_t addr = 0;
  bool cgMode = false, inc = true, shiftOnWrite = false, displayOn = true, cursorOn = false, blinkOn = false;
  bool eightBit = true, twoLine = true, nibbleHi = true;
  int shift = 0;
  int busy = 0;            // in CPU cycles
  uint8_t readLatch = 0;
  bool changed = true;

  void reset() { std::memset(ddram, 0x20, sizeof ddram); addr = 0; cgMode = false; inc = true; shift = 0; changed = true; }
  void command(uint8_t c) {
    busy = 200;
    if (c & 0x80) { addr = c & 0x7F; cgMode = false; return; }
    if (c & 0x40) { addr = c & 0x3F; cgMode = true; return; }
    if (c & 0x20) { eightBit = c & 0x10; twoLine = c & 0x08; return; }
    if (c & 0x10) {   // cursor / display shift
      if (c & 0x08) shift += (c & 0x04) ? -1 : 1; else addr = (uint8_t)((addr + ((c & 0x04) ? 1 : -1)) & 0x7F);
      changed = true; return;
    }
    if (c & 0x08) { displayOn = c & 4; cursorOn = c & 2; blinkOn = c & 1; changed = true; return; }
    if (c & 0x04) { inc = c & 2; shiftOnWrite = c & 1; return; }
    if (c & 0x02) { addr = 0; shift = 0; cgMode = false; busy = 8000; changed = true; return; }
    if (c & 0x01) { std::memset(ddram, 0x20, sizeof ddram); addr = 0; shift = 0; inc = true; cgMode = false; busy = 8000; changed = true; return; }
  }
  void data(uint8_t d) {
    busy = 200;
    if (cgMode) { cgram[addr & 63] = d; addr = (uint8_t)((addr + (inc ? 1 : -1)) & 63); }
    else { ddram[addr & 0x7F] = d; addr = (uint8_t)((addr + (inc ? 1 : -1)) & 0x7F); if (shiftOnWrite) shift += inc ? 1 : -1; }
    changed = true;
  }
  uint8_t readStatus() const { return (uint8_t)((busy > 0 ? 0x80 : 0) | (addr & 0x7F)); }
  uint8_t readData() {
    uint8_t v = cgMode ? cgram[addr & 63] : ddram[addr & 0x7F];
    addr = (uint8_t)((addr + (inc ? 1 : -1)) & (cgMode ? 63 : 0x7F));
    return v;
  }
  void tick(int cycles) { if (busy > 0) busy -= cycles; }
  // the 2 x 20 visible characters
  void text(char* out40) const {
    for (int r = 0; r < 2; r++)
      for (int c = 0; c < 20; c++) {
        int a = (r ? 0x40 : 0) + ((c + shift) % 40 + 40) % 40;
        out40[r * 20 + c] = (char)ddram[a];
      }
  }
  int cursorPos() const {   // -1 when no cursor shown, else 0..39
    if (!cursorOn && !blinkOn) return -1;
    int r = addr >= 0x40 ? 1 : 0, c = (addr & 0x3F) - shift;
    if (c < 0 || c >= 20) return -1;
    return r * 20 + c;
  }
};

// 5 x 8 glyphs for 0x20..0x7F (A00 ROM: 0x5C is the yen sign, 0x7E right arrow, 0x7F left arrow). Each glyph is
// 8 rows of 5 bits (bit 4 = leftmost).
static const uint8_t LCD_FONT[96][8] = {
  {0,0,0,0,0,0,0,0},{4,4,4,4,0,0,4,0},{10,10,10,0,0,0,0,0},{10,10,31,10,31,10,10,0},{4,15,20,14,5,30,4,0},{24,25,2,4,8,19,3,0},{12,18,20,8,21,18,13,0},{12,4,8,0,0,0,0,0},
  {2,4,8,8,8,4,2,0},{8,4,2,2,2,4,8,0},{0,4,21,14,21,4,0,0},{0,4,4,31,4,4,0,0},{0,0,0,0,12,4,8,0},{0,0,0,31,0,0,0,0},{0,0,0,0,0,12,12,0},{0,1,2,4,8,16,0,0},
  {14,17,19,21,25,17,14,0},{4,12,4,4,4,4,14,0},{14,17,1,2,4,8,31,0},{31,2,4,2,1,17,14,0},{2,6,10,18,31,2,2,0},{31,16,30,1,1,17,14,0},{6,8,16,30,17,17,14,0},{31,1,2,4,8,8,8,0},
  {14,17,17,14,17,17,14,0},{14,17,17,15,1,2,12,0},{0,12,12,0,12,12,0,0},{0,12,12,0,12,4,8,0},{2,4,8,16,8,4,2,0},{0,0,31,0,31,0,0,0},{8,4,2,1,2,4,8,0},{14,17,1,2,4,0,4,0},
  {14,17,1,13,21,21,14,0},{14,17,17,17,31,17,17,0},{30,17,17,30,17,17,30,0},{14,17,16,16,16,17,14,0},{28,18,17,17,17,18,28,0},{31,16,16,30,16,16,31,0},{31,16,16,30,16,16,16,0},{14,17,16,23,17,17,15,0},
  {17,17,17,31,17,17,17,0},{14,4,4,4,4,4,14,0},{7,2,2,2,2,18,12,0},{17,18,20,24,20,18,17,0},{16,16,16,16,16,16,31,0},{17,27,21,21,17,17,17,0},{17,17,25,21,19,17,17,0},{14,17,17,17,17,17,14,0},
  {30,17,17,30,16,16,16,0},{14,17,17,17,21,18,13,0},{30,17,17,30,20,18,17,0},{15,16,16,14,1,1,30,0},{31,4,4,4,4,4,4,0},{17,17,17,17,17,17,14,0},{17,17,17,17,17,10,4,0},{17,17,17,21,21,21,10,0},
  {17,17,10,4,10,17,17,0},{17,17,17,10,4,4,4,0},{31,1,2,4,8,16,31,0},{14,8,8,8,8,8,14,0},{17,10,31,4,31,4,4,0},{14,2,2,2,2,2,14,0},{4,10,17,0,0,0,0,0},{0,0,0,0,0,0,31,0},
  {8,4,2,0,0,0,0,0},{0,0,14,1,15,17,15,0},{16,16,22,25,17,17,30,0},{0,0,14,16,16,17,14,0},{1,1,13,19,17,17,15,0},{0,0,14,17,31,16,14,0},{6,9,8,28,8,8,8,0},{0,15,17,17,15,1,14,0},
  {16,16,22,25,17,17,17,0},{4,0,12,4,4,4,14,0},{2,0,6,2,2,18,12,0},{16,16,18,20,24,20,18,0},{12,4,4,4,4,4,14,0},{0,0,26,21,21,17,17,0},{0,0,22,25,17,17,17,0},{0,0,14,17,17,17,14,0},
  {0,0,30,17,30,16,16,0},{0,0,13,19,15,1,1,0},{0,0,22,25,16,16,16,0},{0,0,14,16,14,1,30,0},{8,8,28,8,8,9,6,0},{0,0,17,17,17,19,13,0},{0,0,17,17,17,10,4,0},{0,0,17,21,21,21,10,0},
  {0,0,17,10,4,10,17,0},{0,0,17,17,15,1,14,0},{0,0,31,2,4,8,31,0},{2,4,4,8,4,4,2,0},{4,4,4,4,4,4,4,0},{8,4,4,2,4,4,8,0},{0,4,2,31,2,4,0,0},{0,4,8,31,8,4,0,0},
};

}  // namespace dss
