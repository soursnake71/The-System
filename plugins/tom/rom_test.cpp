// tom_rom_test <files...>: lists the carts TomRom.h finds, in the same form as tom/tools/romlist.mjs, plus a makeCart round trip
#include "TomRom.h"
#include <cstdio>
#include <fstream>
int main(int argc, char** argv) {
    std::map<std::string, std::vector<uint8_t>> files;
    for (int i = 1; i < argc; ++i) { std::ifstream f(argv[i], std::ios::binary); std::string n = argv[i]; files[n.substr(n.find_last_of('/') + 1)] = std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), {}); }
    auto carts = tom::rom::build(files);
    for (auto& c : carts) { std::printf("%s|", c.name.c_str()); for (auto& s : c.sounds) std::printf("%zu,", s.bytes.size()); std::printf("\n"); }
    if (!carts.empty()) {
        std::vector<std::vector<uint8_t>> l; for (auto& s : carts[0].sounds) l.push_back(s.bytes);
        auto back = tom::rom::parseCart(tom::rom::makeCart(l)); bool same = back.size() == l.size();
        for (size_t i = 0; same && i < l.size(); ++i) same = std::equal(l[i].begin(), l[i].end() - 4, back[i].bytes.begin());
        std::printf("makeCart round trip %s\n", same ? "same" : "DIFFERENT");
    }
    return 0;
}
