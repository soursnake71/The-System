// The S20 core's freestanding basics: no libc, no STL, no exceptions, no heap. The same code builds natively
// (g++/clang/MSVC, inside the JUCE plugin) and for wasm32 with `clang --target=wasm32 -nostdlib -ffreestanding`.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace s20 {

template <typename T> inline T mn(T a, T b) { return a < b ? a : b; }
template <typename T> inline T mx(T a, T b) { return a > b ? a : b; }
template <typename T> inline T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline void mcopy(void* d, const void* s, size_t n) {
  uint8_t* a = (uint8_t*)d; const uint8_t* b = (const uint8_t*)s;
  if (a == b || n == 0) return;
  if (a < b) { for (size_t i = 0; i < n; ++i) a[i] = b[i]; }
  else { for (size_t i = n; i-- > 0;) a[i] = b[i]; }
}
inline void mset(void* d, int v, size_t n) { uint8_t* a = (uint8_t*)d; for (size_t i = 0; i < n; ++i) a[i] = (uint8_t)v; }
inline int mcmp(const void* x, const void* y, size_t n) {
  const uint8_t* a = (const uint8_t*)x; const uint8_t* b = (const uint8_t*)y;
  for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
  return 0;
}

// ---- math (double precision, accurate to ~1e-12 relative; good enough for DSP design and tempo maths) ----
constexpr double PI = 3.14159265358979323846;
inline double fabsd(double x) { return x < 0 ? -x : x; }
inline double floord(double x) { double t = (double)(int64_t)x; return (t > x) ? t - 1.0 : t; }
inline double roundd(double x) { return floord(x + 0.5); }
#if defined(_MSC_VER) && !defined(__clang__)
// MSVC has no __builtin_sqrt: Newton-Raphson from an exponent-halving first guess (6 steps -> full double precision)
inline double sqrtd(double x) {
  if (!(x > 0)) return 0.0;
  union { double d; uint64_t u; } v; v.d = x; v.u = (v.u >> 1) + 0x1FF8000000000000ULL;
  double y = v.d;
  for (int i = 0; i < 6; ++i) y = 0.5 * (y + x / y);
  return y;
}
inline float sqrtf_(float x) { return (float)sqrtd((double)x); }
#else
inline double sqrtd(double x) { return __builtin_sqrt(x); }   // a single instruction on wasm/x86/arm
inline float  sqrtf_(float x) { return __builtin_sqrtf(x); }
#endif

// 2^x
inline double exp2d(double x) {
  if (x < -1022) return 0.0;
  if (x > 1023) x = 1023;
  double fi = floord(x); double f = x - fi;             // f in [0,1)
  // 2^f = e^(f ln2), Taylor to 14 terms on [0, ln2): error < 1e-15
  double y = f * 0.69314718055994530942, term = 1.0, sum = 1.0;
  for (int k = 1; k < 15; ++k) { term *= y / k; sum += term; }
  union { double d; uint64_t u; } v; v.u = (uint64_t)((int64_t)fi + 1023) << 52;
  return sum * v.d;
}
// log2(x), x > 0
inline double log2d(double x) {
  if (x <= 0) return -1100.0;
  union { double d; uint64_t u; } v; v.d = x;
  int e = (int)((v.u >> 52) & 0x7ff) - 1023;
  v.u = (v.u & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;   // m in [1,2)
  double m = v.d;
  if (m > 1.41421356237309504880) { m *= 0.5; ++e; }
  // ln(m) = 2 atanh((m-1)/(m+1)), series converges fast for m in [0.707, 1.414]
  double z = (m - 1) / (m + 1), z2 = z * z, t = z, s = 0;
  for (int k = 1; k < 40; k += 2) { s += t / k; t *= z2; }
  return e + 2.0 * s * 1.44269504088896340736;
}
inline double expd(double x) { return exp2d(x * 1.44269504088896340736); }
inline double logd(double x) { return log2d(x) * 0.69314718055994530942; }
inline double log10d(double x) { return log2d(x) * 0.30102999566398119521; }
inline double powd(double b, double e) { return b <= 0 ? 0.0 : exp2d(e * log2d(b)); }
inline double db2lin(double db) { return exp2d(db * 0.16609640474436811739); }   // 10^(db/20)
inline double lin2db(double g) { return g <= 1e-30 ? -600.0 : 20.0 * log10d(g); }

// sin/cos: range-reduce to [-pi/4, pi/4], Taylor
inline double sind(double x);
inline double cosd(double x) {
  double q = roundd(x / (PI * 0.5)); double r = x - q * (PI * 0.5);
  int qi = (int)((int64_t)q & 3);
  double r2 = r * r;
  double s = r * (1 - r2 / 6 * (1 - r2 / 20 * (1 - r2 / 42 * (1 - r2 / 72 * (1 - r2 / 110 * (1 - r2 / 156))))));
  double c = 1 - r2 / 2 * (1 - r2 / 12 * (1 - r2 / 30 * (1 - r2 / 56 * (1 - r2 / 90 * (1 - r2 / 132 * (1 - r2 / 182))))));
  switch (qi) { case 0: return c; case 1: return -s; case 2: return -c; default: return s; }
}
inline double sind(double x) { return cosd(x - PI * 0.5); }
inline double tand(double x) { return sind(x) / cosd(x); }

// zeroth-order modified Bessel (Kaiser windows)
inline double besselI0(double x) {
  double s = 1, t = 1, h = x * 0.5;
  for (int k = 1; k < 40; ++k) { t *= (h / k) * (h / k); s += t; if (t < s * 1e-17) break; }
  return s;
}

// small fixed-capacity string building for display texts / names
inline int slen(const char* s) { int n = 0; while (s && s[n]) ++n; return n; }

// a bump allocator over the host's arena
struct Arena {
  uint8_t* base = nullptr; size_t size = 0, used = 0;
  void init(void* p, size_t n) { base = (uint8_t*)p; size = n; used = 0; }
  void* take(size_t n, size_t align = 16) {
    size_t at = (used + (align - 1)) & ~(align - 1);
    if (at + n > size) return nullptr;
    used = at + n; return base + at;
  }
  template <typename T> T* make(size_t count = 1) { return (T*)take(sizeof(T) * count, alignof(T) < 16 ? 16 : alignof(T)); }
};

} // namespace s20

// placement new without <new> (freestanding)
#if !defined(S20_HAVE_PLACEMENT_NEW)
#if defined(__has_include)
#  if __has_include(<new>) && !defined(__wasm__)
#    include <new>
#    define S20_HAVE_PLACEMENT_NEW 1
#  endif
#endif
#endif
#if !defined(S20_HAVE_PLACEMENT_NEW)
inline void* operator new(size_t, void* p) noexcept { return p; }
#define S20_HAVE_PLACEMENT_NEW 1
#endif
