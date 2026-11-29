// Native check of the instrument layer (Dss1): boot, load the presets disk, play, report levels.
#include "../core/dss1.h"
#include <cstdio>
static std::vector<uint8_t> slurp(const std::string& p) { std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v; fseek(f, 0, SEEK_END); v.resize(ftell(f)); fseek(f, 0, SEEK_SET); if (fread(v.data(), 1, v.size(), f) != v.size()) v.clear(); fclose(f); return v; }
static dss::Dss1 D; static float L[256], Rr[256]; static double rms = 0; static long cnt = 0;
static float vmax = 0, omax = 0;
static void run(double s) { for (int i = 0; i < s * 48000 / 256; i++) { D.process(L, Rr, nullptr, 256); for (int v = 0; v < 8; v++) vmax = std::max(vmax, std::fabs(D.M.voiceOut[v])); for (int k = 0; k < 256; k++) { rms += L[k] * L[k]; cnt++; omax = std::max(omax, std::fabs(L[k])); } } }
static void press(int k) { D.M.panel[k >> 3] &= ~(1 << (k & 7)); run(0.15); D.M.panel[k >> 3] |= (1 << (k & 7)); run(0.3); }
int main(int argc, char** argv) {
  std::string d = argv[1]; auto a = slurp(d + "/860336.ic19"), b = slurp(d + "/860436.ic18"), c = slurp(d + "/860536.ic12"), e = slurp(d + "/860236.ic15");
  D.prepare(48000, 256); D.loadRoms(a.data(), b.data(), c.data(), e.data());
  run(6); auto img = slurp(argv[2]); D.M.disk.insert(img.data(), img.size());
  press(25); press(12); press(22); run(28); char t[41]; D.M.lcd.text(t); printf("[%.20s|%.20s]\n", t, t + 20);
  press(31); run(1); D.M.lcd.text(t); printf("[%.20s|%.20s]\n", t, t + 20);
  for (int mixer = 1; mixer >= 0; mixer--) {
    D.foldMixer = mixer; rms = 0; cnt = 0; D.keyDown(24, 100); D.keyDown(28, 100); run(1.0);
    printf("mixer %d: rms %.4f meters", mixer, std::sqrt(rms / cnt)); for (int v = 0; v < 8; v++) printf(" %.3f", D.meter[v]); printf(" vca %03X vmax %.3f omax %.3f\n", D.M.cvVca[0], vmax, omax); vmax = omax = 0;
    D.keyUp(24); D.keyUp(28); run(1);
  }
}
