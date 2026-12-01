#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "taurus_dsp.h"
#include "presets.h"

class TaurusProcessor : public juce::AudioProcessor, private juce::AsyncUpdater {
 public:
  TaurusProcessor();

  void prepareToPlay(double sampleRate, int maxBlock) override { synth.init((float)sampleRate); right.assign((size_t)juce::jmax(maxBlock, 1024), 0.f); }
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& l) const override {
    const auto& out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
  }
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }
  const juce::String getName() const override { return "Taurus 2000"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return true; }   // the sequencer, MIDI thru, clock and CC out
  double getTailLengthSeconds() const override { return 10.0; }

  // the 100 factory presets are the plugin's programs
  int getNumPrograms() override { return t2k::kNumPresets; }
  int getCurrentProgram() override { return program; }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock&) override;
  void setStateInformation(const void*, int) override;

  juce::AudioProcessorValueTreeState state;
  juce::RangedAudioParameter* param(int id) const { return params[id]; }
  float presetValue(int id) const { return t2k::kPresets[program].v[id]; }

  // RANDOM: a new sound on the VARIABLE sliders (volume, tune and octave stay)
  void randomize();
  bool randomSound = false;
  // the effects rack's presets (they set only their own unit)
  int fxPreset[2] = { 0, 0 };   // REV 7, TC DELAY
  void applyFxPreset(int unit, int index);
  static int fxFirst(int unit) { return unit == 0 ? t2k::pRevOn : t2k::pDlyOn; }
  static int fxCount(int unit) { return unit == 0 ? t2k::kNumRevParams : t2k::kNumDlyParams; }
  static int fxNumPresets(int unit) { return unit == 0 ? t2k::kNumRevPresets : t2k::kNumDlyPresets; }
  static const t2k::FxPreset& fxPresetAt(int unit, int i) { return unit == 0 ? t2k::kRevPresets[i] : t2k::kDlyPresets[i]; }

  // for the panel's LEDs
  std::atomic<float> midiActivity { 0 }, midiOutActivity { 0 }, level { 0 };
  std::atomic<bool> gate { false };

  // ---- MIDI settings (the MIDI page). Plain values: the audio thread reading one a block late is harmless.
  struct MidiSettings { int inCh = 0; bool progIn = true; int bend = 2; int vel = 1; bool out = false; int outCh = 1; bool thru = false, ccOut = false, clockOut = false; };
  MidiSettings midiCfg;
  static constexpr float kVel[5] = { 0.f, 0.25f, 0.5f, 0.75f, 1.f };

  // ---- the sequencer (the SEQ page) ----
  t2k::Pattern patterns[t2k::kNumPatterns];
  juce::String patternNames[t2k::kNumPatterns];
  int curPattern = 0, sync = t2k::syncInternal;
  float tempo = 120;
  bool keyTranspose = false, recording = false;
  juce::SpinLock seqLock;   // guards patterns[] between the editor and the audio thread
  template <class F> void editPattern(F&& f) {
    { const juce::SpinLock::ScopedLockType l(seqLock); f(patterns[curPattern], patternNames[curPattern]); }
    patternDirty = true;
  }
  void selectPattern(int i) { { const juce::SpinLock::ScopedLockType l(seqLock); curPattern = (i % t2k::kNumPatterns + t2k::kNumPatterns) % t2k::kNumPatterns; } patternDirty = true; }
  void loadFactoryPattern(int slot);
  void requestPlay() { wantPlay = true; }
  void requestStop() { wantStop = true; }
  void setCursor(int i) { wantCursor = i; }
  void panic() { wantPanic = true; }
  // what the sequencer is doing, for the panel
  std::atomic<int> seqPlaying { 0 }, seqStep { -1 }, seqCursor { 0 }, seqTranspose { 0 };
  std::atomic<float> hostBpm { 0 };

 private:
  t2k::Synth synth;
  std::atomic<bool> patternDirty { true }, wantPlay { false }, wantStop { false }, wantPanic { false };
  std::atomic<int> wantCursor { -1 }, pendingProgram { -1 }, pendingProgramOut { -1 };
  int lastCC[t2k::kNumParams];
  int blockSize = 0;
  juce::MidiBuffer outMidi;
  void handleAsyncUpdate() override;
  void handleMidi(const juce::MidiMessage&, int offset);
  void drainSeq(int base);
  std::vector<float> right;   // the right channel when the host gives us a mono bus
  juce::RangedAudioParameter* params[t2k::kNumParams] {};
  int program = 0;
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TaurusProcessor)
};
