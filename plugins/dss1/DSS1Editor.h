// Omega DSS-1 plugin window (PLUGIN-LAYOUT.md): the owner's photo of the machine with its controls working, a rail of
// page keys (FOLD, MACHINE, SOUNDS, MIXER, FX, DISK, SETUP, ZOOM), the fold-out pages and the ZOOM lens.
#pragma once
#include "DSS1Plugin.h"
#include "../common/Loupe.h"

class FaceView : public juce::Component, private juce::Timer {
public:
    explicit FaceView(DSS1Processor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    std::function<void()> onDisk;
private:
    DSS1Processor& proc;
    juce::Image img;
    DSS1Processor::View v;
    struct Touch { int kind = 0, id = -1; float y0 = 0, v0 = 0; };   // 1 panel key, 2 slider, 3 piano key, 4 joystick
    std::map<int, Touch> touches;
    int keyDown[61] = {};
    float joyX = 0, joyY = 0;
    juce::Rectangle<float> rel(const float* r) const;
    int pianoKeyAt(juce::Point<float> p) const;
    void timerCallback() override;
};

class DSS1Editor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit DSS1Editor(DSS1Processor&);
    ~DSS1Editor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    DSS1Processor& proc;
    FaceView face;
    juce::Component content, sounds, mixer, fx, disk, setup;
    juce::TextButton rail[8];
    omega::Loupe loupe;
    juce::TextButton expand{"EXPAND"};
    int page = 0; bool folded = false;
    std::unique_ptr<juce::FileChooser> chooser;
    // sounds: what is playing and where it comes from, the 32 programs, the systems on the disk, the multisounds
    juce::TextButton snPrev, snNext, snProg[32], snSys[8];
    juce::Label snCur, snWhere, snSysNote, snMsHead, snMs, snProgHead;
    int snSysLetter[8] = {}, snSysN = 0, snNamesSeq = -1; char snLastSys = 0; juce::String snKey;
    // mixer
    juce::Slider vol[9], pan[8], rev[8], dly[8], ddlRet, rackRet;
    juce::TextButton mute[8], solo[8], mixIn{"MIXER IN"};
    juce::Label stripName[9];
    // fx
    juce::TextButton slotType[4], slotBypass[4], slotPar[4], rndFx{"RANDOM EFFECTS"};
    juce::Slider slotParam[4][8]; juce::Label slotParamName[4][8];
    // disk
    juce::TextButton dIns{"Insert disk image..."}, dPre{"Omega presets disk"}, dBlank{"Blank disk"}, dEject{"Eject"}, dSave{"Save .img..."}, dSaveH{"Save .hfe (Gotek)..."}, dProt{"Write protect"},
        xSend{"Send .syx to the DSS-1..."}, xSave{"Save what it sent (.syx)..."}, mIn{"Import MIDI file..."}, mOut{"Export pattern .mid..."}, sPlay{"PLAY / STOP"}, rndSound{"RANDOM SOUND"};
    juce::Label dInfo, sInfo;
    // setup
    juce::TextButton uRoms{"Load ROMs (zip or 4 files)..."}, uReset{"Power off / on"}, uChDn{"-"}, uChUp{"+"}, uVer[3];
    juce::Label uInfo, uCh;
    void showPage(int p);
    void setFold(bool f);
    void buildSounds(); void buildMixer(); void buildFx(); void buildDisk(); void buildSetup();
    void layoutSounds(); void layoutMixer(); void layoutFx(); void layoutDisk(); void layoutSetup();
    void refreshSounds(bool force);
    void refreshFx();
    void timerCallback() override;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DSS1Editor)
};
