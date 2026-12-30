// The Mod tab's sources and the sequencer routes: modCore() and seqMods() in src/js/26-mod.js.
#include "euclid/core.h"
#include <cmath>

namespace euclid {
namespace {
const double PI = 3.14159265358979323846;
double hash(double k){ double s = std::sin(k * 12.9898 + 78.233) * 43758.5453; return (s - std::floor(s)) * 2 - 1; }
double h01(double k){ return (hash(k) + 1) / 2; }
bool startsWith(const std::string& s, const char* p){ return s.rfind(p, 0) == 0; }
bool uni(const std::string& s){
  static const char* U[] = { "env", "vel", "la", "lb", "m1", "m2", "m3", "m4", "xy.x", "xy.y", "flow", "t1", "t2", "t3", "t4", "mt", "arc" };
  for (auto u : U) if (s == u) return true;
  return startsWith(s, "hit:") || startsWith(s, "fol:") || startsWith(s, "cc:");
}
// Tides: a rise and a fall, curved by Shape, rounded or folded by Smoothness. 0..1
double slopeWave(const Tides& T, double p){
  const double sl = std::min(0.99, std::max(0.01, T.sl));
  double u = p < sl ? p / sl : 1 - (p - sl) / (1 - sl);
  const double sh = T.sh;
  u = sh < 0.5 ? std::pow(u, 1 + (0.5 - sh) * 6) : 1 - std::pow(1 - u, 1 + (sh - 0.5) * 6);
  const double sm = T.sm;
  if (sm < 0.5){ const double c = (1 - std::cos(PI * u)) / 2; u += (c - u) * (0.5 - sm) * 2; }
  else if (sm > 0.5){ double v = u * (1 + (sm - 0.5) * 6); v = std::fmod(v, 2.0); u = v > 1 ? 2 - v : v; }
  return u;
}
struct Note { double t0, b0, len; int32_t seed; double vel, key, rnd, la, lb; int hi; };
double slopes(const Tides& T, int k, double beat, const Note* n, double bpm){
  const double r = T.r ? T.r : 4, off = k * T.sf * 0.25;
  if (T.m == "ad" || T.m == "ar"){
    if (!n) return 0;
    const double age = (beat - n->b0) / r - off;
    if (age < 0) return 0;
    if (T.m == "ad") return age >= 1 ? 0 : slopeWave(T, age);
    const double sl = std::min(0.99, std::max(0.01, T.sl)), held = n->len * bpm / 60 / r;
    if (age < held) return age < sl ? slopeWave(T, age) : 1;
    const double top = held < sl ? slopeWave(T, held) : 1, f = (age - held) / (1 - sl);
    Tides T2 = T; T2.sl = 0.01;
    return f >= 1 ? 0 : top * slopeWave(T2, 0.01 + f * 0.99);
  }
  const double x = beat / r - off;
  return slopeWave(T, x - std::floor(x));
}
// Marbles: random voltages stepping with the clock or the ring's hits
double marbleDraw(const Marbles& B, int c, double i){
  const double dj = B.dj, sd = B.sd * 101.3; const int L = std::max(1, B.ln ? B.ln : 8);
  const bool fresh = h01(i * 7.31 + c * 0.913 + sd + 0.5) >= dj;
  const double im = std::fmod(std::fmod(i, (double)L) + L, (double)L);
  const double u = fresh ? h01(i * 3.17 + c * 17.7 + sd + 911) : h01(im * 5.03 + c * 23.1 + sd);
  const double sp = B.sp, w = 2 * u - 1, e = sp < 0.5 ? 1 + (0.5 - sp) * 8 : 1 / (1 + (sp - 0.5) * 4);
  const double sg = w > 0 ? 1 : w < 0 ? -1 : 0;
  double v = (2 * B.bi - 1) + sg * std::pow(std::fabs(w), e) * std::min(1.0, sp * 2);
  v = v < -1 ? -1 : v > 1 ? 1 : v;
  const double st = B.st;
  if (st > 0.5){ const double lv = std::max(2.0, jsRound(17 - (st - 0.5) * 30)); v = jsRound((v + 1) / 2 * (lv - 1)) / (lv - 1) * 2 - 1; }
  return v;
}
double marbles(const Marbles& B, int c, double beat, const Note* n){
  double i, f;
  if (B.r > 0){ const double x = beat / B.r; i = std::floor(x); f = x - i; }
  else { if (!n) return 0; i = n->hi >= 0 ? n->hi : jsRound(n->b0 * 4); f = std::min(1.0, (beat - n->b0) * 4); }
  if (c == 3) return h01(i * 9.7 + B.sd * 101.3 + 77) < B.tp && f < 0.5 ? 1 : 0;
  const double v = marbleDraw(B, c, i), st = B.st;
  if (st < 0.5){ const double g = (0.5 - st) * 2; if (f < g){ const double a = marbleDraw(B, c, i - 1), q = f / g; return a + (v - a) * (1 - std::cos(PI * q)) / 2; } }
  return v;
}
double lfo(const ModLfo& L, double beat, double b0, double seed){
  const double x = (L.rt ? beat - b0 : beat) / (L.r ? L.r : 4) + L.ph, n = std::floor(x), p = x - n, sd = L.rt ? seed * 7.1 : 0;
  if (L.w == "tri") return 1 - 4 * std::fabs(p - 0.5);
  if (L.w == "saw") return 1 - 2 * p;
  if (L.w == "up") return 2 * p - 1;
  if (L.w == "sqr") return p < 0.5 ? 1 : -1;
  if (L.w == "sh") return hash(n + sd);
  if (L.w == "drift"){ const double u = p * p * (3 - 2 * p), a = hash(n + sd), b = hash(n + 1 + sd); return a + (b - a) * u; }
  return std::sin(2 * PI * p);
}
double env(const ModEnv& E, double age, double len){
  if (age < 0) return 0;
  const double a = std::max(0.001, E.a), d = std::max(0.005, E.d), s = E.s, r = std::max(0.005, E.r);
  auto on = [&](double t){ return t < a ? t / a : s + (1 - s) * std::exp(-(t - a) / d * 4.6); };
  return age < len ? on(age) : on(len) * std::exp(-(age - len) / r * 4.6);
}
double hitEnv(double age, double dec){ return age < 0 ? 0 : age < 0.002 ? age / 0.002 : std::exp(-(age - 0.002) / std::max(0.01, dec) * 4.6); }
const char* Q_KEYS[QN] = { "q.k", "q.r", "q.ch", "q.vel", "q.nt", "q.oc", "q.rp", "q.tm", "q.gl", "q.mx", "q.my", "q.md" };
}  // namespace

double Engine::modSrc(const Ring& t, const std::string& id, double now, double b0, double len, int32_t seed, double vel, double rnd, double la, double lb, int hiN){
  const double beat = clkBeat_ + (now - clkAt_) * clkBpm_ / 60 + 1e-6;
  Note n{ now, b0, len, seed, vel, 0, rnd, la, lb, hiN };
  const ModState& M = t.mod;
  if (id == "lfo1") return lfo(M.lfo[0], beat, b0, seed);
  if (id == "lfo2") return lfo(M.lfo[1], beat, b0, seed);
  if (id == "env") return env(M.env, now - n.t0, n.len);
  if (id == "vel") return vel; if (id == "key") return 0; if (id == "rnd") return rnd; if (id == "la") return la; if (id == "lb") return lb;
  if (id.size() == 2 && id[0] == 't' && id[1] >= '1' && id[1] <= '4') return slopes(M.td, id[1] - '1', beat, &n, clkBpm_);
  if (id == "mx1" || id == "mx2" || id == "mx3") return marbles(M.mb, id[2] - '1', beat, &n);
  if (id == "mt") return marbles(M.mb, 3, beat, &n);
  if (startsWith(id, "hit:")){
    const int src = std::atoi(id.c_str() + 4);
    auto L = hits_.find(t.id); if (L == hits_.end()) return 0;
    auto h = L->second.find(src); if (h == L->second.end()) return 0;
    double v = 0; for (double at : h->second) if (at <= now) v = hitEnv(now - at, M.hd);
    return v;
  }
  if (id == "flow") return flowOn ? 1 : 0;
  if (id.size() == 3 && id[0] == 'm' && id[1] == 'o') return motionStep((int)(&t - rings.data()), id[2] - '0', stepCount_ + (now - nextTime_) / stepDur());
  if (id.size() == 2 && id[0] == 'm' && id[1] >= '1' && id[1] <= '4'){ auto m = globals.find(id); return clampd((m == globals.end() ? 0 : m->second) + motionStep(-1, id[1] - '1', stepCount_ + (now - nextTime_) / stepDur()), 0, 1); }
  auto g = globals.find(id); return g == globals.end() ? 0 : g->second;
}

// seqMods: the sequencer destinations read when a step is scheduled. Returns false when nothing moves them.
bool Engine::seqMods(int ri, double time, int s, double stepDur, int hi, std::array<double, QN>& Q, std::array<bool, QN>& has){
  const Ring& t = rings[ri]; q_ = SeqRead();
  bool routes = false;
  for (const auto& r : t.mod.routes) if (r.a && !r.x && r.d[0] == 'q'){ routes = true; break; }
  bool host = false; for (double v : t.hostQ) if (v){ host = true; break; }
  if (!routes && !host) return false;
  if (routes){
    const Cell* c = t.mode == Mode::Grid ? &t.cells[s] : nullptr;
    const double b0 = clkBeat_ + (time - clkAt_) * clkBpm_ / 60 + 1e-6;
    const double rnd = grand() * 2 - 1;
    const double la = c && c->ma >= 0 ? c->ma : 0, lb = c && c->mb >= 0 ? c->mb : 0;
    q_ = SeqRead{ time, rnd, la, lb };
    const int32_t seed = hi;   // note(): the seed is the hit number
    auto src = [&](const std::string& id){ return modSrc(t, id, time, b0, stepDur * 0.9, seed, 0.8, rnd, la, lb, hi); };
    for (int k = 0; k < QN; k++){
      bool any = false; for (const auto& r : t.mod.routes) if (r.d == Q_KEYS[k] && r.a && !r.x){ any = true; break; }
      if (!any) continue;
      double sum = 0;   // MC.sum
      for (const auto& r : t.mod.routes){
        if (r.d != Q_KEYS[k] || r.x || !r.a) continue;
        double v = src(r.s) * r.a;
        if (!r.v.empty()){ const double u = src(r.v); v *= uni(r.v) ? u : (u + 1) / 2; }
        sum += v;
      }
      Q[k] = sum; has[k] = true;
    }
  }
  for (int k = 0; k < QN; k++) if (t.hostQ[k]){ Q[k] += t.hostQ[k]; has[k] = true; }
  return true;
}

}  // namespace euclid

namespace euclid {
// ----- ModRuntime: MC.state() -----
void ModRuntime::setMod(const ModState& m){
  m_ = m; cr_.clear(); anyS_ = false; moSlot_.fill(-1);
  for (const auto& r : m.routes) if (r.a && !r.x){
    CR c; c.i = (int)(&r - m.routes.data()); c.d = r.d; c.a = r.a; c.s = compile(r.s); if (!r.v.empty()){ c.v = compile(r.v); c.hasV = true; }
    const bool seq = r.d[0] == 'q', step = seq && (r.d == "q.k" || r.d == "q.r" || r.d == "q.ch" || startsWith(r.d, "q.m"));
    c.when = seq ? (startsWith(r.s, "fol:") || startsWith(r.v, "fol:") ? Never : step ? SeqStep : SeqNote)   // (the sequencer hears no levels)
      : r.d[0] == 'g' ? OnMix : r.d[0] == 'k' || r.d == "s.sh" ? AtNote : Always;
    cr_.push_back(c); if (r.d[0] == 's') anyS_ = true;
  }
}
ModRuntime::Src ModRuntime::compile(const std::string& id){
  Src s; s.uni = uni(id);
  if (id == "lfo1") s.kind = S_LFO1; else if (id == "lfo2") s.kind = S_LFO2; else if (id == "env") s.kind = S_ENV;
  else if (id == "vel") s.kind = S_VEL; else if (id == "key") s.kind = S_KEY; else if (id == "rnd") s.kind = S_RND;
  else if (id == "la") s.kind = S_LA; else if (id == "lb") s.kind = S_LB;
  else if (id.size() == 2 && id[0] == 't' && id[1] >= '1' && id[1] <= '4'){ s.kind = S_T; s.arg = id[1] - '1'; }
  else if (id == "mx1" || id == "mx2" || id == "mx3"){ s.kind = S_MX; s.arg = id[2] - '1'; }
  else if (id == "mt") s.kind = S_MT;
  else if (startsWith(id, "hit:")){ s.kind = S_HIT; s.arg = std::atoi(id.c_str() + 4); if (s.arg < 0 || s.arg >= MAX_RINGS) s.arg = -1; }
  else { s.kind = S_G; s.arg = gslot(id); if (id.size() == 3 && id[0] == 'm' && id[1] == 'o' && id[2] >= '0' && id[2] < '0' + MOTION_LANES) moSlot_[(size_t)(id[2] - '0')] = s.arg; }
  return s;
}
void ModRuntime::hit(int ring, double at){
  if (ring < 0 || ring >= MAX_RINGS) return;
  auto& h = hits_[ring]; if (h.empty() || h.back() != at){ h.push_back(at); if (h.size() > 16) h.erase(h.begin()); }
}
ModNote ModRuntime::note(double at, double b0, double len, const NoteCtx& nc){
  ModNote n; n.t0 = at; n.b0 = b0; n.len = len ? len : 0.1; n.seed = nc.hi >= 0 ? nc.hi : jsRound(b0 * 64);
  n.vel = nc.vel; n.key = nc.key; n.rnd = nc.rnd; n.la = nc.la; n.lb = nc.lb; n.hi = nc.hi; n.q = nc.q; return n;
}
double ModRuntime::eval(const Src& s, const ModNote* n, double now, bool raw) const {
  const ModState& M = m_;
  switch (s.kind){
    case S_LFO1: return lfo(M.lfo[0], beat(now), n ? n->b0 : 0, n ? n->seed : 0);
    case S_LFO2: return lfo(M.lfo[1], beat(now), n ? n->b0 : 0, n ? n->seed : 0);
    case S_ENV: return n ? env(M.env, now - n->t0, n->len) : 0;
    case S_VEL: return n ? n->vel : 0;
    case S_KEY: return n ? n->key : 0;
    case S_RND: return n ? n->rnd : 0;
    case S_LA: return n ? n->la : 0;
    case S_LB: return n ? n->lb : 0;
    case S_HIT: { if (s.arg < 0) return 0; double v = 0; for (double at : hits_[s.arg]) if (at <= now) v = hitEnv(now - at, M.hd); return v; }
    case S_G: { const G& g = gv_[s.arg]; return !raw && g.hasS ? g.s : g.v; }
    default: break;
  }
  Note N{}; if (n){ N.t0 = n->t0; N.b0 = n->b0; N.len = n->len; N.seed = (int32_t)n->seed; N.vel = n->vel; N.key = n->key; N.rnd = n->rnd; N.la = n->la; N.lb = n->lb; N.hi = n->hi; }
  const Note* np = n ? &N : nullptr;
  if (s.kind == S_T) return slopes(M.td, s.arg, beat(now), np, bpm_);
  if (s.kind == S_MX) return marbles(M.mb, s.arg, beat(now), np);
  return marbles(M.mb, 3, beat(now), np);   // S_MT
}
double ModRuntime::lfoAt(int i, double now) const { return i >= 0 && i < 2 ? lfo(m_.lfo[(size_t)i], beat(now), 0, 0) : 0; }
double ModRuntime::src(const std::string& id, const ModNote* n, double now, bool raw){ return eval(compile(id), n, now, raw); }
void ModRuntime::live(const ModNote* n, double now, float* out, int max, double step) const {
  for (int k = 0; k < max; k++) out[k] = 0;
  auto as = [&](double t, bool seq){   // the note the sequencer (seqMods) and the master (masterMods) read theirs with
    ModNote q; q.t0 = t; q.b0 = beat(t); q.vel = 0.8; q.seed = jsRound(q.b0 * 64);
    if (seq && n){ q.seed = n->hi; q.hi = n->hi; q.rnd = n->q.rnd; q.la = n->q.la; q.lb = n->q.lb; }
    return q;
  };
  for (const auto& r : cr_){
    if (r.i >= max || r.when == Never) continue;
    const ModNote* w = n; ModNote q; double t = now;
    if (r.when == AtNote || r.when == SeqNote){ if (!n || (r.when == SeqNote && n->q.at < 0)) continue; t = r.when == AtNote ? n->t0 : n->q.at; }
    if (r.when == SeqStep && step >= 0) t = step;
    if (r.when == SeqNote || r.when == SeqStep || r.when == OnMix){ q = as(t, r.when != OnMix); w = &q; }
    double v = eval(r.s, w, t, true) * r.a;
    if (r.hasV){ const double u = eval(r.v, w, t, true); v *= r.v.uni ? u : (u + 1) / 2; }
    out[r.i] = (float)v;
  }
}
double ModRuntime::sum(const char* dst, const ModNote* n, double now, bool raw) const {
  double s = 0;
  for (const auto& r : cr_){
    if (r.d != dst) continue;
    double v = eval(r.s, n, now, raw) * r.a;
    if (r.hasV){ const double u = eval(r.v, n, now, raw); v *= r.v.uni ? u : (u + 1) / 2; }
    s += v;
  }
  return s;
}
}  // namespace euclid
