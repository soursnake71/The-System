// Renders a score with the C++ engine for proone/tools/compare.mjs:  proone_test <score.txt> <out.f32>
// Score lines: "<frame> <cmd> <args>"; cmds: preset i, p id v, on n vel, off n, run 0|1, wheel v, bend v, end
#include "Engine.h"
#include <cstdio>
#include <fstream>
#include <sstream>
using namespace proone;
int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: proone_test score out\n"); return 1; }
    std::ifstream in(argv[1]); std::string line; double fs = 48000; uint32_t seed = 1;
    std::vector<std::string> lines; while (std::getline(in, line)) if (!line.empty()) lines.push_back(line);
    { std::istringstream h(lines[0]); std::string w; h >> w >> fs >> seed; }
    ProOne e(fs, seed); std::vector<float> out; long at = 0;
    auto renderTo = [&](long f) { if (f <= at) return; std::vector<double> L((size_t) (f - at)), R((size_t) (f - at)); e.render(L.data(), R.data(), 0, (int) (f - at));
        for (size_t i = 0; i < L.size(); i++) { out.push_back((float) L[i]); out.push_back((float) R[i]); } at = f; };
    for (size_t li = 1; li < lines.size(); li++) {
        std::istringstream s(lines[li]); long f; std::string cmd; s >> f >> cmd; renderTo(f);
        if (cmd == "preset") { int i; s >> i; for (int k = 0; k < NP; k++) e.p[k] = PRESETS[i].v[k]; e.seqs[0] = parseSeq(PRESETS[i].seq1); e.seqs[1] = parseSeq(PRESETS[i].seq2); e.bpm = e.p[pid::bpm]; }
        else if (cmd == "p") { int i; double v; s >> i >> v; e.p[i] = v; }
        else if (cmd == "on") { int n, v; s >> n >> v; e.noteOn(n, v); }
        else if (cmd == "off") { int n; s >> n; e.noteOff(n); }
        else if (cmd == "run") { int r; s >> r; e.run(r != 0); }
        else if (cmd == "wheel") { double v; s >> v; e.setWheel(v); }
        else if (cmd == "bend") { double v; s >> v; e.setBend(v); }
        else if (cmd == "host") { int pl; double pq, b; s >> pl >> pq >> b; e.setTransport(pl != 0, pq, b); }
    }
    std::FILE* o = std::fopen(argv[2], "wb"); std::fwrite(out.data(), sizeof(float), out.size(), o); std::fclose(o);
    return 0;
}
