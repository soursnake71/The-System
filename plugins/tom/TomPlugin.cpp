#include "TomPlugin.h"
#include "TomEditor.h"

namespace tom {

static const juce::StringArray SYNCS {"free", "1/2", "1/4", "1/4d", "1/4t", "1/8", "1/8d", "1/8t", "1/16"};
static const juce::StringArray ERTYPES {"Hall", "Room", "Plate", "Random", "Gate", "Reverse"};
static juce::String pid(int pad, const char* what) { return "p" + juce::String(pad + 1) + "_" + what; }

juce::AudioProcessorValueTreeState::ParameterLayout TomProcessor::layout() {
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> v;
    auto F = [&](const String& id, const String& name, float lo, float hi, float def, float skew = 1, const String& unit = {}) {
        NormalisableRange<float> r(lo, hi); r.setSkewForCentre(skew == 1 ? (lo + hi) / 2 : skew);
        v.push_back(std::make_unique<AudioParameterFloat>(ParameterID(id, 1), name, r, def, AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([](float x, int) { return String(x, std::abs(x) >= 100 ? 0 : 2); }))); };
    auto B = [&](const String& id, const String& name, bool def) { v.push_back(std::make_unique<AudioParameterBool>(ParameterID(id, 1), name, def)); };
    auto I = [&](const String& id, const String& name, int lo, int hi, int def) { v.push_back(std::make_unique<AudioParameterInt>(ParameterID(id, 1), name, lo, hi, def)); };
    auto C = [&](const String& id, const String& name, const StringArray& c, int def) { v.push_back(std::make_unique<AudioParameterChoice>(ParameterID(id, 1), name, c, def)); };
    F("master", "Master volume", 0, 1, 0.8f);
    F("clock", "Voice clock", 18000, 32000, 25000, 1, "Hz");
    F("outFc", "Output filter", 3000, 18000, 11500, 9000, "Hz");
    F("drive", "Output drive", 0.5f, 4, 1.4f, 1.5f);
    B("circuit", "Output stage", true); B("choke", "Hat choke", true); B("revOn", "REV7 on", true); B("tcOn", "TC 2290 on", true);
    F("rv_rt", "REV7 time", 0.3f, 10, 2.2f, 2, "s"); F("rv_hf", "REV7 HF ratio", 0.1f, 1, 0.6f); F("rv_pre", "REV7 pre-delay", 0, 200, 20, 40, "ms");
    F("rv_size", "REV7 size", 0.3f, 2.4f, 1); F("rv_er", "REV7 ER level", 0, 1, 0.5f); F("rv_rev", "REV7 reverb level", 0, 1, 0.7f);
    F("rv_diff", "REV7 diffusion", 0.3f, 0.85f, 0.7f); F("rv_hpf", "REV7 high-pass", 20, 1000, 60, 150, "Hz"); F("rv_lpf", "REV7 low-pass", 2000, 14000, 9000, 7000, "Hz");
    C("rv_type", "REV7 ER type", ERTYPES, 0); B("rv_gate", "REV7 gate", false); F("rv_thr", "REV7 gate threshold", -60, 0, -30, -30, "dB");
    F("rv_hold", "REV7 gate hold", 20, 800, 180, 200, "ms"); F("rv_erScale", "REV7 ER spacing", 0.3f, 8, 1, 1.5f); F("rv_level", "REV7 return", 0, 1.5f, 0.8f);
    F("tc_timeL", "TC delay L", 1, 4000, 375, 400, "ms"); F("tc_timeR", "TC delay R", 1, 4000, 500, 400, "ms"); C("tc_sync", "TC sync", SYNCS, 6);
    F("tc_fb", "TC feedback", 0, 0.95f, 0.4f); B("tc_pp", "TC ping-pong", false); F("tc_hicut", "TC high cut", 1000, 16000, 5500, 5000, "Hz");
    F("tc_locut", "TC low cut", 20, 1000, 150, 150, "Hz"); F("tc_mdepth", "TC mod depth", 0, 10, 1.5f, 2, "ms"); F("tc_mrate", "TC mod speed", 0.05f, 5, 0.4f, 0.8f, "Hz");
    F("tc_duck", "TC dynamic", 0, 1, 0.8f); F("tc_thr", "TC duck threshold", -60, 0, -28, -30, "dB"); F("tc_release", "TC release", 10, 2000, 350, 300, "ms");
    F("tc_level", "TC return", 0, 1.5f, 0.6f);
    const auto kit = KIT_PRESETS[0];
    for (int p = 0; p < 16; ++p) {
        const String n = p < 8 ? "Pad " + String(p + 1) : "Cart pad " + String(p - 7);
        I(pid(p, "tune"), n + " tune", 0, 31, kit.pads[p].tn);
        I(pid(p, "vol"), n + " volume", 0, 7, kit.pads[p].vol);
        F(pid(p, "mix"), n + " fader", 0, 1.5f, 1);           // the mixer's channel fader: everything the pad plays, live
        C(pid(p, "pan"), n + " pan", {"L", "C", "R"}, kit.pads[p].pan);
        B(pid(p, "rev"), n + " reverse", kit.pads[p].rev);
        F(pid(p, "rs"), n + " REV7 send", 0, 1, (float) kit.pads[p].rs);
        F(pid(p, "ts"), n + " TC send", 0, 1, (float) kit.pads[p].ts);
    }
    I("midiCh", "MIDI channel (0 = omni)", 0, 16, 0);
    C("seqMode", "Sequencer", {"Off", "Pattern", "Song"}, 0);
    I("pattern", "Pattern", 0, 99, 0); I("song", "Song", 0, 99, 0);
    F("tempo", "Tempo (own clock)", 40, 240, 120, 1, "BPM");
    B("followHost", "Follow host transport", true); B("notesOut", "MIDI notes out", true);
    B("bankCh", "Banks on MIDI channels", false);
    // FX mixer: the master send into each unit (the returns are rv_level / tc_level)
    F("revSend", "REV7 send (FX mixer)", 0, 1.5f, 1); F("tcSend", "TC send (FX mixer)", 0, 1.5f, 1);
    for (int p = 0; p < 16; ++p) { const String n = p < 8 ? "Pad " + String(p + 1) : "Cart pad " + String(p - 7); B(pid(p, "mute"), n + " mute", false); B(pid(p, "solo"), n + " solo", false); }
    return {v.begin(), v.end()};
}

TomProcessor::TomProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "TOM", layout()) {
    pendingHits.reserve(512);
    for (int b = 0; b < MAXB; ++b) bankMap[(size_t) b] = b;
    loadProjectJson(juce::JSON::parse(juce::String(DEMO_PROJECT)));
    projName = "Demo patterns";
}

bool TomProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void TomProcessor::prepareToPlay(double sampleRate, int) {
    sr = sampleRate; engine = std::make_unique<Engine>(sr); first = true;
    for (int i = 0; i < MAXI; ++i) engine->setSound(i, instBytes[(size_t) i]);
    soundsPending = false;
}

void TomProcessor::setCurrentProgram(int i) {
    if (i < 0 || i >= getNumPrograms()) return;
    program = i; const auto& k = KIT_PRESETS[i];
    for (int p = 0; p < 16; ++p) {
        setValue(pid(p, "tune"), (float) k.pads[p].tn); setValue(pid(p, "vol"), (float) k.pads[p].vol); setValue(pid(p, "pan"), (float) k.pads[p].pan);
        setValue(pid(p, "rev"), k.pads[p].rev ? 1.f : 0.f); setValue(pid(p, "rs"), (float) k.pads[p].rs); setValue(pid(p, "ts"), (float) k.pads[p].ts);
    }
}
void TomProcessor::applyRevPreset(int i) {
    if (i < 0 || i >= (int) std::size(REV7_PRESETS)) return; const auto& r = REV7_PRESETS[i].p;
    setValue("rv_rt", (float) r.rt); setValue("rv_hf", (float) r.hf); setValue("rv_pre", (float) r.pre); setValue("rv_size", (float) r.size);
    setValue("rv_er", (float) r.er); setValue("rv_rev", (float) r.rev); setValue("rv_diff", (float) r.diff); setValue("rv_hpf", (float) r.hpf);
    setValue("rv_lpf", (float) r.lpf); setValue("rv_type", (float) r.type); setValue("rv_gate", r.gate ? 1.f : 0.f); setValue("rv_thr", (float) r.thr);
    setValue("rv_hold", (float) r.hold); setValue("rv_erScale", (float) r.erScale); setValue("rv_level", (float) r.level);
}
void TomProcessor::applyTcPreset(int i) {
    if (i < 0 || i >= (int) std::size(TC_PRESETS)) return; const auto& t = TC_PRESETS[i].p;
    setValue("tc_timeL", (float) t.timeL); setValue("tc_timeR", (float) t.timeR); setValue("tc_sync", (float) juce::jmax(0, SYNCS.indexOf(t.sync.empty() ? "free" : juce::String(t.sync))));
    setValue("tc_fb", (float) t.fb); setValue("tc_pp", t.pp ? 1.f : 0.f); setValue("tc_hicut", (float) t.hicut); setValue("tc_locut", (float) t.locut);
    setValue("tc_mdepth", (float) t.mdepth); setValue("tc_mrate", (float) t.mrate); setValue("tc_duck", (float) t.duck); setValue("tc_thr", (float) t.thr);
    setValue("tc_release", (float) t.release); setValue("tc_level", (float) t.level);
}

/* ---------------- carts and sounds ---------------- */
static const rom::Cart* internalOf(const std::vector<rom::Cart>& cl) {
    for (auto& c : cl) if (c.file == "TOMinbth") return &c;
    return cl.empty() ? nullptr : &cl[0];
}
void TomProcessor::rebuildCarts() {
    cartList = rom::build(files, names);
    syncBanks(); mapProjectBanks(); assignSounds();
}
// every cart gets a bank, in a fixed order kept in the state so patterns keep their sounds
void TomProcessor::syncBanks() {
    const auto* ic = internalOf(cartList);
    if (bankIds.empty()) bankIds.push_back(ic ? ic->id : std::string());
    if (ic) bankIds[0] = ic->id;
    for (auto& c : cartList) if (&c != ic && std::find(bankIds.begin(), bankIds.end(), c.id) == bankIds.end() && (int) bankIds.size() < MAXB) bankIds.push_back(c.id);
    if (padBank.load() >= numBanks()) padBank = 0;
    if (cartBank.load() < 1 || cartBank.load() >= numBanks()) cartBank = 1;
}
static const rom::Cart* cartWithId(const std::vector<rom::Cart>& cl, const std::string& id) { for (auto& c : cl) if (c.id == id) return &c; return nullptr; }
juce::String TomProcessor::bankName(int b) const {
    if (b == 0) return "Internal";
    if (b < 0 || b >= (int) bankIds.size()) return "empty";
    if (auto* c = cartWithId(cartList, bankIds[(size_t) b])) return juce::String(c->name);
    return "missing cart";
}
int TomProcessor::bankOfCart(int cartIndex) const {
    if (cartIndex < 0 || cartIndex >= (int) cartList.size()) return -1;
    const auto& id = cartList[(size_t) cartIndex].id;
    for (size_t b = 0; b < bankIds.size(); ++b) if (bankIds[b] == id) return (int) b;
    return -1;
}
int TomProcessor::cartIndex() const {
    const int b = cartBank.load(); if (b <= 0 || b >= (int) bankIds.size()) return -1;
    for (size_t i = 0; i < cartList.size(); ++i) if (cartList[i].id == bankIds[(size_t) b]) return (int) i;
    return -1;
}
void TomProcessor::setPadBank(int b) { if (b < 0 || b >= numBanks()) return; padBank = b; if (b > 0) cartBank = b; }
void TomProcessor::setInstSource(int i, const juce::String& src) { if (i < 0 || i >= MAXI) return; if (src.isEmpty()) srcMap.erase(i); else srcMap[i] = src; assignSounds(); }
// a web-app project names its banks by cart id and name: find the same carts here
void TomProcessor::mapProjectBanks() {
    for (int b = 0; b < MAXB; ++b) {
        int to = b < numBanks() ? b : -1;
        if (b == 0) to = 0;
        else if (b < (int) projBankIds.size()) {
            to = -1;
            for (size_t k = 1; k < bankIds.size(); ++k) if (bankIds[k] == projBankIds[(size_t) b]) to = (int) k;
            if (to < 0 && b < (int) projBankNames.size()) for (int k = 1; k < numBanks(); ++k) if (bankName(k) == juce::String(projBankNames[(size_t) b])) to = k;
            if (to < 0 && projBankIds[(size_t) b].empty() && b < numBanks()) to = b;
        }
        bankMap[(size_t) b] = to;
    }
}
void TomProcessor::assignSounds() {
    const auto* ic = internalOf(cartList);
    for (int i = 0; i < MAXI; ++i) {
        const rom::Sound* s = nullptr; juce::String nm;
        auto it = srcMap.find(i);
        if (it != srcMap.end()) {
            const auto src = it->second; const int k = src.lastIndexOfChar('/'); const int si = src.substring(k + 1).getIntValue();
            if (auto* c = cartWithId(cartList, src.substring(0, k).toStdString()); c && si >= 0 && si < (int) c->sounds.size()) { s = &c->sounds[(size_t) si]; nm = s->name; }
        }
        const int b = i >> 3;
        if (!s && b < numBanks()) {
            const rom::Cart* c = b == 0 ? ic : cartWithId(cartList, bankIds[(size_t) b]);
            if (c && (i & 7) < (int) c->sounds.size()) { s = &c->sounds[(size_t) (i & 7)]; nm = b == 0 || c->user || c->raw ? juce::String(s->name) : juce::String(c->name).replace("SCI ", "").replace("Drumware ", "") + " " + juce::String((i & 7) + 1); }
        }
        instBytes[(size_t) i] = s ? s->bytes : std::vector<uint8_t>{}; instNames[(size_t) i] = nm;
    }
    const juce::SpinLock::ScopedLockType l(soundLock);
    pendingSounds = instBytes; soundsPending = true;
}

juce::String TomProcessor::importAudio(const juce::String& name, juce::AudioFormatReader& r) {
    const double clock = value("clock");
    const int64_t len = juce::jmin<int64_t>(r.lengthInSamples, (int64_t) (r.sampleRate * 3));
    if (len <= 0) return {};
    juce::AudioBuffer<float> in((int) r.numChannels, (int) len); r.read(&in, 0, (int) len, 0, true, true);
    std::vector<float> mono((size_t) len);
    for (int c = 0; c < in.getNumChannels(); ++c) for (int i = 0; i < (int) len; ++i) mono[(size_t) i] += in.getSample(c, i) / (float) in.getNumChannels();
    // band-limit for the new rate, then resample to the voice clock
    for (int pass = 0; pass < 2; ++pass) { juce::IIRFilter f; f.setCoefficients(juce::IIRCoefficients::makeLowPass(r.sampleRate, juce::jmin(clock * 0.45, r.sampleRate * 0.45))); f.processSamples(mono.data(), (int) mono.size()); }
    const double ratio = r.sampleRate / clock; const int outN = (int) juce::jmin<double>((double) rom::CHIP_DATA - 8, std::floor((double) len / ratio));
    std::vector<float> out((size_t) juce::jmax(1, outN));
    juce::WindowedSincInterpolator interp; interp.process(ratio, mono.data(), out.data(), (int) out.size(), (int) mono.size(), 0);
    float pk = 0; for (float x : out) pk = juce::jmax(pk, std::abs(x));
    const float g = pk > 0 ? 0.98f / pk : 1.f; size_t e = out.size(); while (e > 1 && std::abs(out[e - 1]) * g < 0.002f) e--;
    out.resize(e); for (auto& x : out) x *= g;
    auto bytes = rom::encodeSound(out);
    // add to the newest user cart, or start one
    std::string key; int maxN = 0;
    for (auto& [k, v] : files) if (k.rfind("User cart ", 0) == 0) { const int n = juce::String(k).fromFirstOccurrenceOf("User cart ", false, false).getIntValue(); if (n > maxN) { maxN = n; key = k; } }
    std::vector<std::vector<uint8_t>> list; std::vector<std::string> nms;
    if (!key.empty()) { for (auto& s : rom::parseCart(files[key])) list.push_back(s.bytes); auto it = names.find(key); if (it != names.end()) nms.assign(it->second.begin() + 1, it->second.end()); }
    nms.resize(list.size(), "Sound");
    auto fits = [](std::vector<std::vector<uint8_t>> l) { try { rom::makeCart(l); return true; } catch (...) { return false; } };
    list.push_back(bytes); nms.push_back(name.upToLastOccurrenceOf(".", false, false).substring(0, 24).toStdString());
    if (key.empty() || list.size() > 8 || !fits(list)) { key = "User cart " + std::to_string(maxN + 1) + ".bin"; list = {bytes}; nms = {nms.back()}; }
    files[key] = rom::makeCart(list);
    std::vector<std::string> meta = {juce::String(key).upToLastOccurrenceOf(".bin", false, false).toStdString()}; meta.insert(meta.end(), nms.begin(), nms.end());
    names[key] = meta; lastUserCart = key;
    return name;
}

juce::String TomProcessor::importFiles(const juce::Array<juce::File>& list) {
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    const size_t before = cartList.size(); int sounds = 0;
    auto isAudio = [](const juce::String& n) { return n.matchesWildcard("*.wav", true) || n.matchesWildcard("*.aif*", true) || n.matchesWildcard("*.mp3", true) || n.matchesWildcard("*.flac", true) || n.matchesWildcard("*.ogg", true); };
    auto takeBytes = [&](const juce::String& name, juce::InputStream& s) {
        juce::MemoryBlock mb; s.readIntoMemoryBlock(mb);
        if (isAudio(name)) { if (auto rd = std::unique_ptr<juce::AudioFormatReader>(fm.createReaderFor(std::make_unique<juce::MemoryInputStream>(mb, true)))) { importAudio(name, *rd); sounds++; } return; }
        const auto* d = (const uint8_t*) mb.getData(); files[name.toStdString()] = std::vector<uint8_t>(d, d + mb.getSize());
    };
    for (auto& f : list) {
        if (f.hasFileExtension("zip")) {
            juce::ZipFile z(f);
            for (int i = 0; i < z.getNumEntries(); ++i) { auto* e = z.getEntry(i); if (e->filename.endsWithChar('/')) continue;
                if (std::unique_ptr<juce::InputStream> s(z.createStreamForEntry(i)); s) takeBytes(e->filename.fromLastOccurrenceOf("/", false, false), *s); }
        } else if (auto s = f.createInputStream()) takeBytes(f.getFileName(), *s);
    }
    rebuildCarts();
    if (!lastUserCart.empty()) { for (size_t c = 0; c < cartList.size(); ++c) if (cartList[c].id == lastUserCart) setPadBank(bankOfCart((int) c)); lastUserCart.clear(); }
    // keep only the files that give a cartridge (a zip often holds the same carts twice: TOM16.bin and the single images)
    for (auto it = files.begin(); it != files.end();) {
        const juce::String k(it->first), b = k.fromLastOccurrenceOf("/", false, false).upToLastOccurrenceOf(".", false, false).toLowerCase();
        bool used = false;
        for (auto& c : cartList) {
            const juce::String id(c.id);
            if (id == k || id.startsWith(k + "#")) used = true;
            else if (id.startsWith("pair:") && b.startsWith(id.substring(5))) used = true;
            else if (c.raw) for (auto& s : c.sounds) if (juce::String(s.name).toLowerCase() == b) used = true;
        }
        it = used ? std::next(it) : files.erase(it);
    }
    juce::String msg;
    const int added = (int) cartList.size() - (int) before;
    if (added > 0) msg << added << " cartridge" << (added > 1 ? "s" : "") << " added";
    if (sounds) msg << (msg.isEmpty() ? "" : ", ") << sounds << " sound" << (sounds > 1 ? "s" : "") << " converted to a user cart";
    return msg.isEmpty() ? juce::String("Nothing new in those files") : msg;
}

void TomProcessor::removeCart(int index) {
    if (index < 0 || index >= (int) cartList.size()) return;
    const auto c = cartList[(size_t) index];
    auto base = [](const std::string& k) { juce::String n = juce::String(k).fromLastOccurrenceOf("/", false, false); return n.upToLastOccurrenceOf(".", false, false).toLowerCase(); };
    if (c.id.rfind("pair:", 0) == 0) { const juce::String root(c.id.substr(5)); for (auto it = files.begin(); it != files.end();) { auto b = base(it->first); bool m = false;
            for (auto* t : {"cs6", "cs3", "i610", "i611"}) if (b.endsWith(t) && b.dropLastCharacters((int) strlen(t)).trimCharactersAtEnd("_-. ") == root) m = true;
            it = m ? files.erase(it) : std::next(it); } }
    else if (c.raw) { for (auto& s : c.sounds) for (auto it = files.begin(); it != files.end();) it = base(it->first) == juce::String(s.name).toLowerCase() ? files.erase(it) : std::next(it); }
    else { const auto key = c.id.substr(0, c.id.find('#')); files.erase(key); names.erase(key); }
    rebuildCarts();
}

juce::MemoryBlock TomProcessor::cartImage(const std::vector<int>& insts, juce::String& err) const {
    std::vector<std::vector<uint8_t>> l; for (int i : insts) if (instHasSound(i)) l.push_back(instBytes[(size_t) i]);
    if (l.empty()) { err = "No sounds on those pads"; return {}; }
    try { auto img = rom::makeCart(l); return juce::MemoryBlock(img.data(), img.size()); } catch (std::exception& e) { err = e.what(); return {}; }
}
juce::MemoryBlock TomProcessor::cartImageOf(int cart, juce::String& err) const {
    if (cart < 0 || cart >= (int) cartList.size()) { err = "No cartridge"; return {}; }
    std::vector<std::vector<uint8_t>> l; for (auto& s : cartList[(size_t) cart].sounds) l.push_back(s.bytes);
    try { auto img = rom::makeCart(l); return juce::MemoryBlock(img.data(), img.size()); } catch (std::exception& e) { err = e.what(); return {}; }
}

/* ---------------- sequencer ---------------- */
void TomProcessor::loadProjectJson(const juce::var& v) {
    Project p;
    // projects saved before the sequencer ran at 24 PPQ kept 96 ticks a quarter
    const bool old96 = (int) v.getProperty("tpq", 96) != 24;
    if (auto* pats = v["patterns"].getArray()) for (int i = 0; i < juce::jmin(100, pats->size()); ++i) {
        const auto& x = (*pats)[i]; if (!x.isObject()) continue;
        auto& P = p.patterns[(size_t) i]; P.used = true; P.meas = juce::jlimit(1, 99, (int) x["meas"]);
        if (auto* s = x["sig"].getArray(); s && s->size() == 2) { P.sigN = juce::jlimit(1, 16, (int) (*s)[0]); P.sigD = juce::jlimit(1, 16, (int) (*s)[1]); }
        if (auto* ev = x["ev"].getArray()) for (auto& e : *ev) {
            Ev q; q.t = old96 ? (int) std::lround((double) e["t"] / 4) : (int) e["t"]; q.i = juce::jlimit(0, MAXI - 1, (int) e["i"]); q.l = e.hasProperty("l") ? juce::jlimit(0, 7, (int) e["l"]) : 7;
            if (e.hasProperty("tn")) q.tn = (int) e["tn"]; if (e.hasProperty("p")) q.p = (int) e["p"]; if (e.hasProperty("r")) q.r = (bool) e["r"] ? 1 : 0;
            P.ev.push_back(q);
        }
        std::sort(P.ev.begin(), P.ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    }
    if (auto* songs = v["songs"].getArray()) for (int i = 0; i < juce::jmin(100, songs->size()); ++i) {
        const auto& x = (*songs)[i]; if (!x.isObject()) continue;
        auto& S = p.songs[(size_t) i]; S.used = true; S.tempo = x.hasProperty("tempo") ? (int) x["tempo"] : 120; S.human = (int) x["human"];
        if (auto* st = x["steps"].getArray()) for (auto& s : *st) {
            Step q; const auto k = s["k"].toString();
            q.k = k == "p" ? Step::Pat : k == "start" ? Step::Start : k == "end" ? Step::End : k == "tempo" ? Step::Tempo : k == "vol" ? Step::Vol : Step::Sub;
            q.n = (int) s["n"]; q.v = (int) s["v"]; S.steps.push_back(q);
        }
    }
    // a full web-app project also carries its kit, tempo and pad sounds
    if (auto* kit = v["kit"].getArray()) for (int i = 0; i < juce::jmin(MAXI, kit->size()); ++i) {
        const auto& k = (*kit)[i]; if (!k.isObject()) continue;
        if (k.hasProperty("src") && k["src"].toString().isNotEmpty()) srcMap[i] = k["src"].toString();
        if (i >= 16) continue;
        if (k.hasProperty("tn")) setValue(pid(i, "tune"), (float) (int) k["tn"]); if (k.hasProperty("vol")) setValue(pid(i, "vol"), (float) (int) k["vol"]);
        if (k.hasProperty("pan")) setValue(pid(i, "pan"), (float) (int) k["pan"]); if (k.hasProperty("rev")) setValue(pid(i, "rev"), (bool) k["rev"] ? 1.f : 0.f);
        if (k.hasProperty("rs")) setValue(pid(i, "rs"), (float) (double) k["rs"]); if (k.hasProperty("ts")) setValue(pid(i, "ts"), (float) (double) k["ts"]);
    }
    if (v.hasProperty("tempo")) setValue("tempo", (float) (double) v["tempo"]);
    // the banks the project was made with (projects from before banks had one cart on pads 9-16)
    projBankIds.clear(); projBankNames.clear();
    if (auto* b = v["banks"].getArray()) for (auto& x : *b) projBankIds.push_back(x.toString().toStdString());
    else if (v.hasProperty("cartId")) projBankIds = {std::string(), v["cartId"].toString().toStdString()};
    if (auto* b = v["bankNames"].getArray()) for (auto& x : *b) projBankNames.push_back(x.toString().toStdString());
    mapProjectBanks();
    { const juce::SpinLock::ScopedLockType l(seqLock); proj = std::move(p); }
    if (v.hasProperty("kit")) assignSounds();
    rebuildTimeline();
}
juce::String TomProcessor::loadProject(const juce::File& f) {
    const auto v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject() || !v.hasProperty("patterns")) return "Not a TOM project file";
    loadProjectJson(v); projName = f.getFileNameWithoutExtension(); projJson = juce::JSON::toString(v, true);
    return {};
}
void TomProcessor::rebuildTimeline() {
    const juce::SpinLock::ScopedLockType l(seqLock);
    timeline.build(proj, (int) value("seqMode"), (int) value("pattern"), (int) value("song"));
    timelineDirty = false;
}

/* ---------------- audio ---------------- */
Hit TomProcessor::makeHit(int inst, int l, int tn, int p, int r) const {
    const int pad = paramPad(inst);
    Hit h; h.i = inst;
    h.l = l >= 0 ? l : (int) value(pid(pad, "vol"));
    h.tn = tn >= 0 ? tn : (int) value(pid(pad, "tune"));
    h.p = p >= 0 ? p : (int) value(pid(pad, "pan"));
    h.r = r >= 0 ? r != 0 : value(pid(pad, "rev")) > 0.5f;
    h.rs = value(pid(pad, "rs")); h.ts = value(pid(pad, "ts"));
    return h;
}
bool TomProcessor::isMuted(int inst) const {
    const int pp = paramPad(inst);
    if (value(pid(pp, "mute")) > 0.5f) return true;
    bool anySolo = false; for (int k = 0; k < 16 && !anySolo; ++k) anySolo = value(pid(k, "solo")) > 0.5f;
    return anySolo && value(pid(pp, "solo")) <= 0.5f;
}
void TomProcessor::play(int inst, const Hit& h, int offset, juce::MidiBuffer& out) {
    if (isMuted(inst)) return;
    pendingHits.push_back({offset, h});
    if (value("notesOut") > 0.5f) {
        // banks on channels: bank n goes out on channel n + 1
        const int ch = value("bankCh") > 0.5f ? juce::jlimit(1, 16, (inst >> 3) + 1) : (int) value("midiCh") == 0 ? 10 : (int) value("midiCh");
        const int note = OUT_NOTE[paramPad(inst)];
        out.addEvent(juce::MidiMessage::noteOn(ch, note, (juce::uint8) juce::jmin(127, (h.l + 1) * 16 - 1)), offset);
        out.addEvent(juce::MidiMessage::noteOff(ch, note), offset + 1);
    }
}
void TomProcessor::midiIn(const juce::MidiMessage& m, int offset, juce::MidiBuffer& out) {
    const int ch = (int) value("midiCh");
    const bool byCh = value("bankCh") > 0.5f && (m.isNoteOn() || m.isNoteOff());
    if (ch > 0 && m.getChannel() != ch && !m.isSysEx() && !byCh) return;
    const int cur = currentPad.load(), curP = paramPad(cur);
    if (m.isNoteOn()) {
        const int n = m.getNoteNumber(); int l = (m.getVelocity() >> 4) & 7; if (l < 7) l++;     // firmware 0x2367
        if (NOTE_MAP[n] >= 0) {
            // firmware voices 0-7 are the internal set, 8-15 the cartridge bank (or bank n on channel n + 1)
            const int v = NOTE_MAP[n], b = byCh ? m.getChannel() - 1 : v < 8 ? 0 : cartBank.load(), i = byCh ? b * 8 + (v & 7) : v < 8 ? v : b * 8 + (v - 8);
            if (b < numBanks()) { currentPad = i; play(i, makeHit(i, l), offset, out); }
            return; }
        if (n == 61) { setValue(pid(curP, "rev"), value(pid(curP, "rev")) > 0.5f ? 0.f : 1.f); return; }
        if (n >= 62 && n <= 64) { setValue(pid(curP, "pan"), (float) (n - 62)); return; }
        if (n >= 65 && n <= 96) { play(cur, makeHit(cur, l, n - 65), offset, out); return; }
    } else if (m.isPitchWheel()) setValue(pid(curP, "tune"), (float) juce::jlimit(0, 31, (int) std::lround(m.getPitchWheelValue() / 16383.0 * 31)));
    else if (m.isProgramChange()) { setValue("pattern", (float) (m.getProgramChangeNumber() % 100)); timelineDirty = true; }
    else if (m.isController()) {
        if (m.getControllerNumber() == 0 || m.getControllerNumber() == 32) setPadBank(m.getControllerValue());      // bank select
        else if (m.getControllerNumber() == 7) setValue("master", m.getControllerValue() / 127.f);
        else if (m.getControllerNumber() == 120 || m.getControllerNumber() == 123) { if (engine) engine->panic(); }
    }
}
static bool same(const EngineParams& a, const EngineParams& b) { return a.revSend == b.revSend && a.tcSend == b.tcSend && a.clock == b.clock && a.master == b.master && a.outFc == b.outFc && a.circuit == b.circuit && a.drive == b.drive && a.choke == b.choke && a.revOn == b.revOn && a.tcOn == b.tcOn; }
static bool same(const RevParams& a, const RevParams& b) { return a.rt == b.rt && a.hf == b.hf && a.pre == b.pre && a.size == b.size && a.er == b.er && a.rev == b.rev && a.type == b.type && a.diff == b.diff && a.hpf == b.hpf && a.lpf == b.lpf && a.gate == b.gate && a.thr == b.thr && a.hold == b.hold && a.erScale == b.erScale && a.level == b.level; }
static bool same(const TcParams& a, const TcParams& b) { return a.timeL == b.timeL && a.timeR == b.timeR && a.sync == b.sync && a.fb == b.fb && a.pp == b.pp && a.hicut == b.hicut && a.locut == b.locut && a.mdepth == b.mdepth && a.mrate == b.mrate && a.duck == b.duck && a.thr == b.thr && a.release == b.release && a.level == b.level && a.bpm == b.bpm; }

void TomProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    const int N = buf.getNumSamples();
    if (!engine) { buf.clear(); return; }
    if (soundsPending.load()) { const juce::SpinLock::ScopedTryLockType l(soundLock); if (l.isLocked()) { for (int i = 0; i < MAXI; ++i) engine->setSound(i, std::move(pendingSounds[(size_t) i])); soundsPending = false; } }

    // transport
    double bpm = value("tempo"), hostTicks = -1; bool hostPlaying = false;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
        if (auto b = pos->getBpm()) bpm = *b;
        hostPlaying = pos->getIsPlaying();
        if (auto q = pos->getPpqPosition()) hostTicks = *q * PPQ;
    }
    const bool follow = value("followHost") > 0.5f && hostPlaying && hostTicks >= 0;
    if (!follow && value("seqMode") > 1.5f) { const juce::SpinLock::ScopedTryLockType l(seqLock); if (l.isLocked() && timeline.songTempo() > 0 && !hostPlaying) bpm = timeline.songTempo(); }

    // parameters -> engine
    EngineParams e; e.clock = value("clock"); e.master = value("master"); e.outFc = value("outFc"); e.circuit = value("circuit") > 0.5f; e.drive = value("drive");
    e.choke = value("choke") > 0.5f; e.revOn = value("revOn") > 0.5f; e.tcOn = value("tcOn") > 0.5f; e.revSend = value("revSend"); e.tcSend = value("tcSend");
    RevParams r; r.rt = value("rv_rt"); r.hf = value("rv_hf"); r.pre = value("rv_pre"); r.size = value("rv_size"); r.er = value("rv_er"); r.rev = value("rv_rev");
    r.type = (int) value("rv_type"); r.diff = value("rv_diff"); r.hpf = value("rv_hpf"); r.lpf = value("rv_lpf"); r.gate = value("rv_gate") > 0.5f;
    r.thr = value("rv_thr"); r.hold = value("rv_hold"); r.erScale = value("rv_erScale"); r.level = value("rv_level");
    TcParams t; t.timeL = value("tc_timeL"); t.timeR = value("tc_timeR"); { const int s = (int) value("tc_sync"); t.sync = s > 0 ? SYNCS[s].toStdString() : std::string(); }
    t.fb = value("tc_fb"); t.pp = value("tc_pp") > 0.5f; t.hicut = value("tc_hicut"); t.locut = value("tc_locut"); t.mdepth = value("tc_mdepth"); t.mrate = value("tc_mrate");
    t.duck = value("tc_duck"); t.thr = value("tc_thr"); t.release = value("tc_release"); t.level = value("tc_level"); t.bpm = std::round(bpm * 100) / 100;
    if (first || !same(e, lastE)) { engine->setParams(e); lastE = e; }
    if (first || !same(r, lastR)) { engine->setRev(r); lastR = r; }
    if (first || !same(t, lastT)) { engine->setTc(t); lastT = t; }
    // the mixer faders: pads 1-8 for the internal bank, 9-16 for every cartridge bank
    for (int p = 0; p < 16; ++p) {
        const float g = value(pid(p, "mix"));
        if (first || g != lastMix[(size_t) p]) { lastMix[(size_t) p] = g; for (int i = p < 8 ? p : 8 + (p - 8); i < MAXI; i += (p < 8 ? MAXI : 8)) engine->setGain(i, g); }
    }
    first = false;

    pendingHits.clear();
    juce::MidiBuffer out;
    // pads clicked in the editor
    for (int w = padW.load(); padR != w; ++padR) { const auto ph = padQ[(size_t) (padR & 63)]; currentPad = ph.pad; play(ph.pad, makeHit(ph.pad, ph.level), 0, out); }
    // MIDI in
    for (const auto meta : midi) midiIn(meta.getMessage(), meta.samplePosition, out);

    // sequencer
    const int mode = (int) value("seqMode");
    if (mode != lastMode || (int) value("pattern") != lastPat || (int) value("song") != lastSong) { lastMode = mode; lastPat = (int) value("pattern"); lastSong = (int) value("song"); timelineDirty = true; }
    if (mode > 0) {
        if (timelineDirty.load()) { const juce::SpinLock::ScopedTryLockType l(seqLock); if (l.isLocked()) { timeline.build(proj, mode, (int) value("pattern"), (int) value("song")); timelineDirty = false; } }
        const double perSample = bpm * PPQ / (60.0 * sr);
        double t0 = -1;
        if (follow) t0 = hostTicks;
        else if (internalPlay.load()) { if (!wasPlaying) internalTicks = 0; t0 = internalTicks; internalTicks += perSample * N; }
        wasPlaying = internalPlay.load() || follow;
        if (t0 >= 0) {
            const juce::SpinLock::ScopedTryLockType l(seqLock);
            if (l.isLocked()) {
                timeline.collect(proj, t0, t0 + perSample * N, [&](double dt, const Ev& ev, int vol, int) {
                    const int off = juce::jlimit(0, N - 1, (int) std::floor(dt / perSample));
                    int lv = ev.l; if (vol < 7) lv = (int) std::lround(lv * (vol + 1) / 8.0);
                    const int b = ev.i >> 3 < MAXB ? bankMap[(size_t) (ev.i >> 3)].load() : -1;
                    if (b < 0) return;
                    const int inst = b * 8 + (ev.i & 7);
                    play(inst, makeHit(inst, lv, ev.tn, ev.p, ev.r), off, out);
                });
                playingPattern = timeline.patternAt(t0); position = t0;
            }
        } else playingPattern = -1;
    } else { wasPlaying = false; playingPattern = -1; }

    // render between hits
    std::stable_sort(pendingHits.begin(), pendingHits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    float* L = buf.getWritePointer(0); float* R = buf.getNumChannels() > 1 ? buf.getWritePointer(1) : nullptr;
    std::array<float, 4096> tmp; int pos = 0; size_t hi = 0;
    while (pos < N) {
        while (hi < pendingHits.size() && pendingHits[hi].first <= pos) engine->start(pendingHits[hi++].second);
        const int next = hi < pendingHits.size() ? juce::jmin(N, pendingHits[hi].first) : N;
        const int len = juce::jmin(next - pos, (int) tmp.size());
        engine->render(L + pos, R ? R + pos : tmp.data(), len);
        if (!R) for (int i = 0; i < len; ++i) L[pos + i] = (L[pos + i] + tmp[(size_t) i]) * 0.5f;
        pos += len;
    }
    for (int c = 2; c < buf.getNumChannels(); ++c) buf.clear(c, 0, N);
    { uint32_t bits[8]; engine->active(bits); for (int k = 0; k < 8; ++k) activeBits[(size_t) k] = bits[k]; }
    midi.swapWith(out);
}

/* ---------------- random kit and effects ---------------- */
TomProcessor::Snapshot TomProcessor::snapshot(const juce::StringArray& prefixes, bool withSources) const {
    Snapshot s; s.valid = true;
    for (auto* prm : getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm)) {
        for (auto& pre : prefixes) if (r->getParameterID().startsWith(pre)) { s.values.push_back({r->getParameterID(), r->convertFrom0to1(r->getValue())}); break; }
    }
    if (withSources) { s.src = srcMap; s.hasSrc = true; }
    return s;
}
void TomProcessor::restore(Snapshot& s) {
    if (!s.valid) return;
    for (auto& [id, v] : s.values) setValue(id, v);
    if (s.hasSrc) { srcMap = s.src; assignSounds(); }
    s.valid = false;
}
void TomProcessor::randomKit(const RandomOpts& o) {
    if (cartList.empty()) return;
    kitUndo = snapshot({"p1_", "p2_", "p3_", "p4_", "p5_", "p6_", "p7_", "p8_", "p9_", "p10_", "p11_", "p12_", "p13_", "p14_", "p15_", "p16_"}, true);
    juce::Random rnd;
    auto ri = [&](int a, int b) { return a + rnd.nextInt(b - a + 1); };
    // every ROM sound of every loaded cart, with its pad number
    struct S { juce::String id; int k; }; std::vector<S> all;
    for (auto& c : cartList) for (size_t k = 0; k < c.sounds.size(); ++k) all.push_back({juce::String(c.id) + "/" + juce::String((int) k), (int) k});
    std::vector<int> banks; if (o.allBanks) for (int b = 0; b < numBanks(); ++b) banks.push_back(b); else banks.push_back(padBank.load());
    for (int b : banks) for (int k = 0; k < 8; ++k) {
        const int i = b * 8 + k;
        if (o.sounds && !all.empty()) {
            std::vector<const S*> same; for (auto& x : all) if (x.k == k) same.push_back(&x);
            srcMap[i] = o.roles && !same.empty() ? same[(size_t) rnd.nextInt((int) same.size())]->id : all[(size_t) rnd.nextInt((int) all.size())].id;
        }
    }
    // the kit parameters: pads 1-8 for the internal bank, 9-16 for the cartridge banks
    std::vector<int> pads; for (int b : banks) for (int k = 0; k < 8; ++k) { const int pp = paramPad(b * 8 + k); if (std::find(pads.begin(), pads.end(), pp) == pads.end()) pads.push_back(pp); }
    for (int pp : pads) {
        if (o.tune) setValue(pid(pp, "tune"), (float) juce::jlimit(0, 31, 16 + ri(-o.spread, o.spread)));
        if (o.levels) setValue(pid(pp, "vol"), (float) ri(4, 7));
        if (o.pan) setValue(pid(pp, "pan"), rnd.nextBool() ? 1.f : (rnd.nextBool() ? 0.f : 2.f));
        if (o.rev) setValue(pid(pp, "rev"), rnd.nextFloat() < 0.15f ? 1.f : 0.f);
        if (o.sends) { setValue(pid(pp, "rs"), rnd.nextFloat() < 0.6f ? rnd.nextFloat() * 0.45f : 0.f); setValue(pid(pp, "ts"), rnd.nextFloat() < 0.3f ? rnd.nextFloat() * 0.4f : 0.f); }
    }
    assignSounds();
}
void TomProcessor::randomFx() {
    fxUndo = snapshot({"rv_", "tc_", "revOn", "tcOn"}, false);
    juce::Random rnd; auto rr = [&](double a, double b) { return (float) (a + rnd.nextDouble() * (b - a)); };
    const int type = rnd.nextInt(6); const bool gate = type == ER_GATE || (type != ER_REVERSE && rnd.nextFloat() < 0.1f);
    setValue("rv_type", (float) type); setValue("rv_gate", gate ? 1.f : 0.f);
    setValue("rv_rt", rr(type == ER_ROOM ? 0.4 : 0.8, type == ER_HALL ? 5 : 3)); setValue("rv_hf", rr(0.35, 0.9)); setValue("rv_pre", rr(0, 60)); setValue("rv_size", rr(0.5, 2));
    setValue("rv_er", rr(0.2, 1)); setValue("rv_rev", rr(type == ER_REVERSE ? 0.05 : 0.4, 0.95)); setValue("rv_diff", rr(0.55, 0.8)); setValue("rv_hpf", rr(40, 200)); setValue("rv_lpf", rr(5000, 12000));
    setValue("rv_thr", rr(-40, -24)); setValue("rv_hold", rr(100, 350)); setValue("rv_erScale", type == ER_REVERSE ? rr(3, 7) : rr(0.6, 1.6)); setValue("rv_level", rr(0.5, 0.9));
    setValue("tc_sync", rnd.nextFloat() < 0.7f ? (float) (1 + rnd.nextInt(8)) : 0.f); setValue("tc_timeL", rr(20, 700)); setValue("tc_timeR", rr(20, 900));
    setValue("tc_fb", rr(0.1, 0.7)); setValue("tc_pp", rnd.nextFloat() < 0.4f ? 1.f : 0.f); setValue("tc_hicut", rr(2500, 9000)); setValue("tc_locut", rr(60, 400));
    setValue("tc_mdepth", rr(0, 3)); setValue("tc_mrate", rr(0.1, 1.5)); setValue("tc_duck", rr(0, 0.9)); setValue("tc_thr", rr(-36, -18)); setValue("tc_release", rr(100, 800)); setValue("tc_level", rr(0.35, 0.75));
    setValue("revOn", 1); setValue("tcOn", rnd.nextFloat() < 0.85f ? 1.f : 0.f);
}
bool TomProcessor::undoKit() { if (!kitUndo.valid) return false; restore(kitUndo); return true; }
bool TomProcessor::undoFx() { if (!fxUndo.valid) return false; restore(fxUndo); return true; }

/* ---------------- state ---------------- */
void TomProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto st = apvts.copyState();
    juce::ValueTree x("TOMDATA");
    x.setProperty("program", program, nullptr); x.setProperty("folded", uiFolded.load(), nullptr); x.setProperty("padBank", padBank.load(), nullptr); x.setProperty("cartBank", cartBank.load(), nullptr);
    juce::StringArray bs; for (auto& b : bankIds) bs.add(juce::String(b)); x.setProperty("banks", bs.joinIntoString("|"), nullptr);
    juce::StringArray ps; for (auto& [i, src] : srcMap) ps.add(juce::String(i) + "=" + src); x.setProperty("srcMap", ps.joinIntoString("|"), nullptr);
    x.setProperty("project", projJson, nullptr); x.setProperty("projectName", projName, nullptr);
    // imported carts and sounds travel with the song (compressed)
    juce::MemoryBlock raw; { juce::MemoryOutputStream mo(raw, false);
        mo.writeInt((int) files.size());
        for (auto& [k, v] : files) { mo.writeString(juce::String(k)); mo.writeInt((int) v.size()); mo.write(v.data(), v.size()); }
        mo.writeInt((int) names.size());
        for (auto& [k, v] : names) { mo.writeString(juce::String(k)); mo.writeInt((int) v.size()); for (auto& s : v) mo.writeString(juce::String(s)); } }
    juce::MemoryBlock z; { juce::MemoryOutputStream zo(z, false); juce::GZIPCompressorOutputStream gz(zo, 9); gz.write(raw.getData(), raw.getSize()); gz.flush(); }
    x.setProperty("roms", z.toBase64Encoding(), nullptr);
    st.appendChild(x, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary(*xml, dest);
}
void TomProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto st = juce::ValueTree::fromXml(*xml); if (!st.isValid()) return;
    auto x = st.getChildWithName("TOMDATA"); if (x.isValid()) st.removeChild(x, nullptr);
    apvts.replaceState(st);
    if (!x.isValid()) return;
    files.clear(); names.clear();
    juce::MemoryBlock z; if (z.fromBase64Encoding(x["roms"].toString()) && z.getSize() > 0) {
        juce::MemoryInputStream zi(z, false); juce::GZIPDecompressorInputStream gz(zi); juce::MemoryBlock raw; gz.readIntoMemoryBlock(raw);
        juce::MemoryInputStream in(raw, false);
        const int nf = in.readInt();
        for (int i = 0; i < nf && !in.isExhausted(); ++i) { const auto k = in.readString().toStdString(); const int n = in.readInt(); std::vector<uint8_t> v((size_t) juce::jmax(0, n)); in.read(v.data(), n); files[k] = std::move(v); }
        const int nn = in.isExhausted() ? 0 : in.readInt();
        for (int i = 0; i < nn && !in.isExhausted(); ++i) { const auto k = in.readString().toStdString(); const int n = in.readInt(); std::vector<std::string> v; for (int j = 0; j < n; ++j) v.push_back(in.readString().toStdString()); names[k] = v; }
    }
    program = (int) x["program"]; uiFolded = (bool) x.getProperty("folded", false);
    bankIds.clear(); { juce::StringArray bs; bs.addTokens(x["banks"].toString(), "|", ""); for (auto& b : bs) bankIds.push_back(b.toStdString()); }
    srcMap.clear(); { juce::StringArray ps; ps.addTokens(x["srcMap"].toString(), "|", ""); for (auto& e : ps) if (e.containsChar('=')) srcMap[e.upToFirstOccurrenceOf("=", false, false).getIntValue()] = e.fromFirstOccurrenceOf("=", false, false); }
    projJson = x["project"].toString(); projName = x["projectName"].toString();
    if (projJson.isNotEmpty()) { const auto keepSrc = srcMap; loadProjectJson(juce::JSON::parse(projJson)); srcMap = keepSrc; }
    rebuildCarts(); padBank = juce::jlimit(0, numBanks() - 1, (int) x["padBank"]); cartBank = juce::jlimit(1, juce::jmax(1, numBanks() - 1), (int) x.getProperty("cartBank", 1)); rebuildTimeline();
}

juce::AudioProcessorEditor* TomProcessor::createEditor() { return new TomEditor(*this); }

} // namespace tom

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tom::TomProcessor(); }
