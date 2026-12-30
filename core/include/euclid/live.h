// The live view of a run, for whatever draws it or sends it on (the canvas, OSC to TouchDesigner, a projector):
// what is being heard right now, and every hit and step as it comes.
//
// The audio thread writes and never waits: after each Engine::run it hands the bus what was scheduled
// (scheduled()), then once a block it writes the state as heard (begin(), the sound's part, commit()).
// Any number of readers on any other threads take a consistent copy whenever they like (read()), and each
// subscriber gets its own queue of events, stamped with when they will be heard (pop()).
//
// Times are on the engine's clock (the seconds Engine::run schedules on); `wall` is the publisher's steady clock
// (LiveBus::wallNow()), so a reader between two blocks can carry the state on to its own moment (stepAt, timeAt).
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>
#include "euclid/core.h"

namespace euclid {

enum : uint32_t { LIVE_MUTE = 1, LIVE_SOLO = 2, LIVE_HUSHED = 4, LIVE_ROLL = 8 };

constexpr int LIVE_ROUTES = 16;      // as many as a ring can have

struct LiveRing {
  int32_t n = 16, hits = 0;          // steps, and hits among them
  int32_t mode = 0, dir = 0;         // euclid::Mode, euclid::Dir
  uint64_t pat = 0;                  // the hits: bit j is step j (the generator's, and yours over it)
  uint64_t mine = 0, quiet = 0;      // the steps that are yours (a Grid ring's, or pinned over a generator), and the ones you silenced
  int32_t pos = -1, next = -1;       // the step heard now and the one after it (-1: not playing)
  int64_t turn = -1;                 // how many steps it has gone in all: where a lane with a length of its own is (-1: not playing)
  float frac = 0;                    // how far through that step, 0..1
  float rdur = 0;                    // the ring's step, seconds (its speed moves it)
  uint32_t flags = 0;                // LIVE_MUTE | LIVE_SOLO | LIVE_HUSHED | LIVE_ROLL
  int32_t lastNote = -1, lastVel = 0, lastStep = -1;
  float lastDur = 0;
  int32_t lastLine = -1;             // the note of its line it played (-1: it has none)
  double lastAt = -1;                // the last hit heard (-1: none yet this run)
  float env = 0;                     // the ring's sound as heard, 0..1 (fol:N); the host's sound fills it
  float lfo1 = 0, lfo2 = 0;          // the ring's two LFOs, -1..1
  int32_t duckBy = -1;               // the ring that ducks this one (RingSound::dkBy; -1: none) ...
  float duck = 0;                    // ... and how far down it is right now: 0 not at all, 1 silent. (env has it in already)
  float route[LIVE_ROUTES] = {};     // what each of its routes adds right now, in the order of Ring::mod.routes
  uint8_t mo = 0, moRec = 0;         // the lanes that have a line in the block it's on, and those being written now, a bit each
  float lock[5] = { -1, -1, -1, -1, -1 };   // the last note's own Tone, Shape, Body, Length, Model over the panel's (NoteEvent::pl), -1: none
  // where this ring is at the reader's moment: the step, and how far through it
  int32_t stepAt(double dt, float& f) const {
    if (pos < 0 || rdur <= 0){ f = 0; return pos; }
    const double x = frac + dt / rdur;
    if (x < 1){ f = (float)(x < 0 ? 0 : x); return pos; }
    f = (float)(x - 1 < 1 ? x - 1 : 0.999); return next;
  }
  int64_t turnAt(double dt) const { return pos < 0 || turn < 0 ? -1 : rdur > 0 && frac + dt / rdur >= 1 ? turn + 1 : turn; }
  bool hit(int j) const { return j >= 0 && j < 64 && ((pat >> j) & 1u); }
};

struct LiveState {
  int32_t part = -1, pendingPart = -1, pieceRow = -1, pieceBar = 0;   // the part that plays and the one asked for; where in the piece (-1: it doesn't lead)
  int32_t pieceTime = 0, pieceComes = -1;                             // which time it plays that section; what comes after it, once decided (Engine::pieceComes)
  int8_t on[MAX_RINGS] = {}, wants[MAX_RINGS] = {}; uint32_t wantsBar = 0;   // each ring's block's part, what it waits for (Engine::waitsFor), and whether it chose that by itself
  uint64_t frame = 0;                // counts commits
  double time = -1;                  // the engine-clock time being heard at `wall`
  double wall = 0;                   // when (LiveBus::wallNow())
  double step = -1;                  // the global step heard, fractional (-1: not playing)
  double stepDur = 0.125;            // a sixteenth, seconds
  double bpm = 120;
  int32_t playing = 0, bar = 0;
  uint32_t run = 0;                  // counts runs (Engine::runs())
  float arc = 0;
  float macro[4] = { 0, 0, 0, 0 }, x = 0.5f, y = 0.5f;               // where the hand has them ...
  float macroNow[4] = { 0, 0, 0, 0 }; uint8_t macroMo = 0, macroRec = 0;   // ... and as they're heard, with their motion; the ones with a line in this part, and those being written, a bit each
  int32_t nRings = 0;
  LiveRing rings[MAX_RINGS];
  char chord[16] = { 0 }, nextChord[16] = { 0 };   // as the app names them ("Am7"); "" without harmony
  int32_t chordN = 0, chordNotes[6] = { 0, 0, 0, 0, 0, 0 };   // the heard chord's notes, semitones over C
  int32_t songRow = -1, songBar = 0, scene = -1, pendingScene = -1, pendingSlot = -1;
  float dejaVu = 0; int32_t dejaLen = 4, dejaBar = -1;          // deja vu: how much, the loop's bars, which one (-1: off)
  // carried on to the reader's moment
  double timeAt(double wallNow) const { return time + (wallNow - wall); }
  double stepAt(double wallNow) const { return step < 0 || stepDur <= 0 ? -1 : step + (wallNow - wall) / stepDur; }
};
static_assert(std::is_trivially_copyable<LiveState>::value, "LiveState is copied word by word");

enum class LiveType : uint8_t { Hit = 1, Step = 2, Chord = 3 };
struct LiveEvent {
  double at = 0;                     // when it's heard, on the engine's clock
  float dur = 0;                     // Hit: seconds
  int32_t step = 0;                  // Hit: the ring's step; Step: the global step; Chord: the bar
  int32_t gs = 0;                    // the global step it was scheduled from
  LiveType type = LiveType::Hit;
  uint8_t ring = 0;                  // Hit
  uint8_t note = 0, vel = 0;         // Hit: the note; Chord: the root (semitones over C) and how many notes
};

class LiveBus {
public:
  static constexpr int SUBS = 4, CAP = 2048, PEND = 64;
  static double wallNow(){ return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

  // ----- the audio thread (with the engine locked) -----
  // after Engine::run: its notes from `from` on, and the steps it scheduled
  void scheduled(Engine& E, const std::vector<NoteEvent>& notes, size_t from = 0);
  // a hit that didn't come from the run (a key played by hand): seen like the others
  void extra(const NoteEvent& e){ hit(e); }
  // the state as heard at `heard` (engine clock) at wall time `wall`; the host then adds its sound's part
  // (Sound::live) and commits
  LiveState& begin(Engine& E, double heard, double wall, bool playing);
  void commit();

  // ----- the readers -----
  bool read(LiveState& out) const;                  // a consistent copy (false: nothing yet, or the writer was busy)
  int subscribe();                                  // a queue of events from now on; -1 when all are taken
  void unsubscribe(int sub){ if (sub >= 0 && sub < SUBS) q_[sub].on.store(false, std::memory_order_release); }
  bool pop(int sub, LiveEvent& e);                  // that subscriber's own thread
  uint32_t dropped(int sub) const { return sub >= 0 && sub < SUBS ? q_[sub].dropped.load(std::memory_order_relaxed) : 0; }

private:
  static constexpr size_t W = (sizeof(LiveState) + 3) / 4;
  struct Q { std::atomic<bool> on{ false }; std::atomic<uint32_t> w{ 0 }, r{ 0 }, dropped{ 0 }; std::array<LiveEvent, CAP> buf; };
  struct Pend { double at; float dur; int32_t note, vel, step, line; };
  void push(const LiveEvent& e);
  void hit(const NoteEvent& e);
  void newRun(Engine& E);

  std::atomic<uint32_t> seq_{ 0 };
  std::array<std::atomic<uint32_t>, W> words_{};
  LiveState st_;                                     // the writer's
  Q q_[SUBS];
  std::array<std::array<Pend, PEND>, MAX_RINGS> pend_{}; std::array<int, MAX_RINGS> nPend_{};
  uint32_t run_ = 0; int64_t stepSent_ = -1; int chordBar_ = -1, chordAge_ = 0;
  int lastChordN_ = 0; std::array<int, 6> lastChord_{};
};

}  // namespace euclid
