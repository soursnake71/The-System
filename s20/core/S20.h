// The S20 machine core: firmware / UI state machine, voices, DSP chain, sequencer, MIDI, disk menus, snapshot.
// Behaviour: s20/SPEC.md (sections 1-9; the core's own decisions are listed under "## Core decisions" there).
// Freestanding C++17: no libc, no STL, no heap, no exceptions. All memory comes from the host arena (s20_create).
//
// Byte formats owned by the machine (all little endian):
//  Bank record (48 bytes): +0 u32 fs, +4 u8 stereo, +5 u8 has sample, +8 u32 frames, +12 u32 start, +16 u32 length,
//    +20 u32 loop length, +24 loop mode (0 on 1 oFF 2 HoLd 3 on-S), +25 i8 transpose, +26 tune, +27 constant pitch,
//    +28 bend, +29 beat (0 = 0.5, else 1..64), +30 level, +31 MIDI velocity, +32 u32 NEW TEMPO x10, +36 release,
//    +37 mono trigger, +38 keyrange high, +39 keyrange low, +40 prog no, +41 MIDI channel (0 = omni "on"),
//    +42 priority (0, 1, 2 = HiGH), +43 NEW TEMPO edited flag (0 = follows SAMPLE TEMPO).
//  Sequence payload ('S20Q'): +0 magic, +4 u16 version 1, +6 u16 0, +8 u32 event count of tracks 1..4,
//    then the events of track 1, 2, 3, 4, 8 bytes each: u32 time (ms from the start), u8 key (S20K_*), u8 down, u16 0.
//  ALL payload ('S20A'): +0 magic, +4 u16 version 1, +6 u16 bank mask (bit b = bank b+1 holds a sample),
//    +8 u32 header size (816), +12 u32 sequence payload bytes, +16 globals (i8 MIDI transpose, master tune,
//    P.CHANGE channel (0 on, 1..16, 17 oFF), note assign, base note, thru, i16 master tempo x10, current program),
//    +48 16 bank records, +816 the sequence payload, then the 16-bit sample words of every bank in the mask, in bank
//    order (stereo interleaved L R).
//  Sample payload ('S20S'): +0 magic, +4 u16 version 1, +6 u16 0, +8 bank record, +56 the sample words.
//  Snapshot: 'S20M', u32 version 1, u32 ALL payload bytes, u32 0, the ALL payload, then 16 bytes of extra state.
#pragma once
#include "S20Base.h"
#include "s20_api.h"
#include "S20Disk.h"

namespace s20 {

// ------------------------------------------------------------------------------------------------ constants
constexpr uint32_t WORDS_STD = 448000, WORDS_4MB = 2544000, WORDS_16MB = 8387200;
inline uint32_t ramWordsFor(int simm) { return simm >= 16 ? WORDS_16MB : (simm >= 4 ? WORDS_4MB : WORDS_STD); }
constexpr int NBANK = 16, NVOICE = 8, NSLOTS = 8;
constexpr uint32_t SEQ_MAX_EVENTS = 30000, SEQ_MAX_MS = 65u * 60u * 1000u;
constexpr uint32_t DISK_BUF_BYTES = 1638400;
constexpr int MAX_ENTRIES = 600;
constexpr uint32_t RS_CAP = 163840;      // coefficient table capacity (floats) of the host-rate resamplers
constexpr int RS_TMAX = 1024;            // max taps of the host-rate resamplers
constexpr int DEC_TMAX = 512;            // max taps of the 32 kHz -> 16 / 8 kHz decimators
constexpr uint32_t ALL_HDR = 816, SAMPLE_HDR = 56, SEQ_HDR = 24, BANK_REC = 48;
constexpr double DISK_BYTES_PER_MS = 45.0 * 1024.0 / 1000.0;   // "real" drive speed ~45 KB/s

// ------------------------------------------------------------------------------------------------ byte helpers
inline void wr16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline void wr32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
inline uint32_t rd16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
inline uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// small string building (display texts)
inline int fmtUInt(char* b, uint32_t v) {
  char t[12]; int n = 0;
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  for (int i = 0; i < n; ++i) b[i] = t[n - 1 - i];
  b[n] = 0; return n;
}
inline int fmtInt(char* b, int v) {
  if (v < 0) { b[0] = '-'; return 1 + fmtUInt(b + 1, (uint32_t)(-v)); }
  return fmtUInt(b, (uint32_t)v);
}
inline char* scat(char* d, const char* s) { while (*d) ++d; while (*s) *d++ = *s++; *d = 0; return d; }

// ------------------------------------------------------------------------------------------------ 7-segment font
// bit0 a(top) 1 b(upper right) 2 c(lower right) 3 d(bottom) 4 e(lower left) 5 f(upper left) 6 g(middle) 7 DP
inline uint8_t seg7(char c) {
  switch (c) {
    case '0': case 'O': return 0x3F; case '1': return 0x06; case '2': return 0x5B; case '3': return 0x4F;
    case '4': return 0x66; case '5': case 'S': case 's': return 0x6D; case '6': return 0x7D; case '7': return 0x07;
    case '8': case 'B': return 0x7F; case '9': case 'g': return 0x6F;
    case 'A': case 'a': return 0x77; case 'b': return 0x7C; case 'C': return 0x39; case 'c': return 0x58;
    case 'd': case 'D': return 0x5E; case 'E': case 'e': return 0x79; case 'F': case 'f': return 0x71;
    case 'G': return 0x3D; case 'H': return 0x76; case 'h': return 0x74; case 'i': return 0x10; case 'I': return 0x30;
    case 'J': case 'j': return 0x1E; case 'L': case 'l': return 0x38; case 'n': case 'N': return 0x54;
    case 'o': return 0x5C; case 'P': case 'p': return 0x73; case 'q': case 'Q': return 0x67;
    case 'r': case 'R': return 0x50; case 't': case 'T': return 0x78; case 'u': return 0x1C; case 'U': return 0x3E;
    case 'y': case 'Y': return 0x6E; case '-': return 0x40; case '_': return 0x08; case '[': return 0x39;
    case ']': return 0x0F; case '^': return 0x23; case '=': return 0x48;
    default: return 0;   // blank (space and anything unknown)
  }
}
// render text into 4 digits: '.' lights the DP of the previous character; right = right-aligned
inline void dispText(uint8_t* out, const char* s, bool right) {
  uint8_t cells[12]; int n = 0;
  for (int i = 0; s[i] && n < 12; ++i) {
    if (s[i] == '.') { if (n == 0) cells[n++] = 0; cells[n - 1] |= 0x80; }
    else cells[n++] = seg7(s[i]);
  }
  for (int i = 0; i < 4; ++i) out[i] = 0;
  if (right) { int k = n > 4 ? n - 4 : 0, m = n - k, pad = 4 - m; for (int i = 0; i < m; ++i) out[pad + i] = cells[k + i]; }
  else { for (int i = 0; i < 4 && i < n; ++i) out[i] = cells[i]; }
}
// tempo display: one decimal up to 999.9, integer from 1000, "^^^^" above 9999
inline void fmtTempo10(char* b, int64_t t10) {
  b[0] = 0;
  if (t10 < 0) t10 = 0;
  if (t10 >= 10000) {
    int64_t ip = (t10 + 5) / 10;
    if (ip > 9999) { scat(b, "^^^^"); return; }
    fmtUInt(b, (uint32_t)ip); return;
  }
  char t[8]; fmtUInt(t, (uint32_t)(t10 / 10)); scat(b, t); scat(b, ".");
  fmtUInt(t, (uint32_t)(t10 % 10)); scat(b, t);
}

// ------------------------------------------------------------------------------------------------ DSP
inline int64_t gcd64(int64_t a, int64_t b) { while (b) { int64_t t = a % b; a = b; b = t; } return a < 0 ? -a : a; }

// Polyphase windowed-sinc (Kaiser) resampler, 2 channels. Exact polyphase table when both rates are integers and
// the phase count fits; otherwise 1024 (max) phases with linear interpolation between neighbouring phases.
// Positions: output n sits at input position n * fi / fo; output n uses inputs (ip - T/2 + 1) .. (ip + T/2).
struct Resampler {
  float* coef = nullptr; uint32_t coefCap = 0;
  float* hist = nullptr; int tmax = 0;          // 2 channels x 2*tmax (doubled ring)
  int T = 4, P = 1; bool exact = true;
  uint32_t num = 1, den = 1, acc = 0;
  double fpos = 0, step = 1;
  int64_t ip = 0, have = 0; int w = 0;
  double fi = 32000, fo = 32000;

  void attach(float* c, uint32_t cap, float* h, int tm) { coef = c; coefCap = cap; hist = h; tmax = tm; }
  void reset() {
    acc = 0; fpos = 0; ip = 0; have = 0; w = 0;
    if (hist) for (int i = 0; i < 4 * tmax; ++i) hist[i] = 0.f;
  }
  // fp = passband edge, fst = stopband edge (Hz); atten in dB
  void design(double fin, double fout, double fp, double fst, double atten = 90.0) {
    fi = fin; fo = fout;
    double dw = (fst - fp) / fin; if (dw < 1e-4) dw = 1e-4;
    int tn = (int)((atten - 8.0) / (2.285 * 2.0 * PI * dw)) + 1;
    tn = (tn + 3) & ~3; if (tn > tmax) tn = tmax & ~3; if (tn < 4) tn = 4;
    T = tn;
    double wc = (fp + fst) * 0.5 / fin;              // cutoff, cycles per input sample
    double beta = 0.1102 * (atten - 8.7), i0b = besselI0(beta);
    exact = false;
    int64_t a = (int64_t)roundd(fin), b = (int64_t)roundd(fout);
    if (fabsd(fin - (double)a) < 1e-6 && fabsd(fout - (double)b) < 1e-6 && a > 0 && b > 0) {
      int64_t g = gcd64(a, b);
      num = (uint32_t)(a / g); den = (uint32_t)(b / g);
      if ((uint64_t)den * (uint64_t)T <= coefCap) exact = true;
    }
    int rows;
    if (exact) { P = (int)den; rows = P; }
    else { P = (int)(coefCap / (uint32_t)T) - 1; if (P > 1024) P = 1024; if (P < 1) P = 1; rows = P + 1; step = fin / fout; }
    double half = T * 0.5;
    for (int r = 0; r < rows; ++r) {
      double f = (double)r / (double)P;
      float* row = coef + (size_t)r * T; double sum = 0;
      for (int j = 0; j < T; ++j) {
        double t = f + half - 1.0 - j, x = t / half;
        double win = (x * x < 1.0) ? besselI0(beta * sqrtd(1.0 - x * x)) / i0b : 0.0;
        double arg = 2.0 * PI * wc * t;
        double s = fabsd(arg) < 1e-12 ? 1.0 : sind(arg) / arg;
        double h = 2.0 * wc * s * win;
        row[j] = (float)h; sum += h;
      }
      double g = sum != 0 ? 1.0 / sum : 1.0;
      for (int j = 0; j < T; ++j) row[j] = (float)(row[j] * g);
    }
    reset();
  }
  inline void push(float l, float r) {
    float* a = hist; float* b = hist + 2 * tmax;
    a[w] = l; a[w + T] = l; b[w] = r; b[w + T] = r;
    if (++w >= T) w = 0;
    ++have;
  }
  inline bool ready() const { return ip + T / 2 <= have - 1; }
  inline void compute(float& l, float& r) const {
    const float* a = hist + w; const float* b = hist + 2 * tmax + w;
    if (exact) {
      const float* c = coef + (size_t)acc * T; float sl = 0, sr = 0;
      for (int j = 0; j < T; ++j) { sl += a[j] * c[j]; sr += b[j] * c[j]; }
      l = sl; r = sr;
    } else {
      double pf = fpos * P; int p = (int)pf; if (p >= P) p = P - 1; float fr = (float)(pf - p);
      const float* c0 = coef + (size_t)p * T; const float* c1 = c0 + T;
      float l0 = 0, r0 = 0, l1 = 0, r1 = 0;
      for (int j = 0; j < T; ++j) { l0 += a[j] * c0[j]; r0 += b[j] * c0[j]; l1 += a[j] * c1[j]; r1 += b[j] * c1[j]; }
      l = l0 + fr * (l1 - l0); r = r0 + fr * (r1 - r0);
    }
  }
  inline void advance() {
    if (exact) { acc += num; ip += acc / den; acc %= den; }
    else { fpos += step; double fl = floord(fpos); ip += (int64_t)fl; fpos -= fl; }
  }
};

// ------------------------------------------------------------------------------------------------ machine data
enum { LM_ON = 0, LM_OFF, LM_HOLD, LM_ONESHOT };
enum { M_PLAY = 0, M_SAMP, M_EDIT, M_SEQ };
enum { SRC_PANEL = 0, SRC_TRACK = 1, SRC_MIDI = 5, NSRC = 6 };

// edit matrix parameter ids = column * 5 + row
enum {
  P_START = 0, P_STARTF, P_LENGTH, P_LENGTHF, P_BEAT,
  P_LOOPMODE, P_DISCARD, P_LOOPLEN, P_LOOPF, P_STEMPO,
  P_TRANSPOSE, P_TUNE, P_CONSTPITCH, P_BEND, P_NEWTEMPO,
  P_LEVEL, P_VELOCITY, P_RELEASE, P_MONO, P_RESAMPLE,
  P_KEYHIGH, P_KEYLOW, P_PROGNO, P_MIDICH, P_PRIORITY,
  P_MIDITRANS, P_MASTERTUNE, P_PCHCH, P_NOTEASSIGN, P_OUTTHRU,
  P_LOAD, P_SAVE, P_DELETE, P_FORMAT, P_MASTERTEMPO
};

struct BankParams {
  uint8_t loopMode = LM_ON; int8_t transpose = 0; uint8_t tune = 0, constPitch = 0, bend = 2, beat = 4;
  uint8_t level = 99, velocity = 1, release = 5, monoTrig = 0;
  uint8_t keyHigh = 127, keyLow = 0, progNo = 1, midiCh = 1, priority = 1, newTempoSet = 0;
  uint32_t newTempo10 = 1200;
};
struct Bank {
  uint8_t has = 0, stereo = 0, busy = 0;
  uint32_t fs = 32000, off = 0, words = 0, frames = 0;
  uint32_t start = 0, length = 0, loop = 0;
  BankParams p;
  uint32_t ch() const { return stereo ? 2u : 1u; }
  uint32_t end() const { uint32_t e = start + length; return e > frames ? frames : e; }
};
struct Voice {
  uint8_t on = 0, bank = 0, slots = 1, src = 0, rev = 0, held = 0, latched = 0, sustained = 0;
  uint8_t midi = 0, note = 60, ch = 0, state = 0, stutter = 0;
  uint32_t age = 0;
  int64_t pos = 0, inc = 0;          // 32.32 frames
  float gain = 0, env = 1, relMul = 1, fadeStep = 0, velGain = 1;
};
struct SeqEvent { uint32_t t; uint8_t key, down, flags, pad; };

// ================================================================================================ the machine
class Machine {
public:
  // ---------------------------------------------------------------- lifetime
  static size_t memoryNeeded(int simm) {
    size_t n = 0;
    auto add = [&](size_t b) { n = (n + 15) & ~(size_t)15; n += b; };
    add(sizeof(Machine));
    add((size_t)ramWordsFor(simm) * 2);
    add(DISK_BUF_BYTES);
    add((size_t)4 * SEQ_MAX_EVENTS * sizeof(SeqEvent));
    add((size_t)3 * RS_CAP * 4);                       // out, in, aux tables
    add((size_t)3 * 4 * RS_TMAX * 4);                  // their histories
    add((size_t)2 * (DEC_TMAX + 4 * DEC_TMAX) * 4);    // decimators
    add((size_t)MAX_ENTRIES * sizeof(DiskEntry));
    add(8192 + 4096);                                  // staging, midi out
    add(2 * DEC_TMAX * 2 + 64);                        // resample head copy
    return n + 256;
  }

  bool init(Arena& a, int simmMb, double hostRate) {
    simm = simmMb >= 16 ? 16 : (simmMb >= 4 ? 4 : 0);
    ramWords = ramWordsFor(simm);
    ram = a.make<int16_t>(ramWords);
    diskBuf = a.make<uint8_t>(DISK_BUF_BYTES);
    for (int t = 0; t < 4; ++t) trk[t] = a.make<SeqEvent>(SEQ_MAX_EVENTS);
    float* c; float* h;
    c = a.make<float>(RS_CAP); h = a.make<float>(4 * RS_TMAX); outRS.attach(c, RS_CAP, h, RS_TMAX);
    c = a.make<float>(RS_CAP); h = a.make<float>(4 * RS_TMAX); inRS.attach(c, RS_CAP, h, RS_TMAX);
    c = a.make<float>(RS_CAP); h = a.make<float>(4 * RS_TMAX); auxRS.attach(c, RS_CAP, h, RS_TMAX);
    c = a.make<float>(DEC_TMAX); h = a.make<float>(4 * DEC_TMAX); dec2.attach(c, DEC_TMAX, h, DEC_TMAX);
    c = a.make<float>(DEC_TMAX); h = a.make<float>(4 * DEC_TMAX); dec4.attach(c, DEC_TMAX, h, DEC_TMAX);
    ents = a.make<DiskEntry>(MAX_ENTRIES);
    stage = a.make<uint8_t>(8192);
    midiOutBuf = a.make<uint8_t>(4096);
    resHead = a.make<int16_t>(2 * DEC_TMAX + 32);
    if (!ram || !diskBuf || !trk[3] || !ents || !stage || !midiOutBuf || !resHead || !dec4.coef) return false;
    disk.attach(diskBuf, DISK_BUF_BYTES);
    // decimators for 16 / 8 kHz recording and RESAMPLE: the DAC/ADC filter scaled to the new Nyquist
    dec2.design(32000, 16000, 16000 * 0.453125, 8000);
    dec4.design(32000, 8000, 8000 * 0.453125, 4000);
    setHostRate(hostRate);
    power(true);
    return true;
  }

  void setHostRate(double r) {
    r = (r >= 8000) ? (r > 192000 ? 192000 : r) : 8000;
    hostRate = r;
    // DAC: 32 kHz -> host, passband 14.5 kHz, stop 16 kHz (or 0.4531 / 0.5 x host rate when it is lower)
    double fp = 14500, fst = 16000;
    if (r < 32000) { fp = r * 0.453125; fst = r * 0.5; }
    outRS.design(32000, r, fp, fst);
    // ADC: host -> 32 kHz, same band edges
    double ip = 14500, ist = 16000;
    if (r < 32000) { ip = r * 0.453125; ist = r * 0.5; }
    inRS.design(r, 32000, ip, ist);
    hpA = (float)expd(-2.0 * PI * 7.0 / r);
    hpXl = hpXr = hpYl = hpYr = 0;
    volSmoothA = (float)expd(-1.0 / (0.01 * r));
    fifoR = fifoW = 0;
  }

  void power(bool on) {
    killAllVoices();
    powered = on;
    msNow = 0; t32 = 0; subTick = 0;
    for (int k = 0; k < S20K_COUNT; ++k) kheld[k] = 0;
    for (int s = 0; s < NSRC; ++s) for (int k = 0; k < S20K_COUNT; ++k) perfHeld[s][k] = 0;
    if (!on) { renderPanel(); return; }
    // RAM cleared
    used = 0;
    for (int b = 0; b < NBANK; ++b) { bank[b] = Bank(); bank[b].p.progNo = (uint8_t)(b + 1); }
    for (int t = 0; t < 4; ++t) tn[t] = 0;
    resetGlobals();
    mode = M_PLAY; booting = true; snapshotLoaded = false;
    lastPlayed = 0; editBank = 0; curCol = 0; curRow = 0;
    msgUntil = 0; ds = DS_IDLE; job = J_NONE; seqState = SQ_IDLE; seqRecArm = seqRecAdj = seqHoldPlay = false; seqRecPressMs = 0;
    tapN = 0; tapTempo10 = 1200; stutterBank = -1; pmFirst = -1;
    sampState = SS_STANDBY; recBank = -1;
    midiRs = 0; midiNd = 0; inSysex = false; sysLeft = 0; moR = moW = 0;
    loadTestTone();
    renderPanel();
  }

  void resetGlobals() {
    midiTranspose = 0; masterTune = 0; pchCh = 0; noteAssign = 0; baseNote = 36; thru = 0; masterTempo10 = 0;
    program = 1;
    for (int c = 0; c < 16; ++c) { cc7[c] = 127; sustain[c] = 0; bendv[c] = 0; }
    discardSel = 0;
    recFs = 0; recStereo = 0; recTrig = 0;
  }

  void loadTestTone() {
    // ROM test tone in bank 1: 440 Hz sine, 32 kHz mono, 1.0 s, -6 dBFS, loop oFF
    const uint32_t n = 32000;
    if (used + n > ramWords) return;
    Bank& B = bank[0];
    B = Bank(); B.p.progNo = 1;
    B.off = used; B.words = n; B.frames = n; B.fs = 32000; B.stereo = 0;
    for (uint32_t i = 0; i < n; ++i) ram[B.off + i] = (int16_t)roundd(16384.0 * sind(2.0 * PI * 440.0 * i / 32000.0));
    used += n;
    B.start = 0; B.length = n; B.loop = n; B.p.loopMode = LM_OFF; B.has = 1;
  }

  // ---------------------------------------------------------------- realtime
  void process(const float* inL, const float* inR, float* outL, float* outR, int frames) {
    for (int i = 0; i < frames; ++i) {
      if (!powered) { if (outL) outL[i] = 0; if (outR) outR[i] = 0; continue; }
      if (inActive) {
        float l = inL ? inL[i] : 0.f, r = inR ? inR[i] : 0.f;
        inRS.push(l, r);
        while (inRS.ready()) {
          float a, b; inRS.compute(a, b); inRS.advance();
          fifoL[fifoW & 255] = a; fifoRr[fifoW & 255] = b; ++fifoW;
          if (fifoW - fifoR > 200) fifoR = fifoW - 200;
        }
      }
      while (!outRS.ready()) { float a, b; tick32(a, b); outRS.push(a, b); }
      float yl, yr; outRS.compute(yl, yr); outRS.advance();
      // output coupling high-pass (~7 Hz) and MAIN VOLUME
      float hl = yl - hpXl + hpA * hpYl; hpXl = yl; hpYl = hl;
      float hr = yr - hpXr + hpA * hpYr; hpXr = yr; hpYr = hr;
      volCur = volTarget + volSmoothA * (volCur - volTarget);
      if (outL) outL[i] = hl * volCur;
      if (outR) outR[i] = hr * volCur;
    }
  }

  void knob(int k, float v) {
    v = (v >= 0) ? (v > 1 ? 1 : v) : 0;
    if (k == S20_KNOB_MAIN_VOLUME) { mainKnob = v; volTarget = v <= 0 ? 0.f : (float)db2lin(-60.0 * (1.0 - v)); }
    else if (k == S20_KNOB_REC_LEVEL) { recKnob = v; recGain = v <= 0 ? 0.f : (float)db2lin(-60.0 + 72.0 * v); }
  }

  // one 32 kHz sample: input side (sampling), mixer, and every 32nd tick the 1 ms housekeeping
  void tick32(float& oL, float& oR) {
    ++t32;
    float il = 0, ir = 0;
    if (inActive) {
      if (fifoR != fifoW) { il = fifoL[fifoR & 255]; ir = fifoRr[fifoR & 255]; ++fifoR; }
      inputSample(il, ir);
    }
    float mL = 0, mR = 0;
    mixVoices(mL, mR);
    mL = mL > 32767.f ? 32767.f : (mL < -32768.f ? -32768.f : mL);
    mR = mR > 32767.f ? 32767.f : (mR < -32768.f ? -32768.f : mR);
    oL = mL * (1.f / 32768.f); oR = mR * (1.f / 32768.f);
    if (++subTick >= 32) { subTick = 0; msTick(); }
  }

  // ---------------------------------------------------------------- voices
  int freeSlots() const { int s = 0; for (int i = 0; i < NVOICE; ++i) if (voice[i].on) s += voice[i].slots; return NSLOTS - s; }
  void killVoice(Voice& v) { v.on = 0; if (v.stutter) v.stutter = 0; }
  void killAllVoices() { for (int i = 0; i < NVOICE; ++i) voice[i].on = 0; }
  void killBankVoices(int b) { for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].bank == b) voice[i].on = 0; }
  void fadeVoice(Voice& v, int samples) { if (!v.on) return; if (v.state == 2 && v.fadeStep * samples >= 1.f) return; v.state = 2; v.fadeStep = 1.f / (float)samples; }

  void stealOne() {
    // oldest voice among banks with PRIORITY 0, then 1, then HiGH (voices already fading out go first)
    int best = -1; int bestPr = 99; uint32_t bestAge = 0xffffffffu;
    for (int i = 0; i < NVOICE; ++i) {
      const Voice& v = voice[i]; if (!v.on) continue;
      int pr = v.state == 2 ? -1 : bank[v.bank].p.priority;
      if (pr < bestPr || (pr == bestPr && v.age < bestAge)) { best = i; bestPr = pr; bestAge = v.age; }
    }
    if (best >= 0) killVoice(voice[best]);
  }

  double sampleTempo(const Bank& B) const {
    if (!B.has || B.loop == 0) return 0;
    double beat = B.p.beat == 0 ? 0.5 : (double)B.p.beat;
    return 60.0 * beat * (double)B.fs / (double)B.loop;
  }
  double tempoRatio(const Bank& B) const {
    double st = sampleTempo(B), mt = 1.0 + masterTempo10 / 1000.0;
    if (st <= 0) return mt;
    double nt = B.p.newTempoSet ? B.p.newTempo10 / 10.0 : st;
    return nt * mt / st;
  }
  void updateVoice(Voice& v) {
    const Bank& B = bank[v.bank];
    double semis = B.p.transpose + B.p.tune / 100.0;
    int ch = v.midi ? v.ch : (B.p.midiCh ? B.p.midiCh - 1 : 0);
    if (v.midi) {
      if (!B.p.constPitch) semis += (double)v.note - 60.0 + midiTranspose + masterTune / 100.0;
      semis += bendv[ch] * B.p.bend;
    }
    double ratio = (double)B.fs / 32000.0 * exp2d(semis / 12.0) * tempoRatio(B);
    if (ratio > 64) ratio = 64;
    v.inc = (int64_t)(ratio * 4294967296.0);
    double lv = B.p.level / 99.0, cv = cc7[ch] / 127.0;
    v.gain = (float)(lv * lv * cv * cv) * v.velGain;
  }

  // start a bank voice. Returns the voice index or -1.
  int startVoice(int b, int src, bool midi, int ch, int note, int vel, bool rev, bool latched) {
    Bank& B = bank[b];
    if (!B.has || B.busy || B.length == 0) return -1;
    if (B.p.monoTrig) {
      for (int i = 0; i < NVOICE; ++i) {
        Voice& v = voice[i];
        if (v.on && v.state != 2 && (v.bank == b || bank[v.bank].p.monoTrig)) fadeVoice(v, 64);
      }
    }
    int need = B.stereo ? 2 : 1;
    int guard = 0;
    while (freeSlots() < need && guard++ < 16) stealOne();
    int idx = -1;
    for (int i = 0; i < NVOICE; ++i) if (!voice[i].on) { idx = i; break; }
    if (idx < 0) return -1;
    Voice& v = voice[idx];
    v = Voice();
    v.on = 1; v.bank = (uint8_t)b; v.slots = (uint8_t)need; v.src = (uint8_t)src; v.age = ++ageCounter;
    v.midi = midi ? 1 : 0; v.ch = (uint8_t)ch; v.note = (uint8_t)note; v.held = 1;
    v.latched = latched || B.p.loopMode == LM_HOLD;
    v.velGain = (midi && B.p.velocity) ? (float)powd(vel / 127.0, 1.5) : 1.f;
    v.rev = rev ? 1 : 0;
    uint32_t end = B.end();
    v.pos = rev ? ((int64_t)(end > 0 ? end - 1 : 0) << 32) : ((int64_t)B.start << 32);
    v.state = 0; v.env = 1.f;
    updateVoice(v);
    if (src == SRC_PANEL) lastPlayed = b;
    return idx;
  }

  void releaseVoice(Voice& v) {
    if (!v.on || v.state != 0) return;
    const Bank& B = bank[v.bank];
    int R = B.p.release;
    if (R >= 100) return;                         // sustains until STOP / ALL STOP / its end
    if (R == 0) { fadeVoice(v, 64); return; }     // instant (2 ms)
    double T = 0.01 * powd(1.0715, R);
    v.relMul = (float)exp2d(-3.0 * 3.32192809488736235 / (T * 32000.0));
    v.state = 1;
  }
  void stopVoice(Voice& v) {      // STOP + bank: release envelope; RELEASE 100 / 0 -> short fades
    if (!v.on) return;
    v.latched = 0; v.held = 0;
    const Bank& B = bank[v.bank];
    if (B.p.release >= 100) fadeVoice(v, 160);
    else if (v.state == 0) releaseVoice(v);
  }
  void keyRelease(Voice& v) {      // bank key up / note off
    v.held = 0;
    if (v.latched) return;
    int lm = bank[v.bank].p.loopMode;
    if (lm == LM_ON || lm == LM_OFF) releaseVoice(v);
  }
  void allStop() {
    for (int i = 0; i < NVOICE; ++i) if (voice[i].on) { voice[i].latched = 0; fadeVoice(voice[i], 160); }
    stutterBank = -1;
  }

  void mixVoices(float& mL, float& mR) {
    for (int i = 0; i < NVOICE; ++i) {
      Voice& v = voice[i]; if (!v.on) continue;
      const Bank& B = bank[v.bank];
      if (!B.has || B.busy) { v.on = 0; continue; }
      int64_t start = B.start, end = B.end();
      if (end <= start) { v.on = 0; continue; }
      int64_t loop = B.loop; if (loop > end) loop = end; if (loop < 1) loop = 1;
      int64_t ls = end - loop;
      int lm = B.p.loopMode;
      bool loops = (lm == LM_ON || lm == LM_HOLD);
      int64_t ip = v.pos >> 32;
      if (!v.rev) {
        if (ip >= end) {
          if (loops) { int64_t k = (ip - end) / loop + 1; v.pos -= (k * loop) << 32; ip = v.pos >> 32; }
          else { v.on = 0; continue; }
        }
        if (ip < 0) { v.pos = 0; ip = 0; }
      } else {
        if (ip >= end) { v.pos = (end - 1) << 32; ip = end - 1; }
        if (ip < 0) { v.on = 0; continue; }
      }
      int64_t i1 = ip + 1;
      if (i1 >= end) i1 = loops ? ls : ip;
      if (i1 >= (int64_t)B.frames) i1 = ip;
      float fr = (float)(uint32_t)(v.pos & 0xffffffff) * 2.3283064365386963e-10f;
      const int16_t* d = ram + B.off;
      float sl, sr;
      if (B.stereo) {
        float l0 = d[ip * 2], l1 = d[i1 * 2], r0 = d[ip * 2 + 1], r1 = d[i1 * 2 + 1];
        sl = l0 + (l1 - l0) * fr; sr = r0 + (r1 - r0) * fr;
      } else {
        float s0 = d[ip], s1 = d[i1];
        sl = sr = s0 + (s1 - s0) * fr;
      }
      // envelope
      if (v.state == 1) { v.env *= v.relMul; if (v.env < 1e-4f) { v.on = 0; continue; } }
      else if (v.state == 2) { v.env -= v.fadeStep; if (v.env <= 0.f) { v.on = 0; continue; } }
      float g = v.gain * v.env;
      mL += sl * g; mR += sr * g;
      // step
      if (!v.rev) v.pos += v.inc;
      else {
        int64_t np = v.pos - v.inc, LS = ls << 32;
        if (loops && v.pos >= LS && np < LS) np += loop << 32;
        else if (np < 0 || (np < (start << 32) && !(loops && np >= LS))) { v.on = 0; continue; }
        v.pos = np;
      }
    }
  }

  // ---------------------------------------------------------------- performance layer (bank keys, HOLD, STOP, ...)
  // src = panel, sequencer track 1..4 (their own key states, so combinations replay exactly)
  void perfKey(int src, int k, bool down) {
    uint8_t* held = perfHeld[src];
    if (k < 16) {
      int b = k;
      if (down) {
        held[b] = 1;
        if (held[S20K_STOP]) { for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].bank == b) stopVoice(voice[i]); return; }
        if (held[S20K_HOLD]) {
          // HOLD/LOOP then bank: switching -- every other latched loop stops, this one starts latched
          for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].latched) stopVoice(voice[i]);
          int lm = bank[b].p.loopMode;
          startVoice(b, src, false, 0, 60, 127, held[S20K_REVERSE] != 0, lm == LM_ON || lm == LM_HOLD);
          return;
        }
        startVoice(b, src, false, 0, 60, 127, held[S20K_REVERSE] != 0, false);
      } else {
        held[b] = 0;
        for (int i = 0; i < NVOICE; ++i) {
          Voice& v = voice[i];
          if (v.on && !v.midi && v.src == src && v.bank == b && v.held && !v.stutter) keyRelease(v);
        }
      }
      return;
    }
    switch (k) {
      case S20K_HOLD:
        held[k] = down;
        if (down) {   // bank then HOLD/LOOP: latch the held banks' loops (loop modes on / HoLd only)
          for (int i = 0; i < NVOICE; ++i) {
            Voice& v = voice[i];
            if (!v.on || v.midi || v.src != src || !v.held || !held[v.bank]) continue;
            int lm = bank[v.bank].p.loopMode;
            if (lm == LM_ON || lm == LM_HOLD) v.latched = 1;
          }
        }
        break;
      case S20K_REVERSE:
        held[k] = down;
        for (int i = 0; i < NVOICE; ++i) {
          Voice& v = voice[i];
          if (v.on && !v.midi && v.src == src && v.held && held[v.bank]) v.rev = down ? 1 : 0;
        }
        break;
      case S20K_STOP: held[k] = down; break;
      case S20K_ALLSTOP: held[k] = down; if (down) allStop(); break;
      default: break;
    }
  }
  void releaseSource(int src) {   // all keys of a source up (end of sequence playback)
    for (int k = 0; k < S20K_COUNT; ++k) if (perfHeld[src][k]) perfKey(src, k, false);
  }

  // ---------------------------------------------------------------- 1 ms housekeeping
  void msTick() {
    ++msNow;
    if (booting && msNow >= 2700) { booting = false; bootDone(); }
    if (pmFirst >= 0 && kheld[pmFirst] && msNow >= pmNext) {
      adjust(pmDir, pmFast ? 10 : 1);
      pmNext = msNow + ((msNow - pmPress) >= 2000 ? 25 : 83);
    }
    for (int i = 0; i < NVOICE; ++i) if (voice[i].on) updateVoice(voice[i]);
    if (inActive) meterTick();
    if (stutterBank >= 0) {
      if (!kheld[S20K_TAP] || !kheld[stutterBank]) stutterEnd();
      else if (t32 >= stutterNext) stutterFire();
    }
    seqTick();
    jobTick();
    if ((msNow & 7) == 0) renderPanel();
  }

  // ---------------------------------------------------------------- keys
  void key(int k, bool down) {           // a physical panel key (host)
    if (k < 0 || k >= S20K_COUNT) return;
    if (powered && !booting && noteAssign && !thru) {
      int off = keyToOffset(k);
      if (off >= 0 && baseNote + off <= 127) {
        if (down) { midiPut(0x90); midiPut((uint8_t)(baseNote + off)); midiPut(127); }
        else { midiPut(0x80); midiPut((uint8_t)(baseNote + off)); midiPut(0); }
      }
    }
    keyInternal(k, down);
  }
  static int keyToOffset(int k) {
    if (k < 16) return k;
    switch (k) { case S20K_HOLD: return 18; case S20K_STOP: return 19; case S20K_ALLSTOP: return 20;
      case S20K_REVERSE: return 21; case S20K_SEQ: return 22; case S20K_TAP: return 23; default: return -1; }
  }
  static int offsetToKey(int o) {
    if (o >= 0 && o < 16) return o;
    switch (o) { case 18: return S20K_HOLD; case 19: return S20K_STOP; case 20: return S20K_ALLSTOP;
      case 21: return S20K_REVERSE; case 22: return S20K_SEQ; case 23: return S20K_TAP; default: return -1; }
  }

  void keyInternal(int k, bool down) {
    if (k < 0 || k >= S20K_COUNT) return;
    if ((kheld[k] != 0) == down) return;
    kheld[k] = down ? 1 : 0;
    if (!powered || booting) return;
    if (job == J_RESAMPLE) return;                 // busy
    if (mode != M_EDIT && job != J_NONE && ds == DS_RUN) return;   // autoload in progress
    if (k == S20K_MINUS || k == S20K_PLUS) { pmKey(k, down); renderPanel(); return; }
    if (k == S20K_TAP && down && mode != M_SAMP) tapPress();
    switch (mode) {
      case M_PLAY: playKey(k, down); break;
      case M_SAMP: sampKey(k, down); break;
      case M_EDIT: editKey(k, down); break;
      case M_SEQ: seqKey(k, down); break;
    }
    renderPanel();
  }

  void pmKey(int k, bool down) {
    int other = k == S20K_MINUS ? S20K_PLUS : S20K_MINUS;
    if (down) {
      if (kheld[other] && pmFirst == other) { pmFast = true; adjust(pmDir, 10); }
      else { pmFirst = k; pmDir = k == S20K_PLUS ? 1 : -1; pmPress = msNow; pmNext = msNow + 400; pmFast = false; adjust(pmDir, 1); }
    } else {
      if (k == pmFirst) {
        if (kheld[other]) { pmFirst = other; pmDir = -pmDir; pmFast = false; pmPress = msNow; pmNext = msNow + 400; }
        else pmFirst = -1;
      } else pmFast = false;
    }
  }

  void adjust(int dir, int mult) {
    if (!powered || booting) return;
    bool coarse = kheld[S20K_COARSE] != 0;
    if (stutterBank >= 0 && kheld[S20K_TAP]) {
      int64_t t = (int64_t)tapTempo10 + (int64_t)dir * mult * (coarse ? 100 : 1);
      tapTempo10 = (uint32_t)clampv<int64_t>(t, 10, 99990);
      showTempoMsg(tapTempo10);
      return;
    }
    switch (mode) {
      case M_SAMP: sampAdjust(dir, mult); break;
      case M_EDIT: if (ds != DS_IDLE) diskAdjust(dir); else paramAdjust(dir, mult, coarse); break;
      case M_SEQ: seqAdjust(dir); break;
      default: break;
    }
    renderPanel();
  }

  // ---------------------------------------------------------------- play mode
  void playKey(int k, bool down) {
    if (k < 16) {
      if (down) {
        if (kheld[S20K_ERASE]) { eraseBank(k); return; }
        if (kheld[S20K_TAP]) { startStutter(k); return; }
        perfKey(SRC_PANEL, k, true);
      } else perfKey(SRC_PANEL, k, false);
      return;
    }
    switch (k) {
      case S20K_HOLD: case S20K_STOP: case S20K_ALLSTOP: case S20K_REVERSE: perfKey(SRC_PANEL, k, down); break;
      case S20K_REC: if (down) enterSampling(); break;
      case S20K_EDIT: if (down) enterEdit(); break;
      case S20K_SEQ: if (down) enterSeq(); break;
      default: break;
    }
  }
  void enterPlay() { mode = M_PLAY; inActive = false; }
  void enterEdit() {
    if (mode == M_SEQ) leaveSeq();
    mode = M_EDIT; inActive = false;
    editBank = lastPlayed; curCol = 0; curRow = 0; ds = DS_IDLE;
  }
  void enterSeq() {
    mode = M_SEQ; inActive = false; seqState = SQ_IDLE; punchOn = false;
  }
  void leaveSeq() {
    if (seqState == SQ_REC) stopSeqRec();
    else if (seqState == SQ_PLAY) stopSeqPlay();
    seqState = SQ_IDLE; punchOn = false;
  }

  void eraseBank(int b) {
    if (recBank == b) return;
    killBankVoices(b);
    freeBankMem(b);
    bank[b] = Bank(); bank[b].p.progNo = (uint8_t)(b + 1);
  }
  // remove a bank's words from RAM, packing everything above it down (free space stays one block at the top)
  void freeBankMem(int b) {
    Bank& B = bank[b];
    uint32_t w = B.words;
    if (w) {
      uint32_t from = B.off + w;
      if (from < used) mcopy(ram + B.off, ram + from, (size_t)(used - from) * 2);
      for (int i = 0; i < NBANK; ++i) if (i != b && bank[i].words && bank[i].off > B.off) bank[i].off -= w;
      used -= w;
    }
    B.words = 0; B.frames = 0; B.off = 0; B.has = 0;
  }
  // shrink a bank's allocation to newWords (data already compacted at its start)
  void shrinkBank(int b, uint32_t newWords) {
    Bank& B = bank[b];
    if (newWords >= B.words) return;
    uint32_t gap = B.words - newWords, from = B.off + B.words;
    if (from < used) mcopy(ram + B.off + newWords, ram + from, (size_t)(used - from) * 2);
    for (int i = 0; i < NBANK; ++i) if (i != b && bank[i].words && bank[i].off > B.off) bank[i].off -= gap;
    used -= gap; B.words = newWords;
  }
  uint32_t freeWords() const { return ramWords - used; }

  // ---------------------------------------------------------------- tap / stutter
  void tapPress() {
    uint32_t now = msNow;
    if (tapN > 0 && now - tapT[tapN - 1] > 2000) tapN = 0;
    if (tapN == 5) { for (int i = 0; i < 4; ++i) tapT[i] = tapT[i + 1]; tapN = 4; }
    tapT[tapN++] = now;
    if (tapN < 2) return;
    double mean = (double)(tapT[tapN - 1] - tapT[0]) / (tapN - 1);
    if (mean <= 0) return;
    int64_t t10 = (int64_t)roundd(600000.0 / mean);
    tapTempo10 = (uint32_t)clampv<int64_t>(t10, 1, 9999999);
    showTempoMsg(tapTempo10);
    if (mode == M_EDIT && ds == DS_IDLE && curParam() == P_NEWTEMPO && bank[editBank].has) {
      bank[editBank].p.newTempo10 = (uint32_t)clampv<int64_t>(t10, 10, 99990);
      bank[editBank].p.newTempoSet = 1;
    }
  }
  void showTempoMsg(uint32_t t10) { char b[16]; fmtTempo10(b, t10); setMsg(b, 1500, false, true); }
  void startStutter(int b) {
    if (!bank[b].has) return;
    if (stutterBank >= 0) stutterEnd();
    stutterBank = b; stutterNext = t32;
    stutterFire();
  }
  void stutterFire() {
    for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].stutter) voice[i].on = 0;
    int idx = startVoice(stutterBank, SRC_PANEL, false, 0, 60, 127, false, false);
    if (idx >= 0) voice[idx].stutter = 1;
    uint32_t t10 = tapTempo10 < 10 ? 10 : tapTempo10;
    uint64_t period = (uint64_t)19200000 / t10; if (period < 32) period = 32;
    stutterNext += period;
    if (stutterNext <= t32) stutterNext = t32 + period;
  }
  void stutterEnd() {
    for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].stutter) { voice[i].stutter = 0; keyRelease(voice[i]); }
    stutterBank = -1;
  }

  // ---------------------------------------------------------------- sampling mode (SPEC 5)
  uint32_t recFsHz() const { return recFs == 0 ? 32000u : (recFs == 1 ? 16000u : 8000u); }
  uint32_t recWpf() const { return recStereo ? 2u : 1u; }
  void enterSampling() {
    mode = M_SAMP; sampState = SS_STANDBY; recBank = -1; pendBank = -1;
    recEntryPress = true; recPressState = SS_STANDBY; recPressMs = msNow; recFsChanged = false;
    inActive = true; inRS.reset(); fifoR = fifoW = 0;
    meterDb = -100; holdDb = -100; holdUntil = 0; meterPeak = 0; lastAboveMs = 0; lastAboveValid = false;
    if (stutterBank >= 0) stutterEnd();
  }
  void leaveSampling() { if (sampState == SS_REC) stopRecording(false); enterPlay(); }

  void sampKey(int k, bool down) {
    if (k == S20K_REC) {
      if (down) {
        recPressMs = msNow; recFsChanged = false; recPressState = sampState;
        if (sampState == SS_WAIT || sampState == SS_ARMED) startRecording();
      } else {
        if (recPressState == SS_STANDBY && sampState == SS_STANDBY && !recEntryPress && !recFsChanged &&
            msNow - recPressMs < 400) leaveSampling();
        recEntryPress = false;
      }
      return;
    }
    if (k < 16) {
      if (down) {
        if (sampState != SS_STANDBY) return;
        if (kheld[S20K_HOLD]) { if (bank[k].has) perfKey(SRC_PANEL, k, true); return; }
        sampBank(k);
      } else perfKey(SRC_PANEL, k, false);
      return;
    }
    switch (k) {
      case S20K_STOP:
        if (!down) { perfKey(SRC_PANEL, k, false); break; }
        if (sampState == SS_REC) stopRecording(false);
        else if (sampState == SS_WAIT || sampState == SS_ARMED) { sampState = SS_STANDBY; pendBank = -1; }
        else perfKey(SRC_PANEL, k, true);
        break;
      case S20K_HOLD:
        if (down && sampState == SS_REC) { stopRecording(true); break; }
        perfKey(SRC_PANEL, k, down);
        break;
      case S20K_ALLSTOP: case S20K_REVERSE: perfKey(SRC_PANEL, k, down); break;
      case S20K_UP: case S20K_DOWN: case S20K_LEFT: case S20K_RIGHT:
        if (down && (sampState == SS_WAIT || sampState == SS_ARMED)) { sampState = SS_STANDBY; pendBank = -1; }
        break;
      case S20K_COARSE:
        if (down && sampState != SS_REC) recStereo = !recStereo;
        break;
      default: break;
    }
  }
  void sampAdjust(int dir, int mult) {
    if (sampState == SS_REC) return;
    if (kheld[S20K_REC]) { recFs = (uint8_t)clampv(recFs - dir, 0, 2); recFsChanged = true; return; }
    recTrig = (uint8_t)clampv<int>(recTrig + dir * mult, 0, 100);
  }
  void sampBank(int b) {
    uint32_t wpf = recWpf();
    bool roomy = freeWords() >= wpf || (bank[b].has && freeWords() + bank[b].words >= wpf);
    if (recTrig == 100) {
      if (bank[b].has) { setMsg("uSEd", 1000, false, false); return; }
      if (!roomy) { setMsg("FuLL", 1500, true, false); return; }
      pendBank = b; sampState = SS_ARMED; return;
    }
    if (!roomy) { setMsg("FuLL", 1500, true, false); return; }
    pendBank = b;
    if (recTrig == 0) startRecording();
    else sampState = SS_WAIT;
  }
  void startRecording() {
    int b = pendBank; if (b < 0) return;
    if (bank[b].has || bank[b].words) eraseBank(b);
    if (freeWords() < recWpf()) { setMsg("FuLL", 1500, true, false); sampState = SS_STANDBY; pendBank = -1; return; }
    Bank& B = bank[b];
    B = Bank(); B.p.progNo = (uint8_t)(b + 1);
    B.has = 1; B.busy = 1; B.off = used; B.words = 0; B.frames = 0; B.fs = recFsHz(); B.stereo = recStereo;
    recBank = b; pendBank = -1; sampState = SS_REC;
    dec2.reset(); dec4.reset();
  }
  void stopRecording(bool hold) {
    int b = recBank; if (b < 0) { sampState = SS_STANDBY; return; }
    Bank& B = bank[b];
    B.busy = 0;
    recBank = -1; sampState = SS_STANDBY;
    if (B.frames == 0) { freeBankMem(b); B = Bank(); B.p.progNo = (uint8_t)(b + 1); return; }
    B.start = 0; B.length = B.frames; B.loop = B.frames; B.p.loopMode = LM_ON;
    if (hold) {
      for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].latched) stopVoice(voice[i]);
      int idx = startVoice(b, SRC_PANEL, false, 0, 60, 127, false, true);
      if (idx >= 0) voice[idx].held = 0;
    }
  }
  inline int quant16(float x) {
    int v = (int)x; if ((float)v > x) --v;        // truncation (floor), no dither
    return v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
  }
  void inputSample(float il, float ir) {
    int vl = quant16(il * 32768.f * recGain), vr = quant16(ir * 32768.f * recGain);
    int a = vl < 0 ? -vl : vl;
    if (recStereo) { int ar = vr < 0 ? -vr : vr; if (ar > a) a = ar; }
    if (a > meterPeak) meterPeak = a;
    if ((float)a >= trigThresh()) { lastAboveMs = msNow; lastAboveValid = true; }
    if (sampState == SS_WAIT && recTrig > 0 && recTrig < 100 && (float)a >= trigThresh()) startRecording();
    if (sampState == SS_REC) recordSample(vl, vr);
  }
  float trigThresh() const { return (float)(32768.0 * db2lin(-60.0 + 0.6 * recTrig)); }
  void recordSample(int vl, int vr) {
    if (recFs == 0) { writeFrame(vl, vr); return; }
    Resampler& d = recFs == 1 ? dec2 : dec4;
    d.push((float)vl, (float)vr);
    while (d.ready()) { float a, b; d.compute(a, b); d.advance(); if (sampState == SS_REC) writeFrame(quant16(a), quant16(b)); }
  }
  void writeFrame(int l, int r) {
    Bank& B = bank[recBank];
    uint32_t wpf = B.stereo ? 2u : 1u;
    if (used + wpf > ramWords) { stopRecording(false); return; }    // memory full: recording stops there
    ram[used++] = (int16_t)l; if (B.stereo) ram[used++] = (int16_t)r;
    B.words += wpf; B.frames++;
  }
  void meterTick() {
    double pk = meterPeak > 0 ? lin2db(meterPeak / 32768.0) : -100.0;
    meterPeak = 0;
    meterDb -= 0.067; if (pk > meterDb) meterDb = pk;
    if (pk >= holdDb) { holdDb = pk; holdUntil = msNow + 1500; }
    else if (msNow >= holdUntil) holdDb = meterDb;
  }
  uint32_t meterLeds() const {
    static const double thr[5] = {-0.5, -6, -12, -18, -30};
    uint32_t l = 0;
    for (int r = 0; r < 5; ++r) if (meterDb >= thr[r]) l |= 1u << (S20L_ROW1 + r);
    for (int r = 0; r < 5; ++r) if (holdDb >= thr[r]) { l |= 1u << (S20L_ROW1 + r); break; }
    return l;
  }

  // ---------------------------------------------------------------- edit mode (SPEC 6)
  int curParam() const { return curCol * 5 + curRow; }
  static bool paramNeedsSample(int p) {
    return p == P_START || p == P_STARTF || p == P_LENGTH || p == P_LENGTHF || p == P_BEAT || p == P_LOOPLEN ||
           p == P_LOOPF || p == P_STEMPO || p == P_NEWTEMPO || p == P_RESAMPLE;
  }
  void editKey(int k, bool down) {
    if (ds != DS_IDLE && down && diskFlowKey(k)) return;
    int p = curParam();
    if (k < 16) {
      if (down) {
        if (kheld[S20K_REC] && p == P_DISCARD) { execDiscard(k); return; }
        if (kheld[S20K_ERASE]) { eraseBank(k); return; }
        if (kheld[S20K_TAP]) { editBank = k; startStutter(k); return; }
        editBank = k;
        perfKey(SRC_PANEL, k, true);
      } else perfKey(SRC_PANEL, k, false);
      return;
    }
    switch (k) {
      case S20K_UP: if (down) curRow = (curRow + 4) % 5; break;
      case S20K_DOWN: if (down) curRow = (curRow + 1) % 5; break;
      case S20K_LEFT: if (down) curCol = (curCol + 6) % 7; break;
      case S20K_RIGHT: if (down) curCol = (curCol + 1) % 7; break;
      case S20K_EDIT: if (down) enterPlay(); break;
      case S20K_SEQ: if (down) enterSeq(); break;
      case S20K_REC:
        if (!down) break;
        if (p == P_RESAMPLE) startResample(editBank);
        else if (curCol == 6 && curRow < 4) diskRec();
        break;
      case S20K_HOLD: case S20K_STOP: case S20K_ALLSTOP: case S20K_REVERSE: perfKey(SRC_PANEL, k, down); break;
      default: break;
    }
  }

  void replayAt(int b, int64_t frame) {
    for (int i = 0; i < NVOICE; ++i) if (voice[i].on && voice[i].bank == b && voice[i].src == SRC_PANEL && !voice[i].midi) voice[i].on = 0;
    int idx = startVoice(b, SRC_PANEL, false, 0, 60, 127, false, false);
    if (idx >= 0) voice[idx].pos = frame << 32;
  }
  void setStart(Bank& B, int64_t v) {
    v = clampv<int64_t>(v, 0, (int64_t)B.frames - 1);
    B.start = (uint32_t)v;
    if ((uint64_t)B.start + B.length > B.frames) B.length = B.frames - B.start;
    if (B.length < 1) B.length = 1;
    if (B.loop > B.end()) B.loop = B.end();
    if (B.loop < 1) B.loop = 1;
  }
  void setLength(Bank& B, int64_t v) {
    B.length = (uint32_t)clampv<int64_t>(v, 1, (int64_t)B.frames - B.start);
    if (B.loop > B.end()) B.loop = B.end();
  }
  void setLoop(Bank& B, int64_t v) { B.loop = (uint32_t)clampv<int64_t>(v, 1, (int64_t)B.end()); }

  void paramAdjust(int dir, int mult, bool coarse) {
    int p = curParam();
    Bank& B = bank[editBank];
    if (paramNeedsSample(p) && !B.has) return;
    int64_t units = (int64_t)dir * mult * (coarse ? 100 : 1);
    bool keyHeld = kheld[editBank] != 0;
    switch (p) {
      case P_START: setStart(B, (int64_t)B.start + units * 10000); if (keyHeld) replayAt(editBank, B.start); break;
      case P_STARTF: setStart(B, (int64_t)B.start + units); if (keyHeld) replayAt(editBank, B.start); break;
      case P_LENGTH: case P_LENGTHF: case P_LOOPLEN: case P_LOOPF: case P_STEMPO: {
        if (p == P_LENGTH) setLength(B, (int64_t)B.length + units * 10000);
        else if (p == P_LENGTHF) setLength(B, (int64_t)B.length + units);
        else if (p == P_LOOPLEN) setLoop(B, (int64_t)B.loop + units * 10000);
        else if (p == P_LOOPF) setLoop(B, (int64_t)B.loop + units);
        else {
          int64_t t10 = (int64_t)roundd(sampleTempo(B) * 10.0) + units; if (t10 < 1) t10 = 1;
          double beat = B.p.beat == 0 ? 0.5 : (double)B.p.beat;
          int64_t nl = (int64_t)roundd(600.0 * beat * B.fs / (double)t10);
          nl = clampv<int64_t>(nl, 1, B.end());
          if ((uint32_t)nl == B.loop) nl = clampv<int64_t>((int64_t)B.loop - dir, 1, B.end());
          B.loop = (uint32_t)nl;
        }
        if (keyHeld) { int64_t e = B.end(), f = e - (int64_t)(B.fs / 2); if (f < (int64_t)B.start) f = B.start; replayAt(editBank, f); }
        break;
      }
      case P_BEAT: B.p.beat = (uint8_t)clampv<int64_t>((int64_t)B.p.beat + units, 0, 64); break;
      case P_LOOPMODE: B.p.loopMode = (uint8_t)clampv(B.p.loopMode + dir, 0, 3); break;
      case P_DISCARD: discardSel = (uint8_t)clampv(discardSel + dir, 0, 3); break;
      case P_TRANSPOSE: B.p.transpose = (int8_t)clampv<int64_t>(B.p.transpose + units, -50, 50); break;
      case P_TUNE: {
        int64_t tot = clampv<int64_t>((int64_t)B.p.transpose * 100 + B.p.tune + units, -5000, 5099);
        int64_t tr = tot >= 0 ? tot / 100 : -((-tot + 99) / 100);
        B.p.transpose = (int8_t)tr; B.p.tune = (uint8_t)(tot - tr * 100); break;
      }
      case P_CONSTPITCH: B.p.constPitch = dir > 0; break;
      case P_BEND: B.p.bend = (uint8_t)clampv<int64_t>(B.p.bend + units, 0, 24); break;
      case P_NEWTEMPO: {
        int64_t cur = B.p.newTempoSet ? (int64_t)B.p.newTempo10 : (int64_t)roundd(sampleTempo(B) * 10.0);
        int64_t st = cur >= 10000 ? 10 : 1;
        B.p.newTempo10 = (uint32_t)clampv<int64_t>(cur + units * st, 10, 99990); B.p.newTempoSet = 1; break;
      }
      case P_LEVEL: B.p.level = (uint8_t)clampv<int64_t>(B.p.level + units, 0, 99); break;
      case P_VELOCITY: B.p.velocity = dir > 0; break;
      case P_RELEASE: B.p.release = (uint8_t)clampv<int64_t>(B.p.release + units, 0, 100); break;
      case P_MONO: B.p.monoTrig = dir > 0; break;
      case P_RESAMPLE: break;
      case P_KEYHIGH: B.p.keyHigh = (uint8_t)clampv<int64_t>(B.p.keyHigh + units, 0, 127); break;
      case P_KEYLOW: B.p.keyLow = (uint8_t)clampv<int64_t>(B.p.keyLow + units, 0, 127); break;
      case P_PROGNO: B.p.progNo = (uint8_t)clampv<int64_t>(B.p.progNo + units, 1, 128); break;
      case P_MIDICH: B.p.midiCh = (uint8_t)clampv<int64_t>(B.p.midiCh + units, 0, 16); break;
      case P_PRIORITY: B.p.priority = (uint8_t)clampv(B.p.priority + dir, 0, 2); break;
      case P_MIDITRANS: midiTranspose = (int8_t)clampv<int64_t>(midiTranspose + units, -24, 24); break;
      case P_MASTERTUNE: {
        int64_t tot = clampv<int64_t>((int64_t)midiTranspose * 100 + masterTune + units, -2400, 2499);
        int64_t tr = tot >= 0 ? tot / 100 : -((-tot + 99) / 100);
        midiTranspose = (int8_t)tr; masterTune = (uint8_t)(tot - tr * 100); break;
      }
      case P_PCHCH: pchCh = (uint8_t)clampv<int64_t>(pchCh + units, 0, 17); break;
      case P_NOTEASSIGN:
        if (coarse) baseNote = (uint8_t)clampv<int64_t>((int64_t)baseNote + (int64_t)dir * mult, 0, 127);
        else noteAssign = dir > 0;
        break;
      case P_OUTTHRU: thru = dir > 0; break;
      case P_MASTERTEMPO: masterTempo10 = (int16_t)clampv<int64_t>(masterTempo10 + units, -136, 158); break;
      default: break;
    }
  }

  // DISCARD / REVERSE / COPY / INIT, executed with REC + bank
  void execDiscard(int b) {
    int op = discardSel;
    if (op == 2) {   // CoPy: edit bank -> b
      int s = editBank;
      if (s == b) { setMsg("donE", 600, false, false); return; }
      Bank& S = bank[s];
      if (!S.has) return;
      uint32_t need = S.words, avail = freeWords() + bank[b].words;
      if (need > avail) { setMsg("FuLL", 1500, true, false); return; }
      eraseBank(b);
      Bank& D = bank[b];
      D = S; D.off = used; D.busy = 0;
      mcopy(ram + D.off, ram + S.off, (size_t)need * 2);
      used += need; D.words = need;
      setMsg("donE", 600, false, false);
      return;
    }
    editBank = b;
    Bank& B = bank[b];
    if (op == 3) {   // InIt: parameters to defaults, sample kept
      BankParams np; np.progNo = (uint8_t)(b + 1);
      B.p = np;
      if (B.has) { B.start = 0; B.length = B.frames; B.loop = B.frames; }
      setMsg("donE", 600, false, false);
      return;
    }
    if (!B.has || B.busy) return;
    killBankVoices(b);
    uint32_t ch = B.ch();
    if (op == 0) {   // diSc: keep start..end (and end-loop..end when the loop reaches further back)
      uint32_t end = B.end();
      uint32_t ls = end - (B.loop > end ? end : B.loop);
      uint32_t from = B.start < ls ? B.start : ls;
      uint32_t nf = end - from;
      if (from) mcopy(ram + B.off, ram + B.off + (size_t)from * ch, (size_t)nf * ch * 2);
      shrinkBank(b, nf * ch);
      B.frames = nf; B.start -= from;
      if (B.loop > B.end()) B.loop = B.end();
    } else {          // rEuS: reverse the data, points mirrored
      int16_t* d = ram + B.off;
      for (uint32_t i = 0, j = B.frames - 1; i < j; ++i, --j) {
        for (uint32_t c = 0; c < ch; ++c) { int16_t t = d[i * ch + c]; d[i * ch + c] = d[j * ch + c]; d[j * ch + c] = t; }
      }
      uint32_t end = B.end();
      B.start = B.frames - end;
      if (B.loop > B.end()) B.loop = B.end();
    }
    setMsg("donE", 600, false, false);
  }

  // RESAMPLE: halve the sample's rate (steep low-pass + decimate), in chunks so audio keeps running
  void startResample(int b) {
    Bank& B = bank[b];
    if (!B.has || B.busy || B.fs < 8000) return;
    killBankVoices(b);
    B.busy = 1;
    resBank = b; resSrcFrames = B.frames; resOutFrames = (B.frames + 1) / 2; resPos = 0;
    uint32_t ch = B.ch(), T = (uint32_t)dec2.T;
    uint32_t headFrames = T < B.frames ? T : B.frames;
    for (uint32_t i = 0; i < headFrames * ch; ++i) resHead[i] = ram[B.off + i];
    resHeadFrames = headFrames;
    job = J_RESAMPLE;
    jobTick();
  }
  void resampleChunk(uint32_t n) {
    Bank& B = bank[resBank];
    uint32_t ch = B.ch(); int T = dec2.T; const float* c = dec2.coef;
    int16_t* d = ram + B.off;
    for (uint32_t k = 0; k < n && resPos < resOutFrames; ++k, ++resPos) {
      int64_t center = (int64_t)resPos * 2;
      int64_t first = center - T / 2 + 1;
      for (uint32_t cc = 0; cc < ch; ++cc) {
        float acc = 0;
        for (int j = 0; j < T; ++j) {
          int64_t idx = first + j;
          if (idx < 0 || idx >= (int64_t)resSrcFrames) continue;
          float s = idx < (int64_t)resHeadFrames ? resHead[idx * ch + cc] : d[idx * ch + cc];
          acc += s * c[j];
        }
        int v = (int)(acc >= 0 ? acc + 0.5f : acc - 0.5f);
        d[(size_t)resPos * ch + cc] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
      }
    }
    if (resPos >= resOutFrames) {
      shrinkBank(resBank, resOutFrames * ch);
      B.frames = resOutFrames; B.fs /= 2;
      B.start /= 2; B.length /= 2; if (B.length < 1) B.length = 1;
      if ((uint64_t)B.start + B.length > B.frames) { if (B.start >= B.frames) B.start = B.frames - 1; B.length = B.frames - B.start; }
      B.loop /= 2; if (B.loop < 1) B.loop = 1; if (B.loop > B.end()) B.loop = B.end();
      B.busy = 0; job = J_NONE; resBank = -1;
    }
  }

  // ---------------------------------------------------------------- sequence mode (SPEC 8)
  bool recordable(int k) const { return k < 16 || k == S20K_HOLD || k == S20K_REVERSE || k == S20K_STOP || k == S20K_ALLSTOP; }
  uint32_t seqTotal() const { return tn[0] + tn[1] + tn[2] + tn[3]; }
  uint32_t seqNowMs() const { return msNow - seqStart; }

  void seqKey(int k, bool down) {
    if (k < 16) {
      if (down) {
        if (kheld[S20K_ERASE] && seqState != SQ_REC) { seqDeleteBank(k); return; }
        if (kheld[S20K_TAP]) { startStutter(k); return; }
        if (seqState == SQ_RECSTBY) startSeqRec();
        if (seqState == SQ_REC) recordEvent(k, true);
        perfKey(SRC_PANEL, k, true);
      } else {
        if (punchOn && k == punchBank) { if (kheld[S20K_ERASE]) punchCommit(); else punchUndo(); }
        if (seqState == SQ_REC) recordEvent(k, false);
        perfKey(SRC_PANEL, k, false);
      }
      return;
    }
    switch (k) {
      case S20K_REC:
        if (!down) {
          // Standby is cancelled by a short REC tap; holding REC (with or without -/+) selects the track.
          if (seqState == SQ_RECSTBY && seqRecArm && !seqRecAdj && msNow - seqRecPressMs < 400) seqState = SQ_IDLE;
          seqRecArm = false; break;
        }
        seqRecArm = false;
        if (kheld[S20K_ERASE] && seqState != SQ_REC) {
          if (seqState == SQ_PLAY) stopSeqPlay();
          tn[delTrack] = 0; setMsg("donE", 600, false, false); break;
        }
        if (seqState == SQ_IDLE) {
          int t = firstEmpty(0, 1);
          if (t < 0) { setMsg("FuLL", 1500, true, false); break; }
          recTrack = t; seqState = SQ_RECSTBY;
        } else if (seqState == SQ_RECSTBY) { seqRecArm = true; seqRecAdj = false; seqRecPressMs = msNow; }
        else if (seqState == SQ_REC) stopSeqRec();
        break;
      case S20K_HOLD:
        if (seqState == SQ_REC) { recordEvent(k, down); perfKey(SRC_PANEL, k, down); break; }
        if (!down) { seqHoldPlay = false; break; }
        if (seqState == SQ_RECSTBY) startSeqRec();
        else if (seqState == SQ_IDLE) { seqHoldPlay = true; startPlay(); }
        break;
      case S20K_REVERSE: case S20K_STOP:
        if (seqState == SQ_REC) recordEvent(k, down);
        perfKey(SRC_PANEL, k, down);
        break;
      case S20K_ALLSTOP:
        if (down) {
          if (seqState == SQ_REC) { recordEvent(k, true); perfKey(SRC_PANEL, k, true); stopSeqRec(); }
          else if (seqState == SQ_PLAY) { stopSeqPlay(); perfKey(SRC_PANEL, k, true); }
          else { if (seqState == SQ_RECSTBY) seqState = SQ_IDLE; perfKey(SRC_PANEL, k, true); }
        } else perfKey(SRC_PANEL, k, false);
        break;
      case S20K_ERASE:
        if (!down && punchOn) punchUndo();
        break;
      case S20K_SEQ: if (down) { leaveSeq(); enterPlay(); } break;
      case S20K_EDIT: if (down) enterEdit(); break;
      default: break;
    }
  }
  int firstEmpty(int from, int dir) const {
    for (int i = 0; i < 4; ++i) { int t = ((from + dir * i) % 4 + 4) % 4; if (tn[t] == 0) return t; }
    return -1;
  }
  void seqAdjust(int dir) {
    if (kheld[S20K_REC] && seqState == SQ_RECSTBY) { seqRecAdj = true; int t = firstEmpty(recTrack + dir, dir); if (t >= 0) recTrack = t; return; }
    if (kheld[S20K_HOLD] && seqState != SQ_REC) {
      playSel = (uint8_t)clampv(playSel + dir, 0, 4);
      // while PLAY is held the new selection (re)starts; an empty track selection is silent until another is chosen
      if (seqState == SQ_PLAY) { stopSeqPlay(); startPlay(); }
      else if (seqHoldPlay && seqState == SQ_IDLE) startPlay();
      return;
    }
    if (kheld[S20K_ERASE]) { delTrack = (uint8_t)clampv(delTrack + dir, 0, 3); return; }
  }
  void startSeqRec() {
    seqStart = msNow; seqState = SQ_REC;
    playMask = 0;
    for (int t = 0; t < 4; ++t) { playIdx[t] = 0; if (t != recTrack && tn[t]) playMask |= 1 << t; }
    seqDispatch();
  }
  void recordEvent(int k, bool down) {
    if (seqState != SQ_REC || !recordable(k)) return;
    if (seqTotal() >= SEQ_MAX_EVENTS) { stopSeqRec(); setMsg("FuLL", 1500, true, false); return; }
    SeqEvent& e = trk[recTrack][tn[recTrack]++];
    e.t = seqNowMs(); e.key = (uint8_t)k; e.down = down ? 1 : 0; e.flags = 0; e.pad = 0;
  }
  void stopSeqRec() {
    if (seqState != SQ_REC) return;
    for (int k = 0; k < S20K_COUNT; ++k)   // keys still held are released at the stop point
      if (perfHeld[SRC_PANEL][k] && recordable(k) && k != S20K_ALLSTOP && seqTotal() < SEQ_MAX_EVENTS) {
        SeqEvent& e = trk[recTrack][tn[recTrack]++];
        e.t = seqNowMs(); e.key = (uint8_t)k; e.down = 0; e.flags = 0; e.pad = 0;
      }
    for (int t = 0; t < 4; ++t) if (playMask & (1 << t)) releaseSource(SRC_TRACK + t);
    playMask = 0; seqState = SQ_IDLE;
  }
  void startPlay() {
    uint8_t m = 0;
    if (playSel == 0) { for (int t = 0; t < 4; ++t) if (tn[t]) m |= 1 << t; }
    else if (tn[playSel - 1]) m = (uint8_t)(1 << (playSel - 1));
    if (!m) return;
    playMask = m; for (int t = 0; t < 4; ++t) playIdx[t] = 0;
    seqStart = msNow; seqState = SQ_PLAY;
    seqDispatch();
  }
  void stopSeqPlay() {
    for (int t = 0; t < 4; ++t) if (playMask & (1 << t)) releaseSource(SRC_TRACK + t);
    playMask = 0; seqState = SQ_IDLE; punchOn = false;
    for (int t = 0; t < 4; ++t) for (uint32_t i = 0; i < tn[t]; ++i) trk[t][i].flags = 0;
  }
  void seqDispatch() {
    uint32_t now = seqNowMs();
    for (int t = 0; t < 4; ++t) {
      if (!(playMask & (1 << t))) continue;
      while (playIdx[t] < tn[t] && trk[t][playIdx[t]].t <= now) {
        SeqEvent& e = trk[t][playIdx[t]++];
        if (punchOn && t == punchTrack && e.key == punchBank && e.t >= punchStart) { e.flags |= 1; continue; }
        if (e.flags & 1) continue;
        perfKey(SRC_TRACK + t, e.key, e.down != 0);
        if (seqState == SQ_IDLE) return;
      }
    }
  }
  void seqTick() {
    if (seqState != SQ_PLAY && seqState != SQ_REC) return;
    seqDispatch();
    if (seqState == SQ_PLAY) {
      bool any = false;
      for (int t = 0; t < 4; ++t) if ((playMask & (1 << t)) && playIdx[t] < tn[t]) any = true;
      if (!any) stopSeqPlay();
    } else if (seqState == SQ_REC && seqNowMs() >= SEQ_MAX_MS) stopSeqRec();
  }
  void removeEvents(int t, int key, bool onlyFlagged) {
    uint32_t w = 0, removedBefore = 0;
    for (uint32_t i = 0; i < tn[t]; ++i) {
      SeqEvent e = trk[t][i];
      bool rm = onlyFlagged ? (e.flags & 1) != 0 : e.key == key;
      if (rm) { if (i < playIdx[t]) ++removedBefore; continue; }
      e.flags = 0; trk[t][w++] = e;
    }
    tn[t] = w;
    playIdx[t] = playIdx[t] > removedBefore ? playIdx[t] - removedBefore : 0;
  }
  void seqDeleteBank(int b) {
    if (seqState == SQ_PLAY) {
      if (!(playMask & (1 << delTrack))) return;
      punchOn = true; punchBank = (uint8_t)b; punchTrack = delTrack; punchStart = seqNowMs();
      // a bank-down already sounding from this track is not cut; its later events are skipped while held
      return;
    }
    removeEvents(delTrack, b, false);
    setMsg("donE", 600, false, false);
  }
  void punchCommit() { removeEvents(punchTrack, punchBank, true); punchOn = false; }
  void punchUndo() { for (uint32_t i = 0; i < tn[punchTrack]; ++i) trk[punchTrack][i].flags = 0; punchOn = false; }

  // ---------------------------------------------------------------- display / LEDs
  void setMsg(const char* s, int durMs, bool blink, bool right) {
    dispText(msg, s, right); msgBlink = blink;
    msgUntil = durMs < 0 ? 0xffffffffu : msNow + (uint32_t)durMs;
  }
  bool blinkOn() const { return (msNow % 500) < 250; }

  void renderTime(uint8_t* o, uint32_t words) {
    uint32_t t10 = (uint32_t)((uint64_t)words * 10 / 32000);
    char b[16]; fmtTempo10(b, t10); dispText(o, b, true);
  }
  void renderReady(uint8_t* o) {
    char b[8]; fmtUInt(b, program);
    uint8_t t[4]; dispText(t, b, true);
    if (program < 100) { o[0] = seg7('['); o[1] = t[2]; o[2] = t[3]; }
    else { o[0] = t[1]; o[1] = t[2]; o[2] = t[3]; }
    o[3] = seg7(']');
  }
  void renderParam(uint8_t* o) {
    int p = curParam(); const Bank& B = bank[editBank];
    char s[24]; s[0] = 0;
    if (paramNeedsSample(p) && !B.has) { dispText(o, "----", false); return; }
    auto num = [&](int v) { fmtInt(s, v); dispText(o, s, true); };
    auto onoff = [&](int v) { dispText(o, v ? "on" : "oFF", true); };
    switch (p) {
      case P_START: num((int)(B.start / 10000)); break;
      case P_LENGTH: num((int)(B.length / 10000)); break;
      case P_LOOPLEN: num((int)(B.loop / 10000)); break;
      case P_STARTF: case P_LENGTHF: case P_LOOPF: {
        uint32_t v = (p == P_STARTF ? B.start : (p == P_LENGTHF ? B.length : B.loop)) % 10000;
        s[0] = (char)('0' + v / 1000); s[1] = (char)('0' + v / 100 % 10); s[2] = (char)('0' + v / 10 % 10); s[3] = (char)('0' + v % 10); s[4] = 0;
        dispText(o, s, true); break;
      }
      case P_BEAT: if (B.p.beat == 0) dispText(o, "0.5", true); else num(B.p.beat); break;
      case P_LOOPMODE: { static const char* n[4] = {"on", "oFF", "HoLd", "on-S"}; dispText(o, n[B.p.loopMode & 3], true); break; }
      case P_DISCARD: { static const char* n[4] = {"diSc", "rEuS", "CoPy", "InIt"}; dispText(o, n[discardSel & 3], false); break; }
      case P_STEMPO: fmtTempo10(s, (int64_t)roundd(sampleTempo(B) * 10.0)); dispText(o, s, true); break;
      case P_NEWTEMPO: fmtTempo10(s, B.p.newTempoSet ? (int64_t)B.p.newTempo10 : (int64_t)roundd(sampleTempo(B) * 10.0)); dispText(o, s, true); break;
      case P_TRANSPOSE: num(B.p.transpose); break;
      case P_TUNE: num(B.p.tune); break;
      case P_CONSTPITCH: onoff(B.p.constPitch); break;
      case P_BEND: num(B.p.bend); break;
      case P_LEVEL: num(B.p.level); break;
      case P_VELOCITY: onoff(B.p.velocity); break;
      case P_RELEASE: num(B.p.release); break;
      case P_MONO: onoff(B.p.monoTrig); break;
      case P_RESAMPLE: {
        uint32_t k = (B.fs + 500) / 1000; char t[8]; fmtUInt(t, k);
        s[0] = 'S'; s[1] = 'A'; s[2] = 0; if (k < 10) scat(s, " "); scat(s, t); dispText(o, s, false); break;
      }
      case P_KEYHIGH: num(B.p.keyHigh); break;
      case P_KEYLOW: num(B.p.keyLow); break;
      case P_PROGNO: num(B.p.progNo); break;
      case P_MIDICH: if (B.p.midiCh == 0) dispText(o, "on", true); else num(B.p.midiCh); break;
      case P_PRIORITY: { static const char* n[3] = {"0", "1", "HiGH"}; dispText(o, n[B.p.priority % 3], true); break; }
      case P_MIDITRANS: num(midiTranspose); break;
      case P_MASTERTUNE: num(masterTune); break;
      case P_PCHCH: if (pchCh == 0) dispText(o, "on", true); else if (pchCh == 17) dispText(o, "oFF", true); else num(pchCh); break;
      case P_NOTEASSIGN: { uint8_t t[4]; fmtUInt(s, baseNote); dispText(t, s, true); o[0] = seg7(noteAssign ? 'n' : 'F'); o[1] = t[1]; o[2] = t[2]; o[3] = t[3]; break; }
      case P_OUTTHRU: dispText(o, thru ? "thru" : "out", true); break;
      case P_MASTERTEMPO: {
        int v = masterTempo10, a = v < 0 ? -v : v; char t[8];
        s[0] = 0; if (v < 0) scat(s, "-"); fmtUInt(t, (uint32_t)(a / 10)); scat(s, t); scat(s, "."); fmtUInt(t, (uint32_t)(a % 10)); scat(s, t);
        dispText(o, s, true); break;
      }
      case P_LOAD: case P_SAVE: case P_DELETE: case P_FORMAT: renderDisk(o); break;
      default: dispText(o, "", false); break;
    }
  }
  void renderSeq(uint8_t* o) {
    if (seqState == SQ_REC) { char s[8] = "rEc0"; s[3] = (char)('1' + recTrack); dispText(o, s, false); return; }
    if (kheld[S20K_HOLD] && seqState != SQ_RECSTBY) {
      if (playSel == 0) dispText(o, "ALL", true); else { char s[8] = "tr 0"; s[3] = (char)('0' + playSel); dispText(o, s, false); }
      return;
    }
    for (int t = 0; t < 4; ++t) {
      uint8_t c = tn[t] ? seg7((char)('1' + t)) : seg7('-');
      if (seqState == SQ_RECSTBY && t == recTrack) c = blinkOn() ? seg7((char)('1' + t)) : 0;
      if (kheld[S20K_ERASE] && t == delTrack && !blinkOn()) c = 0;
      if (seqState == SQ_PLAY && (playMask & (1 << t))) c |= 0x80;
      o[t] = c;
    }
  }
  void renderSamp(uint8_t* o) {
    if (sampState == SS_REC) {
      const Bank& B = bank[recBank];
      uint32_t t10 = (uint32_t)((uint64_t)B.frames * 10 / (B.fs ? B.fs : 32000));
      char s[16]; fmtTempo10(s, t10); dispText(o, s, true); return;
    }
    if (sampState == SS_WAIT) { if (blinkOn()) dispText(o, "----", false); else dispText(o, "", false); return; }
    if (kheld[S20K_REC]) { dispText(o, recFs == 0 ? "SA32" : (recFs == 1 ? "SA16" : "SA 8"), false); return; }
    char s[8]; fmtUInt(s, recTrig); uint8_t t[4]; dispText(t, s, true);
    o[0] = recStereo ? seg7('S') : 0;
    bool over = lastAboveValid && msNow - lastAboveMs < 100;
    bool show = !over || blinkOn();
    o[1] = show ? t[1] : 0; o[2] = show ? t[2] : 0; o[3] = show ? t[3] : 0;
  }

  void renderPanel() {
    uint8_t d[4] = {0, 0, 0, 0}; uint32_t leds = 0;
    if (!powered) { /* dark */ }
    else if (booting) {
      if (msNow < 1500) { if ((msNow / 250) % 2 == 0) d[0] = d[1] = d[2] = d[3] = 0xFF; }
      else dispText(d, simm == 16 ? "r16" : (simm == 4 ? "r 4" : "r 0"), false);
    } else {
      bool cursorHeld = (mode == M_PLAY || mode == M_SEQ) &&
                        (kheld[S20K_UP] || kheld[S20K_DOWN] || kheld[S20K_LEFT] || kheld[S20K_RIGHT]);
      if (cursorHeld) renderTime(d, kheld[S20K_UP] ? ramWords : freeWords());
      else if (msgUntil > msNow) { if (!msgBlink || blinkOn()) for (int i = 0; i < 4; ++i) d[i] = msg[i]; }
      else if (job == J_LOAD || job == J_AKAI) { if (mode == M_EDIT) renderParam(d); else dispText(d, "LoAd", false); }
      else switch (mode) {
        case M_PLAY: renderReady(d); break;
        case M_SAMP: renderSamp(d); break;
        case M_EDIT: renderParam(d); break;
        case M_SEQ: renderSeq(d); break;
      }
      // LEDs
      uint32_t present = 0;
      for (int b = 0; b < NBANK; ++b) if (bank[b].has && !bank[b].busy) present |= 1u << b;
      switch (mode) {
        case M_PLAY: leds = present; break;
        case M_SAMP:
          leds = present;
          if (recBank >= 0 && blinkOn()) leds |= 1u << recBank;
          if (sampState == SS_REC || sampState == SS_WAIT || blinkOn()) leds |= 1u << S20L_REC;
          leds |= meterLeds();
          break;
        case M_EDIT: {
          int lb = editBank;
          if ((ds == DS_LIST || ds == DS_CONFIRM) && dsOp == 0) lb = dsDest;
          if ((ds == DS_SAVETYPE || ds == DS_SAVEGO || ds == DS_RUN || ds == DS_SAVEFULL || ds == DS_SAVECLEA) && dsOp == 1 && saveType == 1) lb = dsDest;
          bool blinkBank = ds == DS_RUN && dsOp == 1 && saveType == 1;
          if (!blinkBank || blinkOn()) leds |= 1u << lb;
          leds |= 1u << S20L_EDIT;
          leds |= 1u << (S20L_COL_TRIM + curCol);
          leds |= 1u << (S20L_ROW1 + curRow);
          break;
        }
        case M_SEQ:
          leds = present | (1u << S20L_SEQ);
          if (seqState == SQ_REC || (seqState == SQ_RECSTBY && blinkOn())) leds |= 1u << S20L_REC;
          break;
      }
      if (ds == DS_RUN || ds == DS_FMTRUN || driveUntil > msNow) leds |= 1u << S20L_DRIVE;
    }
    uint32_t ser = 0;
    bool changed = leds != pLeds;
    for (int i = 0; i < 4; ++i) if (d[i] != pDisp[i]) changed = true;
    if (changed) { for (int i = 0; i < 4; ++i) pDisp[i] = d[i]; pLeds = leds; ++pSerial; }
    (void)ser;
  }
  void panel(S20Panel* out) {
    renderPanel();
    for (int i = 0; i < 4; ++i) out->display[i] = pDisp[i];
    out->leds = pLeds; out->serial = pSerial;
  }

  // ---------------------------------------------------------------- disk menus (SPEC 7)
  void entryCode(const DiskEntry& e, uint8_t* o) {
    char s[16], t[8]; s[0] = 0;
    uint32_t n = e.number;
    switch (e.kind) {
      case FK_ALL: scat(s, "AL"); if (n % 100 < 10) scat(s, " "); fmtUInt(t, n % 100); scat(s, t); break;
      case FK_ALL_BANK: s[0] = 'A'; s[1] = (char)('0' + n % 10); s[2] = '.'; s[3] = 0; if (e.bank < 10) scat(s, " "); fmtUInt(t, e.bank); scat(s, t); break;
      case FK_ALL_SEQ: s[0] = 'A'; s[1] = (char)('0' + n % 10); s[2] = 0; scat(s, ".SE"); break;
      case FK_SAMPLE: scat(s, "S"); if (n % 1000 < 100) scat(s, " "); if (n % 1000 < 10) scat(s, " "); fmtUInt(t, n % 1000); scat(s, t); break;
      case FK_SEQ: scat(s, "SE"); if (n % 100 < 10) scat(s, " "); fmtUInt(t, n % 100); scat(s, t); break;
      case FK_S900: case FK_S1000: case FK_S3000:
        scat(s, e.kind == FK_S900 ? "S9" : (e.kind == FK_S1000 ? "S1" : "S3"));
        if (n % 100 < 10) { scat(s, " "); }
        fmtUInt(t, n % 100); scat(s, t); break;
      default: scat(s, "----"); break;
    }
    dispText(o, s, false);
  }
  void renderDisk(uint8_t* o) {
    bool bl = blinkOn();
    switch (ds) {
      case DS_IDLE: { static const char* n[4] = {"LoAd", "SAuE", "dEL", "Frnt"}; dispText(o, n[curRow & 3], false); break; }
      case DS_LIST: entryCode(ents[dsSel], o); break;
      case DS_CONFIRM: if (bl) entryCode(ents[dsSel], o); else dispText(o, "", false); break;
      case DS_RUN: dispText(o, dsOp == 1 ? "SAuE" : "LoAd", false); break;
      case DS_CON: dispText(o, bl ? "con" : "", false); break;
      case DS_SAVETYPE: { static const char* n[3] = {"ALL", "SA", "SEq"}; dispText(o, n[saveType % 3], false); break; }
      case DS_SAVEGO: dispText(o, saveClear ? "CLEA" : "Go", false); break;
      case DS_SAVEFULL: dispText(o, bl ? "FuLL" : "", false); break;
      case DS_SAVECLEA: dispText(o, bl ? "CLEA" : "", false); break;
      case DS_DFLP: dispText(o, "dFLP", false); break;
      case DS_FMTSTAT: dispText(o, fmtStat == 0 ? "For" : (fmtStat == 1 ? "UnFo" : "Prot"), false); break;
      case DS_FMTTYPE: dispText(o, fmtHd ? "2Hd" : "2dd", false); break;
      case DS_FMTGO: dispText(o, bl ? "Go" : "", false); break;
      case DS_FMTRUN: dispText(o, fmtHd ? "ForH" : "Ford", false); break;
      default: dispText(o, "", false); break;
    }
  }
  static bool akaiKind(int k) { return k == FK_S900 || k == FK_S1000 || k == FK_S3000; }
  static bool oneSampleKind(int k) { return k == FK_SAMPLE || k == FK_ALL_BANK || akaiKind(k); }
  void diskFail(const char* m, bool blink) {
    if (job == J_LOAD || job == J_AKAI || ds == DS_CON) sinkAbort();
    if (job == J_SAVE || ds == DS_SAVEFULL || ds == DS_SAVECLEA) { /* the part written so far stays as it is */ }
    job = J_NONE; ds = DS_IDLE;
    if (m) setMsg(m, 1500, blink, false);
  }
  void diskCancel() {
    if (ds == DS_CON) sinkAbort();
    if (ds == DS_SAVECLEA || ds == DS_SAVEFULL) { /* incomplete storage: the parts saved so far stay */ }
    ds = DS_IDLE; job = J_NONE;
  }
  // a key other than REC / -/+ during a disk flow. true = consumed
  bool diskFlowKey(int k) {
    if (ds == DS_RUN || ds == DS_FMTRUN || ds == DS_FMTBLANK) return true;          // busy
    if (k == S20K_REC) { diskRec(); return true; }
    if (k == S20K_MINUS || k == S20K_PLUS || k == S20K_COARSE) return false;
    bool waiting = ds == DS_SAVEFULL || ds == DS_SAVECLEA || ds == DS_CON;
    if (waiting) { diskCancel(); return true; }                                        // any other key cancels
    if (k < 16) {
      if (dsOp == 0 && (ds == DS_LIST || ds == DS_CONFIRM)) { dsDest = k; return true; }
      if (dsOp == 1 && (ds == DS_SAVETYPE || ds == DS_SAVEGO) && saveType == 1) { dsDest = k; return true; }
      return false;
    }
    if (k == S20K_EDIT || k == S20K_UP || k == S20K_DOWN || k == S20K_LEFT || k == S20K_RIGHT) { diskCancel(); return true; }
    return false;
  }
  void diskAdjust(int dir) {
    switch (ds) {
      case DS_LIST: dsSel = clampv(dsSel + dir, 0, nEnt - 1); break;
      case DS_SAVETYPE: saveType = (uint8_t)clampv(saveType + dir, 0, 2); break;
      case DS_SAVEGO: if (disk.hasFiles()) saveClear = dir > 0; break;
      case DS_FMTTYPE: fmtHd = !fmtHd; break;
      case DS_SAVEFULL: case DS_SAVECLEA: case DS_CON: diskCancel(); break;
      default: break;
    }
  }
  bool diskReadable() const { DiskKind k = disk.kind(); return disk.present() && k != DK_NONE && k != DK_BLANK; }
  bool diskS20() const { return disk.present() && disk.kind() == DK_S20; }

  void diskRec() {
    int op = curRow;
    switch (ds) {
      case DS_IDLE:
        dsOp = op; dsDest = editBank; dsSel = 0;
        if (op == 0) {
          if (!diskReadable()) { setMsg("noFo", 1500, false, false); return; }
          nEnt = disk.list(ents, MAX_ENTRIES);
          if (nEnt <= 0) { setMsg("----", 1500, false, false); return; }
          ds = DS_LIST;
        } else if (op == 1) {
          if (!diskS20()) { setMsg("noFo", 1500, false, false); return; }
          if (disk.writeProtected()) { setMsg("Prot", 1500, false, false); return; }
          saveType = 0; ds = DS_SAVETYPE;
        } else if (op == 2) {
          if (!diskS20()) { setMsg("noFo", 1500, false, false); return; }
          if (disk.writeProtected()) { setMsg("Prot", 1500, false, false); return; }
          nEnt = disk.list(ents, MAX_ENTRIES);
          if (nEnt <= 0) { setMsg("----", 1500, false, false); return; }
          ds = DS_LIST;
        } else {
          if (!disk.present()) { setMsg("noFo", 1500, false, false); return; }
          fmtStat = disk.writeProtected() ? 2 : (disk.kind() == DK_S20 ? 0 : 1);
          ds = DS_FMTSTAT;
        }
        break;
      case DS_LIST:
        if (dsOp == 0 && ents[dsSel].part > 1) { ds = DS_IDLE; setMsg("con", 1500, false, false); return; }
        ds = DS_CONFIRM; break;
      case DS_CONFIRM:
        if (dsOp == 0) startLoad(ents[dsSel], dsDest);
        else {
          if (ents[dsSel].kind == FK_ALL_BANK || ents[dsSel].kind == FK_ALL_SEQ) { ds = DS_IDLE; setMsg("Err", 1500, false, false); return; }
          ds = DS_DFLP;
        }
        break;
      case DS_DFLP: {
        bool ok = disk.remove(ents[dsSel]);
        driveUntil = msNow + 300; ds = DS_IDLE;
        setMsg(ok ? "donE" : "Err", ok ? 600 : 1500, false, false);
        break;
      }
      case DS_SAVETYPE: saveClear = false; ds = DS_SAVEGO; break;
      case DS_SAVEGO: startSave(); break;
      case DS_SAVEFULL:
        if (!diskS20()) { setMsg("noFo", 1000, false, false); return; }
        if (disk.writeProtected()) { setMsg("Prot", 1000, false, false); return; }
        ds = DS_SAVECLEA; break;
      case DS_SAVECLEA:
        if (!diskS20() || disk.writeProtected()) { ds = DS_SAVEFULL; return; }
        disk.clearAll();
        if (!disk.beginWrite((FileKind)srcKind, (uint8_t)(++savePart))) { diskFail("Err", false); return; }
        job = J_SAVE; ds = DS_RUN; diskAcc = 0;
        if (fastDisk) jobTick();
        break;
      case DS_CON: {
        if (!diskReadable()) { setMsg("noFo", 1000, false, false); return; }
        int n = disk.list(ents, MAX_ENTRIES), found = -1;
        FileKind want = (curEnt.kind == FK_ALL_BANK || curEnt.kind == FK_ALL_SEQ) ? FK_ALL : curEnt.kind;
        for (int i = 0; i < n; ++i)
          if (ents[i].kind == want && ents[i].number == curEnt.number && ents[i].part == dsPart + 1) { found = i; break; }
        if (found < 0 || !disk.beginRead(ents[found])) { diskFail("Err", false); return; }
        uint8_t origKind = curEnt.kind; uint8_t origBank = curEnt.bank;
        curEnt = ents[found]; curEnt.kind = (FileKind)origKind; curEnt.bank = origBank;
        dsPart++; job = J_LOAD; ds = DS_RUN; diskAcc = 0;
        if (fastDisk) jobTick();
        break;
      }
      case DS_FMTSTAT:
        if (disk.writeProtected() || !disk.present()) return;
        fmtHd = disk.hd(); ds = DS_FMTTYPE; break;
      case DS_FMTTYPE: ds = DS_FMTGO; break;
      case DS_FMTGO: {
        if ((fmtHd && !disk.hd()) || !disk.format(fmtHd)) { ds = DS_IDLE; setMsg("Err", 1500, false, false); return; }
        ds = DS_FMTRUN; job = J_FORMAT;
        fmtEnd = msNow + (fastDisk ? 0 : (fmtHd ? 30000 : 20000));
        if (fastDisk) jobTick();
        break;
      }
      default: break;
    }
  }

  void startLoad(const DiskEntry& e, int dest) {
    curEnt = e; dsPart = e.part; dsOp = 0; dsDest = dest; diskAcc = 0;
    if (e.part > 1) { ds = DS_IDLE; setMsg("con", 1500, false, false); return; }
    if (akaiKind(e.kind)) {
      AkaiSample a;
      if (!disk.akaiInfo(e, a) || a.frames == 0) { diskFail("Err", false); return; }
      uint32_t ch = a.stereo ? 2 : 1;
      uint64_t words = (uint64_t)a.frames * ch;
      if (words > (uint64_t)freeWords() + bank[dest].words) { diskFail("FuLL", true); return; }
      eraseBank(dest);
      Bank& B = bank[dest];
      B.off = used; B.words = (uint32_t)words; B.frames = a.frames; B.fs = a.rate ? a.rate : 32000; B.stereo = a.stereo;
      B.has = 0; B.busy = 1; used += (uint32_t)words;
      akai = a; akaiPos = 0;
      job = J_AKAI; ds = DS_RUN;
    } else {
      if (!disk.beginRead(e)) { diskFail("Err", false); return; }
      sinkBegin(e.kind, e.kind == FK_ALL_BANK ? e.bank - 1 : 0, dest);
      job = J_LOAD; ds = DS_RUN;
    }
    if (fastDisk) jobTick();
  }
  void akaiFinish() {
    Bank& B = bank[dsDest];
    const AkaiSample& a = akai;
    B.p = BankParams(); B.p.progNo = (uint8_t)(dsDest + 1);
    uint32_t st = a.start < B.frames ? a.start : 0;
    uint32_t en = (a.end > st && a.end <= B.frames) ? a.end : B.frames;
    B.start = st; B.length = en - st; if (B.length < 1) B.length = 1;
    if (a.loopLen > 0 && a.loopStart < en) { B.loop = en - a.loopStart; B.p.loopMode = LM_ON; }
    else { B.loop = B.length; B.p.loopMode = LM_OFF; }
    B.loop = clampv<uint32_t>(B.loop, 1, B.end() ? B.end() : 1);
    int cents = a.pitchSemis * 100 + a.pitchCents;
    cents = clampv(cents, -5000, 5099);
    int tr = cents >= 0 ? cents / 100 : -((-cents + 99) / 100);
    B.p.transpose = (int8_t)tr; B.p.tune = (uint8_t)(cents - tr * 100);
    B.has = 1; B.busy = 0;
  }

  void startSave() {
    int fk = saveType == 0 ? FK_ALL : (saveType == 1 ? FK_SAMPLE : FK_SEQ);
    if (fk == FK_SAMPLE && !bank[dsDest].has) { ds = DS_IDLE; setMsg("----", 1500, false, false); return; }
    srcBegin(fk, dsDest);
    if (saveClear) disk.clearAll();
    uint32_t fb = disk.freeBytes();
    if (fb == 0 || (srcTotal > fb && disk.hasFiles())) { ds = DS_IDLE; setMsg("FuLL", 1500, true, false); return; }
    if (!disk.beginWrite((FileKind)fk, 1)) { ds = DS_IDLE; setMsg(disk.writeProtected() ? "Prot" : "Err", 1500, false, false); return; }
    savePart = 1; job = J_SAVE; ds = DS_RUN; diskAcc = 0;
    if (fastDisk) jobTick();
  }

  void jobTick() {
    if (job == J_NONE) return;
    if (job == J_RESAMPLE) { resampleChunk(1024); return; }
    if (job == J_FORMAT) {
      if (msNow >= fmtEnd) { job = J_FMTBLANK; ds = DS_FMTBLANK; fmtEnd = msNow + 500; }
      return;
    }
    if (job == J_FMTBLANK) { if (msNow >= fmtEnd) { job = J_NONE; ds = DS_IDLE; } return; }
    uint32_t budget;
    if (fastDisk) budget = 0xffffffffu;
    else { diskAcc += DISK_BYTES_PER_MS; budget = (uint32_t)diskAcc; diskAcc -= budget; }
    if (job == J_LOAD) {
      while (budget > 0) {
        uint32_t n = budget < 8192 ? budget : 8192;
        uint32_t got = disk.read(stage, n);
        if (got == 0) {
          if (curEnt.continues) { job = J_NONE; ds = DS_CON; return; }
          diskFail("Err", false); return;
        }
        budget -= got;
        int r = sinkConsume(stage, got);
        if (r == 1) { loadDone(); return; }
        if (r == -1) { diskFail("FuLL", true); return; }
        if (r < 0) { diskFail("Err", false); return; }
      }
    } else if (job == J_AKAI) {
      Bank& B = bank[dsDest];
      uint32_t ch = B.ch(), bpf = 2 * ch;
      while (budget > 0 && akaiPos < B.frames) {
        uint32_t nf = budget / bpf; if (nf == 0) nf = 1; if (nf > 4096) nf = 4096;
        if (nf > B.frames - akaiPos) nf = B.frames - akaiPos;
        uint32_t got = disk.akaiRead(curEnt, akaiPos, ram + B.off + (size_t)akaiPos * ch, nf);
        if (got == 0) { diskFail("Err", false); return; }
        akaiPos += got;
        budget = budget > got * bpf ? budget - got * bpf : 0;
      }
      if (akaiPos >= B.frames) { akaiFinish(); loadDone(); }
    } else if (job == J_SAVE) {
      while (budget > 0) {
        uint64_t left = srcTotal - srcPos;
        if (left == 0) break;
        uint32_t n = budget < 8192 ? budget : 8192; if (n > left) n = (uint32_t)left;
        srcRead(stage, srcPos, n);
        uint32_t acc = disk.write(stage, n);
        srcPos += acc; budget -= n;
        if (acc < n) { disk.endWrite(true); job = J_NONE; ds = DS_SAVEFULL; return; }
      }
      if (srcPos >= srcTotal) {
        int num = disk.endWrite(false);
        job = J_NONE; ds = DS_IDLE;
        if (num < 0) { setMsg("Err", 1500, false, false); return; }
        if (savePart > 1) { setMsg("con", 2000, false, false); return; }
        DiskEntry e; mset(&e, 0, sizeof(e)); e.kind = (FileKind)srcKind; e.number = (uint16_t)num;
        uint8_t o[4]; entryCode(e, o);
        for (int i = 0; i < 4; ++i) msg[i] = o[i];
        msgBlink = false; msgUntil = msNow + 2000;
      }
    }
  }
  void loadDone() {
    sinkFinish();
    job = J_NONE; ds = DS_IDLE;
    if (mode == M_EDIT) setMsg("donE", 600, false, false);
  }

  // ---------------------------------------------------------------- payload source (save / snapshot)
  void bankRec(uint8_t* p, const Bank& B) const {
    mset(p, 0, BANK_REC);
    wr32(p, B.fs); p[4] = B.stereo; p[5] = B.has; wr32(p + 8, B.has ? B.frames : 0);
    wr32(p + 12, B.start); wr32(p + 16, B.length); wr32(p + 20, B.loop);
    p[24] = B.p.loopMode; p[25] = (uint8_t)B.p.transpose; p[26] = B.p.tune; p[27] = B.p.constPitch; p[28] = B.p.bend;
    p[29] = B.p.beat; p[30] = B.p.level; p[31] = B.p.velocity; wr32(p + 32, B.p.newTempo10); p[36] = B.p.release;
    p[37] = B.p.monoTrig; p[38] = B.p.keyHigh; p[39] = B.p.keyLow; p[40] = B.p.progNo; p[41] = B.p.midiCh;
    p[42] = B.p.priority; p[43] = B.p.newTempoSet;
  }
  void readBankParams(const uint8_t* p, BankParams& P) const {
    P.loopMode = p[24] & 3; P.transpose = (int8_t)clampv<int>((int8_t)p[25], -50, 50); P.tune = (uint8_t)clampv<int>(p[26], 0, 99);
    P.constPitch = p[27] ? 1 : 0; P.bend = (uint8_t)clampv<int>(p[28], 0, 24); P.beat = (uint8_t)clampv<int>(p[29], 0, 64);
    P.level = (uint8_t)clampv<int>(p[30], 0, 99); P.velocity = p[31] ? 1 : 0;
    P.newTempo10 = (uint32_t)clampv<uint32_t>(rd32(p + 32), 10, 99990); P.release = (uint8_t)clampv<int>(p[36], 0, 100);
    P.monoTrig = p[37] ? 1 : 0; P.keyHigh = p[38] & 127; P.keyLow = p[39] & 127;
    P.progNo = (uint8_t)clampv<int>(p[40], 1, 128); P.midiCh = (uint8_t)clampv<int>(p[41], 0, 16);
    P.priority = (uint8_t)clampv<int>(p[42], 0, 2); P.newTempoSet = p[43] ? 1 : 0;
  }
  void readBankPoints(const uint8_t* p, Bank& B) const {
    B.start = rd32(p + 12); B.length = rd32(p + 16); B.loop = rd32(p + 20);
    if (B.frames == 0) { B.start = B.length = B.loop = 0; return; }
    if (B.start >= B.frames) B.start = 0;
    if (B.length < 1 || (uint64_t)B.start + B.length > B.frames) B.length = B.frames - B.start;
    if (B.loop < 1 || B.loop > B.end()) B.loop = B.end();
  }
  uint16_t bankMask() const { uint16_t m = 0; for (int b = 0; b < NBANK; ++b) if (bank[b].has && !bank[b].busy) m |= (uint16_t)(1u << b); return m; }
  uint32_t seqPayloadBytes() const { return SEQ_HDR + 8 * seqTotal(); }

  void srcBegin(int kind, int b) {
    srcKind = (uint8_t)kind; srcBank = (uint8_t)b; srcPos = 0;
    mset(srcSeqHdr, 0, SEQ_HDR);
    srcSeqHdr[0] = 'S'; srcSeqHdr[1] = '2'; srcSeqHdr[2] = '0'; srcSeqHdr[3] = 'Q'; wr16(srcSeqHdr + 4, 1);
    for (int t = 0; t < 4; ++t) wr32(srcSeqHdr + 8 + 4 * t, tn[t]);
    for (int i = 0; i < NBANK; ++i) srcBankBytes[i] = 0;
    if (kind == FK_SEQ) { srcHdrLen = 0; srcSeqLen = seqPayloadBytes(); }
    else if (kind == FK_SAMPLE) {
      srcHdrLen = SAMPLE_HDR; srcSeqLen = 0;
      mset(srcHdr, 0, SAMPLE_HDR);
      srcHdr[0] = 'S'; srcHdr[1] = '2'; srcHdr[2] = '0'; srcHdr[3] = 'S'; wr16(srcHdr + 4, 1);
      bankRec(srcHdr + 8, bank[b]);
      srcBankBytes[b] = bank[b].has ? bank[b].words * 2 : 0;
    } else {
      srcHdrLen = ALL_HDR; srcSeqLen = seqPayloadBytes();
      mset(srcHdr, 0, ALL_HDR);
      srcHdr[0] = 'S'; srcHdr[1] = '2'; srcHdr[2] = '0'; srcHdr[3] = 'A'; wr16(srcHdr + 4, 1);
      uint16_t m = bankMask(); wr16(srcHdr + 6, m); wr32(srcHdr + 8, ALL_HDR); wr32(srcHdr + 12, srcSeqLen);
      uint8_t* g = srcHdr + 16;
      g[0] = (uint8_t)midiTranspose; g[1] = masterTune; g[2] = pchCh; g[3] = noteAssign; g[4] = baseNote; g[5] = thru;
      wr16(g + 6, (uint16_t)masterTempo10); g[8] = program;
      for (int i = 0; i < NBANK; ++i) {
        bankRec(srcHdr + 48 + BANK_REC * i, bank[i]);
        if (m & (1u << i)) srcBankBytes[i] = bank[i].words * 2;
      }
    }
    srcTotal = srcHdrLen + srcSeqLen;
    for (int i = 0; i < NBANK; ++i) srcTotal += srcBankBytes[i];
  }
  uint8_t seqByte(uint32_t o) const {
    if (o < SEQ_HDR) return srcSeqHdr[o];
    uint32_t e = (o - SEQ_HDR) / 8, k = (o - SEQ_HDR) % 8;
    int t = 0; while (t < 3 && e >= tn[t]) { e -= tn[t]; ++t; }
    if (e >= tn[t]) return 0;
    const SeqEvent& ev = trk[t][e];
    switch (k) { case 0: return (uint8_t)ev.t; case 1: return (uint8_t)(ev.t >> 8); case 2: return (uint8_t)(ev.t >> 16);
      case 3: return (uint8_t)(ev.t >> 24); case 4: return ev.key; case 5: return ev.down; default: return 0; }
  }
  void srcRead(uint8_t* dst, uint64_t pos, uint32_t n) {
    int cb = 0; uint64_t cbStart = srcHdrLen + srcSeqLen;
    for (uint32_t i = 0; i < n; ++i) {
      uint64_t p = pos + i;
      if (p < srcHdrLen) { dst[i] = srcHdr[p]; continue; }
      if (p < (uint64_t)srcHdrLen + srcSeqLen) { dst[i] = seqByte((uint32_t)(p - srcHdrLen)); continue; }
      while (cb < NBANK && p >= cbStart + srcBankBytes[cb]) { cbStart += srcBankBytes[cb]; ++cb; }
      if (cb >= NBANK) { dst[i] = 0; continue; }
      uint64_t q = p - cbStart;
      int16_t w = ram[bank[cb].off + (uint32_t)(q >> 1)];
      dst[i] = (q & 1) ? (uint8_t)((uint16_t)w >> 8) : (uint8_t)((uint16_t)w & 0xff);
    }
  }

  // ---------------------------------------------------------------- payload sink (load / snapshot)
  void sinkBegin(int kind, int srcB, int dest) {
    skKind = (uint8_t)kind; skSrcBank = (uint8_t)srcB; skDest = (uint8_t)dest;
    skHdrHave = 0; skSeqHave = 0; skEvHave = 0; skEvIdx = 0; skLoadSeq = false; skCur = -1; skStore = -1; skOdd = 0;
    if (kind == FK_SEQ) { skStage = 1; skSeqTotal = 0xffffffffu; skLoadSeq = true; }
    else { skStage = 0; skHdrNeed = kind == FK_SAMPLE ? SAMPLE_HDR : 16; }
  }
  // 0 = more, 1 = complete, -1 = FuLL, -2 = error
  int sinkHeader() {
    if (skKind == FK_SAMPLE) {
      if (mcmp(skHdr, "S20S", 4) != 0) return -2;
      const uint8_t* r = skHdr + 8;
      uint32_t fs = rd32(r), frames = rd32(r + 8); uint8_t st = r[4] ? 1 : 0;
      uint64_t words = (uint64_t)frames * (st ? 2 : 1);
      if (frames == 0) return -2;
      if (words > (uint64_t)freeWords() + bank[skDest].words) return -1;
      eraseBank(skDest);
      Bank& B = bank[skDest];
      readBankParams(r, B.p);
      B.fs = fs ? fs : 32000; B.stereo = st; B.frames = frames; B.off = used; B.words = (uint32_t)words;
      B.has = 0; B.busy = 1; used += (uint32_t)words;
      readBankPoints(r, B);
      skCur = skDest; skStore = skDest; skLeft = words * 2; skWord = 0; skOdd = 0;
      skStage = 2; return 0;
    }
    // ALL family
    if (skHdrNeed == 16) {
      if (mcmp(skHdr, "S20A", 4) != 0) return -2;
      uint32_t hs = rd32(skHdr + 8);
      if (hs < ALL_HDR || hs > sizeof(skHdr)) return -2;
      skHdrNeed = hs;
      if (skHdrHave < skHdrNeed) return 0;
    }
    skMask = (uint16_t)rd16(skHdr + 6);
    uint32_t seqLen = rd32(skHdr + 12);
    uint64_t total = 0;
    for (int b = 0; b < NBANK; ++b) {
      const uint8_t* r = skHdr + 48 + BANK_REC * b;
      skFrames[b] = rd32(r + 8); skStereo[b] = r[4] ? 1 : 0; skFs[b] = rd32(r) ? rd32(r) : 32000;
      if (!(skMask & (1u << b))) skFrames[b] = 0;
      if ((skMask & (1u << b)) && skFrames[b] == 0) skMask &= (uint16_t)~(1u << b);
      total += (uint64_t)skFrames[b] * (skStereo[b] ? 2 : 1);
    }
    if (skKind == FK_ALL) {
      if (total > ramWords) return -1;
      killAllVoices();
      if (seqState == SQ_PLAY) stopSeqPlay();
      used = 0;
      const uint8_t* g = skHdr + 16;
      midiTranspose = (int8_t)clampv<int>((int8_t)g[0], -24, 24); masterTune = (uint8_t)clampv<int>(g[1], 0, 99);
      pchCh = (uint8_t)clampv<int>(g[2], 0, 17); noteAssign = g[3] ? 1 : 0; baseNote = g[4] & 127; thru = g[5] ? 1 : 0;
      masterTempo10 = (int16_t)clampv<int>((int16_t)rd16(g + 6), -136, 158); program = (uint8_t)clampv<int>(g[8], 1, 128);
      for (int b = 0; b < NBANK; ++b) {
        Bank& B = bank[b]; B = Bank();
        const uint8_t* r = skHdr + 48 + BANK_REC * b;
        readBankParams(r, B.p);
        if (skMask & (1u << b)) {
          B.fs = skFs[b]; B.stereo = skStereo[b]; B.frames = skFrames[b]; B.words = skFrames[b] * (skStereo[b] ? 2 : 1);
          B.off = used; used += B.words; B.has = 0; B.busy = 1;
          readBankPoints(r, B);
        }
      }
      for (int t = 0; t < 4; ++t) tn[t] = 0;
      skLoadSeq = true;
    } else if (skKind == FK_ALL_BANK) {
      int b = skSrcBank;
      if (b >= NBANK || !(skMask & (1u << b))) return -2;
      uint64_t words = (uint64_t)skFrames[b] * (skStereo[b] ? 2 : 1);
      if (words > (uint64_t)freeWords() + bank[skDest].words) return -1;
      eraseBank(skDest);
      Bank& B = bank[skDest];
      B.fs = skFs[b]; B.stereo = skStereo[b]; B.frames = skFrames[b]; B.words = (uint32_t)words;
      B.off = used; used += B.words; B.has = 0; B.busy = 1;
      B.start = 0; B.length = B.frames; B.loop = B.frames;    // raw sample: default parameters
      skLoadSeq = false;
    } else if (skKind == FK_ALL_SEQ) {
      if (seqLen == 0) return -2;
      skLoadSeq = true;
    }
    skSeqTotal = seqLen;
    if (seqLen) { skStage = 1; return 0; }
    return sinkDataStart();
  }
  int sinkDataStart() {
    if (skKind == FK_ALL_SEQ || skKind == FK_SEQ) { skStage = 3; return 1; }
    skStage = 2; skCur = -1;
    return sinkNextBank();
  }
  int sinkNextBank() {
    if (skKind == FK_SAMPLE) { skStage = 3; return 1; }
    for (int b = skCur + 1; b < NBANK; ++b) {
      if (!(skMask & (1u << b))) continue;
      if (skKind == FK_ALL_BANK && b > skSrcBank) break;
      skCur = b; skLeft = (uint64_t)skFrames[b] * (skStereo[b] ? 2 : 1) * 2; skWord = 0; skOdd = 0;
      skStore = skKind == FK_ALL ? b : (b == skSrcBank ? skDest : -1);
      return 0;
    }
    skStage = 3; return 1;
  }
  int sinkSeqByte(uint8_t c) {
    ++skSeqHave;
    if (skSeqHave <= SEQ_HDR) {
      skSeqBuf[skSeqHave - 1] = c;
      if (skSeqHave == SEQ_HDR) {
        if (mcmp(skSeqBuf, "S20Q", 4) != 0) return -2;
        uint32_t tot = 0;
        for (int t = 0; t < 4; ++t) { skEvN[t] = rd32(skSeqBuf + 8 + 4 * t); tot += skEvN[t]; if (skEvN[t] > SEQ_MAX_EVENTS) return -2; }
        if (tot > SEQ_MAX_EVENTS) return -2;
        uint32_t need = SEQ_HDR + 8 * tot;
        if (skSeqTotal == 0xffffffffu) skSeqTotal = need;
        else if (skSeqTotal != need) return -2;
        if (skLoadSeq) { if (seqState == SQ_PLAY) stopSeqPlay(); for (int t = 0; t < 4; ++t) tn[t] = 0; }
        skEvIdx = 0; skEvHave = 0;
      }
    } else {
      skEv[skEvHave++] = c;
      if (skEvHave == 8) {
        skEvHave = 0;
        if (skLoadSeq) {
          uint32_t e = skEvIdx; int t = 0;
          while (t < 3 && e >= skEvN[t]) { e -= skEvN[t]; ++t; }
          SeqEvent& ev = trk[t][e];
          ev.t = rd32(skEv); ev.key = skEv[4] < S20K_COUNT ? skEv[4] : 0; ev.down = skEv[5] ? 1 : 0; ev.flags = 0; ev.pad = 0;
          tn[t] = e + 1;
        }
        ++skEvIdx;
      }
    }
    if (skSeqHave == skSeqTotal) return sinkDataStart();
    return 0;
  }
  int sinkConsume(const uint8_t* p, uint32_t n) {
    uint32_t i = 0;
    while (i < n) {
      if (skStage == 0) {
        skHdr[skHdrHave++] = p[i++];
        if (skHdrHave == skHdrNeed) { int r = sinkHeader(); if (r) return r; }
      } else if (skStage == 1) {
        int r = sinkSeqByte(p[i++]); if (r) return r;
      } else if (skStage == 2) {
        uint32_t take = (uint32_t)((uint64_t)(n - i) < skLeft ? (n - i) : skLeft);
        if (skStore >= 0) {
          int16_t* d = ram + bank[skStore].off;
          for (uint32_t k = 0; k < take; ++k) {
            uint8_t c = p[i + k];
            if (!skOdd) { skLo = c; skOdd = 1; }
            else { d[skWord++] = (int16_t)(uint16_t)(skLo | ((uint32_t)c << 8)); skOdd = 0; }
          }
        }
        i += take; skLeft -= take;
        if (skLeft == 0) {
          if (skStore >= 0) { bank[skStore].has = 1; bank[skStore].busy = 0; }
          int r = sinkNextBank(); if (r) return r;
        }
      } else return 1;
    }
    return skStage == 3 ? 1 : 0;
  }
  void sinkFinish() {
    for (int b = 0; b < NBANK; ++b) if (bank[b].busy && !bank[b].has && b != recBank) { bank[b].busy = 0; freeBankMem(b); }
  }
  void sinkAbort() {   // banks whose data did not arrive completely are discarded
    for (int b = 0; b < NBANK; ++b) if (bank[b].busy && !bank[b].has && b != recBank) {
      freeBankMem(b); BankParams keep = bank[b].p; bank[b] = Bank(); bank[b].p = keep;
    }
  }

  // ---------------------------------------------------------------- boot
  void bootDone() {
    if (snapshotLoaded) return;
    if (!diskS20()) return;
    int n = disk.list(ents, MAX_ENTRIES);
    for (int i = 0; i < n; ++i) if (ents[i].kind == FK_ALL && ents[i].part == 1) { mode = M_PLAY; startLoad(ents[i], 0); return; }
  }

  // ---------------------------------------------------------------- MIDI (SPEC 9)
  void midiPut(uint8_t c) { if (moW - moR < 4096) midiOutBuf[(moW++) & 4095] = c; }
  int midiOut(uint8_t* buf, int max) {
    int n = 0; while (n < max && moR != moW) buf[n++] = midiOutBuf[(moR++) & 4095];
    return n;
  }
  void midiIn(const uint8_t* b, int n) {
    for (int i = 0; i < n; ++i) {
      uint8_t c = b[i];
      if (thru && powered) midiPut(c);
      if (!powered) continue;
      if (c >= 0xF8) continue;                                    // realtime: ignored (no clock)
      if (c == 0xF0) { inSysex = true; midiRs = 0; continue; }    // SysEx: ignored
      if (c == 0xF7) { inSysex = false; continue; }
      if (c & 0x80) {
        inSysex = false;
        if (c >= 0xF0) { midiRs = 0; sysLeft = (c == 0xF1 || c == 0xF3) ? 1 : (c == 0xF2 ? 2 : 0); continue; }
        midiRs = c; midiNd = 0; sysLeft = 0; continue;
      }
      if (inSysex) continue;
      if (sysLeft) { --sysLeft; continue; }
      if (!midiRs) continue;
      midiD[midiNd++] = c;
      int need = ((midiRs & 0xF0) == 0xC0 || (midiRs & 0xF0) == 0xD0) ? 1 : 2;
      if (midiNd >= need) { midiMsg(midiRs, midiD[0], midiD[1]); midiNd = 0; }
    }
  }
  void midiMsg(uint8_t st, uint8_t d1, uint8_t d2) {
    int ch = st & 15, ty = st & 0xF0;
    if (booting) return;
    switch (ty) {
      case 0x90: if (d2) { noteOn(ch, d1, d2); break; } /* fallthrough */
      case 0x80: noteOff(ch, d1); break;
      case 0xB0:
        if (d1 == 7) cc7[ch] = d2;
        else if (d1 == 64) { sustain[ch] = d2 >= 64; if (!sustain[ch]) for (int i = 0; i < NVOICE; ++i) { Voice& v = voice[i]; if (v.on && v.midi && v.ch == ch && v.sustained) { v.sustained = 0; keyRelease(v); } } }
        else if (d1 == 123) { for (int i = 0; i < NVOICE; ++i) { Voice& v = voice[i]; if (v.on && v.midi && v.ch == ch && (v.held || v.sustained)) { v.sustained = 0; keyRelease(v); } } }
        break;
      case 0xC0: if (pchCh == 0 || pchCh == ch + 1) program = (uint8_t)(d1 + 1); break;
      case 0xE0: bendv[ch] = (float)(((int)d2 << 7 | d1) - 8192) / 8192.f; break;
      default: break;
    }
  }
  void noteOn(int ch, int note, int vel) {
    if (noteAssign) { int k = offsetToKey(note - baseNote); if (k >= 0) keyInternal(k, true); return; }
    if (job == J_RESAMPLE) return;
    for (int b = 0; b < NBANK; ++b) {
      const Bank& B = bank[b];
      if (!B.has || B.busy) continue;
      if (B.p.midiCh != 0 && B.p.midiCh != ch + 1) continue;
      if (B.p.progNo != program) continue;
      if (note < B.p.keyLow || note > B.p.keyHigh) continue;
      startVoice(b, SRC_MIDI, true, ch, note, vel, false, false);
    }
  }
  void noteOff(int ch, int note) {
    if (noteAssign) { int k = offsetToKey(note - baseNote); if (k >= 0) keyInternal(k, false); return; }
    for (int i = 0; i < NVOICE; ++i) {
      Voice& v = voice[i];
      if (!v.on || !v.midi || v.ch != ch || v.note != note || !v.held) continue;
      if (sustain[ch]) { v.held = 0; v.sustained = 1; }
      else keyRelease(v);
    }
  }

  // ---------------------------------------------------------------- host disk access
  int diskInsert(const uint8_t* img, size_t len, bool wp) {
    if (ds == DS_RUN || job == J_LOAD || job == J_SAVE || job == J_AKAI) diskFail(nullptr, false);
    return disk.insert(img, (uint32_t)len, wp);
  }
  void diskEject() {
    if (ds == DS_RUN && (job == J_LOAD || job == J_AKAI || job == J_SAVE)) diskFail("Err", false);
    disk.eject();
  }
  int diskPutSample(const float* L, const float* R, int frames, double rate, const char* name) {
    (void)name;   // the S20 file system numbers files; the Disk API takes no name
    if (!diskS20()) return -1;
    if (disk.writeProtected()) return -3;
    if (frames <= 0 || !L) return -4;
    uint32_t fs = 32000; bool keep = false;
    for (int k = 0; k < 3; ++k) { double f = k == 0 ? 32000 : (k == 1 ? 16000 : 8000); if (fabsd(rate - f) < 0.5) { keep = true; fs = (uint32_t)f; } }
    if (!keep) fs = 32000;
    bool st = R != nullptr;
    uint32_t outFrames = keep ? (uint32_t)frames : (uint32_t)((double)frames * 32000.0 / rate);
    if (outFrames == 0) return -4;
    uint64_t bytes = SAMPLE_HDR + (uint64_t)outFrames * (st ? 4 : 2);
    if (bytes > disk.freeBytes()) return -2;
    Bank tmp; tmp.has = 1; tmp.fs = fs; tmp.stereo = st; tmp.frames = outFrames; tmp.start = 0; tmp.length = outFrames; tmp.loop = outFrames;
    uint8_t hdr[SAMPLE_HDR]; mset(hdr, 0, SAMPLE_HDR);
    hdr[0] = 'S'; hdr[1] = '2'; hdr[2] = '0'; hdr[3] = 'S'; wr16(hdr + 4, 1); bankRec(hdr + 8, tmp);
    if (!disk.beginWrite(FK_SAMPLE, 1)) return -2;
    if (disk.write(hdr, SAMPLE_HDR) < SAMPLE_HDR) { disk.endWrite(false); return -2; }
    uint32_t sn = 0, produced = 0; int inPos = 0;
    auto q = [](float x) { float y = x * 32768.f; int v = (int)(y >= 0 ? y + 0.5f : y - 0.5f); return v > 32767 ? 32767 : (v < -32768 ? -32768 : v); };
    auto emit = [&](float l, float r) {
      int a = q(l); stage[sn++] = (uint8_t)a; stage[sn++] = (uint8_t)(a >> 8);
      if (st) { int b = q(r); stage[sn++] = (uint8_t)b; stage[sn++] = (uint8_t)(b >> 8); }
      ++produced;
      if (sn >= 8000) { disk.write(stage, sn); sn = 0; }
    };
    if (keep) { for (int i = 0; i < frames; ++i) emit(L[i], st ? R[i] : 0.f); }
    else {
      double fp = rate < 32000 ? rate * 0.453125 : 14500, fst = rate < 32000 ? rate * 0.5 : 16000;
      auxRS.design(rate, 32000, fp, fst);
      while (produced < outFrames) {
        float l = inPos < frames ? L[inPos] : 0.f, r = (st && inPos < frames) ? R[inPos] : 0.f;
        ++inPos;
        auxRS.push(l, r);
        while (auxRS.ready() && produced < outFrames) { float a, b; auxRS.compute(a, b); auxRS.advance(); emit(a, b); }
        if (inPos > frames + 2 * RS_TMAX + 16) break;
      }
      while (produced < outFrames) emit(0, 0);
    }
    if (sn) disk.write(stage, sn);
    return disk.endWrite(false);
  }

  // ---------------------------------------------------------------- snapshot
  size_t snapshotSize() { srcBegin(FK_ALL, 0); return 16 + (size_t)srcTotal + 16; }
  size_t snapshotSave(uint8_t* out, size_t max) {
    srcBegin(FK_ALL, 0);
    size_t need = 16 + (size_t)srcTotal + 16;
    if (!out || max < need) return 0;
    out[0] = 'S'; out[1] = '2'; out[2] = '0'; out[3] = 'M'; wr32(out + 4, 1); wr32(out + 8, (uint32_t)srcTotal); wr32(out + 12, 0);
    srcRead(out + 16, 0, (uint32_t)srcTotal);
    uint8_t* x = out + 16 + srcTotal; mset(x, 0, 16);
    wr32(x, tapTempo10); x[4] = (uint8_t)editBank; x[5] = (uint8_t)lastPlayed; x[6] = recFs; x[7] = recStereo; x[8] = recTrig;
    return need;
  }
  int snapshotLoad(const uint8_t* d, size_t len) {
    if (!d || len < 32 || mcmp(d, "S20M", 4) != 0) return -1;
    uint32_t all = rd32(d + 8);
    if ((size_t)all + 32 > len) return -1;
    // check memory before touching anything
    if (all < ALL_HDR || mcmp(d + 16, "S20A", 4) != 0) return -1;
    uint64_t total = 0; uint16_t m = (uint16_t)rd16(d + 16 + 6);
    for (int b = 0; b < NBANK; ++b) if (m & (1u << b)) { const uint8_t* r = d + 16 + 48 + BANK_REC * b; total += (uint64_t)rd32(r + 8) * (r[4] ? 2 : 1); }
    if (total > ramWords) return -2;
    if (job != J_NONE) { diskFail(nullptr, false); job = J_NONE; }
    if (recBank >= 0) stopRecording(false);
    if (mode == M_SEQ) leaveSeq();
    mode = M_PLAY; inActive = false; ds = DS_IDLE; stutterBank = -1;
    killAllVoices();
    sinkBegin(FK_ALL, 0, 0);
    int r = sinkConsume(d + 16, all);
    if (r != 1) { sinkAbort(); return -3; }
    sinkFinish();
    const uint8_t* x = d + 16 + all;
    tapTempo10 = rd32(x); if (tapTempo10 < 1) tapTempo10 = 1200;
    editBank = x[4] & 15; lastPlayed = x[5] & 15; recFs = (uint8_t)(x[6] % 3); recStereo = x[7] ? 1 : 0; recTrig = (uint8_t)clampv<int>(x[8], 0, 100);
    snapshotLoaded = true;
    renderPanel();
    return 0;
  }

  // ---------------------------------------------------------------- state
  enum { SS_STANDBY = 0, SS_WAIT, SS_ARMED, SS_REC };
  enum { SQ_IDLE = 0, SQ_RECSTBY, SQ_REC, SQ_PLAY };
  bool seqRecArm, seqRecAdj, seqHoldPlay; uint32_t seqRecPressMs;
  enum { DS_IDLE = 0, DS_LIST, DS_CONFIRM, DS_RUN, DS_CON, DS_SAVETYPE, DS_SAVEGO, DS_SAVEFULL, DS_SAVECLEA, DS_DFLP,
         DS_FMTSTAT, DS_FMTTYPE, DS_FMTGO, DS_FMTRUN, DS_FMTBLANK };
  enum { J_NONE = 0, J_LOAD, J_AKAI, J_SAVE, J_FORMAT, J_FMTBLANK, J_RESAMPLE };

  // memory
  int simm = 0; uint32_t ramWords = WORDS_STD, used = 0;
  int16_t* ram = nullptr; uint8_t* diskBuf = nullptr;
  Bank bank[NBANK];
  Voice voice[NVOICE]; uint32_t ageCounter = 0;
  // clocks
  bool powered = false, booting = false;
  uint32_t msNow = 0; uint64_t t32 = 0; int subTick = 0;
  double hostRate = 48000;
  // DSP
  Resampler outRS, inRS, auxRS, dec2, dec4;
  float hpA = 0.999f, hpXl = 0, hpXr = 0, hpYl = 0, hpYr = 0;
  float volTarget = 1.f, volCur = 1.f, volSmoothA = 0.99f, mainKnob = 1.f, recKnob = 0.8333333f, recGain = 1.f;
  float fifoL[256], fifoRr[256]; uint32_t fifoR = 0, fifoW = 0;
  bool inActive = false;
  // panel / UI
  uint8_t kheld[S20K_COUNT] = {};
  uint8_t perfHeld[NSRC][S20K_COUNT] = {};
  int mode = M_PLAY;
  uint8_t msg[4] = {}; bool msgBlink = false; uint32_t msgUntil = 0, driveUntil = 0;
  uint8_t pDisp[4] = {}; uint32_t pLeds = 0, pSerial = 0;
  int pmFirst = -1, pmDir = 1; bool pmFast = false; uint32_t pmPress = 0, pmNext = 0;
  int editBank = 0, lastPlayed = 0, curCol = 0, curRow = 0; uint8_t discardSel = 0;
  // globals
  int8_t midiTranspose = 0; uint8_t masterTune = 0, pchCh = 0, noteAssign = 0, baseNote = 36, thru = 0, program = 1;
  int16_t masterTempo10 = 0;
  uint8_t cc7[16] = {}, sustain[16] = {}; float bendv[16] = {};
  // tap / stutter
  uint32_t tapT[5] = {}; int tapN = 0; uint32_t tapTempo10 = 1200; int stutterBank = -1; uint64_t stutterNext = 0;
  // sampling
  int sampState = SS_STANDBY, recBank = -1, pendBank = -1; uint8_t recFs = 0, recStereo = 0, recTrig = 0;
  bool recEntryPress = false, recFsChanged = false; int recPressState = 0; uint32_t recPressMs = 0;
  int meterPeak = 0; double meterDb = -100, holdDb = -100; uint32_t holdUntil = 0, lastAboveMs = 0; bool lastAboveValid = false;
  // resample job
  int job = J_NONE, resBank = -1; uint32_t resSrcFrames = 0, resOutFrames = 0, resPos = 0, resHeadFrames = 0; int16_t* resHead = nullptr;
  // sequencer
  SeqEvent* trk[4] = {}; uint32_t tn[4] = {}; uint32_t playIdx[4] = {};
  int seqState = SQ_IDLE, recTrack = 0; uint8_t playSel = 0, delTrack = 0, playMask = 0; uint32_t seqStart = 0;
  bool punchOn = false; uint8_t punchBank = 0; int punchTrack = 0; uint32_t punchStart = 0;
  // disk
  Disk disk; bool fastDisk = false; DiskEntry* ents = nullptr; int nEnt = 0;
  int ds = DS_IDLE, dsOp = 0, dsSel = 0, dsDest = 0, dsPart = 1, savePart = 1, fmtStat = 0; uint8_t saveType = 0;
  bool saveClear = false, fmtHd = true, snapshotLoaded = false; uint32_t fmtEnd = 0; double diskAcc = 0;
  DiskEntry curEnt = {}; AkaiSample akai = {}; uint32_t akaiPos = 0;
  uint8_t* stage = nullptr;
  // payload source
  uint8_t srcKind = 0, srcBank = 0; uint8_t srcHdr[ALL_HDR] = {}; uint8_t srcSeqHdr[SEQ_HDR] = {};
  uint32_t srcHdrLen = 0, srcSeqLen = 0, srcBankBytes[NBANK] = {}; uint64_t srcTotal = 0, srcPos = 0;
  // payload sink
  uint8_t skKind = 0, skSrcBank = 0, skDest = 0; int skStage = 0; uint32_t skHdrNeed = 0, skHdrHave = 0;
  uint8_t skHdr[1024] = {}; uint32_t skSeqTotal = 0, skSeqHave = 0; uint8_t skSeqBuf[SEQ_HDR] = {}; uint32_t skEvN[4] = {};
  uint32_t skEvIdx = 0; uint8_t skEv[8] = {}; int skEvHave = 0; bool skLoadSeq = false;
  uint16_t skMask = 0; uint32_t skFrames[NBANK] = {}, skFs[NBANK] = {}; uint8_t skStereo[NBANK] = {};
  int skCur = -1, skStore = -1; uint64_t skLeft = 0; uint32_t skWord = 0; int skOdd = 0; uint8_t skLo = 0;
  // MIDI
  uint8_t midiRs = 0, midiD[2] = {}; int midiNd = 0, sysLeft = 0; bool inSysex = false;
  uint8_t* midiOutBuf = nullptr; uint32_t moR = 0, moW = 0;
};

} // namespace s20
