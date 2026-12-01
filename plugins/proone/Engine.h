// Omega Pro-One engine: a line-for-line C++ port of proone/engine.js (the circuit notes are there).
// proone/tools/compare.mjs renders the same score with both and checks the samples match.
#pragma once
// switch values are exact small integers, compared with == as in engine.js
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wfloat-equal"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include <algorithm>
#include <cstdlib>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace proone {

struct PDef { const char* id; const char* name; double def, min, max; int steps; const char* group; const char* choices; };
#include "Params.inc"
static constexpr int NP = pid::count;
struct Step { int n = -1; bool tie = false, acc = false; };
struct PresetDef { const char* name; const char* cat; double v[NP]; const char* seq1; const char* seq2; };
#include "Presets.inc"

static constexpr int MAXSTEPS = 64, SUB = 32;
static constexpr double TWO_PI = 6.283185307179586, LN2 = 0.6931471805599453;
inline double tanhA(double x) { if (x > 3) return 1; if (x < -3) return -1; const double x2 = x * x; return x * (27 + x2) / (27 + 9 * x2); }
inline double clampd(double x, double a, double b) { return x < a ? a : x > b ? b : x; }
inline double blep(double t, double dt) { if (t < dt) { const double x = t / dt; return x + x - x * x - 1; } if (t > 1 - dt) { const double x = (t - 1) / dt; return x * x + x + x + 1; } return 0; }
inline double jsround(double x) { return std::floor(x + 0.5); }
inline long jsmod(long a, long n) { return ((a % n) + n) % n; }
static const double CLK_Q[6] = {1, .5, .25, .125, 1.0 / 3, 1.0 / 6};
static const double DLY_Q[9] = {.125, .25, .375, 1.0 / 3, .5, .75, 2.0 / 3, 1, 1.5};

// "!C2 . C3~" <-> steps (presets.js parseSeq / seqText)
inline std::vector<Step> parseSeq(const std::string& s) {
    std::vector<Step> out; size_t i = 0;
    static const int NAMES[7] = {9, 11, 0, 2, 4, 5, 7};   // A..G
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') i++;
        size_t j = i; while (j < s.size() && s[j] != ' ') j++;
        std::string t = s.substr(i, j - i); i = j;
        if (t.empty()) continue;
        Step st;
        if (t == ".") { out.push_back(st); continue; }
        if (t[0] == '!') { st.acc = true; t = t.substr(1); }
        if (!t.empty() && t.back() == '~') { st.tie = true; t.pop_back(); }
        if (t.empty() || t[0] < 'A' || t[0] > 'G') continue;
        int n = NAMES[t[0] - 'A']; size_t k = 1;
        if (k < t.size() && t[k] == '#') { n++; k++; } else if (k < t.size() && t[k] == 'b') { n--; k++; }
        st.n = 12 * (std::atoi(t.c_str() + k) + 1) + n;
        if ((int) out.size() < MAXSTEPS) out.push_back(st);
    }
    return out;
}
inline std::string seqText(const std::vector<Step>& v) {
    static const char* N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    std::string s;
    for (auto& x : v) {
        if (!s.empty()) s += ' ';
        if (x.n < 0) { s += '.'; continue; }
        if (x.acc) s += '!';
        s += N[x.n % 12]; s += std::to_string(x.n / 12 - 1);
        if (x.tie) s += '~';
    }
    return s;
}

/* ---------------- REV7-style reverb ---------------- */
static const double REV_PROG[10][7] = {
  {1.6, 9, .7, 1, 0, 1, 40}, {0.8, 4.5, .9, .9, 0, .9, 60}, {1.1, 6, .8, 1, 0, 1, 120}, {1.25, 2.5, .35, 1.1, 0, 1.15, 50},
  {1.0, 7, 1.3, .15, 0, .6, 40}, {0.6, 3.5, 1.3, .15, 0, .6, 40}, {0.9, 3, .6, 1.1, 1, 1.1, 40}, {0.9, 5, 1.2, .2, 2, .9, 40},
  {0.7, 2, .5, 1, 0, 1.2, 80}, {2.2, 14, .9, 1.1, 0, .8, 30}};
static const double FDN_MS[8] = {29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1}, DIF_MS[4] = {4.71, 3.59, 12.73, 9.31};

struct Rev7 {
    double fs; long preN; std::vector<double> pre; long pw = 0;
    std::vector<double> lines[8]; long lw[8] {}; double lp[8] {};
    std::vector<double> difs[4]; long dw[4] {};
    double bw1 = 0, bw2 = 0, hp = 0, mph = 0, gEnv = 0, gHold = 0, gGain = 0;
    double len[8] {}, g[8] {}, damp[8] {}; long dlen[4] {};
    long tapT[12] {}; double tapG[12] {}, X[8] {};
    double difK = .6, erL = 1, ltL = 1, gateT = 0, bwK = 1, hpK = 0, mInc = 0; long preD = 1; int gate = 0;
    explicit Rev7(double f) : fs(f) {
        auto ms = [&](double n) { return (long) std::ceil(n * fs / 1000); };
        preN = ms(600); pre.assign((size_t) preN, 0.0);
        for (int i = 0; i < 8; i++) lines[i].assign((size_t) (ms(FDN_MS[i] * 2.3) + 8), 0.0);
        for (int i = 0; i < 4; i++) difs[i].assign((size_t) (ms(DIF_MS[i] * 2.3) + 2), 0.0);
    }
    void setup(const double* p) {
        const double* pr = REV_PROG[(int) p[pid::revProg]]; const double size = pr[0];
        double rt = .3 * std::pow(100.0, p[pid::revTime]); if (pr[4] != 0) rt = std::min(rt, 1.6);
        const double hi = .1 + .9 * p[pid::revHigh];
        for (int i = 0; i < 8; i++) {
            const double L = std::min((double) lines[i].size() - 4, FDN_MS[i] * size * fs / 1000); len[i] = L;
            g[i] = std::pow(10.0, -3 * L / (rt * fs));
            const double r = std::pow(10.0, -3 * L / (rt * hi * fs)) / g[i];
            damp[i] = (1 - r) / (1 + r);
        }
        for (int i = 0; i < 4; i++) dlen[i] = std::max(1L, std::min((long) difs[i].size() - 1, (long) jsround(DIF_MS[i] * size * fs / 1000)));
        difK = std::min(.78, (.45 + .3 * p[pid::revDiff]) * pr[5]);
        preD = std::max(1L, (long) jsround(p[pid::revPre] * p[pid::revPre] * .2 * fs));
        for (int i = 0; i < 12; i++) {
            double t, gg;
            if (pr[4] == 2) { t = (i + 1) * (40 + 400 * p[pid::revTime]) / 12; gg = .15 + .85 * (i + 1) / 12; }
            else { t = pr[1] * std::pow(i + 1.0, 1.15) * (1 + .18 * std::sin(i * 2.7)); gg = std::pow(.84, i) * ((i & 1) ? .9 : 1); }
            tapT[i] = (long) std::min((double) (preN - preD - 2), jsround(t * fs / 1000)); tapG[i] = gg * .35;
        }
        erL = pr[2] * (.3 + 1.1 * p[pid::revER]); ltL = pr[3] * (1.3 - p[pid::revER]);
        gate = (int) pr[4]; gateT = (.08 + .6 * p[pid::revTime]) * fs;
        const double bw = 2000 * std::pow(8.0, p[pid::revLPF]); bwK = 1 - std::exp(-TWO_PI * std::min(bw, .45 * fs) / fs);
        hpK = 1 - std::exp(-TWO_PI * pr[6] / fs); mInc = .7 / fs;
    }
    void tick(double x, double* o) {
        hp += (x - hp) * hpK; x -= hp;
        bw1 += (x - bw1) * bwK; bw2 += (bw1 - bw2) * bwK; x = bw2;
        const long N = preN; pre[(size_t) pw] = x;
        const long base = pw - preD; pw = (pw + 1) % N;
        double eL = 0, eR = 0;
        for (int i = 0; i < 12; i++) { const double v = pre[(size_t) jsmod(base - tapT[i], N)] * tapG[i]; if (i & 1) eR += v; else eL += v; }
        double d = pre[(size_t) jsmod(base, N)];
        const double a = std::abs(x); gEnv = std::max(a, gEnv * .9995);
        if (gEnv > .02) gHold = gateT;
        for (int i = 0; i < 4; i++) {
            auto& b = difs[i]; const long w = dw[i], L = (long) b.size(); const double r = b[(size_t) ((w - dlen[i] + L) % L)], v = d + difK * r;
            b[(size_t) w] = v; d = r - difK * v; dw[i] = (w + 1) % L;
        }
        mph += mInc; if (mph >= 1) mph -= 1;
        const double m = std::sin(TWO_PI * mph);
        for (int i = 0; i < 8; i++) {
            auto& b = lines[i]; const long L = (long) b.size();
            double dl = len[i]; if (i == 0) dl += 12 * m; else if (i == 5) dl -= 9 * m;
            const double rp = (double) lw[i] - dl, fi = std::floor(rp), fr = rp - fi;
            const long j0 = jsmod((long) fi, L), j1 = (j0 + 1) % L;
            const double y = b[(size_t) j0] + (b[(size_t) j1] - b[(size_t) j0]) * fr;
            lp[i] = y + (lp[i] - y) * damp[i];
            X[i] = lp[i] * g[i];
        }
        for (int h = 1; h < 8; h <<= 1) for (int i = 0; i < 8; i += h << 1) for (int j = i; j < i + h; j++) { const double u = X[j], v = X[j + h]; X[j] = u + v; X[j + h] = u - v; }
        const double s = .35355339059327373;
        double lL = 0, lR = 0;
        for (int i = 0; i < 8; i++) {
            auto& b = lines[i]; const long L = (long) b.size(); const double v = X[i] * s + d * ((i & 1) ? -.5 : .5);
            b[(size_t) lw[i]] = v; lw[i] = (lw[i] + 1) % L;
            if (i & 1) lR += lp[i]; else lL += lp[i];
        }
        double gl = 1;
        if (gate == 1) { if (gHold > 0) { gHold--; gGain += (1 - gGain) * .01; } else gGain *= .996; gl = gGain; }
        o[0] = (eL * erL + lL * .5 * ltL) * gl; o[1] = (eR * erL + lR * .5 * ltL) * gl;
    }
};

/* ---------------- TC 2290-style delay ---------------- */
struct TC2290 {
    double fs; long N; std::vector<double> bl, br; long w = 0;
    double dSm = -1, ph = 0, hiL = 0, hiR = 0, loL = 0, loR = 0, env = 0, duck = 1;
    double dT = 1, fb = 0, depth = 0, rate = 0, hiK = 1, loK = 0, duckAmt = 0, aK = 0, rK = 0; bool ping = false;
    explicit TC2290(double f) : fs(f) { N = (long) std::ceil(fs * 2.2) + 16; bl.assign((size_t) N, 0.0); br.assign((size_t) N, 0.0); }
    void setup(const double* p, double bpm) {
        double ms = p[pid::dlySync] == 1 ? 60000 / bpm * DLY_Q[(int) p[pid::dlyDiv]] : 1 + 1999 * p[pid::dlyTime] * p[pid::dlyTime];
        dT = clampd(ms, 1, 2000) * fs / 1000; if (dSm < 0) dSm = dT;
        fb = p[pid::dlyFb]; depth = p[pid::dlyMod] * p[pid::dlyMod] * .006 * fs; rate = .05 * std::pow(200.0, p[pid::dlyRate]) / fs;
        hiK = 1 - std::exp(-TWO_PI * std::min(1000 * std::pow(18.0, p[pid::dlyHi]), .45 * fs) / fs);
        loK = 1 - std::exp(-TWO_PI * 20 * std::pow(40.0, p[pid::dlyLo]) / fs);
        duckAmt = p[pid::dlyDuck]; ping = p[pid::dlyPing] == 0;
        aK = 1 - std::exp(-1 / (.005 * fs)); rK = 1 - std::exp(-1 / (.3 * fs));
    }
    double read(const std::vector<double>& b, double pos) const {
        const double fi = std::floor(pos), fr = pos - fi; const long j0 = jsmod((long) fi, N), j1 = (j0 + 1) % N;
        return b[(size_t) j0] + (b[(size_t) j1] - b[(size_t) j0]) * fr;
    }
    void tick(double xl, double xr, double* o) {
        dSm += (dT - dSm) * .0004;
        ph += rate; if (ph >= 1) ph -= 1;
        const double mL = depth * (1 + std::sin(TWO_PI * ph)), mR = depth * (1 + std::cos(TWO_PI * ph));
        const double yl = read(bl, (double) w - dSm - mL), yr = read(br, (double) w - dSm - mR);
        hiL += (yl - hiL) * hiK; hiR += (yr - hiR) * hiK;
        loL += (hiL - loL) * loK; loR += (hiR - loR) * loK;
        const double fl = tanhA((hiL - loL) * fb), fr = tanhA((hiR - loR) * fb);
        if (ping) { const double m = (xl + xr) * .5; bl[(size_t) w] = m + fr; br[(size_t) w] = fl; }
        else { bl[(size_t) w] = xl + fl; br[(size_t) w] = xr + fr; }
        w = (w + 1) % N;
        const double a = std::abs(xl) + std::abs(xr); env += (a - env) * (a > env ? aK : rK);
        const double dg = 1 - duckAmt * std::min(1.0, env * 6); duck += (dg - duck) * .002;
        o[0] = yl * duck; o[1] = yr * duck;
    }
};

/* ---------------- the synthesizer ---------------- */
struct Event { int kind = 0; int a = 0, b = 0; };   // kind 1 = recorded step (a = seq, b = length), 2 = seq step a, 3 = arp step a

class ProOne {
public:
    double fs; double p[NP]; uint32_t rs;
    std::vector<Step> seqs[2];
    std::vector<int> held, latched; int vel = 100; double wheel = 0, bendV = 0;
    int vNote = 60; double pitch = -1; bool gate = false, trig = false, legato = false; int vVel = 100; bool vAcc = false;
    double pa, pb, lad[4] {0, 0, 0, 0}, fe = 0, ae = 0; int fst = 0, ast = 0;
    double offA, offB, drA = 0, drB = 0, lfoP = 0, ob = 0, dc = 0;
    double ppq = 0, bpm = 120; bool hostSync = false, running = false; long k = 0; double offAt = -1;
    int seqPos = -1, arpPos = -1, arpDir = 1; bool stepGateOff = false, clkActive = false;
    Rev7 rev; TC2290 dly; double ro[2] {0, 0}, dout[2] {0, 0};
    int sub = 0; double meter[5] {0, 0, 0, 0, 0}; bool gateLed = false;
    Event events[256]; int nEvents = 0;
    struct C { double fa, fd, fr, aa, ad, ar, glideK, lfoHz, k, loHz, vol, dA, dB; } c {};
    int _st = 0;

    ProOne(double f, uint32_t seed = 1) : fs(f), rs(seed ? seed : 1), rev(f), dly(f) {
        for (int i = 0; i < NP; i++) p[i] = PDEFS[i].def;
        seqs[0].reserve(MAXSTEPS); seqs[1].reserve(MAXSTEPS); held.reserve(128); latched.reserve(128);
        pa = rnd(); pb = rnd(); offA = (rnd() - .5) * 8; offB = (rnd() - .5) * 8;
        coef();
    }
    double rnd() { uint32_t x = rs; x ^= x << 13; x ^= x >> 17; x ^= x << 5; rs = x; return x / 4294967296.0; }
    void set(int i, double v) { p[i] = v; }
    void ev(int kind, int a, int b = 0) { if (nEvents < 256) events[nEvents++] = {kind, a, b}; }
    static void removeVal(std::vector<int>& v, int n) { v.erase(std::remove(v.begin(), v.end(), n), v.end()); }

    void noteOn(int n, int velocity = 100) {
        vel = velocity;
        const int seqSel = (int) p[pid::seq]; const bool rec = seqSel != 1 && p[pid::seqRec] == 0;
        if (rec) {
            auto& s = seqs[seqSel == 0 ? 0 : 1];
            if ((int) s.size() < MAXSTEPS) { Step st; st.n = n; st.acc = velocity >= 112; s.push_back(st); ev(1, seqSel == 0 ? 0 : 1, (int) s.size()); }
        }
        const bool wasEmpty = held.empty();
        removeVal(held, n); if (held.size() < 128) held.push_back(n);
        if (patterned()) {
            if (p[pid::latch] == 1 && wasEmpty) latched.clear();
            if (p[pid::latch] == 1 && std::find(latched.begin(), latched.end(), n) == latched.end() && latched.size() < 128) latched.push_back(n);
            if (wasEmpty && !running && !hostSync && !clkActive) startClock();
            return;
        }
        keyVoice(true);
    }
    void noteOff(int n) { removeVal(held, n); if (patterned()) return; keyVoice(false); }
    void allOff() { held.clear(); latched.clear(); gate = false; clkActive = false; }
    void setWheel(double v) { wheel = clampd(v, 0, 1); }
    void setBend(double v) { bendV = clampd(v, -1, 1); }
    bool patterned() const { const int s = (int) p[pid::seq]; return (s != 1 && p[pid::seqRec] == 1) || p[pid::arp] != 1; }
    int pick() const {
        if (held.empty()) return -1; const int pr = (int) p[pid::prio];
        if (pr == 1) return *std::min_element(held.begin(), held.end()); if (pr == 2) return *std::max_element(held.begin(), held.end()); return held.back();
    }
    void keyVoice(bool isOn) {
        const int n = pick();
        if (n < 0) { gate = false; return; }
        const bool was = gate; vNote = n; vVel = vel; vAcc = false;
        if (!was || (isOn && p[pid::retrig] == 0)) trig = true;
        legato = was; gate = true;
        if (pitch < 0) pitch = n;
    }
    void voiceStep(int n, bool acc, bool leg) {
        vNote = n; vAcc = acc; vVel = acc ? 127 : 100;
        if (!leg || !gate || p[pid::retrig] == 0) trig = true;
        legato = leg && gate; gate = true;
        if (pitch < 0) pitch = n;
    }
    double stepQ() const { return CLK_Q[(int) p[pid::clkDiv]]; }
    double tickPpq(long kk) const { const double q = stepQ(); return kk * q + ((kk & 1) ? p[pid::swing] * q : 0); }
    void startClock() {
        const double q = stepQ(); k = (long) std::ceil(ppq / q - 1e-9); ppq = k * q; clkActive = true; seqPos = -1; arpPos = -1; arpDir = 1;
        if (p[pid::clock] == 0) lfoP = .9999999;
    }
    void setTransport(bool playing, double pq, double b) {
        if (b > 0) bpm = b;
        if (playing) {
            if (!hostSync || std::abs(pq - ppq) > 1e-3) { ppq = pq; const double q = stepQ(); k = (long) std::ceil(pq / q - 1e-9); if (!hostSync) { seqPos = -1; arpPos = -1; } }
            hostSync = true;
        } else if (hostSync) { hostSync = false; gate = patterned() ? false : gate; }
    }
    void run(bool on) {
        if (on && !running) { running = true; ppq = 0; k = 0; seqPos = -1; arpPos = -1; }
        else if (!on && running) { running = false; if (patterned()) gate = false; }
    }
    void step() {
        const int seqSel = (int) p[pid::seq];
        const std::vector<int>& keys = !held.empty() ? held : (p[pid::latch] == 1 ? latched : empty);
        if (seqSel != 1 && p[pid::seqRec] == 1) {
            auto& s = seqs[seqSel == 0 ? 0 : 1];
            const bool go = !keys.empty() || running || hostSync || p[pid::drone] == 0;
            if (s.empty() || !go) { gate = false; seqPos = -1; return; }
            const int L = (int) s.size();
            seqPos = (seqPos + 1) % L;
            const Step st = s[(size_t) seqPos], prev = s[(size_t) ((seqPos + L - 1) % L)];
            ev(2, seqPos);
            if (st.n < 0) { gate = false; stepGateOff = false; return; }
            int root = -1; for (auto& x : s) if (x.n >= 0) { root = x.n; break; }
            const int tr = !keys.empty() ? keys.back() - root : 0;
            voiceStep(st.n + tr, st.acc, prev.tie && prev.n >= 0 && seqPos > 0);
            stepGateOff = !st.tie;
            return;
        }
        if (p[pid::arp] != 1) {
            if (keys.empty()) { gate = false; arpPos = -1; return; }
            int base[128]; int nb = 0; for (int x : keys) base[nb++] = x; std::sort(base, base + nb);
            const int oct = (int) p[pid::arpOct]; int list[512]; int L = 0;
            for (int o = 0; o < oct; o++) for (int i = 0; i < nb; i++) list[L++] = base[i] + 12 * o;
            if (p[pid::arp] == 0 || L < 2) arpPos = (arpPos + 1) % L;
            else {
                if (arpPos < 0) { arpPos = 0; arpDir = 1; }
                else { int nx = arpPos + arpDir; if (nx >= L) { arpDir = -1; nx = L - 2; } else if (nx < 0) { arpDir = 1; nx = 1; } arpPos = nx; }
            }
            arpPos = std::min(arpPos, L - 1);
            voiceStep(list[arpPos], false, false); stepGateOff = true;
            ev(3, arpPos);
        }
    }
    static double envT(double x, double lo, double hi) { return lo * std::pow(hi / lo, x); }
    void coef() {
        c.fa = std::exp(-1.466 / (envT(p[pid::fA], .002, 10) * fs)); c.fd = std::exp(-3 / (envT(p[pid::fD], .004, 12) * fs));
        c.fr = std::exp(-3 / (envT(p[pid::fR], .004, 12) * fs));
        c.aa = std::exp(-1.466 / (envT(p[pid::aA], .002, 10) * fs)); c.ad = std::exp(-3 / (envT(p[pid::aD], .004, 12) * fs));
        c.ar = std::exp(-3 / (envT(p[pid::aR], .004, 12) * fs));
        c.glideK = p[pid::glide] > .003 ? 1 - std::exp(-1 / ((.001 + p[pid::glide] * p[pid::glide] * 2.5) * fs)) : 1;
        c.lfoHz = .08 * std::pow(375.0, p[pid::lfoRate]);
        const double r = p[pid::res]; c.k = r < .8 ? 4.1 * r / .8 : 4.1 + (r - .8) * 2.5;
        c.loHz = .1 * std::pow(2.0, p[pid::bOct] * 1.6 + p[pid::bFreq] * 3.2);
        c.vol = p[pid::vol] * p[pid::vol] * 1.6;
        drA = (drA + (rnd() - .5) * .08) * .9995; drB = (drB + (rnd() - .5) * .08) * .9995;
        const double dr = p[pid::drift] * 6; c.dA = offA * p[pid::drift] + drA * dr; c.dB = offB * p[pid::drift] + drB * dr;
        rev.setup(p); dly.setup(p, bpm);
    }
    double env(double e, int st, double a, double d, double s, double r, bool g) {
        if (!g && st && st < 4) st = 4;
        if (st == 1) { e = 1.3 - (1.3 - e) * a; if (e >= 1) { e = 1; st = 2; } }
        else if (st == 2) e = s + (e - s) * d;
        else if (st == 4) { e *= r; if (e < 1e-6) { e = 0; st = 0; } }
        _st = st; return e;
    }
    template <typename T> void render(T* Lo, T* Ro, int off, int n) {
        const double fos = fs * 2;
        const double amtFE = p[pid::feAmt] * p[pid::feAmt], amtOB = p[pid::obAmt] * p[pid::obAmt], amtLFO = p[pid::lfoAmt] * p[pid::lfoAmt];
        for (int i = off; i < off + n; i++) {
            if (sub == 0) coef();
            sub = (sub + 1) % SUB;
            const double lfoWas = lfoP; lfoP += c.lfoHz / fs; bool lfoWrap = false; if (lfoP >= 1) { lfoP -= 1; lfoWrap = true; }
            const double ph = lfoP; const int sh = (p[pid::lfoSaw] == 0) + (p[pid::lfoTri] == 0) + (p[pid::lfoSq] == 0);
            const double lfo = sh ? ((p[pid::lfoSaw] == 0 ? 2 * ph - 1 : 0) + (p[pid::lfoTri] == 0 ? 1 - 4 * std::abs(ph - .5) : 0) + (p[pid::lfoSq] == 0 ? (ph < .5 ? 1 : -1) : 0)) / sh : 0;
            if (patterned()) {
                if (p[pid::clock] == 0) {
                    if (lfoWrap) step();
                    if (stepGateOff && lfoWas < p[pid::gateLen] && lfoP >= p[pid::gateLen]) { gate = false; stepGateOff = false; }
                } else {
                    const bool active = hostSync || running || clkActive;
                    if (active) {
                        while (ppq >= tickPpq(k) - 1e-9) { offAt = tickPpq(k) + p[pid::gateLen] * stepQ(); k++; step(); }
                        if (stepGateOff && ppq >= offAt) { gate = false; stepGateOff = false; }
                    }
                }
                if (clkActive && held.empty() && !(p[pid::latch] == 1 && !latched.empty()) && !gate) clkActive = false;
            } else if (stepGateOff) { stepGateOff = false; keyVoice(false); }
            ppq += bpm / 60 / fs;
            bool egGate = gate, tg = trig; trig = false;
            if (p[pid::repeat] == 0 && gate) { egGate = lfoP < .5; if (lfoWrap) tg = true; }
            if (tg) { fst = 1; ast = 1; }
            gateLed = egGate;
            fe = env(fe, fst, c.fa, c.fd, p[pid::fS], c.fr, egGate); fst = _st;
            ae = env(ae, ast, c.aa, c.ad, p[pid::aS], c.ar, egGate); ast = _st;
            if (pitch < 0) { Lo[i] = Ro[i] = 0; continue; }
            const double gk = (p[pid::glAuto] == 0 && !legato) ? 1 : c.glideK;
            pitch += (vNote - pitch) * gk;
            const double kb = (pitch - 60) / 12 + bendV * p[pid::bendRng] / 12 + (p[pid::tune] - .5) * 2 / 12;
            double bW = 0, bD = 0;
            const double sFE = amtFE * fe, sOB = amtOB * ob, sLF = amtLFO * lfo;
            if (p[pid::feWh] == 0) bW += sFE; else bD += sFE;
            if (p[pid::obWh] == 0) bW += sOB; else bD += sOB;
            if (p[pid::lfoWh] == 0) bW += sLF; else bD += sLF;
            bW *= wheel;
            auto dst = [&](double s) { return s == 0 ? bW : s == 2 ? bD : 0.0; };
            const double mAF = dst(p[pid::toAF]) * 4, mAPW = dst(p[pid::toAPW]) * .48, mBF = dst(p[pid::toBF]) * 4, mBPW = dst(p[pid::toBPW]) * .48, mFil = dst(p[pid::toFil]) * 6;
            const bool lo = p[pid::bLo] == 0;
            const double C4 = std::log2(261.6256);
            const double eA = C4 + kb + (p[pid::aOct] - 2) + (p[pid::aFreq] - .5) * 14 / 12 + c.dA / 1200 + mAF;
            const double kbB = p[pid::bKbd] == 0 ? kb : (p[pid::tune] - .5) * 2 / 12;
            const double eB = lo ? std::log2(c.loHz) + (p[pid::bKbd] == 0 ? kb : 0) + mBF : C4 + kbB + (p[pid::bOct] - 2) + (p[pid::bFreq] - .5) * 14 / 12 + c.dB / 1200 + mBF;
            const double dA = std::min(.45, std::exp(eA * LN2) / fos), dB = std::min(.45, std::exp(eB * LN2) / fos);
            const double pwA = clampd(p[pid::aPW] * .96 + .02 + mAPW, .02, .98), pwB = clampd(p[pid::bPW] * .96 + .02 + mBPW, .02, .98);
            const bool aSaw = p[pid::aSaw] == 0, aPul = p[pid::aPul] == 0, bSaw = p[pid::bSaw] == 0, bTri = p[pid::bTri] == 0, bPul = p[pid::bPul] == 0;
            const int nb = (bSaw ? 1 : 0) + (bTri ? 1 : 0) + (bPul ? 1 : 0);
            const double v = vVel / 127.0;
            const double fO = p[pid::cut] * 10.3 + p[pid::fenv] * 8 * fe + p[pid::fkbd] * ((pitch - 60) / 12) + mFil
                + p[pid::velFil] * (v - .75) * 3 + (vAcc ? p[pid::accAmt] * 1.5 * fe : 0);
            const double fc = std::min(.23 * fos, 16.35 * std::exp(fO * LN2)), g = 1 - std::exp(-TWO_PI * fc / fos), kk = c.k;
            double out = 0;
            for (int s = 0; s < 2; s++) {
                double pB = pb + dB; bool wrap = false; if (pB >= 1) { pB -= 1; wrap = true; } pb = pB;
                double oB = 0;
                if (bSaw) oB += 2 * pB - 1 - blep(pB, dB);
                if (bTri) oB += 1 - 4 * std::abs(pB - .5);
                if (bPul) oB += (pB < pwB ? 1 : -1) + blep(pB, dB) - blep(std::fmod(pB - pwB + 1, 1.0), dB);
                ob = nb ? oB / nb : 0;
                double pA = pa + dA;
                if (p[pid::sync] == 0 && wrap && !lo) pA = pB / dB * dA; else if (pA >= 1) pA -= 1;
                pa = pA;
                double oA = 0;
                if (aSaw) oA += 2 * pA - 1 - blep(pA, dA);
                if (aPul) oA += (pA < pwA ? 1 : -1) + blep(pA, dA) - blep(std::fmod(pA - pwA + 1, 1.0), dA);
                const double x = p[pid::mixA] * .6 * oA + (lo ? 0 : p[pid::mixB] * .6 * oB) + p[pid::mixN] * .5 * (rnd() * 2 - 1);
                const double u = tanhA(x * (1 + .25 * kk) - kk * lad[3]);
                const double t0 = tanhA(lad[0]), t1 = tanhA(lad[1]), t2 = tanhA(lad[2]);
                lad[0] += g * (u - t0); lad[1] += g * (t0 - t1); lad[2] += g * (t1 - t2); lad[3] += g * (t2 - tanhA(lad[3]));
                out += lad[3] * .5;
            }
            if (!(std::abs(out) < 50)) { out = 0; lad[0] = lad[1] = lad[2] = lad[3] = 0; }
            double amp = p[pid::drone] == 0 ? 1 : ae;
            amp *= 1 - p[pid::velAmp] * (1 - v); if (vAcc) amp *= 1 + p[pid::accAmt] * .35;
            double y = tanhA(out * 1.6 * amp) * .5 * c.vol;
            dc += (y - dc) * (TWO_PI * 6 / fs); y -= dc;
            const double syn = p[pid::synMute] == 1 ? 0 : y;
            const double pan = p[pid::synPan] * 3.141592653589793 / 2, gL = std::cos(pan) * 1.4142135623730951, gR = std::sin(pan) * 1.4142135623730951;
            const double dIn = syn * p[pid::synDly];
            dly.tick(dIn * gL, dIn * gR, dout);
            const double rIn = syn * p[pid::synRev] + (dout[0] + dout[1]) * .5 * p[pid::dlyRev];
            rev.tick(rIn, ro);
            const double rv = p[pid::revMute] == 1 ? 0 : p[pid::revRet], dv = p[pid::dlyMute] == 1 ? 0 : p[pid::dlyRet], mg = 2 * p[pid::master] * p[pid::master];
            const double oL = (syn * p[pid::synLvl] * gL + ro[0] * rv + dout[0] * dv) * mg;
            const double oR = (syn * p[pid::synLvl] * gR + ro[1] * rv + dout[1] * dv) * mg;
            Lo[i] = (T) oL; Ro[i] = (T) oR;
            const double a0 = std::abs(syn), a1 = std::abs(ro[0]) + std::abs(ro[1]), a2 = std::abs(dout[0]) + std::abs(dout[1]);
            if (a0 > meter[0]) meter[0] = a0; if (a1 * .5 > meter[1]) meter[1] = a1 * .5; if (a2 * .5 > meter[2]) meter[2] = a2 * .5;
            if (std::abs(oL) > meter[3]) meter[3] = std::abs(oL); if (std::abs(oR) > meter[4]) meter[4] = std::abs(oR);
        }
    }
private:
    const std::vector<int> empty {};
};

}  // namespace proone
