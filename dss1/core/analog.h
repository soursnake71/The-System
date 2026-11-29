// The DSS-1's analog side, driven by the CVs CPU 2 writes through its 12-bit DAC and the sample-and-holds:
//  - each oscillator's DAC word, held until the next DMA read (zero-order hold, band-limited here with polyBLEP so the
//    host rate adds no aliasing of its own; the hardware's own steps and images are kept)
//  - LEVEL 1 / LEVEL 2 (global CVs) mix the two oscillators of each voice, NOISE adds the transistor noise source
//  - KLM-783: eight NJM2069 VCF/VCA chips. The VCF is a 4-pole OTA lowpass, 12 dB or 24 dB output chosen by
//    ICM5201 (CPU 2 port 6 bit 3), RESONANCE global; the VCA follows.
//  - the voice mix, the TC9156-type EQ (bass / treble steps from the serial words), then KLM-1050: two DDLs
//    (time = serial word / 15 per ms, feedback and effect level through the 2 dB / 10 dB attenuator words, DDL-2
//    fed from the direct signal or DDL-1, modulation from the DDL MOD CVs)
// Measured from the firmware: VCF CV = cutoff * 32 + 0x1E (127 steps over the +-5 V DAC), LEVEL CV = mix% * 0xC80 /
// 100, DDL time word = ms * 15. Estimated (no document found yet): the VCF's volts per octave and frequency span,
// the VCA law, the EQ step size and corner frequencies, the DDL's bandwidth and modulation depth.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace dss {

struct Ota4 {   // 4-pole OTA lowpass (one-pole stages with soft saturation and resonance feedback)
  float s[4] = {}, y1 = 0, y3 = 0;
  float process(float x, float g, float k, bool pole24) {
    float G = g / (1 + g);
    float u = x - k * (pole24 ? y3 : y1);
    u = u / (1 + std::fabs(u) * 0.3f);   // the OTA input stage saturates gently
    float y = u, o[4];
    for (int i = 0; i < 4; i++) { float v = (y - s[i]) * G; o[i] = v + s[i]; s[i] = o[i] + v; y = o[i]; }
    y1 = o[1]; y3 = o[3];
    return pole24 ? o[3] : o[1];
  }
};

struct Shelf {   // first-order shelving EQ
  float a = 0, b0 = 1, b1 = 0, z = 0, gain = 1; bool high = false;
  void set(double fs, double fc, double db, bool hi) {
    high = hi; gain = (float)std::pow(10.0, db / 20.0);
    double t = std::tan(M_PI * fc / fs); a = (float)((t - 1) / (t + 1));
  }
  float process(float x) {
    float ap = a * x + z; z = x - a * ap;            // first-order allpass
    float lp = 0.5f * (x + ap), hp = 0.5f * (x - ap);
    return high ? lp + gain * hp : gain * lp + hp;
  }
};

struct Ddl {
  std::vector<float> buf; int w = 0; double fs = 48000;
  float lp1 = 0, lp2 = 0, timeSm = 0;
  void prepare(double rate) { fs = rate; buf.assign((size_t)(rate * 1.2) + 8, 0.f); w = 0; }
  float read(double samples) {
    if (samples < 1) samples = 1;
    if (samples > buf.size() - 4) samples = (double)buf.size() - 4;
    double rp = w - samples; while (rp < 0) rp += buf.size();
    int i = (int)rp; float f = (float)(rp - i);
    float a = buf[i % buf.size()], b = buf[(i + 1) % buf.size()];
    return a + (b - a) * f;
  }
  void write(float x) { buf[w] = x; if (++w >= (int)buf.size()) w = 0; }
};

struct AnalogBoard {
  double fs = 48000;
  Ota4 vcf[8];
  float vcaSm[8] = {}, vcfSm[8] = {};
  float levelSm[2] = {}, noiseSm = 0, resoSm = 0;
  uint32_t rng = 0x12345678;
  Shelf bass, treble; int bassStep = 0, trebleStep = 0;
  Ddl d1, d2; float dcL = 0, dcR = 0;
  float dcIn[8] = {};
  void prepare(double rate) {
    fs = rate; d1.prepare(rate); d2.prepare(rate);
    bass.set(fs, 150, 0, false); treble.set(fs, 6000, 0, true);
    for (auto& v : vcf) v = Ota4();
  }
  float noise() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return ((rng >> 8) / 8388608.0f - 1.0f); }
  // the attenuator words (address 0x08 feedback, 0x10 effect level): 10 dB coarse steps and 2 dB fine steps
  static float attenuator(uint32_t w) {
    int coarse = -1;
    for (int b = 17; b >= 12; b--) if (w & (1u << b)) { coarse = 17 - b; break; }
    if (coarse < 0) return 0.f;
    int fine = 0;
    for (int b = 10; b >= 6; b--) if (w & (1u << b)) { fine = 10 - b; break; }
    double db = -10.0 * coarse - 2.0 * fine;
    return (float)std::pow(10.0, db / 20.0);
  }
  static int eqStep(uint32_t w) {   // one bit set from bit 5 (-4) up
    for (int b = 17; b >= 5; b--) if (w & (1u << b)) return b - 9;
    return 0;
  }
};

}  // namespace dss
