#include "WhatMoves.h"
#include "App.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

using euclid::Mode; using euclid::ModRoute; using euclid::Ring; using euclid::RingSound;

namespace moves {
static bool starts(const std::string& s, const char* p){ return s.rfind(p, 0) == 0; }
static bool among(const std::string& k, std::initializer_list<const char*> L){ for (auto* x : L) if (k == x) return true; return false; }
static bool source(const euclid::Engine& E, const std::string& s){   // a ring that's gone moves nothing
  if (!starts(s, "hit:") && !starts(s, "fol:")) return !s.empty();
  const int i = std::atoi(s.c_str() + 4); return i >= 0 && i < (int)E.rings.size();
}
bool reaches(const euclid::Engine& E, const euclid::Sound& S, int ring, const ModRoute& r){
  if (ring < 0 || ring >= (int)E.rings.size() || ring >= (int)S.rings.size() || r.d.size() < 3) return false;
  if (!source(E, r.s) || (!r.v.empty() && !source(E, r.v))) return false;
  const Ring& t = E.rings[(size_t)ring]; const RingSound& x = S.rings[(size_t)ring]; const std::string k = r.d.substr(r.d.find('.') + 1);
  switch (r.d[0]){
    case 'a': case 'g': return true;
    case 'q':
      if (starts(r.s, "fol:") || starts(r.v, "fol:")) return false;   // (the sequencer is ahead of the sound: it hears no levels)
      return k == "k" || k == "r" ? t.mode == Mode::Euclid : k[0] == 'm' ? t.mode == Mode::Map : true;
    case 'k': return !x.hasSyn && (x.custom || ring != 3 || !(S.kit == "dub" || (S.kit == "acid" && t.role == "note")));   // (those two kits play their fourth ring live)
    case 's':
      if (!x.hasSyn) return false;
      if (x.syn.k == "plaits") return k == "dc" ? !x.syn.hd : among(k, { "ti", "co", "ha", "pt", "m", "pc", "fa", "ta", "ma", "ax", "acc" });
      if (x.syn.k == "beads") return among(k, { "tm", "tr", "sz", "zr", "sp", "hr", "pt", "pr", "dn", "dw", "rv", "m" });
      return k == "sh" ? !x.syn.av : among(k, { "ti", "co", "pt", "m", "bt", "rt", "aa", "ad", "af", "at", "ac", "dr", "sg" });
    case 'x': { const int i = r.d[1] - '1'; if (i < 0 || i > 2 || !x.insOn[(size_t)i]) return false; const std::string& f = x.ins[(size_t)i].k;   // (an insert's knobs; its choices take no routes)
      if (f == "filter") return among(k, { "cut", "res", "drv", "kt" }); if (f == "drive") return among(k, { "drv", "fold", "tone", "mix" }); if (f == "crush") return among(k, { "bits", "rate", "mix" });
      if (f == "delay") return among(k, { "fb", "tone", "wob", "mix" }); if (f == "beads") return among(k, { "tm", "sz", "sp", "dn", "pt", "fb", "dw", "rv" });
      if (f == "rings") return among(k, { "st", "br", "dm", "ps", "pt", "mix" }); return f == "warps" && among(k, { "al", "ti", "lc", "lm", "pt", "mix" }); }
    default: return false;
  }
}
uint64_t stamp(const euclid::Engine& E, const euclid::Sound& S, int ring){
  uint64_t h = 1469598103934665603ull; auto mix = [&](uint64_t v){ h = (h ^ v) * 1099511628211ull; h ^= h >> 29; };
  auto word = [&](const std::string& s){ for (char c : s) mix((uint64_t)(unsigned char)c); mix(256); }; auto num = [&](double d){ uint64_t v; static_assert(sizeof v == sizeof d, "a double"); std::memcpy(&v, &d, sizeof v); mix(v); };
  mix(E.rings.size()); for (const auto& t : E.rings){ mix((uint64_t)t.ch); word(t.name); } for (const auto& x : S.rings) mix((uint64_t)x.hasSyn * 2 + (uint64_t)x.custom);   // (who's there, and what they're called)
  if (ring < 0 || ring >= (int)E.rings.size() || ring >= (int)S.rings.size()) return h;
  const Ring& t = E.rings[(size_t)ring]; const RingSound& x = S.rings[(size_t)ring];
  for (const auto& r : t.mod.routes){ word(r.s); word(r.d); word(r.v); num(r.a); mix(r.x); }
  for (int l = 0; l < euclid::MOTION_LANES; l++) mix(E.motionOf(ring, l) != nullptr || E.motionHeld(ring, l));
  num(x.dk); mix((uint64_t)x.dkBy); mix((uint64_t)t.mode); mix(t.role == "note"); mix(x.hasSyn); mix(x.custom); word(x.syn.k); mix(x.syn.hd); mix(x.syn.av); word(S.kit);
  for (size_t i = 0; i < 3; i++){ mix(x.insOn[i]); if (x.insOn[i]) word(x.ins[i].k); }
  return h;
}
static eui::Move::Sign signOf(const std::string& s){
  using M = eui::Move;
  if (starts(s, "lfo")) return M::Wave; if (s == "env") return M::Envelope; if (starts(s, "mx") || s == "mt") return M::Dice; if (s == "vel") return M::Strength;
  if (s == "key") return M::Pitch; if (s == "rnd") return M::Random; if (s == "la" || s == "lb") return M::Lane; if (s == "arc") return M::Arc; if (starts(s, "xy")) return M::Pad;
  if (s.size() == 3 && starts(s, "mo")) return M::Hand;
  if (s == "flow") return M::Flow; if (starts(s, "cc:")) return M::Knob; return M::Slope;   // (t1 to t4)
}
static juce::String called(const std::string& s, const euclid::Engine& E, const euclid::Sound& S){   // without " hits" and " level": colour and movement say which
  if (starts(s, "hit:") || starts(s, "fol:")){ const int i = std::atoi(s.c_str() + 4); return App::ringName(i, E.rings[(size_t)i], S).toUpperCase(); }
  return App::srcName(s, E, &S).toUpperCase();
}
std::vector<eui::Move> of(const euclid::Engine& E, const euclid::Sound& S, int ring){
  std::vector<eui::Move> L; if (ring < 0 || ring >= (int)E.rings.size() || ring >= (int)S.rings.size()) return L;
  const Ring& t = E.rings[(size_t)ring]; const RingSound& x = S.rings[(size_t)ring];
  if (x.dk > 0 && x.dkBy >= 0 && x.dkBy < (int)E.rings.size() && x.dkBy != ring){
    eui::Move m; m.from = x.dkBy; m.who = App::ringName(x.dkBy, E.rings[(size_t)x.dkBy], S).toUpperCase(); m.dst = "a.lv"; m.what = App::destName(m.dst).toUpperCase(); m.amount = (float)x.dk; m.hits = true; L.push_back(std::move(m)); }
  for (int k = 0; k < (int)t.mod.routes.size() && k < euclid::LIVE_ROUTES; k++){
    const ModRoute& r = t.mod.routes[(size_t)k]; if (r.x || r.a == 0 || !reaches(E, S, ring, r)) continue;
    if (const int l = moves::lane(r.s); l >= 0 && !E.motionOf(ring, l) && !E.motionHeld(ring, l)) continue;   // (no line in this block)
    eui::Move m; m.route = k; m.src = r.s; m.dst = r.d; m.who = called(r.s, E, S); if (!r.v.empty()) m.by = called(r.v, E, S); m.what = App::destName(r.d).toUpperCase(); m.amount = (float)r.a; m.mix = r.d[0] == 'g';
    if (starts(r.s, "hit:") || starts(r.s, "fol:")){ m.from = std::atoi(r.s.c_str() + 4); m.hits = r.s[0] == 'h'; }
    else if (r.s.size() == 2 && r.s[0] == 'm' && r.s[1] >= '1' && r.s[1] <= '4') m.macro = r.s[1] - '1';
    else { m.sign = signOf(r.s); m.both = starts(r.s, "lfo") || m.sign == eui::Move::Hand || among(r.s, { "mx1", "mx2", "mx3", "key", "rnd" }); }   // (the others go from 0 up: uni() in mod.cpp)
    L.push_back(std::move(m)); }
  std::stable_sort(L.begin(), L.end(), [](const eui::Move& a, const eui::Move& b){ return std::abs(a.amount) > std::abs(b.amount); });
  // the open ring shows three, the rest are in MOD's list. SIDECHAIN isn't in that list, so it's always one of the three
  for (size_t k = 3; k < L.size(); k++) if (L[k].route < 0) std::rotate(L.begin() + 2, L.begin() + (long)k, L.begin() + (long)k + 1);
  return L;
}
}  // namespace moves
