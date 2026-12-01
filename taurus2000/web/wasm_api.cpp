// The engine as a WebAssembly module for the Android app's AudioWorklet.
// Built freestanding (no libc): see build_wasm.sh.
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
EXPORT(render) float* render(int n) { if (n > 1024) n = 1024; synth->render(out, out + 1024, n); return out; }
EXPORT(level) float level() { return synth->level(); }
EXPORT(gate) int gate() { return synth->gate() ? 1 : 0; }
EXPORT(activity) float activity() { return synth->activity; }
EXPORT(numParams) int numParams() { return t2k::kNumParams; }
