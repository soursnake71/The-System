#include "S20Plugin.h"
#include "S20Editor.h"
#include <cstring>

namespace s20plug {

static constexpr int CHUNK = 1024;      // frames per s20_process call (scratch buffers are this size)
static constexpr uint32_t STATE_MAGIC = 0x53323053;   // "S20S"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100)) + "%"; });
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "volume", 1 }, "Main Volume", juce::NormalisableRange<float>(0.f, 1.f), 0.8f, pct));
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "reclevel", 1 }, "Rec Level", juce::NormalisableRange<float>(0.f, 1.f), 0.5f, pct));
    return l;
}

S20Processor::S20Processor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", makeLayout()) {
    volParam = apvts.getRawParameterValue("volume");
    recParam = apvts.getRawParameterValue("reclevel");
    formats.registerBasicFormats();
    inL.assign(CHUNK, 0.f); inR = inL; outL = inL; outR = inL;
    midiOut.assign(4096, 0);
    for (auto& h : uiHeld) h = false;
    buildMachine(simmMb.load(), true, false);
    startTimerHz(10);
}

S20Processor::~S20Processor() { stopTimer(); }

/* ---------------- the machine and jobs ---------------- */
bool S20Processor::runOnAudio(const std::function<void()>& f) {
    const juce::ScopedLock js(jobSerial);
    const bool audioLive = prepared.load() && juce::Time::getMillisecondCounter() - lastProcessMs.load() < 300;
    if (audioLive) {
        jobDone.reset();
        job.store(&f);
        if (jobDone.wait(1000)) return true;
        const std::function<void()>* expected = &f;
        if (!job.compare_exchange_strong(expected, nullptr)) { jobDone.wait(5000); return true; }   // the audio thread took it
    }
    const juce::ScopedLock l(machineLock);
    f();
    return true;
}

bool S20Processor::withMachine(const std::function<void(void*)>& f) {
    bool ran = false;
    runOnAudio([&] { if (machine) { f(machine); ran = true; } });
    return ran;
}

void S20Processor::buildMachine(int mb, bool powerOn, bool diskBeforePower) {
    if (mb != 0 && mb != 4 && mb != 16) mb = 16;
    if (inserted.load() >= 0) syncDiskBack();
    const size_t need = s20_memory_needed(mb);
    juce::HeapBlock<uint8_t> a(need + 16, true);
    auto* aligned = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(a.get()) + 15) & ~uintptr_t(15));
    void* m = s20_create(aligned, need, mb, hostRate.load());
    s20_set_fast_disk(m, fast.load() ? 1 : 0);
    s20_knob(m, S20_KNOB_MAIN_VOLUME, volParam->load());
    s20_knob(m, S20_KNOB_REC_LEVEL, recParam->load());
    auto insertInto = [&] {
        const juce::ScopedLock l(boxLock);
        const int i = inserted.load();
        if (i >= 0 && i < (int) box.size() && s20_disk_insert(m, (const uint8_t*) box[(size_t) i].image.getData(), box[(size_t) i].image.getSize(), box[(size_t) i].protect ? 1 : 0) != 0)
            inserted = -1;
    };
    if (diskBeforePower) insertInto();
    if (powerOn) s20_power(m, 1);
    if (!diskBeforePower) insertInto();
    runOnAudio([&] {
        std::swap(arena, a); machine = m; arenaBytes = need;
        lastVol = lastRec = -1;
        publishPanel(m);
    });
    simmMb = mb; powered = powerOn;
    ++boxVersion;
    // the old arena (now in a) is freed here, on this thread
}

void S20Processor::setPower(bool on) {
    if (inserted.load() >= 0) syncDiskBack();
    // power on = the boot sequence with RAM cleared; the disk stays in the drive (an ALL file on it autoloads)
    withMachine([&](void* m) {
        s20_power(m, 0);
        if (on) s20_power(m, 1);
        publishPanel(m);
    });
    powered = on;
    releaseAllKeys();
}

void S20Processor::setSimm(int mb) { if (mb != simmMb.load()) buildMachine(mb, powered.load(), true); }

void S20Processor::setFastDisk(bool on) { fast = on; withMachine([&](void* m) { s20_set_fast_disk(m, on ? 1 : 0); }); }

/* ---------------- keys ---------------- */
void S20Processor::keyEvent(int key, bool down) {
    if (key < 0 || key >= S20K_COUNT) return;
    uiHeld[(size_t) key] = down;
    const juce::SpinLock::ScopedLockType l(fifoWrite);
    const auto w = fifo.write(1);
    if (w.blockSize1 > 0) evs[(size_t) w.startIndex1] = { (int16_t) key, (int16_t) (down ? 1 : 0) };
}
void S20Processor::releaseAllKeys() { for (int k = 0; k < S20K_COUNT; ++k) if (uiHeld[(size_t) k].load()) keyEvent(k, false); }

/* ---------------- panel ---------------- */
void S20Processor::publishPanel(void* m) {
    S20Panel p {}; s20_panel(m, &p);
    const uint32_t d = (uint32_t) p.display[0] | (uint32_t) p.display[1] << 8 | (uint32_t) p.display[2] << 16 | (uint32_t) p.display[3] << 24;
    if (d == pDisplay.load(std::memory_order_relaxed) && p.leds == pLeds.load(std::memory_order_relaxed) && p.serial == pSerial.load(std::memory_order_relaxed)) return;
    seq.fetch_add(1);
    pDisplay.store(d); pLeds.store(p.leds); pSerial.store(p.serial);
    seq.fetch_add(1);
}
PanelState S20Processor::panel() const {
    PanelState s;
    for (int tries = 0; tries < 100; ++tries) {
        const uint32_t s1 = seq.load();
        if (s1 & 1) continue;
        const uint32_t d = pDisplay.load(), l = pLeds.load(), ser = pSerial.load();
        if (seq.load() != s1) continue;
        for (int i = 0; i < 4; ++i) s.display[i] = (uint8_t) (d >> (8 * i));
        s.leds = l; s.serial = ser; break;
    }
    s.power = powered.load();
    return s;
}

/* ---------------- audio ---------------- */
void S20Processor::prepareToPlay(double sampleRate, int) {
    hostRate = sampleRate;
    outMidi.ensureSize(8192);
    withMachine([&](void* m) { s20_set_host_rate(m, sampleRate); });
    prepared = true;
}
void S20Processor::releaseResources() { prepared = false; }

bool S20Processor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    const auto in = l.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void addMidiBytes(juce::MidiBuffer& out, const uint8_t* b, int n, int pos, uint8_t& rs) {
    int i = 0;
    while (i < n) {
        const uint8_t c = b[i];
        if (c >= 0xF8) { out.addEvent(&b[i], 1, pos); ++i; continue; }           // realtime
        if (c == 0xF0) {                                                       // SysEx up to F7
            int j = i + 1; while (j < n && b[j] != 0xF7) ++j;
            if (j < n) out.addEvent(&b[i], j - i + 1, pos);
            i = j + 1; rs = 0; continue;
        }
        uint8_t st;
        if (c & 0x80) { st = c; ++i; rs = c < 0xF0 ? c : 0; }
        else { st = rs; if (!st) { ++i; continue; } }
        int len = 0;
        if (st < 0xF0) len = (st & 0xE0) == 0xC0 ? 1 : 2;
        else if (st == 0xF1 || st == 0xF3) len = 1;
        else if (st == 0xF2) len = 2;
        if (i + len > n) break;
        uint8_t msg[3] = { st, len > 0 ? b[i] : (uint8_t) 0, len > 1 ? b[i + 1] : (uint8_t) 0 };
        out.addEvent(msg, 1 + len, pos);
        i += len;
    }
}

void S20Processor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    const int n = buf.getNumSamples();
    lastProcessMs = juce::Time::getMillisecondCounter();
    const juce::ScopedTryLock lock(machineLock);
    if (!lock.isLocked() || !machine) { buf.clear(); midi.clear(); return; }
    void* m = machine;

    if (auto* j = job.exchange(nullptr)) { (*j)(); jobDone.signal(); m = machine; if (!m) { buf.clear(); midi.clear(); return; } }

    // keys from the editor
    {
        const auto r = fifo.read(fifo.getNumReady());
        for (int i = 0; i < r.blockSize1; ++i) { s20_key(m, evs[(size_t) (r.startIndex1 + i)].key, evs[(size_t) (r.startIndex1 + i)].down); if (getenv("S20DBG")) printf("KEY %d %d\n", evs[(size_t) (r.startIndex1 + i)].key, evs[(size_t) (r.startIndex1 + i)].down); }
        for (int i = 0; i < r.blockSize2; ++i) s20_key(m, evs[(size_t) (r.startIndex2 + i)].key, evs[(size_t) (r.startIndex2 + i)].down);
    }
    // knobs = parameters
    const float vol = volParam->load(), rec = recParam->load();
    if (! juce::exactlyEqual(vol, lastVol)) { s20_knob(m, S20_KNOB_MAIN_VOLUME, vol); lastVol = vol; }
    if (! juce::exactlyEqual(rec, lastRec)) { s20_knob(m, S20_KNOB_REC_LEVEL, rec); lastRec = rec; }

    const bool inOn = getBusCount(true) > 0 && getBus(true, 0)->isEnabled();
    const int nIn = inOn ? getBus(true, 0)->getNumberOfChannels() : 0;
    const int nOut = getBus(false, 0)->getNumberOfChannels();
    auto inBus = inOn ? getBusBuffer(buf, true, 0) : juce::AudioBuffer<float>();
    auto outBus = getBusBuffer(buf, false, 0);
    const bool monitor = monitorInput.load();
    outMidi.clear();

    auto render = [&](int a, int b) {
        while (a < b) {
            const int len = juce::jmin(CHUNK, b - a);
            const float* il = nullptr; const float* ir = nullptr;
            if (nIn > 0) {
                std::memcpy(inL.data(), inBus.getReadPointer(0, a), sizeof(float) * (size_t) len);
                std::memcpy(inR.data(), inBus.getReadPointer(nIn > 1 ? 1 : 0, a), sizeof(float) * (size_t) len);
                il = inL.data(); ir = inR.data();
            }
            s20_process(m, il, ir, outL.data(), outR.data(), len);
            if (monitor && il) for (int i = 0; i < len; ++i) { outL[(size_t) i] += inL[(size_t) i]; outR[(size_t) i] += inR[(size_t) i]; }
            if (nOut >= 2) {
                std::memcpy(outBus.getWritePointer(0, a), outL.data(), sizeof(float) * (size_t) len);
                std::memcpy(outBus.getWritePointer(1, a), outR.data(), sizeof(float) * (size_t) len);
            } else if (nOut == 1) {
                float* o = outBus.getWritePointer(0, a);
                for (int i = 0; i < len; ++i) o[i] = .5f * (outL[(size_t) i] + outR[(size_t) i]);
            }
            const int k = s20_midi_out(m, midiOut.data(), (int) midiOut.size());
            if (k > 0) addMidiBytes(outMidi, midiOut.data(), k, a + len - 1, outRunning);
            a += len;
        }
    };

    // MIDI in at its sample position: the block is split at every event
    int pos = 0;
    for (const auto meta : midi) {
        const int at = juce::jlimit(0, n, meta.samplePosition);
        if (at > pos) { render(pos, at); pos = at; }
        s20_midi_in(m, meta.data, meta.numBytes);
    }
    render(pos, n);
    for (int c = nOut; c < buf.getNumChannels(); ++c) buf.clear(c, 0, n);   // any extra (input-only) channels

    midi.clear();
    midi.addEvents(outMidi, 0, -1, 0);
    if (s20_disk_dirty(m)) diskDirty = true;
    publishPanel(m);
}

/* ---------------- disk box ---------------- */
void S20Processor::timerCallback() {
    if (diskDirty.exchange(false)) syncDiskBack();
}

void S20Processor::syncDiskBack() {
    const int i = inserted.load();
    if (i < 0) return;
    std::vector<uint8_t> tmp(IMG_2HD); size_t len = 0;
    withMachine([&](void* m) {
        size_t l = 0; const uint8_t* p = s20_disk_image(m, &l);
        if (p && l > 0 && l <= tmp.size()) { std::memcpy(tmp.data(), p, l); len = l; }
    });
    if (len == 0) return;
    const juce::ScopedLock l(boxLock);
    if (i < (int) box.size()) {
        auto& d = box[(size_t) i];
        if (d.image.getSize() != len || std::memcmp(d.image.getData(), tmp.data(), len) != 0) { d.image.replaceAll(tmp.data(), len); ++boxVersion; }
    }
}

int S20Processor::numDisks() const { const juce::ScopedLock l(boxLock); return (int) box.size(); }
Disk S20Processor::diskInfo(int i) const { const juce::ScopedLock l(boxLock); return i >= 0 && i < (int) box.size() ? box[(size_t) i] : Disk(); }
int S20Processor::addDisk(Disk d) { const juce::ScopedLock l(boxLock); box.push_back(std::move(d)); ++boxVersion; return (int) box.size() - 1; }

void S20Processor::removeDisk(int i) {
    if (i == inserted.load()) ejectDisk();
    const juce::ScopedLock l(boxLock);
    if (i < 0 || i >= (int) box.size()) return;
    box.erase(box.begin() + i);
    const int ins = inserted.load();
    if (ins > i) inserted = ins - 1;
    ++boxVersion;
}

juce::String S20Processor::insertLocked(int i) {
    // boxLock held
    if (i < 0 || i >= (int) box.size()) return "No such disk";
    const auto& d = box[(size_t) i];
    int r = -1;
    withMachine([&](void* m) {
        s20_disk_eject(m);
        r = s20_disk_insert(m, (const uint8_t*) d.image.getData(), d.image.getSize(), d.protect ? 1 : 0);
    });
    if (r != 0) { inserted = -1; ++boxVersion; return "Not a disk image: " + d.name; }
    inserted = i; ++boxVersion;
    return "Inserted " + d.name + (d.protect ? " (write protected)" : "");
}

juce::String S20Processor::insertDisk(int i) {
    if (inserted.load() >= 0) syncDiskBack();
    const juce::ScopedLock l(boxLock);
    const auto s = insertLocked(i); status = s; return s;
}

void S20Processor::ejectDisk() {
    if (inserted.load() < 0) return;
    syncDiskBack();
    withMachine([&](void* m) { s20_disk_eject(m); });
    inserted = -1; ++boxVersion;
    setStatus("Ejected");
}

void S20Processor::setProtect(bool p) {
    const int i = inserted.load();
    if (i < 0) return;
    syncDiskBack();
    const juce::ScopedLock l(boxLock);
    if (i >= (int) box.size()) return;
    box[(size_t) i].protect = p;
    status = insertLocked(i);
}

juce::String S20Processor::newBlankDisk(bool hd) {
    int count = 1;
    { const juce::ScopedLock l(boxLock); for (auto& d : box) if (d.name.startsWith("Blank")) ++count; }
    Disk d; d.name = juce::String("Blank ") + (hd ? "2HD" : "2DD") + " " + juce::String(count);
    d.image.setSize(hd ? IMG_2HD : IMG_2DD, true);
    const int i = addDisk(std::move(d));
    const auto s = insertDisk(i);
    setStatus(s + " - unformatted: EDIT > DISK > FORMAT to use it");
    return diskStatus();
}

juce::String S20Processor::importImage(const juce::File& f, bool insertNow) {
    Disk d; d.name = f.getFileNameWithoutExtension();
    if (!f.loadFileAsData(d.image)) { setStatus("Can't read " + f.getFileName()); return diskStatus(); }
    if (d.image.getSize() != IMG_2DD && d.image.getSize() != IMG_2HD) {
        setStatus(f.getFileName() + " is not a floppy image (needs 819,200 or 1,638,400 bytes)"); return diskStatus();
    }
    const int i = addDisk(std::move(d));
    if (insertNow) return insertDisk(i);
    setStatus("Added " + f.getFileName() + " to the disk box");
    return diskStatus();
}

juce::String S20Processor::putAudioFile(const juce::File& f) {
    if (inserted.load() < 0) { setStatus("Insert a disk first"); return diskStatus(); }
    std::unique_ptr<juce::AudioFormatReader> rd(formats.createReaderFor(f));
    if (!rd) { setStatus("Can't read " + f.getFileName()); return diskStatus(); }
    const int nc = (int) juce::jmin<unsigned>(2, rd->numChannels);
    const int n = (int) juce::jmin<juce::int64>(rd->lengthInSamples, (juce::int64) (rd->sampleRate * 60));
    if (n <= 0) { setStatus(f.getFileName() + " is empty"); return diskStatus(); }
    juce::AudioBuffer<float> b(nc, n); rd->read(&b, 0, n, 0, true, nc > 1);
    const auto name = f.getFileNameWithoutExtension().toUpperCase().substring(0, 12);
    int r = -1;
    withMachine([&](void* m) { r = s20_disk_put_sample(m, b.getReadPointer(0), nc > 1 ? b.getReadPointer(1) : nullptr, n, rd->sampleRate, name.toRawUTF8()); });
    syncDiskBack();
    if (r > 0) setStatus("Put " + f.getFileName() + " on the disk as S " + juce::String(r) + " (EDIT > DISK > LOAD)");
    else setStatus("Could not put " + f.getFileName() + " on the disk: not S20-formatted (FORMAT it first), write protected, or full");
    return diskStatus();
}

juce::String S20Processor::exportImage(const juce::File& f) {
    const int i = inserted.load();
    if (i < 0) { setStatus("No disk in the drive"); return diskStatus(); }
    syncDiskBack();
    juce::MemoryBlock img;
    { const juce::ScopedLock l(boxLock); if (i < (int) box.size()) img = box[(size_t) i].image; }
    if (img.isEmpty() || !f.replaceWithData(img.getData(), img.getSize())) setStatus("Can't write " + f.getFullPathName());
    else setStatus("Saved " + f.getFileName());
    return diskStatus();
}

/* ---------------- state ---------------- */
static juce::MemoryBlock gz(const void* d, size_t n) {
    juce::MemoryOutputStream mo;
    { juce::GZIPCompressorOutputStream z(mo, 6); z.write(d, n); z.flush(); }
    return mo.getMemoryBlock();
}
static juce::MemoryBlock ungz(const juce::MemoryBlock& b) {
    juce::MemoryInputStream mi(b, false);
    juce::GZIPDecompressorInputStream z(mi);
    juce::MemoryBlock out; z.readIntoMemoryBlock(out);
    return out;
}

void S20Processor::getStateInformation(juce::MemoryBlock& dest) {
    syncDiskBack();
    juce::ValueTree st("S20");
    st.setProperty("simm", simmMb.load(), nullptr);
    st.setProperty("power", powered.load(), nullptr);
    st.setProperty("fastDisk", fast.load(), nullptr);
    st.setProperty("keepMemory", keepMemory.load(), nullptr);
    st.setProperty("monitor", monitorInput.load(), nullptr);
    st.setProperty("inserted", inserted.load(), nullptr);
    st.appendChild(apvts.copyState(), nullptr);
    {
        const juce::ScopedLock l(boxLock);
        for (auto& d : box) {
            juce::ValueTree x("DISK");
            x.setProperty("name", d.name, nullptr); x.setProperty("protect", d.protect, nullptr);
            x.setProperty("size", (int) d.image.getSize(), nullptr);
            x.setProperty("image", gz(d.image.getData(), d.image.getSize()), nullptr);
            st.appendChild(x, nullptr);
        }
    }
    if (keepMemory.load() && powered.load()) {
        std::vector<uint8_t> snap; size_t got = 0;
        for (int attempt = 0; attempt < 2 && got == 0; ++attempt) {
            size_t need = 0;
            withMachine([&](void* m) { need = s20_snapshot_size(m); });
            snap.resize(need + 65536);
            withMachine([&](void* m) { got = s20_snapshot_save(m, snap.data(), snap.size()); });
        }
        if (got > 0) {
            juce::ValueTree x("MEMORY");
            x.setProperty("size", (juce::int64) got, nullptr);
            x.setProperty("data", gz(snap.data(), got), nullptr);
            st.appendChild(x, nullptr);
        }
    }
    juce::MemoryOutputStream mo(dest, false);
    mo.writeInt((int) STATE_MAGIC); mo.writeInt(1);
    st.writeToStream(mo);
}

void S20Processor::setStateInformation(const void* data, int size) {
    juce::MemoryInputStream mi(data, (size_t) size, false);
    if (size < 8 || (uint32_t) mi.readInt() != STATE_MAGIC) return;
    mi.readInt();   // version
    const auto st = juce::ValueTree::readFromStream(mi);
    if (!st.hasType("S20")) return;
    if (auto p = st.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p.createCopy());
    keepMemory = (bool) st.getProperty("keepMemory", true);
    monitorInput = (bool) st.getProperty("monitor", false);
    fast = (bool) st.getProperty("fastDisk", false);
    const bool power = (bool) st.getProperty("power", true);
    std::vector<Disk> disks;
    for (auto x : st) if (x.hasType("DISK")) {
        Disk d; d.name = x.getProperty("name").toString(); d.protect = (bool) x.getProperty("protect", false);
        if (auto* mb = x.getProperty("image").getBinaryData()) d.image = ungz(*mb);
        if (d.image.getSize() == IMG_2DD || d.image.getSize() == IMG_2HD) disks.push_back(std::move(d));
    }
    // the new box: nothing in the drive while the machine is rebuilt
    { const juce::ScopedLock l(boxLock); box = std::move(disks); inserted = -1; ++boxVersion; }
    // power on (fresh machine), then the disk, then the memory: the disk inserted after boot doesn't autoload over it
    buildMachine((int) st.getProperty("simm", 16), power, false);
    const int ins = (int) st.getProperty("inserted", -1);
    if (ins >= 0 && ins < numDisks()) insertDisk(ins);
    if (power) {
        const auto mem = st.getChildWithName("MEMORY");
        if (mem.isValid()) if (auto* mb = mem.getProperty("data").getBinaryData()) {
            const auto raw = ungz(*mb);
            int r = -1;
            withMachine([&](void* m) { r = s20_snapshot_load(m, (const uint8_t*) raw.getData(), raw.getSize()); publishPanel(m); });
            if (r != 0) setStatus("The saved memory could not be restored");
        }
    }
}

juce::AudioProcessorEditor* S20Processor::createEditor() { return new S20Editor(*this); }

}  // namespace s20plug

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new s20plug::S20Processor(); }
