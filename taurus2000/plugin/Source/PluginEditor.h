#pragma once
#include "PluginProcessor.h"

// The panel: the faceplate photo with every knob, slider, switch, button and LED live on it,
// and an LCD strip underneath to browse the 100 presets.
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
  struct Hit { enum Kind { None, Knob, Slider, Switch, Button, Prev, Next, Lcd } kind = None; int index = -1; };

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
};
