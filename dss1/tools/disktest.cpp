#include "../core/files.h"
#include <cstdio>
using namespace dss;
int main(int argc, char** argv) {
  SystemDisk sd;
  for (int s = 0; s < 4; s++) for (int i = 0; i < 32; i++) initProgram(sd.prog[s][i]);
  MultiSound m; m.name = "SAW2    "; m.loop = true;
  int N = 256; for (int i = 0; i < N; i++) m.pcm.push_back((int16_t)(1800 * (1 - 2.0 * i / N)));
  Sound so; so.top = 72; so.orig = 60; so.start = 0; so.len = N; so.loopStart = 0; so.loopLen = N; m.sounds.push_back(so);
  sd.ms[0].push_back(m);
  std::memcpy(sd.prog[0][0].name, "TESTSAW ", 8);
  auto img = sd.build();
  FILE* f = fopen(argv[1], "wb"); fwrite(img.data(), 1, img.size(), f); fclose(f);
  auto h = hfe::write(img);
  f = fopen(argv[2], "wb"); fwrite(h.data(), 1, h.size(), f); fclose(f);
  std::vector<uint8_t> back; bool ok = loadDiskFile(h.data(), h.size(), back);
  printf("hfe %zu bytes, read back %d, equal %d\n", h.size(), ok, back == img);
  { int bad = 0; for (size_t i = 0; i < img.size(); i += 1024) if (std::memcmp(&img[i], &back[i], 1024)) { if (bad < 5) printf("  sector %zu differs: %02X %02X vs %02X %02X\n", i / 1024, img[i], img[i+1], back[i], back[i+1]); bad++; } printf("  %d sectors differ\n", bad); }
  DiskFs fs(img); for (auto& fl : fs.list()) printf("%s.%s id=%02X secs=%zu\n", fl.name.c_str(), fl.ext.c_str(), fl.id, fl.secs.size());
}
// (debug) appended
