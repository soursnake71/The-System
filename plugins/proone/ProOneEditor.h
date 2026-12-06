// The plugin's window: the faceplate photo with live controls drawn over it (Face), and below it the presets,
// sequencer, FX & mixer and MIDI panels. Everything is laid out at 1600 x 1400 and scaled to the window.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "ProOnePlugin.h"

namespace proone {

class ProOneEditor;

class Face : public juce::Component {
public:
    explicit Face(ProOneProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool changed();            // anything to redraw since the last paint?
    int octave = 0;
    std::function<void(int)> onLearnPick;
private:
    int keyAt(juce::Point<float>) const;
    void keyOn(int k); void keyOff();
    ProOneProcessor& proc;
    juce::Image photo;
    int dragKnob = -1, dragWheel = -1, curKey = -1; double v0 = 0; float y0 = 0;
    juce::String tip; juce::Point<float> tipAt;
    double lastVals[NP] {}; bool lastLed = false; std::array<bool, 128> lastLit {}; float modShown = 0, bendShown = 0; int lastOct = 0;
};

class StepGrid : public juce::Component {
public:
    explicit StepGrid(ProOneProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    int slot = 0, sel = -1, playing = -1;
    std::function<void()> onSelect;
private:
    ProOneProcessor& proc;
};

struct MeterBar : juce::Component {
    std::function<float()> get;
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff0b0b0b));
        const float v = get ? get() : 0, f = juce::jlimit(0.0f, 1.0f, (20 * std::log10(v + 1e-6f) + 48) / 54);
        const auto r = getLocalBounds().toFloat(); const float h = r.getHeight() * f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff33cc33), 0, r.getBottom(), juce::Colour(0xffee3333), 0, r.getY(), false));
        g.fillRect(r.withTop(r.getBottom() - h));
    }
};

class ProOneEditor : public juce::AudioProcessorEditor, private juce::Timer, public juce::DragAndDropContainer {
public:
    explicit ProOneEditor(ProOneProcessor&);
    ~ProOneEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void stepKey(int note);       // a key played while a step is selected sets that step
    int selectedStep() const { return grid.sel; }
private:
    void timerCallback() override;
    void showTab(int t);
    void bindSlider(juce::Slider& s, int i, const juce::String& label, juce::Component& parent, juce::Rectangle<int> r, bool rotary = true);
    void bindCombo(juce::ComboBox& c, int i, juce::Component& parent, juce::Rectangle<int> r);
    void bindToggle(juce::ToggleButton& b, int i, int onValue, const juce::String& text, juce::Component& parent, juce::Rectangle<int> r);
    void refreshPresetList();
    void editSeq(std::function<void(std::vector<Step>&)> f);
    void importMidi(); void exportMidi(bool drag);
    juce::File writeSeqMidi(const juce::File& f);
    void loadMidiTrack();

    ProOneProcessor& proc;
    juce::LookAndFeel_V4 lnf;
    juce::Component content;
    Face face;
    std::array<juce::TextButton, 4> tabs;
    juce::Component panes[4];
    juce::Label nameLabel; juce::TextButton prevB { "<" }, nextB { ">" }, playB { "Play" }, panicB { "Panic" };
    juce::Label bpmLabel;
    // presets
    juce::ComboBox catBox; juce::TextEditor search; juce::ListBox list;
    struct ListModel : juce::ListBoxModel { ProOneEditor* ed = nullptr; int getNumRows() override; void paintListBoxItem(int, juce::Graphics&, int, int, bool) override; void selectedRowsChanged(int) override; } model;
    std::vector<int> shown, matching;   // the page on screen, and every preset that matches the filter
    int page = 0; static constexpr int kRows = 11;
    juce::TextButton pgPrev { "<" }, pgNext { ">" }; juce::Label pgInfo;
    void showPage();
    juce::TextButton saveUserB { "Save preset..." }, loadUserB { "Load preset..." }, initB { "Init" }, randB { "Random" };
    // sequencer
    StepGrid grid;
    juce::TextButton s1B { "SEQ 1" }, s2B { "SEQ 2" }, playModeB { "Play mode" }, recModeB { "Record mode" }, restB { "Add rest" }, tieB { "Tie" }, accB { "Accent" },
        delB { "Delete" }, insB { "Insert" }, clearB { "Clear" }, applyB { "Apply text" }, impB { "Import .mid" }, expB { "Export .mid" }, dragB { "Drag .mid" };
    juce::TextEditor seqText; juce::ComboBox trackBox; juce::Label seqHint;
    juce::MidiFile loadedMidi; double loadedBpm = 120; bool haveMidi = false;
    // the bound controls
    struct Bound { juce::Component* c; int i; int onValue; };
    std::vector<Bound> bound;
    juce::OwnedArray<juce::Slider> sliders; juce::OwnedArray<juce::ComboBox> combos; juce::OwnedArray<juce::ToggleButton> toggles; juce::OwnedArray<juce::Label> labels;
    std::array<float, 5> meterShown {}; juce::OwnedArray<MeterBar> meterBars;
    juce::TextButton learnB { "MIDI Learn" }, resetCCB { "Reset CC map" }; juce::Label learnHint, ccList;
    std::unique_ptr<juce::FileChooser> chooser;
    int tab = 0, lastSeqVer = -1;
    double scale = .7;
};

}  // namespace proone
