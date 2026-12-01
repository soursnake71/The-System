#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace t2k;

// Host-facing parameters. Their normalised values (0..1) are exactly what the engine takes,
// so the switch-like ones use choices / ints whose steps land on the engine's positions.
juce::AudioProcessorValueTreeState::ParameterLayout TaurusProcessor::createLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  auto tenths = juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return juce::String(v * 10.f, 1); });
  for (int i = 0; i < kNumParams; i++) {
    const auto& p = kParams[i];
    const juce::ParameterID id { p.id, 1 };
    if (i == pOctave) layout.add(std::make_unique<juce::AudioParameterChoice>(id, p.name, juce::StringArray { "LO", "MID", "HI" }, 1));
    else if (i == pMode) layout.add(std::make_unique<juce::AudioParameterChoice>(id, p.name, juce::StringArray { "Variable", "Taurus", "Tuba", "Bass" }, 0));
    else if (i == pOscB) layout.add(std::make_unique<juce::AudioParameterInt>(id, p.name, -12, 12, 0, juce::AudioParameterIntAttributes().withLabel("st")));
    else if (p.steps == 2) layout.add(std::make_unique<juce::AudioParameterBool>(id, p.name, p.def > 0.5f));
    else layout.add(std::make_unique<juce::AudioParameterFloat>(id, p.name, juce::NormalisableRange<float>(0.f, 1.f), p.def, tenths));
  }
  return layout;
}

TaurusProcessor::TaurusProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Taurus2000", createLayout()) {
  for (int i = 0; i < kNumParams; i++) params[i] = state.getParameter(kParams[i].id);
}

void TaurusProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  for (int i = 0; i < kNumParams; i++) synth.setParam(i, params[i]->getValue());
  float* out = buffer.getWritePointer(0);
  const int n = buffer.getNumSamples();
  int pos = 0;
  bool sawMidi = false;
  // render up to each MIDI event so notes land on the right sample
  for (const auto meta : midi) {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos) { synth.render(out + pos, at - pos); pos = at; }
    const auto m = meta.getMessage();
    sawMidi = true;
    if (m.isNoteOn()) synth.noteOn(m.getNoteNumber(), m.getVelocity());
    else if (m.isNoteOff()) synth.noteOff(m.getNoteNumber());
    else if (m.isPitchWheel()) synth.pitchBend((m.getPitchWheelValue() - 8192) / 8192.f * 2.f);
    else if (m.isControllerOfType(1)) synth.modWheel(m.getControllerValue() / 127.f);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) synth.allNotesOff();
  }
  if (pos < n) synth.render(out + pos, n - pos);
  for (int ch = 1; ch < buffer.getNumChannels(); ch++) buffer.copyFrom(ch, 0, buffer, 0, 0, n);
  if (sawMidi) midiActivity = 1.f;
  level = synth.level();
  gate = synth.gate();
}

void TaurusProcessor::setCurrentProgram(int index) {
  program = juce::jlimit(0, kNumPresets - 1, index);
  for (int i = 0; i < kNumParams; i++) params[i]->setValueNotifyingHost(kPresets[program].v[i]);
}
const juce::String TaurusProcessor::getProgramName(int index) {
  return juce::String(juce::jlimit(0, kNumPresets - 1, index) + 1).paddedLeft('0', 3) + " " + kPresets[juce::jlimit(0, kNumPresets - 1, index)].name;
}

void TaurusProcessor::getStateInformation(juce::MemoryBlock& dest) {
  auto s = state.copyState();
  s.setProperty("program", program, nullptr);
  if (auto xml = s.createXml()) copyXmlToBinary(*xml, dest);
}
void TaurusProcessor::setStateInformation(const void* data, int size) {
  if (auto xml = getXmlFromBinary(data, size)) {
    auto s = juce::ValueTree::fromXml(*xml);
    if (s.hasType(state.state.getType())) { program = (int)s.getProperty("program", 0); state.replaceState(s); }
  }
}

juce::AudioProcessorEditor* TaurusProcessor::createEditor() { return new TaurusEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TaurusProcessor(); }
