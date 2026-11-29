// Native harness: boots the firmware and runs a script, printing the LCD when it changes.
// Usage: boot <rom dir> <version 31|34|36> [script...]  script items: w<sec> wait, p<col><row> press a panel switch,
// k<key 0-60> play a key, a<ch>=<0..1> set an analog input, i<file> insert a disk image, m<hex bytes> MIDI in
#include "../core/machine.h"
#include <cstdio>
#include <string>
static std::vector<uint8_t> slurp(const std::string& p) { std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v; fseek(f, 0, SEEK_END); v.resize(ftell(f)); fseek(f, 0, SEEK_SET); if (fread(v.data(), 1, v.size(), f) != v.size()) v.clear(); fclose(f); return v; }
static dss::Machine M;
static std::string last; static double T = 0;
static bool quiet = false;
static void show() {
  if (quiet) { if (!M.midiOutQ.empty() && getenv("MIDI")) { printf("%7.2fs MIDI OUT:", T); for (auto b : M.midiOutQ) printf(" %02X", b); printf("\n"); } M.midiOutQ.clear(); return; }
  char t[41]; M.lcd.text(t); std::string s(t, 40);
  if (s != last) { printf("%7.2fs [%.20s|%.20s]\n", T, t, t + 20); last = s; }
  if (!M.midiOutQ.empty()) { printf("%7.2fs MIDI OUT:", T); for (auto b : M.midiOutQ) printf(" %02X", b); printf("\n"); M.midiOutQ.clear(); }
}
static void wait(double s) { double st = s < 0.005 ? s : 0.0005; for (double x = 0; x < s - 1e-9; x += st) { M.run(st); T += st; show(); } }
int main(int argc, char** argv) {
  std::string d = argv[1], ver = argv[2];
  auto a = slurp(d + "/8603" + ver + ".ic19"), b = slurp(d + "/8604" + ver + ".ic18"), c = slurp(d + "/8605" + ver + ".ic12"), e = slurp(d + "/8602" + ver + ".ic15");
  if (a.size() < 0x8000 || b.size() < 0x8000 || c.size() < 0x2000 || e.size() < 0x4000) { printf("roms?\n"); return 1; }
  M.loadRoms(a.data(), b.data(), c.data(), e.data());
  M.reset();
  M.fdc.log = getenv("FDCLOG") != nullptr;
  quiet = getenv("QUIET") != nullptr;
  for (int i = 3; i < argc; i++) {
    std::string s = argv[i];
    if (s == "tg") { for (int c = 0; c < 16; c++) { auto& h = M.tg.ch[c]; if (h.active) printf("  N=%5u h=%d ", M.tg.pit[c/3].divisor(c%3), M.tg.halt[c]); printf("  ch%2d run=%d %8.1fHz cur=%05X s=%05X e=%05X l=%05X loop=%d sync=%d stop=%d out=%03X\n", c, M.tg.clockRunning(c), M.tg.rateHz(c), h.cur, h.start, h.end, h.loop, h.loopOn, h.sync, h.stopped, h.out); } printf("  vcf"); for (int i = 0; i < 8; i++) printf(" %03X", M.cvVcf[i]); printf(" vca"); for (int i = 0; i < 8; i++) printf(" %03X", M.cvVca[i]); printf(" misc"); for (int i = 0; i < 8; i++) printf(" %03X", M.cvMisc[i]); printf("\n"); continue; }
    if (s[0] == 'V') { double ms = atof(s.c_str() + 1); int k = 24; M.keyFirst[k >> 3] |= 1 << (k & 7); wait(ms / 1000); M.keySecond[k >> 3] |= 1 << (k & 7); wait(0.05); M.keySecond[k >> 3] &= ~(1 << (k & 7)); M.keyFirst[k >> 3] &= ~(1 << (k & 7)); wait(0.05); continue; }
    if (s[0] == 'K') { int k = atoi(s.c_str() + 1); M.keyFirst[k >> 3] |= 1 << (k & 7); wait(0.004); M.keySecond[k >> 3] |= 1 << (k & 7); wait(0.05); continue; }
    if (s[0] == 'U') { int k = atoi(s.c_str() + 1); M.keySecond[k >> 3] &= ~(1 << (k & 7)); wait(0.004); M.keyFirst[k >> 3] &= ~(1 << (k & 7)); wait(0.05); continue; }
    if (s == "trace4") { M.trace = 4; continue; }
    if (s == "trace2") { M.trace = 2; continue; }
    if (s == "trace") { M.trace = 1; continue; }
    if (s == "notrace") { M.trace = 0; continue; }
    if (s == "ddl") { printf("  eq=%06X d1lev=%06X d1time=%06X d2lev=%06X d2time=%06X bits=%d p6=%02X r100=%02X\n", M.eqWord, M.ddl1LevelWord, M.ddl1TimeWord, M.ddl2LevelWord, M.ddl2TimeWord, M.serialBits, M.port6, M.reg0100); continue; }
    if (s == "led") { printf("  LED B902=%02X B903=%02X 8155B=%02X\n", M.ramA[0x1902], M.ramA[0x1903], M.p8155b); continue; }
    if (s == "lcd") { char t[41]; M.lcd.text(t); printf("%7.2fs <%.20s|%.20s>\n", T, t, t + 20); continue; }
    if (s[0] == 'w') wait(atof(s.c_str() + 1));
    else if (s[0] == 'p') { int col = s[1] - '0', row = s[2] - '0'; printf("-- press %d%d\n", col, row); M.panel[col] &= ~(1 << row); wait(0.15); M.panel[col] |= (1 << row); wait(0.3); }
    else if (s[0] == 'k') { int k = atoi(s.c_str() + 1); M.keyFirst[k >> 3] |= 1 << (k & 7); wait(0.004); M.keySecond[k >> 3] |= 1 << (k & 7); wait(0.3); M.keySecond[k >> 3] &= ~(1 << (k & 7)); wait(0.004); M.keyFirst[k >> 3] &= ~(1 << (k & 7)); wait(0.2); }
    else if (s[0] == 'a') { int ch = s[1] - '0'; M.analogIn[ch] = atof(s.c_str() + 3); }
    else if (s[0] == 'i') { auto img = slurp(s.substr(1)); M.disk.insert(img.data(), img.size()); printf("-- disk %zu bytes\n", img.size()); }
    else if (s == "blank") { M.disk.insertBlank(); printf("-- blank disk\n"); }
    else if (s[0] == 'o') { FILE* f = fopen(s.c_str() + 1, "wb"); fwrite(M.disk.data.data(), 1, M.disk.data.size(), f); fclose(f); printf("-- saved disk\n"); }
    else if (s[0] == 'm') { std::vector<uint8_t> m; for (size_t j = 1; j + 1 < s.size(); j += 2) m.push_back((uint8_t)strtol(s.substr(j, 2).c_str(), 0, 16)); M.midiIn(m.data(), (int)m.size()); }
  }
  return 0;
}
