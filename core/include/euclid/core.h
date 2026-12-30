// Euclid sequencer core: the rings, steps, harmony and song of the Euclid web app, as plain C++17.
// No audio, no UI, no framework. A host (the Bitwig plugin, a phone app, a test) loads a pattern,
// calls run() to move the clock on, and gets notes and CCs back.
//
// It mirrors the web app's scheduler (src/js/30-sched.js and friends) step for step, including the
// order in which it draws random numbers, so a seeded run plays exactly what the web app plays.
// Times are kept in seconds of the engine's own clock, as the web app keeps them, and every event
// also carries its position in sixteenth steps for hosts that think in beats.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <tuple>
#include <string>
#include <vector>

namespace euclid {

constexpr int STEPS_MAX = 64;
constexpr int MAX_RINGS = 8;
constexpr int DEG_MAX = 20;

// ----- numbers the JavaScript way -----
double jsRound(double x);                 // Math.round: halves go up
int32_t toInt32(double x);                // x | 0
inline double clampd(double v, double a, double b){ return v < a ? a : v > b ? b : v; }
inline int clampi(int v, int a, int b){ return v < a ? a : v > b ? b : v; }

// the run's dice (mulberry32, as seedRun in the web app)
struct Rng {
  uint32_t a = 0;
  void seed(uint32_t n){ a = n; }
  double next();
};
// where the web app draws from Math.random (Random, New pattern, re-rolling a chord, the Drone and Live presets), the
// core asks one of these for each draw, 0 <= x < 1, in the same order. seededRand: a repeatable one (mulberry32, so a
// test can put the same sequence in place of the web app's Math.random)
using Rand = std::function<double()>;
Rand seededRand(uint32_t seed);
double hrand(int32_t seed, int32_t c, int32_t salt);   // deterministic 0..1 for (seed, index, purpose)

// ----- the pattern -----
struct Cell {
  bool on = false; int vel = 100; double prob = 1; int rat = 1; int deg = 0; int lock = -1; int chd = 0;
  std::vector<int> xs; int fl = 0; int acc = 0; int rw = 1; int rv = 0; int ra = 0;
  std::string cd; double gt = 0;
  double ma = -1, mb = -1;              // the step's mod lanes A and B (0..1), -1 = unset
  std::array<double, 5> pl{ { -1, -1, -1, -1, -1 } };   // the step's synth locks (Timbre, Color/Morph, Harmonics, Shape/Decay, Model) 0..1, -1 = unset
  int pin = 0;                          // a generator ring's step made yours: 1 it plays (with this step's settings), -1 it's silent, 0 the generator's
  double nd = 0;                        // timing: how early (< 0) or late the step plays, in the ring's steps (-0.5..0.5); Keep that writes it
};
struct SqStep { bool on = false; int deg = 0; int vel = 100; };
struct Stoch { double d = 0.5, c = 0.25; int o = 1; std::array<int, 12> w{ {4, 1, 3, 1, 3, 1, 1, 1, 1, 1, 1, 1} }; bool f = false; };
struct Lfo { std::string w = "off"; double r = 4; double d = 0.75; };
// ----- rings inside the ring (beyond the web app, which leaves them in the file and plays the steps' own) -----
// A lane with a length of its own: velocity, chance, repeats or gate go round every n steps of the ring, whatever its steps say (n 0: none)
enum OwnLane { LANE_VEL, LANE_PROB, LANE_REP, LANE_GATE, OWN_LANES };
constexpr int LANE_MAX = 32;
constexpr int LANE_NONE = -1000;       // (past its length: nothing was ever there. Only an editor looks, to know what one more is: lengthTo)
struct InnerLane { int n = 0; std::array<double, LANE_MAX> a; InnerLane(){ a.fill(LANE_NONE); } };   // vel 1..127; chance 0..1; repeats 1..8; gate in ring steps, 0 as usual
// A line of notes: the rhythm says when, the line which note comes next (degrees of the ring's scale). waits: a rest holds the place, so the
// next hit plays the next note; without it the line moves on with every step. Only where the ring's notes are its own (role note)
struct NoteLine { int n = 0; bool waits = true; std::array<int, LANE_MAX> a; bool gave = false; NoteLine(){ a.fill(LANE_NONE); } };   // gave: the ring had no scale before it (not saved)
// so many of them, 1 to 32. Shorter, the rest is kept: one more brings it back. Longer than it ever was, it goes on from its start again, as
// that is by then: what's past the end says which one it repeats (LANE_NONE - 1 - k: the k-th)
template <class L> void lengthTo(L& l, int n){
  n = n < 1 ? 1 : n > LANE_MAX ? LANE_MAX : n; const int was = l.n; if (was < 1){ l.n = n; return; }
  if (n > was && l.a[(size_t)was] == LANE_NONE) for (int j = was; j < LANE_MAX; j++) if (l.a[(size_t)j] == LANE_NONE) l.a[(size_t)j] = LANE_NONE - 1 - j % was;
  for (int j = was; j < n; j++) if (l.a[(size_t)j] < LANE_NONE) l.a[(size_t)j] = l.a[(size_t)(LANE_NONE - 1 - (int)l.a[(size_t)j])];
  l.n = n;
}

// ----- motion: what a hand does to a control while it plays, written in the block and played again with it -----
// A line goes round in so many bars, from where the ring came onto the block. It says how far from where the control stands: -1..1, what a route
// of amount 1 adds. Eight lanes a ring, each the source (mo0..mo7) of a route of its own, so how strong it is, or off, is that route's amount. The lines
// are the part's (Ring::mo), the routes the ring's. The macros have theirs, four, in the part's harmony (Harmony::mo)
constexpr int MOTION_LANES = 8, MOTION_ONE = 61440, MOTION_PTS = 256, MOTION_BARS = 16;   // (MOTION_ONE: the whole line. So many steps in any bars there are, without a rest)
struct MotionPt { uint16_t at = 0; int16_t v = 0; bool operator==(const MotionPt& o) const { return at == o.at && v == o.v; } };   // v: thousandths
struct MotionLine {
  int bars = 4; std::vector<MotionPt> p;   // straight from one to the next. One at 0 and one at MOTION_ONE always, or none at all: no line
  bool operator==(const MotionLine& o) const { return bars == o.bars && p == o.p; }
  double at(double f) const;               // f 0..1 through it
  // tidied: in order, inside the ranges, few enough, and no line at all if it never goes anywhere
  static MotionLine of(int bars, std::vector<MotionPt> p);
  MotionLine drawn(double f0, double v0, double f1, double v1) const;   // a finger went from there to there on it: straight between them, as it was elsewhere
};
struct Motion { std::array<MotionLine, MOTION_LANES> l; bool operator==(const Motion& o) const { return l == o.l; } };
bool sameMotion(const std::shared_ptr<const Motion>& a, const std::shared_ptr<const Motion>& b);

// ----- the Mod tab: per ring, two LFOs, an envelope, Tides, Marbles and up to 16 routes -----
struct ModRoute { std::string s, d, v; double a = 0; bool x = false; };   // source, destination, via (optional), amount, muted
struct ModLfo { std::string w = "sin"; double r = 4, ph = 0; bool rt = false; };
struct ModEnv { double a = 0.005, d = 0.3, s = 0, r = 0.2; };
struct Tides { std::string m = "loop"; double r = 4, sl = 0.5, sh = 0.5, sm = 0.5, sf = 0; };
struct Marbles { double r = 1, sp = 0.5, bi = 0.5, st = 0.5, dj = 0; int ln = 8; double tp = 0.5; int sd = 0; };
struct ModState {
  std::array<ModLfo, 2> lfo{ { ModLfo{ "sin", 4, 0, false }, ModLfo{ "tri", 16, 0, false } } };
  ModEnv env; double hd = 0.25; Tides td; Marbles mb; std::vector<ModRoute> routes;
};
// ----- modulation where the sound is made (the web app's MC.state(), one per ring's synth and rack) -----
// When the sequencer read its routes (q.*) for the step a note came from, and what they drew (at < 0: there were none)
struct SeqRead { double at = -1, rnd = 0, la = 0, lb = 0; };
// A note as every place sees it: the same seed (the hit's number, else its time) and length everywhere.
struct NoteCtx { double vel = 0.85, key = 0, rnd = 0, la = 0, lb = 0; int hi = -1; SeqRead q; };
struct ModNote { double t0 = 0, b0 = 0, len = 0.1; double seed = 0; double vel = 0, key = 0, rnd = 0, la = 0, lb = 0; int hi = -1; SeqRead q; };
class ModRuntime {
public:
  void setMod(const ModState& m);                 // the ring's routes (live ones only), LFOs, envelope, Tides, Marbles
  void setGlobal(const std::string& id, double v){ gv_[gslot(id)].v = v; }
  bool hasMotion(int lane) const { return moSlot_[(size_t)lane] >= 0; }   // a route of this ring's reads that lane
  void setMotion(int lane, double v){ gv_[(size_t)moSlot_[(size_t)lane]].v = v; }
  void hit(int ring, double at);                  // ring N hit at time at (hit:N)
  void clock(double bpm, double at, double beat){ bpm_ = bpm; at_ = at; beat_ = beat; }
  void glide(){ for (auto& g : gv_){ const double c = g.hasS ? g.s : g.v; g.s = c + (g.v - c) * 0.25; g.hasS = true; } }   // globals ease in, once per render quantum
  double beat(double now) const { return beat_ + (now - at_) * bpm_ / 60 + 1e-6; }
  double bpm() const { return bpm_; }
  static ModNote note(double at, double b0, double len, const NoteCtx& nc);
  // a source now; raw: the globals as set (the main thread's view), else as glided (the audio thread's)
  double src(const std::string& id, const ModNote* n, double now, bool raw = false);
  bool has(const char* dst) const { for (const auto& r : cr_) if (r.d == dst) return true; return false; }
  bool has(const std::string& dst) const { return has(dst.c_str()); }
  bool anyS() const { return anyS_; }
  bool any() const { return !cr_.empty(); }
  double sum(const char* dst, const ModNote* n, double now, bool raw = false) const;   // MC.sum
  double sum(const std::string& dst, const ModNote* n, double now, bool raw = false) const { return sum(dst.c_str(), n, now, raw); }
  const ModState& state() const { return m_; }
  // what each of the ring's routes adds right now, by its place in the list (off or none: 0), for whoever draws it. As its place
  // reads it: most follow it all the time; a sample's own (k.*), Euclid's envelope (s.sh) and what the sequencer does to a note
  // (q.*) have it from when that note began; its hits, turn, chance and map, from the ring's step now (step: when that began)
  void live(const ModNote* n, double now, float* out, int max, double step = -1) const;
  double lfoAt(int i, double now) const;          // LFO i (0, 1) free-running at time now, -1..1 (a display's view)
private:
  enum When { Always, AtNote, SeqNote, SeqStep, OnMix, Never };   // when its place reads it, for live()
  enum SrcKind { S_LFO1, S_LFO2, S_ENV, S_VEL, S_KEY, S_RND, S_LA, S_LB, S_T, S_MX, S_MT, S_HIT, S_G };
  struct Src { int kind = S_G, arg = 0; bool uni = false; };
  struct CR { std::string d; Src s, v; bool hasV = false; double a = 0; int i = 0; int when = Always; };   // a route, its sources resolved once
  struct G { std::string id; double v = 0, s = 0; bool hasS = false; };
  ModState m_; std::vector<CR> cr_; bool anyS_ = false;
  std::vector<G> gv_;
  std::array<int, MOTION_LANES> moSlot_{ { -1, -1, -1, -1, -1, -1, -1, -1 } };
  std::array<std::vector<double>, MAX_RINGS> hits_;
  double bpm_ = 120, at_ = 0, beat_ = 0;
  int gslot(const std::string& id){ for (size_t i = 0; i < gv_.size(); i++) if (gv_[i].id == id) return (int)i; gv_.push_back(G{ id, 0, 0, false }); return (int)gv_.size() - 1; }
  Src compile(const std::string& id);
  double eval(const Src& s, const ModNote* n, double now, bool raw) const;
};

// the sequencer as destinations (q.*), in Q_KEYS order
enum QKey { QK = 0, QR, QCH, QVEL, QNT, QOC, QRP, QTM, QGL, QMX, QMY, QMD, QN };

// ----- the generators (src/js/12-generators.js) -----
struct Turing { double lk = 0.85, d = 0.5; int o = 1; std::vector<int> b; };          // Lock, Density, octaves, the bits
struct DrumMap { std::string v = "bd"; double x = 0.5, y = 0.5, d = 0.6, cx = 0; bool f = false; };   // which drum, Across, Up, Density, Chaos, follow XY
struct Life { int ru = 90; double d = 0.3; int rs = 0; std::vector<int> sd, row; };    // rule, seed density, reseed every, seed row, row now
struct Reply { int src = 0, lag = 1; std::string fx = "echo"; int tr = 0; };           // answers ring src, lag bars, how, semitones
struct Arc { bool on = false; int len = 32; std::string sh = "arch"; double ten = 0, col = 0, den = 0; };
// Order to chaos: the logistic map x -> r x (1 - x), r from steady (c 0) through 2, 4, 8 (period doubling) to chaos (c 1).
// Each value is a hit (its velocity and note from x) and how long until the next one: steady, it pulses; at 2 it
// swings long-short; at 4 and 8 it plays a figure; past them it never quite repeats. Density: how close the hits are.
// x and carry: where it is at the start of this time round (x < 0: from the seed x0, on the next fill)
struct Logistic { double c = 0.35, d = 0.5; int o = 1; double x0 = 0.31; double x = -1; int carry = 0; };

enum class Mode { Euclid, Grid, Stoch, Turing, Map, Life, Reply, Chaos };
enum class Dir { Fwd, Rev, Png, Rnd };

struct Ring {
  int id = 0;                 // unique per ring object, for the run's memory
  std::string name;           // what the user calls it (empty: the host's own name for it). It's the ring's, as its sound is: the same in every part
  int cellGen = 0;            // bumped when the cells are replaced (their accumulators start over)
  int n = 16, k = 4, r = 0;
  int ch = 1, note = 60;
  Mode mode = Mode::Euclid;
  std::string scale = "off"; int root = 0, oct = 3;
  int cc = 74; Lfo lfo;
  std::string role = "note", style = "-";
  std::array<Cell, STEPS_MAX> cells;
  int sw = 0; bool gr = true; int accR = 7; bool accBounce = false;
  Stoch so; std::vector<SqStep> sq;     // stochastic loop: up to 64 drawn steps
  double spd = 1; Dir dir = Dir::Fwd;
  bool mute = false, solo = false, roll = false;
  std::vector<bool> pat;                // Euclid mode: the hits
  ModState mod;
  Turing tu; DrumMap mp; Life ca; Reply rp; double im = 0;   // im: Improvise (Grid rings)
  Logistic lg;
  std::array<InnerLane, OWN_LANES> own; NoteLine line;   // rings inside the ring
  std::shared_ptr<const Motion> mo;     // its motion in this block (null: none), never changed, only replaced
  double ac = 0;                        // metric accents: 0 none, 1 full (the ring's steps louder or softer by how much they hold its metre up)
  // a host's own modulation of the sequencer destinations (Bitwig modulators, a phone's knobs), added to the routes,
  // in the routes' units: Chance -1..1, Velocity -1..1 (x127), Note -1..1 (x24), Octave -1..1 (x2), Repeats 0..1 (x3),
  // Timing -1..1 (x half a step), Gate -1..1 (2^(3x)), Hits and Rotate -1..1 (x the ring's steps),
  // Map X, Map Y and Map density -1..1 (added to the drum map's own). 0 = no change
  std::array<double, QN> hostQ{};
  int hn = 0;                           // hit number, counted per run
};

// a chord: by scale degree (Functional), or by its own notes (Tonnetz, Pedal: deg -1, root r, q 1 major / 0 minor,
// iv its notes over the key, bs the held bass note or -1)
struct Chord { int id = 0; int deg = 0; bool sev = false, nine = false, sus = false, borrow = false; int r = 0, q = 1; std::vector<int> iv; int bs = -1; };
struct Harmony {
  int root = 9; std::string scale = "min"; int k = 4, n = 4; double tension = 0.3, colour = 0.35;
  int loop = 4, strum = 0, cap = 8; int32_t seed = 1204;
  std::vector<Chord> fixed;             // a locked loop, or empty
  std::string md = "fn"; int pd = 0;    // how the chords move: fn Functional, nr Tonnetz, pd Pedal (on the root, or the fifth: 7)
  Arc arc;
  std::shared_ptr<const Motion> mo;     // the macros' motion in this part: lanes 0 to 3 are M1 to M4
};

// the Mod tab's saved form (a ring's "md"), read as the loader reads it (decModState); presets build theirs this way
ModState decodeModState(const std::string& json);

// a Standard MIDI file as the web app writes them: format 1, 480 ticks a beat, a tempo track then one track per ring
constexpr int SMF_PPQ = 480;
struct MidiTrack { std::string name; std::vector<std::pair<int64_t, std::vector<uint8_t>>> ev; };
std::vector<uint8_t> smfFile(const std::vector<MidiTrack>& tracks, const std::vector<std::pair<int64_t, double>>& tempos, int64_t endTick);

struct SongRow { int p = 0; int b = 4; int k = 0; };   // k: the part's key change, semitones
struct Song { bool on = false, loop = true, shuffle = false; std::vector<SongRow> rows; };
// ----- a piece: one pattern grown into a song (beyond the web app) -----
// A part is what the rings play (rhythm, notes, who's muted) and the chords; the sounds, the effects and the tempo belong to the piece. A
// section of the piece plays a part for b bars, k semitones up. m: the rings silent just there, a bit each (-1: as the part has them);
// f: its last f sixteenths are a fill
// f: 4, 8 or 16, everything rolls in its last so many steps.
// It plays times times before it goes on, and then: to the next one (NEXT), itself again (STAY), any other (RANDOM), the one at `to` (GO_TO, which
// follows that section wherever it's moved), or nowhere (END); that way chance times out of a hundred, else to the next one. on: a block of its own
// for a ring, from another part (0 on), any part that has something to play for it, drawn again each time (ANY), or the section's part's (OWN)
struct Section {
  enum Then { NEXT, STAY, RANDOM, GO_TO, END }; static constexpr int OWN = -1, ANY = -2;
  int p = 0, b = 8, k = 0, m = -1, f = 0, times = 1, then = NEXT, to = -1, chance = 100;
  std::array<int8_t, MAX_RINGS> on{ { OWN, OWN, OWN, OWN, OWN, OWN, OWN, OWN } };
  bool road() const { return then != NEXT; }          // it doesn't just go on
  bool blocks() const { for (int x : on) if (x != OWN) return true; return false; }
  bool operator==(const Section& o) const { return p == o.p && b == o.b && k == o.k && m == o.m && f == o.f && times == o.times && then == o.then && to == o.to && chance == o.chance && on == o.on; }
};
struct Piece { bool on = false, loop = true; std::vector<Section> rows; };
constexpr int PARTS_MAX = 16, SECTIONS_MAX = 64, TIMES_MAX = 16;
// what's kept of a part, each ring's block by itself, so one can go in or out without the others. (Of a ring only what a part has counts: takePat, and
// its mute. No block: it isn't in this part, silent)
struct SongPart { std::array<std::shared_ptr<const Ring>, MAX_RINGS> r; std::shared_ptr<const Harmony> h; explicit operator bool() const { return h != nullptr; } };
// ----- LIVE: a ring that goes to other parts' blocks by itself -----
// to the next part's or a random other one's (RANDOM: one that has something to play, if there is one), every so many bars, chance times out of a hundred
struct ByItself { enum How { HAND, NEXT, RANDOM }; int how = HAND, every = 2, chance = 100; bool operator==(const ByItself& o) const { return how == o.how && every == o.every && chance == o.chance; } };

// one note: when (seconds of the engine clock and sixteenth steps), how long, what
struct NoteEvent {
  int ring = 0, ch = 1, note = 60, vel = 100;
  double at = 0, dur = 0;               // seconds
  double atStep = 0, durStep = 0;       // sixteenths
  bool hasLen = false;                  // a gate or tie set its length (MIDI holds it all; otherwise half)
  int gs = 0;                           // the global step it was scheduled from
  // for whoever makes the sound (the sound engine), as the web app's trigger() gets them
  double gain = 1;                      // a chord's notes share the level (1 / sqrt(notes))
  bool pitched = true;                  // a written pitch (false: a drum ring's own sound)
  double grp = 0;                       // the hit's time before strum: the notes of one hit, which don't cut each other
  double rnd = 0;                       // the hit's random draw (-1..1), the "rnd" mod source
  double la = 0, lb = 0;                // the step's mod lanes
  int hi = -1;                          // the ring's hit number
  double rd = 0;                        // the ring's own step, seconds
  int step = -1;                        // the ring's step it plays (for a display; -1: not from a ring's step)
  int line = -1;                        // the note of the ring's line it plays (-1: it has none)
  std::array<double, 5> pl{ { -1, -1, -1, -1, -1 } };   // the step's synth locks (ti, co, ha, sh, m), -1 unset
  SeqRead q;                            // the sequencer's routes, as this step read them
};
struct CcEvent { int ring = 0, ch = 1, cc = 74; double value = 64; bool force = false; double at = 0, atStep = 0; };

class Engine {
public:
  Engine();
  // ----- state -----
  std::vector<Ring> rings;
  Harmony harm;
  int swing = 50; std::string grooveTpl = "off"; double grooveAmt = 0.7;
  double bpm = 112;
  Song song;
  // saved patterns (Euclid's JSON pattern state). setSlot parses on the caller's thread, so a Song change
  // on the audio thread only applies an already-parsed pattern
  void setSlot(int i, const std::string& json);
  // the same in two halves: parse anywhere, then swap in with the engine locked (the old one comes back, to be freed
  // elsewhere). A pattern that doesn't parse is an empty slot
  using Parsed = std::shared_ptr<const void>;
  static Parsed parseSlot(const std::string& json);
  Parsed swapSlot(int i, Parsed p);
  // the web app's .mid: exactly one full polymeter cycle (at least a bar, at most 1024 steps), one track per ring
  // (names: the rings' names), swing and groove as heard, a fresh harmony run as if Play were pressed. The engine
  // playing isn't touched (it works on a copy)
  // (seed >= 0: the copy started with that seed first, as the web app after simRun(0, seed); tests)
  std::vector<uint8_t> midiFile(const std::vector<std::string>& names, int64_t seed = -1) const;
  bool songEnded() const { return songEnded_; }   // a Song that doesn't loop played its last part's last bar
  void songReset(){ songRow_ = -1; songBar_ = 0; songKey_ = 0; songEnded_ = false; }   // Song on or off: from the top on the next bar
  bool hasSlot(int i) const { return i >= 0 && i < 8 && slotParsed_[i] != nullptr; }
  // live controls
  bool flowOn = false, frozen = false, fillAll = false, evolving = false;
  // Evolve: a change every so many bars (1, 2, 4 or 8; 4 is the web app's). evolveHand: rings made by hand change too, and a ring with nothing in it stays that way (a pattern from
  // before doesn't ask for it, and stays as it was). Both saved with the pattern only when it's on and they aren't 4 and off (mix.eb, eh)
  int evolveBars = 4; bool evolveHand = false;
  bool queueLetsGo = false;                         // the app: a pattern asked for by hand (pendingSlot) lets a solo go as it lands; a Song's next part doesn't (the web app keeps both)
  bool evolveKeeps = false;                         // the app: Random's Back also goes to how it was when Evolve was turned on (the web app and the plugin have none of this)
  void setEvolve(bool on, int bars = 4, bool hand = false);   // turned on, it remembers the pattern as it is
  enum { EvolveRuns, WaitsDeja, WaitsFreeze, WaitsRings };
  int evolveWaits() const;                          // it's on, and nothing will change: Deja vu loops, Freeze, or no ring that could
  bool backIsEvolve() const { return evBase_ && !rpHist_.empty() && rpHist_.back().h == evBase_; }   // Random's Back goes to how it was when Evolve was turned on
  uint32_t evolves = 0; int evolvedRing = -1;       // for the screen: how many changes so far, and the last one's ring
  // Deja vu, for everything: every random draw (chance, the stochastic, Turing, Life and drum-map rings, Improvise,
  // Evolve, humanise, Song's shuffle). 0: every draw new, as always. Towards 0.5: recent bars come back as motifs
  // with variations. 0.5: the last dejaLen bars loop exactly (each time round the rings' own loops go back to where
  // it began, and Evolve holds). Past 0.5: those bars come back shuffled. Saved with the pattern when on (mix.dv, dl)
  double dejaVu = 0;
  int dejaLen = 4;                      // bars: 1, 2, 4, 8 or 16
  int dejaBar() const { return dvOn_ ? dvPos_ : -1; }   // the bar of the loop being scheduled (-1: off)
  int rollRate = 1;                     // 0 1/8, 1 1/16, 2 1/16T, 3 1/32
  int transpose = 0;                    // MIDI-in transpose, semitones
  bool midiOut = true;                  // CC lanes and LFOs only run when sending MIDI, as in the web app
  bool followPatternBpm = true;         // a loaded pattern sets the tempo (a plugin follows the host instead)
  // the hands and the outside world as mod sources: m1..m4 (macros), xy.x, xy.y, fol:N (ring N's level, 0..1, from
  // whoever makes the sound), cc:N (MIDI in, 0..1). Flow follows flowOn.
  std::map<std::string, double> globals{ {"m1", 0}, {"m2", 0}, {"m3", 0}, {"m4", 0}, {"xy.x", 0.5}, {"xy.y", 0.5} };

  // load Euclid's saved pattern state (the JSON the web app saves); false if it isn't one
  bool loadPattern(const std::string& json);
  // save it (serializePatternState): what the sequencer holds. A sound engine adds its part (Sound::savePattern);
  // without one, the rings' levels and sends aren't written and keep whatever the loading side has
  std::string savePattern() const;
  int64_t keepSeed = -1;                // mix.sd: the run's seed kept with the pattern (-1: a new one each play)
  // a ring more (up to 8, on the next free channel the web app suggests) or the last one less (never below 4)
  void setName(int i, const std::string& name);       // at most NAME_LETTERS, on one line (empty: the host's own name again). What plays doesn't notice
  static constexpr int NAME_LETTERS = 12;             // (not NAME_MAX: that word is the system's own, on Linux and on a Mac)
  static std::string cleanName(const std::string& s);
  bool addRing();
  bool removeRing();
  // Perform: keep the rings' patterns as scene A (0) or B (1) (holding the button: it becomes the active scene);
  // Random varies every ring that isn't muted (as the web app's), Back undoes Randoms one at a time (up to 16).
  // Loading a pattern or a scene forgets them
  // mutes: the scene keeps which rings are muted too (the web app's doesn't; it opens such a scene and leaves the mutes)
  void captureScene(int idx, bool mutes = false);
  bool randomPerform(uint32_t seed);
  bool randomBack();
  int randomDepth() const { return (int)rpHist_.size(); }
  // replace a stochastic ring's drawn loop (tests: the loop as the web app drew it)
  void setSq(int ring, const std::vector<SqStep>& sq);

  // ----- editing, as the web app's screens do it (each mirrors the function named; draws from the run's dice where
  // the web app does, and from rnd where it uses Math.random). An edit forgets where a replayed run starts
  // (start(seed, true) then starts from the rings as they are now), as the web app's touch() does -----
  // a scene now (the web app's applyScene): the rings' patterns from it, everything else kept. recallScene is the
  // scene button's tap: while playing it queues the scene for the next bar (a second tap cancels), stopped it's at once.
  // From one scene to the other the mutes stay as they are; the active scene asked for again is all of it, its mutes too
  // (when it kept them)
  void applyScene(int idx);
  void recallScene(int idx, bool playing);
  // ----- parts and the piece (the app; a host that only knows scenes A and B leaves usesParts off, and nothing here happens) -----
  // The parts are the scenes grown to sixteen (0 and 1 are the web app's A and B), and each keeps its mutes and its chords. What's changed in
  // a part stays in it: leaving it keeps it. Except with Evolve on and nothing changed by hand since it was gone into: then it's left as it was
  bool usesParts = false;                             // set it before a pattern is opened: there's always a part A then
  bool partTouched = false;                           // the host: something was changed by hand, in any ring (touchedSince: finds which)
  int parts() const;                                  // how many there are
  int part() const { return part_; }                  // the one that plays
  int newPart(int bars = 8);                          // this one kept, and a copy of what plays as the next one, now the one that plays (nothing changes in what's heard); a section with it. -1: there are sixteen
  void goPart(int idx, bool playing);                 // every ring on it: playing, with launchOn (again: never mind); stopped, at once. The piece lets go
  bool partBack(int idx);                             // as it was when it was last gone into
  bool partChanged(int idx) const;                    // ... and whether it isn't
  int copyPart(int idx, int bars = 8);                // a copy of any part, as the last one and a section; -1: there are sixteen
  bool deletePart(int idx);                           // and its sections; the last one left can't go
  void dropParts();                                   // its scenes and parts gone, what plays stays: for a new pattern built on the one that's open
  uint32_t partMutes(int idx) const;                  // its muted rings, a bit each
  const std::shared_ptr<const Ring>& keptRing(int idx, int ring) const;   // ... as it's kept, never changed after that (null: the ring itself is what plays there)
  const Ring& partRing(int idx, int ring) const;      // what it plays there: the ring itself, if it's on that block (its mute: partMutes)
  std::vector<Ring> partRings(int idx) const;         // ... all of them, copied
  int pendingPart = -1;                               // asked for: it lands with launchOn
  Piece piece;                                        // its sections: change them with these, so what plays stays where it is
  void setSection(int i, const Section& s);           // (the one that plays: its silent rings and its key at once, blocks of its own on the next bar, its part the next time round)
  int addSection(int at, const Section& s);           // -1: there are SECTIONS_MAX. (Roads follow the section they go to, here and when one is moved or deleted)
  void moveSection(int from, int to); bool deleteSection(int i);   // (the last one left can't go)
  uint32_t mutesAt(const Section& s) const;           // the rings silent there. One with a block of its own plays, unless the section says it's silent
  int pieceBars() const { int n = 0; for (const auto& w : piece.rows) n += w.b * w.times; return n; }   // every section, as many times as it plays
  int pieceLength() const;                            // in bars, along its roads: to its end, or once round. -1: that's never, or up to the dice
  bool pieceDice() const;                             // it goes its own way each time: a road or a block up to the dice
  int pieceRow() const { return piece.on ? pieceRow_ : -1; }
  int pieceBar() const { return pieceBar_; }
  int pieceTime() const { return pieceTime_; }        // which time it plays its section, from 0
  int pieceNext() const { return leads() && jumpPiece_ ? pieceFrom_ : -1; }   // the section it jumps to on the next bar (-1: it just goes on)
  static constexpr int UNDECIDED = -1, GOES_ON = -2, THE_END = -3;
  int pieceComes() const;                             // the section after this one, once it's decided: in this one's last bar. UNDECIDED, or THE_END
  bool pieceEnded() const { return pieceEnded_; }     // it's been to the end (the host stops, as with the song)
  void playPiece(bool on, bool playing, int from = 0);   // it leads from a section on: from the next bar, or the next start (also a jump, when it leads already); or it lets go, and the part goes on
  void pieceStopped();                                // the host stopped: the part's own rings, mutes and key are back (the next start leads from the same section), and nothing waits
  // ----- LIVE: rings on blocks of different parts -----
  // A block is one ring in one part. part() is home: its chords sound, and a ring is on its block there unless it's been put on another part's. A
  // block brings what the ring plays, never its sound, and the ring goes on where it would be had it played there all along. What a hand
  // changes on a ring stays in the part its block is from. That a ring is silent, or plays, by LIVE's doing, no part learns.
  static constexpr int NOTHING = -1, SILENCE = -2;
  enum LaunchOn { ON_BEAT, ON_BAR, ON_4_BARS }; int launchOn = ON_BAR;   // when what's asked for lands, while it plays (four bars from the start)
  int ringPart(int ring) const;                       // the part whose block it's on
  uint32_t ringsOn(int part) const;                   // the rings on that part's blocks, a bit each
  bool mixed() const;                                 // not all as the home part has it (while the piece leads: no)
  void launch(int ring, int what, bool playing);      // on a part's block, or SILENCE: with launchOn, or stopped, at once. What it waits for already: never mind. A piece that leads lets go
  int waitsFor(int ring) const { return ring >= 0 && ring < MAX_RINGS ? want_[(size_t)ring] : NOTHING; }   // a part, SILENCE or NOTHING
  bool waitsForBar(int ring) const { return ring >= 0 && ring < MAX_RINGS && ((wantBar_ >> ring) & 1u); }   // it chose that by itself: it lands on the bar
  std::array<ByItself, MAX_RINGS> self;               // chosen a beat before the bar, so it can be seen, and landing on it. (setSelf changes it)
  void setSelf(int ring, const ByItself& s);
  void dice(uint32_t seed, bool playing);             // every ring that plays goes to another part's block
  void together(bool playing);                        // all of them home, and by hand
  void takeOver();                                    // the piece lets go and nothing changes in what's heard: its section's blocks, silent rings and key stay
  int liveKey() const { return liveKey_; }            // ... that key, until a part is gone to
  void tidy();                                        // the host, once a hand has muted or unmuted: a ring that's silent, or plays, as the home part has it isn't LIVE's any more, so the next mute by hand is the part's
  // what the hands did, bar by bar since the start, always written down: the part, who was silent, the key, the fills, and the part each ring's block
  // was from (what lands in the first half of a bar counts for it)
  struct Done { int p = 0; uint32_t m = 0; int k = 0, f = 0; std::array<int8_t, MAX_RINGS> on{}; };
  std::vector<Section> played(int* bars = nullptr) const;   // ... as sections: bars alike together, a fill ends one. The newest SECTIONS_MAX of them; how many bars that is
  int playedBars() const { return (int)done_.size(); }
  bool keepPlayed(bool playing);                      // ... as the piece, which lets go, with every ring by hand (false: nothing yet)
  // ----- motion -----
  // ring -1 is the macros, whose lanes are M1 to M4. The block is the one the ring is on now
  double handAt = -1;                                 // what's heard at this moment (the clock run() is given): a hand moves to that, not to what's being worked out, which is a moment later, and much later over Bluetooth. A host says it before each run(). Below 0: it's the step that's being worked out
  int motionLane(int ring, const std::string& dest, bool make);   // the lane that moves that control (a ring's; a route's destination). make: a new one if there's none. -1: none, or no room (eight lanes, 16 routes)
  int motionLane(int ring, const std::string& dest) const;       // ... the one there is
  bool motionRoom(int ring, const std::string& dest) const;      // ... is there one, or room for it?
  void motionHand(int ring, int lane, double v, int bars = 4);   // a finger is on the control, v from where it stands, in a route's units: heard at once, and written while it plays, over what was there. bars: a new line's
  void motionLet(int ring, int lane);                 // ... and off it. What it didn't go over stays as it was
  bool motionHeld(int ring, int lane) const;
  const MotionLine* motionOf(int ring, int lane) const;          // its line in this block (null: none)
  static const MotionLine* motionOf(const std::shared_ptr<const Motion>& m, int lane){ return m && lane >= 0 && lane < MOTION_LANES && !m->l[(size_t)lane].p.empty() ? &m->l[(size_t)lane] : nullptr; }   // ... in any (partRing(p, r).mo)
  void setMotion(int ring, int lane, const MotionLine& l);       // drawn by hand; an empty one: cleared
  void clearMotion(int ring);                         // every line of this block's
  void dropMotion(int ring, int lane);                // that lane in every block, and its route
  bool motionAnywhere(int ring, int lane) const;      // does any block have a line for it?
  double motionNow(int ring, int lane, double t) const;          // what it adds at time t, -1..1 (0 when it isn't playing)
  double macroNow(int k, double t) const;             // macro k (0..3) as it's heard: where the hand has it, and its motion, 0..1
  double motionAt(int ring, int lane, double t) const;           // how far through its line it is, 0..1 (-1: no line, or not playing)

  // for a host's undo: the parts and the piece as they are; and back, once the rings and the harmony of that moment are back in place (the
  // piece goes on where it is)
  struct PartsKept {
    std::array<SongPart, PARTS_MAX> parts, was; int part = 0; bool led = false, loop = true; std::vector<Section> rows;
    std::array<int8_t, MAX_RINGS> from{ { -1, -1, -1, -1, -1, -1, -1, -1 } }; uint32_t live = 0; int key = 0; std::array<ByItself, MAX_RINGS> self; uint32_t touched = 0; bool harm = false; uint32_t letters = 0;
  };
  PartsKept partsKept() const; void partsBack(const PartsKept& k);
  // was what plays changed since those, by hand? (A mute, a sound or a level isn't that.) Those rings are touched: with Evolve on their blocks keep it
  bool touchedSince(const std::vector<Ring>& r, const Harmony& h);
  void touchedRing(int r){ if (evolving && r >= 0 && r < MAX_RINGS) ringsTouched_ |= 1u << r; }   // ... or it's known which
  // something is only being tried on that ring (was: as it is without it): its block is kept without it when the ring leaves, and that ends it (tryingRing: -1)
  void tryOn(int r, std::shared_ptr<const Ring> was){ tryRing_ = r; tryWas_ = std::move(was); }
  int tryingRing() const { return tryRing_; }
  void takePatOf(Ring& to, const Ring& from){ takePat(to, from); }
  // a saved pattern's parts worked out ahead, on the host's own thread (partsKept of an engine that opened it), so a slot landing on the bar
  // doesn't do it on the audio's
  std::array<std::shared_ptr<const PartsKept>, 8> slotParts;
  // freezeToGrid: what the ring plays now becomes its steps (Euclid's hits; a Stochastic, Turing, drum map or Life
  // loop with its notes and velocities, over the old steps), and the ring is a Grid ring
  void freezeToGrid(int ring);
  void keepAsGrid(int ring){ rpHist_.clear(); freezeToGrid(ring); }   // Keep as grid (soKeep, genKeep): Random's Back starts over too
  // setMode: the Rhythm tab's mode buttons (to Grid it freezes; to Reply a ring never answers itself)
  void setMode(int ring, Mode m);
  // a line of notes for a ring: on, its notes are its own, in the harmony's key and scale if it had none; off, it's as before
  void setLine(int ring, bool on);
  void giveLine(Ring& t) const;                       // ... on a ring that may not be one of these (a tile, tried)
  bool lineOn(const Ring& t) const { return t.line.n > 0 && t.role == "note"; }
  bool lanesOn(const Ring& t) const { if (lineOn(t)) return true; for (const auto& l : t.own) if (l.n > 0) return true; return false; }
  int lineIndex(const Ring& t, int64_t k) const;      // the note of the line at the ring's step k (waits: the one that comes next)
  // yours over the generator: on a generator's ring (Euclid, Stochastic, Turing, Drum map, Life) a step can be pinned,
  // so it plays (with its own velocity, chance, repeats and note) or stays silent whatever the generator does; the
  // generator goes on with the rest, and a change to it (hits, steps, a new draw) keeps what you pinned.
  // genHit: what the generator plays at step j; stepHit: what plays (the generator's, or yours). A Grid ring's steps are
  // all yours already
  bool genHit(const Ring& t, int j) const;
  bool stepHit(const Ring& t, int j) const;
  // a tap: a Grid ring's step on or off; a generator's step pinned the other way (or let go, when the generator plays
  // it that way anyway)
  void toggleStep(int ring, int j);
  // a step about to be edited (velocity, chance, repeats, note): a generator's hit becomes yours, playing as it does
  // now (a rest stays the generator's)
  void pinStep(int ring, int j);
  // turn a ring by d steps (> 0: onto later steps): Euclid's rotation with its pinned steps, a Grid ring's steps
  void rotateRing(int ring, int d);
  // Steps: shift the ring's steps one left (d -1) or right (+1), freezing it to Grid first (cShL, cShR); new random
  // steps (cRand); clear them (cClear). Both of the last make it a Grid ring
  void shiftSteps(int ring, int d);
  void randomSteps(int ring, const Rand& rnd);
  void clearSteps(int ring);
  // Rhythm's New pattern / New steps / New loop / New seed / Somewhere else on the map / Another way to answer
  // (ringRand), and Random under the wheel (randomAll: every ring, hand-made Grid rings left alone)
  void randomRing(int ring, const Rand& rnd);
  void randomAll(const Rand& rnd);
  // Harmony: tap a chord of a looped progression to re-roll just that one (rerollChord, then harmTouched(false)):
  // the loop is kept as it is with that chord drawn again. false when the progression doesn't loop. New progression
  // (hNew): a new seed, nothing kept
  bool rerollChord(int idx, const Rand& rnd, bool playing = false);
  void newProgression(const Rand& rnd);
  std::string chordLabel(int c);        // the name the Harmony tab shows for chord c of the progression ("Am7", "C/G")
  // Perform's accumulator reset (accReset): every accumulating step starts again from its own note
  void resetAccumulators(){ run_.acc.clear(); }
  // setBpm: rounded, 112 for nothing, 60..180 (euclid/limits.h)
  void setBpm(double v);

  // ----- transport -----
  // from the top, with the run's dice seeded. replay: put the rings back as they were at the first start since the
  // pattern was loaded (Stochastic, Turing and Life loops and Evolve change them as they play), so a run repeats exactly
  // at: where the run starts on the caller's clock (seconds), so a phone or plugin can share one clock with its audio
  // fromStep: the global step it starts on (the web app's startPlay({ from }), following an outside clock's Continue):
  // the step count, and the modulation beat clock (from / 4), start there; the dice, harmony and Song from the top
  void start(uint32_t seed, bool replay = false, double at = 0, int64_t fromStep = 0);
  // following an outside clock (MIDI clock in): when set, run() asks it for the time of each step it is about to
  // schedule and, for an answer >= 0, the step goes there (as the web app's clockStepTime); < 0: on its own clock
  std::function<double(int64_t step)> stepClock;
  // move the clock on: schedule every global step that starts before `until` (seconds)
  void run(double until, std::vector<NoteEvent>& notes, std::vector<CcEvent>& ccs);
  void flushAll(std::vector<NoteEvent>& notes);   // notes still waiting (repeats that land later)
  int stepCount() const { return stepCount_; }
  // after changing a ring's hits, steps, rotation or mode from outside (a UI): its pattern is worked out again
  void ringChanged(int i){ if (i >= 0 && i < (int)rings.size()) refreshPat(rings[i]); dvSnapOk_ = false; }
  double nextTime() const { return nextTime_; }
  // when the steps already scheduled start (seconds, the engine's clock), kept for the last STEP_HIST of them: the
  // global step heard at time t (fractional; -1 before the run's first step or with nothing scheduled yet), and one
  // step's start time (false: not scheduled yet, or too long ago)
  static constexpr int STEP_HIST = 256;
  double stepAt(double t) const;
  bool stepTime(int64_t step, double& at) const;
  uint32_t runs() const { return runs_; }   // counts start(): a reader can tell a new run began
  double stepDur() const { return 60.0 / bpm / 4.0; }
  int pendingSlot = -1;                 // a pattern asked for: it lands on the next bar
  // a saved pattern (a Song part or pendingSlot) that landed during run(): which slot, and the index in run()'s notes
  // of the first note it played. The host swaps in that pattern's sound there, and sets landedSlot back to -1
  int landedSlot = -1; size_t landedAt = 0;
  int pendingScene = -1;                // scene A (0) or B (1) asked for: it lands on the next bar
  int activeScene = -1;
  bool hasScene(int i) const { return usesParts ? hasPart(i) : i >= 0 && i < 2 && scenes_[(size_t)i] != nullptr; }

  // ----- helpers the hosts and tests also use -----
  static std::vector<bool> euclidPattern(int k, int n, int r);
  int stepNote(const Ring& t, int deg) const;
  int ringPos(const Ring& t, int64_t k) const;
  bool hushed(const Ring& t) const;
  int songRow() const { return songRow_; }
  double arcNow() const { return arcNow_; }
  static bool sqMode(const Ring& t){ return t.mode == Mode::Stoch || t.mode == Mode::Turing || t.mode == Mode::Map || t.mode == Mode::Life || t.mode == Mode::Chaos; }
  // metric accents: Barlow's indispensability of each of n steps (the downbeat 1, the step after it 0), the metre read
  // as beats of four steps where n allows (16: 4/4 in sixteenths; 12: 3/4; 6: three twos; 9: three threes)
  static const std::vector<double>& metricWeights(int n);
  static double accentGain(double amount, double w){ return 1 + amount * (0.2 * w - 0.6 * (1 - w)); }   // full: 1.2x the downbeat, 0.4x the weakest
  // Order to chaos: r for c (0..1), and what it plays there ("STEADY", "2", "4", "8", "16", "3" in its window, "CHAOS")
  static double logisticR(double c);
  static const char* logisticName(double c);
  // Keep that: what the ring played its last time round (which steps sounded, how loud, which note, how early or late
  // a hand played them) becomes its steps, a Grid ring from now on, Improvise off. false: nothing heard yet (or an
  // answering ring). keepThatAll: every ring that's sounding; how many
  // heardBy: the engine's time heard now (a host that schedules ahead): a step scheduled after it counts its time round
  // before
  bool keepThat(int ring, double heardBy = 1e300);
  int keepThatAll(double heardBy = 1e300);
  int songBar() const { return songBar_; }
  std::string chordName(int bar);
  int chordIndexAt(int bar) const { return harmChangeIndex(bar); }   // which chord of the progression plays at that bar
  int chordNotes(int bar, int* out, int max);   // that chord's notes (semitones over C, as voiced from the root), how many; 0 without harmony
  // after a harmony change (harmTouched): keep the chords already played, draw what's coming again; structural or
  // stopped: all of them
  void harmTouched(bool structural, bool playing){
    if (structural || !playing){ run_.memo.clear(); return; }
    const int L = harm.loop > 0 ? harm.loop : 0, keep = L ? (run_.lastC % L) + 1 : run_.lastC + 1;
    run_.memo.resize((size_t)std::max(0, std::min((int)run_.memo.size(), keep)));
  }       // the chord at that bar, for a readout ("Am7"); "" without harmony
  // the modulation beat clock (the web app's modClock): bpm, and the beat at time at; whoever makes the sound follows it
  void modClock(double& at, double& beat, double& bpmNow) const { at = clkAt_; beat = clkBeat_; bpmNow = clkBpm_; }

private:
  struct VPrev { int chordId; std::string style; int oct; std::vector<int> v; };
  struct Cap { double pos; int note, vel; double dur; bool len; };
  struct Run {
    std::vector<Chord> memo; std::map<int, VPrev> vprev; std::map<int, int> hits, mel; int lastC = -1;
    std::map<std::tuple<int, int, int>, int> acc; std::map<int, bool> pre;
    std::map<int, int> imp;                               // Improvise: the last note each ring played
    std::map<int, int> line;                              // a line that waits: how many of its notes a ring has played
    std::map<int, std::map<int, std::vector<Cap>>> cap;   // call and response: ring -> bar -> what it played
  };
  struct Hit { int vel; double frac, div; int deg; int chd; std::vector<int> xs; };
  struct Ev { int note; int vel; double frac, div, off = 0; bool pitched = true; double len = 0, gl = 0, gain = 1; };
  struct Later { int ring; int ringId; double at; NoteEvent ev; };

  Rng rng_, lfoRng_;
  std::vector<Ring> startRings_;
  double clkAt_ = 0, clkBeat_ = 0, clkBpm_ = 120;          // the modulation beat clock (modClock)
  double arcNow_ = 0; int songKey_ = 0;
  // generators
  void turingDraw(Ring& t); void turingFill(Ring& t); bool turingStep(Ring& t, int s);
  SqStep mapStep(const Ring& t, int j, const std::array<double, QN>* Q, bool chaos);
  void lifeSeed(Ring& t); void lifeFill(Ring& t); void lifeGen(Ring& t, int64_t pass);
  void chaosFill(Ring& t); void chaosNext(Ring& t);
  // what each ring's steps played the last time they came round (Keep that): the hit before the Mod tab's routes, with
  // humanise's own random part (velocity and timing)
  struct Heard { int id = 0; int64_t k = -1; bool on = false; int vel = 100, deg = 0, rat = 1; double gt = 0; double vm = 1, nd = 0, at = 0; };
  std::array<std::array<Heard, STEPS_MAX>, MAX_RINGS> heard_{}, heardPrev_{};   // each step's last time round, and the one before (what's scheduled may not be heard yet)
  int evDeg_ = 0, evVel_ = 100;         // the first hit eventsFor made (its degree and velocity)
  void capture(int i, double at, double stepDur, int note, int vel, double dur, bool len);
  void replyStep(int i, double stepDur, bool keep, std::vector<NoteEvent>& out);
  double arcAt(int step) const;
  Chord harmGenNr(int c, const Chord* prev, int32_t seed, bool moveFirst);
  Chord harmGenPd(int c, const Chord* prev, int32_t seed, bool moveFirst);
  Chord ownChord(int r, int q, bool sev, bool nine, int bs);
  double harmT(int c) const; double harmC(int c) const;
  void decGen(Ring& t, const void* sv, bool full);
  std::map<int, std::map<int, std::vector<double>>> hits_;  // listening ring id -> source ring -> its last 16 hit times
  bool seqMods(int ri, double time, int s, double stepDur, int hi, std::array<double, QN>& Q, std::array<bool, QN>& has);
  SeqRead q_;                           // what seqMods read last
  double modSrc(const Ring& t, const std::string& id, double now, double b0, double len, int32_t seed, double vel, double rnd, double la, double lb, int hiN);
  Run run_;
  int stepCount_ = 0; double nextTime_ = 0;
  std::array<double, STEP_HIST> stepHist_{}; int64_t runFrom_ = 0; uint32_t runs_ = 0;
  std::vector<Later> later_;
  int nextRingId_ = 1, nextChordId_ = 1;
  int songRow_ = -1, songBar_ = 0, lastSlot_ = -1, slotLoads_ = 0; bool songEnded_ = false;

  double grand(){ return dvOn_ ? dvDraw() : rng_.next(); }
  // deja vu: a seed per bar of the loop, the replayed stream and a fresh one for what's new; what the rings and the run
  // remember, kept where the loop began
  bool dvOn_ = false, dvSnapOk_ = false; int dvStart_ = 0, dvPos_ = 0; double dvMut_ = 0;
  Rng dvFresh_, dvReplay_; std::array<uint32_t, 16> dvSeed_{}; std::array<bool, 16> dvHas_{};
  // each bar of the loop as it began: what the rings' own loops held, and what the run remembers per ring
  struct DvRing { int id; std::vector<SqStep> sq; std::vector<int> tu, row; int hn; double lx; int lc; };
  struct DvState { bool ok = false; std::vector<DvRing> rings; std::map<std::tuple<int, int, int>, int> acc; std::map<int, int> imp, hits, line; std::map<int, bool> pre; };
  std::array<DvState, 16> dvState_;
  double dvDraw(){ const double a = dvReplay_.next(); if (dvMut_ > 0){ const double u = dvFresh_.next(), f = dvFresh_.next(); if (u < dvMut_) return f; } return a; }
  void dvBar(int bar);
  int dvSlot_ = 0;
  // each ring's step draws from its own seed (the bar's, the ring, the step), so one draw that comes out new (a hit
  // that became a rest) doesn't shift every draw after it
  void dvStep(int ring, int key){
    uint32_t h = dvSeed_[(size_t)dvSlot_] ^ (uint32_t)(ring + 1) * 0x9E3779B1u ^ (uint32_t)(key + 7) * 0x85EBCA77u;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    dvReplay_.seed(h);
  }
  void pinOn(int ring, int j);         // pinStep, whatever the generator plays there
  void dvSnapshot(int slot);
  void dvRestore(int slot);
  Ring makeRing(int i);
  void refreshPat(Ring& t);
  void stochDraw(Ring& t, int j);
  void ensureSq(Ring& t);
  void setRole(Ring& t, const std::string& role, const std::string& style);
  bool applyPatternState(const void* parsedJson);
  std::array<std::shared_ptr<const void>, 8> slotParsed_;
  std::array<std::shared_ptr<const void>, 2> scenes_;
  bool hasPart(int i) const { return i >= 0 && i < PARTS_MAX && (bool)parts_[(size_t)i]; }
  std::array<SongPart, PARTS_MAX> parts_, partWas_;   // ... and as they were when they were gone into
  int part_ = 0, pieceRow_ = -1, pieceBar_ = 0, pieceFrom_ = -1; bool pieceEnded_ = false, pieceFill_ = false, jumpPiece_ = false;
  bool leads() const { return piece.on && pieceRow_ >= 0; }   // the piece's own mutes are on the rings, not the part's
  static constexpr int DONE_MAX = 512; std::vector<Done> done_; size_t doneAt_ = 0; uint32_t barMutes_ = 0; int barFill_ = 0, barPart_ = 0, barKey_ = 0;
  // LIVE: the part each ring's block is from (-1: home), what it waits for, and the bits of the rings whose silence is LIVE's, not the part's
  using PerRing = std::array<int8_t, MAX_RINGS>; static constexpr PerRing NONE{ { -1, -1, -1, -1, -1, -1, -1, -1 } };
  PerRing from_ = NONE, want_ = NONE, barOn_ = NONE, pieceOn_ = NONE; uint32_t liveM_ = 0, wantBar_ = 0, ringsTouched_ = 0, pieceRings_ = 0; bool harmTouched_ = false;
  int tryRing_ = -1; std::shared_ptr<const Ring> tryWas_;
  int rowKey() const { return song.on && songRow_ >= 0 && songRow_ < (int)song.rows.size() ? song.rows[(size_t)songRow_].k : 0; }   // SET's: its row's
  int liveKey_ = 0, pieceTime_ = 0, pieceNext_ = UNDECIDED; uint32_t diceSeed_ = 0;
  uint32_t letters_ = 0, lettersMade_ = 0; void lostPart(int i, bool closeUp);   // which letters are which parts (another number once one was deleted), for what was written down
  // motion: the block each ring is on since when (its line starts there), and the one before it, for what's heard a little later than it's worked out
  struct Block { int part = -1, wasPart = -1; int64_t from = 0, at = 0, wasFrom = 0, wasAt = 0; std::shared_ptr<const Motion> cur, was; };   // (at: the first step on it)
  std::array<Block, MAX_RINGS + 1> block_; bool blocksAgain_ = false;   // (the last one: the macros')
  // (pos: how far the hand has got, in steps, with prev on the control then. part, from: the block that a and w are of, and the step its line starts at; letters: which part that is, should one be deleted)
  struct Take { bool on = false, any = false, there = false, wrote = false; int ring = 0, lane = 0, bars = 4, part = -1; int64_t from = 0; uint32_t letters = 0; double v = 0, prev = 0, pos = 0; std::array<int16_t, 16 * MOTION_BARS> a{}; std::array<bool, 16 * MOTION_BARS> w{}; };
  std::array<Take, 6> takes_;                         // the fingers writing now
  std::shared_ptr<const Motion>& motionRef(int ring){ return ring < 0 ? harm.mo : rings[(size_t)ring].mo; }
  const std::shared_ptr<const Motion>& motionRef(int ring) const { return ring < 0 ? harm.mo : rings[(size_t)ring].mo; }
  bool motionOk(int ring, int lane) const { return ring >= -1 && ring < (int)rings.size() && ring < MAX_RINGS && lane >= 0 && lane < (ring < 0 ? 4 : MOTION_LANES); }
  void motionStart(); void motionTick(); void motionKeep(); void motionWrite(Take& T); void motionPut(int ring, int lane, const MotionLine& l); void motionPutIn(int part, int ring, int lane, const MotionLine& l);
  void motionFollow(double pos); void motionMark(Take& T, int64_t step, double v); void motionOff(){ for (auto& T : takes_) T.on = false; }
  const std::shared_ptr<const Motion>& motionIn(int part, int ring) const;   // that part's lines, wherever they are now
  double motionStep(int ring, int lane, double step, double* f = nullptr) const;
  bool ownMute(int r) const; bool keptMute(int p, int r) const;
  void keepRings(uint32_t which, bool all, bool mutes = true); void keepHarm(bool all); void takeRing(int r, int p); void goHome(); void unmix(); void noWaits();
  void landPart(int i); void ask(int r, int what, bool playing); void landRings(uint32_t which); void landWaiting(); void wander(); void halfBar(); void whoPlays(); void sectionMutes();
  void noRing(size_t r); static void copyPat(Ring& to, const Ring& from); static bool samePat(const Ring& a, const Ring& b);
  bool blockPlays(int p, int r) const; int somewhere(int r, int but, double u, bool any) const; double die(int what, int bar, int k) const;
  void moved(const std::function<int(int)>& at, std::vector<Section>& rows); void decide(); void toSection(const Section& w, bool led);
  void keepPart(bool mutes = true); void leavePart(); // what plays now is its parts'; ... if that's what leaving it does
  void enterPart(int idx, uint32_t but = 0); void enterSection(int row, int time); void pieceTick(); void doneStep(int inBar);
  void setHarm(const void* h);                        // the harmony from its saved form
  const PartsKept* ready_ = nullptr; PartsKept startParts_;                               // the parts as they were at the start, for a run that's kept (as startRings_)
  void takePat(Ring& to, const Ring& from);           // the pattern of a ring from another: what a part has of it
  void readParts(const void* v); void ownMutes();     // the parts and the piece from a pattern; the part's own mutes on the rings
  struct Shake { std::shared_ptr<const void> h; uint32_t gone = 0; };   // the rings' patterns before it (null: a muted ring); the rings that have gone to another block since
  std::vector<Shake> rpHist_;                         // Random's history
  std::shared_ptr<const void> evBase_;                // the one in there from when Evolve was turned on (every ring's)
  void evolveBase();                                  // that one, now
  void evBaseGone(); bool evBaseThere() const;                           // (still in there: a scene, another generator or new steps start the history over)
  struct HandMoves { std::vector<std::pair<int, int>> moves; std::vector<int> comes, goes; bool any() const { return !moves.empty() || !comes.empty() || !goes.empty(); } };
  HandMoves handMoves(const Ring& t) const;           // by hand: a hit to a free step beside it, or a quiet one that comes or goes
  void mutateHand(int i);
  std::vector<int> evolvable() const;                 // the rings Evolve may change
  void setRingPat(Ring& t, const void* json);
  void mutate(int i);
  // editing (edit.cpp)
  void touch_(){ startRings_.clear(); dvSnapOk_ = false; }
  void randomCells(int i, const Rand& rnd);
  void randomise(int i, bool force, const Rand& rnd);
  void renewGen(Ring& t, const Rand& rnd);
  std::string chordNameOf(const Chord& ch) const;
  void songTick();
  int songNext(int i);
  void loadSlot(int p);

  // harmony
  Chord harmGen(int c, const Chord* prev, int32_t seed, bool moveFirst);
  std::vector<int> chordIntervals(const Chord& ch) const;
  int harmChangeIndex(int bar) const;
  const Chord& runChord(int c);
  const Chord& harmonyAt(int step);
  std::vector<int> voiceChord(const std::vector<int>& iv, int oct, const std::string& style, const std::vector<int>* prev) const;
  int melodyNote(const Ring& t, const std::vector<int>& iv, int n, int ringIdx);

  // steps
  std::vector<Hit> rollHits(int gs) const;
  std::vector<Hit> repeatHits(const Cell& c, int deg, const std::vector<int>& xs) const;
  bool flowOk(const Cell& c) const { return !c.fl || (c.fl == 1) == flowOn; }
  bool condOk(int ri, const Cell& c, int64_t k);
  std::vector<Hit> hitsFor(int ri, int s, int gs, int64_t rk);
  std::vector<Ev> eventsFor(int ri, int s, int step, int64_t rk);
  int64_t ringLoop(const Ring& t, int64_t k) const;
  void feel(const Ring& t, int64_t gs, double& off, double& vm, double* offR = nullptr, double* vmR = nullptr);
  void fire(int ri, const NoteEvent& e, std::vector<NoteEvent>& out);
  void flushLater(double until, std::vector<NoteEvent>& out);
};

}  // namespace euclid
