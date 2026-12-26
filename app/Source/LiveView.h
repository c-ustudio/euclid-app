// LIVE, SONG's other side: a column a part and a row a ring, and every ring on a block of its own. Tap one and that ring goes there, on the beat,
// the bar or four bars; the bright one again, and it's silent; a letter, and all of them go. As many fingers as there are. A ring's name: it can go
// from block to block by itself. What was played is written down (KEEP WHAT I JUST PLAYED).
#pragma once
#include "Blocks.h"
#include "KeyRows.h"

class SongView;

class LiveView : public juce::Component, public Watcher {
public:
  static constexpr int TOP = 50, LEFT = 66, WIDE = 48, MOST = 128, LOW = 44, HIGH = 84, PLUS = 50;   // the letters' and the names' room; a column, a row at least and at most
  LiveView();
  ~LiveView() override;
  static constexpr int NOBODY = -2, ALL = -1;        // whose BY ITSELF is open: nobody's, all of them, or a ring's
  std::function<void(const juce::String&)> onSay;
  std::function<void()> onWho;                       // BY ITSELF opened, closed, or is another ring's
  int who() const { return who_; }
  void setWho(int w);
  static juce::String goes(const euclid::ByItself& s);   // "? 2 50%", under its name (an arrow before NEXT's: drawn)
  void opened();                                     // shown again: home in sight
  // where things are (also for the checks)
  juce::Rectangle<int> head(int part) const, block(int part, int ring) const, plus() const, name(int ring) const, all() const;
  int parts() const { return (int)now_.parts.size(); }
  int rings() const { return (int)now_.names.size(); }
  int slid() const { return (int)slide_; }
  float under() const;                               // how far the rows can move
  enum Is { Rests, Plays, Leaves, Comes };           // a block: dark; it plays; it does until the ring goes; that's where to (a ring that goes silent: Leaves)
  Is is(int part, int ring) const;
  bool waits(int ring) const { return now_.to[(size_t)ring] != Engine::NOTHING; }
  float line(int ring) const { return lines_[(size_t)ring].at; }   // where it is along its block (-1: it isn't there)
  int drawn = 0;                                     // how many blocks were drawn again (the checks: only what changed)
  void touchesLost();
  void resized() override;
  void down(int finger, juce::Point<float> p), drag(int finger, juce::Point<float> p), up(int finger, juce::Point<float> p);
  void mouseDown(const juce::MouseEvent& e) override { down(which(e), e.position); }
  void mouseDrag(const juce::MouseEvent& e) override { drag(which(e), e.position); }
  void mouseUp(const juce::MouseEvent& e) override { up(which(e), e.position); }
  void pull(const Engine& E, const Sound&) override;
  void tick() override;
private:
  static int which(const juce::MouseEvent& e){ return e.source.getType() == juce::MouseInputSource::InputSourceType::pen ? 10 : e.source.getIndex(); }   // (a pen is one more finger)
  struct Look {                                      // all that's drawn, but the lines that go along and what blinks
    std::vector<PartBlocks> parts; std::vector<uint32_t> mutes; std::vector<juce::String> names; int home = 0, next = -1;
    std::array<int, euclid::MAX_RINGS> on{}, to{}; std::array<euclid::ByItself, euclid::MAX_RINGS> self{}; std::array<bool, euclid::MAX_RINGS> mute{}, hushed{};   // the block it's on, what it waits for; and is it silent, or another one's solo hushes it
  } now_, shown_; std::vector<blocks::Kept> read_;
  struct Blocks : juce::Component { explicit Blocks(LiveView& v) : of(v) { setInterceptsMouseClicks(false, false); setBufferedToImage(true); } void paint(juce::Graphics& g) override { of.draw(g); } LiveView& of; } blocks_{ *this };   // kept as a picture
  struct Line : juce::Component { Line(){ setInterceptsMouseClicks(false, false); } void put(float x, juce::Rectangle<int> b); void paint(juce::Graphics&) override; float at = -1; };   // over it: where each ring is
  struct Frame : juce::Component { Frame(){ setInterceptsMouseClicks(false, false); } void paint(juce::Graphics&) override; };   // ... and what it waits for
  struct Over : juce::Component { Over(){ setInterceptsMouseClicks(false, false); } } over_;          // (both under the letters and beside the names)
  std::array<Line, euclid::MAX_RINGS> lines_; std::array<Frame, euclid::MAX_RINGS> frames_; Frame letter_;
  void draw(juce::Graphics&); void redraw(){ drawn += parts() * rings(); blocks_.repaint(); }
  int width() const, rowH() const, left(int part) const; float over() const; juce::Rectangle<int> rows() const;
  int column(float x) const, row(float y) const;
  void reveal(int part), revealRing(int ring);
  struct Finger { enum What { None, Launch, Hush, Letter, Add, All, Slide, Names } what = None; int part = -1, ring = -1; juce::Point<float> from, last; float at0 = 0; };
  std::array<Finger, 11> fingers_; bool touched() const { for (auto& f : fingers_) if (f.what != Finger::None) return true; return false; }
  void touch(Finger& f, juce::Point<float> p, bool first);
  float slide_ = 0, to_ = 0, down_ = 0; juce::uint32 of_ = 0; int who_ = NOBODY, wide_ = 0; std::array<juce::uint32, euclid::MAX_RINGS + 1> since_{};   // since_: when each began to wait (its line begins lit), and a whole part
};

juce::String plusPart();                             // + : what plays now is a part of its own; and what to say about it
void keepWhatIPlayed(SongView& song, std::function<void()> then = {});   // as the song, which plays it from the start at once; then: SONG is shown (nothing's been played yet: it only says so)

// under the glass: BY ITSELF when it's asked for, what's held or thrown while it plays, and what was played as the song
class LiveKeys : public juce::Component, public Watcher {
public:
  explicit LiveKeys(LiveView& v);
  ~LiveKeys() override;
  Chips when{ "On the", { "BEAT", "BAR", "4 BARS" } };                   // when what's tapped lands: the screen puts it beside LIVE | SONG
  bool tall() const { return rows() > 2; }          // a ring is chosen: its keys are there too
  int least() const { return rows() * 44 + (rows() - 1) * 4; }  int most() const { return rows() * (rows() > 2 ? 52 : 72) + (rows() - 1) * 8; }   // how high
  std::unique_ptr<HwKey> fill, dice, home, keep;
  std::unique_ptr<rows::SegRow> how, every; std::unique_ptr<rows::NumRow> chance;   // BY ITSELF
  void resized() override;
  void tick() override;
private:
  LiveView& view_; int rows() const { return view_.who() == LiveView::NOBODY ? 2 : 5; }
};
