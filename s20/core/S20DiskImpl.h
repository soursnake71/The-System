// The S20 floppy drive: implementation (included at the bottom of S20Disk.h; everything inline, freestanding).
// The on-disk layouts are documented at the top of S20Disk.h.
//
// Robustness rule: every byte access goes through blocks < blocks_ (blocks_ * 1024 == len_ <= cap_), directory
// slots < dirMax_ (inside the header / S3000 directory blocks), and FAT chains are walked with step limits, so hostile
// images (cycles, out-of-range links, absurd sizes) can only produce "unreadable" answers, never out-of-bounds access.
#pragma once

namespace s20 {

namespace diskdetail {
constexpr uint32_t FAT_OFF = 0x600;
constexpr uint32_t FAT_FREE = 0x0000, FAT_SYS = 0x4000, FAT_END = 0xC000;
constexpr uint32_t ENT = 24;
constexpr uint32_t NONE = 0xFFFFFFFFu;
constexpr uint16_t S20_OSVER = 0x0100;
// label: name[12] +12 2 bytes +14 osver[2] +16 params[48]; S20 magic at params + 0x28, flags at params + 0x2C
constexpr uint32_t LBL_OSVER = 14, LBL_PARAM = 16, LBL_MAGIC = LBL_PARAM + 0x28, LBL_FLAGS = LBL_PARAM + 0x2C;
// S20 per-file header offsets
constexpr uint32_t H_KIND = 5, H_PART = 6, H_FLAGS = 7, H_NUM = 8, H_MASK = 10, H_POFF = 12, H_SEQOFF = 16,
                   H_SEQLEN = 20, H_BANKOFF = 24, H_BANKLEN = 88, H_PAYLOAD = 152;
constexpr uint8_t HF_CONT = 1, HF_SEQ = 2, HF_SLICES = 4;

inline uint32_t le16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
inline uint32_t le24(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16); }
inline uint32_t le32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline void put16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline void put24(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); }
inline void put32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

// Akai S1000/S3000 character set
inline char akaiChar(uint8_t c) {
  if (c <= 9) return (char)('0' + c);
  if (c == 10) return ' ';
  if (c >= 11 && c <= 36) return (char)('A' + c - 11);
  if (c == 37) return '#';
  if (c == 38) return '+';
  if (c == 39) return '-';
  return '.';                       // 40 = '.', anything else shown as '.' too (as akaiutil does)
}
inline uint8_t akaiCode(char a) {
  if (a >= '0' && a <= '9') return (uint8_t)(a - '0');
  if (a == ' ' || a == '_') return 10;
  if (a >= 'A' && a <= 'Z') return (uint8_t)(11 + a - 'A');
  if (a >= 'a' && a <= 'z') return (uint8_t)(11 + a - 'a');
  if (a == '#') return 37;
  if (a == '+') return 38;
  if (a == '-') return 39;
  return 40;
}
// S900: plain ASCII names (10 chars)
inline char s900Char(uint8_t c) {
  if (c == 0) return ' ';
  if (c >= 0x20 && c < 0x7f) return (char)c;
  return '.';
}
inline int putNum(char* s, int at, uint32_t v) {
  char t[10]; int n = 0;
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 10);
  while (n) s[at++] = t[--n];
  return at;
}
inline void trimName(char* s) {     // remove trailing blanks
  int n = slen(s);
  while (n > 0 && s[n - 1] == ' ') s[--n] = 0;
}
inline bool isFileType(uint8_t t) { return t == 'A' || t == 'S' || t == 'Q'; }
} // namespace diskdetail

struct Disk::Hdr {
  uint8_t kind, part, flags;
  uint16_t number, mask;
  uint32_t start, size, payload, partOffset, seqOffset, seqBytes;
  uint32_t bankOff[16], bankBytes[16];
};

struct Disk::SInfo {
  uint32_t slot, start, size, avail, hdr;
  uint8_t kind;                // FK_S900 / FK_S1000 / FK_S3000
  bool compressed;             // S900 compressed format
  uint32_t frames, rate, startPt, endPt, loopStart, loopLen;
  int8_t semis, cents;
};

// ---------------------------------------------------------------- drive

inline void Disk::attach(uint8_t* buffer, uint32_t capacity) {
  buf_ = buffer; cap_ = capacity; len_ = 0;
  present_ = false; protect_ = false; dirty_ = false; kind_ = DK_NONE;
  wOpen_ = false; contKind_ = 0; contNumber_ = 0; contOffset_ = 0;
  resetCursors();
}

inline void Disk::resetCursors() {
  rOpen_ = false;
  cc_[0].valid = cc_[1].valid = false;
  dec_.valid = false;
}

inline int Disk::insert(const uint8_t* image, uint32_t len, bool writeProtected) {
  if (!buf_ || !image) return -2;
  if (len != DD_BYTES && len != HD_BYTES) return -1;
  if (len > cap_) return -3;
  if (image != buf_) mcopy(buf_, image, len);
  len_ = len; present_ = true; protect_ = writeProtected; wOpen_ = false;
  identify();
  return 0;
}

inline void Disk::eject() {
  present_ = false; kind_ = DK_NONE; len_ = 0; wOpen_ = false;
  // contKind_ / contNumber_ / contOffset_ survive: a continued save goes on on the next disk
  resetCursors();
}

inline bool Disk::present() const { return present_; }
inline bool Disk::writeProtected() const { return present_ && protect_; }
inline bool Disk::hd() const { return present_ && len_ == HD_BYTES; }
inline DiskKind Disk::kind() const { return present_ ? kind_ : DK_NONE; }
inline const uint8_t* Disk::image(uint32_t* len) const {
  if (len) *len = present_ ? len_ : 0;
  return present_ ? buf_ : nullptr;
}
inline bool Disk::takeDirty() { bool d = dirty_; dirty_ = false; return d; }

// ---------------------------------------------------------------- low level

inline uint32_t Disk::fat(uint32_t b) const {
  if (b >= blocks_) return diskdetail::NONE;
  return diskdetail::le16(buf_ + diskdetail::FAT_OFF + 2 * b);
}
inline void Disk::setFat(uint32_t b, uint32_t v) {
  if (b < blocks_) diskdetail::put16(buf_ + diskdetail::FAT_OFF + 2 * b, v);
}
inline uint8_t* Disk::ent(uint32_t i) const { return buf_ + dirOff_ + diskdetail::ENT * i; }
inline uint32_t Disk::entSize(uint32_t i) const { return diskdetail::le24(ent(i) + 17); }
inline uint32_t Disk::entStart(uint32_t i) const { return diskdetail::le16(ent(i) + 20); }
inline bool Disk::dataBlock(uint32_t b) const { return b >= sys_ && b < blocks_; }
inline uint32_t Disk::nextBlock(uint32_t b) const {
  uint32_t v = fat(b);
  return dataBlock(v) ? v : diskdetail::NONE;
}
inline uint32_t Disk::chainLen(uint32_t start, uint32_t maxBlocks) const {
  if (maxBlocks > blocks_) maxBlocks = blocks_;
  uint32_t n = 0, b = start;
  while (n < maxBlocks && dataBlock(b)) { ++n; b = nextBlock(b); }
  return n;
}
// block holding block-index idx of the chain from start (cached per channel: sequential access is O(1))
inline int32_t Disk::chainBlock(int which, uint32_t start, uint32_t idx) const {
  if (idx >= blocks_ || !dataBlock(start)) return -1;
  ChainCache& c = cc_[which & 1];
  uint32_t i = 0, b = start;
  if (c.valid && c.start == start && c.idx <= idx) { i = c.idx; b = c.blk; }
  while (i < idx) {
    b = nextBlock(b);
    if (b == diskdetail::NONE) { c.valid = false; return -1; }
    ++i;
  }
  c.valid = true; c.start = start; c.idx = idx; c.blk = b;
  return (int32_t)b;
}
inline int Disk::fileByte(int which, uint32_t start, uint32_t off, uint32_t size) const {
  if (off >= size) return -1;
  int32_t b = chainBlock(which, start, off >> 10);
  if (b < 0) return -1;
  return buf_[(uint32_t)b * BLOCK + (off & (BLOCK - 1))];
}

inline uint32_t Disk::freeBlocks() const {
  uint32_t n = 0;
  for (uint32_t b = sys_; b < blocks_; ++b) if (fat(b) == diskdetail::FAT_FREE) ++n;
  return n;
}
inline int Disk::freeSlot() const {
  for (uint32_t i = 0; i < dirMax_; ++i) if (ent(i)[16] == 0) return (int)i;
  return -1;
}
inline uint32_t Disk::allocBlock() {
  for (uint32_t b = sys_; b < blocks_; ++b)
    if (fat(b) == diskdetail::FAT_FREE) { setFat(b, diskdetail::FAT_END); return b; }
  return diskdetail::NONE;
}
inline void Disk::freeChain(uint32_t start) {
  uint32_t b = start;
  for (uint32_t steps = 0; steps < blocks_ && dataBlock(b); ++steps) {
    uint32_t nb = fat(b);
    setFat(b, diskdetail::FAT_FREE);
    b = nb;
  }
}
inline void Disk::clearEntry(uint32_t slot) {
  uint8_t* e = ent(slot);
  for (int i = 0; i < 12; ++i) e[i] = s900_ ? 0 : diskdetail::akaiCode('V');
  for (int i = 12; i < 16; ++i) e[i] = s900_ ? 0 : 0x20;
  e[16] = 0;
  diskdetail::put24(e + 17, 0);
  diskdetail::put16(e + 20, 0);
}

inline void Disk::entName(uint32_t slot, char* out) const {
  const uint8_t* e = ent(slot);
  if (s900_) { for (int i = 0; i < 10; ++i) out[i] = diskdetail::s900Char(e[i]); out[10] = 0; }
  else { for (int i = 0; i < 12; ++i) out[i] = diskdetail::akaiChar(e[i]); out[12] = 0; }
  diskdetail::trimName(out);
}

// ---------------------------------------------------------------- identification

inline void Disk::identify() {
  using namespace diskdetail;
  resetCursors();
  blocks_ = len_ / BLOCK;
  const uint32_t hdrB = (len_ == HD_BYTES) ? 5 : 4;
  labelOff_ = FAT_OFF + 2 * blocks_;
  sys_ = hdrB; dirOff_ = 0; dirMax_ = 64; s900_ = false;
  kind_ = DK_BLANK;

  uint32_t n = 0;
  while (n < hdrB + 12 && fat(n) == FAT_SYS) ++n;
  if (n >= hdrB) {                                   // S1000 family (S1000 / S3000 / S20)
    if (buf_[16] == 0xFF) {                          // S3000 floppy flag in header entry 0
      if (n != hdrB + 12) { sys_ = hdrB; return; }
      sys_ = n; dirOff_ = hdrB * BLOCK; dirMax_ = 510;
      kind_ = DK_S3000;
      return;
    }
    if (n != hdrB && n != hdrB + 12) return;
    sys_ = n;
    const uint8_t* m = buf_ + labelOff_ + LBL_MAGIC;
    if (n == hdrB && m[0] == 'S' && m[1] == '2' && m[2] == '0' && m[3] == 1) { kind_ = DK_S20; return; }
    kind_ = DK_S1000;
    for (uint32_t i = 0; i < dirMax_; ++i) {
      uint8_t t = ent(i)[16];
      if (t >= 0x80 && t != 0xFF) { kind_ = DK_S3000; break; }   // S3000 file types ('x' | 0x80)
    }
    return;
  }
  if (n != 0) return;
  // S900 / S950: system blocks marked 0 ("free"), no volume label (OS version 0), ASCII names, types 'A'..'Z'
  for (uint32_t b = 0; b < hdrB; ++b) if (fat(b) != FAT_FREE) return;
  if (le16(buf_ + labelOff_ + LBL_OSVER) != 0) return;
  uint32_t valid = 0, bad = 0;
  for (uint32_t i = 0; i < 64; ++i) {
    const uint8_t* e = ent(i);
    uint8_t t = e[16];
    if (t == 0) continue;
    bool ok = t >= 'A' && t <= 'Z';
    uint32_t st = le16(e + 20);
    if (st < hdrB || st >= blocks_) ok = false;
    for (int k = 0; k < 10 && ok; ++k) if (e[k] != 0 && (e[k] < 0x20 || e[k] >= 0x7f)) ok = false;
    if (ok) ++valid; else ++bad;
  }
  if (valid > 0 && bad == 0) { kind_ = DK_S900; s900_ = true; }
}

// ---------------------------------------------------------------- S20 file headers

inline bool Disk::readHdr(uint32_t slot, Hdr& h) const {
  using namespace diskdetail;
  if (kind_ != DK_S20 || slot >= dirMax_) return false;
  const uint8_t* e = ent(slot);
  uint8_t t = e[16];
  if (!isFileType(t)) return false;
  uint32_t start = le16(e + 20), size = le24(e + 17);
  if (!dataBlock(start) || size < FILE_HDR) return false;
  uint32_t need = (size + BLOCK - 1) / BLOCK;
  if (chainLen(start, need) < need) return false;              // truncated / broken chain
  const uint8_t* p = buf_ + start * BLOCK;
  if (p[0] != 'S' || p[1] != '2' || p[2] != '0' || p[3] != 'F' || p[4] != 1 || p[H_KIND] != t || p[H_PART] == 0)
    return false;
  h.kind = t; h.part = p[H_PART]; h.flags = p[H_FLAGS];
  h.number = (uint16_t)le16(p + H_NUM); h.mask = (uint16_t)le16(p + H_MASK);
  h.start = start; h.size = size; h.payload = size - FILE_HDR;
  h.partOffset = le32(p + H_POFF); h.seqOffset = le32(p + H_SEQOFF); h.seqBytes = le32(p + H_SEQLEN);
  for (int b = 0; b < 16; ++b) { h.bankOff[b] = le32(p + H_BANKOFF + 4 * b); h.bankBytes[b] = le32(p + H_BANKLEN + 4 * b); }
  return true;
}

inline bool Disk::s20NumberUsed(uint8_t type, uint16_t num) const {
  Hdr h;
  for (uint32_t i = 0; i < dirMax_; ++i) if (readHdr(i, h) && h.kind == type && h.number == num) return true;
  return false;
}
inline uint16_t Disk::s20NextNumber(uint8_t type) const {
  Hdr h; uint32_t mxn = 0;
  for (uint32_t i = 0; i < dirMax_; ++i) if (readHdr(i, h) && h.kind == type && h.number > mxn) mxn = h.number;
  if (mxn < 999) return (uint16_t)(mxn + 1);
  for (uint16_t k = 1; k <= 999; ++k) if (!s20NumberUsed(type, k)) return k;
  return 999;
}
inline bool Disk::continuedDisk() const {
  if (!present_ || kind_ != DK_S20) return false;
  Hdr h;
  for (uint32_t i = 0; i < dirMax_; ++i) if (readHdr(i, h) && h.part > 1) return true;
  return false;
}
inline void Disk::updateContinuedFlag() {
  if (kind_ != DK_S20) return;
  uint8_t* f = buf_ + labelOff_ + diskdetail::LBL_FLAGS;
  *f = (uint8_t)((*f & ~1u) | (continuedDisk() ? 1u : 0u));
}

// ---------------------------------------------------------------- S-series sample files

inline int Disk::sampleKind(uint32_t slot) const {
  if (slot >= dirMax_ || kind_ == DK_BLANK || kind_ == DK_NONE) return 0;
  uint8_t t = ent(slot)[16];
  if (s900_) return t == 'S' ? FK_S900 : 0;
  if (t == 's') return FK_S1000;
  if (t == 's' + 0x80) return FK_S3000;
  return 0;
}

inline bool Disk::sampleFacts(uint32_t slot, SInfo& s) const {
  using namespace diskdetail;
  int k = sampleKind(slot);
  if (!k) return false;
  const uint8_t* e = ent(slot);
  s.slot = slot; s.kind = (uint8_t)k;
  s.start = le16(e + 20); s.size = le24(e + 17);
  if (!dataBlock(s.start)) return false;
  uint32_t need = (s.size + BLOCK - 1) / BLOCK;
  uint64_t have = (uint64_t)chainLen(s.start, need) * BLOCK;
  s.avail = have < s.size ? (uint32_t)have : s.size;
  uint8_t h[192];
  for (uint32_t i = 0; i < 192; ++i) { int v = i < s.avail ? (int)buf_[s.start * BLOCK + i] : 0; h[i] = (uint8_t)v; }
  // (the first 192 bytes are in the first block: 192 < 1024)
  s.semis = 0; s.cents = 0; s.loopStart = 0; s.loopLen = 0; s.compressed = false;
  uint32_t slen, startPt, endPt;
  if (k == FK_S900) {
    s.hdr = 60;
    if (s.avail < 60) return false;
    slen = le32(h + 0x10); s.rate = le16(h + 0x14);
    s.compressed = le16(e + 22) != 0;
    uint64_t data = s.avail - 60;
    if (!s.compressed) { if ((uint64_t)3 * (((uint64_t)slen + 1) / 2) > data) return false; }
    else if ((uint64_t)slen > data * 20 + 10) return false;   // >= 4 bits per 10 samples
    endPt = le32(h + 0x1C); startPt = le32(h + 0x20);
    uint32_t llen = le32(h + 0x24); uint8_t mode = h[0x1A];
    s.frames = slen;
    uint32_t end = endPt > slen ? slen : endPt;
    if ((mode == 'L' || mode == 'A') && llen > 0 && llen <= end) { s.loopStart = end - llen; s.loopLen = llen; }
  } else {
    uint32_t base = (k == FK_S3000) ? 192 : 150, other = (k == FK_S3000) ? 150 : 192;
    slen = le32(h + 26);
    uint64_t bytes = (uint64_t)slen * 2;
    s.hdr = base;
    if ((uint64_t)s.size != base + bytes && (uint64_t)s.size == other + bytes) s.hdr = other;   // trust the size
    if (s.hdr + bytes > s.avail) return false;
    s.rate = le16(h + 138);
    startPt = le32(h + 30); endPt = le32(h + 34);
    uint8_t lnum = h[16], lfirst = h[17], pmode = h[19];
    uint32_t li = lfirst < 8 ? lfirst : 0;
    uint32_t at = le32(h + 38 + li * 12), llen = le32(h + 38 + li * 12 + 6);
    s.cents = (int8_t)h[20]; s.semis = (int8_t)h[21];
    s.frames = slen;
    if (lnum > 0 && (pmode == 0 || pmode == 1) && llen > 0 && llen <= at && at <= slen) {
      s.loopStart = at - llen; s.loopLen = llen;
    }
  }
  if (s.rate == 0 || s.frames == 0) return false;
  s.endPt = endPt > s.frames ? s.frames : endPt;
  s.startPt = startPt;
  if (s.endPt <= s.startPt) { s.startPt = 0; s.endPt = s.frames; }
  return true;
}

inline bool Disk::akaiResolve(const DiskEntry& e, SInfo& l, SInfo& r) const {
  if (!present_ || (e.kind != FK_S900 && e.kind != FK_S1000 && e.kind != FK_S3000)) return false;
  if (e.dirIndex < 0 || (uint32_t)e.dirIndex >= dirMax_) return false;
  if (sampleKind((uint32_t)e.dirIndex) != e.kind || !sampleFacts((uint32_t)e.dirIndex, l)) return false;
  if (e.stereo) {
    if (e.dirIndexR < 0 || (uint32_t)e.dirIndexR >= dirMax_ || e.dirIndexR == e.dirIndex) return false;
    if (sampleKind((uint32_t)e.dirIndexR) != e.kind || !sampleFacts((uint32_t)e.dirIndexR, r)) return false;
    if (r.frames != l.frames) return false;
  }
  return true;
}

inline bool Disk::akaiInfo(const DiskEntry& e, AkaiSample& out) const {
  SInfo l, r;
  if (!akaiResolve(e, l, r)) return false;
  out.frames = l.frames; out.rate = l.rate; out.stereo = e.stereo ? 1 : 0;
  out.start = l.startPt; out.end = l.endPt;
  out.loopStart = l.loopStart; out.loopLen = l.loopLen;
  out.pitchSemis = l.semis; out.pitchCents = l.cents;
  return true;
}

// one S900 compressed sample (decoder state in dec_)
inline int16_t Disk::s900Next(const SInfo& s) const {
  S900Dec& d = dec_;
  auto bits = [&](uint32_t pos, uint32_t n) -> uint32_t {
    uint32_t v = 0;
    for (uint32_t i = 0; i < n; ++i, ++pos) {
      int byte = fileByte(0, s.start, 60 + (pos >> 3), s.avail);
      v = (v << 1) | (byte < 0 ? 0u : (uint32_t)((byte >> (7 - (pos & 7))) & 1));
    }
    return v;
  };
  for (;;) {
    if (d.mode == 1) {
      if (d.rem > 0) { --d.rem; d.val = (uint16_t)(d.val + d.inc); break; }
      d.mode = 0;
    } else if (d.mode == 2) {
      uint32_t sign = bits(d.gbase + d.gi, 1), m = bits(d.gbase + 10 + d.gi * d.n, d.n);
      d.inc = (uint16_t)(sign ? d.inc - m : d.inc + m);
      d.val = (uint16_t)(d.val + d.inc);
      if (++d.gi == 10) { d.bitpos = d.gbase + 10 * (1 + d.n); d.mode = 0; }
      break;
    } else if (d.mode == 3) {
      return 0;
    }
    // need a code
    if (d.bitsTotal - d.bitpos < 4) { d.mode = 3; continue; }
    uint32_t code = bits(d.bitpos, 4); d.bitpos += 4;
    if (code < 4) { d.mode = 1; d.rem = code ? code : 10; }
    else {
      d.n = 16 - code;
      if (d.bitsTotal - d.bitpos < 10 * (1 + d.n)) { d.mode = 3; continue; }
      d.mode = 2; d.gbase = d.bitpos; d.gi = 0;
    }
  }
  return (int16_t)(uint16_t)(d.val << 4);
}

inline uint32_t Disk::akaiRead(const DiskEntry& e, uint32_t from, int16_t* dst, uint32_t n) const {
  SInfo l, r;
  if (!dst || !akaiResolve(e, l, r) || from >= l.frames) return 0;
  uint32_t count = l.frames - from < n ? l.frames - from : n;
  if (l.kind == FK_S900) {
    if (l.compressed) {
      if (!dec_.valid || dec_.slot != (int)l.slot || dec_.pos > from) {
        dec_.valid = true; dec_.slot = (int)l.slot; dec_.pos = 0;
        dec_.bitpos = 0; dec_.bitsTotal = (l.avail - 60) * 8; dec_.gbase = 0; dec_.n = 0; dec_.rem = 0; dec_.gi = 0;
        dec_.val = 0; dec_.inc = 0; dec_.mode = 0;
      }
      while (dec_.pos < from) { s900Next(l); ++dec_.pos; }
      for (uint32_t i = 0; i < count; ++i) { dst[i] = s900Next(l); ++dec_.pos; }
    } else {
      uint32_t half = (l.frames + 1) / 2;   // samples per part
      for (uint32_t i = 0; i < count; ++i) {
        uint32_t k = from + i; int hi, lo;
        if (k < half) {
          hi = fileByte(0, l.start, 60 + 2 * k + 1, l.avail);
          lo = fileByte(0, l.start, 60 + 2 * k, l.avail); lo = lo < 0 ? 0 : (lo & 0xF0);
        } else {
          uint32_t j = k - half;
          hi = fileByte(0, l.start, 60 + 2 * half + j, l.avail);
          lo = fileByte(0, l.start, 60 + 2 * j, l.avail); lo = lo < 0 ? 0 : ((lo & 0x0F) << 4);
        }
        if (hi < 0) hi = 0;
        dst[i] = (int16_t)(uint16_t)((hi << 8) | lo);
      }
    }
    return count;
  }
  const uint32_t ch = e.stereo ? 2 : 1;
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t off = l.hdr + 2 * (from + i);
    int a = fileByte(0, l.start, off, l.avail), b = fileByte(0, l.start, off + 1, l.avail);
    dst[i * ch] = (int16_t)(uint16_t)((a < 0 ? 0 : a) | ((b < 0 ? 0 : b) << 8));
    if (ch == 2) {
      uint32_t offr = r.hdr + 2 * (from + i);
      a = fileByte(1, r.start, offr, r.avail); b = fileByte(1, r.start, offr + 1, r.avail);
      dst[i * 2 + 1] = (int16_t)(uint16_t)((a < 0 ? 0 : a) | ((b < 0 ? 0 : b) << 8));
    }
  }
  return count;
}

// ---------------------------------------------------------------- directory listing

inline int Disk::list(DiskEntry* out, int max) const {
  using namespace diskdetail;
  if (!present_ || kind_ == DK_BLANK || kind_ == DK_NONE) return 0;
  int n = 0;
  auto emit = [&](const DiskEntry& d) { if (!out) { ++n; return; } if (n < max) out[n++] = d; };
  auto blank = [](FileKind k) { DiskEntry d; mset(&d, 0, sizeof d); d.kind = k; d.dirIndexR = -1; d.part = 1; return d; };

  if (kind_ == DK_S20) {
    uint16_t num[64]; uint8_t typ[64];
    Hdr h;
    for (uint32_t i = 0; i < 64; ++i) {
      typ[i] = 0; num[i] = 0;
      if (i < dirMax_ && readHdr(i, h)) { typ[i] = h.kind; num[i] = h.number; }
    }
    const uint8_t order[3] = {'A', 'S', 'Q'};
    for (int o = 0; o < 3; ++o) {
      int lastNum = -1, lastSlot = -1;
      for (;;) {
        int best = -1;
        for (int i = 0; i < 64; ++i) {
          if (typ[i] != order[o]) continue;
          if (num[i] < lastNum || (num[i] == lastNum && i <= lastSlot)) continue;
          if (best < 0 || num[i] < num[best]) best = i;
        }
        if (best < 0) break;
        lastNum = num[best]; lastSlot = best;
        if (!readHdr((uint32_t)best, h)) continue;
        DiskEntry d = blank(o == 0 ? FK_ALL : o == 1 ? FK_SAMPLE : FK_SEQ);
        d.number = h.number; d.dirIndex = (int16_t)best; d.part = h.part;
        d.continues = (h.flags & HF_CONT) ? 1 : 0; d.bytes = h.payload;
        entName((uint32_t)best, d.name);
        emit(d);
        if (o == 0) {
          // banks / sequence inside the ALL: from the machine's ALL payload header (part 1 only):
          // payload +0 'S','2','0','A', +4 u16 version, +6 u16 bank mask, +12 u32 sequence bytes (0 = none).
          // Otherwise (no such header) from a beginWriteAll() slice table, slices wholly in this part.
          const uint8_t* q = buf_ + h.start * BLOCK + FILE_HDR;          // first block: 160 + 16 < 1024
          if (h.partOffset == 0 && h.payload >= 16 && q[0] == 'S' && q[1] == '2' && q[2] == '0' && q[3] == 'A') {
            uint32_t mask = le16(q + 6), seq = le32(q + 12);
            for (int b = 0; b < 16; ++b) {
              if (!(mask & (1u << b))) continue;
              DiskEntry v = d; v.kind = FK_ALL_BANK; v.bank = (uint8_t)(b + 1);
              emit(v);
            }
            if (seq) { DiskEntry v = d; v.kind = FK_ALL_SEQ; emit(v); }
          } else if (h.flags & HF_SLICES) {
            const uint64_t p0 = h.partOffset, p1 = p0 + h.payload;
            for (int b = 0; b < 16; ++b) {
              if (!(h.mask & (1u << b)) || h.bankBytes[b] == 0) continue;
              uint64_t s0 = h.bankOff[b], s1 = s0 + h.bankBytes[b];
              if (s0 < p0 || s1 > p1) continue;
              DiskEntry v = d; v.kind = FK_ALL_BANK; v.bank = (uint8_t)(b + 1);
              emit(v);
            }
            if ((h.flags & HF_SEQ) && h.seqBytes) {
              uint64_t s0 = h.seqOffset, s1 = s0 + h.seqBytes;
              if (s0 >= p0 && s1 <= p1) { DiskEntry v = d; v.kind = FK_ALL_SEQ; emit(v); }
            }
          }
        }
      }
    }
  }

  // S-series samples, directory order, numbered per kind; -L/-R pairs (same kind, same length) become one entry
  uint16_t counter[3] = {0, 0, 0};
  for (uint32_t i = 0; i < dirMax_; ++i) {
    int k = sampleKind(i);
    if (!k) continue;
    SInfo s;
    if (!sampleFacts(i, s)) continue;
    DiskEntry d = blank((FileKind)k);
    d.dirIndex = (int16_t)i; d.bytes = s.size;
    entName(i, d.name);
    if (k != FK_S900) {
      int nl = slen(d.name);
      bool isL = nl >= 2 && d.name[nl - 2] == '-' && d.name[nl - 1] == 'L';
      bool isR = nl >= 2 && d.name[nl - 2] == '-' && d.name[nl - 1] == 'R';
      if (isL || isR) {
        char base[13]; mcopy(base, d.name, 13); base[nl - 2] = 0; trimName(base);
        int partner = -1;
        for (uint32_t j = 0; j < dirMax_ && partner < 0; ++j) {
          if (j == i || sampleKind(j) != k) continue;
          char nm[13]; entName(j, nm);
          int nj = slen(nm);
          if (nj < 2 || nm[nj - 2] != '-' || nm[nj - 1] != (isL ? 'R' : 'L')) continue;
          nm[nj - 2] = 0; trimName(nm);
          if (mcmp(nm, base, (size_t)slen(base) + 1) != 0) continue;
          SInfo t;
          if (sampleFacts(j, t) && t.frames == s.frames) partner = (int)j;
        }
        if (partner >= 0) {
          if (isR) continue;                       // listed with its left half
          d.stereo = 1; d.dirIndexR = (int16_t)partner;
          mcopy(d.name, base, 13);
        }
      }
    }
    d.number = ++counter[k - FK_S900];
    emit(d);
  }
  return n;
}

inline bool Disk::hasFiles() const {
  if (!present_ || kind_ == DK_BLANK || kind_ == DK_NONE) return false;
  for (uint32_t i = 0; i < dirMax_; ++i) if (ent(i)[16] != 0) return true;
  return false;
}

inline uint32_t Disk::freeBytes() const {
  if (!present_ || kind_ != DK_S20) return 0;
  if (wOpen_) return (BLOCK - wInBlock_) + freeBlocks() * BLOCK;
  if (freeSlot() < 0) return 0;
  uint32_t fb = freeBlocks();
  return fb ? fb * BLOCK - FILE_HDR : 0;
}

// ---------------------------------------------------------------- format / clear

inline void Disk::writeEmptyVolume() {
  using namespace diskdetail;
  const uint32_t hdrB = (len_ == HD_BYTES) ? 5 : 4;
  blocks_ = len_ / BLOCK; sys_ = hdrB; dirOff_ = 0; dirMax_ = 64; s900_ = false;
  labelOff_ = FAT_OFF + 2 * blocks_;
  mset(buf_, 0, hdrB * BLOCK);
  for (uint32_t i = 0; i < 64; ++i) { clearEntry(i); put16(ent(i) + 22, S20_OSVER); }
  for (uint32_t b = 0; b < hdrB; ++b) setFat(b, FAT_SYS);
  uint8_t* L = buf_ + labelOff_;
  const char* nm = "S20";
  for (int i = 0; i < 12; ++i) L[i] = akaiCode(i < 3 ? nm[i] : ' ');
  put16(L + LBL_OSVER, S20_OSVER);
  L[LBL_PARAM + 1] = 1; L[LBL_PARAM + 2] = 1;             // S1000 default volume parameters
  L[LBL_MAGIC] = 'S'; L[LBL_MAGIC + 1] = '2'; L[LBL_MAGIC + 2] = '0'; L[LBL_MAGIC + 3] = 1;
  L[LBL_FLAGS] = 0;
}

inline bool Disk::format(bool hdFmt) {
  if (!present_ || protect_ || !buf_) return false;
  if (hdFmt != (len_ == HD_BYTES)) return false;
  wOpen_ = false;
  mset(buf_, 0, len_);
  writeEmptyVolume();
  identify();
  dirty_ = true;
  return true;
}

inline bool Disk::clearAll() {
  if (!present_ || protect_ || kind_ != DK_S20) return false;
  wOpen_ = false;
  writeEmptyVolume();
  identify();
  dirty_ = true;
  return true;
}

// ---------------------------------------------------------------- writing S20 files

inline bool Disk::beginWriteImpl(FileKind k, uint8_t part, uint16_t bankMask, bool hasSeq, const uint32_t* bankOffsets,
                                 const uint32_t* bankBytes, uint32_t seqOffset, uint32_t seqBytes) {
  using namespace diskdetail;
  if (wOpen_) { freeChain(wFirst_); wOpen_ = false; resetCursors(); }   // abandon an unfinished write
  if (!present_ || protect_ || kind_ != DK_S20 || part == 0) return false;
  uint8_t type = k == FK_ALL ? 'A' : k == FK_SAMPLE ? 'S' : k == FK_SEQ ? 'Q' : 0;
  if (!type) return false;
  int slot = freeSlot();
  if (slot < 0) return false;
  uint32_t blk = allocBlock();
  if (blk == NONE) return false;
  resetCursors();
  const bool cont = part > 1 && contKind_ == type && contNumber_ != 0;
  uint16_t number = (cont && !s20NumberUsed(type, contNumber_)) ? contNumber_ : s20NextNumber(type);
  wPartOffset_ = cont ? contOffset_ : 0;
  uint8_t* p = buf_ + blk * BLOCK;
  mset(p, 0, FILE_HDR);
  p[0] = 'S'; p[1] = '2'; p[2] = '0'; p[3] = 'F'; p[4] = 1;
  p[H_KIND] = type; p[H_PART] = part;
  uint8_t flags = 0;
  put16(p + H_NUM, number);
  put32(p + H_POFF, wPartOffset_);
  if (bankOffsets && bankBytes) {
    flags |= HF_SLICES;
    put16(p + H_MASK, bankMask);
    for (int b = 0; b < 16; ++b) {
      bool on = (bankMask >> b) & 1;
      put32(p + H_BANKOFF + 4 * b, on ? bankOffsets[b] : 0);
      put32(p + H_BANKLEN + 4 * b, on ? bankBytes[b] : 0);
    }
    if (hasSeq) { flags |= HF_SEQ; put32(p + H_SEQOFF, seqOffset); put32(p + H_SEQLEN, seqBytes); }
  }
  p[H_FLAGS] = flags;
  wOpen_ = true; wKind_ = type; wPart_ = part; wSlot_ = slot; wNumber_ = number;
  wFirst_ = blk; wBlock_ = blk; wInBlock_ = FILE_HDR; wBytes_ = 0;
  return true;
}

inline bool Disk::beginWrite(FileKind k, uint8_t part) {
  return beginWriteImpl(k, part, 0, false, nullptr, nullptr, 0, 0);
}

inline bool Disk::beginWriteAll(uint8_t part, uint16_t bankMask, bool hasSeq, const uint32_t bankOffsets[16],
                                const uint32_t bankBytes[16], uint32_t seqOffset, uint32_t seqBytes) {
  return beginWriteImpl(FK_ALL, part, bankMask, hasSeq, bankOffsets, bankBytes, seqOffset, seqBytes);
}

inline uint32_t Disk::write(const uint8_t* data, uint32_t n) {
  if (!wOpen_ || !present_ || !data) return 0;
  uint32_t done = 0;
  while (done < n) {
    if (wInBlock_ == BLOCK) {
      if (wBytes_ + FILE_HDR + BLOCK > 0xFFFFFFu) break;      // 24-bit directory size
      uint32_t nb = allocBlock();
      if (nb == diskdetail::NONE) break;                      // disk full
      setFat(wBlock_, nb);
      wBlock_ = nb; wInBlock_ = 0;
    }
    uint32_t c = BLOCK - wInBlock_;
    if (c > n - done) c = n - done;
    mcopy(buf_ + wBlock_ * BLOCK + wInBlock_, data + done, c);
    wInBlock_ += c; wBytes_ += c; done += c;
  }
  return done;
}

inline int Disk::endWrite(bool continues) {
  using namespace diskdetail;
  if (!wOpen_ || !present_) { wOpen_ = false; return -1; }
  uint8_t* p = buf_ + wFirst_ * BLOCK;
  if (continues) p[H_FLAGS] |= HF_CONT;
  put32(p + H_PAYLOAD, wBytes_);
  // directory entry
  uint8_t* e = ent((uint32_t)wSlot_);
  char nm[16]; int at = 0;
  const char* base = wKind_ == 'A' ? "ALL " : wKind_ == 'S' ? "SAMPLE " : "SEQ ";
  for (int i = 0; base[i]; ++i) nm[at++] = base[i];
  at = putNum(nm, at, wNumber_);
  if (wPart_ > 1 && at < 11) { nm[at++] = '#'; at = putNum(nm, at, wPart_); }
  for (int i = 0; i < 12; ++i) e[i] = akaiCode(i < at ? nm[i] : ' ');
  for (int i = 12; i < 16; ++i) e[i] = 0x20;
  e[16] = wKind_;
  put24(e + 17, wBytes_ + FILE_HDR);
  put16(e + 20, wFirst_);
  put16(e + 22, S20_OSVER);
  wOpen_ = false;
  // continuation memory for the next part (on the next disk)
  if (continues) { contKind_ = wKind_; contNumber_ = wNumber_; contOffset_ = wPartOffset_ + wBytes_; }
  else { contKind_ = 0; contNumber_ = 0; contOffset_ = 0; }
  updateContinuedFlag();
  resetCursors();
  dirty_ = true;
  return wNumber_;
}

// ---------------------------------------------------------------- reading S20 files

inline bool Disk::beginRead(const DiskEntry& e) {
  rOpen_ = false;
  if (!present_ || kind_ != DK_S20 || e.dirIndex < 0) return false;
  uint8_t type = (e.kind == FK_ALL || e.kind == FK_ALL_BANK || e.kind == FK_ALL_SEQ) ? 'A'
               : e.kind == FK_SAMPLE ? 'S' : e.kind == FK_SEQ ? 'Q' : 0;
  if (!type) return false;
  Hdr h;
  if (!readHdr((uint32_t)e.dirIndex, h) || h.kind != type) return false;
  uint64_t from = FILE_HDR, to = (uint64_t)FILE_HDR + h.payload;
  // FK_ALL_BANK / FK_ALL_SEQ open the containing ALL file at payload byte 0: the machine picks the slice out.
  rStart_ = h.start; rPos_ = (uint32_t)from; rEnd_ = (uint32_t)to;
  rIdx_ = 0; rBlk_ = h.start;
  uint32_t want = rPos_ / BLOCK;
  while (rIdx_ < want) {
    rBlk_ = nextBlock(rBlk_);
    if (rBlk_ == diskdetail::NONE) return false;
    ++rIdx_;
  }
  rOpen_ = true;
  return true;
}

inline uint32_t Disk::read(uint8_t* dst, uint32_t n) {
  if (!rOpen_ || !present_ || !dst) return 0;
  uint32_t done = 0;
  while (done < n && rPos_ < rEnd_) {
    uint32_t idx = rPos_ / BLOCK;
    while (rIdx_ < idx) {
      rBlk_ = nextBlock(rBlk_);
      if (rBlk_ == diskdetail::NONE) { rOpen_ = false; return done; }
      ++rIdx_;
    }
    uint32_t off = rPos_ % BLOCK, c = BLOCK - off;
    if (c > rEnd_ - rPos_) c = rEnd_ - rPos_;
    if (c > n - done) c = n - done;
    mcopy(dst + done, buf_ + rBlk_ * BLOCK + off, c);
    done += c; rPos_ += c;
  }
  return done;
}

inline bool Disk::remove(const DiskEntry& e) {
  if (!present_ || protect_ || kind_ != DK_S20 || e.dirIndex < 0 || (uint32_t)e.dirIndex >= dirMax_) return false;
  if (wOpen_) return false;
  uint32_t slot = (uint32_t)e.dirIndex;
  if (e.kind == FK_ALL || e.kind == FK_SAMPLE || e.kind == FK_SEQ) {
    Hdr h;
    uint8_t type = e.kind == FK_ALL ? 'A' : e.kind == FK_SAMPLE ? 'S' : 'Q';
    if (!readHdr(slot, h) || h.kind != type) return false;
    freeChain(h.start); clearEntry(slot);
  } else if (e.kind == FK_S1000 || e.kind == FK_S3000) {
    if (sampleKind(slot) != e.kind) return false;
    if (e.stereo) {
      if (e.dirIndexR < 0 || (uint32_t)e.dirIndexR >= dirMax_ || sampleKind((uint32_t)e.dirIndexR) != e.kind) return false;
      freeChain(entStart((uint32_t)e.dirIndexR)); clearEntry((uint32_t)e.dirIndexR);
    }
    freeChain(entStart(slot)); clearEntry(slot);
  } else {
    return false;                      // FK_ALL_BANK / FK_ALL_SEQ can't be deleted alone (Err)
  }
  updateContinuedFlag();
  resetCursors();
  dirty_ = true;
  return true;
}

} // namespace s20
