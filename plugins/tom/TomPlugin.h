// Sequential Tom: the Sequential Circuits TOM model (tom/ in the app) as a VST3 / AU instrument and a standalone app.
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
    // ---- banks: every loaded cartridge at once. Instrument = bank * 8 + pad; bank 0 is the internal set ----
    static constexpr int MAXB = 32, MAXI = MAXB * 8;
    int numBanks() const { return juce::jmax(1, (int) bankIds.size()); }
    juce::String bankName(int b) const;
    int bankOfCart(int cartIndex) const;
    void setPadBank(int b);                                                 // the bank the 8 pads play
    void nextBank(int d) { setPadBank((padBank.load() + d + numBanks()) % numBanks()); }
    std::atomic<int> padBank {0}, cartBank {1};                             // cartBank: where MIDI cart notes (48-60) go
    int cartIndex() const;                                                  // the cart of cartBank, in carts()
    // an instrument's sound: "" = pad (i & 7) of bank (i >> 3), else "cartId/soundIndex"
    juce::String instSource(int i) const { auto it = srcMap.find(i); return it == srcMap.end() ? juce::String() : it->second; }
    void setInstSource(int i, const juce::String& src);
    juce::String instName(int i) const { return i >= 0 && i < MAXI ? instNames[(size_t) i] : juce::String(); }
    bool instHasSound(int i) const { return i >= 0 && i < MAXI && !instBytes[(size_t) i].empty(); }
    // pads in the kit's parameters: 1-8 the internal set, 9-16 every cartridge bank
    static int paramPad(int i) { return i < 8 ? i : 8 + (i & 7); }
    juce::MemoryBlock cartImage(const std::vector<int>& insts, juce::String& err) const;
    juce::MemoryBlock cartImageOf(int cart, juce::String& err) const;

    // ---- sequencer (message thread) ----
    juce::String loadProject(const juce::File& f);                          // a project .json saved by the web app
    void loadProjectJson(const juce::var& v);
    const Project& project() const { return proj; }
    juce::String projectName() const { return projName; }
    void rebuildTimeline();

    // ---- live ----
    void hitPad(int inst, int level = -1) { const int w = padW.load(); padQ[(size_t) (w & 63)] = {inst, level}; padW = w + 1; }
    std::atomic<bool> internalPlay {false};
    std::atomic<bool> uiFolded {false};                                     // the window shows only the TOM (FOLD)
    std::atomic<int> playingPattern {-1}, currentPad {0};                  // currentPad: the last instrument played
    std::array<std::atomic<uint32_t>, 8> activeBits {};                    // sounding instruments
    bool isActive(int i) const { return i >= 0 && i < MAXI && (activeBits[(size_t) (i >> 5)].load() >> (i & 31) & 1); }
    std::atomic<double> position {0};                                      // ticks into the timeline
    juce::String reverseNote;                                               // shown by the editor

    // ---- RANDOM: a kit rolled from the loaded carts' ROM sounds, and REV7 / TC 2290 settings (undo keeps one step) ----
    struct RandomOpts { bool sounds = true, roles = true, tune = true, levels = true, pan = true, rev = false, sends = true, allBanks = false; int spread = 4; };
    void randomKit(const RandomOpts& o);
    void randomFx();
    bool undoKit();
    bool undoFx();
    // the mixer: muted (or not soloed while something is) pads don't sound
    bool isMuted(int inst) const;

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void applyRevPreset(int i);
    void applyTcPreset(int i);
    juce::RangedAudioParameter* param(const juce::String& id) const { return apvts.getParameter(id); }
    float value(const juce::String& id) const { return apvts.getRawParameterValue(id)->load(); }
    void setValue(const juce::String& id, float v) { if (auto* p = param(id)) p->setValueNotifyingHost(p->convertTo0to1(v)); }

private:
    void rebuildCarts();
    void assignSounds();
    Hit makeHit(int inst, int l, int tn = -1, int p = -1, int r = -1) const;
    void syncBanks();
    void mapProjectBanks();
    void syncParams();
    void midiIn(const juce::MidiMessage& m, int offset, juce::MidiBuffer& out);
    void play(int pad, const Hit& h, int offset, juce::MidiBuffer& out);

    std::unique_ptr<Engine> engine;
    double sr = 48000;
    int program = 0;
    std::map<std::string, std::vector<uint8_t>> files;                     // everything imported, kept in the state
    std::map<std::string, std::vector<std::string>> names;                  // user carts: {name, sound names...}
    std::vector<rom::Cart> cartList;
    std::string lastUserCart;
    std::vector<std::string> bankIds;                                       // cart id per bank, [0] = internal
    std::map<int, juce::String> srcMap;
    std::array<juce::String, MAXI> instNames;
    std::array<std::vector<uint8_t>, MAXI> instBytes;

    // sound hand-over to the audio thread
    juce::SpinLock soundLock;
    std::array<std::vector<uint8_t>, MAXI> pendingSounds;
    std::atomic<bool> soundsPending {false};

    // sequencer
    Project proj; juce::String projName, projJson;
    std::vector<std::string> projBankIds, projBankNames;                    // the banks the project was made with
    std::array<std::atomic<int>, MAXB> bankMap {};                         // project bank -> bank here
    int lastMode = -1, lastPat = -1, lastSong = -1;
    juce::SpinLock seqLock; Timeline timeline; std::atomic<bool> timelineDirty {true};
    double internalTicks = 0; bool wasPlaying = false; double lastHostTicks = -1;

    // pads from the editor
    struct PadHit { int pad, level; };
    std::array<PadHit, 64> padQ {}; std::atomic<int> padW {0}; int padR = 0;
    std::vector<std::pair<int, Hit>> pendingHits;                         // (offset, hit) in this block

    EngineParams lastE; RevParams lastR; TcParams lastT; bool first = true;
    std::array<float, 16> lastMix {};
    struct Snapshot { std::vector<std::pair<juce::String, float>> values; std::map<int, juce::String> src; bool hasSrc = false, valid = false; };
    Snapshot kitUndo, fxUndo;
    Snapshot snapshot(const juce::StringArray& prefixes, bool withSources) const;
    void restore(Snapshot& s);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TomProcessor)
};

} // namespace tom
