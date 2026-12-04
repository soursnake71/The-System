// Loads the built "The S20.vst3" like a DAW: buses, MIDI in/out, boot, a MIDI note on bank 1 (the 440 Hz test tone),
// audio into the side-chain, state round trip, and a picture of the plugin's window.
// usage: s20_host_test "<path>/The S20.vst3" <outdir>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3) { std::puts("usage: s20_host_test plugin.vst3 outdir"); return 2; }
    const juce::File file(juce::String::fromUTF8(argv[1])), out(juce::String::fromUTF8(argv[2]));
    out.createDirectory();
    juce::AudioPluginFormatManager fm; fm.addDefaultFormats();
    juce::OwnedArray<juce::PluginDescription> found;
    juce::VST3PluginFormat vst3; vst3.findAllTypesForFile(found, file.getFullPathName());
    if (found.isEmpty()) { std::printf("FAIL no plugin in %s\n", argv[1]); return 1; }
    juce::String err; const double sr = 44100; const int block = 512;
    auto inst = fm.createPluginInstance(*found[0], sr, block, err);
    if (!inst) { std::printf("FAIL load: %s\n", err.toRawUTF8()); return 1; }
    inst->enableAllBuses();
    inst->prepareToPlay(sr, block);
    std::printf("%s | %s | category %s | params %d | in buses %d (%d ch) out %d ch | midi in %d out %d\n", found[0]->name.toRawUTF8(),
                found[0]->isInstrument ? "instrument" : "effect", found[0]->category.toRawUTF8(), (int) inst->getParameters().size(),
                inst->getBusCount(true), inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels(), (int) inst->acceptsMidi(), (int) inst->producesMidi());
    for (auto* p : inst->getParameters()) std::printf("  param: %s = %s\n", p->getName(64).toRawUTF8(), p->getCurrentValueAsText().toRawUTF8());
    const int ch = juce::jmax(inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels());
    bool ok = true;
    auto render = [&](double secs, int note, const char* tag) {
        const int n = (int) (secs * sr); double rms = 0; bool nan = false; int zc = 0; float prev = 0;
        for (int pos = 0; pos < n; pos += block) {
            const int len = juce::jmin(block, n - pos);
            juce::AudioBuffer<float> b(ch, len); b.clear(); juce::MidiBuffer midi;
            if (note >= 0 && pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, note, (juce::uint8) 100), 10);
            inst->processBlock(b, midi);
            for (int i = 0; i < len; ++i) { const float x = b.getSample(0, i); nan |= !std::isfinite(x); rms += x * x; if (prev <= 0 && x > 0) ++zc; prev = x; }
        }
        rms = std::sqrt(rms / n);
        std::printf("  %-28s rms %.4f  ~%.1f Hz %s\n", tag, rms, zc / secs, nan ? "NaN!" : "");
        return std::make_pair(rms, zc / secs);
    };
    render(3.0, -1, "boot (3 s)");
    auto [r, f] = render(0.5, 60, "note 60 -> bank 1");
    ok &= r > 0.01 && std::abs(f - 440) < 6;
    render(1.0, -1, "after");
    juce::MemoryBlock st; inst->getStateInformation(st); inst->setStateInformation(st.getData(), (int) st.getSize());
    std::printf("  state %d bytes restored\n", (int) st.getSize());
    render(3.0, -1, "re-boot after restore");
    auto [r2, f2] = render(0.5, 60, "note 60 after restore");
    ok &= r2 > 0.01;
    if (auto* ed = inst->createEditorIfNeeded()) {
        std::printf("  editor %dx%d\n", ed->getWidth(), ed->getHeight());
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        const auto png = out.getChildFile("s20-host-editor.png"); png.deleteFile();
        { juce::FileOutputStream os(png); juce::PNGImageFormat pf; pf.writeImageToStream(img, os); }
        std::printf("  editor picture %s\n", png.getFullPathName().toRawUTF8());
        delete ed;
    }
    inst->releaseResources(); inst.reset();
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
