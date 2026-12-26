// Every list that opens over the screen: MENU, Demos, a ring's names, a choice's values, what to do with a slot. Lines as high as a key, in as many
// columns as it takes to see them all at once; what still doesn't fit slides under a finger. A list inside a list takes its place, with the way back on
// top of it, and Back goes one step back. What's in one is said with a juce::PopupMenu (ticks, headings, lines that can't be touched, lists inside,
// column breaks where its groups end, one component of its own at the foot); only JUCE's windows and small arrows are gone.
// It's a component over the window it belongs to, not a window of its own: Android can't put it behind, and a screen that turns closes it.
#pragma once
#include <JuceHeader.h>
#include <optional>

class List : public juce::Component, private juce::Timer {
public:
  static constexpr int ROW = 44, EDGE = 8, PAD = 4, IN = 14, MARK = 22;   // a line's height; free at the screen's edges; the frame; at a line's sides; the room of a tick or an arrow
  // under that part of `at` (none: all of it), or where there's room. then(the line's id), once it's gone; closed without one: nothing
  static void show(const juce::PopupMenu& what, juce::Component* at, std::function<void(int)> then = {}, juce::Rectangle<int> part = {});
  static void say(const juce::String& line, juce::Component* at);         // one line, only to read
  static List* top();                                // the one that's open (none: null)
  static bool closeAll();                            // true: there was one
  static void touchesLost();                         // the system took the finger: no line is picked as it "lifts"
  static std::function<juce::Point<float>(const juce::MouseInputSource&)> fingerAt;   // where a finger is on the screen (the checks and the set player: JUCE only knows where the real mouse is)

  bool back();                                       // one step: the list it's in, or closed
  void close(int id = 0);

  // what's on it now (the checks, and the set player)
  struct Line { juce::String text, small; int id = 0; bool on = true, ticked = false, heading = false, rule = false; std::shared_ptr<juce::PopupMenu> inside; std::function<void()> action; juce::Rectangle<int> r; };
  const std::vector<Line>& lines() const { return lines_; }
  juce::Rectangle<int> lineArea(int k) const;        // in the list's own space, as far as it's been slid
  juce::String title() const { return title_; }
  juce::Rectangle<int> titleArea() const { return head_; }
  juce::Component* foot() const { return foot_.get(); }
  int columns() const { return columns_; }
  bool slides() const { return page_.canScrollVertically(); }
  juce::Viewport& page(){ return page_; }
  bool whole(int k) const;                           // that line's words are all to be read
  void pick(int k);                                  // as a tap on it

  ~List() override;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void inputAttemptWhenModal() override { close(); }  // a tap beside it
  void parentSizeChanged() override { close(); }      // (turned)
  void visibilityChanged() override;
private:
  List(const juce::PopupMenu& what, juce::Component& over, juce::Component& at, juce::Rectangle<int> part);
  struct Lines : public juce::Component { List& l; explicit Lines(List& o) : l(o){ setOpaque(true); } void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override; void mouseDrag(const juce::MouseEvent&) override; void mouseUp(const juce::MouseEvent&) override; } body_{ *this };
  struct Level { juce::PopupMenu menu; juce::String name; int slid = 0; };
  std::vector<Level> levels_;                        // the lists it's in, this one last
  std::vector<Line> lines_; juce::String title_; bool backs_ = false;
  juce::Viewport page_; juce::ReferenceCountedObjectPtr<juce::PopupMenu::CustomComponent> foot_;
  juce::Rectangle<int> room_, at_, head_; int columns_ = 1, wide_ = 0;   // (wide_: as wide as that part at least)
  std::vector<int> edges_;   // where its columns begin
  int lit_ = -1; bool backLit_ = false, lost_ = false; juce::Point<int> pageAt_;
  std::optional<juce::MouseInputSource> held_; juce::Point<float> heldAt_; bool heldMoved_ = false;   // the finger that opened it is still down: it may slide on to a line, and lift there
  void open();                                       // the last level's lines, laid out
  void light(int k);
  int lineAt(juce::Point<int> inBody) const;
  int in_ = IN; int need(const Line& l) const;       // at a line's sides, on this screen; how wide a line has to be
  void timerCallback() override;
};
