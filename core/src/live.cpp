#include "euclid/live.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace euclid {

static uint8_t u7(int v){ return (uint8_t)std::min(127, std::max(0, v)); }
static void copyName(char (&dst)[16], const std::string& s){ const size_t n = std::min(s.size(), sizeof dst - 1); std::memcpy(dst, s.data(), n); dst[n] = 0; }

void LiveBus::push(const LiveEvent& e){
  for (auto& q : q_){
    if (!q.on.load(std::memory_order_acquire)) continue;
    const uint32_t w = q.w.load(std::memory_order_relaxed), r = q.r.load(std::memory_order_acquire);
    if (w - r >= (uint32_t)CAP){ q.dropped.fetch_add(1, std::memory_order_relaxed); continue; }
    q.buf[w % CAP] = e;
    q.w.store(w + 1, std::memory_order_release);
  }
}

bool LiveBus::pop(int sub, LiveEvent& e){
  if (sub < 0 || sub >= SUBS) return false;
  Q& q = q_[sub];
  const uint32_t r = q.r.load(std::memory_order_relaxed), w = q.w.load(std::memory_order_acquire);
  if (r == w) return false;
  e = q.buf[r % CAP];
  q.r.store(r + 1, std::memory_order_release);
  return true;
}

int LiveBus::subscribe(){
  for (int i = 0; i < SUBS; i++){
    bool off = false;
    if (q_[i].on.compare_exchange_strong(off, true, std::memory_order_acq_rel)){
      q_[i].r.store(q_[i].w.load(std::memory_order_acquire), std::memory_order_release);   // from now on
      q_[i].dropped.store(0, std::memory_order_relaxed);
      return i;
    }
  }
  return -1;
}

void LiveBus::newRun(Engine& E){
  run_ = E.runs(); stepSent_ = -1; chordBar_ = -1; lastChordN_ = 0;
  nPend_.fill(0);
  for (auto& r : st_.rings){ r.lastAt = -1; r.lastNote = -1; r.lastVel = 0; r.lastStep = r.lastLine = -1; r.lastDur = 0; }
}

void LiveBus::hit(const NoteEvent& e){
  if (e.ring < 0 || e.ring >= MAX_RINGS) return;
  LiveEvent ev; ev.at = e.at; ev.dur = (float)e.dur; ev.step = e.step; ev.gs = e.gs; ev.type = LiveType::Hit;
  ev.ring = (uint8_t)e.ring; ev.note = u7(e.note); ev.vel = u7(e.vel);
  push(ev);
  auto& P = pend_[(size_t)e.ring]; int& n = nPend_[(size_t)e.ring];
  if (n == PEND){   // full (nothing heard for a long while): the earliest goes
    int j = 0; for (int i = 1; i < n; i++) if (P[(size_t)i].at < P[(size_t)j].at) j = i;
    P[(size_t)j] = P[(size_t)--n];
  }
  P[(size_t)n++] = Pend{ e.at, (float)e.dur, e.note, e.vel, e.step, e.line };
}

void LiveBus::scheduled(Engine& E, const std::vector<NoteEvent>& notes, size_t from){
  if (E.runs() != run_) newRun(E);
  const int64_t hi = E.stepCount();
  for (int64_t s = std::max<int64_t>(stepSent_ + 1, hi - Engine::STEP_HIST); s < hi; s++){
    double at; if (!E.stepTime(s, at)) continue;
    LiveEvent e; e.at = at; e.type = LiveType::Step; e.step = (int32_t)s; e.gs = (int32_t)s; push(e);
    if (s % 16 == 0){   // a bar: the chord, when it changes
      int nb[6]; const int n = E.chordNotes((int)(s / 16), nb, 6);
      if (n > 0 && (n != lastChordN_ || !std::equal(nb, nb + n, lastChord_.begin()))){
        LiveEvent c; c.at = at; c.type = LiveType::Chord; c.step = (int32_t)(s / 16); c.gs = (int32_t)s;
        c.note = (uint8_t)(((nb[0] % 12) + 12) % 12); c.vel = (uint8_t)n; push(c);
      }
      lastChordN_ = n; std::copy(nb, nb + n, lastChord_.begin());
    }
  }
  if (hi - 1 > stepSent_) stepSent_ = hi - 1;
  for (size_t i = from; i < notes.size(); i++) hit(notes[i]);
}

LiveState& LiveBus::begin(Engine& E, double heard, double wall, bool playing){
  if (E.runs() != run_) newRun(E);
  LiveState& s = st_;
  s.time = heard; s.wall = wall; s.playing = playing ? 1 : 0; s.run = run_; s.bpm = E.bpm;
  const double g = playing ? E.stepAt(heard) : -1;
  double sd = E.stepDur();
  if (g >= 0){ double a, b; const int64_t k = (int64_t)std::floor(g); if (E.stepTime(k, a) && E.stepTime(k + 1, b) && b > a) sd = b - a; }
  s.step = g; s.stepDur = sd; s.bar = g >= 0 ? (int)std::floor(g / 16) : 0;
  s.arc = (float)E.arcNow();
  auto glob = [&](const char* k, double d){ auto it = E.globals.find(k); return it == E.globals.end() ? d : it->second; };
  s.macro[0] = (float)glob("m1", 0); s.macro[1] = (float)glob("m2", 0); s.macro[2] = (float)glob("m3", 0); s.macro[3] = (float)glob("m4", 0);
  s.macroMo = s.macroRec = 0; for (int k = 0; k < 4; k++){ s.macroNow[k] = playing ? (float)E.macroNow(k, heard) : s.macro[k]; if (E.motionOf(-1, k)) s.macroMo |= (uint8_t)(1u << k); if (E.motionHeld(-1, k)) s.macroRec |= (uint8_t)(1u << k); }
  s.x = (float)glob("xy.x", 0.5); s.y = (float)glob("xy.y", 0.5);

  const int nr = std::min((int)E.rings.size(), MAX_RINGS);
  s.nRings = nr;
  for (int i = 0; i < MAX_RINGS; i++){
    LiveRing& r = s.rings[i];
    if (i >= nr){ nPend_[(size_t)i] = 0; r = LiveRing(); continue; }
    const Ring& t = E.rings[(size_t)i];
    r.n = t.n; r.mode = (int32_t)t.mode; r.dir = (int32_t)t.dir;
    uint64_t pat = 0, mine = 0, quiet = 0; int hits = 0;
    for (int j = 0; j < t.n && j < 64; j++){
      const uint64_t b = (uint64_t)1 << j;
      if (E.stepHit(t, j)){ pat |= b; hits++; }
      if (t.mode == Mode::Grid){ if (t.cells[(size_t)j].on) mine |= b; }
      else if (t.mode != Mode::Reply){ const int p = t.cells[(size_t)j].pin; if (p > 0) mine |= b; else if (p < 0) quiet |= b; }
    }
    r.pat = pat; r.mine = mine; r.quiet = quiet; r.hits = hits;
    r.flags = (t.mute ? (uint32_t)LIVE_MUTE : 0u) | (t.solo ? (uint32_t)LIVE_SOLO : 0u) | (E.hushed(t) ? (uint32_t)LIVE_HUSHED : 0u) | (t.roll ? (uint32_t)LIVE_ROLL : 0u);
    r.mo = r.moRec = 0; for (int l = 0; l < MOTION_LANES; l++){ if (E.motionOf(i, l)) r.mo |= (uint8_t)(1u << l); if (E.motionHeld(i, l)) r.moRec |= (uint8_t)(1u << l); }
    const double spd = t.spd > 0 ? t.spd : 1;
    r.rdur = (float)(sd / spd);
    if (g >= 0 && t.n > 0){
      const double x = g * spd + 1e-9; const int64_t k = (int64_t)std::floor(x);
      r.frac = (float)std::min(std::max(x - (double)k, 0.0), 0.999999); r.turn = k;
      if (t.mode == Mode::Reply){ r.pos = (int32_t)(k % t.n); r.next = (int32_t)((k + 1) % t.n); }
      else { r.pos = E.ringPos(t, k); r.next = E.ringPos(t, k + 1); }
    } else { r.pos = r.next = r.turn = -1; r.frac = 0; }
    // the hits heard by now: the latest is the ring's last
    auto& P = pend_[(size_t)i]; int& n = nPend_[(size_t)i];
    for (int j = 0; j < n; ){
      const Pend& p = P[(size_t)j];
      if (p.at <= heard){
        if (p.at >= r.lastAt){ r.lastAt = p.at; r.lastNote = p.note; r.lastVel = p.vel; r.lastStep = p.step; r.lastLine = p.line; r.lastDur = p.dur; }
        P[(size_t)j] = P[(size_t)--n];
      } else j++;
    }
  }

  if (s.bar != chordBar_ || ++chordAge_ >= 16){   // the chord heard, and the next one (as the app's readout)
    chordBar_ = s.bar; chordAge_ = 0;
    copyName(s.chord, E.chordName(s.bar)); s.nextChord[0] = 0;
    if (s.chord[0]) for (int b = s.bar + 1; b < s.bar + 17; b++){ const std::string c = E.chordName(b); if (c != s.chord){ copyName(s.nextChord, c); break; } }
    s.chordN = E.chordNotes(s.bar, s.chordNotes, 6);
  }
  s.part = E.part(); s.pendingPart = E.pendingPart; s.pieceRow = E.pieceRow(); s.pieceBar = E.pieceBar(); s.pieceTime = E.pieceTime(); s.pieceComes = E.pieceComes(); s.wantsBar = 0;
  for (int r = 0; r < MAX_RINGS; r++){ s.on[r] = (int8_t)E.ringPart(r); s.wants[r] = (int8_t)E.waitsFor(r); if (E.waitsForBar(r)) s.wantsBar |= 1u << r; }
  s.songRow = E.songRow(); s.songBar = E.songBar(); s.scene = E.activeScene; s.pendingScene = E.pendingScene; s.pendingSlot = E.pendingSlot;
  s.dejaVu = (float)E.dejaVu; s.dejaLen = E.dejaLen; s.dejaBar = E.dejaBar();
  return s;
}

void LiveBus::commit(){
  st_.frame++;
  uint32_t buf[W]; buf[W - 1] = 0;
  std::memcpy(buf, &st_, sizeof(LiveState));
  const uint32_t q = seq_.load(std::memory_order_relaxed);
  seq_.store(q + 1, std::memory_order_relaxed);          // odd: being written
  std::atomic_thread_fence(std::memory_order_release);
  for (size_t i = 0; i < W; i++) words_[i].store(buf[i], std::memory_order_relaxed);
  seq_.store(q + 2, std::memory_order_release);
}

bool LiveBus::read(LiveState& out) const {
  uint32_t buf[W];
  for (int tries = 0; tries < 256; tries++){
    const uint32_t a = seq_.load(std::memory_order_acquire);
    if (a == 0) return false;          // nothing written yet
    if (a & 1) continue;
    for (size_t i = 0; i < W; i++) buf[i] = words_[i].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (seq_.load(std::memory_order_relaxed) == a){ std::memcpy(&out, buf, sizeof(LiveState)); return true; }
  }
  return false;
}

}  // namespace euclid
