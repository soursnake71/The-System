// Taurus 2000 step sequencer and MIDI file import / export.
//
// Included by taurus_dsp.h. Like the rest of the engine: no libc and no allocation, so the same
// code runs sample-accurately inside the VST3 and, compiled to WebAssembly, in the Android app.
//
// A pattern is up to 64 steps; each step has a note and GATE / ACCENT / TIE flags. The sequencer
// runs on its own clock, on incoming MIDI clock, or locked to the host's transport, and it plays the
// synth's voice directly (a tie slides into the next step without a new trigger, as on a mono synth).
#pragma once

namespace t2k {

enum StepFlag { sGate = 1, sAccent = 2, sTie = 4 };
struct Step { unsigned char note = 36, flags = 0; };
static const int kMaxSteps = 64, kNumPatterns = 16;
enum SeqRes { res16, res8, res16T, res8T, kNumRes };
inline int stepsPerBeat(int res) { static const int s[kNumRes] = { 4, 2, 6, 3 }; return s[res < 0 ? 0 : res % kNumRes]; }
struct Pattern {
  Step steps[kMaxSteps];
  int length = 16, res = res16;
  float swing = 0, gate = 0.5f;    // both 0..1
};
inline float swingPercent(float v) { return 50.f + 25.f * v; }   // 50 % straight .. 75 % hard shuffle
inline float gateFraction(float v) { return 0.05f + 0.95f * v; } // of a step
enum SyncMode { syncInternal, syncExternal, syncHost };

struct SeqEvent { int offset; unsigned char st, d1, d2; };   // MIDI the sequencer sends out
struct RecEvent { int step; unsigned char note, flags; };    // a step the recorder wrote

class Sequencer {
 public:
  Pattern pat;
  float bpm = 120;
  int sync = syncInternal, outChannel = 0, transpose = 0, cursor = 0;
  bool keyTranspose = false, sendClock = false, sendNotes = false, recording = false;
  bool playing = false;
  int playStep = -1;                       // the step now playing, for the panel
  SeqEvent out[512]; int nOut = 0;         // filled during render; the front end reads them after
  RecEvent rec[64]; int nRec = 0;

  // ---- transport ----
  template <class V> void start(V& v, double beat, int offset) {
    if (playing) release(v, offset);
    playing = true; relocate(beat);
    if (sendClock && sync != syncExternal) emit(offset, beat <= 0 ? 0xFA : 0xFB, 0, 0);
  }
  template <class V> void stop(V& v, int offset) {
    if (!playing) return;
    release(v, offset);
    playing = false; playStep = -1;
    if (sendClock && sync != syncExternal) emit(offset, 0xFC, 0, 0);
  }
  void relocate(double beat) {
    pos = beat;
    const int spb = stepsPerBeat(pat.res);
    long long k = (long long)(beat * spb); if ((double)k > beat * spb) k--;
    if (k < 0) k = 0;
    while (onBeat(k) < pos - 1e-9) k++;
    nextK = k; offAt = -1; curTie = false;
    lastClock = (long long)(pos * 24.0 + 1e-9);
  }
  // incoming MIDI clock (24 per quarter note), start / continue / stop / song position
  void clockTick() { if (sync == syncExternal && playing) pos += 1.0 / 24.0; }
  template <class V> void midiRealtime(V& v, int st, int offset) {
    if (sync != syncExternal) return;
    if (st == 0xFA) start(v, 0, offset);
    else if (st == 0xFB) start(v, pos, offset);
    else if (st == 0xFC) stop(v, offset);
    else if (st == 0xF8) clockTick();
  }
  void songPosition(int sixteenths) { if (sync == syncExternal) { pos = sixteenths / 4.0; if (playing) relocate(pos); } }
  // the host's transport, once per block
  template <class V> void hostSync(V& v, bool hostPlaying, double ppq, double hostBpm) {
    if (sync != syncHost) return;
    if (hostBpm > 1) bpm = (float)hostBpm;
    if (hostPlaying && !playing) start(v, ppq < 0 ? 0 : ppq, 0);
    else if (!hostPlaying && playing) stop(v, 0);
    else if (hostPlaying) { const double d = ppq - pos; if (d > 0.03 || d < -0.03) { release(v, 0); relocate(ppq); } }
  }

  // ---- running inside the render loop ----
  void setRate(float sr) { inc = sync == syncExternal ? 0.0 : (double)bpm / 60.0 / sr; }
  // samples until the next thing happens (never more than `remaining`)
  int samplesUntil(int remaining) const {
    if (!playing || inc <= 0) return remaining;
    double next = onBeat(nextK);
    if (offAt >= 0 && offAt < next) next = offAt;
    if (sendClock && sync != syncExternal) { const double c = (double)(lastClock + 1) / 24.0; if (c < next) next = c; }
    const double d = (next - pos) / inc;
    if (d <= 1e-9) return 0;
    const double n = d > (double)remaining ? (double)remaining : d;
    int i = (int)n; if ((double)i < n) i++;
    return i < 1 ? 1 : i > remaining ? remaining : i;
  }
  void advance(int n) { if (playing) pos += inc * n; }
  template <class V> void fireDue(V& v, int offset) {
    if (!playing) return;
    if (sendClock && sync != syncExternal)
      while ((long long)(pos * 24.0 + 1e-9) > lastClock) { lastClock++; emit(offset, 0xF8, 0, 0); }
    for (int guard = 0; guard < 8; guard++) {
      if (offAt >= 0 && offAt <= pos + 1e-9) { noteOff(v, offset); offAt = -1; }
      if (onBeat(nextK) <= pos + 1e-9) { trigger(v, nextK, offset); nextK++; continue; }
      break;
    }
  }
  double position() const { return pos; }

  // ---- the recorder ----
  // a played note while REC is on: live (nearest step) while running, step by step while stopped
  void record(int note) {
    const int len = pat.length < 1 ? 1 : pat.length;
    int idx;
    if (playing) {
      const double sp = pos * stepsPerBeat(pat.res);
      long long k = (long long)(sp + 0.5); idx = (int)(k % len);
    } else { idx = cursor % len; cursor = (idx + 1) % len; }
    Step& s = pat.steps[idx];
    s.note = (unsigned char)(note < 0 ? 0 : note > 127 ? 127 : note);
    s.flags = (unsigned char)((s.flags & sAccent) | sGate);
    if (nRec < 64) rec[nRec++] = { idx, s.note, s.flags };
  }

 private:
  double pos = 0, inc = 0, offAt = -1;
  long long nextK = 0, lastClock = 0;
  int curNote = -1;
  bool curTie = false;

  double onBeat(long long k) const {
    const int spb = stepsPerBeat(pat.res);
    return ((double)k + ((k & 1) ? pat.swing * 0.5 : 0.0)) / spb;
  }
  void emit(int offset, int st, int d1, int d2) { if (nOut < 512) out[nOut++] = { offset, (unsigned char)st, (unsigned char)d1, (unsigned char)d2 }; }
  template <class V> void noteOff(V& v, int offset) {
    if (curNote < 0) return;
    v.voiceOff(curNote);
    if (sendNotes) emit(offset, 0x80 | outChannel, curNote, 0);
    curNote = -1; curTie = false;
  }
  template <class V> void release(V& v, int offset) { noteOff(v, offset); offAt = -1; }
  template <class V> void trigger(V& v, long long k, int offset) {
    const int len = pat.length < 1 ? 1 : pat.length > kMaxSteps ? kMaxSteps : pat.length;
    const int idx = (int)(k % len);
    const Step& s = pat.steps[idx];
    playStep = idx;
    if (!(s.flags & sGate)) { noteOff(v, offset); offAt = -1; return; }
    int n = s.note + transpose; n = n < 0 ? 0 : n > 127 ? 127 : n;
    const int vel = (s.flags & sAccent) ? 127 : 96;
    if (curNote >= 0 && curTie) {          // tied from the step before: slide, no new trigger
      if (n != curNote) {
        v.voiceOn(n, vel); v.voiceOff(curNote);
        if (sendNotes) { emit(offset, 0x90 | outChannel, n, vel); emit(offset, 0x80 | outChannel, curNote, 0); }
      }
    } else {
      noteOff(v, offset);
      v.voiceOn(n, vel);
      if (sendNotes) emit(offset, 0x90 | outChannel, n, vel);
    }
    curNote = n; curTie = (s.flags & sTie) != 0;
    if (curTie) offAt = -1;
    else {
      const double end = onBeat(k) + gateFraction(pat.gate) / stepsPerBeat(pat.res), next = onBeat(k + 1);
      offAt = end < next ? end : next;
    }
  }
};

// ---------- Standard MIDI Files ----------
// Import: every note of every track, monophonic (the lowest note wins where two start on one step,
// as the Taurus plays), quantised to the pattern's step size, from the bar holding the first note.
// Long notes become tied steps; velocity 110 and up becomes an accent. Returns the number of notes
// placed, or -1 (not a MIDI file), -2 (SMPTE time, unsupported), -3 (no notes).
struct MidiNote { unsigned start, end; unsigned char note, vel; };

inline int midiImport(const unsigned char* d, int size, Pattern& p, float& bpm) {
  static MidiNote notes[8192];
  static int openStart[16][128]; static unsigned char openVel[16][128];
  int nn = 0;
  auto rd16 = [&](int i) { return (d[i] << 8) | d[i + 1]; };
  auto rd32 = [&](int i) { return (int)(((unsigned)d[i] << 24) | ((unsigned)d[i + 1] << 16) | ((unsigned)d[i + 2] << 8) | d[i + 3]); };
  if (size < 14 || d[0] != 'M' || d[1] != 'T' || d[2] != 'h' || d[3] != 'd') return -1;
  const int ntr = rd16(10), div = rd16(12);
  if (div & 0x8000) return -2;
  if (div == 0) return -1;
  bool tempoSet = false;
  int q = 8 + rd32(4);
  for (int t = 0; t < ntr && q + 8 <= size; t++) {
    const int len = rd32(q + 4);
    const int begin = q + 8, end = len < 0 || begin + len > size ? size : begin + len;
    const bool track = d[q] == 'M' && d[q + 1] == 'T' && d[q + 2] == 'r' && d[q + 3] == 'k';
    q = end;
    if (!track) continue;
    for (auto& ch : openStart) for (auto& v : ch) v = -1;
    int i = begin, status = 0; unsigned tick = 0;
    auto var = [&]() { unsigned v = 0; for (int k = 0; k < 4 && i < end; k++) { const int b = d[i++]; v = (v << 7) | (b & 0x7f); if (!(b & 0x80)) break; } return v; };
    while (i < end) {
      tick += var();
      if (i >= end) break;
      if (d[i] & 0x80) status = d[i++];
      else if (status == 0) break;                         // corrupt: data with no status
      if (status == 0xFF) {
        if (i >= end) break;
        const int type = d[i++]; const int l = (int)var();
        if (type == 0x51 && l == 3 && i + 3 <= end && !tempoSet) {
          const int us = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
          if (us > 0) { bpm = 60000000.f / (float)us; tempoSet = true; }
        }
        i += l; status = 0;
      } else if (status == 0xF0 || status == 0xF7) { i += (int)var(); status = 0; }
      else {
        const int hi = status & 0xF0, ch = status & 15, nd = (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
        if (i + nd > end) break;
        const int a = d[i] & 0x7f, b = nd == 2 ? d[i + 1] & 0x7f : 0; i += nd;
        const bool on = hi == 0x90 && b > 0, off = hi == 0x80 || (hi == 0x90 && b == 0);
        if ((on || off) && openStart[ch][a] >= 0 && nn < 8192) { notes[nn++] = { (unsigned)openStart[ch][a], tick, (unsigned char)a, openVel[ch][a] }; openStart[ch][a] = -1; }
        if (on) { openStart[ch][a] = (int)tick; openVel[ch][a] = (unsigned char)b; }
      }
    }
    for (int ch = 0; ch < 16; ch++) for (int a = 0; a < 128; a++)
      if (openStart[ch][a] >= 0 && nn < 8192) notes[nn++] = { (unsigned)openStart[ch][a], tick, (unsigned char)a, openVel[ch][a] };
  }
  if (nn == 0) return -3;
  const int spb = stepsPerBeat(p.res);
  const double stepTicks = (double)div / spb;
  unsigned first = notes[0].start;
  for (int i = 1; i < nn; i++) if (notes[i].start < first) first = notes[i].start;
  const unsigned bar = (unsigned)div * 4, origin = first / bar * bar;
  int chosen[kMaxSteps];
  for (int s = 0; s < kMaxSteps; s++) { chosen[s] = -1; p.steps[s].flags = 0; }
  for (int i = 0; i < nn; i++) {
    const int s = (int)((notes[i].start - origin) / stepTicks + 0.5);
    if (s < 0 || s >= kMaxSteps) continue;
    if (chosen[s] < 0 || notes[i].note < notes[chosen[s]].note) chosen[s] = i;
  }
  int last = 0, placed = 0;
  for (int s = 0; s < kMaxSteps; s++) {
    if (chosen[s] < 0) continue;
    const MidiNote& m = notes[chosen[s]];
    int L = (int)((m.end - m.start) / stepTicks + 0.5); if (L < 1) L = 1;
    placed++;
    for (int j = 0; j < L && s + j < kMaxSteps; j++) {
      const int t = s + j;
      if (j > 0 && chosen[t] >= 0) break;                // the next note takes over
      if (j > 0) p.steps[t - 1].flags |= sTie;
      p.steps[t].note = m.note;
      p.steps[t].flags = (unsigned char)(sGate | (j == 0 && m.vel >= 110 ? sAccent : 0));
      if (t + 1 > last) last = t + 1;
    }
  }
  const int barSteps = spb * 4;
  int length = (last + barSteps - 1) / barSteps * barSteps;
  p.length = length < 1 ? 1 : length > kMaxSteps ? kMaxSteps : length;
  for (int s = 0; s < kMaxSteps; s++) if (!(p.steps[s].flags & sGate)) p.steps[s].note = s > 0 ? p.steps[s - 1].note : 36;
  if (p.steps[p.length - 1].flags & sTie) p.steps[p.length - 1].flags &= ~sTie;   // don't tie round the loop end
  return placed;
}

// Export: one pass of the pattern as a format-0 file (96 ticks per quarter), with its tempo and
// name, swing and gate as they play. Returns the number of bytes, or -1 if `cap` is too small.
inline int midiExport(const Pattern& p, float bpm, int channel, const char* name, unsigned char* out, int cap) {
  int n = 0; bool ok = true;
  auto put = [&](int b) { if (n < cap) out[n++] = (unsigned char)b; else ok = false; };
  auto put32 = [&](unsigned v) { put(v >> 24); put((v >> 16) & 255); put((v >> 8) & 255); put(v & 255); };
  auto var = [&](unsigned v) { unsigned char b[5]; int k = 0; b[k++] = v & 0x7f; while (v >>= 7) b[k++] = (unsigned char)(0x80 | (v & 0x7f)); while (k) put(b[--k]); };
  const int div = 96, spb = stepsPerBeat(p.res), tps = div / spb;
  const int len = p.length < 1 ? 1 : p.length > kMaxSteps ? kMaxSteps : p.length;
  auto onTick = [&](int k) { return k * tps + ((k & 1) ? (int)(p.swing * 0.5f * tps + 0.5f) : 0); };
  put('M'); put('T'); put('h'); put('d'); put32(6); put(0); put(0); put(0); put(1); put(div >> 8); put(div & 255);
  put('M'); put('T'); put('r'); put('k');
  const int lenAt = n; put32(0);
  const int start = n;
  int nameLen = 0; while (name && name[nameLen] && nameLen < 100) nameLen++;
  var(0); put(0xFF); put(0x03); var((unsigned)nameLen); for (int i = 0; i < nameLen; i++) put(name[i]);
  var(0); put(0xFF); put(0x58); put(4); put(4); put(2); put(24); put(8);
  const unsigned us = (unsigned)(60000000.0f / (bpm < 20 ? 20 : bpm));
  var(0); put(0xFF); put(0x51); put(3); put((us >> 16) & 255); put((us >> 8) & 255); put(us & 255);
  int now = 0;
  for (int k = 0; k < len;) {
    const Step& s = p.steps[k];
    if (!(s.flags & sGate)) { k++; continue; }
    int j = k;
    while ((p.steps[j].flags & sTie) && j + 1 < len && (p.steps[j + 1].flags & sGate) && p.steps[j + 1].note == s.note) j++;
    const int on = onTick(k);
    int off;
    if ((p.steps[j].flags & sTie) && j + 1 < len && (p.steps[j + 1].flags & sGate)) off = onTick(j + 1);   // slides into another note
    else { off = onTick(j) + (int)(gateFraction(p.gate) * tps + 0.5f); if (off > onTick(j + 1)) off = onTick(j + 1); }
    if (off <= on) off = on + 1;
    var((unsigned)(on - now)); put(0x90 | (channel & 15)); put(s.note & 127); put((s.flags & sAccent) ? 127 : 96);
    var((unsigned)(off - on)); put(0x80 | (channel & 15)); put(s.note & 127); put(0);
    now = off; k = j + 1;
  }
  const int total = len * tps;
  var((unsigned)(total > now ? total - now : 0)); put(0xFF); put(0x2F); put(0);
  if (!ok) return -1;
  const unsigned tl = (unsigned)(n - start);
  out[lenAt] = (unsigned char)(tl >> 24); out[lenAt + 1] = (unsigned char)((tl >> 16) & 255); out[lenAt + 2] = (unsigned char)((tl >> 8) & 255); out[lenAt + 3] = (unsigned char)(tl & 255);
  return n;
}

}  // namespace t2k
