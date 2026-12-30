// Euclid sequencer core: the engine. Each function names the web app function it mirrors.
#include "euclid/core.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <tuple>
#include <numeric>

namespace euclid {

// ---------- numbers the JavaScript way ----------
double jsRound(double x){ return std::floor(x + 0.5); }
int32_t toInt32(double x){
  if (!std::isfinite(x)) return 0;
  double t = std::trunc(x);
  double m = std::fmod(t, 4294967296.0); if (m < 0) m += 4294967296.0;
  uint32_t u = (uint32_t)m; return (int32_t)u;
}
double Rng::next(){
  a = a + 0x6D2B79F5u; uint32_t t = a;
  t = (t ^ (t >> 15)) * (t | 1u);
  t ^= t + (t ^ (t >> 7)) * (t | 61u);
  return (double)(t ^ (t >> 14)) / 4294967296.0;
}
Rand seededRand(uint32_t seed){ auto r = std::make_shared<Rng>(); r->seed(seed); return [r]{ return r->next(); }; }
double hrand(int32_t seed, int32_t c, int32_t salt){
  uint32_t x = (uint32_t)seed ^ ((uint32_t)(c + 1) * 0x9E3779B1u) ^ ((uint32_t)(salt + 7) * 0x85EBCA77u);
  x = (x ^ (x >> 16)) * 0x7FEB352Du; x = (x ^ (x >> 15)) * 0x846CA68Bu; x ^= x >> 16;
  return (double)x / 4294967296.0;
}

// ---------- tables ----------
static const std::map<std::string, std::vector<int>> SCALES = {
  {"chr", {0,1,2,3,4,5,6,7,8,9,10,11}}, {"maj", {0,2,4,5,7,9,11}}, {"min", {0,2,3,5,7,8,10}},
  {"lyd", {0,2,4,6,7,9,11}}, {"hmin", {0,2,3,5,7,8,11}}, {"dor", {0,2,3,5,7,9,10}}, {"phr", {0,1,3,5,7,8,10}},
  {"mix", {0,2,4,5,7,9,10}}, {"pmaj", {0,2,4,7,9}}, {"pmin", {0,3,5,7,10}} };
static const std::vector<int>* scaleOf(const std::string& s){ auto it = SCALES.find(s); return it == SCALES.end() ? nullptr : &it->second; }
static bool minorish(const std::string& s){ return s == "min" || s == "dor" || s == "phr" || s == "hmin"; }
static const int MOVES_MAJ[7][7] = { {0,2,1,3,3,2,0}, {1,0,0,1,4,0,1}, {0,1,0,2,0,3,0}, {2,2,0,0,3,0,1}, {5,0,0,1,0,2,0}, {1,3,0,3,2,0,0}, {4,0,1,0,0,0,0} };
static const int MOVES_MIN[7][7] = { {0,0,1,3,2,3,3}, {1,0,0,0,3,0,0}, {0,0,0,2,0,3,2}, {2,0,0,0,2,1,3}, {3,0,0,0,0,2,0}, {1,0,2,2,0,0,3}, {3,0,3,0,0,1,0} };
static const std::vector<std::vector<int>> CHORD_STEPS = { {}, {0, 2, 4}, {0, 2, 4, 6}, {0, 3, 4} };
static const std::map<std::string, std::vector<std::pair<int, int>>> MEL_MOVES = {
  {"calm", {{0,2},{1,4},{-1,4},{2,1},{-2,1}}},
  {"wander", {{0,1},{1,3},{-1,3},{2,2},{-2,2},{3,1},{-3,1}}},
  {"leap", {{1,2},{-1,2},{2,2},{-2,2},{4,2},{-4,2},{7,1},{-7,1}}} };
struct Groove { std::vector<double> t, v; };
static const std::map<std::string, Groove> GROOVES = {
  {"back", {{0,.08,.05,.08, .12,.08,.05,.08, 0,.08,.05,.08, .12,.08,.05,.08}, {1,.72,.86,.74, 1,.72,.86,.74, 1,.72,.86,.74, 1,.72,.86,.74}}},
  {"push", {{0,-.04,-.07,-.04, -.03,-.04,-.07,-.04, 0,-.04,-.07,-.04, -.03,-.04,-.07,-.04}, {.95,.78,1,.8, .95,.78,1,.8, .95,.78,1,.8, .95,.78,1,.8}}},
  {"dilla", {{0,.22,.05,.28, -.03,.18,.09,.3, 0,.25,.02,.24, -.04,.2,.07,.32}, {1,.66,.84,.74, .96,.62,.88,.7, 1,.7,.82,.76, .94,.64,.9,.72}}},
  {"samba", {{0,.12,-.05,.1, 0,.12,-.05,.1, 0,.12,-.05,.1, 0,.12,-.05,.1}, {1,.62,.78,.92, 1,.62,.78,.92, 1,.62,.78,.92, 1,.62,.78,.92}}},
  {"two", {{0,.3,0,.3, 0,.3,0,.3, 0,.3,0,.3, 0,.3,0,.3}, {1,.55,.8,.6, .9,.55,1,.6, 1,.55,.8,.6, .9,.55,1,.7}}} };
static const std::map<std::string, std::vector<std::string>> ROLE_STYLES = {
  {"note", {"-"}}, {"chord", {"smooth", "open", "root"}}, {"arp", {"up", "down", "updown", "random"}},
  {"bass", {"root", "fifth", "walk"}}, {"melody", {"calm", "wander", "leap"}} };

// ---------- rings ----------
std::vector<bool> Engine::euclidPattern(int k, int n, int r){   // euclid()
  std::vector<bool> p(n);
  for (int i = 0; i < n; i++) p[i] = k > 0 && (((int64_t)(i + r) * k) % n) < k;
  return p;
}
Engine::Engine(){ for (int i = 0; i < 4; i++) rings.push_back(makeRing(i)); }
Ring Engine::makeRing(int i){   // makeTrack()
  Ring t; t.id = nextRingId_++;
  static const int CH4[4] = {1, 3, 4, 8}, CHM[4] = {2, 5, 6, 7}, N4[4] = {16, 16, 16, 13}, K4[4] = {4, 2, 9, 5}, R4[4] = {0, 4, 0, 0};
  t.ch = i < 4 ? CH4[i] : (i - 4 < 4 ? CHM[i - 4] : i + 1);
  t.n = i < 4 ? N4[i] : 16; t.k = i < 4 ? K4[i] : 2; t.r = i < 4 ? R4[i] : i * 2;
  t.pat = euclidPattern(t.k, t.n, t.r);
  return t;
}
void Engine::setRole(Ring& t, const std::string& role, const std::string& style){
  t.role = ROLE_STYLES.count(role) ? role : "note";
  const auto& ok = ROLE_STYLES.at(t.role);
  t.style = std::find(ok.begin(), ok.end(), style) != ok.end() ? style : ok[0];
}
void Engine::refreshPat(Ring& t){
  t.k = std::min(t.k, t.n); t.r = std::min(t.r, t.n - 1);
  if (t.mode == Mode::Stoch) ensureSq(t);
  else if (t.mode == Mode::Turing) turingFill(t);
  else if (t.mode == Mode::Map){ t.sq.assign(STEPS_MAX, SqStep()); for (int j = 0; j < t.n; j++) t.sq[j] = mapStep(t, j, nullptr, false); }
  else if (t.mode == Mode::Life) lifeFill(t);
  else if (t.mode == Mode::Chaos) chaosFill(t);
  if (t.mode == Mode::Euclid) t.pat = euclidPattern(t.k, t.n, t.r);
}
void Engine::stochDraw(Ring& t, int j){
  const Stoch& S = t.so; const auto* sc = scaleOf(t.scale);
  double lean = j % 4 == 0 ? 1.25 : j % 2 == 0 ? 1 : 0.8;
  bool on = grand() < 1 - std::pow(1 - S.d, lean);
  int deg = 0;
  if (sc){
    int L = (int)sc->size(), tot = 0; for (int k = 0; k < L; k++) tot += S.w[k];
    double r = grand() * (tot ? tot : L); int idx = 0;
    if (tot){ for (int k = 0; k < L; k++){ r -= S.w[k]; if (r <= 0 && S.w[k] > 0){ idx = k; break; } } }
    else idx = (int)std::floor(r);
    deg = idx + L * (int)std::floor(grand() * S.o);
    while (deg > DEG_MAX) deg -= L;
  }
  int vel = j % 4 == 0 ? 96 + (int)std::floor(grand() * 28) : 64 + (int)std::floor(grand() * 48);
  if ((int)t.sq.size() <= j) t.sq.resize(j + 1);
  t.sq[j] = { on, deg, vel };
}
void Engine::ensureSq(Ring& t){
  // the web app draws every step it doesn't have yet; a hole in the list is "missing" too
  if ((int)t.sq.size() < STEPS_MAX){ size_t had = t.sq.size(); for (int j = (int)had; j < STEPS_MAX; j++) stochDraw(t, j); }
}
void Engine::setSq(int ring, const std::vector<SqStep>& sq){ if (ring >= 0 && ring < (int)rings.size()){ rings[ring].sq = sq; if (rings[ring].sq.size() < STEPS_MAX) ensureSq(rings[ring]); refreshPat(rings[ring]); } }

int Engine::stepNote(const Ring& t, int deg) const {
  const auto* sc = scaleOf(t.scale); if (!sc) return t.note;
  int L = (int)sc->size();
  int fl = (int)std::floor((double)deg / L);
  return clampi(t.root + 12 * (t.oct + 2) + (*sc)[((deg % L) + L) % L] + 12 * fl, 0, 127);
}
// ----- rings inside the ring -----
static double laneAt(const InnerLane& L, int64_t k){ const int n = clampi(L.n, 1, LANE_MAX); return L.a[(size_t)(((k % n) + n) % n)]; }
int Engine::lineIndex(const Ring& t, int64_t k) const {
  const int n = clampi(t.line.n, 1, LANE_MAX);
  if (t.line.waits){ auto it = run_.line.find(t.id); k = it == run_.line.end() ? 0 : it->second; }
  return (int)(((k % n) + n) % n);
}
// a step as it plays now: what its lanes and its line say, over its own
static void overStep(const Ring& t, int64_t k, int lineAt, Cell& c){
  if (t.own[LANE_VEL].n > 0) c.vel = clampi((int)jsRound(laneAt(t.own[LANE_VEL], k)), 1, 127);
  if (t.own[LANE_PROB].n > 0) c.prob = clampd(laneAt(t.own[LANE_PROB], k), 0, 1);
  if (t.own[LANE_REP].n > 0) c.rat = clampi((int)jsRound(laneAt(t.own[LANE_REP], k)), 1, 8);
  if (lineAt >= 0){ const int d = t.line.a[(size_t)lineAt]; for (auto& x : c.xs) x += d - c.deg; c.deg = d; }
}
void Engine::setLine(int i, bool on){
  if (i < 0 || i >= (int)rings.size()) return;
  Ring& t = rings[(size_t)i];
  if (on) giveLine(t); else t.line.n = 0;
  touch_();
}
void Engine::giveLine(Ring& t) const {
  if (t.line.n <= 0){ t.line = NoteLine(); t.line.n = 5; static const int A[5] = { 0, 4, 2, 6, 3 }; for (int k = 0; k < 5; k++) t.line.a[(size_t)k] = A[k]; }
  t.role = "note"; if (!scaleOf(t.scale)){ t.scale = harm.scale; t.root = harm.root; t.line.gave = true; }
}
bool Engine::hushed(const Ring& t) const {
  if (t.mute) return true;
  if (t.solo) return false;
  for (const auto& x : rings) if (x.solo) return true;
  return false;
}
int Engine::ringPos(const Ring& t, int64_t k) const {
  int n = t.n;
  switch (t.dir){
    case Dir::Rev: return n - 1 - (int)(k % n);
    case Dir::Png: { if (n < 2) return 0; int64_t P = 2 * n - 2, m = k % P; return (int)(m < n ? m : P - m); }
    case Dir::Rnd: {
      int idx = 0; for (size_t i = 0; i < rings.size(); i++) if (&rings[i] == &t) idx = (int)i;
      double x = std::sin((double)(k + 1) * 12.9898 + idx * 78.233) * 43758.5453;
      return (int)std::floor((x - std::floor(x)) * n);
    }
    default: return (int)(k % n);
  }
}
int64_t Engine::ringLoop(const Ring& t, int64_t k) const { int64_t P = t.dir == Dir::Png && t.n > 1 ? 2 * t.n - 2 : t.n; return (int64_t)std::floor((double)k / P); }

// ---------- harmony ----------
Chord Engine::harmGen(int c, const Chord* prev, int32_t seed, bool moveFirst){
  if (harm.md == "nr") return harmGenNr(c, prev, seed, moveFirst);
  if (harm.md == "pd") return harmGenPd(c, prev, seed, moveFirst);
  double T = harmT(c), C = harmC(c); int deg = 0;
  if ((c > 0 || moveFirst) && prev){
    const int* row = (minorish(harm.scale) ? MOVES_MIN : MOVES_MAJ)[prev->deg >= 0 ? prev->deg : 0];
    int tot0 = 0; for (int d = 0; d < 7; d++) tot0 += row[d];
    double tot = tot0 ? tot0 : 1, w[7], sum = 0;
    for (int d = 0; d < 7; d++){ w[d] = d == prev->deg ? 0 : (1 - T) * row[d] / tot + T / 6; sum += w[d]; }
    double r = hrand(seed, c, 1) * sum;
    deg = -1; for (int d = 0; d < 7; d++) if (w[d] > 0){ deg = d; break; }
    for (int d = 0; d < 7; d++){ if (w[d] <= 0) continue; deg = d; r -= w[d]; if (r <= 0) break; }
  }
  bool later = c > 0 || moveFirst;
  Chord ch; ch.id = nextChordId_++; ch.deg = deg;
  ch.sev = hrand(seed, c, 3) < C;
  ch.nine = hrand(seed, c, 4) < std::max(0.0, C - 0.45) * 1.4;
  ch.sus = later && deg != 6 && hrand(seed, c, 5) < C * 0.18;
  ch.borrow = later && deg != 0 && hrand(seed, c, 2) < T * 0.3;
  return ch;
}
std::vector<int> Engine::chordIntervals(const Chord& ch) const {
  if (!ch.iv.empty()) return ch.iv;
  const auto& a = *scaleOf(ch.borrow ? (minorish(harm.scale) ? "maj" : "min") : harm.scale);
  auto s = [&](int i){ return a[i % 7] + 12 * (i / 7); };
  int d = ch.deg;
  std::vector<int> out = { s(d), s(d + (ch.sus ? 3 : 2)), s(d + 4) };
  if (ch.sev) out.push_back(s(d + 6));
  if (ch.nine) out.push_back(s(d + 8));
  return out;
}
int Engine::harmChangeIndex(int bar) const {
  int n = std::max(1, harm.n), k = clampi(harm.k, 1, n);
  auto eu = euclidPattern(k, n, 0);
  int c = (int)std::floor((double)bar / n) * k - 1;
  for (int i = 0; i <= bar % n; i++) if (eu[i]) c++;
  return c;
}
const Chord& Engine::runChord(int c){
  int L = harm.loop > 0 ? harm.loop : 0, idx = L ? ((c % L) + L) % L : std::max(0, c);
  if (L && (int)harm.fixed.size() == L) return harm.fixed[idx];
  while ((int)run_.memo.size() <= idx){
    const Chord* prev = run_.memo.empty() ? nullptr : &run_.memo.back();
    Chord ch = harmGen((int)run_.memo.size(), prev, harm.seed, false);
    run_.memo.push_back(ch);
  }
  return run_.memo[idx];
}
std::string Engine::chordName(int bar){
  static const char* NN[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
  if (!scaleOf(harm.scale)) return "";
  const std::vector<int> iv = chordIntervals(runChord(harmChangeIndex(std::max(0, bar))));
  if (iv.empty()) return "";
  bool h[12] = {}; for (int x : iv) h[((x - iv[0]) % 12 + 12) % 12] = true;
  std::string q = h[4] ? "" : h[3] ? (h[6] && !h[7] ? "dim" : "m") : h[5] ? "sus4" : h[2] ? "sus2" : "";
  const bool nine = h[2] && (h[3] || h[4]);
  std::string sv = h[11] ? "maj7" : h[10] ? "7" : "";
  if (nine) sv = sv.empty() ? "add9" : h[11] ? "maj9" : "9";
  return std::string(NN[((harm.root + iv[0]) % 12 + 12) % 12]) + q + sv;
}
int Engine::chordNotes(int bar, int* out, int max){
  if (!scaleOf(harm.scale) || max <= 0) return 0;
  const std::vector<int> iv = chordIntervals(runChord(harmChangeIndex(std::max(0, bar))));
  int n = 0; for (int x : iv){ if (n >= max) break; out[n++] = harm.root + x; }
  return n;
}
// ---------- when the steps were scheduled ----------
double Engine::stepAt(double t) const {
  const int64_t hi = stepCount_, lo = std::max<int64_t>(runFrom_, hi - STEP_HIST);
  if (hi <= lo) return -1;
  for (int64_t s = hi - 1; s >= lo; s--){
    const double a = stepHist_[(size_t)(s % STEP_HIST)];
    if (a > t) continue;
    const double b = s + 1 < hi ? stepHist_[(size_t)((s + 1) % STEP_HIST)] : nextTime_;
    const double f = b > a ? (t - a) / (b - a) : 0;
    return (double)s + std::min(std::max(f, 0.0), 0.999999);
  }
  return lo == runFrom_ ? -1 : (double)lo;   // before the run's first step; or longer ago than kept
}
bool Engine::stepTime(int64_t step, double& at) const {
  const int64_t hi = stepCount_, lo = std::max<int64_t>(runFrom_, hi - STEP_HIST);
  if (step < lo || step >= hi) return false;
  at = stepHist_[(size_t)(step % STEP_HIST)]; return true;
}
const Chord& Engine::harmonyAt(int step){
  int c = harmChangeIndex((int)std::floor(step / 16.0));
  run_.lastC = c;
  return runChord(c);
}
std::vector<int> Engine::voiceChord(const std::vector<int>& iv, int oct, const std::string& style, const std::vector<int>* prev) const {
  int base = harm.root + 12 * (oct + 2), m = (int)iv.size();
  auto cl = [](int v){ return clampi(v, 0, 127); };
  std::vector<int> out;
  if (style == "root"){ for (int x : iv) out.push_back(cl(base + x)); return out; }
  double center = base + 7, bestCost = std::numeric_limits<double>::infinity(); std::vector<int> best;
  for (int j = 0; j < m; j++){
    std::vector<int> inv(iv.begin() + j, iv.end()); for (int q = 0; q < j; q++) inv.push_back(iv[q] + 12);
    int sh = 12 * (int)std::floor(inv[0] / 12.0); for (auto& x : inv) x -= sh;
    for (int o = -2; o <= 2; o++){
      std::vector<int> cand; for (int x : inv) cand.push_back(base + x + 12 * o);
      std::sort(cand.begin(), cand.end());
      double sum = 0; for (int x : cand) sum += x;
      double mean = sum / m, cost = std::abs(mean - center) * (prev ? 0.35 : 1);
      if (prev){ double add = 0; for (int x : cand){ double mn = std::numeric_limits<double>::infinity(); for (int p : *prev) mn = std::min(mn, (double)std::abs(p - x)); add += mn; } cost += add; }
      if (cost < bestCost){ bestCost = cost; best = cand; }
    }
  }
  if (style == "open" && m >= 3){ best[m - 2] -= 12; std::sort(best.begin(), best.end()); }
  for (auto& x : best) x = cl(x);
  return best;
}
int Engine::melodyNote(const Ring& t, const std::vector<int>& iv, int n, int ringIdx){
  const auto& a = *scaleOf(harm.scale); int base = harm.root + 12 * (t.oct + 2);
  auto it = run_.mel.find(t.id); int d = it != run_.mel.end() ? it->second : 4;
  auto mo = MEL_MOVES.find(t.style); const auto& opts = mo != MEL_MOVES.end() ? mo->second : MEL_MOVES.at("wander");
  double tot = 0; for (auto& o : opts) tot += o.second;
  double r = hrand(harm.seed, n, 300 + ringIdx) * tot; int mv = 0;
  for (auto& o : opts){ mv = o.first; r -= o.second; if (r <= 0) break; }
  d += mv; if (d < 0) d = -d; if (d > 11) d = 22 - d;
  std::vector<int> pcs; for (int x : iv) pcs.push_back(((x % 12) + 12) % 12);
  auto has = [&](int v){ return std::find(pcs.begin(), pcs.end(), v) != pcs.end(); };
  if (hrand(harm.seed, n, 400 + ringIdx) < 0.65 && !has(a[d % 7])){
    for (int dd : {1, -1, 2, -2}){ int e = d + dd; if (e >= 0 && e <= 11 && has(a[e % 7])){ d = e; break; } }
  }
  run_.mel[t.id] = d;
  return std::min(127, base + a[d % 7] + 12 * (d / 7));
}

// ---------- steps ----------
std::vector<Engine::Hit> Engine::rollHits(int gs) const {
  auto h = [](double frac, double div){ return Hit{110, frac, div, 0, 0, {}}; };
  if (rollRate == 0) return gs % 2 ? std::vector<Hit>{} : std::vector<Hit>{ h(0, 0.5) };
  if (rollRate == 2) return gs % 2 ? std::vector<Hit>{} : std::vector<Hit>{ h(0, 1.5), h(2.0 / 3, 1.5), h(4.0 / 3, 1.5) };
  if (rollRate == 3) return { h(0, 2), h(0.5, 2) };
  return { h(0, 1) };
}
static int accFold(int v, int R, bool bounce){
  if (!R || !v) return 0;
  int sg = v > 0 ? 1 : -1, a = std::abs(v);
  if (bounce){ int m = a % (2 * R); return sg * (m <= R ? m : 2 * R - m); }
  return sg * (a % (R + 1));
}
std::vector<Engine::Hit> Engine::repeatHits(const Cell& c, int deg, const std::vector<int>& xs) const {
  int R = c.rat ? c.rat : 1, W = R > 1 ? (c.rw ? c.rw : 1) : 1, ra = R > 1 ? c.ra : 0, rv = R > 1 ? c.rv : 0;
  auto pos = [&](double u){ return ra > 0 ? 1 - std::pow(1 - u, 1.8) : ra < 0 ? std::pow(u, 1.8) : u; };
  std::vector<Hit> out;
  for (int k = 0; k < R; k++){
    double a = pos((double)k / R), b = pos((double)(k + 1) / R), x = R > 1 ? (double)k / (R - 1) : 0;
    double m = rv > 0 ? 0.35 + 0.65 * x : rv < 0 ? 1 - 0.65 * x : 1;
    out.push_back(Hit{ clampi((int)jsRound(c.vel * m), 1, 127), a * W, 1 / std::max(0.05, (b - a) * W), deg, c.chd, xs });
  }
  return out;
}
bool Engine::condOk(int ri, const Cell& c, int64_t k){
  const Ring& t = rings[ri];
  bool no = !c.cd.empty() && c.cd[0] == '!';
  std::string base = no ? c.cd.substr(1) : c.cd;
  int64_t loop = ringLoop(t, k); bool res;
  auto colon = base.find(':');
  if (colon != std::string::npos){
    int a = std::stoi(base.substr(0, colon)), b = std::stoi(base.substr(colon + 1));
    res = loop % b == a - 1; run_.pre[t.id] = res; return res;
  }
  if (base == "fst"){ res = loop == 0; run_.pre[t.id] = no ? !res : res; return no ? !res : res; }
  if (base == "pre"){ auto it = run_.pre.find(t.id); res = it != run_.pre.end() ? it->second : true; }
  else if (base == "nei"){
    int n = (int)rings.size(); const Ring& nb = rings[(ri + n - 1) % n];
    auto it = run_.pre.find(nb.id); res = it != run_.pre.end() ? it->second : false;
  } else res = true;
  return no ? !res : res;
}
std::vector<Engine::Hit> Engine::hitsFor(int ri, int s, int gs, int64_t rk){
  Ring& t = rings[ri];
  const bool inner = lanesOn(t); const int ln = inner && lineOn(t) ? lineIndex(t, rk) : -1, lnDeg = ln >= 0 ? t.line.a[(size_t)ln] : 0;
  if (t.roll){ auto h = rollHits(gs); if (ln >= 0) for (auto& x : h) x.deg = lnDeg; return h; }
  if ((fillAll || pieceFill_) && !hushed(t)) return { Hit{110, 0, 1, lnDeg, 0, {}} };
  if (hushed(t)) return {};
  if (t.mode != Mode::Grid && t.mode != Mode::Reply && t.cells[s].pin){   // a step you pinned over the generator
    Cell c = t.cells[s]; if (inner) overStep(t, rk, ln, c);
    if (c.pin < 0 || !flowOk(c)) return {};
    if (!c.cd.empty() && !condOk(ri, c, rk)) return {};
    if (c.prob < 1){ bool hit = grand() < c.prob; run_.pre[t.id] = hit; if (!hit) return {}; }
    return repeatHits(c, c.deg, c.xs);
  }
  if (inner && t.mode != Mode::Grid && t.mode != Mode::Reply){   // a generator's hit, as the lanes and the line have it
    Cell c; if (sqMode(t)){ if (s >= (int)t.sq.size() || !t.sq[s].on) return {}; c.vel = t.sq[s].vel; c.deg = t.sq[s].deg; } else if (s >= (int)t.pat.size() || !t.pat[s]) return {};
    overStep(t, rk, ln, c);
    if (c.prob < 1){ bool hit = grand() < c.prob; run_.pre[t.id] = hit; if (!hit) return {}; }
    return repeatHits(c, c.deg, {});
  }
  if (sqMode(t)){ if (s < (int)t.sq.size() && t.sq[s].on) return { Hit{ t.sq[s].vel, 0, 1, t.sq[s].deg, 0, {} } }; return {}; }
  if (t.mode == Mode::Reply) return {};
  if (t.mode == Mode::Euclid) return s < (int)t.pat.size() && t.pat[s] ? std::vector<Hit>{ Hit{100, 0, 1, 0, 0, {}} } : std::vector<Hit>{};
  Cell over; if (inner){ over = t.cells[s]; overStep(t, rk, ln, over); }
  const Cell& c = inner ? over : t.cells[s]; const double im = t.im;
  auto chain = [&](){ std::vector<int> ds; for (int j = 0; j < t.n; j++) if (t.cells[j].on) ds.push_back(t.cells[j].deg); return ds; };
  auto next = [&](const std::vector<int>& ds, int prev){
    if (ds.empty()) return 0;
    std::vector<int> nx; for (size_t i = 0; i < ds.size(); i++) if (ds[i] == prev) nx.push_back(ds[(i + 1) % ds.size()]);
    const std::vector<int>& pool = nx.empty() ? ds : nx;
    return pool[(size_t)std::floor(grand() * pool.size())]; };
  if (im > 0 && !c.on){   // Improvise: an empty step can get a note the chain picks
    auto ds = chain();
    if (ds.empty() || grand() >= im * 0.3 * ds.size() / t.n) return {};
    auto it = run_.imp.find(t.id); const int deg = next(ds, it != run_.imp.end() ? it->second : ds.back()); run_.imp[t.id] = deg;
    double sum = 0; int cnt = 0; for (int j = 0; j < t.n; j++) if (t.cells[j].on){ sum += t.cells[j].vel; cnt++; }
    return { Hit{ (int)jsRound(sum / cnt), 0, 1, deg, 0, {} } };
  }
  if (!c.on || !flowOk(c)) return {};
  if (!c.cd.empty() && !condOk(ri, c, rk)) return {};
  if (c.prob < 1){ bool hit = grand() < c.prob; run_.pre[t.id] = hit; if (!hit) return {}; }
  int base = c.deg;
  if (im > 0){   // Improvise: rest now and then, or take the next note from the chain
    if (grand() < im * 0.15) return {};
    if (grand() < im){ auto it = run_.imp.find(t.id); base = next(chain(), it != run_.imp.end() ? it->second : c.deg); }
    run_.imp[t.id] = base;
  }
  int dd = 0;
  if (c.acc){
    auto key = std::make_tuple(t.id, t.cellGen, s);
    int n = run_.acc.count(key) ? run_.acc[key] : 0;
    if (!frozen) run_.acc[key] = n + 1;
    dd = accFold(c.acc * n, t.accR, t.accBounce);
  }
  std::vector<int> xs = c.xs;
  if (dd && !xs.empty()) for (auto& v : xs) v += dd;
  return repeatHits(c, base + dd, xs);
}
std::vector<Engine::Ev> Engine::eventsFor(int ri, int s, int step, int64_t rk){
  auto hits = hitsFor(ri, s, step, rk);
  std::vector<Ev> out; if (hits.empty()) return out;
  evDeg_ = hits[0].deg; evVel_ = hits[0].vel;
  Ring& t = rings[ri];
  double strumSec = harm.strum / 1000.0;
  auto ev = [](const Hit& h, int note){ Ev e; e.note = clampi(note, 0, 127); e.vel = h.vel; e.frac = h.frac; e.div = h.div; return e; };
  if (t.role == "note"){
    bool own = t.mode != Mode::Euclid || lineOn(t), hasScale = t.scale != "off";
    for (const auto& h : hits){
      if (h.chd > 0){
        const auto& sc = scaleOf(t.scale) ? *scaleOf(t.scale) : SCALES.at("maj"); int L = (int)sc.size();
        int base = hasScale ? t.root + 12 * (t.oct + 2) : t.note, d0 = hasScale ? h.deg : 0;
        std::vector<int> notes;
        for (int x : CHORD_STEPS[h.chd]){ int d = d0 + x; notes.push_back(base + sc[((d % L) + L) % L] + 12 * (int)std::floor((double)d / L)); }
        for (size_t i = 0; i < notes.size(); i++){ Ev e = ev(h, notes[i]); e.off = i * strumSec; e.gain = 1 / std::sqrt((double)notes.size()); out.push_back(e); }
      } else if (!h.xs.empty() && own && hasScale){
        std::vector<int> ds; ds.push_back(h.deg); for (int x : h.xs) if (std::find(ds.begin(), ds.end(), x) == ds.end()) ds.push_back(x);
        std::sort(ds.begin(), ds.end());
        for (size_t i = 0; i < ds.size(); i++){ Ev e = ev(h, stepNote(t, ds[i])); e.off = i * strumSec; e.gain = 1 / std::sqrt((double)ds.size()); out.push_back(e); }
      } else { Ev e = ev(h, own ? stepNote(t, h.deg) : t.note); e.pitched = own && hasScale; out.push_back(e); }
    }
    return out;
  }
  const Chord& chRef = harmonyAt(step); Chord ch = chRef;
  auto iv = chordIntervals(ch);
  auto count = [&](){ int n = run_.hits.count(t.id) ? run_.hits[t.id] : 0; run_.hits[t.id] = n + 1; return n; };
  auto voiced = [&]() -> std::vector<int> {
    auto it = run_.vprev.find(t.id);
    if (it != run_.vprev.end() && it->second.chordId == ch.id && it->second.style == t.style && it->second.oct == t.oct) return it->second.v;
    auto v = voiceChord(iv, t.oct, t.role == "chord" ? t.style : "smooth", it != run_.vprev.end() ? &it->second.v : nullptr);
    run_.vprev[t.id] = VPrev{ ch.id, t.style, t.oct, v };
    return v;
  };
  for (const auto& h : hits){
    if (t.role == "chord"){
      auto v = voiced();
      for (size_t i = 0; i < v.size(); i++){ Ev e = ev(h, v[i]); e.off = i * strumSec; e.gain = 1 / std::sqrt((double)v.size()); out.push_back(e); }
    } else if (t.role == "arp"){
      auto v = voiced(); std::vector<int> pool = v; for (int x : v) pool.push_back(x + 12);
      int L = (int)pool.size(), n = count(), i = n % L;
      if (t.style == "down") i = L - 1 - (n % L);
      else if (t.style == "updown"){ int p = std::max(1, 2 * L - 2), m = n % p; i = m < L ? m : p - m; }
      else if (t.style == "random") i = (int)std::floor(hrand(harm.seed, n, 200 + ri) * L);
      out.push_back(ev(h, pool[i]));
    } else if (t.role == "bass"){
      const bool pedal = ch.bs >= 0;
      int n = count(), root = 12 * (t.oct + 2) + (harm.root + (pedal ? ch.bs : iv[0])) % 12, note = root;
      if (t.style == "fifth" && n % 2) note = root + (pedal ? 7 : iv[2] - iv[0]);
      else if (t.style == "walk" && !pedal) note = root + (iv[n % iv.size()] - iv[0]);
      else if (t.style == "walk"){ static const int W[4] = {0, 7, 12, 7}; note = root + W[n % 4]; }
      out.push_back(ev(h, note));
    } else {
      int n = count();
      out.push_back(ev(h, melodyNote(t, iv, n, ri)));
    }
  }
  return out;
}
void Engine::feel(const Ring& t, int64_t gs, double& off, double& vm, double* offR, double* vmR){
  int sw = t.sw >= 50 ? t.sw : swing;
  off = gs % 2 ? sw / 50.0 - 1 : 0; vm = 1;
  if (offR) *offR = 0;
  if (vmR) *vmR = 1;
  if (t.gr && grooveAmt > 0){
    double a = grooveAmt; int p = (int)(((gs % 16) + 16) % 16);
    auto it = GROOVES.find(grooveTpl);
    if (it != GROOVES.end()){ off += it->second.t[p] * a; vm = 1 + (it->second.v[p] - 1) * a; }
    else if (grooveTpl == "human"){ const double o = (grand() * 2 - 1) * 0.04 * a; off += o; vm = 1 + (grand() * 2 - 1) * 0.14 * a; if (offR) *offR = o; if (vmR) *vmR = vm; }
  }
}

// ---------- the clock ----------
void Engine::fire(int ri, const NoteEvent& e0, std::vector<NoteEvent>& out){
  NoteEvent e = e0; e.rnd = grand() * 2 - 1;   // one random draw per hit, shared by every place it modulates
  // modHit: every ring whose routes mention this ring's hits hears it
  const std::string id = "hit:" + std::to_string(ri);
  for (const auto& L : rings){
    bool listens = false; for (const auto& r : L.mod.routes) if (r.s == id || r.v == id){ listens = true; break; }
    if (!listens) continue;
    auto& h = hits_[L.id][ri];
    if (h.empty() || h.back() != e.at){ h.push_back(e.at); if (h.size() > 16) h.erase(h.begin()); }
  }
  out.push_back(e);
}
void Engine::flushLater(double until, std::vector<NoteEvent>& out){
  if (later_.empty()) return;
  std::stable_sort(later_.begin(), later_.end(), [](const Later& a, const Later& b){ return a.at < b.at; });
  size_t i = 0;
  while (i < later_.size() && later_[i].at < until){
    const Later& x = later_[i++];
    if (x.ring >= (int)rings.size() || rings[x.ring].id != x.ringId) continue;
    const Ring& t = rings[x.ring];
    if (hushed(t) && !t.roll) continue;
    fire(x.ring, x.ev, out);
  }
  later_.erase(later_.begin(), later_.begin() + i);
}
void Engine::flushAll(std::vector<NoteEvent>& notes){ flushLater(std::numeric_limits<double>::infinity(), notes); }

void Engine::start(uint32_t seed, bool replay, double at, int64_t fromStep){
  if (leads()) pieceStopped();
  if (replay && !startRings_.empty()){   // also when a Song part has since added or removed rings
    rings = startRings_;
    if (usesParts){ const PartsKept& k = startParts_; parts_ = k.parts; partWas_ = k.was; from_ = k.from; liveM_ = k.live; liveKey_ = k.key; if (part_ != k.part){ part_ = k.part; activeScene = part_ < 2 ? part_ : -1; if (parts_[(size_t)part_]) harm = *parts_[(size_t)part_].h; } }
  }
  else { startRings_ = rings; if (usesParts) startParts_ = partsKept(); }
  stepCount_ = (int)std::max<int64_t>(0, fromStep); runFrom_ = stepCount_; runs_++; nextTime_ = at; later_.clear(); songRow_ = -1; songBar_ = 0; pendingSlot = -1; pendingScene = -1; songEnded_ = false;
  for (auto& t : rings) t.hn = 0;
  motionStart();
  rng_.seed(seed); run_ = Run();
  dvOn_ = false; dvSnapOk_ = false; dvHas_.fill(false);
  clkAt_ = at; clkBeat_ = stepCount_ / 4.0; clkBpm_ = bpm; hits_.clear();   // modRunStart(nextTime, from / 4)
  pieceRow_ = pieceNext_ = -1; pieceBar_ = pieceTime_ = 0; pieceEnded_ = pieceFill_ = jumpPiece_ = false; noWaits(); diceSeed_ = seed; done_.clear(); done_.reserve(DONE_MAX); doneAt_ = 0; barFill_ = 0; barMutes_ = 0;
  songKey_ = usesParts ? liveKey_ : 0; whoPlays();
  for (auto& t : rings) if (t.mode == Mode::Life){ t.ca.row.clear(); refreshPat(t); }   // runStartGen
  for (auto& t : rings) if (t.mode == Mode::Chaos){ t.lg.x = -1; refreshPat(t); }   // order to chaos: from its seed again
  for (auto& r : heard_) for (auto& h : r) h = Heard();
  for (auto& r : heardPrev_) for (auto& h : r) h = Heard();
}

void Engine::mutate(int i){
  Ring& t = rings[i];
  if (grand() < 0.5) t.k = clampi(t.k + (grand() < 0.5 ? -1 : 1), 1, t.n);
  else if (i != 0) t.r = (t.r + (grand() < 0.5 ? t.n - 1 : 1)) % t.n;
  else t.k = clampi(t.k + (grand() < 0.5 ? -1 : 1), 1, t.n);
  refreshPat(t);
}

// ----- Evolve, beyond the web app's: how often, and rings made by hand -----
void Engine::setEvolve(bool on, int bars, bool hand){
  const bool was = evolving; evolving = on; evolveBars = bars == 1 || bars == 2 || bars == 8 ? bars : 4; evolveHand = hand;
  if (on && !was) evolveBase();
  if (on && !was && usesParts && parts() > 0) keepPart(!leads());   // the part is what it was before
}
std::vector<int> Engine::evolvable() const {
  std::vector<int> ids; for (size_t i = 0; i < rings.size(); i++) if (rings[i].mode == Mode::Euclid ? !evolveHand || rings[i].k > 0 : evolveHand && handMoves(rings[i]).any()) ids.push_back((int)i);
  return ids;
}
int Engine::evolveWaits() const { return !evolving ? EvolveRuns : dejaVu >= 0.5 ? WaitsDeja : frozen ? WaitsFreeze : evolvable().empty() ? WaitsRings : EvolveRuns; }
Engine::HandMoves Engine::handMoves(const Ring& t) const {
  HandMoves m; if (t.mode != Mode::Grid) return m;
  constexpr int QUIET = 60; const int n = std::min(t.n, (int)STEPS_MAX); int hits = 0, quiet = 0;
  auto ours = [&](int j){ return j > 0 && j < n && t.cells[(size_t)j].pin == 0; };   // never step 1, nor a step that was pinned
  for (int j = 0; j < n; j++) if (t.cells[(size_t)j].on){ hits++; if (t.cells[(size_t)j].vel <= QUIET) quiet++; }
  if (!hits) return m;                               // an empty ring stays empty
  for (int j = 1; j < n; j++){
    if (!ours(j)) continue; const Cell& c = t.cells[(size_t)j];
    if (!c.on){ if (quiet < std::max(1, n / 4)) m.comes.push_back(j); continue; }
    if (hits < 2) continue;                          // the last hit stays where it is
    for (int d : { -1, 1 }) if (ours(j + d) && !t.cells[(size_t)(j + d)].on) m.moves.push_back({ j, j + d });
    if (c.vel <= QUIET) m.goes.push_back(j);
  }
  return m;
}
void Engine::mutateHand(int i){
  Ring& t = rings[(size_t)i]; const auto M = handMoves(t); const auto& [moves, comes, goes] = M; if (!M.any()) return;
  const int n = std::min(t.n, (int)STEPS_MAX);
  auto one = [&](size_t of){ return (size_t)std::floor(grand() * (double)of); };
  if (!moves.empty() && (grand() < 0.5 || (comes.empty() && goes.empty()))){ const auto m = moves[one(moves.size())]; std::swap(t.cells[(size_t)m.first], t.cells[(size_t)m.second]); }   // (all of the hit goes with it)
  else if (!goes.empty() && (comes.empty() || grand() < 0.5)) t.cells[(size_t)goes[one(goes.size())]].on = false;
  else {
    const int j = comes[one(comes.size())]; Cell& c = t.cells[(size_t)j]; int from = j; while (from > 0 && !t.cells[(size_t)from].on) from--;
    if (!t.cells[(size_t)from].on) for (from = j; from < n - 1 && !t.cells[(size_t)from].on;) from++;
    const int deg = t.cells[(size_t)from].deg; c = Cell(); c.on = true; c.deg = deg; c.vel = 38 + 2 * (int)std::floor(grand() * 10);   // (quiet: 38 to 56, on the note before it)
  }
  refreshPat(t);
}

static double lfoWave(const std::string& w, double p){
  if (w == "sin") return std::sin(p * 2 * M_PI);
  if (w == "tri") return 1 - 4 * std::abs(std::fmod(p + 0.25, 1.0) - 0.5);
  if (w == "saw") return 2 * std::fmod(p, 1.0) - 1;
  if (w == "sqr") return std::fmod(p, 1.0) < 0.5 ? 1 : -1;
  return 0;
}

void Engine::run(double until, std::vector<NoteEvent>& notes, std::vector<CcEvent>& ccs){
  if (handAt >= 0) motionFollow(stepAt(handAt));
  while (nextTime_ < until){
    if (stepClock){ const double p = stepClock(stepCount_); if (p >= 0) nextTime_ = p; }   // each step on the outside clock's tick
    stepHist_[(size_t)(stepCount_ % STEP_HIST)] = nextTime_;
    flushLater(nextTime_, notes);
    if (stepCount_ % 4 == 0) motionKeep();   // (before anything takes a ring to another block)
    if (stepCount_ % 16 == 8) halfBar();
    if (stepCount_ % 16 == 0){
      dvBar(stepCount_ / 16);   // before anything in the bar draws
      const int loads = slotLoads_;
      songTick();
      if (pendingSlot >= 0){ int k = pendingSlot; pendingSlot = -1; const int had = slotLoads_; loadSlot(k); if (queueLetsGo && slotLoads_ != had) for (auto& t : rings) t.solo = false; }
      if (slotLoads_ != loads){ landedSlot = lastSlot_; landedAt = notes.size(); blocksAgain_ = true; }
      if (pendingScene >= 0) applyScene(pendingScene);
    }
    if (stepCount_ % 4 == 0) landWaiting();
    if (stepCount_ % 16 == 0) pieceTick();
    if (stepCount_ % 16 == 12) wander();
    motionTick();
    { const int in = stepCount_ % 16; const Section* w = piece.on && pieceRow_ >= 0 && pieceRow_ < (int)piece.rows.size() ? &piece.rows[(size_t)pieceRow_] : nullptr;
      pieceFill_ = w && w->f > 0 && pieceBar_ == w->b - 1 && pieceTime_ >= w->times - 1 && in >= 16 - w->f; doneStep(in); }
    const double stepDur = 60.0 / bpm / 4.0;
    if (bpm != clkBpm_){ clkAt_ = nextTime_; clkBeat_ = stepCount_ / 4.0; clkBpm_ = bpm; }   // setBpm while playing: modClock
    if (evolving && !frozen && !(dvOn_ && dejaVu >= 0.5) && stepCount_ > 0 && stepCount_ % (16 * evolveBars) == 0){   // a locked deja vu loop holds Evolve
      const std::vector<int> ids = evolvable();
      if (!ids.empty() && evolveKeeps && !evBaseThere()) evolveBase();   // (on since before this pattern: how it was before the first change)
      if (!ids.empty()){ const int i = ids[(size_t)std::floor(grand() * ids.size())]; if (rings[(size_t)i].mode == Mode::Euclid) mutate(i); else mutateHand(i); evolvedRing = i; evolves++; }
    }
    const bool arcOn = harm.arc.on;
    arcNow_ = arcAt(stepCount_);
    if (arcOn) globals["arc"] = arcNow_;
    std::set<int> capFor; for (const auto& x : rings) if (x.mode == Mode::Reply) capFor.insert(x.rp.src);   // rings someone answers
    for (int i = 0; i < (int)rings.size(); i++){
      Ring& t = rings[i];
      if (t.mode == Mode::Reply){ if (dvOn_) dvStep(i, (stepCount_ % 16) * 4); replyStep(i, stepDur, capFor.count(i) > 0, notes); continue; }
      const double spd = t.spd ? t.spd : 1, rDur = stepDur / spd, p0 = stepCount_ * spd;
      for (int64_t k = (int64_t)std::ceil(p0 - 1e-9); k < p0 + spd - 1e-9; k++){
        if (dvOn_) dvStep(i, (stepCount_ % 16) * 4 + (int)(k - (int64_t)std::ceil(p0 - 1e-9)));
        const double frac = (k - p0) / spd; const int s = ringPos(t, k); const double at0 = nextTime_ + frac * stepDur;
        if (t.mode == Mode::Stoch && !frozen && !t.so.f && k >= t.n && t.so.c > 0 && grand() < t.so.c){ stochDraw(t, s); refreshPat(t); }
        if (t.mode == Mode::Turing && !frozen && k >= t.n && turingStep(t, s)) refreshPat(t);
        if (t.mode == Mode::Life && !frozen && k >= t.n && k % (t.dir == Dir::Png && t.n > 1 ? 2 * t.n - 2 : t.n) == 0){ lifeGen(t, ringLoop(t, k)); refreshPat(t); }
        if (t.mode == Mode::Chaos && !frozen && k % (t.dir == Dir::Png && t.n > 1 ? 2 * t.n - 2 : t.n) == 0) chaosNext(t);   // the first time round too (a Deja vu loop from the top is exact)
        const int hi = t.hn; double off, vm, offR, vmR; feel(t, k, off, vm, &offR, &vmR);
        std::array<double, QN> Q{}; std::array<bool, QN> qh{};
        bool anyQ = seqMods(i, at0, s, rDur, hi, Q, qh);
        if (arcOn && harm.arc.den > 0){ anyQ = true; Q[QCH] = (qh[QCH] ? Q[QCH] : 0) - (1 - arcNow_) * harm.arc.den; qh[QCH] = true; }
        if (t.mode == Mode::Map){ if ((int)t.sq.size() < STEPS_MAX) t.sq.resize(STEPS_MAX); t.sq[s] = mapStep(t, s, anyQ ? &Q : nullptr, true); }
        const double nud = t.mode == Mode::Grid || t.cells[s].pin > 0 ? t.cells[s].nd : 0;   // the step's own timing
        const double base = at0 + (off + nud + (anyQ && Q[QTM] ? clampd(Q[QTM], -1, 1) * 0.5 : 0)) * rDur;
        std::vector<bool> savedPat;
        if (anyQ && (Q[QK] || Q[QR]) && t.mode == Mode::Euclid){   // qPattern: Euclid's hits and rotation moved by routes
          const int n = t.n, kk = clampi((int)jsRound(t.k + Q[QK] * n), 0, n), rr = ((((int)jsRound(t.r + Q[QR] * n)) % n) + n) % n;
          savedPat = t.pat; t.pat = euclidPattern(kk, n, rr);
        }
        const int lineAt = lineOn(t) ? lineIndex(t, k) : -1;
        auto evs = eventsFor(i, s, stepCount_, k);
        if (!savedPat.empty()) t.pat = savedPat;
        if (i < MAX_RINGS && s < STEPS_MAX){   // what it played, for Keep that
          heardPrev_[(size_t)i][(size_t)s] = heard_[(size_t)i][(size_t)s];
          Heard& h = heard_[(size_t)i][(size_t)s]; h.id = t.id; h.k = k; h.on = !evs.empty(); h.at = base;
          if (h.on){ h.vel = evVel_; h.deg = evDeg_; h.vm = vmR; h.nd = clampd(offR, -0.5, 0.5);
            h.rat = t.own[LANE_REP].n > 0 ? clampi((int)jsRound(laneAt(t.own[LANE_REP], k)), 1, 8) : 1; h.gt = t.own[LANE_GATE].n > 0 ? std::max(0.0, laneAt(t.own[LANE_GATE], k)) : 0; }
        }
        if (anyQ && !evs.empty()){   // seqApply: fewer by chance, louder or softer, moved in pitch, repeated, longer or shorter
          bool drop = false;
          if (qh[QCH]){ double p = clampd(1 + Q[QCH], 0, 1); if (p < 1 && grand() >= p) drop = true; }
          if (drop) evs.clear();
          else {
            const int dn = (int)jsRound(Q[QNT] * 24) + 12 * (int)jsRound(Q[QOC] * 2), dv = (int)jsRound(Q[QVEL] * 127);
            const double gl = qh[QGL] ? std::pow(2.0, Q[QGL] * 3) : 1;
            for (auto& e : evs){ if (dv) e.vel = clampi(e.vel + dv, 1, 127); if (dn) e.note = clampi(e.note + dn, 0, 127); if (gl != 1) e.gl = gl; }
            const int rp = (int)jsRound(clampd(Q[QRP], 0, 1) * 3);
            if (rp > 0){
              std::vector<Ev> more;
              for (auto& e : evs){ if (e.div != 1 || e.frac) continue; e.div = rp + 1;
                for (int j = 1; j <= rp; j++){ Ev c = e; c.frac = (double)j / (rp + 1); c.vel = clampi((int)jsRound(e.vel * (1 - 0.12 * j)), 1, 127); more.push_back(c); } }
              evs.insert(evs.end(), more.begin(), more.end());
            }
          }
        }
        const int tr = transpose + songKey_;
        if (tr) for (auto& e : evs) if (e.pitched) e.note = clampi(e.note + tr, 0, 127);
        if (!evs.empty()) t.hn = hi + 1;
        if (lineAt >= 0 && t.line.waits && !evs.empty()) run_.line[t.id] = (lineAt + 1) % clampi(t.line.n, 1, LANE_MAX);   // the next hit, the next note
        for (auto& e : evs){
          if (vm != 1) e.vel = clampi((int)jsRound(e.vel * vm), 1, 127);
          if (t.ac > 0) e.vel = clampi((int)jsRound(e.vel * accentGain(t.ac, metricWeights(t.n)[(size_t)clampi(s, 0, t.n - 1)])), 1, 127);
          double gate = 0;   // stepGate(): the step's gate in ring steps, a tie runs to the next note
          if (t.mode == Mode::Grid){
            const Cell& c = t.cells[s];
            if (c.gt > 0) gate = c.gt;
            else if (c.gt < 0){ bool back = t.dir == Dir::Rev; gate = t.n;
              for (int d = 1; d <= t.n; d++){ const Cell& x = t.cells[(((back ? s - d : s + d) % t.n) + t.n) % t.n]; if (x.on){ gate = d; break; } } }
          }
          if (t.own[LANE_GATE].n > 0) if (const double lg = laneAt(t.own[LANE_GATE], k); lg > 0) gate = lg;
          if (gate && e.div == 1) e.len = gate * rDur;
          const double grp = base + e.frac * rDur, at = grp + e.off, dur = (e.len ? e.len : rDur / e.div) * (e.gl ? e.gl : 1);
          NoteEvent ne; ne.ring = i; ne.ch = t.ch; ne.note = e.note; ne.vel = e.vel; ne.at = at; ne.dur = dur; ne.hasLen = e.len != 0; ne.gs = stepCount_;
          ne.atStep = stepCount_ + (at - nextTime_) / stepDur; ne.durStep = dur / stepDur;
          ne.gain = e.gain; ne.pitched = e.pitched; ne.grp = grp; ne.hi = hi; ne.rd = rDur; ne.step = s; ne.line = lineAt;
          if (true){ const Cell& c = t.cells[s]; ne.la = c.ma >= 0 ? c.ma : 0; ne.lb = c.mb >= 0 ? c.mb : 0; if (t.mode == Mode::Grid) ne.pl = c.pl; }
          ne.q = q_;
          if (capFor.count(i)) capture(i, at, stepDur, ne.note, ne.vel, dur, ne.hasLen);
          if (e.frac >= 1) later_.push_back(Later{ i, t.id, at, ne });
          else fire(i, ne, notes);
        }
        if (midiOut && !hushed(t) && t.mode == Mode::Grid && t.cells[s].lock >= 0 && flowOk(t.cells[s])){
          CcEvent c; c.ring = i; c.ch = t.ch; c.cc = t.cc; c.value = t.cells[s].lock; c.force = true; c.at = base; c.atStep = stepCount_ + (base - nextTime_) / stepDur; ccs.push_back(c);
        }
      }
      if (midiOut && !hushed(t)){
        const Lfo& L = t.lfo;
        if (L.w != "off"){
          int sub = L.w == "rnd" ? 1 : std::max(1, (int)std::floor(stepDur * 1000 / 30));
          for (int k = 0; k < sub; k++){
            double ph = ((stepCount_ + (double)k / sub) * 0.25) / L.r;
            double w = L.w == "rnd" ? lfoRng_.next() * 2 - 1 : lfoWave(L.w, std::fmod(ph, 1.0));   // the web app's random LFO isn't seeded either
            CcEvent c; c.ring = i; c.ch = t.ch; c.cc = t.cc; c.value = 64 + 63 * L.d * w; c.at = nextTime_ + (double)k / sub * stepDur;
            c.atStep = stepCount_ + (double)k / sub; ccs.push_back(c);
          }
        }
      }
    }
    nextTime_ += stepDur; stepCount_++;
  }
}

// ---------- deja vu ----------
void Engine::dvBar(int bar){
  const double dv = clampd(dejaVu, 0, 1);
  if (dv <= 1e-9){ dvOn_ = false; return; }
  const int N = clampi(dejaLen, 1, 16);
  if (!dvOn_){   // turned on: the loop starts on this bar, its seeds drawn from the run's own dice (a kept run repeats)
    dvOn_ = true; dvStart_ = bar; dvFresh_.seed((uint32_t)(rng_.next() * 4294967296.0)); dvHas_.fill(false); dvSnapOk_ = false;
  }
  const int pos = ((bar - dvStart_) % N + N) % N; dvPos_ = pos;
  const bool locked = dv >= 0.5 - 1e-9;
  int slot = pos;
  if (!locked){
    const double q = (1 - 2 * dv) * (1 - 2 * dv);   // how often the bar is new (its seed drawn again)
    if (!dvHas_[(size_t)pos] || dvFresh_.next() < q){ dvSeed_[(size_t)pos] = (uint32_t)(dvFresh_.next() * 4294967296.0); dvHas_[(size_t)pos] = true; }
    dvMut_ = (1 - 2 * dv) * 0.35;                   // and how many single draws of a bar that came back are new
  } else {
    const double sh = (dv - 0.5) * 2;               // past the middle: another bar of the loop instead, more and more often
    if (sh > 1e-9 && dvFresh_.next() < sh){        // (once the loop has been round once: its bars are what's shuffled)
      const int pick = clampi((int)std::floor(dvFresh_.next() * N), 0, N - 1);
      if (dvSnapOk_ && dvHas_[(size_t)pick] && dvState_[(size_t)pick].ok && dvState_[(size_t)pos].ok) slot = pick;
    }
    if (!dvHas_[(size_t)slot]){ dvSeed_[(size_t)slot] = (uint32_t)(dvFresh_.next() * 4294967296.0); dvHas_[(size_t)slot] = true; }
    dvMut_ = 0;
  }
  // each bar begins as that bar of the loop began: kept while it isn't locked, put back while it is (an edit, or a
  // ring changed from outside, and the loop starts again from what's there)
  if (!dvSnapOk_){ for (auto& x : dvState_) x.ok = false; dvSnapOk_ = true; }
  if (!locked) dvSnapshot(pos);
  else if (dvState_[(size_t)slot].ok) dvRestore(slot);
  else dvSnapshot(pos);
  dvSlot_ = slot; dvReplay_.seed(dvSeed_[(size_t)slot]);
}
void Engine::dvSnapshot(int slot){
  DvState& D = dvState_[(size_t)slot];
  D.rings.clear(); for (const auto& t : rings) D.rings.push_back(DvRing{ t.id, t.sq, t.tu.b, t.ca.row, t.hn, t.lg.x, t.lg.carry });
  D.acc = run_.acc; D.imp = run_.imp; D.hits = run_.hits; D.line = run_.line; D.pre = run_.pre; D.ok = true;
}
void Engine::dvRestore(int slot){
  const DvState& D = dvState_[(size_t)slot];
  for (auto& t : rings) for (const auto& s : D.rings) if (s.id == t.id){
    t.sq = s.sq; t.tu.b = s.tu; t.ca.row = s.row; t.hn = s.hn; t.lg.x = s.lx; t.lg.carry = s.lc; refreshPat(t); break;
  }
  run_.acc = D.acc; run_.imp = D.imp; run_.hits = D.hits; run_.line = D.line; run_.pre = D.pre;
}

// ---------- song ----------
int Engine::songNext(int i){
  if (song.shuffle && songRow_ >= 0){
    std::vector<int> c; for (int k = 0; k < (int)song.rows.size(); k++) if (k != songRow_ && hasSlot(song.rows[k].p)) c.push_back(k);
    if (!c.empty()) return c[(size_t)std::floor(grand() * c.size())];
  }
  int n = (int)song.rows.size();
  for (int k = 0; k < n; k++){
    int j = i + k; if (j >= n && !song.loop) return -1;
    const SongRow& r = song.rows[j % n]; if (hasSlot(r.p)) return j % n;
  }
  return -1;
}
void Engine::songTick(){
  if (!song.on || song.rows.empty()) return;
  if (songRow_ >= (int)song.rows.size()) songRow_ = -1;
  if (songRow_ < 0){ int j = songNext(0); if (j < 0) return; songRow_ = j; songBar_ = 0; songKey_ = song.rows[j].k; loadSlot(song.rows[j].p); pendingSlot = -1; return; }
  songBar_++;
  if (songBar_ >= song.rows[songRow_].b){
    int j = songNext(songRow_ + 1);
    if (j < 0){ songBar_ = song.rows[songRow_].b - 1; songEnded_ = true; return; }   // the end: the last part keeps playing (a host can stop)
    songRow_ = j; songBar_ = 0; songKey_ = song.rows[j].k; loadSlot(song.rows[j].p); pendingSlot = -1;
  }
}

// ---------- MIDI files ----------
static void vlq(std::vector<uint8_t>& b, uint64_t n){
  uint8_t t[10]; int k = 0; t[k++] = n & 127; n >>= 7; while (n > 0){ t[k++] = (uint8_t)(128 | (n & 127)); n >>= 7; }
  while (k) b.push_back(t[--k]);
}
using SmfEv = std::pair<int64_t, std::vector<uint8_t>>;
static void smfChunk(std::vector<uint8_t>& out, std::vector<SmfEv> ev){
  auto rank = [](const std::vector<uint8_t>& d){ return d[0] == 0xFF ? (d[1] == 0x2F ? 9 : 0) : (d[0] & 0xF0) == 0xB0 ? 1 : (d[0] & 0xF0) == 0x80 ? 2 : 3; };
  std::stable_sort(ev.begin(), ev.end(), [&](const SmfEv& a, const SmfEv& b){ return a.first != b.first ? a.first < b.first : rank(a.second) < rank(b.second); });
  std::vector<uint8_t> bytes; int64_t prev = 0;
  for (auto& [tick, d] : ev){ vlq(bytes, (uint64_t)std::max<int64_t>(0, tick - prev)); bytes.insert(bytes.end(), d.begin(), d.end()); prev = std::max(prev, tick); }
  const uint32_t n = (uint32_t)bytes.size();
  out.insert(out.end(), { 0x4D, 0x54, 0x72, 0x6B, (uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n });
  out.insert(out.end(), bytes.begin(), bytes.end());
}
std::vector<uint8_t> smfFile(const std::vector<MidiTrack>& trks, const std::vector<std::pair<int64_t, double>>& tempos, int64_t endTick){
  std::vector<uint8_t> out{ 0x4D, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 1, (uint8_t)((trks.size() + 1) >> 8), (uint8_t)(trks.size() + 1), (SMF_PPQ >> 8) & 255, SMF_PPQ & 255 };
  std::vector<SmfEv> head{ { 0, { 0xFF, 0x58, 4, 4, 2, 24, 8 } }, { endTick, { 0xFF, 0x2F, 0 } } };
  for (auto& [tick, bpm] : tempos){ const uint32_t us = (uint32_t)jsRound(60000000.0 / bpm); head.push_back({ tick, { 0xFF, 0x51, 3, (uint8_t)(us >> 16), (uint8_t)(us >> 8), (uint8_t)us } }); }
  smfChunk(out, head);
  for (auto& tr : trks){
    std::vector<uint8_t> nm(tr.name.begin(), tr.name.end()); if (nm.size() > 100) nm.resize(100);
    std::vector<SmfEv> ev; std::vector<uint8_t> meta{ 0xFF, 0x03, (uint8_t)nm.size() }; meta.insert(meta.end(), nm.begin(), nm.end());
    ev.push_back({ 0, meta }); ev.insert(ev.end(), tr.ev.begin(), tr.ev.end()); ev.push_back({ endTick, { 0xFF, 0x2F, 0 } });
    smfChunk(out, ev);
  }
  return out;
}
std::vector<uint8_t> Engine::midiFile(const std::vector<std::string>& names, int64_t seed) const {
  Engine E(*this);
  if (seed >= 0) E.start((uint32_t)seed, false, 0);   // as the web app's simRun(0, seed) leaves it
  E.run_ = Run();   // a fresh harmony run, exactly like pressing play (makeRun)
  const int stepT = SMF_PPQ / 4;
  int64_t cyc = 1;
  for (const auto& t : E.rings){ const int64_t n = std::max(1, t.n); cyc = cyc / std::gcd(cyc, n) * n; if (cyc > (int64_t)1 << 40) cyc = (int64_t)1 << 40; }
  cyc = std::min<int64_t>(std::max<int64_t>(cyc, 16), 1024);
  const double secT = E.bpm / 60 * SMF_PPQ;
  std::vector<MidiTrack> trks;
  for (int i = 0; i < (int)E.rings.size(); i++){
    MidiTrack tr; tr.name = i < (int)names.size() ? names[(size_t)i] : "Ring " + std::to_string(i + 1);
    const int ch = (E.rings[(size_t)i].ch - 1) & 15; int lastCc = -1;
    for (int64_t sIdx = 0; sIdx < cyc; sIdx++){
      const Ring& t = E.rings[(size_t)i];
      double off = 0, vm = 1; E.feel(t, sIdx, off, vm);
      const int64_t tick = std::max<int64_t>(0, sIdx * stepT + (int64_t)jsRound(off * stepT));
      const int s = (int)(sIdx % std::max(1, t.n));
      if (!t.mute){
        const Cell& c = t.cells[(size_t)s];
        if (t.mode == Mode::Grid && c.lock >= 0 && c.lock != lastCc && E.flowOk(c)){ tr.ev.push_back({ tick, { (uint8_t)(0xB0 | ch), (uint8_t)(t.cc & 127), (uint8_t)c.lock } }); lastCc = c.lock; }
        const Lfo& L = t.lfo;
        if (L.w != "off"){
          const int sub = L.w == "rnd" ? 1 : 2;
          for (int k = 0; k < sub; k++){
            const double ph = ((sIdx + (double)k / sub) * 0.25) / L.r;
            const double w = L.w == "rnd" ? E.lfoRng_.next() * 2 - 1 : lfoWave(L.w, std::fmod(ph, 1.0));
            const int v = clampi((int)jsRound(64 + 63 * L.d * w), 0, 127);
            if (v != lastCc){ tr.ev.push_back({ sIdx * stepT + (int64_t)jsRound((double)k / sub * stepT), { (uint8_t)(0xB0 | ch), (uint8_t)(t.cc & 127), (uint8_t)v } }); lastCc = v; }
          }
        }
      }
      const int64_t end = cyc * stepT;
      for (const Ev& e2 : E.eventsFor(i, s, (int)sIdx, sIdx)){
        int64_t at = tick + (int64_t)jsRound(e2.frac * stepT) + (int64_t)jsRound(e2.off * secT);
        if (at >= end) at -= end;   // a repeat or a late groove past the end comes round to the top of the loop
        const int64_t dur = std::max<int64_t>(4, std::min<int64_t>((int64_t)jsRound(stepT / e2.div * 0.5), end - at));
        tr.ev.push_back({ at, { (uint8_t)(0x90 | ch), (uint8_t)clampi(e2.note, 0, 127), (uint8_t)clampi((int)jsRound(e2.vel * vm), 1, 127) } });
        tr.ev.push_back({ at + dur, { (uint8_t)(0x80 | ch), (uint8_t)clampi(e2.note, 0, 127), 0 } });
      }
    }
    trks.push_back(std::move(tr));
  }
  return smfFile(trks, { { 0, E.bpm } }, cyc * stepT);
}

}  // namespace euclid
