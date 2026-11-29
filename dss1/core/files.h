// DSS-1 files without the firmware: the disk's file system (BAM, directory, the 1-3-5-2-4 sector interleave), system
// disks built from programs and multisounds, the SysEx messages of the MIDI implementation, and HFE (Gotek) images.
// Layout learnt from disks the original firmware writes in the emulator, and Rainer Buchty's anadisk notes:
//   logical sector L: track L / 10, side (L % 10) / 5, slot L % 5 -> physical sector 1, 3, 5, 2, 4
//   L0 BAM (bytes 0..0x9F: per track side, bits 0-4 used slots, top bits 0xE0; byte 0x380 = 0x0B standard disk)
//   L1..L8 directory: 64-byte entries: 00, part, id (sum of the name bytes), name 8, ext 3, sectors, 00, (slot | side 0x80, track) x 24
//   SYS1..4.SPG: sector 0 = 32 names x 8, then programs (80 bytes each: 10, 11, 11 per sector)
//   WTBLLIST.LST: 4 blocks of 0xB1: count, 16 x (name 8, length 3 LE)
//   MIDIPARA.SAV: 10 bytes (TX ch, RX ch, PGM change mode, mod, aftertouch, omni, slider assigns, spare)
//   name.WTB: multisound header (0x15A bytes: name, length 3, loop/count, max interval, 16 sounds x 21 bytes),
//             then 12-bit offset-binary samples packed two in three bytes (ab cd ef -> abc, efd)
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <cmath>

namespace dss {

static const uint8_t SLOT_TO_R[5] = {1, 3, 5, 2, 4};

struct DiskFs {
  std::vector<uint8_t> img;   // 819200 bytes, sectors in physical order (R 1..5)
  DiskFs() { img.assign(819200, 0xE5); }
  explicit DiskFs(const std::vector<uint8_t>& d) : img(d) { img.resize(819200, 0xE5); }
  static size_t off(int L) {
    int t = L / 10, k = L % 10, h = k / 5, slot = k % 5;
    return ((size_t)(t * 2 + h) * 5 + (SLOT_TO_R[slot] - 1)) * 1024;
  }
  uint8_t* sec(int L) { return &img[off(L)]; }
  static void lsecToDir(int L, uint8_t& sb, uint8_t& tr) { int t = L / 10, k = L % 10; sb = (uint8_t)((k % 5 + 1) | (k >= 5 ? 0x80 : 0)); tr = (uint8_t)t; }
  static int dirToLsec(uint8_t sb, uint8_t tr) { return tr * 10 + ((sb & 0x7F) - 1) + ((sb & 0x80) ? 5 : 0); }

  struct File { std::string name, ext; uint8_t id = 0; std::vector<int> secs; };
  std::vector<File> list() {
    std::vector<File> out;
    for (int e = 0; e < 128; e++) {
      const uint8_t* d = sec(1 + e / 16) + (e % 16) * 64;
      if (d[0] != 0 || d[0x0E] == 0) continue;
      std::string nm((const char*)d + 3, 8), ex((const char*)d + 11, 3);
      File* f = nullptr;
      for (auto& g : out) if (g.name == nm && g.ext == ex && g.id == d[2]) f = &g;
      if (!f) { out.push_back(File{nm, ex, d[2], {}}); f = &out.back(); }
      int part = d[1], ns = d[0x0E] > 0x18 ? 0x18 : d[0x0E];
      if ((int)f->secs.size() < (part + 1) * 24) f->secs.resize((part + 1) * 24, -1);
      for (int j = 0; j < ns; j++) f->secs[part * 24 + j] = dirToLsec(d[0x10 + 2 * j], d[0x11 + 2 * j]);
    }
    for (auto& f : out) { while (!f.secs.empty() && f.secs.back() < 0) f.secs.pop_back(); }
    return out;
  }
  std::vector<uint8_t> read(const File& f) {
    std::vector<uint8_t> v;
    for (int L : f.secs) { if (L < 0 || L >= 800) break; const uint8_t* s = sec(L); v.insert(v.end(), s, s + 1024); }
    return v;
  }
  // ---- writing a fresh disk ----
  int nextData = 9, nextDir = 0; uint8_t nextId = 0x80;
  void format() {
    img.assign(819200, 0xE5);
    uint8_t* bam = sec(0);
    std::memset(bam, 0, 1024);
    for (int i = 0; i < 0xA0; i++) bam[i] = 0xE0;
    bam[0x380] = 0x0B;
    nextData = 9; nextDir = 0;
    for (int L = 0; L < 9; L++) markUsed(L);
  }
  void markUsed(int L) { int t = L / 10, k = L % 10; sec(0)[t * 2 + k / 5] |= (uint8_t)(1 << (k % 5)); }
  static uint8_t nameId(const std::string& name) { unsigned s = 0; for (int i = 0; i < 8; i++) s += (uint8_t)(i < (int)name.size() ? name[i] : ' '); return (uint8_t)s; }   // the directory id: the sum of the name's bytes
  bool write(const std::string& name, const std::string& ext, uint8_t id, const std::vector<uint8_t>& data) {
    id = nameId(name);
    int ns = (int)((data.size() + 1023) / 1024); if (ns == 0) ns = 1;
    if (nextData + ns > 800) return false;
    std::vector<int> secs;
    for (int i = 0; i < ns; i++) { int L = nextData++; secs.push_back(L); markUsed(L); uint8_t* s = sec(L); std::memset(s, 0, 1024); size_t n = data.size() - i * 1024 < 1024 ? data.size() - i * 1024 : 1024; if (i * 1024 < (int)data.size()) std::memcpy(s, &data[i * 1024], n); }
    for (int part = 0; part * 24 < ns; part++) {
      if (nextDir >= 128) return false;
      uint8_t* d = sec(1 + nextDir / 16) + (nextDir % 16) * 64; nextDir++;
      std::memset(d, 0, 64);
      d[1] = (uint8_t)part; d[2] = id;
      for (int i = 0; i < 8; i++) d[3 + i] = (uint8_t)(i < (int)name.size() ? name[i] : ' ');
      for (int i = 0; i < 3; i++) d[11 + i] = (uint8_t)(i < (int)ext.size() ? ext[i] : ' ');
      int left = ns - part * 24;
      d[0x0E] = (uint8_t)(left > 24 ? 0x19 : left);
      for (int j = 0; j < 24 && part * 24 + j < ns; j++) lsecToDir(secs[part * 24 + j], d[0x10 + 2 * j], d[0x11 + 2 * j]);
    }
    return true;
  }
};

// ---- DSS-1 data ----
struct Sound {   // one sample of a multisound
  uint8_t top = 96, orig = 60, tune = 64, level = 64, cutoff = 64;
  uint32_t start = 0, len = 0, loopStart = 0, loopLen = 0;   // relative to the multisound's start
  uint8_t fs = 0;          // 0 32 kHz, 1 24, 2 16, 3 48
  bool transpose = true;
};
struct MultiSound {
  std::string name = "NEW     ";
  bool loop = true;
  std::vector<Sound> sounds;
  std::vector<int16_t> pcm;   // signed 12-bit (-2048..2047)
  int maxInterval() const {
    int m = 0;
    for (auto& s : sounds) { static const int add[4] = {0, -7, -12, 5}; int v = (s.top - s.orig + add[s.fs & 3]) & 0x7F; if (v > 63) v -= 128; if (v > m) m = v; }
    return m & 0x7F;
  }
};
struct Program { char name[8] = {'!', 'N', 'O', '-', 'N', 'A', 'M', 'E'}; uint8_t p[80] = {}; };

// a sensible starting program (the firmware's own init values, from its program dump)
inline void initProgram(Program& g) {
  static const uint8_t init[80] = {
    0x64,0x00,0x00,0x00,0x01,0x01,0x7F,0x00,0x00,0x00,0x2C,0x00,0x00,0x00,0x3F,0x3F,0x3F,0x3F,0x00,0x00,
    0x32,0x00,0x3F,0x3F,0x3F,0x3F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x02,0x00,0x04,0x04,0x14,0x14,0x48,0x01,0x00,0x00,0x00,0x00,0x00,0x48,0x01,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x04,0x01,0x01,0x00,0x00,0x03,0x12,0x00,0x00,0x03,0x01,0x00,0x07,0x00,0x01,0x03};
  std::memcpy(g.p, init, 80);
  std::memcpy(g.name, "!NO-NAME", 8);
}

inline void put3(std::vector<uint8_t>& v, size_t at, uint32_t x) { v[at] = (uint8_t)x; v[at + 1] = (uint8_t)(x >> 8); v[at + 2] = (uint8_t)(x >> 16); }

inline std::vector<uint8_t> wtbFile(const MultiSound& m) {
  std::vector<uint8_t> v(0x15A, 0);
  for (int i = 0; i < 8; i++) v[i] = (uint8_t)(i < (int)m.name.size() ? m.name[i] : ' ');
  put3(v, 8, (uint32_t)m.pcm.size());
  v[11] = (uint8_t)((m.loop ? 0x40 : 0) | (m.sounds.size() & 0x3F));
  v[12] = (uint8_t)m.maxInterval();
  for (int k = 0; k < 16; k++) {
    size_t o = 13 + k * 21;
    if (o + 21 > v.size()) v.resize(o + 21, 0);
    if (k < (int)m.sounds.size()) {
      const Sound& s = m.sounds[k];
      v[o] = s.top; v[o + 1] = s.orig; v[o + 2] = s.tune; v[o + 3] = s.level; v[o + 4] = s.cutoff;
      put3(v, o + 5, s.len); put3(v, o + 8, s.start); put3(v, o + 11, s.len); put3(v, o + 14, s.loopStart); put3(v, o + 17, s.loopLen);
      v[o + 20] = (uint8_t)((s.transpose ? 0 : 0x40) | (s.fs & 3));
    } else {   // unused slots, as the firmware writes them
      v[o] = k == 1 ? 0x1C : 0x30; v[o + 1] = 0x30; v[o + 2] = v[o + 3] = v[o + 4] = 0x40;
      put3(v, o + 5, 1); put3(v, o + 8, (uint32_t)k); put3(v, o + 11, 1); put3(v, o + 14, (uint32_t)k); put3(v, o + 17, 1); v[o + 20] = 0;
    }
  }
  v.resize(0x15A);
  for (size_t i = 0; i < m.pcm.size(); i += 2) {
    uint16_t a = (uint16_t)((m.pcm[i] + 2048) & 0xFFF), b = (uint16_t)(((i + 1 < m.pcm.size() ? m.pcm[i + 1] : 0) + 2048) & 0xFFF);
    v.push_back((uint8_t)(a >> 4)); v.push_back((uint8_t)(((a & 15) << 4) | (b & 15))); v.push_back((uint8_t)(b >> 4));
  }
  return v;
}

inline bool parseWtb(const std::vector<uint8_t>& v, MultiSound& m) {
  if (v.size() < 0x15A) return false;
  m.name.assign((const char*)v.data(), 8);
  uint32_t len = v[8] | v[9] << 8 | v[10] << 16;
  m.loop = v[11] & 0x40; int n = v[11] & 0x3F; if (n > 16) n = 16;
  m.sounds.clear();
  for (int k = 0; k < n; k++) {
    const uint8_t* o = &v[13 + k * 21];
    Sound s; s.top = o[0]; s.orig = o[1]; s.tune = o[2]; s.level = o[3]; s.cutoff = o[4];
    auto g3 = [&](int i) { return (uint32_t)(o[i] | o[i + 1] << 8 | o[i + 2] << 16); };
    s.len = g3(11); s.start = g3(8); s.loopStart = g3(14); s.loopLen = g3(17); s.transpose = !(o[20] & 0x40); s.fs = o[20] & 3;
    m.sounds.push_back(s);
  }
  m.pcm.clear();
  for (size_t i = 0x15A; i + 2 < v.size() && m.pcm.size() < len; i += 3) {
    int a = (v[i] << 4) | (v[i + 1] >> 4), b = (v[i + 2] << 4) | (v[i + 1] & 15);
    m.pcm.push_back((int16_t)(a - 2048)); if (m.pcm.size() < len) m.pcm.push_back((int16_t)(b - 2048));
  }
  return true;
}

// a whole system disk: up to 4 systems of 32 programs, up to 16 multisounds per system (shared pool on disk)
struct SystemDisk {
  Program prog[4][32];
  std::vector<MultiSound> ms[4];   // the multisounds of each system (programs choose 0..15)
  std::vector<uint8_t> build() {
    DiskFs fs; fs.format();
    for (int s = 0; s < 4; s++) {
      std::vector<uint8_t> v(4 * 1024, 0);
      for (int i = 0; i < 32; i++) std::memcpy(&v[i * 8], prog[s][i].name, 8);
      for (int i = 0; i < 32; i++) { int secIdx = i < 10 ? 1 : (i < 21 ? 2 : 3); int at = i < 10 ? i : (i < 21 ? i - 10 : i - 21); std::memcpy(&v[secIdx * 1024 + at * 80], prog[s][i].p, 80); }
      fs.write("SYS" + std::to_string(s + 1) + "    ", "SPG", (uint8_t)(0xB0 + s), v);
    }
    std::vector<uint8_t> lst(1024, 0);
    for (int s = 0; s < 4; s++) {
      size_t b = (size_t)s * 0xB1;
      lst[b] = (uint8_t)ms[s].size();
      for (int k = 0; k < 16; k++) {
        size_t o = b + 1 + k * 11;
        if (k < (int)ms[s].size()) { for (int i = 0; i < 8; i++) lst[o + i] = (uint8_t)(i < (int)ms[s][k].name.size() ? ms[s][k].name[i] : ' '); put3(lst, o + 8, (uint32_t)ms[s][k].pcm.size()); }
        else { std::memcpy(&lst[o], "?NO-MSND", 8); }
      }
    }
    fs.write("WTBLLIST", "LST", 0x75, lst);
    std::vector<uint8_t> sav(1024, 0); sav[2] = 3; sav[3] = sav[4] = sav[5] = 1;
    fs.write("MIDIPARA", "SAV", 0x47, sav);
    std::vector<std::string> done;
    uint8_t id = 0x81;
    for (int s = 0; s < 4; s++) for (auto& m : ms[s]) {
      bool dup = false; for (auto& d : done) if (d == m.name) dup = true;
      if (dup) continue;
      done.push_back(m.name);
      fs.write(m.name, "WTB", id++, wtbFile(m));
    }
    return fs.img;
  }
};

// ---- SysEx (service manual, MIDI implementation) ----
inline void a6(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 3; i++) { uint8_t b = (uint8_t)(x >> (8 * i)); v.push_back(b >> 1); v.push_back((uint8_t)((b & 1) << 6)); } }
inline uint32_t a6get(const uint8_t* p) { uint32_t x = 0; for (int i = 0; i < 3; i++) x |= (uint32_t)((p[2 * i] << 1) | (p[2 * i + 1] >> 6)) << (8 * i); return x; }
inline std::vector<uint8_t> sysex(int ch, uint8_t fn, const std::vector<uint8_t>& data, bool checksum) {
  std::vector<uint8_t> v = {0xF0, 0x42, (uint8_t)(0x30 | (ch & 15)), 0x0B, fn};
  uint8_t sum = 0; for (auto b : data) { v.push_back(b); sum += b; }
  if (checksum) v.push_back(sum & 0x7F);
  v.push_back(0xF7); return v;
}
inline std::vector<uint8_t> programDump(int ch, const Program& g, bool withName) {
  std::vector<uint8_t> d(g.p, g.p + 80);
  if (withName) for (int i = 0; i < 8; i++) d.push_back((uint8_t)g.name[i]);
  for (auto& b : d) b &= 0x7F;
  return sysex(ch, 0x40, d, false);
}
// the messages that put multisounds into the machine's memory: list, then each multisound's parameters and PCM
inline std::vector<std::vector<uint8_t>> multisoundDumps(int ch, const std::vector<MultiSound>& ms) {
  std::vector<std::vector<uint8_t>> out;
  std::vector<uint8_t> list = {(uint8_t)ms.size()};
  for (auto& m : ms) { for (int i = 0; i < 8; i++) list.push_back((uint8_t)(i < (int)m.name.size() ? m.name[i] : ' ')); a6(list, (uint32_t)m.pcm.size()); }
  out.push_back(sysex(ch, 0x45, list, true));
  uint32_t base = 0;
  for (size_t k = 0; k < ms.size(); k++) {
    const MultiSound& m = ms[k];
    std::vector<uint8_t> d = {(uint8_t)k};
    for (int i = 0; i < 8; i++) d.push_back((uint8_t)(i < (int)m.name.size() ? m.name[i] : ' '));
    a6(d, (uint32_t)m.pcm.size());
    d.push_back((uint8_t)((m.loop ? 0x40 : 0) | m.sounds.size()));
    d.push_back((uint8_t)m.maxInterval());
    for (auto& s : m.sounds) {
      d.push_back(s.top); d.push_back(s.orig); d.push_back(s.tune); d.push_back(s.level); d.push_back(s.cutoff);
      a6(d, s.len); a6(d, s.start); a6(d, s.len); a6(d, s.loopStart); a6(d, s.loopLen);
      d.push_back((uint8_t)((s.transpose ? 0 : 0x40) | (s.fs & 3)));
    }
    out.push_back(sysex(ch, 0x44, d, true));
    // PCM in pieces of 1024 words
    for (uint32_t i = 0; i < m.pcm.size(); i += 1024) {
      uint32_t n = (uint32_t)m.pcm.size() - i; if (n > 1024) n = 1024;
      std::vector<uint8_t> p; a6(p, base + i); a6(p, base + i + n);
      for (uint32_t j = 0; j < n; j++) { uint16_t w = (uint16_t)((m.pcm[i + j] + 2048) & 0xFFF); p.push_back((uint8_t)((w & 31) << 2)); p.push_back((uint8_t)(w >> 5)); }
      out.push_back(sysex(ch, 0x43, p, true));
    }
    base += (uint32_t)m.pcm.size();
  }
  return out;
}

// ---- HFE (HxC / Gotek) images: MFM tracks, two sides interleaved in 256-byte blocks ----
namespace hfe {
inline uint16_t crc16(const uint8_t* d, size_t n, uint16_t crc = 0xFFFF) {
  for (size_t i = 0; i < n; i++) { crc ^= (uint16_t)(d[i] << 8); for (int b = 0; b < 8; b++) crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1); }
  return crc;
}
// decode the MFM bit stream of one side (HFE bits are LSB first) into sectors
inline void decodeTrack(const std::vector<uint8_t>& bits, std::vector<uint8_t>& out, int cyl, int head) {
  size_t nbits = bits.size() * 8;
  auto bit = [&](size_t i) { return i < nbits ? (bits[i >> 3] >> (i & 7)) & 1 : 0; };
  auto word16 = [&](size_t p) { uint32_t w = 0; for (int k = 0; k < 16; k++) w = (w << 1) | bit(p + k); return w; };
  auto readByte = [&](size_t& p) { uint8_t v = 0; for (int k = 0; k < 8; k++) { v = (uint8_t)((v << 1) | bit(p + 1)); p += 2; } return v; };
  uint32_t sh = 0; int curR = -1, curN = 3;
  for (size_t i = 0; i + 64 < nbits; i++) {
    sh = (sh << 1) | bit(i);
    if ((sh & 0xFFFF) != 0x4489) continue;
    size_t p = i + 1;   // the next cell after the first sync
    if (word16(p) != 0x4489 || word16(p + 16) != 0x4489) continue;
    p += 32;
    uint8_t m = readByte(p);
    if (m == 0xFE) {
      uint8_t id[8] = {0xA1, 0xA1, 0xA1, 0xFE};
      for (int k = 4; k < 8; k++) id[k] = readByte(p);
      uint16_t c = (uint16_t)(readByte(p) << 8); c |= readByte(p);
      if (crc16(id, 8) == c) { curR = id[6]; curN = id[7]; }
      i = p - 1; sh = 0;
    } else if ((m == 0xFB || m == 0xF8) && curR >= 1 && curR <= 5) {
      int size = 128 << (curN & 7); if (size > 1024) size = 1024;
      std::vector<uint8_t> db = {0xA1, 0xA1, 0xA1, m};
      for (int k = 0; k < size; k++) db.push_back(readByte(p));
      uint16_t c = (uint16_t)(readByte(p) << 8); c |= readByte(p);
      if (crc16(db.data(), db.size()) == c) {
        size_t o = ((size_t)(cyl * 2 + head) * 5 + (curR - 1)) * 1024;
        for (int k = 0; k < size && o + k < out.size(); k++) out[o + k] = db[4 + k];
      }
      curR = -1; i = p - 1; sh = 0;
    }
  }
}
inline bool read(const uint8_t* d, size_t n, std::vector<uint8_t>& img) {
  if (n < 512 || std::memcmp(d, "HXCPICFE", 8) != 0) return false;
  int tracks = d[9], sides = d[10];
  uint16_t lut = (uint16_t)(d[18] | d[19] << 8);
  img.assign(819200, 0xE5);
  for (int t = 0; t < tracks && t < 80; t++) {
    size_t le = (size_t)lut * 512 + t * 4;
    if (le + 4 > n) return false;
    size_t off = (size_t)(d[le] | d[le + 1] << 8) * 512, len = (size_t)(d[le + 2] | d[le + 3] << 8);
    std::vector<uint8_t> s0, s1;
    for (size_t b = 0; b < len; b += 512)
      for (int k = 0; k < 256; k++) { if (off + b + k < n) s0.push_back(d[off + b + k]); if (off + b + 256 + k < n) s1.push_back(d[off + b + 256 + k]); }
    decodeTrack(s0, img, t, 0);
    if (sides > 1) decodeTrack(s1, img, t, 1);
  }
  return true;
}
// MFM encoder for writing an HFE file the Gotek can use (250 kbit/s, 5 x 1024-byte sectors, interleave 1-3-5-2-4)
struct Enc { std::vector<uint8_t> bits; int prev = 0; size_t n = 0;
  void put(int b) { if (bits.size() * 8 <= n) bits.push_back(0); if (b) bits[n >> 3] |= (uint8_t)(1 << (n & 7)); n++; }
  void byte(uint8_t v) { for (int k = 7; k >= 0; k--) { int d = (v >> k) & 1; put(!d && !prev); put(d); prev = d; } }
  void sync() { uint16_t w = 0x4489; for (int k = 15; k >= 0; k--) put((w >> k) & 1); prev = 1; }
};
inline std::vector<uint8_t> write(const std::vector<uint8_t>& img) {
  const int TRK = 80;
  std::vector<std::vector<uint8_t>> sides[2];
  for (int t = 0; t < TRK; t++) for (int h = 0; h < 2; h++) {
    Enc e;
    for (int i = 0; i < 80; i++) e.byte(0x4E);
    for (int i = 0; i < 12; i++) e.byte(0); e.sync(); e.sync(); e.sync(); e.byte(0xFC);   // index mark (C2 sync is not needed by readers)
    for (int i = 0; i < 50; i++) e.byte(0x4E);
    for (int si = 0; si < 5; si++) {
      int r = SLOT_TO_R[si];
      for (int i = 0; i < 12; i++) e.byte(0);
      uint8_t id[8] = {0xA1, 0xA1, 0xA1, 0xFE, (uint8_t)t, (uint8_t)h, (uint8_t)r, 3};
      e.sync(); e.sync(); e.sync(); for (int i = 3; i < 8; i++) e.byte(id[i]);
      uint16_t c = crc16(id, 8); e.byte(c >> 8); e.byte((uint8_t)c);
      for (int i = 0; i < 22; i++) e.byte(0x4E);
      for (int i = 0; i < 12; i++) e.byte(0);
      std::vector<uint8_t> db = {0xA1, 0xA1, 0xA1, 0xFB};
      const uint8_t* s = &img[((size_t)(t * 2 + h) * 5 + (r - 1)) * 1024];
      db.insert(db.end(), s, s + 1024);
      e.sync(); e.sync(); e.sync(); for (size_t i = 3; i < db.size(); i++) e.byte(db[i]);
      c = crc16(db.data(), db.size()); e.byte(c >> 8); e.byte((uint8_t)c);
      for (int i = 0; i < 40; i++) e.byte(0x4E);
    }
    while (e.n < 100000) e.byte(0x4E);   // 200 ms at 250 kbit/s (double rate MFM cells)
    sides[h].push_back(e.bits);
  }
  std::vector<uint8_t> out(512, 0xFF);
  std::memcpy(out.data(), "HXCPICFE", 8); out[8] = 0; out[9] = TRK; out[10] = 2; out[11] = 0;   // ISOIBM MFM
  out[12] = 250; out[13] = 0; out[14] = 0x2C; out[15] = 1; out[16] = 7; out[17] = 1; out[18] = 1; out[19] = 0;   // rpm 300, interface generic shugart, LUT at block 1
  out[20] = 0xFF; out[21] = 0xFF; out[22] = 0xFF; out[23] = 0xFF;
  std::vector<uint8_t> lut(512, 0);
  size_t block = 2;
  std::vector<uint8_t> data;
  for (int t = 0; t < TRK; t++) {
    size_t len = sides[0][t].size(); if (sides[1][t].size() > len) len = sides[1][t].size();
    size_t len2 = len * 2;
    lut[t * 4] = (uint8_t)block; lut[t * 4 + 1] = (uint8_t)(block >> 8); lut[t * 4 + 2] = (uint8_t)len2; lut[t * 4 + 3] = (uint8_t)(len2 >> 8);
    size_t blocks = (len2 + 511) / 512;
    std::vector<uint8_t> tb(blocks * 512, 0);
    for (size_t b = 0; b < blocks; b++) for (int k = 0; k < 256; k++) {
      size_t i = b * 256 + k;
      tb[b * 512 + k] = i < sides[0][t].size() ? sides[0][t][i] : 0x55;
      tb[b * 512 + 256 + k] = i < sides[1][t].size() ? sides[1][t][i] : 0x55;
    }
    data.insert(data.end(), tb.begin(), tb.end());
    block += blocks;
  }
  out.insert(out.end(), lut.begin(), lut.end());
  out.insert(out.end(), data.begin(), data.end());
  return out;
}
}  // namespace hfe

// any supported disk file -> the 819200-byte image the drive uses. Returns false if it isn't one.
inline bool loadDiskFile(const uint8_t* d, size_t n, std::vector<uint8_t>& img) {
  if (n >= 8 && std::memcmp(d, "HXCPICFE", 8) == 0) return hfe::read(d, n, img);
  if (n >= 400000 && n <= 900000) { img.assign(d, d + n); img.resize(819200, 0xE5); return true; }
  return false;
}

}  // namespace dss
