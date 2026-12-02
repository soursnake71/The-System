// tom_proc_test <roms.zip|cart.bin> <sample.wav|none> <outdir>
// Drives the Omega TOM processor directly: import carts and a sample, play MIDI with the firmware note map, run the
// pattern sequencer on its own clock and against a host transport, and round-trip the state (ROMs included).
// Writes <outdir>/tom_state.bin for the VST3 host test.
#include "TomPlugin.h"
#include <cstdio>

using namespace tom;

struct FakeHost : juce::AudioPlayHead {
    double ppq = 0, bpm = 120; bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setIsPlaying(playing); p.setBpm(bpm); p.setPpqPosition(ppq); return p; }
};

static bool run(TomProcessor& p, double secs, std::vector<int> notes, const char* tag, FakeHost* host = nullptr, int* midiOut = nullptr) {
    const double sr = 48000; const int block = 256, n = (int) (secs * sr); double rms = 0, pk = 0; bool nan = false; int outs = 0;
    for (int pos = 0; pos < n; pos += block) {
        juce::AudioBuffer<float> b(2, block); b.clear(); juce::MidiBuffer m;
        if (pos == 0) { int k = 0; for (int note : notes) m.addEvent(juce::MidiMessage::noteOn(10, note, (juce::uint8) 120), (k++ * 37) % block); }
        p.processBlock(b, m);
        for (const auto meta : m) if (meta.getMessage().isNoteOn()) outs++;
        if (host && host->playing) host->ppq += block / sr * host->bpm / 60;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) { const float x = b.getSample(c, i); if (!std::isfinite(x)) nan = true; rms += x * x; pk = juce::jmax(pk, (double) std::abs(x)); }
    }
    rms = std::sqrt(rms / (2.0 * n));
    const bool good = !nan && rms > 1e-3 && pk <= 1.0;
    std::printf("  %-44s rms %.4f peak %.3f notes out %d %s\n", tag, rms, pk, outs, good ? "ok" : "BAD");
    if (midiOut) *midiOut = outs;
    return good;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 4) { std::puts("usage: tom_proc_test roms.zip sample.wav outdir"); return 2; }
    const juce::File roms(juce::String::fromUTF8(argv[1])), wav(juce::String::fromUTF8(argv[2])), out(juce::String::fromUTF8(argv[3]));
    bool ok = true;
    auto p = std::make_unique<TomProcessor>(); p->prepareToPlay(48000, 256);
    { // silent until carts are imported: nothing is synthesized
        juce::AudioBuffer<float> b(2, 256); b.clear(); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(10, 38, (juce::uint8) 120), 0);
        p->processBlock(b, m); const bool silent = b.getMagnitude(0, 256) == 0; std::printf("  no carts -> silent: %s\n", silent ? "yes" : "NO"); ok &= silent; }
    std::printf("  import: %s\n", p->importFiles({roms}).toRawUTF8());
    std::printf("  carts: %d, cart pads use #%d\n", (int) p->carts().size(), p->cartIndex());
    ok &= p->carts().size() >= 1;
    std::printf("  banks: %d\n", p->numBanks()); for (int b = 0; b < p->numBanks(); ++b) std::printf("    bank %2d %-22s %s, %s ...\n", b, p->bankName(b).toRawUTF8(), p->instName(b * 8).toRawUTF8(), p->instName(b * 8 + 1).toRawUTF8());
    ok &= run(*p, 1.5, {36, 38, 42, 49}, "MIDI 36 38 42 49 (bass snare hat crash)");
    if (p->cartIndex() >= 0) ok &= run(*p, 1.0, {48, 50, 52}, "MIDI 48 50 52 (cartridge voices)");
    ok &= run(*p, 1.0, {65, 80, 96}, "MIDI 65 80 96 (tunings 0, 15, 31)");
    // banks: every cart loaded at once
    if (p->numBanks() > 9) {
        auto block = [&](std::vector<juce::MidiMessage> msgs) { juce::AudioBuffer<float> b(2, 256); b.clear(); juce::MidiBuffer m; for (auto& x : msgs) m.addEvent(x, 0); p->processBlock(b, m); return b.getMagnitude(0, 256); };
        float mag = block({juce::MidiMessage::controllerEvent(10, 0, 9), juce::MidiMessage::noteOn(10, 48, (juce::uint8) 120)});
        const bool cc = p->cartBank.load() == 9 && p->isActive(9 * 8); std::printf("  CC0 = 9 then note 48 -> bank %d, instrument 72 sounding: %s (level %.3f)\n", p->cartBank.load(), cc ? "yes" : "NO", mag); ok &= cc;
        p->setValue("bankCh", 1); block({juce::MidiMessage::noteOn(4, 38, (juce::uint8) 120)});
        const bool bc = p->isActive(3 * 8 + 1); std::printf("  banks on channels: ch 4 note 38 -> instrument 25 sounding: %s\n", bc ? "yes" : "NO"); ok &= bc; p->setValue("bankCh", 0);
        // a web-app project naming its bank 16 cart by another id but the same name still finds it
        const int tr606 = [&] { for (int b = 0; b < p->numBanks(); ++b) if (p->bankName(b) == "TR-606") return b; return -1; }();
        juce::String names = "\"Internal\""; juce::String ids = "\"x\""; for (int b = 1; b <= 16; ++b) { names << ",\"" << (b == 16 ? juce::String("TR-606") : "nope " + juce::String(b)) << "\""; ids << ",\"other-id-" << b << "\""; }
        p->loadProjectJson(juce::JSON::parse("{\"patterns\":[{\"meas\":1,\"sig\":[4,4],\"ev\":[{\"t\":0,\"i\":130,\"l\":7},{\"t\":48,\"i\":130,\"l\":7}]}],\"banks\":[" + ids + "],\"bankNames\":[" + names + "]}"));
        p->setValue("seqMode", 1); p->setValue("pattern", 0); p->internalPlay = true; bool heard = false;
        for (int k = 0; k < 120 && !heard; ++k) { block({}); heard = tr606 > 0 && p->isActive(tr606 * 8 + 2); }
        p->internalPlay = false; p->setValue("seqMode", 0); block({});
        std::printf("  project bank 16 'TR-606' -> bank %d here, plays: %s\n", tr606, heard ? "yes" : "NO"); ok &= heard;
        p->loadProjectJson(juce::JSON::parse(juce::String(DEMO_PROJECT)));
    }
    // the sequencer on its own clock
    p->setValue("seqMode", 1); p->setValue("pattern", 2); p->internalPlay = true; int outs = 0;
    ok &= run(*p, 2.0, {}, "pattern 2 on the TOM's clock", nullptr, &outs); ok &= outs > 8;
    p->internalPlay = false;
    // following a host transport, song mode
    FakeHost host; host.playing = true; host.bpm = 112; p->setPlayHead(&host); p->setValue("seqMode", 2); p->setValue("song", 0);
    ok &= run(*p, 3.0, {}, "song 0 following the host at 112 BPM", &host, &outs); ok &= outs > 10;
    p->setPlayHead(nullptr); p->setValue("seqMode", 0);
    // REV7 / TC presets
    p->applyRevPreset(6); p->applyTcPreset(2); ok &= run(*p, 2.0, {38, 39}, "gate reverb + ping-pong delay");
    if (wav.getFileName() != "none") {
        // a sample becomes a user cart
        std::printf("  import sample: %s\n", p->importFiles({wav}).toRawUTF8());
        const int user = (int) p->carts().size() - 1; ok &= juce::String(p->carts().back().name).startsWith("User cart");
        p->setInstSource(0, juce::String(p->carts().back().id) + "/0");
        ok &= run(*p, 1.0, {36}, ("pad 1 = " + p->instName(0)).toRawUTF8());
        juce::String err; auto img = p->cartImageOf(user, err); std::printf("  user cart image %d bytes %s\n", (int) img.getSize(), err.toRawUTF8()); ok &= img.getSize() == 65536;
    }
    // state round trip (ROMs travel inside)
    juce::MemoryBlock st; p->getStateInformation(st);
    out.getChildFile("tom_state.bin").replaceWithData(st.getData(), st.getSize());
    auto q = std::make_unique<TomProcessor>(); q->prepareToPlay(48000, 256); q->setStateInformation(st.getData(), (int) st.getSize());
    std::printf("  state %d bytes -> %d carts, pad 1 %s\n", (int) st.getSize(), (int) q->carts().size(), q->instName(0).toRawUTF8());
    ok &= q->carts().size() == p->carts().size() && q->instName(0) == p->instName(0);
    ok &= run(*q, 1.0, {36, 38}, "restored processor plays");
    // the window, drawn off-screen
    if (auto* ed = q->createEditor()) {
        for (int k = 0; k < 4; ++k) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::File png = out.getChildFile("tom_editor.png"); png.deleteFile();
        if (auto os = png.createOutputStream()) { juce::PNGImageFormat f; f.writeImageToStream(img, *os); }
        std::printf("  editor %dx%d drawn to %s\n", ed->getWidth(), ed->getHeight(), png.getFullPathName().toRawUTF8());
        delete ed;
    }
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
