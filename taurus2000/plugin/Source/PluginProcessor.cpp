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
    else if (i == pRevType) layout.add(std::make_unique<juce::AudioParameterChoice>(id, p.name, juce::StringArray { "Hall", "Room", "Vocal", "Plate", "Early Ref", "Gate", "Reverse" }, 0));
    else if (i >= pRevTime && p.steps == 0) {   // the rack's knobs, shown in their own units
      auto text = [i](float v, int) -> juce::String {
        switch (i) {
          case pRevTime: return juce::String(revTimeSec(v), 1) + " s / " + juce::String((int)revLengthMs(v)) + " ms";
          case pRevPre: return juce::String((int)revPreMs(v)) + " ms";
          case pRevHf: return juce::String(revDampHz(v) / 1000.f, 1) + " kHz";
          case pDlyTime: return juce::String((int)dlyTimeMs(v)) + " ms";
          default: return juce::String((int)std::round(v * 100.f)) + " %";
        }
      };
      layout.add(std::make_unique<juce::AudioParameterFloat>(id, p.name, juce::NormalisableRange<float>(0.f, 1.f), p.def, juce::AudioParameterFloatAttributes().withStringFromValueFunction(text)));
    }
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
  const int n = buffer.getNumSamples();
  const bool stereo = buffer.getNumChannels() > 1;
  if (!stereo && right.size() < (size_t)n) right.resize((size_t)n);   // only if the host breaks its own block size
  float* out = buffer.getWritePointer(0);
  float* outR = stereo ? buffer.getWritePointer(1) : right.data();
  int pos = 0;
  bool sawMidi = false;
  // render up to each MIDI event so notes land on the right sample
  for (const auto meta : midi) {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos) { synth.render(out + pos, outR + pos, at - pos); pos = at; }
    const auto m = meta.getMessage();
    sawMidi = true;
    if (m.isNoteOn()) synth.noteOn(m.getNoteNumber(), m.getVelocity());
    else if (m.isNoteOff()) synth.noteOff(m.getNoteNumber());
    else if (m.isPitchWheel()) synth.pitchBend((m.getPitchWheelValue() - 8192) / 8192.f * 2.f);
    else if (m.isControllerOfType(1)) synth.modWheel(m.getControllerValue() / 127.f);
    else if (m.isAllNotesOff() || m.isAllSoundOff()) synth.allNotesOff();
  }
  if (pos < n) synth.render(out + pos, outR + pos, n - pos);
  if (!stereo) for (int i = 0; i < n; i++) out[i] = 0.5f * (out[i] + outR[i]);
  if (sawMidi) midiActivity = 1.f;
  level = synth.level();
  gate = synth.gate();
}

void TaurusProcessor::setCurrentProgram(int index) {
  program = juce::jlimit(0, kNumPresets - 1, index);
  randomSound = false;
  for (int i = 0; i < kNumSynthParams; i++) params[i]->setValueNotifyingHost(kPresets[program].v[i]);   // the rack stays as it is
}

void TaurusProcessor::randomize() {
  auto& r = juce::Random::getSystemRandom();
  auto rng = [&](float a, float b) { return a + (b - a) * r.nextFloat(); };
  auto set = [&](int id, float v) { auto* p = params[id]; p->beginChangeGesture(); p->setValueNotifyingHost(juce::jlimit(0.f, 1.f, v)); p->endChangeGesture(); };
  auto panel = [&](int id, float a, float b) { set(id, rng(a, b) / 10.f); };   // a slider in panel units, 0-10
  static const int intervals[] = { 0, 0, 0, 0, 12, -12, 7, -5, 5 };
  set(pMode, 0.f);
  panel(pBeat, 0.5f, 7.f); panel(pMix, 2.f, 8.f);
  set(pOscB, (intervals[r.nextInt(9)] + 12) / 24.f);
  panel(pCutoff, 2.2f, 6.f);
  if (r.nextFloat() < 0.2f) panel(pEmphasis, 5.f, 8.f); else panel(pEmphasis, 0.5f, 5.f);
  panel(pFilterKnob, 4.f, 6.f);
  set(pGlideOn, r.nextFloat() < 0.2f ? 1.f : 0.f); panel(pGlide, 2.f, 5.f);
  set(pDecayOn, r.nextFloat() < 0.85f ? 1.f : 0.f);
  const int kind = r.nextInt(5);   // 0-1 pluck, 2-3 medium, 4 swell
  if (kind < 2) { panel(pAttack, 0, 0.3f); panel(pSustain, 3, 8); panel(pDecay, 2, 5.5f); panel(pContourAtk, 0, 0.3f); panel(pContourDec, 1.8f, 4.5f); panel(pContourAmt, 4, 8.5f); }
  else if (kind < 4) { panel(pAttack, 0.2f, 1.5f); panel(pSustain, 7, 10); panel(pDecay, 3.5f, 7); panel(pContourAtk, 0.2f, 2); panel(pContourDec, 3, 7); panel(pContourAmt, 3, 7); }
  else { panel(pAttack, 2, 5.5f); panel(pSustain, 9, 10); panel(pDecay, 5.5f, 9); panel(pContourAtk, 2, 6); panel(pContourDec, 5, 9); panel(pContourAmt, 2, 6); }
  randomSound = true;
}

void TaurusProcessor::applyFxPreset(int unit, int index) {
  const int n = fxNumPresets(unit);
  fxPreset[unit] = ((index % n) + n) % n;
  const auto& pr = fxPresetAt(unit, fxPreset[unit]);
  for (int j = 0; j < fxCount(unit); j++) {
    auto* p = params[fxFirst(unit) + j];
    p->beginChangeGesture(); p->setValueNotifyingHost(pr.v[j]); p->endChangeGesture();
  }
}
const juce::String TaurusProcessor::getProgramName(int index) {
  return juce::String(juce::jlimit(0, kNumPresets - 1, index) + 1).paddedLeft('0', 3) + " " + kPresets[juce::jlimit(0, kNumPresets - 1, index)].name;
}

void TaurusProcessor::getStateInformation(juce::MemoryBlock& dest) {
  auto s = state.copyState();
  s.setProperty("program", program, nullptr);
  s.setProperty("random", randomSound, nullptr);
  s.setProperty("revPreset", fxPreset[0], nullptr);
  s.setProperty("dlyPreset", fxPreset[1], nullptr);
  if (auto xml = s.createXml()) copyXmlToBinary(*xml, dest);
}
void TaurusProcessor::setStateInformation(const void* data, int size) {
  if (auto xml = getXmlFromBinary(data, size)) {
    auto s = juce::ValueTree::fromXml(*xml);
    if (s.hasType(state.state.getType())) {
      program = juce::jlimit(0, kNumPresets - 1, (int)s.getProperty("program", 0));
      randomSound = (bool)s.getProperty("random", false);
      fxPreset[0] = juce::jlimit(0, kNumRevPresets - 1, (int)s.getProperty("revPreset", 0));
      fxPreset[1] = juce::jlimit(0, kNumDlyPresets - 1, (int)s.getProperty("dlyPreset", 0));
      state.replaceState(s);   // a session saved before the rack existed keeps the rack's defaults
    }
  }
}

juce::AudioProcessorEditor* TaurusProcessor::createEditor() { return new TaurusEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TaurusProcessor(); }
