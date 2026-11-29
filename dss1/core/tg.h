// The DSS-1 tone generator (KLM-782 + KLM-1061): six 82C53 timers and two GA-III (uPD65011C-023) prescalers make
// one 19-bit divider per oscillator from the 32 MHz master clock (period = 8 * N + halt clocks), the GA-I
// (uPD65030G-043) arbitrates the 16 DMA requests and the two GA-II (uPD65040G-099) hold 8 channels of addresses
// each (start, end, loop point, loop and sync switches), reading 12-bit words from the 256K-word DRAM. Each read
// goes through the D/A resolution gate (HC08 on the low 6 bits) to the 12-bit DAC and a sample-and-hold per channel.
// Channel n is clocked by timer output Tn. Channel 0 can write (sampling, and CPU 1 loading the DRAM).
// Sources: Korg DSS-1 service manual (block diagram, KLM-782 explanation), Korg gate array documentation
// (register map of the 65040G-099 and 65030G-043, "procedure of DMA", "three modes DMA").
#pragma once
#include <cstdint>
#include <cstring>

namespace dss {

struct Pit8253 {
  struct Ctr { uint16_t count = 0; uint8_t mode = 0, rl = 3; bool msbNext = false, loaded = false, latched = false; uint16_t latch = 0; uint8_t lsb = 0; bool readMsb = false; };
  Ctr c[3];
  void control(uint8_t v) {
    int sc = v >> 6; if (sc == 3) return;
    Ctr& k = c[sc];
    int rl = (v >> 4) & 3;
    if (rl == 0) { k.latched = true; k.latch = k.count; k.readMsb = false; return; }
    k.rl = (uint8_t)rl; k.mode = (v >> 1) & 7; if (k.mode > 5) k.mode -= 4;
    k.msbNext = false; k.loaded = false; k.readMsb = false;
  }
  void write(int i, uint8_t v) {
    Ctr& k = c[i];
    if (k.rl == 1) { k.count = (uint16_t)((k.count & 0xFF00) | v); k.loaded = true; }
    else if (k.rl == 2) { k.count = (uint16_t)((k.count & 0xFF) | v << 8); k.loaded = true; }
    else {
      if (!k.msbNext) { k.lsb = v; k.msbNext = true; }
      else { k.count = (uint16_t)(k.lsb | v << 8); k.msbNext = false; k.loaded = true; }
    }
  }
  uint8_t read(int i) {
    Ctr& k = c[i];
    uint16_t v = k.latched ? k.latch : k.count;
    uint8_t r;
    if (k.rl == 1) r = (uint8_t)v; else if (k.rl == 2) r = v >> 8;
    else { r = k.readMsb ? (uint8_t)(v >> 8) : (uint8_t)v; if (k.readMsb) k.latched = false; k.readMsb = !k.readMsb; }
    return r;
  }
  bool running(int i) const { return c[i].loaded && (c[i].mode == 2 || c[i].mode == 3); }
  uint32_t divisor(int i) const { return c[i].count ? c[i].count : 65536u; }
};

struct DmaChannel {
  uint32_t cur = 0, start = 0, end = 0, loop = 0;
  bool loopOn = false, sync = false, active = false, write = false;
  // zero-cross start: the new addresses wait until the playing sound crosses the middle
  bool pendingZx = false; uint32_t nStart = 0, nEnd = 0, nLoop = 0; bool nLoopOn = false, nSync = false;
  uint16_t out = 0;         // the DAC word held for this channel (12-bit two's complement)
  double phase = 0;         // fraction of the current DMA period that has passed
  bool stopped = true;      // reached the end with the loop off
};

struct ToneGen {
  static const uint32_t WORDS = 262144;
  uint16_t dram[WORDS];
  Pit8253 pit[6];
  uint8_t halt[16] = {};
  DmaChannel ch[16];
  uint8_t gaBuf[2][9] = {};         // the 9-byte input buffers of the two GA-II
  uint8_t gaI = 0;                  // last GA-I command
  uint16_t wrLatch = 0, rdLatch = 0;
  uint8_t mode = 0xF8;
  bool kickArmed = false;              // 8255 port C: TG mode select
  int resolutionMask = 0xFFF;       // D/A resolution gate
  double masterHz = 32e6;

  void reset() {
    std::memset(dram, 0, sizeof dram);
    for (auto& c : ch) c = DmaChannel();
    std::memset(halt, 0, sizeof halt);
    for (auto& p : pit) p = Pit8253();
  }
  // which 8253 and counter drives timer output Tn (T0..T17)
  static void tmap(int t, int& chip, int& ctr) { chip = t / 3; ctr = t % 3; }
  bool clockRunning(int n) const { int a, b; tmap(n, a, b); return pit[a].running(b); }
  double rateHz(int n) const {
    int a, b; tmap(n, a, b);
    double period = 8.0 * pit[a].divisor(b) + (n < 16 ? halt[n] : 0);
    return masterHz / period;
  }
  uint32_t addr18(const uint8_t* b, int i) const { return (uint32_t)(b[i] | b[i + 1] << 8 | (b[i + 2] & 3) << 16); }
  // GA-I: start DMA on a channel with the addresses in its GA-II's buffer
  void startChannel(uint8_t v) {
    gaI = v;
    int n = v & 0x1F;
    if (n >= 16) return;
    const uint8_t* b = gaBuf[n >> 3];
    DmaChannel& c = ch[n];
    uint32_t s = addr18(b, 0), e = addr18(b, 3), l = addr18(b, 6);
    bool lp = b[5] & 0x80, sy = b[5] & 0x40;
    c.write = (n == 0) && (v & 0x40);
    bool forced = (v & 0x20) || c.write || c.stopped;
    if (forced) {
      c.start = c.cur = s; c.end = e; c.loop = l; c.loopOn = lp; c.sync = sy; c.pendingZx = false; c.stopped = false;
    } else {
      c.nStart = s; c.nEnd = e; c.nLoop = l; c.nLoopOn = lp; c.nSync = sy; c.pendingZx = true;
    }
    c.active = true;
  }
  // one DMA request on channel n
  void request(int n) {
    DmaChannel& c = ch[n];
    if (!c.active) return;
    if (c.write) { dram[c.cur & (WORDS - 1)] = wrLatch & 0xFFF; c.cur = (c.cur + 1) & (WORDS - 1); return; }
    if (c.stopped) return;
    uint16_t v = dram[c.cur & (WORDS - 1)] & 0xFFF;
    if (c.pendingZx) {
      bool before = c.out & 0x800, after = v & 0x800;
      if (before != after) { c.start = c.cur = c.nStart; c.end = c.nEnd; c.loop = c.nLoop; c.loopOn = c.nLoopOn; c.sync = c.nSync; c.pendingZx = false; v = dram[c.cur & (WORDS - 1)] & 0xFFF; }
    }
    c.out = (uint16_t)(v & resolutionMask);
    rdLatch = v;
    uint32_t next = (c.cur + 1) & (WORDS - 1);
    if (next == c.end) {
      if (c.loopOn) {
        next = c.loop;
        if (c.sync && !(n & 1)) { DmaChannel& o = ch[n + 1]; if (o.active && !o.stopped) { o.cur = o.loop; o.phase = 0; } }
      } else { c.stopped = true; }
    }
    c.cur = next;
  }
  // CPU 1 access to the DRAM through channel 0 (write) and channel 1 (read)
  void cpuWriteHigh(uint8_t v) {
    wrLatch = (uint16_t)((wrLatch & 0x00FF) | v << 8);
    uint16_t word = (uint16_t)(wrLatch >> 4);
    DmaChannel& c = ch[0];
    if (c.active && c.write) { dram[c.cur & (WORDS - 1)] = word; c.cur = (c.cur + 1) & (WORDS - 1); }
  }
  void cpuWriteLow(uint8_t v) { wrLatch = (uint16_t)((wrLatch & 0xFF00) | v); }
  void cpuFetch() {   // DREQ1 in CPU read mode
    DmaChannel& c = ch[1];
    if (!c.active) return;
    // (on the hardware the read comes back through the HC374 latch; real disk files put the first sample two words
    // after the header end the emulator uses, a uniform two-sample shift that does not change loops or pitch)
    rdLatch = dram[c.cur & (WORDS - 1)] & 0xFFF;
    c.cur = (c.cur + 1) & (WORDS - 1);
  }

  uint8_t cpuReadLow() const { return (uint8_t)(rdLatch << 4); }
  uint8_t cpuReadHigh() const { return (uint8_t)(rdLatch >> 4); }
  void setMode(uint8_t v) {
    uint8_t old = mode; mode = v;
    if ((v & 0x20) && !(old & 0x20) && (old & 0x10)) cpuFetch();   // the read-mode kick (bit 5 pulse)
    // the write-mode kick: bit 4 pulses high (E8 -> F8 -> E8) and its fall makes one DMA write. Going from E8 to
    // F8 and staying there (the normal mode) ends the CPU write session.
    if (!(v & 0x10) && (old & 0x10) && (v & 0x20) && kickArmed) {
      DmaChannel& c = ch[0];
      if (c.active && c.write) { dram[c.cur & (WORDS - 1)] = (uint16_t)(wrLatch >> 4); c.cur = (c.cur + 1) & (WORDS - 1); }
    }
    kickArmed = (v & 0x10) && !(old & 0x10) && (old & 0x20);
  }
};

}  // namespace dss
