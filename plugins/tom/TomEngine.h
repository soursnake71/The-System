// Sequential Tom engine: a line-for-line C++ port of tom/worklet.js (the web app's AudioWorklet), no JUCE.
// Per hit: cart ROM byte -> AM6070 companding DAC -> band-limited zero-order hold at the voice clock -> VCA (firmware
// level table) -> L / C / R pan -> mix bus -> output filter, coupling cap, op-amp soft clip -> + REV7 / TC 2290 returns
// -> master. Arrays the JS keeps in Float32Array are float here, everything else double, so the two render the same.
// tom/tools/compare.mjs runs both on the same hits and checks the difference.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace tom {

constexpr double PI = 3.14159265358979323846;

inline const std::array<float, 256>& law() {
    static const std::array<float, 256> t = [] {
        std::array<float, 256> a{};
        for (int b = 0; b < 256; ++b) { const int m = b & 127, ch = m >> 4, st = m & 15; a[(size_t) b] = (float) ((b & 128 ? -1.0 : 1.0) * ((((2 * st + 33) << ch) - 33) / 8031.0)); }
        return a;
    }();
    return t;
}
// firmware level table at 0x3500 (first column), volume 0..7
inline double level(int l) { static const int v[8] = {0x22, 0x43, 0x64, 0x85, 0xa5, 0xc6, 0xe7, 0xff}; return v[std::clamp(l, 0, 7)] / 255.0; }

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    Biquad& lp(double fc, double q, double sr) { fc = std::min(fc, sr * 0.45); const double w = 2 * PI * fc / sr, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0; return *this; }
    Biquad& hp(double fc, double q, double sr) { const double w = 2 * PI * fc / sr, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0; return *this; }
    double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
struct OnePole {
    double a = 0, y = 0;
    OnePole& lp(double fc, double sr) { a = std::exp(-2 * PI * std::min(fc, sr * 0.49) / sr); return *this; }
    double run(double x) { return y = x + (y - x) * a; }
};

/* ---------------- REV7-style reverb ---------------- */
enum ErType { ER_HALL, ER_ROOM, ER_PLATE, ER_RANDOM, ER_GATE, ER_REVERSE };
inline const std::vector<std::array<double, 3>>& erPattern(int t) {
    static const std::vector<std::array<double, 3>> P[6] = {
        {{7,.84,-.6},{11,.72,.5},{17,.64,-.3},{23,.6,.7},{29,.52,-.8},{37,.44,.2},{43,.4,-.1},{53,.33,.9},{61,.28,-.5},{71,.24,.4},{83,.18,-.7},{97,.14,.6}},
        {{3,.9,.3},{5,.8,-.5},{8,.7,.6},{11,.62,-.4},{13,.55,.1},{17,.48,-.8},{19,.42,.7},{23,.36,-.2},{29,.3,.4},{31,.25,-.6},{37,.2,.8},{41,.16,-.3}},
        {{1,.9,.1},{2,.85,-.2},{3,.8,.3},{5,.74,-.4},{6,.7,.5},{8,.64,-.6},{9,.6,.6},{11,.55,-.5},{13,.5,.4},{15,.44,-.3},{17,.4,.2},{19,.35,-.1}},
        {{4,.7,.9},{9,.85,-.7},{13,.5,.2},{21,.75,-.9},{26,.4,.5},{33,.66,-.3},{38,.55,.8},{47,.36,-.6},{52,.5,.1},{64,.3,-.8},{71,.4,.6},{79,.22,-.2}},
        {{2,.8,.5},{6,.82,-.5},{10,.8,.4},{14,.82,-.4},{18,.8,.6},{22,.82,-.6},{26,.8,.3},{30,.82,-.3},{34,.8,.7},{38,.82,-.7},{42,.8,.2},{46,.82,-.2}},
        {{2,.12,.5},{6,.18,-.5},{10,.24,.4},{14,.3,-.4},{18,.38,.6},{22,.46,-.6},{26,.54,.3},{30,.62,-.3},{34,.7,.7},{38,.8,-.7},{42,.9,.2},{46,1,-.2}}};
    return P[std::clamp(t, 0, 5)];
}
inline int erTypeOf(const std::string& s) { static const char* n[6] = {"hall", "room", "plate", "random", "gate", "reverse"}; for (int i = 0; i < 6; ++i) if (s == n[i]) return i; return 0; }

struct RevParams { double rt = 2.2, hf = 0.6, pre = 20, size = 1, er = 0.5, rev = 0.7; int type = ER_HALL; double diff = 0.7, hpf = 60, lpf = 9000; bool gate = false; double thr = -30, hold = 180, erScale = 1, level = 0.8; };

class Rev7 {
public:
    explicit Rev7(double rate) : sr(rate) {
        pre.assign((size_t) std::ceil(sr * 0.25) + 4, 0.f); er.assign((size_t) std::ceil(sr * 0.5) + 4, 0.f);
        const int base[8] = {1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116};
        for (int i = 0; i < 8; ++i) { auto& L = lines[(size_t) i]; L.buf.assign((size_t) std::ceil(base[i] * sr / 44100 * 2.6) + 64, 0.f); L.base = base[i]; L.ph = i * 0.7854; }
        const int apn[4] = {142, 107, 379, 277};
        for (int i = 0; i < 4; ++i) { ap[(size_t) i].buf.assign((size_t) std::ceil(apn[i] * sr / 44100 * 2) + 4, 0.f); ap[(size_t) i].n = (int) std::lround(apn[i] * sr / 44100); }
        set(P);
    }
    void set(const RevParams& p) {
        P = p;
        preN = std::max(1, (int) std::lround(P.pre * sr / 1000));
        taps.clear();
        for (auto& t : erPattern(P.type)) taps.push_back({std::min((int) er.size() - 2, (int) std::lround(t[0] * P.erScale * sr / 1000)), t[1], std::sqrt((1 - t[2]) / 2), std::sqrt((1 + t[2]) / 2)});
        for (auto& L : lines) {
            L.len = std::min((int) L.buf.size() - 40, (int) std::lround(L.base * P.size * sr / 44100));
            const double gdc = std::pow(10.0, -3.0 * L.len / (std::max(0.1, P.rt) * sr)), r = std::pow(10.0, -3.0 * L.len / (std::max(0.05, P.rt * P.hf) * sr)) / gdc;
            L.g = gdc; L.damp.a = (1 - r) / (1 + r);
        }
        inHP.hp(P.hpf, 0.707, sr); inLP.lp(P.lpf, 0.707, sr); outL.lp(12000, 0.707, sr); outR.lp(12000, 0.707, sr);
        envA = std::exp(-1 / (0.001 * sr)); envR = std::exp(-1 / (0.05 * sr));
        holdN = (int) std::lround(P.hold * sr / 1000); thrLin = std::pow(10.0, P.thr / 20);
        gateRel = std::exp(-1 / (0.008 * sr)); gateAtk = std::exp(-1 / (0.0005 * sr));
    }
    const RevParams& params() const { return P; }
    void run(double x, float* out) {
        x = inLP.run(inHP.run(x));
        const double ax = std::abs(x); env = ax > env ? ax + (env - ax) * envA : ax + (env - ax) * envR;
        if (P.gate) { if (env > thrLin) gateHold = holdN; else if (gateHold > 0) gateHold--;
            const double tgt = gateHold > 0 ? 1 : 0; gate = tgt + (gate - tgt) * (tgt != 0 ? gateAtk : gateRel); } else gate = 1;
        const int pl = (int) pre.size(); pre[(size_t) pw] = (float) x; int r = pw - preN; if (r < 0) r += pl; const double xd = pre[(size_t) r]; pw = (pw + 1) % pl;
        const int el = (int) er.size(); er[(size_t) ew] = (float) xd; double erL = 0, erR = 0;
        for (auto& t : taps) { int k = ew - t.d; if (k < 0) k += el; const double v = er[(size_t) k] * t.g; erL += v * t.l; erR += v * t.r; }
        ew = (ew + 1) % el;
        double d = xd + 0.25 * (erL + erR);
        for (auto& a : ap) { const int bl = (int) a.buf.size(); int k = a.w - a.n; if (k < 0) k += bl; const double z = a.buf[(size_t) k], g = P.diff; const double v = d + g * z; a.buf[(size_t) a.w] = (float) v; d = z - g * v; a.w = (a.w + 1) % bl; }
        lfo += 0.6 / sr; if (lfo > 1) lfo -= 1;
        double sum = 0;
        for (int i = 0; i < 8; ++i) {
            auto& L = lines[(size_t) i]; const int bl = (int) L.buf.size();
            const double m = L.len + ((i & 1) ? 1 : -1) * 6 * std::sin(2 * PI * lfo + L.ph);
            double rp = L.w - m; while (rp < 0) rp += bl; const int i0 = (int) rp; const double f = rp - i0;
            const double v = L.buf[(size_t) i0] + (L.buf[(size_t) ((i0 + 1) % bl)] - L.buf[(size_t) i0]) * f;
            o[(size_t) i] = (float) (L.damp.run(v) * L.g); sum += o[(size_t) i];
        }
        sum *= 0.25;
        for (auto& L : lines) { const size_t i = (size_t) (&L - lines.data()); L.buf[(size_t) L.w] = (float) (o[i] - sum + d * 0.35); L.w = (L.w + 1) % (int) L.buf.size(); }
        const double revL = (double) o[0] - o[2] + o[4] - o[6], revR = (double) o[1] - o[3] + o[5] - o[7];
        const double g = gate * P.level;
        out[0] = (float) outL.run((erL * P.er + revL * P.rev * 0.6) * g);
        out[1] = (float) outR.run((erR * P.er + revR * P.rev * 0.6) * g);
    }
private:
    struct Line { std::vector<float> buf; int w = 0, len = 0, base = 0; OnePole damp; double g = 0.8, ph = 0; };
    struct AP { std::vector<float> buf; int n = 0, w = 0; };
    struct Tap { int d; double g, l, r; };
    double sr; RevParams P;
    std::vector<float> pre, er; int pw = 0, ew = 0, preN = 1;
    std::array<Line, 8> lines; std::array<AP, 4> ap; std::vector<Tap> taps; std::array<float, 8> o{};
    Biquad inHP, inLP, outL, outR;
    double env = 0, gate = 0, envA = 0, envR = 0, thrLin = 0, gateRel = 0, gateAtk = 0, lfo = 0; int gateHold = 0, holdN = 0;
};

/* ---------------- TC 2290-style dynamic delay ---------------- */
struct TcParams { double timeL = 375, timeR = 500; std::string sync; double fb = 0.35; bool pp = false; double hicut = 6000, locut = 120, mdepth = 2, mrate = 0.6, duck = 0.5, thr = -24, release = 250, level = 0.6, bpm = 120; };
class TC2290 {
public:
    explicit TC2290(double rate) : sr(rate) { n = (int) std::ceil(sr * 4.1); bl.assign((size_t) n, 0.f); br.assign((size_t) n, 0.f); set(P); }
    void set(const TcParams& p) {
        P = p; double tl = P.timeL, tr = P.timeR;
        if (!P.sync.empty()) {
            const double beat = 60000 / P.bpm; double m = 1;
            const std::string& s = P.sync;
            if (s == "1/4") m = 1; else if (s == "1/8") m = .5; else if (s == "1/8d") m = .75; else if (s == "1/16") m = .25; else if (s == "1/4d") m = 1.5;
            else if (s == "1/8t") m = 1.0 / 3; else if (s == "1/2") m = 2; else if (s == "1/4t") m = 2.0 / 3;
            tl = beat * m; tr = P.pp ? tl : beat * m * 1.5;
        }
        dl = std::min((double) n - 8, tl * sr / 1000); dr = std::min((double) n - 8, tr * sr / 1000);
        hiL.lp(P.hicut, sr); hiR.lp(P.hicut, sr); loL.lp(P.locut, sr); loR.lp(P.locut, sr);
        thrLin = std::pow(10.0, P.thr / 20); relA = std::exp(-1 / (std::max(5.0, P.release) * 0.001 * sr)); atkA = std::exp(-1 / (0.002 * sr));
    }
    const TcParams& params() const { return P; }
    void run(double xl, double xr, float* out) {
        ph += P.mrate / sr; if (ph > 1) ph -= 1;
        const double md = P.mdepth * sr / 1000, s = std::sin(2 * PI * ph);
        const double yl = rd(bl, dl + md * (1 + s) * 0.5 + 2), yr = rd(br, dr + md * (1 - s) * 0.5 + 2);
        const double fl = hiL.run(yl), fr = hiR.run(yr);
        const double cl = fl - loL.run(fl), cr = fr - loR.run(fr);
        const double ins = (xl + xr) * 0.5;
        if (P.pp) { bl[(size_t) w] = (float) (ins + cr * P.fb); br[(size_t) w] = (float) (cl * P.fb); }
        else { bl[(size_t) w] = (float) (xl + cl * P.fb); br[(size_t) w] = (float) (xr + cr * P.fb); }
        w = (w + 1) % n;
        const double a = std::abs(ins); env = a > env ? a + (env - a) * atkA : a + (env - a) * relA;
        const double over = env > thrLin ? std::min(1.0, (20 * std::log10(env / thrLin)) / 12) : 0;
        const double tgt = 1 - P.duck * over; duckG = tgt + (duckG - tgt) * (tgt < duckG ? atkA : relA);
        out[0] = (float) (std::tanh(yl * 1.2) / 1.2 * P.level * duckG); out[1] = (float) (std::tanh(yr * 1.2) / 1.2 * P.level * duckG);
    }
private:
    double rd(const std::vector<float>& b, double d) const {
        double rp = w - d; while (rp < 0) rp += n; const int i = (int) rp; const double f = rp - i;
        const double y0 = b[(size_t) ((i - 1 + n) % n)], y1 = b[(size_t) i], y2 = b[(size_t) ((i + 1) % n)], y3 = b[(size_t) ((i + 2) % n)];
        return y1 + 0.5 * f * (y2 - y0 + f * (2 * y0 - 5 * y1 + 4 * y2 - y3 + f * (3 * (y1 - y2) + y3 - y0)));
    }
    double sr; TcParams P; int n = 0, w = 0; std::vector<float> bl, br; double dl = 0, dr = 0, ph = 0;
    OnePole hiL, hiR, loL, loR; double env = 0, duckG = 1, thrLin = 0, relA = 0, atkA = 0;
};

/* ---------------- the TOM ---------------- */
struct EngineParams { double clock = 25000, master = 0.8, outFc = 11500; bool circuit = true; double drive = 1.4; bool choke = true, stack = true, revOn = true, tcOn = true; double revSend = 1, tcSend = 1; };
struct Hit { int i = 0, l = 7, tn = 16, p = 1; bool r = false; double rs = 0, ts = 0; bool stack = true; };

class Engine {
public:
    static constexpr int MAX_SOUNDS = 256;          // 32 banks x 8 pads
    explicit Engine(double sampleRate) : sr(sampleRate), rev(sampleRate), tc(sampleRate) { snd.resize(MAX_SOUNDS); setParams(P); voices.reserve(64); }
    double sampleRate() const { return sr; }
    // not on the audio thread while it renders: the caller swaps sounds between blocks
    void setSound(int i, std::vector<uint8_t> bytes) { if (i < 0 || i >= MAX_SOUNDS) return; voices.erase(std::remove_if(voices.begin(), voices.end(), [i](const Voice& v) { return v.i == i; }), voices.end()); snd[(size_t) i] = std::move(bytes); }
    const std::vector<uint8_t>& sound(int i) const { return snd[(size_t) std::clamp(i, 0, MAX_SOUNDS - 1)]; }
    void setParams(const EngineParams& p) { P = p; outL.lp(P.outFc, 0.65, sr); outR.lp(P.outFc, 0.65, sr); dcA = std::exp(-2 * PI * 8 / sr); }
    const EngineParams& params() const { return P; }
    void setRev(const RevParams& p) { rev.set(p); }
    void setTc(const TcParams& p) { tc.set(p); }
    const RevParams& revParams() const { return rev.params(); }
    const TcParams& tcParams() const { return tc.params(); }
    void panic() { voices.clear(); }
    // mixer: each sound's channel fader, applied live to what is sounding (post-fader sends)
    void setGain(int i, float g) { if (i >= 0 && i < MAX_SOUNDS) gains[(size_t) i] = g; }
    float gain(int i) const { return gains[(size_t) std::clamp(i, 0, MAX_SOUNDS - 1)]; }
    // sounding instruments as 8 x 32 bits
    void active(uint32_t bits[8]) const { for (int k = 0; k < 8; ++k) bits[k] = 0; for (auto& v : voices) if (!v.fade) bits[v.i >> 5] |= 1u << (v.i & 31); }

    void start(const Hit& h) {
        const auto& data = snd[(size_t) std::clamp(h.i, 0, MAX_SOUNDS - 1)]; if (data.empty()) return;
        for (auto& v : voices) { if (v.fade) continue; if (P.choke && ((h.i == 4 || h.i == 5) && (v.i == 4 || v.i == 5) && v.i != h.i)) v.fade = 1; }
        Voice* same[64]; size_t ns = 0; for (auto& v : voices) if (v.i == h.i && !v.fade && ns < 64) same[ns++] = &v;
        const size_t maxStack = !h.stack || !P.stack ? 1 : 4;
        size_t k = 0; while (ns - k >= maxStack) same[k++]->fade = 1;
        if (voices.size() >= 64) voices.erase(voices.begin());
        const double rate = P.clock * std::pow(2.0, (h.tn - 16) / 16.0);
        static const double pans[3][2] = {{1, 0}, {0.7071, 0.7071}, {0, 1}};
        const double g = level(h.l) * 0.55; const auto& pan = pans[std::clamp(h.p, 0, 2)];
        Voice v; v.i = h.i; v.data = &data; v.n = (int) data.size(); v.inc = rate / sr; v.rev = h.r; v.gl = g * pan[0]; v.gr = g * pan[1]; v.rs = h.rs; v.ts = h.ts;
        voices.push_back(v);
    }
    // stereo render, n samples (out arrays may be the same buffer only if mono is wanted)
    void render(float* L, float* R, int N) {
        const double fadeStep = 1 / (0.002 * sr); const auto& LAW = law();
        for (int k = 0; k < N; ++k) {
            double bl = 0, br = 0, sr_ = 0, st_ = 0;
            for (int vi = (int) voices.size() - 1; vi >= 0; --vi) {
                Voice& v = voices[(size_t) vi];
                const double p0 = v.pos, p1 = p0 + v.inc; double cur = 0, e = std::floor(p0) + 1;
                while (e <= p1) {
                    const double t = (e - p0) / v.inc; double nv = 0;
                    if (e < v.n) { const int ix = (int) e; nv = LAW[(*v.data)[(size_t) (v.rev ? v.n - 1 - ix : ix)]]; } else v.done++;
                    const double d = nv - v.hold;
                    if (d != 0) { v.y1 += d * (1 - t) * (1 - t) * 0.5; cur -= d * t * t * 0.5; }
                    v.hold = nv; e++;
                }
                v.pos = p1;
                double y = v.y1; v.y1 = v.hold + cur;
                if (v.fade) { v.fg -= fadeStep; if (v.fg <= 0) { voices.erase(voices.begin() + vi); continue; } y *= v.fg; }
                y *= gains[(size_t) v.i];
                if (v.done > 2) { voices.erase(voices.begin() + vi); continue; }
                bl += y * v.gl; br += y * v.gr; const double m = y * (v.gl + v.gr) * 0.5; sr_ += m * v.rs; st_ += m * v.ts;
            }
            double ol = bl, orr = br;
            if (P.circuit) {
                ol = outL.run(ol); orr = outR.run(orr);
                const double hl = ol - dxL + dcA * dcL; dxL = ol; dcL = hl;
                const double hr = orr - dxR + dcA * dcR; dxR = orr; dcR = hr;
                ol = std::tanh(hl * P.drive) / P.drive; orr = std::tanh(hr * P.drive) / P.drive;
            }
            float tmp[2];
            sr_ *= P.revSend; st_ *= P.tcSend;      // FX mixer: master sends
            if (P.revOn) { rev.run(sr_, tmp); ol += tmp[0]; orr += tmp[1]; }
            if (P.tcOn) { tc.run(st_ * 0.7, st_ * 0.7, tmp); ol += tmp[0]; orr += tmp[1]; }
            ol *= P.master; orr *= P.master;
            ol = ol > 0.95 || ol < -0.95 ? std::tanh(ol) : ol; orr = orr > 0.95 || orr < -0.95 ? std::tanh(orr) : orr;
            L[k] = (float) ol; R[k] = (float) orr;
        }
    }
private:
    struct Voice { int i = 0; const std::vector<uint8_t>* data = nullptr; int n = 0; double pos = -1, inc = 1; bool rev = false; double hold = 0, y1 = 0, gl = 0, gr = 0, rs = 0, ts = 0; int fade = 0; double fg = 1; int done = 0; };
    double sr; EngineParams P; std::vector<std::vector<uint8_t>> snd; std::vector<Voice> voices;
    std::array<float, MAX_SOUNDS> gains = [] { std::array<float, MAX_SOUNDS> g{}; g.fill(1.f); return g; }();
    Biquad outL, outR; double dcA = 0, dcL = 0, dcR = 0, dxL = 0, dxR = 0;
    Rev7 rev; TC2290 tc;
};

} // namespace tom
