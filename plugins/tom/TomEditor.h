// Omega TOM window: the TOM faceplate (pads, Start/Stop, Cartridge, Reverse, Pattern / Song / Control, keypad,
// Tempo, the 2-digit display with the firmware's 7-segment font, Master Volume) above tabs for the kit, the effects,
// the sequencer and the cartridges.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "TomPlugin.h"
#include "../common/Loupe.h"

namespace tom {

class TomEditor;

class Faceplate : public juce::Component, private juce::Timer {
public:
    explicit Faceplate(TomProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    std::function<void(const juce::String&)> onMessage;
private:
    void timerCallback() override;
    void press(const juce::String& what);
    juce::Point<float> px(float x, float y) const { return {x / 600.f * (float) getWidth(), y / 331.f * (float) getHeight()}; }
    TomProcessor& proc;
    juce::Image photo;
    juce::String entry, overrideText; int overrideTicks = 0, flash[8] {};
    juce::String held; float dragStart = 0, masterStart = 0; bool dragKnob = false;
    int lastMask = 0, blink = 0;
};

class TomEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit TomEditor(TomProcessor&);
    ~TomEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void say(const juce::String& s) { status.setText(s, juce::dontSendNotification); }
    void refreshCarts();
private:
    void timerCallback() override;
    TomProcessor& proc;
    Faceplate face;
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
    juce::Label status;
    juce::Component content;                       // everything the ZOOM lens magnifies
    omega::Loupe loupe;
    juce::TextButton zoomBtn {"ZOOM"}, diceBtn {"RANDOM"}, foldBtn {"FOLD"}, expandBtn {"EXPAND"}, zoomFoldBtn {"ZOOM"};
    void setFold(bool on);
    TomProcessor::RandomOpts rndOpts;
    juce::Array<juce::Component*> mixLeds;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::OwnedArray<juce::Component> owned;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> sAtt;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> bAtt;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> cAtt;
    std::array<juce::ComboBox*, 16> soundBoxes {};
    juce::ComboBox* cartBox = nullptr; juce::ListBox* cartList = nullptr; juce::Label* projLabel = nullptr;
    juce::Component* makeKit(); juce::Component* makeMixer(); juce::Component* makeRandom(); juce::Component* makeFx(); juce::Component* makeSeq(); juce::Component* makeCarts();
    juce::Slider* knob(juce::Component& parent, const juce::String& id, const juce::String& label, juce::Rectangle<int> r);
    void fillSoundBox(juce::ComboBox& b, int inst);
    void importDialog(); void saveBytes(const juce::MemoryBlock& mb, const juce::String& name);
    int lastCarts = -1, lastBank = -1, lastCartBank = -1;
    std::array<juce::Label*, 16> rowLabels {};
    int rowInst(int row) const { return row < 8 ? row : proc.cartBank.load() * 8 + (row - 8); }
    struct CartModel;
    std::unique_ptr<CartModel> cartModel;
};

} // namespace tom
