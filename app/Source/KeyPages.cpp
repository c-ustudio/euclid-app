// what's on each key's pages (the rows themselves: KeyRows.h)
#include "KeyRows.h"
#include "Screen.h"
#include "Sounds.h"

using namespace juce;
using euclid::Cell; using euclid::Mode; using euclid::Ring; using euclid::RingSound; using euclid::SynthSettings; using euclid::STEPS_MAX;

namespace rows {
static const Ring* ringOf(const Engine& E, int i){ return i >= 0 && i < (int)E.rings.size() ? &E.rings[(size_t)i] : nullptr; }
static const Ring* selR(const Engine& E){ return ringOf(E, App::get().sel); }
static void onRing(Engine& E, const std::function<void(Ring&)>& f){ const int i = App::get().sel; if (i >= 0 && i < (int)E.rings.size()){ f(E.rings[(size_t)i]); E.ringChanged(i); } }

String midiName(int m){ static const char* N[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }; m = jlimit(0, 127, m); return String(N[m % 12]) + String(m / 12 - 1); }
int ownOf(const Ring& t, int lane){ return lane < 0 || lane >= euclid::OWN_LANES || t.mode == Mode::Reply ? 0 : jlimit(0, euclid::LANE_MAX, t.own[(size_t)lane].n); }
double ownValue(int lane, float v){ using R = eui::RingsView;
  return lane == R::Velocity ? jlimit(1, 127, (int)std::lround(v * 127)) : lane == R::Chance ? jlimit(0.0, 1.0, std::round((double)v * 20) / 20) : lane == R::Repeats ? jlimit(1, 8, (int)std::lround(v)) : (double)R::GATE[jlimit(0, (int)R::GATE_OWN, (int)std::lround(v))]; }
bool hasLine(const Ring& t){ return t.line.n > 0 && t.role == "note" && t.mode != Mode::Reply; }
bool ownNotes(const Ring& t){ return t.role == "note" && t.scale != "off" && !hasLine(t) && t.mode != Mode::Euclid && t.mode != Mode::Reply; }

static const char* ROLE_IDS[6] = { "note", "chord", "arp", "bass", "melody", "note" };   // the last: its notes from a line (LINE)
static constexpr int LINE = 5;
StringArray roleNames(){ return { "Its note", "Chords", "Arp", "Bass", "Melody", "Line" }; }
int roleIndex(const Ring& t){ if (hasLine(t)) return LINE; for (int k = 0; k < LINE; k++) if (t.role == ROLE_IDS[k]) return k; return 0; }
String roleName(const Ring& t){ return roleNames()[roleIndex(t)]; }
static std::vector<const char*> stylesOf(const std::string& role){
  if (role == "chord") return { "smooth", "open", "root" };
  if (role == "arp") return { "up", "down", "updown", "random" };
  if (role == "bass") return { "root", "fifth", "walk" };
  if (role == "melody") return { "calm", "wander", "leap" };
  return { "-" };
}
int soundShift(const RingSound* s){ return s && s->hasSyn ? s->pitch + 12 * s->syn.oc : 0; }   // (a kit's sound is what it is)
Ring asRole(const Engine& E, const Ring& t, const RingSound* s, int k){
  Ring r = t; if (k < 0 || k > LINE || k == roleIndex(t)) return r;
  r.role = ROLE_IDS[k]; r.style = stylesOf(r.role)[0];
  if (k == LINE) E.giveLine(r); else r.line.n = 0;
  if (k == 0 && r.line.gave){ r.scale = "off"; r.line.gave = false; }   // (it had no scale before the line: as it was)
  if (k == 0 && r.scale == "off") return r;           // (one note: the octave isn't its)
  // the middle of what it plays an octave being what it is, and where that sounds right
  static const int LO[6] = { 36, 55, 53, 28, 60, 36 }, HI[6] = { 90, 76, 78, 47, 84, 90 };
  const int off = soundShift(s), root = ((E.harm.root % 12) + 12) % 12, mid = k == 0 || k == LINE ? r.root + 7 : k == 3 ? root : root + 7;
  auto at = [&](int oct){ return mid + 12 * (oct + 2) + off; };
  while (r.oct > 0 && at(r.oct) > HI[k]) r.oct--;
  while (r.oct < 6 && at(r.oct) < LO[k]) r.oct++;
  return r;
}
void octaveBy(Ring& t, int d){
  if (t.mode == Mode::Reply) t.rp.tr = jlimit(-12, 12, t.rp.tr + 12 * d);
  else if (t.role == "note" && t.scale == "off"){ const int n = t.note + 12 * d; if (n >= 0 && n <= 127) t.note = n; }
  else t.oct = jlimit(0, 6, t.oct + d);
}
static const char* SCALE_IDS[11] = { "off", "maj", "min", "dor", "phr", "lyd", "mix", "hmin", "pmaj", "pmin", "chr" };

String notesValue(const Ring& t){
  static const char* SHORT[11] = { "", "maj", "min", "dor", "phr", "lyd", "mix", "hmin", "maj5", "min5", "chr" }, *PART[5] = { "", "Chords", "Arp", "Bass", "Melody" };   // (as the tiles have them)
  if (t.mode == Mode::Reply) return "Reply " + String(t.rp.tr > 0 ? "+" : "") + String(t.rp.tr);   // (another ring's notes)
  const int k = roleIndex(t); const String oct = " oct " + String(t.oct);
  if (k == LINE) return "Line " + String(t.line.n) + oct;
  if (k > 0) return PART[k] + oct;
  if (t.scale == "off") return "Note " + midiName(t.note);
  int sc = 0; for (int q = 0; q < 11; q++) if (t.scale == SCALE_IDS[q]) sc = q;
  return midiName(t.root).dropLastCharacters(t.root < 12 ? 2 : 1) + " " + SHORT[sc] + oct;
}

// ----- one step -----
// (a rest has nothing of its own to show: what a generator drew for it changes as it plays and is never heard)
Cell shownCell(const Ring& t, int s){
  const Cell& c = t.cells[(size_t)s];
  if (t.mode == Mode::Grid || c.pin > 0) return c;
  Cell x; x.on = false; x.ma = c.ma; x.mb = c.mb;     // (its lanes play whoever draws the step)
  if (Engine::sqMode(t) && s < (int)t.sq.size() && t.sq[(size_t)s].on){ x.vel = t.sq[(size_t)s].vel; x.deg = t.sq[(size_t)s].deg; }
  return x;
}
static Cell* cellToSet(Engine& E, int r, int s, bool wake){
  if (r < 0 || r >= (int)E.rings.size() || s < 0 || s >= STEPS_MAX) return nullptr;
  Ring& t = E.rings[(size_t)r]; if (t.mode == Mode::Reply) return nullptr;
  if (wake && s < t.n && !E.stepHit(t, s)) App::tapStep(E, r, s);
  if (t.mode != Mode::Grid) E.pinStep(r, s);          // a generator's step becomes yours; the rest stays the generator's
  return &t.cells[(size_t)s];
}
Param cellP(int r, int s, String label, double lo, double hi, double def, double by, std::function<double(const Cell&)> g,
            std::function<void(Cell&, double)> set, std::function<String(double)> fmt, bool wake){
  Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = by; p.fmt = std::move(fmt);
  p.get = [r, s, g](const Engine& E, const Sound&){ return r >= 0 && r < (int)E.rings.size() && s >= 0 && s < STEPS_MAX ? g(shownCell(E.rings[(size_t)r], s)) : 0.0; };
  p.set = [r, s, set, wake](Engine& E, Sound&, double v){ if (Cell* c = cellToSet(E, r, s, wake)){ set(*c, v); E.ringChanged(r); } };
  return p;
}
// a of b: b dots, the a-th lit. One line, or two when that makes them bigger (eight on a tile: four over four)
void drawCondition(Graphics& g, Rectangle<float> r, Colour ink, int a, int b){
  if (b <= 0) return;
  auto pitch = [&](int cols){ return jmin(r.getWidth() / (float)cols, r.getHeight() / (float)((b + cols - 1) / cols), 18.f); };
  const int half = (b + 1) / 2, cols = b > 4 && pitch(half) > pitch(b) * 1.3f ? half : b, lines = (b + cols - 1) / cols; const float p = pitch(cols), d = p * 0.62f;
  const auto o = r.getCentre() - Point<float>((float)(cols - 1) * p / 2, (float)(lines - 1) * p / 2);
  for (int k = 0; k < b; k++){
    const auto e = Rectangle<float>(d, d).withCentre({ o.x + (float)(k % cols) * p, o.y + (float)(k / cols) * p });
    g.setColour(ink); if (k == a - 1) g.fillEllipse(e.expanded(d * 0.1f)); else { g.setColour(ink.withMultipliedAlpha(0.6f)); g.drawEllipse(e.reduced(0.7f), 1.4f); }
  }
}
Rows stepRows(int r, int s, const Open& open){
  Rows R; bool grid = false, notes = false, line = false, syn = false; StringArray names; int page = 0;
  App::get().read([&](const Engine& E, const Sound& S){
    const Ring* t = ringOf(E, r); if (!t) return;
    grid = t->mode == Mode::Grid; notes = ownNotes(*t); line = hasLine(*t); syn = r < (int)S.rings.size() && S.rings[(size_t)r].hasSyn;
    for (int d = 0; d <= 48; d++) names.add(midiName(E.stepNote(*t, d)));
  });
  auto add = [&](std::unique_ptr<Component> c, int with = -1){ R.push_back({ std::move(c), page, 1, with }); };
  auto val = [&](const char* l, double lo, double hi, double def, double by, std::function<double(const Cell&)> g, std::function<void(Cell&, double)> st, std::function<String(double)> fmt = {}, bool wake = true){
    add(fader(cellP(r, s, l, lo, hi, def, by, std::move(g), std::move(st), std::move(fmt), wake))); };
  auto getC = [r, s](std::function<int(const Cell&)> g) -> Get { return [r, s, g](const Engine& E, const Sound&){ const Ring* t = ringOf(E, r); return t ? g(shownCell(*t, s)) : -1; }; };
  auto setC = [r, s](std::function<void(Cell&, int)> f, bool wake = true) -> Set { return [r, s, f, wake](Engine& E, Sound&, int v){ if (Cell* c = cellToSet(E, r, s, wake)){ f(*c, v); E.ringChanged(r); } }; };
  auto lock = [](double v){ return v < 0 ? String("-") : String(roundToInt(v * 100)) + "%"; };
  // which note, how loud, how often, how many, how long: in the order of the tabs over the steps
  std::array<int, 4> apart{}; App::get().read([&](const Engine& E, const Sound&){ if (const Ring* t = ringOf(E, r)) for (int l = 0; l < 4; l++) apart[(size_t)l] = ownOf(*t, l); });
  auto its = [&](int l, const char* name){ if (apart[(size_t)l] > 0) add(std::make_unique<SayRow>(String(name) + " has its own length: " + String(apart[(size_t)l]))); return apart[(size_t)l] > 0; };   // (what the step has isn't what plays)
  if (notes) add(std::make_unique<NumRow>(cellP(r, s, "Note", 0, 48, 0, 1, [](const Cell& c){ return (double)c.deg; }, [](Cell& c, double v){ c.deg = (int)v; }, [names](double v){ return names[jlimit(0, 48, (int)v)]; }, true)));
  if (!its(0, "Velocity")) val("Velocity", 1, 127, 100, 1, [](const Cell& c){ return (double)c.vel; }, [](Cell& c, double v){ c.vel = (int)v; });
  if (!its(1, "Chance")) val("Chance", 0, 1, 1, 0.05, [](const Cell& c){ return c.prob; }, [](Cell& c, double v){ c.prob = v; }, pct);
  static const auto& RAT = eui::RingsView::REPEAT; static const auto& GT = eui::RingsView::GATE;   // (what a drag on the step goes through too)
  if (!its(2, "Repeats")) add(std::make_unique<SegRow>("Repeats", StringArray{ "1", "2", "3", "4", "6", "8" }, getC([](const Cell& c){ for (int k = 0; k < 6; k++) if (c.rat == RAT[k]) return k; return -1; }),
    setC([](Cell& c, int k){ c.rat = RAT[k]; if (c.rat < 2){ c.rw = 1; c.rv = 0; c.ra = 0; } })));
  if (!its(3, "Gate") && grid) val("Gate", 0, 8, 0, 1, [](const Cell& c){ return (double)eui::RingsView::gateIndex(c.gt); }, [](Cell& c, double v){ c.gt = GT[jlimit(0, 8, (int)std::lround(v))]; },   // (only a ring set by hand plays it)
      [](double v){ static const char* N[9] = { "Auto", "1/4", "1/2", "1", "2", "4", "8", "16", "Tie" }; return String(N[jlimit(0, 8, (int)std::lround(v))]); });
  // when it plays
  page++;
  static const char* CD[18] = { "", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1:8", "8:8", "fst", "!fst", "pre", "!pre", "nei", "!nei" };
  auto when = std::make_unique<PickRow>("When", StringArray{ "Always", "1 of 2", "2 of 2", "1 of 3", "2 of 3", "3 of 3", "1 of 4", "2 of 4", "3 of 4", "4 of 4", "1 of 8", "8 of 8", "First", "Not first", "Last one did", "Last one didn't", "Row above did", "Row above didn't" },
    getC([](const Cell& c){ for (int k = 0; k < 18; k++) if (c.cd == CD[k]) return k; return 0; }), setC([](Cell& c, int k){ c.cd = CD[k]; }), open, false, 6);
  when->drawn = [](int k){ return String(CD[k]).containsChar(':'); };   // so many times round, played on one of them: as many dots, that one lit
  when->picture = [](int k, Graphics& g, Rectangle<float> a, Colour ink){ const String c(CD[k]); drawCondition(g, a, ink, c.getIntValue(), c.fromFirstOccurrenceOf(":", false, false).getIntValue()); };
  add(std::move(when));
  add(std::make_unique<SegRow>("Flow", StringArray{ "Always", "In flow", "Not in it" }, getC([](const Cell& c){ return c.fl; }), setC([](Cell& c, int k){ c.fl = k; })));
  // how its repeats go
  page++;
  add(std::make_unique<SegRow>("Over", StringArray{ "1 step", "2", "3", "4" }, getC([](const Cell& c){ return c.rw - 1; }), setC([](Cell& c, int k){ c.rw = k + 1; }, false)));
  add(std::make_unique<SegRow>("Repeats go", StringArray{ "Even", "Faster", "Slower" }, getC([](const Cell& c){ return c.ra == 1 ? 1 : c.ra == -1 ? 2 : 0; }), setC([](Cell& c, int k){ c.ra = k == 1 ? 1 : k == 2 ? -1 : 0; }, false)));
  add(std::make_unique<SegRow>("... and", StringArray{ "Flat", "Fade in", "Fade out" }, getC([](const Cell& c){ return c.rv == 1 ? 1 : c.rv == -1 ? 2 : 0; }), setC([](Cell& c, int k){ c.rv = k == 1 ? 1 : k == 2 ? -1 : 0; }, false)));
  page++;
  val("Lane A", -0.05, 1, -0.05, 0.01, [](const Cell& c){ return c.ma < 0 ? -0.05 : c.ma; }, [](Cell& c, double v){ c.ma = v < 0 ? -1 : v; }, lock, false);
  val("Lane B", -0.05, 1, -0.05, 0.01, [](const Cell& c){ return c.mb < 0 ? -0.05 : c.mb; }, [](Cell& c, double v){ c.mb = v < 0 ? -1 : v; }, lock, false);
  if (!grid){
    add(std::make_unique<KeysRow>(std::vector<KeysRow::K>{ { "MORE FOR A STEP: SET THE RING BY HAND", [r]{ App::get().edit([r](Engine& E, Sound&){ if (r < (int)E.rings.size() && E.rings[(size_t)r].mode != Mode::Grid) E.freezeToGrid(r); }); } } }));
    return R;
  }
  val("CC lock", -1, 127, -1, 1, [](const Cell& c){ return (double)c.lock; }, [](Cell& c, double v){ c.lock = (int)v; }, [](double v){ return v < 0 ? String("-") : String((int)v); }, false);
  page++; notes = notes || line;                      // (which note is the line's; a chord on it, or that it climbs, still the step's)
  if (notes) add(std::make_unique<SegRow>("Chord", StringArray{ "Off", "Triad", "7th", "Sus" }, getC([](const Cell& c){ return c.chd; }), setC([](Cell& c, int k){ c.chd = k; })));
  if (notes) add(std::make_unique<NumRow>(cellP(r, s, "Accumulate", -7, 7, 0, 1, [](const Cell& c){ return (double)c.acc; }, [](Cell& c, double v){ c.acc = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v); }, true)));
  if (syn){   // the synth, for this step only
    if (notes) page++;
    std::string kind; App::get().read([&](const Engine&, const Sound& S){ if (r < (int)S.rings.size()) kind = S.rings[(size_t)r].syn.k; });
    static const char* PL[2][5] = { { "Tone", "Shape", "Body", "Decay", "Model" }, { "Size", "Shape", "Time", "Density", "Bank" } };
    for (size_t k = 0; k < 5; k++) if (k != 2 || kind != "braids") val(PL[kind == "beads"][k], -0.05, 1, -0.05, 0.01, [k](const Cell& c){ return c.pl[k] < 0 ? -0.05 : c.pl[k]; }, [k](Cell& c, double v){ c.pl[k] = v < 0 ? -1 : v; }, lock, false);
  }
  return R;
}

// ----- the ring -----
Rows rhythmRows(std::unique_ptr<Component> keep){
  Rows R;
  R.push_back({ std::make_unique<NumRow>(ringP("Steps", 2, STEPS_MAX, 16, 1, [](const Ring& t){ return (double)t.n; }, [](Ring& t, double v){ t.n = (int)v; t.k = jmin(t.k, t.n); t.r = jmin(t.r, t.n - 1); })) });
  static const double SP[6] = { 0.25, 0.5, 0.75, 1, 1.5, 2 };
  R.push_back({ std::make_unique<SegRow>("Speed", StringArray{ "1/4", "1/2", "3/4", "1", String(CharPointer_UTF8("1\xc2\xbd")), "2" }, [](const Engine& E, const Sound&){ if (const Ring* t = selR(E)) for (int k = 0; k < 6; k++) if (t->spd == SP[k]) return k; return -1; },
    [](Engine& E, Sound&, int k){ onRing(E, [k](Ring& t){ t.spd = SP[k]; }); }) });
  R.push_back({ fader(ringP("Accent", 0, 1, 0, 0.01, [](const Ring& t){ return t.ac; }, [](Ring& t, double v){ t.ac = jlimit(0.0, 1.0, v); }, pct, false)) });
  R.push_back({ std::move(keep), 0, 1, 0 });
  return R;
}
// (what the ring plays, chords or a bass or its own notes, is the key's tiles; here is how)
Rows notesRows(const Open& open){
  Rows R; std::string role = "note", scale = "off"; bool line = false; App::get().read([&](const Engine& E, const Sound&){ if (const Ring* t = selR(E)){ role = t->role; scale = t->scale; line = hasLine(*t); } });
  auto add = [&](std::unique_ptr<Component> c){ R.push_back({ std::move(c) }); };
  auto octave = [&]{ add(std::make_unique<NumRow>(ringP("Octave", 0, 6, 3, 1, [](const Ring& t){ return (double)t.oct; }, [](Ring& t, double v){ t.oct = (int)v; }).to("q.oc", 2, true))); };
  if (role != "note"){
    StringArray st; for (auto* x : stylesOf(role)) st.add(String(x) == "updown" ? String("Up, down") : String(x).substring(0, 1).toUpperCase() + String(x).substring(1));
    add(std::make_unique<SegRow>("Style", st, [](const Engine& E, const Sound&){ if (const Ring* t = selR(E)){ const auto L = stylesOf(t->role); for (int k = 0; k < (int)L.size(); k++) if (t->style == L[(size_t)k]) return k; } return -1; },
      [](Engine& E, Sound&, int k){ onRing(E, [k](Ring& t){ const auto L = stylesOf(t.role); if (k < (int)L.size()) t.style = L[(size_t)k]; }); }));
    octave();
    return R;
  }
  if (line){
    add(std::make_unique<NumRow>(ringP("Line", 1, euclid::LANE_MAX, 5, 1, [](const Ring& t){ return (double)t.line.n; }, [](Ring& t, double v){ if (hasLine(t)) euclid::lengthTo(t.line, (int)v); }, [](double v){ return String((int)v) + (v < 1.5 ? " note" : " notes"); }, false)));
    add(std::make_unique<SegRow>("On a rest", StringArray{ "Waits", "Goes on" }, [](const Engine& E, const Sound&){ const Ring* t = selR(E); return t ? (t->line.waits ? 0 : 1) : -1; }, [](Engine& E, Sound&, int k){ onRing(E, [k](Ring& t){ t.line.waits = k == 0; }); }));
  }
  if (scale != "off") octave();
  if (line) add(std::make_unique<SayRow>("Outside: when. Inside: which note."));
  StringArray sc{ "No scale", "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harm. minor", "Major pent.", "Minor pent.", "Chromatic" }; const int from = line ? 1 : 0; if (line) sc.remove(0);   // (a line is of a scale)
  add(std::make_unique<PickRow>("Scale", sc,
    [from](const Engine& E, const Sound&){ if (const Ring* t = selR(E)) for (int k = from; k < 11; k++) if (t->scale == SCALE_IDS[k]) return k - from; return 0; }, [from](Engine& E, Sound&, int k){ onRing(E, [k, from](Ring& t){ t.scale = SCALE_IDS[k + from]; t.line.gave = false; }); }, open));
  if (scale != "off") add(std::make_unique<PickRow>("Root", StringArray{ "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, [](const Engine& E, const Sound&){ const Ring* t = selR(E); return t ? ((t->root % 12) + 12) % 12 : 0; },
      [](Engine& E, Sound&, int k){ onRing(E, [k](Ring& t){ t.root = k; }); }, open, true, 6));
  else add(std::make_unique<NumRow>(ringP("Note", 0, 127, 60, 1, [](const Ring& t){ return (double)t.note; }, [](Ring& t, double v){ t.note = (int)v; }, [](double v){ return midiName((int)v); }).to("q.nt", 24, true)));
  return R;
}
// (the first so many steps' values, as they are: from there it's its own. Back with the steps, those have been there all along)
Rows laneRows(int lane, bool inside){
  Rows R; bool own = false; App::get().read([&](const Engine& E, const Sound&){ if (const Ring* t = selR(E)) own = ownOf(*t, lane) > 0; });
  R.push_back({ std::make_unique<SegRow>("", StringArray{ "With the steps", "Own length" }, [lane](const Engine& E, const Sound&){ const Ring* t = selR(E); return t ? (ownOf(*t, lane) > 0 ? 1 : 0) : -1; }, [lane](Engine& E, Sound&, int k){ onRing(E, [lane, k](Ring& t){
    if (lane < 0 || lane >= euclid::OWN_LANES || t.mode == Mode::Reply) return; auto& L = t.own[(size_t)lane]; if (k == 0){ L.n = 0; return; } if (L.n > 0) return;
    L = euclid::InnerLane(); L.n = 3; for (int s = 0; s < L.n; s++){ const Cell c = shownCell(t, s); L.a[(size_t)s] = lane == 0 ? c.vel : lane == 1 ? c.prob : lane == 2 ? c.rat : jmax(0.0, c.gt); } }); }) });
  if (own) R.push_back({ std::make_unique<NumRow>(ringP("Length", 1, euclid::LANE_MAX, 3, 1, [lane](const Ring& t){ return (double)jmax(1, ownOf(t, lane)); }, [lane](Ring& t, double v){ if (ownOf(t, lane) > 0) euclid::lengthTo(t.own[(size_t)lane], (int)v); }, [](double v){ return String((int)v) + (v < 1.5 ? " step" : " steps"); }, false)) });
  R.push_back({ std::make_unique<SayRow>(!own ? "Each step has its own." : inside ? "Its own ring is inside. Pull a value out or in." : "Its own ring is inside the big one.") });
  return R;
}
Rows soundRows(){
  Rows R; std::string kind = "kit"; bool own = false; const int ring = App::get().sel;
  App::get().read([&](const Engine&, const Sound& S){ if (ring >= 0 && ring < (int)S.rings.size()){ const RingSound& r = S.rings[(size_t)ring]; if (r.hasSyn) kind = r.syn.k; own = !r.hasSyn && r.custom; } });
  auto add = [&](std::unique_ptr<Component> c, int page = 0){ R.push_back({ std::move(c), page }); };
  auto knob = [&](const char* label, double def, double SynthSettings::* m){ add(fader(synP(label, 0, 1, def, 0.01, m, pct))); };
  auto st = [](double v){ return (v > 0 ? "+" : "") + String((int)v) + " st"; };
  if (kind == "kit"){
    add(fader(soundP("Pitch", -24, 24, 0, 1, [](const RingSound& r){ return r.pitch; }, [](RingSound& r, double v){ r.pitch = (int)v; }, st).to("k.pt", 24)));
    if (own){   // (a kit's sound is played whole)
      const double len = std::max(0.02, App::get().sampleLength(ring)); auto secs = [](double v){ return String(v, v < 10 ? 2 : 1) + " s"; };
      add(fader(startP(len)));
      add(fader(soundP("End", 0, len, len, 0.001, [len](const RingSound& r){ return r.end > 0 ? r.end : len; }, [](RingSound& r, double v){ r.end = std::max(v, r.start + 0.01); }, secs)));
    }
    add(std::make_unique<SegRow>("Choke", StringArray{ "Off", "On" }, [](const Engine&, const Sound& S){ const int i = App::get().sel; return i >= 0 && i < (int)S.rings.size() && S.rings[(size_t)i].choke ? 1 : 0; },
      [](Engine&, Sound& S, int v){ const int i = App::get().sel; if (i >= 0 && i < (int)S.rings.size()) S.rings[(size_t)i].choke = v == 1; }));
  }
  else if (kind == "plaits"){ knob("Tone", 0.4, &SynthSettings::ti); knob("Shape", 0.5, &SynthSettings::mo); knob("Body", 0.5, &SynthSettings::ha); knob("Decay", 0.5, &SynthSettings::pd); }
  else if (kind == "braids"){    // (no Body: its place is the octave's)
    knob("Tone", 0.4, &SynthSettings::ti); knob("Shape", 0.4, &SynthSettings::co);
    add(std::make_unique<NumRow>(soundP("Octave", -2, 2, 0, 1, [](const RingSound& r){ return r.syn.oc; }, [](RingSound& r, double v){ r.syn.oc = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v); })));
    knob("Decay", 0.3, &SynthSettings::sh); }
  else { knob("Time", 0.5, &SynthSettings::tm); knob("Size", 0.45, &SynthSettings::sz); knob("Density", 0.5, &SynthSettings::dn); knob("Grains", 1, &SynthSettings::dw); }
  std::unique_ptr<Component> model;
  if (kind != "kit"){
    const auto M = sounds::models(kind);
    model = std::make_unique<NumRow>(soundP(kind == "beads" ? "Bank" : "Model", 0, M.size() - 1, 0, 1, [](const RingSound& r){ return r.syn.m; },
      [](RingSound& r, double v){ r.syn.m = (int)v; MessageManager::callAsync([]{ App::get().audition(App::get().sel); }); }, [M](double v){ return M[jlimit(0, M.size() - 1, (int)v)]; }).to("s.m", M.size(), true));
  }
  // how loud, and what pushes it down: SIDECHAIN. Then its model, and where it is (a kit's own sound: beside what shapes it)
  add(fader(soundP("Level", 0, 1.5, 1, 0.01, [](const RingSound& r){ return r.vol; }, [](RingSound& r, double v){ r.vol = v; }, pct).to("a.lv", 1.5 / 0.8)), 1);
  add(fader(duckP("Sidechain")), 1); add(std::make_unique<ByRow>(), 1); add(fader(duckBackP("Release")), 1);
  if (model) add(std::move(model), 2);
  add(fader(soundP("Pan", -1, 1, 0, 0.01, [](const RingSound& r){ return r.pan; }, [](RingSound& r, double v){ r.pan = v; },
    [](double v){ return std::abs(v) < 0.005 ? String("C") : (v < 0 ? "L" : "R") + String((int)std::round(std::abs(v) * 100)); }).to("a.pan", 2)), kind == "kit" && !own ? 0 : 2);
  return R;
}

}  // namespace rows
