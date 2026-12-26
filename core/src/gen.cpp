// The generators (src/js/12-generators.js) and the Tonnetz and Pedal harmony modes (src/js/10-harmony.js).
#include "euclid/core.h"
#include <algorithm>
#include <cmath>

namespace euclid {
namespace {
const std::vector<int>* scl(const std::string& s){
  static const std::map<std::string, std::vector<int>> S = {
    {"chr", {0,1,2,3,4,5,6,7,8,9,10,11}}, {"maj", {0,2,4,5,7,9,11}}, {"min", {0,2,3,5,7,8,10}}, {"lyd", {0,2,4,6,7,9,11}}, {"hmin", {0,2,3,5,7,8,11}},
    {"dor", {0,2,3,5,7,9,10}}, {"phr", {0,1,3,5,7,8,10}}, {"mix", {0,2,4,5,7,9,10}}, {"pmaj", {0,2,4,7,9}}, {"pmin", {0,3,5,7,10}} };
  auto it = S.find(s); return it == S.end() ? nullptr : &it->second;
}
bool minorish(const std::string& s){ return s == "min" || s == "dor" || s == "phr" || s == "hmin"; }
// our own drum map: [x][y] -> kick, snare, hats, 16 steps of how much each wants to play
struct Node { int bd[16], sd[16], hh[16]; };
const Node MAP_NODES[3][3] = {
  { { {255,0,0,30, 240,0,0,0, 250,0,0,40, 235,0,20,0}, {0,0,0,0, 60,0,0,0, 0,0,0,0, 70,0,0,10}, {20,0,200,0, 30,0,210,0, 20,0,205,0, 30,0,215,40} },
    { {255,0,0,0, 245,0,0,0, 250,0,0,0, 245,0,0,60}, {0,0,0,0, 230,0,0,0, 0,0,0,0, 235,0,0,0}, {60,30,230,40, 70,30,235,50, 60,30,230,40, 70,40,240,90} },
    { {255,0,40,0, 245,0,60,0, 250,0,40,80, 245,0,90,120}, {0,0,0,60, 220,0,0,80, 0,40,0,60, 225,0,110,140}, {180,120,220,130, 190,130,225,140, 185,125,220,150, 195,140,230,170} } },
  { { {255,0,0,0, 0,0,0,0, 30,0,200,0, 0,0,0,0}, {0,0,0,0, 0,0,0,0, 240,0,0,0, 0,0,0,40}, {40,0,150,0, 40,0,150,0, 40,0,150,0, 40,0,150,30} },
    { {255,0,0,0, 0,0,0,200, 0,0,230,0, 0,60,0,0}, {0,0,0,0, 245,0,0,0, 0,0,0,0, 240,0,0,70}, {200,40,180,40, 200,40,180,60, 200,40,180,40, 200,50,190,80} },
    { {255,0,180,0, 0,0,0,0, 0,0,230,200, 0,0,0,0}, {0,0,0,0, 240,0,0,150, 0,170,0,0, 235,0,0,160}, {210,120,200,130, 210,120,200,140, 210,130,200,130, 210,140,210,150} } },
  { { {255,0,0,0, 0,0,180,0, 0,0,220,0, 0,0,0,0}, {0,0,0,0, 240,0,0,0, 0,0,0,0, 240,0,0,0}, {0,0,170,0, 0,0,170,0, 0,0,170,0, 0,0,170,0} },
    { {255,0,0,0, 0,0,0,0, 0,0,235,0, 0,0,0,0}, {0,0,0,0, 245,0,0,0, 0,0,0,0, 245,0,0,0}, {200,60,190,60, 200,60,190,60, 200,60,190,60, 200,60,190,90} },
    { {255,0,0,220, 0,0,230,0, 0,210,0,0, 240,0,0,200}, {0,0,0,0, 245,0,0,0, 0,0,0,0, 245,0,120,0}, {150,100,220,100, 150,110,220,120, 150,100,220,110, 150,130,230,160} } } };
double mapWeight(const std::string& v, double x, double y, int j){
  const double gx = clampd(x, 0, 1) * 2, gy = clampd(y, 0, 1) * 2;
  const int i = std::min(1, (int)std::floor(gx)), k = std::min(1, (int)std::floor(gy));
  const double fx = gx - i, fy = gy - k;
  auto w = [&](int a, int b) -> double { const Node& N = MAP_NODES[a][b]; const int* arr = v == "sd" ? N.sd : v == "hh" ? N.hh : N.bd; return arr[j % 16]; };
  const double top = w(i, k) + (w(i + 1, k) - w(i, k)) * fx, bot = w(i, k + 1) + (w(i + 1, k + 1) - w(i, k + 1)) * fx;
  return top + (bot - top) * fy;
}
}  // namespace

// ----- Turing Machine -----
void Engine::turingDraw(Ring& t){ t.tu.b.assign(STEPS_MAX, 0); for (int j = 0; j < STEPS_MAX; j++) t.tu.b[j] = grand() < t.tu.d ? 1 : 0; }
void Engine::turingFill(Ring& t){
  const auto* sc = scl(t.scale); const int n = t.n, L = sc ? (int)sc->size() : 1;
  if ((int)t.tu.b.size() < STEPS_MAX) turingDraw(t);
  t.sq.assign(STEPS_MAX, SqStep());
  for (int j = 0; j < STEPS_MAX; j++){
    double v = 0; for (int i = 1; i <= 8; i++) v = v * 2 + t.tu.b[(j + i) % n];
    const int deg = sc ? std::min(DEG_MAX, (int)std::floor(v / 256 * L * t.tu.o)) : 0;
    t.sq[j] = SqStep{ j < n ? t.tu.b[j] != 0 : false, deg, 64 + (int)std::floor(v / 255 * 63) };
  }
}
bool Engine::turingStep(Ring& t, int s){
  if (t.tu.lk >= 1) return false;
  if (grand() < t.tu.lk) return false;
  t.tu.b[s] = grand() < t.tu.d ? 1 : 0;
  turingFill(t);
  return true;
}

// ----- Drum map -----
SqStep Engine::mapStep(const Ring& t, int j, const std::array<double, QN>* Q, bool chaos){
  const DrumMap& M = t.mp;
  auto g = [&](const char* k){ auto it = globals.find(k); return it == globals.end() ? 0.0 : it->second; };
  const double x = clampd((M.f ? g("xy.x") : M.x) + (Q ? (*Q)[QMX] : 0), 0, 1), y = clampd((M.f ? g("xy.y") : M.y) + (Q ? (*Q)[QMY] : 0), 0, 1);
  const double d = clampd(M.d + (Q ? (*Q)[QMD] : 0), 0, 1);
  double w = mapWeight(M.v, x, y, j);
  if (chaos && M.cx > 0) w = clampd(w + (grand() * 2 - 1) * M.cx * 110, 0, 255);
  const bool on = d > 0 && w > (1 - d) * 255;
  return SqStep{ on, 0, clampi(50 + (int)std::floor(w / 255 * 77), 1, 127) };
}

// ----- Life -----
void Engine::lifeSeed(Ring& t){ t.ca.sd.assign(STEPS_MAX, 0); for (int j = 0; j < STEPS_MAX; j++) t.ca.sd[j] = grand() < t.ca.d ? 1 : 0; }
void Engine::lifeFill(Ring& t){
  Life& C = t.ca; const int n = t.n; const auto* sc = scl(t.scale);
  if ((int)C.sd.size() < STEPS_MAX) lifeSeed(t);
  if ((int)C.row.size() < STEPS_MAX) C.row = C.sd;
  t.sq.assign(STEPS_MAX, SqStep());
  for (int j = 0; j < STEPS_MAX; j++){
    const int nb = j < n ? C.row[(j + n - 2) % n] + C.row[(j + n - 1) % n] + C.row[(j + 1) % n] + C.row[(j + 2) % n] : 0;
    t.sq[j] = SqStep{ j < n ? C.row[j] != 0 : false, sc ? std::min(DEG_MAX, nb * 2) : 0, 76 + nb * 12 };
  }
}
void Engine::lifeGen(Ring& t, int64_t pass){
  Life& C = t.ca; const int n = t.n;
  if (C.rs > 0 && pass % C.rs == 0){ lifeSeed(t); C.row = C.sd; lifeFill(t); return; }
  std::vector<int> nx(STEPS_MAX, 0);
  for (int j = 0; j < n; j++){ const int v = C.row[(j + n - 1) % n] * 4 + C.row[j] * 2 + C.row[(j + 1) % n]; nx[j] = (C.ru >> v) & 1; }
  for (int j = n; j < STEPS_MAX; j++) nx[j] = C.row[j];
  C.row = nx;
  bool any = false; for (int j = 0; j < n; j++) if (nx[j]) any = true;
  if (!any){ C.row.assign(STEPS_MAX, 0); for (int j = 0; j < STEPS_MAX; j++) C.row[j] = grand() < C.d ? 1 : 0; }
  lifeFill(t);
}

// ----- Order to chaos -----
double Engine::logisticR(double c){   // steady, then each doubling given room on the dial, then chaos
  static const double C[6] = { 0, 0.18, 0.42, 0.62, 0.74, 1.0 }, Rr[6] = { 2.85, 3.05, 3.45, 3.545, 3.5701, 4.0 };
  c = clampd(c, 0, 1); int i = 0; while (i < 4 && c >= C[i + 1]) i++;
  return Rr[i] + (Rr[i + 1] - Rr[i]) * (c - C[i]) / (C[i + 1] - C[i]);
}
const char* Engine::logisticName(double c){
  const double r = logisticR(c);
  if (r < 3) return "STEADY";
  if (r < 3.4495) return "2";
  if (r < 3.5441) return "4";
  if (r < 3.5644) return "8";
  if (r < 3.5699) return "16";
  if (r >= 3.8284 && r < 3.8415) return "3";   // the window of three, in the middle of chaos
  return "CHAOS";
}
namespace {
inline double lgStep(double r, double x){ x = r * x * (1 - x); return x <= 1e-9 || x >= 1 - 1e-9 ? 0.3141 : x; }   // never stuck on 0
inline int lgGap(double x, double d){ const int span = 1 + (int)jsRound((1 - clampd(d, 0, 1)) * 4); return 1 + std::min(span - 1, (int)std::floor(x * span)); }
}
// this time round, from where it is: a hit wherever the carry runs out (velocity and note from x), then x moves on and
// the next gap comes from it
void Engine::chaosFill(Ring& t){
  Logistic& L = t.lg; const double r = logisticR(L.c);
  if (L.x < 0){ double x = clampd(L.x0, 0.01, 0.99); for (int i = 0; i < 256; i++) x = lgStep(r, x); L.x = x; L.carry = 0; }   // settled onto where it goes
  const auto* sc = scl(t.scale); const int n = t.n, S = sc ? (int)sc->size() : 1;
  t.sq.assign(STEPS_MAX, SqStep());
  double x = L.x; int carry = L.carry;
  for (int j = 0; j < n && j < STEPS_MAX; j++){
    if (carry > 0){ carry--; continue; }
    t.sq[(size_t)j] = SqStep{ true, sc ? std::min(DEG_MAX, (int)std::floor(x * S * L.o)) : 0, clampi(56 + (int)std::floor(x * 71), 1, 127) };
    x = lgStep(r, x); carry = lgGap(x, L.d) - 1;
  }
}
void Engine::chaosNext(Ring& t){   // the next time round: where this one ended
  Logistic& L = t.lg; const double r = logisticR(L.c);
  if (L.x < 0) chaosFill(t);
  double x = L.x; int carry = L.carry;
  for (int j = 0; j < t.n; j++){ if (carry > 0){ carry--; continue; } x = lgStep(r, x); carry = lgGap(x, L.d) - 1; }
  L.x = x; L.carry = carry;
  chaosFill(t);
}

// ----- metric accents: Barlow's indispensability -----
// the metre: beats of four steps where n allows, the beats grouped by n's other factors, largest first (12: 3 x 2 x 2)
static std::vector<int> strata(int n){
  std::vector<int> low; int m = n;
  while (m % 4 == 0 && m > 4){ low.push_back(2); m /= 2; }
  if (m % 4 == 0){ low.push_back(2); low.push_back(2); m /= 4; }
  std::vector<int> f; for (int d = 2; m > 1; d++) while (m % d == 0){ f.push_back(d); m /= d; }
  std::sort(f.rbegin(), f.rend());
  f.insert(f.end(), low.begin(), low.end());
  return f;
}
// the downbeat holds the most; then each level of the metre in turn, and within a level a pulse holds as much as the
// pulse it leads into (so the step before a beat outranks the step after it): for 16, exactly Barlow's 4/4
static std::vector<double> indispensability(int n){
  std::vector<double> w((size_t)std::max(1, n), 1.0);
  if (n <= 1) return w;
  const std::vector<int> P = strata(n); std::vector<int> unit; int u = n; for (int p : P){ u /= p; unit.push_back(u); }
  std::vector<int> lvl((size_t)n, 0), psi((size_t)n, -1);
  for (int j = 1; j < n; j++) for (size_t L = 0; L < unit.size(); L++) if (j % unit[L] == 0){ lvl[(size_t)j] = (int)L + 1; break; }
  psi[0] = n - 1; int next = n - 2;
  for (int L = 1; L <= (int)P.size(); L++){
    const int uu = unit[(size_t)L - 1];
    for (;;){
      std::vector<int> ready;
      for (int j = 0; j < n; j++) if (lvl[(size_t)j] == L && psi[(size_t)j] < 0 && psi[(size_t)((j + uu) % n)] >= 0) ready.push_back(j);
      if (ready.empty()) break;
      std::sort(ready.begin(), ready.end(), [&](int a, int b){ return psi[(size_t)((a + uu) % n)] > psi[(size_t)((b + uu) % n)]; });
      for (int j : ready) psi[(size_t)j] = next--;
    }
  }
  for (int j = 0; j < n; j++) w[(size_t)j] = psi[(size_t)j] / (double)(n - 1);
  return w;
}
const std::vector<double>& Engine::metricWeights(int n){
  static const std::array<std::vector<double>, STEPS_MAX + 1> T = []{ std::array<std::vector<double>, STEPS_MAX + 1> a; for (int k = 0; k <= STEPS_MAX; k++) a[(size_t)k] = indispensability(k); return a; }();
  return T[(size_t)clampi(n, 0, STEPS_MAX)];
}

// ----- call and response -----
void Engine::capture(int i, double at, double stepDur, int note, int vel, double dur, bool len){
  const double P = stepCount_ + (at - nextTime_) / stepDur; const int bar = (int)std::floor(P / 16);
  auto& m = run_.cap[i];
  m[bar].push_back(Cap{ P - bar * 16, note, vel, dur / stepDur, len });
  for (auto it = m.begin(); it != m.end();) it = it->first < bar - 3 ? m.erase(it) : std::next(it);
}
void Engine::replyStep(int i, double stepDur, bool keep, std::vector<NoteEvent>& out){
  Ring& t = rings[i];
  if (hushed(t)) return;
  const Reply& R = t.rp; const int pos0 = stepCount_ % 16;
  auto s = run_.cap.find(R.src); if (s == run_.cap.end()) return;
  auto l = s->second.find((int)std::floor(stepCount_ / 16.0) - R.lag); if (l == s->second.end() || l->second.empty()) return;
  const std::vector<Cap> list = l->second;   // a copy: answering itself adds to the same map
  const int pivot = list[0].note;
  struct O { Cap e; double p; int note; }; std::vector<O> outs;
  for (const auto& e : list){
    const double p = R.fx == "rev" ? 15 - std::floor(e.pos) + (e.pos - std::floor(e.pos)) : e.pos;
    if ((int)std::floor(p) != pos0) continue;
    if (R.fx == "thin" && grand() < 0.5) continue;
    const int note = clampi((R.fx == "oct" ? e.note + 12 : R.fx == "mirror" ? 2 * pivot - e.note : e.note) + R.tr, 0, 127);
    outs.push_back(O{ e, p, note });
  }
  if (outs.empty()) return;
  const int hi = t.hn;
  // the Mod tab's sequencer routes and the arc apply to an answer too (seqApply)
  std::array<double, QN> Q{}; std::array<bool, QN> qh{};
  bool anyQ = seqMods(i, nextTime_, pos0, stepDur, hi, Q, qh);
  if (harm.arc.on && harm.arc.den > 0){ anyQ = true; Q[QCH] = (qh[QCH] ? Q[QCH] : 0) - (1 - arcNow_) * harm.arc.den; qh[QCH] = true; }
  struct E2 { int note, vel; double frac, div, len, gl, p, cd; };
  std::vector<E2> evs; for (const auto& o : outs) evs.push_back(E2{ o.note, o.e.vel, 0, 1, o.e.len ? o.e.dur * stepDur : 0, 0, o.p, o.e.dur });
  if (anyQ){
    bool drop = false;
    if (qh[QCH]){ const double pr = clampd(1 + Q[QCH], 0, 1); if (pr < 1 && grand() >= pr) drop = true; }
    if (drop) evs.clear();
    else {
      const int dn = (int)jsRound(Q[QNT] * 24) + 12 * (int)jsRound(Q[QOC] * 2), dv = (int)jsRound(Q[QVEL] * 127);
      const double gl = qh[QGL] ? std::pow(2.0, Q[QGL] * 3) : 1;
      for (auto& e : evs){ if (dv) e.vel = clampi(e.vel + dv, 1, 127); if (dn) e.note = clampi(e.note + dn, 0, 127); if (gl != 1) e.gl = gl; }
      const int rp = (int)jsRound(clampd(Q[QRP], 0, 1) * 3);
      if (rp > 0){
        std::vector<E2> more;
        for (auto& e : evs){ if (e.div != 1 || e.frac) continue; e.div = rp + 1;
          for (int j = 1; j <= rp; j++){ E2 c = e; c.frac = (double)j / (rp + 1); c.vel = clampi((int)jsRound(e.vel * (1 - 0.12 * j)), 1, 127); more.push_back(c); } }
        evs.insert(evs.end(), more.begin(), more.end());
      }
    }
  }
  if (evs.empty()) return;
  t.hn = hi + 1;
  const double tm = anyQ && Q[QTM] ? clampd(Q[QTM], -1, 1) * 0.5 : 0;
  for (const auto& e : evs){
    const double at = nextTime_ + (e.p - pos0 + tm + e.frac) * stepDur, dur = (e.len ? e.len : e.cd * stepDur / e.div) * (e.gl ? e.gl : 1);
    if (keep) capture(i, at, stepDur, e.note, e.vel, dur, e.len != 0);
    NoteEvent ne; ne.ring = i; ne.ch = t.ch; ne.note = e.note; ne.vel = e.vel; ne.at = at; ne.dur = dur; ne.hasLen = e.len != 0; ne.gs = stepCount_;
    ne.atStep = stepCount_ + (at - nextTime_) / stepDur; ne.durStep = dur / stepDur;
    ne.pitched = false; ne.hi = hi; ne.grp = at; ne.rd = stepDur; ne.step = t.n > 0 ? stepCount_ % t.n : 0; ne.q = q_;   // as the web app's answer notes: { pitched: false, gain: 1 }
    fire(i, ne, out);
  }
}

// ----- the arc -----
double Engine::arcAt(int step) const {
  const Arc& A = harm.arc; if (!A.on) return 0;
  const double p = std::fmod(step / 16.0, (double)A.len) / A.len;
  return A.sh == "build" ? p : A.sh == "fall" ? 1 - p : std::sin(3.14159265358979323846 * p);
}
// the bar where chord c begins (the inverse of harmChangeIndex): the arc's push on a chord depends only on where it plays
static int chordBar(const Harmony& h, int c){
  const int n = std::max(1, h.n), k = clampi(h.k, 1, n);
  std::vector<int> pos; for (int i = 0; i < n; i++) if ((((int64_t)i * k) % n) < k) pos.push_back(i);
  return (int)std::floor((double)c / k) * n + pos[((c % k) + k) % k];
}
double Engine::harmT(int c) const { return clampd(harm.tension + (harm.arc.on ? arcAt(chordBar(harm, c) * 16) * harm.arc.ten : 0), 0, 1); }
double Engine::harmC(int c) const { return clampd(harm.colour + (harm.arc.on ? arcAt(chordBar(harm, c) * 16) * harm.arc.col : 0), 0, 1); }

// ----- Tonnetz and Pedal harmony -----
Chord Engine::ownChord(int r, int q, bool sev, bool nine, int bs){
  Chord ch; ch.id = nextChordId_++; ch.deg = -1; ch.r = r; ch.q = q; ch.sev = sev; ch.nine = nine; ch.bs = bs;
  ch.iv = { r, r + (q ? 4 : 3), r + 7 };
  if (sev) ch.iv.push_back(r + (q ? 11 : 10));
  if (nine) ch.iv.push_back(r + 14);
  return ch;
}
static void nrMove(int& r, int& q, int m){
  if (m == 0){ q = 1 - q; return; }
  if (m == 1){ if (q){ r = (r + 4) % 12; q = 0; } else { r = (r + 8) % 12; q = 1; } return; }
  if (q){ r = (r + 9) % 12; q = 0; } else { r = (r + 3) % 12; q = 1; }
}
Chord Engine::harmGenNr(int c, const Chord* prev, int32_t seed, bool moveFirst){
  const double T = harmT(c), C = harmC(c);
  int r = 0, q = minorish(harm.scale) ? 0 : 1;
  if ((c > 0 || moveFirst) && prev && !prev->iv.empty()){
    r = prev->r; q = prev->q;
    const int m1 = (int)std::floor(hrand(seed, c, 1) * 3);
    nrMove(r, q, m1);
    if (hrand(seed, c, 2) < T){ int m2 = (int)std::floor(hrand(seed, c, 6) * 2); if (m2 >= m1) m2++; nrMove(r, q, m2); }
  }
  return ownChord(r, q, hrand(seed, c, 3) < C, hrand(seed, c, 4) < std::max(0.0, C - 0.45) * 1.4, -1);
}
Chord Engine::harmGenPd(int c, const Chord* prev, int32_t seed, bool moveFirst){
  static const int MAJ[8][2] = { {0, 1}, {7, 1}, {5, 1}, {2, 0}, {9, 0}, {10, 1}, {4, 0}, {3, 1} }, MIN[8][2] = { {0, 0}, {10, 1}, {8, 1}, {3, 1}, {5, 0}, {7, 0}, {1, 1}, {2, 1} };
  const double T = harmT(c), C = harmC(c);
  const int (*L)[2] = minorish(harm.scale) ? MIN : MAJ; const int bs = harm.pd == 7 ? 7 : 0, N = 8;
  int pick = 0;
  if ((c > 0 || moveFirst) && prev && !prev->iv.empty()){
    double w[8], sum = 0;
    for (int i = 0; i < N; i++){ w[i] = (prev->r == (L[i][0] + bs) % 12 && prev->q == L[i][1]) ? 0 : (1 - T) * (N - i) / N + T; sum += w[i]; }
    double x = hrand(seed, c, 1) * sum;
    for (int i = 0; i < N; i++){ if (w[i] <= 0) continue; pick = i; x -= w[i]; if (x <= 0) break; }
  }
  return ownChord((L[pick][0] + bs) % 12, L[pick][1], hrand(seed, c, 3) < C, hrand(seed, c, 4) < std::max(0.0, C - 0.45) * 1.4, bs);
}

}  // namespace euclid
