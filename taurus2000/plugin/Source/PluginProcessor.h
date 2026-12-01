#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "taurus_dsp.h"
#include "presets.h"

class TaurusProcessor : public juce::AudioProcessor {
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
  bool producesMidi() const override { return false; }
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
  std::atomic<float> midiActivity { 0 }, level { 0 };
  std::atomic<bool> gate { false };

 private:
  t2k::Synth synth;
  std::vector<float> right;   // the right channel when the host gives us a mono bus
  juce::RangedAudioParameter* params[t2k::kNumParams] {};
  int program = 0;
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TaurusProcessor)
};
