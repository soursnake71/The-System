// The S20 C ABI (s20_api.h): forwards every call to the Machine (S20.h). Also the faceplate layout exports
// (s20_layout_api.h) and, for the wasm build, a malloc-free way for JS to get memory (s20_wasm_arena / _buffer).
#include "S20.h"
#include "S20Layout.h"
#include "s20_api.h"
#include "s20_layout_api.h"

using s20::Machine;

#if defined(__wasm__)
#  define S20_EXPORT extern "C" __attribute__((visibility("default")))
#else
#  define S20_EXPORT extern "C"
#endif

static inline Machine* M(void* m) { return (Machine*)m; }

S20_EXPORT size_t s20_memory_needed(int simm_mb) { return Machine::memoryNeeded(simm_mb) + 64; }

S20_EXPORT void* s20_create(void* arena, size_t bytes, int simm_mb, double host_rate) {
  if (!arena || bytes < Machine::memoryNeeded(simm_mb)) return nullptr;
  s20::Arena a; a.init(arena, bytes);
  void* p = a.take(sizeof(Machine), 16);
  if (!p) return nullptr;
  Machine* m = new (p) Machine();
  if (!m->init(a, simm_mb, host_rate)) return nullptr;
  return m;
}
S20_EXPORT void s20_power(void* m, int on) { if (m) M(m)->power(on != 0); }
S20_EXPORT void s20_set_host_rate(void* m, double host_rate) { if (m) M(m)->setHostRate(host_rate); }

S20_EXPORT void s20_process(void* m, const float* in_l, const float* in_r, float* out_l, float* out_r, int frames) {
  if (m && frames > 0) M(m)->process(in_l, in_r, out_l, out_r, frames);
}
S20_EXPORT void s20_key(void* m, int key, int down) { if (m) M(m)->key(key, down != 0); }
S20_EXPORT void s20_knob(void* m, int knob, float value01) { if (m) M(m)->knob(knob, value01); }
S20_EXPORT void s20_midi_in(void* m, const uint8_t* bytes, int n) { if (m && bytes && n > 0) M(m)->midiIn(bytes, n); }
S20_EXPORT int s20_midi_out(void* m, uint8_t* buf, int max) { return (m && buf && max > 0) ? M(m)->midiOut(buf, max) : 0; }
S20_EXPORT void s20_panel(void* m, S20Panel* out) { if (m && out) M(m)->panel(out); }

S20_EXPORT int s20_disk_insert(void* m, const uint8_t* image, size_t len, int write_protected) {
  return m ? M(m)->diskInsert(image, len, write_protected != 0) : -1;
}
S20_EXPORT void s20_disk_eject(void* m) { if (m) M(m)->diskEject(); }
S20_EXPORT int s20_disk_present(void* m) { return m ? (M(m)->disk.present() ? 1 : 0) : 0; }
S20_EXPORT int s20_disk_dirty(void* m) { return m ? (M(m)->disk.takeDirty() ? 1 : 0) : 0; }
S20_EXPORT const uint8_t* s20_disk_image(void* m, size_t* len) {
  uint32_t l = 0; const uint8_t* p = m ? M(m)->disk.image(&l) : nullptr;
  if (len) *len = p ? l : 0;
  return p;
}
S20_EXPORT void s20_set_fast_disk(void* m, int fast) { if (m) M(m)->fastDisk = fast != 0; }
S20_EXPORT int s20_disk_put_sample(void* m, const float* left, const float* right_or_null, int frames, double rate, const char* name) {
  return m ? M(m)->diskPutSample(left, right_or_null, frames, rate, name) : -1;
}

S20_EXPORT size_t s20_snapshot_size(void* m) { return m ? M(m)->snapshotSize() : 0; }
S20_EXPORT size_t s20_snapshot_save(void* m, uint8_t* out, size_t max) { return m ? M(m)->snapshotSave(out, max) : 0; }
S20_EXPORT int s20_snapshot_load(void* m, const uint8_t* data, size_t len) { return m ? M(m)->snapshotLoad(data, len) : -1; }

// ---- faceplate layout
S20_EXPORT int s20_layout_keys(float* o) {
  if (o) for (int i = 0; i < s20::NUM_KEYS; ++i) { const s20::KeyRect& k = s20::KEYS[i]; float* r = o + 5 * i; r[0] = (float)k.key; r[1] = k.cx; r[2] = k.cy; r[3] = k.w; r[4] = k.h; }
  return s20::NUM_KEYS;
}
S20_EXPORT int s20_layout_leds(float* o) {
  if (o) for (int i = 0; i < s20::NUM_LEDS; ++i) { const s20::LedSpot& l = s20::LEDS[i]; float* r = o + 5 * i; r[0] = (float)l.bit; r[1] = l.cx; r[2] = l.cy; r[3] = l.r; r[4] = (float)l.color; }
  return s20::NUM_LEDS;
}
S20_EXPORT int s20_layout_display(float* o) {
  if (o) { const s20::DisplayGeom& d = s20::DISPLAY; o[0] = d.x; o[1] = d.y; o[2] = d.w; o[3] = d.h;
    for (int i = 0; i < 4; ++i) { o[4 + i] = d.digitX[i]; }
    o[8] = d.digitY; o[9] = d.digitW; o[10] = d.digitH; o[11] = d.slant; }
  return 1;
}
S20_EXPORT int s20_layout_knobs(float* o) {
  if (o) for (int i = 0; i < s20::NUM_KNOBS; ++i) { const s20::KnobSpot& k = s20::KNOBS[i]; float* r = o + 7 * i;
    r[0] = (float)k.knob; r[1] = k.cx; r[2] = k.cy; r[3] = k.r; r[4] = k.angMin; r[5] = k.angMax; r[6] = k.photoAng; }
  return s20::NUM_KNOBS;
}
S20_EXPORT int s20_layout_face(float* o) { if (o) { o[0] = (float)s20::FACE_W; o[1] = (float)s20::FACE_H; } return 1; }

// ---- wasm: memory without malloc, and the C runtime pieces the compiler may call
#if defined(__wasm__)
extern "C" unsigned char __heap_base;
static uintptr_t g_brk = 0;
static void* wasm_take(size_t n) {
  if (!g_brk) g_brk = ((uintptr_t)&__heap_base + 15) & ~(uintptr_t)15;
  uintptr_t at = (g_brk + 15) & ~(uintptr_t)15, end = at + n;
  size_t have = __builtin_wasm_memory_size(0) * 65536u;
  if (end > have) {
    size_t pages = (end - have + 65535) / 65536;
    if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) return nullptr;
  }
  g_brk = end;
  return (void*)at;
}
// one machine arena (call once; returns 0 when memory can't grow)
S20_EXPORT void* s20_wasm_arena(size_t bytes) { return wasm_take(bytes); }
// a scratch buffer for passing audio / MIDI / disk bytes; grows (and moves) only when a bigger one is asked for
static void* g_buf = nullptr; static size_t g_bufSize = 0;
S20_EXPORT void* s20_wasm_buffer(size_t n) {
  if (n <= g_bufSize && g_buf) return g_buf;
  void* p = wasm_take(n); if (!p) return nullptr;
  g_buf = p; g_bufSize = n; return p;
}
S20_EXPORT size_t s20_panel_size(void) { return sizeof(S20Panel); }

extern "C" {
__attribute__((no_builtin("memcpy"))) void* memcpy(void* d, const void* s, size_t n) { unsigned char* a = (unsigned char*)d; const unsigned char* b = (const unsigned char*)s; while (n--) *a++ = *b++; return d; }
__attribute__((no_builtin("memmove"))) void* memmove(void* d, const void* s, size_t n) { s20::mcopy(d, s, n); return d; }
__attribute__((no_builtin("memset"))) void* memset(void* d, int v, size_t n) { unsigned char* a = (unsigned char*)d; while (n--) *a++ = (unsigned char)v; return d; }
__attribute__((no_builtin("memcmp"))) int memcmp(const void* x, const void* y, size_t n) { return s20::mcmp(x, y, n); }
}
#endif
