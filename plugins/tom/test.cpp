// tom_test <cart.bin> <cfg.txt> <hits.txt> <frames> <sampleRate> <out.f32>
// Renders hits through TomEngine.h for tom/tools/compare.mjs, which renders the same through tom/worklet.js.
// cfg.txt: "section.key value" lines (engine.*, rev.*, tc.*); hits.txt: "frame inst level tune pan rev rs ts" lines.
#include "TomEngine.h"
#include "TomRom.h"
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

int main(int argc, char** argv) {
    if (argc < 7) { std::puts("usage: tom_test cart cfg hits frames sr out"); return 2; }
    std::ifstream cf(argv[1], std::ios::binary); std::vector<uint8_t> img((std::istreambuf_iterator<char>(cf)), {});
    const double sr = std::atof(argv[5]); const long frames = std::atol(argv[4]);
    tom::Engine eng(sr);
    auto sounds = tom::rom::parseCart(img);
    for (size_t i = 0; i < sounds.size() && i < 16; ++i) eng.setSound((int) i, sounds[i].bytes);
    tom::EngineParams ep; tom::RevParams rp; tom::TcParams tp;
    std::ifstream cfg(argv[2]); std::string k, v;
    while (cfg >> k >> v) {
        const double d = std::atof(v.c_str()); const bool b = v == "true" || v == "1";
        if (k == "engine.clock") ep.clock = d; else if (k == "engine.master") ep.master = d; else if (k == "engine.outFc") ep.outFc = d;
        else if (k == "engine.circuit") ep.circuit = b; else if (k == "engine.drive") ep.drive = d; else if (k == "engine.choke") ep.choke = b;
        else if (k == "engine.revOn") ep.revOn = b; else if (k == "engine.tcOn") ep.tcOn = b; else if (k == "engine.revSend") ep.revSend = d; else if (k == "engine.tcSend") ep.tcSend = d;
        else if (k == "rev.type") rp.type = tom::erTypeOf(v); else if (k == "rev.rt") rp.rt = d; else if (k == "rev.hf") rp.hf = d; else if (k == "rev.pre") rp.pre = d;
        else if (k == "rev.size") rp.size = d; else if (k == "rev.er") rp.er = d; else if (k == "rev.rev") rp.rev = d; else if (k == "rev.diff") rp.diff = d;
        else if (k == "rev.hpf") rp.hpf = d; else if (k == "rev.lpf") rp.lpf = d; else if (k == "rev.gate") rp.gate = b; else if (k == "rev.thr") rp.thr = d;
        else if (k == "rev.hold") rp.hold = d; else if (k == "rev.erScale") rp.erScale = d; else if (k == "rev.level") rp.level = d;
        else if (k == "tc.timeL") tp.timeL = d; else if (k == "tc.timeR") tp.timeR = d; else if (k == "tc.sync") tp.sync = v == "-" ? "" : v; else if (k == "tc.fb") tp.fb = d;
        else if (k == "tc.pp") tp.pp = b; else if (k == "tc.hicut") tp.hicut = d; else if (k == "tc.locut") tp.locut = d; else if (k == "tc.mdepth") tp.mdepth = d;
        else if (k == "tc.mrate") tp.mrate = d; else if (k == "tc.duck") tp.duck = d; else if (k == "tc.thr") tp.thr = d; else if (k == "tc.release") tp.release = d;
        else if (k == "tc.level") tp.level = d; else if (k == "tc.bpm") tp.bpm = d;
        else if (k.rfind("mix.", 0) == 0) eng.setGain(std::atoi(k.c_str() + 4), (float) d);
    }
    eng.setParams(ep); eng.setRev(rp); eng.setTc(tp);
    std::multimap<long, tom::Hit> hits; std::ifstream hf(argv[3]); std::string line;
    while (std::getline(hf, line)) { std::istringstream s(line); long f; tom::Hit h; int r; if (s >> f >> h.i >> h.l >> h.tn >> h.p >> r >> h.rs >> h.ts) { h.r = r != 0; hits.emplace(f, h); } }
    std::vector<float> L((size_t) frames), R((size_t) frames);
    auto it = hits.begin();
    for (long f = 0; f < frames; ++f) {
        while (it != hits.end() && it->first <= f) { eng.start(it->second); ++it; }
        eng.render(&L[(size_t) f], &R[(size_t) f], 1);
    }
    std::ofstream o(argv[6], std::ios::binary);
    for (long f = 0; f < frames; ++f) { o.write((const char*) &L[(size_t) f], 4); o.write((const char*) &R[(size_t) f], 4); }
    std::printf("rendered %ld frames, %zu sounds\n", frames, sounds.size());
    return 0;
}
