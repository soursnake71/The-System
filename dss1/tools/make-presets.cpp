// Builds the Omega DSS-1 preset disk (dss1/presets/OMEGA.img and .hfe): four systems of 32 programs, made the way a
// DSS-1 owner makes sounds without a sampler: harmonic synthesis (as F2 HARMONIC SYNTH does, a sum of up to 128
// sine harmonics), drawn waves and a few computed one-shots, put in multisounds of one single cycle per octave band
// (each band only keeps the harmonics it can play cleanly), then programs using the machine's own parameters.
// These are new sounds for this app, not Korg's factory library (that one is on the owner's disks).
//   g++ -O2 -std=c++17 dss1/tools/make-presets.cpp -o make-presets && ./make-presets dss1/presets
#include "../core/files.h"
#include <cstdio>
#include <functional>
#include <string>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
using namespace dss;

static const double RATE32 = 31189.1;   // what the DSS-1's "32 kHz" divider gives (32 MHz / 1026) with TUNE centred
static double midiHz(double n) { return 440.0 * std::pow(2.0, (n - 69) / 12.0); }

// a multisound of single cycles, one per octave band, from a harmonic spectrum (amplitude and phase per harmonic)
using Spectrum = std::function<void(int h, double& amp, double& ph)>;
static MultiSound harmonic(const std::string& name, Spectrum spec, double brightness = 1.0) {
  MultiSound m; m.name = name; m.name.resize(8, ' '); m.loop = true;
  const int lens[6] = {512, 256, 128, 64, 32, 16};
  uint32_t at = 0;
  for (int b = 0; b < 6; b++) {
    int L = lens[b];
    double f0 = RATE32 / L;                         // the cycle's pitch at "32 kHz"
    double n0 = 69 + 12 * std::log2(f0 / 440.0);
    int orig = (int)std::ceil(n0 - 0.0001);         // the note it is tuned up to
    double cents = (orig - n0) * 100;
    int tune = 64 + (int)std::lround(cents / (100.0 / 63));
    double fTop = midiHz(orig + 12);
    int hmax = std::min(L / 2 - 1, (int)(14000.0 * brightness / fTop));
    if (hmax < 1) hmax = 1;
    std::vector<double> w(L, 0.0);
    for (int h = 1; h <= hmax && h <= 128; h++) {
      double a = 0, ph = 0; spec(h, a, ph);
      if (a == 0) continue;
      for (int i = 0; i < L; i++) w[i] += a * std::sin(2 * M_PI * h * i / L + ph);
    }
    double pk = 1e-9; for (double x : w) pk = std::max(pk, std::fabs(x));
    for (double x : w) m.pcm.push_back((int16_t)std::lround(x / pk * 2000));
    Sound s; s.orig = (uint8_t)orig; s.top = (uint8_t)(orig + 9);   // 9 above: the next band takes over a little below its own pitch, so bend keeps 3 semitones s.tune = (uint8_t)tune;
    s.start = at; s.len = L; s.loopStart = at; s.loopLen = L; s.fs = 0;
    m.sounds.push_back(s); at += L;
  }
  // the first band also plays everything below it (pitched down)
  return m;
}
// a one-shot (or looped tail) sample at "32 kHz", tuned so that orig sounds at its natural pitch
static MultiSound oneShot(const std::string& name, const std::vector<double>& x, int orig, uint32_t loopFrom, bool loop) {
  MultiSound m; m.name = name; m.name.resize(8, ' '); m.loop = loop;
  double pk = 1e-9; for (double v : x) pk = std::max(pk, std::fabs(v));
  for (double v : x) m.pcm.push_back((int16_t)std::lround(v / pk * 2000));
  // the natural pitch is the original key; keys above top + 9 are left to the last sound, so put orig high
  Sound s; s.orig = (uint8_t)orig; s.top = (uint8_t)std::min(127, orig + 12); s.tune = 64; s.start = 0; s.len = (uint32_t)x.size();
  s.loopStart = loopFrom; s.loopLen = (uint32_t)x.size() - loopFrom; m.sounds.push_back(s);
  return m;
}

// one-shots made at several pitches, one sound per octave (keys above a multisound's last top key are silent)
static MultiSound pitchedShots(const std::string& name, std::function<std::vector<double>(double hz)> make, std::vector<int> origs) {
  MultiSound m; m.name = name; m.name.resize(8, ' '); m.loop = false;
  uint32_t at = 0;
  for (size_t k = 0; k < origs.size(); k++) {
    auto x = make(midiHz(origs[k]));
    double pk = 1e-9; for (double v : x) pk = std::max(pk, std::fabs(v));
    for (double v : x) m.pcm.push_back((int16_t)std::lround(v / pk * 2000));
    Sound s; s.orig = (uint8_t)origs[k]; s.top = (uint8_t)(k + 1 < origs.size() ? origs[k + 1] - 1 : std::min(127, origs[k] + 11)); s.tune = 64;
    s.start = at; s.len = (uint32_t)x.size(); s.loopStart = at; s.loopLen = (uint32_t)x.size(); m.sounds.push_back(s); at += (uint32_t)x.size();
  }
  return m;
}

// ---- spectra ----
static Spectrum saw() { return [](int h, double& a, double& p) { a = 1.0 / h; p = 0; }; }
static Spectrum square() { return [](int h, double& a, double& p) { a = (h & 1) ? 1.0 / h : 0; p = 0; }; }
static Spectrum pulse(double duty) { return [duty](int h, double& a, double& p) { a = std::fabs(std::sin(M_PI * h * duty)) / h; p = 0; }; }
static Spectrum triangle() { return [](int h, double& a, double& p) { a = (h & 1) ? 1.0 / (h * h) : 0; p = ((h / 2) & 1) ? M_PI : 0; }; }
static Spectrum organ(std::vector<double> bars) {   // drawbars 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1'
  return [bars](int h, double& a, double& p) {
    static const int H[9] = {1, 3, 2, 4, 6, 8, 10, 12, 16};   // relative to the 16' (h = 1 is 16')
    a = 0; p = 0; for (int i = 0; i < 9 && i < (int)bars.size(); i++) if (H[i] == h) a = bars[i] / 8.0;
  };
}
static Spectrum formant(double f1, double f2, double f3, double base, double tilt) {   // vowel-like
  return [=](int h, double& a, double& p) {
    double f = base * h;
    auto pk = [&](double fc, double bw) { double d = (f - fc) / bw; return 1.0 / (1 + d * d); };
    a = (pk(f1, 90) + 0.6 * pk(f2, 120) + 0.3 * pk(f3, 160)) * std::pow(h, -tilt);
    p = h * 0.7;
  };
}
static Spectrum bell() { return [](int h, double& a, double& p) { static const double A[] = {0, 1, 0, .6, 0, .35, .5, 0, .3, 0, .25, .2, 0, .15}; a = h < 14 ? A[h] : 0.02 / h; p = h; }; }
static Spectrum strings() { return [](int h, double& a, double& p) { a = (1.0 / h) * (1 + 0.6 * std::sin(h * 0.9)); p = h * 1.3; }; }
static Spectrum brass() { return [](int h, double& a, double& p) { a = std::exp(-0.12 * h) * (h < 3 ? 0.8 : 1.0); p = 0; }; }
static Spectrum clarinet() { return [](int h, double& a, double& p) { a = (h & 1) ? 1.0 / std::pow(h, 0.8) : 0.05 / h; p = 0; }; }
static Spectrum digital(int seed) { return [seed](int h, double& a, double& p) { unsigned r = (unsigned)(h * 2654435761u + seed * 40503u); a = ((r >> 13) % 100) / 100.0 / std::sqrt(h); p = (r % 628) / 100.0; }; }
static Spectrum epiano() { return [](int h, double& a, double& p) { a = h == 1 ? 1 : (h == 2 ? .35 : (h == 3 ? .15 : (h == 7 ? .25 : (h == 8 ? .15 : .02 / h)))); p = 0; }; }
static Spectrum vox() { return formant(700, 1220, 2600, 125, 0.4); }
static Spectrum ooh() { return formant(300, 870, 2240, 125, 0.6); }

// ---- one-shots ----
static std::vector<double> pluck(double hz, double secs, double damp) {   // Karplus-Strong at the "32 kHz" rate
  int n = (int)(secs * RATE32), L = (int)std::lround(RATE32 / hz);
  std::vector<double> d(L), out; unsigned r = 1;
  for (auto& v : d) { r = r * 1103515245 + 12345; v = ((r >> 16) & 0x7FFF) / 16384.0 - 1; }
  for (int i = 0; i < n; i++) { int k = i % L; double nx = d[(k + 1) % L]; double y = damp * 0.5 * (d[k] + nx); out.push_back(d[k]); d[k] = y; }
  return out;
}
static std::vector<double> noise(double secs, double lp) {
  int n = (int)(secs * RATE32); std::vector<double> out; unsigned r = 7; double z = 0;
  for (int i = 0; i < n; i++) { r = r * 1103515245 + 12345; double v = ((r >> 16) & 0x7FFF) / 16384.0 - 1; z += (v - z) * lp; out.push_back(z); }
  return out;
}
static std::vector<double> kick() { std::vector<double> o; double ph = 0; for (int i = 0; i < 12000; i++) { double t = i / RATE32; double f = 45 + 120 * std::exp(-t * 30); ph += 2 * M_PI * f / RATE32; o.push_back(std::sin(ph) * std::exp(-t * 6)); } return o; }

// ---- programs ----
// offsets in the 80-byte program (service manual, program parameter map)
enum {
  O_MIX1 = 0, O_MIX2, O_ABINT, O_NOISE, O_VCFMODE, O_EGPOL, O_CUT, O_EGINT, O_RESO, O_KBD, O_MGF, O_MGD, O_MGI,
  O_FA, O_FD, O_FBP, O_FSL, O_FS, O_FR, O_VKBD, O_LEVEL, O_AA, O_AD, O_ABP, O_ASL, O_AS, O_AR,
  O_VSAB, O_VSCUT, O_VSFA, O_VSFD, O_VSFSL, O_VSLEV, O_VSAA, O_VSAD, O_VSASL, O_ATMG, O_ATVCF, O_ATSEL, O_ATVCA,
  O_BEND, O_SWEEP, O_TREBLE, O_BASS, O_MGA, O_MGB, O_D1T = 46, O_D1FB = 48, O_D1EL, O_D1MA, O_D1MB, O_D2IN,
  O_D2T = 53, O_D2FB = 55, O_D2EL, O_D2MA, O_D2MB, O_D2INV, O_MS1, O_MS2, O_MAXBEND, O_SYNC, O_DAC, O_OCT1, O_OCT2,
  O_DETUNE, O_INTERVAL, O_MGSEL, O_MGFREQ, O_MGINT, O_MGDLY, O_ABSEL, O_ABPOL, O_ABTIME, O_UNIDET, O_VSOSC, O_ASSIGN, O_UNIVOICES
};
struct P {
  Program g;
  P(const char* name) { initProgram(g); std::string n = name; n.resize(8, ' '); std::memcpy(g.name, n.data(), 8); g.p[O_LEVEL] = 50; }
  P& set(int o, int v) { g.p[o] = (uint8_t)v; return *this; }
  P& osc(int ms1, int ms2, int mix1, int oct1 = 1, int oct2 = 1, int detune = 0, int interval = 0) {
    g.p[O_MS1] = (uint8_t)ms1; g.p[O_MS2] = (uint8_t)ms2; g.p[O_MIX1] = (uint8_t)mix1; g.p[O_MIX2] = (uint8_t)(100 - mix1);
    g.p[O_OCT1] = (uint8_t)oct1; g.p[O_OCT2] = (uint8_t)oct2; g.p[O_DETUNE] = (uint8_t)detune; g.p[O_INTERVAL] = (uint8_t)interval; return *this; }
  P& vcf(int cut, int reso, int egint, int kbd, int a, int d, int bp, int sl, int s, int r) {
    int v[10] = {cut, reso, egint, kbd, a, d, bp, sl, s, r}; int o[10] = {O_CUT, O_RESO, O_EGINT, O_KBD, O_FA, O_FD, O_FBP, O_FSL, O_FS, O_FR};
    for (int i = 0; i < 10; i++) g.p[o[i]] = (uint8_t)v[i]; return *this; }
  P& vca(int a, int d, int bp, int sl, int s, int r) { int v[6] = {a, d, bp, sl, s, r}; int o[6] = {O_AA, O_AD, O_ABP, O_ASL, O_AS, O_AR}; for (int i = 0; i < 6; i++) g.p[o[i]] = (uint8_t)v[i]; return *this; }
  P& ddl1(int ms, int fb, int el, int ma = 0, int mb = 0) { g.p[O_D1T] = (uint8_t)(ms & 0x7F); g.p[O_D1T + 1] = (uint8_t)(ms >> 7); g.p[O_D1FB] = (uint8_t)fb; g.p[O_D1EL] = (uint8_t)el; g.p[O_D1MA] = (uint8_t)ma; g.p[O_D1MB] = (uint8_t)mb; return *this; }
  P& ddl2(int ms, int fb, int el, int ma = 0, int mb = 0, int fromD1 = 0) { g.p[O_D2T] = (uint8_t)(ms & 0x7F); g.p[O_D2T + 1] = (uint8_t)(ms >> 7); g.p[O_D2FB] = (uint8_t)fb; g.p[O_D2EL] = (uint8_t)el; g.p[O_D2MA] = (uint8_t)ma; g.p[O_D2MB] = (uint8_t)mb; g.p[O_D2IN] = (uint8_t)fromD1; return *this; }
  P& mg(int sel, int freq, int intensity, int delay) { g.p[O_MGSEL] = (uint8_t)sel; g.p[O_MGFREQ] = (uint8_t)freq; g.p[O_MGINT] = (uint8_t)intensity; g.p[O_MGDLY] = (uint8_t)delay; return *this; }
  P& vel(int cut, int lev) { g.p[O_VSCUT] = (uint8_t)cut; g.p[O_VSLEV] = (uint8_t)lev; return *this; }
  P& unison(int voices, int detune) { g.p[O_ASSIGN] = 2; g.p[O_UNIVOICES] = (uint8_t)voices; g.p[O_UNIDET] = (uint8_t)detune; return *this; }
  P& eq(int bass, int treble) { g.p[O_BASS] = (uint8_t)(bass + 4); g.p[O_TREBLE] = (uint8_t)(treble + 4); return *this; }
};

// the programs after the hand-made ones are variations of them (soft, bright, wide), each with its own name, so all
// 32 places hold a different sound
static Program variation(const Program& b, int kind) {
  Program g = b; uint8_t* p = g.p; auto cl = [](int v, int lo, int hi) { return (uint8_t)std::max(lo, std::min(hi, v)); };
  static const char* tag[] = {"SF", "BR", "WD"};
  if (kind == 0) { p[6] = cl(p[6] - 25, 12, 127); p[7] = cl(p[7] * 6 / 10, 0, 63); p[21] = cl(p[21] + 12, 0, 40); p[26] = cl(p[26] + 10, 0, 50); p[13] = cl(p[13] + 8, 0, 45); }
  else if (kind == 1) { p[6] = cl(p[6] + 25, 0, 118); p[8] = cl(p[8] + 10, 0, 48); p[7] = cl(p[7] + 10, 0, 63); p[42] = cl(p[42] + 2, 0, 12); }
  else { p[67] = cl(p[67] + 10, 0, 63); p[46] = 25; p[47] = 0; p[48] = 0; p[49] = 9; p[50] = 0; p[51] = 40; p[44] = cl(p[44], 8, 30); p[45] = cl(p[45], 8, 30);
         p[53] = 31; p[54] = 0; p[55] = 0; p[56] = 9; p[57] = 0; p[58] = 40; p[52] = 0; p[59] = 1; }
  // name: the base shortened word by word to 6 letters, then -S (soft), -B (bright) or -W (wide)
  std::vector<std::string> w; { std::string cur; for (char c : std::string(b.name, 8)) { if (c == ' ') { if (!cur.empty()) w.push_back(cur); cur.clear(); } else cur += c; } if (!cur.empty()) w.push_back(cur); }
  auto joined = [&] { std::string j; for (auto& x : w) j += (j.empty() ? "" : " ") + x; return j; };
  while (joined().size() > 6) { size_t L = 0; for (size_t i = 1; i < w.size(); i++) if (w[i].size() >= w[L].size()) L = i; if (w[L].size() <= 1) break; w[L].pop_back(); }
  std::string n = joined(); n.resize(6, ' '); n += '-'; n += tag[kind][0]; std::memcpy(g.name, n.data(), 8);
  return g;
}
static void finish(SystemDisk& sd, int sys, std::vector<P>& ps) {
  const int n = (int)ps.size();
  for (int i = 0; i < 32; i++) {
    Program g = i < n ? ps[i].g : variation(ps[(i - n) % n].g, ((i - n) / n) % 3);
    int mi = 0;
    for (int o : {g.p[O_MS1], g.p[O_MS2]}) if (o < (int)sd.ms[sys].size()) mi = std::max(mi, sd.ms[sys][o].maxInterval());
    g.p[O_MAXBEND] = (uint8_t)std::max(0, 12 - mi);
    if (g.p[O_BEND] > g.p[O_MAXBEND]) g.p[O_BEND] = g.p[O_MAXBEND];
    sd.prog[sys][i] = g;
  }
}

int main(int argc, char** argv) {
  std::string dir = argc > 1 ? argv[1] : ".";
  SystemDisk sd;
  // ===== System A: classic analog-style waves =====
  auto& A = sd.ms[0];
  A = {harmonic("SAW     ", saw()), harmonic("SQUARE  ", square()), harmonic("PULSE25 ", pulse(0.25)), harmonic("PULSE12 ", pulse(0.125)),
       harmonic("TRIANGLE", triangle()), harmonic("BRASS   ", brass()), harmonic("STRINGS ", strings()), harmonic("ORGAN 1 ", organ({8, 8, 8, 0, 0, 0, 0, 0, 0})),
       harmonic("ORGAN 2 ", organ({8, 0, 8, 6, 0, 4, 0, 0, 6})), harmonic("CLARINET", clarinet()), harmonic("VOX AH  ", vox()), harmonic("VOX OOH ", ooh()),
       harmonic("BELL    ", bell()), harmonic("E.PIANO ", epiano()), harmonic("DIGI 1  ", digital(1)), harmonic("DIGI 2  ", digital(2))};
  std::vector<P> a = {
    P("SAW LEAD").osc(0, 0, 50, 1, 1, 6).vcf(70, 20, 30, 40, 0, 30, 40, 40, 40, 10).vca(0, 63, 63, 63, 63, 8).ddl1(320, 6, 6),
    P("SQR BASS").osc(1, 0, 70, 0, 0, 3).vcf(30, 30, 45, 32, 0, 22, 10, 30, 0, 8).vca(0, 40, 40, 40, 50, 6).vel(20, 20),
    P("POLYSYN ").osc(0, 2, 50, 1, 1, 8).vcf(55, 10, 25, 30, 6, 40, 30, 40, 30, 20).vca(3, 63, 63, 63, 63, 22).ddl1(180, 4, 5, 20, 0).ddl2(240, 4, 5, 0, 20),
    P("BRASSY  ").osc(5, 0, 60, 1, 1, 5).vcf(45, 8, 40, 32, 10, 35, 40, 40, 32, 14).vca(6, 63, 63, 63, 63, 14).vel(25, 15),
    P("STRINGS ").osc(6, 6, 50, 1, 1, 10).vcf(80, 0, 10, 20, 24, 50, 50, 50, 50, 30).vca(24, 63, 63, 63, 63, 34).ddl1(25, 0, 9, 40, 0).ddl2(31, 0, 9, 0, 40).mg(3, 20, 2, 10),
    P("ORGAN 1 ").osc(7, 7, 100).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 4).vca(0, 63, 63, 63, 63, 4).mg(3, 22, 3, 0).ddl1(12, 0, 7, 45, 0),
    P("ORGAN 2 ").osc(8, 8, 100).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 4).vca(0, 63, 63, 63, 63, 4).ddl1(8, 0, 8, 50, 0).ddl2(11, 0, 8, 0, 50),
    P("CLARINET").osc(9, 0, 100).vcf(60, 4, 12, 40, 10, 40, 40, 40, 40, 10).vca(8, 63, 63, 63, 63, 10).mg(1, 24, 2, 20),
    P("VOX PAD ").osc(10, 11, 55, 1, 1, 9).vcf(90, 0, 10, 30, 28, 50, 50, 50, 50, 34).vca(30, 63, 63, 63, 63, 38).ddl1(400, 9, 7).ddl2(530 > 500 ? 500 : 530, 8, 7),
    P("BELLS   ").osc(12, 12, 60, 1, 2, 4).vcf(110, 0, 0, 20, 0, 63, 63, 63, 63, 40).vca(0, 40, 20, 30, 0, 40).ddl1(260, 8, 8),
    P("E.PIANO ").osc(13, 13, 60, 1, 1, 5).vcf(90, 0, 20, 40, 0, 35, 20, 30, 20, 20).vca(0, 45, 30, 35, 0, 22).vel(30, 30).ddl1(15, 0, 6, 40, 0),
    P("DIGITAL ").osc(14, 15, 50, 1, 2, 6).vcf(75, 18, 30, 30, 0, 40, 30, 40, 30, 20).vca(0, 63, 63, 63, 63, 20).ddl1(330, 7, 6),
    P("SYNC LD ").osc(0, 0, 0, 1, 1, 0, 7).set(O_SYNC, 1).vcf(80, 10, 20, 40, 0, 40, 40, 40, 40, 10).vca(0, 63, 63, 63, 63, 10).mg(2, 6, 10, 0),
    P("SWEEPER ").osc(0, 1, 50, 1, 1, 12).vcf(20, 45, 60, 30, 50, 63, 63, 50, 30, 40).vca(30, 63, 63, 63, 63, 40).ddl1(450, 10, 8).ddl2(300, 9, 8, 0, 0, 1),
    P("UNISON  ").osc(0, 0, 50, 1, 1, 8).unison(3, 5).vcf(65, 22, 30, 32, 0, 35, 30, 35, 30, 14).vca(0, 63, 63, 63, 63, 14),
    P("TRI FLUT").osc(4, 0, 100, 2).vcf(90, 0, 8, 40, 6, 50, 50, 50, 50, 10).vca(6, 63, 63, 63, 63, 10).mg(1, 24, 2, 25).ddl1(200, 3, 5),
    P("PLUCKER ").osc(2, 3, 50, 1, 1, 7).vcf(40, 26, 50, 40, 0, 25, 0, 28, 0, 14).vca(0, 30, 10, 28, 0, 14).vel(30, 20).ddl1(240, 6, 7),
    P("6-BIT   ").osc(0, 1, 50).set(O_DAC, 0).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 8).vca(0, 63, 63, 63, 63, 8),
  };
  finish(sd, 0, a);
  // ===== System B: keys, bells and mallets =====
  auto& B = sd.ms[1];
  B = {harmonic("EP TINE ", epiano()), harmonic("BELL    ", bell()), harmonic("GLOCK   ", [](int h, double& x, double& p) { x = (h == 1) ? 1 : (h == 4 ? .5 : (h == 9 ? .3 : 0)); p = 0; }),
       harmonic("CLAV    ", pulse(0.1)), harmonic("HARPSI  ", [](int h, double& x, double& p) { x = std::fabs(std::sin(h * 0.45)) / std::sqrt(h); p = 0; }),
       harmonic("VIBES   ", [](int h, double& x, double& p) { x = (h == 1) ? 1 : (h == 4 ? .3 : (h == 10 ? .1 : 0)); p = 0; }),
       harmonic("MARIMBA ", [](int h, double& x, double& p) { x = (h == 1) ? 1 : (h == 4 ? .15 : 0); p = 0; }),
       harmonic("PIANO   ", [](int h, double& x, double& p) { x = std::exp(-0.25 * h) * (1 + 0.3 * std::cos(h)); p = h * 0.3; }),
       harmonic("ORGAN 3 ", organ({8, 4, 8, 8, 4, 8, 2, 2, 8})), harmonic("REED    ", clarinet()), harmonic("SAW     ", saw()), harmonic("SQUARE  ", square()),
       pitchedShots("PLUCK A ", [](double hz) { return pluck(hz, 0.5, 0.996); }, {33, 45, 57, 69, 81}), pitchedShots("PLUCK E ", [](double hz) { return pluck(hz, 0.35, 0.993); }, {40, 52, 64, 76, 88}),
       harmonic("DIGI 3  ", digital(3)), harmonic("TRIANGLE", triangle())};
  std::vector<P> b = {
    P("E.PIANO ").osc(0, 0, 60, 1, 1, 5).vcf(90, 0, 20, 40, 0, 35, 20, 30, 20, 20).vca(0, 45, 30, 35, 0, 22).vel(30, 30).ddl1(15, 0, 6, 40, 0),
    P("BELL TRE").osc(1, 2, 50, 1, 2, 3).vcf(115, 0, 0, 30, 0, 63, 63, 63, 63, 40).vca(0, 38, 20, 34, 0, 40).ddl1(310, 9, 9).ddl2(410, 9, 9),
    P("GLOCK   ").osc(2, 2, 100, 2).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 30).vca(0, 30, 10, 30, 0, 30).vel(0, 20),
    P("CLAVI   ").osc(3, 3, 60, 1, 2, 4).vcf(60, 20, 40, 40, 0, 18, 0, 25, 0, 6).vca(0, 25, 10, 25, 10, 6).vel(30, 25),
    P("HARPSICH").osc(4, 4, 60, 1, 2, 3).vcf(100, 0, 20, 40, 0, 30, 0, 30, 0, 18).vca(0, 32, 10, 30, 0, 20),
    P("VIBES   ").osc(5, 5, 100).vcf(110, 0, 0, 20, 0, 63, 63, 63, 63, 34).vca(0, 40, 20, 36, 0, 36).mg(3, 18, 2, 0).ddl1(16, 0, 7, 40, 0),
    P("MARIMBA ").osc(6, 6, 100).vcf(100, 0, 0, 30, 0, 63, 63, 63, 63, 20).vca(0, 22, 0, 24, 0, 20).vel(0, 30),
    P("PIANO   ").osc(7, 7, 60, 1, 1, 3).vcf(80, 0, 25, 45, 0, 40, 25, 34, 10, 22).vca(0, 50, 30, 40, 0, 24).vel(35, 35),
    P("FULL ORG").osc(8, 8, 100).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 4).vca(0, 63, 63, 63, 63, 4).ddl1(10, 0, 9, 55, 0).ddl2(13, 0, 9, 0, 55),
    P("REEDS   ").osc(9, 9, 60, 1, 1, 6).vcf(70, 6, 10, 40, 8, 50, 50, 50, 50, 12).vca(8, 63, 63, 63, 63, 12),
    P("NYLON   ").osc(12, 13, 50).vcf(100, 0, 0, 20, 0, 63, 63, 63, 63, 26).vca(0, 63, 63, 63, 63, 26).vel(0, 30).ddl1(180, 4, 5),
    P("TOY BOX ").osc(2, 15, 50, 2, 2, 6).vcf(110, 0, 0, 20, 0, 63, 63, 63, 63, 26).vca(0, 30, 10, 28, 0, 26).ddl1(250, 8, 9),
  };
  finish(sd, 1, b);
  // ===== System C: strings, pads, choirs =====
  auto& C = sd.ms[2];
  C = {harmonic("STRINGS ", strings()), harmonic("STRING 2", [](int h, double& x, double& p) { x = std::pow(h, -0.9) * (1 + 0.8 * std::sin(h * 1.7)); p = h * 2.1; }),
       harmonic("VOX AH  ", vox()), harmonic("VOX OOH ", ooh()), harmonic("VOX EE  ", formant(270, 2290, 3010, 125, 0.4)),
       harmonic("GLASS   ", [](int h, double& x, double& p) { x = (h % 3 == 1) ? 1.0 / h : 0; p = h; }), harmonic("WARM    ", [](int h, double& x, double& p) { x = std::exp(-0.35 * h); p = 0; }),
       harmonic("SAW     ", saw()), harmonic("PULSE25 ", pulse(0.25)), harmonic("DIGI 4  ", digital(4)), harmonic("DIGI 5  ", digital(5)),
       oneShot("BREATH  ", noise(1.0, 0.3), 72, 8000, true), harmonic("ORGAN 4 ", organ({0, 0, 8, 6, 0, 4, 0, 0, 0})), harmonic("BRASS   ", brass()),
       harmonic("TRIANGLE", triangle()), harmonic("SQUARE  ", square())};
  std::vector<P> c = {
    P("STRINGS ").osc(0, 1, 50, 1, 1, 10).vcf(85, 0, 8, 20, 26, 50, 50, 50, 50, 32).vca(26, 63, 63, 63, 63, 34).ddl1(23, 0, 10, 42, 0).ddl2(29, 0, 10, 0, 42),
    P("CHOIR AH").osc(2, 3, 50, 1, 1, 9).vcf(80, 0, 5, 20, 30, 50, 50, 50, 50, 36).vca(32, 63, 63, 63, 63, 38).ddl1(420, 9, 7).ddl2(500, 9, 7).mg(3, 20, 2, 20),
    P("CHOIR EE").osc(4, 2, 50, 1, 1, 9).vcf(90, 0, 5, 20, 30, 50, 50, 50, 50, 36).vca(32, 63, 63, 63, 63, 38).ddl1(380, 9, 7),
    P("GLASSPAD").osc(5, 6, 50, 2, 1, 8).vcf(70, 15, 30, 20, 40, 63, 50, 50, 30, 40).vca(36, 63, 63, 63, 63, 42).ddl1(470, 11, 9).ddl2(350, 10, 9, 0, 0, 1),
    P("WARM PAD").osc(6, 7, 60, 1, 1, 11).vcf(50, 10, 20, 20, 34, 60, 50, 50, 40, 38).vca(34, 63, 63, 63, 63, 40).ddl1(28, 0, 9, 40, 0).ddl2(34, 0, 9, 0, 40),
    P("ANALOG ST").osc(7, 8, 50, 1, 1, 12).vcf(70, 0, 15, 20, 24, 50, 50, 50, 50, 32).vca(24, 63, 63, 63, 63, 34).mg(3, 20, 2, 0).ddl1(20, 0, 10, 50, 0),
    P("WIND    ").osc(11, 3, 50).set(O_NOISE, 30).vcf(60, 30, 30, 20, 40, 63, 50, 50, 30, 40).vca(40, 63, 63, 63, 63, 40).ddl1(500, 10, 8),
    P("DIGI PAD").osc(9, 10, 50, 1, 1, 10).vcf(80, 10, 20, 20, 30, 55, 50, 50, 40, 36).vca(30, 63, 63, 63, 63, 38).ddl1(300, 9, 8).ddl2(450, 9, 8),
    P("BRASS EN").osc(13, 7, 60, 1, 1, 7).vcf(48, 6, 38, 30, 12, 40, 40, 40, 34, 16).vca(8, 63, 63, 63, 63, 16).vel(25, 15),
    P("SLOWSWEP").osc(7, 8, 50, 1, 1, 12).vcf(15, 40, 63, 20, 60, 63, 63, 63, 40, 50).vca(40, 63, 63, 63, 63, 50).ddl1(500, 12, 9).ddl2(480, 11, 9, 0, 0, 1),
  };
  finish(sd, 2, c);
  // ===== System D: bass, leads, percussion, effects =====
  auto& D = sd.ms[3];
  D = {harmonic("SAW     ", saw()), harmonic("SQUARE  ", square()), harmonic("PULSE12 ", pulse(0.125)), harmonic("FAT BASS", [](int h, double& x, double& p) { x = 1.0 / h + (h == 1 ? 0.8 : 0); p = 0; }),
       harmonic("TRIANGLE", triangle()), oneShot("KICK    ", kick(), 72, 0, false), oneShot("NOISE   ", noise(0.6, 0.9), 72, 4000, true),
       pitchedShots("PLUCK   ", [](double hz) { return pluck(hz, 0.45, 0.995); }, {36, 48, 60, 72, 84}), harmonic("DIGI 6  ", digital(6)), harmonic("DIGI 7  ", digital(7)), harmonic("BELL    ", bell()),
       harmonic("VOX AH  ", vox()), harmonic("BRASS   ", brass()), oneShot("HISS    ", noise(0.4, 0.2), 72, 2000, true), harmonic("ORGAN 1 ", organ({8, 8, 8, 0, 0, 0, 0, 0, 0})), harmonic("CLARINET", clarinet())};
  std::vector<P> d = {
    P("SYN BASS").osc(0, 1, 50, 0, 0, 4).vcf(28, 34, 48, 30, 0, 20, 10, 28, 0, 8).vca(0, 40, 40, 40, 50, 6).vel(25, 20),
    P("FAT BASS").osc(3, 3, 50, 0, 0, 8).vcf(40, 10, 30, 30, 0, 30, 20, 30, 20, 8).vca(0, 50, 50, 50, 55, 6),
    P("ACID    ").osc(0, 0, 100, 0).vcf(22, 52, 50, 30, 0, 16, 0, 22, 0, 6).vca(0, 63, 63, 63, 63, 4).set(O_VCFMODE, 1).vel(30, 0),
    P("SQR LEAD").osc(1, 2, 50, 1, 1, 6).vcf(70, 16, 20, 40, 0, 40, 40, 40, 40, 10).vca(0, 63, 63, 63, 63, 10).mg(3, 24, 3, 25).ddl1(330, 8, 7),
    P("TRI LEAD").osc(4, 4, 50, 1, 2, 4).vcf(100, 0, 0, 30, 0, 63, 63, 63, 63, 10).vca(0, 63, 63, 63, 63, 10).mg(3, 24, 3, 25).ddl1(380, 7, 6),
    P("KICK    ").osc(5, 5, 100).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 10).vca(0, 63, 63, 63, 63, 10).set(O_ASSIGN, 1),
    P("NOISE HT").osc(6, 6, 100).vcf(110, 20, 0, 30, 0, 63, 63, 63, 63, 6).vca(0, 14, 0, 16, 0, 6).set(O_VCFMODE, 0),
    P("PLUCK   ").osc(7, 7, 100).vcf(100, 0, 0, 20, 0, 63, 63, 63, 63, 20).vca(0, 63, 63, 63, 63, 20).vel(0, 30).ddl1(230, 6, 7),
    P("DIGI LD ").osc(8, 9, 50, 1, 1, 7).vcf(80, 20, 20, 40, 0, 40, 40, 40, 40, 12).vca(0, 63, 63, 63, 63, 12).ddl1(280, 8, 7).ddl2(420, 8, 7),
    P("SPACEBEL").osc(10, 11, 50, 2, 1, 9).vcf(100, 10, 0, 20, 0, 63, 63, 63, 63, 44).vca(0, 40, 20, 34, 0, 44).ddl1(500, 13, 10).ddl2(470, 12, 10, 30, 30, 1),
    P("SYNBRASS").osc(12, 0, 60, 1, 1, 6).vcf(40, 12, 42, 32, 12, 38, 40, 40, 30, 14).vca(8, 63, 63, 63, 63, 14).vel(30, 10),
    P("WIND FX ").osc(13, 13, 100).vcf(50, 50, 40, 0, 50, 63, 63, 63, 40, 50).vca(40, 63, 63, 63, 63, 50).mg(3, 6, 8, 0).ddl1(500, 12, 9),
    P("ORGAN   ").osc(14, 14, 100).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 4).vca(0, 63, 63, 63, 63, 4).ddl1(10, 0, 8, 50, 0),
    P("WOODWIND").osc(15, 4, 70).vcf(70, 6, 10, 40, 8, 50, 50, 50, 50, 12).vca(8, 63, 63, 63, 63, 12).mg(1, 24, 2, 30),
    P("8-BIT   ").osc(1, 2, 50, 1, 2).set(O_DAC, 2).vcf(127, 0, 0, 0, 0, 63, 63, 63, 63, 6).vca(0, 63, 63, 63, 63, 6),
  };
  finish(sd, 3, d);
  uint32_t total[4] = {};
  for (int s = 0; s < 4; s++) for (auto& m : sd.ms[s]) total[s] += (uint32_t)m.pcm.size();
  for (int s = 0; s < 4; s++) printf("system %c: %zu multisounds, %u words\n", 'A' + s, sd.ms[s].size(), total[s]);
  auto img = sd.build();
  FILE* f = fopen((dir + "/OMEGA.img").c_str(), "wb"); fwrite(img.data(), 1, img.size(), f); fclose(f);
  auto h = hfe::write(img);
  f = fopen((dir + "/OMEGA.hfe").c_str(), "wb"); fwrite(h.data(), 1, h.size(), f); fclose(f);
  printf("wrote %s/OMEGA.img and OMEGA.hfe\n", dir.c_str());
}
