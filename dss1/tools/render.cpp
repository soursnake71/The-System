// Renders a scripted session to a WAV: render <rom dir> <ver> <out.wav> [script as boot]
#include "../core/machine.h"
#include <cstdio>
#include <string>
static std::vector<uint8_t> slurp(const std::string& p) { std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v; fseek(f, 0, SEEK_END); v.resize(ftell(f)); fseek(f, 0, SEEK_SET); if (fread(v.data(), 1, v.size(), f) != v.size()) v.clear(); fclose(f); return v; }
static dss::Machine M; static std::vector<float> L, R; static bool rec = false;
static void wait(double s) { int n = (int)(s * 48000); for (int i = 0; i < n; i++) { float l, r; M.sample(0, l, r); if (rec) { L.push_back(l); R.push_back(r); } } }
int main(int argc, char** argv) {
  std::string d = argv[1], ver = argv[2];
  auto a = slurp(d + "/8603" + ver + ".ic19"), b = slurp(d + "/8604" + ver + ".ic18"), c = slurp(d + "/8605" + ver + ".ic12"), e = slurp(d + "/8602" + ver + ".ic15");
  M.loadRoms(a.data(), b.data(), c.data(), e.data()); M.reset(); M.prepare(48000);
  for (int i = 4; i < argc; i++) {
    std::string s = argv[i];
    if (s == "rec") rec = true;
    else if (s[0] == 'w') wait(atof(s.c_str() + 1));
    else if (s[0] == 'p') { int col = s[1] - '0', row = s[2] - '0'; M.panel[col] &= ~(1 << row); wait(0.15); M.panel[col] |= (1 << row); wait(0.3); }
    else if (s[0] == 'K') { int k = atoi(s.c_str() + 1); M.keyFirst[k >> 3] |= 1 << (k & 7); wait(0.003); M.keySecond[k >> 3] |= 1 << (k & 7); }
    else if (s[0] == 'U') { int k = atoi(s.c_str() + 1); M.keySecond[k >> 3] &= ~(1 << (k & 7)); wait(0.003); M.keyFirst[k >> 3] &= ~(1 << (k & 7)); }
    else if (s[0] == 'a') { int ch = s[1] - '0'; M.analogIn[ch] = atof(s.c_str() + 3); }
    else if (s[0] == 'i') { auto img = slurp(s.substr(1)); M.disk.insert(img.data(), img.size()); }
    else if (s[0] == 'm') { std::vector<uint8_t> m; for (size_t j = 1; j + 1 < s.size(); j += 2) m.push_back((uint8_t)strtol(s.substr(j, 2).c_str(), 0, 16)); M.midiIn(m.data(), (int)m.size()); }
  }
  FILE* f = fopen(argv[3], "wb"); int n = (int)L.size(); int bytes = n * 4;
  auto w32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); }; auto w16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
  fwrite("RIFF", 1, 4, f); w32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f); w32(16); w16(1); w16(2); w32(48000); w32(48000 * 4); w16(4); w16(16); fwrite("data", 1, 4, f); w32(bytes);
  float pk = 0; for (int i = 0; i < n; i++) { pk = std::max(pk, std::fabs(L[i])); int16_t l = (int16_t)std::max(-32767.f, std::min(32767.f, L[i] * 32767)), r = (int16_t)std::max(-32767.f, std::min(32767.f, R[i] * 32767)); w16(l); w16(r); }
  fclose(f); printf("%d samples, peak %.3f\n", n, pk);
}
