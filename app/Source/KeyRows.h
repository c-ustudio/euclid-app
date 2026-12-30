// The rows a key's pages are made of, one under the other over the keys: a fader (HwFader), a few choices side by side
// (SegRow), a number with - and + (NumRow), one of many (PickRow: a step at a time, or all of them as tiles on the
// surface), and keys that do something (KeysRow). Each is as wide as the panel and at least a thumb high, follows the
// engine by itself, and makes one undo step for one gesture.
#pragma once
#include "Params.h"
#include "LivingKey.h"

class HwKey;

namespace rows {

constexpr int LABEL = 92;                             // where the values start, on every row
void label(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, juce::Colour c);
void readout(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& lab, const juce::String& val, float right = 12);   // a small black screen: a name and its value

using Get = std::function<int(const Engine&, const Sound&)>;
using Set = std::function<void(Engine&, Sound&, int)>;

// a few choices, all in sight: tap one, or slide along them and let go
class SegRow : public juce::Component, public Watcher {
public:
  SegRow(juce::String label, juce::StringArray options, Get g, Set s, bool hear = false);
  ~SegRow() override { App::get().unwatch(this); }
  juce::Rectangle<float> chip(int k) const;
  int value() const { return v_; }
  int size() const { return options_.size(); }
  int words = LABEL;                                  // how much of it is its name's
  void rename(const juce::String& s, juce::Colour c){ if (s != label_ || c != ink_){ label_ = s; ink_ = c; repaint(); } }   // (a row for whichever ring is asked about)
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override { const int n = get_(E, S); if (n != v_){ v_ = n; dirty_ = true; } }
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
private:
  juce::String label_; juce::Colour ink_; juce::StringArray options_; Get get_; Set set_; bool hear_;
  int v_ = -1, at_ = -1; bool dirty_ = true;
  int under(juce::Point<float> p) const;
};

// a number: - and + at its sides, or dragged sideways
class NumRow : public juce::Component, public Watcher {
public:
  explicit NumRow(Param p);
  ~NumRow() override;
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override { const double n = p_.get(E, S); if (n != v_){ v_ = n; dirty_ = true; } if (!p_.dst.empty() && moved.pull(p_, E, S)) dirty_ = true; }
  void tick() override { if (!p_.dst.empty() && moved.tick(p_, v_)) dirty_ = true; if (dirty_){ dirty_ = false; repaint(); } }
  HwKey& key(bool up){ return up ? *plus_ : *minus_; }
  bool small = false;                                 // half a row: its keys narrower, its name over its value
  std::function<double(double v, int d)> by;          // what - and + make of it, when it isn't one step
  Writes writes;                                      // AUTOMATE, while the finger is on it
  Moved moved;                                        // what moves it: its name on the small screen, a tap there, a mark along its foot
  juce::Rectangle<float> screen() const { return read_.toFloat(); }
private:
  Param p_; double v_ = 0, v0_ = 0; bool dirty_ = true, moved_ = false;
  void step(int d);
  std::unique_ptr<HwKey> minus_, plus_; juce::Rectangle<int> read_;
  void set(double v, bool undoable);
};

// what PickRow and the pages open on the surface: any list as tiles, heard as the finger slides over them
struct Tiles {
  juce::String name; int columns = 4; int current = -1;
  std::vector<eui::KeySurface::Tile> tiles;
  std::function<void(int)> hear, keep;                // hear(-1): as it was
};
using Open = std::function<void(Tiles)>;

// one of many: its name on a small screen (tap: all of them as tiles), one back and one on at its sides
class PickRow : public juce::Component, public Watcher {
public:
  PickRow(juce::String label, juce::StringArray options, Get g, Set s, Open open, bool hear = false, int columns = 4);
  ~PickRow() override;
  std::function<void(int k, juce::Graphics&, juce::Rectangle<float>, juce::Colour)> picture;
  std::function<bool(int k)> drawn;                   // the picture says it all: no word with it, on its tile or on the row
  bool alone = true;                                  // it changes only this ring: heard as you slide (else: when you let go)
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override { const int n = get_(E, S); if (n != v_){ v_ = n; dirty_ = true; } }
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
  void showAll();
  HwKey& key(bool up){ return up ? *next_ : *prev_; }
private:
  juce::String label_; juce::StringArray options_; Get get_; Set set_; Open open_; bool hear_; int columns_;
  int v_ = -1; bool dirty_ = true;
  std::unique_ptr<HwKey> prev_, next_; juce::Rectangle<int> read_;
  void step(int d);
};

// SOURCE, SIDECHAIN's: a dot for each other ring, in its colour. Tap one, or slide along them and let go; its name is under SOURCE
class ByRow : public juce::Component, public Watcher {
public:
  ByRow();
  ~ByRow() override { App::get().unwatch(this); }
  juce::Rectangle<float> dot(int k) const;            // where a finger finds the k-th
  int size() const { return (int)names_.size(); }
  int ringAt(int k) const { return k < App::get().sel ? k : k + 1; }   // the k-th: every ring but the one it's for
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override;
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
private:
  juce::StringArray names_; int by_ = -1, at_ = -1; bool on_ = false, dirty_ = true;
  int under(juce::Point<float> p) const;
};

// keys side by side that do something at once
class KeysRow : public juce::Component {
public:
  struct K { juce::String text; std::function<void()> click; };
  explicit KeysRow(std::vector<K> ks);
  ~KeysRow() override;
  void resized() override;
  HwKey& key(int i){ return *keys_[(size_t)i]; }
  int size() const { return (int)keys_.size(); }
private:
  std::vector<std::unique_ptr<HwKey>> keys_;
};

// a line of words: what the rows over it do
class SayRow : public juce::Component {
public:
  explicit SayRow(juce::String words) : words_(std::move(words)){ setName("Says"); setInterceptsMouseClicks(false, false); }
  void paint(juce::Graphics&) override;
  juce::String words() const { return words_; }
private:
  juce::String words_;
};

std::unique_ptr<juce::Component> fader(Param p);

// a row on a page. Pages longer than the room there is go on on the next one; with: the row it can share a line with first
struct Row { std::unique_ptr<juce::Component> c; int page = 0; int units = 1; int with = -1; };
using Rows = std::vector<Row>;

// ----- the pages (KeyPages.cpp) -----
Rows stepRows(int ring, int step, const Open& open);  // one step: everything it can have
Rows rhythmRows(std::unique_ptr<juce::Component> keep);
Rows notesRows(const Open& open);
Rows laneRows(int lane, bool inside);                 // the lit tab's value: with the steps, or going round at a length of its own (inside: its ring is on the glass)
Rows soundRows();                                     // page 1: what shapes the sound; 2: how loud, and SIDECHAIN; 3: its model, and where it is

void drawCondition(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour ink, int a, int b);   // a of b: b dots, the a-th lit

// a step as it plays: a Grid ring's (or one you pinned) as written; a generator's as it draws it
euclid::Cell shownCell(const euclid::Ring& t, int s);
// a step's value. wake: changing it on a rest makes it play
Param cellP(int ring, int step, juce::String label, double lo, double hi, double def, double by, std::function<double(const euclid::Cell&)> g,
            std::function<void(euclid::Cell&, double)> set, std::function<juce::String(double)> fmt = {}, bool wake = false);
int ownOf(const euclid::Ring& t, int lane);           // how long that value goes round by itself (RingsView's VELOCITY to GATE; 0: it's the steps')
double ownValue(int lane, float v);                   // a value of it as the glass has it, for the ring
bool hasLine(const euclid::Ring& t);                  // its notes come from a line: the rhythm says when, the line which
bool ownNotes(const euclid::Ring& t);                 // each step has a note of its own
juce::String midiName(int note);
juce::StringArray roleNames();
int roleIndex(const euclid::Ring& t);
// the ring playing another part (its note, chords, arp, bass, melody, a line of notes), in that part's own register: the octave only moves
// when what the sound makes of it would be out of it. A ring that has the part already is as it was
euclid::Ring asRole(const Engine& E, const euclid::Ring& t, const euclid::RingSound* s, int role);
int soundShift(const euclid::RingSound* s);           // how many semitones off its sound plays what it's given (its octave and pitch)
void octaveBy(euclid::Ring& t, int d);                // the ring's notes, so many octaves up (an answering ring: what it adds to the other's)
juce::String notesValue(const euclid::Ring& t);       // what it plays, in a few letters
juce::String roleName(const euclid::Ring& t);

}  // namespace rows
