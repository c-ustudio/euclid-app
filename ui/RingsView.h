// The rings, live: every ring's steps around one middle, the playhead and each hit as it's heard, the tempo in the
// middle. Pinch (or the host's zoom keys) to see them as a matrix, then just the selected ring with its lanes.
// It reads the live view (euclid::LiveBus) by itself each frame, and says what a gesture means through callbacks,
// so the app and the plugin each decide what to do with it.
//
// Rings: tap a step to add or remove a hit; tap near a ring to pick it; drag along a ring to rotate it (flick it and
// it spins, then settles on a step); drag a ring into the middle to mute it, out past the edge to solo it; hold a
// step or a ring for more; tap the middle to play, drag it up and down for the tempo, hold it for the master.
// Two fingers: spread or pinch to zoom, twist to add or take away hits.
// Matrix: tap a cell, drag a row sideways to rotate it, M and S beside each name.
// One ring: tap a step, drag the row sideways to rotate, paint velocity and chance, tap a step's repeats.
// On a phone (opens = true) a matrix row opens in place instead, its steps big enough to play with a finger (below).
// A phone (phone = true) zooms within one of two lenses: the rings (all of them, then one ring drawn big: its steps
// become keys round the edge, the others shrink into the middle; zoom 3) or the grid (the matrix, a row opened in it,
// then, for a ring that plays notes, its piano roll; zoom 2). Tap a ring to go into it. The one big ring has three faces: Rhythm (tap a key, hold it to open
// the step, drag round to turn the ring; the middle shows the generator: drag it up and down, tap its name for
// another), Notes (each note sits further out the higher it is: pull it out or in) and Sound (the middle is a pad).
#pragma once
#include <JuceHeader.h>
#include "euclid/live.h"
#include "Theme.h"
#include "Moves.h"

namespace eui {

class RingsView : public juce::Component {
public:
  explicit RingsView(euclid::LiveBus& bus);
  ~RingsView() override;

  // ----- what the host tells it -----
  int selected = 0;
  struct RingInfo { juce::String name, kind, block;   // (block: whose it plays, when it isn't the part's own: a letter beside its name while it's open)
                     bool lfo1 = false, lfo2 = false; float depth = 0;   // depth: the LFO routes' amount, 0..1
                    std::array<float, 4> mac{}; std::array<juce::String, 4> macTo; };     // how much each macro moves this ring (0..1), and what ("TIMBRE")
  std::vector<RingInfo> info;               // ring by ring: names (the marks follow them: kick square, hat dot ...; kind: what it was called before the user named it, for a name that says nothing about a mark), LFOs in use
  int knob = -1; juce::Colour knobColour;   // a knob being turned (0-3 the rhythm, 4-7 the sound): what it changes lights up
  bool hubFocus = false;                    // the master is on the knobs
  juce::String idleHint{ "TAP TO PLAY" };   // under the middle's play mark while stopped (a plugin: the host plays)
  int lockRing = -1, lockStep = -1;        // a step held: it's on the knobs (it pulses)
  // the selected ring's lanes, for the one-ring view: velocity and chance 0..1, repeats 1..4
  struct Lanes { std::array<float, 64> vel{}, prob{}; std::array<int, 64> rat{}, deg{}, note{}; std::array<int, 49> scale{};   // scale: each degree's note (the piano roll's rows)
                 std::array<int, 64> gate{}; std::array<float, 64> tim{}, la{}, lb{}; };   // rat: how many; gate: which of GATES; timbre and the lanes A and B 0..1, or -1: not set
  static constexpr int REPEATS = 6, GATES = 9;
  static constexpr int REPEAT[REPEATS] = { 1, 2, 3, 4, 6, 8 };                            // what a step can repeat ...
  static constexpr double GATE[GATES] = { 0, 0.25, 0.5, 1, 2, 4, 8, 16, -1 };             // ... and how many steps it can last (0: auto, -1: tied to the next)
  static int repeatIndex(int rat){ int k = 0; while (k + 1 < REPEATS && REPEAT[k + 1] <= rat) k++; return k; }
  static int gateIndex(double gt){ if (gt < 0) return GATES - 1; int k = 0; while (k + 2 < GATES && GATE[k + 1] <= gt) k++; return k; }
  Lanes lanes;

  // a song of more than one section: a thin ring outside the others, only to look at. An arc a section, as long as it is; the one that plays, and where it is
  struct SongRing { int n = 0; std::array<int, 64> bars{}; int at = -1; float u = 0; } song;       // at: -1, the song doesn't lead; u: how far through that one, 0..1
  static constexpr float SONG_R = 13;                // how far outside the last ring
  bool songUp() const { return song.n > 1 && zoom_ == 0; }
  std::array<float, 65> songArcs() const;           // where each begins, 0..1 of the way round (and where the last ends)
  juce::Point<float> songAt() const;                // the dot

  // rings inside the open one (a phone): the notes of its line, and the values that have a length of their own (n 0: none; theirs are the steps')
  struct Inner { int n = 0; std::array<float, 32> v{}; std::array<int, 32> note{}; };      // v: as Lanes has it (velocity, chance 0..1; how many repeats; which of GATES), a line's: degrees; note: what those are
  Inner line; std::array<Inner, 4> own;     // own: VELOCITY to GATE, as RowLane has them
  bool home = true, lanePage = false;       // under the ring are the play keys, and not a key's own controls; or the page of the lit tab's value
  static constexpr float GATE_OWN = GATES - 2;       // (the longest a gate of its own can be: tied it can't)
  bool apart(int lane) const { return lane >= 0 && lane < 4 && own[(size_t)lane].n > 0; }   // that value isn't the steps'
  int inner() const;                        // which one shows: Pitch the line, VELOCITY to GATE, -1 none
  const Inner& innerOf(int k) const { return k == Pitch ? line : own[(size_t)juce::jlimit(0, 3, k)]; }
  juce::Point<float> innerCentre(int k) const;       // where its k-th sits
  float innerHub() const;                   // how far from the middle its touches begin; nearer is the length
  std::function<void(int ring, int lane, int k, float v)> onInner;      // one of them pulled out (more) or in
  std::function<void(int ring, int lane, int delta)> onLength;          // the middle dragged up or down: that many more
  std::function<void(int ring, int k)> onHearNote;   // one of the line's tapped
  std::function<void(int lane)> onLanePage;          // the lit tab tapped again
  std::function<void(int lane, bool here)> onApart;  // a step pulled whose value has a ring of its own (here: it's showing)

  // a phone
  bool phone = false;
  int face = 0;                             // the big ring's face: 0 rhythm, 1 notes, 2 sound
  bool melodic = false;                     // the selected ring has a note per step (notes face: pull them)
  int octave = 0;                           // and its octave, shifted (notes face)
  juce::String notesInfo;                   // what the notes face says when the ring has no note per step
  bool oneNote = false;                     // ... because it plays the same one on every step (else: the harmony's, shown as heard)
  struct Centre { juce::String gen, label, value; bool xy = false, chaos = false; float x = 0.5f, y = 0.5f; juce::String lx, ly; };   // chaos: the pad over the logistic map's own picture
  Centre centre;                            // the rhythm face's middle: the generator, its main value (or a pad: a drum map)
  struct Voice { juce::String name, lx, ly; float x = 0.5f, y = 0.5f; };
  Voice voice;                              // the sound face's pad: two of the sound's values
  // what each ring sounds like (a host that makes the sound): the latest n samples of a ring, oldest first, and the
  // pitch of the note it's playing (0: none); how many it gave (0: nothing yet). Every ring's line shivers with its
  // sound (the selected one most); the sound face draws it as a scope
  std::function<int(int ring, float* out, int n, float& hz)> readWave;
  double waveRate = 48000;
  // the selected ring's sample, when it plays one: its peaks over the whole of it (0..1), its length (s), the part that
  // plays (end 0: to the end), the rate it plays at; empty for a synth
  struct Sample { std::vector<float> peaks; double dur = 0, start = 0, end = 0, rate = 1; };
  Sample sample;
  std::array<float, 4> macro{};             // the four macros now, 0..1 (each ring they move has a satellite in the macro's colour, lit by it)
  void touchMacro(int k, bool down);
  // what moves what (a phone), ring by ring, the strongest first. The open ring has a cable for each of its strongest three: from the ring
  // that moves it (its dot, on top of the screen) or from a small round node, to where it's drawn; behind the steps, never touched. Beside
  // where it starts, who and what. The host lays a key over moreKey() for the rest of them
  std::array<std::vector<Move>, euclid::MAX_RINGS> moves;
  std::array<float, euclid::MAX_RINGS> dotX{};      // where each ring's dot on top is, across this view
  bool keeps = true; int behinds = 0;               // (tests: false draws the rings behind an open one every time; how often their picture was made)
  bool showMoves = true, dots = true;               // the cables, links and beads; the white dots that run along them (not with Android's "Remove animations")
  struct Cable { const Move* move = nullptr; juce::Path wire; juce::Point<float> end; bool node = false; juce::Point<float> at; juce::Rectangle<float> words; juce::String text; bool left = true; };   // at: the node
  std::vector<Cable> cables() const;
  int moreMoves() const;                            // how many of the open ring's have no cable
  juce::Rectangle<float> moreKey() const;           // where "+2" goes (empty: there's no more)
  // all the rings: a short link from a ring to each one it moves (two of a ring's at most), each in a slice of its own so that none crosses another;
  // a bead on a ring that a modulator moves, going in and out with it. The rows: a dot beside the ring's own for either, and in the open one's head
  // the words, where M and S have nothing to say
  struct Link { int to = 0; const Move* move = nullptr; juce::Path wire; juce::Point<float> end; };
  std::vector<Link> links() const;
  const Move* beadOf(int ring) const;               // the modulator it goes in and out with: the strongest, a macro aside (that has its satellite); null: no bead
  juce::Point<float> bead(int ring) const;          // where it is (none: where it would be)
  const Move* mover(int ring, bool byRing) const;   // the strongest of the rings that move it, or of the rest; null: none
  juce::StringArray rowWords() const;               // the open row's: one line, or two
  float sinceOff(int ring, const Move& m, double heard) const;   // the white dot's way along a cable, 0..1 (1: it's there, or there's none)
  float swing(int ring, const Move& m) const;       // how far along a move is now, 0..1 (one that goes both ways: 0.5 is nothing)
  bool sounding(int ring) const { if (ring < 0 || ring >= euclid::MAX_RINGS) return false; for (float v : wave_[(size_t)ring]) if (v != 0) return true; return false; }   // its line shivers now        // a macro in hand (0..3): the rings it moves light up and say what it turns; let go, it fades
  int scopeMode = 0;                        // the sound face's scope: 0 the wave (a sample ring: the sample, round like a record), 1 spectrum, 2 XY
  std::function<void()> onAudition;         // stopped, the sound's pad touched: hear the ring now (again while it's held)

  // ----- what a gesture means: the host's to do -----
  std::function<void(int ring)> onSelect, onMute, onSolo, onHoldRing;
  std::function<void(int ring, int step)> onToggle, onHoldStep;
  std::function<void(int ring, int steps)> onRotate;   // > 0: the pattern moves clockwise (onto later steps)
  std::function<void(int ring, int delta)> onHits;     // two fingers twisted: one more or fewer hit
  std::function<void(int ring, int step, int lane, float value)> onLane;   // a RowLane: velocity, chance (0..1), how many repeats, which of GATES, the rest 0..1 or -1
  std::function<void()> onPlay, onHoldHub;
  std::function<void()> onGestureStart;               // a drag that changes things begins: one undo step for all of it (a flick's spin included)
  std::function<void(double bpm)> onTempo;             // the middle dragged up or down: this tempo
  std::function<void(int zoom)> onZoom;                // it zoomed itself (two fingers, a trackpad, a ring tapped on a phone)
  std::function<void(int ring, int delta)> onGen;      // the big ring's middle dragged up (+) or down: the generator's main value
  std::function<void(float x, float y)> onGenXY;       // the middle as a pad (a drum map: across, up; 0..1)
  std::function<void()> onGenPick;                     // the generator's name tapped
  std::function<void(int ring, int step, int deg)> onNote;   // a note pulled out (higher) or in: its scale degree
  std::function<void(int ring, int step, int deg)> onPlace;  // the piano roll: a note put on a step (on, at that degree)
  std::function<void(int delta)> onOctave;             // the notes face's middle dragged up or down
  std::function<void(float x, float y)> onVoice;       // the sound face's pad, 0..1

  // ----- a step, on a phone -----
  // The same in the open row and on the big ring (a row bent round: up is outwards): tap a step to add it or
  // take it away, slide across steps to paint, drag a hit up or down for the value its tabs say, hold it for everything
  // about it. The tabs are the same ones, in the same order
  // ----- the matrix, opened in place (a phone, when the host asks for it) -----
  // Tap a row and it opens where it is: its steps eight to a line, each big enough for a finger, the other rows still
  // there. A row dragged sideways by its name turns; the big ring turns by its outside, and every ring on the first screen
  bool opens = false;
  bool synth = false;                                  // the selected ring is a synth's (its steps can have a timbre)
  enum RowLane { Velocity, Chance, Repeats, Gate, Timbre, LaneA, LaneB, Pitch };
  int rowLane = Velocity;                              // what a hit dragged up or down changes, and what the steps show
  bool rowOpen() const { return open_; }
  void openRow(bool on);
  std::function<void(bool open)> onRow;
  std::function<void()> onFeel;                        // a light tick for the finger: a step painted, a value's next notch
  enum HeadPart { Name, Mute, Solo, Notes, Pages };    // the open row's head: its name (closes it), M, S, its piano roll (a ring that plays notes), its other 32 steps
  juce::Rectangle<float> rowHead(int part) const, rollHead(int part) const;   // (the piano roll's: the same, without the pages)
  // M and S of the ring in hand. The keys are the host's, laid over the glass, so that each has a finger of its own; here's where they go
  // in the view it's going to: the foot's corners round the big ring (beside the tabs' foot, next to each other, on its side), the open
  // row's head, the piano roll's. And between them the room to say why the ring is quiet. Empty: nowhere in this view.
  // sound: the host shows the ring's sound over all of this instead (the corners then, whatever is under it)
  juce::Rectangle<float> quietKey(bool solo, bool sound = false) const, quietWhy(bool sound = false) const;
  juce::Rectangle<float> rowArea(int ring) const;      // a row, where it's going
  juce::Rectangle<float> openCell(int step) const;     // an open row's step, where it's going (empty: on its other page)
  std::vector<int> rowChips() const;                   // the tabs: the values a drag can change (-1: MORE)
  juce::Rectangle<float> rowChip(int k) const;
  bool tabsUp() const;                                 // they're there, at the zoom it's going to
  static const char* laneName(int lane);               // as its tab says it
  bool rollUp() const { return zoom_ == 2 && phone; }  // the piano roll
  void forget(int ring = -1);                          // the notes heard step by step: another pattern, or it plays something else now
  juce::String noteText(int ring, int step) const;     // the note on a step: its own, or the one last heard there

  int zoom() const { return zoom_; }
  void setZoom(int z);                                 // 0 the rings, 1 the matrix, 2 the selected ring's row (a phone: its piano roll, if it plays notes), 3 the selected ring, big (a phone)
  void toRow();                                        // a phone, from anywhere: the grid, the selected ring's row open
  static constexpr float DIP = 0.2f;                   // ducked all the way, the open ring is drawn this much smaller
  bool dragging() const { return down_ && drag_ != Drag::None && drag_ != Drag::Undecided; }
  void refocus(){ if (zoom_ == 3) fz_ = std::min(fz_, 0.6); }   // another ring, big: it grows in again
  void settle(){ place(); zf_ = zoom_ == 3 ? 0 : zoom_; fz_ = zoom_ == 3 ? 1 : 0; fzv_ = 0; nf_ = face == 1 ? 1.f : 0.f; pf_ = pulled() ? 1.f : 0.f; sf_ = face == 2 ? 1.f : 0.f; if_ = zoom_ == 3 && inner() >= 0 ? 1.f : 0.f; innerWas_ = inner();
                cx_ = gcx_; cy_ = gcy_; rOut_ = grOut_; hubR_ = ghubR_; sp_ = gsp_; rowsSettle(); }   // there at once (snapshots, tests)

  // read the live view and repaint (a vblank calls it; tests call it by hand)
  static void touchesLost(){ lost_++; }              // the system took every finger away, and not all of them are told so: none is down
  void frame();
  void evolved(int ring){ if (ring >= 0 && ring < euclid::MAX_RINGS){ evolvedAt_[(size_t)ring] = euclid::LiveBus::wallNow(); repaint(); } }   // Evolve changed this one: it flashes once in its colour
  float evolvedFlash(int ring) const { return evolvedAt(ring, euclid::LiveBus::wallNow()); }
  void flash();                                        // Keep that: a camera's flash over the rings, and what happened
  juce::String keptWord = "KEPT AS STEPS"; float keptY = 30;   // (in the host's own word for it, and clear of what the host has up there)
  const euclid::LiveState& state() const { return st_; }
  // where things are (tests, and the host's own hints), at the zoom it's going to
  juce::Point<float> stepCentre(int ring, int step) const;
  juce::Point<float> hubCentre() const { return { cx_, cy_ }; }
  juce::Rectangle<float> corner;                     // the app's: what lies in the top left corner of the glass (its ring count); empty in the plugin
  juce::Rectangle<float> bigRing() const { const Big& b = big(); return juce::Rectangle<float>(b.s * 0.97f, b.s * 0.97f).withCentre({ b.cx, b.cy }); }   // round the big ring's keys, out to where they reach
  float ringRadius(int ring) const;
  float hubRadius() const { return hubR_; }
  juce::Rectangle<float> scopeFrame(const juce::String& said, float cx, float cy, float pr) const;   // round the note and the name of the view, in the open ring's middle
  juce::Point<float> keyCentre(int step) const;        // the big ring's key (zoom 3), where it's going
  juce::Rectangle<float> genChip() const;              // the generator's name in the middle (zoom 3)
  // a phone's piano roll (zoom 2): its pages, its cell for a step of the page and a scale degree
  juce::Rectangle<float> rollPageKey(int k, int count) const;
  juce::Rectangle<float> rollCell(int step, int deg) const;
  int rollPage() const { return page_; }
  int rollSpan() const;                                // the piano roll's steps a page
  juce::Rectangle<float> laneArea(int lane) const;     // the one-ring view's lanes: 0 velocity, 1 chance, 2 repeats
  juce::Rectangle<float> muteChip(int ring, bool solo) const;   // the matrix's M and S (where rows open: only the open one's)
  // the mark a ring's hits are drawn with: 0 dot, 1 diamond, 2 bar, 3 square, 4 triangle, 5 ring
  static int shapeFor(const juce::String& name, int index, const juce::String& kind = {});
  static void markPath(juce::Path& p, int kind, float x, float y, float s, float a);
  // the rings as they stand, for the opening (Opening.h). No rings in it: nothing to show yet (not ready), or another view than the rings
  struct Still {
    struct Ring { juce::Colour colour; float radius = 0, size = 0, width = 1, line = 1, alpha = 1; int shape = 0; std::vector<float> hits; };   // size: a hit's; width, line: its track's, and how clear that is; hits: angles, clockwise from the top
    bool ready = false; juce::Point<float> centre; float hub = 0; std::vector<Ring> rings;
  };
  Still still() const;

  void paint(juce::Graphics&) override;
  void resized() override;
  void moved() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseMagnify(const juce::MouseEvent&, float scale) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
  euclid::LiveBus& bus_;
  int sub_ = -1;
  euclid::LiveState st_; bool have_ = false;
  double now_ = 0, lastFrame_ = 0;
  juce::VBlankAttachment vblank_;
  // geometry: the rings, the matrix, the one ring
  float cx_ = 0, cy_ = 0, rOut_ = 0, hubR_ = 0, sp_ = 0;
  float gcx_ = 0, gcy_ = 0, grOut_ = 0, ghubR_ = 0, gsp_ = 0; bool geoSet_ = false;   // where they're going (a new size eases there)
  // the big ring's square (its middle and its side) and the keys in the corners under it: it's as big as they leave it
  struct Big { float w = -1, h = -1; bool rows = false; float cx = 0, cy = 0, s = 0, keyW = 66, keyH = 50, in = 10; };
  const Big& big() const; mutable Big big_;
  float chipStep() const;                            // on its side: from one tab down to the next
  struct Focus { float rb, bt, ri, rf; };            // the big ring: its keys' middle radius and thickness, the middle, the edge
  Focus focus() const;
  float ringR(int i) const;                          // where ring i is drawn (with the big ring coming or going)
  float miniR(int i) const;                          // ring i shrunk into the middle (the big ring's others)
  float noteR(int deg) const;                        // the notes face: how far out a note sits
  float innerR(int lane, float v) const, innerU(int lane, float v) const, innerDot(int n) const;   // the same for a ring inside: how far out, how much (0..1), how big
  juce::String innerText(int lane, int k) const;
  void drawSong(juce::Graphics&, float alpha);
  void drawInner(juce::Graphics&, float alpha); void innerDrag(juce::Point<float> p);
  float upBy(juce::Point<float> p, float need) const;   // how far a finger has pulled the value in hand (need: how far it takes, for where the glass ends sooner)
  int innerWas_ = -1; float if_ = 0;                 // the ring inside coming, and which it was last
  static constexpr float TABS_W = 104, TABS_H = 50;
  float tabsAt() const;                              // the height the tabs take over the big ring (0: they're beside it)
  double fz_ = 0, fzv_ = 0; float nf_ = 0, sf_ = 0, pf_ = 0;  // the big ring coming (spring), its notes and sound faces, its notes pulled out
  int lastGen_ = 0, deg0_ = 0, oct0_ = 0;
  int page_ = 0; double pageAt_ = -10;               // the piano roll's page (it follows the playhead unless one was tapped lately)
  bool paintOn_ = true; int paintLast_ = -1;
  struct Roll { float x0, y0, cw, rh; int lo, hi; };
  Roll roll() const;
  void drawRoll(juce::Graphics&, float alpha);        // (a phone)
  struct Grid { float gx0 = 0, gx1 = 0, rowH = 0, gy0 = 0, cellW = 0; int maxN = 16; };
  struct Detail { float x0, x1, cw, cy0, ch, vy, vh, py, phh, ry; };
  Grid grid() const;
  // the matrix's rows: where each is (eased) and how far open; an open one's geometry
  static constexpr float ROW_TOP = 52, ROW_HEAD = 44, ROW_FOOT = 6;
  struct Open { int cols = 8, lines = 2, from = 0, pages = 1; float x0 = 6, cw = 40, lh = 44, h = 140; };
  bool rowsUi() const { return opens && phone; }
  Open openGeo(int i) const;
  void rowsTo(std::array<float, euclid::MAX_RINGS>& y, std::array<float, euclid::MAX_RINGS>& h) const;
  void rowsSettle();
  juce::Rectangle<float> cellNow(int ring, int col, float& seen) const;   // a step's cell as drawn now (seen: 0 on a page not shown)
  std::array<float, euclid::MAX_RINGS> ry_{}, rh_{}, ro_{}; bool rowsSet_ = false; int lastY_ = 0, rowsW_ = 0;
  bool open_ = false, more_ = false; int rowPage_ = 0; double rowPageAt_ = -10; int lastFace_ = -1; bool lastMel_ = false;
  float val0_ = 0; juce::Point<float> valAt_, up_{ 0, -1 }, paintAt_; uint64_t painted_ = 0;   // (up_: which way is more, for the step in hand)
  bool stepsHere() const { return rowsUi() && (zoom_ == 3 || (zoom_ == 1 && open_)); }   // steps to edit, the one way
  void startStep(juce::Point<float> p);              // a finger moved on a step: its value, or paint
  void drawTabs(juce::Graphics&, float alpha);
  void drawValue(juce::Graphics&);                   // the value in hand, clear of the thumb
  void paintStep(int s, juce::Point<float> p);
  juce::String stepLabel(int ring, int step) const;  // what a hit says: its tab's value, else what isn't usual about it
  bool pulled() const { return face == 1 && melodic && (!rowsUi() || rowLane == Pitch); }   // the big ring's notes sit as far out as they're high
  void place();                                      // where the rings go, in the size and at the zoom there is
  float laneU(int lane, int step) const;             // a step's value in a lane as a height, 0..1 (-1: not set)
  juce::String laneText(int lane, int step) const;
  void laneDrag(juce::Point<float> p);
  int stepUnder(juce::Point<float> p) const;         // the step there, or -1
  void drawRowsBack(juce::Graphics&, float alpha);
  void drawRows(juce::Graphics&, float alpha, double heard);
  juce::Rectangle<float> headPart(juce::Rectangle<float> row, int part, bool pages) const;
  void drawHead(juce::Graphics&, int ring, std::function<juce::Rectangle<float>(int)> part, float alpha, bool roll) const;   // an open row's M, S and piano roll key, and the roll's own
  void chipKey(juce::Graphics&, juce::Rectangle<float> r, const juce::String& t, bool on, float alpha, float size) const;
  std::array<std::array<juce::uint8, 64>, euclid::MAX_RINGS> hn_{}, hc_{}; std::array<std::array<int, 64>, euclid::MAX_RINGS> hg_{};   // the notes heard: the lowest, how many, when (its global step)
  Detail detail(int n) const;
  int nRings() const { return juce::jlimit(1, euclid::MAX_RINGS, st_.nRings > 0 ? st_.nRings : 1); }
  int nOf(int i) const { return juce::jmax(1, st_.rings[juce::jlimit(0, euclid::MAX_RINGS - 1, i)].n); }
  // what's painted again after a frame: on a phone, only what moved or changed
  void repaintMoved();
  public: bool resting() const { return rest_; } private:   // (the checks ask)
  bool atRest();                                     // stopped, and nothing on the rings moves: only what breathes in the middle
  float calm_ = 0, calmWas_ = 0;                     // 1: the light round the triangle stands still, halfway (nobody touches it: Theme.h)
  bool rest_ = false; std::array<euclid::LiveRing, euclid::MAX_RINGS> restOf_{}; std::array<float, 4> restMac_{}; double wobAt_ = 0;
  bool wasStill_ = false; std::array<uint64_t, euclid::MAX_RINGS + 1> was_{};    // each row's looks as they were painted last, and the rest's
  std::array<juce::Rectangle<int>, euclid::MAX_RINGS> headWas_{}; std::vector<juce::Rectangle<int>> litWas_;   // the playheads' cells, and the hits lit up
  // a step's mark on the rings, kept as a picture once it's been the same for a frame (they stand still while the rings turn)
  struct Stamp { std::array<float, 7> of{}; juce::uint32 colour = 0; int kind = -9, since = 0; juce::Image im; juce::Point<int> at; };
  std::vector<Stamp> stamps_; int frames_ = 0;
  bool stamped(juce::Graphics&, int slot, int kind, float x, float y, float s, float a, juce::Colour c);
  // the rings behind an open one, and the screen under them, kept as a picture for a few frames
  struct Behind { std::array<float, 15> of{}; int at = 0; juce::Image im; juce::Point<int> pos; } behind_;
  bool keptBehind(juce::Graphics&, int sel, double heard);
  // zoom: where it's going, and where it is (eased)
  int zoom_ = 0; double zf_ = 0;
  // the last hits heard, ring by ring, from the live view's queue
  double keptAt_ = -10; std::array<double, euclid::MAX_RINGS> evolvedAt_{ -10, -10, -10, -10, -10, -10, -10, -10 };
  float evolvedAt(int i, double t) const { const double k = (t - evolvedAt_[(size_t)i]) / 0.5; return k < 0 || k >= 1 ? 0.f : (float)(1 - k * k); }
  float evolvedNow(int i) const { return evolvedAt(i, now_ > 0 ? now_ : euclid::LiveBus::wallNow()); }   // (as the frame has it: painted twice, it's the same)
  void drawEvolved(juce::Graphics&, float tA, float tB, float fz);
  int macK_ = -1; bool macDown_ = false; double macAt_ = -10;
  float macroLit(int i) const;                       // how much ring i is lit by the macro in hand (0: not, or none in hand); < 0: dimmed (not moved by it)
  void drawMacro(juce::Graphics& g, float tA);
  // the rings' sound: each ring's wave round its circle (-1..1, tapered where the circle closes), how loud it's been
  // lately (the scale it's drawn at), the selected ring's last samples for its scope
  static constexpr int WV = 192;
  std::array<std::array<float, WV + 1>, euclid::MAX_RINGS> wave_{};
  std::array<float, euclid::MAX_RINGS> wPeak_{}, wHz_{};
  std::vector<float> wbuf_, whold_; int wbufN_ = 0; double audAt_ = -10, wheldAt_ = -10; float wheldHz_ = 0;   // whold_: the last wave heard, kept a moment after it stops
  void readWaves();
  void drawScope(juce::Graphics& g, float cx, float cy, float pr, float alpha, juce::Colour col, double heard);
  juce::Rectangle<float> scopePill(float cx, float cy, float pr) const { return juce::Rectangle<float>(168, 24).withCentre({ cx, cy + pr * 0.8f }); }
  juce::Image chaosImg_; int chaosKey_ = -1;          // Order to chaos: the bifurcation diagram, drawn once for its size and colour
  void drawChaos(juce::Graphics& g, float pr, float alpha, juce::Colour col);
  struct Flash { double at = -10; int step = 0, vel = 0; };
  std::array<std::array<Flash, 16>, euclid::MAX_RINGS> flash_{}; std::array<int, euclid::MAX_RINGS> flashN_{};
  // rotation in hand: rot_ follows the finger (or a spin) in steps, done_ is what's been sent to the host
  std::array<double, euclid::MAX_RINGS> rot_{}, spin_{}; std::array<int, euclid::MAX_RINGS> done_{};
  std::array<float, euclid::MAX_RINGS> pull_{};      // a ring dragged in or out (pixels)
  std::array<float, 72> crown_{};                    // the levels around the middle, eased
  // the gesture
  enum class Drag { None, Undecided, Rotate, Pull, Tempo, RowRotate, Lane, Gen, GenXY, Octave, Voice, Paint, RollNote, Value, Inner, Length };
  Drag drag_ = Drag::None; bool down_ = false, held_ = false;
  int ring_ = -1, step_ = -1, lane_ = -1; bool onHub_ = false, onStep_ = false;
  juce::Point<float> at0_, at_; double t0_ = 0, bpm0_ = 120;
  double lastA_ = 0, lastT_ = 0, vel_ = 0;           // the rotation's speed, steps a second (for a flick)
  double rowBase_ = 0; float magAcc_ = 1; double wheelAt_ = 0; float laneLast_ = -1; int laneStep_ = -1;
  // two fingers: the first and the second on this view, whichever they are on the screen (another may be holding a key)
  static inline int lost_ = 0; int lostSeen_ = 0; void dropLost();
  std::array<int, 2> finger_{ -1, -1 }; int slotOf(int source) const { return source == finger_[0] ? 0 : source == finger_[1] ? 1 : 2; }
  std::array<juce::Point<float>, 2> touch_{}; std::array<bool, 2> touchDown_{};
  bool pinching_ = false, swallow_ = false; float pinchD0_ = 0; double twist0_ = 0;
  // what a touch lands on, at the zoom it's going to
  enum class Part { None, Lane, Head, Notes, Page, Row, Cell, Rim };   // under the finger: a tab, the open row's head, piano roll key and page, a row, a step; outside the big ring
  struct Hit { Part part = Part::None; int ring = -1, step = -1, lane = -1; bool hub = false, onStep = false, mute = false, solo = false, chip = false; int chipK = -1, deg = -1, in = -1; };   // in: one of the ring inside's
  Hit hitTest(juce::Point<float> p) const;
  Hit hit_;
  double angleSteps(juce::Point<float> p, int ring) const;
  void commitRotation(int i);
  float wobble(int i, double th) const;              // a ring's LFO, as the ring breathing
  juce::Point<float> stepPos(int i, int p, float tA, float tB, float& angle) const;
  void drawRing(juce::Graphics&, int i, double heard, float tA, float tB, float fade = 1.f);
  void drawHub(juce::Graphics&, float alpha);
  void drawMatrix(juce::Graphics&, float alpha);
  void drawDetail(juce::Graphics&, float alpha);
  void drawLfo(juce::Graphics&, float alpha);
  void drawCables(juce::Graphics&, const std::vector<Cable>& C, int ring, double heard, float alpha);   // (behind the steps) ...
  void drawLinks(juce::Graphics&, double heard, float alpha);
  void drawStarts(juce::Graphics&, const std::vector<Cable>& C, int ring, float alpha);                 // ... and their words and nodes, over everything
  void drawSign(juce::Graphics&, const Move& m, juce::Point<float> c, float r, float u, juce::Colour ink) const;
  // when each move last set off (a hit heard, or DUCK going down by a ring that isn't heard), [0] DUCK, then its routes
  struct Pulse { float was = 0; double at = -10; }; std::array<std::array<Pulse, euclid::LIVE_ROUTES + 1>, euclid::MAX_RINGS> pulse_{};
  void followMoves();
  float dip() const { return rowsUi() && have_ && st_.playing ? juce::jlimit(0.f, 1.f, st_.rings[juce::jlimit(0, euclid::MAX_RINGS - 1, selected)].duck) : 0.f; }   // how far down DUCK has the open ring: it's drawn that much smaller
  void drawBig(juce::Graphics&, int i, double heard, float fz);   // the selected ring as keys (zoom 3)
  void drawMiddle(juce::Graphics&, float fz, double heard);       // what the big ring's middle shows
  void bigKey(juce::Graphics&, float r, double th, float span, float w, juce::Colour c) const;
  void laneAt(juce::Point<float> p);
  void padAt(juce::Point<float> p);                  // the big ring's middle as a pad
  void zoomBy(int d);
};

}  // namespace eui
