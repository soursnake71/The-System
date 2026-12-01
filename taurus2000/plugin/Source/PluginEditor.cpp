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
  repaint();
}

// ---------- drawing (matches the Android app's canvas drawing) ----------
void TaurusEditor::paint(juce::Graphics& g) {
  const float s = getWidth() / W;
  g.addTransform(juce::AffineTransform::scale(s));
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
  for (auto [x, t] : { std::pair<float, const char*>{ 14.f, "<" }, { W - 74.f, ">" } }) {
    g.setColour(juce::Colour(0xff262628)); g.fillRoundedRectangle(x, H + 10, 60, barH - 20, 5);
    g.setColour(juce::Colour(0xff444444)); g.drawRoundedRectangle(x, H + 10, 60, barH - 20, 5, 1.f);
    g.setColour(juce::Colour(0xffdddddd)); g.setFont(f); g.drawText(t, juce::Rectangle<float>(x, H + 10, 60, barH - 20), juce::Justification::centred);
  }
  const juce::Rectangle<float> lcd(88, H + 9, W - 176, barH - 18);
  g.setColour(juce::Colour(0xff1a0d05)); g.fillRoundedRectangle(lcd, 4);
  g.setColour(juce::Colours::black); g.drawRoundedRectangle(lcd, 4, 1.5f);
  const int prog = proc.getCurrentProgram();
  g.setColour(juce::Colour(0xffffb347)); g.setFont(f);
  const auto name = juce::String(prog + 1).paddedLeft('0', 3) + "  " + juce::String(kPresets[prog].name).toUpperCase();
  g.drawText(name, lcd.reduced(18, 0), juce::Justification::centredLeft);
  g.setColour(juce::Colour(0xffa86a2a)); g.setFont(f.withHeight(15.f));
  g.drawText(kPresets[prog].category, lcd.reduced(18, 0), juce::Justification::centredRight);
}

// ---------- mouse ----------
TaurusEditor::Hit TaurusEditor::hitTest(juce::Point<float> p) const {
  if (p.y > H) {
    if (p.x < 80) return { Hit::Prev };
    if (p.x > W - 80) return { Hit::Next };
    return { Hit::Lcd };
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
  repaint();
}

void TaurusEditor::mouseUp(const juce::MouseEvent&) {
  if (drag.kind == Hit::Slider) proc.param(sliders[(size_t)drag.index].param)->endChangeGesture();
  if (drag.kind == Hit::Knob) proc.param(knobs[(size_t)drag.index].param)->endChangeGesture();
  drag = {};
}

// double-click a knob or slider: back to the preset's value
void TaurusEditor::mouseDoubleClick(const juce::MouseEvent& e) {
  const auto h = hitTest(toPanel(e.position));
  int id = -1;
  if (h.kind == Hit::Knob) id = knobs[(size_t)h.index].param;
  if (h.kind == Hit::Slider) id = sliders[(size_t)h.index].param;
  if (id >= 0) { auto* prm = proc.param(id); prm->beginChangeGesture(); prm->setValueNotifyingHost(proc.presetValue(id)); prm->endChangeGesture(); repaint(); }
}

void TaurusEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
  const auto h = hitTest(toPanel(e.position));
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
