// The controls: flat buttons (tap, hold, press-and-release), value bars and faders bound to the engine, choices, tabs.
#pragma once
#include "App.h"
#include "Look.h"
#include "Lists.h"

// a value somewhere in the engine or the sound engine, read and written with them locked
struct Param {
  juce::String label;
  double lo = 0, hi = 1, def = 0, step = 0;
  std::function<double(const Engine&, const Sound&)> get;
  std::function<void(Engine&, Sound&, double)> set;
  std::function<juce::String(double)> fmt;
  bool hear = false;                              // stopped: let go and the ring plays once
  // where a route finds it ("s.ti", "a.lv"; empty: nothing can move it), and how far a route of 100% takes it, in its own units;
  // whole: by whole ones only; up: never back
  std::string dst; double span = 1; bool whole = false, up = false;
  std::function<double(const Engine&, const Sound&)> spanOf;   // (when that depends on the sound)
  int macro = -1;                                 // one of the four macros (0..3): AUTOMATE writes its line in the part, not a ring's
  Param to(const char* d, double s = 1, bool w = false) const { Param p = *this; p.dst = d; p.span = s; p.whole = w; return p; }
};

// What moves a control: who, where that puts the sound right now (the mark), and, its name tapped, how much: the control is the
// strongest one's amount for a while. The knob stays where the hand left it
class Moved {
public:
  static constexpr juce::uint32 BACK = 4000;      // this long without a touch: the control again, ms
  bool pull(const Param& p, const Engine& E, const Sound& S);   // with the engine locked. true: something else moves it now, or by another amount
  bool tick(const Param& p, double v);            // v: the control's value. true: the mark is elsewhere, or it's the control again
  bool any() const { return !moves_.empty(); }
  bool shows() const { return on_ || any(); }     // there's a name to show, and to tap
  const eui::Move& first() const { return moves_.front(); }
  juce::String name() const;                      // under the label: "KICK", "LFO 1 +1"
  double mark() const { return mark_; }           // where the sound is, in the control's units
  // its amount in the control's place
  bool turned() const { return on_; }
  void tap(){ if (on_) on_ = false; else if (any()){ of_ = first(); amount_ = of_.amount; ring_ = App::get().sel; gen_ = App::get().patternGen(); on_ = true; touch(); } }
  void touch(){ at_ = juce::Time::getMillisecondCounter(); }
  const eui::Move& of() const { return of_; }
  double amount() const { return amount_; }
  double lo() const { return of_.route < 0 ? 0 : -1; }   // (SIDECHAIN only goes down)
  void set(double a);                             // -1..1, in steps of 1%; part of the gesture in hand
  juce::String value() const;
  // AUTOMATION: the line itself, small, beside its name, and how far along it is (-1: it isn't playing)
  bool line() const { return !line_.empty() && !on_; }
  bool opens(juce::Component& c, const Param& p) const;   // the name says AUTOMATION: its line opens instead (true)
  void drawLine(juce::Graphics&, juce::Rectangle<float> r) const;
private:
  std::vector<float> line_; float along_ = -1; bool writing_ = false;
  std::vector<eui::Move> moves_; double span_ = 1, mark_ = 0, shown_ = 0;
  bool on_ = false; eui::Move of_; double amount_ = 0; int ring_ = -1; juce::uint32 gen_ = 0, at_ = 0;
};

// AUTOMATE lit, and it plays: a finger on a control writes a line in the block instead of turning the knob, which stays where it stands. The line goes
// from where the sound is now, a value for each step the finger is there; when it lets go, what was there before goes on
class Writes {
public:
  ~Writes(){ end(); }
  bool begin(const Param& p, juce::Component& c); // the drag starts, on c. true: it writes, from from(). false: the knob turns, as ever
  double from() const { return from_; }
  void to(const Param& p, double v);              // v: where the finger has the control, in its own units
  void end();
  bool on() const { return on_; }
  double at() const { return at_; }
  static juce::Colour red(){ return juce::Colour(0xffFF4D3D); }
private:
  bool on_ = false; int ring_ = -1, lane_ = -1; juce::uint32 of_ = 0; double knob_ = 0, span_ = 1, from_ = 0, at_ = 0;
};

// where a control's line opens, large (the Screen): the name AUTOMATION tapped
struct LineHost { virtual ~LineHost() = default; virtual void openLine(const Param& p, int ring) = 0; virtual void noRoom(juce::Component& c) = 0; };   // (noRoom: this one can't be written any more, and why)

class Btn : public juce::Component, private juce::Timer {
public:
  enum Style { Plain, Filled, Dashed, Big, Tab };
  explicit Btn(juce::String t = {}, Style s = Plain) : text(std::move(t)), style(s){}
  juce::String text, sub;
  Style style;
  bool active = false, dimmed = false;
  juce::Colour tint = look::accent;
  float fontSize = 12;
  std::function<void()> onClick, onHold, onDown, onUp;
  std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> icon;
  void setActive(bool a){ if (a != active){ active = a; repaint(); } }
  void paint(juce::Graphics& g) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
private:
  bool down_ = false, held_ = false;
  juce::Component::SafePointer<juce::Viewport> page_; juce::Point<int> pageAt_;   // the page it's on, and where that was as the finger landed
  bool scrolled() const { return page_ != nullptr && page_->getViewPosition() != pageAt_; }   // the finger scrolled (the key goes with it): that's not a press
  void timerCallback() override { stopTimer(); if (down_ && onHold && !scrolled()){ held_ = true; onHold(); repaint(); } }
  void paintGraphite(juce::Graphics&);
};

// a control's name and, under it, who moves it, underlined, in its colour; turned: who, and what it moves
void nameOf(juce::Graphics&, juce::Rectangle<float> r, const juce::String& label, const Moved& m, juce::Colour ink, bool page = false);   // page: the label as the ring's pages write theirs

// a horizontal value bar: drag sideways, double-tap for the default
class ValueBar : public juce::Component, public Watcher {
public:
  explicit ValueBar(Param p);
  ~ValueBar() override;
  Param p; juce::Colour tint = look::accent;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  double value() const { return v_; }                // as it shows it
  void pull(const Engine& E, const Sound& S) override { const double n = p.get(E, S); if (n != v_){ v_ = n; dirty_ = true; } if (named() && moved.pull(p, E, S)) dirty_ = true; }
  void tick() override { if (named() && moved.tick(p, v_)) dirty_ = true; if (p.macro >= 0 && macTick()) dirty_ = true; if (dirty_){ dirty_ = false; repaint(); } }
  bool macTick();
  Moved moved;                                       // what moves it (its name, under the label, is a touch of its own)
  Writes writes;                                     // AUTOMATE, while the finger is on it
  virtual float nameWidth() const;                   // how wide the label is, at the left; 0: this one shows no names
  virtual juce::Rectangle<float> track() const;      // along which its value goes
  float at(double v) const { const auto t = track(); return t.getX() + t.getWidth() * (float)juce::jlimit(0.0, 1.0, (v - p.lo) / juce::jmax(1e-9, p.hi - p.lo)); }   // where a value is on it
protected:
  float macMark_ = -1; bool macLine_ = false;        // a macro's: where its line has it now (-1: on the knob)
  bool takes();                                      // the drag starts: AUTOMATE writes it, or it's one undo step
  double v_ = 0, v0_ = 0; bool dirty_ = true, onName_ = false; int axis_ = 0;   // 0 undecided, 1 sideways (ours), 2 up-down (the page scrolls)
  bool named() const { return !p.dst.empty() && nameWidth() > 0; }
  void setValue(double v);
  void paintMark(juce::Graphics&, float knob);        // the way from the knob to where the sound is, and the mark there
  void paintGraphite(juce::Graphics&);
};

// a vertical fader (macros, levels): drag up and down
class Fader : public ValueBar {
public:
  using ValueBar::ValueBar;
  juce::String caption;
  void paint(juce::Graphics&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  float nameWidth() const override { return 0; }
private:
  void paintUpright(juce::Graphics&);
};

// one of a few: segments when they fit, else a menu
class Choice : public juce::Component, public Watcher {
public:
  Choice(juce::String label, juce::StringArray options, std::function<int(const Engine&, const Sound&)> get,
         std::function<void(Engine&, Sound&, int)> set);
  ~Choice() override;
  juce::String label; juce::StringArray options;
  int labelWidth = 92;
  void paint(juce::Graphics&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override { const int n = get_(E, S); if (n != v_){ v_ = n; dirty_ = true; } }
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
  int value() const { return v_; }
  void pick(int i);                                   // as from its list (the checks)
  bool lists() const { return !segments(); }          // too many to stand side by side: a tap opens a list
private:
  std::function<int(const Engine&, const Sound&)> get_;
  std::function<void(Engine&, Sound&, int)> set_;
  int v_ = -1; bool dirty_ = true;
  bool segments() const;
  void paintGraphite(juce::Graphics&);
};

// tabs in a bordered row
class Tabs : public juce::Component {
public:
  explicit Tabs(juce::StringArray names) : names(std::move(names)){}
  juce::StringArray names; int current = 0; float fontSize = 11; bool bold = true;
  int off = -1;                                       // one that can't be picked now: dim
  std::function<void(int)> onChange;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
private:
  juce::Component::SafePointer<juce::Viewport> page_; juce::Point<int> pageAt_;   // (as Btn's: a finger that scrolled the page isn't a press)
};

// a ring's name where one line is too narrow for it: on two, parted where both are widest, with the letters a little narrower (never less than NARROW).
// Only what still doesn't fit is cut, with a full stop. corner: what something up there takes of the first of the two
struct NameFit { static constexpr float NARROW = 0.75f, LINE = 14; juce::StringArray lines; float scale = 1; bool cut = false; };
NameFit fitName(const juce::Font& f, const juce::String& s, juce::Rectangle<float> r, float corner = 0);
void drawName(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, float corner = 0);

// a column of controls that scrolls when it's taller than its room
class Column : public juce::Component {
public:
  Column(){ addAndMakeVisible(vp_); vp_.setViewedComponent(&inner_, false); vp_.setScrollBarsShown(true, false); vp_.setScrollBarThickness(4); }
  // h: the row's height; 0 for a caption row
  template <class C> C* add(std::unique_ptr<C> c, int h = 44){ C* p = c.get(); inner_.addAndMakeVisible(p); rows_.push_back({ std::move(c), h, {} }); return p; }
  void heading(const juce::String& s){ rows_.push_back({ nullptr, 22, s }); }
  void clear(){ rows_.clear(); }
  int gap = 8;
  void resized() override;
  void paint(juce::Graphics&) override {}
  struct Row { std::unique_ptr<juce::Component> c; int h; juce::String caption; };
private:
  struct Inner : juce::Component { Column* owner = nullptr; void paint(juce::Graphics& g) override; } inner_;
  juce::Viewport vp_;
  std::vector<Row> rows_;
  friend struct Inner;
public:
  int contentHeight() const;
};
