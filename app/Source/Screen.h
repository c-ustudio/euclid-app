// The new screen (Graphite): the rings in the middle, live; the deck of pads and faders on the left; the
// chords along the top; the selected ring's pages on the right; eight knobs along the bottom for whatever is in focus.
// A phone, upright, zooms instead: all the rings to play (the chords above, the ring keys below to mute, a Tension
// fader and five perform keys), then one ring to shape (its steps as keys round the edge, its faces Rhythm, Notes and
// Sound below, the step being edited in their place), with the ring's and the master's full pages a tap away. The
// rings and the grid are two views of the same thing (RINGS | GRID on top). Turned on its side: the same, turned (the
// rings or the ring on the left; the ring keys, or the ring's face and faces, on the right over Tension and the
// perform keys; the chords in the top bar; the pages over the right side).
// The classic screens stay one tap away (CLASSIC), and everything they hold is reachable from here.
#pragma once
#include "Panels.h"
#include "Params.h"
#include "RingsView.h"
#include "CardMenu.h"
#include "LivingKey.h"
#include "Sounds.h"
#include "KeyRows.h"
#include "SongView.h"
#include "LiveView.h"
#include <optional>

// a key on the body. Key: raised, printed; Pad: dark, lights up; Scene: a key with a lit edge; Seg: one of a row
class HwKey : public juce::Component, private juce::Timer {
public:
  enum Kind { Key, Pad, Scene, Seg };
  static constexpr float TIGHT = 0.93f;                // a small pad's word may be this much narrower than its font, never smaller
  explicit HwKey(juce::String t = {}, Kind k = Key) : text(std::move(t)), kind(k){}
  juce::String text, sub; bool subLight = true;      // (text in two lines: a line break in it; sub: a take's time, with its red light)
  Kind kind;
  bool armed = false, wasArmed = false;               // PLAY: AUTOMATE is lit
  bool moved = false;                                 // a macro's key: this part has moves of it
  bool active = false, queued = false, led = false;   // led: a pad with a lamp
  juce::Colour dot;                                   // a ring's colour beside the label
  float fontSize = 11;
  bool centred = false;                               // a small pad: its word in the middle, all its width for it, its letters close (two lines: a line break)
  float level = -1; bool waits = false;               // a pad's value as a bar along its foot (-1: none); it waits: dimmed
  std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> icon;   // drawn before the label (alone, without one)
  std::function<void()> onClick, onHold, onDown, onUp;
  std::function<void(juce::Point<float> moved)> onDrag;   // dragged (then it isn't a tap): how far from where it went down
  void setActive(bool a){ if (a != active){ active = a; repaint(); } }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
private:
  bool down_ = false, held_ = false, dragging_ = false;
  void timerCallback() override { stopTimer(); if (down_ && onHold){ held_ = true; onHold(); repaint(); } }
};

// a knob with a ring of lamps, bound to a value (Param); turn it up and down, double-tap for its default
class LedKnob : public juce::Component, public Watcher {
public:
  explicit LedKnob(int index);
  ~LedKnob() override;
  void setParam(std::optional<Param> p);
  std::function<void(int index, bool touching)> onTouch;
  bool compactLabel = false;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override { if (p_){ const double n = p_->get(E, S); if (n != v_){ v_ = n; dirty_ = true; } } }
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
  double value() const { return v_; }
  const std::optional<Param>& param() const { return p_; }
private:
  int idx_;
  std::optional<Param> p_;
  double v_ = 0, v0_ = 0; bool dirty_ = true, touching_ = false;
  juce::Point<float> d0_;
  void setValue(double v);
};

// a fader on the body (upright), and lying down (a phone's sheet)
class HwFader : public Fader {
public:
  using Fader::Fader;
  bool upright = true;
  float labelSize = 9; int labelW = 78;              // lying down: its name's size and room
  float nameWidth() const override { return upright || p.label.isEmpty() ? 0.f : (float)labelW; }
  juce::Rectangle<float> track() const override;
  void paint(juce::Graphics&) override;
  void mouseDrag(const juce::MouseEvent& e) override { if (upright) Fader::mouseDrag(e); else ValueBar::mouseDrag(e); }
};

// a phone's fader for the hands: Tension, or one of the four macros (the keys beside it choose); while a macro is in
// hand the rings it moves light up and say what it turns
class FaderBank : public juce::Component {
public:
  FaderBank();
  int active = 0;                                    // 0 Tension, 1..4 the macros
  std::function<void(int macro, bool down)> onTouch; // a macro (0..3) taken in hand, or let go
  std::function<void(int macro)> onAgain;            // the lit key tapped again: its line
  void setActive(int k);
  HwFader& fader(int k){ return *f_[(size_t)k]; }
  HwKey& key(int k){ return k_[(size_t)k]; }
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;  // (its faders', heard as they're touched)
  void mouseUp(const juce::MouseEvent&) override;
private:
  std::array<std::unique_ptr<HwFader>, 5> f_;
  std::array<HwKey, 5> k_;
};

// the first time: a short tour over the real screen, one thing at a time (a light on it, a word on what it does,
// NEXT or SKIP); the menu's "How it works" shows it again
class Guide : public juce::Component {
public:
  Guide();
  struct Step { juce::String title, body; std::function<juce::Rectangle<int>()> where; };
  void start(std::vector<Step> s);
  int step() const { return at_; }
  int steps() const { return (int)steps_.size(); }
  const juce::String& body(int k) const { return steps_[(size_t)k].body; }  juce::Rectangle<int> lit(int k) const { return steps_[(size_t)k].where(); }   // (its words; what it lights)
  void next();
  void finish();
  void settle(){ from_ = to_; t0_ = -10; repaint(); }   // there at once (snapshots)
  std::function<void()> onDone;
  void paint(juce::Graphics&) override;
  void mouseUp(const juce::MouseEvent&) override;
private:
  std::vector<Step> steps_; int at_ = 0;
  juce::Rectangle<float> from_, to_, next_, skip_; double t0_ = 0;
  juce::VBlankAttachment vb_;
  juce::Rectangle<float> hole() const;
};

// ----- the parts -----
class TopBar : public juce::Component, public Watcher {
public:
  juce::PopupMenu menuItems() const;                // what MENU lists
  TopBar();
  ~TopBar() override { App::get().unwatch(this); }
  bool compact = false;
  bool lens2 = false, inRing = false, song = false;  // a phone: RINGS | GRID | SONG (song: that's the one that's open); inside a ring: back, and a dot per ring
  std::function<void()> onClassic, onPatterns, onBack, onGuide, onSong, onPlay;   // (onPlay: before it starts or stops)
  std::function<void(int)> onZoom, onLens, onRing;
  juce::Rectangle<int> middle() const { return mid_; }   // compact: the room between the zoom keys and UNDO (a phone on its side puts the chords there)
  void mouseUp(const juce::MouseEvent&) override;
  void setZoom(int z){ if (lens2){ zRings.setActive(!song && (z == 0 || z == 3)); zMatrix.setActive(!song && (z == 1 || z == 2)); zRing.setActive(song); } else { zRings.setActive(!song && z == 0); zMatrix.setActive(!song && z == 1); zRing.setActive(!song && z == 2); zSong.setActive(song); } }
  void paint(juce::Graphics&) override;
  void resized() override;
  void tick() override;
  HwKey classic{ "CLASSIC" }, menu{ "MENU" }, play{ "PLAY" }, undo{ "UNDO" }, rec{ "REC" };
  HwKey zRings{ "RINGS", HwKey::Seg }, zMatrix{ "MATRIX", HwKey::Seg }, zRing{ "RING", HwKey::Seg }, zSong{ "SONG", HwKey::Seg };   // (the last: a tablet's; a phone's third is SONG)
  HwKey back;
  HwKey saved{ juce::String(juce::CharPointer_UTF8("SAVED \xc2\xb7 SHARE")) };   // a take has just stopped: for five seconds, where the sign that it was running was
  static constexpr juce::uint32 SAVED_MS = 5000;
  // a dot per ring (inside one: tap another to go there)
  struct Dots : public juce::Component, private juce::Timer {
    int n = 0, sel = 0; std::function<void(int)> onPick; std::function<void()> onName;
    juce::String name;                               // the ring's, under them
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent& e) override;   // as the finger lands, and along them as it slides. Held: its name
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override { stopTimer(); }
    void timerCallback() override;
    void pick(const juce::MouseEvent&);
    int at(juce::Point<int> p) const;
    juce::Point<float> centre(int i) const;         // where ring i's is
    static constexpr int HOLD_MS = 450;              // as every key's
    bool held_ = false;                              // held: the menu has the finger now
  } dots;
private:
  juce::String name_;
  juce::Rectangle<int> nameArea_, mid_;
  void showMenu();
};

class Deck : public juce::Component, public Watcher {
public:
  Deck();
  ~Deck() override { App::get().unwatch(this); }
  bool phone = false;
  bool keys = false;                                 // a phone: just the four keys in a row (Fill, Deja vu, Keep, Random)
  std::function<void()> onMore;                      // a phone: all of Perform
  std::function<void(int)> onKeep;                   // CAPTURE took that many rings
  std::function<void(const juce::String&, juce::Rectangle<int>)> onSay;   // a short line over that key (in the deck); none: it goes in a moment
  void paint(juce::Graphics&) override;
  void resized() override;
  void tick() override;
  void dejaLoop();                                   // DEJA VU held: how many bars it remembers
private:
  HwKey back{ "BACK", HwKey::Scene }, evolve{ "EVOLVE", HwKey::Scene };
  HwKey rec{ "REC", HwKey::Scene }, more{ "MORE", HwKey::Scene };
  HwKey fill{ "FILL", HwKey::Pad }, flow{ "FLOW", HwKey::Pad }, freeze{ "FREEZE", HwKey::Pad }, rnd{ "RANDOM", HwKey::Pad };
  HwKey deja{ juce::String(juce::CharPointer_UTF8("D\xc3\x89J\xc3\x80 VU")), HwKey::Pad }, keep{ "CAPTURE", HwKey::Pad };
  std::unique_ptr<HwFader> tension, dj;
  juce::Rectangle<int> capPerform_;
  double deja0_ = 0;
  // Evolve, dragged sideways on RANDOM (a tablet: on its own key): off, then a change every 8, 4, 2, 1 bars
  static constexpr int EVERY[5] = { 0, 8, 4, 2, 1 }; static int everyNow();
  int ev0_ = 0, evAt_ = -1;                          // where the drag began, and where it is (-1: none)
  void evolveKey(HwKey& k); void evolveDrag(HwKey& k, juce::Point<float> moved);
};

// the chords ahead: tap one to hear it, hold it to draw it again (a looped progression); the XY pad beside them
class Ribbon : public juce::Component, public Watcher, private juce::Timer {
public:
  Ribbon(){ App::get().watch(this); }
  ~Ribbon() override { App::get().unwatch(this); }
  bool showXY = true;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override;
  void frame(const euclid::LiveState& s);
  void hold(int k);                                  // a chord held long enough: drawn again
  const std::vector<App::ChordAt>& chords() const { return chords_; }
  juce::Rectangle<float> cell(int k) const;
private:
  int down_ = -1; bool rolled_ = false; double holdT0_ = 0;
  void timerCallback() override;
  std::vector<App::ChordAt> chords_; int forBar_ = -999; juce::uint32 forGen_ = 0; double step_ = -1; juce::uint32 lastAsk_ = 0;
  float x_ = 0.5f, y_ = 0.5f; bool xyDrag_ = false;
  juce::Rectangle<float> xyArea() const;
  void xyAt(juce::Point<float> p);
};

class Legend : public juce::Component, public Watcher, private juce::Timer {
public:
  Legend(){ App::get().watch(this); }
  ~Legend() override { App::get().unwatch(this); }
  bool row = false;                                  // a phone: one row of pills
  bool mutes = false;                                // a phone: two rows; a tap mutes (or ends its solo), a hold solos, while the finger's still down
  static constexpr juce::uint32 HOLD_MS = 300;
  void poll();                                       // a finger held long enough: its solo (its own timer asks; the checks do)
  void touchesLost(){ hands_.clear(); stopTimer(); } // the system took the fingers away
  std::function<void(int)> onHold;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override;
  juce::Rectangle<float> rowArea(int i) const;       // a ring's key
  juce::Rectangle<float> nameArea(int i) const, lampArea(int i) const;   // two rows: its name, its lamp
  bool tight() const;
private:
  juce::int64 sig_ = 0; int down_ = -1; bool onM_ = false; juce::uint32 downAt_ = 0;
  struct Hand { int finger = 0, key = -1; juce::uint32 at = 0; }; std::vector<Hand> hands_;   // (mutes: each finger its own key)
  void timerCallback() override { poll(); if (hands_.empty()) stopTimer(); }
  juce::Rectangle<float> muteArea(int i) const;
};

// M or S of the ring in hand, wherever that ring is open (Screen::placeQuiet says where). On the glass it's a key. In an open row's or the
// piano roll's head the view draws it, and this takes the touch. On a ring's full page it's beside DONE. It says when its finger lands
// and when it's gone; what that does is the Screen's
class QuietKey : public juce::Component {
public:
  enum Look { Glass, Head, Page };
  explicit QuietKey(bool isSolo);
  ~QuietKey() override;
  const bool solo;
  std::function<void()> onLand;
  std::function<void(bool taken)> onGone;            // taken: the system took the finger away
  void put(juce::Rectangle<int> touch, juce::Rectangle<float> face, Look look, bool on);   // (both in the parent's)
  juce::Rectangle<float> face() const { return face_; }
  bool isOn() const { return on_; }
  bool held() const { return finger_.has_value(); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  static void cancelTouch(int index = -1);           // the system took this finger away (-1: all of them)
private:
  juce::Rectangle<float> face_; Look look_ = Glass; bool on_ = false; std::optional<juce::MouseInputSource> finger_;
  void gone(bool taken);
};
// a short line over a key, while a finger's on it and a moment more; nothing to touch
class Hint : public juce::Component, private juce::Timer {
public:
  Hint(){ setInterceptsMouseClicks(false, false); }
  void say(const juce::String& s, juce::Rectangle<int> over, juce::Rectangle<int> within);   // (nothing: what's there goes in a moment)
  void brief(const juce::String& s, juce::Rectangle<int> over, juce::Rectangle<int> within){ say(s, over, within); startTimer(BRIEF_MS); }   // there long enough to be read, and gone
  void gone(){ timerCallback(); }                    // at once: what it told of has just been undone
  static constexpr int BRIEF_MS = 2600;
  juce::String text;
  void paint(juce::Graphics&) override;
private:
  void timerCallback() override { stopTimer(); setVisible(false); }
};
// - 6 +: how many rings there are, in the glass's top left corner while all of them are on it: far from the mutes, and free in RINGS and in
// GRID (over the names, before the step numbers). + adds one (eight at most), - takes the last one away (never the first four; undo brings it back)
class RingCount : public juce::Component {
public:
  std::function<void(int by)> onTap;                 // +1 or -1, also when there's nothing more to add or to take: the Screen says so
  static constexpr int W = 80, H = 32;               // as it's drawn; a finger has 6 more round it
  void put(juce::Rectangle<int> face, int rings);
  juce::Rectangle<int> face() const { return getLocalBounds().reduced(6); }
  juce::Rectangle<int> half(int by) const { const auto r = getLocalBounds(); return by < 0 ? r.withWidth(42) : r.withLeft(r.getRight() - 42); }
  void touchesLost(){ down_ = 0; repaint(); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
private:
  int at(juce::Point<int> p) const { return half(-1).contains(p) ? -1 : half(1).contains(p) ? 1 : 0; }
  int n_ = 0, down_ = 0;
};
// AUTOMATE: lit, what a hand does to a control while it plays is written in the block (Widgets.h: Writes). At the glass's top right, across from how many
// rings there are; with a ring open beside its M, the lamp alone
class MovesKey : public juce::Component {
public:
  static constexpr int W = 100, H = 32, SMALL = 38;    // as it's drawn; a finger has 6 more round it
  std::function<void()> onTap;
  void put(juce::Rectangle<int> face, bool on, bool playing, bool writing);
  juce::Rectangle<int> face() const { return getLocalBounds().reduced(6); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override { down_ = true; repaint(); }
  void mouseUp(const juce::MouseEvent& e) override { down_ = false; repaint(); if (getLocalBounds().contains(e.getPosition()) && onTap) onTap(); }
private:
  bool on_ = false, playing_ = false, writing_ = false, down_ = false;
};
// between them, in a few words, why the ring is quiet: MUTED, or whose solo it is (tapped: no more solos)
class QuietWhy : public juce::Component {
public:
  std::function<void()> onTap;
  void put(juce::Rectangle<int> touch, juce::Rectangle<float> text, juce::StringArray says, bool can, juce::Justification j);
  juce::String text() const { return says_[0]; }     // (the long way of saying it)
  bool can() const { return can_; }
  juce::StringArray lines() const;                   // as it's written: the longest way that fits
  void paint(juce::Graphics&) override;
  void mouseUp(const juce::MouseEvent& e) override { if (can_ && onTap && getLocalBounds().expanded(8).contains(e.getPosition())) onTap(); }
private:
  juce::Rectangle<float> area_; juce::StringArray says_; bool can_ = false; juce::Justification just_{ juce::Justification::centred };
};

// how many more things move the open ring than there are cables for: +2, and a tap opens the list
class MoreMoves : public juce::Component {
public:
  std::function<void()> onTap; int n = 0;
  void put(juce::Rectangle<int> where, int more){ if (more != n){ n = more; repaint(); } if (getBounds() != where) setBounds(where); setVisible(n > 0); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override { down_ = true; repaint(); }
  void mouseUp(const juce::MouseEvent& e) override { down_ = false; repaint(); if (getLocalBounds().expanded(6).contains(e.getPosition()) && onTap) onTap(); }
private: bool down_ = false;
};

// the selected ring's pages (Rhythm, Notes, Sound, Mod), the master's (Harmony, Mix, Song, Perform) with the middle
// held, or one step's (held on the rings) with a DONE key
class Context : public juce::Component, public Watcher {
public:
  juce::Rectangle<int> title() const;                // the ring's name on top of its pages (empty: the master's, a step's)
  Context();
  ~Context() override { App::get().unwatch(this); }
  bool master = false;
  void setMaster(bool m);
  int tab() const { return master ? mtab_ : tab_; }
  void setTab(int i){ if (master) mtab_ = juce::jlimit(0, 3, i); else tab_ = juce::jlimit(0, 3, i); cards_.setOpen(master ? 4 + mtab_ : tab_, false); resized(); repaint(); }
  void setStep(int ring, int step);                  // -1: back to the ring's or the master's pages
  std::function<void()> onDone;
  std::function<void(const juce::String&, juce::Component&)> onSay;   // (its strips of parts have something to say)
  bool stepShown() const { return stepEd_ != nullptr; }
  Perform& perform(){ return perform_; }
  bool performShown() const { return performVp_.isVisible(); }
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override;
  void settle(){ cards_.settle(); }                  // its cards at the end of any glide (snapshots)
  void setHead(int right, bool quiet){ if (right != headRight_ || quiet != headQuiet_){ headRight_ = right; headQuiet_ = quiet; repaint(0, 0, getWidth(), 46); } }   // M and S are up there: the generator ends here (-1: nothing there), and what makes the ring quiet goes under its name
private:
  RhythmPage rhythm; NotesPage notes; SoundPage sound; ModPage mod; HarmonyPage harmony; MixPage mix; SongPage song;
  Perform perform_; juce::Viewport performVp_;
  std::unique_ptr<StepEditor> stepEd_; HwKey done_{ "DONE" };
  int tab_ = 0, mtab_ = 0, headRight_ = -1; bool headQuiet_ = false;
  // the ring's four pages and the master's four as cards (ui/CardMenu): folded, each shows its main value
  eui::CardMenu cards_;
  void sizePerform();                                // Perform scrolls in its card: its width follows the card's
  juce::String sig_;
  juce::Component* page(int i);
};

class Strip : public juce::Component, public Watcher {
public:
  Strip();
  ~Strip() override { App::get().unwatch(this); }
  bool phone = false, master = false;
  bool grid = false;                                 // a phone on its side: all eight at once, two rows of four
  int lockRing = -1, lockStep = -1;                  // a step held on the rings: the knobs are that step's
  std::function<void()> onUnlock;                    // the name tapped while a step is locked
  int bank = 0;                                      // a phone shows four at a time
  std::function<void(int, bool)> onTouch;            // a knob held (its index), or let go
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override;
  void tick() override;
  LedKnob& knob(int i){ return *knobs_[(size_t)i]; }
private:
  std::array<std::unique_ptr<LedKnob>, 8> knobs_;
  juce::String key_, built_ = "-", name_, sub_;
  juce::Rectangle<int> info_, banks_[2];
  void build();
};

// what takes the play keys' place on a phone, over the bottom keys: the lit key's controls (rows::, KeyRows.h), or, a step
// held, everything about that step, with the steps beside it one tap away. More than fits goes on over the page: a key
// with a dash for each (not dots: those are a step's conditions). Each remembers the page it was on
class RingPanel : public juce::Component, public Watcher {
public:
  RingPanel();
  ~RingPanel() override { App::get().unwatch(this); }
  static constexpr int ROW = 44, GAP = 8;
  int face = 0;
  int lockRing = -1, lockStep = -1;
  int lane = -1; bool inside = false;                // the page of the lit tab's value (RingsView's VELOCITY to GATE), and whether its ring is on the glass
  std::function<void()> onDone;
  std::function<void(int)> onStep;                   // the step before (-1), or after
  std::function<bool()> onKeep;                      // keep what it just played (false: it hasn't played yet)
  rows::Open onOpen;                                 // a row's list, as tiles on the surface
  bool editing() const { return lockRing >= 0; }
  bool paged() const { return editing() || lane >= 0; }   // not a key's: a page of its own, with DONE
  void setLane(int l, bool in){ if (l != lane || in != inside){ lane = l; inside = in; built_ = false; tick(); } }
  void paint(juce::Graphics& g) override;            // the value's name, over its rows
  std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> onLook;   // Sound's: the sound, small, over MORE (look: the way to the Wave view)
  void setStep(int ring, int step);                  // -1: back to the face
  void setFace(int f){ if (f != face){ face = f; built_ = false; tick(); } }
  void firstPage(){ at_[(size_t)face] = 0; }         // (a key tapped opens on it)
  int pages() const { return (int)pages_.size(); }
  int page() const { return juce::jlimit(0, juce::jmax(0, pages() - 1), at_[slot()]); }
  void nextPage();
  void resized() override;
  void tick() override;
  HwKey onOff, prev{ "<" }, next{ ">" }, more, done{ "DONE" }, look;   // over a step's rows (more: the next page, beside a key's too)
private:
  rows::Rows rows_; std::vector<std::vector<std::vector<int>>> pages_;   // page, line, rows on it
  std::array<int, 8> at_{};
  HwKey* keep_ = nullptr;
  bool built_ = false; juce::String sig_, part_; juce::uint32 loads_ = 0;
  bool reply_ = false; juce::uint32 saidAt_ = 0;     // an answering ring (nothing of its own to keep); when CAPTURE said why not
  juce::Rectangle<int> title_;
  size_t slot() const { return editing() ? 7 : lane >= 0 ? 6 : (size_t)face; }
  std::array<HwKey*, 5> head(){ return { &onOff, &prev, &next, &more, &done }; }
  void build(); void paginate(int height); void headText(); void keepText();
};

void shareCrashes(const juce::Array<juce::File>& files);
std::unique_ptr<juce::Component> makeAbout();       // Menu > About: the version, and whose work is in it, with the licences (Credits.cpp)
void showAbout(juce::Component* over);
juce::AlertWindow* makeOscDialog(bool low = false);                // Menu > OSC out... (not shown yet: the caller owns it)   // the crash reports, to send

class WaveView;                                      // the glass as the ring's sound (WaveView.h)

class LineView;
class Screen : public juce::Component, public Watcher, public LineHost {
public:
  Screen();
  ~Screen() override;
  enum Layout { Phone, Wide, Side };                 // Side: a phone turned on its side (Phone: a phone upright)
  Layout layout() const {
    const int w = getWidth(), h = getHeight();
    if (w > h && h < 600 && w >= 600) return Side;
    return w >= 900 && w > h ? Wide : Phone;
  }
  bool zoomUi() const { const auto l = layout(); return l == Phone || l == Side; }   // a phone, either way up: the zoom design
  juce::BorderSize<int> insets;
  std::function<void()> onClassic;
  void paint(juce::Graphics&) override;
  void resized() override;
  void tick() override;
  void frame();                                      // tests: one frame of the rings, the ribbon, the knobs' light
  eui::RingsView rings;
  TopBar top; Deck deck; Ribbon ribbon; Legend legend; Context ctx; Strip strip;
  PartStrip letters;                                 // the parts, under the glass while it shows all the rings
  SongView song; SongPanel songKeys{ song };         // SONG, the third key: over the glass, and what's under it in place of the play keys
  LiveView mix; LiveKeys mixKeys{ mix }; Chips side{ "Side", { "LIVE", "SONG" } };   // ... its other side, LIVE, and the two words that change it
  bool songUp() const { return song_; }
  bool liveUp() const { return song_ && live_; }
  void ownWho();                                     // SONG, a block held: the strip is its letters
  void setSide(bool live);                           // while it plays nothing changes in what's heard: LIVE takes over as it is; SONG leads from the picked section, on the next bar
  void openSong(bool on);
  HwKey tabDeck{ "PERFORM", HwKey::Key }, tabCtx{ "RING", HwKey::Key };
  int sheet = 0;                                     // a phone on its side: 0 none, 1 Perform, 2 the ring
  const void* sampleBuf_ = nullptr;                  // the sample the sound face's record was drawn from
  // a phone upright
  RingPanel panel;
  eui::KeySurface surface;                           // over the panel: what a key opens into
  std::unique_ptr<FaderBank> bank;                   // Tension and the macros (a phone)
  eui::LivingKey faceR{ surface };                   // Rhythm: the key is the menu (its tiles: the generators)
  eui::LivingKey pick{ surface };                    // whose tiles a row's list opens as (never seen itself)
  eui::LivingKey faceN{ surface };                   // Notes: what the ring plays (its tiles), its octave (sideways)
  eui::LivingKey faceS{ surface };                   // Sound: its kit and seven more (its tiles), its timbre or pitch (sideways)
  HwKey more{ "" }, pageDone{ "DONE" };
  // M and S of the ring in hand, and why it's quiet: over the glass, the same place whatever is open under it. A tap stays, a hold (over 0.3 s)
  // lasts as long as the finger; either way it's heard as the finger lands
  QuietKey quietM{ false }, quietS{ true }; QuietWhy quietWhy; MoreMoves moreMoves; RingCount count; MovesKey movesKey; Hint hint;
  static constexpr juce::uint32 HOLD_MS = 300;
  static void touchesLost(int index = -1);           // the system took a finger away (-1: all of them)
  std::unique_ptr<WaveView> wave;                    // over the rings while SOUND's controls show, once its small picture is tapped
  std::unique_ptr<LineView> line;                    // over the rings too: one control's AUTOMATION, large
  void openLine(const Param& p, int ring) override; void noRoom(juce::Component& c) override; void closeLine(); bool lineOn() const { return line_; }
  bool line_ = false;
  bool waveOn() const { return glass_; }
  void setWave(bool on);
  std::array<eui::LivingKey*, 3> faces(){ return { &faceR, &faceN, &faceS }; }
  int foot = 0;                                      // the strip along the foot of the screen where a swipe goes home: no keys there
  bool clearAt(juce::Point<int> hole) const;         // a phone's camera there has no key under it: no room to leave for it
  juce::Rectangle<int> notBack() const;              // on the screen: where a sideways drag is a key's, and not Android's Back
  int shown = -1;                                    // the key whose controls are over the bottom keys; -1: the play keys, as on the first screen
  static constexpr int PLAY_H = 220;                 // upright: how high the play keys are, on every screen
  int page = 0;                                      // a full page over it all: 0 none, 1 the ring's pages, 2 the master's
  void openPage(int p);
  void setFace(int f);                               // that key's controls (0 Rhythm, 1 Notes, 2 Sound), or the play keys (-1)
  void tapFace(int f);                               // a key tapped: its controls; the lit one: the play keys again
  bool keysUp() const { return !song_ && (rings.zoom() >= 2 || (rings.zoom() == 1 && rings.rowOpen())); }   // one ring in hand: its keys are up
  bool back();                                       // Android's back: a page, the step, out of the ring, the grid; false: the main screen, with nothing open
  void setLane(int lane);                            // the lit tab's value: its page (-1: closed)
  void setLock(int ring, int step);                  // a step on the knobs and the pages (-1: let go)
  void showPatterns();                               // the patterns: built in, yours, save, open, share
  Guide guide;                                       // the tour (the first time a phone opens it; the menu's How it works)
  void showGuide();
  static inline bool guideOff = false;               // tests and snapshots: no tour
  bool guideChecked_ = false;
  bool master() const { return master_; }
  void setMaster(bool m);
private:
  std::array<uint64_t, euclid::MAX_RINGS> movesOf_{}; int ticks_ = 0; bool animated_ = true;
  std::vector<juce::Rectangle<int>> screens_;        // the black screens, with their bezels
  int lastSel_ = -1;
  juce::String names_;
  bool master_ = false, wasUp_ = false, song_ = false, live_ = true;
  struct Held { int ring = -1; bool down = false, was = false; juce::uint32 at = 0, of = 0; };
  uint32_t evolves_ = 0;                             // Evolve's changes, as far as they've been shown
  std::array<Held, 2> held_;                         // M's finger, S's: the ring it landed on, what that was, when, in which pattern
  void quietLand(bool solo); void quietGone(bool solo, bool taken);
  void placeQuiet();                                 // where they are now, and what they say
  void ringsBy(int by);                              // one ring more, or the last one gone
  void toRing(int i);                                // another ring in hand (a dot, a row): the only solo comes along
  void playKeys(juce::Rectangle<int> b);             // the ring keys, Tension and the macros, FILL DEJA VU CAPTURE RANDOM
  // the Rhythm key: the ring as each generator would have it (worked out as the tiles open: what's drawn is what's heard,
  // and what's kept), and the ring as it is
  std::array<euclid::Ring, App::GENS> gens_; std::array<App::Picture, App::GENS> pics_;
  int gensRing_ = -1, gensOn_ = -1; juce::uint32 gensOf_ = 0, gensAt_ = 0; juce::String gensSig_;
  App::Picture now_; int nowPos_ = -1; double nudge0_ = 0;
  int pickRing_ = -1; juce::uint32 pickOf_ = 0;       // the ring and the pattern a row's list was opened for
  std::array<size_t, euclid::MAX_RINGS> heardSig_{}; juce::uint32 heardOf_ = 0;
  void showList(rows::Tiles t);
  void dock(juce::Rectangle<int> b, int gap);         // the keys
  void letGo();                                       // whatever the keys have open or in hand: as it was
  void bindRhythm();
  std::vector<eui::KeySurface::Tile> rhythmTiles();
  void rhythmTick();
  // Notes and Sound (ScreenKeys.cpp). What a key's tiles were opened for: another ring or another pattern under the finger
  // since, and they're not its tiles any more
  struct Opened { int ring = -1, on = -1; juce::uint32 of = 0, at = 0; juce::String sig; };
  Opened opened();
  bool follow(eui::LivingKey& k, Opened& o, const juce::String& sig);   // each frame; true: it's in sight
  bool hearing(const Opened& o, int k);               // tile k is under the finger: true, and it's to be put in the ring's place
  void bindNotes();
  std::vector<eui::KeySurface::Tile> notesTiles();
  void notesTick();
  Opened parts_; std::array<euclid::Ring, 6> part_; std::vector<App::Ahead> partA_;
  App::Ahead next_; juce::String nextSig_; int nextPos_ = 0; juce::uint32 nextAt_ = 0; euclid::Ring wasN_;
  void bindSound(); void bindWave();
  std::vector<eui::KeySurface::Tile> soundTiles();
  void soundTick();
  void hearLine(int k, bool now);                     // stopped: the k-th note of its line (now: tapped, and not on the way through many)
  void hearOnce();                                    // stopped: the selected ring's first hit, as it is now
  Opened snd_; double sndMid_ = 60, wasS_ = 0; juce::uint32 heardAt_ = 0;
  int mineWas_ = 0; bool glass_ = false, mineOn_ = false;              // the glass is the sound; SOUND's tiles are your own
  bool doorOn() const { return zoomUi() && keysUp() && shown == 2 && !page && !panel.editing(); }   // the small picture's in sight
  sounds::Shape kitShape_; const void* kitOf_ = nullptr;
  std::shared_ptr<sounds::Saved::Pic> made_, madeNow_; std::string madeOf_; juce::uint32 madeAt_ = 0;   // how its sound goes, when it isn't one of the eight: worked out in the background
  std::array<float, 64> wave_{}; bool waveOn_ = false; float waveLit_ = 0; int waveRing_ = -1; juce::uint32 waveGen_ = 0;   // the last its ring sounded: a few turns of its wave
};
