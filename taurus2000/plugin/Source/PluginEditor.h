#pragma once
#include "PluginProcessor.h"

// The panel: the faceplate photo with every knob, slider, switch, button and LED live on it,
// and an LCD strip underneath to browse the 100 presets, roll a RANDOM sound, and flip to the
// effects rack (FX): the REV 7 reverb and the TC DELAY, with their own presets.
class TaurusEditor : public juce::AudioProcessorEditor, private juce::Timer {
 public:
  explicit TaurusEditor(TaurusProcessor&);
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

 private:
  struct Knob { int param; juce::Point<float> pos; float r; };
  struct Slider { int param; float x, top, bottom; bool red; };
  struct Button { int param; int modeValue; juce::Point<float> pos; float size; bool pink; };
  struct Hit { enum Kind { None, Knob, Slider, Switch, Button, Prev, Next, Lcd, Random, Fx,
                           RackKnob, RackOn, RackExtra, RackPrev, RackNext, RackDisplay } kind = None; int index = -1; int unit = 0; };
  // one unit of the effects rack (positions as in the Android app's rack page)
  struct Unit { const char* title; const char* sub; float x; int extra; const char* extraLabel;
                int knobs[5]; const char* labels[5]; juce::Colour face0, face1, screen, ink; };
  static constexpr float unitW = 730, unitH = 440, unitY = 18, rackKnobR = 40;

  TaurusProcessor& proc;
  juce::Image face;
  juce::Typeface::Ptr michroma;
  float W = 1500, H = 476, barH = 64;
  std::vector<Knob> knobs;
  std::vector<Slider> sliders;
  std::vector<Button> buttons;
  struct { float x, w, h, cy, lo, mid, hi; } sw {};
  juce::Point<float> ledMidi, ledGate, ledPitch, ledFilter;
  float midiGlow = 0;
  bool rackPage = false;
  Unit units[2];
  struct { double until = 0; juce::String text; } readout[2];
  Hit drag; float dragY0 = 0, dragV0 = 0;
  juce::ComponentBoundsConstrainer constrainer;

  float value(int p) const { return proc.param(p)->getValue(); }
  void set(int p, float v) { proc.param(p)->setValueNotifyingHost(juce::jlimit(0.f, 1.f, v)); }
  juce::Point<float> toPanel(juce::Point<float> p) const { const float s = W / (float)getWidth(); return p * s; }
  Hit hitTest(juce::Point<float>) const;
  void timerCallback() override;
  void showPresetMenu();
  void drawKnob(juce::Graphics&, const Knob&, float v);
  void drawSlider(juce::Graphics&, const Slider&, float v, bool lit);
  void drawButton(juce::Graphics&, const Button&, bool on);
  void drawSwitch(juce::Graphics&, float v);
  void drawLed(juce::Graphics&, juce::Point<float>, float k, juce::Colour c);
  void drawBar(juce::Graphics&);
  void drawRack(juce::Graphics&);
  void drawUnit(juce::Graphics&, int u);
  juce::Point<float> rackKnobPos(int u, int i) const { return { units[u].x + 95 + i * 135.f, unitY + 352 }; }
  juce::Rectangle<float> rackRect(int u, int what) const;   // 0 display, 1 prev, 2 next, 3 extra, 4 on
  void setRack(int u, int i, float v);
  bool fxEdited(int u) const;
  juce::String fxText(int param, float v) const;
  void showFxMenu(int u);
  juce::Font font(float h) const { return juce::Font(juce::FontOptions(michroma).withHeight(h)); }
};
