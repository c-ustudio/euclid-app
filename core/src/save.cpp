// Saving Euclid's pattern state: the web app's serializePatternState / trackState / encCells / genState, so a
// pattern saved here opens the same in the web app, and the other way round.
#include <algorithm>
#include "euclid/core.h"
#include "../third_party/json.hpp"
#include <cmath>

namespace euclid {
using json = nlohmann::json;

namespace {
int pct(double v){ return (int)jsRound(v * 100); }
std::string bitStr(const std::vector<int>& b){ std::string s(STEPS_MAX, '0'); for (int j = 0; j < STEPS_MAX && j < (int)b.size(); j++) if (b[(size_t)j]) s[(size_t)j] = '1'; return s; }
json num(double v){ return std::floor(v) == v && std::fabs(v) < 1e15 ? json((int64_t)v) : json(v); }   // whole numbers as JSON integers, as JavaScript writes them

json encCells(const Ring& t){
  json out = json::array();
  for (int j = 0; j < STEPS_MAX; j++){
    const Cell& c = t.cells[(size_t)j];
    json a = json::array({ c.on ? 1 : 0, c.vel, pct(c.prob), c.rat, c.deg, c.lock < 0 ? -1 : c.lock, c.chd });
    if (!c.xs.empty()) a.push_back(c.xs); else a.push_back(0);
    bool anyPl = false; for (double v : c.pl) if (v >= 0) anyPl = true;
    json pl = nullptr; if (anyPl){ pl = json::array(); for (double v : c.pl) pl.push_back(v < 0 ? -1 : pct(v)); }
    json ln = nullptr; if (c.ma >= 0 || c.mb >= 0) ln = json::array({ c.ma < 0 ? -1 : pct(c.ma), c.mb < 0 ? -1 : pct(c.mb) });
    const bool xc = !c.cd.empty() || c.gt != 0;
    if (c.fl || c.acc || c.rw > 1 || c.rv || c.ra || anyPl || !ln.is_null() || xc){ a.push_back(c.fl); a.push_back(c.acc); a.push_back(c.rw); a.push_back(c.rv); a.push_back(c.ra); }
    if (anyPl || !ln.is_null() || xc) a.push_back(anyPl ? pl : json(0));
    if (!ln.is_null() || xc) a.push_back(ln.is_null() ? json(0) : ln);
    if (xc){ a.push_back(c.cd); a.push_back(num(c.gt)); }
    out.push_back(a);
  }
  static const json EMPTY = json::array({ 0, 100, 100, 1, 0, -1, 0, 0 });
  while ((int)out.size() > std::max(16, t.n) && out.back() == EMPTY) out.erase(out.size() - 1);   // empty steps past the end don't travel
  return out;
}
// what you pinned over a generator: a character per step ('.' the generator's, '+' yours, playing, '-' silent); null
// when nothing is (so patterns without any stay as the web app wrote them)
json encPins(const Ring& t){
  if (t.mode == Mode::Grid || t.mode == Mode::Reply) return nullptr;
  std::string s(STEPS_MAX, '.'); bool any = false;
  for (int j = 0; j < STEPS_MAX; j++){ const int p = t.cells[(size_t)j].pin; if (p){ s[(size_t)j] = p > 0 ? '+' : '-'; any = true; } }
  if (!any) return nullptr;
  while (s.size() > 16 && s.back() == '.') s.pop_back();
  return s;
}
// the steps' own timing (Keep that), in hundredths of a step; null when none has any
json encNudges(const Ring& t){
  json a = json::array(); int last = -1;
  for (int j = 0; j < STEPS_MAX; j++){ const int v = (int)jsRound(clampd(t.cells[(size_t)j].nd, -0.5, 0.5) * 100); a.push_back(v); if (v) last = j; }
  if (last < 0) return nullptr;
  a.erase(a.begin() + std::max(last + 1, std::min(16, STEPS_MAX)), a.end());
  return a;
}
json encInner(const Ring& t){   // the lanes with a length of their own and the line; null: none
  static const char* K[OWN_LANES] = { "v", "p", "x", "g" }; json o = json::object();
  for (int l = 0; l < OWN_LANES; l++) if (const InnerLane& L = t.own[(size_t)l]; L.n > 0){ json a = json::array(); for (int j = 0; j < std::min(L.n, LANE_MAX); j++) a.push_back(num(jsRound(L.a[(size_t)j] * 100) / 100)); o[K[l]] = a; }
  if (t.line.n > 0){ json a = json::array(); for (int j = 0; j < std::min(t.line.n, LANE_MAX); j++) a.push_back(t.line.a[(size_t)j]); o["n"] = a; if (!t.line.waits) o["go"] = 1; }
  return o.empty() ? json(nullptr) : o;
}
json lgJson(const Logistic& L){ return { {"c", num(L.c)}, {"d", num(L.d)}, {"o", L.o}, {"x", num(L.x0)} }; }
json modJson(const ModState& m){
  json o;
  o["lfo"] = json::array();
  for (const auto& l : m.lfo) o["lfo"].push_back({ {"w", l.w}, {"r", num(l.r)}, {"ph", num(l.ph)}, {"rt", l.rt ? 1 : 0} });
  o["env"] = { {"a", num(m.env.a)}, {"d", num(m.env.d)}, {"s", num(m.env.s)}, {"r", num(m.env.r)} };
  o["hd"] = num(m.hd);
  o["routes"] = json::array();
  for (const auto& r : m.routes){ json x = { {"s", r.s}, {"d", r.d}, {"a", num(r.a)} }; if (!r.v.empty()) x["v"] = r.v; if (r.x) x["x"] = 1; o["routes"].push_back(x); }
  o["td"] = { {"m", m.td.m}, {"r", num(m.td.r)}, {"sl", num(m.td.sl)}, {"sh", num(m.td.sh)}, {"sm", num(m.td.sm)}, {"sf", num(m.td.sf)} };
  o["mb"] = { {"r", num(m.mb.r)}, {"sp", num(m.mb.sp)}, {"bi", num(m.mb.bi)}, {"st", num(m.mb.st)}, {"dj", num(m.mb.dj)}, {"ln", m.mb.ln}, {"tp", num(m.mb.tp)}, {"sd", m.mb.sd} };
  return o;
}
bool modIsDefault(const ModState& m){ static const json D = modJson(ModState()); return m.routes.empty() && modJson(m) == D; }
json soJson(const Stoch& s){ return { {"d", num(s.d)}, {"c", num(s.c)}, {"o", s.o}, {"w", s.w}, {"f", s.f} }; }
const char* modeName(Mode m){
  switch (m){ case Mode::Grid: return "grid"; case Mode::Stoch: return "stoch"; case Mode::Turing: return "turing"; case Mode::Map: return "map";
    case Mode::Life: return "life"; case Mode::Reply: return "reply"; case Mode::Chaos: return "chaos"; default: return "euclid"; }
}
}  // namespace

// ringPat: a ring's pattern (what a scene keeps)
static json ringPat(const Ring& t){
  json o = { {"g", modeName(t.mode)}, {"n", t.n}, {"k", t.k}, {"r", t.r}, {"pl", t.role}, {"st", t.style}, {"c", encCells(t)}, {"so", soJson(t.so)},
             {"sp", num(t.spd ? t.spd : 1)}, {"dr", t.dir == Dir::Rev ? "rev" : t.dir == Dir::Png ? "png" : t.dir == Dir::Rnd ? "rnd" : "fwd"} };
  json sq = json::array(); for (int j = 0; j < std::max(16, t.n) && j < (int)t.sq.size(); j++) sq.push_back({ t.sq[(size_t)j].on ? 1 : 0, t.sq[(size_t)j].deg, t.sq[(size_t)j].vel });
  o["sq"] = sq;
  if (t.mode == Mode::Turing) o["tu"] = { {"lk", num(t.tu.lk)}, {"d", num(t.tu.d)}, {"o", t.tu.o}, {"b", bitStr(t.tu.b)} };
  if (t.mode == Mode::Map) o["mp"] = { {"v", t.mp.v}, {"x", num(t.mp.x)}, {"y", num(t.mp.y)}, {"d", num(t.mp.d)}, {"cx", num(t.mp.cx)}, {"f", t.mp.f ? 1 : 0} };
  if (t.mode == Mode::Life) o["ca"] = { {"ru", t.ca.ru}, {"d", num(t.ca.d)}, {"rs", t.ca.rs}, {"sd", bitStr(t.ca.sd)} };
  if (t.mode == Mode::Reply) o["rp"] = { {"src", t.rp.src}, {"lag", t.rp.lag}, {"fx", t.rp.fx}, {"tr", t.rp.tr} };
  if (t.mode == Mode::Chaos) o["lg"] = lgJson(t.lg);
  if (t.im) o["im"] = num(t.im);
  if (json pn = encPins(t); !pn.is_null()) o["pin"] = pn;
  if (json nd = encNudges(t); !nd.is_null()) o["nd"] = nd;
  if (json in = encInner(t); !in.is_null()) o["ri"] = in;
  return o;
}
void Engine::captureScene(int idx, bool mutes){
  if (idx < 0 || idx > 1 || usesParts) return;
  auto sc = std::make_shared<json>(json::array());
  for (const Ring& t : rings){ sc->push_back(ringPat(t)); if (mutes) sc->back()["mu"] = t.mute ? 1 : 0; }
  scenes_[(size_t)idx] = std::shared_ptr<const void>(sc, sc.get());
  activeScene = idx; pendingScene = -1;   // as holding the scene button does
}
// a part as it's saved: a scene, and what a scene leaves out (the octave, the scale, the accents)
json motionJson(const std::shared_ptr<const Motion>& m){
  json a = json::array(); if (m) for (int l = 0; l < MOTION_LANES; l++){ const auto& L = m->l[(size_t)l]; if (L.p.empty()) continue; json p = json::array(); for (const auto& x : L.p){ p.push_back((int)x.at); p.push_back((int)x.v); } a.push_back({ l, L.bars, p }); } return a;
}
json partJson(const std::vector<Ring>& rings, uint32_t mutes){
  json a = json::array(); int at = 0; for (const Ring& t : rings){ json o = ringPat(t); o["mu"] = (int)((mutes >> at++) & 1u); o["oc"] = t.oct; o["sc"] = t.scale; o["rt"] = t.root; o["ac"] = num(t.ac); if (t.mo) o["mo"] = motionJson(t.mo); a.push_back(o); } return a;
}
// Random (varyRing / randomPerform): Math.random in the web app, a seed here
bool Engine::randomPerform(uint32_t seed){
  bool any = false; for (const auto& t : rings) if (!t.mute) any = true;
  if (!any) return false;
  Rng R; R.seed(seed ? seed : 0x9e3779b9u);
  auto rnd = [&](int a, int b){ return a + (int)std::floor(R.next() * (b - a + 1)); };
  auto h = std::make_shared<json>(json::array());
  for (const auto& t : rings) h->push_back(t.mute ? json(nullptr) : ringPat(t));
  rpHist_.push_back(Shake{ std::shared_ptr<const void>(h, h.get()) });
  if (rpHist_.size() > 16) rpHist_.erase(rpHist_.begin() + (rpHist_.front().h == evBase_ ? 1 : 0));   // (how it was when Evolve was turned on: kept however many shakes there are)
  static const double KR[8][2] = { {0.15, 0.35}, {0.1, 0.3}, {0.4, 0.8}, {0.25, 0.6}, {0.15, 0.45}, {0.1, 0.35}, {0.1, 0.3}, {0.05, 0.15} };
  static const int VELS[3] = { 60, 100, 127 };
  static const char* FX[5] = { "echo", "oct", "mirror", "rev", "thin" };
  for (int i = 0; i < (int)rings.size(); i++){
    Ring& t = rings[(size_t)i]; if (t.mute) continue;
    if (t.mode == Mode::Stoch){ t.sq.assign(STEPS_MAX, SqStep()); for (int j = 0; j < STEPS_MAX; j++) stochDraw(t, j); }
    else if (t.mode == Mode::Turing){ for (int k = 0; k < 3; k++){ const int j = (int)std::floor(R.next() * t.n); if ((int)t.tu.b.size() > j) t.tu.b[(size_t)j] ^= 1; } }
    else if (t.mode == Mode::Life){ lifeSeed(t); t.ca.row.clear(); }
    else if (t.mode == Mode::Map){
      t.mp.x = clampd(jsRound((t.mp.x + (R.next() - 0.5) * 0.3) * 20) / 20, 0, 1); t.mp.y = clampd(jsRound((t.mp.y + (R.next() - 0.5) * 0.3) * 20) / 20, 0, 1);
    } else if (t.mode == Mode::Reply) t.rp.fx = FX[(int)std::floor(R.next() * 5)];
    else if (t.mode == Mode::Chaos){ t.lg.c = clampd(jsRound((t.lg.c + (R.next() - 0.5) * 0.3) * 20) / 20, 0, 1); t.lg.x0 = 0.05 + R.next() * 0.9; t.lg.x = -1; }
    else if (t.mode == Mode::Grid){
      const int n = t.n, flips = 1 + (int)std::floor(R.next() * 3);
      for (int k = 0; k < flips; k++){
        const int j = (int)std::floor(R.next() * n); if (i == 0 && j == 0) continue;   // the kick keeps the one
        Cell& c = t.cells[(size_t)j]; c.on = !c.on; if (c.on) c.vel = VELS[rnd(0, 2)];
      }
      if (t.role == "note" && t.scale != "off")
        for (int j = 0; j < n; j++){ Cell& c = t.cells[(size_t)j]; if (c.on && R.next() < 0.35) c.deg = clampi(c.deg + (R.next() < 0.5 ? -1 : 1) * rnd(1, 2), 0, DEG_MAX); }
      const int j = (int)std::floor(R.next() * n); Cell& c = t.cells[(size_t)j];
      if (c.on && R.next() < 0.3){ static const int RA[3] = { 2, 3, 4 }; c.rat = RA[rnd(0, 2)]; }
    } else {
      const double* rg = KR[i % 8]; const int k0 = t.k, r0 = t.r;
      if (R.next() < 0.6) t.k = clampi((int)jsRound(t.n * (rg[0] + R.next() * (rg[1] - rg[0]))), 1, t.n);
      if (i != 0 && (R.next() < 0.7 || t.k == k0)) t.r = rnd(0, t.n - 1);
      if (t.k == k0 && t.r == r0) t.k = clampi(t.k + (t.k < t.n ? 1 : -1), 1, t.n);
    }
    refreshPat(t);
  }
  return true;
}
static bool samePats(const std::vector<Ring>& rings, const json& h, uint32_t gone){
  for (size_t i = 0; i < h.size() && i < rings.size(); i++) if (!h[i].is_null() && !((gone >> i) & 1u) && ringPat(rings[i]) != h[i]) return false;
  return true;
}
bool Engine::evBaseThere() const { return evBase_ && std::any_of(rpHist_.begin(), rpHist_.end(), [this](const Shake& s){ return s.h == evBase_; }); }
void Engine::evBaseGone(){ if (evBase_) rpHist_.erase(std::remove_if(rpHist_.begin(), rpHist_.end(), [this](const Shake& s){ return s.h == evBase_; }), rpHist_.end()); }
void Engine::evolveBase(){
  if (!evolveKeeps) return;
  evBaseGone();
  auto h = std::make_shared<json>(json::array()); for (const auto& t : rings) h->push_back(ringPat(t));
  evBase_ = std::shared_ptr<const void>(h, h.get()); rpHist_.push_back(Shake{ evBase_ });
}
bool Engine::randomBack(){
  if (rpHist_.empty()) return false;
  const uint32_t gone = rpHist_.back().gone;   // (a ring on another block since then stays as it is)
  if (evBase_ && rpHist_.back().h == evBase_){   // the shakes since Evolve was turned on are all taken back: how it was then
    const auto b = evBase_; const json& h = *static_cast<const json*>(b.get()); const bool there = samePats(rings, h, gone);
    if (!evolving || there){ rpHist_.pop_back(); evBase_.reset(); }   // (still on: it stays, to come back to again. Already there: the shakes from before it)
    if (!there){ for (size_t i = 0; i < h.size() && i < rings.size(); i++) if (!((gone >> i) & 1u)) setRingPat(rings[i], &h[i]); return true; }
    const bool more = !rpHist_.empty() && randomBack(); if (evolving) evolveBase(); return more;
  }
  auto p = rpHist_.back(); rpHist_.pop_back();
  const json& h = *static_cast<const json*>(p.h.get()); bool any = !gone;
  for (size_t i = 0; i < h.size() && i < rings.size(); i++) if (!h[i].is_null() && !((gone >> i) & 1u)){ setRingPat(rings[i], &h[i]); any = true; }
  return any || randomBack();   // (none of its rings is there any more: the one before it)
}

// the harmony, as it's saved (and kept with each part)
json harmJson(const Harmony& harm){
  json h = { {"root", harm.root}, {"scale", harm.scale}, {"k", harm.k}, {"n", harm.n}, {"tension", num(harm.tension)}, {"colour", num(harm.colour)},
             {"loop", harm.loop}, {"strum", harm.strum}, {"cap", harm.cap}, {"seed", harm.seed}, {"md", harm.md}, {"pd", harm.pd} };
  if (harm.fixed.empty()) h["fixed"] = nullptr;
  else { json f = json::array();
    for (const Chord& c : harm.fixed){
      if (c.deg < 0){ json o = { {"deg", -1}, {"r", c.r}, {"q", c.q}, {"sev", c.sev}, {"nine", c.nine}, {"sus", false}, {"borrow", false}, {"iv", c.iv} }; if (c.bs >= 0) o["bs"] = c.bs; f.push_back(o); }
      else f.push_back({ {"deg", c.deg}, {"sev", c.sev}, {"nine", c.nine}, {"sus", c.sus}, {"borrow", c.borrow} });
    }
    h["fixed"] = f; }
  const Arc& A = harm.arc; const Arc D;
  const bool arcDefault = !A.on && A.len == D.len && A.sh == D.sh && A.ten == D.ten && A.col == D.col && A.den == D.den;
  h["arc"] = arcDefault ? json(nullptr) : json({ {"on", A.on ? 1 : 0}, {"len", A.len}, {"sh", A.sh}, {"ten", num(A.ten)}, {"col", num(A.col)}, {"den", num(A.den)} });
  if (harm.mo) h["mo"] = motionJson(harm.mo);
  return h;
}
std::string Engine::savePattern() const {
  json st;
  st["tracks"] = json::array();
  const bool sect = leads(); const uint32_t own = sect ? partMutes(part_) : 0; int at = 0;   // (the piece leads: its section's mutes and blocks aren't the part's. By hand it's what plays, also a mix)
  for (const Ring& now : rings){
    Ring home; const bool away = sect && from_[(size_t)at] >= 0 && parts_[(size_t)part_].r[(size_t)at]; if (away){ home = now; copyPat(home, *parts_[(size_t)part_].r[(size_t)at]); } const Ring& t = away ? home : now;
    const bool mute = sect ? ((own >> at) & 1u) != 0 : t.mute; at++;
    json o = { {"n", t.n}, {"k", t.k}, {"r", t.r}, {"mute", mute}, {"ch", t.ch}, {"note", t.note}, {"g", modeName(t.mode)},
               {"sc", t.scale}, {"rt", t.root}, {"oc", t.oct}, {"cc", t.cc}, {"lf", { {"w", t.lfo.w}, {"r", num(t.lfo.r)}, {"d", num(t.lfo.d)} }},
               {"pl", t.role}, {"st", t.style}, {"c", encCells(t)} };
    if (!t.name.empty()) o["nm"] = t.name;
    if (t.spd != 1) o["sp"] = num(t.spd);
    if (t.dir != Dir::Fwd) o["dr"] = t.dir == Dir::Rev ? "rev" : t.dir == Dir::Png ? "png" : "rnd";
    if (!modIsDefault(t.mod)) o["md"] = modJson(t.mod);
    if (t.sw) o["sw"] = t.sw;
    if (!t.gr) o["gr"] = 0;
    if (t.accR != 7 || t.accBounce){ o["ar"] = t.accR; o["am"] = t.accBounce ? 1 : 0; }
    if (t.mode == Mode::Stoch || soJson(t.so) != soJson(Stoch())) o["so"] = soJson(t.so);
    if (t.mode == Mode::Stoch){ json sq = json::array(); for (int j = 0; j < std::max(16, t.n) && j < (int)t.sq.size(); j++) sq.push_back({ t.sq[(size_t)j].on ? 1 : 0, t.sq[(size_t)j].deg, t.sq[(size_t)j].vel }); o["sq"] = sq; }
    if (t.mode == Mode::Turing) o["tu"] = { {"lk", num(t.tu.lk)}, {"d", num(t.tu.d)}, {"o", t.tu.o}, {"b", bitStr(t.tu.b)} };
    if (t.mode == Mode::Map) o["mp"] = { {"v", t.mp.v}, {"x", num(t.mp.x)}, {"y", num(t.mp.y)}, {"d", num(t.mp.d)}, {"cx", num(t.mp.cx)}, {"f", t.mp.f ? 1 : 0} };
    if (t.mode == Mode::Life) o["ca"] = { {"ru", t.ca.ru}, {"d", num(t.ca.d)}, {"rs", t.ca.rs}, {"sd", bitStr(t.ca.sd)} };
    if (t.mode == Mode::Reply) o["rp"] = { {"src", t.rp.src}, {"lag", t.rp.lag}, {"fx", t.rp.fx}, {"tr", t.rp.tr} };
    if (t.mode == Mode::Chaos) o["lg"] = lgJson(t.lg);
    if (t.im) o["im"] = num(t.im);
    if (json pn = encPins(t); !pn.is_null()) o["pin"] = pn;
    if (json nd = encNudges(t); !nd.is_null()) o["nd"] = nd;
    if (json in = encInner(t); !in.is_null()) o["ri"] = in;
    if (t.ac > 0) o["ac"] = num(jsRound(t.ac * 100) / 100);
    if (t.mo) o["mo"] = motionJson(t.mo);
    st["tracks"].push_back(o);
  }
  st["bpm"] = num(bpm);
  json sc = json::array();
  for (int i = 0; i < 2; i++) sc.push_back(scenes_[(size_t)i] ? *static_cast<const json*>(scenes_[(size_t)i].get()) : json(nullptr));
  const bool plain = usesParts && parts() == 1 && (piece.rows.empty() || (piece.rows.size() == 1 && piece.rows[0] == Section())) && piece.loop && !mixed() && self == std::array<ByItself, MAX_RINGS>();   // one part, and no song yet: the rings are it
  if (plain) sc = { nullptr, nullptr };
  st["scenes"] = sc;
  if (const int n = parts(); usesParts && !plain && n > 0){   // more than the web app knows of: beside its two scenes
    json p = { {"at", part_}, {"more", json::array()}, {"harm", json::array()} };
    for (int i = 0; i < n; i++){
      const SongPart& q = parts_[(size_t)i]; std::vector<Ring> v; uint32_t m = 0;   // each as it's kept; a ring on another part's block has that one with it, as it is now
      for (int r = 0; r < (int)rings.size() && r < MAX_RINGS; r++){ const auto& k = q.r[(size_t)r]; const bool live = from_[(size_t)r] == i && (!evolving || partTouched || ((ringsTouched_ >> r) & 1u)); v.push_back(live || !k ? rings[(size_t)r] : *k); if (!k || k->mute) m |= 1u << r; }
      if (i < 2) st["scenes"][(size_t)i] = partJson(v, m); else p["more"].push_back(partJson(v, m)); p["harm"].push_back(harmJson(*q.h));
    }
    if (n < 2) st["scenes"][1] = nullptr;
    json r = json::array();
    for (const auto& w : piece.rows){
      r.push_back({ w.p, w.b, w.k, w.m, w.f }); json& e = r.back();   // (more only where there's more to say: how often, where to and how likely, and its own blocks)
      if (const bool own = w.blocks(); own || w.times != 1 || w.road() || w.chance != 100){ for (int x : { w.times, w.then, w.to, w.chance }) e.push_back(x); if (own) for (int x : w.on) e.push_back(x); }
    }
    p["rows"] = r; if (!piece.loop) p["once"] = 1;
    if (!sect){   // LIVE: the blocks the rings are on, whose silence isn't their part's, and the key the song left
      if (from_ != NONE) p["on"] = from_; uint32_t lm = 0; for (int r = 0; r < (int)rings.size(); r++) if (((liveM_ >> r) & 1u) && from_[(size_t)r] < 0 && rings[(size_t)r].mute != keptMute(part_, r)) lm |= 1u << r; if (lm && mixed()) p["lm"] = lm; if (liveKey_) p["lk"] = liveKey_;
    }
    if (self != std::array<ByItself, MAX_RINGS>()){ json b = json::array(); for (const auto& s : self) b.push_back({ s.how, s.every, s.chance }); p["by"] = b; }
    st["parts"] = p;
  }
  st["harm"] = harmJson(harm);
  json m = { {"swing", swing}, {"gv", { {"t", grooveTpl}, {"a", (int)jsRound(grooveAmt * 100)} }} };
  json gm = json::object();
  for (const char* k : { "m1", "m2", "m3", "m4" }){ auto it = globals.find(k); gm[k] = num(it == globals.end() ? 0.0 : it->second); }
  m["gm"] = gm;
  if (keepSeed >= 0) m["sd"] = keepSeed;
  if (dejaVu > 0){ m["dv"] = num(dejaVu); m["dl"] = dejaLen; }   // only when on: the web app's own saves stay as they were
  if (evolving && evolveBars != 4) m["eb"] = evolveBars;
  if (evolving && evolveHand) m["eh"] = 1;
  if (evolving) m["ev"] = 1;                                      // (the same: only when on)
  st["mix"] = m;
  return st.dump();
}

// a name as it's kept: UTF-8 (anything else is no name), what isn't a letter or a sign is a space, one space at a time, none at the ends
std::string Engine::cleanName(const std::string& s){
  std::string o; int n = 0; bool gap = false;
  for (size_t i = 0; i < s.size() && n < NAME_LETTERS;){
    const unsigned char c = (unsigned char)s[i]; const size_t len = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
    if (!len || i + len > s.size()) return {};
    for (size_t k = 1; k < len; k++) if (((unsigned char)s[i + k] & 0xc0) != 0x80) return {};
    const unsigned char d = len > 1 ? (unsigned char)s[i + 1] : 0;
    if ((c == 0xe0 && d < 0xa0) || (c == 0xed && d > 0x9f) || (c == 0xf0 && d < 0x90) || (c == 0xf4 && d > 0x8f)) return {};
    if (c <= 0x20 || c == 0x7f || (c == 0xc2 && d <= 0xa0)) gap = n > 0;
    else { if (gap){ if (n + 1 >= NAME_LETTERS) break; o += ' '; n++; gap = false; } o.append(s, i, len); n++; }
    i += len;
  }
  return o;
}
void Engine::setName(int i, const std::string& name){
  if (i < 0 || i >= (int)rings.size()) return;
  rings[(size_t)i].name = cleanName(name); if (i < (int)startRings_.size()) startRings_[(size_t)i].name = rings[(size_t)i].name;   // (a kept run starts with the rings as they were then)
}
bool Engine::addRing(){
  if ((int)rings.size() >= MAX_RINGS) return false;
  rings.push_back(makeRing((int)rings.size()));
  if (usesParts){   // in the other parts it's there, and silent
    const size_t r = rings.size() - 1; auto x = std::make_shared<Ring>(rings[r]), y = std::make_shared<Ring>(rings[r]); x->mute = true;
    for (int i = 0; i < parts(); i++) parts_[(size_t)i].r[r] = i == part_ ? y : x;
    noRing(r);
    for (auto& w : piece.rows) if (w.m >= 0){ if (w.p != part_) w.m |= 1 << r; else w.m &= ~(1 << r); }
  }
  refreshPat(rings.back());
  return true;
}
bool Engine::removeRing(){
  if ((int)rings.size() <= 4) return false;
  rings.pop_back();
  if (usesParts){
    const size_t n = rings.size(); 
    for (int i = 0; i < parts(); i++) parts_[(size_t)i].r[n] = nullptr;
    for (auto& w : piece.rows){ if (w.m >= 0) w.m &= (1 << n) - 1; w.on[n] = (int8_t)Section::OWN; }
    noRing(n);
  }
  return true;
}

}  // namespace euclid
