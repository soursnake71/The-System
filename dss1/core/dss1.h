// Omega DSS-1: the instrument around the emulated machine, shared by the app (WebAssembly) and the plugin.
//  - the machine (both CPUs running the owner's firmware, the analog boards)
//  - keyboard input with velocity made the hardware way (the time between a key's two contacts)
//  - the fold-out: a mixer with a strip per voice (mute, solo, pan, REV and DLY sends, fader, meter) and a master
//    strip, and the effects rack (the Omega System's outboard units) on the sends
//  - a note sequencer (patterns of up to 64 steps, a song chain), MIDI files in and out
//  - paced SysEx sending (waits for the machine's "load completed"), program parameter read-back
//  - the random sound and random effects generators, snapshots of the whole machine
#pragma once
#include "machine.h"
#include "files.h"
#include "../../xr10/rack/rack.h"
#include <algorithm>
#include <deque>
#include <string>

namespace dss {

// ---- MIDI files (SMF 0/1 in, SMF 0 out) ----
struct NoteEv { double beat; double len; uint8_t note, vel; };
inline uint32_t vlq(const uint8_t* d, size_t n, size_t& p) { uint32_t v = 0; for (int i = 0; i < 4 && p < n; i++) { uint8_t b = d[p++]; v = (v << 7) | (b & 0x7F); if (!(b & 0x80)) break; } return v; }
inline bool readMidiFile(const uint8_t* d, size_t n, std::vector<NoteEv>& out, double& bpm) {
  if (n < 14 || std::memcmp(d, "MThd", 4)) return false;
  int ntrk = d[10] << 8 | d[11], div = d[12] << 8 | d[13]; if (div <= 0 || (div & 0x8000)) return false;
  size_t p = 8 + (d[4] << 24 | d[5] << 16 | d[6] << 8 | d[7]);
  out.clear(); bpm = 120; bool gotTempo = false;
  for (int t = 0; t < ntrk && p + 8 <= n; t++) {
    if (std::memcmp(d + p, "MTrk", 4)) break;
    size_t len = d[p + 4] << 24 | d[p + 5] << 16 | d[p + 6] << 8 | d[p + 7], q = p + 8, end = std::min(n, q + len);
    uint64_t tick = 0; uint8_t run = 0; double on[128][16] = {}; uint8_t onv[128][16] = {}; bool held[128][16] = {};
    while (q < end) {
      tick += vlq(d, end, q); if (q >= end) break;
      uint8_t s = d[q];
      if (s == 0xFF) { uint8_t ty = d[q + 1]; q += 2; uint32_t l = vlq(d, end, q); if (ty == 0x51 && l == 3 && !gotTempo) { uint32_t us = d[q] << 16 | d[q + 1] << 8 | d[q + 2]; if (us) bpm = 60e6 / us; gotTempo = true; } q += l; continue; }
      if (s == 0xF0 || s == 0xF7) { q++; uint32_t l = vlq(d, end, q); q += l; continue; }
      if (s & 0x80) { run = s; q++; }
      uint8_t hi = run & 0xF0, ch = run & 15;
      if (hi == 0xC0 || hi == 0xD0) { q += 1; continue; }
      uint8_t a = d[q], b = q + 1 < end ? d[q + 1] : 0; q += 2;
      double beat = (double)tick / div;
      if (hi == 0x90 && b) { if (held[a][ch]) out.push_back({on[a][ch], beat - on[a][ch], a, onv[a][ch]}); on[a][ch] = beat; onv[a][ch] = b; held[a][ch] = true; }
      else if (hi == 0x80 || (hi == 0x90 && !b)) { if (held[a][ch]) { out.push_back({on[a][ch], std::max(0.05, beat - on[a][ch]), a, onv[a][ch]}); held[a][ch] = false; } }
    }
    p = end;
  }
  std::sort(out.begin(), out.end(), [](const NoteEv& x, const NoteEv& y) { return x.beat < y.beat; });
  return true;
}
inline std::vector<uint8_t> writeMidiFile(const std::vector<NoteEv>& ev, double bpm, int ch) {
  struct E { uint32_t t; uint8_t s, a, b; };
  std::vector<E> es; const int PPQ = 96;
  for (auto& e : ev) { uint32_t t0 = (uint32_t)std::lround(e.beat * PPQ), t1 = (uint32_t)std::lround((e.beat + e.len) * PPQ); if (t1 <= t0) t1 = t0 + 1; es.push_back({t0, (uint8_t)(0x90 | ch), e.note, e.vel}); es.push_back({t1, (uint8_t)(0x80 | ch), e.note, 64}); }
  std::stable_sort(es.begin(), es.end(), [](const E& x, const E& y) { return x.t < y.t || (x.t == y.t && (x.s & 0xF0) == 0x80 && (y.s & 0xF0) == 0x90); });
  std::vector<uint8_t> tr;
  auto var = [&](uint32_t v) { uint8_t b[5]; int k = 0; b[k++] = v & 0x7F; while (v >>= 7) b[k++] = (uint8_t)(0x80 | (v & 0x7F)); while (k) tr.push_back(b[--k]); };
  uint32_t us = (uint32_t)(60e6 / (bpm > 0 ? bpm : 120));
  var(0); tr.insert(tr.end(), {0xFF, 0x51, 3, (uint8_t)(us >> 16), (uint8_t)(us >> 8), (uint8_t)us});
  var(0); tr.insert(tr.end(), {0xFF, 0x03, 6, 'D', 'S', 'S', '-', '1', ' '});
  uint32_t last = 0;
  for (auto& e : es) { var(e.t - last); last = e.t; tr.push_back(e.s); tr.push_back(e.a); tr.push_back(e.b); }
  var(0); tr.insert(tr.end(), {0xFF, 0x2F, 0});
  std::vector<uint8_t> f = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, PPQ, 'M', 'T', 'r', 'k'};
  uint32_t L = (uint32_t)tr.size(); f.push_back((uint8_t)(L >> 24)); f.push_back((uint8_t)(L >> 16)); f.push_back((uint8_t)(L >> 8)); f.push_back((uint8_t)L);
  f.insert(f.end(), tr.begin(), tr.end());
  return f;
}

// ---- the sequencer ----
struct Pattern { int steps = 16; std::vector<NoteEv> notes; };   // beat = step / 4
struct Sequencer {
  static const int NPAT = 16;
  Pattern pat[NPAT];
  std::vector<int> song;        // pattern numbers in order
  int cur = 0; double bpm = 120, swing = 0;
  bool playing = false, songMode = false, recording = false, loopRec = true;
  double pos = 0;               // in beats within the current pattern
  int songPos = 0;
  struct Held { uint8_t note; double off; };
  std::vector<Held> held;
  int quant = 4;                // record quantize: 4 = 16ths
  Pattern& P() { return pat[cur]; }
  double lengthBeats(int p) const { return pat[p].steps / 4.0; }
};

struct Dss1 {
  Machine M;
  xrack::Rack R;
  Sequencer seq;
  double fs = 48000;
  // ---- fold-out mixer ----
  float vol[8], pan[8], rev[8], dly[8]; bool mute[8] = {}, solo[8] = {};
  float master = 0.85f, machineFx = 1.0f, rackRet = 0.8f;
  bool foldMixer = true;        // the mixer is in the path (else the machine's own mono voice sum)
  float meter[8] = {}, outPeak[2] = {}, fxPeak = 0;
  int midiCh = 0;               // the machine's MIDI receive channel (as set in MIDI mode F1)
  // keyboard contacts in flight
  struct Contact { int key; int samples; bool make; };
  std::vector<Contact> contacts;
  // SysEx pacing
  std::deque<std::vector<uint8_t>> sxQueue; int sxWait = 0; bool sxAwait = false; int sxSent = 0, sxOk = 0, sxErr = 0;
  // program read-back
  uint8_t prog[80] = {}; bool progValid = false; int progSeq = 0;
  std::vector<uint8_t> midiOut;     // everything the machine sends (for the host / Web MIDI / the app)
  std::vector<uint8_t> sxIn;        // a SysEx message the machine is sending, being collected
  std::vector<std::vector<uint8_t>> sxCaptured;   // complete SysEx messages from the machine (for .syx export)
  uint32_t rng = 0x1234567;
  std::vector<float> aux, bL, bR;
  // what is in the machine's memory, from its own replies: program names (SysEx 46) and the multisound list (45)
  char progNames[32][9] = {}; int namesSeq = 0;
  int msCount = -1; char msNames[64][9] = {};
  // the one-tap loader: drives the panel as a person would (SYSTEM, 1, A up/down to the system, ENTER, YES)
  struct Loader { int state = 0; int target = 0; double t = 0, wait = 0; int key = -1; double keyLeft = 0; int tries = 0; int result = 0; } ld;

  Dss1() { for (int i = 0; i < 8; i++) { vol[i] = 0.8f; pan[i] = (i - 3.5f) / 3.5f * 0.6f; rev[i] = 0.15f; dly[i] = 0.0f; } }
  void prepare(double rate, int block) {
    fs = rate; M.prepare(rate); R.prepare(rate, block); R.defaults(); R.ret = rackRet;
    aux.assign((size_t)block, 0); bL.assign((size_t)block, 0); bR.assign((size_t)block, 0);
  }
  bool loadRoms(const uint8_t* ic19, const uint8_t* ic18, const uint8_t* ic12, const uint8_t* ic15) { M.loadRoms(ic19, ic18, ic12, ic15); M.reset(); return true; }
  std::string version() const { char v[21] = {}; std::memcpy(v, M.rom2764 + 0x53, 19); return std::string(v); }

  // ---- the keyboard: key 0..60 = C2..C7 (MIDI 36..96) ----
  static double velToMs(int vel) {
    static const double V[8] = {127, 115, 94, 68, 47, 30, 19, 13}, T[8] = {2, 3, 5, 8, 12, 20, 30, 50};
    if (vel >= 127) return 1.5;
    for (int i = 1; i < 8; i++) if (vel >= V[i]) { double f = (vel - V[i]) / (V[i - 1] - V[i]); return std::exp(std::log(T[i]) + f * (std::log(T[i - 1]) - std::log(T[i]))); }
    return 60;
  }
  void keyDown(int key, int vel) {
    if (key < 0 || key > 60) return;
    M.keyFirst[key >> 3] |= (uint8_t)(1 << (key & 7));
    for (auto& c : contacts) if (c.key == key) c.samples = -1;
    contacts.push_back({key, std::max(1, (int)(velToMs(vel) * fs / 1000)), true});
  }
  void keyUp(int key) {
    if (key < 0 || key > 60) return;
    for (auto& c : contacts) if (c.key == key && c.make) c.samples = -1;
    M.keySecond[key >> 3] &= (uint8_t)~(1 << (key & 7));
    contacts.push_back({key, std::max(1, (int)(0.004 * fs)), false});
  }
  void tickContacts() {
    for (auto& c : contacts) {
      if (c.samples < 0) continue;
      if (--c.samples == 0) {
        if (c.make) M.keySecond[c.key >> 3] |= (uint8_t)(1 << (c.key & 7));
        else M.keyFirst[c.key >> 3] &= (uint8_t)~(1 << (c.key & 7));
        c.samples = -1;
      }
    }
    if (contacts.size() > 32) contacts.erase(std::remove_if(contacts.begin(), contacts.end(), [](const Contact& c) { return c.samples < 0; }), contacts.end());
  }
  // notes from the sequencer / host: through the machine's MIDI IN (as an external sequencer would)
  void midiIn(const uint8_t* b, int n) { M.midiIn(b, n); }
  void note(int n, int vel, bool on) { uint8_t m[3] = {(uint8_t)((on ? 0x90 : 0x80) | midiCh), (uint8_t)(n & 127), (uint8_t)(on ? std::max(1, vel) : 64)}; M.midiIn(m, 3); }

  // ---- SysEx with pacing ----
  void sendSysex(const std::vector<uint8_t>& m) { sxQueue.push_back(m); }
  void sendSysexStream(const uint8_t* d, size_t n) {   // a .syx file: split at F0 ... F7
    std::vector<uint8_t> cur;
    for (size_t i = 0; i < n; i++) { if (d[i] == 0xF0) cur.clear(); cur.push_back(d[i]); if (d[i] == 0xF7 && cur.size() > 1 && cur[0] == 0xF0) { sxQueue.push_back(cur); cur.clear(); } }
  }
  void pumpSysex() {
    if (sxWait > 0) { sxWait--; return; }
    if (sxQueue.empty()) return;
    auto& m = sxQueue.front();
    M.midiIn(m.data(), (int)m.size());
    bool acked = m.size() > 4 && m[1] == 0x42 && m[3] == 0x0B && (m[4] == 0x45 || m[4] == 0x44 || m[4] == 0x43);
    double bytesTime = m.size() * 10.0 / 31250.0;
    sxWait = (int)((bytesTime + (acked ? 6.0 : 0.25)) * fs);   // a reply ends the wait early
    sxAwait = acked; sxSent++;
    sxQueue.pop_front();
  }
  void machineSent(uint8_t b) {
    midiOut.push_back(b);
    if (b == 0xF0) sxIn.clear();
    if (b & 0x80 && b != 0xF0 && b != 0xF7 && b < 0xF8) { if (!sxIn.empty() && sxIn[0] == 0xF0) sxIn.clear(); }
    if (!sxIn.empty() || b == 0xF0) sxIn.push_back(b);
    if (b == 0xF7 && sxIn.size() > 4 && sxIn[0] == 0xF0) {
      if (sxIn[1] == 0x42 && sxIn[3] == 0x0B) {
        uint8_t fn = sxIn[4];
        if (fn == 0x23 || fn == 0x24 || fn == 0x21 || fn == 0x22) { if (sxAwait) { sxWait = std::min(sxWait, (int)(0.05 * fs)); sxAwait = false; } if (fn == 0x23 || fn == 0x21) sxOk++; else sxErr++; }
        if (fn == 0x46 && sxIn.size() >= 5 + 256) { for (int k = 0; k < 32; k++) { for (int i = 0; i < 8; i++) progNames[k][i] = (char)sxIn[5 + k * 8 + i]; progNames[k][8] = 0; } namesSeq++; }
        if (fn == 0x45 && sxIn.size() >= 6) { int c = std::min<int>(sxIn[5], 64); if (sxIn.size() >= (size_t)(6 + c * 14)) { msCount = c; for (int k = 0; k < c; k++) { for (int i = 0; i < 8; i++) msNames[k][i] = (char)sxIn[6 + k * 14 + i]; msNames[k][8] = 0; } namesSeq++; } }
        if (fn == 0x40 && sxIn.size() >= 86) { std::memcpy(prog, &sxIn[5], 80); progValid = true; progSeq++; }
        else sxCaptured.push_back(sxIn);
        if (sxCaptured.size() > 300) sxCaptured.erase(sxCaptured.begin());
      }
      sxIn.clear();
    }
  }
  void requestProgram() { sendSysex(sysex(midiCh, 0x10, {}, false)); }
  void setParam(int num, int value) {   // program parameter change (numbers 0..77, the service manual's map)
    std::vector<uint8_t> d = {(uint8_t)num};
    if (num == 46 || num == 52) { d.push_back((uint8_t)(value & 0x7F)); d.push_back((uint8_t)((value >> 7) & 3)); } else d.push_back((uint8_t)(value & 0x7F));
    sendSysex(sysex(midiCh, 0x41, d, false));
  }

  // ---- going through the sounds ----
  void programChange(int n) { uint8_t m[2] = {(uint8_t)(0xC0 | midiCh), (uint8_t)(n & 31)}; M.midiIn(m, 2); }
  void requestNames() { sendSysex(sysex(midiCh, 0x17, {}, false)); sendSysex(sysex(midiCh, 0x16, {}, false)); }
  bool systemLed() const { uint8_t l = M.ramA[0x1902]; return (l & 0x80) && (l & 0x01); }
  std::string lcdLine(int r) { char t[41]; M.lcd.text(t); return std::string(t + 20 * r, 20); }
  // load system letter 0..25 (A..Z) from the disk in the drive; ld.result: 1 loading, 2 done, -1 no such system / no disk, -2 load failed
  void loadSystem(int letter) { ld = Loader(); ld.state = 1; ld.target = letter; ld.result = 1; }
  // play program n (0..31): back to PLAY first if the machine is in SYSTEM mode, then read the program back
  void selectProgram(int n) { if (ld.state && ld.state < 10) return; ld = Loader(); ld.state = 10; ld.target = (n % 32 + 32) % 32; }
  void tap(int k) { ld.key = k; ld.keyLeft = 0.12; ld.wait = 0.45; M.panel[k >> 3] &= (uint8_t)~(1 << (k & 7)); }
  void loaderTick(double dt) {
    if (ld.key >= 0) { ld.keyLeft -= dt; if (ld.keyLeft <= 0) { M.panel[ld.key >> 3] |= (uint8_t)(1 << (ld.key & 7)); ld.key = -1; } return; }
    if (!ld.state) return;
    ld.t += dt;
    if (ld.wait > 0) { ld.wait -= dt; return; }
    auto fail = [&](int r) { ld.state = 0; ld.result = r; };
    switch (ld.state) {
      case 1: if (!M.disk.present) { fail(-1); break; } if (!systemLed()) tap(31); ld.state = 2; break;   // SYSTEM mode
      case 2: tap(25); ld.state = 3; ld.t = 0; break;                                                     // 1: GET SYSTEM
      case 3: {
        std::string a = lcdLine(0); size_t p = a.find("SYSTEM:");
        if (p == std::string::npos || p + 8 >= a.size()) { if (ld.t > 3) fail(-1); break; }
        int cur = a[p + 8] - 'A';
        if (cur == ld.target) { tap(12); ld.state = 4; break; }                                          // ENTER
        if (++ld.tries > 40) { tap(20); fail(-1); break; }
        tap(cur < ld.target ? 0 : 1);                                                                      // A up / down
        break;
      }
      case 4: tap(22); ld.state = 5; ld.t = 0; break;                                                     // YES
      case 5: {
        std::string a = lcdLine(0) + lcdLine(1);
        if (a.find("Completed") != std::string::npos) { tap(31); ld.state = 6; break; }                    // back to PLAY
        if (a.find("rror") != std::string::npos || ld.t > 120) fail(-2);
        break;
      }
      case 6: requestNames(); requestProgram(); ld.state = 0; ld.result = 2; break;
      case 10: if (systemLed()) tap(31); ld.state = 11; break;
      case 11: programChange(ld.target); ld.wait = 0.4; ld.state = 12; break;
      case 12: requestProgram(); ld.state = 0; break;
    }
  }

  // ---- random sound / random effects ----
  unsigned randomCount = 0;
  uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  int rr(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }
  void randomSound(uint32_t seed, int msCount) {
    if (seed) rng = seed | 1;
    Program g; initProgram(g); uint8_t* p = g.p;
    if (progValid) std::memcpy(p, prog, 80);
    int n = this->msCount > 0 ? this->msCount : (msCount > 0 ? msCount : 1);
    p[60] = (uint8_t)rr(0, n - 1); p[61] = (uint8_t)rr(0, n - 1);
    int mix = rr(0, 10) * 10; p[0] = (uint8_t)mix; p[1] = (uint8_t)(100 - mix);
    p[65] = (uint8_t)rr(0, 2); p[66] = (uint8_t)rr(0, 2); p[67] = (uint8_t)(rr(0, 3) ? rr(0, 12) : 0); p[68] = (uint8_t)(rr(0, 4) ? 0 : (rr(0, 1) ? 7 : 5));
    p[63] = (uint8_t)(rr(0, 7) == 0); p[3] = (uint8_t)(rr(0, 5) ? 0 : rr(5, 40)); p[4] = (uint8_t)rr(0, 1);
    p[6] = (uint8_t)rr(25, 120); p[7] = (uint8_t)rr(0, 50); p[8] = (uint8_t)rr(0, 45); p[9] = (uint8_t)rr(10, 50); p[5] = (uint8_t)(rr(0, 4) != 0);
    bool pad = rr(0, 2) == 0;
    p[13] = (uint8_t)(pad ? rr(15, 50) : rr(0, 10)); p[14] = (uint8_t)rr(10, 63); p[15] = (uint8_t)rr(0, 63); p[16] = (uint8_t)rr(10, 63); p[17] = (uint8_t)rr(0, 63); p[18] = (uint8_t)rr(5, 40);
    p[21] = (uint8_t)(pad ? rr(15, 45) : rr(0, 6)); p[22] = (uint8_t)rr(20, 63); p[23] = (uint8_t)rr(20, 63); p[24] = (uint8_t)rr(20, 63); p[25] = (uint8_t)(rr(0, 3) ? rr(30, 63) : 0); p[26] = (uint8_t)rr(5, 40);
    p[20] = 50; p[28] = (uint8_t)rr(0, 30); p[32] = (uint8_t)rr(0, 30);
    p[69] = (uint8_t)rr(0, 3); p[70] = (uint8_t)rr(10, 28); p[71] = (uint8_t)(rr(0, 2) ? rr(0, 3) : 0); p[72] = (uint8_t)rr(0, 12);
    p[78] = (uint8_t)(rr(0, 9) == 0 ? 2 : rr(0, 1)); p[79] = (uint8_t)rr(0, 3); p[76] = (uint8_t)rr(2, 7);
    p[64] = (uint8_t)(rr(0, 9) == 0 ? rr(0, 3) : 4);
    if (p[62] < p[40]) p[40] = p[62];
    randomFxInto(p);
    // the machine takes a program dump only with its 8-letter name after the 80 bytes (service manual: 88 bytes received)
    std::vector<uint8_t> d(p, p + 80);
    char nm[9]; std::snprintf(nm, sizeof nm, "RANDOM%02u", (unsigned)(++randomCount % 100)); for (int i = 0; i < 8; i++) d.push_back((uint8_t)nm[i]);
    sendSysex(sysex(midiCh, 0x40, d, false));
    std::memcpy(prog, p, 80); progValid = true; progSeq++;
  }
  void randomFxInto(uint8_t* p) {
    int t1 = rr(0, 4) == 0 ? rr(5, 40) : rr(80, 500), t2 = rr(0, 4) == 0 ? rr(5, 40) : rr(80, 500);
    p[46] = (uint8_t)(t1 & 0x7F); p[47] = (uint8_t)(t1 >> 7); p[53] = (uint8_t)(t2 & 0x7F); p[54] = (uint8_t)(t2 >> 7);
    p[48] = (uint8_t)rr(0, t1 < 50 ? 4 : 11); p[49] = (uint8_t)rr(4, 11); p[55] = (uint8_t)rr(0, t2 < 50 ? 4 : 11); p[56] = (uint8_t)rr(4, 11);
    p[44] = (uint8_t)rr(5, 40); p[45] = (uint8_t)rr(5, 40); p[50] = (uint8_t)(t1 < 50 ? rr(20, 60) : rr(0, 8)); p[51] = (uint8_t)rr(0, 8);
    p[57] = (uint8_t)(t2 < 50 ? rr(20, 60) : 0); p[58] = (uint8_t)rr(0, 8); p[52] = (uint8_t)rr(0, 1); p[59] = (uint8_t)rr(0, 1);
    p[42] = (uint8_t)rr(2, 8); p[43] = (uint8_t)rr(2, 8);
  }
  void randomFx(uint32_t seed) {
    if (seed) rng = seed | 1;
    uint8_t p[80]; std::memcpy(p, prog, 80); randomFxInto(p);
    const int nums[] = {42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57};
    const int offs[] = {42, 43, 44, 45, 46, 48, 49, 50, 51, 52, 53, 55, 56, 57, 58, 59};
    for (int i = 0; i < 16; i++) { int v = p[offs[i]]; if (nums[i] == 46 || nums[i] == 52) v = p[offs[i]] | p[offs[i] + 1] << 7; setParam(nums[i], v); }
    std::memcpy(prog, p, 80);
    // and the rack on the sends
    int n; xrack::unitTypes(n);
    R.setType(0, rr(0, 3)); R.setType(1, rr(4, 8)); R.slot[1].parallel = true;
    for (int s = 0; s < 2; s++) if (R.slot[s].spec && !R.slot[s].spec->presets.empty()) R.applyPreset(s, rr(0, (int)R.slot[s].spec->presets.size() - 1));
  }

  // ---- the sequencer ----
  void seqStart() { seq.playing = true; seq.pos = 0; seq.songPos = 0; if (seq.songMode && !seq.song.empty()) seq.cur = seq.song[0]; }
  void seqStop() { seq.playing = false; for (auto& h : seq.held) note(h.note, 0, false); seq.held.clear(); }
  void seqRecordNote(int n, int vel, bool on) {
    if (!seq.playing || !seq.recording) return;
    Pattern& P = seq.P();
    double q = 1.0 / seq.quant, b = std::floor(seq.pos / q + 0.5) * q;
    if (b >= P.steps / 4.0) b = 0;
    if (on) P.notes.push_back({b, q, (uint8_t)n, (uint8_t)vel});
    else for (auto it = P.notes.rbegin(); it != P.notes.rend(); ++it) if (it->note == n && it->len == q && std::fabs(it->beat - b) > 1e-9) { double l = seq.pos - it->beat; if (l < 0) l += P.steps / 4.0; it->len = std::max(q, std::floor(l / q + 0.5) * q); break; }
  }
  void seqTick(int nsamp) {
    if (!seq.playing) return;
    double dBeat = nsamp * seq.bpm / 60.0 / fs;
    double a = seq.pos, b = a + dBeat;
    double L = seq.lengthBeats(seq.cur);
    for (auto it = seq.held.begin(); it != seq.held.end();) { it->off -= dBeat; if (it->off <= 0) { note(it->note, 0, false); it = seq.held.erase(it); } else ++it; }
    auto fire = [&](double from, double to) {
      for (auto& e : seq.pat[seq.cur].notes) {
        double t = e.beat;
        // swing: every second 16th later
        int step16 = (int)std::lround(t * 4); if (step16 & 1) t += seq.swing * 0.125;
        if (t >= from && t < to) { note(e.note, e.vel, true); seq.held.push_back({e.note, e.len * 0.95}); }
      }
    };
    if (b < L) fire(a, b);
    else {
      fire(a, L);
      b -= L;
      if (seq.songMode && !seq.song.empty()) { seq.songPos = (seq.songPos + 1) % (int)seq.song.size(); seq.cur = seq.song[seq.songPos]; }
      fire(0, b);
    }
    seq.pos = b;
  }
  std::vector<uint8_t> exportMidi(bool song) {
    std::vector<NoteEv> ev; double off = 0;
    std::vector<int> order = song && !seq.song.empty() ? seq.song : std::vector<int>{seq.cur};
    for (int p : order) { for (auto e : seq.pat[p].notes) { e.beat += off; ev.push_back(e); } off += seq.lengthBeats(p); }
    return writeMidiFile(ev, seq.bpm, midiCh);
  }
  int importMidi(const uint8_t* d, size_t n) {   // into patterns from the current one on, 4 bars each
    std::vector<NoteEv> ev; double bpm;
    if (!readMidiFile(d, n, ev, bpm) || ev.empty()) return 0;
    seq.bpm = std::max(40.0, std::min(240.0, bpm));
    double total = ev.back().beat + ev.back().len;
    int pats = std::min(Sequencer::NPAT - seq.cur, std::max(1, (int)std::ceil(total / 16.0)));
    for (int k = 0; k < pats; k++) { seq.pat[seq.cur + k].notes.clear(); seq.pat[seq.cur + k].steps = 64; }
    for (auto e : ev) {
      int k = (int)(e.beat / 16.0); if (k >= pats) break;
      e.beat -= k * 16.0; e.beat = std::floor(e.beat * 4 + 0.5) / 4; if (e.beat >= 16) e.beat = 15.75;
      e.len = std::max(0.25, std::floor(e.len * 4 + 0.5) / 4);
      seq.pat[seq.cur + k].notes.push_back(e);
    }
    seq.song.clear(); for (int k = 0; k < pats; k++) seq.song.push_back(seq.cur + k);
    return pats;
  }

  // ---- audio ----
  void process(float* outL, float* outR, const float* in, int n) {
    M.separateVoices = foldMixer;
    seqTick(n);
    if ((int)aux.size() < n) { aux.resize((size_t)n); bL.resize((size_t)n); bR.resize((size_t)n); }
    bool anySolo = false; for (int v = 0; v < 8; v++) anySolo |= solo[v];
    float gl[8], gr[8], gm[8];
    for (int v = 0; v < 8; v++) {
      bool on = !mute[v] && (!anySolo || solo[v]);
      float pn = std::max(-1.f, std::min(1.f, pan[v])), a = (pn + 1) * 0.25f * (float)M_PI;
      gm[v] = on ? vol[v] : 0; gl[v] = std::cos(a) * 1.41421f; gr[v] = std::sin(a) * 1.41421f;
    }
    float pk[8] = {}, opk[2] = {};
    if (M.eqBass != eqBs) { eqBs = M.eqBass; for (auto& e : eqB) e.set(fs, 150, eqBs * 1.5, false); }
    if (M.eqTreble != eqTs) { eqTs = M.eqTreble; for (auto& e : eqT) e.set(fs, 6000, eqTs * 1.5, true); }
    loaderTick(n / fs);
    for (int i = 0; i < n; i++) {
      tickContacts(); pumpSysex();
      float l = 0, r = 0, sumMono = 0, sendR = 0, sendD = 0;
      // the voices of this sample come out of the machine's analog board
      float ml, mr;
      M.extraIn = 0;
      // the mixer's mono sum goes back through the machine's EQ and DDLs (as the hardware's mix bus does)
      M.extraIn = lastMono;
      M.sample(in ? in[i] : 0.f, ml, mr);
      for (int v = 0; v < 8; v++) {
        float x = M.voiceOut[v] * gm[v];
        pk[v] = std::max(pk[v], std::fabs(x));
        sumMono += x; l += x * gl[v]; r += x * gr[v];
        sendR += x * rev[v]; sendD += x * dly[v];
      }
      lastMono = foldMixer ? sumMono : 0;
      // machine out = EQ'd dry + DDLs; with the mixer the dry part is replaced by the panned mix
      float fxL = (ml - M.lastDry * M.outGain) * machineFx, fxR = (mr - M.lastDry * M.outGain) * machineFx;
      if (foldMixer) { l = eqT[0].process(eqB[0].process(l)) * M.outGain + fxL; r = eqT[1].process(eqB[1].process(r)) * M.outGain + fxR; }
      else { l = ml; r = mr; }
      aux[(size_t)i] = sendR + sendD;
      bL[(size_t)i] = l; bR[(size_t)i] = r;
      fxPeak = std::max(std::fabs(fxL), fxPeak * 0.9999f);
    }
    R.ret = rackRet;
    R.process(aux.data(), bL.data(), bR.data(), n);
    for (int i = 0; i < n; i++) {
      float l = bL[(size_t)i] * master, r = bR[(size_t)i] * master;
      l = l / (1 + std::fabs(l) * 0.05f); r = r / (1 + std::fabs(r) * 0.05f);
      outL[i] = l; outR[i] = r; opk[0] = std::max(opk[0], std::fabs(l)); opk[1] = std::max(opk[1], std::fabs(r));
    }
    for (int v = 0; v < 8; v++) meter[v] = std::max(pk[v], meter[v] * 0.85f);
    outPeak[0] = std::max(opk[0], outPeak[0] * 0.85f); outPeak[1] = std::max(opk[1], outPeak[1] * 0.85f);
    for (auto b : M.midiOutQ) machineSent(b);
    M.midiOutQ.clear();
  }
  float lastMono = 0;
  Shelf eqB[2], eqT[2]; int eqBs = 99, eqTs = 99;   // the program's EQ on the mixer's stereo dry path

  // ---- snapshots: the whole machine, so it comes back as it was ----
  struct W { std::vector<uint8_t>& v; template <class T> void pod(const T& x) { const uint8_t* p = (const uint8_t*)&x; v.insert(v.end(), p, p + sizeof(T)); } void raw(const void* d, size_t n) { const uint8_t* p = (const uint8_t*)d; v.insert(v.end(), p, p + n); } };
  struct Rd { const uint8_t* d; size_t n, p = 0; bool ok = true; template <class T> void pod(T& x) { if (p + sizeof(T) > n) { ok = false; return; } std::memcpy((void*)&x, d + p, sizeof(T)); p += sizeof(T); } void raw(void* x, size_t k) { if (p + k > n) { ok = false; return; } std::memcpy(x, d + p, k); p += k; } };
  template <class S> void fields(S& s) {
    // CPU 1
    s.pod(M.cpu1.A); s.pod(M.cpu1.F); s.pod(M.cpu1.B); s.pod(M.cpu1.C); s.pod(M.cpu1.D); s.pod(M.cpu1.E); s.pod(M.cpu1.H); s.pod(M.cpu1.L);
    s.pod(M.cpu1.SP); s.pod(M.cpu1.PC); s.pod(M.cpu1.ie); s.pod(M.cpu1.halted); s.pod(M.cpu1.imask); s.pod(M.cpu1.rst75); s.pod(M.cpu1.eiDelay);
    s.raw(M.ramA, sizeof M.ramA); s.raw(M.ramE, sizeof M.ramE); s.raw(M.ram8155, sizeof M.ram8155);
    s.pod(M.bank); s.pod(M.p8155cmd); s.pod(M.p8155a); s.pod(M.p8155b); s.pod(M.p8155c); s.pod(M.t8155); s.pod(M.timerRun);
    s.pod(M.p8255a); s.pod(M.p8255b); s.pod(M.p8255c); s.pod(M.p8255ctl);
    // the disk controller mid-command, the 8155 timer, the TG latches and the CPU 2 timer and serial internals, so a
    // memory saved while the drive works comes back working
    s.pod(M.fdc.phase); s.pod(M.fdc.cmd); s.pod(M.fdc.cmdLen); s.pod(M.fdc.cmdNeed); s.pod(M.fdc.res); s.pod(M.fdc.resLen); s.pod(M.fdc.resPos);
    s.pod(M.fdc.pcn); s.pod(M.fdc.intPending); s.pod(M.fdc.seekIntPending); s.pod(M.fdc.seekSt0); s.pod(M.fdc.c); s.pod(M.fdc.h); s.pod(M.fdc.r); s.pod(M.fdc.n);
    s.pod(M.fdc.eot); s.pod(M.fdc.hd); s.pod(M.fdc.us); s.pod(M.fdc.mt); s.pod(M.fdc.bufPos); s.pod(M.fdc.bufLen); s.pod(M.fdc.busyCycles); s.pod(M.fdc.awaitTc);
    s.pod(M.t8155acc); s.pod(M.tg.wrLatch); s.pod(M.tg.rdLatch); s.pod(M.tg.kickArmed); s.pod(M.cpu2.tofRead); s.pod(M.cpu2.ocf1Read); s.pod(M.cpu2.ocf2Read);
    s.pod(M.cpu2.frcLatch); s.pod(M.cpu2.t2pre); s.pod(M.cpu2.rdr); s.pod(M.cpu2.tdr); s.pod(M.cpu2.rdrfRead); s.pod(M.cpu2.txBusy); s.pod(M.cpu2.txLeft); s.pod(M.cpu2.rxGap); s.pod(M.cpu2.sleeping);
    s.pod(M.cpu1.sod); s.pod(M.serialShift); s.pod(M.serialBits);
    s.pod(M.lcd); s.pod(M.tg.pit); s.pod(M.tg.halt); s.pod(M.tg.ch); s.pod(M.tg.gaBuf); s.pod(M.tg.mode); s.raw(M.tg.dram, sizeof M.tg.dram);
    // CPU 2
    s.pod(M.cpu2.A); s.pod(M.cpu2.B); s.pod(M.cpu2.CC); s.pod(M.cpu2.X); s.pod(M.cpu2.SP); s.pod(M.cpu2.PC); s.pod(M.cpu2.waiting);
    s.raw(M.cpu2.ram, sizeof M.cpu2.ram); s.raw(M.cpu2.reg, sizeof M.cpu2.reg);
    s.pod(M.cpu2.frc); s.pod(M.cpu2.ocr1); s.pod(M.cpu2.ocr2); s.pod(M.cpu2.tcsr1); s.pod(M.cpu2.tcsr2); s.pod(M.cpu2.tcsr3); s.pod(M.cpu2.trcsr); s.pod(M.cpu2.rmcr);
    s.pod(M.cpu2.t2cnt); s.pod(M.cpu2.tconr); s.pod(M.cpu2.ddr1); s.pod(M.cpu2.ddr2); s.pod(M.cpu2.ddr5); s.pod(M.cpu2.ddr6); s.pod(M.cpu2.p1); s.pod(M.cpu2.p2); s.pod(M.cpu2.p5); s.pod(M.cpu2.p6);
    s.raw(M.ram2, sizeof M.ram2);
    s.pod(M.latch12); s.pod(M.latch21); s.pod(M.full12); s.pod(M.full21); s.pod(M.dac); s.pod(M.reg0100);
    s.pod(M.cvVcf); s.pod(M.cvVca); s.pod(M.cvMisc); s.pod(M.port2); s.pod(M.port6);
    s.pod(M.ddl1Fb); s.pod(M.ddl1El); s.pod(M.ddl2Fb); s.pod(M.ddl2El); s.pod(M.eqBass); s.pod(M.eqTreble); s.pod(M.ddl1Ms); s.pod(M.ddl2Ms);
    // the instrument
    s.pod(vol); s.pod(pan); s.pod(rev); s.pod(dly); s.pod(mute); s.pod(solo); s.pod(master); s.pod(machineFx); s.pod(rackRet); s.pod(foldMixer); s.pod(midiCh);
    s.pod(seq.cur); s.pod(seq.bpm); s.pod(seq.swing); s.pod(seq.songMode); s.pod(seq.quant);
  }
  std::vector<uint8_t> save() {
    std::vector<uint8_t> v = {'D', 'S', 'S', '1', 'S', 'N', 'P', '3'};
    W w{v}; fields(w);
    // patterns, song, rack
    uint32_t np = Sequencer::NPAT; w.pod(np);
    for (auto& p : seq.pat) { uint32_t k = (uint32_t)p.notes.size(); w.pod(p.steps); w.pod(k); for (auto& e : p.notes) w.pod(e); }
    uint32_t sl = (uint32_t)seq.song.size(); w.pod(sl); for (int s : seq.song) w.pod(s);
    std::string rk = R.save(); uint32_t rl = (uint32_t)rk.size(); w.pod(rl); w.raw(rk.data(), rl);
    // the disk in the drive
    uint8_t has = M.disk.present; w.pod(has); if (has) { w.raw(M.disk.data.data(), M.disk.data.size()); w.raw(M.disk.formatted.data(), M.disk.formatted.size()); }
    return v;
  }
  bool load(const uint8_t* d, size_t n) {
    if (n < 8 || std::memcmp(d, "DSS1SNP3", 8)) return false;   // older memory files lacked the drive and timer state: the machine boots fresh instead
    Rd r{d, n, 8}; fields(r); if (!r.ok) return false;
    uint32_t np = 0; r.pod(np);
    for (uint32_t i = 0; i < np && i < (uint32_t)Sequencer::NPAT; i++) { uint32_t k = 0; r.pod(seq.pat[i].steps); r.pod(k); seq.pat[i].notes.resize(std::min(k, 100000u)); for (auto& e : seq.pat[i].notes) r.pod(e); }
    uint32_t sl = 0; r.pod(sl); seq.song.resize(std::min(sl, 1000u)); for (auto& s : seq.song) r.pod(s);
    uint32_t rl = 0; r.pod(rl); if (r.ok && r.p + rl <= n) { R.load((const char*)d + r.p, rl); r.p += rl; }
    uint8_t has = 0; r.pod(has);
    if (has && r.p + 819200 + 160 <= n) { M.disk.data.assign(d + r.p, d + r.p + 819200); r.p += 819200; M.disk.formatted.assign(d + r.p, d + r.p + 160); r.p += 160; M.disk.present = true; }
    M.cpu1.bus = &M.bus1; M.cpu2.bus = &M.bus2; M.fdc.disk = &M.disk;
    M.fdc.buf = M.disk.present ? M.disk.sector(M.fdc.pcn, M.fdc.hd, M.fdc.r) : nullptr;
    return r.ok;
  }
};

}  // namespace dss
