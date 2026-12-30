// A move, large, on the glass: the line a hand wrote on a control (core.h: motion) in the block that ring is on now, over its bars, in the control's own
// units. Where the knob stands is the dashed line. A finger draws it, also while it plays; under it how long it is, how strong, and CLEAR.
#pragma once
#include "Widgets.h"
#include "Screen.h"

class LineView : public juce::Component {
public:
  LineView();
  void open(const Param& p, int ring);               // ring -1: a macro's (p.macro)
  int ring() const { return ring_; }
  std::function<void()> onDone;
  void watch();                                      // each frame: the line, the knob, where it is
  bool here() const { return here_; }                // there's still such a control
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  juce::Rectangle<float> area() const;               // what's drawn on: its width the whole line, its height the control's range
  void put(juce::Rectangle<int> page, int left, int right);   // where it is, and how far beyond it on both sides a finger may still come down: the first beat is by the edge of the glass
  HwKey done{ "DONE" }, less{ "-" }, more{ "+" }, weaker{ "-" }, stronger{ "+" }, clear{ "CLEAR" };
  int bars() const { return bars_; }
private:
  Param p_; int ring_ = -1; juce::uint32 of_ = 0; bool here_ = false;
  euclid::MotionLine line_; int bars_ = 4, part_ = -1; double knob_ = 0, span_ = 1, amount_ = 1, along_ = -1; bool writing_ = false; juce::String who_;
  bool drawing_ = false; double f_ = 0, v_ = 0; int in_ = -1;   // the finger: where it was last, and in which part's block
  juce::Rectangle<int> barsAt_, strengthAt_; int left_ = 0, right_ = 0; juce::Rectangle<int> page() const { return getLocalBounds().withTrimmedLeft(left_).withTrimmedRight(right_); }
  int lane(const Engine& E) const { return ring_ < 0 ? p_.macro : E.motionLane(ring_, p_.dst); }
  double value(double v) const { return juce::jlimit(p_.lo, p_.hi, knob_ + v * amount_ * span_); }   // a point of the line, in the control's units
  void at(juce::Point<float> q, double& f, double& v) const;
  void stroke(double f0, double v0, double f1, double v1);
  void setBars(int by); void setStrength(double by);
};
