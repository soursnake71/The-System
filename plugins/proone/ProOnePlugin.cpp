#include "ProOnePlugin.h"
#include "ProOneEditor.h"

namespace proone {

static juce::StringArray choicesOf(int i) { return juce::StringArray::fromTokens(juce::CharPointer_UTF8(PDEFS[i].choices), "|", ""); }

juce::String fmtVal(int i, double v) {
    const auto& d = PDEFS[i];
    if (d.choices[0]) { auto c = choicesOf(i); const int k = juce::jlimit(0, c.size() - 1, (int) std::lround(v - d.min)); return c[k]; }
    const juce::String id(d.id);
    if (id == "bpm") return juce::String(v, 1) + " BPM";
    if (id == "bendRng") return juce::String((int) std::lround(v)) + " st";
    if (id == "arpOct") return juce::String((int) std::lround(v)) + " oct";
    if (id == "swing") return juce::String((int) std::lround(v * 100)) + "%";
    return juce::String(v * 10, 1);
}
const juce::StringArray& categories() {
    static juce::StringArray c = [] { juce::StringArray a; a.add("All"); for (int i = 0; i < kPresets; i++) a.addIfNotAlreadyThere(juce::CharPointer_UTF8(PRESETS[i].cat)); return a; }();
    return c;
}

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int i = 0; i < NP; ++i) {
        const auto& d = PDEFS[i];
        const juce::ParameterID id { d.id, 1 };
        if (d.choices[0]) l.add(std::make_unique<juce::AudioParameterChoice>(id, d.name, choicesOf(i), (int) (d.def - d.min)));
        else if (d.steps) l.add(std::make_unique<juce::AudioParameterInt>(id, d.name, (int) d.min, (int) d.max, (int) d.def,
                                juce::AudioParameterIntAttributes().withStringFromValueFunction([i](int v, int) { return fmtVal(i, v); })));
        else l.add(std::make_unique<juce::AudioParameterFloat>(id, d.name, juce::NormalisableRange<float>((float) d.min, (float) d.max), (float) d.def,
                                juce::AudioParameterFloatAttributes().withStringFromValueFunction([i](float v, int) { return fmtVal(i, v); })));
    }
    return l;
}

ProOneProcessor::ProOneProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", makeLayout()) {
    for (int i = 0; i < NP; ++i) raw[(size_t) i] = apvts.getRawParameterValue(PDEFS[i].id);
    for (auto& m : meters) m = 0;
    for (auto& k : keyLit) k = false;
    for (auto& c : ccVal) c = 0;
    ccDirty[0] = 0; ccDirty[1] = 0;
    resetCCMap();
    eng = std::make_unique<ProOne>(48000.0, juce::Random::getSystemRandom().nextInt() | 1);
    setCurrentProgram(0);
    startTimerHz(30);
}

// a controller works before anything is learned: the same map as the app
void ProOneProcessor::resetCCMap() {
    for (auto& c : ccMap) c = -1;
    ccMap[1] = -2; ccMap[5] = pid::glide; ccMap[7] = pid::vol; ccMap[71] = pid::res; ccMap[72] = pid::aR; ccMap[73] = pid::aA; ccMap[74] = pid::cut;
    ccMap[75] = pid::fenv; ccMap[76] = pid::lfoRate; ccMap[77] = pid::lfoAmt; ccMap[78] = pid::fD; ccMap[79] = pid::aD; ccMap[80] = pid::mixA;
    ccMap[81] = pid::mixB; ccMap[82] = pid::mixN; ccMap[83] = pid::aPW; ccMap[84] = pid::bPW; ccMap[85] = pid::bFreq; ccMap[91] = pid::synRev;
    ccMap[94] = pid::synDly; ccMap[93] = pid::dlyFb;
}

void ProOneProcessor::setParam(int i, double v) {
    if (auto* p = param(i)) p->setValueNotifyingHost(p->convertTo0to1((float) juce::jlimit(PDEFS[i].min, PDEFS[i].max, v)));
}

void ProOneProcessor::setSeq(int i, const std::vector<Step>& s) {
    { const juce::ScopedLock l(seqLock); uiSeqs[i & 1] = s; if (uiSeqs[i & 1].size() > (size_t) MAXSTEPS) uiSeqs[i & 1].resize(MAXSTEPS); }
    { const juce::SpinLock::ScopedLockType l(xfer); const juce::ScopedLock l2(seqLock); toAudio[0] = uiSeqs[0]; toAudio[1] = uiSeqs[1]; toAudioDirty = true; }
    seqVer++;
}

void ProOneProcessor::setCurrentProgram(int i) {
    if (i < 0 || i >= kPresets) return;
    program = i;
    const auto& pr = PRESETS[i];
    for (int k = 0; k < NP; ++k) setParam(k, pr.v[k]);
    if (pr.seq1[0] || pr.seq2[0]) { setSeq(0, parseSeq(pr.seq1)); setSeq(1, parseSeq(pr.seq2)); }
    const juce::ScopedLock l(infoLock); nameShown = juce::String(i + 1).paddedLeft('0', 3) + " " + juce::String(juce::CharPointer_UTF8(pr.name));
}

void ProOneProcessor::loadUser(const juce::String& name, const juce::var& v) {
    if (auto* arr = v["v"].getArray()) for (int k = 0; k < NP && k < arr->size(); ++k) setParam(k, (double) (*arr)[k]);
    if (v.hasProperty("seq1")) { setSeq(0, parseSeq(v["seq1"].toString().toStdString())); setSeq(1, parseSeq(v["seq2"].toString().toStdString())); }
    const juce::ScopedLock l(infoLock); nameShown = name;
}
juce::var ProOneProcessor::userPreset() const {
    auto* o = new juce::DynamicObject(); juce::Array<juce::var> a; for (int k = 0; k < NP; ++k) a.add(get(k));
    o->setProperty("name", presetName()); o->setProperty("v", a);
    o->setProperty("seq1", juce::String(seqText(seq(0)))); o->setProperty("seq2", juce::String(seqText(seq(1))));
    return juce::var(o);
}

void ProOneProcessor::prepareToPlay(double sr, int) {
    auto keep = std::make_unique<ProOne>(sr, juce::Random::getSystemRandom().nextInt() | 1);
    keep->seqs[0] = seq(0); keep->seqs[1] = seq(1);
    eng = std::move(keep);
}

void ProOneProcessor::timerCallback() {
    const int prog = pendingProgram.exchange(-1);
    if (prog >= 0) setCurrentProgram(prog % kPresets);
    for (int w = 0; w < 2; ++w) {
        uint64_t bits = ccDirty[w].exchange(0);
        for (int b = 0; b < 64 && bits; ++b) {
            if (!(bits & (1ull << b))) continue;
            bits &= ~(1ull << b);
            const int cc = w * 64 + b, id = ccMap[(size_t) cc].load();
            if (id >= 0) if (auto* p = param(id)) p->setValueNotifyingHost(ccVal[(size_t) cc].load());
        }
    }
    if (fromAudioDirty.exchange(false)) {
        std::vector<Step> a, b;
        { const juce::SpinLock::ScopedLockType l(xfer); a = fromAudio[0]; b = fromAudio[1]; }
        { const juce::ScopedLock l(seqLock); uiSeqs[0] = a; uiSeqs[1] = b; }
        seqVer++;
    }
}

void ProOneProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    auto& e = *eng;
    for (int i = 0; i < NP; ++i) e.p[i] = raw[(size_t) i]->load();
    if (toAudioDirty.load()) { const juce::SpinLock::ScopedTryLockType l(xfer); if (l.isLocked()) { e.seqs[0] = toAudio[0]; e.seqs[1] = toAudio[1]; e.seqPos = -1; toAudioDirty = false; } }
    // the host's transport drives the sequencer and arpeggiator clock (and the tempo-synced delay)
    bool playing = false; double ppq = 0, bpm = e.p[pid::bpm];
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
        if (auto b = pos->getBpm()) bpm = *b;
        if (auto q = pos->getPpqPosition()) ppq = *q;
        playing = pos->getIsPlaying();
    }
    if (!playing && !e.hostSync) e.bpm = e.p[pid::bpm];
    e.setTransport(playing, ppq, bpm);
    hostPlaying = playing; bpmShown = e.bpm;
    const bool run = running.load();
    if (run != wasRunning) { e.run(run); wasRunning = run; }
    if (panicReq.exchange(false)) { e.allOff(); for (auto& k : keyLit) k = false; }
    if (wheelDirty.exchange(false)) e.setWheel(wheelUI.load());
    if (bendDirty.exchange(false)) e.setBend(bendUI.load());
    for (const int w = noteW.load(); noteR != w; ++noteR) {
        const auto r = noteQ[(size_t) (noteR & 255)];
        if (r.vel > 0) { e.noteOn(r.n, r.vel); keyLit[(size_t) (r.n & 127)] = true; } else { e.noteOff(r.n); keyLit[(size_t) (r.n & 127)] = false; }
    }
    float* L = buf.getWritePointer(0); float* R = buf.getNumChannels() > 1 ? buf.getWritePointer(1) : L;
    const int N = buf.getNumSamples(); int at = 0;
    for (const auto meta : midi) {
        const int pos = juce::jlimit(0, N, meta.samplePosition);
        if (pos > at) { e.render(L, R, at, pos - at); at = pos; }
        const auto m = meta.getMessage();
        if (m.isNoteOn()) { const int n = m.getNoteNumber(); sustained[(size_t) n] = false; heldMidi[(size_t) n] = true; e.noteOn(n, m.getVelocity()); keyLit[(size_t) n] = true; }
        else if (m.isNoteOff()) { const int n = m.getNoteNumber(); heldMidi[(size_t) n] = false; if (sustain) sustained[(size_t) n] = true; else { e.noteOff(n); keyLit[(size_t) n] = false; } }
        else if (m.isPitchWheel()) e.setBend((m.getPitchWheelValue() - 8192) / 8192.0);
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { e.allOff(); for (auto& k : keyLit) k = false; }
        else if (m.isProgramChange()) pendingProgram = bankMsb.load() * 128 + m.getProgramChangeNumber();
        else if (m.isController()) {
            const int cc = m.getControllerNumber(), v = m.getControllerValue();
            if (cc == 0) bankMsb = v;
            else if (cc == 64) {
                sustain = v >= 64;
                if (!sustain) for (int n = 0; n < 128; ++n) if (sustained[(size_t) n]) { sustained[(size_t) n] = false; if (!heldMidi[(size_t) n]) { e.noteOff(n); keyLit[(size_t) n] = false; } }
            } else {
                const int lp = learnParam.load();
                if (lp >= 0 && cc < 120) { for (auto& c : ccMap) if (c.load() == lp) c = -1; ccMap[(size_t) cc] = lp; learnParam = -1; }
                const int id = ccMap[(size_t) cc].load();
                if (id == -2) e.setWheel(v / 127.0);
                else if (id >= 0) { ccVal[(size_t) cc] = v / 127.0f; ccDirty[cc >> 6] |= (1ull << (cc & 63)); }
            }
        }
    }
    if (at < N) e.render(L, R, at, N - at);
    for (int c = 2; c < buf.getNumChannels(); ++c) buf.clear(c, 0, N);
    // what the editor shows
    gateLed = e.gateLed;
    seqPos = e.patterned() ? e.seqPos : -1;
    for (int k = 0; k < 5; ++k) { meters[(size_t) k] = std::max(meters[(size_t) k].load() * .8f, (float) e.meter[k]); e.meter[k] = 0; }
    bool rec = false;
    for (int k = 0; k < e.nEvents; ++k) if (e.events[k].kind == 1) rec = true;
    e.nEvents = 0;
    if (rec) { const juce::SpinLock::ScopedTryLockType l(xfer); if (l.isLocked()) { fromAudio[0] = e.seqs[0]; fromAudio[1] = e.seqs[1]; fromAudioDirty = true; } }
}

void ProOneProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto st = apvts.copyState();
    juce::ValueTree x("EXTRA");
    x.setProperty("seq1", juce::String(seqText(seq(0))), nullptr);
    x.setProperty("seq2", juce::String(seqText(seq(1))), nullptr);
    x.setProperty("name", presetName(), nullptr);
    x.setProperty("program", program, nullptr);
    juce::String cc; for (int i = 0; i < 128; ++i) cc << ccMap[(size_t) i].load() << ",";
    x.setProperty("cc", cc, nullptr);
    st.removeChild(st.getChildWithName("EXTRA"), nullptr); st.appendChild(x, nullptr);
    std::unique_ptr<juce::XmlElement> xml(st.createXml());
    copyXmlToBinary(*xml, dest);
}
void ProOneProcessor::setStateInformation(const void* data, int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (!xml || !xml->hasTagName(apvts.state.getType())) return;
    auto st = juce::ValueTree::fromXml(*xml);
    auto x = st.getChildWithName("EXTRA");
    apvts.replaceState(st);
    if (x.isValid()) {
        setSeq(0, parseSeq(x["seq1"].toString().toStdString())); setSeq(1, parseSeq(x["seq2"].toString().toStdString()));
        program = (int) x["program"];
        { const juce::ScopedLock l(infoLock); nameShown = x["name"].toString(); }
        auto t = juce::StringArray::fromTokens(x["cc"].toString(), ",", ""); if (t.size() >= 128) for (int i = 0; i < 128; ++i) ccMap[(size_t) i] = t[i].getIntValue();
    }
}

juce::AudioProcessorEditor* ProOneProcessor::createEditor() { return new ProOneEditor(*this); }

}  // namespace proone

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new proone::ProOneProcessor(); }
