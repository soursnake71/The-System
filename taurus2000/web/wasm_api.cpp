// The engine as a WebAssembly module for the Android app's AudioWorklet (and, on the page's main
// thread, for reading and writing MIDI files). Built freestanding (no libc): see build_wasm.sh.
#include "../dsp/taurus_dsp.h"

inline void* operator new(decltype(sizeof(0)), void* p) noexcept { return p; }

extern "C" {
// the compiler may emit these for struct copies; no libc here, so provide them
void* memcpy(void* d, const void* s, decltype(sizeof(0)) n) { auto* a = (char*)d; auto* b = (const char*)s; while (n--) *a++ = *b++; return d; }
void* memset(void* d, int c, decltype(sizeof(0)) n) { auto* a = (char*)d; while (n--) *a++ = (char)c; return d; }
}

alignas(16) static unsigned char storage[sizeof(t2k::Synth)];
static t2k::Synth* synth = nullptr;
alignas(16) static float out[2048];   // left at [0, 1024), right at [1024, 2048)

#define EXPORT(name) extern "C" __attribute__((export_name(#name)))
EXPORT(init) void init(float sampleRate) { synth = new (storage) t2k::Synth(); synth->init(sampleRate); }
EXPORT(setParam) void setParam(int id, float v) { synth->setParam(id, v); }
EXPORT(noteOn) void noteOn(int note, int vel) { synth->noteOn(note, vel); }
EXPORT(noteOff) void noteOff(int note) { synth->noteOff(note); }
EXPORT(allNotesOff) void allNotesOff() { synth->allNotesOff(); }
EXPORT(pitchBend) void pitchBend(float semis) { synth->pitchBend(semis); }
EXPORT(modWheel) void modWheel(float v) { synth->modWheel(v); }
EXPORT(sustain) void sustain(int on) { synth->setSustain(on != 0); }
EXPORT(pressure) void pressure(float v) { synth->pressure(v); }
EXPORT(resetControllers) void resetControllers() { synth->resetControllers(); }
EXPORT(velSens) void velSens(float v) { synth->velSens = t2k::clampf(v, 0.f, 1.f); }
EXPORT(render) float* render(int n) { if (n > 1024) n = 1024; synth->render(out, out + 1024, n); return out; }
EXPORT(level) float level() { return synth->level(); }
EXPORT(gate) int gate() { return synth->gate() ? 1 : 0; }
EXPORT(activity) float activity() { return synth->activity; }
EXPORT(numParams) int numParams() { return t2k::kNumParams; }

// ---- the sequencer ----
EXPORT(seqStep) void seqStep(int i, int note, int flags) { if (i >= 0 && i < t2k::kMaxSteps) synth->seq.pat.steps[i] = { (unsigned char)note, (unsigned char)flags }; }
EXPORT(seqPattern) void seqPattern(int length, int res, float swing, float gate) {
  auto& p = synth->seq.pat; p.length = length < 1 ? 1 : length > t2k::kMaxSteps ? t2k::kMaxSteps : length; p.res = res; p.swing = swing; p.gate = gate;
}
EXPORT(seqTempo) void seqTempo(float bpm) { synth->seq.bpm = t2k::clampf(bpm, 20.f, 300.f); }
EXPORT(seqOptions) void seqOptions(int sync, int keyTranspose, int sendClock, int sendNotes, int outChannel, int recording) {
  auto& q = synth->seq; q.sync = sync; q.keyTranspose = keyTranspose; q.sendClock = sendClock; q.sendNotes = sendNotes; q.outChannel = outChannel & 15; q.recording = recording;
}
EXPORT(seqCursor) void seqCursor(int i) { synth->seq.cursor = i; }
EXPORT(seqTranspose) void seqTranspose(int semis) { synth->seq.transpose = semis; }
EXPORT(seqPlay) void seqPlay() { synth->seq.start(*synth, 0, 0); }
EXPORT(seqStop) void seqStop() { synth->seq.stop(*synth, 0); }
EXPORT(seqRealtime) void seqRealtime(int st) { synth->seq.midiRealtime(*synth, st, 0); }
EXPORT(seqSongPos) void seqSongPos(int sixteenths) { synth->seq.songPosition(sixteenths); }
EXPORT(seqPlaying) int seqPlaying() { return synth->seq.playing ? 1 : 0; }
EXPORT(seqPlayStep) int seqPlayStep() { return synth->seq.playStep; }
EXPORT(seqGetCursor) int seqGetCursor() { return synth->seq.cursor; }
EXPORT(seqGetTranspose) int seqGetTranspose() { return synth->seq.transpose; }
// what the sequencer sent (offset, status, data1, data2; 8 bytes each) and recorded (step, note, flags)
EXPORT(seqOutCount) int seqOutCount() { return synth->seq.nOut; }
EXPORT(seqOutPtr) void* seqOutPtr() { return synth->seq.out; }
EXPORT(seqRecCount) int seqRecCount() { return synth->seq.nRec; }
EXPORT(seqRecPtr) void* seqRecPtr() { return synth->seq.rec; }
EXPORT(seqClear) void seqClear() { synth->seq.nOut = 0; synth->seq.nRec = 0; }

// ---- MIDI files (used from the page's main thread; needs no init) ----
alignas(16) static unsigned char fileBuf[1 << 20];
static char fileName[128];
static t2k::Pattern filePat;
static float fileBpmValue = 120;
EXPORT(fileBuffer) void* fileBuffer() { return fileBuf; }
EXPORT(fileBufferSize) int fileBufferSize() { return (int)sizeof fileBuf; }
EXPORT(fileNameBuffer) char* fileNameBuffer() { return fileName; }
EXPORT(fileImport) int fileImport(int size, int res) {
  filePat = t2k::Pattern(); filePat.res = res; fileBpmValue = 120;
  return t2k::midiImport(fileBuf, size, filePat, fileBpmValue);
}
EXPORT(fileBpm) float fileBpm() { return fileBpmValue; }
EXPORT(filePatLength) int filePatLength() { return filePat.length; }
EXPORT(filePatStep) int filePatStep(int i) { return filePat.steps[i & 63].note | (filePat.steps[i & 63].flags << 8); }
EXPORT(fileSetStep) void fileSetStep(int i, int note, int flags) { if (i >= 0 && i < t2k::kMaxSteps) filePat.steps[i] = { (unsigned char)note, (unsigned char)flags }; }
EXPORT(fileSetPattern) void fileSetPattern(int length, int res, float swing, float gate) { filePat.length = length; filePat.res = res; filePat.swing = swing; filePat.gate = gate; }
EXPORT(fileExport) int fileExport(float bpm, int channel) { fileName[127] = 0; return t2k::midiExport(filePat, bpm, channel, fileName, fileBuf, (int)sizeof fileBuf); }
