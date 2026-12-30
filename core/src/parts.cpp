// Parts, blocks and the piece (core.h has what they are): one pattern grown into a song, by hand or by itself. Nothing here reads or writes JSON: a
// part, or a block of one, goes in and out on the audio's own thread, on the beat.
#include "euclid/core.h"
#include <algorithm>
#include <cmath>

namespace euclid {

int Engine::parts() const { int n = 0; while (n < PARTS_MAX && parts_[(size_t)n]) n++; return n; }
void Engine::dropParts(){
  if (leads()) pieceStopped();
  scenes_.fill(nullptr); parts_.fill({}); partWas_.fill({}); piece = Piece(); part_ = 0; activeScene = pendingScene = -1; done_.clear(); doneAt_ = 0; self.fill({}); noWaits(); unmix(); touch_();
}

// ----- who plays what -----
int Engine::ringPart(int r) const { return r < 0 || r >= MAX_RINGS || from_[(size_t)r] < 0 ? part_ : from_[(size_t)r]; }
uint32_t Engine::ringsOn(int p) const { uint32_t m = 0; for (int r = 0; r < (int)rings.size(); r++) if (ringPart(r) == p) m |= 1u << r; return m; }
bool Engine::mixed() const { if (leads()) return false; for (int r = 0; r < (int)rings.size(); r++) if (from_[(size_t)r] >= 0 || (((liveM_ >> r) & 1u) && rings[(size_t)r].mute != keptMute(part_, r))) return true; return liveKey_ != 0; }
const std::shared_ptr<const Ring>& Engine::keptRing(int p, int r) const { static const std::shared_ptr<const Ring> none; return !hasPart(p) || ringPart(r) == p ? none : parts_[(size_t)p].r[(size_t)r]; }
const Ring& Engine::partRing(int p, int r) const { const auto& k = keptRing(p, r); return k ? *k : rings[(size_t)r]; }
std::vector<Ring> Engine::partRings(int p) const { std::vector<Ring> v; const uint32_t m = partMutes(p); for (int r = 0; r < (int)rings.size(); r++){ v.push_back(partRing(p, r)); v.back().mute = (m >> r) & 1u; } return v; }
bool Engine::ownMute(int r) const { return !leads() && from_[(size_t)r] < 0 && !((liveM_ >> r) & 1u); }   // its silence is the home part's, and learnt by it
bool Engine::keptMute(int p, int r) const { const auto& q = parts_[(size_t)p].r[(size_t)r]; return !q || q->mute; }
uint32_t Engine::partMutes(int p) const {
  uint32_t m = 0; if (!hasPart(p) && p != part_) return 0;
  for (int r = 0; r < (int)rings.size(); r++) if (!hasPart(p) || (p == part_ && ownMute(r)) ? rings[(size_t)r].mute : keptMute(p, r)) m |= 1u << r;
  return m;
}
uint32_t Engine::mutesAt(const Section& s) const {
  if (s.m >= 0) return (uint32_t)s.m;
  uint32_t m = partMutes(s.p); for (int r = 0; r < MAX_RINGS; r++) if (s.on[(size_t)r] != Section::OWN) m &= ~(1u << r);   // (a block of its own plays, whoever is silent in the part)
  return m;
}
static bool same(const Harmony& a, const Harmony& b){
  if (!(a.root == b.root && a.scale == b.scale && a.k == b.k && a.n == b.n && a.tension == b.tension && a.colour == b.colour && a.loop == b.loop && a.strum == b.strum && a.cap == b.cap && a.seed == b.seed && a.md == b.md && a.pd == b.pd)) return false;
  if (!(a.arc.on == b.arc.on && a.arc.len == b.arc.len && a.arc.sh == b.arc.sh && a.arc.ten == b.arc.ten && a.arc.col == b.arc.col && a.arc.den == b.arc.den) || a.fixed.size() != b.fixed.size() || !sameMotion(a.mo, b.mo)) return false;
  for (size_t i = 0; i < a.fixed.size(); i++){ const Chord &x = a.fixed[i], &y = b.fixed[i]; if (!(x.id == y.id && x.deg == y.deg && x.sev == y.sev && x.nine == y.nine && x.sus == y.sus && x.borrow == y.borrow && x.r == y.r && x.q == y.q && x.iv == y.iv && x.bs == y.bs)) return false; }
  return true;
}
// what a part has of a ring: what it plays. (Its sound, its channel, its modulation and what a hand holds stay as they are)
void Engine::copyPat(Ring& t, const Ring& f){
  t.mode = f.mode; t.n = f.n; t.k = f.k; t.r = f.r; t.spd = f.spd; t.dir = f.dir; t.role = f.role; t.style = f.style; t.scale = f.scale; t.root = f.root; t.oct = f.oct; t.ac = f.ac;
  t.cells = f.cells; t.cellGen++; t.own = f.own; t.line = f.line; t.so = f.so; t.sq = f.sq; t.im = f.im; t.mp = f.mp; t.rp = f.rp; t.mo = f.mo;
  t.tu.lk = f.tu.lk; t.tu.d = f.tu.d; t.tu.o = f.tu.o; t.tu.b = f.tu.b;
  t.ca.ru = f.ca.ru; t.ca.d = f.ca.d; t.ca.rs = f.ca.rs; t.ca.sd = f.ca.sd; t.ca.row.clear();
  t.lg.c = f.lg.c; t.lg.d = f.lg.d; t.lg.o = f.lg.o; t.lg.x0 = f.lg.x0; t.lg.x = -1; t.lg.carry = 0;
}
void Engine::takePat(Ring& t, const Ring& f){ copyPat(t, f); refreshPat(t); }
static bool same(const Cell& a, const Cell& b){
  return a.on == b.on && a.vel == b.vel && a.prob == b.prob && a.rat == b.rat && a.deg == b.deg && a.lock == b.lock && a.chd == b.chd && a.xs == b.xs && a.fl == b.fl && a.acc == b.acc && a.rw == b.rw && a.rv == b.rv && a.ra == b.ra
    && a.cd == b.cd && a.gt == b.gt && a.ma == b.ma && a.mb == b.mb && a.pl == b.pl && a.pin == b.pin && a.nd == b.nd;
}
bool Engine::samePat(const Ring& a, const Ring& b){
  if (!(a.mode == b.mode && a.n == b.n && a.k == b.k && a.r == b.r && a.spd == b.spd && a.dir == b.dir && a.role == b.role && a.style == b.style && a.scale == b.scale && a.root == b.root && a.oct == b.oct && a.ac == b.ac && a.im == b.im)) return false;
  if (!(a.so.d == b.so.d && a.so.c == b.so.c && a.so.o == b.so.o && a.so.w == b.so.w && a.so.f == b.so.f && a.mp.v == b.mp.v && a.mp.x == b.mp.x && a.mp.y == b.mp.y && a.mp.d == b.mp.d && a.mp.cx == b.mp.cx && a.mp.f == b.mp.f)) return false;
  if (!(a.rp.src == b.rp.src && a.rp.lag == b.rp.lag && a.rp.fx == b.rp.fx && a.rp.tr == b.rp.tr && a.tu.lk == b.tu.lk && a.tu.d == b.tu.d && a.tu.o == b.tu.o && a.tu.b == b.tu.b && a.ca.ru == b.ca.ru && a.ca.d == b.ca.d && a.ca.rs == b.ca.rs && a.ca.sd == b.ca.sd)) return false;
  if (!(a.lg.c == b.lg.c && a.lg.d == b.lg.d && a.lg.o == b.lg.o && a.lg.x0 == b.lg.x0 && a.line.n == b.line.n && a.line.waits == b.line.waits && std::equal(a.line.a.begin(), a.line.a.begin() + clampi(a.line.n, 0, LANE_MAX), b.line.a.begin()) && a.sq.size() == b.sq.size())) return false;
  for (size_t l = 0; l < a.own.size(); l++) if (a.own[l].n != b.own[l].n || !std::equal(a.own[l].a.begin(), a.own[l].a.begin() + clampi(a.own[l].n, 0, LANE_MAX), b.own[l].a.begin())) return false;   // (past its length nothing plays)
  for (size_t j = 0; j < a.sq.size(); j++) if (a.sq[j].on != b.sq[j].on || a.sq[j].deg != b.sq[j].deg || a.sq[j].vel != b.sq[j].vel) return false;
  if (!sameMotion(a.mo, b.mo)) return false;
  for (size_t j = 0; j < a.cells.size(); j++) if (!same(a.cells[j], b.cells[j])) return false;
  return true;
}
// ... also what's kept past the end of a lane or a line, for when it's longer again
static bool sameKept(const Ring& a, const Ring& b){
  for (size_t l = 0; l < a.own.size(); l++) if (a.own[l].a != b.own[l].a) return false;
  return a.line.a == b.line.a && a.line.gave == b.line.gave;
}
// a hand changed something: which rings, and whether it was the chords
bool Engine::touchedSince(const std::vector<Ring>& r, const Harmony& h){
  if (r.size() != rings.size()) return partTouched = true;
  if (!same(h, harm)) harmTouched_ = true;
  bool any = harmTouched_; for (size_t i = 0; i < r.size(); i++) if (!samePat(r[i], rings[i])){ ringsTouched_ |= 1u << i; any = true; }
  return any;
}

// ----- in and out of the parts -----
// what those rings play is their parts' now, each its own's. all: also what only Evolve changed (else that goes: the part has the ring as it was). Who's
// silent goes with it where the silence is the part's own
void Engine::keepRings(uint32_t which, bool all, bool mutes){
  for (int r = 0; r < (int)rings.size() && r < MAX_RINGS; r++){
    if (!((which >> r) & 1u)) continue;
    const int p = ringPart(r); if (!hasPart(p)) continue;
    auto& at = parts_[(size_t)p].r[(size_t)r]; const Ring& t = r == tryRing_ && tryWas_ ? *tryWas_ : rings[(size_t)r]; const bool silent = rings[(size_t)r].mute;   // (without what's only being tried on it)
    const bool pat = !at || all || !evolving || partTouched || ((ringsTouched_ >> r) & 1u), mute = mutes && ownMute(r) ? silent : !at || at->mute;
    if (at && mute == at->mute && (!pat || (samePat(*at, t) && sameKept(*at, t)))) continue;
    auto x = std::make_shared<Ring>(pat ? t : *at); x->mute = mute; at = x;
  }
  ringsTouched_ &= ~which;
}
void Engine::keepHarm(bool all){ auto& h = parts_[(size_t)part_].h; if (!h || ((all || !evolving || partTouched || harmTouched_) && !same(*h, harm))) h = std::make_shared<Harmony>(harm); harmTouched_ = false; }
void Engine::keepPart(bool mutes){ keepHarm(true); keepRings(~0u, true, mutes); activeScene = part_ < 2 ? part_ : -1; partTouched = false; }   // all of it, as it is
void Engine::leavePart(){
  if (!hasPart(part_)){ keepPart(!leads()); return; }
  keepHarm(false); keepRings(~0u, false, !leads()); partTouched = false;
}
// that ring on that part's block: it's where it would be if it had played there all along; a line of notes begins at its first
void Engine::takeRing(int r, int p){
  Ring& t = rings[(size_t)r]; const auto q = parts_[(size_t)p].r[(size_t)r]; if (!q) return;
  takePat(t, *q); if (r == tryRing_) tryRing_ = -1; partWas_[(size_t)p].r[(size_t)r] = q; from_[(size_t)r] = (int8_t)(p == part_ ? -1 : p); ringsTouched_ &= ~(1u << r); run_.line.erase(t.id);
  for (auto& h : rpHist_) h.gone |= 1u << r;                                            // (Random's Back is for the block it was on)
  for (auto& D : dvState_) for (auto& x : D.rings) if (x.id == t.id) x.id = -1;         // (and a Deja vu loop's own memory of it too)
}
// but: these rings stay as they are, on their blocks
void Engine::enterPart(int i, uint32_t but){
  if (!hasPart(i)) return;
  const auto q = parts_[(size_t)i]; rpHist_.clear();
  if (but == 0) dvSnapOk_ = false;                                                      // (Deja vu, locked: the loop starts again from this part's own rings, not with what it kept of the one before)
  for (size_t r = 0; r < rings.size(); r++){
    if ((but >> r) & 1u) continue;
    if (!q.r[r]){ rings[r].mute = true; continue; }
    if (from_[r] != i){ takePat(rings[r], *q.r[r]); if ((int)r == tryRing_) tryRing_ = -1; run_.line.erase(rings[r].id); }     // (one that's there already goes on)
    rings[r].mute = q.r[r]->mute;
  }
  if (!same(harm, *q.h)){ harm = *q.h; run_.memo.clear(); }
  part_ = i; partTouched = harmTouched_ = false; ringsTouched_ = 0; activeScene = i < 2 ? i : -1; pendingScene = -1; partWas_[(size_t)i] = q;
  for (size_t r = 0; r < from_.size(); r++) if (!((but >> r) & 1u)) from_[r] = -1;
  liveM_ &= but;
}
// every ring on the home part again, and silent where it says so. One that's there already goes on as it is
void Engine::goHome(){
  for (int r = 0; r < (int)rings.size(); r++) if (from_[(size_t)r] >= 0) takeRing(r, part_);
  liveM_ = 0; ownMutes();
}
void Engine::ownMutes(){ if (!hasPart(part_)) return; for (size_t r = 0; r < rings.size(); r++) rings[r].mute = keptMute(part_, (int)r); }
void Engine::unmix(){ from_.fill(-1); liveM_ = 0; liveKey_ = 0; ringsTouched_ = 0; harmTouched_ = false; }
void Engine::noWaits(){ pendingPart = -1; want_.fill(NOTHING); wantBar_ = 0; }

// ----- the parts, by hand -----
int Engine::newPart(int bars){
  if (parts() >= PARTS_MAX) return -1;
  touch_(); leavePart(); if (piece.rows.empty()) for (int i = 0; i < parts(); i++) piece.rows.push_back(Section{ i, bars });
  if (leads()) songKey_ = liveKey_ = 0;
  piece.on = false; pieceRow_ = pieceNext_ = -1; noWaits();
  const int n = parts(), key = liveKey_; part_ = n; from_.fill(-1); liveM_ = 0; keepPart(true); partWas_[(size_t)n] = parts_[(size_t)n];   // (the mix, and who's silent in it, is the new part's own)
  if ((int)piece.rows.size() < SECTIONS_MAX) piece.rows.push_back(Section{ n, bars, key });
  return n;
}
int Engine::copyPart(int i, int bars){
  if (parts() == 0 || i == part_ || ringsOn(i)) leavePart();
  if (!hasPart(i) || parts() >= PARTS_MAX) return -1;
  touch_(); const int n = parts(); parts_[(size_t)n] = partWas_[(size_t)n] = parts_[(size_t)i];
  if ((int)piece.rows.size() < SECTIONS_MAX) piece.rows.push_back(Section{ n, bars });
  return n;
}
bool Engine::deletePart(int i){
  if (!hasPart(i) || parts() < 2) return false;
  touch_();
  if (part_ == i && piece.on){ pieceStopped(); piece.on = false; }
  if (part_ != i) for (int r = 0; r < (int)rings.size(); r++) if (from_[(size_t)r] == i){ takeRing(r, part_); if (!leads()) liveM_ |= 1u << r; }   // its block is gone: the ring is home again, silent if it was
  if (part_ == i) for (int r = 0; r < (int)rings.size(); r++) if (from_[(size_t)r] >= 0) keepRings(1u << r, false);
  for (size_t a = (size_t)i; a + 1 < (size_t)PARTS_MAX; a++){ parts_[a] = parts_[a + 1]; partWas_[a] = partWas_[a + 1]; }
  parts_.back() = partWas_.back() = {};
  const auto down = [i](auto& p, int gone){ if (p == i) p = (std::decay_t<decltype(p)>)gone; else if (p > i) p--; };
  std::vector<Section> r; std::vector<int> at(piece.rows.size(), -1); int row = pieceRow_; const bool gone = leads() && piece.rows[(size_t)row].p == i;
  for (int k = 0; k < (int)piece.rows.size(); k++){ Section w = piece.rows[(size_t)k]; if (w.p == i){ if (k < pieceRow_) row--; continue; } down(w.p, 0); for (auto& o : w.on) down(o, Section::OWN); at[(size_t)k] = (int)r.size(); r.push_back(w); }
  if (r.empty()) r.push_back(Section{ std::max(0, i - 1) });
  moved([&at](int k){ return k >= 0 && k < (int)at.size() ? at[(size_t)k] : -1; }, r);
  piece.rows = r; if (pieceRow_ >= 0) pieceRow_ = clampi(row, 0, (int)r.size() - 1);
  if (gone){ jumpPiece_ = true; pieceFrom_ = pieceRow_; } else if (pieceFrom_ >= (int)r.size()) pieceFrom_ = 0;
  noWaits();
  lostPart(i, true); letters_ = ++lettersMade_;
  for (auto& f : from_) if (f > i) f--;
  for (auto& f : pieceOn_) down(f, Section::OWN);
  if (part_ == i){   // home is the part before it. A ring on a block of another part stays there
    const int to = std::max(0, i - 1); uint32_t stay = 0; for (size_t k = 0; k < rings.size(); k++) if (from_[k] >= 0) stay |= 1u << k;
    enterPart(to, stay); liveM_ |= stay; for (auto& f : from_) if (f == to) f = -1;
    tidy();
  } else { if (part_ > i) part_--; if (leads()) sectionMutes(); else tidy(); }
  activeScene = part_ < 2 ? part_ : -1; if (leads()) decide();
  return true;
}
// that part (or, not closing up, that one and all after it) is gone from what was written down: a block of it that was played is silence now
void Engine::lostPart(int i, bool closeUp){
  const auto down = [i, closeUp](int p){ return p < i ? p : p == i || !closeUp ? -1 : p - 1; };
  for (auto& d : done_){ d.p = down(d.p); for (int k = 0; k < MAX_RINGS; k++) if (auto& o = d.on[(size_t)k]; o >= 0){ o = (int8_t)down(o); if (o < 0) d.m |= 1u << k; } }
  barPart_ = down(barPart_); for (int k = 0; k < MAX_RINGS; k++) if (auto& o = barOn_[(size_t)k]; o >= 0){ o = (int8_t)down(o); if (o < 0) barMutes_ |= 1u << k; }
}
bool Engine::partBack(int i){
  if (i < 0 || i >= PARTS_MAX || !partWas_[(size_t)i]) return false;
  touch_();
  auto was = partWas_[(size_t)i]; const uint32_t on = ringsOn(i); const bool here = i == part_;
  for (size_t r = 0; r < was.r.size(); r++) if (const auto& now = parts_[(size_t)i].r[r]; !was.r[r] && now){ was.r[r] = now; if (!now->mute){ auto x = std::make_shared<Ring>(*now); x->mute = true; was.r[r] = x; } }   // (a ring added since: it wasn't there, so it's silent)
  parts_[(size_t)i] = partWas_[(size_t)i] = was;
  for (int r = 0; r < (int)rings.size(); r++) if (((on >> r) & 1u) && was.r[(size_t)r]) takeRing(r, i);
  if (here){
    if (!same(harm, *was.h)){ harm = *was.h; run_.memo.clear(); } rpHist_.clear(); partTouched = harmTouched_ = false; pendingScene = -1;
    for (int r = 0; r < (int)rings.size(); r++) if (ownMute(r)) rings[(size_t)r].mute = keptMute(i, r);
  }
  if (leads()) sectionMutes();
  return true;
}
bool Engine::partChanged(int i) const {
  if (!hasPart(i) || !partWas_[(size_t)i]) return false;
  const auto& w = partWas_[(size_t)i]; const uint32_t m = partMutes(i);
  if (!same(i == part_ ? harm : *parts_[(size_t)i].h, *w.h)) return true;
  for (int k = 0; k < (int)rings.size(); k++) if (const bool mute = (m >> k) & 1u; !w.r[(size_t)k] ? !mute : mute != w.r[(size_t)k]->mute || !samePat(partRing(i, k), *w.r[(size_t)k])) return true;
  return false;
}
// the whole part, now: what plays goes to its parts first
void Engine::landPart(int i){
  const bool led = leads(); leavePart(); piece.on = false; pieceRow_ = pieceNext_ = -1; songKey_ = liveKey_ = 0;
  if (i == part_ && !led) goHome(); else enterPart(i);
}
void Engine::goPart(int i, bool playing){
  if (parts() == 0) keepPart(true);
  if (!hasPart(i)) return;
  const bool here = i == part_ && !leads() && !mixed();
  if (playing){ const bool again = pendingPart == i || here; noWaits(); if (!again) pendingPart = i; return; }
  touch_(); if (!here) landPart(i);
  piece.on = false; songKey_ = 0; pieceRow_ = -1;
}

// ----- LIVE: a block for a ring -----
void Engine::tidy(){   // a silence that's as the home part has it is the part's own again
  if (parts() == 0 || leads()) return;
  for (int r = 0; r < (int)rings.size(); r++) if (from_[(size_t)r] >= 0 || rings[(size_t)r].mute == keptMute(part_, r)) liveM_ &= ~(1u << r);
}
void Engine::ask(int r, int what, bool playing){
  if (r < 0 || r >= (int)rings.size() || r >= MAX_RINGS) return;
  if (parts() == 0) keepPart(true);
  if (what != SILENCE && what != NOTHING && !hasPart(what)) return;
  if (piece.on) takeOver();
  want_[(size_t)r] = (int8_t)what; wantBar_ &= ~(1u << r);
  if (!playing){ touch_(); landRings(1u << r); return; }
  if (pendingPart < 0 && (what == SILENCE ? rings[(size_t)r].mute : what == ringPart(r) && !rings[(size_t)r].mute)) want_[(size_t)r] = NOTHING;   // (it's there already)
}
void Engine::launch(int r, int what, bool playing){ ask(r, playing && r >= 0 && r < MAX_RINGS && want_[(size_t)r] == what ? NOTHING : what, playing); }
void Engine::landRings(uint32_t which){
  uint32_t go = 0; for (int r = 0; r < (int)rings.size(); r++) if (((which >> r) & 1u) && want_[(size_t)r] >= 0 && want_[(size_t)r] != ringPart(r)) go |= 1u << r;
  if (go) keepRings(go, false);
  for (int r = 0; r < (int)rings.size(); r++){
    const int to = want_[(size_t)r]; if (!((which >> r) & 1u) || to == NOTHING) continue;
    want_[(size_t)r] = NOTHING; wantBar_ &= ~(1u << r);
    if (to != SILENCE && !hasPart(to)) continue;
    // its silence, or that it plays, is LIVE's from here on: the part doesn't learn it (what a hand did to it before that, it has)
    if (ownMute(r) && rings[(size_t)r].mute != keptMute(part_, r)) keepRings(1u << r, false);
    if ((go >> r) & 1u) takeRing(r, to);
    rings[(size_t)r].mute = to == SILENCE; liveM_ |= 1u << r;
  }
  tidy();
}
// on each beat: what waits lands on the next beat, bar or four bars (from Play); what a ring chose by itself, on the bar
void Engine::landWaiting(){
  const int in = stepCount_ % 16, bar = stepCount_ / 16 - (int)(runFrom_ / 16); const bool now = launchOn == ON_BEAT || (in == 0 && (launchOn != ON_4_BARS || bar % 4 == 0));
  if (now && pendingPart >= 0){ const int i = pendingPart; pendingPart = -1; if (hasPart(i)) landPart(i); }
  uint32_t which = 0; for (int r = 0; r < (int)rings.size(); r++) if (want_[(size_t)r] != NOTHING && (now || (in == 0 && ((wantBar_ >> r) & 1u)))) which |= 1u << r;
  if (which) landRings(which);
}
// has that block something to play?
bool Engine::blockPlays(int p, int r) const {
  const Ring& t = partRing(p, r); if (t.mode == Mode::Reply) return true;
  for (int j = 0; j < t.n; j++) if (stepHit(t, j)) return true;
  return t.mode == Mode::Stoch ? t.so.d >= 0.005 : t.mode == Mode::Turing ? t.tu.d >= 0.005 : t.mode == Mode::Map ? t.mp.d >= 0.005 : t.mode == Mode::Life ? t.ca.d >= 0.005 : t.mode == Mode::Chaos && t.lg.d >= 0.005;   // (one that draws may only have nothing just now)
}
// one of the parts whose block of that ring has something to play, but not `but` (-1: any of them); none has: `but` itself, or with any: any other
int Engine::somewhere(int r, int but, double u, bool any) const {
  int at[PARTS_MAX], n = 0; const int all = parts();
  for (int p = 0; p < all; p++) if (p != but && blockPlays(p, r)) at[n++] = p;
  if (!n && any) for (int p = 0; p < all; p++) if (p != but) at[n++] = p;
  return n ? at[clampi((int)std::floor(u * n), 0, n - 1)] : but;
}
// dice of their own, seeded from the run: going somewhere takes nothing from the run's own dice, so nothing else in it draws differently for that. Each
// throw is for one thing on one bar, so none depends on how many came before it either
double Engine::die(int what, int bar, int k) const {
  uint32_t h = diceSeed_ ^ (uint32_t)(what + 1) * 0x9E3779B1u ^ (uint32_t)(bar + 1) * 0x85EBCA77u ^ (uint32_t)(k + 1) * 0xC2B2AE3Du;
  h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; Rng R; R.seed(h); return R.next();
}
// a beat before the bar: the rings that go by themselves choose where to, so it can be seen. A finger always wins
void Engine::wander(){
  if (piece.on || song.on || pendingPart >= 0) return;
  bool any = false; for (const auto& s : self) any = any || s.how != ByItself::HAND; if (!any) return;
  const int n = parts(), bar = stepCount_ / 16 - (int)(runFrom_ / 16) + 1; if (n < 2) return;
  for (int r = 0; r < (int)rings.size(); r++){
    const auto& s = self[(size_t)r]; if (s.how == ByItself::HAND || bar % std::max(1, s.every) || rings[(size_t)r].mute || want_[(size_t)r] != NOTHING) continue;
    if (s.chance < 100 && die(r, bar, 0) * 100 >= s.chance) continue;
    const int at = ringPart(r), to = s.how == ByItself::NEXT ? (at + 1) % n : somewhere(r, at, die(r, bar, 1), true);
    if (to != at){ want_[(size_t)r] = (int8_t)to; wantBar_ |= 1u << r; }
  }
}
void Engine::dice(uint32_t seed, bool playing){
  if (parts() < 2) return;
  Rng R; R.seed(seed ? seed : 0x9e3779b9u); if (piece.on) takeOver();
  if (playing) pendingPart = -1;
  for (int r = 0; r < (int)rings.size(); r++){ const double u = R.next(); if (!rings[(size_t)r].mute) ask(r, somewhere(r, ringPart(r), u, true), playing); }
}
void Engine::together(bool playing){
  touch_(); for (auto& s : self) s.how = ByItself::HAND; const bool part = pendingPart == part_; want_.fill(NOTHING); wantBar_ = 0; if (part || leads() || mixed()) goPart(part_, playing); else pendingPart = -1;
}
// the song lets go, and nothing changes in what's heard: who's silent, the blocks and the key stay, and are LIVE's
void Engine::takeOver(){
  if (!piece.on) return;
  if (leads()){
    leavePart(); liveKey_ = songKey_; pieceRow_ = -1; liveM_ = 0;
    for (int r = 0; r < (int)rings.size(); r++) if (rings[(size_t)r].mute != keptMute(part_, r)) liveM_ |= 1u << r;
    tidy();
  }
  piece.on = false; jumpPiece_ = pieceFill_ = false; pieceRow_ = pieceNext_ = -1; pieceTime_ = 0;
}
void Engine::setSelf(int r, const ByItself& s){ if (r < 0 || r >= MAX_RINGS || self[(size_t)r] == s) return; touch_(); self[(size_t)r] = s; if (s.how == ByItself::HAND && waitsForBar(r)){ want_[(size_t)r] = NOTHING; wantBar_ &= ~(1u << r); } }   // (by hand again: what it chose goes too)
void Engine::noRing(size_t r){ from_[r] = want_[r] = pieceOn_[r] = -1; const uint32_t k = ~(1u << r); liveM_ &= k; wantBar_ &= k; ringsTouched_ &= k; self[r] = {}; }

void Engine::sectionMutes(){ const uint32_t m = mutesAt(piece.rows[(size_t)pieceRow_]); for (size_t r = 0; r < rings.size(); r++) rings[r].mute = (m >> r) & 1u; }

// ----- the piece, by hand -----
void Engine::playPiece(bool on, bool playing, int from){
  if (!on){ if (piece.on){ pieceStopped(); piece.on = false; } return; }
  if (parts() == 0) keepPart(true);
  if (piece.rows.empty()) for (int k = 0; k < parts(); k++) piece.rows.push_back(Section{ k });
  pieceFrom_ = clampi(from, 0, (int)piece.rows.size() - 1); pieceEnded_ = false; noWaits();
  if (leads() && playing) jumpPiece_ = true; else { piece.on = true; pieceRow_ = -1; }
}
void Engine::pieceStopped(){
  if (leads()){ leavePart(); goHome(); liveKey_ = 0; }
  pieceRow_ = pieceNext_ = -1; pieceTime_ = 0; songKey_ = liveKey_; pieceFill_ = jumpPiece_ = false; noWaits();
}
static Section tidied(Section s){ for (auto& o : s.on) if (o == s.p) o = Section::OWN; return s; }   // (a block of the section's own part is no block of its own)
void Engine::setSection(int i, const Section& given){
  if (i < 0 || i >= (int)piece.rows.size()) return; const Section s = tidied(given);
  const Section was = piece.rows[(size_t)i]; piece.rows[(size_t)i] = s;
  if (!leads() || i != pieceRow_) return;
  pieceNext_ = -1; if (pieceTime_ >= s.times) pieceTime_ = std::max(0, s.times - 1);   // (its road was changed: it decides again)
  if (s.p == part_){
    sectionMutes(); songKey_ = s.k; for (size_t r = 0; r < rings.size(); r++) if (s.on[r] != was.on[r]) pieceRings_ |= 1u << r;   // its own blocks on the next bar
  }
  decide();
}
// the sections changed places: what points at one follows it (at(k): where the k-th is now, -1: nowhere)
void Engine::moved(const std::function<int(int)>& at, std::vector<Section>& rows){
  for (auto& w : rows) if (w.to >= 0){ w.to = at(w.to); if (w.to < 0 && w.then == Section::GO_TO) w.then = Section::NEXT; }
  if (pieceNext_ >= 0) pieceNext_ = at(pieceNext_);
}
int Engine::addSection(int at, const Section& s){
  if ((int)piece.rows.size() >= SECTIONS_MAX) return -1;
  at = clampi(at, 0, (int)piece.rows.size()); piece.rows.insert(piece.rows.begin() + at, tidied(s));
  moved([at](int k){ return k >= at ? k + 1 : k; }, piece.rows);
  if (pieceRow_ >= at) pieceRow_++;
  if (jumpPiece_ && pieceFrom_ >= at) pieceFrom_++;
  return at;
}
void Engine::moveSection(int from, int to){
  const int n = (int)piece.rows.size(); if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
  const Section s = piece.rows[(size_t)from]; piece.rows.erase(piece.rows.begin() + from); piece.rows.insert(piece.rows.begin() + to, s);
  const auto at = [from, to](int k){ return k == from ? to : from < k && to >= k ? k - 1 : from > k && to <= k && k >= 0 ? k + 1 : k; };
  moved(at, piece.rows); pieceRow_ = at(pieceRow_); if (jumpPiece_) pieceFrom_ = at(pieceFrom_);
}
bool Engine::deleteSection(int i){
  const int n = (int)piece.rows.size(); if (i < 0 || i >= n || n < 2) return false;
  piece.rows.erase(piece.rows.begin() + i);
  moved([i](int k){ return k == i ? -1 : k > i ? k - 1 : k; }, piece.rows);
  if (jumpPiece_ && pieceFrom_ > i) pieceFrom_--; else if (jumpPiece_ && pieceFrom_ == i) pieceFrom_ = std::min(i, n - 2);
  if (leads() && i == pieceRow_){ if (!jumpPiece_) pieceFrom_ = i < n - 1 ? i : 0; jumpPiece_ = true; pieceRow_ = std::min(i, n - 2); }   // it goes on to the next one, on the next bar
  else if (i < pieceRow_) pieceRow_--;
  if (leads()) decide();
  return true;
}

// ----- what was played -----
std::vector<Section> Engine::played(int* bars) const {
  std::vector<Section> o; const size_t n = done_.size();
  for (size_t i = 0; i < n; i++){
    const Done& d = done_[(doneAt_ + i) % n]; if (d.p < 0) continue;
    Section w{ d.p, 1, d.k, (int)d.m, d.f }; for (int r = 0; r < MAX_RINGS; r++) w.on[(size_t)r] = (d.m >> r) & 1u || d.on[(size_t)r] == d.p ? (int8_t)Section::OWN : d.on[(size_t)r];   // (a silent one's block says nothing)
    if (!o.empty()) if (Section& l = o.back(); l.p == w.p && l.m == w.m && l.k == w.k && l.on == w.on && !l.f && l.b < 64){ l.b++; l.f = d.f; continue; }
    o.push_back(w);
  }
  if ((int)o.size() > SECTIONS_MAX) o.erase(o.begin(), o.end() - SECTIONS_MAX);          // the newest ones
  if (bars){ *bars = 0; for (const auto& w : o) *bars += w.b; }
  for (auto& w : o){ Section as = w; as.m = -1; if ((uint32_t)w.m == mutesAt(as)) w.m = -1; }
  return o;
}
bool Engine::keepPlayed(bool playing){
  if (parts() == 0) keepPart(true);
  auto r = played(); if (r.empty()) return false;
  touch_(); piece.rows = std::move(r); pieceFrom_ = 0; pieceNext_ = -1; for (auto& s : self) s.how = ByItself::HAND;
  want_.fill(NOTHING); wantBar_ = 0;
  if (leads()){ pieceRow_ = std::min(pieceRow_, (int)piece.rows.size() - 1); if (playing) pendingPart = part_; else pieceStopped(); }
  if (!playing || !leads()) piece.on = false;
  return true;
}

// ----- a host's undo -----
Engine::PartsKept Engine::partsKept() const { return { parts_, partWas_, part_, leads(), piece.loop, piece.rows, from_, liveM_, liveKey_, self, partTouched ? ~0u : ringsTouched_, harmTouched_ || partTouched, letters_ }; }
void Engine::partsBack(const PartsKept& k){
  const bool on = leads(); const int row = pieceRow_;
  parts_ = k.parts; partWas_ = k.was; part_ = k.part; piece.rows = k.rows; piece.loop = k.loop; self = k.self; noWaits(); ringsTouched_ = k.touched; harmTouched_ = k.harm; partTouched = false;
  from_ = k.from; liveM_ = k.live; liveKey_ = k.key; pieceRow_ = pieceNext_ = -1;
  if (letters_ != k.letters){ letters_ = k.letters; done_.clear(); doneAt_ = 0; whoPlays(); } else lostPart(parts(), false);   // (a deleted part is back: the letters written down since are other parts')
  if (k.led && parts() > 0){ uint32_t away = 0; for (int r = 0; r < MAX_RINGS; r++) if (from_[(size_t)r] >= 0) away |= 1u << r; keepRings(away, false, false); goHome(); }   // (a section's own blocks and silences aren't the part's)
  if (parts() == 0 || !on){ if (parts() == 0) piece.on = false; songKey_ = liveKey_; activeScene = usesParts && part_ < 2 ? part_ : activeScene; return; }
  keepPart(true); liveKey_ = 0; pieceRow_ = clampi(row, 0, (int)piece.rows.size() - 1);
  const Section w = piece.rows[(size_t)pieceRow_]; for (size_t r = 0; r < MAX_RINGS; r++) if (w.on[r] != Section::ANY || pieceOn_[r] < 0 || !hasPart(pieceOn_[r])) pieceOn_[r] = (int8_t)(w.on[r] >= 0 ? w.on[r] : Section::OWN);
  toSection(w, true); decide();
}

// ----- on the bar -----
// the rings on that section's blocks (pieceOn_: each one's own, OWN: the section's part). led: the song led before this, so one that's on its block already goes on
void Engine::toSection(const Section& w, bool led){
  std::array<int, MAX_RINGS> was{}; for (int r = 0; r < MAX_RINGS; r++) was[(size_t)r] = ringPart(r);
  bool own = false; for (size_t r = 0; r < rings.size(); r++) own = own || pieceOn_[r] >= 0 || from_[r] >= 0;
  if (!(led && w.p == part_)){
    if (!own) enterPart(w.p);
    else if (const auto q = parts_[(size_t)w.p]; q){   // home is another part, and not every ring is on it, or was
      rpHist_.clear(); if (!same(harm, *q.h)){ harm = *q.h; run_.memo.clear(); }
      part_ = w.p; partTouched = harmTouched_ = false; activeScene = w.p < 2 ? w.p : -1; pendingScene = -1; partWas_[(size_t)w.p] = q;
    }
  }
  if (own) for (int r = 0; r < (int)rings.size(); r++){
    const int to = pieceOn_[(size_t)r] >= 0 && hasPart(pieceOn_[(size_t)r]) ? pieceOn_[(size_t)r] : w.p;
    if (led && was[(size_t)r] == to) from_[(size_t)r] = (int8_t)(to == part_ ? -1 : to); else takeRing(r, to);
  }
  liveM_ = 0; liveKey_ = 0; songKey_ = w.k; sectionMutes();
}
void Engine::enterSection(int row, int time){
  const Section w = piece.rows[(size_t)row]; const bool led = pieceRow_ >= 0; const int bar = stepCount_ / 16;
  pieceRow_ = row; pieceBar_ = 0; pieceTime_ = time; pieceNext_ = -1; pieceRings_ = 0;
  for (int r = 0; r < MAX_RINGS; r++){ const int o = w.on[(size_t)r]; pieceOn_[(size_t)r] = (int8_t)(o >= 0 ? o : o == Section::ANY && r < (int)rings.size() ? somewhere(r, -1, die(MAX_RINGS + r, bar, 0), false) : Section::OWN); }
  toSection(w, led); if (!time) blocksAgain_ = true;
  for (auto& t : rings) t.solo = false;
}
// one bar before a section ends, what comes after it is decided, so it can be seen
void Engine::decide(){
  if (!leads() || pieceRow_ >= (int)piece.rows.size() || pieceNext_ != -1) return;
  const Section& w = piece.rows[(size_t)pieceRow_]; const int n = (int)piece.rows.size(), bar = stepCount_ / 16;
  if (pieceBar_ < w.b - 1 || pieceTime_ < w.times - 1) return;
  pieceNext_ = GOES_ON; if (w.then == Section::NEXT || (w.chance < 100 && die(2 * MAX_RINGS, bar, 0) * 100 >= w.chance)) return;
  if (w.then == Section::STAY) pieceNext_ = pieceRow_;
  if (w.then == Section::RANDOM){ pieceNext_ = n < 2 ? pieceRow_ : clampi((int)std::floor(die(2 * MAX_RINGS, bar, 1) * (n - 1)), 0, n - 2); if (n > 1 && pieceNext_ >= pieceRow_) pieceNext_++; }
  if (w.then == Section::GO_TO && w.to >= 0 && w.to < n) pieceNext_ = w.to;
  if (w.then == Section::END) pieceNext_ = THE_END;
}
int Engine::pieceComes() const {
  if (!leads()) return -1; if (jumpPiece_) return pieceFrom_;
  if (pieceNext_ != GOES_ON) return pieceNext_;
  const int n = (int)piece.rows.size(); return pieceRow_ + 1 < n ? pieceRow_ + 1 : piece.loop ? 0 : (int)THE_END;
}
bool Engine::pieceDice() const { for (const auto& w : piece.rows){ if (w.then == Section::RANDOM || (w.road() && w.chance < 100)) return true; for (int o : w.on) if (o == Section::ANY) return true; } return false; }
int Engine::pieceLength() const {
  const int n = (int)piece.rows.size(); std::array<bool, SECTIONS_MAX> been{}; int bars = 0;
  for (int k = 0; k < n;){
    const Section& w = piece.rows[(size_t)k]; if (been[(size_t)k]) return -1; been[(size_t)k] = true; bars += w.b * w.times;
    if (w.road() && (w.chance < 100 || w.then == Section::STAY || w.then == Section::RANDOM)) return -1;
    if (w.then == Section::END) return bars;
    k = w.then == Section::GO_TO && w.to >= 0 ? w.to : k + 1;
  }
  return bars;
}
// each bar: the piece goes on
void Engine::pieceTick(){
  if (!piece.on || piece.rows.empty() || song.on) return;
  const int n = (int)piece.rows.size(); int to = clampi(pieceFrom_, 0, n - 1), time = 0;
  if (pieceRow_ >= 0 && pieceRow_ < n && !jumpPiece_){
    const Section& w = piece.rows[(size_t)pieceRow_];
    if (++pieceBar_ < w.b){
      if (pieceRings_){   // a block of its own given to it while it plays
        const int bar = stepCount_ / 16;
        for (int r = 0; r < (int)rings.size(); r++) if ((pieceRings_ >> r) & 1u){
          const int o = w.on[(size_t)r], at = o >= 0 ? o : o == Section::ANY ? somewhere(r, -1, die(MAX_RINGS + r, bar, 0), false) : (int)Section::OWN; pieceOn_[(size_t)r] = (int8_t)at;
          if (const int p = at >= 0 && hasPart(at) ? at : part_; p != ringPart(r)){ keepRings(1u << r, false, false); takeRing(r, p); }
        }
        pieceRings_ = 0;
      }
      decide(); return;
    }
    if (pieceTime_ + 1 < w.times){ to = pieceRow_; time = pieceTime_ + 1; }
    else {
      decide(); to = pieceComes();
      if (to < 0 || to >= n){ pieceBar_ = w.b - 1; pieceEnded_ = true; return; }   // the end: the last one goes on (a host can stop)
    }
  }
  jumpPiece_ = false; leavePart(); enterSection(to, time); decide();
}
// half way through a bar: who plays what, for what was played (a block or a mute that comes after this counts for the next bar)
void Engine::halfBar(){
  barMutes_ = 0; for (size_t r = 0; r < rings.size(); r++) if (hushed(rings[r])) barMutes_ |= 1u << r;
  whoPlays();
}
void Engine::whoPlays(){ barPart_ = part_; barKey_ = songKey_; for (int r = 0; r < MAX_RINGS; r++) barOn_[(size_t)r] = (int8_t)ringPart(r); }
void Engine::doneStep(int in){
  barFill_ = fillAll || pieceFill_ ? barFill_ + 1 : 0;
  if (in != 15) return;
  const Done d{ barPart_, barMutes_, barKey_, barFill_ >= 12 ? 16 : barFill_ >= 6 ? 8 : barFill_ >= 2 ? 4 : 0, barOn_ }; barFill_ = 0;
  if ((int)done_.size() < DONE_MAX) done_.push_back(d); else { done_[doneAt_] = d; doneAt_ = (doneAt_ + 1) % DONE_MAX; }
}
}  // namespace euclid
