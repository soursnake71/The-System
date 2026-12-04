// The S20's window: the faceplate photo with the live panel drawn on it (LEDs, 7-segment display, knob caps),
// clickable keys and draggable knobs, the computer keyboard mapped to the keys, and a host strip underneath
// (power, SIMM, the floppy drive and disk box, options).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "S20Plugin.h"

namespace s20plug {

class S20Editor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit S20Editor(S20Processor&);
    ~S20Editor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusLost(FocusChangeType) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;

    static constexpr int STRIP_H = 96;     // host strip height, in photo pixels
    static juce::String keyHelp();

private:
    void timerCallback() override;
    float scale() const { return (float) getWidth() / 1274.f; }
    juce::Point<float> toPhoto(juce::Point<float> p) const { return p / scale(); }
    int keyAt(juce::Point<float> photo) const;
    int knobAt(juce::Point<float> photo) const;
    void setKnob(int knob, float v);
    float knobValue(int knob) const;
    juce::RangedAudioParameter* knobParam(int knob) const;
    void pressKey(int key, bool down, int source);
    void refreshStrip();
    void diskMenu();
    void handleFile(const juce::File& f);
    void drawDisplay(juce::Graphics&, const PanelState&);
    void drawLeds(juce::Graphics&, const PanelState&);
    void drawKnobs(juce::Graphics&);
    void drawKeys(juce::Graphics&);
    void drawDrive(juce::Graphics&, const PanelState&);

    S20Processor& proc;
    juce::Image face;
    PanelState shown;
    float shownVol = -1, shownRec = -1;
    int shownBox = -1;
    juce::String shownStatus;

    // keys: bit per source (1 = mouse, 2 = latched, 4 = computer keyboard)
    std::array<uint8_t, S20K_COUNT> held {};
    int mouseKey = -1, dragKnob = -1;
    float dragStart = 0;

    juce::TextButton powerBtn { "POWER" }, diskBtn { "Disk box..." }, ejectBtn { "Eject" }, helpBtn { "?" };
    juce::ComboBox simmBox, diskSel;
    juce::ToggleButton protectTgl { "Write protect" }, fastTgl { "Fast disk" }, keepTgl { "Keep memory with project" }, monitorTgl { "Monitor input" };
    juce::Label statusLbl, simmLbl;
    juce::Rectangle<float> driveSlot;   // photo coords
    juce::TooltipWindow tips { this, 400 };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(S20Editor)
};

}  // namespace s20plug
