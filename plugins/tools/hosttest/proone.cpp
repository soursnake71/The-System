// Headless check of Omega Pro-One: load the .vst3 like a DAW, play MIDI through it (notes, bend, mod wheel, program
// changes), run the sequencer on the host's transport, round-trip its state and save a picture of the window.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

struct Head : juce::AudioPlayHead {
    double ppq = 0, bpm = 110; bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p; p.setBpm(bpm); p.setPpqPosition(ppq); p.setIsPlaying(playing); p.setTimeSignature(juce::AudioPlayHead::TimeSignature {}); return p;
    }
};

// usage: proone_host_test <Omega Pro-One.vst3> <outdir>
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3) return 2;
    const juce::File out(juce::String::fromUTF8(argv[2]));
    juce::AudioPluginFormatManager fm; fm.addDefaultFormats();
    juce::OwnedArray<juce::PluginDescription> found; juce::VST3PluginFormat vst3; vst3.findAllTypesForFile(found, juce::String::fromUTF8(argv[1]));
    if (found.isEmpty()) { std::puts("FAIL no plugin"); return 1; }
    juce::String err; const double sr = 48000; const int block = 256;
    auto inst = fm.createPluginInstance(*found[0], sr, block, err);
    if (!inst) { std::printf("FAIL load: %s\n", err.toRawUTF8()); return 1; }
    Head head; inst->setPlayHead(&head);
    inst->enableAllBuses(); inst->prepareToPlay(sr, block);
    std::printf("%s | instrument %d | params %d | programs %d | out %d\n", found[0]->name.toRawUTF8(), (int) found[0]->isInstrument, (int) inst->getParameters().size(),
                inst->getNumPrograms(), inst->getTotalNumOutputChannels());
    bool ok = true;
    auto run = [&](double secs, std::vector<int> notes, const char* tag, bool host = false, std::function<void(juce::MidiBuffer&, int)> extra = {}) {
        const int n = (int) (secs * sr); double rms = 0, pk = 0; bool nan = false;
        for (int pos = 0; pos < n; pos += block) {
            juce::AudioBuffer<float> b(2, block); b.clear(); juce::MidiBuffer midi;
            if (pos == 0) for (int k : notes) midi.addEvent(juce::MidiMessage::noteOn(1, k, (juce::uint8) 100), 0);
            if (pos + block >= n * 3 / 4 && pos < n * 3 / 4) for (int k : notes) midi.addEvent(juce::MidiMessage::noteOff(1, k), 0);
            if (extra) extra(midi, pos);
            head.playing = host; inst->processBlock(b, midi); if (host) head.ppq += block / sr * head.bpm / 60;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) { const float x = b.getSample(c, i); if (!std::isfinite(x)) nan = true; rms += x * x; pk = juce::jmax(pk, (double) std::abs(x)); }
        }
        rms = std::sqrt(rms / (2.0 * n));
        const bool good = !nan && rms > 1e-3 && pk <= 1.5;
        std::printf("  %-46s rms %.4f peak %.3f %s\n", tag, rms, pk, good ? "ok" : "BAD"); ok &= good;
        return rms;
    };
    run(1.5, {48}, "default patch, one note");
    run(1.5, {48, 55}, "bend + mod wheel", false, [](juce::MidiBuffer& m, int pos) { if (pos == 256 * 40) { m.addEvent(juce::MidiMessage::pitchWheel(1, 12000), 0); m.addEvent(juce::MidiMessage::controllerEvent(1, 1, 100), 0); } });
    for (int p : {1, 30, 60, 100, 150, 220, 277}) { inst->setCurrentProgram(p); run(1.2, {48, 52, 55}, inst->getProgramName(p).toRawUTF8()); }
    // the first preset (Jam On It Bass) carries a sequence: silent while the host is stopped, playing when it runs, no keys held
    inst->setCurrentProgram(0);
    std::printf("  program 0: %s\n", inst->getProgramName(0).toRawUTF8());
    { const bool keep = ok; const double quiet = run(4, {}, "transport stopped (tails only)", false); ok = keep;
      head.ppq = 0; const double seqRms = run(3, {}, "host transport plays the sequence", true);
      std::printf("  stopped %.5f vs playing %.4f\n", quiet, seqRms);
      if (seqRms < 5e-3 || quiet > seqRms * .1) { std::puts("  the sequence did not follow the transport"); ok = false; } }
    juce::MemoryBlock st; inst->getStateInformation(st); inst->setStateInformation(st.getData(), (int) st.getSize());
    std::printf("  state %d bytes restored\n", (int) st.getSize());
    if (auto* ed = inst->createEditorIfNeeded()) {
        ed->setSize(1120, 980);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::File f = out.getChildFile("proone-editor.png"); f.deleteFile();
        juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
        std::printf("  editor %dx%d saved to %s\n", ed->getWidth(), ed->getHeight(), f.getFullPathName().toRawUTF8());
        delete ed;
    }
    inst->releaseResources(); inst.reset();
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
