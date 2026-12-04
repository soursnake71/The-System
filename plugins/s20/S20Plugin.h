// The S20 as a plugin / standalone: the whole machine is the C++ core (s20/core, C ABI in s20_api.h). This processor
// owns the machine on the audio thread, forwards keys / knobs / MIDI / audio to it, publishes the panel state for the
// editor, and keeps the user's disk box (floppy images) and the project state.
//
// Threads: the editor (message thread) sends key presses through a lock-free FIFO, applied at the start of the next
// block. Heavier operations (disk insert / eject / write-back, SIMM change, power, snapshots) run as a "machine job":
// handed to the audio thread and executed between two blocks, or, when no audio is running, run directly under the
// machine lock. Nothing allocates on the audio thread.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <functional>
#include <vector>
#include "s20_api.h"

namespace s20plug {

constexpr size_t IMG_2DD = 819200, IMG_2HD = 1638400;

struct Disk {
    juce::String name;
    juce::MemoryBlock image;      // raw floppy dump, 819,200 (2DD) or 1,638,400 (2HD) bytes
    bool protect = false;
};

// panel state published by the audio thread (seqlock over atomics)
struct PanelState { uint8_t display[4] {}; uint32_t leds = 0; uint32_t serial = 0; bool power = false; };

class S20Processor : public juce::AudioProcessor, public juce::VST3ClientExtensions, private juce::Timer {
public:
    S20Processor();
    ~S20Processor() override;

    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // VST3: the input bus is a side-chain (hosts route a track into it), not a main input of an instrument
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    bool getPluginHasMainInput() const override { return false; }

    // ---- editor side (message thread) ----
    juce::AudioProcessorValueTreeState apvts;
    void keyEvent(int key, bool down);            // a panel key, through the FIFO
    void releaseAllKeys();
    PanelState panel() const;                     // latest panel state (any thread)

    bool isPowered() const { return powered.load(); }
    void setPower(bool on);
    int simm() const { return simmMb.load(); }
    void setSimm(int mb);                         // 0, 4, 16: rebuilds the machine (memory lost, like a power cycle)
    bool fastDisk() const { return fast.load(); }
    void setFastDisk(bool on);
    std::atomic<bool> keepMemory { true }, monitorInput { false };

    // the disk box
    int numDisks() const;
    Disk diskInfo(int i) const;                   // copy (name, protect; image too)
    int insertedDisk() const { return inserted.load(); }
    int addDisk(Disk d);                          // returns its index
    void removeDisk(int i);
    juce::String newBlankDisk(bool hd);           // creates and inserts
    juce::String importImage(const juce::File& f, bool insertNow = true);
    juce::String insertDisk(int i);
    void ejectDisk();
    void setProtect(bool p);
    juce::String putAudioFile(const juce::File& f);      // onto the inserted disk as an "S" sample file
    juce::String exportImage(const juce::File& f);       // the inserted disk as a .img
    juce::String diskStatus() const { const juce::ScopedLock l(boxLock); return status; }
    std::atomic<int> boxVersion { 0 };            // changes whenever the box / inserted disk changes

    // runs f(machine) between two audio blocks (or directly if no audio runs). Returns false if it could not run.
    bool withMachine(const std::function<void(void*)>& f);

    juce::AudioFormatManager formats;

private:
    void timerCallback() override;                // writes dirty disk images back into the box
    void buildMachine(int mb, bool powerOn, bool diskBeforePower);   // message thread: new arena, swapped in as a job
    bool runOnAudio(const std::function<void()>& f);
    void syncDiskBack();                          // copy the drive's image into the box entry
    void publishPanel(void* m);
    void setStatus(const juce::String& s) { const juce::ScopedLock l(boxLock); status = s; }
    juce::String insertLocked(int i);

    // machine (owned by the audio thread while it runs)
    juce::CriticalSection machineLock;
    juce::HeapBlock<uint8_t> arena; size_t arenaBytes = 0;
    void* machine = nullptr;
    std::atomic<int> simmMb { 16 };
    std::atomic<bool> powered { false }, fast { false };
    std::atomic<double> hostRate { 48000 };
    std::atomic<uint32_t> lastProcessMs { 0 };

    // job hand-over
    std::atomic<const std::function<void()>*> job { nullptr };
    std::atomic<bool> prepared { false };
    juce::WaitableEvent jobDone;
    juce::CriticalSection jobSerial;               // one job at a time

    // UI key FIFO
    struct Ev { int16_t key; int16_t down; };
    juce::AbstractFifo fifo { 512 };
    std::array<Ev, 512> evs {};
    juce::SpinLock fifoWrite;
    std::array<std::atomic<bool>, S20K_COUNT> uiHeld {};

    // knobs (parameters) last sent
    std::atomic<float>* volParam = nullptr; std::atomic<float>* recParam = nullptr;
    float lastVol = -1, lastRec = -1;

    // panel seqlock
    std::atomic<uint32_t> seq { 0 }, pDisplay { 0 }, pLeds { 0 }, pSerial { 0 };
    std::atomic<bool> diskDirty { false };

    // audio scratch
    std::vector<float> inL, inR, outL, outR;
    std::vector<uint8_t> midiOut;
    juce::MidiBuffer outMidi;
    uint8_t outRunning = 0;

    // disk box
    mutable juce::CriticalSection boxLock;
    std::vector<Disk> box;
    std::atomic<int> inserted { -1 };
    juce::String status;
};

// splits a byte stream from the core into complete MIDI messages (running status expanded)
void addMidiBytes(juce::MidiBuffer& out, const uint8_t* b, int n, int samplePos, uint8_t& runningStatus);

}  // namespace s20plug
