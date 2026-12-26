// SONG, the third key beside RINGS and GRID: the parts one after another. On the glass a row a ring, as in GRID, and a column a section, as
// wide as it's long; under it what the picked section has, and KEEP WHAT I JUST PLAYED.
#pragma once
#include "App.h"
#include "Blocks.h"
#include "KeyRows.h"

class SongView : public juce::Component, public Watcher, private juce::Timer {
public:
  static constexpr int LANE = 15, LANES = 4, TOP = 50, LEFT = 66, WIDE = 44, LOW = 44, HIGH = 64, EDGE = 20, HOLD_MS = 340; static constexpr float ONE_LINE = 0.85f;   // the headers' and the names' room; a section, a row at least and at most; the edge to pull
  SongView();
  ~SongView() override;
  std::function<void(const juce::String&)> onSay; std::function<void()> onHush;   // a short line; GO TO has its answer: no line any more
  int picked = 0;                                    // the section the panel is for
  bool follow = true;                                // it goes along with what plays, until a finger picks one
  void opened();                                     // shown again: where the song is
  void pick(int s);                                  // ... and slid into sight
  void say(const juce::String& s){ if (onSay) onSay(s); }
  // where things are (also for the checks)
  juce::Rectangle<int> head(int s) const, block(int s, int ring) const, plus() const;
  std::vector<juce::Rectangle<float>> marks(int s, int ring) const;   // where that ring's hits are on its block: its whole turn, two steps or more to a mark where they don't fit
  // where a section goes when it isn't just on: a line to where GO TO goes, a small mark for the others, in lanes between the headers and the rows
  struct Road { int from = 0, to = -1, then = 0, chance = 100, lane = 0, in = 0; bool line = false; };   // (in: which of the ones that end there)
  const std::vector<Road>& roads() const { return roads_; }
  int roadsH() const { return lanes_ ? lanes_ * LANE + 4 : 0; }
  juce::Point<float> ends(const Road& q) const;      // a line's x where it leaves, and where it arrives
  juce::Rectangle<float> beside(const Road& q) const;   // where its per cent is (or its mark, and that)
  void aim(bool on);                                 // GO TO: the next header tapped is where the picked section goes
  bool aiming() const { return aim_ >= 0; }
  // a block held: the ring that has it, there, and the letters under the glass are its own (-1: none is)
  void paint(int s, int ring);                       // that block as the finger wants it: silent, or heard
  int ownS() const { return ownS_; }  int ownR() const { return ownR_; }
  std::function<void()> onOwn;                       // one is held, another one, or none now
  void own(int s, int ring);
  void setOwn(int what);                             // it's that part's there, or a random one's (Section::ANY)
  int ownLit() const;                                // what it is now
  int comes() const { return tops_.isVisible() || comes_ >= 0 ? comes_ : -1; }   // the section whose header blinks
  juce::String top(int s) const;                     // "2x2 +1" on its header: bars, times, key; or which time it is
  int sections() const { return (int)now_.rows.size(); }
  int slid() const { return (int)slide_; }
  float playhead() const { return head_.at; }        // -1: it isn't there
  int drawn = 0;                                     // how often the blocks were drawn again (the checks: only when they changed)
  void inHand();                                     // the header under the finger has been held: it's carried now; or the block: its letters
  void touchesLost();
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound&) override;
  void tick() override;
private:
  struct Look {                                      // all that's drawn
    std::vector<euclid::Section> rows; std::vector<PartBlocks> parts; std::vector<uint32_t> mutes; std::vector<juce::String> names; double bpm = 0; int bars = 0, row = -1, time = 0; std::array<int, euclid::MAX_RINGS> any{}; int at = -1;   // bars: how long it is (-1: it hasn't got a length); row, time: the one that plays, if it plays more than once; at, any: the one that plays, if it has a ? block, and what's there now
    bool same(const Look& o) const;
  } now_, shown_; std::vector<blocks::Kept> read_;
  struct Blocks : juce::Component { explicit Blocks(SongView& v) : of(v) { setInterceptsMouseClicks(false, false); setBufferedToImage(true); } void paint(juce::Graphics& g) override { of.drawBlocks(g); } SongView& of; } blocks_{ *this };   // kept as a picture: only the line goes over it
  struct Head : juce::Component { Head(){ setInterceptsMouseClicks(false, false); } void put(float x, int h); void paint(juce::Graphics&) override; float at = -1; } head_;
  struct Tops : juce::Component { explicit Tops(SongView& v) : of(v) { setInterceptsMouseClicks(false, false); } void paint(juce::Graphics&) override; SongView& of; } tops_{ *this };   // a white line round the header that comes next, or round all of them: it comes and goes
  std::vector<Road> roads_; std::vector<euclid::Section> laid_; int lanes_ = 0; void layRoads(); void drawRoads(juce::Graphics&) const;
  int aim_ = -1, comes_ = -1; juce::uint32 since_ = 0;
  void drawBlocks(juce::Graphics&); void redraw(){ drawn++; blocks_.repaint(); }
  float px() const;                                  // a bar's width
  int width(int s) const, left(int s) const;         // (left: as it's slid now)
  float over() const, under() const;                 // how far the columns, the rows can slide
  int top() const { return TOP + roadsH(); }         // where the rows begin
  int rowH() const; juce::Rectangle<int> rows() const;
  int column(float x) const, row(float y) const;
  uint32_t partly(const euclid::Section& w) const { uint32_t m = juce::isPositiveAndBelow(w.p, (int)now_.mutes.size()) ? now_.mutes[(size_t)w.p] : 0u; for (int r = 0; r < euclid::MAX_RINGS; r++) if (w.on[(size_t)r] != euclid::Section::OWN) m &= ~(1u << r); return m; }   // silent as the part has it (one with a block of its own plays)
  uint32_t mutes(const euclid::Section& w) const { return w.m >= 0 ? (uint32_t)w.m : partly(w); }
  int from(int s, int ring) const { const auto& w = now_.rows[(size_t)s]; const int o = w.on[(size_t)ring]; return o == euclid::Section::ANY ? s == now_.at ? now_.any[(size_t)ring] : -1 : juce::jlimit(0, juce::jmax(0, (int)now_.parts.size() - 1), o >= 0 ? o : w.p); }   // the part that ring's block is from there (?, until it plays: -1)
  const Block& what(int s, int ring) const { static const Block any{ 0, 16, ring, true, false }; const int p = from(s, ring); return p < 0 || p >= (int)now_.parts.size() ? any : now_.parts[(size_t)p][(size_t)ring]; }
  void change(int s, const euclid::Section& w);      // the first change of a touch is the one Undo takes back
  void paintAt(juce::Point<float> p);
  void reveal(int s);
  void timerCallback() override; bool lost() const { return finger_ >= 0 && fingerN_ != sections() && what_ != Slide && what_ != Names; }   // a section came or went under the finger
  enum What { None, Tap, Size, Carry, Slide, Press, Paint, Names, Add } what_ = None;
  int finger_ = -1, on_ = -1, bars0_ = 1, wasPicked_ = 0, fingerN_ = 0, ring_ = -1, ownS_ = -1, ownR_ = -1; bool kept_ = false, set_ = false; float slide0_ = 0, held_ = 0; juce::Point<float> last_;
  float slide_ = 0, to_ = 0, down_ = 0; juce::uint32 of_ = 0;
};

// under the glass: the picked section's bars, key and fill, how many times and what comes then, its place, a copy of it; and what was played, as the song.
// In a lower room it slides up and down under the finger, and no row gets lower than a key
class SongPanel : public juce::Component, public Watcher {
public:
  static constexpr int ROWS = 6, LEAST = ROWS * 44 + (ROWS - 1) * 4;
  explicit SongPanel(SongView& v);
  ~SongPanel() override;
  void resized() override;
  void tick() override;
  void mouseDown(const juce::MouseEvent& e) override { touched(e.eventComponent); }
  std::unique_ptr<rows::NumRow> bars, key, times, chance; std::unique_ptr<rows::SegRow> fill;
  Chips then{ "Then", { "NEXT", "STAY", "RANDOM", "GO TO", "END" } };
  std::unique_ptr<HwKey> earlier, later, copy, del, keep, loop;
  int over() const { return getHeight() >= LEAST ? 0 : rowH() * ROWS + (ROWS - 1) * 4 - getHeight(); }   // how far it can slide
  int rowH() const;                                   // (it slides: such that a row is cut in half at the foot, so it's seen that there's more)
  int slid() const { return slid_; }
  juce::Component& hand() { return cover_; }         // what a finger touches when it slides
private:
  void touched(juce::Component* on);                 // (a finger on any of it: that section is in hand)
  std::vector<juce::Component*> all() const;
  void lay();
  // over all of it when it slides: a tap or a sideways pull is the row's under it, up and down is the panel's
  struct Cover : juce::Component {
    explicit Cover(SongPanel& p) : of(p) {}
    void paint(juce::Graphics&) override; void mouseDown(const juce::MouseEvent&) override; void mouseDrag(const juce::MouseEvent&) override; void mouseUp(const juce::MouseEvent&) override;
    SongPanel& of; juce::Component::SafePointer<juce::Component> on; int from = 0, finger = -1; bool slides = false;
  } cover_{ *this };
  SongView& view_; int slid_ = 0;
};
