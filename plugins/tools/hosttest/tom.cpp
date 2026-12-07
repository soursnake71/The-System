// Headless check of Sequential Tom: load the .vst3 like a DAW, restore a state that carries the carts (written by
// tom_proc_test), play the firmware's MIDI notes, round-trip the state and open the window (saved as a picture).
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

// usage: tom_host_test <Sequential Tom.vst3> <tom_state.bin> <outdir>
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 4) return 2;
    juce::AudioPluginFormatManager fm; fm.addDefaultFormats();
    juce::OwnedArray<juce::PluginDescription> found; juce::VST3PluginFormat vst3; vst3.findAllTypesForFile(found, juce::String::fromUTF8(argv[1]));
    if (found.isEmpty()) { std::puts("FAIL no plugin"); return 1; }
    juce::String err; const double sr = 44100; const int block = 512;
    auto inst = fm.createPluginInstance(*found[0], sr, block, err);
    if (!inst) { std::printf("FAIL load: %s\n", err.toRawUTF8()); return 1; }
    inst->enableAllBuses(); inst->prepareToPlay(sr, block);
    std::printf("%s | %s | params %d | programs %d | out %d | midi in %d out %d\n", found[0]->name.toRawUTF8(), found[0]->isInstrument ? "instrument" : "effect",
                (int) inst->getParameters().size(), inst->getNumPrograms(), inst->getTotalNumOutputChannels(), (int) inst->acceptsMidi(), (int) inst->producesMidi());
    // tom_state.bin is the plugin's own state; a host keeps it as the VST3 component state, so wrap it the same way
    juce::MemoryBlock raw; juce::File(juce::String::fromUTF8(argv[2])).loadFileAsData(raw);
    juce::XmlElement wrap("VST3PluginState"); wrap.createNewChildElement("IComponent")->addTextElement(raw.toBase64Encoding());
    juce::MemoryBlock st; juce::AudioProcessor::copyXmlToBinary(wrap, st);
    inst->setStateInformation(st.getData(), (int) st.getSize());
    bool ok = true;
    auto run = [&](std::vector<int> notes, const char* tag, bool expectSound) {
        const int n = (int) (1.5 * sr); double rms = 0, pk = 0; bool nan = false;
        for (int pos = 0; pos < n; pos += block) {
            juce::AudioBuffer<float> b(2, block); b.clear(); juce::MidiBuffer m;
            if (pos == 0) for (int k : notes) m.addEvent(juce::MidiMessage::noteOn(10, k, (juce::uint8) 110), 0);
            inst->processBlock(b, m);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) { const float x = b.getSample(c, i); if (!std::isfinite(x)) nan = true; rms += x * x; pk = juce::jmax(pk, (double) std::abs(x)); }
        }
        rms = std::sqrt(rms / (2.0 * n));
        const bool good = !nan && pk <= 1.0 && (expectSound ? rms > 1e-3 : true);
        std::printf("  %-36s rms %.4f peak %.3f %s\n", tag, rms, pk, good ? "ok" : "BAD"); ok &= good;
    };
    run({36, 38, 42}, "bass, snare, closed hat", true);
    run({49, 39}, "crash, claps", true);
    for (int p : {1, 4, 7}) { inst->setCurrentProgram(p); run({36, 38, 45}, inst->getProgramName(p).toRawUTF8(), true); }
    juce::MemoryBlock st2; inst->getStateInformation(st2); inst->setStateInformation(st2.getData(), (int) st2.getSize());
    std::printf("  state %d bytes restored\n", (int) st2.getSize());
    run({36}, "after state round trip", true);
    if (auto* ed = inst->createEditorIfNeeded()) {
        std::printf("  editor %dx%d opens\n", ed->getWidth(), ed->getHeight());
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::File png(juce::File(juce::String::fromUTF8(argv[3])).getChildFile("tom_editor.png")); png.deleteFile();
        if (auto os = png.createOutputStream()) { juce::PNGImageFormat f; f.writeImageToStream(img, *os); }
        delete ed;
    }
    inst->releaseResources(); inst.reset();
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
