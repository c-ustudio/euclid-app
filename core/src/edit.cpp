// Editing the pattern as the web app's screens do it. Each function names the one it mirrors:
//   71-ui-play.js   setMode, freezeToGrid, the step tools (cShL, cShR, cRand, cClear), New pattern (ringRand)
//   60-patterns.js  randomise, randomCells, randomAll
//   71g-ui-gen.js   renewGen (a fresh start for a generator)
//   10-harmony.js   rerollChord, chordName;  73-ui-harm.js  the chord tap, New progression
//   74-ui-perf.js   the scene buttons, accReset;  30-sched.js  setBpm
// Draws come from the run's dice (grand) where the web app uses them, and from the caller's Rand where it uses
// Math.random, in the same order, so the same seeds edit the same way.
#include "euclid/core.h"
#include "euclid/limits.h"
#include <algorithm>
#include <cmath>

namespace euclid {
namespace {
const int VELS[3] = { 60, 100, 127 };
struct Range { int n0, n1; double k0, k1; };   // musical ranges per ring: steps, and hits as a share of them
const Range RANGES[8] = { {12, 16, 0.15, 0.35}, {8, 16, 0.1, 0.3}, {8, 16, 0.4, 0.8}, {5, 16, 0.25, 0.6},
                          {6, 16, 0.15, 0.45}, {5, 16, 0.1, 0.35}, {8, 16, 0.1, 0.3}, {12, 16, 0.05, 0.15} };
const char* const REPLY_FX[5] = { "echo", "oct", "mirror", "rev", "thin" };
const char* const NOTE_NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
int rndInt(const Rand& rnd, int a, int b){ return a + (int)std::floor(rnd() * (b - a + 1)); }   // rnd(a, b)
}  // namespace

void Engine::setBpm(double v){ bpm = limits::snapBpm(v); }

// ----- scenes -----
void Engine::recallScene(int idx, bool playing){
  if (usesParts){ goPart(idx, playing); return; }
  if (!hasScene(idx)) return;
  if (playing) pendingScene = pendingScene == idx ? -1 : idx;
  else applyScene(idx);
}

// ----- modes -----
void Engine::freezeToGrid(int i){
  if (i < 0 || i >= (int)rings.size()) return;
  Ring& t = rings[(size_t)i];
  std::array<Cell, STEPS_MAX> mine{}; std::array<int, STEPS_MAX> pins{};   // what you pinned over the generator stays as you left it
  if (t.mode != Mode::Grid) for (int j = 0; j < STEPS_MAX; j++){ pins[(size_t)j] = t.cells[(size_t)j].pin; mine[(size_t)j] = t.cells[(size_t)j]; }
  if (sqMode(t)){
    if (t.mode == Mode::Stoch) ensureSq(t);
    for (size_t j = 0; j < t.sq.size() && j < (size_t)STEPS_MAX; j++){   // a fresh step with the loop's note: everything else goes
      Cell c; c.on = t.sq[j].on; c.vel = t.sq[j].vel; c.deg = clampi(t.sq[j].deg, 0, DEG_MAX); t.cells[j] = c;
    }
  } else {
    // t.pat as the web app keeps it: Euclid's hits, a grid's steps that play now (Flow), a reply's none
    refreshPat(t);
    for (int j = 0; j < t.n; j++){
      Cell& c = t.cells[(size_t)j];
      c.on = t.mode == Mode::Euclid ? (j < (int)t.pat.size() && t.pat[(size_t)j]) : t.mode == Mode::Grid ? c.on && flowOk(c) : false;
    }
  }
  for (int j = 0; j < STEPS_MAX; j++){
    Cell& c = t.cells[(size_t)j];
    if (pins[(size_t)j] > 0){ c = mine[(size_t)j]; c.on = true; }
    else if (pins[(size_t)j] < 0) c.on = false;
    c.pin = 0;
  }
  t.mode = Mode::Grid; refreshPat(t);
  touch_();
}
void Engine::setMode(int i, Mode m){
  if (i < 0 || i >= (int)rings.size()) return;
  Ring& t = rings[(size_t)i];
  if (t.mode == m) return;
  if (m == Mode::Grid){ if (sqMode(t)) rpHist_.clear(); freezeToGrid(i); return; }   // a drawn loop replaces the steps (snapshot)
  if (t.mode == Mode::Grid) for (auto& c : t.cells) c.pin = 0;   // a new generator starts with nothing pinned
  t.mode = m;
  if (m == Mode::Reply && t.rp.src == i) t.rp.src = i ? 0 : 1;
  refreshPat(t);
  touch_();
}

// ----- Keep that -----
bool Engine::keepThat(int i, double heardBy){
  if (i < 0 || i >= (int)rings.size() || i >= MAX_RINGS) return false;
  Ring& t = rings[(size_t)i];
  if (t.mode == Mode::Reply) return false;
  const int n = std::min(t.n, STEPS_MAX);
  std::array<Heard, STEPS_MAX> H;   // each step as heard by now: scheduled but not heard yet, its time round before
  for (int s = 0; s < n; s++){
    const Heard& a = heard_[(size_t)i][(size_t)s];
    H[(size_t)s] = a.k >= 0 && a.at > heardBy ? heardPrev_[(size_t)i][(size_t)s] : a;
  }
  int64_t last = -1; for (int s = 0; s < n; s++) if (H[(size_t)s].id == t.id) last = std::max(last, H[(size_t)s].k);
  if (last < 0) return false;
  std::array<bool, STEPS_MAX> own{};   // a step of its own (a Grid ring's, or one you pinned): its settings stay
  for (int s = 0; s < n; s++) own[(size_t)s] = t.mode == Mode::Grid || t.cells[(size_t)s].pin > 0;
  freezeToGrid(i);   // the generator's loop as steps (what you pinned kept), then what was heard over it
  for (int s = 0; s < n; s++){
    const Heard& h = H[(size_t)s];
    if (h.id != t.id || h.k <= last - t.n) continue;   // not heard its last time round: as the ring has it
    Cell& c = t.cells[(size_t)s];
    if (!h.on){ if (!c.fl) c.on = false; continue; }   // (a step only Flow keeps quiet stays as it is)
    if (t.own[LANE_VEL].n > 0) c.vel = h.vel;   // (a lane of its own had it louder or softer)
    if (!own[(size_t)s] || !c.on){ const Cell keep = c; c = Cell(); c.lock = keep.lock; c.pl = keep.pl; c.ma = keep.ma; c.mb = keep.mb; c.vel = h.vel; }   // the generator's hit, or one where there was none (Improvise, Fill)
    c.on = true; c.vel = clampi((int)jsRound(c.vel * h.vm), 1, 127); c.deg = clampi(h.deg, 0, DEG_MAX);
    if (t.own[LANE_REP].n > 0) c.rat = h.rat;
    if (h.gt > 0) c.gt = h.gt;
    c.prob = 1; c.cd.clear(); c.acc = 0; c.nd = h.nd;
  }
  t.own = {}; t.line = NoteLine();   // (they're in the steps now)
  t.im = 0; refreshPat(t);
  touch_();
  return true;
}
int Engine::keepThatAll(double heardBy){
  int k = 0;
  for (int i = 0; i < (int)rings.size(); i++) if (!hushed(rings[(size_t)i]) && keepThat(i, heardBy)) k++;
  if (k) rpHist_.clear();
  return k;
}

// ----- yours over the generator -----
bool Engine::genHit(const Ring& t, int j) const {
  if (j < 0 || j >= t.n || j >= STEPS_MAX) return false;
  switch (t.mode){
    case Mode::Euclid: return j < (int)t.pat.size() && t.pat[(size_t)j];
    case Mode::Grid: return t.cells[(size_t)j].on;
    case Mode::Reply: return false;
    default: return j < (int)t.sq.size() && t.sq[(size_t)j].on;
  }
}
bool Engine::stepHit(const Ring& t, int j) const {
  if (j < 0 || j >= t.n || j >= STEPS_MAX) return false;
  if (t.mode != Mode::Grid && t.mode != Mode::Reply){ const int p = t.cells[(size_t)j].pin; if (p) return p > 0; }
  return genHit(t, j);
}
void Engine::pinStep(int i, int j){
  if (i < 0 || i >= (int)rings.size() || j < 0 || j >= STEPS_MAX) return;
  Ring& t = rings[(size_t)i];
  if (t.mode == Mode::Grid || t.mode == Mode::Reply || t.cells[(size_t)j].pin > 0) return;
  if (!stepHit(t, j)) return;   // a rest stays the generator's (its velocity or chance mean nothing yet)
  pinOn(i, j);
}
void Engine::pinOn(int i, int j){
  Ring& t = rings[(size_t)i];
  Cell c; c.on = true; c.pin = 1;   // as the generator plays it now
  if (sqMode(t) && j < (int)t.sq.size()){ c.vel = clampi(t.sq[(size_t)j].vel, 1, 127); c.deg = clampi(t.sq[(size_t)j].deg, 0, DEG_MAX); }
  t.cells[(size_t)j] = c;
  touch_();
}
void Engine::toggleStep(int i, int j){
  if (i < 0 || i >= (int)rings.size() || j < 0 || j >= STEPS_MAX) return;
  Ring& t = rings[(size_t)i];
  if (t.mode == Mode::Reply) return;
  if (t.mode == Mode::Grid){ t.cells[(size_t)j].on = !t.cells[(size_t)j].on; refreshPat(t); touch_(); return; }
  const bool want = !stepHit(t, j);
  if (want == genHit(t, j)) t.cells[(size_t)j].pin = 0;
  else if (want) pinOn(i, j);
  else t.cells[(size_t)j].pin = -1;
  touch_();
}
void Engine::rotateRing(int i, int d){
  if (i < 0 || i >= (int)rings.size() || d == 0) return;
  Ring& t = rings[(size_t)i];
  if (t.mode == Mode::Grid){ for (int k = 0; k < std::abs(d); k++) shiftSteps(i, d > 0 ? 1 : -1); return; }
  if (t.mode != Mode::Euclid) return;
  const int n = std::max(1, t.n);
  t.r = (((t.r - d) % n) + n) % n;
  const std::array<Cell, STEPS_MAX> old = t.cells;   // the pinned steps turn with it
  for (int j = 0; j < n; j++) t.cells[(size_t)j] = old[(size_t)((((j - d) % n) + n) % n)];
  refreshPat(t);
  touch_();
}

// ----- steps -----
void Engine::shiftSteps(int i, int d){
  if (i < 0 || i >= (int)rings.size()) return;
  Ring& t = rings[(size_t)i];
  if (t.mode != Mode::Grid) freezeToGrid(i);
  const int n = t.n;
  const std::array<Cell, STEPS_MAX> old = t.cells;
  for (int j = 0; j < n; j++) t.cells[(size_t)j] = old[(size_t)((((j - d) % n) + n) % n)];
  // the web app keeps a step's accumulator with the step itself: it moves with it
  std::vector<std::pair<std::tuple<int, int, int>, int>> moved;
  for (auto it = run_.acc.begin(); it != run_.acc.end();){
    const int id = std::get<0>(it->first), gen = std::get<1>(it->first), s = std::get<2>(it->first);
    if (id == t.id && gen == t.cellGen && s < n){ moved.push_back({ std::make_tuple(id, gen, (((s + d) % n) + n) % n), it->second }); it = run_.acc.erase(it); }
    else ++it;
  }
  for (const auto& m : moved) run_.acc[m.first] = m.second;
  refreshPat(t);
  touch_();
}
// randomCells: a fresh scatter of steps over all 64 (the first ring keeps the one), louder on the beats
void Engine::randomCells(int i, const Rand& rnd){
  Ring& t = rings[(size_t)i];
  const double dens = 0.2 + rnd() * 0.3;
  for (int j = 0; j < STEPS_MAX; j++){
    Cell& c = t.cells[(size_t)j]; c.pin = 0;
    c.on = (i == 0 && j == 0) || rnd() < dens;
    c.vel = j % 4 == 0 ? 127 : VELS[rndInt(rnd, 0, 1)];
    c.prob = c.on && rnd() < 0.15 ? 0.5 : 1;
    c.rat = c.on && rnd() < 0.1 ? 2 : 1;
    c.fl = 0; c.acc = 0; c.rw = 1; c.rv = 0; c.ra = 0;
  }
  refreshPat(t);
}
void Engine::randomSteps(int i, const Rand& rnd){
  if (i < 0 || i >= (int)rings.size()) return;
  rpHist_.clear();
  rings[(size_t)i].mode = Mode::Grid;
  randomCells(i, rnd);
  touch_();
}
void Engine::clearSteps(int i){
  if (i < 0 || i >= (int)rings.size()) return;
  rpHist_.clear();
  Ring& t = rings[(size_t)i];
  t.mode = Mode::Grid; t.cells = {}; t.cellGen++;   // new steps: their accumulators start over
  refreshPat(t);
  touch_();
}

// ----- New pattern and Random -----
void Engine::renewGen(Ring& t, const Rand& rnd){
  if (t.mode == Mode::Turing) turingDraw(t);
  else if (t.mode == Mode::Life){ lifeSeed(t); t.ca.row.clear(); }
  else if (t.mode == Mode::Map){ const double x = jsRound(rnd() * 20) / 20; t.mp.x = x; t.mp.y = jsRound(rnd() * 20) / 20; }
  else if (t.mode == Mode::Chaos){ t.lg.x0 = 0.05 + rnd() * 0.9; t.lg.x = -1; }
  else if (t.mode == Mode::Reply) t.rp.fx = REPLY_FX[(int)std::floor(rnd() * 5)];
  refreshPat(t);
}
void Engine::randomise(int i, bool force, const Rand& rnd){
  Ring& t = rings[(size_t)i]; const Range& rg = RANGES[i % 8];
  if (t.mode == Mode::Grid && !force) return;   // Random-all leaves hand-made grids alone
  if (t.mode == Mode::Stoch){ for (int j = 0; j < STEPS_MAX; j++) stochDraw(t, j); refreshPat(t); return; }
  if (t.mode != Mode::Euclid){ renewGen(t, rnd); return; }
  t.n = rndInt(rnd, rg.n0, rg.n1);
  t.k = std::max(1, (int)jsRound(t.n * (rg.k0 + rnd() * (rg.k1 - rg.k0))));
  t.r = i == 0 ? 0 : rndInt(rnd, 0, t.n - 1);   // the kick stays on the one
  refreshPat(t);
}
void Engine::randomRing(int i, const Rand& rnd){
  if (i < 0 || i >= (int)rings.size()) return;
  rpHist_.clear();
  Ring& t = rings[(size_t)i];
  if (t.mode == Mode::Grid) randomCells(i, rnd);
  else if (t.mode == Mode::Stoch){ for (int j = 0; j < STEPS_MAX; j++) stochDraw(t, j); refreshPat(t); }
  else if (t.mode != Mode::Euclid) renewGen(t, rnd);
  else randomise(i, true, rnd);
  touch_();
}
void Engine::randomAll(const Rand& rnd){
  rpHist_.clear();
  for (int i = 0; i < (int)rings.size(); i++) randomise(i, false, rnd);
  touch_();
}

// ----- harmony -----
// the web app's chordName(ch): its quality from its own intervals, and the held bass when it isn't the root
std::string Engine::chordNameOf(const Chord& ch) const {
  const std::vector<int> iv = chordIntervals(ch);
  const int r = iv[0], third = iv[1] - r, fifth = iv[2] - r; const bool hasSev = ch.sev && iv.size() > 3; const int sev = hasSev ? iv[3] - r : -100;
  std::string q;
  if (ch.sus) q = std::string(sev == 10 ? "7" : sev == 11 ? "maj7" : "") + "sus4";
  else if (third == 4 && fifth == 8) q = std::string("+") + (sev == 11 ? "maj7" : sev == 10 ? "7" : "");
  else if (third == 3 && fifth == 6) q = sev == 9 ? "dim7" : sev == 10 ? "m7b5" : "dim";
  else if (third == 3) q = std::string("m") + (sev == 10 ? "7" : sev == 11 ? "(maj7)" : "");
  else q = sev == 11 ? "maj7" : sev == 10 ? "7" : "";
  if (ch.nine) q += hasSev ? "(9)" : "add9";
  const std::string bass = ch.bs >= 0 && ch.bs % 12 != ((r % 12) + 12) % 12 ? std::string("/") + NOTE_NAMES[(harm.root + ch.bs) % 12] : "";
  return std::string(NOTE_NAMES[(((harm.root + r) % 12) + 12) % 12]) + q + bass;
}
std::string Engine::chordLabel(int c){ return chordNameOf(runChord(c)); }
bool Engine::rerollChord(int idx, const Rand& rnd, bool playing){
  const int L = harm.loop > 0 ? harm.loop : 0;
  if (!L || idx < 0 || idx >= L) return false;
  // the loop as it is now, kept (as new chords: the voicings start afresh with them, as the web app's copies)
  std::vector<Chord> now; now.reserve((size_t)L);
  for (int i = 0; i < L; i++){ Chord c = runChord(i); c.id = nextChordId_++; now.push_back(c); }
  const std::string before = chordNameOf(now[(size_t)idx]);
  const Chord prev = now[(size_t)((idx - 1 + L) % L)];
  for (int tries = 0; tries < 12; tries++){   // a new draw that isn't the same chord
    const Chord cand = harmGen(idx, &prev, toInt32(rnd() * 2147483647), true);
    if (chordNameOf(cand) != before){ now[(size_t)idx] = cand; break; }
  }
  harm.fixed = now;
  harmTouched(false, playing);
  touch_();
  return true;
}
void Engine::newProgression(const Rand& rnd){
  rpHist_.clear();
  harm.seed = toInt32(rnd() * 2147483647); harm.fixed.clear();
  harmTouched(true, false);
  touch_();
}

}  // namespace euclid
