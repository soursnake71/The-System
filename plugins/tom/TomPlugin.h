// Omega TOM: the Sequential Circuits TOM model (tom/ in the app) as a VST3 / AU instrument and a standalone app.
// Sounds come only from cartridge ROM data (imported carts, chip dumps, banks, HEX, raw dumps; sampled audio is
// converted into real cart images first). MIDI plays the pads with the firmware's note map; the app's patterns and
// songs play in sync with the host (or on the plugin's own clock when the host is stopped or it runs standalone).
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <iterator>
#include <map>
#include "TomEngine.h"
#include "TomRom.h"
#include "TomSeq.h"

namespace tom {

#include "Presets.inc"

class TomProcessor : public juce::AudioProcessor {
public:
    TomProcessor();
    ~TomProcessor() override = default;

    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    // programs are the kit presets
    int getNumPrograms() override { return (int) std::size(KIT_PRESETS); }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram(int i) override;
    const juce::String getProgramName(int i) override { return i >= 0 && i < getNumPrograms() ? juce::String(KIT_PRESETS[i].name) : juce::String(); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // ---- carts and sounds (message thread) ----
    juce::String importFiles(const juce::Array<juce::File>& files);          // summary for the user
    juce::String importAudio(const juce::String& name, juce::AudioFormatReader& r);
    void removeCart(int index);
    const std::vector<rom::Cart>& carts() const { return cartList; }
    int cartIndex() const;
    void selectCart(int index);
    // a pad's sound: "" = default (internal 1-8, selected cartridge for 9-16), else "cartId/soundIndex"
    juce::String padSource(int pad) const { return padSrc[(size_t) juce::jlimit(0, 15, pad)]; }
    void setPadSource(int pad, const juce::String& src);
    juce::String padName(int pad) const { return padNames[(size_t) juce::jlimit(0, 15, pad)]; }
    bool padHasSound(int pad) const { return padBytes[(size_t) juce::jlimit(0, 15, pad)].size() > 0; }
    juce::MemoryBlock cartImage(const std::vector<int>& pads, juce::String& err) const;
    juce::MemoryBlock cartImageOf(int cart, juce::String& err) const;

    // ---- sequencer (message thread) ----
    juce::String loadProject(const juce::File& f);                          // a project .json saved by the web app
    void loadProjectJson(const juce::var& v);
    const Project& project() const { return proj; }
    juce::String projectName() const { return projName; }
    void rebuildTimeline();

    // ---- live ----
    void hitPad(int pad, int level = -1) { const int w = padW.load(); padQ[(size_t) (w & 63)] = {pad, level}; padW = w + 1; }
    std::atomic<bool> internalPlay {false};
    std::atomic<int> activeMask {0}, playingPattern {-1}, currentPad {0};
    std::atomic<double> position {0};                                      // ticks into the timeline
    std::atomic<bool> cartPads {false};
    juce::String reverseNote;                                               // shown by the editor

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void applyRevPreset(int i);
    void applyTcPreset(int i);
    juce::RangedAudioParameter* param(const juce::String& id) const { return apvts.getParameter(id); }
    float value(const juce::String& id) const { return apvts.getRawParameterValue(id)->load(); }
    void setValue(const juce::String& id, float v) { if (auto* p = param(id)) p->setValueNotifyingHost(p->convertTo0to1(v)); }

private:
    void rebuildCarts();
    void assignSounds();
    Hit makeHit(int pad, int l, int tn = -1, int p = -1, int r = -1) const;
    void syncParams();
    void midiIn(const juce::MidiMessage& m, int offset, juce::MidiBuffer& out);
    void play(int pad, const Hit& h, int offset, juce::MidiBuffer& out);

    std::unique_ptr<Engine> engine;
    double sr = 48000;
    int program = 0;
    std::map<std::string, std::vector<uint8_t>> files;                     // everything imported, kept in the state
    std::map<std::string, std::vector<std::string>> names;                  // user carts: {name, sound names...}
    std::vector<rom::Cart> cartList;
    std::string cartId;
    std::array<juce::String, 16> padSrc, padNames;
    std::array<std::vector<uint8_t>, 16> padBytes;

    // sound hand-over to the audio thread
    juce::SpinLock soundLock;
    std::array<std::vector<uint8_t>, 16> pendingSounds;
    std::atomic<bool> soundsPending {false};

    // sequencer
    Project proj; juce::String projName, projJson;
    int lastMode = -1, lastPat = -1, lastSong = -1;
    juce::SpinLock seqLock; Timeline timeline; std::atomic<bool> timelineDirty {true};
    double internalTicks = 0; bool wasPlaying = false; double lastHostTicks = -1;

    // pads from the editor
    struct PadHit { int pad, level; };
    std::array<PadHit, 64> padQ {}; std::atomic<int> padW {0}; int padR = 0;
    std::vector<std::pair<int, Hit>> pendingHits;                         // (offset, hit) in this block

    EngineParams lastE; RevParams lastR; TcParams lastT; bool first = true;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TomProcessor)
};

} // namespace tom
