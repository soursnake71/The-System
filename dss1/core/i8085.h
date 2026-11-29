// Intel 8085A CPU core (CPU 1 of the DSS-1, KLM-780). Cycle-counted, with RIM/SIM, the RST 5.5 / 6.5 / 7.5 and TRAP
// interrupts, INTR (RST n on the bus) and the documented instruction set. The bus is a template parameter so the
// machine can decode its own memory map without virtual calls.
#pragma once
#include <cstdint>

namespace dss {

template <class Bus> struct I8085 {
  Bus* bus = nullptr;
  uint8_t A = 0, F = 0x02, B = 0, C = 0, D = 0, E = 0, H = 0, L = 0;
  uint16_t SP = 0, PC = 0;
  bool ie = false, halted = false;
  int eiDelay = 0;
  uint8_t imask = 0x07;       // M5.5 M6.5 M7.5 (1 = masked)
  bool rst75 = false;         // the 7.5 edge latch
  bool in55 = false, in65 = false, trapLine = false, trapPrev = false, intr = false;
  uint8_t intrVector = 0xFF;  // the instruction the interrupt controller puts on the bus (RST n)
  bool sod = false;
  bool sid = false;
  long long cycles = 0;

  enum { FS = 0x80, FZ = 0x40, FAC = 0x10, FP = 0x04, FCY = 0x01 };
  static bool parity(uint8_t v) { v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return !(v & 1); }

  void reset() { PC = 0; ie = false; halted = false; imask = 0x07; rst75 = false; eiDelay = 0; sod = false; }

  uint8_t rd(uint16_t a) { return bus->read(a); }
  void wr(uint16_t a, uint8_t v) { bus->write(a, v); }
  uint8_t fetch() { return rd(PC++); }
  uint16_t fetch16() { uint8_t l = fetch(); return (uint16_t)(l | (fetch() << 8)); }
  uint16_t BC() const { return (uint16_t)(B << 8 | C); }
  uint16_t DE() const { return (uint16_t)(D << 8 | E); }
  uint16_t HL() const { return (uint16_t)(H << 8 | L); }
  void setBC(uint16_t v) { B = v >> 8; C = (uint8_t)v; }
  void setDE(uint16_t v) { D = v >> 8; E = (uint8_t)v; }
  void setHL(uint16_t v) { H = v >> 8; L = (uint8_t)v; }
  void push(uint16_t v) { wr(--SP, v >> 8); wr(--SP, (uint8_t)v); }
  uint16_t pop() { uint8_t l = rd(SP++); return (uint16_t)(l | (rd(SP++) << 8)); }

  uint8_t& reg(int r) {
    switch (r) { case 0: return B; case 1: return C; case 2: return D; case 3: return E; case 4: return H; case 5: return L; default: return A; }
  }
  uint8_t getr(int r) { return r == 6 ? rd(HL()) : reg(r); }
  void setr(int r, uint8_t v) { if (r == 6) wr(HL(), v); else reg(r) = v; }

  void szp(uint8_t v) { F = (uint8_t)((F & (FAC | FCY)) | (v & FS) | (v ? 0 : FZ) | (parity(v) ? FP : 0) | 0x02); }
  void add(uint8_t v, int cin) {
    int r = A + v + cin;
    uint8_t ac = ((A & 15) + (v & 15) + cin) > 15 ? FAC : 0;
    A = (uint8_t)r; szp(A); F = (uint8_t)((F & ~(FAC | FCY)) | ac | (r > 255 ? FCY : 0));
  }
  uint8_t subv(uint8_t v, int bin) {   // A - v - bin; flags set; returns result
    int r = A - v - bin;
    // 8085: AC on subtract is set when there is no borrow from bit 4 (two's complement add of ~v)
    uint8_t ac = ((A & 15) + ((~v) & 15) + (1 - bin)) > 15 ? FAC : 0;
    uint8_t res = (uint8_t)r; szp(res); F = (uint8_t)((F & ~(FAC | FCY)) | ac | (r < 0 ? FCY : 0));
    return res;
  }
  void ana(uint8_t v) { uint8_t ac = ((A | v) & 0x08) ? FAC : 0; A &= v; szp(A); F = (uint8_t)((F & ~(FAC | FCY)) | ac); }
  void xra(uint8_t v) { A ^= v; szp(A); F &= ~(FAC | FCY); }
  void ora(uint8_t v) { A |= v; szp(A); F &= ~(FAC | FCY); }
  void alu(int op, uint8_t v) {
    switch (op) {
      case 0: add(v, 0); break; case 1: add(v, F & FCY); break;
      case 2: A = subv(v, 0); break; case 3: A = subv(v, F & FCY); break;
      case 4: ana(v); break; case 5: xra(v); break; case 6: ora(v); break; case 7: subv(v, 0); break;
    }
  }
  bool cond(int c) {
    switch (c) {
      case 0: return !(F & FZ); case 1: return F & FZ; case 2: return !(F & FCY); case 3: return F & FCY;
      case 4: return !(F & FP); case 5: return F & FP; case 6: return !(F & FS); default: return F & FS;
    }
  }
  void interrupt(uint16_t vec) { halted = false; ie = false; push(PC); PC = vec; cycles += 12; }

  // pending interrupts, highest first
  bool checkInterrupts() {
    if (trapLine && !trapPrev) { trapPrev = true; halted = false; push(PC); PC = 0x24; ie = false; cycles += 12; return true; }
    if (!trapLine) trapPrev = false;
    if (!ie || eiDelay) return false;
    if (rst75 && !(imask & 4)) { rst75 = false; interrupt(0x3C); return true; }
    if (in65 && !(imask & 2)) { interrupt(0x34); return true; }
    if (in55 && !(imask & 1)) { interrupt(0x2C); return true; }
    if (intr) { uint8_t op = intrVector; if ((op & 0xC7) == 0xC7) { interrupt(op & 0x38); return true; } }
    return false;
  }
  void edge75() { rst75 = true; }

  // one instruction; returns cycles used
  int step() {
    long long c0 = cycles;
    if (checkInterrupts()) return (int)(cycles - c0);
    if (eiDelay) eiDelay--;
    if (halted) { cycles += 4; return 4; }
    uint8_t op = fetch();
    if (op >= 0x40 && op < 0x80) {
      if (op == 0x76) { halted = true; cycles += 5; return 5; }
      int d = (op >> 3) & 7, s = op & 7;
      setr(d, getr(s)); cycles += (d == 6 || s == 6) ? 7 : 4; return (int)(cycles - c0);
    }
    if (op >= 0x80 && op < 0xC0) { int s = op & 7; alu((op >> 3) & 7, getr(s)); cycles += s == 6 ? 7 : 4; return (int)(cycles - c0); }
    switch (op) {
      case 0x00: cycles += 4; break;
      case 0x01: setBC(fetch16()); cycles += 10; break;
      case 0x11: setDE(fetch16()); cycles += 10; break;
      case 0x21: setHL(fetch16()); cycles += 10; break;
      case 0x31: SP = fetch16(); cycles += 10; break;
      case 0x02: wr(BC(), A); cycles += 7; break;
      case 0x12: wr(DE(), A); cycles += 7; break;
      case 0x0A: A = rd(BC()); cycles += 7; break;
      case 0x1A: A = rd(DE()); cycles += 7; break;
      case 0x22: { uint16_t a = fetch16(); wr(a, L); wr((uint16_t)(a + 1), H); cycles += 16; break; }
      case 0x2A: { uint16_t a = fetch16(); L = rd(a); H = rd((uint16_t)(a + 1)); cycles += 16; break; }
      case 0x32: wr(fetch16(), A); cycles += 13; break;
      case 0x3A: A = rd(fetch16()); cycles += 13; break;
      case 0x03: setBC((uint16_t)(BC() + 1)); cycles += 6; break;
      case 0x13: setDE((uint16_t)(DE() + 1)); cycles += 6; break;
      case 0x23: setHL((uint16_t)(HL() + 1)); cycles += 6; break;
      case 0x33: SP++; cycles += 6; break;
      case 0x0B: setBC((uint16_t)(BC() - 1)); cycles += 6; break;
      case 0x1B: setDE((uint16_t)(DE() - 1)); cycles += 6; break;
      case 0x2B: setHL((uint16_t)(HL() - 1)); cycles += 6; break;
      case 0x3B: SP--; cycles += 6; break;
      case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C: {
        int r = (op >> 3) & 7; uint8_t v = getr(r); uint8_t n = (uint8_t)(v + 1);
        szp(n); F = (uint8_t)((F & ~FAC) | ((v & 15) == 15 ? FAC : 0)); setr(r, n); cycles += r == 6 ? 10 : 4; break; }
      case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D: {
        int r = (op >> 3) & 7; uint8_t v = getr(r); uint8_t n = (uint8_t)(v - 1);
        szp(n); F = (uint8_t)((F & ~FAC) | ((v & 15) != 0 ? FAC : 0)); setr(r, n); cycles += r == 6 ? 10 : 4; break; }
      case 0x06: case 0x0E: case 0x16: case 0x1E: case 0x26: case 0x2E: case 0x36: case 0x3E: {
        int r = (op >> 3) & 7; setr(r, fetch()); cycles += r == 6 ? 10 : 7; break; }
      case 0x09: case 0x19: case 0x29: case 0x39: {
        uint32_t v = op == 0x09 ? BC() : op == 0x19 ? DE() : op == 0x29 ? HL() : SP;
        uint32_t r = HL() + v; setHL((uint16_t)r); F = (uint8_t)((F & ~FCY) | (r > 0xFFFF ? FCY : 0)); cycles += 10; break; }
      case 0x07: { uint8_t c = A >> 7; A = (uint8_t)(A << 1 | c); F = (uint8_t)((F & ~FCY) | c); cycles += 4; break; }
      case 0x0F: { uint8_t c = A & 1; A = (uint8_t)(A >> 1 | c << 7); F = (uint8_t)((F & ~FCY) | c); cycles += 4; break; }
      case 0x17: { uint8_t c = A >> 7; A = (uint8_t)(A << 1 | (F & FCY)); F = (uint8_t)((F & ~FCY) | c); cycles += 4; break; }
      case 0x1F: { uint8_t c = A & 1; A = (uint8_t)(A >> 1 | (F & FCY) << 7); F = (uint8_t)((F & ~FCY) | c); cycles += 4; break; }
      case 0x27: {   // DAA
        int a = A; uint8_t cy = F & FCY, ac = 0;
        int corr = 0;
        if ((a & 15) > 9 || (F & FAC)) { corr |= 0x06; if ((a & 15) + 6 > 15) ac = FAC; }
        if (a > 0x99 || cy) { corr |= 0x60; cy = FCY; }
        a += corr; A = (uint8_t)a; szp(A); F = (uint8_t)((F & ~(FAC | FCY)) | ac | cy); cycles += 4; break; }
      case 0x2F: A = ~A; cycles += 4; break;
      case 0x37: F |= FCY; cycles += 4; break;
      case 0x3F: F ^= FCY; cycles += 4; break;
      case 0x20: {   // RIM
        A = (uint8_t)((sid ? 0x80 : 0) | (rst75 ? 0x40 : 0) | (in65 ? 0x20 : 0) | (in55 ? 0x10 : 0) | (ie ? 0x08 : 0) | (imask & 7));
        cycles += 4; break; }
      case 0x30: {   // SIM
        if (A & 0x08) imask = A & 7;
        if (A & 0x10) rst75 = false;
        if (A & 0x40) sod = (A & 0x80) != 0;
        cycles += 4; break; }
      // jumps, calls, returns
      case 0xC3: case 0xCB: PC = fetch16(); cycles += 10; break;
      case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA: {
        uint16_t a = fetch16(); if (cond((op >> 3) & 7)) { PC = a; cycles += 10; } else cycles += 7; break; }
      case 0xCD: case 0xDD: case 0xED: case 0xFD: { uint16_t a = fetch16(); push(PC); PC = a; cycles += 18; break; }
      case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC: {
        uint16_t a = fetch16(); if (cond((op >> 3) & 7)) { push(PC); PC = a; cycles += 18; } else cycles += 9; break; }
      case 0xC9: case 0xD9: PC = pop(); cycles += 10; break;
      case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8:
        if (cond((op >> 3) & 7)) { PC = pop(); cycles += 12; } else cycles += 6; break;
      case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF:
        push(PC); PC = op & 0x38; cycles += 12; break;
      case 0xC1: setBC(pop()); cycles += 10; break;
      case 0xD1: setDE(pop()); cycles += 10; break;
      case 0xE1: setHL(pop()); cycles += 10; break;
      case 0xF1: { uint16_t v = pop(); F = (uint8_t)((v & 0xD5) | 0x02); A = v >> 8; cycles += 10; break; }
      case 0xC5: push(BC()); cycles += 12; break;
      case 0xD5: push(DE()); cycles += 12; break;
      case 0xE5: push(HL()); cycles += 12; break;
      case 0xF5: push((uint16_t)(A << 8 | (F & 0xD5) | 0x02)); cycles += 12; break;
      case 0xC6: add(fetch(), 0); cycles += 7; break;
      case 0xCE: add(fetch(), F & FCY); cycles += 7; break;
      case 0xD6: A = subv(fetch(), 0); cycles += 7; break;
      case 0xDE: A = subv(fetch(), F & FCY); cycles += 7; break;
      case 0xE6: ana(fetch()); cycles += 7; break;
      case 0xEE: xra(fetch()); cycles += 7; break;
      case 0xF6: ora(fetch()); cycles += 7; break;
      case 0xFE: subv(fetch(), 0); cycles += 7; break;
      case 0xD3: bus->out(fetch(), A); cycles += 10; break;
      case 0xDB: A = bus->in(fetch()); cycles += 10; break;
      case 0xE3: { uint8_t l = rd(SP), h = rd((uint16_t)(SP + 1)); wr(SP, L); wr((uint16_t)(SP + 1), H); L = l; H = h; cycles += 16; break; }
      case 0xE9: PC = HL(); cycles += 6; break;
      case 0xEB: { uint8_t t = D; D = H; H = t; t = E; E = L; L = t; cycles += 4; break; }
      case 0xF3: ie = false; cycles += 4; break;
      case 0xFB: ie = true; eiDelay = 1; cycles += 4; break;
      case 0xF9: SP = HL(); cycles += 6; break;
      // undocumented 8085 instructions (DSUB, ARHL, RDEL, LDHI, LDSI, SHLX, LHLX, JNK/JK, RSTV): not expected in
      // the firmware; treated as NOPs of the right length
      case 0x08: case 0x10: case 0x18: case 0x28: case 0x38: cycles += 10; if (op == 0x28 || op == 0x38) fetch(); break;
      default: cycles += 4; break;
    }
    return (int)(cycles - c0);
  }
};

}  // namespace dss
