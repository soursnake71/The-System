// Hitachi HD6303X CPU core (CPU 2 of the DSS-1, HD63B03X on KLM-781): the 6801 instruction set plus the 6303's
// XGDX, SLP, AIM / OIM / EIM / TIM. The on-chip registers (ports 1, 2, 5, 6, timer 1 with two output compares,
// timer 2, the serial port used for MIDI) and the 192 bytes of on-chip RAM are here; everything else goes to the bus.
#pragma once
#include <cstdint>

namespace dss {

template <class Bus> struct HD6303 {
  Bus* bus = nullptr;
  uint8_t A = 0, B = 0, CC = 0xD0;
  uint16_t X = 0, SP = 0, PC = 0;
  bool waiting = false, sleeping = false;
  long long cycles = 0;
  uint8_t ram[256] = {};      // 0x40..0xFF used
  uint8_t reg[0x40] = {};     // internal registers 0x00..0x1F (and a little room)
  // timer 1
  uint16_t frc = 0, ocr1 = 0xFFFF, ocr2 = 0xFFFF, icr = 0;
  uint8_t tcsr1 = 0, tcsr2 = 0, tcsr3 = 0;
  bool tofRead = false, ocf1Read = false, ocf2Read = false;
  uint8_t frcLatch = 0;
  // timer 2
  uint8_t t2cnt = 0, tconr = 0xFF; int t2pre = 0;
  // serial
  uint8_t trcsr = 0x20, rdr = 0, tdr = 0, rmcr = 0;
  bool rdrfRead = false, txBusy = false; int txLeft = 0, rxGap = 0;
  int sciByteCycles = 640;    // E cycles per serial byte (set from the E clock: 10 bits at 31250 baud)
  // ports: outputs latched, inputs from the bus
  uint8_t ddr1 = 0, ddr2 = 0, ddr5 = 0, ddr6 = 0, p1 = 0, p2 = 0, p5 = 0, p6 = 0;
  bool irq1 = false, irq2 = false, nmiLine = false, nmiPrev = false;

  enum { HF = 0x20, IF = 0x10, NF = 0x08, ZF = 0x04, VF = 0x02, CF = 0x01 };

  uint16_t D() const { return (uint16_t)(A << 8 | B); }
  void setD(uint16_t v) { A = v >> 8; B = (uint8_t)v; }

  void reset() {
    CC = 0xD0; sleeping = waiting = false; trcsr = 0x20; tcsr1 = tcsr2 = 0; frc = 0; ocr1 = ocr2 = 0xFFFF;
    ddr1 = ddr2 = ddr5 = ddr6 = 0; t2cnt = 0; tconr = 0xFF;
    PC = (uint16_t)(rd(0xFFFE) << 8 | rd(0xFFFF));
  }

  // ---- internal register file ----
  uint8_t readReg(int a) {
    switch (a) {
      case 0x00: return ddr1; case 0x01: return ddr2;
      case 0x02: return (uint8_t)((p1 & ddr1) | (bus->port1In() & ~ddr1));
      case 0x03: return (uint8_t)((p2 & ddr2) | (bus->port2In() & ~ddr2));
      case 0x08: { uint8_t v = tcsr1; if (v & 0x20) tofRead = true; if (v & 0x40) ocf1Read = true; return (uint8_t)((v & 0x7F) | (tcsr2 & 0x80 ? 0x80 : 0)); }
      case 0x09: if (tofRead) { tcsr1 &= ~0x20; tofRead = false; } frcLatch = (uint8_t)frc; return frc >> 8;
      case 0x0A: return frcLatch;
      case 0x0B: return ocr1 >> 8; case 0x0C: return (uint8_t)ocr1;
      case 0x0D: return icr >> 8; case 0x0E: return (uint8_t)icr;
      case 0x0F: { uint8_t v = (uint8_t)((tcsr2 & 0x1F) | (tcsr1 & 0x40 ? 0x40 : 0) | (tcsr2 & 0xA0)); if (v & 0x20) ocf2Read = true; if (v & 0x40) ocf1Read = true; return v; }
      case 0x10: return rmcr;
      case 0x11: { uint8_t v = trcsr; if (v & 0xC0) rdrfRead = true; return v; }
      case 0x12: if (rdrfRead) { trcsr &= ~0xC0; rdrfRead = false; } return rdr;
      case 0x13: return tdr;
      case 0x15: return (uint8_t)((p5 & ddr5) | (bus->port5In() & ~ddr5));
      case 0x16: return ddr6;
      case 0x17: return (uint8_t)((p6 & ddr6) | (bus->port6In() & ~ddr6));
      case 0x19: return ocr2 >> 8; case 0x1A: return (uint8_t)ocr2;
      case 0x1B: return tcsr3; case 0x1C: return tconr; case 0x1D: return t2cnt;
      case 0x20: return ddr5;
      default: return reg[a & 0x3F];
    }
  }
  void writeReg(int a, uint8_t v) {
    switch (a) {
      case 0x00: ddr1 = v; bus->port1Out(p1, ddr1); break;
      case 0x01: ddr2 = v; bus->port2Out(p2, ddr2); break;
      case 0x02: p1 = v; bus->port1Out(p1, ddr1); break;
      case 0x03: p2 = v; bus->port2Out(p2, ddr2); break;
      case 0x08: tcsr1 = (uint8_t)((tcsr1 & 0xE0) | (v & 0x1F)); break;
      case 0x09: frcLatch = v; frc = 0xFFF8; break;   // 6801 behaviour: writing the high byte presets the counter
      case 0x0A: frc = (uint16_t)(frcLatch << 8 | v); break;
      case 0x0B: ocr1 = (uint16_t)(v << 8 | (ocr1 & 0xFF)); if (ocf1Read) { tcsr1 &= ~0x40; ocf1Read = false; } break;
      case 0x0C: ocr1 = (uint16_t)((ocr1 & 0xFF00) | v); if (ocf1Read) { tcsr1 &= ~0x40; ocf1Read = false; } break;
      case 0x0F: tcsr2 = (uint8_t)((tcsr2 & 0xE0) | (v & 0x1F)); break;
      case 0x10: rmcr = v; break;
      case 0x11: trcsr = (uint8_t)((trcsr & 0xE0) | (v & 0x1F)); break;
      case 0x13:
        tdr = v; trcsr &= ~0x20;
        if (!txBusy) { txBusy = true; txLeft = sciByteCycles; bus->midiOut(tdr); }
        break;
      case 0x15: p5 = v; break;
      case 0x16: ddr6 = v; bus->port6Out(p6, ddr6); break;
      case 0x17: p6 = v; bus->port6Out(p6, ddr6); break;
      case 0x19: ocr2 = (uint16_t)(v << 8 | (ocr2 & 0xFF)); if (ocf2Read) { tcsr2 &= ~0x20; ocf2Read = false; } break;
      case 0x1A: ocr2 = (uint16_t)((ocr2 & 0xFF00) | v); if (ocf2Read) { tcsr2 &= ~0x20; ocf2Read = false; } break;
      case 0x1B: tcsr3 = v; break;
      case 0x1C: tconr = v; break;
      case 0x1D: t2cnt = v; break;
      case 0x20: ddr5 = v; break;
      default: reg[a & 0x3F] = v; break;
    }
  }
  uint8_t rd(uint16_t a) {
    if (a < 0x20) return readReg(a);
    if (a == 0x20) return readReg(0x20);
    if (a >= 0x40 && a < 0x100) return ram[a];
    return bus->read(a);
  }
  void wr(uint16_t a, uint8_t v) {
    if (a < 0x21) { writeReg(a, v); return; }
    if (a >= 0x40 && a < 0x100) { ram[a] = v; return; }
    bus->write(a, v);
  }
  uint16_t rd16(uint16_t a) { return (uint16_t)(rd(a) << 8 | rd((uint16_t)(a + 1))); }
  void wr16(uint16_t a, uint16_t v) { wr(a, v >> 8); wr((uint16_t)(a + 1), (uint8_t)v); }
  uint8_t fetch() { return rd(PC++); }
  uint16_t fetch16() { uint16_t v = rd16(PC); PC += 2; return v; }
  void push8(uint8_t v) { wr(SP--, v); }
  uint8_t pull8() { return rd(++SP); }
  void push16(uint16_t v) { push8((uint8_t)v); push8(v >> 8); }
  uint16_t pull16() { uint16_t h = pull8(); return (uint16_t)(h << 8 | pull8()); }

  // a byte arriving on the serial port (MIDI IN)
  bool rxReady() const { return rxGap <= 0; }
  void receive(uint8_t v) {
    if (trcsr & 0x80) trcsr |= 0x40;   // overrun
    rdr = v; trcsr |= 0x80; rxGap = sciByteCycles;
  }

  // flags helpers
  void nz8(uint8_t v) { CC = (uint8_t)((CC & ~(NF | ZF)) | (v & 0x80 ? NF : 0) | (v ? 0 : ZF)); }
  void nz16(uint16_t v) { CC = (uint8_t)((CC & ~(NF | ZF)) | (v & 0x8000 ? NF : 0) | (v ? 0 : ZF)); }
  uint8_t add8(uint8_t a, uint8_t b, int c) {
    int r = a + b + c; uint8_t res = (uint8_t)r;
    CC = (uint8_t)(CC & ~(HF | NF | ZF | VF | CF));
    if (((a & 15) + (b & 15) + c) > 15) CC |= HF;
    if (r > 255) CC |= CF;
    if (~(a ^ b) & (a ^ res) & 0x80) CC |= VF;
    nz8(res); return res;
  }
  uint8_t sub8(uint8_t a, uint8_t b, int c) {
    int r = a - b - c; uint8_t res = (uint8_t)r;
    CC = (uint8_t)(CC & ~(NF | ZF | VF | CF));
    if (r < 0) CC |= CF;
    if ((a ^ b) & (a ^ res) & 0x80) CC |= VF;
    nz8(res); return res;
  }
  uint16_t add16(uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a + b; uint16_t res = (uint16_t)r;
    CC = (uint8_t)(CC & ~(NF | ZF | VF | CF));
    if (r > 0xFFFF) CC |= CF;
    if (~(a ^ b) & (a ^ res) & 0x8000) CC |= VF;
    nz16(res); return res;
  }
  uint16_t sub16(uint16_t a, uint16_t b) {
    int32_t r = (int32_t)a - b; uint16_t res = (uint16_t)r;
    CC = (uint8_t)(CC & ~(NF | ZF | VF | CF));
    if (r < 0) CC |= CF;
    if ((a ^ b) & (a ^ res) & 0x8000) CC |= VF;
    nz16(res); return res;
  }
  void logic(uint8_t v) { CC &= ~VF; nz8(v); }
  // read-modify-write unary ops (NEG COM LSR ROR ASR ASL ROL DEC INC TST CLR)
  uint8_t unary(int op, uint8_t v) {
    uint8_t r = v;
    switch (op) {
      case 0x0: r = (uint8_t)(0 - v); CC = (uint8_t)(CC & ~(VF | CF)); if (r) CC |= CF; if (r == 0x80) CC |= VF; nz8(r); break;
      case 0x3: r = (uint8_t)~v; CC = (uint8_t)((CC & ~VF) | CF); nz8(r); break;
      case 0x4: r = v >> 1; CC = (uint8_t)((CC & ~(CF | VF)) | (v & 1)); nz8(r); if (CC & CF) CC |= VF; break;
      case 0x6: r = (uint8_t)(v >> 1 | (CC & CF) << 7); CC = (uint8_t)((CC & ~CF) | (v & 1)); nz8(r); vfromNC(); break;
      case 0x7: r = (uint8_t)((v >> 1) | (v & 0x80)); CC = (uint8_t)((CC & ~CF) | (v & 1)); nz8(r); vfromNC(); break;
      case 0x8: r = (uint8_t)(v << 1); CC = (uint8_t)((CC & ~CF) | (v >> 7)); nz8(r); vfromNC(); break;
      case 0x9: r = (uint8_t)(v << 1 | (CC & CF)); CC = (uint8_t)((CC & ~CF) | (v >> 7)); nz8(r); vfromNC(); break;
      case 0xA: r = (uint8_t)(v - 1); CC &= ~VF; if (v == 0x80) CC |= VF; nz8(r); break;
      case 0xC: r = (uint8_t)(v + 1); CC &= ~VF; if (v == 0x7F) CC |= VF; nz8(r); break;
      case 0xD: CC &= ~(VF | CF); nz8(v); break;
      case 0xF: r = 0; CC = (uint8_t)((CC & ~(NF | VF | CF)) | ZF); break;
    }
    return r;
  }
  void vfromNC() { bool n = CC & NF, c = CC & CF; CC = (uint8_t)((CC & ~VF) | ((n != c) ? VF : 0)); }

  bool branch(int c) {
    bool n = CC & NF, z = CC & ZF, v = CC & VF, cy = CC & CF;
    switch (c) {
      case 0x0: return true; case 0x1: return false; case 0x2: return !(cy || z); case 0x3: return cy || z;
      case 0x4: return !cy; case 0x5: return cy; case 0x6: return !z; case 0x7: return z;
      case 0x8: return !v; case 0x9: return v; case 0xA: return !n; case 0xB: return n;
      case 0xC: return n == v; case 0xD: return n != v; case 0xE: return !z && n == v; default: return z || n != v;
    }
  }

  void interrupt(uint16_t vec) {
    if (!waiting) { push16(PC); push16(X); push8(A); push8(B); push8(CC); }
    waiting = sleeping = false;
    CC |= IF; PC = rd16(vec); cycles += 12;
  }

  // timers advance by E-clock cycles
  void tick(int n) {
    for (int i = 0; i < n; i++) {
      frc++;
      if (frc == 0) tcsr1 |= 0x20;
      if (frc == ocr1) { tcsr1 |= 0x40; }
      if (frc == ocr2) { tcsr2 |= 0x20; }
    }
    // timer 2 (8 bit, E clock / prescale from TCSR3)
    if (tcsr3 & 0x10) {
      static const int pre[4] = {1, 8, 128, 1};
      t2pre += n;
      int p = pre[tcsr3 & 3];
      while (t2pre >= p) { t2pre -= p; if (t2cnt == tconr) { t2cnt = 0; tcsr3 |= 0x80; } else t2cnt++; }
    }
    if (txBusy) { txLeft -= n; if (txLeft <= 0) { txBusy = false; trcsr |= 0x20; } }
    if (rxGap > 0) rxGap -= n;
  }

  bool pendingIrq() {
    if (nmiLine && !nmiPrev) { nmiPrev = true; interrupt(0xFFFC); return true; }
    if (!nmiLine) nmiPrev = false;
    if (CC & IF) return false;
    if (irq1) { interrupt(0xFFF8); return true; }
    if ((tcsr1 & 0x80) && (tcsr1 & 0x10)) { interrupt(0xFFF6); return true; }
    if (((tcsr1 & 0x40) && (tcsr1 & 0x08)) || ((tcsr2 & 0x20) && (tcsr2 & 0x08))) { interrupt(0xFFF4); return true; }
    if ((tcsr1 & 0x20) && (tcsr1 & 0x04)) { interrupt(0xFFF2); return true; }
    if ((tcsr3 & 0x80) && (tcsr3 & 0x40)) { interrupt(0xFFEC); return true; }
    if ((((trcsr & 0xC0) && (trcsr & 0x10)) || ((trcsr & 0x20) && (trcsr & 0x04)))) { interrupt(0xFFF0); return true; }
    if (irq2) { interrupt(0xFFEA); return true; }
    return false;
  }

  uint16_t ea(int mode) {   // 1 direct, 2 indexed, 3 extended
    if (mode == 1) return fetch();
    if (mode == 2) return (uint16_t)(X + fetch());
    return fetch16();
  }

  int step() {
    long long c0 = cycles;
    if (pendingIrq()) { tick((int)(cycles - c0)); return (int)(cycles - c0); }
    if (waiting || sleeping) { cycles += 4; tick(4); return 4; }
    uint8_t op = fetch();
    int hi = op >> 4, lo = op & 15;
    switch (hi) {
      case 0x0: case 0x1: case 0x3: inherent(op); break;
      case 0x2: { int8_t o = (int8_t)fetch(); if (branch(lo)) PC = (uint16_t)(PC + o); cycles += 3; break; }
      case 0x4: if (lo == 1 || lo == 2 || lo == 5 || lo == 0xB || lo == 0xE) { cycles += 1; break; } A = unary(lo, A); cycles += 1; break;
      case 0x5: if (lo == 1 || lo == 2 || lo == 5 || lo == 0xB || lo == 0xE) { cycles += 1; break; } B = unary(lo, B); cycles += 1; break;
      case 0x6: case 0x7: {
        if (lo == 1 || lo == 2 || lo == 5 || lo == 0xB) {   // AIM OIM EIM TIM: #imm, then indexed (6x) or direct (7x)
          uint8_t im = fetch(); uint16_t a = hi == 6 ? (uint16_t)(X + fetch()) : fetch();
          uint8_t v = rd(a), r;
          if (lo == 1) r = v & im; else if (lo == 2) r = v | im; else if (lo == 5) r = v ^ im; else r = v & im;
          logic(r); if (lo != 0xB) wr(a, r);
          cycles += lo == 0xB ? 5 : 7; break;
        }
        uint16_t a = hi == 6 ? (uint16_t)(X + fetch()) : fetch16();
        if (lo == 0xE) { PC = a; cycles += 3; break; }
        uint8_t r = unary(lo, rd(a));
        if (lo != 0xD) wr(a, r);
        cycles += 6; break;
      }
      default: memop(op); break;
    }
    int n = (int)(cycles - c0);
    tick(n);
    return n;
  }

  void inherent(uint8_t op) {
    cycles += 1;
    switch (op) {
      case 0x01: break;
      case 0x04: { uint16_t d = D(); CC = (uint8_t)((CC & ~(CF | NF | ZF | VF)) | (d & 1)); d >>= 1; setD(d); nz16(d); if (CC & CF) CC |= VF; break; }
      case 0x05: { uint16_t d = D(); CC = (uint8_t)((CC & ~CF) | (d >> 15)); d <<= 1; setD(d); nz16(d); vfromNC(); break; }
      case 0x06: CC = (uint8_t)(A | 0xC0); break;
      case 0x07: A = (uint8_t)(CC | 0xC0); break;
      case 0x08: X++; CC = (uint8_t)((CC & ~ZF) | (X ? 0 : ZF)); break;
      case 0x09: X--; CC = (uint8_t)((CC & ~ZF) | (X ? 0 : ZF)); break;
      case 0x0A: CC &= ~VF; break; case 0x0B: CC |= VF; break;
      case 0x0C: CC &= ~CF; break; case 0x0D: CC |= CF; break;
      case 0x0E: CC &= ~IF; break; case 0x0F: CC |= IF; break;
      case 0x10: A = sub8(A, B, 0); break;
      case 0x11: sub8(A, B, 0); break;
      case 0x16: B = A; logic(B); break;
      case 0x17: A = B; logic(A); break;
      case 0x18: { uint16_t t = X; X = D(); setD(t); break; }
      case 0x19: {
        int a = A, cy = CC & CF, corr = 0;
        if ((a & 15) > 9 || (CC & HF)) corr |= 6;
        if (a > 0x99 || cy || ((a >> 4) > 8 && (a & 15) > 9)) { corr |= 0x60; cy = 1; }
        a += corr; A = (uint8_t)a; nz8(A); CC = (uint8_t)((CC & ~CF) | (cy ? CF : 0)); break; }
      case 0x1A: sleeping = true; break;
      case 0x1B: A = add8(A, B, 0); break;
      case 0x30: X = (uint16_t)(SP + 1); break;
      case 0x31: SP++; break;
      case 0x32: A = pull8(); cycles += 2; break;
      case 0x33: B = pull8(); cycles += 2; break;
      case 0x34: SP--; break;
      case 0x35: SP = (uint16_t)(X - 1); break;
      case 0x36: push8(A); cycles += 3; break;
      case 0x37: push8(B); cycles += 3; break;
      case 0x38: X = pull16(); cycles += 3; break;
      case 0x39: PC = pull16(); cycles += 4; break;
      case 0x3A: X = (uint16_t)(X + B); break;
      case 0x3B: CC = pull8(); B = pull8(); A = pull8(); X = pull16(); PC = pull16(); cycles += 9; break;
      case 0x3C: push16(X); cycles += 4; break;
      case 0x3D: { uint16_t r = (uint16_t)(A * B); setD(r); CC = (uint8_t)((CC & ~CF) | (B & 0x80 ? CF : 0)); cycles += 6; break; }
      case 0x3E: push16(PC); push16(X); push8(A); push8(B); push8(CC); waiting = true; cycles += 8; break;
      case 0x3F: push16(PC); push16(X); push8(A); push8(B); push8(CC); CC |= IF; PC = rd16(0xFFFA); cycles += 11; break;
      case 0x00: push16((uint16_t)(PC - 1)); push16(X); push8(A); push8(B); push8(CC); CC |= IF; PC = rd16(0xFFEE); cycles += 11; break;   // TRAP
      default: push16((uint16_t)(PC - 1)); push16(X); push8(A); push8(B); push8(CC); CC |= IF; PC = rd16(0xFFEE); cycles += 11; break;
    }
  }

  void memop(uint8_t op) {
    int hi = op >> 4, lo = op & 15;
    int mode = hi & 3;   // 0 imm, 1 dir, 2 idx, 3 ext
    bool isB = hi >= 0xC;
    cycles += mode == 0 ? 2 : mode == 1 ? 3 : 4;
    // 16-bit operand instructions
    bool wide = lo == 0x3 || lo == 0xC || lo == 0xE || (lo == 0xD && isB) || (lo == 0xF);
    if (lo == 0xD && !isB) {   // BSR (8D) / JSR
      if (mode == 0) { int8_t o = (int8_t)fetch(); push16(PC); PC = (uint16_t)(PC + o); cycles += 3; return; }
      uint16_t a = ea(mode); push16(PC); PC = a; cycles += 2; return;
    }
    if (mode == 0 && (lo == 0x7 || lo == 0xF || (lo == 0xD && isB))) { fetch(); return; }   // invalid stores to immediate
    uint16_t addr = 0; uint16_t v16 = 0; uint8_t v8 = 0;
    bool store = lo == 0x7 || lo == 0xF || (lo == 0xD && isB);
    if (mode == 0) { if (wide) v16 = fetch16(); else v8 = fetch(); }
    else { addr = ea(mode); if (!store) { if (wide) v16 = rd16(addr); else v8 = rd(addr); } }
    if (wide) cycles += 1;
    uint8_t& R = isB ? B : A;
    switch (lo) {
      case 0x0: R = sub8(R, v8, 0); break;
      case 0x1: sub8(R, v8, 0); break;
      case 0x2: R = sub8(R, v8, CC & CF); break;
      case 0x3: if (isB) setD(add16(D(), v16)); else setD(sub16(D(), v16)); break;
      case 0x4: R &= v8; logic(R); break;
      case 0x5: logic((uint8_t)(R & v8)); break;
      case 0x6: R = v8; logic(R); break;
      case 0x7: wr(addr, R); logic(R); break;
      case 0x8: R ^= v8; logic(R); break;
      case 0x9: R = add8(R, v8, CC & CF); break;
      case 0xA: R |= v8; logic(R); break;
      case 0xB: R = add8(R, v8, 0); break;
      case 0xC: if (isB) { setD(v16); CC &= ~VF; nz16(v16); } else sub16(X, v16); break;
      case 0xD: wr16(addr, D()); CC &= ~VF; nz16(D()); break;   // STD (B side)
      case 0xE: if (isB) X = v16; else SP = v16; CC &= ~VF; nz16(isB ? X : SP); break;
      case 0xF: { uint16_t s = isB ? X : SP; wr16(addr, s); CC &= ~VF; nz16(s); break; }
    }
  }
};

}  // namespace dss
