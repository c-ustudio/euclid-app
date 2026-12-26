// The parts, A to P, in one strip under the glass: a letter tapped plays from the next bar (it blinks until then; tapped again: never
// mind), + goes on with a copy of what plays, and a letter held has its own keys: AS IT WAS, COPY, DELETE. Before them a lamp: whether the
// song leads. In SONG the same letters say what the picked section plays. Wherever A and B were, this is
#pragma once
#include "App.h"

class PartStrip : public juce::Component, public Watcher, private juce::Timer {
public:
  PartStrip();
  ~PartStrip() override;
  static constexpr int H = 44, GAP = 6, LETTER = 46;
  static constexpr int HOLD_MS = 450;                // as every key's
  enum Tool { Back, Copy, Delete, Done, TOOLS };
  std::function<void(const juce::String&)> onSay;    // what just happened, in a few words
  std::function<int()> section;                      // SONG's: the section that's picked (none: 0)
  std::function<void(int part)> onPick;              // SONG: that section plays this part. -1: a new one, a copy of what it plays
  void setPicks(bool on){ if (on != picks_){ picks_ = on; shut(); resized(); repaint(); } }
  // SONG, a block held: whose it is, the letters, ? and DONE. lit: that block's part (ANY: ?). (onPick with ANY: a random one, each time)
  static constexpr int DONE_W = 58, NAME_W = 64, ANY = -2; std::function<void()> onDone; std::function<int()> ownNow;
  void setWhose(const juce::String& s, juce::Colour c, int lit){ if (s == whose_ && c == ink_ && lit == own_) return; const bool other = s.isEmpty() != whose_.isEmpty(); whose_ = s; ink_ = c; own_ = lit; if (whose()) lit_ = lit; if (other){ shut(); touchesLost(); resized(); } repaint(); }
  bool whose() const { return whose_.isNotEmpty(); }
  juce::Rectangle<int> done() const { return getLocalBounds().removeFromRight(DONE_W); }
  bool picks() const { return picks_; }
  int held() const { return held_; }                 // the letter whose own keys are up; -1: the letters are
  void hold(int part);                               // as a finger that stays on it
  void shut(){ if (held_ >= 0){ held_ = -1; repaint(); } }
  void touchesLost(){ down_ = {}; finger_ = -1; sliding_ = false; stopTimer(); repaint(); }
  // where they are (a finger, the checks, the tour)
  int x0() const { return whose() ? NAME_W : picks_ ? 0 : lamp().getWidth() + GAP; }   // where the letters start (SONG's have no lamp before them)
  juce::Rectangle<int> lamp() const, letter(int part) const, plus() const, tool(int k) const;
  int parts() const { return parts_; }
  int lit() const { return lit_; }                   // the part that plays, or that the picked section plays
  int next() const { return next_; }                 // the one it goes to on the bar
  void paint(juce::Graphics&) override;
  void resized() override { slide_ = to_ = juce::jlimit(0.f, over(), slide_); follow(); slide_ = to_; }
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound&) override;
  void tick() override;
private:
  struct Hit { enum What { None, Lamp, Letter, Plus, Key, Done } what = None; int k = 0; bool operator==(const Hit& o) const { return what == o.what && k == o.k; } };
  Hit at(juce::Point<int> p) const, down_; int finger_ = -1;
  int parts_ = 1, lit_ = 0, next_ = -1, held_ = -1; bool lead_ = false, picks_ = false, phase_ = false, changed_ = false;
  int plays_ = 0; bool differs_ = false;             // (from the engine: what the picked section plays, and whether the held one isn't as it was)
  juce::String whose_; juce::Colour ink_; int own_ = -1; int w() const { return getWidth() - (whose() ? DONE_W + GAP : 0); }   // (w: the letters' room)
  float slide_ = 0, to_ = 0, slide0_ = 0; bool sliding_ = false;   // more letters than there's room for: they slide sideways
  juce::Rectangle<int> row() const;                  // where the letters are seen
  float over() const;                                // how far they can slide
  void follow();                                     // the lit one (or the next one) stays in sight
  void act(Hit h);
  void timerCallback() override;
};
