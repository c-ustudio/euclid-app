// The Drone and Live starting points (src/js/63b-presets.js buildDrone, buildLive), built the way the web app builds
// them: on top of the pattern that's there (the rings it keeps or adds, what a preset doesn't set stays as it was),
// with a fresh key and progression from rnd (the web app's Math.random), the Turing and Life loops drawn from the
// engine's run dice, then saved and loaded again as any saved pattern is.
#include "euclid/sound.h"
#include "euclid/limits.h"
#include <cmath>

namespace euclid {
namespace {
// presetRings / presetBase: n rings, each back to a plain sounding ring
void presetRings(Engine& E, Sound& S, int n){
  S.rings.resize(E.rings.size());
  while ((int)E.rings.size() > n && E.removeRing()) S.rings.pop_back();
  while ((int)E.rings.size() < n && E.addRing()){ RingSound r; r.choke = true; S.rings.push_back(r); }   // makeTrack's
  for (size_t i = 0; i < E.rings.size(); i++){
    Ring& t = E.rings[i]; RingSound& r = S.rings[i];
    t.mute = false; t.solo = false; r.hasSyn = false; r.syn = SynthSettings(); r.bzRaw.clear(); t.spd = 1; t.dir = Dir::Fwd;
    r.ins = {}; r.insOn = { { false, false, false } };
    for (auto& c : t.cells) c = Cell();
    r.dly = 0; r.rev = 0; r.bds = 0; r.pan = 0; t.im = 0; t.sw = 0; t.gr = true; t.mod = ModState(); t.k = 0; t.r = 0; t.n = 16;
    t.role = "note"; t.style = "-"; t.scale = "off"; t.oct = 3;
  }
}
// plaits(m, o): Plaits' defaults with model m
SynthSettings plaits(int m){ SynthSettings s; s.k = "plaits"; s.m = m; s.ha = 0.5; s.ti = 0.5; s.mo = 0.5; s.oc = 0; s.pd = 0.5; s.pc = 0.5; s.fa = 0; s.ta = 0; s.ma = 0; s.ax = 0; s.hd = false; return s; }
void syn(RingSound& r, const SynthSettings& s){ r.hasSyn = true; r.syn = s; r.bzRaw.clear(); }
void insert(RingSound& r, int i, const char* kind, std::initializer_list<std::pair<const char*, double>> edits){
  r.ins[(size_t)i] = insNew(kind); r.insOn[(size_t)i] = true;
  for (const auto& e : edits) r.ins[(size_t)i].p.set(e.first, e.second);
}
void role(Ring& t, const char* r, const char* st){ t.role = r; t.style = st; }
// presetFinish: the loops drawn (the run's dice), then through the same path as any saved pattern
std::string finish(Engine& E, Sound& S){
  for (int i = 0; i < (int)E.rings.size(); i++) E.ringChanged(i);
  E.keepSeed = -1;
  const std::string st = S.savePattern(E);
  E.loadPattern(st); S.loadPattern(st, E);
  return S.savePattern(E);
}
}  // namespace

// Drone: a held pad and pedal bass under chords that drift over the pedal, a Turing line struck into Rings, Life
// sparkling high up, and a Reply answering the bells; the arc opens it up over 64 bars
std::string buildDrone(Engine& E, Sound& S, const Rand& rnd){
  presetRings(E, S, 5);
  static const int KEYS[4] = { 2, 9, 4, 7 };
  const int keyRoot = KEYS[(int)std::floor(rnd() * 4)];
  E.setBpm(72); E.evolving = false; E.dejaVu = 0; E.dejaLen = 4;   // (built on the pattern there: a demo's Deja vu doesn't carry over)
  Harmony& H = E.harm;
  H.root = keyRoot; H.scale = "dor"; H.md = "pd"; H.pd = 0; H.n = 8; H.k = 3; H.tension = 0.45; H.colour = 0.6; H.loop = 0; H.strum = 90; H.fixed.clear();
  H.seed = toInt32(rnd() * 2147483647);
  H.arc = Arc(); H.arc.on = true; H.arc.len = 64; H.arc.sh = "arch"; H.arc.ten = 0.3; H.arc.col = 0.35; H.arc.den = 0;
  E.grooveTpl = "off"; E.swing = 50;
  Ring &Pd = E.rings[0], &Bs = E.rings[1], &Bl = E.rings[2], &Sp = E.rings[3], &Ec = E.rings[4];
  RingSound &pd = S.rings[0], &bs = S.rings[1], &bl = S.rings[2], &sp = S.rings[3], &ec = S.rings[4];
  // the pad: Plaits' string machine, held a bar at a time (1/4 speed, tied), into Beads
  { SynthSettings s = plaits(6); s.pd = 1; s.hd = true; s.ti = 0.35; s.mo = 0.6; syn(pd, s); }
  Pd.mode = Mode::Grid; Pd.n = 4; Pd.spd = 0.25; pd.vol = 0.55; pd.rev = 0.6; role(Pd, "chord", "open"); Pd.oct = 3;
  Pd.cells[0].on = true; Pd.cells[0].gt = -1; Pd.cells[0].vel = 80;
  insert(pd, 0, "beads", { {"dw", 0.45}, {"tm", 0.7}, {"sz", 0.8}, {"dn", 0.45}, {"rv", 0.5} });
  Pd.mod = decodeModState(R"({"lfo":[{"w":"drift","r":64},{"w":"sin","r":32}],"td":{"m":"loop","r":128,"sl":0.5,"sh":0.4,"sm":0.2},
    "routes":[{"s":"t1","d":"s.ti","a":0.3},{"s":"lfo1","d":"x1.dn","a":0.3},{"s":"arc","d":"x1.dw","a":0.3}]})");
  // the pedal: a low held note on the key's root
  { SynthSettings s = plaits(8); s.pd = 1; s.hd = true; s.ti = 0.2; s.ha = 0.3; syn(bs, s); }
  Bs.mode = Mode::Grid; Bs.n = 4; Bs.spd = 0.25; bs.vol = 0.6; role(Bs, "bass", "root"); Bs.oct = 1;
  Bs.cells[0].on = true; Bs.cells[0].gt = -1; Bs.cells[0].vel = 90;
  // bells: a Turing line at half speed, the ring's sound struck into a Rings resonator with its reverb
  Bl.mode = Mode::Turing; Bl.n = 16; Bl.spd = 0.5; bl.vol = 0.5; bl.dly = 0.3; bl.rev = 0.3; role(Bl, "note", "-"); Bl.scale = "dor"; Bl.root = keyRoot; Bl.oct = 4;
  Bl.tu = Turing(); Bl.tu.lk = 0.9; Bl.tu.d = 0.35; Bl.tu.o = 2;
  insert(bl, 0, "rings", { {"md", 5}, {"mix", 1}, {"dm", 0.8}, {"br", 0.45} });
  Bl.mod = decodeModState(R"({"td":{"m":"loop","r":64,"sl":0.3,"sh":0.6,"sm":0.6,"sf":0.5},"routes":[{"s":"t1","d":"x1.br","a":0.35},{"s":"t2","d":"x1.st","a":0.4}]})");
  // sparkles: Life at full speed, high and quiet, a fresh seed every 8 times round
  Sp.mode = Mode::Life; Sp.n = 16; sp.vol = 0.35; sp.dly = 0.45; sp.rev = 0.7; role(Sp, "note", "-"); Sp.scale = "pmin"; Sp.root = keyRoot; Sp.oct = 5;
  Sp.ca = Life(); Sp.ca.ru = 90; Sp.ca.d = 0.15; Sp.ca.rs = 8;
  insert(sp, 0, "delay", { {"mix", 0.4}, {"fb", 0.55} });
  // the echo: answers the bells two bars later, upside down, on a soft wavetable
  { SynthSettings s = plaits(13); s.pd = 0.7; s.ti = 0.3; syn(ec, s); }
  Ec.mode = Mode::Reply; ec.vol = 0.35; ec.rev = 0.5; Ec.rp = Reply(); Ec.rp.src = 2; Ec.rp.lag = 2; Ec.rp.fx = "mirror"; Ec.rp.tr = 0;
  return finish(E, S);
}

// Live: a kit to play, on the SEQTRAK's channels. Drum map kick, snare and hats all follow the XY pad, a Turing
// bass, Tonnetz chord stabs and a lead that answers the bass an octave up. Macros: 1 hat density, 2 chords in and
// out, 3 lead in and out, 4 bass octave
std::string buildLive(Engine& E, Sound& S, const Rand& rnd){
  presetRings(E, S, 6);
  E.setBpm(124); E.evolving = false; E.dejaVu = 0; E.dejaLen = 4;
  Harmony& H = E.harm;
  H.root = 9; H.scale = "min"; H.md = "nr"; H.n = 4; H.k = 2; H.tension = 0.3; H.colour = 0.4; H.loop = 4; H.strum = 0; H.fixed.clear(); H.arc = Arc();
  H.seed = toInt32(rnd() * 2147483647);
  E.grooveTpl = "off"; E.swing = 54;
  E.globals["xy.x"] = 0.3; E.globals["xy.y"] = 0.45;   // the pad moves only the drum map
  Ring &K = E.rings[0], &Sn = E.rings[1], &Hh = E.rings[2], &B = E.rings[3], &C = E.rings[4], &L = E.rings[5];
  auto drum = [](Ring& t, const char* v, double d, double cx, int ch){ t.mode = Mode::Map; t.ch = ch; t.mp = DrumMap(); t.mp.v = v; t.mp.x = 0.3; t.mp.y = 0.45; t.mp.d = d; t.mp.cx = cx; t.mp.f = true; };
  drum(K, "bd", 0.55, 0, 1); S.rings[0].vol = 0.9;
  drum(Sn, "sd", 0.5, 0.1, 3); S.rings[1].vol = 0.75;
  drum(Hh, "hh", 0.6, 0.25, 4); S.rings[2].vol = 0.55;
  Hh.mod = decodeModState(R"({"routes":[{"s":"m1","d":"q.md","a":0.4}]})");
  // bass: a Turing line in A minor, mostly locked
  { SynthSettings s = plaits(8); s.pd = 0.45; s.ti = 0.3; s.ha = 0.4; syn(S.rings[3], s); }
  B.mode = Mode::Turing; B.n = 16; B.ch = 8; S.rings[3].vol = 0.7; role(B, "note", "-"); B.scale = "min"; B.root = 9; B.oct = 1;
  B.tu = Turing(); B.tu.lk = 0.92; B.tu.d = 0.55; B.tu.o = 1;
  B.mod = decodeModState(R"({"routes":[{"s":"m4","d":"q.oc","a":0.5}]})");
  // chords: Tonnetz stabs, three over two bars
  { SynthSettings s = plaits(6); s.pd = 0.45; s.ti = 0.4; syn(S.rings[4], s); }
  C.mode = Mode::Euclid; C.n = 16; C.k = 3; C.r = 2; C.ch = 10; S.rings[4].vol = 0.5; S.rings[4].rev = 0.3; role(C, "chord", "smooth"); C.oct = 3;
  C.mod = decodeModState(R"({"routes":[{"s":"m2","d":"q.ch","a":-1}]})");
  // lead: answers the bass an octave up, a bar later
  { SynthSettings s = plaits(9); s.pd = 0.35; s.ti = 0.5; syn(S.rings[5], s); }
  L.mode = Mode::Reply; L.ch = 9; S.rings[5].vol = 0.45; S.rings[5].dly = 0.3; L.rp = Reply(); L.rp.src = 3; L.rp.lag = 1; L.rp.fx = "oct"; L.rp.tr = 0;
  L.mod = decodeModState(R"({"routes":[{"s":"m3","d":"q.ch","a":-1}]})");
  for (const char* m : { "m1", "m2", "m3", "m4" }) E.globals[m] = 0;
  return finish(E, S);
}

// ----- the demos: a genre each, built from Euclid's own parts, with the macros routed so the fader bank moves
// something from the start -----
namespace {
void steps(Ring& t, std::initializer_list<int> on, int vel = 100){ t.mode = Mode::Grid; for (int j : on){ t.cells[(size_t)j].on = true; t.cells[(size_t)j].vel = vel; } }
Cell& cell(Ring& t, int j){ return t.cells[(size_t)j]; }
void macrosOff(Engine& E){ for (const char* m : { "m1", "m2", "m3", "m4" }) E.globals[m] = 0; }
}

std::vector<std::string> demoNames(){ return { "Broken techno", "Patch garden" }; }
std::vector<std::string> patchNames(){ return { "Pendulum", "Ley lines", "Water veins", "Cellular field", "Turing drift" }; }

std::string buildDemo(const std::string& name, Engine& E, Sound& S, const Rand& rnd){
  E.evolving = false; E.dejaVu = 0; E.dejaLen = 4; E.grooveTpl = "off"; E.grooveAmt = 0.7; E.swing = 50; E.harm.arc = Arc(); E.harm.fixed.clear();
  E.harm.seed = toInt32(rnd() * 2147483647);
  S.master.fx = FxSettings();
  if (name == "Broken techno"){
    // a kick that won't sit square, claps with ghosts and rolls, hats on twelve against sixteen, metallic percussion
    // from a Turing loop, a sub on thirteen, ghost ticks from chaos, and phrygian stabs now and then. Macros: 1 the
    // metal and the sub brighter, 2 the stabs out, 3 the claps roll, 4 the delay runs on
    presetRings(E, S, 7); S.setKit("909"); E.setBpm(134); E.swing = 54;
    Harmony& H = E.harm; H.root = 1; H.scale = "phr"; H.md = "fn"; H.n = 8; H.k = 2; H.tension = 0.45; H.colour = 0.3; H.loop = 2; H.strum = 0;
    Ring &K = E.rings[0], &C = E.rings[1], &Hh = E.rings[2], &M = E.rings[3], &B = E.rings[4], &G = E.rings[5], &St = E.rings[6];
    K.mode = Mode::Euclid; K.n = 16; K.k = 3; K.r = 0; S.rings[0].vol = 1.0;
    K.cells[14].pin = 1; K.cells[14].on = true; K.cells[14].vel = 84; K.cells[14].prob = 0.45;   // a kick of yours over it, now and then
    steps(C, { 4, 12 }, 112); cell(C, 7).on = true; cell(C, 7).vel = 46; cell(C, 7).prob = 0.5; cell(C, 15).on = true; cell(C, 15).vel = 70; cell(C, 15).rat = 2; cell(C, 15).prob = 0.3;
    S.rings[1].vol = 0.7; S.rings[1].rev = 0.18;
    Hh.mode = Mode::Euclid; Hh.n = 12; Hh.k = 7; Hh.r = 1; Hh.ac = 0.9; Hh.sw = 58; S.rings[2].vol = 0.62; S.rings[2].pan = 0.2;
    { SynthSettings s = plaits(20); s.ha = 0.62; s.ti = 0.55; s.mo = 0.35; s.pd = 0.3; syn(S.rings[3], s); }
    M.mode = Mode::Turing; M.n = 16; role(M, "note", "-"); M.scale = "phr"; M.root = 1; M.oct = 4; M.tu = Turing(); M.tu.lk = 0.78; M.tu.d = 0.45; M.tu.o = 2; M.ac = 0.6;
    S.rings[3].vol = 0.62; S.rings[3].pan = -0.3; S.rings[3].dly = 0.25;
    M.mod = decodeModState(R"({"routes":[{"s":"m1","d":"s.ti","a":0.4},{"s":"m1","d":"s.co","a":0.3}]})");
    { SynthSettings s = plaits(8); s.ha = 0.2; s.ti = 0.25; s.mo = 0.3; s.pd = 0.38; syn(S.rings[4], s); }
    B.mode = Mode::Euclid; B.n = 13; B.k = 5; B.r = 2; role(B, "bass", "root"); B.oct = 1; S.rings[4].vol = 0.75;
    insert(S.rings[4], 0, "filter", { {"cut", 0.32}, {"res", 0.35}, {"drv", 0.25} });
    B.mod = decodeModState(R"({"routes":[{"s":"m1","d":"x1.cut","a":0.4}]})");
    { SynthSettings s = plaits(23); s.ha = 0.7; s.ti = 0.6; s.mo = 0.2; s.pd = 0.15; syn(S.rings[5], s); }
    G.mode = Mode::Chaos; G.n = 16; G.lg = Logistic(); G.lg.c = 0.9; G.lg.d = 0.65; G.lg.x0 = 0.37; G.ac = 0.5; S.rings[5].vol = 0.36; S.rings[5].pan = 0.45; S.rings[5].rev = 0.15;
    { SynthSettings s = plaits(14); s.ha = 0.4; s.ti = 0.45; s.mo = 0.5; s.pd = 0.35; syn(S.rings[6], s); }
    St.mode = Mode::Euclid; St.n = 16; St.k = 2; St.r = 3; role(St, "chord", "smooth"); St.oct = 3; S.rings[6].vol = 0.5; S.rings[6].dly = 0.45; S.rings[6].rev = 0.3;
    St.mod = decodeModState(R"({"routes":[{"s":"m2","d":"q.ch","a":-1}]})");
    C.mod = decodeModState(R"({"routes":[{"s":"m3","d":"q.rp","a":0.7}]})");
    K.mod = decodeModState(R"({"routes":[{"s":"m4","d":"g.dfb","a":0.45}]})");
    S.master.fx.steps = 3; S.master.fx.fb = 40; S.master.fx.tone = 45; S.master.fx.size = 18;
    E.dejaVu = 0.22; E.dejaLen = 4;
  }
  else if (name == "Patch garden"){
    // 80, modular and slow: bells from a Turing loop at half speed (Tides moving their brightness), a melody from
    // chaos, a held string machine cloud into Beads, a quiet click on thirteen, a drone in the bass, Life sparkling
    // high up; pedal harmony that opens over 64 bars, Evolve on, Deja vu bringing motifs back.
    // Macros: 1 the cloud thicker, 2 the bells brighter, 3 the chaos melody out, 4 more reverb
    presetRings(E, S, 6); S.setKit("default"); E.setBpm(80); E.swing = 50;
    Harmony& H = E.harm; H.root = 2; H.scale = "lyd"; H.md = "pd"; H.pd = 0; H.n = 8; H.k = 3; H.tension = 0.4; H.colour = 0.6; H.loop = 0; H.strum = 90;
    H.arc.on = true; H.arc.len = 64; H.arc.sh = "arch"; H.arc.ten = 0.3; H.arc.col = 0.3;
    Ring &Be = E.rings[0], &Ch = E.rings[1], &Cl = E.rings[2], &Ck = E.rings[3], &Dr = E.rings[4], &Sp = E.rings[5];
    { SynthSettings s = plaits(20); s.ha = 0.55; s.ti = 0.45; s.mo = 0.5; s.pd = 0.6; syn(S.rings[0], s); }
    Be.mode = Mode::Turing; Be.n = 16; Be.spd = 0.5; role(Be, "note", "-"); Be.scale = "lyd"; Be.root = 2; Be.oct = 4; Be.tu = Turing(); Be.tu.lk = 0.82; Be.tu.d = 0.4; Be.tu.o = 2;
    S.rings[0].vol = 0.8; S.rings[0].rev = 0.55; S.rings[0].dly = 0.3; S.rings[0].pan = -0.25;
    Be.mod = decodeModState(R"({"td":{"m":"loop","r":32,"sl":0.4,"sh":0.6,"sm":0.5},"routes":[{"s":"t1","d":"s.ti","a":0.3},{"s":"m2","d":"s.ti","a":0.35},{"s":"m4","d":"g.rlv","a":0.5}]})");
    { SynthSettings s = plaits(12); s.ha = 0.35; s.ti = 0.4; s.mo = 0.55; s.pd = 0.55; syn(S.rings[1], s); }
    Ch.mode = Mode::Chaos; Ch.n = 16; Ch.spd = 0.5; Ch.lg = Logistic(); Ch.lg.c = 0.8; Ch.lg.d = 0.35; Ch.lg.o = 2; Ch.lg.x0 = 0.61; role(Ch, "note", "-"); Ch.scale = "lyd"; Ch.root = 2; Ch.oct = 3;
    S.rings[1].vol = 0.66; S.rings[1].rev = 0.5; S.rings[1].dly = 0.35; S.rings[1].pan = 0.3;
    Ch.mod = decodeModState(R"({"routes":[{"s":"m3","d":"q.ch","a":-1}]})");
    { SynthSettings s = plaits(6); s.ha = 0.5; s.ti = 0.35; s.mo = 0.6; s.pd = 1; s.hd = true; syn(S.rings[2], s); }
    Cl.mode = Mode::Grid; Cl.n = 4; Cl.spd = 0.25; role(Cl, "chord", "open"); Cl.oct = 3; cell(Cl, 0).on = true; cell(Cl, 0).gt = -1; cell(Cl, 0).vel = 80;
    S.rings[2].vol = 0.72; S.rings[2].rev = 0.5;
    insert(S.rings[2], 0, "beads", { {"dw", 0.5}, {"tm", 0.7}, {"sz", 0.75}, {"dn", 0.45}, {"rv", 0.5} });
    Cl.mod = decodeModState(R"({"lfo":[{"w":"drift","r":32},{"w":"sin","r":64}],"routes":[{"s":"lfo1","d":"x1.dn","a":0.25},{"s":"m1","d":"x1.dn","a":0.4},{"s":"m1","d":"x1.sz","a":0.2}]})");
    { SynthSettings s = plaits(18); s.ha = 0.6; s.ti = 0.5; s.mo = 0.3; s.pd = 0.2; syn(S.rings[3], s); }
    Ck.mode = Mode::Euclid; Ck.n = 13; Ck.k = 5; Ck.r = 0; role(Ck, "note", "-"); Ck.scale = "lyd"; Ck.root = 2; Ck.oct = 5; S.rings[3].vol = 0.28; S.rings[3].dly = 0.5; S.rings[3].pan = 0.5;
    { SynthSettings s = plaits(8); s.ha = 0.2; s.ti = 0.2; s.mo = 0.3; s.pd = 1; s.hd = true; syn(S.rings[4], s); }
    Dr.mode = Mode::Grid; Dr.n = 4; Dr.spd = 0.25; role(Dr, "bass", "root"); Dr.oct = 1; cell(Dr, 0).on = true; cell(Dr, 0).gt = -1; cell(Dr, 0).vel = 85; S.rings[4].vol = 0.8;
    { SynthSettings s = plaits(13); s.ha = 0.5; s.ti = 0.6; s.mo = 0.4; s.pd = 0.3; syn(S.rings[5], s); }
    Sp.mode = Mode::Life; Sp.n = 16; Sp.ca = Life(); Sp.ca.ru = 90; Sp.ca.d = 0.15; Sp.ca.rs = 8; role(Sp, "note", "-"); Sp.scale = "pmaj"; Sp.root = 2; Sp.oct = 5;
    S.rings[5].vol = 0.36; S.rings[5].dly = 0.5; S.rings[5].rev = 0.7; S.rings[5].pan = -0.45;
    S.master.fx.steps = 4; S.master.fx.fb = 50; S.master.fx.tone = 45; S.master.fx.size = 34;
    E.setEvolve(true); E.dejaVu = 0.3; E.dejaLen = 8;
  }
  // ----- the evolving patches: each built around one of the generators, and each changing as it goes (the generator's
  // own drift, an endless progression, the arc over 32 or 64 bars, Deja vu's motifs, Evolve). One layout for all of
  // them, so one set of sounds plays any: rings 1-4 drums (a drum machine's pads: kick, snare, hat, percussion),
  // 5 bass, 6 chords, 7 lead, 8 texture, each pitched ring on its own channel (5-8). Macros: 1 the hats busier,
  // 2 the percussion out, 3 the bass jumps an octave, 4 the lead out -----
  else if (name == "Pendulum" || name == "Ley lines" || name == "Water veins" || name == "Cellular field" || name == "Turing drift"){
    presetRings(E, S, 8);
    for (int i = 0; i < 8; i++) E.rings[(size_t)i].ch = i + 1;
    Ring &K = E.rings[0], &Sn = E.rings[1], &Hh = E.rings[2], &Pc = E.rings[3], &B = E.rings[4], &C = E.rings[5], &L = E.rings[6], &T = E.rings[7];
    Harmony& H = E.harm; H.loop = 0; H.strum = 0; H.fixed.clear();
    auto chaos = [](Ring& t, double c, double d, int o, double x0){ t.mode = Mode::Chaos; t.lg = Logistic(); t.lg.c = c; t.lg.d = d; t.lg.o = o; t.lg.x0 = x0; };
    auto turing = [](Ring& t, double lk, double d, int o){ t.mode = Mode::Turing; t.tu = Turing(); t.tu.lk = lk; t.tu.d = d; t.tu.o = o; };
    auto stoch = [](Ring& t, double d, double c){ t.mode = Mode::Stoch; t.so = Stoch(); t.so.d = d; t.so.c = c; };
    auto life = [](Ring& t, int ru, double d, int rs){ t.mode = Mode::Life; t.ca = Life(); t.ca.ru = ru; t.ca.d = d; t.ca.rs = rs; };
    auto map = [](Ring& t, const char* v, double x, double y, double d, double cx){ t.mode = Mode::Map; t.mp = DrumMap(); t.mp.v = v; t.mp.x = x; t.mp.y = y; t.mp.d = d; t.mp.cx = cx; t.mp.f = false; };
    auto pitched = [](Ring& t, const char* scale, int root, int oct){ role(t, "note", "-"); t.scale = scale; t.root = root; t.oct = oct; };
    auto euclid = [](Ring& t, int n, int k, int r){ t.mode = Mode::Euclid; t.n = n; t.k = k; t.r = r; };
    // the macros, the same in each
    auto macros = [&](const char* hats, const char* perc){
      Hh.mod = decodeModState(hats); Pc.mod = decodeModState(perc);
      B.mod = decodeModState(R"({"routes":[{"s":"m3","d":"q.oc","a":0.5}]})");
      L.mod = decodeModState(R"({"routes":[{"s":"m4","d":"q.ch","a":-1}]})");
    };
    if (name == "Pendulum"){
      // Order to chaos at the heart: a kick that pulses steady on the beat, a snare swinging long-short (period 2), hats in a
      // figure of 8, percussion in full chaos, and a lead from the map itself that never quite repeats, mirrored a
      // fifth up by the texture. Tonnetz chords that never loop; the arc breathes over 64 bars; Deja vu brings
      // motifs back changed. On the plugin: Gen A (Order) on each ring slides it from pulse to chaos
      S.setKit("cr78"); E.setBpm(96); E.swing = 52;
      H.root = 4; H.scale = "min"; H.md = "nr"; H.n = 8; H.k = 3; H.tension = 0.35; H.colour = 0.45;
      H.arc.on = true; H.arc.len = 64; H.arc.sh = "arch"; H.arc.ten = 0.3; H.arc.col = 0.3; H.arc.den = 0.3;
      chaos(K, 0.0, 0.45, 1, 0.31); K.spd = 0.5; K.ac = 0.4; S.rings[0].vol = 0.95;   // steady at half speed: on the beat (Order up: it starts to limp)
      chaos(Sn, 0.55, 0.3, 1, 0.47); Sn.ac = 0.5; S.rings[1].vol = 0.7; S.rings[1].rev = 0.2;
      chaos(Hh, 0.76, 0.82, 1, 0.23); Hh.ac = 0.85; S.rings[2].vol = 0.55; S.rings[2].pan = 0.25;
      chaos(Pc, 0.97, 0.45, 1, 0.66); Pc.ac = 0.6; S.rings[3].vol = 0.45; S.rings[3].pan = -0.3; S.rings[3].dly = 0.25;
      { SynthSettings s = plaits(8); s.ha = 0.25; s.ti = 0.3; s.mo = 0.35; s.pd = 0.4; syn(S.rings[4], s); }
      euclid(B, 16, 5, 0); role(B, "bass", "root"); B.oct = 1; S.rings[4].vol = 0.72;
      insert(S.rings[4], 0, "filter", { {"cut", 0.35}, {"res", 0.3}, {"drv", 0.2} });
      { SynthSettings s = plaits(6); s.ha = 0.45; s.ti = 0.35; s.mo = 0.6; s.pd = 0.7; syn(S.rings[5], s); }
      euclid(C, 16, 2, 4); role(C, "chord", "smooth"); C.oct = 3; S.rings[5].vol = 0.42; S.rings[5].rev = 0.4;
      { SynthSettings s = plaits(20); s.ha = 0.5; s.ti = 0.45; s.mo = 0.55; s.pd = 0.5; syn(S.rings[6], s); }
      chaos(L, 0.88, 0.35, 2, 0.58); pitched(L, "min", 4, 4); L.spd = 0.5; S.rings[6].vol = 0.55; S.rings[6].dly = 0.3; S.rings[6].rev = 0.35; S.rings[6].pan = 0.2;
      { SynthSettings s = plaits(18); s.ha = 0.6; s.ti = 0.55; s.mo = 0.4; s.pd = 0.35; syn(S.rings[7], s); }
      T.mode = Mode::Reply; T.rp = Reply(); T.rp.src = 6; T.rp.lag = 1; T.rp.fx = "mirror"; T.rp.tr = 7; S.rings[7].vol = 0.32; S.rings[7].rev = 0.55; S.rings[7].pan = -0.35;
      macros(R"({"routes":[{"s":"m1","d":"q.rp","a":0.6}]})", R"({"routes":[{"s":"m2","d":"q.ch","a":-1}]})");
      S.master.fx.steps = 3; S.master.fx.fb = 40; S.master.fx.tone = 45; S.master.fx.size = 24;
      E.dejaVu = 0.25; E.dejaLen = 8;
    } else if (name == "Ley lines"){
      // The drum maps, drifting: kick, snare and hats each on Grids' map, their places on it moved by slow drifts and
      // Marbles (the groove travels without anyone touching it), the snare's density on a Tides loop; stochastic
      // percussion; a Turing bass that's nearly locked; a melody whose rotation wanders; Life sparkling high.
      // On the plugin: Gen A/B/C on a drum ring are its place on the map and its density
      S.setKit("909"); E.setBpm(122); E.swing = 54;
      H.root = 2; H.scale = "dor"; H.md = "fn"; H.n = 4; H.k = 2; H.tension = 0.3; H.colour = 0.4;
      H.arc.on = true; H.arc.len = 32; H.arc.sh = "build"; H.arc.ten = 0.4; H.arc.col = 0.2; H.arc.den = 0.35;
      map(K, "bd", 0.5, 0.4, 0.55, 0.1); S.rings[0].vol = 0.95;
      K.mod = decodeModState(R"({"lfo":[{"w":"drift","r":64},{"w":"sin","r":128}],"routes":[{"s":"lfo1","d":"q.mx","a":0.35},{"s":"lfo2","d":"q.my","a":0.3}]})");
      map(Sn, "sd", 0.5, 0.6, 0.5, 0.15); S.rings[1].vol = 0.72;
      Sn.mod = decodeModState(R"({"lfo":[{"w":"drift","r":32}],"td":{"m":"loop","r":64,"sl":0.5,"sh":0.5,"sm":0.5},"routes":[{"s":"lfo1","d":"q.mx","a":0.4},{"s":"t1","d":"q.md","a":0.25}]})");
      map(Hh, "hh", 0.5, 0.5, 0.65, 0.3); Hh.ac = 0.6; S.rings[2].vol = 0.55; S.rings[2].pan = 0.2;
      stoch(Pc, 0.3, 0.35); Pc.ac = 0.5; S.rings[3].vol = 0.45; S.rings[3].pan = -0.3; S.rings[3].dly = 0.2;
      { SynthSettings s = plaits(8); s.ha = 0.3; s.ti = 0.35; s.mo = 0.3; s.pd = 0.35; syn(S.rings[4], s); }
      turing(B, 0.96, 0.55, 1); pitched(B, "dor", 2, 1); S.rings[4].vol = 0.72;
      insert(S.rings[4], 0, "filter", { {"cut", 0.4}, {"res", 0.35}, {"drv", 0.25} });
      { SynthSettings s = plaits(14); s.ha = 0.5; s.ti = 0.4; s.mo = 0.5; s.pd = 0.5; syn(S.rings[5], s); }
      euclid(C, 16, 2, 6); role(C, "chord", "open"); C.oct = 3; S.rings[5].vol = 0.4; S.rings[5].dly = 0.3; S.rings[5].rev = 0.3;
      C.mod = decodeModState(R"({"lfo":[{"w":"sh","r":16}],"routes":[{"s":"lfo1","d":"q.ch","a":-0.5}]})");
      { SynthSettings s = plaits(9); s.ha = 0.45; s.ti = 0.5; s.mo = 0.4; s.pd = 0.35; syn(S.rings[6], s); }
      euclid(L, 16, 5, 2); role(L, "melody", "wander"); L.oct = 4; S.rings[6].vol = 0.5; S.rings[6].dly = 0.35; S.rings[6].pan = 0.25;
      { SynthSettings s = plaits(13); s.ha = 0.5; s.ti = 0.6; s.mo = 0.45; s.pd = 0.25; syn(S.rings[7], s); }
      life(T, 90, 0.2, 8); pitched(T, "pmin", 2, 5); T.spd = 0.5; S.rings[7].vol = 0.3; S.rings[7].dly = 0.45; S.rings[7].rev = 0.6; S.rings[7].pan = -0.4;
      macros(R"({"mb":{"r":16,"st":0.2},"routes":[{"s":"mx1","d":"q.my","a":0.4},{"s":"m1","d":"q.md","a":0.4}]})", R"({"routes":[{"s":"m2","d":"q.ch","a":-1}]})");
      L.mod = decodeModState(R"({"mb":{"r":16,"st":0.2},"routes":[{"s":"mx1","d":"q.r","a":0.25},{"s":"m4","d":"q.ch","a":-1}]})");
      S.master.fx.steps = 3; S.master.fx.fb = 35; S.master.fx.tone = 55; S.master.fx.size = 18;
    } else if (name == "Water veins"){
      // Stochastic, with memory: a kick and droplets that wander, hats drawn again as they play, a backbeat that stays,
      // and Deja vu at 0.35 over 8 bars, so what was drawn comes back as motifs with variations instead of noise.
      // The bass and the lead are Grid lines with Improvise on: a few notes of yours, and the chain fills the gaps
      // from them. On the plugin: Gen A/B on a stochastic ring are its density and how often it changes
      S.setKit("acoustic"); E.setBpm(108); E.swing = 56;
      H.root = 5; H.scale = "min"; H.md = "fn"; H.n = 8; H.k = 3; H.tension = 0.3; H.colour = 0.45; H.strum = 25;
      H.arc.on = true; H.arc.len = 64; H.arc.sh = "arch"; H.arc.ten = 0.25; H.arc.col = 0.4; H.arc.den = 0.25;
      stoch(K, 0.35, 0.15); K.ac = 0.5; S.rings[0].vol = 0.95;
      steps(Sn, { 4, 12 }, 105); cell(Sn, 14).on = true; cell(Sn, 14).vel = 60; cell(Sn, 14).prob = 0.3; cell(Sn, 9).on = true; cell(Sn, 9).vel = 45; cell(Sn, 9).prob = 0.4;
      S.rings[1].vol = 0.7; S.rings[1].rev = 0.2;
      stoch(Hh, 0.78, 0.4); Hh.ac = 0.8; Hh.sw = 58; S.rings[2].vol = 0.5; S.rings[2].pan = 0.2;
      stoch(Pc, 0.28, 0.55); S.rings[3].vol = 0.42; S.rings[3].pan = -0.3; S.rings[3].dly = 0.3;
      { SynthSettings s = plaits(8); s.ha = 0.2; s.ti = 0.25; s.mo = 0.3; s.pd = 0.45; syn(S.rings[4], s); }
      steps(B, { 0, 6, 10 }, 100); pitched(B, "min", 5, 1); cell(B, 6).deg = 2; cell(B, 10).deg = 4; B.im = 0.5; S.rings[4].vol = 0.72;
      { SynthSettings s = plaits(12); s.ha = 0.4; s.ti = 0.35; s.mo = 0.55; s.pd = 0.75; syn(S.rings[5], s); }
      euclid(C, 16, 3, 2); role(C, "chord", "smooth"); C.oct = 3; S.rings[5].vol = 0.4; S.rings[5].rev = 0.45;
      { SynthSettings s = plaits(20); s.ha = 0.4; s.ti = 0.5; s.mo = 0.6; s.pd = 0.55; syn(S.rings[6], s); }
      steps(L, { 0, 3, 8, 11 }, 95); pitched(L, "min", 5, 4); L.spd = 0.5; cell(L, 0).deg = 4; cell(L, 3).deg = 2; cell(L, 11).deg = 3; L.im = 0.6;
      S.rings[6].vol = 0.5; S.rings[6].dly = 0.35; S.rings[6].rev = 0.35; S.rings[6].pan = 0.2;
      { SynthSettings s = plaits(18); s.ha = 0.55; s.ti = 0.6; s.mo = 0.35; s.pd = 0.3; syn(S.rings[7], s); }
      stoch(T, 0.25, 0.5); pitched(T, "pmin", 5, 5); T.spd = 0.5; S.rings[7].vol = 0.3; S.rings[7].dly = 0.5; S.rings[7].rev = 0.65; S.rings[7].pan = -0.4;
      macros(R"({"routes":[{"s":"m1","d":"q.rp","a":0.6}]})", R"({"routes":[{"s":"rnd","d":"q.tm","a":0.3},{"s":"m2","d":"q.ch","a":-1}]})");
      S.master.fx.steps = 3; S.master.fx.fb = 45; S.master.fx.tone = 40; S.master.fx.size = 26;
      E.dejaVu = 0.35; E.dejaLen = 8;
    } else if (name == "Cellular field"){
      // Elementary cellular automata, each rule its own character: a steady kick to stand on, the snare from rule 90
      // (Sierpinski), hats from rule 30 (chaos, never reseeded), a bass from rule 110, sparkles from rule 150; the
      // percussion answers the hats thinned out, and the lead answers the bass two bars later an octave up. Tonnetz
      // chords that never loop. On the plugin: Gen A/B on a Life ring are its seed density and its rule
      S.setKit("dmx"); E.setBpm(100); E.swing = 50;
      H.root = 7; H.scale = "lyd"; H.md = "nr"; H.n = 8; H.k = 2; H.tension = 0.3; H.colour = 0.5;
      H.arc.on = true; H.arc.len = 64; H.arc.sh = "arch"; H.arc.ten = 0.3; H.arc.col = 0.5; H.arc.den = 0.3;
      euclid(K, 16, 4, 0); K.ac = 0.3; S.rings[0].vol = 0.95;
      life(Sn, 90, 0.2, 8); S.rings[1].vol = 0.65; S.rings[1].rev = 0.2;
      life(Hh, 30, 0.5, 0); Hh.ac = 0.7; S.rings[2].vol = 0.5; S.rings[2].pan = 0.25;
      Pc.mode = Mode::Reply; Pc.rp = Reply(); Pc.rp.src = 2; Pc.rp.lag = 1; Pc.rp.fx = "thin"; Pc.rp.tr = 0; S.rings[3].vol = 0.45; S.rings[3].pan = -0.3; S.rings[3].dly = 0.3;
      { SynthSettings s = plaits(8); s.ha = 0.3; s.ti = 0.3; s.mo = 0.35; s.pd = 0.4; syn(S.rings[4], s); }
      life(B, 110, 0.3, 16); pitched(B, "lyd", 7, 1); S.rings[4].vol = 0.7;
      insert(S.rings[4], 0, "filter", { {"cut", 0.38}, {"res", 0.3}, {"drv", 0.2} });
      { SynthSettings s = plaits(6); s.ha = 0.5; s.ti = 0.4; s.mo = 0.55; s.pd = 0.8; syn(S.rings[5], s); }
      euclid(C, 12, 2, 0); role(C, "chord", "root"); C.oct = 3; S.rings[5].vol = 0.4; S.rings[5].rev = 0.45;
      { SynthSettings s = plaits(9); s.ha = 0.45; s.ti = 0.45; s.mo = 0.45; s.pd = 0.35; syn(S.rings[6], s); }
      L.mode = Mode::Reply; L.rp = Reply(); L.rp.src = 4; L.rp.lag = 2; L.rp.fx = "oct"; L.rp.tr = 0; S.rings[6].vol = 0.48; S.rings[6].dly = 0.35; S.rings[6].pan = 0.2;
      { SynthSettings s = plaits(20); s.ha = 0.6; s.ti = 0.65; s.mo = 0.4; s.pd = 0.4; syn(S.rings[7], s); }
      life(T, 150, 0.15, 8); pitched(T, "pmaj", 7, 5); T.spd = 0.5; S.rings[7].vol = 0.3; S.rings[7].dly = 0.45; S.rings[7].rev = 0.6; S.rings[7].pan = -0.4;
      macros(R"({"routes":[{"s":"m1","d":"q.rp","a":0.6}]})", R"({"routes":[{"s":"m2","d":"q.ch","a":-1}]})");
      S.master.fx.steps = 3; S.master.fx.fb = 40; S.master.fx.tone = 50; S.master.fx.size = 22;
    } else {   // Turing drift
      // Turing machines: hats and percussion as rhythms that slowly mutate, a bass and a lead as melodies that do (the
      // lead at half speed), all mostly locked so phrases repeat a while before they shift; a kick and a clap that
      // Evolve nudges every few bars; accents on the hats; chaos sparkling on top; pedal harmony with an arc that
      // builds over 32 bars. On the plugin: Gen A/B on a Turing ring are its lock (how rarely it changes) and density
      S.setKit("606"); E.setBpm(118); E.swing = 54;
      H.root = 0; H.scale = "dor"; H.md = "pd"; H.pd = 0; H.n = 8; H.k = 3; H.tension = 0.4; H.colour = 0.5;
      H.arc.on = true; H.arc.len = 32; H.arc.sh = "build"; H.arc.ten = 0.35; H.arc.col = 0.3; H.arc.den = 0.2;   // (thinning gently: the phrases stay recognisable)
      euclid(K, 16, 4, 0); K.ac = 0.35; S.rings[0].vol = 0.95;
      euclid(Sn, 16, 2, 4); S.rings[1].vol = 0.68; S.rings[1].rev = 0.15;
      turing(Hh, 0.96, 0.7, 1); Hh.ac = 0.9; Hh.sw = 58; S.rings[2].vol = 0.5; S.rings[2].pan = 0.25;
      turing(Pc, 0.92, 0.35, 1); Pc.n = 12; S.rings[3].vol = 0.42; S.rings[3].pan = -0.3; S.rings[3].dly = 0.25;
      { SynthSettings s = plaits(8); s.ha = 0.25; s.ti = 0.3; s.mo = 0.3; s.pd = 0.4; syn(S.rings[4], s); }
      turing(B, 0.97, 0.5, 1); pitched(B, "dor", 0, 1); S.rings[4].vol = 0.72;
      insert(S.rings[4], 0, "filter", { {"cut", 0.36}, {"res", 0.4}, {"drv", 0.3} });
      { SynthSettings s = plaits(14); s.ha = 0.5; s.ti = 0.35; s.mo = 0.5; s.pd = 0.55; syn(S.rings[5], s); }
      euclid(C, 16, 3, 2); role(C, "chord", "smooth"); C.oct = 3; S.rings[5].vol = 0.4; S.rings[5].rev = 0.35;
      { SynthSettings s = plaits(13); s.ha = 0.45; s.ti = 0.5; s.mo = 0.45; s.pd = 0.4; syn(S.rings[6], s); }
      turing(L, 0.94, 0.45, 2); pitched(L, "dor", 0, 4); L.spd = 0.5; S.rings[6].vol = 0.5; S.rings[6].dly = 0.35; S.rings[6].rev = 0.3; S.rings[6].pan = 0.2;
      { SynthSettings s = plaits(18); s.ha = 0.6; s.ti = 0.6; s.mo = 0.3; s.pd = 0.3; syn(S.rings[7], s); }
      chaos(T, 0.85, 0.3, 2, 0.44); pitched(T, "dor", 0, 5); T.spd = 0.5; S.rings[7].vol = 0.3; S.rings[7].dly = 0.5; S.rings[7].rev = 0.55; S.rings[7].pan = -0.4;
      macros(R"({"routes":[{"s":"m1","d":"q.rp","a":0.6}]})", R"({"routes":[{"s":"m2","d":"q.ch","a":-1}]})");
      S.master.fx.steps = 3; S.master.fx.fb = 38; S.master.fx.tone = 50; S.master.fx.size = 20;
      E.setEvolve(true);
    }
  } else return {};
  macrosOff(E);
  return finish(E, S);
}

}  // namespace euclid
