#include "TomEditor.h"
#include <BinaryData.h>

namespace tom {

static const juce::Colour BG(0xff16181b), CARD(0xff202328), INK(0xffe9edf1), DIM(0xff98a2ad), ACC(0xff3aa0d8), RED(0xffff2a14);
static juce::String pid(int pad, const char* what) { return "p" + juce::String(pad + 1) + "_" + what; }

// the firmware's 7-segment font (0x3320), bits a..g
static int seg(juce::juce_wchar c) {
    switch (c) { case '0': return 0x3f; case '1': return 0x06; case '2': return 0x5b; case '3': return 0x4f; case '4': return 0x66; case '5': return 0x6d;
        case '6': return 0x7d; case '7': return 0x07; case '8': return 0x7f; case '9': return 0x6f; case 'P': return 0x73; case 'S': return 0x6d; case 'C': return 0x39;
        case 'L': return 0x38; case 'r': return 0x50; case '-': return 0x40; case 'E': return 0x79; case 'n': return 0x54; case 'o': return 0x5c; default: return 0; }
}
struct Spot { const char* id; float x, y, w, h; };
static const Spot SPOTS[] = {
    {"pattern", 175, 66, 18, 16}, {"song", 261, 66, 18, 16}, {"control", 345, 69, 18, 16}, {"up", 83, 144, 18, 17}, {"down", 83, 172, 18, 17},
    {"reverse", 123, 235, 17, 16}, {"cart", 172, 235, 17, 16}, {"start", 79, 262, 26, 26}, {"tup", 518, 147, 16, 15}, {"tdown", 518, 173, 16, 15},
    {"pad0", 227, 262, 26, 26}, {"pad1", 268, 262, 26, 26}, {"pad2", 312, 262, 26, 26}, {"pad3", 353, 262, 26, 26},
    {"pad4", 395, 262, 26, 26}, {"pad5", 438, 262, 26, 26}, {"pad6", 480, 262, 26, 26}, {"pad7", 523, 262, 26, 26},
    {"1", 405, 91, 17, 15}, {"2", 434, 91, 17, 15}, {"3", 462, 91, 17, 15}, {"4", 405, 118, 17, 15}, {"5", 434, 118, 17, 15}, {"6", 462, 118, 17, 15},
    {"7", 405, 146, 17, 15}, {"8", 434, 146, 17, 15}, {"9", 462, 146, 17, 15}, {"<", 405, 173, 17, 15}, {"0", 434, 173, 17, 15}, {">", 462, 173, 17, 15},
    {"knob", 518, 87, 22, 22}};

Faceplate::Faceplate(TomProcessor& p) : proc(p) {
    photo = juce::ImageCache::getFromMemory(BinaryData::faceplate_jpg, BinaryData::faceplate_jpgSize);
    startTimerHz(30);
}
void Faceplate::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black);
    if (photo.isValid()) g.drawImage(photo, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    auto led = [&](float x, float y, bool on) { if (!on) return; const auto c = px(x, y); const float r = (float) getWidth() * 0.0065f;
        g.setColour(RED.withAlpha(0.35f)); g.fillEllipse(c.x - r * 2.4f, c.y - r * 2.4f, r * 4.8f, r * 4.8f);
        g.setColour(juce::Colour(0xffff6a50)); g.fillEllipse(c.x - r, c.y - r, r * 2, r * 2); };
    const int mode = (int) proc.value("seqMode");
    const bool playing = proc.playingPattern.load() >= 0 || proc.internalPlay.load();
    led(175, 52, mode == 1); led(261, 52, mode == 2); led(345, 54, mode == 0); led(188, 235, proc.padBank.load() > 0); led(80, 235, playing && (blink / 8) % 2 == 0);
    led(126, 91, true);
    // pads that are sounding
    for (int k = 0; k < 8; ++k) if (flash[k] > 0) { const auto c = px((float) SPOTS[10 + k].x, (float) SPOTS[10 + k].y); const float s = (float) getWidth() * 0.04f;
        g.setColour(juce::Colour(0x55ff5030)); g.fillRoundedRectangle(c.x - s / 2, c.y - s / 2, s, s, 3); }
    // the display
    juce::String t = overrideText.isNotEmpty() ? overrideText : entry.isNotEmpty() ? entry.paddedLeft(' ', 2) : juce::String();
    if (t.isEmpty()) {
        const int pp = proc.playingPattern.load();
        if (mode == 1) t = juce::String(pp >= 0 ? pp : (int) proc.value("pattern")).paddedLeft('0', 2);
        else if (mode == 2) t = juce::String((int) proc.value("song")).paddedLeft('0', 2);
        else t = juce::String((int) proc.value(pid(TomProcessor::paramPad(proc.currentPad.load()), "tune"))).paddedLeft('0', 2);
    }
    bool dp = false; if (t.endsWithChar('.')) { dp = true; t = t.dropLastCharacters(1); }
    t = t.substring(t.length() - 2);
    const float dx[2] = {405, 439};
    for (int d = 0; d < 2; ++d) {
        const auto tl = px(dx[d], 56), br = px(dx[d] + 23, 73); const juce::Rectangle<float> r(tl, br);
        g.setColour(juce::Colour(0xff1a0201)); g.fillRoundedRectangle(r, 2);
        const int m = seg(t[d]); const float W = r.getWidth(), H = r.getHeight(), x0 = r.getX(), y0 = r.getY(), th = W * 0.14f;
        auto bar = [&](int bit, float x, float y, float w, float h) { g.setColour(m >> bit & 1 ? RED : juce::Colour(0x30ff2a14)); g.fillRoundedRectangle(x0 + x * W, y0 + y * H, w * W, h * H, th * 0.3f); };
        const float hx = th / W, vy = th / H;
        bar(0, .22f, .06f, .56f, vy); bar(1, .72f, .1f, hx, .38f); bar(2, .72f, .52f, hx, .38f); bar(3, .22f, .94f - vy, .56f, vy);
        bar(4, .14f, .52f, hx, .38f); bar(5, .14f, .1f, hx, .38f); bar(6, .22f, .5f - vy / 2, .56f, vy);
        if (d == 1 && dp) { g.setColour(RED); g.fillEllipse(x0 + W * .86f, y0 + H * .86f, th, th); }
    }
    // the knob's pointer
    const auto kc = px(518, 87); const float a = juce::MathConstants<float>::pi * (-0.75f + 1.5f * proc.value("master")), rr = (float) getWidth() * 0.016f;
    g.setColour(juce::Colours::white.withAlpha(0.85f)); g.drawLine(kc.x, kc.y, kc.x + std::sin(a) * rr, kc.y - std::cos(a) * rr, 2.f);
}
void Faceplate::timerCallback() {
    blink++;
    const int bank = proc.padBank.load() * 8; int m = 0;
    for (int k = 0; k < 8; ++k) if (proc.isActive(bank + k)) m |= 1 << k;
    for (int k = 0; k < 8; ++k) { if ((m >> k & 1) && !(lastMask >> k & 1)) flash[k] = 4; if (flash[k] > 0) flash[k]--; }
    lastMask = m;
    if (overrideTicks > 0 && --overrideTicks == 0) overrideText.clear();
    repaint();
}
void Faceplate::mouseDown(const juce::MouseEvent& e) {
    const auto p = e.position;
    for (auto& s : SPOTS) {
        const auto c = px(s.x, s.y); const float w = s.w / 562.f * (float) getWidth() * 0.6f, h = s.h / 286.f * (float) getHeight() * 0.6f;
        if (std::abs(p.x - c.x) <= w && std::abs(p.y - c.y) <= h) {
            if (juce::String(s.id) == "knob") { dragKnob = true; dragStart = p.y; masterStart = proc.value("master"); return; }
            held = s.id; press(held); return;
        }
    }
}
void Faceplate::mouseDrag(const juce::MouseEvent& e) { if (dragKnob) proc.setValue("master", juce::jlimit(0.f, 1.f, masterStart + (dragStart - e.position.y) / 150.f)); }
void Faceplate::mouseUp(const juce::MouseEvent&) { dragKnob = false; held.clear(); }
void Faceplate::press(const juce::String& w) {
    const int mode = (int) proc.value("seqMode"), cur = proc.currentPad.load(), curP = TomProcessor::paramPad(cur);
    auto say = [&](const juce::String& s) { if (onMessage) onMessage(s); };
    auto setNum = [&](int v) {
        if (mode == 1) proc.setValue("pattern", (float) juce::jlimit(0, 99, v));
        else if (mode == 2) proc.setValue("song", (float) juce::jlimit(0, 99, v));
        else proc.setValue(pid(curP, "tune"), (float) juce::jlimit(0, 31, v));
    };
    const int curNum = mode == 1 ? (int) proc.value("pattern") : mode == 2 ? (int) proc.value("song") : (int) proc.value(pid(curP, "tune"));
    if (w.startsWith("pad")) { const int k = w.getLastCharacters(1).getIntValue(), pad = proc.padBank.load() * 8 + k; proc.currentPad = pad; proc.hitPad(pad); flash[k] = 4; say(proc.instName(pad).isEmpty() ? "No sound on this pad: import carts in the Carts tab" : "Bank " + juce::String(pad >> 3).paddedLeft('0', 2) + ": " + proc.instName(pad)); }
    else if (w == "pattern") { proc.setValue("seqMode", 1); say("Pattern mode: keypad picks the pattern, Start/Stop plays it"); }
    else if (w == "song") { proc.setValue("seqMode", 2); say("Song mode: keypad picks the song"); }
    else if (w == "control") { proc.setValue("seqMode", 0); say("Control: keypad sets the tuning (0-31) of the last pad you played"); }
    else if (w == "start") { if (mode == 0) proc.setValue("seqMode", 1); proc.internalPlay = !proc.internalPlay.load(); say(proc.internalPlay.load() ? "Playing on the TOM's own clock (the host's transport takes over when it plays)" : "Stopped"); }
    else if (w == "cart") { proc.nextBank(1); const int b = proc.padBank.load(); overrideText = juce::String(b).paddedLeft('0', 2); overrideTicks = 36;
        say("Bank " + juce::String(b).paddedLeft('0', 2) + " of " + juce::String(proc.numBanks()) + ": " + proc.bankName(b) + " (all cartridges are loaded; Cartridge steps through them)"); }
    else if (w == "reverse") { proc.setValue(pid(curP, "rev"), proc.value(pid(curP, "rev")) > 0.5f ? 0.f : 1.f); say(proc.instName(cur) + (proc.value(pid(curP, "rev")) > 0.5f ? " reversed" : " forward")); }
    else if (w == "tup" || w == "tdown") { const int t = juce::jlimit(40, 240, (int) proc.value("tempo") + (w == "tup" ? 1 : -1)); proc.setValue("tempo", (float) t);
        overrideText = juce::String(t % 100).paddedLeft('0', 2) + (t >= 100 ? "." : ""); overrideTicks = 36; say("Tempo " + juce::String(t)); }
    else if (w == "up" || w == "down") { const int p = proc.padBank.load() * 8 + ((cur & 7) + (w == "up" ? 7 : 1)) % 8; proc.currentPad = p; say("Instrument " + juce::String((p & 7) + 1) + ": " + proc.instName(p)); }
    else if (w == "<" || w == ">") setNum(curNum + (w == ">" ? 1 : -1));
    else { entry += w; if (entry.length() >= 2) { setNum(entry.getIntValue()); entry.clear(); } }
    repaint();
}

/* ---------------- editor ---------------- */
struct TomEditor::CartModel : juce::ListBoxModel {
    TomProcessor& p; explicit CartModel(TomProcessor& pp) : p(pp) {}
    int getNumRows() override { return (int) p.carts().size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool sel) override {
        if (row >= (int) p.carts().size()) return; const auto& c = p.carts()[(size_t) row];
        if (sel) g.fillAll(ACC.withAlpha(0.35f)); else if (p.bankOfCart(row) == p.padBank.load()) g.fillAll(juce::Colours::white.withAlpha(0.06f));
        g.setColour(INK); g.setFont(14.f); const int b = p.bankOfCart(row); g.drawText((b >= 0 ? "bank " + juce::String(b).paddedLeft('0', 2) : juce::String("    -  ")) + "  " + juce::String(c.name) + (b >= 0 && b == p.padBank.load() ? "  (on the pads)" : ""), 8, 0, w / 2, h, juce::Justification::centredLeft);
        juce::String s; for (auto& x : c.sounds) s << juce::String(x.name) << " " << (int) x.bytes.size() << "  ";
        g.setColour(DIM); g.setFont(12.f); g.drawText(s, w / 2, 0, w / 2 - 8, h, juce::Justification::centredLeft);
    }
};

TomEditor::TomEditor(TomProcessor& p) : AudioProcessorEditor(p), proc(p), face(p) {
    setResizable(true, true); setResizeLimits(720, 700, 1600, 1500);
    getConstrainer()->setFixedAspectRatio(0);
    addAndMakeVisible(content);
    content.addAndMakeVisible(face); face.onMessage = [this](const juce::String& s) { say(s); };
    tabs.setColour(juce::TabbedComponent::backgroundColourId, CARD);
    tabs.addTab("Kit", CARD, makeKit(), true); tabs.addTab("Mixer", CARD, makeMixer(), true); tabs.addTab("FX", CARD, makeFx(), true); tabs.addTab("Random", CARD, makeRandom(), true);
    tabs.addTab("Sequencer", CARD, makeSeq(), true); tabs.addTab("Carts", CARD, makeCarts(), true);
    content.addAndMakeVisible(tabs);
    status.setColour(juce::Label::textColourId, DIM); content.addAndMakeVisible(status);
    // ZOOM: the Omega loupe (as in the XR10 / DSS-1); the dice rolls a kit and the effects
    zoomBtn.setClickingTogglesState(false); zoomBtn.onClick = [this] { loupe.toggle(); }; content.addAndMakeVisible(zoomBtn);
    diceBtn.onClick = [this] { proc.randomKit(rndOpts); proc.randomFx(); refreshCarts(); say("Random kit and effects (Random tab: undo)"); }; content.addAndMakeVisible(diceBtn);
    // FOLD (as on the DSS-1 / XR10): only the TOM, fitted to the window; EXPAND brings the rest back
    foldBtn.onClick = [this] { setFold(true); }; content.addAndMakeVisible(foldBtn);
    expandBtn.onClick = [this] { setFold(false); }; content.addChildComponent(expandBtn);
    zoomFoldBtn.onClick = [this] { loupe.toggle(); }; content.addChildComponent(zoomFoldBtn);
    addAndMakeVisible(loupe);
    loupe.target = [this]() -> juce::Component* { return &content; };
    loupe.onChange = [this](bool on) { for (auto* b : {&zoomBtn, &zoomFoldBtn}) { b->setColour(juce::TextButton::buttonColourId, on ? juce::Colour(0xffe8a920) : juce::Colour(0xff2a2e34)); b->setColour(juce::TextButton::textColourOffId, on ? juce::Colours::black : INK); } zoomBtn.setColour(juce::TextButton::buttonColourId, on ? juce::Colour(0xffe8a920) : juce::Colour(0xff2a2e34)); zoomBtn.setColour(juce::TextButton::textColourOffId, on ? juce::Colours::black : INK); };
    loupe.onChange(false);
    say(proc.carts().empty() ? "No sounds yet: import the TOM cartridges (zip, TOM16.bin, cart or chip dumps) or samples in the Carts tab. Nothing is synthesized." : "Ready: " + juce::String((int) proc.carts().size()) + " cartridges");
    if (proc.carts().empty()) tabs.setCurrentTabIndex(5);
    setSize(960, 980);
    startTimerHz(15);
}
void TomEditor::setFold(bool on) { proc.uiFolded = on; loupe.setActive(false); resized(); repaint(); }
TomEditor::~TomEditor() { loupe.setActive(false); if (cartList) cartList->setModel(nullptr); }
void TomEditor::paint(juce::Graphics& g) { g.fillAll(proc.uiFolded.load() ? juce::Colour(0xff0b0c0d) : BG); }
void TomEditor::resized() {
    content.setBounds(getLocalBounds()); loupe.setBounds(getLocalBounds()); loupe.toFront(false);
    auto r = content.getLocalBounds();
    const bool folded = proc.uiFolded.load();
    for (juce::Component* c : {(juce::Component*) &tabs, (juce::Component*) &status, (juce::Component*) &zoomBtn, (juce::Component*) &diceBtn, (juce::Component*) &foldBtn}) c->setVisible(!folded);
    expandBtn.setVisible(folded); zoomFoldBtn.setVisible(folded);
    if (folded) {
        // the whole faceplate, as big as the window allows, centred
        const double s = juce::jmin(r.getWidth() / (double) Faceplate::FACE_W, r.getHeight() / (double) Faceplate::FACE_H);
        face.setBounds(juce::Rectangle<int>(juce::roundToInt(Faceplate::FACE_W * s), juce::roundToInt(Faceplate::FACE_H * s)).withCentre(r.getCentre()));
        expandBtn.setBounds(r.getRight() - 84, r.getBottom() - 30, 80, 26); zoomFoldBtn.setBounds(r.getRight() - 84, r.getBottom() - 60, 80, 26);
        expandBtn.toFront(false); zoomFoldBtn.toFront(false);
        return;
    }
    face.setBounds(r.removeFromTop(juce::roundToInt(r.getWidth() * (double) Faceplate::FACE_H / Faceplate::FACE_W)));
    auto st = r.removeFromBottom(28);
    diceBtn.setBounds(st.removeFromRight(80).reduced(2)); zoomBtn.setBounds(st.removeFromRight(70).reduced(2)); foldBtn.setBounds(st.removeFromRight(64).reduced(2));
    status.setBounds(st.reduced(8, 0));
    tabs.setBounds(r.reduced(4));
}
void TomEditor::timerCallback() {
    for (auto* l : mixLeds) l->repaint();
    if ((int) proc.carts().size() != lastCarts || proc.padBank.load() != lastBank || proc.cartBank.load() != lastCartBank) refreshCarts();
    if (projLabel) projLabel->setText("Project: " + proc.projectName(), juce::dontSendNotification);
}
void TomEditor::refreshCarts() {
    lastCarts = (int) proc.carts().size();
    if (cartBox) { cartBox->clear(juce::dontSendNotification); for (int b = 0; b < proc.numBanks(); ++b) cartBox->addItem(juce::String(b).paddedLeft('0', 2) + " " + proc.bankName(b), b + 1);
        cartBox->setSelectedId(proc.padBank.load() + 1, juce::dontSendNotification); }
    lastBank = proc.padBank.load(); lastCartBank = proc.cartBank.load();
    for (int i = 0; i < 16; ++i) if (soundBoxes[(size_t) i]) fillSoundBox(*soundBoxes[(size_t) i], rowInst(i));
    for (int i = 8; i < 16; ++i) if (rowLabels[(size_t) i]) rowLabels[(size_t) i]->setText("B" + juce::String(proc.cartBank.load()).paddedLeft('0', 2) + " " + juce::String(i - 7), juce::dontSendNotification);
    if (cartList) { cartList->updateContent(); cartList->repaint(); }
}
void TomEditor::fillSoundBox(juce::ComboBox& b, int inst) {
    b.clear(juce::dontSendNotification);
    b.addItem(inst < 8 ? "Default (internal " + juce::String(inst + 1) + ")" : "Default (bank " + juce::String(inst >> 3) + " pad " + juce::String((inst & 7) + 1) + ")", 1);
    int id = 2, selected = 1; const auto src = proc.instSource(inst);
    for (auto& c : proc.carts()) { b.addSectionHeading(juce::String(c.name));
        for (size_t k = 0; k < c.sounds.size(); ++k) { const auto s = juce::String(c.id) + "/" + juce::String((int) k); if (s == src) selected = id; b.addItem(juce::String(c.sounds[k].name) + "  " + juce::String((int) c.sounds[k].bytes.size()) + " B", id++); } }
    b.setSelectedId(selected, juce::dontSendNotification);
}
juce::Slider* TomEditor::knob(juce::Component& parent, const juce::String& id, const juce::String& label, juce::Rectangle<int> r) {
    auto* s = new juce::Slider(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight); owned.add(s);
    s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20); s->setBounds(r.withTrimmedLeft(130)); parent.addAndMakeVisible(s);
    auto* l = new juce::Label({}, label); owned.add(l); l->setColour(juce::Label::textColourId, DIM); l->setBounds(r.withWidth(128)); parent.addAndMakeVisible(l);
    sAtt.add(new juce::AudioProcessorValueTreeState::SliderAttachment(proc.apvts, id, *s));
    return s;
}
juce::Component* TomEditor::makeKit() {
    auto* box = new juce::Component(); auto* vp = new juce::Viewport(); vp->setViewedComponent(box, true); vp->setScrollBarsShown(true, false);
    box->setSize(900, 40 + 16 * 30);
    auto* kit = new juce::ComboBox(); owned.add(kit); for (int i = 0; i < proc.getNumPrograms(); ++i) kit->addItem(proc.getProgramName(i), i + 1);
    kit->setSelectedId(proc.getCurrentProgram() + 1, juce::dontSendNotification); kit->onChange = [this, kit] { proc.setCurrentProgram(kit->getSelectedId() - 1); };
    kit->setBounds(60, 6, 200, 24); box->addAndMakeVisible(kit);
    auto* kl = new juce::Label({}, "Kit"); owned.add(kl); kl->setBounds(6, 6, 50, 24); box->addAndMakeVisible(kl);
    cartBox = new juce::ComboBox(); owned.add(cartBox); cartBox->onChange = [this] { proc.setPadBank(cartBox->getSelectedId() - 1); refreshCarts(); };
    cartBox->setBounds(360, 6, 300, 24); box->addAndMakeVisible(cartBox);
    auto* cl = new juce::Label({}, "Bank"); owned.add(cl); cl->setBounds(280, 6, 80, 24); box->addAndMakeVisible(cl);
    for (int i = 0; i < 16; ++i) {
        const int y = 40 + i * 30;
        auto* l = new juce::Label({}, (i < 8 ? "Pad " + juce::String(i + 1) : "Cart " + juce::String(i - 7))); owned.add(l); l->setBounds(4, y, 56, 24); box->addAndMakeVisible(l); rowLabels[(size_t) i] = l;
        auto* sb = new juce::ComboBox(); owned.add(sb); soundBoxes[(size_t) i] = sb; sb->setBounds(60, y, 220, 24); box->addAndMakeVisible(sb);
        sb->onChange = [this, sb, i] { const int id = sb->getSelectedId(); juce::String src; int k = 2;
            for (auto& c : proc.carts()) for (size_t s = 0; s < c.sounds.size(); ++s, ++k) if (k == id) src = juce::String(c.id) + "/" + juce::String((int) s);
            proc.setInstSource(rowInst(i), src); proc.hitPad(rowInst(i)); };
        auto add = [&](const char* what, int x, int w) { auto* s = new juce::Slider(juce::Slider::LinearHorizontal, juce::Slider::TextBoxLeft); owned.add(s);
            const bool send = what[0] == 'r' || what[0] == 't' && what[1] == 's';
            s->setTextBoxStyle(juce::Slider::TextBoxLeft, false, send ? 42 : 34, 20); s->setBounds(x, y, w, 24); box->addAndMakeVisible(s);
            sAtt.add(new juce::AudioProcessorValueTreeState::SliderAttachment(proc.apvts, pid(i, what), *s));
            if (send) s->setNumDecimalPlacesToDisplay(2); };
        add("tune", 286, 150); add("vol", 440, 110);
        auto* pan = new juce::ComboBox(); owned.add(pan); pan->addItemList({"L", "C", "R"}, 1); pan->setBounds(554, y, 52, 24); box->addAndMakeVisible(pan);
        cAtt.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(proc.apvts, pid(i, "pan"), *pan));
        auto* rv = new juce::ToggleButton("Rev"); owned.add(rv); rv->setBounds(610, y, 54, 24); box->addAndMakeVisible(rv);
        bAtt.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(proc.apvts, pid(i, "rev"), *rv));
        add("rs", 666, 110); add("ts", 778, 110);
        fillSoundBox(*sb, rowInst(i));
    }
    refreshCarts();
    return vp;
}
// a little lamp that lights while its sound plays
struct ActLed : juce::Component {
    std::function<bool()> on;
    void paint(juce::Graphics& g) override { const bool o = on && on(); auto r = getLocalBounds().toFloat().reduced(1);
        g.setColour(o ? juce::Colour(0xff7fe08a) : juce::Colour(0xff1a1d21)); g.fillRoundedRectangle(r, 2); }
};
juce::Component* TomEditor::makeMixer() {
    // as on the Omega XR10: a strip per pad (1-8 the internal set, 9-16 the cartridge banks), then the FX mixer and main
    auto* box = new juce::Component(); auto* vp = new juce::Viewport(); vp->setViewedComponent(box, true); vp->setScrollBarsShown(false, true);
    const int W = 62, H = 380; box->setSize(16 * W + 3 * 74 + 20, H);
    auto lbl = [&](const juce::String& t, juce::Rectangle<int> r, float fs = 11.f) { auto* l = new juce::Label({}, t); owned.add(l); l->setFont(juce::FontOptions(fs)); l->setJustificationType(juce::Justification::centred); l->setColour(juce::Label::textColourId, DIM); l->setBounds(r); box->addAndMakeVisible(l); return l; };
    auto vslider = [&](const juce::String& id, juce::Rectangle<int> r) { auto* s = new juce::Slider(juce::Slider::LinearVertical, juce::Slider::TextBoxBelow); owned.add(s); s->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 46, 18); s->setBounds(r); box->addAndMakeVisible(s); sAtt.add(new juce::AudioProcessorValueTreeState::SliderAttachment(proc.apvts, id, *s)); return s; };
    auto rotary = [&](const juce::String& id, juce::Rectangle<int> r) { auto* s = new juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox); owned.add(s); s->setBounds(r); box->addAndMakeVisible(s); sAtt.add(new juce::AudioProcessorValueTreeState::SliderAttachment(proc.apvts, id, *s)); return s; };
    auto toggle = [&](const juce::String& id, const juce::String& t, juce::Rectangle<int> r, juce::Colour c) { auto* b = new juce::TextButton(t); owned.add(b); b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, c); b->setBounds(r); box->addAndMakeVisible(b); bAtt.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(proc.apvts, id, *b)); };
    for (int k = 0; k < 16; ++k) {
        const int x = k * W + (k >= 8 ? 10 : 0);
        lbl(k < 8 ? juce::String(k + 1) + " " + juce::String(juce::CharPointer_UTF8(rom::INTERNAL[k])) : "Cart " + juce::String(k - 7), {x, 2, W - 2, 16});
        auto* led = new ActLed(); owned.add(led); mixLeds.add(led); led->setBounds(x + W / 2 - 14, 20, 28, 6); box->addAndMakeVisible(led);
        led->on = [this, k] { return proc.isActive(k < 8 ? k : proc.cartBank.load() * 8 + (k - 8)); };
        vslider(pid(k, "mix"), {x + 4, 30, W - 10, 150});            // the channel fader
        auto* pan = new juce::ComboBox(); owned.add(pan); pan->addItemList({"L", "C", "R"}, 1); pan->setBounds(x + 4, 186, W - 10, 22); box->addAndMakeVisible(pan);
        cAtt.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(proc.apvts, pid(k, "pan"), *pan));
        lbl("REV7", {x, 212, W - 2, 14}); rotary(pid(k, "rs"), {x + 10, 226, W - 22, 36});
        lbl("TC", {x, 264, W - 2, 14}); rotary(pid(k, "ts"), {x + 10, 278, W - 22, 36});
        toggle(pid(k, "mute"), "M", {x + 3, 320, (W - 8) / 2, 24}, juce::Colour(0xffd04a3a)); toggle(pid(k, "solo"), "S", {x + 4 + (W - 8) / 2, 320, (W - 8) / 2, 24}, juce::Colour(0xffe8c020));
    }
    const int fx0 = 16 * W + 20;
    lbl("FX MIXER", {fx0, 2, 148, 16}, 12.f);
    lbl("REV7 send", {fx0, 20, 72, 14}); vslider("revSend", {fx0 + 8, 34, 58, 140}); lbl("REV7 return", {fx0, 180, 72, 14}); vslider("rv_level", {fx0 + 8, 194, 58, 120});
    lbl("TC send", {fx0 + 74, 20, 72, 14}); vslider("tcSend", {fx0 + 82, 34, 58, 140}); lbl("TC return", {fx0 + 74, 180, 72, 14}); vslider("tc_level", {fx0 + 82, 194, 58, 120});
    toggle("revOn", "REV7", {fx0 + 4, 320, 64, 24}, ACC); toggle("tcOn", "TC", {fx0 + 78, 320, 64, 24}, ACC);
    lbl("MAIN", {fx0 + 150, 2, 72, 16}, 12.f); vslider("master", {fx0 + 158, 34, 58, 280});
    lbl("Cart 1-8 strips are shared by every cartridge bank; the lamps show the bank picked for MIDI cart notes.", {0, 352, box->getWidth(), 18});
    return vp;
}
juce::Component* TomEditor::makeRandom() {
    auto* box = new juce::Component();
    auto title = [&](const juce::String& t, int y) { auto* l = new juce::Label({}, t); owned.add(l); l->setFont(juce::FontOptions(15.f, juce::Font::bold)); l->setBounds(8, y, 400, 22); box->addAndMakeVisible(l); };
    auto tick = [&](const juce::String& t, bool& v, int x, int y, int w) { auto* b = new juce::ToggleButton(t); owned.add(b); b->setToggleState(v, juce::dontSendNotification); b->onClick = [b, &v] { v = b->getToggleState(); }; b->setBounds(x, y, w, 24); box->addAndMakeVisible(b); };
    title("Random kit", 6);
    auto* scope = new juce::ComboBox(); owned.add(scope); scope->addItem("The bank on the pads", 1); scope->addItem("Every bank", 2); scope->setSelectedId(1, juce::dontSendNotification);
    scope->onChange = [this, scope] { rndOpts.allBanks = scope->getSelectedId() == 2; }; scope->setBounds(8, 34, 220, 26); box->addAndMakeVisible(scope);
    auto* roll = new juce::TextButton("Roll a random kit"); owned.add(roll); roll->setBounds(240, 34, 150, 26); box->addAndMakeVisible(roll);
    roll->onClick = [this] { if (proc.carts().empty()) { say("Import cartridges first: the random kit picks ROM sounds"); return; } proc.randomKit(rndOpts); refreshCarts(); say("Random kit"); };
    auto* undo = new juce::TextButton("Undo"); owned.add(undo); undo->setBounds(398, 34, 80, 26); box->addAndMakeVisible(undo);
    undo->onClick = [this] { say(proc.undoKit() ? "Kit restored" : "Nothing to undo"); refreshCarts(); };
    tick("Sounds (from every loaded cart)", rndOpts.sounds, 8, 68, 240); tick("Keep drum roles", rndOpts.roles, 250, 68, 150); tick("Tuning", rndOpts.tune, 410, 68, 90);
    auto* sp = new juce::Slider(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight); owned.add(sp); sp->setRange(0, 15, 1); sp->setValue(rndOpts.spread, juce::dontSendNotification);
    sp->onValueChange = [this, sp] { rndOpts.spread = (int) sp->getValue(); }; sp->setBounds(500, 68, 200, 24); box->addAndMakeVisible(sp);
    tick("Levels", rndOpts.levels, 8, 96, 90); tick("Pan", rndOpts.pan, 100, 96, 80); tick("Reverse", rndOpts.rev, 182, 96, 100); tick("Sends", rndOpts.sends, 284, 96, 90);
    title("Random effects", 140);
    auto* fx = new juce::TextButton("Roll REV7 + TC 2290"); owned.add(fx); fx->setBounds(8, 168, 220, 26); box->addAndMakeVisible(fx);
    fx->onClick = [this] { proc.randomFx(); say("Random effects"); };
    auto* ufx = new juce::TextButton("Undo"); owned.add(ufx); ufx->setBounds(236, 168, 80, 26); box->addAndMakeVisible(ufx);
    ufx->onClick = [this] { say(proc.undoFx() ? "Effects restored" : "Nothing to undo"); };
    auto* note = new juce::Label({}, "Every sound is ROM data from your carts: the roll picks which cart sound each pad plays (with Keep drum roles, pad n takes pad n of some cart), "
        "and its tuning (16 +/- the spread), level, pan and sends. The effects roll a REV7 program and TC 2290 settings in useful ranges. The RANDOM key under the panel rolls both."); owned.add(note);
    note->setColour(juce::Label::textColourId, DIM); note->setJustificationType(juce::Justification::topLeft); note->setBounds(8, 206, 880, 60); box->addAndMakeVisible(note);
    return box;
}
juce::Component* TomEditor::makeFx() {
    auto* box = new juce::Component(); auto* vp = new juce::Viewport(); vp->setViewedComponent(box, true); vp->setScrollBarsShown(true, false);
    box->setSize(900, 560);
    auto title = [&](const juce::String& t, int x, int y) { auto* l = new juce::Label({}, t); owned.add(l); l->setFont(juce::FontOptions(15.f, juce::Font::bold)); l->setBounds(x, y, 300, 22); box->addAndMakeVisible(l); };
    title("Yamaha REV7-style reverb", 8, 4);
    auto* rp = new juce::ComboBox(); owned.add(rp); for (int i = 0; i < (int) std::size(REV7_PRESETS); ++i) rp->addItem(REV7_PRESETS[i].name, i + 1);
    rp->setTextWhenNothingSelected("Program…"); rp->onChange = [this, rp] { proc.applyRevPreset(rp->getSelectedId() - 1); }; rp->setBounds(250, 4, 190, 24); box->addAndMakeVisible(rp);
    const char* rv[][2] = {{"rv_rt", "Reverb time"}, {"rv_hf", "HF ratio"}, {"rv_pre", "Pre-delay"}, {"rv_size", "Room size"}, {"rv_er", "ER level"}, {"rv_rev", "Reverb level"},
        {"rv_erScale", "ER spacing"}, {"rv_diff", "Diffusion"}, {"rv_hpf", "High-pass"}, {"rv_lpf", "Low-pass"}, {"rv_thr", "Gate threshold"}, {"rv_hold", "Gate hold"}, {"rv_level", "Return level"}};
    int k = 0; for (auto& x : rv) { knob(*box, x[0], x[1], {8, 32 + k * 26, 430, 24}); k++; }
    auto* ty = new juce::ComboBox(); owned.add(ty); ty->addItemList({"Hall", "Room", "Plate", "Random", "Gate", "Reverse"}, 1); ty->setBounds(138, 32 + k * 26, 140, 24); box->addAndMakeVisible(ty);
    cAtt.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(proc.apvts, "rv_type", *ty));
    auto tog = [&](const char* id, const char* t, int x, int y) { auto* b = new juce::ToggleButton(t); owned.add(b); b->setBounds(x, y, 130, 24); box->addAndMakeVisible(b); bAtt.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(proc.apvts, id, *b)); };
    tog("rv_gate", "Gate", 290, 32 + k * 26); tog("revOn", "REV7 on", 8, 32 + k * 26);
    title("TC Electronic 2290-style delay", 460, 4);
    auto* tp = new juce::ComboBox(); owned.add(tp); for (int i = 0; i < (int) std::size(TC_PRESETS); ++i) tp->addItem(TC_PRESETS[i].name, i + 1);
    tp->setTextWhenNothingSelected("Preset…"); tp->onChange = [this, tp] { proc.applyTcPreset(tp->getSelectedId() - 1); }; tp->setBounds(700, 4, 190, 24); box->addAndMakeVisible(tp);
    const char* tc[][2] = {{"tc_timeL", "Delay L"}, {"tc_timeR", "Delay R"}, {"tc_fb", "Feedback"}, {"tc_mdepth", "Mod depth"}, {"tc_mrate", "Mod speed"}, {"tc_hicut", "High cut"},
        {"tc_locut", "Low cut"}, {"tc_duck", "Dynamic (duck)"}, {"tc_thr", "Duck threshold"}, {"tc_release", "Release"}, {"tc_level", "Return level"}};
    k = 0; for (auto& x : tc) { knob(*box, x[0], x[1], {460, 32 + k * 26, 430, 24}); k++; }
    auto* sy = new juce::ComboBox(); owned.add(sy); sy->addItemList({"free (ms)", "1/2", "1/4", "1/4d", "1/4t", "1/8", "1/8d", "1/8t", "1/16"}, 1); sy->setBounds(590, 32 + k * 26, 120, 24); box->addAndMakeVisible(sy);
    cAtt.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(proc.apvts, "tc_sync", *sy));
    tog("tc_pp", "Ping-pong", 720, 32 + k * 26); tog("tcOn", "TC on", 460, 32 + k * 26);
    title("TOM circuit", 8, 420);
    knob(*box, "clock", "Voice clock", {8, 446, 430, 24}); knob(*box, "outFc", "Output filter", {8, 472, 430, 24}); knob(*box, "drive", "Output drive", {460, 446, 430, 24}); knob(*box, "master", "Master", {460, 472, 430, 24});
    tog("circuit", "Output stage", 8, 500); tog("choke", "Hat choke", 150, 500);
    return vp;
}
juce::Component* TomEditor::makeSeq() {
    auto* box = new juce::Component();
    auto* mode = new juce::ComboBox(); owned.add(mode); mode->addItemList({"Off (MIDI only)", "Pattern", "Song"}, 1); mode->setBounds(140, 10, 200, 24); box->addAndMakeVisible(mode);
    cAtt.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(proc.apvts, "seqMode", *mode));
    auto* ml = new juce::Label({}, "Sequencer"); owned.add(ml); ml->setBounds(8, 10, 128, 24); box->addAndMakeVisible(ml);
    knob(*box, "pattern", "Pattern", {8, 42, 440, 24}); knob(*box, "song", "Song", {8, 68, 440, 24}); knob(*box, "tempo", "Tempo (own clock)", {8, 94, 440, 24});
    knob(*box, "midiCh", "MIDI channel (0 = omni)", {8, 120, 440, 24});
    auto tog = [&](const char* id, const char* t, int x, int y) { auto* b = new juce::ToggleButton(t); owned.add(b); b->setBounds(x, y, 220, 24); box->addAndMakeVisible(b); bAtt.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(proc.apvts, id, *b)); };
    tog("followHost", "Follow the host's transport", 8, 150); tog("notesOut", "Send the notes out as MIDI", 240, 150);
    auto* play = new juce::TextButton("Play / Stop (own clock)"); owned.add(play); play->setBounds(8, 184, 200, 28); box->addAndMakeVisible(play);
    play->onClick = [this] { if ((int) proc.value("seqMode") == 0) proc.setValue("seqMode", 1); proc.internalPlay = !proc.internalPlay.load(); };
    auto* load = new juce::TextButton("Load project (.json) from the web app…"); owned.add(load); load->setBounds(220, 184, 300, 28); box->addAndMakeVisible(load);
    load->onClick = [this] { chooser = std::make_unique<juce::FileChooser>("TOM project", juce::File(), "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
            if (fc.getResult() == juce::File()) return; const auto err = proc.loadProject(fc.getResult()); say(err.isEmpty() ? "Project loaded: patterns, songs and kit" : err); refreshCarts(); }); };
    projLabel = new juce::Label({}, {}); owned.add(projLabel); projLabel->setBounds(8, 218, 600, 24); box->addAndMakeVisible(projLabel);
    auto* info = new juce::Label({}, "Pattern mode loops the chosen pattern, Song mode plays the song's steps (repeats and sub songs too). "
        "When the host plays, the TOM follows its song position and tempo, so patterns line up with the bars; when the host is stopped, Start/Stop runs the TOM's own clock. "
        "MIDI in uses the firmware's note map: 35-60 play the voices (36 bass, 38 snare, 41/45 toms, 42/46 hats, 49 crash, 39 claps, 48-60 cart voices), "
        "65-96 play the last voice at tunings 0-31, 61 reverses it, 62-64 pan it L/C/R; velocity sets the level (0-7)."); owned.add(info);
    info->setColour(juce::Label::textColourId, DIM); info->setJustificationType(juce::Justification::topLeft); info->setBounds(8, 250, 880, 110); box->addAndMakeVisible(info);
    return box;
}
juce::Component* TomEditor::makeCarts() {
    auto* box = new juce::Component();
    auto* imp = new juce::TextButton("Import carts / chips / sounds…"); owned.add(imp); imp->setBounds(8, 8, 240, 28); box->addAndMakeVisible(imp); imp->onClick = [this] { importDialog(); };
    cartModel = std::make_unique<CartModel>(proc);
    cartList = new juce::ListBox("carts", cartModel.get()); owned.add(cartList); cartList->setRowHeight(24); cartList->setBounds(8, 44, 880, 250);
    cartList->setColour(juce::ListBox::backgroundColourId, BG); box->addAndMakeVisible(cartList);
    auto* use = new juce::TextButton("Put on the pads"); owned.add(use); use->setBounds(256, 8, 140, 28); box->addAndMakeVisible(use);
    use->onClick = [this] { proc.setPadBank(proc.bankOfCart(cartList->getSelectedRow())); refreshCarts(); say("Bank " + juce::String(proc.padBank.load()) + " on the pads: " + proc.bankName(proc.padBank.load())); };
    auto* rm = new juce::TextButton("Remove"); owned.add(rm); rm->setBounds(402, 8, 90, 28); box->addAndMakeVisible(rm);
    rm->onClick = [this] { proc.removeCart(cartList->getSelectedRow()); refreshCarts(); };
    auto* ex = new juce::TextButton("Save cart .bin"); owned.add(ex); ex->setBounds(498, 8, 120, 28); box->addAndMakeVisible(ex);
    ex->onClick = [this] { juce::String err; auto mb = proc.cartImageOf(cartList->getSelectedRow(), err); if (err.isNotEmpty()) say(err); else saveBytes(mb, juce::String(proc.carts()[(size_t) cartList->getSelectedRow()].name).replaceCharacters(" /", "__") + ".bin"); };
    auto* kp = new juce::TextButton("Pads 1-8 → cart .bin"); owned.add(kp); kp->setBounds(624, 8, 150, 28); box->addAndMakeVisible(kp);
    kp->onClick = [this] { juce::String err; auto mb = proc.cartImage({0, 1, 2, 3, 4, 5, 6, 7}, err); if (err.isNotEmpty()) say(err); else saveBytes(mb, "tom-kit.bin"); };
    auto* note = new juce::Label({}, "Accepted: the TOM v1.6 zip, TOM16.bin, 64 KB carts (CS6 + CS3), single 32 KB chip dumps (name them ...cs6 / ...cs3 to pair them), banks of 64 KB carts, "
        "Intel HEX, headerless raw sound dumps, and samples (WAV, AIFF, FLAC, MP3, OGG) which are resampled to the voice clock and encoded with the AM6070 law into a real cart image. "
        "Every cartridge is loaded at once as a bank (00 internal, 01.. the carts): the Cartridge button, MIDI CC0 or the Bank menu picks the bank on the pads, and MIDI can put bank n on channel n + 1. "
        "Everything imported is saved inside your song. Nothing is synthesized: without carts the TOM is silent."); owned.add(note);
    note->setColour(juce::Label::textColourId, DIM); note->setJustificationType(juce::Justification::topLeft); note->setBounds(8, 300, 880, 70); box->addAndMakeVisible(note);
    return box;
}
void TomEditor::importDialog() {
    chooser = std::make_unique<juce::FileChooser>("Import TOM cartridges or sounds", juce::File(), "*.zip;*.bin;*.rom;*.hex;*.raw;*.snd;*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [this](const juce::FileChooser& fc) {
        const auto r = fc.getResults(); if (r.isEmpty()) return; say(proc.importFiles(r)); refreshCarts(); });
}
void TomEditor::saveBytes(const juce::MemoryBlock& mb, const juce::String& name) {
    chooser = std::make_unique<juce::FileChooser>("Save", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(name), "*.bin");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this, mb](const juce::FileChooser& fc) {
        const auto f = fc.getResult(); if (f == juce::File()) return; say(f.replaceWithData(mb.getData(), mb.getSize()) ? "Saved " + f.getFullPathName() + " (64 KB: CS6 = first 32 KB, CS3 = second)" : "Could not save"); });
}

} // namespace tom
