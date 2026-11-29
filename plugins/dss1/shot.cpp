// Pictures of the Omega DSS-1 window, one per rail key, with the firmware booted and the presets loaded.
// <build>/dss1_shot <rom zip> <outdir>
#include "DSS1Plugin.h"
#include "DSS1Editor.h"
#include "BinaryData.h"
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    DSS1Processor p;
    if (argc > 1) std::printf("%s\n", p.loadRomFiles({juce::File(juce::String::fromUTF8(argv[1]))}).toRawUTF8());
    const juce::File out(argc > 2 ? juce::String::fromUTF8(argv[2]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    p.prepareToPlay(48000, 512);
    juce::AudioBuffer<float> b(2, 512); juce::MidiBuffer midi;
    auto run = [&](double s) { for (int i = 0; i < s * 48000 / 512; i++) { midi.clear(); p.processBlock(b, midi); } };
    auto press = [&](int k) { p.with([&](dss::Dss1& d) { d.M.panel[k >> 3] &= (uint8_t)~(1 << (k & 7)); }); run(0.15); p.with([&](dss::Dss1& d) { d.M.panel[k >> 3] |= (uint8_t)(1 << (k & 7)); }); run(0.3); };
    run(6);
    p.with([](dss::Dss1& d) { d.M.disk.insert((const uint8_t*)BinaryData::OMEGA_img, (size_t)BinaryData::OMEGA_imgSize); });
    press(25); press(12); press(22); run(28); press(31); run(1);
    p.with([](dss::Dss1& d) { d.keyDown(24, 100); d.keyDown(28, 100); });
    run(0.5);
    float pk = 0; for (int c = 0; c < 2; c++) pk = juce::jmax(pk, b.getMagnitude(c, 0, 512));
    char t[41]; p.with([&](dss::Dss1& d) { d.M.lcd.text(t); }); std::printf("LCD [%.20s|%.20s] peak %.3f\n", t, t + 20, pk);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    auto pump = [&](int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); run(0.05); juce::MessageManager::getInstance()->runDispatchLoopUntil(60); };
    std::function<juce::Component*(juce::Component*, std::function<bool(juce::Component*)>)> find = [&](juce::Component* c, std::function<bool(juce::Component*)> f) -> juce::Component* {
        for (auto* ch : c->getChildren()) { if (f(ch)) return ch; if (auto* r = find(ch, f)) return r; } return nullptr; };
    auto key = [&](const char* n) { return dynamic_cast<juce::TextButton*>(find(ed.get(), [n](juce::Component* c) { auto* tb = dynamic_cast<juce::TextButton*>(c); return tb && tb->getButtonText() == n; })); };
    for (const char* n : {"MACHINE", "MIXER", "FX", "DISK", "SETUP"}) {
        if (auto* k = key(n)) k->triggerClick();
        pump(250);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds());
        auto f = out.getChildFile(juce::String("dss1-plugin-") + juce::String(n).toLowerCase() + ".png"); f.deleteFile();
        juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
        std::printf("%s\n", f.getFullPathName().toRawUTF8());
    }
    return pk > 0.001 ? 0 : 1;
}
