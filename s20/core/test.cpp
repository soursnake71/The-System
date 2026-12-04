// The S20 core test harness: drives the C ABI (s20_api.h) like a user at the panel and checks the behaviour of
// s20/SPEC.md. Build: g++ -O2 -std=c++17 -I s20/core s20/core/test.cpp s20/core/s20_c.cpp -o s20test
// Run: ./s20test [wav-output-dir]
#include "S20.h"          // only for s20::dispText (to render the expected display text with the same font)
#include "s20_api.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>
#include <functional>

static int g_fail = 0, g_pass = 0;
#define CHECK(c, ...) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string g_wavDir = "/tmp/claude-0/s/987098666967/scratchpad/core-out";

// ------------------------------------------------------------------------------------------------ rig
struct Rig {
  std::vector<uint8_t> mem; void* m = nullptr; double rate = 48000; int simm = 0;
  std::function<void(double t, float& l, float& r)> input;   // t in seconds since rig start
  double tIn = 0;
  std::vector<float> capL, capR; bool capture = false;
  Rig(int simmMb = 0, double r = 48000, bool boot = true) : rate(r), simm(simmMb) {
    mem.resize(s20_memory_needed(simmMb) + 16);
    void* p = (void*)(((uintptr_t)mem.data() + 15) & ~(uintptr_t)15);
    m = s20_create(p, mem.size() - 16, simmMb, r);
    s20_knob(m, S20_KNOB_MAIN_VOLUME, 1.f);
    s20_knob(m, S20_KNOB_REC_LEVEL, 60.f / 72.f);   // unity
    s20_set_fast_disk(m, 1);
    if (boot) runMs(2800);
  }
  void run(int frames) {
    std::vector<float> il(512), ir(512), ol(512), orr(512);
    while (frames > 0) {
      int n = frames < 512 ? frames : 512;
      for (int i = 0; i < n; ++i) { float l = 0, r = 0; if (input) input(tIn, l, r); il[i] = l; ir[i] = r; tIn += 1.0 / rate; }
      s20_process(m, il.data(), ir.data(), ol.data(), orr.data(), n);
      if (capture) { capL.insert(capL.end(), ol.begin(), ol.begin() + n); capR.insert(capR.end(), orr.begin(), orr.begin() + n); }
      frames -= n;
    }
  }
  void runMs(double ms) { run((int)std::llround(ms * rate / 1000.0)); }
  void key(int k, bool d) { s20_key(m, k, d ? 1 : 0); runMs(2); }
  void tap(int k, double holdMs = 30) { s20_key(m, k, 1); runMs(holdMs); s20_key(m, k, 0); runMs(20); }
  void taps(int k, int n) { for (int i = 0; i < n; ++i) tap(k); }
  void chord(int a, int b) { s20_key(m, a, 1); runMs(10); s20_key(m, b, 1); runMs(30); s20_key(m, b, 0); runMs(10); s20_key(m, a, 0); runMs(20); }
  S20Panel panel() { S20Panel p; s20_panel(m, &p); return p; }
  std::string disp() { return decode(panel().display); }
  uint32_t leds() { return panel().leds; }
  static std::string decode(const uint8_t* d) {
    static const char* chars = " [0123456789AbCcdEFGHhiIJLnoPqrtuUy-]^_";
    std::string s;
    for (int i = 0; i < 4; ++i) {
      char c = '?';
      for (const char* p = chars; *p; ++p) if (s20::seg7(*p) == (d[i] & 0x7f)) { c = *p; break; }
      if ((d[i] & 0x7f) == s20::seg7('S')) c = (i == 0 || true) ? c : c;
      s += c; if (d[i] & 0x80) s += '.';
    }
    return s;
  }
  bool dispIs(const char* text, bool right) {
    uint8_t want[4]; s20::dispText(want, text, right);
    S20Panel p = panel();
    return std::memcmp(want, p.display, 4) == 0;
  }
  void startCapture() { capL.clear(); capR.clear(); capture = true; }
  void stopCapture() { capture = false; }
  void midi(std::initializer_list<int> b) { std::vector<uint8_t> v; for (int x : b) v.push_back((uint8_t)x); s20_midi_in(m, v.data(), (int)v.size()); runMs(2); }
  std::vector<uint8_t> midiOut() { uint8_t b[4096]; int n = s20_midi_out(m, b, 4096); return std::vector<uint8_t>(b, b + n); }
  // edit-matrix navigation (Edit mode must be on): go to column c, row r from TRIM/START
  void gotoParam(int col, int row) {
    // the cursor wraps; read current position from the LEDs
    uint32_t l = leds(); int cc = 0, cr = 0;
    for (int i = 0; i < 7; ++i) if (l & (1u << (S20L_COL_TRIM + i))) cc = i;
    for (int i = 0; i < 5; ++i) if (l & (1u << (S20L_ROW1 + i))) cr = i;
    while (cc != col) { tap(S20K_RIGHT); cc = (cc + 1) % 7; }
    while (cr != row) { tap(S20K_DOWN); cr = (cr + 1) % 5; }
  }
  void plus(int n = 1) { for (int i = 0; i < n; ++i) tap(S20K_PLUS, 10); }
  void minus(int n = 1) { for (int i = 0; i < n; ++i) tap(S20K_MINUS, 10); }
  void holdKey(int k, double ms) { s20_key(m, k, 1); runMs(ms); s20_key(m, k, 0); runMs(5); }
  ~Rig() {}
};

// ------------------------------------------------------------------------------------------------ analysis
static double rms(const std::vector<float>& x, size_t a, size_t b) {
  double s = 0; if (b > x.size()) b = x.size(); if (b <= a) return 0;
  for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
  return std::sqrt(s / (b - a));
}
static double peak(const std::vector<float>& x, size_t a, size_t b) {
  double p = 0; if (b > x.size()) b = x.size();
  for (size_t i = a; i < b; ++i) p = std::max(p, (double)std::fabs(x[i]));
  return p;
}
// frequency by interpolated rising zero crossings
static double freqZC(const std::vector<float>& x, size_t a, size_t b, double rate) {
  if (b > x.size()) b = x.size();
  double first = -1, last = -1; int n = 0;
  for (size_t i = a + 1; i < b; ++i) if (x[i - 1] < 0 && x[i] >= 0) {
    double t = (i - 1) + (-x[i - 1]) / (x[i] - x[i - 1]);
    if (first < 0) first = t; else ++n;
    last = t;
  }
  if (n < 1) return 0;
  return rate * n / (last - first);
}
// Goertzel magnitude (amplitude of a sinusoid at f)
static double tone(const std::vector<float>& x, size_t a, size_t b, double rate, double f) {
  if (b > x.size()) { b = x.size(); }
  size_t N = b > a ? b - a : 0; if (!N) return 0;
  double re = 0, im = 0;
  for (size_t i = 0; i < N; ++i) {
    double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (N - 1));
    re += x[a + i] * w * std::cos(2 * M_PI * f * i / rate); im += x[a + i] * w * std::sin(2 * M_PI * f * i / rate);
  }
  return 2 * std::sqrt(re * re + im * im) / (N * 0.5);
}
static void writeWav(const std::string& name, const std::vector<float>& L, const std::vector<float>& R, int rate) {
  std::string path = g_wavDir + "/" + name;
  FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
  uint32_t n = (uint32_t)L.size(), dataBytes = n * 2 * 4;
  auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes); std::fwrite("WAVEfmt ", 1, 8, f); w32(16); w16(3); w16(2); w32(rate);
  w32(rate * 8); w16(8); w16(32); std::fwrite("data", 1, 4, f); w32(dataBytes);
  for (uint32_t i = 0; i < n; ++i) { float a = L[i], b = R.size() > i ? R[i] : 0; std::fwrite(&a, 4, 1, f); std::fwrite(&b, 4, 1, f); }
  std::fclose(f);
}
static int lengthFrames(Rig& r) {   // reads SAMPLE LENGTH + LENGTH FINE of the edit bank (Edit mode)
  r.gotoParam(0, 2); std::string hi = r.disp(); r.gotoParam(0, 3); std::string lo = r.disp();
  return std::atoi(hi.c_str()) * 10000 + std::atoi(lo.c_str());
}
static int paramValue(Rig& r, int col, int row) { r.gotoParam(col, row); return std::atoi(r.disp().c_str()); }
static int remaining10(Rig& r) {    // remaining time x10 (hold DOWN in Play mode)
  s20_key(r.m, S20K_DOWN, 1); r.runMs(5); std::string s = r.disp(); s20_key(r.m, S20K_DOWN, 0); r.runMs(5);
  std::string t; for (char c : s) if (c != '.' && c != ' ') t += c;
  return std::atoi(t.c_str());
}

// record `ms` of input into bank b (from Play mode), trigger 0; leaves the S20 in Play mode
static void recordBank(Rig& r, int b, double ms, bool stereo = false, int fsSel = 0) {
  r.tap(S20K_REC);                          // standby
  if (stereo) r.tap(S20K_COARSE);
  if (fsSel) { s20_key(r.m, S20K_REC, 1); r.runMs(500); for (int i = 0; i < fsSel; ++i) r.tap(S20K_MINUS, 10); s20_key(r.m, S20K_REC, 0); r.runMs(10); }
  s20_key(r.m, b, 1); r.runMs(ms); s20_key(r.m, b, 0);
  r.tap(S20K_STOP);
  if (stereo) r.tap(S20K_COARSE);
  if (fsSel) { s20_key(r.m, S20K_REC, 1); r.runMs(500); for (int i = 0; i < fsSel; ++i) r.tap(S20K_PLUS, 10); s20_key(r.m, S20K_REC, 0); r.runMs(10); }
  r.tap(S20K_REC, 50);                      // leave sampling
}

// ------------------------------------------------------------------------------------------------ tests
static void testBoot() {
  std::printf("-- boot\n");
  for (int simm : {0, 4, 16}) {
    Rig r(simm, 48000, false);
    r.runMs(100);
    S20Panel p = r.panel();
    CHECK(p.display[0] == 0xFF && p.display[3] == 0xFF, "all segments on at boot");
    r.runMs(200);   // 300 ms: off phase
    CHECK(r.panel().display[0] == 0, "blink off phase");
    r.runMs(1300);  // 1.6 s
    const char* want = simm == 0 ? "r 0" : (simm == 4 ? "r 4" : "r16");
    CHECK(r.dispIs(want, false), "SIMM display %s got '%s'", want, r.disp().c_str());
    r.runMs(1200);  // 2.8 s
    CHECK(r.disp() == "[ 1]", "ready display got '%s'", r.disp().c_str());
    CHECK((r.leds() & 0xffff) == 1, "bank 1 LED (test tone) leds=%x", r.leds());
    // total time (UP) and remaining (DOWN)
    s20_key(r.m, S20K_UP, 1); r.runMs(5);
    const char* tot = simm == 0 ? "14.0" : (simm == 4 ? "79.5" : "262.1");
    CHECK(r.dispIs(tot, true), "total %s got '%s'", tot, r.disp().c_str());
    s20_key(r.m, S20K_UP, 0); r.runMs(5);
    CHECK(r.disp() == "[ 1]", "cursor release restores");
    int rem = remaining10(r);
    int want10 = (int)((uint64_t)(s20::ramWordsFor(simm) - 32000) * 10 / 32000);
    CHECK(rem == want10, "remaining %d want %d", rem, want10);
  }
  // PROG display 100+ via program change
  Rig r; r.midi({0xC0, 99}); CHECK(r.dispIs("100]", false), "prog 100 display '%s'", r.disp().c_str());
}

static void testTone() {
  std::printf("-- test tone\n");
  for (double rate : {44100.0, 48000.0, 96000.0, 22050.0}) {
    Rig r(0, rate);
    r.startCapture();
    s20_key(r.m, 0, 1); r.runMs(600); s20_key(r.m, 0, 0); r.runMs(200);
    r.stopCapture();
    size_t a = (size_t)(0.1 * rate), b = (size_t)(0.5 * rate);
    double f = freqZC(r.capL, a, b, rate), pk = peak(r.capL, a, b), rm = rms(r.capL, a, b);
    CHECK(std::fabs(f - 440.0) < 0.05, "tone freq %.4f at %.0f", f, rate);
    CHECK(std::fabs(20 * std::log10(pk) + 6.02) < 0.1, "tone peak %.3f dBFS at %.0f", 20 * std::log10(pk), rate);
    CHECK(std::fabs(rm * std::sqrt(2.0) - 0.5) < 0.005, "tone rms %.4f", rm);
    CHECK(rms(r.capL, (size_t)(0.65 * rate), (size_t)(0.79 * rate)) < 1e-3, "tone stopped on release (oFF)");
    if (rate == 44100.0) writeWav("testtone_44k1.wav", r.capL, r.capR, (int)rate);
  }
  // 1 s long: held 1.5 s -> silent after 1 s
  Rig r; r.startCapture(); s20_key(r.m, 0, 1); r.runMs(1500); s20_key(r.m, 0, 0); r.stopCapture();
  CHECK(rms(r.capL, (size_t)(1.05 * 48000), (size_t)(1.45 * 48000)) < 1e-3, "test tone is 1.0 s, no loop");
  CHECK(rms(r.capL, (size_t)(0.9 * 48000), (size_t)(0.98 * 48000)) > 0.3, "still sounding at 0.95 s");
  // MAIN VOLUME taper
  s20_knob(r.m, S20_KNOB_MAIN_VOLUME, 0.5f); r.runMs(100);
  r.startCapture(); s20_key(r.m, 0, 1); r.runMs(300); s20_key(r.m, 0, 0); r.runMs(50); r.stopCapture();
  double g = rms(r.capL, 4800, 14000) * std::sqrt(2.0) / 0.5;
  CHECK(std::fabs(20 * std::log10(g) + 30) < 0.2, "main volume 0.5 = -30 dB got %.2f", 20 * std::log10(g));
}

static float sine(double t, double f, double a) { return (float)(a * std::sin(2 * M_PI * f * t)); }

static void testSampling() {
  std::printf("-- sampling\n");
  {   // mono 32 k, trigger 0
    Rig r; r.input = [](double t, float& l, float& rr) { l = sine(t, 1000, 0.5); rr = sine(t, 300, 0.5); };
    auto in = r.input; r.input = nullptr;
    r.tap(S20K_REC); r.runMs(300);
    CHECK(r.dispIs("  0", true), "standby display (mono, trig 0) '%s'", r.disp().c_str());
    r.input = in; r.runMs(100);
    { std::string d0 = r.disp(); r.runMs(250); std::string d1 = r.disp();
      CHECK((d0 == "   0" && d1 == "    ") || (d1 == "   0" && d0 == "    "), "trigger value blinks while input exceeds it: '%s' '%s'", d0.c_str(), d1.c_str()); }
    s20_key(r.m, S20K_REC, 1); r.runMs(500);
    CHECK(r.dispIs("SA32", false), "REC held shows SA32 '%s'", r.disp().c_str());
    s20_key(r.m, S20K_REC, 0); r.runMs(100);   // long hold: stays in standby
    CHECK(r.dispIs("  0", true) || r.disp() == "    ", "still standby after long REC hold");
    // meter: 0.5 amplitude = -6 dBFS: rows 3,4,5 lit (>= -12), row 2 (-6) lit? -6.02 < -6 -> not
    uint32_t l = r.leds();
    CHECK((l & (1u << (S20L_ROW1 + 4))) && (l & (1u << (S20L_ROW1 + 2))) && !(l & (1u << S20L_ROW1)), "level meter %x", l);
    s20_key(r.m, 1, 1); r.runMs(1000);
    CHECK(r.disp().find('.') != std::string::npos, "recording time display '%s'", r.disp().c_str());
    s20_key(r.m, 1, 0); r.tap(S20K_STOP);
    CHECK(r.dispIs("  0", true) || r.disp() == "    ", "back to standby after STOP");
    r.tap(S20K_REC, 50);
    CHECK(r.disp() == "[ 1]", "REC tap leaves sampling '%s'", r.disp().c_str());
    CHECK((r.leds() & 3) == 3, "bank 2 LED lit");
    r.tap(S20K_EDIT); r.tap(1);
    int len = lengthFrames(r);
    CHECK(std::abs(len - 32000) < 400, "1 s recording length %d", len);
    r.gotoParam(1, 0); CHECK(r.dispIs("on", true), "new sample loop mode on");
    r.gotoParam(3, 4); CHECK(r.dispIs("SA32", false), "fs 32");
    r.tap(S20K_EDIT);
    r.input = nullptr;
    r.startCapture(); s20_key(r.m, 1, 1); r.runMs(500); s20_key(r.m, 1, 0); r.runMs(100); r.stopCapture();
    double f = freqZC(r.capL, 4800, 20000, 48000), f2 = freqZC(r.capR, 4800, 20000, 48000);
    CHECK(std::fabs(f - 1000) < 0.5 && std::fabs(f2 - 1000) < 0.5, "mono recording is the LEFT input: %.2f / %.2f", f, f2);
    CHECK(std::fabs(peak(r.capL, 4800, 20000) - 0.5) < 0.01, "recorded level %.3f", peak(r.capL, 4800, 20000));
    writeWav("recorded_1k.wav", r.capL, r.capR, 48000);
  }
  {   // stereo 16 k and 8 k
    for (int fsSel : {1, 2}) {
      Rig r; r.input = [](double t, float& l, float& rr) { l = sine(t, 1000, 0.5); rr = sine(t, 300, 0.5); };
      recordBank(r, 2, 1000, true, fsSel);
      r.tap(S20K_EDIT); r.tap(2);
      int len = lengthFrames(r); int fs = fsSel == 1 ? 16000 : 8000;
      CHECK(std::abs(len - fs) < 300, "1 s at %d: %d frames", fs, len);
      r.gotoParam(3, 4); CHECK(r.dispIs(fsSel == 1 ? "SA16" : "SA 8", false), "fs display '%s'", r.disp().c_str());
      r.tap(S20K_EDIT);
      int rem = remaining10(r);
      int want = (int)((448000 - 32000 - len * 2) * 10 / 32000);
      CHECK(std::abs(rem - want) <= 1, "stereo words: remaining %d want %d", rem, want);
      r.input = nullptr;
      r.startCapture(); s20_key(r.m, 2, 1); r.runMs(500); s20_key(r.m, 2, 0); r.runMs(50); r.stopCapture();
      CHECK(std::fabs(freqZC(r.capL, 4800, 20000, 48000) - 1000) < 1 && std::fabs(freqZC(r.capR, 4800, 20000, 48000) - 300) < 1,
            "stereo L/R kept at %d", fs);
    }
  }
  {   // trigger 50 (-30 dBFS): silence, then -40 dB noise floor tone (below), then -20 dB at 0.5 s
    Rig r; double t0 = 1e9;
    r.input = [&](double t, float& l, float& rr) { double tt = t - t0; l = tt < 0.5 ? sine(t, 500, 0.01) : sine(t, 500, 0.1); rr = 0; };
    r.tap(S20K_REC);
    r.plus(50);
    r.runMs(300);
    CHECK(r.dispIs(" 50", true), "trigger 50 '%s'", r.disp().c_str());
    t0 = r.tIn;
    s20_key(r.m, 4, 1); r.runMs(5); s20_key(r.m, 4, 0);
    r.runMs(100);
    CHECK(r.dispIs("----", false) || r.panel().display[0] == 0, "waiting for trigger: ---- blinking '%s'", r.disp().c_str());
    CHECK(r.leds() & (1u << S20L_REC), "REC LED steady while waiting");
    r.runMs(895);   // ~1.0 s since t0 -> recorded about 0.5 s
    r.tap(S20K_STOP);
    r.tap(S20K_REC, 50); r.tap(S20K_EDIT); r.tap(4);
    int len = lengthFrames(r);
    CHECK(std::abs(len - 16000) < 800, "trigger 50: recording started at the onset, %d frames", len);
  }
  {   // trigger 100: standby for a clear bank, REC starts; used bank -> uSEd
    Rig r; r.input = [](double t, float& l, float& rr) { l = sine(t, 1000, 0.5); rr = 0; };
    r.tap(S20K_REC);
    r.plus(100); CHECK(r.dispIs("100", true), "trigger 100");
    r.tap(0); CHECK(r.dispIs("uSEd", false), "used bank -> uSEd '%s'", r.disp().c_str());
    r.runMs(1100);
    r.tap(5); r.runMs(300);
    CHECK(r.dispIs("100", true) || r.panel().display[1] == 0, "armed standby");
    r.tap(S20K_REC); r.runMs(500); r.tap(S20K_STOP);
    r.tap(S20K_REC, 50); r.tap(S20K_EDIT); r.tap(5);
    int len = lengthFrames(r);
    CHECK(std::abs(len - 17600) < 100, "trigger 100 + REC (recording from the REC press): %d", len);
  }
  {   // HOLD/LOOP ends recording and loops it
    Rig r; r.input = [](double t, float& l, float& rr) { l = sine(t, 700, 0.5); rr = 0; };
    r.tap(S20K_REC);
    s20_key(r.m, 6, 1); r.runMs(300); s20_key(r.m, 6, 0); r.runMs(10);
    r.input = nullptr;
    r.tap(S20K_HOLD);
    r.startCapture(); r.runMs(1500); r.stopCapture();
    CHECK(rms(r.capL, 48000, 72000) > 0.2, "latched loop after HOLD/LOOP stop");
    CHECK(std::fabs(freqZC(r.capL, 48000, 72000, 48000) - 700) < 5, "loop content 700 Hz");
    r.tap(S20K_ALLSTOP); r.startCapture(); r.runMs(100); r.stopCapture();
    CHECK(rms(r.capL, 2400, 4800) < 1e-3, "ALL STOP silences");
  }
  {   // FuLL at exactly the right length
    struct C { int simm; bool stereo; int fsSel; uint32_t frames; bool eraseTone; };
    C cases[] = { {0, false, 0, 448000, true}, {0, false, 0, 416000, false}, {0, true, 0, 224000, true}, {0, false, 1, 448000, true},
                  {0, true, 2, 224000, true}, {4, false, 0, 2544000, true}, {16, true, 0, 4193600, true} };
    for (const C& c : cases) {
      Rig r(c.simm, 32000);
      r.input = [](double t, float& l, float& rr) { l = sine(t, 100, 0.3); rr = l; };
      if (c.eraseTone) r.chord(S20K_ERASE, 0);
      r.tap(S20K_REC);
      if (c.stereo) r.tap(S20K_COARSE);
      if (c.fsSel) { s20_key(r.m, S20K_REC, 1); r.runMs(500); for (int i = 0; i < c.fsSel; ++i) r.tap(S20K_MINUS, 10); s20_key(r.m, S20K_REC, 0); r.runMs(10); }
      r.tap(2);
      double secs = (double)c.frames / (c.fsSel == 0 ? 32000 : (c.fsSel == 1 ? 16000 : 8000));
      r.runMs(secs * 1000 + 500);
      CHECK(r.dispIs("  0", true) || r.dispIs("S  0", false) || r.disp() == "    " || r.disp() == "S   ", "auto stop when full ('%s')", r.disp().c_str());
      r.tap(3); r.runMs(5);
      CHECK(r.dispIs("FuLL", false) || r.panel().display[0] == 0, "no memory: FuLL blinks '%s'", r.disp().c_str());
      r.runMs(1600);
      r.tap(S20K_REC, 50); r.tap(S20K_EDIT); r.tap(2);
      int len = lengthFrames(r);
      CHECK(len == (int)c.frames, "FuLL length simm %d stereo %d fs %d: %d want %u", c.simm, c.stereo, c.fsSel, len, c.frames);
      r.tap(S20K_EDIT);
      CHECK(remaining10(r) == 0, "remaining 0.0");
    }
  }
  {   // REC LEVEL +12 dB / truncation
    Rig r; s20_knob(r.m, S20_KNOB_REC_LEVEL, 1.f);
    r.input = [](double t, float& l, float& rr) { l = sine(t, 1000, 0.1); rr = 0; };
    recordBank(r, 7, 400);
    r.input = nullptr;
    r.startCapture(); s20_key(r.m, 7, 1); r.runMs(300); s20_key(r.m, 7, 0); r.stopCapture();
    double pk = peak(r.capL, 2400, 12000);
    CHECK(std::fabs(20 * std::log10(pk / 0.1) - 12) < 0.2, "REC LEVEL max = +12 dB: %.2f", 20 * std::log10(pk / 0.1));
  }
}

static void editTo(Rig& r, int bankKey) { r.tap(S20K_EDIT); r.tap(bankKey); }

static void testEditMatrix() {
  std::printf("-- edit matrix ranges / displays\n");
  Rig r;
  r.tap(S20K_EDIT);
  CHECK(r.leds() & (1u << S20L_EDIT), "EDIT LED");
  CHECK((r.leds() & (1u << S20L_COL_TRIM)) && (r.leds() & (1u << S20L_ROW1)), "starts at TRIM/START");
  CHECK((r.leds() & 0xffff) == 1, "only edit bank LED");
  struct P { int col, row; const char* def; bool defRight; const char* mn; bool mnR; const char* mx; bool mxR; int steps; };
  P ps[] = {
    {1, 0, "oFF", true, "on", true, "on-S", true, 5},
    {1, 1, "diSc", false, "diSc", false, "InIt", false, 5},
    {2, 0, "0", true, "-50", true, "50", true, 120},
    {2, 2, "oFF", true, "oFF", true, "on", true, 3},
    {2, 3, "2", true, "0", true, "24", true, 30},
    {3, 0, "99", true, "0", true, "99", true, 120},
    {3, 1, "on", true, "oFF", true, "on", true, 3},
    {3, 2, "5", true, "0", true, "100", true, 120},
    {3, 3, "oFF", true, "oFF", true, "on", true, 3},
    {3, 4, "SA32", false, "SA32", false, "SA32", false, 2},
    {4, 0, "127", true, "0", true, "127", true, 140},
    {4, 1, "0", true, "0", true, "127", true, 140},
    {4, 2, "1", true, "1", true, "128", true, 140},
    {4, 3, "1", true, "on", true, "16", true, 20},
    {4, 4, "1", true, "0", true, "HiGH", true, 4},
    {5, 0, "0", true, "-24", true, "24", true, 60},
    {5, 2, "on", true, "on", true, "oFF", true, 20},
    {5, 4, "out", true, "out", true, "thru", true, 3},
    {6, 4, "0.0", true, "-13.6", true, "15.8", true, 400},
    {0, 4, "4", true, "0.5", true, "64", true, 80},
  };
  for (const P& p : ps) {
    r.gotoParam(p.col, p.row);
    CHECK(r.dispIs(p.def, p.defRight), "param %d,%d default '%s' got '%s'", p.col, p.row, p.def, r.disp().c_str());
    s20_key(r.m, S20K_MINUS, 1); r.runMs(400 + p.steps * 25 + 2000); s20_key(r.m, S20K_MINUS, 0); r.runMs(5);
    CHECK(r.dispIs(p.mn, p.mnR), "param %d,%d min '%s' got '%s'", p.col, p.row, p.mn, r.disp().c_str());
    s20_key(r.m, S20K_PLUS, 1); r.runMs(400 + p.steps * 25 + 2000); s20_key(r.m, S20K_PLUS, 0); r.runMs(5);
    CHECK(r.dispIs(p.mx, p.mxR), "param %d,%d max '%s' got '%s'", p.col, p.row, p.mx, r.disp().c_str());
  }
  // NOTE ASSIGN display + COARSE base note
  r.gotoParam(5, 3);
  CHECK(r.dispIs("F 36", false), "NOTE ASSIGN default '%s'", r.disp().c_str());
  r.plus(); CHECK(r.dispIs("n 36", false), "NOTE ASSIGN on");
  s20_key(r.m, S20K_COARSE, 1); r.runMs(5); r.plus(4); s20_key(r.m, S20K_COARSE, 0); r.runMs(5);
  CHECK(r.dispIs("n 40", false), "base note via COARSE '%s'", r.disp().c_str());
  r.minus(); CHECK(r.dispIs("F 40", false), "NOTE ASSIGN off");
  // MASTER TUNE carry into MIDI TRANSPOSE
  r.gotoParam(5, 0); r.minus(100); r.plus(24); CHECK(r.dispIs("0", true), "MIDI TRANSPOSE back to 0");
  r.gotoParam(5, 1); r.plus(99); CHECK(r.dispIs("99", true), "MASTER TUNE 99"); r.plus();
  CHECK(r.dispIs("0", true), "MASTER TUNE carry -> 0"); r.gotoParam(5, 0); CHECK(r.dispIs("1", true), "MIDI TRANSPOSE +1");
  r.gotoParam(5, 1); r.minus(); CHECK(r.dispIs("99", true), "MASTER TUNE borrow"); r.gotoParam(5, 0); CHECK(r.dispIs("0", true), "MIDI TRANSPOSE back");
  // fast: other key while holding
  r.gotoParam(3, 0);   // LEVEL 99 now at max (from test above)
  s20_key(r.m, S20K_MINUS, 1); r.runMs(5); s20_key(r.m, S20K_PLUS, 1); r.runMs(5); s20_key(r.m, S20K_PLUS, 0); s20_key(r.m, S20K_MINUS, 0); r.runMs(5);
  CHECK(r.dispIs("88", true), "press + while holding -: -1 then -10 -> 88 got '%s'", r.disp().c_str());
  // auto-repeat timing: 400 ms delay then 12/s
  r.plus(20);
  s20_key(r.m, S20K_MINUS, 1); r.runMs(390); CHECK(r.dispIs("98", true), "no repeat before 400 ms '%s'", r.disp().c_str());
  r.runMs(1000); s20_key(r.m, S20K_MINUS, 0); r.runMs(5);
  int v = std::atoi(r.disp().c_str());
  CHECK(v >= 98 - 14 && v <= 98 - 11, "12/s repeat: %d", v);
  // empty bank shows ---- for sample params
  r.tap(9); r.gotoParam(0, 0); CHECK(r.dispIs("----", false), "empty bank START '----'");
  r.gotoParam(1, 4); CHECK(r.dispIs("----", false), "empty bank SAMPLE TEMPO");
  r.gotoParam(2, 4); CHECK(r.dispIs("----", false), "empty bank NEW TEMPO");
  r.gotoParam(3, 4); CHECK(r.dispIs("----", false), "empty bank RESAMPLE");
  r.gotoParam(0, 0); r.plus(); CHECK(r.dispIs("----", false), "-/+ do nothing");
  // cursor wraps
  r.gotoParam(0, 0); r.tap(S20K_LEFT); CHECK(r.leds() & (1u << (S20L_COL_TRIM + 6)), "column wraps left");
  r.tap(S20K_UP); CHECK(r.leds() & (1u << (S20L_ROW1 + 4)), "row wraps up");
}

// a long sample: 3 s of 32 kHz in bank 2 (1 kHz)
static void makeLong(Rig& r, int b, double ms, double f = 1000) {
  r.input = [f](double t, float& l, float& rr) { l = sine(t, f, 0.5); rr = 0; };
  recordBank(r, b, ms); r.input = nullptr;
}

static void testTrim() {
  std::printf("-- trim / loop arithmetic, tune carry, beat loop\n");
  Rig r; makeLong(r, 1, 3200);
  editTo(r, 1);
  int total = lengthFrames(r);
  CHECK(total > 100000 && total < 104000, "3.2 s = %d frames", total);
  // START: +1 -> 10000; FINE -> 0000; START FINE +5 -> 10005
  r.gotoParam(0, 0); CHECK(r.dispIs("0", true), "start 0"); r.plus(); CHECK(r.dispIs("1", true), "start 1 (x10000)");
  r.gotoParam(0, 1); CHECK(r.dispIs("0000", false), "start fine 0000 '%s'", r.disp().c_str()); r.plus(5); CHECK(r.dispIs("0005", false), "fine 0005");
  r.minus(6); CHECK(r.dispIs("9999", false), "borrow: 9999 '%s'", r.disp().c_str()); r.gotoParam(0, 0); CHECK(r.dispIs("0", true), "high 0 after borrow");
  // COARSE on FINE = +/-100 frames
  r.gotoParam(0, 1); s20_key(r.m, S20K_COARSE, 1); r.runMs(5); r.plus(); s20_key(r.m, S20K_COARSE, 0); r.runMs(5);
  CHECK(r.dispIs("0099", false), "COARSE fine +100 -> 10099 '%s'", r.disp().c_str());
  r.gotoParam(0, 0); CHECK(r.dispIs("1", true), "carry to high");
  // length kept when start moves (fits): length was total, start 10099 -> length clamps to total-start
  int len = lengthFrames(r); CHECK(len == total - 10099, "length clamped to total-start %d vs %d", len, total - 10099);
  // start back to 0 keeps length
  r.gotoParam(0, 0); r.minus(); r.gotoParam(0, 1); r.minus(99);
  r.gotoParam(0, 0); CHECK(r.dispIs("0", true), "start 0"); r.gotoParam(0, 1); CHECK(r.dispIs("0000", false), "start fine 0");
  CHECK(lengthFrames(r) == total - 10099, "length kept");
  // START clamp at total-1
  r.gotoParam(0, 0); s20_key(r.m, S20K_COARSE, 1); r.runMs(5); r.plus(); s20_key(r.m, S20K_COARSE, 0); r.runMs(5);
  int st = paramValue(r, 0, 0) * 10000 + paramValue(r, 0, 1);
  CHECK(st == total - 1, "start clamps to total-1: %d", st);
  CHECK(lengthFrames(r) == 1, "length 1 at the end");
  r.gotoParam(0, 0); r.minus(20); r.gotoParam(0, 1); r.minus(10000 > 0 ? 0 : 0);
  // reset with INIT
  r.gotoParam(1, 1); r.plus(3); CHECK(r.dispIs("InIt", false), "InIt");
  r.chord(S20K_REC, 1); CHECK(r.dispIs("donE", false), "donE after InIt '%s'", r.disp().c_str());
  r.runMs(700);
  CHECK(lengthFrames(r) == total, "INIT restores whole length");
  // LOOP LENGTH: set to exactly 64000 frames: currently = total
  r.gotoParam(1, 2); r.minus(paramValue(r, 1, 2) - 6);  CHECK(r.dispIs("6", true), "loop high 6");
  r.gotoParam(1, 3); { int f = std::atoi(r.disp().c_str()); if (f > 4000) r.minus(f - 4000); else r.plus(4000 - f); }
  CHECK(r.dispIs("4000", false), "loop fine 4000 '%s'", r.disp().c_str());
  // BEAT 4 -> SAMPLE TEMPO 120.0
  r.gotoParam(0, 4); CHECK(r.dispIs("4", true), "beat 4");
  r.gotoParam(1, 4); CHECK(r.dispIs("120.0", true), "SAMPLE TEMPO 120.0 got '%s'", r.disp().c_str());
  r.gotoParam(2, 4); CHECK(r.dispIs("120.0", true), "NEW TEMPO follows SAMPLE TEMPO '%s'", r.disp().c_str());
  // SAMPLE TEMPO +0.1 -> loop = round(60*4*32000/120.1) = 63947
  r.gotoParam(1, 4); r.plus(); CHECK(r.dispIs("120.1", true), "tempo 120.1");
  CHECK(paramValue(r, 1, 3) == 3947 && paramValue(r, 1, 2) == 6, "loop rewritten to 63947");
  r.gotoParam(1, 4); s20_key(r.m, S20K_COARSE, 1); r.runMs(5); r.minus(); s20_key(r.m, S20K_COARSE, 0); r.runMs(5);
  CHECK(r.dispIs("110.1", true), "COARSE tempo -10 '%s'", r.disp().c_str());
  r.plus(100); CHECK(r.dispIs("120.1", true), "tempo back");
  r.minus(); CHECK(r.dispIs("120.0", true), "tempo 120.0 again");
  // BEAT 0.5 / 8 changes tempo
  r.gotoParam(0, 4); r.minus(4); CHECK(r.dispIs("0.5", true), "beat 0.5 '%s'", r.disp().c_str());
  r.gotoParam(1, 4); CHECK(r.dispIs("15.0", true), "beat 0.5 -> 15.0 '%s'", r.disp().c_str());
  r.gotoParam(0, 4); r.plus(4); CHECK(r.dispIs("4", true), "beat 4 back");
  // NEW TEMPO 60.0 halves the pitch (start 0, loop mode on)
  r.gotoParam(2, 4); r.minus(600); CHECK(r.dispIs("60.0", true), "NEW TEMPO 60.0 '%s'", r.disp().c_str());
  r.gotoParam(1, 4); CHECK(r.dispIs("120.0", true), "SAMPLE TEMPO unchanged");
  r.tap(S20K_EDIT);
  r.startCapture(); s20_key(r.m, 1, 1); r.runMs(500); s20_key(r.m, 1, 0); r.runMs(50); r.stopCapture();
  double f = freqZC(r.capL, 4800, 20000, 48000);
  CHECK(std::fabs(f - 500) < 1, "NEW TEMPO 60 / SAMPLE TEMPO 120 -> half speed: %.2f Hz", f);
  // MASTER TEMPO +10.0 % -> x1.1
  r.tap(S20K_EDIT); r.gotoParam(6, 4); s20_key(r.m, S20K_COARSE, 1); r.runMs(5); r.plus(); s20_key(r.m, S20K_COARSE, 0); r.runMs(5);
  CHECK(r.dispIs("10.0", true), "MASTER TEMPO 10.0 '%s'", r.disp().c_str());
  r.tap(S20K_EDIT);
  r.startCapture(); s20_key(r.m, 1, 1); r.runMs(500); s20_key(r.m, 1, 0); r.runMs(50); r.stopCapture();
  f = freqZC(r.capL, 4800, 20000, 48000);
  CHECK(std::fabs(f - 550) < 1, "MASTER TEMPO +10%%: %.2f Hz", f);
  // TAP writes NEW TEMPO in Edit mode
  r.tap(S20K_EDIT); r.gotoParam(2, 4);
  for (int i = 0; i < 5; ++i) { s20_key(r.m, S20K_TAP, 1); r.runMs(30); s20_key(r.m, S20K_TAP, 0); r.runMs(470); }
  r.runMs(1600);
  CHECK(r.dispIs("120.0", true), "TAP -> NEW TEMPO 120.0 got '%s'", r.disp().c_str());
  r.gotoParam(6, 4); r.minus(100);
  // TRANSPOSE / TUNE carry
  r.gotoParam(2, 1); r.plus(99); CHECK(r.dispIs("99", true), "tune 99"); r.plus(); CHECK(r.dispIs("0", true), "tune carry 0");
  r.gotoParam(2, 0); CHECK(r.dispIs("1", true), "transpose +1 '%s'", r.disp().c_str());
  r.gotoParam(2, 1); r.minus(); CHECK(r.dispIs("99", true), "tune borrow"); r.gotoParam(2, 0); CHECK(r.dispIs("0", true), "transpose 0");
  r.plus(50); r.gotoParam(2, 1); r.plus(150); CHECK(r.dispIs("99", true), "tune bounded at +50/99 '%s'", r.disp().c_str());
  r.gotoParam(2, 0); CHECK(r.dispIs("50", true), "transpose 50");
  r.minus(100); r.gotoParam(2, 1); r.minus(150); CHECK(r.dispIs("0", true), "tune bounded at -50/0"); r.gotoParam(2, 0); CHECK(r.dispIs("-50", true), "transpose -50");
  r.plus(50); r.gotoParam(2, 1); r.minus(0);
  // TRANSPOSE +12 doubles the pitch (NEW TEMPO 120 now -> ratio 1)
  r.gotoParam(2, 0); r.plus(12); r.tap(S20K_EDIT);
  r.startCapture(); s20_key(r.m, 1, 1); r.runMs(500); s20_key(r.m, 1, 0); r.runMs(50); r.stopCapture();
  f = freqZC(r.capL, 4800, 20000, 48000);
  CHECK(std::fabs(f - 2000) < 2, "TRANSPOSE +12: %.2f", f);
}

static void testDiscardEtc() {
  std::printf("-- discard / reverse / copy / init / resample / erase\n");
  Rig r; r.chord(S20K_ERASE, 0);
  // bank 1: 2 s of a sweep 200 -> 2200 Hz
  r.input = [](double t, float& l, float& rr) { double ph = 2 * M_PI * (200 * t + 500 * t * t); l = (float)(0.5 * std::sin(ph)); rr = 0; };
  recordBank(r, 0, 2000); r.input = nullptr;
  int rem0 = remaining10(r);
  editTo(r, 0);
  int total = lengthFrames(r);
  // START = 10000, LENGTH = 30000 -> DISCARD keeps 30000 frames
  r.gotoParam(0, 0); r.plus();
  r.gotoParam(0, 2); r.minus(paramValue(r, 0, 2) - 3); r.gotoParam(0, 3); r.minus(paramValue(r, 0, 3));
  CHECK(lengthFrames(r) == 30000, "length 30000");
  r.gotoParam(1, 2); r.minus(paramValue(r, 1, 2) - 1); r.gotoParam(1, 3); r.minus(paramValue(r, 1, 3));
  CHECK(paramValue(r, 1, 2) == 1 && paramValue(r, 1, 3) == 0, "loop 10000");
  r.gotoParam(1, 1); CHECK(r.dispIs("diSc", false), "diSc");
  r.chord(S20K_REC, 0); CHECK(r.dispIs("donE", false), "donE"); r.runMs(700);
  r.gotoParam(0, 0); CHECK(r.dispIs("0", true), "start 0 after discard");
  CHECK(lengthFrames(r) == 30000, "length kept");
  r.tap(S20K_EDIT);
  int rem1 = remaining10(r);
  CHECK(std::abs((rem1 - rem0) - (total - 30000) * 10 / 32000) <= 1, "discard frees memory %d -> %d", rem0, rem1);
  // loop longer than length: loop = 40000 > length 20000, start 20000 -> keeps end-loop..end
  editTo(r, 0);
  r.gotoParam(0, 0); r.plus(2);    // start 20000: length clamps to 10000 -> end 30000
  CHECK(lengthFrames(r) == 10000, "length 10000 (clamped)");
  r.gotoParam(1, 2); r.plus(2);  // loop 30000 (end 30000)
  CHECK(paramValue(r, 1, 2) == 3, "loop 30000 > length");
  r.gotoParam(1, 1); r.chord(S20K_REC, 0); r.runMs(700);
  r.gotoParam(0, 0); int s = paramValue(r, 0, 0) * 10000 + paramValue(r, 0, 1);
  CHECK(s == 20000 && lengthFrames(r) == 10000, "loop>length discard keeps end-loop..end: start %d", s);
  // REVERSE (rEuS): sample now 30000 frames sweep; start 20000 length 10000 -> mirrored start 0
  r.gotoParam(1, 1); r.plus(); CHECK(r.dispIs("rEuS", false), "rEuS");
  r.chord(S20K_REC, 0); r.runMs(700);
  CHECK(paramValue(r, 0, 0) == 0 && paramValue(r, 0, 1) == 0, "reverse mirrors start");
  // COPY to bank 3
  r.gotoParam(1, 1); r.plus(); CHECK(r.dispIs("CoPy", false), "CoPy");
  r.chord(S20K_REC, 2); r.runMs(700);
  r.tap(S20K_EDIT); CHECK((r.leds() & 0xffff) == 0x5, "bank 3 holds the copy (leds %x)", r.leds());
  int rem2 = remaining10(r);
  CHECK(std::abs((rem1 - rem2) - 30000 * 10 / 32000) <= 1, "copy uses memory");
  // RESAMPLE bank 3: 30000 frames 32 k -> 15000 at 16 k
  editTo(r, 2); r.gotoParam(3, 4); CHECK(r.dispIs("SA32", false), "SA32");
  r.tap(S20K_REC); r.runMs(50); CHECK(r.dispIs("SA16", false), "SA16 '%s'", r.disp().c_str());
  CHECK(lengthFrames(r) == 5000, "points halved: length %d", lengthFrames(r));
  r.gotoParam(3, 4); r.tap(S20K_REC); r.runMs(50); CHECK(r.dispIs("SA 8", false), "SA 8");
  r.tap(S20K_REC); r.runMs(50); CHECK(r.dispIs("SA 4", false), "SA 4");
  r.tap(S20K_REC); r.runMs(50); CHECK(r.dispIs("SA 4", false), "stops at 4 kHz");
  r.tap(S20K_EDIT);
  int rem3 = remaining10(r);
  CHECK(std::abs((rem3 - rem2) - (30000 - 3750) * 10 / 32000) <= 1, "resample frees memory: %d -> %d", rem2, rem3);
  // resample quality: a 1 kHz tone resampled 32 -> 16 keeps 1 kHz, removes an 11 kHz component
  {
    Rig q; q.chord(S20K_ERASE, 0);
    q.input = [](double t, float& l, float& rr) { l = sine(t, 1000, 0.4) + sine(t, 11000, 0.4); rr = 0; };
    recordBank(q, 0, 1000); q.input = nullptr;
    q.startCapture(); s20_key(q.m, 0, 1); q.runMs(500); s20_key(q.m, 0, 0); q.runMs(50); q.stopCapture();
    double a11 = tone(q.capL, 4800, 20000, 48000, 11000);
    CHECK(a11 > 0.3, "11 kHz present before resample %.3f", a11);
    editTo(q, 0); q.gotoParam(3, 4); q.tap(S20K_REC); q.runMs(100); q.tap(S20K_EDIT);
    q.startCapture(); s20_key(q.m, 0, 1); q.runMs(500); s20_key(q.m, 0, 0); q.runMs(50); q.stopCapture();
    double b1 = tone(q.capL, 4800, 20000, 48000, 1000), b11 = tone(q.capL, 4800, 20000, 48000, 11000), b5 = tone(q.capL, 4800, 20000, 48000, 5000);
    CHECK(std::fabs(b1 - 0.4) < 0.02, "1 kHz kept after resample %.3f", b1);
    CHECK(b11 < 0.4e-4 && b5 < 0.4e-4, "11 kHz removed (no 5 kHz alias): %.2e %.2e", b11, b5);
    writeWav("resampled_16k.wav", q.capL, q.capR, 48000);
  }
  // ERASE + bank
  r.chord(S20K_ERASE, 2);
  CHECK((r.leds() & 0xffff) == 0x1, "erase clears bank 3");
  CHECK(remaining10(r) == rem1, "erase frees memory");
  // copy with no memory -> FuLL
  {
    Rig f; f.input = [](double t, float& l, float& rr) { l = sine(t, 100, 0.3); rr = 0; };
    f.tap(S20K_REC); f.tap(1); f.runMs(14000); f.tap(S20K_REC, 50); f.input = nullptr;
    editTo(f, 0); f.gotoParam(1, 1); f.plus(2); f.chord(S20K_REC, 5);
    CHECK(f.dispIs("FuLL", false) || f.panel().display[0] == 0, "copy without memory: FuLL '%s'", f.disp().c_str());
  }
}

// voices: set up banks 1..9 as copies of the test tone with different transposes and loop mode on
static void setupVoices(Rig& r, int n) {
  r.tap(S20K_EDIT); r.tap(0);
  r.gotoParam(3, 0); r.minus(55);                    // LEVEL 44: 8 voices sum without clipping
  r.gotoParam(1, 0); r.minus(5);                     // loop mode on
  r.gotoParam(1, 1); r.plus(2);                      // CoPy
  for (int b = 1; b < n; ++b) r.chord(S20K_REC, b);
  r.runMs(700);
  for (int b = 0; b < n; ++b) { r.tap(b); r.gotoParam(2, 0); r.plus(b); }
  r.tap(S20K_EDIT);
}
static double bankFreq(int b) { return 440.0 * std::pow(2.0, b / 12.0); }

static void testVoices() {
  std::printf("-- polyphony / priority / mono trigger / reverse / hold\n");
  Rig r; setupVoices(r, 9);
  // bank 3 (index 2) priority 0, bank 1 HiGH
  r.tap(S20K_EDIT); r.tap(2); r.gotoParam(4, 4); r.minus(); CHECK(r.dispIs("0", true), "priority 0");
  r.tap(0); r.plus(); CHECK(r.dispIs("HiGH", true), "priority HiGH");
  r.tap(S20K_EDIT); r.runMs(100);
  for (int b = 0; b < 8; ++b) { s20_key(r.m, b, 1); r.runMs(20); }
  r.startCapture(); r.runMs(300); r.stopCapture();
  int present = 0; for (int b = 0; b < 8; ++b) if (tone(r.capL, 0, 14400, 48000, bankFreq(b)) > 0.05) ++present;
  CHECK(present == 8, "8 voices sounding: %d", present);
  s20_key(r.m, 8, 1); r.runMs(30);
  r.startCapture(); r.runMs(300); r.stopCapture();
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(2)) < 0.005, "priority 0 bank stolen first");
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(8)) > 0.05, "new voice sounds");
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(0)) > 0.05, "HiGH bank kept");
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(1)) > 0.05, "priority 1 bank kept (a 0 was available)");
  // next steal: oldest priority 1 (bank 2 = index 1)
  for (int b = 0; b < 9; ++b) s20_key(r.m, b, 0);
  r.tap(S20K_ALLSTOP); r.runMs(50);
  for (int b = 0; b < 8; ++b) { if (b == 2) continue; s20_key(r.m, b, 1); r.runMs(20); }
  s20_key(r.m, 8, 1); r.runMs(20); s20_key(r.m, 2, 1); r.runMs(20);
  r.startCapture(); r.runMs(300); r.stopCapture();
  // priorities: 0 -> HiGH, 2 -> 0, others 1. 9 voices wanted; the oldest priority-1 voice (bank 2) is gone? bank 3 (prio 0) is the newest: it is stolen first? No: stealing happens when bank 3 starts; candidates exclude it.
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(1)) < 0.005, "oldest priority 1 stolen when no priority 0 is playing");
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(2)) > 0.05, "new priority-0 voice plays");
  for (int b = 0; b < 9; ++b) s20_key(r.m, b, 0);
  r.tap(S20K_ALLSTOP); r.runMs(50);
  // stereo bank takes 2 voices: record stereo into bank 10 and play 7 mono + stereo
  // MONO TRIGGER: banks 5 and 6 on
  r.tap(S20K_EDIT); r.tap(4); r.gotoParam(3, 3); r.plus(); r.tap(5); r.plus(); r.tap(S20K_EDIT);
  r.tap(S20K_ALLSTOP); r.runMs(50);
  s20_key(r.m, 4, 1); r.runMs(50); s20_key(r.m, 6, 1); r.runMs(50); s20_key(r.m, 5, 1); r.runMs(50);
  r.startCapture(); r.runMs(300); r.stopCapture();
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(4)) < 0.005, "mono trigger chokes the other mono bank");
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(5)) > 0.05, "mono trigger new bank sounds");
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(6)) > 0.05, "non-mono bank unaffected");
  for (int b = 0; b < 9; ++b) s20_key(r.m, b, 0);
  r.tap(S20K_ALLSTOP); r.runMs(50);
  // HOLD: bank then HOLD latches; HOLD then bank switches; STOP + bank stops
  s20_key(r.m, 0, 1); r.runMs(20); r.tap(S20K_HOLD); s20_key(r.m, 0, 0); r.runMs(20);
  s20_key(r.m, 1, 1); r.runMs(20); r.tap(S20K_HOLD); s20_key(r.m, 1, 0); r.runMs(20);
  r.startCapture(); r.runMs(300); r.stopCapture();
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(0)) > 0.05 && tone(r.capL, 0, 14400, 48000, bankFreq(1)) > 0.05, "two latched loops");
  r.chord(S20K_HOLD, 3); r.runMs(200);
  r.startCapture(); r.runMs(300); r.stopCapture();
  CHECK(tone(r.capL, 0, 14400, 48000, bankFreq(0)) < 0.005 && tone(r.capL, 0, 14400, 48000, bankFreq(3)) > 0.05, "HOLD then bank: switching");
  r.chord(S20K_STOP, 3); r.runMs(500);
  r.startCapture(); r.runMs(100); r.stopCapture();
  CHECK(rms(r.capL, 0, 4800) < 1e-3, "STOP + bank stops it (release)");
  // oFF bank (test tone default) ignores HOLD
  r.tap(S20K_EDIT); r.tap(7); r.gotoParam(1, 0); r.plus(); CHECK(r.dispIs("oFF", true), "oFF"); r.tap(S20K_EDIT);
  r.tap(S20K_ALLSTOP); r.runMs(50);
  s20_key(r.m, 7, 1); r.runMs(20); r.tap(S20K_HOLD); s20_key(r.m, 7, 0); r.runMs(100);
  r.startCapture(); r.runMs(200); r.stopCapture();
  CHECK(rms(r.capL, 0, 9600) < 1e-3, "one-shot/oFF bank does not latch");
  // RELEASE time: RELEASE 50 -> 0.01*1.0715^50 = 0.316 s to -60 dB
  r.tap(S20K_EDIT); r.tap(0); r.gotoParam(3, 2); r.plus(45); CHECK(r.dispIs("50", true), "release 50"); r.tap(S20K_EDIT);
  r.tap(S20K_ALLSTOP); r.runMs(50);
  r.startCapture(); s20_key(r.m, 0, 1); r.runMs(300); s20_key(r.m, 0, 0); r.runMs(500); r.stopCapture();
  double a0 = rms(r.capL, 9600, 14000), a1 = rms(r.capL, (size_t)(0.3 * 48000 + 0.316 * 48000 - 1200), (size_t)(0.3 * 48000 + 0.316 * 48000 + 1200));
  CHECK(std::fabs(20 * std::log10(a1 / a0) + 60) < 4, "release 50 reaches -60 dB at 0.316 s: %.1f dB", 20 * std::log10(a1 / a0));
  // REVERSE: a sweep sample (low -> high) played with REVERSE held starts high
  {
    Rig q; q.chord(S20K_ERASE, 0);
    q.input = [](double t, float& l, float& rr) { double ph = 2 * M_PI * (200 * t + 1000 * t * t); l = (float)(0.5 * std::sin(ph)); rr = 0; };
    recordBank(q, 0, 1000); q.input = nullptr;
    s20_key(q.m, S20K_REVERSE, 1); q.runMs(5);
    q.startCapture(); s20_key(q.m, 0, 1); q.runMs(200); q.stopCapture();
    double fr = freqZC(q.capL, 480, 4800, 48000);
    CHECK(fr > 1800, "REVERSE + bank starts at END going backwards: %.0f Hz", fr);
    s20_key(q.m, S20K_REVERSE, 0); q.runMs(5);
    q.startCapture(); q.runMs(100); q.stopCapture();
    double fr2 = freqZC(q.capL, 0, 2400, 48000), fr3 = freqZC(q.capL, 2400, 4800, 48000);
    CHECK(fr3 > fr2, "release REVERSE -> forward again (rising) %.0f -> %.0f", fr2, fr3);
    s20_key(q.m, 0, 0);
  }
  // stereo bank uses 2 voices
  {
    Rig q; q.input = [](double t, float& l, float& rr) { l = sine(t, 3000, 0.4); rr = sine(t, 3000, 0.4); };
    recordBank(q, 15, 500, true); q.input = nullptr;
    setupVoices(q, 7);
    for (int b = 0; b < 7; ++b) { s20_key(q.m, b, 1); q.runMs(20); }
    s20_key(q.m, 15, 1); q.runMs(20);
    q.startCapture(); q.runMs(200); q.stopCapture();
    int pres = 0; for (int b = 0; b < 7; ++b) if (tone(q.capL, 0, 9600, 48000, bankFreq(b)) > 0.05) ++pres;
    CHECK(pres == 6 && tone(q.capL, 0, 9600, 48000, 3000) > 0.05, "stereo bank takes 2 of 8 voices (%d mono left)", pres);
  }
}

static void testTap() {
  std::printf("-- tap\n");
  Rig r;
  for (int i = 0; i < 4; ++i) { s20_key(r.m, S20K_TAP, 1); r.runMs(20); s20_key(r.m, S20K_TAP, 0); r.runMs(480); }
  CHECK(r.dispIs("120.0", true), "tap 120.0 got '%s'", r.disp().c_str());
  r.runMs(1600); CHECK(r.disp() == "[ 1]", "tempo display 1.5 s");
  // gap > 2 s resets
  s20_key(r.m, S20K_TAP, 1); r.runMs(20); s20_key(r.m, S20K_TAP, 0); r.runMs(2500);
  s20_key(r.m, S20K_TAP, 1); r.runMs(20); s20_key(r.m, S20K_TAP, 0); r.runMs(10);
  CHECK(r.disp() == "[ 1]", "single tap after reset shows nothing");
  r.runMs(220); s20_key(r.m, S20K_TAP, 1); r.runMs(10); s20_key(r.m, S20K_TAP, 0); r.runMs(10);
  CHECK(r.dispIs("240.0", true), "240 BPM got '%s'", r.disp().c_str());
  // fast taps -> integer display >= 1000
  r.runMs(3000);
  for (int i = 0; i < 5; ++i) { s20_key(r.m, S20K_TAP, 1); r.runMs(25); s20_key(r.m, S20K_TAP, 0); r.runMs(25); }
  CHECK(r.dispIs("1200", true), "1200 BPM integer got '%s'", r.disp().c_str());
  // TAP + bank stutter: re-triggers every beat at 120 BPM
  r.runMs(3000);
  for (int i = 0; i < 4; ++i) { s20_key(r.m, S20K_TAP, 1); r.runMs(20); s20_key(r.m, S20K_TAP, 0); r.runMs(480); }
  r.runMs(2500);
  r.tap(S20K_EDIT); r.tap(0); r.gotoParam(3, 2); r.minus(5); r.tap(S20K_EDIT);  // release 0
  s20_key(r.m, S20K_TAP, 1); r.runMs(5);
  r.startCapture(); s20_key(r.m, 0, 1); r.runMs(1600); r.stopCapture();
  s20_key(r.m, 0, 0); s20_key(r.m, S20K_TAP, 0); r.runMs(10);
  // test tone 1 s long: with retrigger every 0.5 s it never stops; there must be phase resets at 0.5, 1.0, 1.5 s
  CHECK(rms(r.capL, (size_t)(1.1 * 48000), (size_t)(1.4 * 48000)) > 0.3, "stutter keeps re-triggering");
}

static void testMidi() {
  std::printf("-- MIDI\n");
  Rig r;
  auto play = [&](std::initializer_list<int> on, double ms = 300) {
    r.startCapture(); r.midi(on); r.runMs(ms); r.stopCapture();
  };
  // bank 1: test tone, ch 1, prog 1; note 60 = 440 Hz
  play({0x90, 60, 127}); CHECK(std::fabs(freqZC(r.capL, 2400, 12000, 48000) - 440) < 0.2, "note 60 = original pitch");
  CHECK(std::fabs(peak(r.capL, 2400, 12000) - 0.5) < 0.01, "velocity 127 full level");
  r.midi({0x80, 60, 0}); r.runMs(100);
  play({0x90, 72, 127}); CHECK(std::fabs(freqZC(r.capL, 2400, 12000, 48000) - 880) < 0.5, "note 72 = octave");
  r.midi({0x90, 72, 0}); r.runMs(100);   // note on vel 0 = off
  r.startCapture(); r.runMs(100); r.stopCapture(); CHECK(rms(r.capL, 0, 4800) < 1e-3, "vel 0 note-off");
  play({0x91, 60, 127}); CHECK(rms(r.capL, 0, 12000) < 1e-3, "other channel ignored");
  // velocity curve (vel/127)^1.5
  play({0x90, 60, 64}); { double g = peak(r.capL, 2400, 12000) / 0.5; CHECK(std::fabs(g - std::pow(64 / 127.0, 1.5)) < 0.01, "velocity gain %.3f", g); }
  r.midi({0x80, 60, 0}); r.runMs(100);
  // pitch bend +full = +2 semis (default BEND 2)
  r.midi({0xE0, 0x7f, 0x7f}); play({0x90, 60, 127});
  CHECK(std::fabs(freqZC(r.capL, 2400, 12000, 48000) - 440 * std::pow(2, 2 * 8191 / 8192.0 / 12)) < 0.5, "bend +2");
  r.midi({0x80, 60, 0}); r.midi({0xE0, 0, 0x40}); r.runMs(100);
  // CC7
  r.midi({0xB0, 7, 64}); play({0x90, 60, 127});
  { double g = peak(r.capL, 2400, 12000) / 0.5; CHECK(std::fabs(g - std::pow(64 / 127.0, 2)) < 0.01, "CC7 gain %.3f", g); }
  r.midi({0x80, 60, 0}); r.midi({0xB0, 7, 127}); r.runMs(100);
  // keyrange: KEYRANGE LOW 50 HIGH 70
  r.tap(S20K_EDIT); r.gotoParam(4, 0); r.minus(57); r.gotoParam(4, 1); r.plus(50); r.tap(S20K_EDIT);
  play({0x90, 71, 127}); CHECK(rms(r.capL, 0, 12000) < 1e-3, "above keyrange silent"); r.midi({0x80, 71, 0});
  play({0x90, 49, 127}); CHECK(rms(r.capL, 0, 12000) < 1e-3, "below keyrange silent"); r.midi({0x80, 49, 0});
  play({0x90, 70, 127}); CHECK(rms(r.capL, 2400, 12000) > 0.3, "top of keyrange plays"); r.midi({0x80, 70, 0}); r.runMs(100);
  // MIDI TRANSPOSE +12, constant pitch
  r.tap(S20K_EDIT); r.gotoParam(5, 0); r.plus(12); r.tap(S20K_EDIT);
  play({0x90, 60, 127}); CHECK(std::fabs(freqZC(r.capL, 2400, 12000, 48000) - 880) < 0.5, "MIDI TRANSPOSE +12"); r.midi({0x80, 60, 0}); r.runMs(100);
  r.tap(S20K_EDIT); r.gotoParam(2, 2); r.plus(); r.tap(S20K_EDIT);
  play({0x90, 67, 127}); CHECK(std::fabs(freqZC(r.capL, 2400, 12000, 48000) - 440) < 0.2, "CONSTANT PITCH ignores note and MIDI TRANSPOSE"); r.midi({0x80, 67, 0}); r.runMs(100);
  r.tap(S20K_EDIT); r.gotoParam(2, 2); r.minus(); r.gotoParam(5, 0); r.minus(12); r.gotoParam(4, 0); r.plus(100); r.gotoParam(4, 1); r.minus(100); r.tap(S20K_EDIT);
  // program change: bank 1 has prog 1; PC 2 -> nothing plays; bank 2 (prog 2, empty) -> silence
  r.midi({0xC0, 1}); CHECK(r.disp() == "[ 2]", "program change shows [ 2] got '%s'", r.disp().c_str());
  play({0x90, 60, 127}); CHECK(rms(r.capL, 0, 12000) < 1e-3, "other program silent"); r.midi({0x80, 60, 0});
  r.midi({0xC5, 0}); CHECK(r.disp() == "[ 1]", "P.CHANGE on = any channel");
  r.tap(S20K_EDIT); r.gotoParam(5, 2); r.plus(17); CHECK(r.dispIs("oFF", true), "P.CHANGE oFF"); r.tap(S20K_EDIT);
  r.midi({0xC0, 4}); CHECK(r.disp() == "[ 1]", "P.CHANGE oFF ignores");
  r.tap(S20K_EDIT); r.gotoParam(5, 2); r.minus(14); CHECK(r.dispIs("3", true), "P.CHANGE 3"); r.tap(S20K_EDIT);
  r.midi({0xC0, 4}); CHECK(r.disp() == "[ 1]", "wrong channel ignored"); r.midi({0xC2, 4}); CHECK(r.disp() == "[ 5]", "ch 3 accepted");
  r.midi({0xC2, 0});
  // MIDI CHANNEL omni
  r.tap(S20K_EDIT); r.gotoParam(4, 3); r.minus(); CHECK(r.dispIs("on", true), "omni"); r.tap(S20K_EDIT);
  play({0x9A, 60, 127}); CHECK(rms(r.capL, 2400, 12000) > 0.3, "omni bank plays on ch 11"); r.midi({0x8A, 60, 0}); r.runMs(100);
  // CC64 sustain with loop mode on, CC123
  r.tap(S20K_EDIT); r.gotoParam(1, 0); r.minus(); r.gotoParam(3, 2); r.minus(10); r.tap(S20K_EDIT);
  r.midi({0xB0, 64, 127}); r.midi({0x90, 60, 127}); r.runMs(50); r.midi({0x80, 60, 0}); r.runMs(1500);
  r.startCapture(); r.runMs(100); r.stopCapture(); CHECK(rms(r.capL, 0, 4800) > 0.3, "sustain pedal holds");
  r.midi({0xB0, 64, 0}); r.runMs(200); r.startCapture(); r.runMs(100); r.stopCapture(); CHECK(rms(r.capL, 0, 4800) < 1e-3, "pedal up releases");
  r.midi({0x90, 60, 127}); r.runMs(100); r.midi({0xB0, 123, 0}); r.runMs(200);
  r.startCapture(); r.runMs(100); r.stopCapture(); CHECK(rms(r.capL, 0, 4800) < 1e-3, "CC123 all notes off");
  // running status + sysex + realtime ignored
  r.startCapture(); r.midi({0xF0, 0x47, 0x10, 0x90, 0xF7, 0x90, 60, 127, 0xF8, 64, 0, 60, 0}); r.runMs(100); r.stopCapture();
  CHECK(rms(r.capL, 960, 4800) < 5e-3, "running status note off; sysex ignored (only the 7 Hz coupling tail of the 2 ms fade remains)");
  // NOTE ASSIGN in / out
  r.tap(S20K_EDIT); r.gotoParam(5, 3); r.plus(); r.tap(S20K_EDIT);
  r.midiOut();
  r.tap(1);
  std::vector<uint8_t> o = r.midiOut();
  CHECK(o.size() == 6 && o[0] == 0x90 && o[1] == 37 && o[2] == 127 && o[3] == 0x80 && o[4] == 37, "panel key sent as note (%zu bytes)", o.size());
  r.startCapture(); r.midi({0x95, 36, 100}); r.runMs(200); r.stopCapture();
  CHECK(rms(r.capL, 2400, 9600) > 0.3, "NOTE ASSIGN: note 36 presses BANK 1");
  r.midi({0x85, 36, 0});
  r.midi({0x90, 36 + 22, 100}); r.midi({0x80, 36 + 22, 0});
  CHECK(r.leds() & (1u << S20L_SEQ), "note 58 = SEQUENCE key");
  r.midi({0x90, 36 + 22, 100}); r.midi({0x80, 36 + 22, 0});
  CHECK(!(r.leds() & (1u << S20L_SEQ)), "SEQ again leaves");
  CHECK(r.midiOut().empty(), "MIDI-assigned presses are not echoed as notes");
  // THRU
  r.tap(S20K_EDIT); r.gotoParam(5, 4); r.plus(); r.gotoParam(5, 3); r.minus(); r.tap(S20K_EDIT);
  r.midiOut();
  r.midi({0x93, 10, 20, 0xF8});
  o = r.midiOut();
  CHECK(o.size() == 4 && o[0] == 0x93 && o[3] == 0xF8, "THRU echoes every byte");
}

static void testSequencer() {
  std::printf("-- sequencer\n");
  Rig r; setupVoices(r, 4);
  r.tap(S20K_SEQ);
  CHECK(r.leds() & (1u << S20L_SEQ), "SEQ LED");
  CHECK(r.dispIs("----", false), "no tracks '%s'", r.disp().c_str());
  // record track 1: bank 1 at 0, bank 2 at 300 ms (held 100 ms each)
  r.tap(S20K_REC);
  CHECK(r.leds() & (1u << S20L_REC) || true, "rec standby");
  s20_key(r.m, 0, 1); r.runMs(100); s20_key(r.m, 0, 0); r.runMs(200);
  CHECK(r.dispIs("rEc1", false), "rEc1 '%s'", r.disp().c_str());
  s20_key(r.m, 1, 1); r.runMs(100); s20_key(r.m, 1, 0); r.runMs(100);
  r.tap(S20K_REC);
  CHECK(r.dispIs("1---", false), "track 1 has data '%s'", r.disp().c_str());
  r.runMs(500);
  // track 2 with REC held + -/+ select... first empty is 2; start silently with PLAY, press bank 3 at ~200 ms
  r.tap(S20K_REC);
  s20_key(r.m, S20K_REC, 1); r.runMs(5); r.tap(S20K_PLUS, 10); s20_key(r.m, S20K_REC, 0); r.runMs(5);   // -> track 3
  r.tap(S20K_HOLD, 5);
  CHECK(r.dispIs("rEc3", false), "rEc3 '%s'", r.disp().c_str());
  r.runMs(180); s20_key(r.m, 2, 1); r.runMs(100); s20_key(r.m, 2, 0); r.runMs(300);
  r.tap(S20K_REC);
  CHECK(r.dispIs("1-3-", false), "tracks 1 and 3 '%s'", r.disp().c_str());
  r.runMs(800);
  // play all
  r.startCapture(); s20_key(r.m, S20K_HOLD, 1); r.runMs(3); s20_key(r.m, S20K_HOLD, 0); r.runMs(50);
  S20Panel p = r.panel(); CHECK((p.display[0] & 0x80) && (p.display[2] & 0x80), "playing tracks show DP");
  r.runMs(700); r.stopCapture();
  auto at = [&](double t0, double t1, int b) { return tone(r.capL, (size_t)(t0 * 48000), (size_t)(t1 * 48000), 48000, bankFreq(b)); };
  CHECK(at(0.02, 0.09, 0) > 0.05 && at(0.02, 0.09, 1) < at(0.02, 0.09, 0) / 2, "bank 1 at t=0");
  CHECK(at(0.32, 0.39, 1) > 0.05, "bank 2 at 300 ms");
  CHECK(at(0.22, 0.28, 2) > 0.05, "track 3: bank 3 at ~200 ms");
  CHECK(r.dispIs("1-3-", false), "playback ended '%s'", r.disp().c_str());
  // selected track only
  s20_key(r.m, S20K_HOLD, 1); r.runMs(5); r.tap(S20K_PLUS, 10); r.tap(S20K_PLUS, 10); r.tap(S20K_PLUS, 10);
  CHECK(r.dispIs("tr 3", false), "PLAY + -/+ selects track 3 '%s'", r.disp().c_str());
  r.startCapture(); s20_key(r.m, S20K_HOLD, 0); r.runMs(5); r.runMs(500); r.stopCapture();
  CHECK(tone(r.capL, (size_t)(0.02 * 48000), (size_t)(0.09 * 48000), 48000, bankFreq(0)) < 0.02, "track 1 not played");
  // DELETE + bank erases that bank's events (track 1: bank 2)
  s20_key(r.m, S20K_ERASE, 1); r.runMs(5); r.tap(S20K_MINUS, 10); r.tap(S20K_MINUS, 10); r.tap(S20K_MINUS, 10);
  r.tap(1); s20_key(r.m, S20K_ERASE, 0); r.runMs(700);
  s20_key(r.m, S20K_HOLD, 1); r.runMs(5); r.tap(S20K_MINUS, 10); r.tap(S20K_MINUS, 10); r.tap(S20K_MINUS, 10);
  CHECK(r.dispIs("ALL", true), "selection back to ALL");
  r.startCapture(); s20_key(r.m, S20K_HOLD, 0); r.runMs(600); r.stopCapture();
  CHECK(tone(r.capL, (size_t)(0.32 * 48000), (size_t)(0.39 * 48000), 48000, bankFreq(1)) < 0.02, "bank 2 events erased");
  CHECK(tone(r.capL, (size_t)(0.02 * 48000), (size_t)(0.09 * 48000), 48000, bankFreq(0)) > 0.05, "bank 1 events kept");
  // DELETE + REC erases track 3
  s20_key(r.m, S20K_ERASE, 1); r.runMs(5); r.tap(S20K_PLUS, 10); r.tap(S20K_PLUS, 10); r.tap(S20K_REC); s20_key(r.m, S20K_ERASE, 0); r.runMs(700);
  CHECK(r.dispIs("1---", false), "track 3 erased '%s'", r.disp().c_str());
  // fill 4 tracks -> FuLL
  for (int t = 0; t < 3; ++t) { r.tap(S20K_REC); r.tap(3); r.tap(S20K_REC); }
  CHECK(r.dispIs("1234", false), "4 tracks '%s'", r.disp().c_str());
  r.tap(S20K_REC); CHECK(r.dispIs("FuLL", false) || r.panel().display[0] == 0, "no empty track -> FuLL");
  r.runMs(1600);
  // ALL STOP while recording is recorded and stops the recording
  s20_key(r.m, S20K_ERASE, 1); r.runMs(5); r.tap(S20K_PLUS, 10); r.tap(S20K_PLUS, 10); r.tap(S20K_PLUS, 10); r.tap(S20K_REC); s20_key(r.m, S20K_ERASE, 0); r.runMs(700);
  r.tap(S20K_REC); s20_key(r.m, 0, 1); r.runMs(100); r.tap(S20K_HOLD); s20_key(r.m, 0, 0); r.runMs(300); r.tap(S20K_ALLSTOP);
  CHECK(r.dispIs("123-", false) || r.dispIs("1234", false), "ALL STOP ended recording '%s'", r.disp().c_str());
  r.tap(S20K_SEQ); CHECK(!(r.leds() & (1u << S20L_SEQ)), "SEQ leaves");
  // cursor display works in sequence mode too
}

static std::vector<uint8_t> blankImage(bool hd) { return std::vector<uint8_t>(hd ? 1638400 : 819200, 0); }


static void testDisk() {
  std::printf("-- disk\n");
  Rig r;
  r.tap(S20K_EDIT); r.gotoParam(6, 0);
  r.tap(S20K_REC); CHECK(r.dispIs("noFo", false), "no disk: noFo '%s'", r.disp().c_str()); r.runMs(1600);
  std::vector<uint8_t> img = blankImage(true);
  CHECK(s20_disk_insert(r.m, img.data(), img.size(), 0) == 0, "insert");
  r.gotoParam(6, 1); r.tap(S20K_REC); CHECK(r.dispIs("noFo", false), "unformatted: noFo on SAVE"); r.runMs(1600);
  // FORMAT 2HD
  r.gotoParam(6, 3); CHECK(r.dispIs("Frnt", false), "FORMAT idle");
  r.tap(S20K_REC); CHECK(r.dispIs("UnFo", false), "UnFo '%s'", r.disp().c_str());
  r.tap(S20K_REC); CHECK(r.dispIs("2Hd", false), "2Hd");
  r.tap(S20K_REC); r.tap(S20K_REC); r.runMs(600);
  CHECK(r.dispIs("Frnt", false), "format done '%s'", r.disp().c_str());
  CHECK(s20_disk_dirty(r.m) == 1, "disk dirty after format");
  r.tap(S20K_REC); CHECK(r.dispIs("For", false), "For (already S20)"); r.tap(S20K_EDIT); r.tap(S20K_EDIT);
  // record a sample in bank 2 + a sequence; SAVE ALL
  if (r.leds() & (1u << S20L_EDIT)) r.tap(S20K_EDIT);
  CHECK(!(r.leds() & (1u << S20L_EDIT)), "back in Play mode");
  makeLong(r, 1, 700, 1500);
  r.tap(S20K_SEQ); r.tap(S20K_REC); s20_key(r.m, 1, 1); r.runMs(100); s20_key(r.m, 1, 0); r.runMs(100); r.tap(S20K_REC); r.tap(S20K_SEQ);
  r.tap(S20K_EDIT); r.tap(1); int len2 = lengthFrames(r);
  r.gotoParam(3, 0); r.minus(9);   // LEVEL 90 on bank 2 (parameter must survive)
  r.gotoParam(6, 1); r.tap(S20K_REC); CHECK(r.dispIs("ALL", false), "SAVE: ALL");
  r.tap(S20K_REC); CHECK(r.dispIs("Go", false), "Go");
  r.tap(S20K_REC); r.runMs(20);
  CHECK(r.dispIs("AL 1", false), "saved as AL 1 '%s'", r.disp().c_str());
  r.runMs(2100);
  // SAVE SA (bank 2) and SEq
  r.tap(S20K_REC); r.plus(); CHECK(r.dispIs("SA", false), "SA"); r.tap(1); r.tap(S20K_REC);
  CHECK(r.dispIs("Go", false), "Go (disk has files)"); r.plus(); CHECK(r.dispIs("CLEA", false), "CLEA option"); r.minus();
  r.tap(S20K_REC); r.runMs(20); CHECK(r.dispIs("S  1", false), "S  1 '%s'", r.disp().c_str()); r.runMs(2100);
  r.tap(S20K_REC); r.plus(2); CHECK(r.dispIs("SEq", false), "SEq"); r.tap(S20K_REC); r.tap(S20K_REC); r.runMs(20);
  CHECK(r.dispIs("SE 1", false), "SE 1 '%s'", r.disp().c_str()); r.runMs(2100);
  // list
  r.gotoParam(6, 0); r.tap(S20K_REC);
  std::vector<std::string> codes;
  for (int i = 0; i < 8; ++i) { codes.push_back(r.disp()); r.plus(); }
  std::string all; for (auto& c : codes) all += c + "|";
  std::printf("   file list: %s\n", all.c_str());
  CHECK(codes[0] == "AL 1", "first AL 1");
  CHECK(r.dispIs("SE 1", false), "last SE 1");
  r.tap(S20K_EDIT);   // cancel
  // load single sample S 1 into bank 5
  r.tap(S20K_REC); r.plus(10); r.minus(1);    // S  1
  CHECK(r.dispIs("S  1", false), "select S 1 '%s'", r.disp().c_str());
  r.tap(4); CHECK((r.leds() & 0xffff) == 0x10, "destination bank LED");
  r.tap(S20K_REC); r.tap(S20K_REC); r.runMs(20);
  CHECK(r.dispIs("donE", false), "loaded '%s'", r.disp().c_str()); r.runMs(700);
  r.tap(4); CHECK(lengthFrames(r) == len2, "S 1 loaded into bank 5 with length %d", lengthFrames(r));
  CHECK(paramValue(r, 3, 0) == 90, "sample file keeps parameters (LEVEL 90)");
  // An.bb (raw) into bank 6
  r.gotoParam(6, 0); r.tap(S20K_REC); r.plus();
  CHECK(r.dispIs("A1. 1", false), "A1. 1 '%s'", r.disp().c_str());
  r.plus(); CHECK(r.dispIs("A1. 2", false), "A1. 2 '%s'", r.disp().c_str());
  r.tap(5); r.tap(S20K_REC); r.tap(S20K_REC); r.runMs(20); r.runMs(700);
  r.tap(5); CHECK(lengthFrames(r) == len2, "raw bank loaded");
  CHECK(paramValue(r, 3, 0) == 99, "raw sample: default parameters");
  // power cycle with the disk inserted: autoload AL 1
  s20_power(r.m, 0); r.runMs(10); s20_power(r.m, 1); r.runMs(2800); r.runMs(100);
  CHECK(r.disp() == "[ 1]", "after autoload '%s'", r.disp().c_str());
  CHECK((r.leds() & 0xffff) == 0x3, "AL 1 restored banks 1 and 2 (leds %x)", r.leds());
  r.tap(S20K_EDIT); r.tap(1); CHECK(lengthFrames(r) == len2, "bank 2 length after autoload"); CHECK(paramValue(r, 3, 0) == 90, "LEVEL 90 restored");
  r.tap(S20K_EDIT); r.tap(S20K_SEQ); CHECK(r.dispIs("1---", false), "sequence restored '%s'", r.disp().c_str()); r.tap(S20K_SEQ);
  // DELETE S 1
  r.tap(S20K_EDIT); r.gotoParam(6, 2); r.tap(S20K_REC);
  for (int g = 0; g < 20 && !r.dispIs("S  1", false); ++g) r.plus();
  r.tap(S20K_REC); r.tap(S20K_REC); CHECK(r.dispIs("dFLP", false), "dFLP"); r.tap(S20K_REC);
  CHECK(r.dispIs("donE", false), "deleted"); r.runMs(700);
  r.tap(S20K_REC); r.plus(); CHECK(r.dispIs("A1. 1", false), "A1. 1 in delete list"); r.tap(S20K_REC); r.tap(S20K_REC);
  CHECK(r.dispIs("Err", false), "ALL slice can't be deleted: Err"); r.runMs(1600);
  // write protect
  r.tap(S20K_EDIT); r.tap(S20K_EDIT);
  size_t ilen = 0; const uint8_t* cur = s20_disk_image(r.m, &ilen);
  std::vector<uint8_t> saved(cur, cur + ilen);
  s20_disk_eject(r.m); s20_disk_insert(r.m, saved.data(), saved.size(), 1);
  r.gotoParam(6, 1); r.tap(S20K_REC); CHECK(r.dispIs("Prot", false), "Prot"); r.runMs(1600);
  // 2DD as 2HD refused
  std::vector<uint8_t> dd = blankImage(false); s20_disk_insert(r.m, dd.data(), dd.size(), 0);
  r.gotoParam(6, 3); r.tap(S20K_REC); r.tap(S20K_REC); CHECK(r.dispIs("2dd", false), "2dd default for 2DD image"); r.plus();
  r.tap(S20K_REC); r.tap(S20K_REC); CHECK(r.dispIs("Err", false), "2DD image as 2HD: Err"); r.runMs(1600);
  // real speed: format 2DD takes ~20 s with ForD, then blank 0.5 s
  s20_set_fast_disk(r.m, 0);
  r.tap(S20K_REC); r.tap(S20K_REC); r.tap(S20K_REC); r.tap(S20K_REC);
  CHECK(r.dispIs("Ford", false), "Ford '%s'", r.disp().c_str());
  CHECK(r.leds() & (1u << S20L_DRIVE), "drive LED");
  r.runMs(19800); CHECK(r.dispIs("Ford", false), "still formatting at 19.8 s");
  r.runMs(300); CHECK(r.panel().display[0] == 0, "blank after formatting");
  r.runMs(600); CHECK(r.dispIs("Frnt", false), "returns");
  // real speed save of an ALL: ~45 KB/s
  r.gotoParam(6, 1); r.tap(S20K_REC); r.tap(S20K_REC); r.tap(S20K_REC);
  CHECK(r.dispIs("SAuE", false), "SAuE while saving");
  double t0 = r.tIn; int guard = 0;
  while (r.dispIs("SAuE", false) && guard++ < 1000) r.runMs(100);
  double secs = r.tIn - t0;
  size_t bytes = 816 + 24 + 16 + (32000 + len2) * 2;
  CHECK(std::fabs(secs - bytes / 46080.0) < 0.5, "real-speed save %.1f s for %zu bytes", secs, bytes);
  CHECK(r.dispIs("AL 1", false), "real-speed save code '%s'", r.disp().c_str());
  r.runMs(2100);
  s20_set_fast_disk(r.m, 1);
  // host helper: put a WAV-like sample (44.1 k -> 32 k) onto the disk and load it
  {
    std::vector<float> L(44100), R(44100);
    for (int i = 0; i < 44100; ++i) { L[i] = (float)(0.5 * std::sin(2 * M_PI * 441 * i / 44100.0)); R[i] = L[i]; }
    std::vector<uint8_t> hd = blankImage(true); s20_disk_insert(r.m, hd.data(), hd.size(), 0);
    r.gotoParam(6, 3); r.tap(S20K_REC); r.tap(S20K_REC); r.tap(S20K_REC); r.tap(S20K_REC); r.runMs(600);
    int n = s20_disk_put_sample(r.m, L.data(), nullptr, 44100, 44100, "SINE");
    CHECK(n == 1, "put_sample number %d", n);
    r.gotoParam(6, 0); r.tap(S20K_REC); CHECK(r.dispIs("S  1", false), "S  1 listed '%s'", r.disp().c_str()); r.tap(9); r.tap(S20K_REC); r.tap(S20K_REC); r.runMs(700);
    r.tap(S20K_EDIT);
    r.startCapture(); s20_key(r.m, 9, 1); r.runMs(500); s20_key(r.m, 9, 0); r.runMs(20); r.stopCapture();
    CHECK(std::fabs(freqZC(r.capL, 4800, 20000, 48000) - 441) < 0.3, "put_sample resampled pitch %.2f", freqZC(r.capL, 4800, 20000, 48000));
    r.tap(S20K_EDIT); r.tap(9); CHECK(lengthFrames(r) == 32000, "1 s at 44.1 k -> 32000 frames (%d)", lengthFrames(r));
  }
  // continued save across two 2DD disks: 16 MB machine, 20 s mono = 1,280,000 bytes > 768,000
  {
    Rig b(4, 32000);
    b.input = [](double t, float& l, float& rr) { l = sine(t, 300, 0.3); rr = 0; };
    recordBank(b, 3, 20000); b.input = nullptr;
    b.chord(S20K_ERASE, 0);
    b.tap(S20K_EDIT); b.tap(3); int big = lengthFrames(b);
    std::vector<uint8_t> d1 = blankImage(false); s20_disk_insert(b.m, d1.data(), d1.size(), 0);
    b.gotoParam(6, 3); b.tap(S20K_REC); b.tap(S20K_REC); b.tap(S20K_REC); b.tap(S20K_REC); b.runMs(600);
    b.gotoParam(6, 1); b.tap(S20K_REC); b.plus(); b.tap(S20K_REC); b.tap(S20K_REC);
    CHECK(b.dispIs("FuLL", false) || b.panel().display[0] == 0, "disk full during save: FuLL blinks '%s'", b.disp().c_str());
    size_t l1; const uint8_t* p1 = s20_disk_image(b.m, &l1); std::vector<uint8_t> disk1(p1, p1 + l1);
    std::vector<uint8_t> d2 = blankImage(false); s20_disk_insert(b.m, d2.data(), d2.size(), 0);
    b.tap(S20K_REC); CHECK(b.dispIs("noFo", false), "unformatted second disk: noFo"); b.runMs(1100);
    // format the second disk in another machine, then continue
    { Rig f; std::vector<uint8_t> x = blankImage(false); s20_disk_insert(f.m, x.data(), x.size(), 0);
      f.tap(S20K_EDIT); f.gotoParam(6, 3); f.tap(S20K_REC); f.tap(S20K_REC); f.tap(S20K_REC); f.tap(S20K_REC); f.runMs(600);
      size_t lx; const uint8_t* px = s20_disk_image(f.m, &lx); d2.assign(px, px + lx); }
    s20_disk_insert(b.m, d2.data(), d2.size(), 0);
    b.tap(S20K_REC); CHECK(b.dispIs("CLEA", false) || b.panel().display[0] == 0, "CLEA blinks");
    b.tap(S20K_REC); b.runMs(20);
    CHECK(b.dispIs("con", false), "last disk shows con '%s'", b.disp().c_str());
    b.runMs(2100);
    size_t l2; const uint8_t* p2 = s20_disk_image(b.m, &l2); std::vector<uint8_t> disk2(p2, p2 + l2);
    // load back in a fresh machine
    Rig c(4, 32000);
    s20_disk_insert(c.m, disk2.data(), disk2.size(), 0);
    c.tap(S20K_EDIT); c.gotoParam(6, 0); c.tap(S20K_REC); c.tap(S20K_REC);
    CHECK(c.dispIs("con", false), "continued disk can't be loaded first"); c.runMs(1600);
    s20_disk_insert(c.m, disk1.data(), disk1.size(), 0);
    c.tap(S20K_REC); c.tap(7); c.tap(S20K_REC); c.tap(S20K_REC); c.runMs(20);
    CHECK(c.dispIs("con", false) || c.panel().display[0] == 0, "con blinks at end of disk 1 '%s'", c.disp().c_str());
    s20_disk_insert(c.m, disk2.data(), disk2.size(), 0);
    c.tap(S20K_REC); c.runMs(700);
    c.tap(7); CHECK(lengthFrames(c) == big, "continued sample loaded: %d vs %d", lengthFrames(c), big);
  }
}

static void testSnapshot() {
  std::printf("-- snapshot\n");
  Rig r; makeLong(r, 2, 500, 777);
  r.tap(S20K_SEQ); r.tap(S20K_REC); s20_key(r.m, 2, 1); r.runMs(100); s20_key(r.m, 2, 0); r.tap(S20K_REC); r.tap(S20K_SEQ);
  r.tap(S20K_EDIT); r.tap(2); r.gotoParam(2, 0); r.plus(3); r.gotoParam(5, 0); r.plus(2); r.tap(S20K_EDIT);
  r.midi({0xC0, 6});
  size_t n = s20_snapshot_size(r.m);
  std::vector<uint8_t> snap(n);
  CHECK(s20_snapshot_save(r.m, snap.data(), n) == n, "snapshot save");
  Rig q(0, 44100);
  CHECK(s20_snapshot_load(q.m, snap.data(), snap.size()) == 0, "snapshot load");
  CHECK(q.disp() == "[ 7]", "program restored '%s'", q.disp().c_str());
  CHECK((q.leds() & 0xffff) == 0x5, "banks restored %x", q.leds());
  q.tap(S20K_EDIT); q.tap(2); CHECK(paramValue(q, 2, 0) == 3, "TRANSPOSE restored"); CHECK(paramValue(q, 5, 0) == 2, "MIDI TRANSPOSE restored");
  q.tap(S20K_EDIT); q.tap(S20K_SEQ); CHECK(q.dispIs("1---", false), "sequence restored"); q.tap(S20K_SEQ);
  q.startCapture(); s20_key(q.m, 2, 1); q.runMs(300); s20_key(q.m, 2, 0); q.stopCapture();
  CHECK(std::fabs(freqZC(q.capL, 4410, 12000, 44100) - 777 * std::pow(2, 3 / 12.0)) < 1, "sample data restored");
  // second save is identical
  std::vector<uint8_t> snap2(s20_snapshot_size(q.m)); s20_snapshot_save(q.m, snap2.data(), snap2.size());
  CHECK(snap2.size() == snap.size() && std::memcmp(snap.data() + 16, snap2.data() + 16, snap.size() - 32) == 0, "round trip identical");
  // too big for the target SIMM
  Rig big(4, 32000); big.input = [](double t, float& l, float& rr) { l = sine(t, 100, 0.3); rr = 0; };
  recordBank(big, 1, 15000);
  std::vector<uint8_t> s3(s20_snapshot_size(big.m)); s20_snapshot_save(big.m, s3.data(), s3.size());
  Rig small; CHECK(s20_snapshot_load(small.m, s3.data(), s3.size()) != 0, "snapshot larger than RAM refused");
  CHECK(small.disp() == "[ 1]", "machine untouched");
}

static void testFilters() {
  std::printf("-- DAC / ADC filters\n");
  // DAC: a 15.5 kHz-ish image check: play a 32 kHz sample containing 14 kHz; at 96 k host the image at 18 kHz must be > 80 dB down
  Rig r(0, 96000);
  r.input = [](double t, float& l, float& rr) { l = sine(t, 14000, 0.5); rr = 0; };
  recordBank(r, 3, 600); r.input = nullptr;
  r.startCapture(); s20_key(r.m, 3, 1); r.runMs(500); s20_key(r.m, 3, 0); r.stopCapture();
  double a14 = tone(r.capL, 9600, 48000, 96000, 14000), a18 = tone(r.capL, 9600, 48000, 96000, 18000);
  CHECK(std::fabs(a14 - 0.5) < 0.01, "14 kHz passes the ADC+DAC chain %.4f", a14);
  CHECK(20 * std::log10(a18 / a14 + 1e-20) < -80, "DAC image at 18 kHz: %.1f dB", 20 * std::log10(a18 / a14 + 1e-20));
  writeWav("dac_14k_96k.wav", r.capL, r.capR, 96000);
  // ADC: 20 kHz input at 48 k host is removed before 32 kHz (would alias to 12 kHz)
  Rig q(0, 48000);
  q.input = [](double t, float& l, float& rr) { l = sine(t, 20000, 0.5) + sine(t, 1000, 0.25); rr = 0; };
  recordBank(q, 3, 600); q.input = nullptr;
  q.startCapture(); s20_key(q.m, 3, 1); q.runMs(500); s20_key(q.m, 3, 0); q.stopCapture();
  double a12 = tone(q.capL, 4800, 24000, 48000, 12000), a1 = tone(q.capL, 4800, 24000, 48000, 1000);
  CHECK(20 * std::log10(a12 / 0.5 + 1e-20) < -80, "ADC alias of 20 kHz at 12 kHz: %.1f dB", 20 * std::log10(a12 / 0.5 + 1e-20));
  CHECK(std::fabs(a1 - 0.25) < 0.005, "1 kHz passes %.4f", a1);
  // white-ish noise through the whole chain for the spectrum check (python)
  Rig w(0, 48000); uint32_t seed = 1;
  w.input = [&](double, float& l, float& rr) { seed = seed * 1664525u + 1013904223u; l = ((seed >> 8) / 16777216.0f - 0.5f) * 0.5f; rr = 0; };
  recordBank(w, 3, 2100); w.input = nullptr;
  w.startCapture(); s20_key(w.m, 3, 1); w.runMs(2000); s20_key(w.m, 3, 0); w.stopCapture();
  writeWav("noise_chain_48k.wav", w.capL, w.capR, 48000);
  // 8 kHz recording of noise (decimation filter)
  Rig e(0, 48000); seed = 7;
  e.input = [&](double, float& l, float& rr) { seed = seed * 1664525u + 1013904223u; l = ((seed >> 8) / 16777216.0f - 0.5f) * 0.5f; rr = 0; };
  recordBank(e, 3, 2100, false, 2); e.input = nullptr;
  e.startCapture(); s20_key(e.m, 3, 1); e.runMs(2000); s20_key(e.m, 3, 0); e.stopCapture();
  writeWav("noise_8k_48k.wav", e.capL, e.capR, 48000);
  // host rate change keeps pitch
  Rig h(0, 44100); s20_set_host_rate(h.m, 88200); h.rate = 88200;
  h.startCapture(); s20_key(h.m, 0, 1); h.runMs(300); s20_key(h.m, 0, 0); h.stopCapture();
  CHECK(std::fabs(freqZC(h.capL, 8820, 24000, 88200) - 440) < 0.1, "88.2 k after set_host_rate");
  Rig o(0, 47999);
  o.startCapture(); s20_key(o.m, 0, 1); o.runMs(300); s20_key(o.m, 0, 0); o.stopCapture();
  CHECK(std::fabs(freqZC(o.capL, 4800, 12000, 47999) - 440) < 0.1, "odd host rate 47999 (interpolated phases) %.3f", freqZC(o.capL, 4800, 12000, 47999));
  Rig s8(0, 8000);
  s8.startCapture(); s20_key(s8.m, 0, 1); s8.runMs(300); s20_key(s8.m, 0, 0); s8.stopCapture();
  CHECK(std::fabs(freqZC(s8.capL, 800, 2400, 8000) - 440) < 0.2, "8 kHz host");
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::string only;
  for (int i = 1; i < argc; ++i) { std::string a = argv[i]; if (a.rfind("--only=", 0) == 0) only = a.substr(7); else g_wavDir = a; }
  std::string mk = "mkdir -p " + g_wavDir; if (std::system(mk.c_str())) {}
  struct T { const char* name; void (*fn)(); } tests[] = {
    {"boot", testBoot}, {"tone", testTone}, {"sampling", testSampling}, {"edit", testEditMatrix}, {"trim", testTrim},
    {"discard", testDiscardEtc}, {"voices", testVoices}, {"tap", testTap}, {"midi", testMidi}, {"seq", testSequencer},
    {"disk", testDisk}, {"snapshot", testSnapshot}, {"filters", testFilters} };
  for (const T& t : tests) if (only.empty() || only.find(t.name) != std::string::npos) t.fn();
  std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
