// Omega Pro-One as a plugin (VST3, AU on Mac, standalone): the same engine as the app (Engine.h), the faceplate photo,
// 278 presets as programs, the sequencer and arpeggiator synced to the host, REV7 / TC 2290 FX and mixer, full MIDI,
// MIDI files in and out.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include "Engine.h"

namespace proone {

juce::String fmtVal(int i, double v);
const juce::StringArray& categories();

class ProOneProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    ProOneProcessor();
    ~ProOneProcessor() override { stopTimer(); }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return kPresets; }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram(int i) override;
    const juce::String getProgramName(int i) override { return i >= 0 && i < kPresets ? juce::String(juce::CharPointer_UTF8(PRESETS[i].name)) : juce::String(); }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // ---- for the editor (message thread) ----
    juce::AudioProcessorValueTreeState apvts;
    double get(int i) const { return raw[(size_t) i]->load(); }
    void setParam(int i, double v);          // in the parameter's own units
    void beginGesture(int i) { if (auto* p = param(i)) p->beginChangeGesture(); }
    void endGesture(int i) { if (auto* p = param(i)) p->endChangeGesture(); }
    juce::RangedAudioParameter* param(int i) { return apvts.getParameter(PDEFS[i].id); }
    juce::String presetName() const { const juce::ScopedLock l(infoLock); return nameShown; }
    void loadUser(const juce::String& name, const juce::var& v);
    juce::var userPreset() const;

    // sequences (message thread copy; pushed to the audio thread)
    std::vector<Step> seq(int i) const { const juce::ScopedLock l(seqLock); return uiSeqs[i & 1]; }
    void setSeq(int i, const std::vector<Step>& s);
    int seqVersion() const { return seqVer.load(); }

    // keys from the screen: a small lock-free queue to the audio thread
    void uiNote(int n, int vel) { const int w = noteW.load(); noteQ[(size_t) (w & 255)] = {n, vel}; noteW = w + 1; }
    void uiWheel(double v) { wheelUI = (float) v; wheelDirty = true; }
    void uiBend(double v) { bendUI = (float) v; bendDirty = true; }
    void panic() { panicReq = true; }
    std::atomic<bool> running { false };     // the Play button (when the host isn't playing)
    std::atomic<bool> gateLed { false };
    std::atomic<int> seqPos { -1 };
    std::array<std::atomic<float>, 5> meters;
    std::atomic<double> bpmShown { 120 };
    std::atomic<bool> hostPlaying { false };
    std::array<std::atomic<bool>, 128> keyLit;

    // MIDI: CC to parameter map (learned or default), learn, last CC
    std::array<std::atomic<int>, 128> ccMap;   // parameter index, -2 = mod wheel, -1 = none
    std::atomic<int> learnParam { -1 };
    void resetCCMap();

private:
    void timerCallback() override;
    void applySeqsToEngine();
    std::array<std::atomic<float>*, NP> raw {};
    std::unique_ptr<ProOne> eng;
    int program = 0;
    juce::String nameShown { "Init" };
    juce::CriticalSection infoLock;

    mutable juce::CriticalSection seqLock;
    std::vector<Step> uiSeqs[2];
    std::atomic<int> seqVer { 0 };
    juce::SpinLock xfer; std::vector<Step> toAudio[2], fromAudio[2]; std::atomic<bool> toAudioDirty { false }, fromAudioDirty { false };

    struct NoteReq { int n = 0, vel = 0; };
    std::array<NoteReq, 256> noteQ; std::atomic<int> noteW { 0 }; int noteR = 0;
    std::atomic<float> wheelUI { 0 }, bendUI { 0 }; std::atomic<bool> wheelDirty { false }, bendDirty { false }, panicReq { false };
    std::array<std::atomic<float>, 128> ccVal; std::atomic<uint64_t> ccDirty[2];
    std::atomic<int> pendingProgram { -1 }, bankMsb { 0 };
    bool sustain = false; std::array<bool, 128> sustained {}, heldMidi {};
    bool wasRunning = false;
};

}  // namespace proone
