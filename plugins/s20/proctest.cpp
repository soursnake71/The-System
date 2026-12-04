// Drives The S20 processor directly (linked with the plugin's code and the core): boot, panel keys through the
// editor's event path, MIDI at sample offsets, sampling from the input bus, the disk box (blank disk, FORMAT from the
// panel, an audio file onto the disk), state round trip with memory and disks, and a picture of the editor.
// usage: s20_proc_test <outdir>
#include "S20Plugin.h"
#include "S20Editor.h"
#include "S20Layout.h"
using namespace s20plug;

static bool ok = true;
static int fails = 0;
static void check(bool c, const juce::String& m) { std::printf("%s %s\n", c ? "ok  " : "FAIL", m.toRawUTF8()); ok &= c; fails += !c; }

static juce::String showDisplay(const PanelState& p) {
    static const std::pair<uint8_t, char> T[] = {
        {0x3f, '0'}, {0x06, '1'}, {0x5b, '2'}, {0x4f, '3'}, {0x66, '4'}, {0x6d, '5'}, {0x7d, '6'}, {0x07, '7'}, {0x7f, '8'}, {0x6f, '9'},
        {0x39, '['}, {0x0f, ']'}, {0x40, '-'}, {0x77, 'A'}, {0x7c, 'b'}, {0x58, 'c'}, {0x5e, 'd'}, {0x79, 'E'}, {0x71, 'F'}, {0x76, 'H'},
        {0x74, 'h'}, {0x38, 'L'}, {0x54, 'n'}, {0x5c, 'o'}, {0x73, 'P'}, {0x50, 'r'}, {0x1c, 'u'}, {0x3e, 'U'}, {0x78, 't'}, {0x6e, 'y'},
        {0x3d, 'G'}, {0x1e, 'J'}, {0x10, 'i'}, {0x01, '^'}, {0x00, ' '}, {0x08, '_'}, {0x37, 'N'} };
    juce::String s;
    for (int i = 0; i < 4; ++i) {
        char c = '?'; for (auto& t : T) if (t.first == (p.display[i] & 0x7f)) c = t.second;
        s << juce::String::charToString(c); if (p.display[i] & 0x80) s << ".";
    }
    return "'" + s + "' leds " + juce::String::toHexString((int) p.leds);
}

struct Rig {
    S20Processor& p; double sr; int block;
    std::vector<float> L, R; std::vector<juce::MidiMessage> midiOut;
    std::function<float(int64_t)> input;   // input signal (both channels), by absolute frame
    int64_t frame = 0;
    // render secs; events: (frame offset from now, message)
    void run(double secs, std::vector<std::pair<int, juce::MidiMessage>> ev = {}) {
        const int n = (int) (secs * sr); L.assign((size_t) n, 0); R.assign((size_t) n, 0);
        for (int pos = 0; pos < n; pos += block) {
            const int len = juce::jmin(block, n - pos);
            juce::AudioBuffer<float> b(2, len); b.clear();
            if (input) for (int i = 0; i < len; ++i) { const float x = input(frame + i); b.setSample(0, i, x); b.setSample(1, i, x); }
            juce::MidiBuffer m;
            for (auto& e : ev) if (e.first >= pos && e.first < pos + len) m.addEvent(e.second, e.first - pos);
            p.processBlock(b, m);
            for (const auto meta : m) midiOut.push_back(meta.getMessage());
            for (int i = 0; i < len; ++i) { L[(size_t) (pos + i)] = b.getSample(0, i); R[(size_t) (pos + i)] = b.getSample(1, i); }
            frame += len;
        }
    }
    double rms(double from = 0, double to = 1e9) const {
        const size_t a = (size_t) juce::jmin((double) L.size(), from * sr), e = (size_t) juce::jmin((double) L.size(), to * sr);
        double s = 0; for (size_t i = a; i < e; ++i) s += L[i] * L[i]; return e > a ? std::sqrt(s / (double) (e - a)) : 0;
    }
    bool finite() const { for (float x : L) if (!std::isfinite(x)) return false; for (float x : R) if (!std::isfinite(x)) return false; return true; }
    double freq(double from, double to) const {   // rising zero crossings, interpolated
        const size_t a = (size_t) (from * sr), e = juce::jmin(L.size(), (size_t) (to * sr));
        double first = -1, last = -1; int n = 0;
        for (size_t i = a + 1; i < e; ++i) if (L[i - 1] <= 0 && L[i] > 0) {
            const double t = (double) (i - 1) + L[i - 1] / (L[i - 1] - L[i]);
            if (first < 0) first = t; last = t; ++n;
        }
        return n > 2 ? (n - 1) * sr / (last - first) : 0;
    }
    int onset(float thr = 1e-3f) const { for (size_t i = 0; i < L.size(); ++i) if (std::abs(L[i]) > thr) return (int) i; return -1; }
};

// presses a panel key through the same FIFO the editor uses, and lets a few blocks run
static void tap(S20Processor& p, Rig& rig, int key, double holdSecs = .06, double after = .06) {
    p.keyEvent(key, true); rig.run(holdSecs); p.keyEvent(key, false); rig.run(after);
}

// runs processBlock on its own thread at about real time (like a host), so machine jobs take the audio-thread path
struct AudioThread : juce::Thread {
    S20Processor& p; std::atomic<int> blocks { 0 };
    explicit AudioThread(S20Processor& pp) : juce::Thread("audio"), p(pp) {}
    void run() override {
        juce::AudioBuffer<float> b(2, 256); juce::MidiBuffer m;
        while (!threadShouldExit()) { b.clear(); m.clear(); p.processBlock(b, m); ++blocks; wait(5); }
    }
};

static std::vector<uint8_t> snapshotOf(S20Processor& p) {
    std::vector<uint8_t> v; size_t n = 0;
    p.withMachine([&](void* m) { n = s20_snapshot_size(m); });
    v.resize(n);
    p.withMachine([&](void* m) { n = s20_snapshot_save(m, v.data(), v.size()); });
    v.resize(n);
    return v;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir(argc > 1 ? juce::String::fromUTF8(argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    dir.createDirectory();
    const double sr = 48000; const int block = 256;

    auto proc = std::make_unique<S20Processor>();
    proc->prepareToPlay(sr, block);
    Rig rig { *proc, sr, block, {}, {}, {}, {}, 0 };
    std::printf("memory needed: none %zu, 4 MB %zu, 16 MB %zu bytes\n", s20_memory_needed(0), s20_memory_needed(4), s20_memory_needed(16));

    // ---- boot ----
    rig.run(.3); std::printf("     boot 0.3 s: %s\n", showDisplay(proc->panel()).toRawUTF8());
    rig.run(1.0); std::printf("     boot 1.3 s: %s\n", showDisplay(proc->panel()).toRawUTF8());
    rig.run(1.7);
    const auto ready = proc->panel();
    check(ready.power && (ready.display[0] | ready.display[1] | ready.display[2] | ready.display[3]) != 0, "booted, ready display " + showDisplay(ready));
    check(ready.leds & 1u, "bank 1 LED lit (test tone loaded)");

    // ---- bank 1 from the panel (editor key path): the 440 Hz test tone ----
    proc->keyEvent(0, true); rig.run(.5); proc->keyEvent(0, false);
    {
        const double r = rig.rms(.05, .45), f = rig.freq(.05, .45);
        check(r > .01 && rig.finite(), "BANK 1 key plays: rms " + juce::String(r, 4));
        check(std::abs(f - 440) < 2, "test tone at " + juce::String(f, 2) + " Hz");
    }
    rig.run(.6); check(rig.rms(.3, .6) < 1e-3, "released -> silent: rms " + juce::String(rig.rms(.3, .6), 6));

    // ---- MIDI at sample offsets: note 60 = original pitch, 72 = an octave up ----
    rig.run(.4, { {1000, juce::MidiMessage::noteOn(1, 60, (juce::uint8) 127)}, {1000 + 9600, juce::MidiMessage::noteOff(1, 60)} });
    {
        const int on = rig.onset();
        check(on >= 1000 && on < 1000 + 200, "MIDI note 60 starts at its sample offset 1000 (first sound at " + juce::String(on) + ")");
        check(std::abs(rig.freq(.03, .19) - 440) < 2, "MIDI note 60 at " + juce::String(rig.freq(.03, .19), 2) + " Hz");
    }
    rig.run(.3);
    rig.run(.4, { {77, juce::MidiMessage::noteOn(1, 72, (juce::uint8) 127)}, {14400, juce::MidiMessage::noteOff(1, 72)} });
    check(std::abs(rig.freq(.03, .28) - 880) < 4, "MIDI note 72 at " + juce::String(rig.freq(.03, .28), 2) + " Hz");
    rig.run(.3);

    // ---- MAIN VOLUME parameter (= the knob) ----
    proc->apvts.getParameter("volume")->setValueNotifyingHost(0.f);
    proc->keyEvent(0, true); rig.run(.3); proc->keyEvent(0, false); rig.run(.3);
    check(rig.rms(0, .3) < 1e-3, "MAIN VOLUME at 0 -> silent: rms " + juce::String(rig.rms(0, .3), 6));
    proc->apvts.getParameter("volume")->setValueNotifyingHost(.8f);

    // ---- sampling from the input bus: REC, bank 2 (trigger 0 starts at once), 660 Hz in, STOP ----
    proc->apvts.getParameter("reclevel")->setValueNotifyingHost(1.f);   // REC LEVEL knob fully up (+12 dB)
    rig.input = [&](int64_t i) { return (float) (.5 * std::sin(2 * juce::MathConstants<double>::pi * 660 * (double) i / sr)); };
    tap(*proc, rig, S20K_REC); std::printf("     record standby: %s\n", showDisplay(proc->panel()).toRawUTF8());
    tap(*proc, rig, 1, .06, .9); std::printf("     recording: %s\n", showDisplay(proc->panel()).toRawUTF8());
    tap(*proc, rig, S20K_STOP);
    tap(*proc, rig, S20K_REC);   // leave sampling
    rig.input = nullptr;
    rig.run(.2);
    check(proc->panel().leds & 2u, "bank 2 LED lit after recording: " + showDisplay(proc->panel()));
    {
        const auto sn = snapshotOf(*proc);
        // snapshot: 16-byte header, ALL payload (816-byte header, sequence), then bank 1 and bank 2 words
        double e = 0; size_t nz = 0; const size_t from = sn.size() > 57600 ? sn.size() - 57600 - 16 : 0;
        for (size_t i = from; i + 1 < sn.size() - 16; i += 2) { const int16_t w = (int16_t) (sn[i] | sn[i + 1] << 8); e += (double) w * w; nz += w != 0; }
        auto u32 = [&](size_t o) { return (unsigned) (sn[o] | sn[o + 1] << 8 | sn[o + 2] << 16 | (unsigned) sn[o + 3] << 24); };
        for (int b = 0; b < 2; ++b) { const size_t r = 16 + 48 + 48 * (size_t) b;
            std::printf("     bank %d record: fs %u stereo %d has %d frames %u start %u length %u loop %u mode %d level %d release %d\n", b + 1, u32(r), sn[r + 4], sn[r + 5], u32(r + 8), u32(r + 12), u32(r + 16), u32(r + 20), sn[r + 24], sn[r + 30], sn[r + 36]); }
        std::printf("     recorded words (tail of the snapshot): %zu non-zero, rms %.1f\n", nz, std::sqrt(e / 28800));
    }
    proc->keyEvent(1, true); rig.run(.5); proc->keyEvent(1, false); rig.run(.3);
    std::printf("     bank 2: rms %.5f over the whole hold, display %s; per 20 ms:", rig.rms(0, .5), showDisplay(proc->panel()).toRawUTF8());
    for (int i = 0; i < 25; ++i) std::printf(" %.3f", rig.rms(i * .02, i * .02 + .02));
    std::printf("\n");
    proc->keyEvent(0, true); rig.run(.5); proc->keyEvent(0, false);
    std::printf("     DEBUG bank 1 per 20 ms:"); for (int i = 0; i < 25; ++i) std::printf(" %.3f", rig.rms(i * .02, i * .02 + .02)); std::printf("\n"); rig.run(.3);
    proc->keyEvent(1, true); rig.run(.5); proc->keyEvent(1, false);
    std::printf("     DEBUG bank 2 again per 20 ms:"); for (int i = 0; i < 25; ++i) std::printf(" %.3f", rig.rms(i * .02, i * .02 + .02)); std::printf("\n"); rig.run(.3);
    check(rig.rms(.05, .45) > 2e-3 && std::abs(rig.freq(.05, .45) - 660) < 3, "bank 2 plays the recording: " + juce::String(rig.freq(.05, .45), 2) + " Hz, rms " + juce::String(rig.rms(.05, .45), 4));

    // ---- disks, with the audio running on its own thread (machine jobs between blocks) ----
    {
        AudioThread at(*proc); at.startThread(); juce::Thread::sleep(100);
        proc->setFastDisk(true);
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        proc->newBlankDisk(true);
        const auto dt = juce::Time::getMillisecondCounterHiRes() - t0;
        check(proc->insertedDisk() == 0 && proc->numDisks() == 1, "new blank 2HD disk inserted (" + juce::String(dt, 1) + " ms while audio runs): " + proc->diskStatus());
        check(dt < 500, "disk job ran between audio blocks, not by timeout");
        at.stopThread(1000);
    }
    juce::Thread::sleep(400);
    // FORMAT from the panel: EDIT, cursor to DISK / FORMAT, REC x4
    tap(*proc, rig, S20K_EDIT);
    for (int i = 0; i < 6; ++i) tap(*proc, rig, S20K_RIGHT);
    for (int i = 0; i < 3; ++i) tap(*proc, rig, S20K_DOWN);
    std::printf("     at DISK/FORMAT: %s\n", showDisplay(proc->panel()).toRawUTF8());
    for (int i = 0; i < 3; ++i) { tap(*proc, rig, S20K_REC, .06, .2); std::printf("     REC: %s\n", showDisplay(proc->panel()).toRawUTF8()); }
    tap(*proc, rig, S20K_REC, .06, 1.5); std::printf("     REC (format): %s\n", showDisplay(proc->panel()).toRawUTF8());
    rig.run(1.0);
    tap(*proc, rig, S20K_EDIT);
    juce::Thread::sleep(400);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);   // the processor's timer writes the image back
    {
        const auto d = proc->diskInfo(0); int nz = 0;
        for (size_t i = 0; i < d.image.getSize(); ++i) nz += ((const uint8_t*) d.image.getData())[i] != 0;
        check(nz > 0, "formatted image written back into the disk box (" + juce::String(nz) + " non-zero bytes)");
    }
    const juce::File wav = dir.getChildFile("s20-tone.wav");
    {
        const int n = 22050; juce::AudioBuffer<float> s(1, n);
        for (int i = 0; i < n; ++i) s.setSample(0, i, (float) (.5 * std::sin(2 * juce::MathConstants<double>::pi * 330 * i / 44100.0)));
        wav.deleteFile(); juce::WavAudioFormat f; auto os = wav.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> w(f.createWriterFor(os.get(), 44100, 1, 16, {}, 0)); os.release(); w->writeFromAudioSampleBuffer(s, 0, n);
    }
    check(proc->putAudioFile(wav).startsWith("Put"), "WAV onto the disk: " + proc->diskStatus());
    const juce::File img = dir.getChildFile("s20-disk.img");
    proc->exportImage(img);
    check(img.getSize() == (juce::int64) IMG_2HD, "exported .img: " + juce::String(img.getSize()) + " bytes");
    check(proc->importImage(img, false).startsWith("Added") && proc->numDisks() == 2, "imported .img into the box");

    // ---- state round trip ----
    juce::MemoryBlock st; proc->getStateInformation(st);
    std::printf("     state: %zu bytes\n", st.getSize());
    const auto snapA = snapshotOf(*proc);
    auto proc2 = std::make_unique<S20Processor>();
    proc2->prepareToPlay(sr, block);
    proc2->setStateInformation(st.getData(), (int) st.getSize());
    Rig rig2 { *proc2, sr, block, {}, {}, {}, {}, 0 };
    rig2.run(3.0);
    const auto snapB = snapshotOf(*proc2);
    check(proc2->numDisks() == 2 && proc2->insertedDisk() == 0 && proc2->diskInfo(0).image == proc->diskInfo(0).image, "disk box restored (2 disks, the same image in the drive)");
    check(snapA.size() == snapB.size() && snapA.size() > 0, "memory snapshot restored: " + juce::String((int) snapA.size()) + " / " + juce::String((int) snapB.size()) + " bytes"
          + (snapA == snapB ? " (identical)" : " (differs)"));
    std::printf("     restored: %s\n", showDisplay(proc2->panel()).toRawUTF8());
    proc2->keyEvent(1, true); rig2.run(.5); proc2->keyEvent(1, false); rig2.run(.3);
    check(std::abs(rig2.freq(.05, .45) - 660) < 3, "the recorded bank 2 plays after restore: " + juce::String(rig2.freq(.05, .45), 2) + " Hz");
    proc2->keepMemory = false;
    juce::MemoryBlock st2; proc2->getStateInformation(st2);
    check(st2.getSize() < st.getSize(), "without Keep memory the state is smaller (" + juce::String((int) st2.getSize()) + " bytes)");

    // ---- MIDI out bytes splitter ----
    {
        juce::MidiBuffer mb; uint8_t rs = 0;
        const uint8_t bytes[] = { 0x90, 60, 127, 62, 127, 0xF8, 0x80, 60, 0, 0xC0, 5, 0xF0, 1, 2, 0xF7 };
        addMidiBytes(mb, bytes, (int) sizeof(bytes), 0, rs);
        juce::StringArray s; for (const auto m : mb) s.add(m.getMessage().getDescription());
        check(mb.getNumEvents() == 6, "MIDI out splitter (running status, realtime, sysex): " + s.joinIntoString(" | "));
    }
    // ---- MIDI out from the core: NOTE ASSIGN on sends panel keys as notes; just report what came out
    std::printf("     MIDI out messages seen so far: %d\n", (int) rig.midiOut.size());

    // ---- the editor, drawn to a PNG ----
    {
        tap(*proc2, rig2, S20K_EDIT);
        proc2->keyEvent(0, true); rig2.run(.2);
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc2->createEditor());
        ed->setSize(1274, (1274 * (s20::FACE_H + S20Editor::STRIP_H)) / s20::FACE_W);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        auto shot = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        const auto png = dir.getChildFile("s20-editor.png"); png.deleteFile();
        { juce::FileOutputStream os(png); juce::PNGImageFormat f; f.writeImageToStream(shot, os); }
        ed->setSize(1000, (1000 * (s20::FACE_H + S20Editor::STRIP_H)) / s20::FACE_W);
        auto small = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        const auto png2 = dir.getChildFile("s20-editor-1000.png"); png2.deleteFile();
        { juce::FileOutputStream os(png2); juce::PNGImageFormat f; f.writeImageToStream(small, os); }
        check(png.getSize() > 10000, "editor picture " + png.getFullPathName() + " (" + juce::String(shot.getWidth()) + "x" + juce::String(shot.getHeight()) + ")");
        proc2->keyEvent(0, false); rig2.run(.1);
    }

    proc2.reset(); proc.reset();
    std::printf("%s (%d failed)\n", ok ? "PASS" : "FAIL", fails);
    return ok ? 0 : 1;
}
