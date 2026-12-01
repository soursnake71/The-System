// Taurus 2000 — a circuit model of the Moog Taurus bass pedal synthesizer.
//
// One header, no dependencies (not even libc), so the same code runs in the VST3 plugin
// and, compiled to WebAssembly, in the Android app.
//
// Signal path, as on the original:
//   two sawtooth VCOs (B detuned by BEAT, with slow analog drift)
//   -> mixer (B-MIX-A) -> 24 dB/oct transistor ladder VCF (cutoff, emphasis,
//   contour amount/attack/decay) -> VCA (attack, sustain, decay) -> output,
// then the effects rack (taurus_fx.h): TC DELAY -> REV 7, in stereo.
// The step sequencer (taurus_seq.h) plays the voice sample-accurately inside render().
// Monophonic with low-note priority, glide, an octave switch and a decay (release) switch.
#pragma once

namespace t2k {
// (the effects rack is included after the maths below)

// ---------- freestanding maths ----------
inline float fabsf_(float x) { return x < 0 ? -x : x; }
inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
// 2^x, accurate to ~1e-6 relative over the audio range
inline float exp2f_(float x) {
  x = clampf(x, -60.f, 60.f);
  float fi = (float)(int)x; if (fi > x) fi -= 1.f;
  const float f = x - fi;
  // minimax polynomial for 2^f on [0,1)
  const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * (0.0013333f + f * 0.0001540f)))));
  union { float f; int i; } u; u.i = ((int)fi + 127) << 23;
  return p * u.f;
}
inline float expf_(float x) { return exp2f_(x * 1.44269504f); }
// log2(x) for x > 0, error < 1e-4
inline float log2f_(float x) {
  union { float f; int i; } u; u.f = x;
  const float e = (float)(((u.i >> 23) & 255) - 127);
  u.i = (u.i & 0x007fffff) | 0x3f800000;                 // mantissa in [1,2)
  const float m = u.f - 1.f;
  return e + m * (1.4425449f + m * (-0.7181452f + m * (0.4575485f + m * (-0.2779042f + m * (0.1217970f + m * -0.0258411f)))));
}
// tanh: rational approximation, exact sign and saturation, error < 2e-4
inline float tanhf_(float x) {
  if (x > 4.97f) return 1.f;
  if (x < -4.97f) return -1.f;
  const float x2 = x * x;
  return x * (135135.f + x2 * (17325.f + x2 * (378.f + x2))) / (135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f)));
}
// tan(x) for 0 <= x < ~1.5 (filter prewarping)
inline float tanf_(float x) {
  const float x2 = x * x;
  // Padé-style approximation, good to ~1e-5 below 1.3
  return x * (945.f - x2 * (105.f - x2)) / (945.f - x2 * (420.f - x2 * 15.f));
}

struct Rng {
  unsigned s = 0x9e3779b9u;
  float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s & 0xffffff) / 16777216.f * 2.f - 1.f; }
};
}  // namespace t2k

#include "taurus_fx.h"
#include "taurus_seq.h"

namespace t2k {

// ---------- parameters (all 0..1 at the host / UI boundary) ----------
enum Param {
  pVolume, pTune, pBeat, pGlide, pOctave, pMix, pOscB, pAttack, pSustain, pDecay,
  pCutoff, pEmphasis, pContourAmt, pContourAtk, pContourDec, pFilterKnob,
  pGlideOn, pDecayOn, pOctaveOn, pMode,
  // the effects rack (not part of the synth presets: it stays put when you change sounds)
  pRevOn, pRevType, pRevTime, pRevPre, pRevHf, pRevMix,
  pDlyOn, pDlyTime, pDlyFdbk, pDlyMod, pDlyDuck, pDlyMix, pDlyPingPong,
  kNumParams
};
static const int kNumSynthParams = pRevOn;     // the parameters a synth preset sets
static const int kNumRevParams = pDlyOn - pRevOn, kNumDlyParams = kNumParams - pDlyOn;
// Panel modes: VARIABLE uses the sliders; TAURUS, TUBA and BASS are the fixed voices
enum Mode { mVariable, mTaurus, mTuba, mBass };

struct ParamInfo { const char* id; const char* name; float def; int steps; };
static const ParamInfo kParams[kNumParams] = {
  {"volume", "Volume", 0.7f, 0},       {"tune", "Tune", 0.5f, 0},          {"beat", "Beat", 0.3f, 0},
  {"glide", "Glide", 0.3f, 0},         {"octave", "Octave", 0.5f, 3},      {"mix", "B-Mix-A", 0.5f, 0},
  {"oscb", "Osc B Freq", 0.5f, 25},    {"attack", "Attack", 0.05f, 0},     {"sustain", "Sustain Level", 0.8f, 0},
  {"decay", "Decay", 0.4f, 0},         {"cutoff", "Cutoff", 0.45f, 0},     {"emphasis", "Emphasis", 0.3f, 0},
  {"camount", "Contour Amount", 0.5f, 0}, {"cattack", "Contour Attack", 0.05f, 0}, {"cdecay", "Contour Decay", 0.4f, 0},
  {"filter", "Filter", 0.5f, 0},       {"glideon", "Glide On", 0.f, 2},    {"decayon", "Decay On", 1.f, 2},
  {"octaveon", "Octave Up", 0.f, 2},   {"mode", "Preset Voice", 0.f, 4},
  // defaults = REV 7 preset 1 (on) and TC DELAY preset 1 (off); see presets/make_presets.py
  {"revon", "Reverb On", 1.f, 2},      {"revtype", "Reverb Type", 0.f, 7}, {"revtime", "Reverb Time", 0.593f, 0},
  {"revpre", "Reverb Pre-Delay", 0.15f, 0}, {"revhf", "Reverb HF Damp", 0.35f, 0}, {"revmix", "Reverb Mix", 0.22f, 0},
  {"dlyon", "Delay On", 0.f, 2},       {"dlytime", "Delay Time", 0.4525f, 0}, {"dlyfdbk", "Delay Feedback", 0.1f, 0},
  {"dlymod", "Delay Mod", 0.f, 0},     {"dlyduck", "Delay Duck", 0.f, 0},  {"dlymix", "Delay Mix", 0.3f, 0},
  {"dlypp", "Delay Ping-Pong", 0.f, 2},
};

// The three fixed voices of the original (in slider terms), plus VARIABLE = the sliders
static const float kFixedVoices[3][15] = {
  //  vol  tune beat glide oct  mix  oscB  atk  sus  dec  cut  emph camt  catk cdec
  { 0.7f, 0.5f, 0.42f, 0.3f, 0.5f, 0.5f, 0.5f, 0.06f, 0.75f, 0.55f, 0.32f, 0.35f, 0.55f, 0.10f, 0.50f },  // TAURUS: the big detuned swell
  { 0.7f, 0.5f, 0.15f, 0.3f, 0.5f, 0.7f, 0.5f, 0.18f, 0.85f, 0.45f, 0.22f, 0.15f, 0.35f, 0.25f, 0.45f },  // TUBA: soft, brassy, slow attack
  { 0.7f, 0.5f, 0.10f, 0.3f, 0.5f, 0.5f, 0.5f, 0.01f, 0.55f, 0.35f, 0.28f, 0.45f, 0.60f, 0.01f, 0.28f },  // BASS: punchy pluck
};

// Exponential (RC-style) envelope: attack charges toward an overshoot target, as the
// analog contour generators do, then decays to the sustain level and releases.
struct Envelope {
  enum Stage { Idle, Attack, Decay, Release } stage = Idle;
  float v = 0, atk = 0.01f, dec = 0.3f, sus = 0.7f, rel = 0.3f, sr = 48000;
  float coef(float t) const { return 1.f - expf_(-1.f / (clampf(t, 0.0005f, 30.f) * sr)); }
  void gateOn() { stage = Attack; }
  void gateOff() { if (stage != Idle) stage = Release; }
  float tick() {
    switch (stage) {
      case Attack: v += (1.3f - v) * coef(atk * 0.5f); if (v >= 1.f) { v = 1.f; stage = Decay; } break;
      case Decay: v += (sus - v) * coef(dec * 0.35f); break;
      case Release: v += (0.f - v) * coef(rel * 0.35f); if (v < 1e-5f) { v = 0; stage = Idle; } break;
      case Idle: break;
    }
    return v;
  }
};

// Band-limited sawtooth (PolyBLEP)
struct Saw {
  float ph = 0;
  float tick(float inc) {
    ph += inc; if (ph >= 1.f) ph -= 1.f;
    float y = 2.f * ph - 1.f, t = ph;
    if (t < inc) { t /= inc; y -= t + t - t * t - 1.f; }
    else if (t > 1.f - inc) { t = (t - 1.f) / inc; y -= t * t + t + t + 1.f; }
    return y;
  }
};

// Moog transistor ladder: four TPT one-pole stages with the global feedback loop
// solved instantaneously (Zavalishin), and the transistor pair's tanh at the input.
struct Ladder {
  float s[4] = {0, 0, 0, 0};
  float tick(float x, float g, float k) {
    const float G = g / (1.f + g), b = 1.f / (1.f + g);
    const float S = b * (G * G * G * s[0] + G * G * s[1] + G * s[2] + s[3]);
    const float G4 = G * G * G * G;
    const float y4 = (G4 * x + S) / (1.f + k * G4);
    float u = tanhf_(x - k * y4);
    for (int i = 0; i < 4; i++) {
      const float v = (u - s[i]) * G;
      const float y = v + s[i];
      s[i] = y + v;
      u = (i < 3) ? tanhf_(y) : y;   // each stage's differential pair saturates gently
    }
    return u;
  }
  void reset() { s[0] = s[1] = s[2] = s[3] = 0; }
};

class Synth {
 public:
  float param[kNumParams];
  float sr = 48000;

  Synth() { for (int i = 0; i < kNumParams; i++) param[i] = kParams[i].def; }
  void init(float sampleRate) {
    sr = sampleRate; ampEnv.sr = filtEnv.sr = sr;
    reverb.sr = delay.sr = sr; reverb.clear(); delay.clear(); revWasOn = dlyWasOn = false;
    for (int i = 0; i < 128; i++) held[i] = sustained[i] = trKey[i] = false;
    curNote = -1; pitch = targetPitch = 36.f; sustain = false;
    seq.playing = false; seq.playStep = -1; seq.nOut = seq.nRec = 0;
  }
  void setParam(int id, float v) { if (id >= 0 && id < kNumParams) param[id] = clampf(v, 0.f, 1.f); }

  // A played note (pedal, keyboard, MIDI in). With KEY TRANSPOSE on, a pedal pressed while the
  // sequencer runs transposes the pattern instead of sounding; with REC on it's recorded too.
  void noteOn(int note, int vel) {
    if (note < 0 || note > 127) return;
    if (seq.keyTranspose && seq.playing && !seq.recording) { trKey[note] = true; seq.transpose = note - 36; return; }
    sustained[note] = false;
    if (seq.recording) seq.record(note);
    voiceOn(note, vel);
  }
  void noteOff(int note) {
    if (note < 0 || note > 127) return;
    if (trKey[note]) { trKey[note] = false; return; }
    if (sustain) { sustained[note] = true; return; }   // the sustain pedal holds it
    voiceOff(note);
  }
  void setSustain(bool on) {
    sustain = on;
    if (!on) for (int i = 0; i < 128; i++) if (sustained[i]) { sustained[i] = false; voiceOff(i); }
  }
  void pressure(float v) { press = clampf(v, 0.f, 1.f); }          // channel aftertouch opens the filter
  float velSens = 0.25f;                                            // 0: velocity ignored .. 1: full range

  // the voice itself: low-note priority, single trigger (a new gate only when no note was down)
  void voiceOn(int note, int vel) {
    if (note < 0 || note > 127) return;
    const bool wasEmpty = lowest() < 0;
    held[note] = true;
    velocity = vel / 127.f;
    const int lo = lowest();
    if (lo != curNote) { curNote = lo; targetPitch = (float)lo; if (wasEmpty && !glideOn()) pitch = targetPitch; }
    if (wasEmpty) { ampEnv.gateOn(); filtEnv.gateOn(); activity = 1; }
  }
  void voiceOff(int note) {
    if (note < 0 || note > 127) return;
    held[note] = false;
    const int lo = lowest();
    if (lo < 0) { ampEnv.gateOff(); filtEnv.gateOff(); }
    else if (lo != curNote) { curNote = lo; targetPitch = (float)lo; }
  }
  void allNotesOff() { for (int i = 0; i < 128; i++) held[i] = sustained[i] = trKey[i] = false; ampEnv.gateOff(); filtEnv.gateOff(); }
  void resetControllers() { bend = 0; mod = 0; press = 0; setSustain(false); }
  void pitchBend(float semis) { bend = semis; }
  void modWheel(float v) { mod = clampf(v, 0.f, 1.f); }
  bool gate() const { return lowest() >= 0; }
  float level() const { return meter; }
  float activity = 0;   // MIDI/trigger activity for the panel LED

  Sequencer seq;

  // stereo out: the mono synth voice (split wherever the sequencer has a step to play), then the rack
  // (the sequencer's outgoing MIDI and recorded steps collect in seq.out / seq.rec until the
  // front end reads them and resets nOut / nRec)
  void render(float* outL, float* outR, int n) {
    seq.setRate(sr);
    float peak = 0;
    for (int pos = 0;;) {
      seq.fireDue(*this, pos);
      if (pos >= n) break;
      const int len = seq.samplesUntil(n - pos);
      if (len <= 0) continue;
      const float p = renderVoice(outL + pos, len);
      if (p > peak) peak = p;
      seq.advance(len);
      pos += len;
    }
    renderRack(outL, outR, n, peak);
  }

 private:
  float renderVoice(float* out, int n) {
    // the voice in use: the sliders, or one of the three fixed voices
    const int mode = (int)(param[pMode] * 3.f + 0.5f);
    const float* P = param;
    float fixed[kNumParams];
    if (mode != mVariable) {
      for (int i = 0; i < kNumParams; i++) fixed[i] = param[i];
      for (int i = 0; i < 15; i++) if (i != pVolume && i != pTune && i != pGlide) fixed[i] = kFixedVoices[mode - 1][i];
      P = fixed;
    }
    // per block: envelope times, tuning, filter settings
    const float decayT = timeOf(P[pDecay], 0.02f, 10.f);
    ampEnv.atk = timeOf(P[pAttack], 0.001f, 5.f);
    ampEnv.dec = decayT; ampEnv.sus = P[pSustain];
    ampEnv.rel = param[pDecayOn] > 0.5f ? decayT : 0.012f;
    filtEnv.atk = timeOf(P[pContourAtk], 0.001f, 5.f);
    filtEnv.dec = timeOf(P[pContourDec], 0.02f, 10.f);
    filtEnv.sus = P[pSustain];
    filtEnv.rel = param[pDecayOn] > 0.5f ? filtEnv.dec : 0.012f;
    const float glideT = glideOn() ? timeOf(param[pGlide], 0.005f, 2.f) : 0.f;
    const float glideK = glideT > 0 ? 1.f - expf_(-1.f / (glideT * 0.4f * sr)) : 1.f;
    const int octSlider = (int)(P[pOctave] * 2.f + 0.5f) - 1;        // LO / MID / HI
    const float octave = (float)octSlider * 12.f + (param[pOctaveOn] > 0.5f ? 12.f : 0.f);
    const float tune = (param[pTune] - 0.5f) * 2.f;                   // ±1 semitone
    const float beat = P[pBeat] * 0.35f;                              // up to 35 cents of beating
    const float oscB = (float)((int)(P[pOscB] * 24.f + 0.5f) - 12);   // osc B interval, ±12 semitones
    const float mixA = P[pMix], gainA = 0.55f * mixA + 0.1f, gainB = 0.55f * (1.f - mixA) + 0.1f;
    const float baseCut = 3.3f + P[pCutoff] * 10.f + (param[pFilterKnob] - 0.5f) * 4.f + mod * 3.f + press * 2.5f;  // log2 Hz
    const float soft = velSens * (1.f - velocity);                    // how much a soft note is held back
    const float envAmt = P[pContourAmt] * 7.f * (1.f - 0.6f * soft);
    const float k = P[pEmphasis] * P[pEmphasis] * 4.15f;
    const float vol = param[pVolume] * param[pVolume] * 1.8f;
    const float kbdTrack = 0.5f;                                      // half keyboard tracking
    float peak = 0;
    for (int i = 0; i < n; i++) {
      pitch += (targetPitch - pitch) * glideK;
      // slow analog drift on each oscillator
      driftA += (rng.next() * 0.04f - driftA * 0.0004f) * 0.0005f;
      driftB += (rng.next() * 0.04f - driftB * 0.0004f) * 0.0005f;
      const float note = pitch + octave + tune + bend - 12.f;        // pedals sit an octave low
      const float fA = 440.f * exp2f_((note - 69.f + driftA) / 12.f);
      const float fB = 440.f * exp2f_((note - 69.f + oscB + beat + driftB) / 12.f);
      const float osc = oscA.tick(clampf(fA / sr, 0.f, 0.45f)) * gainA + oscBv.tick(clampf(fB / sr, 0.f, 0.45f)) * gainB;
      const float fe = filtEnv.tick(), ae = ampEnv.tick();
      const float cutLog = baseCut + fe * envAmt + (note - 48.f) / 12.f * kbdTrack;
      const float fc = clampf(exp2f_(cutLog), 20.f, sr * 0.45f);
      const float g = tanf_(3.14159265f * fc / sr);
      float y = ladder.tick(osc * 1.4f, g, k) * (1.f + k * 0.4f);
      y *= ae * vol * (1.f - soft);
      // DC blocker and the output stage's soft saturation
      const float dc = y - dcX + 0.9995f * dcY; dcX = y; dcY = dc;
      y = tanhf_(dc * 1.1f) / 1.1f;
      out[i] = y;
      const float a = fabsf_(y); if (a > peak) peak = a;
    }
    return peak;
  }

  void renderRack(float* outL, float* outR, int n, float peak) {
    for (int i = 0; i < n; i++) outR[i] = outL[i];
    // the rack: a unit switched off passes the dry sound; switched back on, it starts clean
    const bool dlyOn = param[pDlyOn] > 0.5f, revOn = param[pRevOn] > 0.5f;
    if (dlyOn) {
      if (!dlyWasOn) delay.clear();
      delay.process(outL, outR, n, param[pDlyTime], param[pDlyFdbk], param[pDlyMod], param[pDlyDuck], param[pDlyMix], param[pDlyPingPong] > 0.5f);
    }
    if (revOn) {
      if (!revWasOn) reverb.clear();
      reverb.process(outL, outR, n, (int)(param[pRevType] * 6.f + 0.5f), param[pRevTime], param[pRevPre], param[pRevHf], param[pRevMix]);
    }
    dlyWasOn = dlyOn; revWasOn = revOn;
    for (int i = 0; i < n; i++) {   // the rack's output: never let feedback run away past full scale
      outL[i] = clampf(outL[i], -1.2f, 1.2f); outR[i] = clampf(outR[i], -1.2f, 1.2f);
      const float a = fabsf_(outL[i]) > fabsf_(outR[i]) ? fabsf_(outL[i]) : fabsf_(outR[i]);
      if (a > peak) peak = a;
    }
    meter = peak > meter ? peak : meter * 0.9f;
    activity *= 0.85f;
    if (!gate() && ampEnv.stage == Envelope::Idle) ladder.s[0] *= 0.99f;
  }

  bool held[128], sustained[128], trKey[128], sustain = false;
  float press = 0;
  int curNote = -1;
  float pitch = 36, targetPitch = 36, bend = 0, mod = 0, velocity = 1, meter = 0;
  float driftA = 0, driftB = 0, dcX = 0, dcY = 0;
  Saw oscA, oscBv;
  Ladder ladder;
  Envelope ampEnv, filtEnv;
  Rng rng;
  Delay delay;
  Reverb reverb;
  bool revWasOn = false, dlyWasOn = false;
  bool glideOn() const { return param[pGlideOn] > 0.5f; }
  int lowest() const { for (int i = 0; i < 128; i++) if (held[i]) return i; return -1; }
  // lo..hi on an exponential taper (how the panel's time sliders feel)
  static float timeOf(float v, float lo, float hi) { return lo * exp2f_(v * log2f_(hi / lo)); }
};

}  // namespace t2k
