// Omega DSS-1 plugin: the Korg DSS-1 run from its own firmware (dss1/core, the same code as the app's WebAssembly).
// MIDI from the host goes into the machine's MIDI IN, what the machine sends comes out of the plugin's MIDI out.
// An optional stereo input feeds the sampling input. The owner's ROMs are loaded once (zip or the four files) and kept
// in the user's application data folder, never in the plugin.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <mutex>
#include "../../dss1/core/dss1.h"

class DSS1Processor : public juce::AudioProcessor {
public:
    DSS1Processor();
    ~DSS1Processor() override = default;
    void prepareToPlay(double sr, int block) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Omega DSS-1"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // ---- for the editor (message thread); everything reaches the machine through this lock ----
    template <class F> void with(F f) { std::lock_guard<std::mutex> g(lock); f(dss); }
    bool romsLoaded() { bool r = false; with([&](dss::Dss1& d) { r = d.M.romsLoaded; }); return r; }
    juce::String loadRomFiles(const juce::Array<juce::File>& files);   // returns a message
    void useVersion(const juce::String& v);
    juce::StringArray versions;   // OS versions found ("31", "34", "36")
    juce::String currentVersion;
    static juce::File dataDir() { return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Omega DSS-1"); }
    // what the editor shows
    struct View { char lcd[41] = {}; int cursor = -1; uint8_t leds = 0, cg[64] = {}; float meters[8] = {}, out[2] = {}; bool disk = false, busy = false, dirty = false; };
    View view() { View v; with([&](dss::Dss1& d) { d.M.lcd.text(v.lcd); v.cursor = d.M.lcd.cursorPos(); v.leds = d.M.ramA[0x1902]; std::memcpy(v.cg, d.M.lcd.cgram, 64); for (int i = 0; i < 8; i++) v.meters[i] = d.meter[i]; v.out[0] = d.outPeak[0]; v.out[1] = d.outPeak[1]; v.disk = d.M.disk.present; v.busy = d.M.fdc.phase != dss::Fdc765::CMD; v.dirty = d.M.disk.dirty; }); return v; }
    // where the sounds come from (shown on SOUNDS): the disk put in last
    juce::String diskName;
    void insertPresets() { with([&](dss::Dss1& d) { insertPresetsLocked(d); }); }
    float volume = 0.8f;
    float sliders[4] = {0.8f, 0.5f, 0.5f, 0.5f};

private:
    std::mutex lock;
    dss::Dss1 dss;
    std::map<juce::String, std::vector<uint8_t>> romSets;   // version -> 0x16000 bytes (IC19, IC18, IC12, IC15)
    std::vector<float> inMono;
    bool prepared = false;
    // a fresh plugin (no saved state) puts the presets disk in and loads its system A once the firmware has booted
    bool autoPresets = true; double sinceBoot = 0;
    void insertPresetsLocked(dss::Dss1& d);
    void loadSavedRoms();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DSS1Processor)
};
