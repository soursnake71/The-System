#include "DSS1Plugin.h"
#include "DSS1Editor.h"
#include "BinaryData.h"

DSS1Processor::DSS1Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)
                                      .withInput("Sampling input", juce::AudioChannelSet::stereo(), false)) {
    loadSavedRoms();
}

bool DSS1Processor::isBusesLayoutSupported(const BusesLayout& l) const {
    if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    auto in = l.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void DSS1Processor::prepareToPlay(double sr, int block) {
    std::lock_guard<std::mutex> g(lock);
    inMono.assign((size_t)juce::jmax(block, 4096), 0.f);
    // the machine keeps running across a host's sample-rate change: only the audio side is prepared again
    dss.fs = sr; dss.M.prepare(sr); dss.R.prepare(sr, juce::jmax(block, 4096)); if (!prepared) dss.R.defaults();
    dss.aux.assign((size_t)juce::jmax(block, 4096), 0); dss.bL.assign(dss.aux.size(), 0); dss.bR.assign(dss.aux.size(), 0);
    prepared = true;
}

void DSS1Processor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    const int n = buf.getNumSamples();
    std::lock_guard<std::mutex> g(lock);   // the editor only holds it for a copy
    if (!dss.M.romsLoaded) { buf.clear(); midi.clear(); return; }
    // host MIDI into the DSS-1's MIDI IN
    for (const auto m : midi) { auto msg = m.getMessage(); dss.midiIn(msg.getRawData(), msg.getRawDataSize()); }
    midi.clear();
    const int nin = getTotalNumInputChannels();
    if ((int)inMono.size() < n) inMono.resize((size_t)n);
    for (int i = 0; i < n; i++) { float s = 0; for (int c = 0; c < nin; c++) s += buf.getReadPointer(c)[i]; inMono[(size_t)i] = nin ? s / (float)nin : 0.f; }
    dss.master = volume * volume * 1.2f;
    float* L = buf.getWritePointer(0); float* R = buf.getNumChannels() > 1 ? buf.getWritePointer(1) : L;
    int done = 0;
    while (done < n) { int c = juce::jmin(n - done, 1024); dss.process(L + done, R + done, nin ? inMono.data() + done : nullptr, c); done += c; }
    if (autoPresets) {
        sinceBoot += n / dss.fs;
        if (sinceBoot > 7.0) { autoPresets = false; if (!dss.M.disk.present) { insertPresetsLocked(dss); dss.loadSystem(0); } }
    }
    // what the machine sent, out to the host
    if (!dss.midiOut.empty()) {
        std::vector<uint8_t>& o = dss.midiOut;
        size_t i = 0;
        while (i < o.size()) {
            uint8_t s = o[i];
            if (s == 0xF0) { size_t j = i; while (j < o.size() && o[j] != 0xF7) j++; if (j == o.size()) break; midi.addEvent(juce::MidiMessage::createSysExMessage(o.data() + i + 1, (int)(j - i - 1)), 0); i = j + 1; continue; }
            if (!(s & 0x80)) { i++; continue; }
            int len = (s & 0xF0) == 0xC0 || (s & 0xF0) == 0xD0 ? 2 : (s >= 0xF8 ? 1 : 3);
            if (i + (size_t)len > o.size()) break;
            midi.addEvent(o.data() + i, len, 0); i += (size_t)len;
        }
        o.erase(o.begin(), o.begin() + (long)i);
    }
}

void DSS1Processor::insertPresetsLocked(dss::Dss1& d) { d.M.disk.insert((const uint8_t*)BinaryData::OMEGA_img, (size_t)BinaryData::OMEGA_imgSize); diskName = "Omega presets"; }

// ---- ROMs ----
static bool romSetFrom(std::map<juce::String, std::map<int, juce::MemoryBlock>>& sets, const juce::String& name, const juce::MemoryBlock& data) {
    auto n = name.toLowerCase().fromLastOccurrenceOf("/", false, false);
    int ic = n.contains("ic12") ? 12 : n.contains("ic15") ? 15 : n.contains("ic18") ? 18 : n.contains("ic19") ? 19 : 0;
    if (!ic) return false;
    juce::String v = "xx";
    int at = n.indexOf("860"); if (at >= 0 && n.length() >= at + 6) v = n.substring(at + 4, at + 6);
    sets[v][ic] = data; return true;
}
juce::String DSS1Processor::loadRomFiles(const juce::Array<juce::File>& files) {
    std::map<juce::String, std::map<int, juce::MemoryBlock>> sets;
    for (auto& f : files) {
        if (f.hasFileExtension("zip")) {
            juce::ZipFile z(f);
            for (int i = 0; i < z.getNumEntries(); i++) {
                std::unique_ptr<juce::InputStream> s(z.createStreamForEntry(i)); if (!s) continue;
                juce::MemoryBlock mb; s->readIntoMemoryBlock(mb); romSetFrom(sets, z.getEntry(i)->filename, mb);
            }
        } else { juce::MemoryBlock mb; f.loadFileAsData(mb); romSetFrom(sets, f.getFileName(), mb); }
    }
    int got = 0;
    for (auto& [v, s] : sets) {
        if (s[12].getSize() < 0x2000 || s[15].getSize() < 0x4000 || s[18].getSize() < 0x8000 || s[19].getSize() < 0x8000) continue;
        std::vector<uint8_t> b(0x16000);
        std::memcpy(b.data(), s[19].getData(), 0x8000); std::memcpy(b.data() + 0x8000, s[18].getData(), 0x8000);
        std::memcpy(b.data() + 0x10000, s[12].getData(), 0x2000); std::memcpy(b.data() + 0x12000, s[15].getData(), 0x4000);
        dataDir().createDirectory();
        dataDir().getChildFile("os" + v + ".bin").replaceWithData(b.data(), b.size());
        got++;
    }
    if (!got) return "No complete DSS-1 ROM set (IC12, IC15, IC18, IC19) in those files";
    loadSavedRoms();
    if (!versions.isEmpty()) useVersion(versions[versions.size() - 1]);
    return "Firmware loaded: OS " + versions.joinIntoString(", ");
}
void DSS1Processor::loadSavedRoms() {
    versions.clear(); romSets.clear();
    for (auto& f : dataDir().findChildFiles(juce::File::findFiles, false, "os*.bin")) {
        juce::MemoryBlock mb; f.loadFileAsData(mb); if (mb.getSize() < 0x16000) continue;
        auto v = f.getFileNameWithoutExtension().substring(2);
        romSets[v].assign((const uint8_t*)mb.getData(), (const uint8_t*)mb.getData() + 0x16000); versions.add(v);
    }
    versions.sort(false);
    if (!versions.isEmpty() && currentVersion.isEmpty()) {
        auto saved = dataDir().getChildFile("version.txt").loadFileAsString().trim();
        useVersion(versions.contains(saved) ? saved : versions[versions.size() - 1]);
    }
}
void DSS1Processor::useVersion(const juce::String& v) {
    auto it = romSets.find(v); if (it == romSets.end()) return;
    currentVersion = v; dataDir().getChildFile("version.txt").replaceWithText(v);
    const uint8_t* b = it->second.data();
    with([&](dss::Dss1& d) { d.loadRoms(b, b + 0x8000, b + 0x10000, b + 0x12000); });
    sinceBoot = 0;
}

// ---- state: the whole machine (RAM, sample memory, disk) and the fold-out ----
void DSS1Processor::getStateInformation(juce::MemoryBlock& out) {
    std::vector<uint8_t> v; with([&](dss::Dss1& d) { if (d.M.romsLoaded) v = d.save(); });
    juce::MemoryOutputStream s(out, false);
    s.writeString("OMEGADSS1"); s.writeString(currentVersion); s.writeFloat(volume);
    for (float x : sliders) s.writeFloat(x);
    s.writeInt((int)v.size()); if (!v.empty()) s.write(v.data(), v.size());
}
void DSS1Processor::setStateInformation(const void* data, int size) {
    juce::MemoryInputStream s(data, (size_t)size, false);
    if (s.readString() != "OMEGADSS1") return;
    auto v = s.readString(); volume = s.readFloat();
    for (float& x : sliders) x = s.readFloat();
    if (v.isNotEmpty() && versions.contains(v)) useVersion(v);
    int n = s.readInt(); if (n <= 0 || n > 64 * 1024 * 1024) return;
    autoPresets = false;   // a saved machine has its own sounds
    std::vector<uint8_t> b((size_t)n); s.read(b.data(), n);
    with([&](dss::Dss1& d) { if (d.M.romsLoaded) d.load(b.data(), b.size()); for (int i = 1; i < 4; i++) d.M.analogIn[i + 1] = sliders[i]; });
}

juce::AudioProcessorEditor* DSS1Processor::createEditor() { return new DSS1Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DSS1Processor(); }
