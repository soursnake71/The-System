// TOM cartridge images: a C++ port of tom/rom.js (no JUCE). Format notes are in tom/REVERSE.md.
// A cart is two 32 KB chips (CS6, CS3). Each chip header is read a nibble at a time from the low nibble of every
// second byte: skipped nibble, 5, A, N, then per sound start (4 nibbles, words), length (4), flags (1).
// Samples are 8-bit sign/magnitude AM6070 (3-bit chord, 4-bit step).
#pragma once
#include "TomEngine.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace tom::rom {

struct Sound { std::vector<uint8_t> bytes; int flags = 0; std::string name; };
struct Cart { std::string id, name, file; bool user = false, raw = false; std::vector<Sound> sounds; };

static const char* SLOTS[16][2] = {
    {"TOMinbth", "SCI Internal"}, {"bas8bth", "SCI Basic"}, {"lat8bth", "SCI Latin"}, {"cntp7bth", "SCI Contemporary"},
    {"spef8bth", "SCI Special FX"}, {"dwrckbth", "Drumware Rock"}, {"dwtchbth", "Drumware Tech"}, {"dwpc3bth", "Drumware Perc 3"},
    {"dworcbth", "Drumware Orchestra"}, {"dwhipbth", "Drumware Hip"}, {"dw80832k+TR8OHcs3", "Drumware 808 + 808 OH"}, {"alt8bth", "Alt 8"},
    {"TR909bth", "TR-909"}, {"cr78Bbth", "CR-78 B"}, {"cr78Abth", "CR-78 A"}, {"TR606bth", "TR-606"}};
static const char* INTERNAL[8] = {"Bass", "Snare", "Tom 1", "Tom 2", "Open Hat", "Closed Hat", "Crash", "Claps"};

inline std::string lower(std::string s) { for (auto& c : s) c = (char) std::tolower((unsigned char) c); return s; }

struct Entry { int start, len, flags; };
inline bool chipHeader(const std::vector<uint8_t>& img, size_t base, std::vector<Entry>* out = nullptr) {
    auto nib = [&](size_t k) -> int { const size_t a = base + 1 + 2 * k; return a < img.size() ? (img[a] & 15) : -1; };
    if (nib(1) != 5 || nib(2) != 10) return false;
    const int n = nib(3); size_t p = 4;
    if (out) out->clear();
    for (int i = 0; i < n; ++i, p += 9) {
        auto w = [&](size_t o) { return nib(o) | nib(o + 1) << 4 | nib(o + 2) << 8 | nib(o + 3) << 12; };
        if (nib(p + 8) < 0) return false;
        if (out) out->push_back({w(p), w(p + 4), nib(p + 8)});
    }
    return true;
}
inline std::vector<Sound> parseCart(const std::vector<uint8_t>& img) {
    std::vector<Sound> sounds; std::vector<Entry> h;
    for (int chip = 0; chip < 2; ++chip) {
        const size_t base = (size_t) chip * 0x8000; if (base >= img.size()) break;
        if (!chipHeader(img, base, &h)) continue;
        for (auto& e : h) {
            const size_t word = (size_t) (e.start | (chip << 14)), a = word * 2;
            if (a >= img.size()) continue;
            const size_t len = std::min((size_t) e.len * 2, img.size() - a); if (len == 0) continue;
            size_t end = len; while (end > 8 && (img[a + end - 1] == 0 || img[a + end - 1] == 0x80)) end--;
            Sound s; s.bytes.assign(img.begin() + (long) a, img.begin() + (long) (a + std::min(len, end + 4))); s.flags = e.flags;
            sounds.push_back(std::move(s));
        }
    }
    return sounds;
}
inline std::vector<uint8_t> parseHex(const std::string& text) {
    std::map<size_t, uint8_t> data; size_t base = 0, top = 0, pos = 0;
    while (pos < text.size()) {
        size_t e = text.find('\n', pos); if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos); pos = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() < 11 || line[0] != ':') continue;
        std::vector<int> b; for (size_t i = 1; i + 1 < line.size(); i += 2) b.push_back(std::stoi(line.substr(i, 2), nullptr, 16));
        const int n = b[0], addr = b[1] << 8 | b[2], ty = b[3];
        if (ty == 0) { for (int i = 0; i < n && 4 + i < (int) b.size(); ++i) data[base + (size_t) addr + (size_t) i] = (uint8_t) b[(size_t) (4 + i)]; top = std::max(top, base + (size_t) addr + (size_t) n); }
        else if (ty == 2) base = (size_t) (b[4] << 8 | b[5]) << 4; else if (ty == 4) base = (size_t) (b[4] << 8 | b[5]) << 16; else if (ty == 1) break;
    }
    std::vector<uint8_t> r(top, 0xFF); for (auto& [k, v] : data) if (k < top) r[k] = v; return r;
}
inline std::vector<uint8_t> rawSound(const std::vector<uint8_t>& img) {
    size_t e = img.size(); while (e > 0 && (img[e - 1] == 0xFF || img[e - 1] == 0 || img[e - 1] == 0x80)) e--;
    if (e <= 32) return {};
    std::vector<uint8_t> r(img.begin(), img.begin() + (long) std::min(img.size(), e + 4)); r.resize(e + 4, 0); return r;
}
inline bool isFirmware(const std::string& lb, const std::vector<uint8_t>& img) { return lb == "tomv16" || (img.size() == 0x4000 && img[0] == 0xED && img[1] == 0x56); }

/* files: name -> bytes (zips already unpacked). names: optional user names {cartId: {cartName, soundNames...}} */
inline std::vector<Cart> build(const std::map<std::string, std::vector<uint8_t>>& files, const std::map<std::string, std::vector<std::string>>& names = {}) {
    std::map<std::string, std::string> known; for (auto& s : SLOTS) known[lower(s[0])] = s[1]; known["dw80832k"] = "Drumware 808"; known["tr8ohcs3"] = "808 Open Hat";
    std::vector<Cart> carts; struct Raw { std::string key, name; std::vector<uint8_t> bytes; }; std::vector<Raw> raws;
    auto add = [&](const std::string& id, const std::string& name, const std::string& file, const std::vector<uint8_t>& img) {
        auto sounds = parseCart(img); if (sounds.empty()) return false;
        Cart c; c.id = id; c.name = name; c.file = file;
        auto nm = names.find(id); if (nm != names.end() && !nm->second.empty()) { c.name = nm->second[0]; c.user = true; }
        for (size_t i = 0; i < sounds.size() && i < 8; ++i) {
            sounds[i].name = (nm != names.end() && nm->second.size() > i + 1) ? nm->second[i + 1] : file == "TOMinbth" ? INTERNAL[i] : "Sound " + std::to_string(i + 1);
            c.sounds.push_back(sounds[i]);
        }
        carts.push_back(std::move(c)); return true;
    };
    struct Img { std::string key, base, lb; std::vector<uint8_t> img; std::string paired; };
    std::vector<Img> imgs;
    auto stripExt = [](const std::string& n) { const auto d = n.find_last_of('.'); return d == std::string::npos ? n : n.substr(0, d); };
    for (auto& [k, v] : files) {
        const std::string name = k.substr(k.find_last_of("/\\") + 1), ext = lower(name.substr(name.find_last_of('.') + 1));
        if (k == "__meta.json" || ext == "txt" || ext == "bat" || ext == "md" || ext == "pdf" || ext == "jpg" || ext == "png") continue;
        std::vector<uint8_t> img = ext == "hex" ? parseHex(std::string(v.begin(), v.end())) : v;
        const std::string base = stripExt(name), lb = lower(base);
        if (isFirmware(lb, img)) continue;
        imgs.push_back({k, base, lb, std::move(img), ""});
    }
    // separate chip dumps of one cart: ...cs6 / ...cs3 or ...i610 / ...i611
    auto chipTag = [](const std::string& lb, bool& hi) -> std::string {
        static const char* tags[4] = {"cs6", "cs3", "i610", "i611"};
        for (int t = 0; t < 4; ++t) { const std::string g = tags[t]; if (lb.size() > g.size() && lb.compare(lb.size() - g.size(), g.size(), g) == 0) {
            hi = t == 1 || t == 3; std::string r = lb.substr(0, lb.size() - g.size()); while (!r.empty() && (r.back() == '_' || r.back() == '-' || r.back() == ' ' || r.back() == '.')) r.pop_back(); return r; } }
        return "";
    };
    std::map<std::string, std::pair<Img*, Img*>> pairs;
    for (auto& x : imgs) { bool hi = false; const std::string root = x.img.size() <= 0x8000 && !known.count(x.lb) ? chipTag(x.lb, hi) : ""; if (root.empty()) continue;
        auto& pr = pairs[root]; (hi ? pr.second : pr.first) = &x; x.paired = root; }
    for (auto& [root, pr] : pairs) {
        std::vector<uint8_t> img(0x10000, 0xFF);
        if (pr.first) std::copy_n(pr.first->img.begin(), std::min<size_t>(0x8000, pr.first->img.size()), img.begin());
        if (pr.second) std::copy_n(pr.second->img.begin(), std::min<size_t>(0x8000, pr.second->img.size()), img.begin() + 0x8000);
        const std::string nm = known.count(root) ? known[root] : root;
        if (!add("pair:" + root, nm, root, img)) { if (pr.first) pr.first->paired.clear(); if (pr.second) pr.second->paired.clear(); }
    }
    for (auto& x : imgs) {
        if (!x.paired.empty()) continue;
        const auto& img = x.img;
        if (img.size() >= 0x20000 && img.size() % 0x10000 == 0) {
            const bool t16 = x.lb == "tom16" && img.size() == 0x100000;
            for (size_t s = 0; s < img.size() / 0x10000; ++s) {
                std::vector<uint8_t> c(img.begin() + (long) (s * 0x10000), img.begin() + (long) ((s + 1) * 0x10000));
                if (t16 && s == 10) { add(x.key + "#10a", "Drumware 808", "dw80832k", std::vector<uint8_t>(c.begin(), c.begin() + 0x8000)); add(x.key + "#10b", "808 Open Hat", "TR8OHcs3", std::vector<uint8_t>(c.begin() + 0x8000, c.end())); continue; }
                add(x.key + "#" + std::to_string(s), t16 ? SLOTS[s][1] : x.base + " #" + std::to_string(s + 1), t16 ? SLOTS[s][0] : x.base, c);
            }
            continue;
        }
        if (chipHeader(img, 0) || chipHeader(img, 0x8000)) { add(x.key, known.count(x.lb) ? known[x.lb] : x.base, x.base, img); continue; }
        auto r = rawSound(img); if (!r.empty()) raws.push_back({x.key, x.base, std::move(r)});
    }
    for (size_t i = 0; i < raws.size(); i += 8) {
        Cart c; c.id = "raw:" + raws[i].key; c.name = raws.size() > 8 ? "Raw sounds " + std::to_string(i / 8 + 1) : "Raw sounds"; c.file = "raw"; c.raw = true;
        for (size_t k = i; k < raws.size() && k < i + 8; ++k) c.sounds.push_back({raws[k].bytes, 0, raws[k].name});
        carts.push_back(std::move(c));
    }
    auto order = [](const Cart& c) {
        if (c.file == "TOMinbth") return -1;
        for (int k = 0; k < 16; ++k) { const std::string f = SLOTS[k][0]; if (f == c.file || f.rfind(c.file + "+", 0) == 0 || (f.size() > c.file.size() && f.compare(f.size() - c.file.size() - 1, std::string::npos, "+" + c.file) == 0)) return k; }
        return 100 + (c.user ? 50 : 0);
    };
    std::stable_sort(carts.begin(), carts.end(), [&](const Cart& a, const Cart& b) { return order(a) < order(b); });
    std::vector<Cart> uniq; std::vector<std::string> seen;
    for (auto& c : carts) {
        std::string sig; for (auto& s : c.sounds) { sig += std::to_string(s.bytes.size()) + ":"; for (size_t k = 0; k < 24 && k < s.bytes.size(); ++k) sig += std::to_string(s.bytes[k]) + "."; sig += ","; }
        if (std::find(seen.begin(), seen.end(), sig) != seen.end()) continue;
        seen.push_back(sig); uniq.push_back(c);
    }
    return uniq;
}

// linear (-1..1) -> nearest AM6070 code
inline uint8_t encode(double x) {
    static const std::vector<int> sorted = [] { std::vector<int> s(256); for (int i = 0; i < 256; ++i) s[(size_t) i] = i; const auto& L = law(); std::stable_sort(s.begin(), s.end(), [&](int a, int b) { return L[(size_t) a] < L[(size_t) b]; }); return s; }();
    const auto& L = law(); int lo = 0, hi = 255;
    while (hi - lo > 1) { const int m = (lo + hi) >> 1; if (L[(size_t) sorted[(size_t) m]] < x) lo = m; else hi = m; }
    const int a = sorted[(size_t) lo], b = sorted[(size_t) hi];
    return (uint8_t) (std::abs(L[(size_t) a] - x) <= std::abs(L[(size_t) b] - x) ? a : b);
}
constexpr size_t CHIP_DATA = 0x8000 - 0x100;
inline std::vector<uint8_t> encodeSound(const std::vector<float>& x) {
    const size_t n = std::min(x.size(), CHIP_DATA - 8); std::vector<uint8_t> out(n + 4, 0);
    for (size_t i = 0; i < n; ++i) out[i] = encode(std::clamp((double) x[i], -1.0, 1.0));
    return out;
}
// up to 8 sounds -> 64 KB image (CS6 then CS3) with headers the firmware reads; keeps the order when a split fits
inline std::vector<uint8_t> makeCart(const std::vector<std::vector<uint8_t>>& list, bool* reordered = nullptr) {
    struct E { const std::vector<uint8_t>* b; size_t len, at = 0; };
    std::vector<E> L; for (size_t i = 0; i < list.size() && i < 8; ++i) L.push_back({&list[i], std::min(list[i].size() + (list[i].size() & 1), CHIP_DATA)});
    auto sum = [](const std::vector<E>& v) { size_t s = 0; for (auto& e : v) s += e.len; return s; };
    std::vector<E> chips[2]; bool found = false;
    for (int k = (int) L.size(); k >= 0 && !found; --k) {
        std::vector<E> a(L.begin(), L.begin() + k), b(L.begin() + k, L.end());
        if (sum(a) <= CHIP_DATA && sum(b) <= CHIP_DATA) { chips[0] = a; chips[1] = b; found = true; }
    }
    if (reordered) *reordered = !found;
    if (!found) {
        auto S = L; std::stable_sort(S.begin(), S.end(), [](const E& x, const E& y) { return x.len > y.len; });
        for (auto& e : S) { const int c = sum(chips[0]) + e.len <= CHIP_DATA ? 0 : sum(chips[1]) + e.len <= CHIP_DATA ? 1 : -1;
            if (c < 0) throw std::runtime_error("Cart full: these sounds take " + std::to_string(sum(L)) + " bytes, a cart holds " + std::to_string(2 * CHIP_DATA));
            chips[c].push_back(e); }
    }
    std::vector<uint8_t> img(0x10000, 0);
    for (int c = 0; c < 2; ++c) {
        const size_t base = (size_t) c * 0x8000; std::vector<int> nib = {0, 5, 10, (int) chips[c].size()}; size_t at = 0x100;
        for (auto& e : chips[c]) { e.at = at; at += e.len; const int w = (int) (e.at >> 1), l = (int) (e.len >> 1);
            for (int v : {w, l}) for (int k = 0; k < 4; ++k) nib.push_back(v >> (4 * k) & 15);
            nib.push_back(0); }
        for (size_t k = 0; k < nib.size(); ++k) img[base + 1 + 2 * k] = (uint8_t) nib[k];
        for (auto& e : chips[c]) std::copy_n(e.b->begin(), std::min(e.len, e.b->size()), img.begin() + (long) (base + e.at));
    }
    return img;
}

} // namespace tom::rom
