#include "S20Editor.h"
#include "S20Layout.h"
#include "BinaryData.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace s20plug {

static constexpr int FACE_W = s20::FACE_W, FACE_H = s20::FACE_H;

// computer keyboard -> panel keys (several codes may map to one key)
struct KeyMapEntry { int code; int key; };
static const KeyMapEntry KEYMAP[] = {
    {'1', 0}, {'2', 1}, {'3', 2}, {'4', 3}, {'5', 4}, {'6', 5}, {'7', 6}, {'8', 7},
    {'q', 8}, {'w', 9}, {'e', 10}, {'r', 11}, {'t', 12}, {'y', 13}, {'u', 14}, {'i', 15},
    {'a', S20K_REC}, {'s', S20K_ERASE}, {'d', S20K_HOLD}, {'f', S20K_STOP}, {'g', S20K_ALLSTOP}, {'h', S20K_REVERSE},
    {'j', S20K_SEQ}, {'k', S20K_EDIT}, {'l', S20K_TAP},
    {'z', S20K_COARSE}, {'x', S20K_MINUS}, {'c', S20K_PLUS}, {'-', S20K_MINUS}, {'=', S20K_PLUS},
    {0x10000001, S20K_UP}, {0x10000002, S20K_DOWN}, {0x10000003, S20K_LEFT}, {0x10000004, S20K_RIGHT},   // replaced at start-up
};

juce::String S20Editor::keyHelp() {
    return "Mouse: click a key to press it (held while the button is down). Shift-click or right-click latches a key down "
           "(click again to release) so you can play combinations such as HOLD/LOOP + bank, STOP + bank or REC + bank.\n"
           "Knobs: drag up / down, mouse wheel, double-click for the default.\n\n"
           "Computer keyboard:\n"
           "  1 2 3 4 5 6 7 8  = BANK 1-8\n"
           "  Q W E R T Y U I  = BANK 9-16\n"
           "  A REC   S ERASE   D HOLD/LOOP   F STOP   G ALL STOP\n"
           "  H REVERSE   J SEQ   K EDIT   L TAP\n"
           "  Z COARSE   X or -  = [-]   C or =  = [+]\n"
           "  Arrow keys = cursor UP / DOWN / LEFT / RIGHT\n"
           "Several keys can be held at once (e.g. D then 3 = HOLD/LOOP + bank 3).\n\n"
           "Drop a .img floppy image on the window to add it to the disk box, or an audio file to put it on the disk.";
}

static int mappedCode(const KeyMapEntry& e) {
    switch (e.code) {
        case 0x10000001: return juce::KeyPress::upKey;
        case 0x10000002: return juce::KeyPress::downKey;
        case 0x10000003: return juce::KeyPress::leftKey;
        case 0x10000004: return juce::KeyPress::rightKey;
        default: return e.code;
    }
}

S20Editor::S20Editor(S20Processor& p) : AudioProcessorEditor(p), proc(p) {
    face = juce::ImageCache::getFromMemory(BinaryData::faceplate_jpg, BinaryData::faceplate_jpgSize);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);

    auto styleBtn = [this](juce::Button& b, const juce::String& tip) {
        addAndMakeVisible(b); b.setTooltip(tip); b.setWantsKeyboardFocus(false);
    };
    styleBtn(powerBtn, "STANDBY / ON: power on boots the S20 (memory cleared; an ALL file on the disk in the drive autoloads)");
    powerBtn.setClickingTogglesState(false);
    powerBtn.onClick = [this] { proc.setPower(!proc.isPowered()); refreshStrip(); };
    styleBtn(diskBtn, "The disk box: new blank disks, .img files, audio files onto the disk, export");
    diskBtn.onClick = [this] { diskMenu(); };
    styleBtn(ejectBtn, "Eject the disk (it stays in the disk box)");
    ejectBtn.onClick = [this] { proc.ejectDisk(); refreshStrip(); };
    styleBtn(helpBtn, keyHelp());
    helpBtn.onClick = [] { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "The S20: keys", keyHelp()); };
    styleBtn(protectTgl, "The disk's write-protect tab");
    protectTgl.onClick = [this] { proc.setProtect(protectTgl.getToggleState()); refreshStrip(); };
    styleBtn(fastTgl, "Disk access at once instead of at the real drive's speed");
    fastTgl.onClick = [this] { proc.setFastDisk(fastTgl.getToggleState()); };
    styleBtn(keepTgl, "Save the S20's memory (samples, settings, sequence) in the project / plugin state");
    keepTgl.onClick = [this] { proc.keepMemory = keepTgl.getToggleState(); };
    styleBtn(monitorTgl, "Hear the input through the output (the real S20 has no input monitoring)");
    monitorTgl.onClick = [this] { proc.monitorInput = monitorTgl.getToggleState(); };

    addAndMakeVisible(simmLbl); simmLbl.setText("SIMM", juce::dontSendNotification); simmLbl.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(simmBox);
    simmBox.addItem("No SIMM (14 s)", 1); simmBox.addItem("4 MB (79.5 s)", 2); simmBox.addItem("16 MB (262 s)", 3);
    simmBox.setTooltip("Memory expansion. Changing it restarts the S20 (memory is cleared)");
    simmBox.setWantsKeyboardFocus(false);
    simmBox.onChange = [this] {
        const int mb = simmBox.getSelectedId() == 1 ? 0 : simmBox.getSelectedId() == 2 ? 4 : 16;
        if (mb != proc.simm()) proc.setSimm(mb);
    };
    addAndMakeVisible(diskSel);
    diskSel.setTooltip("Disks in the box: pick one to insert it");
    diskSel.setWantsKeyboardFocus(false);
    diskSel.onChange = [this] {
        const int i = diskSel.getSelectedId() - 1;
        if (i >= 0 && i != proc.insertedDisk()) proc.insertDisk(i);
        refreshStrip();
    };
    addAndMakeVisible(statusLbl);
    statusLbl.setJustificationType(juce::Justification::centredLeft);
    statusLbl.setColour(juce::Label::textColourId, juce::Colour(0xffd8d4c8));

    setResizable(true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio((double) FACE_W / (FACE_H + STRIP_H));
    setResizeLimits(637, (637 * (FACE_H + STRIP_H)) / FACE_W, 2548, (2548 * (FACE_H + STRIP_H)) / FACE_W);
    setSize(1000, (1000 * (FACE_H + STRIP_H)) / FACE_W);
    refreshStrip();
    startTimerHz(30);
#if JucePlugin_Build_Standalone
    // the standalone app mutes the input by default against feedback; the S20 never sends its input to the output
    // (unless "Monitor input" is ticked), and sampling needs it
    if (juce::JUCEApplicationBase::isStandaloneApp())
        if (auto* h = juce::StandalonePluginHolder::getInstance()) h->getMuteInputValue().setValue(false);
#endif
}

S20Editor::~S20Editor() {
    stopTimer();
    for (int k = 0; k < S20K_COUNT; ++k) if (held[(size_t) k]) proc.keyEvent(k, false);
}

/* ---------------- layout ---------------- */
void S20Editor::resized() {
    const float s = scale();
    auto R = [s](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h).transformedBy(juce::AffineTransform::scale(s)).toNearestInt(); };
    const float y1 = FACE_H + 8, y2 = FACE_H + 52, h = 36;
    powerBtn.setBounds(R(14, y1, 110, h));
    simmLbl.setBounds(R(130, y1, 60, h));
    simmBox.setBounds(R(194, y1, 170, h));
    fastTgl.setBounds(R(380, y1, 130, h));
    keepTgl.setBounds(R(512, y1, 280, h));
    monitorTgl.setBounds(R(794, y1, 170, h));
    helpBtn.setBounds(R(1220, y1, 40, h));
    driveSlot = { 14, y2, 110, h };
    diskSel.setBounds(R(132, y2, 300, h));
    diskBtn.setBounds(R(438, y2, 130, h));
    ejectBtn.setBounds(R(574, y2, 80, h));
    protectTgl.setBounds(R(662, y2, 150, h));
    statusLbl.setBounds(R(816, y2, 450, h));
    statusLbl.setText(statusLbl.getText(), juce::dontSendNotification);
    const auto f = juce::FontOptions(15.f * s * 1.25f);
    statusLbl.setFont(juce::Font(f)); simmLbl.setFont(juce::Font(f));
}

void S20Editor::refreshStrip() {
    const bool on = proc.isPowered();
    powerBtn.setButtonText(on ? "POWER: ON" : "POWER: OFF");
    powerBtn.setColour(juce::TextButton::buttonColourId, on ? juce::Colour(0xff3c6e3c) : juce::Colour(0xff5a2a2a));
    simmBox.setSelectedId(proc.simm() == 0 ? 1 : proc.simm() == 4 ? 2 : 3, juce::dontSendNotification);
    fastTgl.setToggleState(proc.fastDisk(), juce::dontSendNotification);
    keepTgl.setToggleState(proc.keepMemory.load(), juce::dontSendNotification);
    monitorTgl.setToggleState(proc.monitorInput.load(), juce::dontSendNotification);
    diskSel.clear(juce::dontSendNotification);
    const int n = proc.numDisks(), ins = proc.insertedDisk();
    for (int i = 0; i < n; ++i) {
        const auto d = proc.diskInfo(i);
        diskSel.addItem(d.name + (d.image.getSize() == IMG_2HD ? "  [2HD]" : "  [2DD]"), i + 1);
    }
    diskSel.setTextWhenNothingSelected(n ? "(drive empty: pick a disk)" : "(no disks: Disk box... > New blank disk)");
    if (ins >= 0) diskSel.setSelectedId(ins + 1, juce::dontSendNotification);
    protectTgl.setEnabled(ins >= 0); ejectBtn.setEnabled(ins >= 0);
    protectTgl.setToggleState(ins >= 0 && proc.diskInfo(ins).protect, juce::dontSendNotification);
    shownBox = proc.boxVersion.load();
    shownStatus = proc.diskStatus();
    statusLbl.setText(shownStatus, juce::dontSendNotification);
    statusLbl.setTooltip(shownStatus);
}

/* ---------------- painting ---------------- */
void S20Editor::paint(juce::Graphics& g) {
    const float s = scale();
    g.fillAll(juce::Colour(0xff1d1f22));
    g.saveState();
    g.addTransform(juce::AffineTransform::scale(s));
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(face, juce::Rectangle<float>(0, 0, (float) FACE_W, (float) FACE_H));
    drawKnobs(g);
    drawKeys(g);
    drawDisplay(g, shown);
    drawLeds(g, shown);
    drawDrive(g, shown);
    g.restoreState();
}

// 7-segment digits from the display bitmasks: ghost segments (unlit) and lit ones with a glow
void S20Editor::drawDisplay(juce::Graphics& g, const PanelState& p) {
    const auto& D = s20::DISPLAY;
    g.setColour(juce::Colour(0xff070b09));
    g.fillRoundedRectangle(D.x, D.y, D.w, D.h, 3.f);
    const juce::Colour lit(0xff58ff8c);
    const float w = D.digitW, h = D.digitH, t = w * 0.155f, sl = D.slant;
    for (int i = 0; i < 4; ++i) {
        const float x0 = D.digitX[i], y0 = D.digitY;
        auto P = [&](float u, float v) { return juce::Point<float>(x0 + u + sl * (1.f - v / h), y0 + v); };
        auto hseg = [&](float v) {
            juce::Path q; const float u1 = t * .55f, u2 = w - t * .55f;
            q.startNewSubPath(P(u1, v)); q.lineTo(P(u1 + t / 2, v - t / 2)); q.lineTo(P(u2 - t / 2, v - t / 2));
            q.lineTo(P(u2, v)); q.lineTo(P(u2 - t / 2, v + t / 2)); q.lineTo(P(u1 + t / 2, v + t / 2)); q.closeSubPath(); return q;
        };
        auto vseg = [&](float u, float v1, float v2) {
            juce::Path q;
            q.startNewSubPath(P(u, v1)); q.lineTo(P(u + t / 2, v1 + t / 2)); q.lineTo(P(u + t / 2, v2 - t / 2));
            q.lineTo(P(u, v2)); q.lineTo(P(u - t / 2, v2 - t / 2)); q.lineTo(P(u - t / 2, v1 + t / 2)); q.closeSubPath(); return q;
        };
        const float gap = t * .55f;
        juce::Path seg[7] = {
            hseg(t / 2),                                   // a
            vseg(w - t / 2, t / 2 + gap, h / 2 - gap * .4f),  // b
            vseg(w - t / 2, h / 2 + gap * .4f, h - t / 2 - gap), // c
            hseg(h - t / 2),                               // d
            vseg(t / 2, h / 2 + gap * .4f, h - t / 2 - gap),  // e
            vseg(t / 2, t / 2 + gap, h / 2 - gap * .4f),      // f
            hseg(h / 2),                                   // g
        };
        const juce::Point<float> dpc(x0 + w + 4.6f, y0 + h - 1.8f);   // S20Layout.h: bottom-right corner + (4.6, -1.8)
        const uint8_t bits = p.power ? p.display[i] : 0;
        for (int k = 0; k < 7; ++k) {
            if (bits & (1 << k)) {
                g.setColour(lit.withAlpha(.22f)); g.strokePath(seg[k], juce::PathStrokeType(t * .9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour(lit); g.fillPath(seg[k]);
            } else {
                g.setColour(lit.withAlpha(.07f)); g.fillPath(seg[k]);
            }
        }
        const float r = 1.9f;
        if (bits & 0x80) {
            g.setColour(lit.withAlpha(.22f)); g.fillEllipse(dpc.x - r * 1.8f, dpc.y - r * 1.8f, r * 3.6f, r * 3.6f);
            g.setColour(lit); g.fillEllipse(dpc.x - r, dpc.y - r, r * 2, r * 2);
        } else {
            g.setColour(lit.withAlpha(.07f)); g.fillEllipse(dpc.x - r, dpc.y - r, r * 2, r * 2);
        }
    }
}

static void glow(juce::Graphics& g, float cx, float cy, float r, juce::Colour c) {
    juce::ColourGradient halo(c.withAlpha(.55f), cx, cy, c.withAlpha(0.f), cx + r * 3.2f, cy, true);
    g.setGradientFill(halo); g.fillEllipse(cx - r * 3.2f, cy - r * 3.2f, r * 6.4f, r * 6.4f);
    juce::ColourGradient core(c.brighter(.9f), cx - r * .25f, cy - r * .25f, c, cx + r, cy + r, true);
    g.setGradientFill(core); g.fillEllipse(cx - r, cy - r, r * 2, r * 2);
}

void S20Editor::drawLeds(juce::Graphics& g, const PanelState& p) {
    if (!p.power) return;
    for (const auto& L : s20::LEDS)
        if (p.leds & (1u << L.bit)) glow(g, L.cx, L.cy, L.r, juce::Colour((juce::uint32) (0xff000000u | L.color)));
}

void S20Editor::drawDrive(juce::Graphics& g, const PanelState& p) {
    // the floppy slot with its activity LED, left of the disk selector in the strip
    const auto r = driveSlot;
    g.setColour(juce::Colour(0xffcfcabd)); g.fillRoundedRectangle(r, 4.f);
    g.setColour(juce::Colour(0xff222222)); g.fillRoundedRectangle(r.reduced(8, 13).withTrimmedLeft(20), 2.f);
    const bool on = p.power && (p.leds & (1u << S20L_DRIVE));
    const float lx = r.getX() + 14, ly = r.getCentreY();
    if (on) glow(g, lx, ly, 4.5f, juce::Colour(0xff40ff60));
    else { g.setColour(juce::Colour(0xff2f4a33)); g.fillEllipse(lx - 4.5f, ly - 4.5f, 9, 9); }
    if (proc.insertedDisk() >= 0) {   // a disk in the slot: its shutter edge
        g.setColour(juce::Colour(0xff4a5a78)); g.fillRect(r.reduced(8, 13).withTrimmedLeft(24).withTrimmedRight(4).withHeight(4.f).translated(0, 1.f));
    }
}

// the knob's top face is painted over the photo (its printed pointer) and the pointer bar drawn at the live angle
void S20Editor::drawKnobs(juce::Graphics& g) {
    for (const auto& K : s20::KNOBS) {
        const float v = knobValue(K.knob);
        const float ang = K.angMin + v * (K.angMax - K.angMin);
        const float rx = K.r, ry = K.r * s20::KNOB_FACE_RY;
        const uint32_t* c = K.knob == S20_KNOB_MAIN_VOLUME ? s20::KNOB_FACE_MAIN : s20::KNOB_FACE_REC;
        auto col = [](uint32_t rgb) { return juce::Colour((juce::uint32) (0xff000000u | rgb)); };
        juce::ColourGradient grad(col(c[0]), K.cx - rx * .7f, K.cy - ry * .7f, col(c[2]), K.cx + rx * .7f, K.cy + ry * .7f, false);
        grad.addColour(.5, col(c[1]));
        g.setGradientFill(grad);
        g.fillEllipse(K.cx - rx - .6f, K.cy - ry - .6f, 2 * rx + 1.2f, 2 * ry + 1.2f);
        // pointer bar: from near the centre to the rim, at the value's angle (ellipse-projected like the face)
        const float sx = std::sin(ang), sy = -std::cos(ang);
        const juce::Line<float> bar(K.cx + sx * rx * .08f, K.cy + sy * ry * .08f, K.cx + sx * rx * .86f, K.cy + sy * ry * .86f);
        g.setColour(juce::Colour(0x66000000)); g.drawLine(bar, K.r * .26f);
        g.setColour(juce::Colour(0xfffffcf0)); g.drawLine(bar, K.r * .16f);
    }
}

void S20Editor::drawKeys(juce::Graphics& g) {
    for (const auto& k : s20::KEYS) {
        const uint8_t h = held[(size_t) k.key];
        if (!h) continue;
        const juce::Rectangle<float> r(k.cx - k.w / 2, k.cy - k.h / 2, k.w, k.h);
        g.setColour(juce::Colours::black.withAlpha(.28f));
        g.fillRoundedRectangle(r, 4.f);
        if (h & 2) { g.setColour(juce::Colour(0xffff9a1f)); g.drawRoundedRectangle(r.expanded(2.f), 5.f, 2.5f); }
    }
}

/* ---------------- interaction ---------------- */
int S20Editor::keyAt(juce::Point<float> p) const {
    for (const auto& k : s20::KEYS)
        if (std::abs(p.x - k.cx) <= k.w / 2 + 3 && std::abs(p.y - k.cy) <= k.h / 2 + 3) return k.key;
    return -1;
}
int S20Editor::knobAt(juce::Point<float> p) const {
    for (const auto& K : s20::KNOBS) if (p.getDistanceFrom({ K.cx, K.cy }) <= K.r * 2.6f) return K.knob;   // cap and base
    return -1;
}
juce::RangedAudioParameter* S20Editor::knobParam(int knob) const { return proc.apvts.getParameter(knob == S20_KNOB_MAIN_VOLUME ? "volume" : "reclevel"); }
float S20Editor::knobValue(int knob) const { return knobParam(knob)->getValue(); }
void S20Editor::setKnob(int knob, float v) { knobParam(knob)->setValueNotifyingHost(juce::jlimit(0.f, 1.f, v)); repaint(); }

void S20Editor::pressKey(int key, bool down, int source) {
    if (key < 0) return;
    const uint8_t before = held[(size_t) key];
    held[(size_t) key] = (uint8_t) (down ? before | source : before & ~source);
    if ((before != 0) != (held[(size_t) key] != 0)) proc.keyEvent(key, held[(size_t) key] != 0);
    repaint();
}

void S20Editor::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    const auto p = toPhoto(e.position);
    if (const int kn = knobAt(p); kn >= 0) {
        dragKnob = kn; dragStart = knobValue(kn);
        knobParam(kn)->beginChangeGesture();
        return;
    }
    const int k = keyAt(p);
    if (k < 0) return;
    if (e.mods.isShiftDown() || e.mods.isPopupMenu()) { pressKey(k, !(held[(size_t) k] & 2), 2); return; }
    mouseKey = k; pressKey(k, true, 1);
}
void S20Editor::mouseDrag(const juce::MouseEvent& e) {
    if (dragKnob >= 0) setKnob(dragKnob, dragStart - (float) e.getDistanceFromDragStartY() / (220.f * scale()) * (e.mods.isCommandDown() ? .2f : 1.f));
}
void S20Editor::mouseUp(const juce::MouseEvent&) {
    if (dragKnob >= 0) { knobParam(dragKnob)->endChangeGesture(); dragKnob = -1; }
    if (mouseKey >= 0) { pressKey(mouseKey, false, 1); mouseKey = -1; }
}
void S20Editor::mouseDoubleClick(const juce::MouseEvent& e) {
    if (const int kn = knobAt(toPhoto(e.position)); kn >= 0) {
        auto* prm = knobParam(kn);
        prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->getDefaultValue()); prm->endChangeGesture(); repaint();
    }
}
void S20Editor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (const int kn = knobAt(toPhoto(e.position)); kn >= 0) {
        auto* prm = knobParam(kn);
        prm->beginChangeGesture(); setKnob(kn, knobValue(kn) + w.deltaY * .15f); prm->endChangeGesture();
    }
}

bool S20Editor::keyPressed(const juce::KeyPress& k) {
    for (const auto& e : KEYMAP) {
        const int code = mappedCode(e);
        if (k.getKeyCode() == code || (code >= 'a' && code <= 'z' && k.getKeyCode() == code - 'a' + 'A')) return !k.getModifiers().isCommandDown();
    }
    return false;
}
bool S20Editor::keyStateChanged(bool) {
    std::array<bool, S20K_COUNT> down {};
    bool any = false;
    for (const auto& e : KEYMAP) if (juce::KeyPress::isKeyCurrentlyDown(mappedCode(e))) { down[(size_t) e.key] = true; any = true; }
    for (int k = 0; k < S20K_COUNT; ++k) if (down[(size_t) k] != ((held[(size_t) k] & 4) != 0)) pressKey(k, down[(size_t) k], 4);
    return any;
}
void S20Editor::focusLost(FocusChangeType) { for (int k = 0; k < S20K_COUNT; ++k) if (held[(size_t) k] & 4) pressKey(k, false, 4); }

/* ---------------- disks ---------------- */
void S20Editor::diskMenu() {
    juce::PopupMenu m;
    const bool ins = proc.insertedDisk() >= 0;
    m.addItem(1, "New blank 2HD disk (1.6 MB)");
    m.addItem(2, "New blank 2DD disk (800 KB)");
    m.addItem(3, "Add disk image (.img)...");
    m.addSeparator();
    m.addItem(4, "Put audio file on the disk (WAV / AIFF / FLAC / MP3 / OGG)...", ins);
    m.addItem(5, "Export the disk as .img...", ins);
    m.addItem(6, "Remove the disk from the box", ins);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&diskBtn), [this](int r) {
        const auto open = [this](const juce::String& title, const juce::String& pat, std::function<void(const juce::File&)> fn) {
            chooser = std::make_unique<juce::FileChooser>(title, juce::File(), pat);
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, fn](const juce::FileChooser& fc) {
                if (fc.getResult() != juce::File()) fn(fc.getResult());
                refreshStrip();
            });
        };
        switch (r) {
            case 1: proc.newBlankDisk(true); break;
            case 2: proc.newBlankDisk(false); break;
            case 3: open("Add a floppy image", "*.img;*.ima;*.dsk;*.raw", [this](const juce::File& f) { proc.importImage(f); }); break;
            case 4: open("Put an audio file on the disk", proc.formats.getWildcardForAllFormats(), [this](const juce::File& f) { proc.putAudioFile(f); }); break;
            case 5: {
                const auto name = proc.diskInfo(proc.insertedDisk()).name;
                chooser = std::make_unique<juce::FileChooser>("Export the disk", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(juce::File::createLegalFileName(name) + ".img"), "*.img");
                chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) {
                    if (fc.getResult() != juce::File()) proc.exportImage(fc.getResult().withFileExtension("img"));
                    refreshStrip();
                });
                break;
            }
            case 6: proc.removeDisk(proc.insertedDisk()); break;
            default: break;
        }
        refreshStrip();
    });
}

void S20Editor::handleFile(const juce::File& f) {
    const auto sz = f.getSize();
    if ((sz == (juce::int64) IMG_2DD || sz == (juce::int64) IMG_2HD) && !f.hasFileExtension("wav;aif;aiff;flac;mp3;ogg")) proc.importImage(f);
    else proc.putAudioFile(f);
    refreshStrip();
}
bool S20Editor::isInterestedInFileDrag(const juce::StringArray&) { return true; }
void S20Editor::filesDropped(const juce::StringArray& files, int, int) { for (auto& f : files) handleFile(juce::File(f)); }

/* ---------------- timer ---------------- */
void S20Editor::timerCallback() {
    const auto p = proc.panel();
    const float v = knobValue(0), r = knobValue(1);
    if (std::memcmp(p.display, shown.display, 4) != 0 || p.leds != shown.leds || p.power != shown.power || ! juce::exactlyEqual(v, shownVol) || ! juce::exactlyEqual(r, shownRec)) {
        const bool powerChanged = p.power != shown.power;
        shown = p; shownVol = v; shownRec = r;
        repaint();
        if (powerChanged) refreshStrip();
    }
    if (proc.boxVersion.load() != shownBox || proc.diskStatus() != shownStatus) refreshStrip();
}

}  // namespace s20plug
