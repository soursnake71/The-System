#include "ProOneEditor.h"
#include "BinaryData.h"

namespace proone {

// control positions on the photo (faceplate.jpg, 1600 x 1000), the same table as proone/app.js
struct KnobPos { int p; float x, y; bool white; };
struct SwPos { int p; float x, y; };
static const KnobPos KNOBS[] = {{pid::feAmt, 155, 128, 0}, {pid::obAmt, 155, 262, 0}, {pid::lfoAmt, 155, 393, 0}, {pid::aFreq, 373, 130, 0}, {pid::aOct, 463, 132, 0}, {pid::aPW, 643, 128, 0},
  {pid::mixA, 787, 130, 0}, {pid::mixB, 873, 130, 0}, {pid::mixN, 963, 130, 0}, {pid::cut, 1070, 129, 1}, {pid::res, 1159, 128, 0}, {pid::fenv, 1245, 128, 0}, {pid::fkbd, 1331, 128, 0},
  {pid::fA, 1070, 262, 0}, {pid::fD, 1158, 262, 0}, {pid::fS, 1245, 262, 0}, {pid::fR, 1331, 262, 0}, {pid::tune, 1438, 262, 0}, {pid::vol, 1438, 393, 1},
  {pid::bFreq, 373, 262, 0}, {pid::bOct, 466, 262, 0}, {pid::bPW, 685, 262, 0}, {pid::glide, 897, 262, 0}, {pid::lfoRate, 377, 392, 0},
  {pid::aA, 1070, 393, 0}, {pid::aD, 1155, 393, 0}, {pid::aS, 1243, 393, 0}, {pid::aR, 1330, 393, 0}};
static const SwPos SWS[] = {{pid::feWh, 229, 128}, {pid::obWh, 229, 262}, {pid::lfoWh, 229, 393}, {pid::toAF, 287, 110}, {pid::toAPW, 287, 185}, {pid::toBF, 287, 260}, {pid::toBPW, 287, 333}, {pid::toFil, 287, 408},
  {pid::aSaw, 532, 131}, {pid::aPul, 577, 131}, {pid::sync, 708, 131}, {pid::bSaw, 531, 262}, {pid::bTri, 575, 262}, {pid::bPul, 622, 262}, {pid::bLo, 752, 262}, {pid::bKbd, 797, 262},
  {pid::glAuto, 962, 262}, {pid::lfoSaw, 447, 392}, {pid::lfoTri, 490, 392}, {pid::lfoSq, 533, 392}, {pid::seq, 612, 392}, {pid::seqRec, 675, 392}, {pid::arp, 758, 392},
  {pid::retrig, 847, 392}, {pid::repeat, 905, 392}, {pid::drone, 962, 392}};
static constexpr float KX0 = 313, KW = (1483.0f - 313) / 22, KTOP = 615;
static const int BLK[12] = {0, -6, 0, 6, 0, 0, -8, 0, 0, 0, 8, 0};
static bool isBlack(int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
static juce::Rectangle<float> keyRect(int k) {
    int w = 0; for (int j = 0; j < k; ++j) if (!isBlack(j % 12)) w++;
    const int pc = k % 12;
    if (isBlack(pc)) return {KX0 + w * KW - 15 + BLK[pc], KTOP, 30, 190};
    return {KX0 + w * KW, KTOP, KW, 300};
}
static float knobAngle(int i, double v) {
    const auto& d = PDEFS[i];
    if (d.steps == 4) return juce::degreesToRadians(-60.0f + (float) v * 40);
    return juce::degreesToRadians(-135.0f + 270.0f * (float) ((v - d.min) / (d.max - d.min)));
}
static const juce::Colour kRed(0xffe2382b), kSel(0xfff2c14e), kPanel(0xff1d1d1e);

/* ================= Face ================= */
Face::Face(ProOneProcessor& p) : proc(p) {
    photo = juce::ImageCache::getFromMemory(BinaryData::faceplate_jpg, BinaryData::faceplate_jpgSize);
    setOpaque(true);
}
bool Face::changed() {
    bool c = false;
    for (int i = 0; i < NP; ++i) { const double v = proc.get(i); if (v != lastVals[i]) { lastVals[i] = v; c = true; } }
    if (proc.gateLed.load() != lastLed) { lastLed = !lastLed; c = true; }
    for (int n = 0; n < 128; ++n) if (proc.keyLit[(size_t) n].load() != lastLit[(size_t) n]) { lastLit[(size_t) n] = !lastLit[(size_t) n]; c = true; }
    if (octave != lastOct) { lastOct = octave; c = true; }
    return c;
}
void Face::paint(juce::Graphics& g) {
    g.drawImage(photo, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    for (auto& k : KNOBS) {
        const float r = 20; juce::Rectangle<float> b(k.x - r, k.y - r, 2 * r, 2 * r);
        g.setColour(juce::Colour(0xff111111)); g.fillEllipse(b.expanded(3));
        if (k.white) g.setGradientFill(juce::ColourGradient(juce::Colours::white, k.x - 6, k.y - 8, juce::Colour(0xffa9a9a9), k.x + 12, k.y + 18, true));
        else g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3a3a), k.x - 6, k.y - 8, juce::Colour(0xff0b0b0b), k.x + 14, k.y + 18, true));
        g.fillEllipse(b);
        g.setColour(juce::Colour(0xff8d8d8d)); g.drawEllipse(b, 1.5f);
        const float a = knobAngle(k.p, proc.get(k.p));
        juce::Path ptr; ptr.addRoundedRectangle(-1.5f, -r + 3, 3.0f, 15.0f, 1.5f);
        g.setColour(k.white ? juce::Colour(0xff333333) : juce::Colour(0xfff4f4f4));
        g.fillPath(ptr, juce::AffineTransform::rotation(a).translated(k.x, k.y));
    }
    for (auto& s : SWS) {
        const int steps = PDEFS[s.p].steps; const float h = steps == 3 ? 42.0f : 34.0f;
        juce::Rectangle<float> b(s.x - 10, s.y - h / 2, 20, h);
        g.setColour(juce::Colour(0xff0c0c0c)); g.fillRoundedRectangle(b, 2); g.setColour(juce::Colour(0xff555555)); g.drawRoundedRectangle(b, 2, 1.5f);
        const int v = (int) proc.get(s.p);
        static const float T3[3] = {3, 14, 25}, T2[2] = {3, 17};
        const float top = steps == 3 ? T3[juce::jlimit(0, 2, v)] : T2[juce::jlimit(0, 1, v)];
        juce::Rectangle<float> lev(b.getX() + 3, b.getY() + top, 14, 14);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff5b5b5b), lev.getX(), lev.getY(), juce::Colour(0xff2c2c2c), lev.getX(), lev.getBottom(), false));
        g.fillRoundedRectangle(lev, 1);
    }
    // gate LED
    { juce::Rectangle<float> b(993 - 5.5f, 392 - 5.5f, 11, 11);
      if (proc.gateLed.load()) { g.setColour(juce::Colour(0x66ff3a2a)); g.fillEllipse(b.expanded(5)); g.setColour(juce::Colour(0xffff3324)); }
      else g.setColour(juce::Colour(0xff4a0c08));
      g.fillEllipse(b); }
    // keys held (from the screen, MIDI or the sequencer's input)
    const int base = 48 + octave * 12;
    for (int k = 0; k <= 36; ++k) if (base + k < 128 && proc.keyLit[(size_t) (base + k)].load()) {
        auto r = keyRect(k);
        g.setColour(isBlack(k % 12) ? juce::Colour(0x88ff5240) : juce::Colour(0x44ff5240)); g.fillRect(r);
        if (!isBlack(k % 12)) { g.setColour(juce::Colour(0xaaff5240)); g.fillRect(r.removeFromBottom(6)); }
    }
    // wheels
    auto wheel = [&](float x, float frac) { g.setColour(juce::Colour(0xffffe9a8)); g.fillRoundedRectangle(x - 2, 662 + (1 - frac) * 150 - 3, 42, 6, 3); };
    wheel(163, (bendShown + 1) / 2); wheel(244, modShown);
    // octave
    g.setColour(juce::Colour(0xff151515)); g.fillRoundedRectangle(120, 840, 46, 40, 6); g.fillRoundedRectangle(250, 840, 46, 40, 6);
    g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("-", juce::Rectangle<int>(120, 840, 46, 40), juce::Justification::centred); g.drawText("+", juce::Rectangle<int>(250, 840, 46, 40), juce::Justification::centred);
    g.setFont(juce::FontOptions(18.0f)); g.drawText("OCT " + juce::String(octave > 0 ? "+" : "") + juce::String(octave), juce::Rectangle<int>(166, 840, 84, 40), juce::Justification::centred);
    if (tip.isNotEmpty()) {
        g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), tip) + 18;
        juce::Rectangle<float> b(tipAt.x - w / 2.0f, tipAt.y - 66, (float) w, 30);
        g.setColour(juce::Colour(0xdd000000)); g.fillRoundedRectangle(b, 5); g.setColour(juce::Colours::white); g.drawText(tip, b, juce::Justification::centred);
    }
}
int Face::keyAt(juce::Point<float> p) const {
    for (int k = 0; k <= 36; ++k) if (isBlack(k % 12) && keyRect(k).contains(p)) return k;
    for (int k = 0; k <= 36; ++k) if (!isBlack(k % 12) && keyRect(k).contains(p)) return k;
    return -1;
}
void Face::keyOn(int k) {
    const int n = 48 + octave * 12 + k; curKey = k;
    if (auto* ed = findParentComponentOfClass<ProOneEditor>()) if (ed->selectedStep() >= 0) ed->stepKey(n);
    proc.uiNote(n, 100);
}
void Face::keyOff() { if (curKey >= 0) proc.uiNote(48 + octave * 12 + curKey, 0); curKey = -1; }
void Face::mouseDown(const juce::MouseEvent& e) {
    const auto p = e.position;
    for (auto& k : KNOBS) if (p.getDistanceFrom({k.x, k.y}) < 26) {
        if (onLearnPick) onLearnPick(k.p);
        dragKnob = k.p; v0 = proc.get(k.p); y0 = p.y; proc.beginGesture(k.p);
        tip = juce::String(PDEFS[k.p].name) + "  " + fmtVal(k.p, v0); tipAt = {k.x, k.y}; repaint(); return;
    }
    for (auto& s : SWS) {
        const int steps = PDEFS[s.p].steps; const float h = steps == 3 ? 42.0f : 34.0f;
        if (juce::Rectangle<float>(s.x - 14, s.y - h / 2 - 4, 28, h + 8).contains(p)) {
            if (onLearnPick) onLearnPick(s.p);
            const float f = (p.y - (s.y - h / 2)) / h; const int cur = (int) proc.get(s.p);
            int v = steps == 3 ? (f < .36f ? 0 : f > .64f ? 2 : 1) : (f < .5f ? 0 : 1);
            if (steps == 2 && v == cur) v = 1 - v;
            proc.beginGesture(s.p); proc.setParam(s.p, v); proc.endGesture(s.p);
            if (s.p == pid::seq || s.p == pid::seqRec || s.p == pid::arp) proc.panic();
            tip = juce::String(PDEFS[s.p].name) + ": " + fmtVal(s.p, v); tipAt = {s.x, s.y}; repaint(); return;
        }
    }
    if (juce::Rectangle<float>(160, 660, 46, 155).contains(p)) { dragWheel = 0; mouseDrag(e); return; }
    if (juce::Rectangle<float>(241, 660, 46, 155).contains(p)) { dragWheel = 1; mouseDrag(e); return; }
    if (juce::Rectangle<float>(120, 840, 46, 40).contains(p)) { octave = std::max(-3, octave - 1); repaint(); return; }
    if (juce::Rectangle<float>(250, 840, 46, 40).contains(p)) { octave = std::min(3, octave + 1); repaint(); return; }
    const int k = keyAt(p); if (k >= 0) keyOn(k);
}
void Face::mouseDrag(const juce::MouseEvent& e) {
    const auto p = e.position;
    if (dragKnob >= 0) {
        const auto& d = PDEFS[dragKnob]; const double range = d.max - d.min;
        double v = v0 + (y0 - p.y) / (d.steps ? 40.0 : 220.0) * range * (e.mods.isShiftDown() ? .2 : 1);
        if (d.steps) v = std::round(v);
        proc.setParam(dragKnob, v); tip = juce::String(d.name) + "  " + fmtVal(dragKnob, juce::jlimit(d.min, d.max, v)); repaint(); return;
    }
    if (dragWheel >= 0) {
        const float f = juce::jlimit(0.0f, 1.0f, 1 - (p.y - 662) / 150);
        if (dragWheel == 0) { bendShown = f * 2 - 1; proc.uiBend(bendShown); } else { modShown = f; proc.uiWheel(f); }
        repaint(); return;
    }
    if (curKey >= 0) { const int k = keyAt(p); if (k >= 0 && k != curKey) { keyOff(); keyOn(k); } }
}
void Face::mouseUp(const juce::MouseEvent&) {
    if (dragKnob >= 0) proc.endGesture(dragKnob);
    dragKnob = -1; tip = {};
    if (dragWheel == 0) { bendShown = 0; proc.uiBend(0); }
    dragWheel = -1; keyOff(); repaint();
}
void Face::mouseDoubleClick(const juce::MouseEvent& e) {
    for (auto& k : KNOBS) if (e.position.getDistanceFrom({k.x, k.y}) < 26) { proc.beginGesture(k.p); proc.setParam(k.p, PDEFS[k.p].def); proc.endGesture(k.p); repaint(); return; }
}
void Face::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    for (auto& k : KNOBS) if (e.position.getDistanceFrom({k.x, k.y}) < 26) {
        const auto& d = PDEFS[k.p]; const double step = d.steps ? (w.deltaY > 0 ? 1 : -1) : w.deltaY * (d.max - d.min) * .3;
        proc.beginGesture(k.p); proc.setParam(k.p, proc.get(k.p) + step); proc.endGesture(k.p); repaint(); return;
    }
}

/* ================= step grid ================= */
void StepGrid::paint(juce::Graphics& g) {
    const auto s = proc.seq(slot); const int cols = 16; const float w = getWidth() / (float) cols, h = 44;
    static const char* N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (s.empty()) { g.setColour(juce::Colours::grey); g.setFont(14.0f); g.drawText("Empty: Record mode + play the keys, type below, or import a MIDI file.", getLocalBounds(), juce::Justification::centredLeft); return; }
    for (int j = 0; j < (int) s.size(); ++j) {
        juce::Rectangle<float> r((j % cols) * w + 1, (j / cols) * (h + 3), w - 3, h);
        g.setColour(j == playing ? juce::Colour(0xff6e231b) : juce::Colour(0xff29292d)); g.fillRoundedRectangle(r, 4);
        if (j == sel) { g.setColour(kSel); g.drawRoundedRectangle(r, 4, 2); }
        if (s[(size_t) j].tie) { g.setColour(kSel); g.fillRect(r.removeFromRight(4)); }
        g.setColour(s[(size_t) j].n < 0 ? juce::Colours::grey : juce::Colours::white); g.setFont(juce::FontOptions(13.0f));
        const juce::String nm = s[(size_t) j].n < 0 ? juce::String("-") : juce::String(N[s[(size_t) j].n % 12]) + juce::String(s[(size_t) j].n / 12 - 1);
        g.drawText(juce::String(j + 1), r.withHeight(h / 2), juce::Justification::centred);
        g.drawText(nm + (s[(size_t) j].acc ? "!" : ""), r.withTrimmedTop(h / 2), juce::Justification::centred);
    }
}
void StepGrid::mouseDown(const juce::MouseEvent& e) {
    const auto s = proc.seq(slot); const float w = getWidth() / 16.0f;
    const int j = (int) (e.position.y / 47) * 16 + (int) (e.position.x / w);
    sel = (j >= 0 && j < (int) s.size() && j != sel) ? j : -1; repaint(); if (onSelect) onSelect();
}

/* ================= editor ================= */
int ProOneEditor::ListModel::getNumRows() { return (int) ed->shown.size(); }
void ProOneEditor::ListModel::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= (int) ed->shown.size()) return;
    const int i = ed->shown[(size_t) row];
    g.fillAll(selected ? juce::Colour(0xff5a1d17) : (row & 1 ? juce::Colour(0xff222225) : juce::Colour(0xff1b1b1e)));
    g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f));
    g.drawText(juce::String(i + 1).paddedLeft('0', 3) + "  " + juce::String(juce::CharPointer_UTF8(PRESETS[i].name)), 8, 0, w - 120, h, juce::Justification::centredLeft);
    g.setColour(juce::Colours::grey); g.drawText(juce::CharPointer_UTF8(PRESETS[i].cat), w - 116, 0, 110, h, juce::Justification::centredRight);
}
void ProOneEditor::ListModel::selectedRowsChanged(int row) {
    if (row >= 0 && row < (int) ed->shown.size()) ed->proc.setCurrentProgram(ed->shown[(size_t) row]);
}

void ProOneEditor::bindSlider(juce::Slider& s, int i, const juce::String& label, juce::Component& parent, juce::Rectangle<int> r, bool rotary) {
    const auto& d = PDEFS[i];
    s.setSliderStyle(rotary ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearVertical);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
    s.setRange(d.min, d.max, d.steps ? 1.0 : 0.0);
    s.textFromValueFunction = [i](double v) { return fmtVal(i, v); };
    s.setDoubleClickReturnValue(true, d.def);
    s.onDragStart = [this, i] { proc.beginGesture(i); };
    s.onDragEnd = [this, i] { proc.endGesture(i); };
    s.onValueChange = [this, i, &s] { if (std::abs(s.getValue() - proc.get(i)) > 1e-6) proc.setParam(i, s.getValue()); };
    s.setValue(proc.get(i), juce::dontSendNotification);
    parent.addAndMakeVisible(s); s.setBounds(r.withTrimmedTop(18));
    auto* l = labels.add(new juce::Label({}, label)); l->setJustificationType(juce::Justification::centred); l->setFont(juce::FontOptions(14.0f));
    parent.addAndMakeVisible(l); l->setBounds(r.withHeight(18));
    bound.push_back({&s, i, 0});
}
void ProOneEditor::bindCombo(juce::ComboBox& c, int i, juce::Component& parent, juce::Rectangle<int> r) {
    const auto& d = PDEFS[i];
    if (d.choices[0]) { auto ch = juce::StringArray::fromTokens(juce::CharPointer_UTF8(d.choices), "|", ""); for (int k = 0; k < ch.size(); ++k) c.addItem(ch[k], k + 1); }
    else for (int k = (int) d.min; k <= (int) d.max; ++k) c.addItem(fmtVal(i, k), k - (int) d.min + 1);
    c.onChange = [this, i, &c] { const double v = PDEFS[i].min + c.getSelectedId() - 1; if (v != proc.get(i)) { proc.beginGesture(i); proc.setParam(i, v); proc.endGesture(i); } };
    parent.addAndMakeVisible(c); c.setBounds(r);
    bound.push_back({&c, i, 0});
}
void ProOneEditor::bindToggle(juce::ToggleButton& b, int i, int onValue, const juce::String& text, juce::Component& parent, juce::Rectangle<int> r) {
    b.setButtonText(text);
    b.onClick = [this, i, onValue, &b] { proc.beginGesture(i); proc.setParam(i, b.getToggleState() ? onValue : 1 - onValue); proc.endGesture(i); };
    parent.addAndMakeVisible(b); b.setBounds(r);
    bound.push_back({&b, i, onValue});
}

ProOneEditor::ProOneEditor(ProOneProcessor& p) : AudioProcessorEditor(p), proc(p), face(p), grid(p) {
    lnf.setColourScheme(juce::LookAndFeel_V4::getMidnightColourScheme());
    lnf.setColour(juce::Slider::rotarySliderFillColourId, kRed); lnf.setColour(juce::Slider::thumbColourId, juce::Colour(0xffdddddd));
    lnf.setColour(juce::TextButton::buttonOnColourId, kRed); lnf.setColour(juce::ResizableWindow::backgroundColourId, kPanel);
    setLookAndFeel(&lnf);
    addAndMakeVisible(content);
    content.addAndMakeVisible(face); face.setBounds(0, 0, 1600, 1000);
    // top strip under the faceplate
    const int Y = 1004;
    for (auto* b : {&prevB, &nextB, &playB, &panicB}) content.addAndMakeVisible(b);
    prevB.setBounds(10, Y, 40, 34); nameLabel.setBounds(56, Y, 520, 34); nextB.setBounds(582, Y, 40, 34); playB.setBounds(632, Y, 90, 34); panicB.setBounds(730, Y, 80, 34);
    content.addAndMakeVisible(nameLabel); nameLabel.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 20.0f, juce::Font::bold)); nameLabel.setColour(juce::Label::textColourId, juce::Colour(0xffff6b55));
    nameLabel.setColour(juce::Label::backgroundColourId, juce::Colour(0xff0b0b0c));
    content.addAndMakeVisible(bpmLabel); bpmLabel.setBounds(820, Y, 200, 34);
    prevB.onClick = [this] { proc.setCurrentProgram((proc.getCurrentProgram() - 1 + kPresets) % kPresets); };
    nextB.onClick = [this] { proc.setCurrentProgram((proc.getCurrentProgram() + 1) % kPresets); };
    playB.setClickingTogglesState(true); playB.onClick = [this] { proc.running = playB.getToggleState(); playB.setButtonText(playB.getToggleState() ? "Stop" : "Play"); if (!playB.getToggleState()) proc.panic(); };
    panicB.onClick = [this] { proc.panic(); };
    const char* tabNames[4] = {"Presets", "Sequencer", "FX & Mixer", "MIDI & Settings"};
    for (int t = 0; t < 4; ++t) {
        tabs[(size_t) t].setButtonText(tabNames[t]); tabs[(size_t) t].setClickingTogglesState(true); tabs[(size_t) t].setRadioGroupId(77);
        tabs[(size_t) t].onClick = [this, t] { showTab(t); };
        content.addAndMakeVisible(tabs[(size_t) t]); tabs[(size_t) t].setBounds(1030 + t * 142, Y, 138, 34);
        content.addChildComponent(panes[t]); panes[t].setBounds(0, 1046, 1600, 354);
    }
    // ---- presets
    auto& P0 = panes[0];
    P0.addAndMakeVisible(catBox); catBox.setBounds(10, 6, 200, 30);
    { auto& c = categories(); for (int k = 0; k < c.size(); ++k) catBox.addItem(c[k], k + 1); catBox.setSelectedId(1, juce::dontSendNotification); catBox.onChange = [this] { refreshPresetList(); }; }
    P0.addAndMakeVisible(search); search.setBounds(220, 6, 300, 30); search.setTextToShowWhenEmpty("Search", juce::Colours::grey); search.onTextChange = [this] { refreshPresetList(); };
    for (auto* b : {&saveUserB, &loadUserB, &initB, &randB}) P0.addAndMakeVisible(b);
    saveUserB.setBounds(530, 6, 140, 30); loadUserB.setBounds(676, 6, 140, 30); initB.setBounds(822, 6, 70, 30); randB.setBounds(898, 6, 90, 30);
    model.ed = this; list.setModel(&model); list.setRowHeight(26); P0.addAndMakeVisible(list); list.setBounds(10, 42, 1580, kRows * 26);
    list.getViewport()->setScrollBarsShown(false, false, false, false);   // no scrolling: the list pages
    for (auto* b : {&pgPrev, &pgNext}) P0.addAndMakeVisible(b);
    P0.addAndMakeVisible(pgInfo); pgInfo.setJustificationType(juce::Justification::centred);
    pgPrev.setBounds(1400, 6, 40, 30); pgInfo.setBounds(1444, 6, 100, 30); pgNext.setBounds(1548, 6, 40, 30);
    pgPrev.onClick = [this] { page--; showPage(); }; pgNext.onClick = [this] { page++; showPage(); };
    list.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff151517));
    initB.onClick = [this] { for (int k = 0; k < NP; ++k) proc.setParam(k, PDEFS[k].def); };
    randB.onClick = [this] {
        auto& r = juce::Random::getSystemRandom(); const auto& a = PRESETS[r.nextInt(kPresets)].v; const auto& b = PRESETS[r.nextInt(kPresets)].v;
        for (int k = 0; k < pid::bendRng; ++k) { if (k == pid::seq || k == pid::seqRec || k == pid::arp) continue; double v = r.nextBool() ? a[k] : b[k];
            if (!PDEFS[k].steps && r.nextFloat() < .3f) v = juce::jlimit(0.0, 1.0, v + (r.nextDouble() - .5) * .3); proc.setParam(k, v); }
        proc.setParam(pid::vol, .7);
    };
    saveUserB.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser>("Save preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(proc.presetName().fromFirstOccurrenceOf(" ", false, false) + ".proone.json"), "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& c) {
            auto f = c.getResult(); if (f == juce::File()) return;
            auto v = proc.userPreset(); if (auto* o = v.getDynamicObject()) o->setProperty("name", f.getFileNameWithoutExtension().upToFirstOccurrenceOf(".", false, false));
            f.replaceWithText(juce::JSON::toString(juce::var(v))); });
    };
    loadUserB.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser>("Load preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& c) {
            auto f = c.getResult(); if (!f.existsAsFile()) return;
            auto v = juce::JSON::parse(f.loadFileAsString());
            if (auto* arr = v["presets"].getArray()) { if (arr->size()) v = (*arr)[0]; }   // a bank exported from the app: its first preset
            if (v["v"].isArray()) proc.loadUser(v["name"].toString(), v); });
    };
    refreshPresetList();
    // ---- sequencer
    auto& P1 = panes[1];
    int x = 10;
    for (auto* b : {&s1B, &s2B, &playModeB, &recModeB, &restB, &tieB, &accB, &delB, &insB, &clearB}) { P1.addAndMakeVisible(b); const int w = b->getButtonText().length() * 9 + 26; b->setBounds(x, 6, w, 30); x += w + 6; }
    s1B.onClick = [this] { proc.setParam(pid::seq, 0); grid.slot = 0; grid.sel = -1; proc.panic(); lastSeqVer = -1; };
    s2B.onClick = [this] { proc.setParam(pid::seq, 2); grid.slot = 1; grid.sel = -1; proc.panic(); lastSeqVer = -1; };
    playModeB.onClick = [this] { if (proc.get(pid::seq) == 1) proc.setParam(pid::seq, grid.slot ? 2 : 0); proc.setParam(pid::seqRec, 1); proc.panic(); };
    recModeB.onClick = [this] { if (proc.get(pid::seq) == 1) proc.setParam(pid::seq, grid.slot ? 2 : 0); proc.setParam(pid::seqRec, 0); proc.panic(); };
    restB.onClick = [this] { editSeq([this](std::vector<Step>& s) { if (grid.sel >= 0 && grid.sel < (int) s.size()) s[(size_t) grid.sel] = Step(); else if (s.size() < MAXSTEPS) s.push_back(Step()); }); };
    tieB.onClick = [this] { editSeq([this](std::vector<Step>& s) { const int j = grid.sel >= 0 ? grid.sel : (int) s.size() - 1; if (j >= 0 && j < (int) s.size()) s[(size_t) j].tie = !s[(size_t) j].tie; }); };
    accB.onClick = [this] { editSeq([this](std::vector<Step>& s) { const int j = grid.sel >= 0 ? grid.sel : (int) s.size() - 1; if (j >= 0 && j < (int) s.size()) s[(size_t) j].acc = !s[(size_t) j].acc; }); };
    delB.onClick = [this] { editSeq([this](std::vector<Step>& s) { if (grid.sel >= 0 && grid.sel < (int) s.size()) { s.erase(s.begin() + grid.sel); grid.sel = std::min(grid.sel, (int) s.size() - 1); } else if (!s.empty()) s.pop_back(); }); };
    insB.onClick = [this] { editSeq([this](std::vector<Step>& s) { if (s.size() < MAXSTEPS) s.insert(s.begin() + (grid.sel >= 0 ? grid.sel : (int) s.size()), Step()); }); };
    clearB.onClick = [this] { editSeq([this](std::vector<Step>& s) { s.clear(); grid.sel = -1; }); };
    P1.addAndMakeVisible(grid); grid.setBounds(10, 42, 1120, 190);
    grid.onSelect = [] {};
    P1.addAndMakeVisible(seqText); seqText.setBounds(10, 238, 1000, 30); seqText.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::plain));
    P1.addAndMakeVisible(applyB); applyB.setBounds(1016, 238, 114, 30);
    applyB.onClick = [this] { proc.setSeq(grid.slot, parseSeq(seqText.getText().toStdString())); };
    for (auto* b : {&impB, &expB, &dragB}) P1.addAndMakeVisible(b);
    impB.setBounds(10, 276, 130, 30); P1.addAndMakeVisible(trackBox); trackBox.setBounds(146, 276, 330, 30); expB.setBounds(482, 276, 130, 30); dragB.setBounds(618, 276, 130, 30);
    impB.onClick = [this] { importMidi(); };
    expB.onClick = [this] { exportMidi(false); };
    dragB.onClick = [this] { exportMidi(true); };
    trackBox.onChange = [this] { loadMidiTrack(); };
    P1.addAndMakeVisible(seqHint); seqHint.setBounds(10, 312, 1120, 36); seqHint.setFont(juce::FontOptions(13.0f)); seqHint.setColour(juce::Label::textColourId, juce::Colours::grey);
    seqHint.setText("Record mode + keys records steps. Play mode runs with the host's transport, with Play, while you hold a key (transposed), or with Drone on. Text: C2 note, . rest, ! accent, ~ tie.", juce::dontSendNotification);
    { int yy = 42; auto lab = [&](const juce::String& t) { auto* l = labels.add(new juce::Label({}, t)); P1.addAndMakeVisible(l); l->setBounds(1150, yy, 120, 28); };
      lab("Clock"); bindCombo(*combos.add(new juce::ComboBox()), pid::clock, P1, {1270, yy, 140, 28}); yy += 34;
      lab("Division"); bindCombo(*combos.add(new juce::ComboBox()), pid::clkDiv, P1, {1270, yy, 140, 28}); yy += 34;
      lab("Arp octaves"); bindCombo(*combos.add(new juce::ComboBox()), pid::arpOct, P1, {1270, yy, 140, 28}); yy += 34;
      bindToggle(*toggles.add(new juce::ToggleButton()), pid::latch, 1, "Latch", P1, {1150, yy, 120, 28}); yy += 34;
      bindSlider(*sliders.add(new juce::Slider()), pid::swing, "Swing", P1, {1420, 42, 80, 110});
      bindSlider(*sliders.add(new juce::Slider()), pid::gateLen, "Gate", P1, {1505, 42, 80, 110});
      bindSlider(*sliders.add(new juce::Slider()), pid::bpm, "Tempo (no host)", P1, {1420, 170, 165, 110}); }
    // ---- FX & mixer
    auto& P2 = panes[2];
    { auto* l = labels.add(new juce::Label({}, "REV7  DIGITAL REVERBERATOR")); P2.addAndMakeVisible(l); l->setBounds(10, 4, 330, 26); l->setFont(juce::FontOptions(17.0f, juce::Font::bold));
      bindCombo(*combos.add(new juce::ComboBox()), pid::revProg, P2, {350, 4, 180, 26});
      const int ids[] = {pid::revTime, pid::revHigh, pid::revPre, pid::revER, pid::revDiff, pid::revLPF}; const char* nm[] = {"Rev Time", "High Ratio", "Delay", "ER / Rev", "Diffusion", "LPF"};
      for (int k = 0; k < 6; ++k) bindSlider(*sliders.add(new juce::Slider()), ids[k], nm[k], P2, {10 + k * 88, 36, 84, 120});
      auto* l2 = labels.add(new juce::Label({}, "TC 2290  DYNAMIC DIGITAL DELAY")); P2.addAndMakeVisible(l2); l2->setBounds(10, 172, 330, 26); l2->setFont(juce::FontOptions(17.0f, juce::Font::bold));
      l2->setColour(juce::Label::textColourId, juce::Colour(0xfff3d25a));
      bindToggle(*toggles.add(new juce::ToggleButton()), pid::dlySync, 1, "Tempo", P2, {350, 172, 90, 26});
      bindCombo(*combos.add(new juce::ComboBox()), pid::dlyDiv, P2, {444, 172, 100, 26});
      bindToggle(*toggles.add(new juce::ToggleButton()), pid::dlyPing, 0, "Ping-pong", P2, {550, 172, 120, 26});
      const int d2[] = {pid::dlyTime, pid::dlyFb, pid::dlyMod, pid::dlyRate, pid::dlyHi, pid::dlyLo, pid::dlyDuck}; const char* n2[] = {"Time (free)", "Feedback", "Mod Depth", "Mod Rate", "High Cut", "Low Cut", "Dynamic"};
      for (int k = 0; k < 7; ++k) bindSlider(*sliders.add(new juce::Slider()), d2[k], n2[k], P2, {10 + k * 88, 204, 84, 120});
      // mixer
      auto* l3 = labels.add(new juce::Label({}, "FX MIXER")); P2.addAndMakeVisible(l3); l3->setBounds(720, 4, 200, 26); l3->setFont(juce::FontOptions(17.0f, juce::Font::bold));
      const int mk[] = {pid::synPan, pid::synRev, pid::synDly, pid::dlyRev}; const char* mn[] = {"Synth Pan", "Synth > Rev", "Synth > Delay", "Delay > Rev"};
      for (int k = 0; k < 4; ++k) bindSlider(*sliders.add(new juce::Slider()), mk[k], mn[k], P2, {720 + k * 92, 36, 88, 110});
      const int fd[] = {pid::synLvl, pid::dlyRet, pid::revRet, pid::master}; const char* fn[] = {"Synth", "2290 Return", "REV7 Return", "Master"};
      for (int k = 0; k < 4; ++k) bindSlider(*sliders.add(new juce::Slider()), fd[k], fn[k], P2, {720 + k * 120, 150, 90, 196}, false);
      bindToggle(*toggles.add(new juce::ToggleButton()), pid::synMute, 1, "Mute", P2, {1210, 160, 90, 26});
      bindToggle(*toggles.add(new juce::ToggleButton()), pid::dlyMute, 1, "Mute 2290", P2, {1210, 192, 120, 26});
      bindToggle(*toggles.add(new juce::ToggleButton()), pid::revMute, 1, "Mute REV7", P2, {1210, 224, 120, 26});
      const int mi[] = {0, 2, 1, 3}; for (int k = 0; k < 4; ++k) { auto* m = meterBars.add(new MeterBar()); m->get = [this, k, mi] { return meterShown[(size_t) mi[k]]; }; P2.addAndMakeVisible(m); m->setBounds(806 + k * 120, 172, 10, 170); } }
    // ---- MIDI & settings
    auto& P3 = panes[3];
    { const int e1[] = {pid::bendRng, pid::velAmp, pid::velFil, pid::drift, pid::accAmt}; const char* n1[] = {"Bend Range", "Vel > Amp", "Vel > Filter", "Analog Drift", "Accent"};
      for (int k = 0; k < 5; ++k) bindSlider(*sliders.add(new juce::Slider()), e1[k], n1[k], P3, {10 + k * 96, 6, 92, 120});
      auto* l = labels.add(new juce::Label({}, "Key priority")); P3.addAndMakeVisible(l); l->setBounds(500, 30, 110, 28);
      bindCombo(*combos.add(new juce::ComboBox()), pid::prio, P3, {610, 30, 120, 28});
      P3.addAndMakeVisible(learnB); learnB.setBounds(10, 140, 130, 32); P3.addAndMakeVisible(resetCCB); resetCCB.setBounds(146, 140, 140, 32);
      P3.addAndMakeVisible(learnHint); learnHint.setBounds(296, 140, 700, 32);
      learnB.setClickingTogglesState(true);
      learnB.onClick = [this] { if (learnB.getToggleState()) { learnHint.setText("Click a knob or switch on the panel, then move a control on your MIDI controller.", juce::dontSendNotification);
          face.onLearnPick = [this](int i) { proc.learnParam = i; learnHint.setText(juce::String("Now move a controller knob for ") + PDEFS[i].name, juce::dontSendNotification); face.onLearnPick = nullptr; }; }
        else { face.onLearnPick = nullptr; proc.learnParam = -1; learnHint.setText({}, juce::dontSendNotification); } };
      resetCCB.onClick = [this] { proc.resetCCMap(); };
      P3.addAndMakeVisible(ccList); ccList.setBounds(10, 180, 1580, 170); ccList.setJustificationType(juce::Justification::topLeft); ccList.setFont(juce::FontOptions(13.0f));
      ccList.setColour(juce::Label::textColourId, juce::Colours::lightgrey); }
    tabs[0].setToggleState(true, juce::dontSendNotification); showTab(0);
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio(1600.0 / 1400.0);
    setResizeLimits(640, 560, 2400, 2100);
    setSize(1120, 980);
    startTimerHz(30);
}
ProOneEditor::~ProOneEditor() { setLookAndFeel(nullptr); }
void ProOneEditor::paint(juce::Graphics& g) { g.fillAll(kPanel); }
void ProOneEditor::resized() {
    scale = getWidth() / 1600.0;
    content.setBounds(0, 0, 1600, 1400);
    content.setTransform(juce::AffineTransform::scale((float) scale));
}
void ProOneEditor::showTab(int t) { tab = t; for (int k = 0; k < 4; ++k) panes[k].setVisible(k == t); }
void ProOneEditor::refreshPresetList() {
    matching.clear();
    const auto c = catBox.getText(); const auto q = search.getText().toLowerCase();
    for (int i = 0; i < kPresets; ++i) {
        if (c != "All" && c.isNotEmpty() && c != juce::String(juce::CharPointer_UTF8(PRESETS[i].cat))) continue;
        if (q.isNotEmpty() && !juce::String(juce::CharPointer_UTF8(PRESETS[i].name)).toLowerCase().contains(q)) continue;
        matching.push_back(i);
    }
    page = 0; showPage();
}
void ProOneEditor::showPage() {
    const int pages = std::max(1, ((int) matching.size() + kRows - 1) / kRows);
    page = juce::jlimit(0, pages - 1, page);
    shown.assign(matching.begin() + std::min((int) matching.size(), page * kRows), matching.begin() + std::min((int) matching.size(), page * kRows + kRows));
    pgInfo.setText(juce::String(page + 1) + " / " + juce::String(pages), juce::dontSendNotification);
    list.deselectAllRows(); list.updateContent(); list.repaint();
}
void ProOneEditor::editSeq(std::function<void(std::vector<Step>&)> f) { auto s = proc.seq(grid.slot); f(s); proc.setSeq(grid.slot, s); }
void ProOneEditor::stepKey(int note) {
    if (tab != 1 || grid.sel < 0) return;
    editSeq([this, note](std::vector<Step>& s) { if (grid.sel < (int) s.size()) { s[(size_t) grid.sel].n = note; grid.sel = (grid.sel + 1) % (int) s.size(); } });
}

/* ---- MIDI files ---- */
void ProOneEditor::importMidi() {
    chooser = std::make_unique<juce::FileChooser>("Import a MIDI file", juce::File(), "*.mid;*.midi");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& c) {
        auto f = c.getResult(); if (!f.existsAsFile()) return;
        juce::FileInputStream in(f); juce::MidiFile mf;
        if (!in.openedOk() || !mf.readFrom(in) || mf.getTimeFormat() <= 0) { seqHint.setText("That file could not be read (or uses SMPTE time).", juce::dontSendNotification); return; }
        loadedMidi = mf; haveMidi = true; loadedBpm = 120;
        juce::MidiMessageSequence tempos; mf.findAllTempoEvents(tempos);
        if (tempos.getNumEvents()) loadedBpm = 60.0 / tempos.getEventPointer(0)->message.getTempoSecondsPerQuarterNote();
        trackBox.clear(juce::dontSendNotification); int best = -1, bestN = 0;
        for (int t = 0; t < mf.getNumTracks(); ++t) {
            int n = 0; for (auto* ev : *mf.getTrack(t)) if (ev->message.isNoteOn()) n++;
            if (n) { trackBox.addItem("Track " + juce::String(t + 1) + " (" + juce::String(n) + " notes)", t + 1); if (n > bestN) { bestN = n; best = t; } }
        }
        if (best >= 0) trackBox.setSelectedId(best + 1); else seqHint.setText("No notes in that file.", juce::dontSendNotification);
    });
}
void ProOneEditor::loadMidiTrack() {
    if (!haveMidi || trackBox.getSelectedId() <= 0) return;
    juce::MidiMessageSequence tr(*loadedMidi.getTrack(trackBox.getSelectedId() - 1)); tr.updateMatchedPairs();
    static const double Q[6] = {1, .5, .25, .125, 1.0 / 3, 1.0 / 6};
    const double ppq = loadedMidi.getTimeFormat(), sT = ppq * Q[(int) proc.get(pid::clkDiv)];
    // the same as midi.js notesToSteps: highest note on each step, long notes as ties, velocity 112+ as accent
    struct N { int n, vel; double t, len; }; std::vector<N> notes; double last = 0;
    for (auto* ev : tr) if (ev->message.isNoteOn()) {
        const double t = ev->message.getTimeStamp(), off = ev->noteOffObject ? ev->noteOffObject->message.getTimeStamp() : t + sT;
        notes.push_back({ev->message.getNoteNumber(), ev->message.getVelocity(), t, std::max(1.0, off - t)});
        last = std::max(last, std::round(t / sT) + std::max(1.0, std::round((off - t) / sT)));
    }
    const int n = std::min(MAXSTEPS, std::max(1, (int) std::ceil(last / 16) * 16));
    std::vector<Step> s((size_t) n); std::vector<bool> cont((size_t) n, false);
    for (auto& x : notes) {
        const int i = (int) std::round(x.t / sT); if (i < 0 || i >= n) continue;
        if (s[(size_t) i].n >= 0 && s[(size_t) i].n >= x.n && !cont[(size_t) i]) continue;
        const int L = std::max(1, (int) std::round(x.len / sT));
        s[(size_t) i] = {x.n, false, x.vel >= 112}; cont[(size_t) i] = false;
        for (int j = 1; j < L && i + j < n; ++j) { s[(size_t) (i + j - 1)].tie = true; s[(size_t) (i + j)] = {x.n, false, false}; cont[(size_t) (i + j)] = true; }
    }
    proc.setSeq(grid.slot, s);
    proc.setParam(pid::bpm, std::round(loadedBpm)); proc.setParam(pid::clock, 1);
    if (proc.get(pid::seq) == 1) proc.setParam(pid::seq, grid.slot ? 2 : 0);
    proc.setParam(pid::seqRec, 1);
    seqHint.setText(juce::String(n) + " steps into SEQ " + juce::String(grid.slot + 1) + " at " + juce::String(loadedBpm, 1) + " BPM.", juce::dontSendNotification);
}
juce::File ProOneEditor::writeSeqMidi(const juce::File& f) {
    const auto s = proc.seq(grid.slot);
    static const double Q[6] = {1, .5, .25, .125, 1.0 / 3, 1.0 / 6};
    const double ppq = 480, st = ppq * Q[(int) proc.get(pid::clkDiv)], gate = proc.get(pid::gateLen);
    juce::MidiMessageSequence seq;
    auto tempo = juce::MidiMessage::tempoMetaEvent((int) std::lround(60e6 / proc.bpmShown.load())); tempo.setTimeStamp(0); seq.addEvent(tempo);
    const int total = (int) s.size();
    for (int l = 0; l < 4; ++l) for (int i = 0; i < total; ++i) {
        if (s[(size_t) i].n < 0) continue;
        if (i > 0 && s[(size_t) (i - 1)].tie && s[(size_t) (i - 1)].n >= 0) continue;
        int j = i; while (s[(size_t) j].tie && j + 1 < total && s[(size_t) (j + 1)].n >= 0) j++;
        const double t = (l * total + i) * st, len = (j - i) * st + gate * st;
        seq.addEvent(juce::MidiMessage::noteOn(1, s[(size_t) i].n, (juce::uint8) (s[(size_t) i].acc ? 127 : 100)), t);
        seq.addEvent(juce::MidiMessage::noteOff(1, s[(size_t) i].n), t + len);
    }
    seq.updateMatchedPairs();
    juce::MidiFile mf; mf.setTicksPerQuarterNote(480); mf.addTrack(seq);
    f.deleteFile(); juce::FileOutputStream out(f); if (out.openedOk()) mf.writeTo(out);
    return f;
}
void ProOneEditor::exportMidi(bool drag) {
    if (proc.seq(grid.slot).empty()) { seqHint.setText("This sequence is empty.", juce::dontSendNotification); return; }
    const juce::String nm = "Pro One SEQ " + juce::String(grid.slot + 1) + ".mid";
    if (drag) {
        auto f = writeSeqMidi(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(nm));
        juce::DragAndDropContainer::performExternalDragDropOfFiles({f.getFullPathName()}, false, this);
        return;
    }
    chooser = std::make_unique<juce::FileChooser>("Export the sequence", juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile(nm), "*.mid");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& c) {
        auto f = c.getResult(); if (f != juce::File()) writeSeqMidi(f.withFileExtension(".mid")); });
}

void ProOneEditor::timerCallback() {
    if (face.changed()) face.repaint();
    for (int k = 0; k < 5; ++k) meterShown[(size_t) k] = proc.meters[(size_t) k].load();
    if (tab == 2) for (auto* m : meterBars) m->repaint();
    nameLabel.setText(proc.presetName(), juce::dontSendNotification);
    bpmLabel.setText((proc.hostPlaying.load() ? "Host  " : "") + juce::String(proc.bpmShown.load(), 1) + " BPM", juce::dontSendNotification);
    for (auto& b : bound) {
        const double v = proc.get(b.i);
        if (auto* s = dynamic_cast<juce::Slider*>(b.c)) { if (!s->isMouseButtonDown() && std::abs(s->getValue() - v) > 1e-6) s->setValue(v, juce::dontSendNotification); }
        else if (auto* c = dynamic_cast<juce::ComboBox*>(b.c)) { const int id = (int) std::lround(v - PDEFS[b.i].min) + 1; if (c->getSelectedId() != id) c->setSelectedId(id, juce::dontSendNotification); }
        else if (auto* t = dynamic_cast<juce::ToggleButton*>(b.c)) { const bool on = (int) v == b.onValue; if (t->getToggleState() != on) t->setToggleState(on, juce::dontSendNotification); }
    }
    s1B.setToggleState(proc.get(pid::seq) == 0, juce::dontSendNotification); s2B.setToggleState(proc.get(pid::seq) == 2, juce::dontSendNotification);
    playModeB.setToggleState(proc.get(pid::seq) != 1 && proc.get(pid::seqRec) == 1, juce::dontSendNotification);
    recModeB.setToggleState(proc.get(pid::seq) != 1 && proc.get(pid::seqRec) == 0, juce::dontSendNotification);
    if (proc.get(pid::seq) != 1) { const int sl = proc.get(pid::seq) == 0 ? 0 : 1; if (sl != grid.slot) { grid.slot = sl; grid.sel = -1; lastSeqVer = -1; } }
    const int pos = proc.seqPos.load();
    if (proc.seqVersion() != lastSeqVer) { lastSeqVer = proc.seqVersion(); if (!seqText.hasKeyboardFocus(true)) seqText.setText(proone::seqText(proc.seq(grid.slot))); grid.repaint(); }
    if (pos != grid.playing) { grid.playing = pos; grid.repaint(); }
    if (tab == 3) {
        juce::String t = "CC map (MIDI Learn changes it; saved with the project):   ";
        for (int cc = 0; cc < 128; ++cc) { const int id = proc.ccMap[(size_t) cc].load(); if (id == -2) t << "CC" << cc << " Mod wheel   "; else if (id >= 0) t << "CC" << cc << " " << PDEFS[id].name << "   "; }
        t << "\nAlso: notes and velocity, pitch bend, sustain (CC64), all notes off, program change (bank select CC0 for presets past 128), host tempo and transport.";
        ccList.setText(t, juce::dontSendNotification);
        if (learnB.getToggleState() && proc.learnParam.load() == -1 && face.onLearnPick == nullptr) { learnB.setToggleState(false, juce::dontSendNotification); learnHint.setText("Learned.", juce::dontSendNotification); }
    }
    if (!playB.isMouseButtonDown() && playB.getToggleState() != proc.running.load()) playB.setToggleState(proc.running.load(), juce::dontSendNotification);
}

}  // namespace proone
