// Motion: a hand's moves on a control, written in the block the ring is on, and played again with it (core.h has what it is).
#include "euclid/core.h"
#include <algorithm>
#include <cmath>

namespace euclid {
namespace {
int lines(int bars){ for (int b : { 1, 2, 4, 8, 16 }) if (bars <= b) return b; return MOTION_BARS; }
// how far the points between a and b are from the straight line between those two, at most, and which one is
int farthest(const std::vector<MotionPt>& p, int a, int b, double& d){
  int at = -1; d = 0; const double x0 = p[(size_t)a].at, y0 = p[(size_t)a].v, k = (p[(size_t)b].v - y0) / std::max(1.0, p[(size_t)b].at - x0);
  for (int i = a + 1; i < b; i++){ const double e = std::fabs(p[(size_t)i].v - (y0 + k * (p[(size_t)i].at - x0))); if (e > d){ d = e; at = i; } }
  return at;
}
// the points that say it, to within tol; more than there may be: a little looser, until they fit
std::vector<MotionPt> fewer(const std::vector<MotionPt>& p, double tol){
  if (p.size() < 3) return p;
  for (;; tol *= 1.5){
    std::vector<bool> keep(p.size(), false); keep.front() = keep.back() = true; std::vector<std::pair<int, int>> todo{ { 0, (int)p.size() - 1 } };
    while (!todo.empty()){ const auto [a, b] = todo.back(); todo.pop_back(); double d; const int m = farthest(p, a, b, d); if (m < 0 || d <= tol) continue; keep[(size_t)m] = true; todo.push_back({ a, m }); todo.push_back({ m, b }); }
    std::vector<MotionPt> o; for (size_t i = 0; i < p.size(); i++) if (keep[i]) o.push_back(p[i]);
    if (o.size() <= (size_t)MOTION_PTS) return o;
  }
}
int16_t thou(double v){ return (int16_t)std::lround(clampd(std::isfinite(v) ? v : 0, -1, 1) * 1000); }
std::shared_ptr<const Motion> with(const std::shared_ptr<const Motion>& m, int lane, const MotionLine& l){   // the same with another line there; none left: null
  auto x = m ? std::make_shared<Motion>(*m) : std::make_shared<Motion>(); x->l[(size_t)lane] = l;
  for (const auto& q : x->l) if (!q.p.empty()) return x;
  return nullptr;
}
}  // namespace

bool sameMotion(const std::shared_ptr<const Motion>& a, const std::shared_ptr<const Motion>& b){ return a == b || (a && b && *a == *b); }

double MotionLine::at(double f) const {
  if (p.empty()) return 0;
  const double x = clampd(f, 0, 1) * MOTION_ONE;
  size_t lo = 0, hi = p.size() - 1; if (x >= p[hi].at) return p[hi].v / 1000.0; if (x <= p[0].at) return p[0].v / 1000.0;
  while (hi - lo > 1){ const size_t m = (lo + hi) / 2; if (p[m].at <= x) lo = m; else hi = m; }
  const MotionPt &a = p[lo], &b = p[hi]; return (a.v + (x - a.at) / (double)(b.at - a.at) * (b.v - a.v)) / 1000.0;
}
MotionLine MotionLine::of(int bars, std::vector<MotionPt> q){
  MotionLine l; l.bars = lines(bars); if (q.empty()) return l;
  for (auto& x : q){ x.at = (uint16_t)std::min<int>(x.at, MOTION_ONE); x.v = (int16_t)clampi(x.v, -1000, 1000); }
  std::stable_sort(q.begin(), q.end(), [](const MotionPt& a, const MotionPt& b){ return a.at < b.at; });
  std::vector<MotionPt> o; for (const auto& x : q){ if (!o.empty() && o.back().at == x.at) o.back() = x; else o.push_back(x); }   // (the last one said wins)
  if (o.front().at > 0) o.insert(o.begin(), { 0, o.front().v });
  if (o.back().at < MOTION_ONE) o.push_back({ (uint16_t)MOTION_ONE, o.back().v });
  auto goes = [](const std::vector<MotionPt>& v){ for (const auto& x : v) if (std::abs(x.v) > 5) return true; return false; };
  if (goes(o)){ l.p = fewer(o, 6); if (!goes(l.p)) l.p.clear(); }          // (what's left without its smallest corners can be nothing)
  return l;
}
MotionLine MotionLine::drawn(double f0, double v0, double f1, double v1) const {
  if (f1 < f0){ std::swap(f0, f1); std::swap(v0, v1); }
  const int a = clampi((int)std::lround(f0 * MOTION_ONE), 0, MOTION_ONE), b = clampi((int)std::lround(f1 * MOTION_ONE), 0, MOTION_ONE), edge = MOTION_ONE / (16 * std::max(1, bars) * 2);   // (it goes there within half a step)
  std::vector<MotionPt> o; auto was = [&](int x){ return MotionPt{ (uint16_t)x, thou(at(x / (double)MOTION_ONE)) }; };
  for (const auto& x : p) if (x.at < a - edge) o.push_back(x);
  if (a - edge > 0) o.push_back(was(a - edge)); else if (a > 0 && p.empty()) o.push_back(was(0));
  o.push_back({ (uint16_t)a, thou(v0) }); if (b > a) o.push_back({ (uint16_t)b, thou(v1) });
  if (b + edge < MOTION_ONE) o.push_back(was(b + edge));
  for (const auto& x : p) if (x.at > b + edge) o.push_back(x);
  if (p.empty() && b + edge < MOTION_ONE) o.push_back(was(MOTION_ONE));
  return of(bars, std::move(o));
}

// ----- the lanes -----
static std::string laneName(int l){ return "mo" + std::to_string(l); }
int Engine::motionLane(int ring, const std::string& dest, bool make){
  if (ring < 0 || ring >= (int)rings.size() || ring >= MAX_RINGS) return -1;
  Ring& t = rings[(size_t)ring]; uint32_t used = 0;
  for (auto& r : t.mod.routes) for (int l = 0; l < MOTION_LANES; l++){
    if (r.v == laneName(l)) used |= 1u << l;
    if (r.s != laneName(l)) continue; used |= 1u << l; if (r.d != dest || !r.v.empty()) continue;
    if (make){ r.x = false; if (std::fabs(r.a) < 0.05) r.a = 1; }   // (off, or hardly there: a hand that writes it wants it heard)
    return l;
  }
  if (!make || t.mod.routes.size() >= 16) return -1;
  for (int l = 0; l < MOTION_LANES; l++) if (!((used >> l) & 1u)){
    if (motionAnywhere(ring, l)) dropMotion(ring, l);                      // (lines whose route somebody took away: they were another control's)
    ModRoute r; r.s = laneName(l); r.d = dest; r.a = 1; t.mod.routes.push_back(r); return l;
  }
  return -1;
}
int Engine::motionLane(int ring, const std::string& dest) const {
  if (ring >= 0 && ring < (int)rings.size() && ring < MAX_RINGS) for (const auto& r : rings[(size_t)ring].mod.routes) for (int l = 0; l < MOTION_LANES; l++) if (r.s == laneName(l) && r.d == dest && r.v.empty()) return l;
  return -1;
}
bool Engine::motionRoom(int ring, const std::string& dest) const {
  if (ring < 0 || ring >= (int)rings.size() || ring >= MAX_RINGS) return false; const auto& R = rings[(size_t)ring].mod.routes; uint32_t used = 0;
  for (const auto& r : R) for (int l = 0; l < MOTION_LANES; l++){ if (r.s == laneName(l) && r.d == dest && r.v.empty()) return true; if (r.s == laneName(l) || r.v == laneName(l)) used |= 1u << l; }
  return R.size() < 16 && used != (1u << MOTION_LANES) - 1;
}
const MotionLine* Engine::motionOf(int ring, int lane) const { return motionOk(ring, lane) ? motionOf(motionRef(ring), lane) : nullptr; }
bool Engine::motionAnywhere(int ring, int lane) const {
  if (!motionOk(ring, lane)) return false; if (motionOf(ring, lane)) return true;
  for (int p = 0; p < parts(); p++){ const auto& q = parts_[(size_t)p]; if (ring < 0 ? q.h && motionOf(q.h->mo, lane) : q.r[(size_t)ring] && motionOf(q.r[(size_t)ring]->mo, lane)) return true; }
  return false;
}
void Engine::motionPut(int ring, int lane, const MotionLine& l){
  auto& m = motionRef(ring); auto x = with(m, lane, l); if (sameMotion(m, x)) return;
  m = x; touch_(); if (ring < 0) harmTouched_ = true; else touchedRing(ring);
}
void Engine::setMotion(int ring, int lane, const MotionLine& l){ if (motionOk(ring, lane)) motionPut(ring, lane, MotionLine::of(l.bars, l.p)); }
void Engine::clearMotion(int ring){ if (ring >= -1 && ring < (int)rings.size()) for (int l = 0; l < (ring < 0 ? 4 : MOTION_LANES); l++) if (motionOf(ring, l)) motionPut(ring, l, MotionLine()); }
void Engine::dropMotion(int ring, int lane){
  if (!motionOk(ring, lane)) return;
  for (auto& T : takes_) if (T.on && T.ring == ring && T.lane == lane) T.on = false;
  motionPut(ring, lane, MotionLine());
  for (auto* list : { &parts_, &partWas_ }) for (auto& q : *list){
    if (ring < 0){ if (q.h && motionOf(q.h->mo, lane)){ auto h = std::make_shared<Harmony>(*q.h); h->mo = with(h->mo, lane, MotionLine()); q.h = h; } }
    else if (auto& r = q.r[(size_t)ring]; r && motionOf(r->mo, lane)){ auto x = std::make_shared<Ring>(*r); x->mo = with(x->mo, lane, MotionLine()); r = x; }
  }
  if (ring >= 0){ auto& R = rings[(size_t)ring].mod.routes; const std::string s = laneName(lane); R.erase(std::remove_if(R.begin(), R.end(), [&](const ModRoute& r){ return r.s == s; }), R.end()); }
}

// ----- a hand -----
void Engine::motionHand(int ring, int lane, double v, int bars){
  if (!motionOk(ring, lane)) return;
  if (ring >= 0) for (const auto& r : rings[(size_t)ring].mod.routes) if (r.s == laneName(lane)){ if (std::fabs(r.a) >= 0.05) v /= r.a; break; }   // (as strong as its route has it, so what's heard is where the finger is)
  v = clampd(std::isfinite(v) ? v : 0, -1, 1); Take* T = nullptr;
  for (auto& x : takes_) if (x.on && x.ring == ring && x.lane == lane) T = &x;
  if (!T){ for (auto& x : takes_) if (!x.on){ T = &x; break; } if (!T) return; T->on = true; T->any = T->there = T->wrote = false; T->ring = ring; T->lane = lane; T->w.fill(false); T->bars = lines(bars); }
  T->v = v;
}
void Engine::motionLet(int ring, int lane){
  for (auto& T : takes_) if (T.on && T.ring == ring && T.lane == lane){
    if (T.there && !T.wrote) motionMark(T, std::max<int64_t>(runFrom_, std::llround(T.pos)), T.v);   // (between two steps, there and gone: the nearer one has it)
    motionWrite(T); T.on = false; }
}
bool Engine::motionHeld(int ring, int lane) const { for (const auto& T : takes_) if (T.on && T.ring == ring && T.lane == lane) return true; return false; }
const std::shared_ptr<const Motion>& Engine::motionIn(int part, int ring) const {
  static const std::shared_ptr<const Motion> none; const bool here = ring < 0 ? part == part_ : part == ringPart(ring); if (here) return motionRef(ring); if (!hasPart(part)) return none;
  const auto& q = parts_[(size_t)part]; if (ring < 0) return q.h ? q.h->mo : none; const auto& r = q.r[(size_t)ring]; return r ? r->mo : none;
}
void Engine::motionPutIn(int part, int ring, int lane, const MotionLine& l){   // ... and one that's not played now
  if (ring < 0 ? part == part_ : part == ringPart(ring)){ motionPut(ring, lane, l); return; } if (!hasPart(part)) return;
  auto& q = parts_[(size_t)part]; auto x = with(motionIn(part, ring), lane, l); if (sameMotion(motionIn(part, ring), x)) return; touch_();
  if (ring < 0){ if (q.h){ auto h = std::make_shared<Harmony>(*q.h); h->mo = x; q.h = h; } } else if (auto& r = q.r[(size_t)ring]){ auto t = std::make_shared<Ring>(*r); t->mo = x; r = t; }
}
// what a finger went over, into the line of the block it was heard on. (A beat at a time, and when it lets go)
void Engine::motionWrite(Take& T){
  if (!T.any || !motionOk(T.ring, T.lane) || T.letters != letters_){ T.any = false; T.w.fill(false); return; }
  const MotionLine* had = motionOf(motionIn(T.part, T.ring), T.lane); const int bars = had ? had->bars : T.bars, n = 16 * bars, u = MOTION_ONE / n; MotionLine old; if (had) old = *had; else old.bars = bars;
  std::vector<MotionPt> o; auto was = [&](int x){ return MotionPt{ (uint16_t)x, thou(old.at(x / (double)MOTION_ONE)) }; };
  if (old.p.empty()){ old.p = { { 0, 0 }, { (uint16_t)MOTION_ONE, 0 } }; }
  std::vector<bool> in(old.p.size(), true);                                // the old points that stay: those it didn't go over
  for (int k = 0; k < n; k++) if (T.w[(size_t)k]){
    o.push_back({ (uint16_t)(k * u), T.a[(size_t)k] });
    const int lo = k > 0 && !T.w[(size_t)k - 1] ? (k - 1) * u : k * u, hi = (k + 1) * u;
    for (size_t i = 0; i < old.p.size(); i++) if (old.p[i].at >= lo && (old.p[i].at < hi || (k == n - 1 && old.p[i].at == hi))) in[i] = false;
    if (k > 0 && !T.w[(size_t)k - 1]) o.push_back(was((k - 1) * u));       // (there and back within a step)
    if (k == n - 1) o.push_back({ (uint16_t)MOTION_ONE, T.a[(size_t)k] }); else if (!T.w[(size_t)k + 1]) o.push_back(was(hi));
  }
  std::vector<MotionPt> all; for (size_t i = 0; i < old.p.size(); i++) if (in[i]) all.push_back(old.p[i]);
  all.insert(all.end(), o.begin(), o.end());
  motionPutIn(T.part, T.ring, T.lane, MotionLine::of(bars, std::move(all))); T.w.fill(false); T.any = false;
}
void Engine::motionKeep(){
  bool any = false; for (auto& T : takes_) if (T.on){ motionWrite(T); any = true; }
  if (any) for (int r = 0; r <= MAX_RINGS; r++){ const bool mac = r == MAX_RINGS; Block& b = block_[(size_t)r]; if (mac ? part_ == b.part : r < (int)rings.size() && ringPart(r) == b.part) b.cur = motionRef(mac ? -1 : r); }   // (what's written now is heard, too, in the moment before another block)
}
// a step that a finger went over: in the block that was heard on it
void Engine::motionMark(Take& T, int64_t k, double v){
  const Block& b = block_[(size_t)(T.ring < 0 ? MAX_RINGS : T.ring)]; const bool before = k < b.at; if (before && k < b.wasAt) return;
  const int part = before ? b.wasPart : b.part; const int64_t from = before ? b.wasFrom : b.from;
  if (part != T.part || from != T.from || T.letters != letters_){ motionWrite(T); T.part = part; T.from = from; T.letters = letters_; }
  const MotionLine* l = motionOf(motionIn(part, T.ring), T.lane); const int n = 16 * (l ? l->bars : T.bars); const size_t i = (size_t)((((k - from) % n) + n) % n);
  T.a[i] = thou(v); T.w[i] = true; T.any = T.wrote = true;
}
// the hands have got to there: every step they went over since the last time has what they had on it
void Engine::motionFollow(double pos){
  if (pos < (double)runFrom_) return;
  for (auto& T : takes_) if (T.on){
    if (!motionOk(T.ring, T.lane)){ T.on = false; continue; }
    if (!T.there){ T.there = true; T.pos = pos - 1e-9; T.prev = T.v; } if (pos <= T.pos) continue;
    const double was = T.pos, by = pos - was; for (int64_t k = std::max((int64_t)std::floor(was) + 1, (int64_t)std::ceil(pos) - 16 * MOTION_BARS); k <= (int64_t)std::floor(pos); k++) motionMark(T, k, T.prev + (T.v - T.prev) * ((double)k - was) / by);
    T.pos = pos; T.prev = T.v;
  }
}

// ----- the clock -----
void Engine::motionStart(){
  for (auto& T : takes_) T.on = false; blocksAgain_ = false;
  for (int r = 0; r <= MAX_RINGS; r++){ Block& b = block_[(size_t)r]; const bool mac = r == MAX_RINGS; b.part = mac ? part_ : ringPart(r); b.wasPart = b.part; b.at = b.wasAt = runFrom_; b.from = b.wasFrom = runFrom_ / 16 * 16; b.cur = b.was = mac ? harm.mo : r < (int)rings.size() ? rings[(size_t)r].mo : nullptr; }
}
// each step, once every ring is on the block it plays: one that came onto another starts its line again (with the bar), and so does a section
void Engine::motionTick(){
  for (int r = 0; r <= MAX_RINGS; r++){
    const bool mac = r == MAX_RINGS; if (!mac && r >= (int)rings.size()) continue; Block& b = block_[(size_t)r]; const int p = mac ? part_ : ringPart(r);
    if (p != b.part || blocksAgain_){ b.was = b.cur; b.wasFrom = b.from; b.wasPart = b.part; b.wasAt = b.at; b.at = stepCount_; b.from = stepCount_ / 16 * 16; b.part = p; }
    b.cur = mac ? harm.mo : rings[(size_t)r].mo;
  }
  blocksAgain_ = false; if (handAt < 0) motionFollow(stepCount_);
}
double Engine::motionStep(int ring, int lane, double step, double* f) const {
  if (f) *f = -1; if (!motionOk(ring, lane)) return 0;
  const Block& b = block_[(size_t)(ring < 0 ? MAX_RINGS : ring)]; const bool before = step < b.at;
  const MotionLine* l = motionOf(before ? b.was : motionRef(ring), lane); double v = 0;
  if (l){ const double n = 16.0 * l->bars; double x = std::fmod(step - (double)(before ? b.wasFrom : b.from), n); if (x < 0) x += n; v = l->at(x / n); if (f) *f = x / n; }
  for (const auto& T : takes_) if (T.on && T.ring == ring && T.lane == lane) return T.v;
  return v;
}
double Engine::motionNow(int ring, int lane, double t) const {
  if (t > nextTime_ + 2 * stepDur()) return 0;                             // (nothing worked out for then: it stopped)
  const double s = stepAt(t); return s < 0 ? 0 : motionStep(ring, lane, s);
}
double Engine::motionAt(int ring, int lane, double t) const { if (t > nextTime_ + 2 * stepDur()) return -1; const double s = stepAt(t); double f = -1; if (s >= 0) motionStep(ring, lane, s, &f); return f; }
double Engine::macroNow(int k, double t) const {
  static const std::string M[4] = { "m1", "m2", "m3", "m4" }; if (k < 0 || k > 3) return 0;
  auto g = globals.find(M[k]); return clampd((g == globals.end() ? 0 : g->second) + motionNow(-1, k, t), 0, 1);
}
}  // namespace euclid
