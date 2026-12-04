// Native test of the S20 floppy drive (S20Disk.h / S20DiskImpl.h).
//   python3 s20/tools/make-akai-img.py make DIR      (S900 / S1000 / S3000 test images, written independently)
//   g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Is20/core s20/core/disktest.cpp -o disktest
//   ./disktest DIR          (also writes DIR/s20dd.img, DIR/s20cont1.img, DIR/s20cont2.img for
//                            `make-akai-img.py check`)
// or simply: sh s20/tools/run-disktest.sh
#include "S20Disk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <string>

using namespace s20;

static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// must match pcm() in s20/tools/make-akai-img.py
static int pcm(int seed, uint32_t k) {
  if (((k >> 8) & 1) == 0) return ((int)(k & 255) * 64 - 8192) * (1 + seed % 3);
  uint32_t x = k * 2654435761u + (uint32_t)seed * 97u;
  x ^= x >> 16; x *= 0x45D9F3Bu; x ^= x >> 16;
  return (int)(x & 0xFFFF) - 32768;
}
static int16_t s900v(int seed, uint32_t k) { return (int16_t)(pcm(seed, k) & ~15); }

static std::vector<uint8_t> loadFile(const std::string& p) {
  std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb");
  if (!f) { printf("cannot open %s\n", p.c_str()); return v; }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  v.resize((size_t)n); if (fread(v.data(), 1, (size_t)n, f) != (size_t)n) v.clear(); fclose(f);
  return v;
}
static void saveFile(const std::string& p, const uint8_t* d, uint32_t n) {
  FILE* f = fopen(p.c_str(), "wb"); if (!f) return; fwrite(d, 1, n, f); fclose(f);
}

struct Rig {
  std::vector<uint8_t> buf;
  Disk d;
  Rig() : buf(Disk::HD_BYTES) { d.attach(buf.data(), (uint32_t)buf.size()); }
};

static std::vector<DiskEntry> listAll(const Disk& d) {
  std::vector<DiskEntry> v(4096);
  int n = d.list(v.data(), (int)v.size());
  v.resize((size_t)(n < 0 ? 0 : n));
  return v;
}
static std::vector<uint8_t> readAll(Disk& d, const DiskEntry& e) {
  std::vector<uint8_t> out;
  if (!d.beginRead(e)) return out;
  uint8_t tmp[777];
  for (;;) { uint32_t n = d.read(tmp, sizeof tmp); if (!n) break; out.insert(out.end(), tmp, tmp + n); }
  return out;
}
static std::vector<uint8_t> payload(uint32_t n, int seed) {
  std::vector<uint8_t> v(n);
  for (uint32_t i = 0; i < n; ++i) v[i] = (uint8_t)((i * 131u + (uint32_t)seed * 7u + (i >> 9)) & 255);
  return v;
}
// an ALL payload: the machine's header ('S20A', version, bank mask, seq bytes) + filler
static std::vector<uint8_t> allPayload(uint32_t n, uint16_t mask, uint32_t seqBytes, int seed) {
  std::vector<uint8_t> v = payload(n, seed);
  v[0] = 'S'; v[1] = '2'; v[2] = '0'; v[3] = 'A'; v[4] = 1; v[5] = 0; v[6] = (uint8_t)mask; v[7] = (uint8_t)(mask >> 8);
  v[8] = v[9] = v[10] = v[11] = 0;
  v[12] = (uint8_t)seqBytes; v[13] = (uint8_t)(seqBytes >> 8); v[14] = (uint8_t)(seqBytes >> 16); v[15] = (uint8_t)(seqBytes >> 24);
  return v;
}
static int saveFileTo(Disk& d, FileKind k, const std::vector<uint8_t>& data, uint32_t chunk = 1000) {
  if (!d.beginWrite(k, 1)) return -100;
  uint32_t at = 0;
  while (at < data.size()) {
    uint32_t n = (uint32_t)data.size() - at; if (n > chunk) n = chunk;
    uint32_t w = d.write(data.data() + at, n); at += w;
    if (w < n) return -200;
  }
  return d.endWrite(false);
}
static const DiskEntry* findE(const std::vector<DiskEntry>& v, FileKind k, int num, int bank = 0) {
  for (auto& e : v) if (e.kind == k && e.number == num && (bank == 0 || e.bank == bank)) return &e;
  return nullptr;
}

static void testBasics(const std::string& outdir) {
  printf("-- basics\n");
  Rig r; Disk& d = r.d;
  CHECK(!d.present()); CHECK(d.kind() == DK_NONE); CHECK(listAll(d).empty());
  std::vector<uint8_t> z(Disk::DD_BYTES, 0);
  CHECK(d.insert(z.data(), 1000, false) < 0);
  CHECK(d.insert(z.data(), Disk::DD_BYTES + 1, false) < 0);
  CHECK(d.insert(z.data(), 1474560, false) < 0);
  CHECK(d.insert(z.data(), Disk::DD_BYTES, false) == 0);
  CHECK(d.present()); CHECK(!d.hd()); CHECK(d.kind() == DK_BLANK);
  CHECK(listAll(d).empty()); CHECK(!d.hasFiles()); CHECK(d.freeBytes() == 0);
  CHECK(!d.beginWrite(FK_SAMPLE, 1)); CHECK(!d.clearAll());
  CHECK(!d.format(true));                               // 2DD image can't be formatted 2HD
  CHECK(d.format(false)); CHECK(d.kind() == DK_S20); CHECK(d.takeDirty()); CHECK(!d.takeDirty());
  CHECK(d.freeBytes() == 796u * 1024 - 160); CHECK(d.freeBytes() >= 768000u);
  CHECK(!d.continuedDisk()); CHECK(!d.hasFiles());
  // re-insert the formatted image: still S20
  std::vector<uint8_t> img(r.buf.begin(), r.buf.begin() + Disk::DD_BYTES);
  d.eject(); CHECK(d.insert(img.data(), (uint32_t)img.size(), false) == 0); CHECK(d.kind() == DK_S20);

  // HD
  Rig h; std::vector<uint8_t> zh(Disk::HD_BYTES, 0);
  CHECK(h.d.insert(zh.data(), Disk::HD_BYTES, false) == 0); CHECK(h.d.hd());
  CHECK(!h.d.format(false)); CHECK(h.d.format(true)); CHECK(h.d.kind() == DK_S20);
  CHECK(h.d.freeBytes() == 1595u * 1024 - 160); CHECK(h.d.freeBytes() >= 1600000u);
  // capacity of SPEC 1: one 25 s sample on 2HD, 12 s on 2DD
  CHECK(saveFileTo(h.d, FK_SAMPLE, payload(1600000, 1), 4096) == 1);
  CHECK(saveFileTo(d, FK_SAMPLE, payload(768000, 2), 4096) == 1);
  CHECK(d.clearAll()); CHECK(d.kind() == DK_S20); CHECK(listAll(d).empty()); CHECK(d.freeBytes() == 796u * 1024 - 160);

  // write each kind
  std::vector<uint8_t> all1 = allPayload(50000, 0x8005, 1234, 3);          // banks 1, 3, 16 + seq
  std::vector<uint8_t> s1 = payload(20000, 4), s2 = payload(1, 5), q1 = payload(3000, 6);
  std::vector<uint8_t> all2 = allPayload(3000, 0, 0, 7);                    // empty ALL: no virtual entries
  CHECK(saveFileTo(d, FK_SAMPLE, s1) == 1);
  CHECK(saveFileTo(d, FK_ALL, all1, 333) == 1);
  CHECK(saveFileTo(d, FK_SEQ, q1) == 1);
  CHECK(saveFileTo(d, FK_SAMPLE, s2) == 2);
  CHECK(saveFileTo(d, FK_ALL, all2) == 2);
  CHECK(d.takeDirty()); CHECK(d.hasFiles());
  auto v = listAll(d);
  const FileKind want[] = {FK_ALL, FK_ALL_BANK, FK_ALL_BANK, FK_ALL_BANK, FK_ALL_SEQ, FK_ALL, FK_SAMPLE, FK_SAMPLE, FK_SEQ};
  const int wnum[] = {1, 1, 1, 1, 1, 2, 1, 2, 1}, wbank[] = {0, 1, 3, 16, 0, 0, 0, 0, 0};
  CHECK(v.size() == 9);
  for (size_t i = 0; i < v.size() && i < 9; ++i) {
    CHECK(v[i].kind == want[i]); CHECK(v[i].number == wnum[i]); CHECK(v[i].bank == wbank[i]);
    CHECK(v[i].part == 1); CHECK(v[i].continues == 0);
  }
  if (v.size() == 9) {
    CHECK(strcmp(v[0].name, "ALL 1") == 0); CHECK(strcmp(v[6].name, "SAMPLE 1") == 0); CHECK(strcmp(v[8].name, "SEQ 1") == 0);
    CHECK(v[0].bytes == all1.size()); CHECK(v[6].bytes == s1.size());
    CHECK(readAll(d, v[0]) == all1); CHECK(readAll(d, v[2]) == all1); CHECK(readAll(d, v[4]) == all1);
    CHECK(readAll(d, v[5]) == all2); CHECK(readAll(d, v[6]) == s1); CHECK(readAll(d, v[7]) == s2); CHECK(readAll(d, v[8]) == q1);
    // akai readers refuse S20 entries; S20 reader refuses foreign kinds
    AkaiSample as; CHECK(!d.akaiInfo(v[6], as));
    DiskEntry bad = v[6]; bad.kind = FK_SEQ; CHECK(!d.beginRead(bad));
    bad = v[6]; bad.dirIndex = 63; CHECK(!d.beginRead(bad));
    bad.dirIndex = -1; CHECK(!d.beginRead(bad)); bad.dirIndex = 30000; CHECK(!d.beginRead(bad));
  }
  saveFile(outdir + "/s20dd.img", r.buf.data(), Disk::DD_BYTES);

  // numbering continues after existing files; delete keeps the others' numbers
  CHECK(saveFileTo(d, FK_SAMPLE, payload(10, 8)) == 3);
  v = listAll(d);
  const DiskEntry* e1 = findE(v, FK_SAMPLE, 1);
  CHECK(e1 && d.remove(*e1)); CHECK(d.takeDirty());
  v = listAll(d);
  CHECK(!findE(v, FK_SAMPLE, 1)); CHECK(findE(v, FK_SAMPLE, 2)); CHECK(findE(v, FK_SAMPLE, 3));
  CHECK(saveFileTo(d, FK_SAMPLE, payload(10, 9)) == 4);
  // ALL: a bank alone can't be deleted, the ALL goes as a whole
  v = listAll(d);
  const DiskEntry* b3 = findE(v, FK_ALL_BANK, 1, 3);
  CHECK(b3 && !d.remove(*b3));
  const DiskEntry* a1 = findE(v, FK_ALL, 1);
  uint32_t before = d.freeBytes();
  CHECK(a1 && d.remove(*a1));
  v = listAll(d);
  CHECK(!findE(v, FK_ALL, 1)); CHECK(!findE(v, FK_ALL_BANK, 1, 3)); CHECK(!findE(v, FK_ALL_SEQ, 1)); CHECK(findE(v, FK_ALL, 2));
  CHECK(d.freeBytes() == before + 49u * 1024);    // 50000 + 160 bytes = 49 blocks
  CHECK(saveFileTo(d, FK_ALL, all2) == 3);

  // write protect
  std::vector<uint8_t> cur(r.buf.begin(), r.buf.begin() + Disk::DD_BYTES);
  CHECK(d.takeDirty());
  d.eject(); CHECK(d.insert(cur.data(), Disk::DD_BYTES, true) == 0);
  CHECK(d.writeProtected()); CHECK(d.kind() == DK_S20);
  v = listAll(d); CHECK(!v.empty());
  CHECK(!d.beginWrite(FK_SAMPLE, 1)); CHECK(!d.beginWriteAll(1, 0, false, nullptr, nullptr, 0, 0));
  CHECK(!d.format(false)); CHECK(!d.clearAll()); CHECK(!v.empty() && !d.remove(v[0])); CHECK(!d.takeDirty());
  CHECK(!v.empty() && !readAll(d, v[0]).empty());
  CHECK(mcmp(r.buf.data(), cur.data(), Disk::DD_BYTES) == 0);

  // directory full: 64 files
  d.eject(); CHECK(d.insert(z.data(), Disk::DD_BYTES, false) == 0); CHECK(d.format(false));
  for (int i = 0; i < 64; ++i) CHECK(saveFileTo(d, FK_SEQ, payload(5, i)) == i + 1);
  CHECK(d.freeBytes() == 0); CHECK(!d.beginWrite(FK_SEQ, 1));
  v = listAll(d); CHECK(v.size() == 64); CHECK(!v.empty() && v.back().number == 64);

  // full disk mid-file: write returns fewer bytes; the part is closed and readable
  CHECK(d.clearAll());
  CHECK(saveFileTo(d, FK_SAMPLE, payload(100000, 1)) == 1);
  uint32_t fb = d.freeBytes();
  std::vector<uint8_t> big = payload(900000, 2);
  CHECK(d.beginWrite(FK_SAMPLE, 1));
  CHECK(d.freeBytes() == fb);
  uint32_t got = 0;
  for (;;) { uint32_t w = d.write(big.data() + got, 7000); got += w; if (w < 7000) break; }
  CHECK(got == fb); CHECK(d.freeBytes() == 0);
  CHECK(d.write(big.data(), 10) == 0);
  CHECK(d.endWrite(false) == 2); CHECK(d.endWrite(false) < 0);
  CHECK(!d.beginWrite(FK_SAMPLE, 1));                // nothing left
  v = listAll(d);
  const DiskEntry* e2 = findE(v, FK_SAMPLE, 2);
  CHECK(e2 && e2->bytes == got);
  if (e2) { auto back = readAll(d, *e2); CHECK(back.size() == got && mcmp(back.data(), big.data(), got) == 0); }
  // a write that is abandoned (new beginWrite) frees its blocks
  CHECK(d.clearAll()); uint32_t f0 = d.freeBytes();
  CHECK(d.beginWrite(FK_SEQ, 1)); CHECK(d.write(big.data(), 50000) == 50000);
  CHECK(d.beginWrite(FK_SEQ, 1)); CHECK(d.endWrite(false) == 1);
  CHECK(d.freeBytes() + 1024 == f0);            // only the closed (empty) file's block is in use
  // the optional slice table: used only when the ALL payload has no 'S20A' header
  CHECK(d.clearAll());
  uint32_t offs[16] = {0}, lens[16] = {0}; offs[1] = 100; lens[1] = 200; offs[5] = 400; lens[5] = 10;
  std::vector<uint8_t> raw = payload(1000, 3);
  CHECK(d.beginWriteAll(1, (1 << 1) | (1 << 5) | (1 << 9), true, offs, lens, 900, 50));
  CHECK(d.write(raw.data(), 1000) == 1000); CHECK(d.endWrite(false) == 1);
  v = listAll(d);
  CHECK(v.size() == 4); CHECK(findE(v, FK_ALL_BANK, 1, 2)); CHECK(findE(v, FK_ALL_BANK, 1, 6)); CHECK(!findE(v, FK_ALL_BANK, 1, 10));
  CHECK(findE(v, FK_ALL_SEQ, 1));
  if (findE(v, FK_ALL_BANK, 1, 6)) CHECK(readAll(d, *findE(v, FK_ALL_BANK, 1, 6)) == raw);
}

static void testContinued(const std::string& outdir) {
  printf("-- continued\n");
  Rig r; Disk& d = r.d;
  std::vector<uint8_t> z(Disk::DD_BYTES, 0);
  std::vector<uint8_t> all = allPayload(1000000, 0xFFFF, 777, 11);
  // disk 1 already holds a sample: the ALL gets number 1, the part fills the rest
  CHECK(d.insert(z.data(), Disk::DD_BYTES, false) == 0); CHECK(d.format(false));
  CHECK(saveFileTo(d, FK_ALL, allPayload(5000, 1, 0, 1)) == 1);
  CHECK(d.beginWrite(FK_ALL, 1));
  uint32_t at = 0;
  for (;;) { uint32_t n = mn<uint32_t>(4096, (uint32_t)all.size() - at); uint32_t w = d.write(all.data() + at, n); at += w; if (w < n) break; }
  CHECK(at < all.size());
  CHECK(d.endWrite(true) == 2);
  CHECK(!d.continuedDisk());
  std::vector<uint8_t> disk1(r.buf.begin(), r.buf.begin() + Disk::DD_BYTES);
  saveFile(outdir + "/s20cont1.img", disk1.data(), Disk::DD_BYTES);
  auto v = listAll(d);
  const DiskEntry* p1 = findE(v, FK_ALL, 2);
  CHECK(p1 && p1->part == 1 && p1->continues == 1 && p1->bytes == at);
  CHECK(findE(v, FK_ALL_BANK, 2, 16)); CHECK(findE(v, FK_ALL_SEQ, 2));
  // disk 2: another S20 disk with files; CLEA, then part 2
  d.eject();
  std::vector<uint8_t> other(Disk::DD_BYTES, 0);
  {
    Rig o; CHECK(o.d.insert(other.data(), Disk::DD_BYTES, false) == 0); CHECK(o.d.format(false));
    CHECK(saveFileTo(o.d, FK_ALL, allPayload(3000, 0, 0, 1)) == 1); CHECK(saveFileTo(o.d, FK_ALL, allPayload(3000, 0, 0, 2)) == 2);
    other.assign(o.buf.begin(), o.buf.begin() + Disk::DD_BYTES);
  }
  CHECK(d.insert(other.data(), Disk::DD_BYTES, false) == 0); CHECK(d.hasFiles());
  CHECK(d.clearAll());
  CHECK(d.beginWrite(FK_ALL, 2));
  uint32_t rest = (uint32_t)all.size() - at;
  CHECK(d.write(all.data() + at, rest) == rest);
  CHECK(d.endWrite(false) == 2);                  // same number as part 1
  CHECK(d.continuedDisk());
  saveFile(outdir + "/s20cont2.img", r.buf.data(), Disk::DD_BYTES);
  v = listAll(d);
  CHECK(v.size() == 1);                           // part 2 of an ALL: no virtual entries
  const DiskEntry* p2 = findE(v, FK_ALL, 2);
  CHECK(p2 && p2->part == 2 && p2->continues == 0 && p2->bytes == rest);
  CHECK(v.size() == 1 && strcmp(v[0].name, "ALL 2#2") == 0);
  std::vector<uint8_t> joined;
  if (p2) joined = readAll(d, *p2);
  d.eject(); CHECK(d.insert(disk1.data(), Disk::DD_BYTES, true) == 0);
  v = listAll(d); p1 = findE(v, FK_ALL, 2);
  std::vector<uint8_t> first;
  if (p1) first = readAll(d, *p1);
  first.insert(first.end(), joined.begin(), joined.end());
  CHECK(first == all);
  // deleting the continued part clears the continued flag
  std::vector<uint8_t> disk2 = loadFile(outdir + "/s20cont2.img");
  d.eject(); CHECK(disk2.size() == Disk::DD_BYTES && d.insert(disk2.data(), Disk::DD_BYTES, false) == 0);
  CHECK(d.continuedDisk());
  v = listAll(d);
  CHECK(!v.empty() && d.remove(v[0])); CHECK(!d.continuedDisk());
}

static void testAkai(const std::string& dir) {
  printf("-- S-series images\n");
  Rig r; Disk& d = r.d;
  AkaiSample a;
  // S900
  auto img = loadFile(dir + "/s900.img");
  CHECK(img.size() == Disk::DD_BYTES);
  if (img.size() == Disk::DD_BYTES) {
    CHECK(d.insert(img.data(), (uint32_t)img.size(), false) == 0);
    CHECK(d.kind() == DK_S900); CHECK(d.freeBytes() == 0); CHECK(!d.beginWrite(FK_SAMPLE, 1)); CHECK(!d.format(true));
    auto v = listAll(d);
    CHECK(v.size() == 2);
    if (v.size() == 2) {
      CHECK(v[0].kind == FK_S900 && v[0].number == 1 && strcmp(v[0].name, "LOOP900") == 0);
      CHECK(v[1].kind == FK_S900 && v[1].number == 2 && strcmp(v[1].name, "COMP900") == 0);
      CHECK(d.akaiInfo(v[0], a));
      CHECK(a.frames == 3001 && a.rate == 20000 && !a.stereo && a.start == 0 && a.end == 3001);
      CHECK(a.loopStart == 2001 && a.loopLen == 1000);
      std::vector<int16_t> pcmv(3001);
      CHECK(d.akaiRead(v[0], 0, pcmv.data(), 5000) == 3001);
      int bad = 0; for (uint32_t k = 0; k < 3001; ++k) if (pcmv[k] != s900v(1, k)) ++bad;
      CHECK(bad == 0);
      CHECK(d.akaiInfo(v[1], a));
      CHECK(a.frames == 5003 && a.rate == 15000 && a.start == 10 && a.end == 5003 && a.loopLen == 0);
      std::vector<int16_t> c(5003);
      uint32_t got = 0;
      while (got < 5003) { uint32_t n = d.akaiRead(v[1], got, c.data() + got, 97); if (!n) break; got += n; }
      CHECK(got == 5003);
      bad = 0; for (uint32_t k = 0; k < 5003; ++k) if (c[k] != s900v(2, k)) { if (bad < 3) printf("  s900c %u: %d vs %d\n", k, c[k], s900v(2, k)); ++bad; }
      CHECK(bad == 0);
      int16_t t[5];                              // backwards seek restarts decoding
      CHECK(d.akaiRead(v[1], 1000, t, 5) == 5);
      for (int k = 0; k < 5; ++k) CHECK(t[k] == s900v(2, 1000 + k));
      CHECK(d.akaiRead(v[1], 5003, t, 5) == 0);
      CHECK(d.akaiRead(v[1], 5001, t, 5) == 2 && t[1] == s900v(2, 5002));
    }
  }
  // S1000
  img = loadFile(dir + "/s1000.img");
  if (img.size() == Disk::DD_BYTES) {
    CHECK(d.insert(img.data(), (uint32_t)img.size(), false) == 0);
    CHECK(d.kind() == DK_S1000); CHECK(d.hasFiles()); CHECK(!d.beginWrite(FK_SAMPLE, 1));
    auto v = listAll(d);
    CHECK(v.size() == 4);
    if (v.size() == 4) {
      CHECK(v[0].kind == FK_S1000 && v[0].number == 1 && strcmp(v[0].name, "LOOPED") == 0 && !v[0].stereo);
      CHECK(v[1].kind == FK_S1000 && v[1].number == 2 && strcmp(v[1].name, "PAD") == 0 && v[1].stereo && v[1].dirIndexR >= 0);
      CHECK(v[2].number == 3 && strcmp(v[2].name, "ODD-L") == 0 && !v[2].stereo);
      CHECK(v[3].number == 4 && strcmp(v[3].name, "ODD-R") == 0 && !v[3].stereo);
      CHECK(d.akaiInfo(v[0], a));
      CHECK(a.frames == 4000 && a.rate == 44100 && a.loopStart == 2000 && a.loopLen == 1500);
      CHECK(a.pitchSemis == -2 && a.pitchCents == 30 && a.start == 0 && a.end == 4000);
      std::vector<int16_t> p(4000);
      CHECK(d.akaiRead(v[0], 0, p.data(), 4000) == 4000);
      int bad = 0; for (uint32_t k = 0; k < 4000; ++k) if (p[k] != (int16_t)pcm(3, k)) ++bad;
      CHECK(bad == 0);
      CHECK(d.akaiInfo(v[1], a));
      CHECK(a.frames == 2500 && a.rate == 22050 && a.stereo == 1 && a.loopLen == 0);
      std::vector<int16_t> st(5000);
      uint32_t got = 0;
      while (got < 2500) { uint32_t n = d.akaiRead(v[1], got, st.data() + 2 * got, 333); if (!n) break; got += n; }
      CHECK(got == 2500);
      bad = 0; for (uint32_t k = 0; k < 2500; ++k) if (st[2 * k] != (int16_t)pcm(4, k) || st[2 * k + 1] != (int16_t)pcm(5, k)) ++bad;
      CHECK(bad == 0);
      CHECK(d.akaiInfo(v[3], a) && a.frames == 999);
      CHECK(!d.beginRead(v[0])); CHECK(!d.remove(v[0]));
    }
  }
  // S3000 floppy layout, 2HD
  img = loadFile(dir + "/s3000.img");
  if (img.size() == Disk::HD_BYTES) {
    CHECK(d.insert(img.data(), (uint32_t)img.size(), false) == 0);
    CHECK(d.kind() == DK_S3000); CHECK(d.hd());
    auto v = listAll(d);
    CHECK(v.size() == 2);
    if (v.size() == 2) {
      CHECK(v[0].kind == FK_S3000 && v[0].number == 1 && strcmp(v[0].name, "S3 MONO") == 0);
      CHECK(v[1].kind == FK_S3000 && v[1].number == 2 && v[1].stereo && strcmp(v[1].name, "S3 ST") == 0);
      CHECK(d.akaiInfo(v[0], a));
      CHECK(a.frames == 6000 && a.rate == 32000 && a.start == 5 && a.end == 5990 && a.loopStart == 4000 && a.loopLen == 2000);
      std::vector<int16_t> p(6000);
      CHECK(d.akaiRead(v[0], 0, p.data(), 6000) == 6000);
      int bad = 0; for (uint32_t k = 0; k < 6000; ++k) if (p[k] != (int16_t)pcm(6, k)) ++bad;
      CHECK(bad == 0);
      CHECK(d.akaiInfo(v[1], a) && a.frames == 1500 && a.rate == 48000);
      std::vector<int16_t> st(3000);
      CHECK(d.akaiRead(v[1], 0, st.data(), 1500) == 1500);
      bad = 0; for (uint32_t k = 0; k < 1500; ++k) if (st[2 * k] != (int16_t)pcm(7, k) || st[2 * k + 1] != (int16_t)pcm(8, k)) ++bad;
      CHECK(bad == 0);                            // left half comes from "-L" even though "-R" is listed first
    }
  }
  img = loadFile(dir + "/s3000dd.img");
  if (img.size() == Disk::DD_BYTES) {
    CHECK(d.insert(img.data(), (uint32_t)img.size(), false) == 0);
    CHECK(d.kind() == DK_S3000);
    auto v = listAll(d);
    CHECK(v.size() == 1 && v[0].kind == FK_S3000 && d.akaiInfo(v[0], a) && a.frames == 777 && a.rate == 44100);
    std::vector<int16_t> p(777);
    CHECK(v.size() == 1 && d.akaiRead(v[0], 0, p.data(), 777) == 777 && p[700] == (int16_t)pcm(9, 700));
  }
}

// ---------------------------------------------------------------- fuzz
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }

static void exercise(Disk& d) {
  auto v = listAll(d);
  d.continuedDisk(); d.freeBytes(); d.hasFiles();
  std::vector<int16_t> pcmv(2 * 4096);
  for (auto& e : v) {
    AkaiSample a;
    if (d.akaiInfo(e, a)) {
      uint32_t lim = mn<uint32_t>(a.frames, 20000), at = 0;
      while (at < lim) { uint32_t n = d.akaiRead(e, at, pcmv.data(), 4096); if (!n) break; at += n; }
      d.akaiRead(e, a.frames / 2, pcmv.data(), 10);
      d.akaiRead(e, 0xFFFFFFF0u, pcmv.data(), 10);
    }
    uint8_t tmp[4096]; int guard = 0;
    if (d.beginRead(e)) while (d.read(tmp, sizeof tmp) && ++guard < 2000) {}
  }
  if (d.kind() == DK_S20) {
    if (d.beginWrite(FK_SAMPLE, 1)) {
      std::vector<uint8_t> p = payload(rnd() % 300000, 1);
      d.write(p.data(), (uint32_t)p.size()); d.endWrite(rnd() & 1);
    }
    v = listAll(d);
    if (!v.empty()) d.remove(v[rnd() % v.size()]);
    listAll(d);
  }
}

static void testFuzz(const std::string& dir) {
  printf("-- fuzz\n");
  std::vector<std::vector<uint8_t>> seeds;
  for (const char* n : {"s900.img", "s1000.img", "s3000.img", "s3000dd.img", "s20dd.img", "s20cont1.img", "s20cont2.img"}) {
    auto v = loadFile(dir + "/" + n); if (!v.empty()) seeds.push_back(v);
  }
  int kinds[6] = {0};
  for (int it = 0; it < 3000; ++it) {
    std::vector<uint8_t> img;
    int mode = it % 5;
    if (mode == 0) {                                    // pure garbage
      img.resize((rnd() & 1) ? Disk::DD_BYTES : Disk::HD_BYTES);
      for (auto& b : img) b = (uint8_t)rnd();
    } else if (mode == 1) {                             // valid-looking S1000 header, random directory and FAT
      img.assign((rnd() & 1) ? Disk::DD_BYTES : Disk::HD_BYTES, 0);
      uint32_t blocks = (uint32_t)img.size() / 1024, hdr = blocks == 1600 ? 5 : 4;
      for (uint32_t i = 0; i < hdr * 1024; ++i) img[i] = (uint8_t)rnd();
      for (uint32_t b = 0; b < hdr; ++b) { img[0x600 + 2 * b] = 0; img[0x601 + 2 * b] = 0x40; }
      if (rnd() & 1) img[16] = 0xFF;
      if (rnd() & 1) for (uint32_t b = hdr; b < hdr + 12; ++b) { img[0x600 + 2 * b] = 0; img[0x601 + 2 * b] = 0x40; }
      if (rnd() % 3 == 0) { uint32_t L = 0x600 + 2 * blocks + 16 + 0x28; img[L] = 'S'; img[L + 1] = '2'; img[L + 2] = '0'; img[L + 3] = 1; }
      for (int k = 0; k < 64; ++k) {                    // plausible entries pointing at random blocks
        uint8_t* e = img.data() + 24 * (rnd() % 64);
        const uint8_t types[] = {'s', 0xF3, 'A', 'S', 'Q', 'p'};
        e[16] = types[rnd() % 6]; uint32_t st = rnd() % (blocks + 10); e[20] = (uint8_t)st; e[21] = (uint8_t)(st >> 8);
        uint32_t sz = rnd() % 2000000; e[17] = (uint8_t)sz; e[18] = (uint8_t)(sz >> 8); e[19] = (uint8_t)(sz >> 16);
        uint32_t b0 = st < blocks ? st : 0;
        if (rnd() & 1) { img[b0 * 1024] = 'S'; img[b0 * 1024 + 1] = '2'; img[b0 * 1024 + 2] = '0'; img[b0 * 1024 + 3] = 'F'; img[b0 * 1024 + 4] = 1; img[b0 * 1024 + 5] = e[16]; img[b0 * 1024 + 6] = (uint8_t)(1 + rnd() % 3); }
        if (rnd() & 1) { img[b0 * 1024 + 160] = 'S'; img[b0 * 1024 + 161] = '2'; img[b0 * 1024 + 162] = '0'; img[b0 * 1024 + 163] = 'A'; }
      }
    } else {                                            // mutated real images (headers + some data)
      if (seeds.empty()) continue;
      img = seeds[rnd() % seeds.size()];
      int flips = 1 + (int)(rnd() % 200);
      uint32_t hdrBytes = 17 * 1024;
      for (int f = 0; f < flips; ++f) {
        uint32_t at = (rnd() & 3) ? rnd() % hdrBytes : rnd() % (uint32_t)img.size();
        img[at] = (rnd() & 1) ? (uint8_t)rnd() : (uint8_t)(img[at] ^ (1u << (rnd() & 7)));
      }
      if (mode == 4) {                                  // FAT cycles / truncated chains
        uint32_t blocks = (uint32_t)img.size() / 1024;
        for (int k = 0; k < 20; ++k) { uint32_t b = rnd() % blocks, t = rnd() % (blocks + 3); img[0x600 + 2 * b] = (uint8_t)t; img[0x601 + 2 * b] = (uint8_t)(t >> 8); }
      }
    }
    // the drive buffer is exactly the image size so ASan catches any overrun
    std::vector<uint8_t> buf(img.size());
    Disk d; d.attach(buf.data(), (uint32_t)buf.size());
    if (d.insert(img.data(), (uint32_t)img.size(), rnd() % 4 == 0) != 0) { CHECK(false); continue; }
    ++kinds[d.kind() < 6 ? d.kind() : 0];
    exercise(d);
    if (rnd() % 8 == 0 && d.format(d.hd())) { CHECK(d.kind() == DK_S20); exercise(d); }
  }
  // truncated buffer: insert must refuse an image bigger than the attached capacity
  std::vector<uint8_t> small(Disk::DD_BYTES), big(Disk::HD_BYTES, 0);
  Disk d; d.attach(small.data(), (uint32_t)small.size());
  CHECK(d.insert(big.data(), Disk::HD_BYTES, false) < 0); CHECK(!d.present());
  printf("   kinds seen: blank %d s20 %d s900 %d s1000 %d s3000 %d\n", kinds[1], kinds[2], kinds[3], kinds[4], kinds[5]);
}

int main(int argc, char** argv) {
  std::string dir = argc > 1 ? argv[1] : ".";
  testBasics(dir);
  testContinued(dir);
  testAkai(dir);
  testFuzz(dir);
  printf("%d checks, %d failures\n", checks, fails);
  return fails ? 1 : 0;
}
