// Korg DSS-1: the whole machine. CPU 1 (8085A-2, 5 MHz from a 10 MHz crystal) runs the panel, LCD, disk and tone
// generator; CPU 2 (HD63B03X, 2 MHz E clock from 8 MHz) scans the keyboard, runs MIDI, makes the VCF / VCA envelopes
// and drives the analog boards through a 12-bit DAC and sample-and-holds. Both run the owner's original firmware
// (ROMs are loaded at start, never built in). Memory maps from the service manual, section 9.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <cstdio>
#include <cmath>
#include "i8085.h"
#include "hd6303.h"
#include "lcd.h"
#include "fdc.h"
#include "tg.h"
#include "analog.h"

namespace dss {

struct Machine;

struct Bus1 { Machine* m; uint8_t read(uint16_t a); void write(uint16_t a, uint8_t v); uint8_t in(uint8_t) { return 0xFF; } void out(uint8_t, uint8_t) {} };
struct Bus2 {
  Machine* m; uint8_t read(uint16_t a); void write(uint16_t a, uint8_t v);
  uint8_t port1In() { return 0xFF; } uint8_t port2In(); uint8_t port5In(); uint8_t port6In() { return 0xFF; }
  void port1Out(uint8_t, uint8_t) {} void port2Out(uint8_t v, uint8_t ddr); void port6Out(uint8_t v, uint8_t ddr);
  void midiOut(uint8_t v);
};

// panel switches: the matrix read by CPU 1 through the 8255 (port B low nibble = column, port A = rows, low = closed)
enum PanelKey {
  // filled in by the panel map (dss1 app and plugin use these indices, col * 8 + row)
  PANEL_KEYS = 32
};

struct Machine {
  // ---- ROMs (from the owner's files) ----
  uint8_t romBank0[0x8000] = {}, romBank1[0x8000] = {}, rom2764[0x2000] = {}, rom2[0x4000] = {};
  bool romsLoaded = false;
  // ---- CPU 1 side ----
  I8085<Bus1> cpu1; Bus1 bus1{this};
  uint8_t ramA[0x2000] = {}, ramE[0x2000] = {}, ram8155[256] = {};
  int bank = 0;
  uint8_t p8155cmd = 0, p8155a = 0, p8155b = 0, p8155c = 0; uint16_t t8155 = 0x115D; int t8155acc = 0; bool timerRun = false;
  uint8_t p8255a = 0xFF, p8255b = 0xF0, p8255c = 0xF8, p8255ctl = 0x90;
  Lcd lcd; Floppy disk; Fdc765 fdc;
  ToneGen tg;
  // ---- CPU 2 side ----
  HD6303<Bus2> cpu2; Bus2 bus2{this};
  uint8_t ram2[0x2000] = {};
  uint8_t latch12 = 0, latch21 = 0; bool full12 = false, full21 = false;
  uint16_t dac = 0; uint8_t reg0100 = 0;
  uint8_t kbdRow = 0;
  // ---- the player's hands ----
  uint8_t panel[4] = {0xFF, 0xFF, 0xFF, 0xFF};     // per column, a 0 bit is a pressed switch
  uint8_t keyFirst[8] = {}, keySecond[8] = {};      // keyboard contacts, a 1 bit is closed
  double analogIn[8] = {0.5, 0.5, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0};   // 4051 inputs, 0..1 of the ADC range
  bool damper = false, progUpFs = false;
  bool adcInvert = false;
  // ---- CV sample-and-holds (KLM-783) ----
  uint16_t cvVcf[8] = {}, cvVca[8] = {}, cvMisc[8] = {};   // DAC words
  uint8_t port2 = 0, port6 = 0;
  // serial control (port 6) for the EQ and the DDL board
  uint32_t serialShift = 0; int serialBits = 0;
  uint32_t eqWord = 0, ddl1LevelWord = 0, ddl1TimeWord = 0, ddl2LevelWord = 0, ddl2TimeWord = 0;
  // decoded serial control
  float ddl1Fb = 0, ddl1El = 0, ddl2Fb = 0, ddl2El = 0; int eqBass = 0, eqTreble = 0; double ddl1Ms = 0, ddl2Ms = 0;
  void serialWord(uint32_t w, int strobe) {   // strobe 0: P66 (EQ, DDL-1 levels), 1: DDL-2 levels
    w &= 0x3FFFF; int addr = w & 0x1F;
    if (strobe == 0) {
      if (addr == 0x09) eqBass = AnalogBoard::eqStep(w);
      else if (addr == 0x11) eqTreble = AnalogBoard::eqStep(w);
      else if (addr == 0x08) ddl1Fb = AnalogBoard::attenuator(w);
      else if (addr == 0x10) ddl1El = AnalogBoard::attenuator(w);
    } else {
      if (addr == 0x08) ddl2Fb = AnalogBoard::attenuator(w);
      else if (addr == 0x10) ddl2El = AnalogBoard::attenuator(w);
    }
  }
  // MIDI
  std::vector<uint8_t> midiInQ, midiOutQ;
  size_t midiInPos = 0;
  // timing
  double cpu1Hz = 5e6, cpu2Hz = 2e6;
  long long trace = 0;

  Machine() { cpu1.bus = &bus1; cpu2.bus = &bus2; fdc.disk = &disk; }

  bool loadRoms(const uint8_t* ic19, const uint8_t* ic18, const uint8_t* ic12, const uint8_t* ic15) {
    std::memcpy(romBank0, ic19, 0x8000); std::memcpy(romBank1, ic18, 0x8000);
    std::memcpy(rom2764, ic12, 0x2000); std::memcpy(rom2, ic15, 0x4000);
    romsLoaded = true; return true;
  }
  void reset() {
    std::memset(ramA, 0, sizeof ramA); std::memset(ramE, 0, sizeof ramE); std::memset(ram2, 0, sizeof ram2);
    bank = 0; full12 = full21 = false; lcd.reset(); fdc.reset(); tg.reset();
    cpu1.reset(); cpu2.reset();
    midiInQ.clear(); midiInPos = 0;
  }

  // ---- interrupt lines ----
  void updateIrqs() {
    cpu1.in55 = full21;            // CPU 2 has written a byte
    cpu1.in65 = !full12;           // CPU 2 has taken our byte
    cpu1.intr = fdc.irq();
    cpu1.intrVector = 0xFF;        // RST 7 on the pulled-up bus
    cpu2.irq1 = full12 && (cpu2.reg[0x14] & 1);
    cpu2.irq2 = !full21 && (cpu2.reg[0x14] & 2);
  }

  // ---- 4051 + comparator ADC on CPU 2 ----
  int adcSelect() const { return port6 & 7; }
  bool comparator() const {
    // the inputs are 0..5 V, the DAC 0..10 V: the SAR only uses the bottom half of the DAC
    double in = analogIn[adcSelect()] * 0.5;
    double da = dac / 4096.0;
    bool r = in > da;
    return adcInvert ? !r : r;
  }

  // ---- run ----
  // advance both CPUs by dt seconds (interleaved in slices of at most one audio sample)
  double c1acc = 0, c2acc = 0;
  void run(double dt) {
    c1acc += dt * cpu1Hz; c2acc += dt * cpu2Hz;
    while (c1acc > 0 || c2acc > 0) {
      if (c1acc > 0) {
        updateIrqs();
        int n = cpu1.step();
        c1acc -= n; lcd.tick(n); fdc.tick(n);
        // 8155 timer: TIMER IN is the 8085's CLK OUT, TIMER OUT is RST 7.5
        if (timerRun) { t8155acc += n; int per = t8155 & 0x3FFF; if (per < 2) per = 2; while (t8155acc >= per) { t8155acc -= per; cpu1.edge75(); } }
      }
      if (c2acc > 0) {
        updateIrqs();
        int n = cpu2.step();
        c2acc -= n;
        if (midiInPos < midiInQ.size() && cpu2.rxReady() && (cpu2.trcsr & 0x08)) {
          cpu2.receive(midiInQ[midiInPos++]);
          if (midiInPos >= midiInQ.size()) { midiInQ.clear(); midiInPos = 0; }
        }
      }
    }
  }
  void midiIn(const uint8_t* b, int n) { for (int i = 0; i < n; i++) midiInQ.push_back(b[i]); }


  // ---- audio ----
  AnalogBoard ab;
  double fs = 48000;
  float chVal[16] = {}, chCarry[16] = {};
  float voiceOut[8] = {};           // this sample's voice outputs (after the VCA), for the fold-out mixer
  float voicePeak[8] = {};
  float outGain = 0.5f;
  bool separateVoices = false;      // the fold-out mixer takes the voices; the machine's own mix is then not summed
  // sampling input
  float inPrev = 0, inCur = 0; bool sampTriggered = false; float inPeak = 0;
  void prepare(double rate) { fs = rate; ab.prepare(rate); }
  static float word(uint16_t w) { return (float)((int)((w ^ 0x800) & 0xFFF) - 2048) / 2048.0f; }   // two's complement 12-bit
  // one output sample. in = the sampling input (mono). Returns the machine's stereo out.
  void sample(float in, float& L, float& R) {
    run(1.0 / fs);
    // ---- the sampling input: gain stage, 20 kHz LPF (the host rate limits it anyway), level meter, trigger ----
    inPrev = inCur; inCur = in;
    float a = std::fabs(in); inPeak = a > inPeak ? a : inPeak * 0.9995f;
    analogIn[7] = inPeak > 1 ? 1 : inPeak;
    double trig = cvMisc[4] / 4095.0;
    bool samplingMode = !(tg.mode & 0x80);
    if (!samplingMode) sampTriggered = false;
    else if (!sampTriggered && a > trig * 0.5) sampTriggered = true;
    cpu1.sid = samplingMode ? !sampTriggered : true;
    // ---- tone generator: DMA reads, band-limited zero-order hold ----
    float osc[16];
    for (int c = 0; c < 16; c++) {
      DmaChannel& h = tg.ch[c];
      float out = chVal[c] + chCarry[c]; chCarry[c] = 0;
      if (h.active && tg.clockRunning(c)) {
        double inc = tg.rateHz(c) / fs;
        h.phase += inc;
        while (h.phase >= 1.0) {
          h.phase -= 1.0;
          double p = 1.0 - h.phase / inc; if (p < 0) p = 0; if (p > 1) p = 1;   // where in this sample it happened
          if (h.write && samplingMode && c == 0) {
            if (sampTriggered) {
              float x = inPrev + (inCur - inPrev) * (float)p;
              int v = (int)std::lround(x * 2047); v = v < -2048 ? -2048 : (v > 2047 ? 2047 : v);
              tg.wrLatch = (uint16_t)((v & 0xFFF) << 4); tg.request(0);
            }
            continue;
          }
          tg.request(c);
          float nv = word(h.out), d = nv - chVal[c];
          if (d != 0) {
            float q = (float)p;
            out += d * (q * q * 0.5f - q + 0.5f);
            float r = 1 - q; chCarry[c] += d * (r - r * r * 0.5f - 0.5f);
            chVal[c] = nv;
          }
        }
      }
      osc[c] = out;
    }
    // ---- KLM-783: mix, VCF, VCA ----
    const float k1 = 0.002f;
    ab.levelSm[0] += (cvMisc[0] / 3200.0f - ab.levelSm[0]) * k1;
    ab.levelSm[1] += (cvMisc[1] / 3200.0f - ab.levelSm[1]) * k1;
    ab.resoSm += (cvMisc[2] / 4032.0f - ab.resoSm) * k1;
    ab.noiseSm += (cvMisc[3] / 4095.0f - ab.noiseSm) * k1;
    bool pole24 = port6 & 0x08;
    float kres = ab.resoSm * (pole24 ? 3.9f : 1.9f);
    float nz = ab.noise();
    float mix = 0;
    const float kcv = (float)(1.0 - std::exp(-2 * M_PI * 2000.0 / fs));   // the S/H hold capacitors and op-amps
    for (int v = 0; v < 8; v++) {
      ab.vcfSm[v] += ((float)cvVcf[v] - ab.vcfSm[v]) * kcv;
      ab.vcaSm[v] += ((float)cvVca[v] - ab.vcaSm[v]) * kcv;
      float x = osc[2 * v] * ab.levelSm[0] + osc[2 * v + 1] * ab.levelSm[1] + nz * ab.noiseSm * 0.7f;
      // VCF: DAC +-5 V, about 1 V per octave, 16 Hz at -5 V (estimate)
      double fc = 16.0 * std::pow(2.0, ab.vcfSm[v] / 409.6);
      if (fc > fs * 0.45) fc = fs * 0.45;
      float g = (float)std::tan(M_PI * fc / fs);
      float y = ab.vcf[v].process(x, g, kres, pole24);
      // VCA: linear in the CV (the EG curves are made by CPU 2's tables); 0x400 is a full-scale note
      float gain = ab.vcaSm[v] / 1024.0f; if (gain < 0) gain = 0;
      float o = y * gain;
      voiceOut[v] = o;
      float ao = std::fabs(o); voicePeak[v] = ao > voicePeak[v] ? ao : voicePeak[v] * 0.9997f;
      mix += o;
    }
    if (separateVoices) mix = 0;
    mix = mixExtra(mix);
    // ---- EQ ----
    if (eqBass != ab.bassStep) { ab.bassStep = eqBass; ab.bass.set(fs, 150, eqBass * 1.5, false); }
    if (eqTreble != ab.trebleStep) { ab.trebleStep = eqTreble; ab.treble.set(fs, 6000, eqTreble * 1.5, true); }
    float e = ab.treble.process(ab.bass.process(mix));
    // ---- KLM-1050: two DDLs ----
    bool mute = reg0100 & 1;
    float mod1 = cvMisc[7] / 4095.0f, mod2 = cvMisc[6] / 4095.0f;
    double t1 = ddl1Ms * (1.0 + 0.5 * mod1) * fs / 1000.0, t2 = ddl2Ms * (1.0 + 0.5 * mod2) * fs / 1000.0;
    ab.d1.timeSm += (float)(t1 - ab.d1.timeSm) * 0.001f; ab.d2.timeSm += (float)(t2 - ab.d2.timeSm) * 0.001f;
    float w1 = ab.d1.read(ab.d1.timeSm), w2 = ab.d2.read(ab.d2.timeSm);
    const float klp = (float)(1.0 - std::exp(-2 * M_PI * 6500.0 / fs));
    ab.d1.lp1 += (w1 - ab.d1.lp1) * klp; ab.d1.lp2 += (ab.d1.lp1 - ab.d1.lp2) * klp; w1 = ab.d1.lp2;
    ab.d2.lp1 += (w2 - ab.d2.lp1) * klp; ab.d2.lp2 += (ab.d2.lp1 - ab.d2.lp2) * klp; w2 = ab.d2.lp2;
    float in1 = e + w1 * ddl1Fb; in1 = in1 / (1 + std::fabs(in1) * 0.2f);
    bool d2fromD1 = port6 & 0x80;
    float in2 = (d2fromD1 ? w1 : e) + w2 * ddl2Fb; in2 = in2 / (1 + std::fabs(in2) * 0.2f);
    ab.d1.write(ddl1Ms > 0 ? in1 : 0); ab.d2.write(ddl2Ms > 0 ? in2 : 0);
    float fx1 = mute ? 0 : w1 * ddl1El, fx2 = mute ? 0 : w2 * ddl2El;
    lastDry = e; lastFx1 = fx1; lastFx2 = fx2;
    L = (e + fx1) * outGain; R = (e + fx2) * outGain;
  }
  float lastDry = 0, lastFx1 = 0, lastFx2 = 0;
  float extraIn = 0;                 // the fold-out mixer's sum, put back through the machine's EQ and DDLs
  float mixExtra(float m) { return m + extraIn; }

  // ---- helpers for the app ----
  uint8_t peek1(uint16_t a) { return bus1.read(a); }
  void serialClock(bool clkRise, bool data) { if (clkRise) { serialShift = (serialShift << 1) | (data ? 1 : 0); serialBits++; } }
};

// ================= CPU 1 bus =================
inline uint8_t Bus1::read(uint16_t a) {
  Machine& M = *m;
  if (a < 0x8000) return M.bank ? M.romBank1[a] : M.romBank0[a];
  if (a < 0xA000) return M.rom2764[a - 0x8000];
  if (a < 0xC000) return M.ramA[a - 0xA000];
  if (a >= 0xE000) return M.ramE[a - 0xE000];
  switch (a & 0xFC00) {
    case 0xC000:
      if (!(a & 0x100)) return M.ram8155[a & 0xFF];
      switch (a & 7) {
        case 0: return 0x40;   // status: timer
        case 1: if (!(M.p8155cmd & 1)) {   // port A in: the LCD bus
            bool rs = M.p8155c & 4;
            return rs ? M.lcd.readData() : M.lcd.readStatus();
          }
          return M.p8155a;
        case 2: return M.p8155b;
        case 3: return M.p8155c;
        default: return 0xFF;
      }
    case 0xC400:
      switch (a & 3) {
        case 0: {   // port A: panel switch rows for the selected columns (port B low nibble, low = selected)
          uint8_t v = 0xFF;
          for (int c = 0; c < 4; c++) if (!(M.p8255b & (1 << c))) v &= M.panel[c];
          return v;
        }
        case 1: return M.p8255b;
        case 2: return M.p8255c;
        default: return 0xFF;
      }
    case 0xC800: return 0xFF;
    case 0xD000:
      if (a < 0xD018) { int chip = (a >> 2) & 7; int r = a & 3; return r < 3 ? M.tg.pit[chip].read(r) : 0xFF; }
      if (a < 0xD020) return 0xFF;
      if (a < 0xD060) return 0xFF;
      if (a < 0xD080) return 0x80;   // GA-I: MPU WE (ready for the next channel setup)
      if (a < 0xD0C0) return 0xFF;
      if (a < 0xD0E0) return M.tg.cpuReadLow();
      if (a < 0xD100) { uint8_t v = M.tg.cpuReadHigh(); if (!(M.tg.mode & 0x20) && (M.tg.mode & 0x10)) M.tg.cpuFetch(); return v; }
      return 0xFF;
    case 0xD400: return 0xFF;
    case 0xD800: { uint8_t v = M.latch21; M.full21 = false; return v; }
    case 0xDC00: return (a & 1) ? M.fdc.readData() : M.fdc.status();
  }
  return 0xFF;
}
inline void Bus1::write(uint16_t a, uint8_t v) {
  Machine& M = *m;
  if (a < 0xA000) return;
  if (a < 0xC000) { M.ramA[a - 0xA000] = v; return; }
  if (a >= 0xE000) { M.ramE[a - 0xE000] = v; return; }
  switch (a & 0xFC00) {
    case 0xC000:
      if (!(a & 0x100)) { M.ram8155[a & 0xFF] = v; return; }
      switch (a & 7) {
        case 0: M.p8155cmd = v; if ((v >> 6) == 3) { M.timerRun = true; M.t8155acc = 0; } else if ((v >> 6) == 1 || (v >> 6) == 2) M.timerRun = false; return;
        case 1: M.p8155a = v; return;
        case 2: M.p8155b = v; return;
        case 3: {
          uint8_t old = M.p8155c; M.p8155c = v;
          // LCD: E falling edge latches a write (R/W low)
          if ((old & 1) && !(v & 1) && !(old & 2)) { if (old & 4) M.lcd.data(M.p8155a); else M.lcd.command(M.p8155a); }
          if (!(old & 0x10) && (v & 0x10)) M.fdc.tc();   // F1: terminal count
          return;
        }
        case 4: M.t8155 = (uint16_t)((M.t8155 & 0xFF00) | v); return;
        case 5: M.t8155 = (uint16_t)((M.t8155 & 0x00FF) | v << 8); return;
      }
      return;
    case 0xC400:
      switch (a & 3) {
        case 0: M.p8255a = v; return;
        case 1: M.p8255b = v; return;
        case 2: M.p8255c = v; M.tg.setMode(v); return;
        case 3:
          if (v & 0x80) { M.p8255ctl = v; }
          else { int bit = (v >> 1) & 7; if (v & 1) M.p8255c |= (uint8_t)(1 << bit); else M.p8255c &= (uint8_t)~(1 << bit); M.tg.setMode(M.p8255c); }
          return;
      }
      return;
    case 0xC800: M.bank = v & 1; return;
    case 0xD000:
      if (a < 0xD018) { int chip = (a >> 2) & 7; int r = a & 3; if (M.trace & 1) fprintf(stderr, "PIT %04X <- %02X\n", a, v); if (r == 3) M.tg.pit[chip].control(v); else M.tg.pit[chip].write(r, v); return; }
      if (a < 0xD01C) { M.tg.cpuWriteLow(v); return; }
      if (a < 0xD020) { M.tg.cpuWriteHigh(v); return; }
      if (a < 0xD060) { if (M.trace & 1) fprintf(stderr, "HALT %04X <- %02X\n", a, v); int g = (a - 0xD020) >> 5; M.tg.halt[g * 8 + (a & 7)] = v & 7; return; }
      if (a < 0xD080) { M.tg.startChannel(v); return; }
      if (a < 0xD0C0) { int g = (a - 0xD080) >> 5; int r = a & 0xF; if (r < 9) M.tg.gaBuf[g][r] = v; return; }
      return;
    case 0xD400: M.latch12 = v; M.full12 = true; return;
    case 0xD800: return;
    case 0xDC00: if (a & 1) M.fdc.writeData(v); return;
  }
}

// ================= CPU 2 bus =================
inline uint8_t Bus2::read(uint16_t a) {
  Machine& M = *m;
  if (a >= 0xC000) return M.rom2[a - 0xC000];
  if (a >= 0x8000 && a < 0xA000) return M.ram2[a - 0x8000];
  if (a >= 0x4000 && a < 0x4010) {
    M.kbdRow = a & 15;
    int r = a & 7;
    // first contacts (KBD1, 4000-4007) read low when closed, second contacts (KBD2, 4008-400F) read high
    return (a & 8) ? M.keySecond[r] : (uint8_t)~M.keyFirst[r];
  }
  if ((a & 0xFF00) == 0x0300) { uint8_t v = M.latch12; M.full12 = false; return v; }
  return 0xFF;
}
inline void Bus2::write(uint16_t a, uint8_t v) {
  Machine& M = *m;
  if (a >= 0x8000 && a < 0xA000) { M.ram2[a - 0x8000] = v; return; }
  if (a >= 0x4000 && a < 0x4010) { M.kbdRow = a & 15; return; }
  switch (a & 0xFF00) {
    case 0x0100: {
      uint8_t old = M.reg0100; M.reg0100 = v;
      M.dac = (uint16_t)((M.dac & 0xFF0) | (v >> 4));
      // strobes: bit1 DDL1 time, bit2 DDL2 level, bit3 DDL2 time (rising edge latches the serial word)
      if (!(old & 2) && (v & 2)) { M.ddl1TimeWord = M.serialShift; M.ddl1Ms = (M.serialShift & 0xFFFF) / 15.0; M.serialBits = 0; }
      if (!(old & 4) && (v & 4)) { M.ddl2LevelWord = M.serialShift; if (M.trace & 4) fprintf(stderr, "STB2 bits=%d word=%X\n", M.serialBits, M.serialShift); M.serialWord(M.serialShift, 1); M.serialBits = 0; }
      if (!(old & 8) && (v & 8)) { M.ddl2TimeWord = M.serialShift; M.ddl2Ms = (M.serialShift & 0xFFFF) / 15.0; M.serialBits = 0; }
      // a write here also refreshes the selected sample-and-hold
      M.bus2.port2Out(M.port2, 0xFF);
      return;
    }
    case 0x0200: M.dac = (uint16_t)((M.dac & 0x00F) | v << 4); M.bus2.port2Out(M.port2, 0xFF); return;
    case 0x0300: M.latch21 = v; M.full21 = true; return;
  }
}
inline uint8_t Bus2::port2In() { return 0xFF; }
inline uint8_t Bus2::port5In() {
  Machine& M = *m;
  uint8_t v = 0xFF;
  if (M.progUpFs) v &= ~0x10;
  if (!M.damper) v &= ~0x20;
  if (!M.comparator()) v &= ~0x80;
  return v;
}
inline void Bus2::port2Out(uint8_t v, uint8_t) {
  Machine& M = *m;
  if ((M.trace & 2) && v != M.port2) fprintf(stderr, "P2 %02X dac=%03X\n", v, M.dac);
  M.port2 = v;
  int code = (v >> 5) & 7, n = v & 7;
  if (code == 0) M.cvVcf[n] = M.dac;
  else if (code == 3) M.cvVca[n] = M.dac;
  else if (code == 5) M.cvMisc[n] = M.dac;
}
inline void Bus2::port6Out(uint8_t v, uint8_t) {
  Machine& M = *m;
  uint8_t old = M.port6; M.port6 = v;
  if (!(old & 0x10) && (v & 0x10)) M.serialClock(true, v & 0x20);
  if (!(old & 0x40) && (v & 0x40)) { M.eqWord = M.serialShift; M.ddl1LevelWord = M.serialShift; if (M.trace & 4) fprintf(stderr, "STB66 bits=%d word=%X\n", M.serialBits, M.serialShift); M.serialWord(M.serialShift, 0); M.serialBits = 0; }
}
inline void Bus2::midiOut(uint8_t v) { m->midiOutQ.push_back(v); }

}  // namespace dss
