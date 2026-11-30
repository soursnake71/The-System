#include "DSS1Editor.h"
#include "BinaryData.h"

// ---- the faceplate's working parts (the same table as dss1/app.js, in the 4116 x 1520 photo; faceplate.jpg is cropped to
// 4056 x 1480 from 30, 20) ----
namespace {
const float X0 = 30, Y0 = 20, PW = 4056, PH = 1480;
struct Hot { int code; const char* name; float x0, y0, x1, y1; };
const Hot PANEL[] = {
    {0, "DATA ENTRY A UP", 1495, 640, 1562, 675}, {1, "DATA ENTRY A DOWN", 1495, 710, 1562, 745}, {2, "DATA ENTRY B UP", 1783, 640, 1850, 675}, {3, "DATA ENTRY B DOWN", 1783, 710, 1850, 745},
    {8, "DEL/CANCEL", 1938, 640, 2002, 675}, {9, "7", 2033, 640, 2093, 675}, {10, "8", 2095, 640, 2157, 675}, {11, "9", 2159, 640, 2222, 675},
    {16, "COMPARE", 1938, 712, 2002, 745}, {17, "4", 2033, 712, 2093, 745}, {18, "5", 2095, 712, 2157, 745}, {19, "6", 2159, 712, 2222, 745},
    {24, "0", 1938, 780, 2002, 815}, {25, "1", 2033, 780, 2093, 815}, {26, "2", 2095, 780, 2157, 815}, {27, "3", 2159, 780, 2222, 815},
    {12, "ENTER", 2346, 640, 2410, 675}, {20, "NO", 2315, 780, 2376, 815}, {22, "YES", 2378, 780, 2440, 815},
    {13, "SAMPLE", 2533, 499, 2603, 533}, {14, "EDIT SAMPLE", 2533, 570, 2603, 603}, {15, "CREATE WAVEFORM", 2533, 640, 2603, 674}, {21, "MULTI SOUND", 2533, 712, 2603, 744}, {28, "MIDI", 2533, 781, 2603, 815},
    {31, "SYSTEM", 3104, 495, 3175, 531}, {30, "DISK UTILITY", 3104, 568, 3175, 603}, {29, "PROGRAM PARAMETER", 3104, 639, 3175, 674}};
const float SLID[4][4] = {{1020, 600, 1080, 790}, {1202, 600, 1262, 790}, {1388, 600, 1448, 790}, {1678, 600, 1738, 790}};
const float LCDR[4] = {1940, 506, 2232, 570}, KB[4] = {963, 976, 3962, 1480}, JOY[4] = {213, 1140, 383, 1310}, SLOT[4] = {440, 1380, 900, 1490};
int ledFor(int code, uint8_t leds) {
    const int g1 = 0x40, g2 = 0x80; int g = 0, b = 0;
    switch (code) { case 13: g = g1; b = 0x10; break; case 14: g = g1; b = 0x08; break; case 15: g = g1; b = 0x04; break; case 21: g = g1; b = 0x02; break; case 28: g = g1; b = 0x01; break;
        case 29: g = g2; b = 0x04; break; case 30: g = g2; b = 0x02; break; case 31: g = g2; b = 0x01; break; default: return 0; }
    return (leds & g) && (leds & b);
}
const bool BLACK[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
}

FaceView::FaceView(DSS1Processor& p) : proc(p) {
    img = juce::ImageCache::getFromMemory(BinaryData::faceplate_jpg, BinaryData::faceplate_jpgSize);
    startTimerHz(30);
}
juce::Rectangle<float> FaceView::rel(const float* r) const {
    const float sx = getWidth() / PW, sy = getHeight() / PH;
    return {(r[0] - X0) * sx, (r[1] - Y0) * sy, (r[2] - r[0]) * sx, (r[3] - r[1]) * sy};
}
void FaceView::timerCallback() { v = proc.view(); repaint(); }
void FaceView::paint(juce::Graphics& g) {
    g.drawImage(img, getLocalBounds().toFloat());
    // LEDs on the mode keys
    for (auto& h : PANEL) if (ledFor(h.code, v.leds)) { float r[4] = {h.x0, h.y0, h.x1, h.y1}; auto b = rel(r); g.setColour(juce::Colour(0x88ff3030)); g.fillRoundedRectangle(b, 2); g.setColour(juce::Colour(0xffff5050)); g.drawRoundedRectangle(b, 2, 2); }
    for (auto& [id, t] : touches) if (t.kind == 1) for (auto& h : PANEL) if (h.code == t.id) { float r[4] = {h.x0, h.y0, h.x1, h.y1}; g.setColour(juce::Colour(0x55ffffff)); g.fillRoundedRectangle(rel(r), 2); }
    // the LCD
    auto L = rel(LCDR);
    g.setColour(juce::Colour(0xff9fd7cf)); g.fillRect(L);
    const float cw = L.getWidth() / 121.f, ch = L.getHeight() / 19.f;
    for (int i = 0; i < 40; i++) {
        uint8_t c = (uint8_t)v.lcd[i]; float x0 = L.getX() + ((i % 20) * 6 + 1) * cw, y0 = L.getY() + ((i / 20) * 9 + 1) * ch;
        for (int r = 0; r < 8; r++) {
            int bits = c < 8 ? v.cg[(c & 7) * 8 + r] : (c >= 32 && c < 128 ? dss::LCD_FONT[c - 32][r] : 0);
            if (i == v.cursor && r == 7) bits = 31;
            for (int b = 0; b < 5; b++) { g.setColour(bits & (16 >> b) ? juce::Colour(0xff1c3a40) : juce::Colour(0xff8cc8bf)); g.fillRect(x0 + b * cw, y0 + r * ch, cw * 0.9f, ch * 0.9f); }
        }
    }
    // slider caps
    for (int s = 0; s < 4; s++) {
        auto b = rel(SLID[s]); float val = proc.sliders[s];
        auto cap = juce::Rectangle<float>(b.getX() - b.getWidth() * 0.12f, b.getY() + (1 - val) * b.getHeight() * 0.86f, b.getWidth() * 1.24f, b.getHeight() * 0.14f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe9eaee), cap.getX(), cap.getY(), juce::Colour(0xff7b7f88), cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle(cap, 2);
    }
    // keys held
    auto kb = rel(KB); const float ww = kb.getWidth() / 36.f;
    int w = 0;
    for (int k = 0; k <= 60; k++) {
        bool bl = BLACK[k % 12];
        if (keyDown[k]) { g.setColour(juce::Colour(bl ? 0x8878beff : 0x5550a0ff)); if (bl) g.fillRect(kb.getX() + w * ww - ww * 0.3f, kb.getY(), ww * 0.6f, kb.getHeight() * 0.62f); else g.fillRect(kb.getX() + w * ww, kb.getY() + kb.getHeight() * 0.62f, ww, kb.getHeight() * 0.38f); }
        if (!bl) w++;
    }
    // joystick
    auto j = rel(JOY); g.setColour(juce::Colour(0xff15171a)); g.fillEllipse(j.withSizeKeepingCentre(j.getWidth() * 0.3f, j.getHeight() * 0.3f).translated(joyX * j.getWidth() * 0.3f, -joyY * j.getHeight() * 0.3f));
    // the drive
    if (v.disk) { g.setColour(v.busy ? juce::Colour(0xffffaa30) : juce::Colour(0xaa78c8ff)); g.drawRoundedRectangle(rel(SLOT), 3, 2); }
    if (!proc.romsLoaded()) {
        g.setColour(juce::Colour(0xdd000000)); auto b = getLocalBounds().toFloat().withSizeKeepingCentre(520, 70); g.fillRoundedRectangle(b, 8);
        g.setColour(juce::Colours::white); g.setFont(juce::Font(juce::FontOptions(16.f))); g.drawText("Load your DSS-1 ROMs in SETUP (the zip, or IC12 IC15 IC18 IC19)", b, juce::Justification::centred);
    }
}
int FaceView::pianoKeyAt(juce::Point<float> p) const {
    auto kb = rel(KB); if (!kb.contains(p)) return -1;
    const float ww = kb.getWidth() / 36.f; const float x = p.x - kb.getX();
    int wi = juce::jlimit(0, 35, (int)(x / ww));
    static const int WN[7] = {0, 2, 4, 5, 7, 9, 11};
    int white = (wi / 7) * 12 + WN[wi % 7];
    if (p.y < kb.getY() + kb.getHeight() * 0.62f) {   // black keys sit on the joins
        float f = x / ww - wi;
        if (f < 0.3f && white > 0 && BLACK[(white - 1) % 12]) return white - 1;
        if (f > 0.7f && white < 60 && BLACK[(white + 1) % 12]) return white + 1;
    }
    return juce::jmin(60, white);
}
void FaceView::mouseDown(const juce::MouseEvent& e) {
    const auto p = e.position; Touch t;
    for (auto& h : PANEL) { float r[4] = {h.x0, h.y0, h.x1, h.y1}; if (rel(r).expanded(2).contains(p)) { t.kind = 1; t.id = h.code; proc.with([&](dss::Dss1& d) { d.M.panel[h.code >> 3] &= (uint8_t)~(1 << (h.code & 7)); }); } }
    if (!t.kind) for (int s = 0; s < 4; s++) if (rel(SLID[s]).expanded(6).contains(p)) { t.kind = 2; t.id = s; t.y0 = p.y; t.v0 = proc.sliders[s]; }
    if (!t.kind) { int k = pianoKeyAt(p); if (k >= 0) { t.kind = 3; t.id = k; auto kb = rel(KB); int vel = juce::jlimit(20, 127, (int)(40 + (p.y - kb.getY()) / kb.getHeight() * 100)); keyDown[k] = 1; proc.with([&](dss::Dss1& d) { d.keyDown(k, vel); d.seqRecordNote(k + 36, vel, true); }); } }
    if (!t.kind && rel(JOY).contains(p)) t.kind = 4;
    if (!t.kind && rel(SLOT).contains(p) && onDisk) onDisk();
    touches[e.source.getIndex()] = t; repaint();
}
void FaceView::mouseDrag(const juce::MouseEvent& e) {
    auto it = touches.find(e.source.getIndex()); if (it == touches.end()) return;
    Touch& t = it->second; const auto p = e.position;
    if (t.kind == 2) {
        float h = rel(SLID[t.id]).getHeight(); float val = juce::jlimit(0.f, 1.f, t.v0 - (p.y - t.y0) / h); proc.sliders[t.id] = val;
        if (t.id == 0) proc.volume = val; else proc.with([&](dss::Dss1& d) { d.M.analogIn[t.id + 1] = val; });
    } else if (t.kind == 3) {
        int k = pianoKeyAt(p);
        if (k >= 0 && k != t.id) { int old = t.id; keyDown[old] = 0; keyDown[k] = 1; t.id = k; proc.with([&](dss::Dss1& d) { d.keyUp(old); d.seqRecordNote(old + 36, 0, false); d.keyDown(k, 90); d.seqRecordNote(k + 36, 90, true); }); }
    } else if (t.kind == 4) {
        auto j = rel(JOY); joyX = juce::jlimit(-1.f, 1.f, (p.x - j.getCentreX()) / (j.getWidth() / 2)); joyY = juce::jlimit(-1.f, 1.f, (j.getCentreY() - p.y) / (j.getHeight() / 2));
        proc.with([&](dss::Dss1& d) { d.M.analogIn[0] = 0.5 + joyX / 2; d.M.analogIn[1] = 0.5 + joyY / 2; });
    }
    repaint();
}
void FaceView::mouseUp(const juce::MouseEvent& e) {
    auto it = touches.find(e.source.getIndex()); if (it == touches.end()) return;
    Touch t = it->second; touches.erase(it);
    if (t.kind == 1) proc.with([&](dss::Dss1& d) { d.M.panel[t.id >> 3] |= (uint8_t)(1 << (t.id & 7)); });
    if (t.kind == 3) { keyDown[t.id] = 0; proc.with([&](dss::Dss1& d) { d.keyUp(t.id); d.seqRecordNote(t.id + 36, 0, false); }); }
    if (t.kind == 4) { joyX = joyY = 0; proc.with([&](dss::Dss1& d) { d.M.analogIn[0] = 0.5; d.M.analogIn[1] = 0.5; }); }
    repaint();
}

// ================= the window =================
static const char* RAIL[8] = {"FOLD", "MACHINE", "SOUNDS", "MIXER", "FX", "DISK", "SETUP", "ZOOM"};
static void style(juce::TextButton& b, bool on) {
    b.setColour(juce::TextButton::buttonColourId, on ? juce::Colour(0xff3a74b8) : juce::Colour(0xffd8dae0));
    b.setColour(juce::TextButton::textColourOffId, on ? juce::Colours::white : juce::Colour(0xff1b1d22));
}
DSS1Editor::DSS1Editor(DSS1Processor& p) : AudioProcessorEditor(p), proc(p), face(p) {
    addAndMakeVisible(content);
    content.addAndMakeVisible(face);
    for (auto* c : {&sounds, &mixer, &fx, &disk, &setup}) content.addChildComponent(*c);
    for (int k = 0; k < 8; k++) {
        rail[k].setButtonText(RAIL[k]); style(rail[k], k == 1); addAndMakeVisible(rail[k]);
        rail[k].onClick = [this, k] { if (k == 0) setFold(true); else if (k == 7) loupe.toggle(); else showPage(k - 1); };
    }
    addChildComponent(expand); expand.onClick = [this] { setFold(false); };
    content.addAndMakeVisible(loupe);
    loupe.target = [this]() -> juce::Component* { for (auto* c : {(juce::Component*)&face, (juce::Component*)&sounds, (juce::Component*)&mixer, (juce::Component*)&fx, (juce::Component*)&disk, (juce::Component*)&setup}) if (c->isVisible()) return c; return &face; };
    loupe.onChange = [this](bool on) { style(rail[7], on); };
    face.onDisk = [this] { showPage(1); };
    buildSounds(); buildMixer(); buildFx(); buildDisk(); buildSetup();
    setResizable(true, true);
    const double faceAspect = 2400.0 / 876.0;
    setResizeLimits(700, 260, 2600, 1000);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(faceAspect + 0.075);
    setSize(1290, 438);
    startTimerHz(15);
    if (!proc.romsLoaded()) showPage(5);
}
DSS1Editor::~DSS1Editor() { loupe.setActive(false); }
void DSS1Editor::paint(juce::Graphics& g) { g.fillAll(juce::Colour(0xff1e2127)); }
void DSS1Editor::resized() {
    auto b = getLocalBounds();
    if (folded) { content.setBounds(b); expand.setBounds(b.getRight() - 80, b.getBottom() - 30, 74, 24); }
    else {
        auto r = b.removeFromLeft(juce::jmax(64, b.getWidth() * 7 / 100));
        const int h = r.getHeight() / 8;
        for (int k = 0; k < 8; k++) rail[k].setBounds(r.removeFromTop(h).reduced(3));
        content.setBounds(b);
    }
    auto cb = content.getLocalBounds();
    face.setBounds(cb.withSizeKeepingCentre(juce::jmin(cb.getWidth(), (int)(cb.getHeight() * 2400.0 / 876.0)), juce::jmin(cb.getHeight(), (int)(cb.getWidth() * 876.0 / 2400.0))));
    for (auto* c : {&sounds, &mixer, &fx, &disk, &setup}) c->setBounds(cb);
    loupe.setBounds(cb); loupe.toFront(false);
    layoutSounds(); layoutMixer(); layoutFx(); layoutDisk(); layoutSetup();
}
void DSS1Editor::showPage(int p) {
    page = p; loupe.setActive(false);
    face.setVisible(p == 0); sounds.setVisible(p == 1); mixer.setVisible(p == 2); fx.setVisible(p == 3); disk.setVisible(p == 4); setup.setVisible(p == 5);
    for (int k = 1; k < 7; k++) style(rail[k], k - 1 == p);
    if (p == 3) refreshFx();
    if (p == 1) refreshSounds(true);
}
void DSS1Editor::setFold(bool f) {
    folded = f; for (auto& r : rail) r.setVisible(!f); expand.setVisible(f);
    if (f) showPage(0);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(2400.0 / 876.0 + (f ? 0 : 0.075));
    setSize(f ? (int)(getHeight() * 2400.0 / 876.0) : (int)(getHeight() * (2400.0 / 876.0 + 0.075)), getHeight());
    resized();
}

// ---- sounds: what is playing and where it comes from; the programs, the systems on the disk, the multisounds ----
static const char* SYSDESC[4] = {"analog waves", "keys, bells, mallets", "strings, pads, choirs", "bass, leads, drums, fx"};
static juce::String trimmed(const char* s, int n) { return juce::String(s, (size_t)n).trimEnd(); }
void DSS1Editor::buildSounds() {
    snPrev.setButtonText(juce::String::fromUTF8("\xe2\x97\x80")); snNext.setButtonText(juce::String::fromUTF8("\xe2\x96\xb6"));
    auto step = [this](int d) { int cur = -1; char t[41] = {}; proc.with([&](dss::Dss1& m) { m.M.lcd.text(t); }); char c; int n;
        if (std::sscanf(t, "SYS%c P%d", &c, &n) == 2) cur = n - 1; proc.with([&](dss::Dss1& m) { m.selectProgram(cur < 0 ? 0 : cur + d); }); };
    snPrev.onClick = [step] { step(-1); }; snNext.onClick = [step] { step(1); };
    for (auto* c : {&snPrev, &snNext}) sounds.addAndMakeVisible(*c);
    snCur.setJustificationType(juce::Justification::centred); snCur.setColour(juce::Label::backgroundColourId, juce::Colour(0xff9fd7cf)); snCur.setColour(juce::Label::textColourId, juce::Colour(0xff18323a));
    snCur.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 20.f, juce::Font::bold)));
    for (auto* l : {&snWhere, &snSysNote, &snMs}) { l->setColour(juce::Label::textColourId, juce::Colour(0xffd8dae0)); l->setJustificationType(juce::Justification::topLeft); l->setFont(juce::Font(juce::FontOptions(13.f))); }
    for (auto* l : {&snProgHead, &snMsHead}) { l->setColour(juce::Label::textColourId, juce::Colour(0xff9aa3b2)); l->setFont(juce::Font(juce::FontOptions(12.f, juce::Font::bold))); }
    snMsHead.setText("MULTISOUNDS IN MEMORY (the raw sounds the programs use; lit: the ones this program plays)", juce::dontSendNotification);
    for (auto* l : {&snCur, &snWhere, &snSysNote, &snMs, &snMsHead, &snProgHead}) sounds.addAndMakeVisible(*l);
    for (int i = 0; i < 32; i++) {
        snProg[i].onClick = [this, i] { proc.with([&](dss::Dss1& m) { m.selectProgram(i); }); };
        sounds.addAndMakeVisible(snProg[i]);
    }
    for (int i = 0; i < 8; i++) {
        snSys[i].onClick = [this, i] {
            if (snSysN == 0) { proc.insertPresets(); refreshSounds(true); return; }   // no disk: the button puts the presets in
            int L = snSysLetter[i]; proc.with([&](dss::Dss1& m) { m.loadSystem(L); }); refreshSounds(true); };
        sounds.addChildComponent(snSys[i]);
    }
}
void DSS1Editor::layoutSounds() {
    auto b = sounds.getLocalBounds().reduced(8);
    const int H = b.getHeight();
    auto top = b.removeFromTop(juce::jmax(30, H * 12 / 100));
    snPrev.setBounds(top.removeFromLeft(top.getHeight() * 2).reduced(2)); snNext.setBounds(top.removeFromRight(top.getHeight() * 2).reduced(2)); snCur.setBounds(top.reduced(4, 2));
    snWhere.setBounds(b.removeFromTop(juce::jmax(30, H * 11 / 100)));
    snProgHead.setBounds(b.removeFromTop(16));
    auto g = b.removeFromTop(juce::jmax(100, H * 40 / 100));
    const int rw = g.getWidth() / 8, rh = g.getHeight() / 4;
    for (int i = 0; i < 32; i++) snProg[i].setBounds(juce::Rectangle<int>(g.getX() + (i % 8) * rw, g.getY() + (i / 8) * rh, rw, rh).reduced(2));
    b.removeFromTop(4);
    auto sy = b.removeFromTop(juce::jmax(30, H * 12 / 100));
    const int sw = juce::jmin(220, sy.getWidth() / 5);
    for (int i = 0; i < 8; i++) snSys[i].setBounds(juce::Rectangle<int>(sy.getX() + i * sw, sy.getY(), sw, sy.getHeight()).reduced(2));
    snSysNote.setBounds(sy.withTrimmedLeft(sw * juce::jmax(1, snSysN)).reduced(6, 0));
    snMsHead.setBounds(b.removeFromTop(16)); snMs.setBounds(b);
}
void DSS1Editor::refreshSounds(bool force) {
    char t[41] = {}; char names[32][9] = {}; char ms[64][9] = {}; int msN = 0, seq = 0, used0 = -1, used1 = -1, ldState = 0; bool diskIn = false, sysLed = false; std::vector<std::string> spg;
    proc.with([&](dss::Dss1& d) {
        d.M.lcd.text(t); std::memcpy(names, d.progNames, sizeof names); msN = juce::jmax(0, d.msCount); std::memcpy(ms, d.msNames, sizeof ms); seq = d.namesSeq;
        if (d.progValid) { used0 = d.prog[60]; used1 = d.prog[61]; }
        ldState = d.ld.state; diskIn = d.M.disk.present; sysLed = d.systemLed();
        if (diskIn) { dss::DiskFs fs(d.M.disk.data); for (auto& f : fs.list()) if (f.ext == "SPG") spg.push_back(f.name); }
    });
    // what the LCD says is playing
    char sys = 0; int prog = -1; juce::String name; bool host = false;
    { char c; int n; if (std::sscanf(t, "SYS%c P%d", &c, &n) == 2) { sys = c; prog = n - 1; const char* k = std::strchr(t, ':'); if (k && k < t + 20) name = juce::String(k + 1, (size_t)(t + 20 - k - 1)).trim(); }
      else if (std::strncmp(t, "PLAY SOUND:", 11) == 0) { host = true; name = juce::String(t + 11, 9).trim(); } }
    if (sys && sys != snLastSys) { snLastSys = sys; proc.with([&](dss::Dss1& d) { d.requestNames(); }); }
    if (snNamesSeq < 0) { snNamesSeq = 0; proc.with([&](dss::Dss1& d) { d.requestNames(); }); }
    juce::String key = juce::String(t, 20) + juce::String(seq) + juce::String(used0) + juce::String(used1) + juce::String(ldState ? 1 : 0) + juce::String((int)diskIn) + juce::String((int)spg.size()) + proc.diskName;
    if (!force && key == snKey) return; snKey = key;
    const bool omega = proc.diskName == "Omega presets";
    // where it comes from
    juce::String w;
    if (ldState && ldState < 10) w = "Loading a system from the disk into the machine's memory... (about 10 seconds)";
    else if (host) w = name + juce::String::fromUTF8(" \xe2\x80\x94 made here (random or sent by SysEx), not stored in the machine. To keep it, write it to a program on the machine and save the system to disk.");
    else if (sys) {
        juce::String ds = omega && sys >= 'A' && sys <= 'D' ? juce::String(" (") + SYSDESC[sys - 'A'] + ")" : juce::String();
        w = "From system " + juce::String::charToString(sys) + ds + ", in the machine's memory" + (diskIn ? ", loaded from the disk " + (proc.diskName.isNotEmpty() ? juce::String::fromUTF8("\xe2\x80\x9c") + proc.diskName + juce::String::fromUTF8("\xe2\x80\x9d") : juce::String("in the drive")) : juce::String());
        auto m0 = used0 >= 0 && used0 < msN ? trimmed(ms[used0], 8) : juce::String(), m1 = used1 >= 0 && used1 < msN ? trimmed(ms[used1], 8) : juce::String();
        if (m0.isNotEmpty()) w += juce::String::fromUTF8(" \xc2\xb7 plays multisound") + (m1.isNotEmpty() && m1 != m0 ? "s " + m0 + " + " + m1 : " " + m0);
        w += ".";
    } else w = sysLed ? "The machine is in SYSTEM mode: load a system below, or tap a program (that goes back to PLAY)." : "The machine is in an edit or utility mode: tap a program to go back to playing.";
    snWhere.setText(w, juce::dontSendNotification);
    snCur.setText(host ? name : sys ? juce::String::charToString(sys) + "  " + juce::String(prog + 1).paddedLeft('0', 2) + "  " + name : juce::String::fromUTF8("\xe2\x80\x94"), juce::dontSendNotification);
    snProgHead.setText(sys ? "PROGRAMS IN MEMORY (SYSTEM " + juce::String::charToString(sys) + ")  -S soft, -B bright, -W wide: variations of the sound with that name" : juce::String("PROGRAMS IN MEMORY"), juce::dontSendNotification);
    for (int i = 0; i < 32; i++) {
        auto n = trimmed(names[i], 8);
        snProg[i].setButtonText(juce::String(i + 1).paddedLeft('0', 2) + " " + (n.isEmpty() ? juce::String::fromUTF8("\xc2\xb7") : n));
        style(snProg[i], !host && sys && prog == i);
    }
    // the systems on the disk (SYS1.SPG is A, SYS2 B ...)
    snSysN = 0;
    for (auto& f : spg) { int k = 0; if (std::sscanf(f.c_str(), "SYS%d", &k) == 1 && k >= 1 && k <= 26 && snSysN < 8) snSysLetter[snSysN++] = k - 1; }
    std::sort(snSysLetter, snSysLetter + snSysN);
    for (int i = 0; i < 8; i++) {
        bool show = i < snSysN || (i == 0 && !diskIn); snSys[i].setVisible(show); if (!show) continue;
        if (!diskIn) { snSys[i].setButtonText("Put in the Omega presets disk"); style(snSys[i], true); snSys[i].setEnabled(true); continue; }
        int L = snSysLetter[i]; juce::String txt = "System " + juce::String::charToString((juce::juce_wchar)('A' + L)); if (omega && L < 4) txt += ": " + juce::String(SYSDESC[L]);
        snSys[i].setButtonText(txt); style(snSys[i], sys == 'A' + L); snSys[i].setEnabled(!(ldState && ldState < 10));
    }
    snSysNote.setText(!diskIn ? "or your own disk image on DISK" : snSysN ? "Loading a system replaces all 32 programs and the multisounds in memory (as SYSTEM 1 does on the machine)." : "No systems on this disk: load its programs or multisounds on the machine (SYSTEM 4 / 5 / 7).", juce::dontSendNotification);
    juce::String m; for (int i = 0; i < msN; i++) m += (i == used0 || i == used1 ? "[" : "") + juce::String(i + 1) + " " + trimmed(ms[i], 8) + (i == used0 || i == used1 ? "]" : "") + "    ";
    snMs.setText(msN ? m : juce::String("not known yet (load a system)"), juce::dontSendNotification);
    layoutSounds();
}

// ---- mixer: a strip per voice and the master ----
static void knobStyle(juce::Slider& s, double lo, double hi, double v) { s.setSliderStyle(juce::Slider::RotaryVerticalDrag); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 46, 14); s.setRange(lo, hi, 0.01); s.setValue(v, juce::dontSendNotification); s.setDoubleClickReturnValue(true, v); }
void DSS1Editor::buildMixer() {
    for (int v = 0; v < 9; v++) {
        stripName[v].setText(v < 8 ? "VOICE " + juce::String(v + 1) : "MASTER", juce::dontSendNotification); stripName[v].setJustificationType(juce::Justification::centred); mixer.addAndMakeVisible(stripName[v]);
        vol[v].setSliderStyle(juce::Slider::LinearBarVertical); vol[v].setRange(0, 1.25, 0.01); vol[v].setValue(v < 8 ? 0.8 : 0.85, juce::dontSendNotification); vol[v].setDoubleClickReturnValue(true, 0.8); mixer.addAndMakeVisible(vol[v]);
        vol[v].onValueChange = [this, v] { float x = (float)vol[v].getValue(); proc.with([&](dss::Dss1& d) { if (v < 8) d.vol[v] = x; else d.master = x; }); if (v == 8) proc.volume = std::sqrt(x / 1.2f); };
        if (v == 8) break;
        knobStyle(pan[v], -1, 1, (v - 3.5) / 3.5 * 0.6); knobStyle(rev[v], 0, 1, 0.15); knobStyle(dly[v], 0, 1, 0);
        for (auto* s : {&pan[v], &rev[v], &dly[v]}) mixer.addAndMakeVisible(*s);
        pan[v].onValueChange = [this, v] { float x = (float)pan[v].getValue(); proc.with([&](dss::Dss1& d) { d.pan[v] = x; }); };
        rev[v].onValueChange = [this, v] { float x = (float)rev[v].getValue(); proc.with([&](dss::Dss1& d) { d.rev[v] = x; }); };
        dly[v].onValueChange = [this, v] { float x = (float)dly[v].getValue(); proc.with([&](dss::Dss1& d) { d.dly[v] = x; }); };
        mute[v].setButtonText("M"); solo[v].setButtonText("S"); mute[v].setClickingTogglesState(true); solo[v].setClickingTogglesState(true);
        mute[v].onClick = [this, v] { bool on = mute[v].getToggleState(); proc.with([&](dss::Dss1& d) { d.mute[v] = on; }); };
        solo[v].onClick = [this, v] { bool on = solo[v].getToggleState(); proc.with([&](dss::Dss1& d) { d.solo[v] = on; }); };
        mixer.addAndMakeVisible(mute[v]); mixer.addAndMakeVisible(solo[v]);
    }
    knobStyle(ddlRet, 0, 1.5, 1); knobStyle(rackRet, 0, 1.5, 0.8);
    ddlRet.onValueChange = [this] { float x = (float)ddlRet.getValue(); proc.with([&](dss::Dss1& d) { d.machineFx = x; }); };
    rackRet.onValueChange = [this] { float x = (float)rackRet.getValue(); proc.with([&](dss::Dss1& d) { d.rackRet = x; }); };
    mixIn.setClickingTogglesState(true); mixIn.setToggleState(true, juce::dontSendNotification);
    mixIn.onClick = [this] { bool on = mixIn.getToggleState(); proc.with([&](dss::Dss1& d) { d.foldMixer = on; }); };
    for (auto* c : {(juce::Component*)&ddlRet, (juce::Component*)&rackRet, (juce::Component*)&mixIn}) mixer.addAndMakeVisible(*c);
}
void DSS1Editor::layoutMixer() {
    auto b = mixer.getLocalBounds().reduced(6); const int w = b.getWidth() / 9;
    for (int v = 0; v < 9; v++) {
        auto s = b.removeFromLeft(w).reduced(2);
        stripName[v].setBounds(s.removeFromTop(18));
        if (v < 8) {
            auto r = s.removeFromTop(22); mute[v].setBounds(r.removeFromLeft(r.getWidth() / 2).reduced(1)); solo[v].setBounds(r.reduced(1));
            for (auto* k : {&pan[v], &rev[v], &dly[v]}) k->setBounds(s.removeFromTop(juce::jmin(62, s.getHeight() / 5)));
        } else {
            mixIn.setBounds(s.removeFromTop(22).reduced(1));
            ddlRet.setBounds(s.removeFromTop(juce::jmin(62, s.getHeight() / 4))); rackRet.setBounds(s.removeFromTop(juce::jmin(62, s.getHeight() / 3)));
        }
        vol[v].setBounds(s.withSizeKeepingCentre(juce::jmin(30, s.getWidth()), s.getHeight()));
    }
}

// ---- fx: the rack's four slots ----
void DSS1Editor::buildFx() {
    for (int i = 0; i < 4; i++) {
        fx.addAndMakeVisible(slotType[i]); fx.addAndMakeVisible(slotBypass[i]); fx.addAndMakeVisible(slotPar[i]);
        slotBypass[i].setButtonText("BYPASS"); slotPar[i].setButtonText("ON THE SEND");
        slotType[i].onClick = [this, i] {
            juce::PopupMenu m; int n; const auto* T = xrack::unitTypes(n);
            m.addItem(1, "(empty)"); for (int k = 0; k < n; k++) m.addItem(k + 2, T[k].name);
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&slotType[i]), [this, i](int r) { if (r <= 0) return; proc.with([&](dss::Dss1& d) { d.R.setType(i, r - 2); }); refreshFx(); });
        };
        slotBypass[i].onClick = [this, i] { proc.with([&](dss::Dss1& d) { d.R.slot[i].bypass = !d.R.slot[i].bypass; }); refreshFx(); };
        slotPar[i].onClick = [this, i] { proc.with([&](dss::Dss1& d) { d.R.slot[i].parallel = !d.R.slot[i].parallel; }); refreshFx(); };
        for (int p = 0; p < 8; p++) {
            auto& s = slotParam[i][p]; s.setSliderStyle(juce::Slider::RotaryVerticalDrag); s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 14);
            fx.addChildComponent(s); fx.addChildComponent(slotParamName[i][p]); slotParamName[i][p].setJustificationType(juce::Justification::centred); slotParamName[i][p].setFont(juce::Font(juce::FontOptions(11.f)));
            s.onValueChange = [this, i, p] { double v = slotParam[i][p].getValue(); proc.with([&](dss::Dss1& d) { d.R.setParam(i, p, v); }); };
        }
    }
    fx.addAndMakeVisible(rndFx);
    rndFx.onClick = [this] { proc.with([&](dss::Dss1& d) { d.randomFx((uint32_t)juce::Random::getSystemRandom().nextInt() | 1); }); refreshFx(); };
}
void DSS1Editor::refreshFx() {
    proc.with([&](dss::Dss1& d) {
        for (int i = 0; i < 4; i++) {
            auto& s = d.R.slot[i];
            slotType[i].setButtonText("Slot " + juce::String(i + 1) + ": " + (s.spec ? juce::String(s.spec->name) : juce::String("empty")));
            style(slotBypass[i], s.bypass); style(slotPar[i], s.parallel);
            for (int p = 0; p < 8; p++) {
                bool show = s.spec && p < (int)s.spec->params.size();
                slotParam[i][p].setVisible(show); slotParamName[i][p].setVisible(show);
                if (!show) continue;
                const auto& pd = s.spec->params[(size_t)p];
                double lo = pd.choices.empty() ? pd.min : pd.choices.front().value, hi = pd.choices.empty() ? pd.max : pd.choices.back().value;
                if (hi <= lo) hi = lo + 1;
                slotParam[i][p].setRange(lo, hi, pd.choices.empty() ? (pd.step > 0 ? pd.step : 0) : 1);
                slotParam[i][p].setValue(s.vals[(size_t)p], juce::dontSendNotification);
                slotParamName[i][p].setText(pd.name, juce::dontSendNotification);
            }
        }
    });
}
void DSS1Editor::layoutFx() {
    auto b = fx.getLocalBounds().reduced(6);
    rndFx.setBounds(b.removeFromTop(26).removeFromLeft(180));
    const int h = b.getHeight() / 4;
    for (int i = 0; i < 4; i++) {
        auto r = b.removeFromTop(h).reduced(0, 2);
        auto l = r.removeFromLeft(240); slotType[i].setBounds(l.removeFromTop(l.getHeight() / 2).reduced(1));
        slotBypass[i].setBounds(l.removeFromLeft(l.getWidth() / 2).reduced(1)); slotPar[i].setBounds(l.reduced(1));
        const int w = r.getWidth() / 8;
        for (int p = 0; p < 8; p++) { auto c = r.removeFromLeft(w); slotParamName[i][p].setBounds(c.removeFromTop(13)); slotParam[i][p].setBounds(c); }
    }
}

// ---- disk, SysEx, MIDI files, random ----
void DSS1Editor::buildDisk() {
    for (auto* c : {&dIns, &dPre, &dBlank, &dEject, &dSave, &dSaveH, &dProt, &xSend, &xSave, &mIn, &mOut, &sPlay, &rndSound}) disk.addAndMakeVisible(*c);
    disk.addAndMakeVisible(dInfo); disk.addAndMakeVisible(sInfo);
    auto openFile = [this](const juce::String& pat, std::function<void(const juce::File&)> then) {
        chooser = std::make_unique<juce::FileChooser>("Choose a file", juce::File(), pat);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [then](const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) then(fc.getResult()); });
    };
    auto saveFile = [this](const juce::String& name, std::function<void(const juce::File&)> then) {
        chooser = std::make_unique<juce::FileChooser>("Save", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(name));
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [then](const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) then(fc.getResult()); });
    };
    dIns.onClick = [this, openFile] { openFile("*.img;*.dd;*.dsk;*.hfe;*.ima", [this](const juce::File& f) { juce::MemoryBlock mb; f.loadFileAsData(mb); std::vector<uint8_t> img; bool ok = dss::loadDiskFile((const uint8_t*)mb.getData(), mb.getSize(), img); if (ok) { proc.with([&](dss::Dss1& d) { d.M.disk.insert(img.data(), img.size()); }); proc.diskName = f.getFileNameWithoutExtension(); } dInfo.setText(ok ? "Disk in: " + f.getFileName() : "Not a DSS-1 disk image", juce::dontSendNotification); }); };
    dPre.onClick = [this] { proc.insertPresets(); dInfo.setText("Omega presets disk in: pick a system on SOUNDS (or SYSTEM, 1, ENTER, YES on the machine)", juce::dontSendNotification); };
    dBlank.onClick = [this] { proc.with([&](dss::Dss1& d) { d.M.disk.insertBlank(); }); dInfo.setText("Blank disk in: format it with DISK UTILITY 0", juce::dontSendNotification); };
    dEject.onClick = [this] { proc.with([&](dss::Dss1& d) { d.M.disk.eject(); }); dInfo.setText("No disk", juce::dontSendNotification); };
    dProt.setClickingTogglesState(true); dProt.onClick = [this] { bool on = dProt.getToggleState(); proc.with([&](dss::Dss1& d) { d.M.disk.writeProtect = on; }); };
    auto saveDisk = [this, saveFile](bool hfe) { saveFile(hfe ? "dss1-disk.hfe" : "dss1-disk.img", [this, hfe](const juce::File& f) { std::vector<uint8_t> v; proc.with([&](dss::Dss1& d) { if (d.M.disk.present) { v = hfe ? dss::hfe::write(d.M.disk.data) : d.M.disk.data; d.M.disk.dirty = false; } }); if (!v.empty()) f.replaceWithData(v.data(), v.size()); }); };
    dSave.onClick = [saveDisk] { saveDisk(false); }; dSaveH.onClick = [saveDisk] { saveDisk(true); };
    xSend.onClick = [this, openFile] { openFile("*.syx", [this](const juce::File& f) { juce::MemoryBlock mb; f.loadFileAsData(mb); proc.with([&](dss::Dss1& d) { d.sendSysexStream((const uint8_t*)mb.getData(), mb.getSize()); }); sInfo.setText("Sending " + f.getFileName(), juce::dontSendNotification); }); };
    xSave.onClick = [this, saveFile] { saveFile("dss1-dump.syx", [this](const juce::File& f) { std::vector<uint8_t> v; proc.with([&](dss::Dss1& d) { for (auto& m : d.sxCaptured) v.insert(v.end(), m.begin(), m.end()); d.sxCaptured.clear(); }); f.replaceWithData(v.data(), v.size()); }); };
    mIn.onClick = [this, openFile] { openFile("*.mid;*.midi", [this](const juce::File& f) { juce::MemoryBlock mb; f.loadFileAsData(mb); int n = 0; proc.with([&](dss::Dss1& d) { n = d.importMidi((const uint8_t*)mb.getData(), mb.getSize()); }); sInfo.setText(n ? "MIDI file in: " + juce::String(n) + " patterns" : "No notes in that file", juce::dontSendNotification); }); };
    mOut.onClick = [this, saveFile] { saveFile("dss1-pattern.mid", [this](const juce::File& f) { std::vector<uint8_t> v; proc.with([&](dss::Dss1& d) { v = d.exportMidi(true); }); f.replaceWithData(v.data(), v.size()); }); };
    sPlay.onClick = [this] { proc.with([&](dss::Dss1& d) { if (d.seq.playing) d.seqStop(); else d.seqStart(); }); };
    rndSound.onClick = [this] { proc.with([&](dss::Dss1& d) { d.randomSound((uint32_t)juce::Random::getSystemRandom().nextInt() | 1, 16); }); sInfo.setText("New random sound: the machine is playing it (PLAY SOUND:RANDOM..)", juce::dontSendNotification); };
}
void DSS1Editor::layoutDisk() {
    auto b = disk.getLocalBounds().reduced(8);
    auto row = [&](std::initializer_list<juce::Component*> cs) { auto r = b.removeFromTop(34); const int w = r.getWidth() / (int)cs.size(); for (auto* c : cs) c->setBounds(r.removeFromLeft(w).reduced(2)); b.removeFromTop(4); };
    row({&dIns, &dPre, &dBlank, &dEject}); row({&dSave, &dSaveH, &dProt});
    dInfo.setBounds(b.removeFromTop(24)); b.removeFromTop(8);
    row({&xSend, &xSave}); row({&mIn, &mOut, &sPlay, &rndSound});
    sInfo.setBounds(b.removeFromTop(24));
}

// ---- setup: ROMs, OS version, reset, MIDI channel ----
void DSS1Editor::buildSetup() {
    for (auto* c : {&uRoms, &uReset, &uChDn, &uChUp}) setup.addAndMakeVisible(*c);
    setup.addAndMakeVisible(uInfo); setup.addAndMakeVisible(uCh);
    for (auto& v : uVer) setup.addChildComponent(v);
    uRoms.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser>("Your DSS-1 ROMs: the zip, or IC12 IC15 IC18 IC19", juce::File(), "*");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& fc) { if (fc.getResults().isEmpty()) return; uInfo.setText(proc.loadRomFiles(fc.getResults()), juce::dontSendNotification); timerCallback(); });
    };
    uReset.onClick = [this] { proc.with([&](dss::Dss1& d) { d.M.reset(); }); };
    uChDn.onClick = [this] { proc.with([&](dss::Dss1& d) { d.midiCh = (d.midiCh + 15) & 15; }); };
    uChUp.onClick = [this] { proc.with([&](dss::Dss1& d) { d.midiCh = (d.midiCh + 1) & 15; }); };
    uInfo.setText("The DSS-1's own firmware runs here. Its ROMs are yours: they stay in your user folder (Omega DSS-1), never in the plugin.", juce::dontSendNotification);
}
void DSS1Editor::layoutSetup() {
    auto b = setup.getLocalBounds().reduced(8);
    uRoms.setBounds(b.removeFromTop(40).removeFromLeft(320)); b.removeFromTop(6);
    auto r = b.removeFromTop(32); for (auto& v : uVer) v.setBounds(r.removeFromLeft(110).reduced(2));
    b.removeFromTop(6); uInfo.setBounds(b.removeFromTop(40));
    r = b.removeFromTop(32); uReset.setBounds(r.removeFromLeft(180).reduced(2)); r.removeFromLeft(20); uCh.setBounds(r.removeFromLeft(150)); uChDn.setBounds(r.removeFromLeft(40).reduced(2)); uChUp.setBounds(r.removeFromLeft(40).reduced(2));
}

void DSS1Editor::timerCallback() {
    for (int i = 0; i < 3; i++) {
        bool show = i < proc.versions.size(); uVer[i].setVisible(show);
        if (show) { auto v = proc.versions[i]; uVer[i].setButtonText("OS " + v.substring(0, 1) + "." + v.substring(1)); style(uVer[i], v == proc.currentVersion); uVer[i].onClick = [this, v] { proc.useVersion(v); }; }
    }
    if (page == 1) refreshSounds(false);
    int ch = 0; proc.with([&](dss::Dss1& d) { ch = d.midiCh; }); uCh.setText("MIDI channel " + juce::String(ch + 1), juce::dontSendNotification);
}
