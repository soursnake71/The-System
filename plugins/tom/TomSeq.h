// TOM sequencer data for the plugin: the web app's patterns and songs (24 PPQ ticks, as the TOM runs) laid out on a
// tick timeline that follows the host's song position. Song expansion is the same as expandSong() in tom/app.js.
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace tom {

constexpr int PPQ = 24, WHOLE = PPQ * 4;          // the TOM's sequencer clock: 24 ticks a quarter, one tick = a 1/96 note
struct Ev { int t = 0, i = 0, l = 7, tn = -1, p = -1, r = -1; };     // -1 = use the kit's value
struct Pattern { int meas = 1, sigN = 4, sigD = 4; std::vector<Ev> ev; bool used = false;
    int length() const { return meas * sigN * (WHOLE / sigD); } };
struct Step { enum Kind { Pat, Start, End, Tempo, Vol, Sub } k = Pat; int n = 0, v = 0; };
struct Song { int tempo = 120, human = 0; std::vector<Step> steps; bool used = false; };
struct Project { std::vector<Pattern> patterns = std::vector<Pattern>(100); std::vector<Song> songs = std::vector<Song>(100); };

struct Segment { int pat = 0, start = 0, len = 0, vol = 7; };

inline void expandSong(const Project& pj, int n, std::vector<Step>& out, int depth = 0) {
    if (n < 0 || n >= (int) pj.songs.size() || !pj.songs[(size_t) n].used || depth > 3) return;
    const auto& st = pj.songs[(size_t) n].steps; size_t i = 0; int guard = 0;
    struct Rep { size_t at; int left; }; std::vector<Rep> stack;
    while (i < st.size() && guard++ < 20000 && out.size() < 4000) {
        const Step& x = st[i];
        if (x.k == Step::Pat || x.k == Step::Tempo || x.k == Step::Vol) out.push_back(x);
        else if (x.k == Step::Sub) expandSong(pj, x.n, out, depth + 1);
        else if (x.k == Step::Start) stack.push_back({i, -1});
        else if (x.k == Step::End && !stack.empty()) {
            auto& top = stack.back(); if (top.left < 0) top.left = std::max(1, x.n) - 1;
            if (top.left > 0) { top.left--; i = top.at + 1; continue; }
            stack.pop_back();
        }
        i++;
    }
}

class Timeline {
public:
    // mode 1 = pattern (loops), 2 = song (loops at the end)
    void build(const Project& pj, int mode, int pat, int song) {
        segs.clear(); total = 0; tempo = 0;
        auto addPat = [&](int n, int vol) { if (n < 0 || n >= (int) pj.patterns.size()) return; const auto& p = pj.patterns[(size_t) n];
            const int len = p.used ? p.length() : WHOLE; segs.push_back({n, total, len, vol}); total += len; };
        if (mode == 2) {
            std::vector<Step> flat; expandSong(pj, song, flat); int vol = 7;
            if (song >= 0 && song < (int) pj.songs.size() && pj.songs[(size_t) song].used) tempo = pj.songs[(size_t) song].tempo;
            for (auto& s : flat) { if (s.k == Step::Vol) vol = s.v; else if (s.k == Step::Pat) addPat(s.n, vol); }
        } else addPat(pat, 7);
    }
    int length() const { return total; }
    int songTempo() const { return tempo; }
    const std::vector<Segment>& segments() const { return segs; }
    // every event whose tick falls in [a, b) (a, b in ticks from the start, wrapping at the end): fn(tickFromA, ev, vol)
    void collect(const Project& pj, double a, double b, const std::function<void(double, const Ev&, int, int)>& fn) const {
        if (total <= 0 || b <= a) return;
        double base = std::floor(a / total) * total;
        for (double s = a; s < b;) {
            const double segEnd = std::min(b, base + total);
            const double la = s - base, lb = segEnd - base;
            for (auto& g : segs) {
                if (g.start + g.len <= la || g.start >= lb) continue;
                const auto& p = pj.patterns[(size_t) g.pat]; if (!p.used) continue;
                for (auto& e : p.ev) { const double t = g.start + e.t; if (e.t < g.len && t >= la && t < lb) fn(base + t - a, e, g.vol, g.pat); }
            }
            s = segEnd; base += total;
        }
    }
    // which pattern plays at tick t
    int patternAt(double t) const { if (total <= 0) return -1; const double x = std::fmod(t, (double) total); for (auto& g : segs) if (x >= g.start && x < g.start + g.len) return g.pat; return -1; }
private:
    std::vector<Segment> segs; int total = 0, tempo = 0;
};

} // namespace tom
