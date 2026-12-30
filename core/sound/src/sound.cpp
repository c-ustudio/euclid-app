// The sound engine: trigger(), braidsNote(), synthMsg() and the per-ring nodes of src/js/20-audio.js and 23-braids.js.
#include "euclid/sound.h"
#include "euclid/live.h"
#include "euclid/plaits_data.h"
#include "euclid/limits.h"
#include "../../third_party/json.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#if defined(__SSE__) || defined(__x86_64__)
#include <xmmintrin.h>
#include <pmmintrin.h>
#endif
#include <cstdio>
#include <cstdlib>

namespace euclid {
using json = nlohmann::json;
namespace {
const int N_MODELS_BRAIDS = 47, N_MODELS_PLAITS = 24, N_BANKS_BEADS = 12;
const double BZ_DEC[16] = { 0.003, 0.004, 0.006, 0.008, 0.01, 0.03, 0.05, 0.1, 0.17, 0.26, 0.38, 0.52, 0.75, 1.1, 1.5, 2 };
double bzAttack(int a){ return a < 5 ? a * 0.014 : 0.07 * std::pow(4.6 / 0.07, (a - 5) / 10.0); }
struct Env { double a, d; bool hold; double r; };
// Shape: below the middle, percussive (decay 40 ms .. 1.6 s); above it, held for the note (attack up to 0.4 s, release up to 1.5 s)
Env braidsEnv(double sh){
  if (sh < 0.5) return { 0.001, 0.04 * std::pow(40.0, sh / 0.5), false, 0.02 };
  const double u = (sh - 0.5) / 0.5; return { 0.001 + 0.4 * u * u, 0, true, 0.05 + 1.45 * u };
}
inline double clampd2(double v, double a, double b){ return v < a ? a : v > b ? b : v; }
}

SynthNote synthNote(const SynthSettings& L, double vel){
  SynthNote n; Env env;
  if (L.k == "plaits"){
    env = L.hd ? Env{ 0.003, 0, true, 0.05 + 1.5 * L.pd * L.pd } : Env{ 0.001, 0.1 * std::exp(4.2 * std::max(0.1, L.pd)) * 1.3 + 0.3, false, 0.02 };
    n.k.set(SF_M, L.m); n.k.set(SF_HA, L.ha); n.k.set(SF_TI, L.ti); n.k.set(SF_MO, L.mo); n.k.set(SF_DECAY, L.hd ? 1 : L.pd); n.k.set(SF_COLOUR, L.pc);
    n.k.set(SF_FA, L.fa); n.k.set(SF_TA, L.ta); n.k.set(SF_MA, L.ma); n.k.set(SF_AX, L.ax); n.k.set(SF_ACC, clampd2(vel, 0, 1));
  } else {
    env = L.av ? Env{ 0.001, bzAttack(L.aa) + BZ_DEC[std::max(0, std::min(15, L.ad))] * 2 + 0.05, false, 0.02 } : braidsEnv(L.sh);
    n.k.set(SF_M, L.m); n.k.set(SF_TI, L.ti); n.k.set(SF_CO, L.co); n.k.set(SF_SD, L.sd);
    n.k.bs = { { L.bt, L.rt, L.aa, L.ad, L.af, L.at, L.ac, L.av ? 1 : 0, L.dr, L.sg, L.fl ? 1 : 0 } }; n.k.hasBs = true;
  }
  n.a = env.a; n.d = env.d; n.hold = env.hold; n.r = env.r;
  return n;
}
void grainsNote(const SynthSettings& L, Knobs& k){
  k.set("fb", (L.m + 0.5) / 12); k.set("tm", L.tm); k.set("tr", L.tr); k.set("sz", L.sz); k.set("zr", L.zr); k.set("sp", L.sp); k.set("hr", L.hr); k.set("pr", L.pr);
  k.set("dn", L.dn); k.set("dw", L.dw); k.set("rv", L.rv); k.set("q", L.q); k.set("fz", L.fz ? 1 : 0); k.set("gm", L.gm);
}

struct Sound::RT {
  explicit RT(double sr) : voices(sr), rack(sr), inL(128), inR(128), vbuf(128), vbuf2(128) { for (auto& o : outs) o.assign(128, 0.f); }
  RingVoices voices; std::unique_ptr<SynthProc> synth; std::unique_ptr<BeadsProc> bsyn; RingProc rack;
  std::string kind = "kit"; std::vector<float> inL, inR, vbuf, vbuf2; std::array<std::vector<float>, 8> outs;
  std::array<std::string, 3> insKey; std::string modKey;
  std::array<std::string, 24> ud;      // the user data each Plaits slot has now
  std::unique_ptr<Spare> spare;        // its other engines, ready (or fading)
  int home = 0; bool ran = false;      // taken away: which ring it was, and whether it sounded in this quantum
  int fade = 0, hold = 0;              // taken away: frames left of its way out, and how long it may still sound before that
  float top = 0;                       // the loudest of its last quantum: an insert rings on when the note is long over
  bool sounds() const { return top > 1e-4f || (synth && synth->busy()) || (bsyn && bsyn->busy()) || voices.active() > 0 || (spare && ((spare->plaits && spare->plaits->busy()) || (spare->braids && spare->braids->busy()) || (spare->beads && spare->beads->busy()))); }
  struct Duck { std::array<double, 32> at{}; int n = 0; double e = 0, amt = 0; int hold = 0; int64_t k = -1;   // the hits to come, how far down, its source's last step
    void hit(double t){ if (n && at[(size_t)n - 1] == t) return; if (n == (int)at.size()){ for (int i = 1; i < n; i++) at[(size_t)i - 1] = at[(size_t)i]; n--; } at[(size_t)n++] = t; } } duck;
  struct Last { double at = 0; ModNote n; std::array<double, 5> pl{ { -1, -1, -1, -1, -1 } }; };
  std::array<Last, 8> last{}; int nLast = 0;   // its last notes, for live()
  struct Mods { std::array<ModRuntime*, 6> m{}; int n = 0; void push_back(ModRuntime* p){ m[(size_t)n++] = p; } ModRuntime** begin(){ return m.data(); } ModRuntime** end(){ return m.data() + n; } };
  Mods mods(bool resting = false){   // (resting: the engines waiting in its spare too)
    Mods v; v.push_back(&rack.M); if (synth) v.push_back(&synth->M); if (bsyn) v.push_back(&bsyn->M);
    if (spare){ for (auto* p : { spare->plaits.get(), spare->braids.get() }) if (p && (resting || p->busy())) v.push_back(&p->M);
      if (spare->beads && (resting || spare->beads->busy())) v.push_back(&spare->beads->M); }
    return v;
  }
  void change(const std::string& to){   // from the engine it has to the one that waits in its spare
    Spare& S = *spare;
    if (synth){
      synth->leave(); const bool p = synth->kind() == SynthProc::Plaits; auto& to2 = p ? S.plaits : S.braids;
      if (to2) S.over = std::move(to2);
      to2 = std::move(synth); if (p) S.ud = std::move(ud);
    }
    if (bsyn){ bsyn->leave(); if (S.beads) S.overBeads = std::move(S.beads); S.beads = std::move(bsyn); }
    ud = {};
    if (to == "plaits"){ synth = std::move(S.plaits); ud = std::move(S.ud); S.ud = {}; }
    else if (to == "braids") synth = std::move(S.braids);
    else if (to == "beads") bsyn = std::move(S.beads);
  }
};
Sound::Spare::~Spare() = default;
struct Sound::Rings { std::vector<std::unique_ptr<RT>> v; };
std::unique_ptr<Sound::Spare> Sound::makeSpare(double sr){
  auto s = std::make_unique<Spare>(); s->sr = sr;
  s->plaits.reset(new SynthProc(SynthProc::Plaits, sr)); s->braids.reset(new SynthProc(SynthProc::Braids, sr)); s->beads.reset(new BeadsProc(0, sr));
  return s;
}
std::unique_ptr<Sound::Spare> Sound::swapSpare(int i, std::unique_ptr<Spare> s){
  if (i < 0 || i >= (int)rt_.size() || (s && s->sr != sr_)) return s;
  std::swap(rt_[(size_t)i]->spare, s);
  return s;
}
std::unique_ptr<FxChain> Sound::swapFx(int i, std::unique_ptr<FxChain> c){ return i >= 0 && i < (int)rt_.size() ? rt_[(size_t)i]->rack.swapFx(std::move(c)) : std::move(c); }
std::unique_ptr<FxChain> Sound::fxFaded(int i){ return i >= 0 && i < (int)rt_.size() ? rt_[(size_t)i]->rack.faded() : nullptr; }
bool Sound::hasSpare(int i) const { return i >= 0 && i < (int)rt_.size() && rt_[(size_t)i]->spare; }
bool Sound::spareQuiet(int i) const {
  if (!hasSpare(i)) return true;
  const Spare& S = *rt_[(size_t)i]->spare;
  return !(S.plaits && S.plaits->busy()) && !(S.braids && S.braids->busy()) && !(S.beads && S.beads->busy());
}

Sound::Sound(double sr, const std::string& kitsDir) : master(sr), sr_(sr), kitsDir_(kitsDir){ gone_.reserve(3 * MAX_RINGS); setKit("default"); }
Sound::Sound(double sr, KitLoader loader) : master(sr), sr_(sr), loader_(std::move(loader)){ gone_.reserve(3 * MAX_RINGS); setKit("default"); }
Sound::~Sound() = default;

bool songKit(const std::string& n){ return n == "yard"; }
static KitBufs kitBuffers(const std::string& name, double sr, const Sound::KitLoader& loader, const std::string& dir){
  KitBufs out; const int most = songKit(name) ? 8 : 4;
  const int rate = std::fabs(sr - 44100) < 1 ? 44100 : 48000;
  for (int i = 0; i < most; i++){
    auto b = std::make_shared<wa::Buffer>();
    auto get = [&](int r){ return loader ? loader(name, i, r, *b) : wa::loadWav(dir + "/" + std::to_string(r) + "/" + name + "-" + std::to_string(i) + ".wav", *b); };
    const bool ok = get(rate) || (most > 4 && rate != 48000 && get(48000));   // (a song's kit is there once, each sound at its own rate)
    out[(size_t)i] = ok ? b : nullptr;   // a rate other than 44.1 or 48 kHz plays the 48 kHz set, resampled as it plays
  }
  return out;
}
void Sound::setUserData(std::shared_ptr<const UserDataStore> s){
  ud_ = std::move(s);
  for (auto& x : rt_) for (auto* a : { &x->ud, x->spare ? &x->spare->ud : nullptr }) if (a) for (auto& id : *a) if (id.rfind("u:", 0) == 0) id = "?";   // a file that arrived since: sent again at the next sync
}
void Sound::setKit(const std::string& name){ kit = name; kitBufs_ = kitBuffers(name, sr_, loader_, kitsDir_); }
void Sound::setCustom(int i, std::shared_ptr<const wa::Buffer> b, double start, double end){
  if (i < 0 || i >= (int)rings.size()) return;
  rings[i].custom = (bool)b; rings[i].buffer = b; rings[i].start = start; rings[i].end = end;
}

// ----- the web app's loaders, with its ranges: applyTrackState's sound side, decIns, decBz, applyMix -----
namespace {
const json* jget(const json& o, const char* k){ if (!o.is_object()) return nullptr; auto it = o.find(k); return it == o.end() ? nullptr : &*it; }
bool given(const json* v){ return v && !v->is_null(); }                    // v != null
double jsNum(const json* v){                                                // +v
  if (!v) return NAN;
  if (v->is_null()) return 0;
  if (v->is_boolean()) return v->get<bool>() ? 1 : 0;
  if (v->is_number()) return v->get<double>();
  if (v->is_string()){ const auto& x = v->get_ref<const std::string&>(); if (x.empty()) return 0; char* e; const double d = std::strtod(x.c_str(), &e); return *e ? NAN : d; }
  return NAN;
}
bool jsTrue(const json* v){
  if (!v || v->is_null()) return false;
  if (v->is_boolean()) return v->get<bool>();
  if (v->is_number()){ const double d = v->get<double>(); return d != 0 && !std::isnan(d); }
  if (v->is_string()) return !v->get_ref<const std::string&>().empty();
  return true;
}
double orZero(double x){ return x && !std::isnan(x) ? x : 0; }              // +v || 0
int i32(const json* v){ return toInt32(jsNum(v)); }                         // v | 0
// decBz's n(v, lo, hi, df): v == null or not a number -> df, else clamped
double nr(const json& o, const char* k, double lo, double hi, double df){ const json* v = jget(o, k); if (!given(v)) return df; const double x = jsNum(v); return std::isfinite(x) ? clampd(x, lo, hi) : df; }
int ni(const json& o, const char* k, double lo, double hi, double df){ return toInt32(nr(o, k, lo, hi, df)); }
// udId: a Plaits user data id ("r:ROM1A", "g:seed:feel", "u:key", "d:..."), or none
std::string udId(const json* v){
  if (!v || !v->is_string()) return {};
  const auto& x = v->get_ref<const std::string&>();
  if (x.size() < 3 || x.size() > 42 || x[1] != ':' || (x[0] != 'r' && x[0] != 'g' && x[0] != 'u' && x[0] != 'd')) return {};
  for (size_t i = 2; i < x.size(); i++){ const char c = x[i]; if (!(std::isalnum((unsigned char)c) || c == '_' || c == '.' || c == ':' || c == '-')) return {}; }
  return x;
}
// the inserts' panels (INS_DEFS): defaults in the web app's order, the knobs (-24..24 for pt, else 0..1), the switches
struct InsDef { const char* k; std::vector<std::pair<const char*, double>> p; std::vector<const char*> knobs; std::vector<std::pair<const char*, std::vector<double>>> segs; };
const std::vector<InsDef>& insDefs(){
  static const std::vector<InsDef> D = {
    { "filter", { {"cut", 0.6}, {"res", 0.2}, {"drv", 0}, {"kt", 0}, {"mode", 0} }, { "cut", "res", "drv", "kt" }, { {"mode", {0, 1, 2, 3}} } },
    { "drive", { {"drv", 0.3}, {"fold", 0}, {"tone", 0.6}, {"mix", 1} }, { "drv", "fold", "tone", "mix" }, {} },
    { "crush", { {"bits", 0.5}, {"rate", 0.3}, {"mix", 1} }, { "bits", "rate", "mix" }, {} },
    { "delay", { {"time", 2}, {"fb", 0.4}, {"tone", 0.5}, {"wob", 0.2}, {"mix", 0.35} }, { "fb", "tone", "wob", "mix" }, { {"time", {0, 1, 2, 3, 4, 5}} } },
    { "beads", { {"tm", 0.5}, {"sz", 0.5}, {"sp", 0.5}, {"dn", 0.75}, {"pt", 0}, {"fb", 0.3}, {"dw", 0.6}, {"rv", 0.3}, {"gm", 0}, {"fz", 0} },
      { "tm", "sz", "sp", "dn", "pt", "fb", "dw", "rv" }, { {"gm", {0, 2}}, {"fz", {0, 1}} } },
    { "rings", { {"st", 0.4}, {"br", 0.6}, {"dm", 0.6}, {"ps", 0.4}, {"pt", 0}, {"mix", 1}, {"md", 0}, {"po", 1}, {"ex", 0} },
      { "st", "br", "dm", "ps", "pt", "mix" }, { {"md", {0, 1, 2, 3, 4, 5}}, {"po", {1, 2, 4}}, {"ex", {0, 1}} } },
    { "warps", { {"al", 0.25}, {"ti", 0.5}, {"lc", 0.8}, {"lm", 0.8}, {"pt", 0}, {"mix", 1}, {"sh", 1} }, { "al", "ti", "lc", "lm", "pt", "mix" }, { {"sh", {1, 2, 3}} } } };
  return D;
}
const InsDef* insDef(const std::string& k){ for (const auto& d : insDefs()) if (k == d.k) return &d; return nullptr; }
bool decIns(const json& s, InsSlot& o){
  if (!jsTrue(&s) || !s.is_object()) return false;
  const json* k = jget(s, "k"); const InsDef* D = k && k->is_string() ? insDef(k->get<std::string>()) : nullptr;
  if (!D) return false;
  o = insNew(D->k);
  const json* p = jget(s, "p"); if (!p || !p->is_object()) return true;
  for (const char* key : D->knobs){ const json* v = jget(*p, key); const double x = jsNum(v); const bool pt = std::string(key) == "pt";
    if (given(v) && std::isfinite(x)) o.p.set(key, clampd(x, pt ? -24 : 0, pt ? 24 : 1)); }
  for (const auto& sg : D->segs){ const double x = jsNum(jget(*p, sg.first)); if (std::find(sg.second.begin(), sg.second.end(), x) != sg.second.end()) o.p.set(sg.first, x); }
  return true;
}
// decBz: a ring's synth, every setting in its range (patterns from before Decay and Hold take them from Shape)
void decBz(const json& b, SynthSettings& S){
  S = SynthSettings();
  const json* kk = jget(b, "k"); const std::string k = kk && kk->is_string() ? kk->get<std::string>() : "";
  if (k == "beads"){
    S.k = "beads"; S.m = ni(b, "m", 0, N_BANKS_BEADS - 1, 0);
    S.tm = nr(b, "tm", 0, 1, 0.5); S.sz = nr(b, "sz", 0, 1, 0.45); S.sp = nr(b, "sp", 0, 1, 0.5); S.dn = nr(b, "dn", 0, 1, 0.5); S.dw = nr(b, "dw", 0, 1, 1); S.rv = nr(b, "rv", 0, 1, 0.25);
    S.tr = nr(b, "tr", -1, 1, 0); S.zr = nr(b, "zr", -1, 1, 0); S.hr = nr(b, "hr", -1, 1, 0); S.pr = nr(b, "pr", -1, 1, 0);
    S.q = ni(b, "q", 0, 3, 3); S.fz = jsTrue(jget(b, "fz")); S.gm = ni(b, "gm", 0, 2, 0); S.oc = ni(b, "oc", -2, 2, 0);
    return;
  }
  if (k == "plaits"){
    const json* sh = jget(b, "sh"); const bool old = !given(jget(b, "pd")) && given(sh); const double oldSh = old ? jsNum(sh) : 0;
    S.k = "plaits"; S.m = ni(b, "m", 0, N_MODELS_PLAITS - 1, 8); S.ha = nr(b, "ha", 0, 1, 0.5); S.ti = nr(b, "ti", 0, 1, 0.5); S.mo = nr(b, "mo", 0, 1, 0.5); S.oc = ni(b, "oc", -2, 2, 0);
    S.pd = old ? (oldSh < 0.5 ? clampd(0.1 + oldSh * 1.6, 0, 1) : 0.5) : nr(b, "pd", 0, 1, 0.5); S.pc = nr(b, "pc", 0, 1, 0.5);
    S.fa = nr(b, "fa", -1, 1, 0); S.ta = nr(b, "ta", -1, 1, 0); S.ma = nr(b, "ma", -1, 1, 0);
    S.ax = given(jget(b, "ax")) ? nr(b, "ax", 0, 1, 0) : jsTrue(jget(b, "aux")) ? 0.5 : 0;
    S.hd = old ? oldSh >= 0.5 : jsTrue(jget(b, "hd"));
    const json* dx = jget(b, "dx"); for (int i = 0; i < 3; i++) S.dx[(size_t)i] = udId(dx && dx->is_array() && i < (int)dx->size() ? &(*dx)[(size_t)i] : nullptr);
    S.wavetable = udId(jget(b, "wt")); S.terrain = udId(jget(b, "tr"));
    return;
  }
  S.k = "braids"; S.m = ni(b, "m", 0, N_MODELS_BRAIDS - 1, 0); S.ti = nr(b, "ti", 0, 1, 0.4); S.co = nr(b, "co", 0, 1, 0.4); S.sh = nr(b, "sh", 0, 1, 0.3); S.oc = ni(b, "oc", -2, 2, 0);
  S.bt = ni(b, "bt", 0, 6, 6); S.rt = ni(b, "rt", 0, 6, 6); S.aa = ni(b, "aa", 0, 15, 0); S.ad = ni(b, "ad", 0, 15, 7); S.af = ni(b, "af", 0, 15, 0); S.at = ni(b, "at", 0, 15, 0);
  S.ac = ni(b, "ac", 0, 15, 0); S.av = jsTrue(jget(b, "av")); S.dr = ni(b, "dr", 0, 4, 0); S.sg = ni(b, "sg", 0, 4, 0); S.fl = jsTrue(jget(b, "fl"));
  S.sd = given(jget(b, "sd")) ? i32(jget(b, "sd")) & 0xffff : 0;   // the web app draws a new signature for a ring without one
}
const char* const KIT_NAMES[] = { "default", "808", "909", "606", "cr78", "707", "minipops", "simmons", "linn", "dmx", "acid", "acoustic", "dub", "yard" };
}  // namespace

InsSlot insNew(const std::string& kind){
  InsSlot s; const InsDef* D = insDef(kind); if (!D) return s;
  s.k = D->k; for (const auto& kv : D->p) s.p.set(kv.first, kv.second);
  return s;
}
bool kitKnown(const std::string& name){ for (const char* k : KIT_NAMES) if (name == k) return true; return false; }

// the sound side of a pattern, read into a Part (kits loaded; no reverb built, no synth made). prev: the rings as they
// are, for what a ring doesn't say (its level, pitch, sends and choke stay as they were; a new ring's are a new ring's)
static bool readPart(const std::string& text, const Engine& E, double sr, const Sound::KitLoader& loader, const std::string& dir, Sound::Part& P, const std::vector<RingSound>* prev = nullptr){
  json st = json::parse(text, nullptr, false); if (st.is_discarded() || !st.is_object()) return false;
  auto& rings = P.rings; double& chordBend = P.chordBend; double& chordWobble = P.chordWobble;
  const json& T = st.contains("tracks") && st["tracks"].is_array() ? st["tracks"] : json::array();
  rings.assign(E.rings.size(), RingSound());
  for (size_t i = 0; i < rings.size(); i++){
    RingSound& r = rings[i];
    if (prev && i < prev->size()){ const RingSound& o = (*prev)[i]; r.vol = o.vol; r.pitch = o.pitch; r.dly = o.dly; r.rev = o.rev; r.choke = o.choke; }
    else r.choke = true;   // makeTrack
  }
  for (size_t i = 0; i < rings.size() && i < T.size(); i++){
    const json& t = T[i]; RingSound& r = rings[i];
    if (!jsTrue(&t) || !t.is_object()) continue;
    if (given(jget(t, "v"))) r.vol = clampd(orZero(jsNum(jget(t, "v"))), 0, limits::LEVEL_MAX) / 100;
    if (given(jget(t, "p"))) r.pitch = clampi(i32(jget(t, "p")), limits::PITCH_MIN, limits::PITCH_MAX);
    if (given(jget(t, "d"))) r.dly = clampd(orZero(jsNum(jget(t, "d"))), 0, limits::SEND_MAX) / 100;
    if (given(jget(t, "rv"))) r.rev = clampd(orZero(jsNum(jget(t, "rv"))), 0, limits::SEND_MAX) / 100;
    r.bds = clampd(orZero(jsNum(jget(t, "bd"))), 0, limits::SEND_MAX) / 100;
    r.pan = clampd(orZero(jsNum(jget(t, "pn"))), limits::PAN_MIN, limits::PAN_MAX) / 100;
    if (given(jget(t, "ck"))) r.choke = jsTrue(jget(t, "ck"));
    if (const json* k = jget(t, "dk"); k && k->is_object()){ r.dkBy = clampi(i32(jget(*k, "b")), 0, MAX_RINGS - 1); r.dk = clampi(i32(jget(*k, "a")), 0, 100) / 100.0; r.dkBack = clampi(i32(jget(*k, "r")), 0, 100) / 100.0; }
    if (const json* in = jget(t, "in"); in && in->is_array())
      for (int k = 0; k < 3 && k < (int)in->size(); k++) r.insOn[(size_t)k] = decIns((*in)[(size_t)k], r.ins[(size_t)k]);
    if (const json* b = jget(t, "bz"); b && b->is_object()){ r.hasSyn = true; r.bzRaw = b->dump(); decBz(*b, r.syn); }
  }
  // applyMix
  if (const json* mm = jget(st, "mix"); mm && mm->is_object()){
    const json& m = *mm;
    if (const json* k = jget(m, "kit"); k && k->is_string() && kitKnown(k->get<std::string>())) P.kit = k->get<std::string>();
    if (given(jget(m, "bend"))) chordBend = clampi(i32(jget(m, "bend")), 0, limits::BEND_MAX) / 100.0;
    if (given(jget(m, "wobble"))) chordWobble = clampi(i32(jget(m, "wobble")), 0, limits::WOBBLE_MAX) / 100.0;
    if (const json* f = jget(m, "fx"); jsTrue(f) && f->is_object()){ FxSettings& F = P.fx;
      const double steps = jsNum(jget(*f, "steps")); if (steps == 1 || steps == 2 || steps == 3 || steps == 4) F.steps = (int)steps;
      if (given(jget(*f, "fb"))) F.fb = clampi(i32(jget(*f, "fb")), 0, limits::FEEDBACK_MAX);
      if (given(jget(*f, "tone"))) F.tone = clampi(i32(jget(*f, "tone")), 0, limits::TONE_MAX);
      if (given(jget(*f, "pp"))) F.pp = jsTrue(jget(*f, "pp"));
      if (given(jget(*f, "size"))) F.size = clampi(i32(jget(*f, "size")), limits::ROOM_MIN, limits::ROOM_MAX);
      if (given(jget(*f, "dlv"))) F.dlv = clampi(i32(jget(*f, "dlv")), 0, limits::RETURN_MAX);
      if (given(jget(*f, "rlv"))) F.rlv = clampi(i32(jget(*f, "rlv")), 0, limits::RETURN_MAX); }
    // Beads (effect): every knob from the pattern, its default where it says nothing
    const json* bf = jget(m, "bfx"); const json B = bf && bf->is_object() ? *bf : json::object(); BeadsFxSettings& F = P.bfx; const BeadsFxSettings D;
    auto u = [&](const char* k, double df){ const json* v = jget(B, k); const double x = jsNum(v); return given(v) && std::isfinite(x) ? clampd(x, 0, 1) : df; };
    auto bi = [&](const char* k){ const json* v = jget(B, k); const double x = jsNum(v); return given(v) && std::isfinite(x) ? clampd(x, -1, 1) : 0.0; };
    F.tm = u("tm", D.tm); F.sz = u("sz", D.sz); F.sp = u("sp", D.sp); F.dn = u("dn", D.dn); F.fb = u("fb", D.fb); F.dw = u("dw", D.dw); F.rv = u("rv", D.rv);
    F.tr = bi("tr"); F.zr = bi("zr"); F.hr = bi("hr"); F.pr = bi("pr");
    F.pt = toInt32(clampd(orZero(jsNum(jget(B, "pt"))), limits::BEADS_PITCH_MIN, limits::BEADS_PITCH_MAX));
    F.q = given(jget(B, "q")) ? clampi(i32(jget(B, "q")), 0, limits::BEADS_QUALITY_MAX) : 3; F.fz = jsTrue(jget(B, "fz"));
    F.sd = given(jget(B, "sd")) ? clampi(i32(jget(B, "sd")), limits::BEADS_SEED_MIN, MAX_RINGS - 1) : -1;
    F.lv = given(jget(B, "lv")) ? clampi(i32(jget(B, "lv")), 0, limits::BEADS_LEVEL_MAX) : 80;
  }
  (void)sr; (void)loader; (void)dir;
  P.ok = true;
  return true;
}
Sound::Part Sound::preparePart(const std::string& json, const Engine& E, double sr, const KitLoader& loader, const std::string& kitsDir){
  Part P; P.kit = "default";   // as a new Sound starts
  if (readPart(json, E, sr, loader, kitsDir, P)){
    P.kitBufs = kitBuffers(P.kit, sr, loader, kitsDir);
    P.ready = std::make_shared<Rings>();   // each ring with its engine and its inserts, or the audio thread would have to make them as it lands
    for (auto& r : P.rings){
      auto x = std::make_unique<RT>(sr); x->kind = r.hasSyn ? r.syn.k : "kit";
      if (x->kind == "plaits") x->synth.reset(new SynthProc(SynthProc::Plaits, sr)); else if (x->kind == "braids") x->synth.reset(new SynthProc(SynthProc::Braids, sr)); else if (x->kind == "beads") x->bsyn.reset(new BeadsProc(0, sr));
      std::array<const InsSlot*, 3> sl{ { nullptr, nullptr, nullptr } }; for (size_t k = 0; k < 3; k++) if (r.insOn[k]) sl[k] = &r.ins[k];
      x->rack.setFx(sl); P.ready->v.push_back(std::move(x));
    }
    P.ready->v.reserve(P.rings.size() + 3 * MAX_RINGS);
  }
  return P;
}
void Sound::adopt(Part& P, const Engine& E){
  for (size_t i = 0; i < rt_.size() && i < rings.size() && i < P.rings.size(); i++){   // (a landing comes a moment before its bar)
    const RingSound& a = rings[i]; const RingSound& b = P.rings[i]; bool same = a.hasSyn == b.hasSyn && (!a.hasSyn || a.syn.k == b.syn.k);
    for (size_t k = 0; k < 3; k++) same = same && a.insOn[k] == b.insOn[k] && (!a.insOn[k] || a.ins[k].k == b.ins[k].k);
    if (!same) playOut(i, P.ready && i < P.ready->v.size() ? &P.ready->v[i] : nullptr);
  }
  if (P.ready) for (auto& g : gone_) if (g->fade <= 0) P.ready->v.push_back(std::move(g));   // (those that have gone are freed with the part, off the audio thread)
  gone_.erase(std::remove(gone_.begin(), gone_.end(), nullptr), gone_.end());
  std::swap(rings, P.rings); std::swap(kit, P.kit); std::swap(kitBufs_, P.kitBufs);
  std::swap(chordBend, P.chordBend); std::swap(chordWobble, P.chordWobble);
  std::swap(master.fx, P.fx); std::swap(master.bfx, P.bfx);
  master.wobble = chordWobble; master.bpm = E.bpm; master.apply(now());
  sync(E);
}
bool Sound::loadPattern(const std::string& text, const Engine& E){
  Part P; P.kit = kit; P.fx = master.fx; P.bfx = master.bfx; P.chordBend = chordBend; P.chordWobble = chordWobble;
  if (!readPart(text, E, sr_, loader_, kitsDir_, P, &rings)) return false;
  P.kitBufs = P.kit == kit ? kitBufs_ : kitBuffers(P.kit, sr_, loader_, kitsDir_);
  adopt(P, E);
  master.rebuildReverb(); master.apply(now());
  return true;
}

// a ring's synth and its inserts, as a saved pattern has them ("bz", "in")
static void writeSound(const RingSound& r, json& o){
  auto n = [](double v){ return std::floor(v) == v && std::fabs(v) < 1e15 ? json((int64_t)v) : json(v); };
  if (r.insOn[0] || r.insOn[1] || r.insOn[2]){
    json in = json::array();
    for (int k = 0; k < 3; k++){
      if (!r.insOn[k]){ in.push_back(nullptr); continue; }
      json p = json::object(); const Knobs& K = r.ins[k].p; for (int j = 0; j < K.n; j++) p[K.key[j].data()] = n(K.val[j]);
      in.push_back({ {"k", r.ins[k].k}, {"p", p} });
    }
    o["in"] = in;
  }
  if (r.hasSyn){
    const SynthSettings& S = r.syn;
    json b = json::object();   // what decBz keeps, and nothing else
    if (S.k == "beads"){
      b["k"] = "beads"; b["m"] = (int)S.m; b["tm"] = n(S.tm); b["sz"] = n(S.sz); b["sp"] = n(S.sp); b["dn"] = n(S.dn); b["dw"] = n(S.dw); b["rv"] = n(S.rv);
      b["tr"] = n(S.tr); b["zr"] = n(S.zr); b["hr"] = n(S.hr); b["pr"] = n(S.pr); b["q"] = S.q; b["fz"] = S.fz ? 1 : 0; b["gm"] = S.gm; b["oc"] = S.oc;
    } else if (S.k == "plaits"){
      b["k"] = "plaits"; b["m"] = (int)S.m; b["ha"] = n(S.ha); b["ti"] = n(S.ti); b["mo"] = n(S.mo); b["oc"] = S.oc; b["pd"] = n(S.pd); b["pc"] = n(S.pc);
      b["fa"] = n(S.fa); b["ta"] = n(S.ta); b["ma"] = n(S.ma); b["ax"] = n(S.ax); b["hd"] = S.hd ? 1 : 0;
      auto id = [](const std::string& x){ return x.empty() ? json(nullptr) : json(x); };
      b["dx"] = json::array({ id(S.dx[0]), id(S.dx[1]), id(S.dx[2]) }); b["tr"] = id(S.terrain); b["wt"] = id(S.wavetable);
    } else {
      b["m"] = (int)S.m; b["ti"] = n(S.ti); b["co"] = n(S.co); b["sh"] = n(S.sh); b["oc"] = S.oc; b["bt"] = S.bt; b["rt"] = S.rt; b["aa"] = S.aa; b["ad"] = S.ad;
      b["af"] = S.af; b["at"] = S.at; b["ac"] = S.ac; b["av"] = S.av ? 1 : 0; b["dr"] = S.dr; b["sg"] = S.sg; b["fl"] = S.fl ? 1 : 0; b["sd"] = S.sd;
    }
    b["l"] = 1;
    o["bz"] = b;
  }
}
std::string soundJson(const RingSound& r){ json o = json::object(); writeSound(r, o); return o.dump(); }
bool readSound(const std::string& text, RingSound& r){
  const json o = json::parse(text, nullptr, false); const json* b = jget(o, "bz"); if (!b || !b->is_object()) return false;
  r.hasSyn = true; r.bzRaw = b->dump(); decBz(*b, r.syn);
  r.ins = {}; r.insOn = { { false, false, false } };
  if (const json* in = jget(o, "in"); in && in->is_array()) for (int k = 0; k < 3 && k < (int)in->size(); k++) r.insOn[(size_t)k] = decIns((*in)[(size_t)k], r.ins[(size_t)k]);
  return true;
}

std::string Sound::savePattern(const Engine& E) const { return patternText(E, kept()); }
std::string Sound::patternText(const Engine& E, const Kept& K){
  const auto& rings = K.rings; const double chordBend = K.chordBend, chordWobble = K.chordWobble;
  json st = json::parse(E.savePattern());
  auto n = [](double v){ return std::floor(v) == v && std::fabs(v) < 1e15 ? json((int64_t)v) : json(v); };
  auto pc = [](double v){ return (int)jsRound(v * 100); };
  json& T = st["tracks"];
  for (size_t i = 0; i < T.size() && i < rings.size(); i++){
    const RingSound& r = rings[i]; json& o = T[i];
    o["v"] = pc(r.vol); o["p"] = r.pitch; o["d"] = pc(r.dly); o["rv"] = pc(r.rev); o["ck"] = r.choke ? 1 : 0;
    if (r.bds) o["bd"] = pc(r.bds);
    if (r.pan) o["pn"] = pc(r.pan);
    if (r.dk > 0) o["dk"] = { {"b", r.dkBy}, {"a", pc(r.dk)}, {"r", pc(r.dkBack)} };
    writeSound(r, o);
  }
  json& m = st["mix"];
  m["kit"] = K.kit;
  const FxSettings& F = K.fx;
  m["fx"] = { {"steps", F.steps}, {"fb", n(F.fb)}, {"tone", n(F.tone)}, {"pp", F.pp}, {"size", n(F.size)}, {"dlv", n(F.dlv)}, {"rlv", n(F.rlv)} };
  const BeadsFxSettings& B = K.bfx;
  m["bfx"] = { {"tm", n(B.tm)}, {"tr", n(B.tr)}, {"sz", n(B.sz)}, {"zr", n(B.zr)}, {"sp", n(B.sp)}, {"hr", n(B.hr)}, {"pt", n(B.pt)}, {"pr", n(B.pr)},
               {"dn", n(B.dn)}, {"fb", n(B.fb)}, {"dw", n(B.dw)}, {"rv", n(B.rv)}, {"q", B.q}, {"fz", B.fz ? 1 : 0}, {"sd", B.sd}, {"lv", n(B.lv)} };
  m["bend"] = pc(chordBend); m["wobble"] = pc(chordWobble);
  return st.dump();
}

// ring i goes on under another sound: what it was plays out beside it, whole, with its own inserts and at its own level (its synth fades in its own time, as with a spare)
void Sound::playOut(size_t i, std::unique_ptr<RT>* ready){
  RT& x = *rt_[i]; if (!x.sounds()){ if (ready && *ready) std::swap(*ready, rt_[i]); return; }   // (what comes back is freed elsewhere)
  if (x.synth) x.synth->leave();
  if (x.bsyn) x.bsyn->leave();
  x.home = (int)i; x.fade = GONE; x.hold = (int)(4 * sr_);
  if (gone_.size() >= 2 * MAX_RINGS) for (auto& g : gone_) if (g->hold > 0){ g->hold = 0; break; }   // (one landing after the other: the oldest goes now)
  std::unique_ptr<RT> next; if (ready) next = std::move(*ready); if (!next) next = std::make_unique<RT>(sr_);
  std::swap(next, rt_[i]); gone_.push_back(std::move(next));
}

void Sound::sync(const Engine& E){
  if (rings.size() < E.rings.size()) rings.resize(E.rings.size());
  while (rt_.size() < rings.size()) rt_.emplace_back(new RT(sr_));
  gone_.erase(std::remove_if(gone_.begin(), gone_.end(), [](const std::unique_ptr<RT>& x){ return x->fade <= 0; }), gone_.end());
  if (rt_.size() > rings.size()){   // a ring taken away in the middle of a note fades, or its cut clicks
    for (size_t i = rings.size(); i < rt_.size(); i++){ rt_[i]->home = (int)i; rt_[i]->fade = GONE; rt_[i]->hold = 0; gone_.push_back(std::move(rt_[i])); }
    rt_.resize(rings.size());
  }
  bool anyBeads = false;
  for (size_t i = 0; i < rings.size(); i++){
    RingSound& r = rings[i];
    const std::string kind = r.hasSyn ? r.syn.k : "kit";
    if (kind != rt_[i]->kind && !rt_[i]->spare) playOut(i);   // (dropped in the middle of a note, its engine clicked)
    RT& x = *rt_[i];
    if (kind != x.kind && x.spare && (kind == "kit" || (kind == "plaits" ? !!x.spare->plaits : kind == "braids" ? !!x.spare->braids : !!x.spare->beads))){ x.change(kind); x.kind = kind; x.modKey.clear(); }
    if (kind != x.kind){
      x.synth.reset(); x.bsyn.reset();
      if (kind == "plaits") x.synth.reset(new SynthProc(SynthProc::Plaits, sr_));
      else if (kind == "braids") x.synth.reset(new SynthProc(SynthProc::Braids, sr_));
      else if (kind == "beads") x.bsyn.reset(new BeadsProc(0, sr_));
      x.kind = kind; x.modKey.clear(); x.ud = {};
    }
    if (kind == "plaits" && x.synth){   // its user data: each slot sent once, when it changes
      const std::string want[5] = { r.syn.dx[0], r.syn.dx[1], r.syn.dx[2], r.syn.terrain, r.syn.wavetable };
      const int slot[5] = { UD_DX[0], UD_DX[1], UD_DX[2], UD_TR, UD_WT };
      for (int k = 0; k < 5; k++){
        if (x.ud[(size_t)slot[k]] == want[k]) continue;
        x.ud[(size_t)slot[k]] = want[k];
        std::array<uint8_t, 4096> page; const bool ok = !want[k].empty() && plaitsUserData(want[k], dx7Pack_, ud_.get(), page);
        x.synth->userData(slot[k], ok ? page.data() : nullptr);
      }
    }
    // the inserts: the same effect keeps its state
    std::array<const InsSlot*, 3> sl{ { nullptr, nullptr, nullptr } };
    for (int k = 0; k < 3; k++) if (r.insOn[k]) sl[k] = &r.ins[k];
    x.rack.setFx(sl);
    x.rack.base.lv = 0.8 * r.vol; x.rack.base.pan = r.pan; x.rack.base.sd = r.dly; x.rack.base.sr = r.rev; x.rack.base.sb = r.bds;
    if (r.bds > 0) anyBeads = true;
    if (i < E.rings.size()) for (ModRuntime* M : x.mods(true)) M->setMod(E.rings[i].mod);
    x.rack.follow(true);   // its level, always: for rings that follow it (fol:N), the live view and OSC out
  }
  if (anyBeads) master.wantBeads();
  if (master.bfx.sd >= 0) master.wantBeads();
}

double Sound::level(int i) const { return i >= 0 && i < (int)rt_.size() ? rt_[i]->rack.level() : 0; }
void Sound::live(LiveState& s) const {
  for (int i = 0; i < s.nRings && i < MAX_RINGS; i++){
    LiveRing& r = s.rings[i];
    if (i >= (int)rt_.size()){ r.env = r.lfo1 = r.lfo2 = r.duck = 0; r.duckBy = -1; for (float& v : r.route) v = 0; for (float& v : r.lock) v = -1; continue; }
    const RT& x = *rt_[(size_t)i]; const RingProc& rack = x.rack;
    r.env = (float)rack.level(); r.lfo1 = (float)rack.M.lfoAt(0, s.time); r.lfo2 = (float)rack.M.lfoAt(1, s.time);
    const bool dk = i < (int)rings.size() && rings[(size_t)i].dk > 0 && rings[(size_t)i].dkBy != i && rings[(size_t)i].dkBy >= 0 && rings[(size_t)i].dkBy < s.nRings;
    r.duckBy = dk ? rings[(size_t)i].dkBy : -1; r.duck = (float)(x.duck.amt * x.duck.e); r.env *= 1 - r.duck;
    const RT::Last* n = nullptr; for (int k = 0; k < std::min(8, x.nLast); k++){ const auto& l = x.last[(size_t)k]; if (l.at <= s.time && (!n || l.at > n->at)) n = &l; }
    rack.M.live(n ? &n->n : nullptr, s.time, r.route, LIVE_ROUTES, r.pos >= 0 ? s.time - r.frac * r.rdur : -1);
    for (size_t k = 0; k < 5; k++) r.lock[k] = n ? (float)n->pl[k] : -1.f;
  }
}

void Sound::stop(double at){
  (void)at;
  for (auto& x : rt_){
    x->duck.n = 0; x->nLast = 0;
    if (x->synth) x->synth->stop();
    if (x->bsyn) x->bsyn->stop();
    if (x->spare){ if (x->spare->plaits) x->spare->plaits->stop(); if (x->spare->braids) x->spare->braids->stop(); if (x->spare->beads) x->spare->beads->stop(); }
  }
}

// the sources of a note: its velocity, its pitch, its random draw, the step's lanes
static NoteCtx noteCtx(const NoteEvent& e, int note){
  NoteCtx nc; nc.vel = clampd2(e.vel / 127.0, 0, 1); nc.key = clampd2((note - 60) / 24.0, -1, 1); nc.rnd = e.rnd; nc.la = e.la; nc.lb = e.lb; nc.hi = e.hi; nc.q = e.q; return nc;
}

void Sound::play(const NoteEvent& e, const Engine& E){
  plays++;
  if (e.ring < 0 || e.ring >= (int)rt_.size() || e.ring >= (int)E.rings.size()) return;
  RT& x = *rt_[e.ring]; const RingSound& r = rings[e.ring]; const Ring& ring = E.rings[e.ring];
  // modHit: every ring listening to this ring's hits hears it
  static const std::string HIT[8] = { "hit:0", "hit:1", "hit:2", "hit:3", "hit:4", "hit:5", "hit:6", "hit:7" };
  const std::string& hid = HIT[std::min(7, e.ring)];
  for (size_t j = 0; j < rt_.size() && j < E.rings.size(); j++){
    bool listens = false; for (const auto& rt : E.rings[j].mod.routes) if (rt.s == hid || rt.v == hid){ listens = true; break; }
    if (listens) for (ModRuntime* M : rt_[j]->mods()) M->hit(e.ring, e.at);
    if (j < rings.size() && rings[j].dk > 0 && rings[j].dkBy == e.ring && (int)j != e.ring) rt_[j]->duck.hit(e.at);
  }
  x.last[(size_t)(x.nLast++ & 7)] = { e.at, ModRuntime::note(e.at, x.rack.M.beat(e.at), (e.dur ? e.dur : 0.1) * 0.9, noteCtx(e, r.hasSyn ? std::max(0, std::min(127, e.note + r.pitch + 12 * r.syn.oc)) : e.note)), e.pl };
  if (master.bfx.sd == e.ring && master.beads()){ ProcNote p; p.at = e.at; p.len = (e.rd ? e.rd : 60 / E.bpm / 4) * 0.9; master.beads()->note(p); }   // its hits seed the Beads send
  const double time = e.at, stepLen = e.dur, grp = e.grp ? e.grp : e.at;
  if (r.hasSyn){   // braidsNote()
    const SynthSettings& S = r.syn;
    const int note = std::max(0, std::min(127, e.note + r.pitch + 12 * S.oc));
    const double amp = std::pow(std::max(0.04, e.vel / 127.0), 1.2) * (e.gain ? e.gain : 1);
    const NoteCtx nc = noteCtx(e, note);
    // lockedSyn: the step's locks over the panel
    SynthSettings L = S; const int NM = S.k == "plaits" ? N_MODELS_PLAITS : S.k == "beads" ? N_BANKS_BEADS : N_MODELS_BRAIDS;
    const bool hasPl = e.pl[0] >= 0 || e.pl[1] >= 0 || e.pl[2] >= 0 || e.pl[3] >= 0 || e.pl[4] >= 0;
    if (hasPl){
      if (e.pl[4] >= 0) L.m = std::min(NM - 1, (int)std::floor(e.pl[4] * NM));
      if (S.k == "plaits"){ if (e.pl[0] >= 0) L.ti = e.pl[0]; if (e.pl[1] >= 0) L.mo = e.pl[1]; if (e.pl[2] >= 0) L.ha = e.pl[2]; if (e.pl[3] >= 0) L.pd = e.pl[3]; }
      else if (S.k == "beads"){ if (e.pl[0] >= 0) L.sz = e.pl[0]; if (e.pl[1] >= 0) L.sp = e.pl[1]; if (e.pl[2] >= 0) L.tm = e.pl[2]; if (e.pl[3] >= 0) L.dn = e.pl[3]; }
      else { if (e.pl[0] >= 0) L.ti = e.pl[0]; if (e.pl[1] >= 0) L.co = e.pl[1]; if (e.pl[3] >= 0) L.sh = e.pl[3]; }
    }
    ProcNote rn; rn.at = time; rn.nc = nc; rn.len = stepLen * 0.9; rn.hasNote = true; rn.note = note;
    if (scope) scope->note(e.ring, time, S.k == "beads" ? 0.f : ScopeTap::hzOf(note));
    if (S.k == "beads"){
      ProcNote p = rn; Knobs& k = p.k; grainsNote(L, k);
      if (hasPl){ const char* map[5] = { "sz", "sp", "tm", "dn", "fb" }; for (int i = 0; i < 5; i++) if (e.pl[i] >= 0){ p.pin.set(map[i], k.get(map[i], 0)); p.hasPin = true; } }
      if (x.bsyn) x.bsyn->note(p);
    } else if (x.synth){
      SynthNote n = synthNote(L, e.vel / 127.0);   // the knobs and the envelope
      n.at = time; n.note = note; n.amp = amp; n.len = stepLen * 0.9; n.grp = grp; n.mono = r.choke; n.nc = nc;
      if (S.k == "plaits"){
        if (hasPl){ const SynthField map[5] = { SF_TI, SF_MO, SF_HA, SF_DECAY, SF_M }; for (int i = 0; i < 5; i++) if (e.pl[i] >= 0) n.pin.set(map[i], n.k.v[map[i]]); }
      } else {
        if (hasPl){ const int keys[3] = { 0, 1, 4 }; const SynthField map[3] = { SF_TI, SF_CO, SF_M }; for (int i = 0; i < 3; i++) if (e.pl[keys[i]] >= 0) n.pin.set(map[i], n.k.v[map[i]]); }
        if (!L.av && x.rack.M.has("s.sh")){   // Shape is Euclid's envelope, set as the note starts
          const ModNote mn = ModRuntime::note(time, x.rack.M.beat(time), (stepLen ? stepLen : 0.1) * 0.9, nc);
          const Env env = braidsEnv(clampd2(L.sh + x.rack.M.sum("s.sh", &mn, time, true), 0, 1));
          n.a = env.a; n.d = env.d; n.hold = env.hold; n.r = env.r;
        }
      }
      x.synth->note(n);
    }
    x.rack.note(rn);
    return;
  }
  // samples (and the acid and dub kits' live voices)
  const NoteCtx nc = noteCtx(e, e.note);
  ProcNote rn; rn.at = time; rn.nc = nc; rn.len = stepLen * 0.9; rn.hasNote = true; rn.note = (ring.role == "note" ? e.note : 48) + r.pitch;
  x.rack.note(rn);
  auto modAt = [&](const char* dst){ if (!x.rack.M.has(dst)) return 0.0; const ModNote mn = ModRuntime::note(time, x.rack.M.beat(time), (stepLen ? stepLen : 0.1) * 0.9, nc); return x.rack.M.sum(dst, &mn, time, true); };
  const double kpt = modAt("k.pt") * 24, kdc = modAt("k.dc"), kst = modAt("k.st");
  SampleRing t; t.index = e.ring; t.custom = r.custom; t.buffer = r.custom ? r.buffer : kitSample(e.ring); t.own = !r.custom && ownKitSound(e.ring); t.start = r.start; t.end = r.end; t.choke = r.choke; t.pitch = r.pitch; t.noteRole = ring.role == "note";
  TrigEv ev; ev.note = e.note; ev.vel = e.vel; ev.gain = e.gain; ev.pitched = e.pitched;
  const bool liveVoice = !t.custom && e.ring == 3 && (kit == "acid" || kit == "dub");   // the acid and dub kits' fourth ring plays its notes
  if (scope) scope->note(e.ring, time, liveVoice && e.pitched ? ScopeTap::hzOf(e.note + r.pitch) : 0.f);
  triggerSample(x.voices, t, kit, time, ev, e.gs, grp, kpt, kdc, kst, E.bpm, chordBend, chordWobble);
}

std::shared_ptr<const wa::Buffer> Sound::sampleOf(int i, double* start, double* end) const {
  if (i < 0 || i >= (int)rings.size()) return nullptr;
  const RingSound& r = rings[(size_t)i];
  if (r.hasSyn || (!r.custom && i == 3 && (kit == "acid" || kit == "dub"))) return nullptr;
  if (start) *start = r.custom ? r.start : 0;
  if (end) *end = r.custom ? r.end : 0;
  return r.custom ? r.buffer : kitSample(i);
}

// the clock and the hands, as every audio-thread node gets them
void Sound::modsToAll(const Engine& E){
  double at, beat, bpm; E.modClock(at, beat, bpm);
  static const std::string FOL[8] = { "fol:0", "fol:1", "fol:2", "fol:3", "fol:4", "fol:5", "fol:6", "fol:7" };
  static const std::string MAC[4] = { "m1", "m2", "m3", "m4" };
  const double heard = now(); double mac[4]; for (int k = 0; k < 4; k++) mac[k] = E.macroNow(k, heard);
  int ri = -1; for (auto& x : rt_){ ri++; for (ModRuntime* M : x->mods()){
    M->clock(bpm, at, beat);
    for (const auto& g : E.globals) M->setGlobal(g.first, g.second);
    for (int k = 0; k < 4; k++) M->setGlobal(MAC[k], mac[k]);
    for (int l = 0; l < MOTION_LANES; l++) if (M->hasMotion(l)) M->setMotion(l, E.motionNow(ri, l, heard));
    M->setGlobal("flow", E.flowOn ? 1 : 0);
    for (size_t j = 0; j < rt_.size() && j < 8; j++) M->setGlobal(FOL[j], rt_[j]->rack.level());
  } }
  if (master.bpm != E.bpm){ master.bpm = E.bpm; master.apply(now()); }
  // masterMods(): routes into the master effects, from every ring that has them
  static const char* GD[6] = { "g.dj", "g.dfb", "g.dtn", "g.dwb", "g.dlv", "g.rlv" };
  double G[6] = { 0, 0, 0, 0, 0, 0 }; unsigned has = 0;
  const double t = now();
  for (auto& x : rt_){
    ModRuntime& M = x->rack.M; if (!M.any()) continue;
    bool any = false; for (int k = 0; k < 6; k++) if (M.has(GD[k])){ any = true; break; }
    if (!any) continue;
    NoteCtx nc; nc.vel = 0.8; const ModNote mn = ModRuntime::note(t, M.beat(t), 60 / std::max(1.0, E.bpm) / 4 * 0.9, nc);
    for (int k = 0; k < 6; k++) if (M.has(GD[k])){ G[k] += M.sum(GD[k], &mn, t, true); has |= 1u << k; }
  }
  if (masterHad_ & ~has) master.apply(t);   // what nothing moves any more goes back to its knob
  if (has) master.masterMods(t, G[0], G[1], G[2], G[3], G[4], G[5], has);
  masterHad_ = has;
}

// a ring's DUCK, on all it sends out: down in about 3 ms from the source's hit, there for 20, and back
void Sound::duck(size_t xi, const Engine& E, int Q){
  RT& x = *rt_[xi]; RT::Duck& D = x.duck; const double want = xi < rings.size() && rings[xi].dkBy != (int)xi && rings[xi].dkBy >= 0 && rings[xi].dkBy < (int)E.rings.size() ? rings[xi].dk : 0;
  if (want <= 0 && D.amt < 1e-4){ D.amt = D.e = 0; D.n = D.hold = 0; D.k = -1; return; }
  const double t0 = now(), dt = 1 / sr_;
  if (want > 0){   // a source that isn't heard plays no notes: its steps are read instead
    const Ring& s = E.rings[(size_t)rings[xi].dkBy]; const double g = E.stepAt(t0);
    if (g < 0 || !E.hushed(s) || s.n <= 0 || s.mode == Mode::Reply) D.k = -1;
    else { const int64_t k = (int64_t)std::floor(g * (s.spd > 0 ? s.spd : 1) + 1e-9); if (k != D.k){ D.k = k; if (E.stepHit(s, E.ringPos(s, k))) D.hit(t0); } }
  }
  const double tau = RingSound::duckTau(xi < rings.size() ? rings[xi].dkBack : 0.35), up = 1 - std::exp(-dt / 0.0007), dn = std::exp(-dt / tau), sm = 1 - std::exp(-dt / 0.008);
  for (int i = 0; i < Q; i++){
    while (D.n && D.at[0] <= t0 + i * dt){ D.hold = (int)(0.023 * sr_); for (int j = 1; j < D.n; j++) D.at[(size_t)j - 1] = D.at[(size_t)j]; D.n--; }
    if (D.hold > 0){ D.hold--; D.e += (1 - D.e) * up; } else D.e *= dn;
    D.amt += (want - D.amt) * sm; const float k = (float)(1 - D.amt * D.e);
    for (auto& o : x.outs) o[(size_t)i] *= k;
  }
}

// EUCLID_PROF=1: where the time goes, per part, printed when the engine is destroyed
namespace { struct Prof { double t[8] = {}; bool on = std::getenv("EUCLID_PROF") != nullptr;
  ~Prof(){ if (!on) return; const char* n[8] = { "mods", "synths", "beads synths", "samples", "racks", "master", "", "" }; for (int i = 0; i < 6; i++) std::fprintf(stderr, "  %-14s %8.3f s\n", n[i], t[i]); } } g_prof;
  struct Tick { int i; std::chrono::steady_clock::time_point a; Tick(int k) : i(k), a(std::chrono::steady_clock::now()) {} ~Tick(){ if (g_prof.on) g_prof.t[i] += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count(); } }; }
void Sound::quantum(float* L, float* R, const Engine& E){
  const int Q = 128;
  { Tick k(0); modsToAll(E); }
  static thread_local std::vector<float> bus[8]; for (auto& b : bus){ b.assign(Q, 0.f); }
  const size_t nr = rt_.size();
  auto play = [&](RT& x){
    std::fill(x.inL.begin(), x.inL.end(), 0.f); std::fill(x.inR.begin(), x.inR.end(), 0.f);
    if (x.synth){ Tick k(1); x.synth->process(x.inL.data(), Q, frame_); std::copy(x.inL.begin(), x.inL.end(), x.inR.begin()); }
    if (x.bsyn){ Tick k(2); x.bsyn->process(nullptr, nullptr, x.inL.data(), x.inR.data(), Q, frame_); }
    if (x.spare){   // what it played before, fading
      float* a = x.vbuf.data(); float* b = x.vbuf2.data();
      for (auto* p : { x.spare->plaits.get(), x.spare->braids.get() }) if (p && p->busy()){ Tick k(1);
        std::fill(a, a + Q, 0.f); p->process(a, Q, frame_); for (int i = 0; i < Q; i++){ x.inL[i] += a[i]; x.inR[i] += a[i]; }
      }
      if (x.spare->beads && x.spare->beads->busy()){ Tick k(2); x.spare->beads->process(nullptr, nullptr, a, b, Q, frame_); for (int i = 0; i < Q; i++){ x.inL[i] += a[i]; x.inR[i] += b[i]; } }
    }
    if (x.voices.active()){ Tick k(3);
      float* m = x.vbuf.data(); std::fill(m, m + Q, 0.f); x.voices.render(m, Q, frame_);
      for (int i = 0; i < Q; i++){ x.inL[i] += m[i]; x.inR[i] += m[i]; }
    }
    float* outs[4][2]; for (int o = 0; o < 4; o++){ outs[o][0] = x.outs[2 * o].data(); outs[o][1] = x.outs[2 * o + 1].data(); }
    { Tick k(4); x.rack.process(x.inL.data(), x.inR.data(), outs, Q, frame_); }
    x.top = 0; for (auto& o : x.outs) for (float v : o) x.top = std::max(x.top, std::fabs(v));
  };
  for (auto& g : gone_){   // those on their way out (as far down as DUCK had them)
    RT& x = *g; x.ran = x.fade > 0; if (!x.ran) continue;
    play(x);
    const float k = (float)(1 - x.duck.amt * x.duck.e); const bool on = x.hold > 0;
    for (int i = 0; i < Q; i++) for (auto& o : x.outs) o[(size_t)i] *= on ? k : k * (float)std::max(0, x.fade - i) / GONE;
    if (on) x.hold = x.sounds() ? x.hold - Q : 0; else x.fade -= Q;
    if ((size_t)x.home >= nr) for (int b = 0; b < 8; b++) for (int i = 0; i < Q; i++) bus[b][i] += x.outs[b][i];
  }
  for (size_t xi = 0; xi < nr; xi++){
    RT& x = *rt_[xi];
    play(x);
    duck(xi, E, Q);
    for (auto& g : gone_) if (g->ran && (size_t)g->home == xi) for (int b = 0; b < 8; b++) for (int i = 0; i < Q; i++) x.outs[b][i] += g->outs[b][i];   // (its own output has both: an export's file for it, too)
    if (scope) scope->write((int)xi, x.outs[0].data(), x.outs[1].data(), Q);
    if (taps) taps->out((int)xi, x.outs[0].data(), x.outs[1].data(), Q);
    for (int b = 0; b < 8; b++) for (int i = 0; i < Q; i++) bus[b][i] += x.outs[b][i];
  }
  const float* mix[2] = { bus[0].data(), bus[1].data() }; const float* dly[2] = { bus[2].data(), bus[3].data() };
  const float* rev[2] = { bus[4].data(), bus[5].data() }; const float* bds[2] = { bus[6].data(), bus[7].data() };
  float fxOut[3][2][Q]; if (taps) for (int f = 0; f < 3; f++) for (int c = 0; c < 2; c++) master.tap[f][c] = fxOut[f][c];
  { Tick k(5); master.process(mix, dly, rev, bds, L, R, Q, frame_); }
  if (taps) for (int f = 0; f < 3; f++){ taps->out(-1 - f, fxOut[f][0], fxOut[f][1], Q); master.tap[f][0] = master.tap[f][1] = nullptr; }
  frame_ += Q;
  if (scope) scope->clock(now());
}

// denormals (tiny numbers in decaying resonators and reverbs) are flushed to zero while the engine runs: on a CPU they
// can cost a hundred times a normal number. (JUCE's ScopedNoDenormals does the same.)
namespace { struct NoDenormals {
#if defined(__SSE__) || defined(__x86_64__)
  unsigned int old; NoDenormals() : old(_mm_getcsr()) { _mm_setcsr(old | 0x8040); } ~NoDenormals(){ _mm_setcsr(old); }
#elif defined(__aarch64__)
  uint64_t old; NoDenormals(){ asm volatile("mrs %0, fpcr" : "=r"(old)); asm volatile("msr fpcr, %0" :: "r"(old | (1ull << 24))); } ~NoDenormals(){ asm volatile("msr fpcr, %0" :: "r"(old)); }
#endif
}; }
void Sound::process(float* L, float* R, int n, const Engine& E){
  NoDenormals nd;
  // whole quanta straight through; a block that isn't a multiple of 128 is served from a one-quantum buffer
  static thread_local std::vector<float> qL(128), qR(128); static thread_local int have = 0; static thread_local const Sound* owner = nullptr;
  if (owner != this){ owner = this; have = 0; }
  int i = 0;
  while (i < n){
    if (have){ const int take = std::min(have, n - i); const int from = 128 - have; std::copy(qL.begin() + from, qL.begin() + from + take, L + i); std::copy(qR.begin() + from, qR.begin() + from + take, R + i); have -= take; i += take; continue; }
    if (n - i >= 128){ quantum(L + i, R + i, E); i += 128; }
    else { quantum(qL.data(), qR.data(), E); have = 128; }
  }
}

}  // namespace euclid
