#include "PluginEditor.h"
#include "BinaryData.h"

using namespace t2k;

namespace {
juce::Point<float> pt(const juce::var& a) { return { (float)a[0], (float)a[1] }; }
float angleOf(float v) { return juce::degreesToRadians(-135.f + 270.f * v); }   // 0 = straight up
}

TaurusEditor::TaurusEditor(TaurusProcessor& p) : AudioProcessorEditor(p), proc(p) {
  face = juce::ImageCache::getFromMemory(BinaryData::faceplate_png, BinaryData::faceplate_pngSize);
  michroma = juce::Typeface::createSystemTypefaceFor(BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize);
  // control positions on the faceplate, shared with the Android app
  const auto lay = juce::JSON::parse(juce::String::fromUTF8(BinaryData::layout_json, BinaryData::layout_jsonSize));
  W = (float)lay["width"]; H = (float)lay["height"];
  const std::pair<const char*, int> knobIds[] = { { "volume", pVolume }, { "tune", pTune }, { "beat", pBeat }, { "filter", pFilterKnob } };
  for (auto [name, id] : knobIds) { auto k = lay["knobs"][name]; knobs.push_back({ id, pt(k["pos"]), (float)k["r"] }); }
  const std::pair<const char*, int> sliderIds[] = { { "glide", pGlide }, { "mix", pMix }, { "oscb", pOscB }, { "attack", pAttack }, { "sustain", pSustain },
    { "decay", pDecay }, { "cutoff", pCutoff }, { "emphasis", pEmphasis }, { "camount", pContourAmt }, { "cattack", pContourAtk }, { "cdecay", pContourDec } };
  for (auto [name, id] : sliderIds) { auto s = lay["sliders"][name]; sliders.push_back({ id, (float)s["x"], (float)s["top"], (float)s["bottom"], s["led"].toString() == "red" }); }
  const std::tuple<const char*, int, int> buttonIds[] = { { "variable", pMode, 0 }, { "taurus", pMode, 1 }, { "tuba", pMode, 2 }, { "bass", pMode, 3 },
    { "glideon", pGlideOn, -1 }, { "decayon", pDecayOn, -1 }, { "octaveon", pOctaveOn, -1 } };
  for (auto [name, id, mv] : buttonIds) { auto b = lay["buttons"][name]; buttons.push_back({ id, mv, pt(b["pos"]), (float)b["size"], b["color"].toString() == "pink" }); }
  auto o = lay["octaveSwitch"];
  sw = { (float)o["x"], (float)o["w"], (float)o["h"], (float)o["cy"], (float)o["stops"]["lo"], (float)o["stops"]["mid"], (float)o["stops"]["hi"] };
  ledMidi = pt(lay["leds"]["midi"]); ledGate = pt(lay["leds"]["gate"]); ledPitch = pt(lay["leds"]["pitchcv"]); ledFilter = pt(lay["leds"]["filtercv"]);

  units[0] = { "REV 7", "DIGITAL REVERBERATOR", 12, -1, "", { pRevType, pRevTime, pRevPre, pRevHf, pRevMix }, { "TYPE", "TIME", "PRE-DELAY", "HF DAMP", "MIX" },
                juce::Colour(0xff30343a), juce::Colour(0xff1c1f23), juce::Colour(0xff04130d), juce::Colour(90, 255, 175) };
  units[1] = { "TC DELAY", "DYNAMIC DIGITAL DELAY", 758, pDlyPingPong, "PING-PONG", { pDlyTime, pDlyFdbk, pDlyMod, pDlyDuck, pDlyMix }, { "TIME", "FEEDBACK", "MOD", "DUCK", "MIX" },
                juce::Colour(0xff191919), juce::Colour(0xff0b0b0b), juce::Colour(0xff170404), juce::Colour(255, 64, 48) };

  // the MIDI page's CC map
  std::vector<std::pair<int, juce::String>> cc;
  for (int i = 0; i < kNumParams; i++) cc.push_back({ kParamCC[i], juce::String(kParams[i].name).toUpperCase() });
  for (auto [n, t] : { std::pair<int, const char*>{ 1, "MOD WHEEL: FILTER" }, { 64, "SUSTAIN PEDAL" }, { 120, "ALL SOUND OFF" }, { 121, "RESET CONTROLLERS" }, { 123, "ALL NOTES OFF" } }) cc.push_back({ n, t });
  std::sort(cc.begin(), cc.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (auto& [n, t] : cc) ccList.push_back({ juce::String(n), t });
  ccList.push_back({ "PB", "PITCH BEND" }); ccList.push_back({ "AT", "AFTERTOUCH: FILTER" }); ccList.push_back({ "PC", "PROGRAM CHANGE: PRESET" });

  const double aspect = W / (H + barH);
  constrainer.setFixedAspectRatio(aspect);
  constrainer.setSizeLimits(750, (int)(750 / aspect), 2250, (int)(2250 / aspect));
  setConstrainer(&constrainer);
  setResizable(true, true);
  setSize(1125, (int)(1125 / aspect));
  startTimerHz(30);
}

void TaurusEditor::resized() {}

void TaurusEditor::timerCallback() {
  midiGlow = juce::jmax(midiGlow * 0.85f, proc.midiActivity.exchange(0.f));
  midiOutGlow = juce::jmax(midiOutGlow * 0.85f, proc.midiOutActivity.exchange(0.f));
  repaint();
}

// ---------- drawing (matches the Android app's canvas drawing) ----------
void TaurusEditor::paint(juce::Graphics& g) {
  const float s = getWidth() / W;
  g.addTransform(juce::AffineTransform::scale(s));
  if (page == Page::Rack) { drawRack(g); drawBar(g); return; }
  if (page == Page::Seq) { drawSeq(g); drawBar(g); return; }
  if (page == Page::Midi) { drawMidi(g); drawBar(g); return; }
  g.drawImage(face, juce::Rectangle<float>(0, 0, W, H));
  for (auto& k : knobs) drawKnob(g, k, value(k.param));
  const int mode = (int)std::round(value(pMode) * 3.f);
  for (auto& sl : sliders) drawSlider(g, sl, value(sl.param), mode == mVariable || sl.param == pGlide);
  drawSwitch(g, value(pOctave));
  for (auto& b : buttons) drawButton(g, b, b.modeValue >= 0 ? mode == b.modeValue : value(b.param) > 0.5f);
  drawLed(g, ledMidi, midiGlow, juce::Colour(255, 40, 30));
  drawLed(g, ledGate, proc.gate ? 1.f : 0.f, juce::Colour(255, 40, 30));
  drawLed(g, ledPitch, proc.gate ? 0.6f : 0.f, juce::Colour(255, 40, 30));
  drawLed(g, ledFilter, juce::jmin(1.f, proc.level.load() * 2.2f), juce::Colour(255, 170, 40));
  drawBar(g);
}

void TaurusEditor::drawKnob(juce::Graphics& g, const Knob& k, float v) {
  const float r = k.r, x = k.pos.x, y = k.pos.y;
  g.setColour(juce::Colour(0xff121212)); g.fillEllipse(x - r, y - r, r * 2, r * 2);
  g.setColour(juce::Colour(0xff2b2b2b));
  for (int i = 0; i < 28; i++) {
    const float a = i / 28.f * juce::MathConstants<float>::twoPi;
    g.drawLine(x + std::cos(a) * r * 0.72f, y + std::sin(a) * r * 0.72f, x + std::cos(a) * r * 0.98f, y + std::sin(a) * r * 0.98f, 1.5f);
  }
  const float cr = r * 0.64f;
  juce::ColourGradient grd(juce::Colour(0xfffbfbfb), x - cr * 0.3f, y - cr * 0.35f, juce::Colour(0xff8c8c90), x + cr * 0.7f, y + cr * 0.7f, true);
  grd.addColour(0.55, juce::Colour(0xffd4d4d6));
  g.setGradientFill(grd); g.fillEllipse(x - cr, y - cr, cr * 2, cr * 2);
  g.setColour(juce::Colours::white.withAlpha(0.18f));
  for (int i = 1; i < 6; i++) { const float rr = cr * i / 6.f; g.drawEllipse(x - rr, y - rr, rr * 2, rr * 2, 0.8f); }
  g.setColour(juce::Colour(0xff555555)); g.drawEllipse(x - cr, y - cr, cr * 2, cr * 2, 1.2f);
  const float a = angleOf(v);
  g.setColour(juce::Colours::white);
  juce::Path ptr; ptr.startNewSubPath(x + std::sin(a) * r * 0.7f, y - std::cos(a) * r * 0.7f); ptr.lineTo(x + std::sin(a) * r * 0.95f, y - std::cos(a) * r * 0.95f);
  g.strokePath(ptr, juce::PathStrokeType(juce::jmax(2.f, r * 0.09f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void TaurusEditor::drawSlider(juce::Graphics& g, const Slider& s, float v, bool lit) {
  const float y = s.bottom - v * (s.bottom - s.top);
  g.setColour(juce::Colour(0xff1c1c1d)); g.fillRoundedRectangle(s.x - 8, y - 11, 16, 22, 3);
  g.setColour(juce::Colour(0xff4a4a4c)); g.drawRoundedRectangle(s.x - 8, y - 11, 16, 22, 3, 1.2f);
  drawLed(g, { s.x, y }, lit ? 1.f : 0.18f, s.red ? juce::Colour(255, 50, 40) : juce::Colours::white);
}

void TaurusEditor::drawButton(juce::Graphics& g, const Button& b, bool on) {
  const float h = b.size / 2 - 3;
  const juce::Rectangle<float> r(b.pos.x - h, b.pos.y - h, h * 2, h * 2);
  if (on) {
    const auto c = b.pink ? juce::Colour(255, 120, 210) : juce::Colour(170, 215, 255);
    juce::DropShadow(c.withAlpha(0.9f), 18, {}).drawForRectangle(g, r.toNearestInt());
    g.setColour(c.withAlpha(0.55f)); g.fillRoundedRectangle(r, 3);
    g.setColour(juce::Colours::white.withAlpha(0.35f)); g.fillRoundedRectangle(r.getX() + 4, r.getY() + 3, r.getWidth() - 8, h * 0.6f, 2);
  } else { g.setColour(juce::Colours::black.withAlpha(0.42f)); g.fillRoundedRectangle(r, 3); }
}

void TaurusEditor::drawSwitch(juce::Graphics& g, float v) {
  const float half = sw.w / 2;
  g.setColour(juce::Colour(0xff111111)); g.fillRoundedRectangle(sw.x - half, sw.cy - sw.h / 2, sw.w, sw.h, 2);
  g.setColour(juce::Colour(0xff3c3c3e)); g.drawRoundedRectangle(sw.x - half, sw.cy - sw.h / 2, sw.w, sw.h, 2, 1.2f);
  const float y = v < 0.25f ? sw.lo : v > 0.75f ? sw.hi : sw.mid;
  juce::ColourGradient grd(juce::Colour(0xff9a9a9c), sw.x - half, 0, juce::Colour(0xff8a8a8c), sw.x + half, 0, false);
  grd.addColour(0.5, juce::Colour(0xffe2e2e4));
  g.setGradientFill(grd); g.fillRoundedRectangle(sw.x - half + 2, y - 6, sw.w - 4, 12, 2);
}

void TaurusEditor::drawLed(juce::Graphics& g, juce::Point<float> p, float k, juce::Colour c) {
  juce::ColourGradient glow(c.withAlpha(0.9f * k), p.x, p.y, c.withAlpha(0.f), p.x + 12, p.y, true);
  g.setGradientFill(glow); g.fillEllipse(p.x - 12, p.y - 12, 24, 24);
  g.setColour(k > 0.05f ? c.withAlpha(0.4f + 0.6f * k) : juce::Colour(0xff2a2a2a));
  g.fillEllipse(p.x - 3.2f, p.y - 3.2f, 6.4f, 6.4f);
}

// the LCD strip: ◀  001 PRESET NAME  category  ▶
void TaurusEditor::drawBar(juce::Graphics& g) {
  const juce::Rectangle<float> bar(0, H, W, barH);
  g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b1b1d), 0, H, juce::Colour(0xff121213), 0, H + barH, false));
  g.fillRect(bar);
  g.setColour(juce::Colour(0xff333333)); g.drawHorizontalLine((int)H, 0, W);
  const juce::Font f(juce::FontOptions(michroma).withHeight(22.f));
  struct B { float x, w; const char* t; bool lit; };
  for (const B& b : { B { 14.f, 60.f, "<", false }, B { W - 74.f, 60.f, ">", false }, B { W - 530.f, 110.f, "RANDOM", false },
                       B { W - 410.f, 84.f, "FX", page == Page::Rack }, B { W - 316.f, 92.f, "SEQ", page == Page::Seq }, B { W - 214.f, 100.f, "MIDI", page == Page::Midi } }) {
    g.setColour(b.lit ? juce::Colour(0xffffb347) : juce::Colour(0xff262628)); g.fillRoundedRectangle(b.x, H + 10, b.w, barH - 20, 5);
    g.setColour(b.lit ? juce::Colour(0xffffb347) : juce::Colour(0xff444444)); g.drawRoundedRectangle(b.x, H + 10, b.w, barH - 20, 5, 1.f);
    g.setColour(b.lit ? juce::Colour(0xff111111) : juce::Colour(0xffdddddd)); g.setFont(b.w > 60 ? f.withHeight(16.f) : f);
    g.drawText(b.t, juce::Rectangle<float>(b.x, H + 10, b.w, barH - 20), juce::Justification::centred);
  }
  const juce::Rectangle<float> lcd(88, H + 9, W - 628, barH - 18);
  g.setColour(juce::Colour(0xff1a0d05)); g.fillRoundedRectangle(lcd, 4);
  g.setColour(juce::Colours::black); g.drawRoundedRectangle(lcd, 4, 1.5f);
  const int prog = proc.getCurrentProgram();
  g.setColour(juce::Colour(0xffffb347)); g.setFont(f);
  const auto name = proc.randomSound ? juce::String("---  RANDOM SOUND") : juce::String(prog + 1).paddedLeft('0', 3) + "  " + juce::String(kPresets[prog].name).toUpperCase();
  g.drawText(name, lcd.reduced(18, 0), juce::Justification::centredLeft);
  g.setColour(juce::Colour(0xffa86a2a)); g.setFont(f.withHeight(15.f));
  g.drawText(proc.randomSound ? "Random" : kPresets[prog].category, lcd.reduced(18, 0), juce::Justification::centredRight);
}

// ---------- the effects rack page ----------
juce::Rectangle<float> TaurusEditor::rackRect(int u, int what) const {
  const float x = units[u].x, y = unitY;
  switch (what) {
    case 0: return { x + 40, y + 122, unitW - 80, 84 };
    case 1: return { x + 40, y + 228, 84, 54 };
    case 2: return { x + 134, y + 228, 84, 54 };
    case 3: return { x + unitW - 230, y + 228, 190, 54 };
    default: return { x + unitW - 82 - 28, y + 62 - 26, 56, 52 };
  }
}

// a knob's value as the unit's display shows it (the curves are taurus_fx.h's)
juce::String TaurusEditor::fxText(int param, float v) const {
  static const char* types[] = { "HALL", "ROOM", "VOCAL", "PLATE", "EARLY REF", "GATE", "REVERSE" };
  switch (param) {
    case pRevType: return types[juce::jlimit(0, 6, (int)std::round(v * 6.f))];
    case pRevTime: return revIsShort((int)std::round(value(pRevType) * 6.f)) ? juce::String((int)std::round(revLengthMs(v))) + " MS" : juce::String(revTimeSec(v), 1) + " S";
    case pRevPre: return juce::String((int)std::round(revPreMs(v))) + " MS";
    case pRevHf: return juce::String(revDampHz(v) / 1000.f, 1) + " KHZ";
    case pDlyTime: { const float ms = dlyTimeMs(v); return ms < 1000 ? juce::String((int)std::round(ms)) + " MS" : juce::String(ms / 1000.f, 2) + " S"; }
    default: return juce::String((int)std::round(v * 100.f)) + "%";
  }
}

bool TaurusEditor::fxEdited(int u) const {
  const auto& pr = TaurusProcessor::fxPresetAt(u, proc.fxPreset[u]);
  for (int j = 1; j < TaurusProcessor::fxCount(u); j++) if (std::abs(pr.v[j] - value(TaurusProcessor::fxFirst(u) + j)) > 0.002f) return true;
  return false;
}

void TaurusEditor::setRack(int u, int i, float v) {
  const int id = units[u].knobs[i];
  if (id == pRevType) v = std::round(juce::jlimit(0.f, 1.f, v) * 6.f) / 6.f;   // a stepped switch
  set(id, v);
  readout[u] = { juce::Time::getMillisecondCounterHiRes() + 1500.0, juce::String(units[u].labels[i]) + " " + fxText(id, value(id)) };
}

void TaurusEditor::drawRack(juce::Graphics& g) {
  g.setColour(juce::Colour(0xff070708)); g.fillRect(0.f, 0.f, W, H);
  g.setColour(juce::Colour(0xff1d1d1f)); g.fillRect(0.f, 0.f, 8.f, H); g.fillRect(W - 8, 0.f, 8.f, H);
  drawUnit(g, 0); drawUnit(g, 1);
}

void TaurusEditor::drawUnit(juce::Graphics& g, int ui) {
  const Unit& u = units[ui];
  const float x = u.x, y = unitY;
  const bool on = value(TaurusProcessor::fxFirst(ui)) > 0.5f;
  g.setGradientFill(juce::ColourGradient(u.face0, 0, y, u.face1, 0, y + unitH, false));
  g.fillRoundedRectangle(x, y, unitW, unitH, 8);
  g.setColour(juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(x, y, unitW, unitH, 8, 1.5f);
  for (auto [sx, sy] : { std::pair<float, float>{ x + 18, y + 18 }, { x + unitW - 18, y + 18 }, { x + 18, y + unitH - 18 }, { x + unitW - 18, y + unitH - 18 } }) {
    g.setColour(juce::Colour(0xff6d6d70)); g.fillEllipse(sx - 6, sy - 6, 12, 12);
    g.setColour(juce::Colour(0xff2a2a2c)); g.drawLine(sx - 4, sy, sx + 4, sy, 1.5f);
  }
  g.setColour(juce::Colour(0xffececec)); g.setFont(font(46.f)); g.drawText(u.title, juce::Rectangle<float>(x + 40, y + 28, 500, 50), juce::Justification::bottomLeft);
  g.setColour(u.ink); g.fillRect(x + 40, y + 84, 56.f, 3.f);
  g.setColour(juce::Colour(0xff9a9a9e)); g.setFont(font(15.f)); g.drawText(u.sub, juce::Rectangle<float>(x + 106, y + 76, 400, 18), juce::Justification::centredLeft);
  // ON switch with its LED
  const auto onR = rackRect(ui, 4);
  g.setColour(juce::Colour(0xff2a2a2d)); g.fillRoundedRectangle(onR, 5);
  g.setColour(juce::Colour(0xff4a4a4e)); g.drawRoundedRectangle(onR, 5, 1.2f);
  drawLed(g, onR.getCentre(), on ? 1.f : 0.f, u.ink);
  g.setColour(juce::Colour(0xff9a9a9e)); g.setFont(font(13.f));
  g.drawText(on ? "ON" : "BYPASS", juce::Rectangle<float>(onR.getX() - 30, onR.getBottom() + 4, onR.getWidth() + 60, 18), juce::Justification::centred);
  // the display
  const auto d = rackRect(ui, 0);
  g.setColour(u.screen); g.fillRoundedRectangle(d, 4);
  g.setColour(juce::Colours::black); g.drawRoundedRectangle(d, 4, 2.f);
  const int idx = proc.fxPreset[ui];
  const juce::Colour ink = u.ink.withAlpha(on ? 1.f : 0.35f);
  g.setColour(ink); g.setFont(font(33.f));
  g.drawText(juce::String(idx + 1).paddedLeft('0', 2) + " " + juce::String(TaurusProcessor::fxPresetAt(ui, idx).name).toUpperCase() + (fxEdited(ui) ? "*" : ""),
             d.reduced(18, 0), juce::Justification::centredLeft);
  const bool live = juce::Time::getMillisecondCounterHiRes() < readout[ui].until;
  juce::String right = !on ? juce::String("BYPASS") : live ? readout[ui].text
                     : ui == 0 ? fxText(pRevType, value(pRevType)) : fxText(pDlyTime, value(pDlyTime)) + (value(pDlyPingPong) > 0.5f ? " P-P" : "");
  g.setColour(u.ink.withAlpha(on ? (live ? 1.f : 0.7f) : 0.35f)); g.setFont(font(live ? 21.f : 17.f));
  g.drawText(right, d.reduced(16, 0), juce::Justification::centredRight);
  // preset buttons and the ping-pong switch
  auto button = [&](juce::Rectangle<float> r, const juce::String& t, bool lit) {
    g.setColour(lit ? u.ink.withAlpha(0.28f) : juce::Colour(0xff26262a)); g.fillRoundedRectangle(r, 5);
    g.setColour(lit ? u.ink.withAlpha(0.9f) : juce::Colour(0xff48484c)); g.drawRoundedRectangle(r, 5, 1.2f);
    g.setColour(juce::Colour(0xffdedede)); g.setFont(font(18.f)); g.drawText(t, r, juce::Justification::centred);
  };
  button(rackRect(ui, 1), "<", false); button(rackRect(ui, 2), ">", false);
  g.setColour(juce::Colour(0xff7a7a7e)); g.setFont(font(13.f));
  g.drawText("PRESET", juce::Rectangle<float>(x + 232, y + 228, 200, 54), juce::Justification::centredLeft);
  if (u.extra >= 0) button(rackRect(ui, 3), u.extraLabel, value(u.extra) > 0.5f);
  for (int i = 0; i < 5; i++) {
    const auto c = rackKnobPos(ui, i);
    drawKnob(g, { u.knobs[i], c, rackKnobR }, value(u.knobs[i]));
    g.setColour(juce::Colour(0xffb8b8bc)); g.setFont(font(16.f));
    g.drawText(u.labels[i], juce::Rectangle<float>(c.x - 70, c.y + 50, 140, 22), juce::Justification::centred);
  }
}

void TaurusEditor::showFxMenu(int u) {
  juce::PopupMenu menu;
  menu.addSectionHeader(juce::String(units[u].title) + " presets");
  for (int i = 0; i < TaurusProcessor::fxNumPresets(u); i++)
    menu.addItem(i + 1, juce::String(i + 1).paddedLeft('0', 2) + "  " + TaurusProcessor::fxPresetAt(u, i).name, true, i == proc.fxPreset[u]);
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [this, u](int r) {
    if (r > 0) { proc.applyFxPreset(u, r - 1); repaint(); }
  });
}

// ---------- mouse ----------
TaurusEditor::Hit TaurusEditor::hitTest(juce::Point<float> p) const {
  if (p.y > H) {
    if (p.x < 80) return { Hit::Prev };
    if (p.x > W - 80) return { Hit::Next };
    if (p.x > W - 535 && p.x < W - 415) return { Hit::Random };
    if (p.x >= W - 415 && p.x < W - 321) return { Hit::PageFx };
    if (p.x >= W - 321 && p.x < W - 219) return { Hit::PageSeq };
    if (p.x >= W - 219) return { Hit::PageMidi };
    return { Hit::Lcd };
  }
  if (page == Page::Seq) {
    for (int b = 0; b < kNumSeqB; b++) if (seqRect(b).contains(p)) return { Hit::SeqBtn, b };
    for (int i = 0; i < 3; i++) if (p.getDistanceFrom({ 600.f + 110.f * i, 58.f }) < 32 * 1.4f) return { Hit::SeqKnob, i };
    if (p.y >= 152 && p.y <= 180) { const int t = (int)std::floor((p.x - 20) / 120); if (t >= 0 && t < 4 && p.x - 20 - t * 120 <= 110) return { Hit::SeqTab, t }; }
    const int i = (int)std::floor((p.x - 20) / 91.25f);
    if (i >= 0 && i < 16 && p.x - (20 + i * 91.25f) <= 85) {
      const int st = seqView() * 16 + i;
      if (st >= proc.patterns[proc.curPattern].length) return {};
      if (p.y >= 190 && p.y <= 395) return { Hit::SeqCell, st };
      if (p.y >= 401 && p.y <= 458) return { p.x - (20 + i * 91.25f) < 42.5f ? Hit::SeqAcc : Hit::SeqTie, st };
    }
    return {};
  }
  if (page == Page::Midi) {
    if (juce::Rectangle<float>(36, 428, 150, 38).contains(p)) return { Hit::Panic };
    for (int r = 0; r < 10; r++) {
      const float y = 20.f + r * 40.f;
      if (juce::Rectangle<float>(380, y, 50, 34).contains(p)) return { Hit::MidiPrev, r };
      if (juce::Rectangle<float>(436, y, 226, 34).contains(p)) return { Hit::MidiNext, r };
    }
    return {};
  }
  if (page == Page::Rack) {
    for (int u = 0; u < 2; u++) {
      for (int i = 0; i < 5; i++) if (p.getDistanceFrom(rackKnobPos(u, i)) < rackKnobR * 1.3f) return { Hit::RackKnob, i, u };
      if (rackRect(u, 4).expanded(12).contains(p)) return { Hit::RackOn, -1, u };
      if (units[u].extra >= 0 && rackRect(u, 3).contains(p)) return { Hit::RackExtra, -1, u };
      if (rackRect(u, 1).contains(p)) return { Hit::RackPrev, -1, u };
      if (rackRect(u, 2).contains(p)) return { Hit::RackNext, -1, u };
      if (rackRect(u, 0).contains(p)) return { Hit::RackDisplay, -1, u };
    }
    return {};
  }
  for (size_t i = 0; i < knobs.size(); i++) if (p.getDistanceFrom(knobs[i].pos) < knobs[i].r * 1.25f) return { Hit::Knob, (int)i };
  for (size_t i = 0; i < sliders.size(); i++) if (std::abs(p.x - sliders[i].x) < 13 && p.y > sliders[i].top - 16 && p.y < sliders[i].bottom + 16) return { Hit::Slider, (int)i };
  if (std::abs(p.x - sw.x) < sw.w + 6 && std::abs(p.y - sw.cy) < sw.h / 2 + 8) return { Hit::Switch };
  for (size_t i = 0; i < buttons.size(); i++) if (std::abs(p.x - buttons[i].pos.x) < buttons[i].size * 0.75f && std::abs(p.y - buttons[i].pos.y) < buttons[i].size * 0.75f) return { Hit::Button, (int)i };
  return {};
}

void TaurusEditor::mouseDown(const juce::MouseEvent& e) {
  const auto p = toPanel(e.position);
  const auto h = hitTest(p);
  drag = {};
  switch (h.kind) {
    case Hit::Prev: proc.setCurrentProgram((proc.getCurrentProgram() + kNumPresets - 1) % kNumPresets); break;
    case Hit::Next: proc.setCurrentProgram((proc.getCurrentProgram() + 1) % kNumPresets); break;
    case Hit::Lcd: showPresetMenu(); break;
    case Hit::Random: proc.randomize(); break;
    case Hit::PageFx: page = page == Page::Rack ? Page::Panel : Page::Rack; break;
    case Hit::PageSeq: page = page == Page::Seq ? Page::Panel : Page::Seq; break;
    case Hit::PageMidi: page = page == Page::Midi ? Page::Panel : Page::Midi; break;
    case Hit::SeqBtn: seqButton(h.index); break;
    case Hit::SeqTab: if (h.index * 16 < proc.patterns[proc.curPattern].length) seqViewPage = h.index; break;
    case Hit::SeqAcc: case Hit::SeqTie: { const int flag = h.kind == Hit::SeqAcc ? sAccent : sTie; proc.editPattern([&](Pattern& pt, juce::String&) { pt.steps[h.index].flags ^= (unsigned char)flag; }); break; }
    case Hit::SeqKnob: {
      const auto& pt = proc.patterns[proc.curPattern];
      drag = h; dragY0 = p.y; dragV0 = h.index == 0 ? (proc.tempo - 40.f) / 200.f : h.index == 1 ? pt.swing : pt.gate;
      break;
    }
    case Hit::SeqCell: drag = h; dragY0 = p.y; dragNote0 = proc.patterns[proc.curPattern].steps[h.index].note; dragMoved = false; break;
    case Hit::MidiPrev: midiRowStep(h.index, -1); break;
    case Hit::MidiNext: midiRowStep(h.index, 1); break;
    case Hit::Panic: proc.panic(); break;
    case Hit::RackOn: case Hit::RackExtra: {
      auto* prm = proc.param(h.kind == Hit::RackOn ? TaurusProcessor::fxFirst(h.unit) : units[h.unit].extra);
      prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->getValue() > 0.5f ? 0.f : 1.f); prm->endChangeGesture();
      break;
    }
    case Hit::RackPrev: proc.applyFxPreset(h.unit, proc.fxPreset[h.unit] - 1); break;
    case Hit::RackNext: proc.applyFxPreset(h.unit, proc.fxPreset[h.unit] + 1); break;
    case Hit::RackDisplay: showFxMenu(h.unit); break;
    case Hit::RackKnob:
      proc.param(units[h.unit].knobs[h.index])->beginChangeGesture();
      drag = h; dragY0 = p.y; dragV0 = value(units[h.unit].knobs[h.index]);
      break;
    case Hit::Button: {
      auto& b = buttons[(size_t)h.index];
      auto* prm = proc.param(b.param);
      prm->beginChangeGesture();
      prm->setValueNotifyingHost(b.modeValue >= 0 ? b.modeValue / 3.f : (prm->getValue() > 0.5f ? 0.f : 1.f));
      prm->endChangeGesture();
      break;
    }
    case Hit::Switch: {
      const float v = p.y < sw.cy - 4 ? 1.f : p.y > sw.cy + 4 ? 0.f : 0.5f;
      auto* prm = proc.param(pOctave);
      prm->beginChangeGesture(); prm->setValueNotifyingHost(v); prm->endChangeGesture();
      break;
    }
    case Hit::Slider: {
      auto& s = sliders[(size_t)h.index];
      proc.param(s.param)->beginChangeGesture();
      set(s.param, (s.bottom - p.y) / (s.bottom - s.top));
      drag = h;
      break;
    }
    case Hit::Knob:
      proc.param(knobs[(size_t)h.index].param)->beginChangeGesture();
      drag = h; dragY0 = p.y; dragV0 = value(knobs[(size_t)h.index].param);
      break;
    case Hit::None: break;
  }
  repaint();
}

void TaurusEditor::mouseDrag(const juce::MouseEvent& e) {
  const auto p = toPanel(e.position);
  if (drag.kind == Hit::Slider) { auto& s = sliders[(size_t)drag.index]; set(s.param, (s.bottom - p.y) / (s.bottom - s.top)); }
  else if (drag.kind == Hit::Knob) set(knobs[(size_t)drag.index].param, dragV0 + (dragY0 - p.y) / (e.mods.isShiftDown() ? 900.f : 180.f));
  else if (drag.kind == Hit::RackKnob) setRack(drag.unit, drag.index, dragV0 + (dragY0 - p.y) / (e.mods.isShiftDown() ? 900.f : 180.f));
  else if (drag.kind == Hit::SeqKnob) seqKnob(drag.index, dragV0 + (dragY0 - p.y) / (e.mods.isShiftDown() ? 900.f : 180.f));
  else if (drag.kind == Hit::SeqCell) {   // drag up / down: the step's note
    const int semis = (int)std::round((dragY0 - p.y) / 12.f);
    if (semis != 0 || dragMoved) {
      dragMoved = true;
      const int n = juce::jlimit(12, 96, dragNote0 + semis);
      proc.editPattern([&](Pattern& pt, juce::String&) { pt.steps[drag.index].note = (unsigned char)n; pt.steps[drag.index].flags |= sGate; });
      static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
      flash("STEP " + juce::String(drag.index + 1) + ": " + names[n % 12] + juce::String(n / 12 - 1));
    }
  }
  repaint();
}

void TaurusEditor::mouseUp(const juce::MouseEvent&) {
  if (drag.kind == Hit::Slider) proc.param(sliders[(size_t)drag.index].param)->endChangeGesture();
  if (drag.kind == Hit::Knob) proc.param(knobs[(size_t)drag.index].param)->endChangeGesture();
  if (drag.kind == Hit::RackKnob) proc.param(units[drag.unit].knobs[drag.index])->endChangeGesture();
  if (drag.kind == Hit::SeqCell && !dragMoved) {   // a tap: the step on / off, and the record cursor there
    const int st = drag.index;
    proc.editPattern([&](Pattern& pt, juce::String&) { auto& f = pt.steps[st].flags; f = (f & sGate) ? 0 : (unsigned char)(f | sGate); });
    proc.setCursor(st);
    repaint();
  }
  drag = {};
}

// double-click a knob or slider: back to the preset's value
void TaurusEditor::mouseDoubleClick(const juce::MouseEvent& e) {
  const auto h = hitTest(toPanel(e.position));
  if (h.kind == Hit::RackKnob) {   // back to the unit preset's value
    const int id = units[h.unit].knobs[h.index];
    auto* prm = proc.param(id); prm->beginChangeGesture();
    setRack(h.unit, h.index, TaurusProcessor::fxPresetAt(h.unit, proc.fxPreset[h.unit]).v[id - TaurusProcessor::fxFirst(h.unit)]);
    prm->endChangeGesture(); repaint(); return;
  }
  int id = -1;
  if (h.kind == Hit::Knob) id = knobs[(size_t)h.index].param;
  if (h.kind == Hit::Slider) id = sliders[(size_t)h.index].param;
  if (id >= 0) { auto* prm = proc.param(id); prm->beginChangeGesture(); prm->setValueNotifyingHost(proc.presetValue(id)); prm->endChangeGesture(); repaint(); }
}

void TaurusEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
  const auto h = hitTest(toPanel(e.position));
  if (h.kind == Hit::RackKnob) {
    const int id = units[h.unit].knobs[h.index];
    auto* prm = proc.param(id); prm->beginChangeGesture();
    setRack(h.unit, h.index, value(id) + w.deltaY * (id == pRevType ? 0.17f : 0.05f));
    prm->endChangeGesture(); repaint(); return;
  }
  int id = -1;
  if (h.kind == Hit::Knob) id = knobs[(size_t)h.index].param;
  if (h.kind == Hit::Slider) id = sliders[(size_t)h.index].param;
  if (id >= 0) { auto* prm = proc.param(id); prm->beginChangeGesture(); set(id, value(id) + w.deltaY * 0.05f); prm->endChangeGesture(); repaint(); }
}

void TaurusEditor::showPresetMenu() {
  juce::PopupMenu menu;
  juce::String cat; juce::PopupMenu sub;
  for (int i = 0; i <= kNumPresets; i++) {
    if (i == kNumPresets || cat != kPresets[i].category) {
      if (cat.isNotEmpty()) menu.addSubMenu(cat, sub);
      if (i == kNumPresets) break;
      cat = kPresets[i].category; sub = {};
    }
    sub.addItem(i + 1, juce::String(i + 1).paddedLeft('0', 3) + "  " + kPresets[i].name, true, i == proc.getCurrentProgram());
  }
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [this](int r) {
    if (r > 0) { proc.setCurrentProgram(r - 1); repaint(); }
  });
}

// ---------- the SEQ page (same layout as the Android app's) ----------
namespace {
const char* kNoteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
juce::String noteName(int n) { return juce::String(kNoteNames[n % 12]) + juce::String(n / 12 - 1); }
const char* kResNames[] = { "1/16", "1/8", "1/16T", "1/8T" };
const char* kSyncNames[] = { "INT CLOCK", "MIDI CLOCK", "HOST SYNC" };
const juce::Colour kAmber(255, 179, 71);
}

juce::Rectangle<float> TaurusEditor::seqRect(int b) {
  static const float r[kNumSeqB][4] = {
    { 20, 14, 500, 70 }, { 20, 92, 70, 50 }, { 100, 92, 70, 50 }, { 190, 92, 110, 50 }, { 310, 92, 110, 50 }, { 430, 92, 90, 50 },
    { 900, 40, 46, 46 }, { 1004, 40, 46, 46 }, { 900, 96, 150, 46 }, { 1070, 40, 130, 46 }, { 1070, 96, 130, 46 },
    { 1220, 40, 120, 46 }, { 1220, 96, 120, 46 }, { 1360, 40, 120, 46 }, { 1360, 96, 120, 46 } };
  return { r[b][0], r[b][1], r[b][2], r[b][3] };
}

int TaurusEditor::seqView() const {
  const int pages = (proc.patterns[proc.curPattern].length + 15) / 16;
  const int step = proc.seqStep.load();
  const int v = proc.seqPlaying.load() && step >= 0 ? step / 16 : seqViewPage;
  return juce::jlimit(0, juce::jmax(0, pages - 1), v);
}

void TaurusEditor::pbtn(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, bool lit, juce::Colour c, float size, bool dim) {
  g.setColour(lit ? c.withAlpha(0.3f) : dim ? juce::Colour(0xff161618) : juce::Colour(0xff232326)); g.fillRoundedRectangle(r, 5);
  g.setColour(lit ? c.withAlpha(0.95f) : juce::Colour(0xff47474b)); g.drawRoundedRectangle(r, 5, 1.2f);
  g.setColour(lit ? c : dim ? juce::Colour(0xff4a4a4e) : juce::Colour(0xffdcdcdc)); g.setFont(font(size * 1.25f));
  g.drawText(t, r, juce::Justification::centred);
}

void TaurusEditor::drawSeq(juce::Graphics& g) {
  g.setColour(juce::Colour(0xff0c0c0d)); g.fillRect(0.f, 0.f, W, H);
  const auto& pt = proc.patterns[proc.curPattern];
  const bool playing = proc.seqPlaying.load() != 0;
  const int step = proc.seqStep.load(), cursor = proc.seqCursor.load(), view = seqView(), tr = proc.seqTranspose.load();
  // display
  const auto d = seqRect(bDisplay);
  g.setColour(juce::Colour(0xff1a0d05)); g.fillRoundedRectangle(d, 4);
  g.setColour(juce::Colours::black); g.drawRoundedRectangle(d, 4, 2.f);
  g.setColour(kAmber); g.setFont(font(27.f));
  g.drawText("P" + juce::String(proc.curPattern + 1).paddedLeft('0', 2) + " " + proc.patternNames[proc.curPattern].toUpperCase(), d.withTrimmedLeft(14).withHeight(44).withY(d.getY() + 6), juce::Justification::centredLeft, true);
  juce::String info;
  if (juce::Time::getMillisecondCounterHiRes() < msgUntil) info = msg;
  else {
    const juce::String bpm = proc.sync == syncExternal ? juce::String("MIDI CLOCK") : juce::String((int)std::round(proc.sync == syncHost ? proc.hostBpm.load() : proc.tempo)) + " BPM";
    info = bpm + " · " + juce::String(pt.length) + " STEPS · " + kResNames[pt.res & 3] + " · SWING " + juce::String((int)std::round(swingPercent(pt.swing))) + "%";
    if (tr) info << " · KEY " << (tr > 0 ? "+" : "") << tr;
  }
  g.setColour(juce::Colour(0xffd08a3a)); g.setFont(font(15.f));
  g.drawText(info, d.withTrimmedLeft(14).withTrimmedRight(10).withY(d.getY() + 44).withHeight(22), juce::Justification::centredLeft, true);
  pbtn(g, seqRect(bPrev), "<", false, kAmber, 14); pbtn(g, seqRect(bNext), ">", false, kAmber, 14);
  pbtn(g, seqRect(bPlay), playing ? "STOP" : "PLAY", playing, juce::Colour(90, 255, 140), 14);
  pbtn(g, seqRect(bRec), "REC", proc.recording, juce::Colour(255, 70, 60), 14);
  pbtn(g, seqRect(bRest), "REST", false, kAmber, 14, !(proc.recording && !playing));
  const float kv[3] = { (proc.tempo - 40.f) / 200.f, pt.swing, pt.gate };
  const char* kl[3] = { "TEMPO", "SWING", "GATE" };
  for (int i = 0; i < 3; i++) {
    const juce::Point<float> c(600.f + 110.f * i, 58.f);
    drawKnob(g, { -1, c, 32.f }, kv[i]);
    g.setColour(juce::Colour(0xffb8b8bc)); g.setFont(font(15.f));
    g.drawText(kl[i], juce::Rectangle<float>(c.x - 60, c.y + 40, 120, 20), juce::Justification::centred);
  }
  g.setColour(juce::Colour(0xff8a8a8e)); g.setFont(font(13.f)); g.drawText("LENGTH", juce::Rectangle<float>(900, 14, 150, 22), juce::Justification::centred);
  pbtn(g, seqRect(bLenDown), "-", false, kAmber, 20); pbtn(g, seqRect(bLenUp), "+", false, kAmber, 20);
  g.setColour(kAmber); g.setFont(font(25.f)); g.drawText(juce::String(pt.length), juce::Rectangle<float>(946, 40, 58, 46), juce::Justification::centred);
  pbtn(g, seqRect(bRes), juce::String("STEP ") + kResNames[pt.res & 3], false, kAmber, 13);
  pbtn(g, seqRect(bKey), "KEY TRANSP", proc.keyTranspose, kAmber, 12);
  pbtn(g, seqRect(bSync), kSyncNames[juce::jlimit(0, 2, proc.sync)], proc.sync != syncInternal, juce::Colour(120, 200, 255), 12);
  pbtn(g, seqRect(bClear), "CLEAR", false, kAmber, 13); pbtn(g, seqRect(bFactory), "FACTORY", false, kAmber, 13);
  pbtn(g, seqRect(bImport), "IMPORT", false, kAmber, 13); pbtn(g, seqRect(bExport), "EXPORT", false, kAmber, 13);
  const int pages = (pt.length + 15) / 16;
  for (int t = 0; t < 4; t++) pbtn(g, { 20.f + t * 120.f, 152, 110, 28 }, juce::String(t * 16 + 1) + "-" + juce::String(t * 16 + 16), t == view, kAmber, 11, t >= pages);
  g.setColour(juce::Colour(0xff6a6a6e)); g.setFont(font(13.f));
  g.drawText("CLICK A STEP: ON / OFF  ·  DRAG UP / DOWN: NOTE  ·  ACCENT / TIE UNDER EACH STEP", juce::Rectangle<float>(515, 152, 970, 28), juce::Justification::centredLeft);
  for (int i = 0; i < 16; i++) {
    const int st = view * 16 + i;
    const float x = 20 + i * 91.25f;
    const bool active = st < pt.length;
    const auto& s = pt.steps[st];
    const bool on = active && (s.flags & sGate), acc = (s.flags & sAccent) != 0, tie = (s.flags & sTie) != 0;
    const juce::Rectangle<float> cell(x, 190, 85, 205);
    if (on) g.setGradientFill(juce::ColourGradient(acc ? juce::Colour(0xffffd9a0) : juce::Colour(0xffd9a86a), 0, 190, acc ? juce::Colour(0xffd0803c) : juce::Colour(0xff8a5a2c), 0, 395, false));
    else g.setColour(active ? juce::Colour(0xff242427) : juce::Colour(0xff111112));
    g.fillRoundedRectangle(cell, 6);
    g.setColour(juce::Colours::black); g.drawRoundedRectangle(cell, 6, 1.5f);
    if (playing && st == step) { g.setColour(juce::Colours::white); g.drawRoundedRectangle(cell, 6, 3.f); }
    else if (proc.recording && !playing && active && st == cursor % juce::jmax(1, pt.length)) { g.setColour(juce::Colour(255, 70, 60)); g.drawRoundedRectangle(cell, 6, 3.f); }
    g.setColour(on ? juce::Colour(0xff4a2c10) : juce::Colour(0xff5a5a5e)); g.setFont(font(13.f));
    g.drawText(juce::String(st + 1), juce::Rectangle<float>(x + 8, 194, 60, 18), juce::Justification::centredLeft);
    g.setColour(on ? juce::Colour(0xff1a0d05) : active ? juce::Colour(0xff4a4a4e) : juce::Colour(0xff2a2a2c)); g.setFont(font(24.f));
    g.drawText(on ? noteName(s.note) : juce::String("-"), cell, juce::Justification::centred);
    if (on && tie) { g.setColour(kAmber); g.fillRect(x + 79, 289.5f, 18.f, 6.f); }
    pbtn(g, { x, 401, 40.5f, 57 }, "ACC", active && acc, kAmber, 10, !active);
    pbtn(g, { x + 44.5f, 401, 40.5f, 57 }, "TIE", active && tie, kAmber, 10, !active);
  }
}

bool TaurusEditor::confirmed(const juce::String& what, const juce::String& text) {
  const double now = juce::Time::getMillisecondCounterHiRes();
  if (confirmWhat == what && now < confirmUntil) { confirmWhat = {}; return true; }
  confirmWhat = what; confirmUntil = now + 3000.0; flash(text);
  return false;
}

void TaurusEditor::setSync(int s) {
  proc.requestStop();
  proc.sync = s;
  flash(s == syncInternal ? "INTERNAL CLOCK" : s == syncExternal ? "FOLLOWING MIDI CLOCK IN" : "FOLLOWING THE HOST'S TRANSPORT");
}

void TaurusEditor::seqButton(int b) {
  const bool playing = proc.seqPlaying.load() != 0;
  switch (b) {
    case bDisplay: showPatternMenu(); break;
    case bPrev: case bNext: proc.selectPattern(proc.curPattern + (b == bNext ? 1 : -1)); seqViewPage = 0; break;
    case bPlay:
      if (proc.sync == syncExternal) flash("FOLLOWING MIDI CLOCK: START IT FROM YOUR MIDI GEAR");
      else if (proc.sync == syncHost) flash("FOLLOWING THE HOST: PRESS PLAY IN YOUR DAW");
      else if (playing) proc.requestStop(); else proc.requestPlay();
      break;
    case bRec: proc.recording = !proc.recording; flash(proc.recording ? (playing ? "REC: PLAY ALONG TO RECORD" : "REC: PLAY A NOTE FOR EACH STEP, REST TO SKIP") : "REC OFF"); break;
    case bRest:
      if (!(proc.recording && !playing)) { flash("REST: TURN ON REC WHILE STOPPED TO STEP-RECORD"); break; }
      {
        const int len = juce::jmax(1, proc.patterns[proc.curPattern].length), c = proc.seqCursor.load() % len;
        proc.editPattern([&](Pattern& pt, juce::String&) { pt.steps[c].flags = 0; });
        proc.setCursor((c + 1) % len);
      }
      break;
    case bLenDown: case bLenUp: proc.editPattern([&](Pattern& pt, juce::String&) { pt.length = juce::jlimit(1, kMaxSteps, pt.length + (b == bLenUp ? 1 : -1)); }); break;
    case bRes: proc.editPattern([&](Pattern& pt, juce::String&) { pt.res = (pt.res + 1) % kNumRes; }); break;
    case bKey: proc.keyTranspose = !proc.keyTranspose; flash(proc.keyTranspose ? "KEY TRANSPOSE: PLAY A NOTE WHILE IT RUNS" : "KEY TRANSPOSE OFF"); break;
    case bSync: setSync((proc.sync + 1) % 3); break;
    case bClear:
      if (confirmed("clear", "CLICK CLEAR AGAIN TO CLEAR THIS PATTERN")) { proc.editPattern([](Pattern& pt, juce::String&) { for (auto& s : pt.steps) s.flags = 0; }); flash("CLEARED"); }
      break;
    case bFactory:
      if (confirmed("factory", "CLICK FACTORY AGAIN TO RESTORE THIS SLOT")) { proc.loadFactoryPattern(proc.curPattern); flash("FACTORY PATTERN RESTORED"); }
      break;
    case bImport:
      chooser = std::make_unique<juce::FileChooser>("Import a MIDI file into this pattern", juce::File(), "*.mid;*.midi;*.smf;*.kar");
      chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult(); if (f.existsAsFile()) importFile(f);
      });
      break;
    case bExport: {
      const auto name = proc.patternNames[proc.curPattern].removeCharacters("\\/:*?\"<>|").trim();
      chooser = std::make_unique<juce::FileChooser>("Export this pattern as a MIDI file",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Taurus2000 " + (name.isEmpty() ? juce::String("pattern") : name) + ".mid"), "*.mid");
      chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult(); if (f != juce::File()) exportFile(f.withFileExtension("mid"));
      });
      break;
    }
    default: break;
  }
  repaint();
}

void TaurusEditor::seqKnob(int i, float v) {
  v = juce::jlimit(0.f, 1.f, v);
  if (i == 0) { proc.tempo = std::round(40.f + v * 200.f); flash("TEMPO " + juce::String((int)proc.tempo) + " BPM" + (proc.sync == syncHost ? " (HOST SETS IT NOW)" : "")); }
  else if (i == 1) { proc.editPattern([&](Pattern& pt, juce::String&) { pt.swing = v; }); flash("SWING " + juce::String((int)std::round(swingPercent(v))) + "%"); }
  else { proc.editPattern([&](Pattern& pt, juce::String&) { pt.gate = v; }); flash("GATE " + juce::String((int)std::round(100.f * gateFraction(v))) + "%"); }
}

void TaurusEditor::showPatternMenu() {
  juce::PopupMenu menu;
  menu.addSectionHeader("Sequencer patterns");
  for (int i = 0; i < kNumPatterns; i++)
    menu.addItem(i + 1, "P" + juce::String(i + 1).paddedLeft('0', 2) + "  " + proc.patternNames[i] + "  (" + juce::String(proc.patterns[i].length) + " steps)", true, i == proc.curPattern);
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [this](int r) {
    if (r > 0) { proc.selectPattern(r - 1); seqViewPage = 0; repaint(); }
  });
}

void TaurusEditor::importFile(const juce::File& f) {
  juce::MemoryBlock mb;
  if (!f.loadFileAsData(mb) || mb.getSize() > (1u << 24)) { flash("COULDN'T READ THAT FILE"); return; }
  Pattern imported;
  imported.res = proc.patterns[proc.curPattern].res;
  float bpm = 120;
  const int r = midiImport((const unsigned char*)mb.getData(), (int)mb.getSize(), imported, bpm);
  if (r < 0) { flash(r == -2 ? "SMPTE-TIMED MIDI FILES AREN'T SUPPORTED" : r == -3 ? "NO NOTES IN THAT FILE" : "THAT ISN'T A MIDI FILE"); return; }
  proc.editPattern([&](Pattern& pt, juce::String& name) {
    imported.gate = pt.gate; imported.swing = 0;
    pt = imported;
    name = f.getFileNameWithoutExtension().substring(0, 24);
  });
  if (proc.sync == syncInternal) proc.tempo = juce::jlimit(40.f, 240.f, std::round(bpm));
  seqViewPage = 0;
  flash("IMPORTED " + juce::String(r) + " NOTES · " + juce::String(imported.length) + " STEPS · " + juce::String((int)proc.tempo) + " BPM");
}

void TaurusEditor::exportFile(const juce::File& f) {
  Pattern pt; juce::String name;
  { const juce::SpinLock::ScopedLockType l(proc.seqLock); pt = proc.patterns[proc.curPattern]; name = proc.patternNames[proc.curPattern]; }
  std::vector<unsigned char> buf(65536);
  const float bpm = proc.sync == syncHost && proc.hostBpm.load() > 1 ? proc.hostBpm.load() : proc.tempo;
  const int n = midiExport(pt, bpm, proc.midiCfg.outCh - 1, name.toRawUTF8(), buf.data(), (int)buf.size());
  if (n > 0 && f.replaceWithData(buf.data(), (size_t)n)) flash("SAVED " + f.getFileName().toUpperCase());
  else flash("EXPORT FAILED");
}

// ---------- the MIDI page ----------
static const char* kMidiRows[10] = { "MIDI IN CHANNEL", "PROGRAM CHANGE IN", "PITCH BEND RANGE", "VELOCITY", "MIDI OUT",
                                     "OUT CHANNEL", "MIDI THRU", "KNOBS SEND CC", "SEND CLOCK", "SEQUENCER SYNC" };

juce::String TaurusEditor::midiRowValue(int row) const {
  static const char* vel[] = { "OFF", "LIGHT", "MEDIUM", "STRONG", "FULL" };
  const auto& c = proc.midiCfg;
  auto onoff = [](bool b) { return juce::String(b ? "ON" : "OFF"); };
  switch (row) {
    case 0: return c.inCh ? juce::String(c.inCh) : juce::String("OMNI");
    case 1: return onoff(c.progIn);
    case 2: return juce::String::fromUTF8("\xc2\xb1 ") + juce::String(c.bend);
    case 3: return vel[juce::jlimit(0, 4, c.vel)];
    case 4: return onoff(c.out);
    case 5: return juce::String(c.outCh);
    case 6: return onoff(c.thru);
    case 7: return onoff(c.ccOut);
    case 8: return onoff(c.clockOut);
    default: return kSyncNames[juce::jlimit(0, 2, proc.sync)];
  }
}

void TaurusEditor::midiRowStep(int row, int d) {
  auto& c = proc.midiCfg;
  switch (row) {
    case 0: c.inCh = (c.inCh + d + 17) % 17; break;
    case 1: c.progIn = !c.progIn; break;
    case 2: c.bend = juce::jlimit(1, 12, c.bend + d); break;
    case 3: c.vel = juce::jlimit(0, 4, c.vel + d); break;
    case 4: c.out = !c.out; break;
    case 5: c.outCh = (c.outCh - 1 + d + 16) % 16 + 1; break;
    case 6: c.thru = !c.thru; break;
    case 7: c.ccOut = !c.ccOut; break;
    case 8: c.clockOut = !c.clockOut; break;
    default: setSync((proc.sync + (d > 0 ? 1 : 2)) % 3); break;
  }
  repaint();
}

void TaurusEditor::drawMidi(juce::Graphics& g) {
  g.setColour(juce::Colour(0xff0c0c0d)); g.fillRect(0.f, 0.f, W, H);
  for (int r = 0; r < 10; r++) {
    const float y = 20.f + r * 40.f;
    g.setColour(juce::Colour(0xffc8c8cc)); g.setFont(font(19.f));
    g.drawText(kMidiRows[r], juce::Rectangle<float>(36, y, 340, 34), juce::Justification::centredLeft);
    pbtn(g, { 380, y, 50, 34 }, "<", false, kAmber, 14); pbtn(g, { 612, y, 50, 34 }, ">", false, kAmber, 14);
    const auto v = midiRowValue(r);
    const juce::Rectangle<float> box(436, y, 170, 34);
    g.setColour(juce::Colour(0xff1a0d05)); g.fillRoundedRectangle(box, 4);
    g.setColour(juce::Colours::black); g.drawRoundedRectangle(box, 4, 1.5f);
    g.setColour(v == "OFF" ? juce::Colour(0xff7a5a3a) : kAmber); g.setFont(font(19.f)); g.drawText(v, box, juce::Justification::centred);
  }
  pbtn(g, { 36, 428, 150, 38 }, "ALL NOTES OFF", false, kAmber, 12);
  drawLed(g, { 222, 447 }, juce::jmin(1.f, midiGlow), juce::Colour(255, 60, 40));
  drawLed(g, { 290, 447 }, juce::jmin(1.f, midiOutGlow), juce::Colour(90, 255, 140));
  g.setColour(juce::Colour(0xff8a8a8e)); g.setFont(font(14.f));
  g.drawText("IN", juce::Rectangle<float>(234, 438, 40, 18), juce::Justification::centredLeft);
  g.drawText("OUT", juce::Rectangle<float>(302, 438, 50, 18), juce::Justification::centredLeft);
  g.drawText(proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone ? "DEVICES: OPTIONS > AUDIO/MIDI SETTINGS" : "MIDI IN AND OUT GO THROUGH YOUR DAW",
             juce::Rectangle<float>(350, 438, 340, 18), juce::Justification::centredLeft, true);
  const juce::Rectangle<float> box(700, 14, 780, 452);
  g.setColour(juce::Colour(0xff141416)); g.fillRoundedRectangle(box, 6);
  g.setColour(juce::Colour(0xff2c2c30)); g.drawRoundedRectangle(box, 6, 1.2f);
  g.setColour(kAmber); g.setFont(font(19.f)); g.drawText("CC MAP  ·  IN, AND OUT WITH KNOBS SEND CC", juce::Rectangle<float>(722, 26, 740, 26), juce::Justification::centredLeft);
  for (size_t i = 0; i < ccList.size(); i++) {
    const int c = (int)i / 14, r = (int)i % 14;
    const float x = 722.f + c * 255.f, y = 64.f + r * 27.5f;
    g.setColour(kAmber); g.setFont(font(14.f)); g.drawText(ccList[i].first, juce::Rectangle<float>(x, y, 36, 18), juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xffb8b8bc)); g.drawText(ccList[i].second, juce::Rectangle<float>(x + 38, y, 210, 18), juce::Justification::centredLeft, true);
  }
}
