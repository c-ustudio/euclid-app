// Loading Euclid's saved pattern state (the JSON in the web app's slots, files and share links).
// Mirrors applyPatternState / applyTrackState / decodeCells / applyHarm / applyMix, including their
// order, since loading a stochastic ring draws the steps it doesn't have from the run's dice.
#include "euclid/core.h"
#include "../third_party/json.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <cstring>

namespace euclid {
nlohmann::json partJson(const std::vector<Ring>& rings, uint32_t mutes);   // save.cpp
using json = nlohmann::json;

namespace {
const json* get(const json& o, const char* k){ if (!o.is_object()) return nullptr; auto it = o.find(k); return it == o.end() ? nullptr : &*it; }
const json* at(const json& a, size_t i){ return a.is_array() && i < a.size() ? &a[i] : nullptr; }
// +v
double num(const json* v){
  if (!v) return NAN;
  if (v->is_null()) return 0;
  if (v->is_boolean()) return v->get<bool>() ? 1 : 0;
  if (v->is_number()) return v->get<double>();
  if (v->is_string()){ const auto& s = v->get_ref<const std::string&>(); if (s.empty()) return 0; char* e; double d = std::strtod(s.c_str(), &e); return *e ? NAN : d; }
  return NAN;
}
int ji(const json* v){ return toInt32(num(v)); }                       // v | 0
bool isNull(const json* v){ return !v || v->is_null(); }               // v == null
bool truthy(const json* v){
  if (!v || v->is_null()) return false;
  if (v->is_boolean()) return v->get<bool>();
  if (v->is_number()){ double d = v->get<double>(); return d != 0 && !std::isnan(d); }
  if (v->is_string()) return !v->get_ref<const std::string&>().empty();
  return true;
}
std::string str(const json* v){ return v && v->is_string() ? v->get<std::string>() : std::string(); }
bool strIs(const json* v, const char* s){ return v && v->is_string() && v->get_ref<const std::string&>() == s; }
template <class T> bool inList(double x, std::initializer_list<T> L){ for (T v : L) if ((double)v == x) return true; return false; }

const std::set<std::string> SCALE_KEYS = {"off","chr","maj","min","lyd","hmin","dor","phr","mix","pmaj","pmin"};
const std::set<std::string> HARM_SCALE_KEYS = {"maj","min","dor","phr","lyd","mix","hmin"};
const std::set<std::string> CONDS = {"", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1:8", "8:8", "fst", "!fst", "pre", "!pre", "nei", "!nei"};

// pin: what was pinned over the generator ('+' plays, '-' silent); without it, nothing is
void decodePins(Ring& t, const json* pn){
  const std::string s = pn && pn->is_string() ? pn->get<std::string>() : std::string();
  for (size_t j = 0; j < STEPS_MAX; j++){ const char c = j < s.size() ? s[j] : '.'; t.cells[j].pin = c == '+' ? 1 : c == '-' ? -1 : 0; }
}
// nd: the steps' own timing, hundredths of a step; without it, none
void decodeNudges(Ring& t, const json* nd){
  for (size_t j = 0; j < STEPS_MAX; j++){ const json* v = nd && nd->is_array() && j < nd->size() ? &(*nd)[j] : nullptr; const double x = v && v->is_number() ? v->get<double>() : 0; t.cells[j].nd = std::isfinite(x) ? clampd(x / 100, -0.5, 0.5) : 0; }
}
void decodeInner(Ring& t, const json* o){
  t.own = {}; t.line = NoteLine(); if (!o || !o->is_object()) return;
  static const char* K[OWN_LANES] = { "v", "p", "x", "g" }; static const double LO[OWN_LANES] = { 1, 0, 1, 0 }, HI[OWN_LANES] = { 127, 1, 8, 64 };
  auto list = [&](const char* k, double lo, double hi, auto put){ const json* a = get(*o, k); if (!a || !a->is_array()) return 0; int n = 0;
    for (size_t j = 0; j < a->size() && j < (size_t)LANE_MAX; j++, n++){ const double x = (*a)[j].is_number() ? (*a)[j].get<double>() : lo; put(j, clampd(std::isfinite(x) ? x : lo, lo, hi)); } return n; };
  for (int l = 0; l < OWN_LANES; l++){ InnerLane& L = t.own[(size_t)l]; L.n = list(K[l], LO[l], HI[l], [&](size_t j, double x){ L.a[j] = x; }); }
  t.line.n = list("n", -24, 48, [&](size_t j, double x){ t.line.a[j] = (int)jsRound(x); }); t.line.waits = !truthy(get(*o, "go"));
}
void decodeCells(Ring& t, const json* arr){
  if (!arr || !arr->is_array()) return;
  for (size_t j = arr->size(); j < STEPS_MAX; j++) t.cells[j] = Cell();   // steps a saved ring doesn't list are empty
  for (size_t j = 0; j < arr->size() && j < STEPS_MAX; j++){
    const json& cc = (*arr)[j]; if (!cc.is_array()) continue;
    Cell& c = t.cells[j];
    c.on = truthy(at(cc, 0));
    { int v = ji(at(cc, 1)); c.vel = clampi(v ? v : 100, 1, 127); }
    { const json* p = at(cc, 2); double pr = clampd(ji(p) / 100.0, 0, 1); bool zero = p && p->is_number() && p->get<double>() == 0; c.prob = pr ? pr : (zero ? 0 : 1); }
    { int v = ji(at(cc, 3)); c.rat = clampi(v ? v : 1, 1, 8); }
    c.deg = clampi(ji(at(cc, 4)), 0, DEG_MAX);
    { const json* l = at(cc, 5); c.lock = (isNull(l) || num(l) < 0) ? -1 : std::min(127, ji(l)); }
    c.chd = clampi(ji(at(cc, 6)), 0, 3);
    c.xs.clear();
    if (const json* x = at(cc, 7); x && x->is_array()){
      std::vector<int> u; for (const auto& v : *x){ int d = clampi(toInt32(num(&v)), 0, DEG_MAX); if (std::find(u.begin(), u.end(), d) == u.end()) u.push_back(d); }
      for (int d : u) if (d != c.deg && c.xs.size() < 8) c.xs.push_back(d);
    }
    c.fl = clampi(ji(at(cc, 8)), 0, 2); c.acc = clampi(ji(at(cc, 9)), -7, 7);
    { int v = ji(at(cc, 10)); c.rw = clampi(v ? v : 1, 1, 4); }
    c.rv = clampi(ji(at(cc, 11)), -1, 1); c.ra = clampi(ji(at(cc, 12)), -1, 1);
    { const json* cd = at(cc, 15); c.cd = cd && cd->is_string() && CONDS.count(cd->get<std::string>()) ? cd->get<std::string>() : ""; }
    { double g = num(at(cc, 16)); bool ok = g == -1 || g == 0.25 || g == 0.5 || (std::floor(g) == g && g >= 0 && g <= 64); c.gt = ok ? g : 0; }
    c.pl = { { -1, -1, -1, -1, -1 } };
    if (const json* pl = at(cc, 13); pl && pl->is_array()) for (int i = 0; i < 5; i++){ const double v = num(at(*pl, i)); if (std::isfinite(v) && v >= 0) c.pl[i] = clampd(v, 0, 100) / 100; }
    c.ma = c.mb = -1;
    if (const json* ln = at(cc, 14); ln && ln->is_array()){ double x = num(at(*ln, 0)), y = num(at(*ln, 1)); if (x >= 0) c.ma = clampd(x, 0, 100) / 100; if (y >= 0) c.mb = clampd(y, 0, 100) / 100; }
  }
}
bool okSrc(const std::string& id){
  static const std::set<std::string> F = {"lfo1","lfo2","env","vel","key","rnd","la","lb","m1","m2","m3","m4","xy.x","xy.y","flow","arc","t1","t2","t3","t4","mx1","mx2","mx3","mt"};
  if (F.count(id)) return true;
  if (id.size() == 3 && id[0] == 'm' && id[1] == 'o') return id[2] >= '0' && id[2] < '0' + MOTION_LANES;
  auto tail = [&](const char* p, int maxDigits) -> int { size_t L = std::strlen(p); if (id.compare(0, L, p) != 0) return -1; std::string d = id.substr(L);
    if (d.empty() || (int)d.size() > maxDigits) return -1; for (char ch : d) if (ch < '0' || ch > '9') return -1; return std::atoi(d.c_str()); };
  int h = tail("hit:", 1); if (h >= 0 && h <= 7) return true;
  int f = tail("fol:", 1); if (f >= 0 && f <= 7) return true;
  int c = tail("cc:", 3); return c >= 0 && c <= 127;
}
bool okDst(const std::string& id){
  size_t dot = id.find('.'); if (dot == std::string::npos) return false;
  std::string a = id.substr(0, dot), b = id.substr(dot + 1);
  bool head = (a.size() == 1 && std::string("skaqg").find(a[0]) != std::string::npos) || (a.size() == 2 && a[0] == 'x' && a[1] >= '1' && a[1] <= '3');
  if (!head || b.empty() || b.size() > 4) return false;
  for (char ch : b) if (ch < 'a' || ch > 'z') return false;
  return true;
}
// motion: [[lane, bars, [at, v, at, v, ...]], ...]
std::shared_ptr<const Motion> decMotion(const json* b, int lanes = MOTION_LANES){
  if (!b || !b->is_array()) return nullptr;
  auto m = std::make_shared<Motion>(); bool any = false;
  for (size_t i = 0; i < b->size() && i < 32; i++){
    const json& e = (*b)[i]; if (!e.is_array()) continue; const int l = ji(at(e, 0)); const json* p = at(e, 2); if (l < 0 || l >= lanes || isNull(at(e, 0)) || !p || !p->is_array()) continue;
    std::vector<MotionPt> v; for (size_t k = 0; k + 1 < p->size() && v.size() < 4 * (size_t)MOTION_PTS; k += 2) v.push_back({ (uint16_t)clampi(ji(at(*p, k)), 0, MOTION_ONE), (int16_t)clampi(ji(at(*p, k + 1)), -1000, 1000) });
    m->l[(size_t)l] = MotionLine::of(ji(at(e, 1)), std::move(v)); any = any || !m->l[(size_t)l].p.empty();
  }
  if (!any) return nullptr; return m;
}
ModState decModState(const json* b){
  ModState m; if (!b || !b->is_object()) return m;
  auto L = [&](const json* x, const ModLfo& df){
    if (!x || !x->is_object()) return df;
    ModLfo o; std::string w = str(get(*x, "w")); o.w = (w == "sin" || w == "tri" || w == "saw" || w == "up" || w == "sqr" || w == "sh" || w == "drift") ? w : df.w;
    double r = num(get(*x, "r")); o.r = inList(r, {128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25}) ? r : df.r;
    double ph = num(get(*x, "ph")); o.ph = clampd(ph && !std::isnan(ph) ? ph : 0, 0, 1); o.rt = truthy(get(*x, "rt"));
    return o; };
  if (const json* l = get(*b, "lfo"); l && l->is_array()){ ModLfo d0 = m.lfo[0], d1 = m.lfo[1]; m.lfo[0] = L(at(*l, 0), d0); m.lfo[1] = L(at(*l, 1), d1); }
  auto nz = [](double v, double d){ return v && !std::isnan(v) ? v : d; };
  if (const json* e = get(*b, "env"); truthy(e)){ m.env.a = clampd(nz(num(get(*e, "a")), 0.005), 0.001, 4); m.env.d = clampd(nz(num(get(*e, "d")), 0.3), 0.005, 8);
    m.env.s = clampd(nz(num(get(*e, "s")), 0), 0, 1); m.env.r = clampd(nz(num(get(*e, "r")), 0.2), 0.005, 8); }
  if (truthy(get(*b, "hd"))) m.hd = clampd(nz(num(get(*b, "hd")), 0.25), 0.02, 4);
  auto u = [&](const json* x, double d){ double v = num(x); return isNull(x) || !std::isfinite(v) ? d : clampd(v, 0, 1); };
  if (const json* T = get(*b, "td"); T && T->is_object()){
    Tides D; std::string mm = str(get(*T, "m")); m.td.m = (mm == "loop" || mm == "ad" || mm == "ar") ? mm : D.m;
    double r = num(get(*T, "r")); m.td.r = inList(r, {256.0, 128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25}) ? r : D.r;
    m.td.sl = u(get(*T, "sl"), D.sl); m.td.sh = u(get(*T, "sh"), D.sh); m.td.sm = u(get(*T, "sm"), D.sm); m.td.sf = u(get(*T, "sf"), D.sf);
  }
  if (const json* B = get(*b, "mb"); B && B->is_object()){
    Marbles D; double r = num(get(*B, "r")); m.mb.r = inList(r, {0.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25}) ? r : D.r;
    m.mb.sp = u(get(*B, "sp"), D.sp); m.mb.bi = u(get(*B, "bi"), D.bi); m.mb.st = u(get(*B, "st"), D.st); m.mb.dj = u(get(*B, "dj"), D.dj);
    double ln = num(get(*B, "ln")); m.mb.ln = inList(ln, {1, 2, 3, 4, 5, 6, 8, 12, 16}) ? (int)ln : D.ln;
    m.mb.tp = u(get(*B, "tp"), D.tp); m.mb.sd = (int)clampd(jsRound(nz(num(get(*B, "sd")), 0)), 0, 9999);
  }
  if (const json* rs = get(*b, "routes"); rs && rs->is_array()){
    for (const auto& r : *rs){
      if ((int)m.routes.size() >= 16) break;
      if (!r.is_object()) continue;
      std::string s = str(get(r, "s")), d = str(get(r, "d"));
      if (!okSrc(s) || !okDst(d)) continue;
      ModRoute o; o.s = s; o.d = d; o.a = clampd(jsRound(nz(num(get(r, "a")), 0) * 100) / 100, -1, 1);
      std::string v = str(get(r, "v")); if (truthy(get(r, "v")) && okSrc(v)) o.v = v;
      o.x = truthy(get(r, "x"));
      m.routes.push_back(o);
    }
  }
  return m;
}
Mode modeOf(const json* g){
  const std::string m = g && g->is_string() ? g->get<std::string>() : "";
  return m == "grid" ? Mode::Grid : m == "stoch" ? Mode::Stoch : m == "turing" ? Mode::Turing : m == "map" ? Mode::Map : m == "life" ? Mode::Life : m == "reply" ? Mode::Reply : m == "chaos" ? Mode::Chaos : Mode::Euclid;
}
std::vector<int> strBits(const json* v){
  std::vector<int> b; if (!v || !v->is_string()) return b;
  const auto& s = v->get_ref<const std::string&>(); if (s.size() != STEPS_MAX) return b;
  for (char c : s){ if (c != '0' && c != '1') return {}; b.push_back(c - '0'); }
  return b;
}
Arc decArc(const json* a){
  Arc A; if (!a || !a->is_object()) return A;
  auto u = [&](const char* k, double d){ const json* x = get(*a, k); double v = num(x); return isNull(x) || !std::isfinite(v) ? d : clampd(v, 0, 1); };
  A.on = truthy(get(*a, "on")); double len = num(get(*a, "len")); A.len = inList(len, {8, 16, 32, 64}) ? (int)len : 32;
  std::string sh = str(get(*a, "sh")); A.sh = (sh == "build" || sh == "arch" || sh == "fall") ? sh : "arch";
  A.ten = u("ten", 0); A.col = u("col", 0); A.den = u("den", 0);
  return A;
}
Stoch decSo(const json* o){
  Stoch d; if (!o || !o->is_object()) return d;
  auto nm = [&](const char* k, double lo, double hi, double df){ const json* v = get(*o, k); double x = num(v); return isNull(v) || !std::isfinite(x) ? df : clampd(x, lo, hi); };
  Stoch s; s.d = nm("d", 0, 1, d.d); s.c = nm("c", 0, 1, d.c); s.o = toInt32(nm("o", 1, 3, d.o));
  const json* w = get(*o, "w");
  if (w && w->is_array() && w->size() == 12) for (int i = 0; i < 12; i++) s.w[i] = clampi(toInt32(num(&(*w)[i])), 0, 4);
  else s.w = d.w;
  s.f = truthy(get(*o, "f"));
  return s;
}
}  // namespace

ModState decodeModState(const std::string& text){ const json j = json::parse(text, nullptr, false); return decModState(j.is_discarded() ? nullptr : &j); }

// the generators' settings (decGen): full = a whole ring is loaded (missing ones go back to their defaults)
void Engine::decGen(Ring& t, const void* p, bool full){
  const json& sv = *static_cast<const json*>(p);
  auto ob = [&](const char* k) -> const json* { const json* x = get(sv, k); return x && (x->is_object() || x->is_array()) ? x : nullptr; };
  auto u = [&](const json& o, const char* k, double d){ const json* x = get(o, k); double v = num(x); return isNull(x) || !std::isfinite(v) ? d : clampd(v, 0, 1); };
  if (const json* T = ob("tu")){ Turing D; t.tu.lk = u(*T, "lk", D.lk); t.tu.d = u(*T, "d", D.d); int o = ji(get(*T, "o")); t.tu.o = clampi(o ? o : 1, 1, 3); t.tu.b = strBits(get(*T, "b")); }
  else if (full) t.tu = Turing();
  if (const json* M = ob("mp")){ DrumMap D; std::string v = str(get(*M, "v")); t.mp.v = (v == "bd" || v == "sd" || v == "hh") ? v : D.v;
    t.mp.x = u(*M, "x", D.x); t.mp.y = u(*M, "y", D.y); t.mp.d = u(*M, "d", D.d); t.mp.cx = u(*M, "cx", D.cx); t.mp.f = truthy(get(*M, "f")); }
  else if (full) t.mp = DrumMap();
  if (const json* C = ob("ca")){ Life D; t.ca.ru = isNull(get(*C, "ru")) ? D.ru : clampi(ji(get(*C, "ru")), 0, 255); t.ca.d = u(*C, "d", D.d);
    double rs = num(get(*C, "rs")); t.ca.rs = inList(rs, {0, 1, 2, 4, 8, 16}) ? (int)rs : 0; t.ca.sd = strBits(get(*C, "sd")); t.ca.row.clear(); }
  else if (full) t.ca = Life();
  if (const json* P = ob("rp")){ t.rp.src = clampi(ji(get(*P, "src")), 0, MAX_RINGS - 1); t.rp.lag = num(get(*P, "lag")) == 2 ? 2 : 1;
    std::string fx = str(get(*P, "fx")); t.rp.fx = (fx == "echo" || fx == "oct" || fx == "mirror" || fx == "rev" || fx == "thin") ? fx : "echo"; t.rp.tr = clampi(ji(get(*P, "tr")), -12, 12); }
  else if (full) t.rp = Reply();
  if (const json* G = ob("lg")){ Logistic D; t.lg.c = u(*G, "c", D.c); t.lg.d = u(*G, "d", D.d); int o = ji(get(*G, "o")); t.lg.o = clampi(o ? o : 1, 1, 3);
    t.lg.x0 = clampd(u(*G, "x", D.x0), 0.01, 0.99); t.lg.x = -1; t.lg.carry = 0; }
  else if (full) t.lg = Logistic();
  if (!isNull(get(sv, "im"))){ const json* x = get(sv, "im"); double v = num(x); t.im = !std::isfinite(v) ? 0 : clampd(v, 0, 1); }
  else if (full) t.im = 0;
}

bool Engine::loadPattern(const std::string& text){
  json st = json::parse(text, nullptr, false);
  if (st.is_discarded()) return false;
  startRings_.clear();   // a new pattern: the next start is its own starting point
  rpHist_.clear();
  return applyPatternState(&st);
}
Engine::Parsed Engine::parseSlot(const std::string& text){
  if (text.empty()) return nullptr;
  auto j = std::make_shared<json>(json::parse(text, nullptr, false));
  return j->is_discarded() || !j->is_object() ? nullptr : Parsed(j, j.get());
}
void Engine::setSlot(int i, const std::string& text){ if (i >= 0 && i < 8) slotParsed_[i] = parseSlot(text); }
Engine::Parsed Engine::swapSlot(int i, Parsed p){ if (i >= 0 && i < 8) std::swap(slotParsed_[i], p); return p; }
void Engine::loadSlot(int p){ if (hasSlot(p)){ auto keep = slotParsed_[p]; if (evBase_){ evBaseGone(); evBase_.reset(); } const auto parts = slotParts[(size_t)p]; ready_ = parts.get(); applyPatternState(keep.get()); ready_ = nullptr; lastSlot_ = p; slotLoads_++; } }
bool Engine::applyPatternState(const void* parsed){
  const json& st = *static_cast<const json*>(parsed);
  if (!st.is_object()) return false;
  const json* tr = get(st, "tracks");
  if (!tr || !tr->is_array() || tr->empty()) return false;
  int want = std::min(MAX_RINGS, (int)tr->size());
  while ((int)rings.size() < want) rings.push_back(makeRing((int)rings.size()));
  while ((int)rings.size() > std::max(4, want)) rings.pop_back();
  motionOff();   // (whatever finger was on something was on another pattern's)
  for (size_t i = 0; i < tr->size() && i < rings.size(); i++){
    const json& sv = (*tr)[i]; if (!truthy(&sv)) continue;
    Ring& t = rings[i];
    // applyTrackState(), in its order
    t.n = clampi(ji(get(sv, "n")), 2, STEPS_MAX); t.k = clampi(ji(get(sv, "k")), 0, t.n);
    t.r = clampi(ji(get(sv, "r")), 0, t.n - 1);
    { const json* nm = get(sv, "nm"); t.name = nm && nm->is_string() ? cleanName(nm->get<std::string>()) : std::string(); }
    if (truthy(get(sv, "ch"))) t.ch = clampi(ji(get(sv, "ch")), 1, 16);
    if (!isNull(get(sv, "note"))) t.note = clampi(ji(get(sv, "note")), 0, 127);
    t.mode = modeOf(get(sv, "g"));
    setRole(t, str(get(sv, "pl")), str(get(sv, "st")));
    { double sw = num(get(sv, "sw")); t.sw = inList(sw, {0, 50, 54, 58, 62, 66, 70, 75}) ? (int)sw : 0; }
    { const json* g = get(sv, "gr"); t.gr = !(g && ((g->is_number() && g->get<double>() == 0) || (g->is_boolean() && !g->get<bool>()))); }
    t.accR = clampi(isNull(get(sv, "ar")) ? 7 : ji(get(sv, "ar")), 1, 14); t.accBounce = truthy(get(sv, "am"));
    t.so = decSo(get(sv, "so")); t.sq.clear();
    if (const json* sq = get(sv, "sq"); truthy(sq)){
      if (sq->is_array()) for (size_t j = 0; j < sq->size() && j < STEPS_MAX; j++){
        const json& e = (*sq)[j]; if (!e.is_array()) continue;
        int vel = ji(at(e, 2));
        t.sq.push_back(SqStep{ truthy(at(e, 0)), clampi(ji(at(e, 1)), 0, 48), clampi(vel ? vel : 100, 1, 127) });
      }
      ensureSq(t);   // with the ring's scale as it was: the web app sets the scale after this
    }
    { std::string sc = str(get(sv, "sc")); t.scale = !isNull(get(sv, "sc")) && SCALE_KEYS.count(sc) ? sc : "off"; }
    t.root = clampi(ji(get(sv, "rt")), 0, 11); t.oct = clampi(isNull(get(sv, "oc")) ? 3 : ji(get(sv, "oc")), 0, 6);
    if (!isNull(get(sv, "cc"))) t.cc = clampi(ji(get(sv, "cc")), 0, 119);
    if (const json* lf = get(sv, "lf"); truthy(lf)){
      std::string w = str(get(*lf, "w"));
      if (w == "off" || w == "sin" || w == "tri" || w == "saw" || w == "sqr" || w == "rnd") t.lfo.w = w;
      double r = num(get(*lf, "r")); if (inList(r, {32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5})) t.lfo.r = r;
      double d = num(get(*lf, "d")); t.lfo.d = clampd(d && !std::isnan(d) ? d : 0.75, 0.25, 1);
    }
    t.cells = {}; t.cellGen++; decodeCells(t, get(sv, "c")); decodePins(t, get(sv, "pin")); decodeNudges(t, get(sv, "nd")); decodeInner(t, get(sv, "ri"));
    t.mo = decMotion(get(sv, "mo"));
    { const json* a = get(sv, "ac"); const double v = num(a); t.ac = isNull(a) || !std::isfinite(v) ? 0 : clampd(v, 0, 1); }
    t.mod = decModState(get(sv, "md"));
    t.mute = truthy(get(sv, "mute"));
    { double sp = num(get(sv, "sp")); t.spd = inList(sp, {0.25, 0.5, 0.75, 1.0, 1.5, 2.0}) ? sp : 1; }
    { std::string dr = str(get(sv, "dr")); t.dir = dr == "rev" ? Dir::Rev : dr == "png" ? Dir::Png : dr == "rnd" ? Dir::Rnd : Dir::Fwd; }
    decGen(t, &sv, true);
    refreshPat(t);
  }
  if (truthy(get(st, "bpm")) && followPatternBpm){ double b = jsRound(num(get(st, "bpm"))); bpm = clampd(b && !std::isnan(b) ? b : 112, 60, 180); }
  if (const json* h = get(st, "harm"); truthy(h)) setHarm(h);
  if (usesParts) scenes_.fill(nullptr);
  if (const json* sc = get(st, "scenes"); sc && sc->is_array()){
    for (int i = 0; i < 2; i++){ const json* x = at(*sc, i); scenes_[i] = x && x->is_array() ? std::make_shared<const json>(*x) : nullptr; }
    activeScene = -1; pendingScene = -1;
  }
  readParts(get(st, "parts"));
  keepSeed = -1; dejaVu = 0; dejaLen = 4;
  if (const json* m = get(st, "mix"); m && m->is_object()){
    if (!isNull(get(*m, "swing"))) swing = clampi(ji(get(*m, "swing")), 50, 75);
    { const json* sd = get(*m, "sd"); double v = num(sd); keepSeed = !isNull(sd) && std::isfinite(v) ? (int64_t)(uint32_t)toInt32(v) : -1; }
    { const double dv = num(get(*m, "dv")); dejaVu = std::isfinite(dv) ? clampd(dv, 0, 1) : 0;
      const double dl = num(get(*m, "dl")); dejaLen = inList(dl, {1, 2, 4, 8, 16}) ? (int)dl : 4; }
    if (truthy(get(*m, "ev"))){   // a pattern that asks for Evolve turns it on (one that doesn't leaves it as it is)
      evolving = true; const double eb = num(get(*m, "eb")); evolveBars = inList(eb, {1, 2, 4, 8}) ? (int)eb : 4; evolveHand = truthy(get(*m, "eh"));
    }
    const json* gv = get(*m, "gv");
    std::string tpl = gv ? str(get(*gv, "t")) : "";
    grooveTpl = truthy(gv) && (tpl == "off" || tpl == "back" || tpl == "push" || tpl == "dilla" || tpl == "samba" || tpl == "two" || tpl == "human") ? tpl : "off";
    if (truthy(gv) && !isNull(get(*gv, "a"))){ double a = num(get(*gv, "a")); grooveAmt = clampd(a && !std::isnan(a) ? a : 0, 0, 100) / 100; }
    { const json* G = get(*m, "gm"); json empty = json::object(); const json& g = G && G->is_object() ? *G : empty;   // the macros
      for (const char* k : {"m1", "m2", "m3", "m4"}){ double v = num(get(g, k)); globals[k] = clampd(v && !std::isnan(v) ? v : 0, 0, 1); } }
  }
  return true;
}

// the harmony from its saved form (a pattern's, or the one a part keeps)
void Engine::setHarm(const void* p){
  const json* h = static_cast<const json*>(p);
  if (!isNull(get(*h, "root"))) harm.root = clampi(ji(get(*h, "root")), 0, 11);
  if (const json* s = get(*h, "scale"); s && s->is_string() && HARM_SCALE_KEYS.count(s->get<std::string>())) harm.scale = s->get<std::string>();
  if (double n = num(get(*h, "n")); inList(n, {1, 2, 3, 4, 6, 8, 12, 16})) harm.n = (int)n;
  if (!isNull(get(*h, "k"))) harm.k = clampi(ji(get(*h, "k")), 1, harm.n);
  if (!isNull(get(*h, "tension"))){ double v = num(get(*h, "tension")); harm.tension = clampd(v && !std::isnan(v) ? v : 0, 0, 1); }
  if (!isNull(get(*h, "colour"))){ double v = num(get(*h, "colour")); harm.colour = clampd(v && !std::isnan(v) ? v : 0, 0, 1); }
  if (double l = num(get(*h, "loop")); inList(l, {0, 2, 3, 4, 6, 8})) harm.loop = (int)l;
  if (double s = num(get(*h, "strum")); inList(s, {0, 12, 25, 50, 90})) harm.strum = (int)s;
  if (double c = num(get(*h, "cap")); inList(c, {2, 3, 4, 6, 8, 12, 16})) harm.cap = (int)c;
  if (double sd = num(get(*h, "seed")); std::isfinite(sd)) harm.seed = toInt32(sd);
  { std::string md = str(get(*h, "md")); harm.md = (md == "fn" || md == "nr" || md == "pd") ? md : "fn"; }
  harm.pd = num(get(*h, "pd")) == 7 ? 7 : 0;
  harm.arc = decArc(get(*h, "arc")); harm.mo = decMotion(get(*h, "mo"), 4);
  harm.fixed.clear();
  const json* fx = get(*h, "fixed");
  if (fx && fx->is_array() && (int)fx->size() == harm.loop && harm.loop > 0)
    for (const auto& c : *fx){
      if (c.is_object() && get(c, "iv") && get(c, "iv")->is_array()){
        const json* bs = get(c, "bs");
        harm.fixed.push_back(ownChord(clampi(ji(get(c, "r")), 0, 11), truthy(get(c, "q")) ? 1 : 0, truthy(get(c, "sev")), truthy(get(c, "nine")), isNull(bs) ? -1 : num(bs) == 7 ? 7 : 0));
        continue;
      }
      Chord ch; ch.id = nextChordId_++; ch.deg = clampi(c.is_object() ? ji(get(c, "deg")) : 0, 0, 6);
      ch.sev = c.is_object() && truthy(get(c, "sev")); ch.nine = c.is_object() && truthy(get(c, "nine")); ch.sus = c.is_object() && truthy(get(c, "sus")); ch.borrow = c.is_object() && truthy(get(c, "borrow")); harm.fixed.push_back(ch); }
  run_.memo.clear();   // harmTouched(true): what's coming is drawn again
}

// the parts and the piece, from a pattern (openParts for one without them)
void Engine::readParts(const void* v){
  const json* p = static_cast<const json*>(v);
  parts_.fill({}); partWas_.fill({}); piece = Piece(); part_ = 0; pieceRow_ = pieceNext_ = -1; pieceFrom_ = 0; pieceBar_ = pieceTime_ = 0; noWaits(); unmix(); tryRing_ = -1; self.fill({}); pieceEnded_ = pieceFill_ = jumpPiece_ = partTouched = false; done_.clear(); doneAt_ = 0;
  if (!usesParts) return;
  songKey_ = rowKey();   // (no key a section or LIVE left; in SET its row's stays)
  if (ready_){ parts_ = ready_->parts; partWas_ = ready_->was; part_ = ready_->part; piece.rows = ready_->rows; piece.loop = ready_->loop; from_ = ready_->from; liveM_ = ready_->live; liveKey_ = ready_->key; songKey_ += liveKey_; self = ready_->self; activeScene = part_ < 2 ? part_ : -1; return; }
  // a part from its saved form: over the rings as they've just come in, which have what an older scene leaves out
  const Harmony now = harm;
  auto part = [&](const json* sc, const json* h) -> SongPart {
    SongPart q; if (!sc || !sc->is_array()) return q;
    q.h = std::make_shared<Harmony>(now);
    for (size_t r = 0; r < rings.size(); r++){
      auto x = std::make_shared<Ring>(rings[r]); q.r[r] = x; Ring& t = *x; if (r >= sc->size()){ t.mute = true; continue; } const json& st = (*sc)[r]; if (!st.is_object()) continue;
      t.im = 0; t.mo = decMotion(get(st, "mo")); setRingPat(t, &st); if (!isNull(get(st, "mu"))) t.mute = truthy(get(st, "mu"));
      if (!isNull(get(st, "oc"))) t.oct = clampi(ji(get(st, "oc")), 0, 7);
      if (const json* s = get(st, "sc"); s && s->is_string()){ const auto k = s->get<std::string>(); t.scale = SCALE_KEYS.count(k) ? k : "off"; t.root = clampi(ji(get(st, "rt")), 0, 11); }
      if (!isNull(get(st, "ac"))){ const double x = num(get(st, "ac")); t.ac = std::isfinite(x) ? clampd(x, 0, 1) : 0; }
    }
    if (h && h->is_object()){ setHarm(h); q.h = std::make_shared<Harmony>(harm); harm = now; }
    return q;
  };
  const json* sc[PARTS_MAX] = {}; int n = 0; for (int i = 0; i < 2 && scenes_[(size_t)i]; i++) sc[n++] = static_cast<const json*>(scenes_[(size_t)i].get());
  if (p && p->is_object() && n > 0){
    if (const json* m = get(*p, "more"); n == 2 && m && m->is_array()) for (size_t i = 0; i < m->size() && n < PARTS_MAX && (*m)[i].is_array(); i++) sc[n++] = &(*m)[i];
    const json* h = get(*p, "harm"); for (int i = 0; i < n; i++) partWas_[(size_t)i] = parts_[(size_t)i] = part(sc[i], h && h->is_array() ? at(*h, i) : nullptr);
    std::array<int, SECTIONS_MAX> had; had.fill(-1);
    if (const json* r = get(*p, "rows"); r && r->is_array()) for (size_t i = 0; i < r->size() && i < (size_t)SECTIONS_MAX; i++){
      const json& e = (*r)[i]; if (!e.is_array()) continue; Section w; w.p = ji(at(e, 0)); if (w.p < 0 || w.p >= n) continue;
      w.b = clampi(ji(at(e, 1)), 1, 64); w.k = clampi(ji(at(e, 2)), -12, 12); const json* m = at(e, 3); w.m = isNull(m) ? -1 : clampi(ji(m), -1, (1 << MAX_RINGS) - 1);
      const int f = ji(at(e, 4)); w.f = f == 4 || f == 8 || f == 16 ? f : 0;
      if (e.size() > 8){ w.times = clampi(ji(at(e, 5)), 1, TIMES_MAX); w.then = clampi(ji(at(e, 6)), 0, (int)Section::END); w.to = ji(at(e, 7)); w.chance = clampi(ji(at(e, 8)), 0, 100); }
      if (e.size() > 9) for (size_t k = 0; k < (size_t)MAX_RINGS && 9 + k < e.size(); k++){ const int o = ji(at(e, 9 + k)); w.on[k] = (int8_t)(o == Section::ANY || (o >= 0 && o < n && o != w.p) ? o : (int)Section::OWN); }
      had[i] = (int)piece.rows.size(); piece.rows.push_back(w); }
    for (auto& w : piece.rows){ w.to = w.to >= 0 && w.to < SECTIONS_MAX ? had[(size_t)w.to] : -1; if (w.to < 0 && w.then == Section::GO_TO) w.then = Section::NEXT; }   // (one that couldn't be read is left out)
    piece.loop = !truthy(get(*p, "once")); part_ = clampi(ji(get(*p, "at")), 0, n - 1); if (piece.rows.empty()) for (int k = 0; k < n; k++) piece.rows.push_back(Section{ k });
    // LIVE: what the rings are on
    if (const json* o = get(*p, "on"); o && o->is_array()) for (size_t r = 0; r < rings.size() && r < o->size(); r++){ const int f = ji(at(*o, r)); from_[r] = (int8_t)(f >= 0 && f < n && f != part_ ? f : -1); }
    if (const json* m = get(*p, "lm"); !isNull(m)) liveM_ = (uint32_t)clampi(ji(m), 0, (1 << MAX_RINGS) - 1);
    if (const json* k = get(*p, "lk"); !isNull(k)) { liveKey_ = clampi(ji(k), -12, 12); songKey_ = rowKey() + liveKey_; }
    if (const json* b = get(*p, "by"); b && b->is_array()) for (size_t r = 0; r < (size_t)MAX_RINGS && r < b->size(); r++){
      const json& e = (*b)[r]; if (!e.is_array()) continue; auto& s = self[r]; s.how = clampi(ji(at(e, 0)), 0, (int)ByItself::RANDOM); const int ev = ji(at(e, 1)); s.every = ev == 1 || ev == 4 || ev == 8 ? ev : 2; s.chance = clampi(ji(at(e, 2)), 10, 100); }
    tidy(); activeScene = part_ < 2 ? part_ : -1; return;
  }
  // one from before the parts (or the web app's): what it opens with is part A, and its scenes A and B come after it, unless they're the same
  keepPart(true); partWas_[0] = parts_[0]; int k = 1; json have = json::array();
  auto bare = [](const std::vector<Ring>& r){ json a = partJson(r, 0); for (auto& o : a) o.erase("mu"); return a; };
  auto whole = [&](const SongPart& q){ std::vector<Ring> v; for (size_t r = 0; r < rings.size(); r++) v.push_back(q.r[r] ? *q.r[r] : rings[r]); return v; };
  have.push_back(bare(rings)); for (int i = 0; i < 2; i++) if (scenes_[(size_t)i]) if (auto q = part(static_cast<const json*>(scenes_[(size_t)i].get()), nullptr)){ json b = bare(whole(q)); if (std::find(have.begin(), have.end(), b) == have.end()){ have.push_back(b); partWas_[(size_t)k] = parts_[(size_t)k] = q; k++; } }
  for (int i = 0; i < k; i++) piece.rows.push_back(Section{ i });
}
// applyScene / setRingPat: the rings' patterns from a scene, keeping everything else (and the run's memory of them)
void Engine::applyScene(int idx){
  if (!hasScene(idx)) return;
  auto keep = scenes_[idx];
  const json& sc = *static_cast<const json*>(keep.get());
  rpHist_.clear();
  const bool again = activeScene == idx;   // the lit one: its mutes too
  for (size_t i = 0; i < sc.size() && i < rings.size(); i++){
    const json& st = sc[i]; if (!truthy(&st)) continue;
    setRingPat(rings[i], &st);
    if (const json* mu = get(st, "mu"); again && !isNull(mu)) rings[i].mute = truthy(mu);
  }
  activeScene = idx; pendingScene = -1;
}
void Engine::setRingPat(Ring& t, const void* p){
  const json& st = *static_cast<const json*>(p);
  t.mode = modeOf(get(st, "g"));
  t.n = clampi(ji(get(st, "n")), 2, STEPS_MAX); t.k = ji(get(st, "k")); t.r = std::max(0, ji(get(st, "r")));
  decGen(t, &st, false);
  decodeCells(t, get(st, "c")); decodePins(t, get(st, "pin")); decodeNudges(t, get(st, "nd")); decodeInner(t, get(st, "ri"));
  if (truthy(get(st, "pl"))) setRole(t, str(get(st, "pl")), str(get(st, "st")));
  if (truthy(get(st, "so"))) t.so = decSo(get(st, "so"));
  if (const json* sq = get(st, "sq"); truthy(sq)){
    t.sq.clear();
    if (sq->is_array() && !sq->empty()){
      for (size_t j = 0; j < sq->size() && j < STEPS_MAX; j++){
        const json& e = (*sq)[j]; if (!e.is_array()) continue;
        int vel = ji(at(e, 2));
        t.sq.push_back(SqStep{ truthy(at(e, 0)), clampi(ji(at(e, 1)), 0, 48), clampi(vel ? vel : 100, 1, 127) });
      }
      ensureSq(t);
    }
  }
  if (!isNull(get(st, "sp"))){ double sp = num(get(st, "sp")); t.spd = inList(sp, {0.25, 0.5, 0.75, 1.0, 1.5, 2.0}) ? sp : 1; }
  if (!isNull(get(st, "dr"))){ std::string dr = str(get(st, "dr")); t.dir = dr == "rev" ? Dir::Rev : dr == "png" ? Dir::Png : dr == "rnd" ? Dir::Rnd : Dir::Fwd; }
  refreshPat(t);
}

}  // namespace euclid
