// NEC uPD765A floppy disk controller with one MD350 3.5" drive (KLM-780 IC6, at DC00 / DC01 on CPU 1), non-DMA
// mode: CPU 1 polls the main status register and moves each byte itself, then ends the transfer with a TC pulse
// (8155 port C bit 4). The interrupt line goes to the 8085's INTR (RST 7 on the bus).
// The disk is the DSS-1's own format: 80 cylinders, 2 sides, 5 sectors of 1024 bytes (N = 3), sectors 1..5.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <cstdio>

namespace dss {

struct Floppy {
  static const int CYL = 80, HEADS = 2, SECT = 5, SSIZE = 1024;
  static const int SIZE = CYL * HEADS * SECT * SSIZE;   // 819200
  std::vector<uint8_t> data;
  bool present = false, writeProtect = false, dirty = false;
  // per-track: formatted? (an unformatted disk reads as missing sectors)
  std::vector<uint8_t> formatted;
  void insertBlank() { data.assign(SIZE, 0xE5); formatted.assign(CYL * HEADS, 0); present = true; dirty = false; }
  void insertFormatted() { data.assign(SIZE, 0xE5); formatted.assign(CYL * HEADS, 1); present = true; dirty = false; }
  bool insert(const uint8_t* img, size_t n) {
    data.assign(SIZE, 0xE5); formatted.assign(CYL * HEADS, 1);
    std::memcpy(data.data(), img, n < (size_t)SIZE ? n : (size_t)SIZE);
    present = true; dirty = false; return true;
  }
  void eject() { present = false; }
  uint8_t* sector(int c, int h, int r) {
    if (c < 0 || c >= CYL || h < 0 || h >= HEADS || r < 1 || r > SECT) return nullptr;
    if (!formatted[c * HEADS + h]) return nullptr;
    return &data[((size_t)(c * HEADS + h) * SECT + (r - 1)) * SSIZE];
  }
};

struct Fdc765 {
  Floppy* disk = nullptr;
  enum Phase { CMD, EXEC_READ, EXEC_WRITE, EXEC_FORMAT, RESULT } phase = CMD;
  uint8_t cmd[9] = {}; int cmdLen = 0, cmdNeed = 0;
  uint8_t res[7] = {}; int resLen = 0, resPos = 0;
  int pcn = 0;                 // present cylinder
  bool intPending = false;     // INT output
  bool seekIntPending = false; uint8_t seekSt0 = 0;
  // execution
  int c = 0, h = 0, r = 1, n = 3, eot = 5, hd = 0, us = 0; bool mt = false;
  uint8_t* buf = nullptr; int bufPos = 0, bufLen = 0;
  uint8_t fmtId[4] = {}; int fmtPos = 0, fmtSectors = 0, fmtDone = 0; uint8_t fmtFill = 0xE5;
  int busyCycles = 0; int awaitTc = 0; Phase awaitPhase = CMD;
           // a small delay before data is ready, so the CPU sees a real drive
  uint8_t st0 = 0, st1 = 0, st2 = 0;

  void reset() { phase = CMD; cmdLen = 0; resLen = resPos = 0; intPending = false; seekIntPending = false; }
  static int cmdLength(uint8_t c) {
    switch (c & 0x1F) {
      case 0x02: return 9; case 0x03: return 3; case 0x04: return 2; case 0x05: return 9; case 0x06: return 9;
      case 0x07: return 2; case 0x08: return 1; case 0x09: return 9; case 0x0A: return 2; case 0x0C: return 9;
      case 0x0D: return 6; case 0x0F: return 3; case 0x11: return 9; case 0x19: return 9; case 0x1D: return 9;
      default: return 1;
    }
  }
  uint8_t status() const {
    uint8_t s = 0;
    if (busyCycles > 0 || awaitTc > 0) return (uint8_t)(phase == CMD ? 0x00 : 0x10);
    switch (phase) {
      case CMD: s = 0x80; if (cmdLen) s |= 0x10; break;
      case EXEC_READ: s = 0x80 | 0x40 | 0x20 | 0x10; break;
      case EXEC_WRITE: case EXEC_FORMAT: s = 0x80 | 0x20 | 0x10; break;
      case RESULT: s = 0x80 | 0x40 | 0x10; break;
    }
    return s;
  }
  bool driveReady() const { return disk && disk->present; }
  void result7(uint8_t s0, uint8_t s1, uint8_t s2) {
    res[0] = s0; res[1] = s1; res[2] = s2; res[3] = (uint8_t)c; res[4] = (uint8_t)h; res[5] = (uint8_t)r; res[6] = (uint8_t)n;
    resLen = 7; resPos = 0; phase = RESULT; intPending = true;
    if (log) fprintf(stderr, "FDC result %02X %02X %02X %d %d %d %d\n", s0, s1, s2, c, h, r, n);
  }
  void startSector() {
    buf = disk ? disk->sector(pcn, hd, r) : nullptr;
    bufPos = 0; bufLen = 128 << (n & 7);
    busyCycles = 400;
  }
  bool log = false;
  void execute() {
    uint8_t op = cmd[0] & 0x1F;
    if (log) { fprintf(stderr, "FDC cmd"); for (int i = 0; i < cmdNeed; i++) fprintf(stderr, " %02X", cmd[i]); fprintf(stderr, " pcn=%d\n", pcn); }
    us = cmd[1] & 3; hd = (cmd[1] >> 2) & 1; mt = cmd[0] & 0x80;
    uint8_t base = (uint8_t)(hd << 2 | us);
    switch (op) {
      case 0x03: phase = CMD; break;   // SPECIFY
      case 0x04: {                     // SENSE DRIVE STATUS
        uint8_t st3 = (uint8_t)(base | 0x08 /*two side*/ | (pcn == 0 ? 0x10 : 0) | (driveReady() ? 0x20 : 0) | (disk && disk->writeProtect ? 0x40 : 0));
        res[0] = st3; resLen = 1; resPos = 0; phase = RESULT; break; }
      case 0x07: pcn = 0; seekSt0 = (uint8_t)(0x20 | us); seekIntPending = true; intPending = true; phase = CMD; break;
      case 0x0F: pcn = cmd[2] < Floppy::CYL ? cmd[2] : Floppy::CYL - 1; seekSt0 = (uint8_t)(0x20 | base); seekIntPending = true; intPending = true; phase = CMD; break;
      case 0x08:                       // SENSE INTERRUPT
        if (seekIntPending) { res[0] = seekSt0; res[1] = (uint8_t)pcn; resLen = 2; seekIntPending = false; }
        else { res[0] = 0x80; resLen = 1; }
        resPos = 0; phase = RESULT; intPending = false; break;
      case 0x0A:                       // READ ID
        if (!driveReady()) { c = pcn; h = hd; r = 1; n = 3; result7((uint8_t)(0x48 | base), 0, 0); break; }
        if (!disk->sector(pcn, hd, 1)) { c = pcn; h = hd; result7((uint8_t)(0x40 | base), 0x01, 0); break; }
        c = pcn; h = hd; r = 1; n = 3; result7(base, 0, 0); break;
      case 0x06: case 0x0C: case 0x05: case 0x09: {   // READ / WRITE DATA
        c = cmd[2]; h = cmd[3]; r = cmd[4]; n = cmd[5]; eot = cmd[6];
        if (!driveReady()) { result7((uint8_t)(0x48 | base), 0, 0); break; }
        if ((op == 0x05 || op == 0x09) && disk->writeProtect) { result7((uint8_t)(0x40 | base), 0x02, 0); break; }
        startSector();
        if (!buf) { result7((uint8_t)(0x40 | base), 0x04 | 0x01, 0); break; }
        phase = (op == 0x06 || op == 0x0C) ? EXEC_READ : EXEC_WRITE;
        if (phase == EXEC_WRITE) disk->dirty = true;
        intPending = true; break; }
      case 0x0D: {                     // FORMAT TRACK
        n = cmd[2]; fmtSectors = cmd[3]; fmtFill = cmd[5];
        if (!driveReady()) { result7((uint8_t)(0x48 | base), 0, 0); break; }
        if (disk->writeProtect) { result7((uint8_t)(0x40 | base), 0x02, 0); break; }
        fmtPos = 0; fmtDone = 0; phase = EXEC_FORMAT; intPending = true; busyCycles = 400;
        disk->formatted[pcn * Floppy::HEADS + hd] = 1; disk->dirty = true;
        break; }
      default: res[0] = 0x80; resLen = 1; resPos = 0; phase = RESULT; break;
    }
  }
  // the transfer ends: TC from the CPU, or the end of the cylinder
  void finishTransfer(bool tc) {
    uint8_t base = (uint8_t)(hd << 2 | us);
    if (tc) { r++; if (r > eot) { r = 1; if (mt && !h) h = 1; else c++; } result7(base, 0, 0); }
    else result7((uint8_t)(0x40 | base), 0x80, 0);
  }
  void nextSector() {
    if (r == eot) {
      if (mt && hd == 0) { hd = 1; h = 1; r = 1; startSector(); if (buf) return; }
      finishTransfer(false); return;
    }
    r++; startSector();
    if (!buf) { uint8_t base = (uint8_t)(hd << 2 | us); result7((uint8_t)(0x40 | base), 0x04, 0); }
  }
  void tc() {
    if (awaitTc > 0) { awaitTc = 0; finishTransfer(true); return; }
    if (phase == EXEC_READ || phase == EXEC_WRITE || phase == EXEC_FORMAT) finishTransfer(true);
  }
  // the last byte of a sector has moved: the CPU has the time of the CRC and gap to pulse TC
  void sectorDone() { awaitTc = 1500; awaitPhase = phase; busyCycles = 1500; }

  uint8_t readData() {
    if (busyCycles > 0) return 0xFF;
    if (phase == RESULT) {
      uint8_t v = res[resPos++];
      if (resPos >= resLen) { phase = CMD; cmdLen = 0; intPending = false; }
      return v;
    }
    if (phase == EXEC_READ) {
      uint8_t v = buf ? buf[bufPos] : 0;
      if (++bufPos >= bufLen) sectorDone();
      return v;
    }
    return 0xFF;
  }
  void writeData(uint8_t v) {
    if (busyCycles > 0) return;
    if (phase == CMD) {
      if (cmdLen == 0) cmdNeed = cmdLength(v);
      cmd[cmdLen++] = v;
      if (cmdLen >= cmdNeed) { cmdLen = 0; intPending = false; execute(); }
      return;
    }
    if (phase == EXEC_WRITE) {
      if (buf) buf[bufPos] = v;
      if (++bufPos >= bufLen) sectorDone();
      return;
    }
    if (phase == EXEC_FORMAT) {
      fmtId[fmtPos++] = v;
      if (fmtPos == 4) {
        fmtPos = 0;
        uint8_t* s = disk ? disk->sector(pcn, hd, fmtId[2]) : nullptr;
        if (s) std::memset(s, fmtFill, Floppy::SSIZE);
        c = fmtId[0]; h = fmtId[1]; r = fmtId[2]; n = fmtId[3];
        if (++fmtDone >= fmtSectors) { uint8_t base = (uint8_t)(hd << 2 | us); result7(base, 0, 0); }
      }
      return;
    }
  }
  void tick(int cycles) {
    if (busyCycles > 0) busyCycles -= cycles;
    if (awaitTc > 0) { awaitTc -= cycles; if (awaitTc <= 0) { awaitTc = 0; phase = awaitPhase; nextSector(); } }
  }
  bool irq() const { return intPending; }
};

}  // namespace dss
