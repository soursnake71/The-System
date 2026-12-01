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
  for (int i = 0; i < kNumParams; i++) { params[i] = state.getParameter(kParams[i].id); lastCC[i] = -1; }
  for (int i = 0; i < kNumPatterns; i++) loadFactoryPattern(i);
  sync = wrapperType == wrapperType_Standalone ? syncInternal : syncHost;   // in a DAW, follow its transport
}

void TaurusProcessor::loadFactoryPattern(int slot) {
  const auto& f = kFactoryPatterns[juce::jlimit(0, kNumFactoryPatterns - 1, slot)];
  {
    const juce::SpinLock::ScopedLockType l(seqLock);
    auto& p = patterns[slot];
    p.length = f.length; p.res = f.res; p.swing = f.swing; p.gate = f.gate;
    for (int s = 0; s < kMaxSteps; s++) { p.steps[s].note = f.steps[s * 2]; p.steps[s].flags = f.steps[s * 2 + 1]; }
    patternNames[slot] = f.name;
  }
  patternDirty = true;
}

void TaurusProcessor::handleAsyncUpdate() {   // a program change that came in over MIDI
  const int p = pendingProgram.exchange(-1);
  if (p >= 0) setCurrentProgram(p);
}

// one incoming MIDI message, at its sample in the block
void TaurusProcessor::handleMidi(const juce::MidiMessage& m, int offset) {
  const int st = m.getRawDataSize() > 0 ? m.getRawData()[0] : 0;
  if (st >= 0xF8) {                     // clock, start, continue, stop
    synth.seq.midiRealtime(synth, st, offset);
    if (st >= 0xFA && st <= 0xFC) midiActivity = 1.f;
    return;
  }
  if (m.isSongPositionPointer()) { synth.seq.songPosition(m.getSongPositionPointerMidiBeat()); return; }
  if (st >= 0xF0 || st < 0x80) return;
  if (midiCfg.inCh > 0 && m.getChannel() != midiCfg.inCh) return;
  midiActivity = 1.f;
  if (midiCfg.out && midiCfg.thru) outMidi.addEvent(m, offset);
  if (m.isNoteOn()) synth.noteOn(m.getNoteNumber(), m.getVelocity());
  else if (m.isNoteOff()) synth.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel()) synth.pitchBend((m.getPitchWheelValue() - 8192) / 8192.f * (float)midiCfg.bend);
  else if (m.isChannelPressure()) synth.pressure(m.getChannelPressureValue() / 127.f);
  else if (m.isProgramChange()) { if (midiCfg.progIn) { pendingProgram = m.getProgramChangeNumber() % kNumPresets; triggerAsyncUpdate(); } }
  else if (m.isController()) {
    const int cc = m.getControllerNumber(), v = m.getControllerValue();
    if (cc == 1) synth.modWheel(v / 127.f);
    else if (cc == 64) synth.setSustain(v >= 64);
    else if (cc == 120 || cc == 123) synth.allNotesOff();
    else if (cc == 121) synth.resetControllers();
    else for (int i = 0; i < kNumParams; i++) if (kParamCC[i] == cc) {   // the CC map: every control
      const int steps = kParams[i].steps;
      float x = v / 127.f;
      if (steps == 2) x = v >= 64 ? 1.f : 0.f;
      else if (steps > 2) x = std::round(x * (float)(steps - 1)) / (float)(steps - 1);
      params[i]->setValueNotifyingHost(x);
      synth.setParam(i, x);
      lastCC[i] = (int)std::round(x * 127.f);   // so it isn't echoed back out
      break;
    }
  }
}

// the sequencer's outgoing MIDI from the last render call, placed at its samples
void TaurusProcessor::drainSeq(int base) {
  auto& q = synth.seq;
  for (int i = 0; i < q.nOut; i++) {
    const auto& e = q.out[i];
    const int at = juce::jlimit(0, juce::jmax(0, blockSize - 1), base + e.offset);
    outMidi.addEvent(e.st >= 0xF0 ? juce::MidiMessage(e.st) : juce::MidiMessage(e.st, e.d1, e.d2), at);
  }
  if (q.nOut) midiOutActivity = 1.f;
  q.nOut = 0;
}

void TaurusProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  for (int i = 0; i < kNumParams; i++) synth.setParam(i, params[i]->getValue());
  const int n = buffer.getNumSamples();
  blockSize = n;
  outMidi.clear();
  // the sequencer: pattern edits from the panel, settings, transport
  auto& q = synth.seq;
  if (patternDirty) {
    const juce::SpinLock::ScopedTryLockType l(seqLock);
    if (l.isLocked()) { q.pat = patterns[curPattern]; patternDirty = false; }
  }
  if (q.sync != sync && q.playing) q.stop(synth, 0);
  q.sync = sync; q.keyTranspose = keyTranspose; q.recording = recording;
  if (!keyTranspose) q.transpose = 0;
  q.sendNotes = midiCfg.out; q.sendClock = midiCfg.out && midiCfg.clockOut; q.outChannel = (midiCfg.outCh - 1) & 15;
  if (sync != syncHost) q.bpm = tempo;
  synth.velSens = kVel[juce::jlimit(0, 4, midiCfg.vel)];
  const int cur = wantCursor.exchange(-1); if (cur >= 0) q.cursor = cur;
  if (wantStop.exchange(false)) q.stop(synth, 0);
  if (wantPanic.exchange(false)) {   // ALL NOTES OFF: here and on whatever we drive
    synth.allNotesOff(); synth.resetControllers();
    if (midiCfg.out) outMidi.addEvent(juce::MidiMessage::allNotesOff(midiCfg.outCh), 0);
  }
  if (wantPlay.exchange(false) && sync == syncInternal) q.start(synth, 0, 0);
  if (sync == syncHost) {
    if (auto* ph = getPlayHead())
      if (auto pos = ph->getPosition()) {
        const double bpm = pos->getBpm().orFallback(120.0);
        hostBpm = (float)bpm;
        q.hostSync(synth, pos->getIsPlaying(), pos->getPpqPosition().orFallback(0.0), bpm);
      }
  }
  drainSeq(0);
  const int pc = pendingProgramOut.exchange(-1);
  if (pc >= 0 && midiCfg.out && midiCfg.ccOut) outMidi.addEvent(juce::MidiMessage::programChange(midiCfg.outCh, pc & 127), 0);
  const bool stereo = buffer.getNumChannels() > 1;
  if (!stereo && right.size() < (size_t)n) right.resize((size_t)n);   // only if the host breaks its own block size
  float* out = buffer.getWritePointer(0);
  float* outR = stereo ? buffer.getWritePointer(1) : right.data();
  int pos = 0;
  // render up to each MIDI event so notes (and clock) land on the right sample
  for (const auto meta : midi) {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos) { synth.render(out + pos, outR + pos, at - pos); drainSeq(pos); pos = at; }
    handleMidi(meta.getMessage(), at);
  }
  if (pos < n) { synth.render(out + pos, outR + pos, n - pos); drainSeq(pos); }
  if (!stereo) for (int i = 0; i < n; i++) out[i] = 0.5f * (out[i] + outR[i]);
  // knobs send their CC when they move (KNOBS SEND CC)
  for (int i = 0; i < kNumParams; i++) {
    const int v = (int)std::round(params[i]->getValue() * 127.f);
    if (v != lastCC[i]) {
      if (midiCfg.out && midiCfg.ccOut && lastCC[i] >= 0) { outMidi.addEvent(juce::MidiMessage::controllerEvent(midiCfg.outCh, kParamCC[i], v), 0); midiOutActivity = 1.f; }
      lastCC[i] = v;
    }
  }
  // steps the recorder wrote go back into the stored pattern
  if (q.nRec) {
    const juce::SpinLock::ScopedLockType l(seqLock);
    for (int i = 0; i < q.nRec; i++) patterns[curPattern].steps[q.rec[i].step & 63] = { q.rec[i].note, q.rec[i].flags };
    q.nRec = 0;
  }
  midi.swapWith(outMidi);
  level = synth.level();
  gate = synth.gate();
  seqPlaying = q.playing ? 1 : 0; seqStep = q.playStep; seqCursor = q.cursor; seqTranspose = q.transpose;
}

void TaurusProcessor::setCurrentProgram(int index) {
  program = juce::jlimit(0, kNumPresets - 1, index);
  randomSound = false;
  for (int i = 0; i < kNumSynthParams; i++) params[i]->setValueNotifyingHost(kPresets[program].v[i]);   // the rack stays as it is
  pendingProgramOut = program;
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
  // the sequencer's patterns and the MIDI settings travel with the session
  juce::ValueTree sq("Seq");
  sq.setProperty("cur", curPattern, nullptr); sq.setProperty("tempo", tempo, nullptr); sq.setProperty("sync", sync, nullptr); sq.setProperty("key", keyTranspose, nullptr);
  {
    const juce::SpinLock::ScopedLockType l(seqLock);
    for (int i = 0; i < kNumPatterns; i++) {
      const auto& p = patterns[i];
      juce::ValueTree pt("Pattern");
      juce::String steps;
      for (int k = 0; k < kMaxSteps; k++) steps << juce::String::toHexString(p.steps[k].note).paddedLeft('0', 2) << juce::String::toHexString(p.steps[k].flags).paddedLeft('0', 2);
      pt.setProperty("name", patternNames[i], nullptr); pt.setProperty("length", p.length, nullptr); pt.setProperty("res", p.res, nullptr);
      pt.setProperty("swing", p.swing, nullptr); pt.setProperty("gate", p.gate, nullptr); pt.setProperty("steps", steps, nullptr);
      sq.appendChild(pt, nullptr);
    }
  }
  s.appendChild(sq, nullptr);
  juce::ValueTree mc("Midi");
  mc.setProperty("inCh", midiCfg.inCh, nullptr); mc.setProperty("progIn", midiCfg.progIn, nullptr); mc.setProperty("bend", midiCfg.bend, nullptr);
  mc.setProperty("vel", midiCfg.vel, nullptr); mc.setProperty("out", midiCfg.out, nullptr); mc.setProperty("outCh", midiCfg.outCh, nullptr);
  mc.setProperty("thru", midiCfg.thru, nullptr); mc.setProperty("ccOut", midiCfg.ccOut, nullptr); mc.setProperty("clockOut", midiCfg.clockOut, nullptr);
  s.appendChild(mc, nullptr);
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
      auto sq = s.getChildWithName("Seq");
      if (sq.isValid()) {
        tempo = juce::jlimit(20.f, 300.f, (float)sq.getProperty("tempo", 120.f));
        sync = juce::jlimit(0, 2, (int)sq.getProperty("sync", sync));
        keyTranspose = (bool)sq.getProperty("key", false);
        const juce::SpinLock::ScopedLockType l(seqLock);
        curPattern = juce::jlimit(0, kNumPatterns - 1, (int)sq.getProperty("cur", 0));
        for (int i = 0; i < kNumPatterns && i < sq.getNumChildren(); i++) {
          const auto pt = sq.getChild(i);
          auto& p = patterns[i];
          patternNames[i] = pt.getProperty("name", patternNames[i]).toString();
          p.length = juce::jlimit(1, kMaxSteps, (int)pt.getProperty("length", 16));
          p.res = juce::jlimit(0, kNumRes - 1, (int)pt.getProperty("res", 0));
          p.swing = juce::jlimit(0.f, 1.f, (float)pt.getProperty("swing", 0.f));
          p.gate = juce::jlimit(0.f, 1.f, (float)pt.getProperty("gate", 0.5f));
          const auto steps = pt.getProperty("steps", "").toString();
          for (int k = 0; k < kMaxSteps && steps.length() >= (k + 1) * 4; k++) {
            p.steps[k].note = (unsigned char)steps.substring(k * 4, k * 4 + 2).getHexValue32();
            p.steps[k].flags = (unsigned char)steps.substring(k * 4 + 2, k * 4 + 4).getHexValue32();
          }
        }
        patternDirty = true;
        s.removeChild(sq, nullptr);
      }
      auto mc = s.getChildWithName("Midi");
      if (mc.isValid()) {
        midiCfg.inCh = juce::jlimit(0, 16, (int)mc.getProperty("inCh", 0)); midiCfg.progIn = (bool)mc.getProperty("progIn", true);
        midiCfg.bend = juce::jlimit(1, 12, (int)mc.getProperty("bend", 2)); midiCfg.vel = juce::jlimit(0, 4, (int)mc.getProperty("vel", 1));
        midiCfg.out = (bool)mc.getProperty("out", false); midiCfg.outCh = juce::jlimit(1, 16, (int)mc.getProperty("outCh", 1));
        midiCfg.thru = (bool)mc.getProperty("thru", false); midiCfg.ccOut = (bool)mc.getProperty("ccOut", false); midiCfg.clockOut = (bool)mc.getProperty("clockOut", false);
        s.removeChild(mc, nullptr);
      }
      state.replaceState(s);   // a session saved before the rack existed keeps the rack's defaults
    }
  }
}

juce::AudioProcessorEditor* TaurusProcessor::createEditor() { return new TaurusEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TaurusProcessor(); }
