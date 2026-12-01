// Taurus 2000 effects rack: a REV 7 style digital reverb and a TC style digital delay.
//
// Included by taurus_dsp.h (it uses that file's freestanding maths). Both units are stereo and
// run after the synth: synth -> delay -> reverb, as they would be patched in a rack.
// All memory is fixed-size, so the engine still needs no allocation and no libc.
#pragma once

namespace t2k {

// A power-of-two ring buffer. tap(d) is the sample written d writes ago (d >= 1).
template <int N>
struct Ring {
  float buf[N];
  int w = 0;
  void clear() { for (int i = 0; i < N; i++) buf[i] = 0; w = 0; }
  void push(float x) { buf[w] = x; w = (w + 1) & (N - 1); }
  float tap(int d) const { return buf[(w - d) & (N - 1)]; }
  float tapf(float d) const {
    const int i = (int)d; const float f = d - (float)i;
    const float a = tap(i), b = tap(i + 1);
    return a + (b - a) * f;
  }
};

// Schroeder allpass on a ring: v = x + g*v[n-D], y = v[n-D] - g*v
template <int N>
inline float allpass(Ring<N>& r, float x, int D, float g) {
  const float d = r.tap(D);
  const float v = x + g * d;
  r.push(v);
  return d - g * v;
}

inline float onePoleCoef(float hz, float sr) { return 1.f - expf_(-6.2831853f * hz / sr); }
// dry/wet crossfade: both at unity in the middle, so low mix settings never thin the dry sound
inline float dryGain(float mix) { return clampf(2.f * (1.f - mix), 0.f, 1.f); }
inline float wetGain(float mix) { return clampf(2.f * mix, 0.f, 1.f); }

// ---------- REV 7: digital reverberator ----------
enum RevType { rHall, rRoom, rVocal, rPlate, rEarly, rGate, rReverse, kNumRevTypes };

// what each knob means, shared with the panels' readouts
inline bool revIsShort(int type) { return type >= rEarly; }                 // ER / gate / reverse: TIME is a length
inline float revTimeSec(float v) { return 0.3f * exp2f_(v * 5.0589f); }     // 0.3 .. 10 s (RT60)
inline float revLengthMs(float v) { return 60.f * exp2f_(v * 3.3219f); }    // 60 .. 600 ms
inline float revPreMs(float v) { return v * 200.f; }                        // 0 .. 200 ms
inline float revDampHz(float v) { return 16000.f * exp2f_(-v * 3.4150f); }  // 16 kHz .. 1.5 kHz

struct Reverb {
  static const int kPre = 1 << 17;   // pre-delay + reflections: 1.3 s at 96 kHz
  static const int kLine = 1 << 14;  // late network lines
  static const int kAp = 1 << 11;    // diffusers
  static const int kTaps = 32;
  Ring<kPre> pre;
  Ring<kLine> line[8];
  Ring<kAp> diff[4], post[4];
  float lp[8], bwL[2], bwR[2], sr = 48000;
  int lineLen[8], diffLen[4], postLen[4];
  float lineGain[8];
  int tapL[kTaps], tapR[kTaps]; float tapGL[kTaps], tapGR[kTaps]; int nTaps = 0;
  int lastType = -1; float lastTime = -1, lastSr = 0;
  float erLevel = 0, lateLevel = 0, diffG = 0.6f;

  void clear() {
    pre.clear();
    for (auto& l : line) l.clear();
    for (auto& d : diff) d.clear();
    for (auto& d : post) d.clear();
    for (int i = 0; i < 8; i++) lp[i] = 0;
    bwL[0] = bwL[1] = bwR[0] = bwR[1] = 0;
    lastType = -1;
  }

  // network sizes and reflection pattern for the type (and, for the short types, the length)
  void configure(int type, float timeV) {
    lastType = type; lastTime = timeV; lastSr = sr;
    static const float hallMs[8] = { 37.1f, 41.9f, 47.3f, 53.9f, 59.3f, 67.7f, 73.1f, 83.9f };
    static const float plateMs[8] = { 9.7f, 13.3f, 17.9f, 21.1f, 25.7f, 29.9f, 33.1f, 38.3f };
    const float scale = type == rRoom ? 0.42f : type == rVocal ? 0.68f : 1.f;
    for (int i = 0; i < 8; i++) {
      const float ms = type == rPlate ? plateMs[i] : hallMs[i] * scale;
      int n = (int)(ms * sr / 1000.f) | 1;
      lineLen[i] = n < kLine - 8 ? n : kLine - 9;
    }
    static const float diffMs[4] = { 4.77f, 3.59f, 12.73f, 9.31f };
    static const float postMs[4] = { 5.31f, 7.73f, 4.91f, 8.17f };
    for (int i = 0; i < 4; i++) {
      int n = (int)(diffMs[i] * sr / 1000.f * (type == rPlate ? 0.6f : 1.f)); diffLen[i] = n < kAp - 2 ? (n > 1 ? n : 1) : kAp - 3;
      n = (int)(postMs[i] * sr / 1000.f); postLen[i] = n < kAp - 2 ? (n > 1 ? n : 1) : kAp - 3;
    }
    diffG = type == rPlate ? 0.72f : 0.62f;
    switch (type) {
      case rHall: erLevel = 0.55f; lateLevel = 1.f; break;
      case rRoom: erLevel = 1.25f; lateLevel = 1.2f; break;
      case rVocal: erLevel = 0.35f; lateLevel = 1.f; break;
      case rPlate: erLevel = 0.f; lateLevel = 1.1f; break;
      default: erLevel = 1.f; lateLevel = 0.f; break;
    }
    // reflections: a fixed pseudo-random pattern, spread over the room's early field or the set length
    Rng r; r.s = 0x51ed2701u + (unsigned)type * 7919u;
    const float spanMs = type == rHall ? 90.f : type == rRoom ? 38.f : type == rVocal ? 55.f : type == rPlate ? 10.f : revLengthMs(timeV);
    nTaps = revIsShort(type) ? kTaps : 12;
    for (int i = 0; i < nTaps; i++) {
      const float pos = (i + 0.5f + 0.4f * r.next()) / nTaps;        // 0..1 through the span
      const float posR = clampf(pos + 0.03f * r.next(), 0.005f, 1.f);
      float gain;
      if (type == rGate) gain = 1.f;                                   // flat, then cut: the gated sound
      else if (type == rReverse) gain = 0.15f + 0.85f * pos * pos;     // builds up instead of dying away
      else if (type == rEarly) gain = 1.f - 0.75f * pos;
      else gain = expf_(-2.5f * pos);
      gain *= 0.8f + 0.2f * r.next();
      const float norm = (revIsShort(type) ? 0.32f : 0.55f) * (type == rReverse ? 1.75f : type == rGate ? 0.8f : 1.f);
      tapL[i] = 1 + (int)(pos * spanMs * sr / 1000.f);
      tapR[i] = 1 + (int)(posR * spanMs * sr / 1000.f);
      tapGL[i] = gain * norm * (i & 1 ? 0.7f : 1.f);
      tapGR[i] = gain * norm * (i & 1 ? 1.f : 0.7f);
    }
  }

  void process(float* L, float* R, int n, int type, float timeV, float preV, float hfV, float mix) {
    if (type != lastType || sr != lastSr || (revIsShort(type) && fabsf_(timeV - lastTime) > 0.002f)) configure(type, timeV);
    const float rt = revTimeSec(timeV);
    for (int i = 0; i < 8; i++) lineGain[i] = exp2f_(-9.9658f * ((float)lineLen[i] / sr) / rt);   // -60 dB after rt seconds
    int preN = 1 + (int)(revPreMs(preV) * sr / 1000.f);
    const int maxTap = tapL[nTaps - 1] > tapR[nTaps - 1] ? tapL[nTaps - 1] : tapR[nTaps - 1];
    if (preN + maxTap + 2 >= kPre) preN = kPre - maxTap - 3;
    const float damp = onePoleCoef(revDampHz(hfV), sr);
    const float bw = onePoleCoef(type == rPlate ? 13000.f : 10500.f, sr);   // the unit's limited bandwidth
    const float dry = dryGain(mix), wet = wetGain(mix);
    const float lateOut = 0.42f * lateLevel;
    for (int s = 0; s < n; s++) {
      const float x = (L[s] + R[s]) * 0.5f;
      pre.push(x);
      // early reflections
      float eL = 0, eR = 0;
      if (erLevel > 0) {
        for (int t = 0; t < nTaps; t++) { eL += pre.tap(preN + tapL[t]) * tapGL[t]; eR += pre.tap(preN + tapR[t]) * tapGR[t]; }
        if (revIsShort(type)) {   // smear the taps into a dense burst
          eL = allpass(post[0], eL, postLen[0], 0.6f); eL = allpass(post[1], eL, postLen[1], 0.6f);
          eR = allpass(post[2], eR, postLen[2], 0.6f); eR = allpass(post[3], eR, postLen[3], 0.6f);
        }
        eL *= erLevel; eR *= erLevel;
      }
      // late reverb: diffused input into an 8-line feedback delay network
      float lL = 0, lR = 0;
      if (lateLevel > 0) {
        float d = pre.tap(preN);
        for (int k = 0; k < 4; k++) d = allpass(diff[k], d, diffLen[k], diffG);
        float v[8];
        for (int k = 0; k < 8; k++) { const float y = line[k].tap(lineLen[k]); lp[k] += (y - lp[k]) * damp; v[k] = lp[k]; }
        lL = v[0] - v[2] + v[4] - v[6] + v[1] * 0.5f;
        lR = v[1] - v[3] + v[5] - v[7] + v[2] * 0.5f;
        // 8x8 Hadamard mix (lossless), then each line's decay
        for (int h = 1; h < 8; h <<= 1)
          for (int a = 0; a < 8; a += h << 1)
            for (int b = a; b < a + h; b++) { const float p = v[b], q = v[b + h]; v[b] = p + q; v[b + h] = p - q; }
        for (int k = 0; k < 8; k++) line[k].push(v[k] * 0.35355339f * lineGain[k] + (k & 1 ? -d : d) * 0.5f);
        lL *= lateOut; lR *= lateOut;
      }
      float wl = eL + lL, wr = eR + lR;
      // two gentle poles: the 1980s converters' top end
      bwL[0] += (wl - bwL[0]) * bw; bwL[1] += (bwL[0] - bwL[1]) * bw;
      bwR[0] += (wr - bwR[0]) * bw; bwR[1] += (bwR[0] - bwR[1]) * bw;
      L[s] = L[s] * dry + bwL[1] * wet;
      R[s] = R[s] * dry + bwR[1] * wet;
    }
  }
};

// ---------- TC DELAY: dynamic digital delay ----------
inline float dlyTimeMs(float v) { return 10.f * exp2f_(v * 7.6439f); }      // 10 .. 2000 ms
inline float dlyModMs(float v) { return v * v * 6.f; }                      // up to 6 ms of sweep

struct Delay {
  static const int kN = 1 << 18;   // 2.7 s at 96 kHz
  Ring<kN> l, r;
  float sr = 48000, t = -1, c = 1, sn = 0, env = 0, fL = 0, fR = 0;

  void clear() { l.clear(); r.clear(); t = -1; c = 1; sn = 0; env = 0; fL = fR = 0; }

  void process(float* L, float* R, int n, float timeV, float fbV, float modV, float duckV, float mix, bool pingPong) {
    const float target = clampf(dlyTimeMs(timeV) * sr / 1000.f, 2.f, (float)kN - 16.f);
    if (t < 0) t = target;
    const float glide = 1.f - expf_(-1.f / (0.06f * sr));               // a time change sweeps over ~60 ms
    const float depth = dlyModMs(modV) * sr / 1000.f;
    const float w = 6.2831853f * (0.35f + 1.4f * modV) / sr;              // sweep speeds up with depth
    const float fb = fbV * 1.02f;                                       // the top of the range holds forever
    const float hc = onePoleCoef(9000.f, sr);
    const float atk = onePoleCoef(200.f, sr), rel = onePoleCoef(3.f, sr);
    const float dry = dryGain(mix), wet = wetGain(mix);
    for (int s = 0; s < n; s++) {
      t += (target - t) * glide;
      // quadrature LFO by rotation (exact, no sine table)
      const float c2 = c - w * sn, s2 = sn + w * c; c = c2; sn = s2;
      const float dL = clampf(t + depth * (1.f + sn), 2.f, (float)kN - 8.f);
      const float dR = clampf(t + depth * (1.f + c), 2.f, (float)kN - 8.f);
      const float yL = l.tapf(dL), yR = r.tapf(dR);
      fL += (yL - fL) * hc; fR += (yR - fR) * hc;
      const float x = (L[s] + R[s]) * 0.5f;
      if (pingPong) { l.push(x + tanhf_(fR * fb)); r.push(tanhf_(fL * fb)); }
      else { l.push(x + tanhf_(fL * fb)); r.push(x + tanhf_(fR * fb)); }
      // ducking: the repeats step back while you play and bloom when you stop
      const float a = fabsf_(x);
      env += (a - env) * (a > env ? atk : rel);
      const float duck = 1.f - duckV * clampf(env * 5.f, 0.f, 1.f) * 0.92f;
      L[s] = L[s] * dry + yL * wet * duck;
      R[s] = R[s] * dry + yR * wet * duck;
    }
    const float m = 1.f / (c * c + sn * sn);   // keep the LFO on the unit circle
    c *= 0.5f * (1.f + m); sn *= 0.5f * (1.f + m);
  }
};

}  // namespace t2k
