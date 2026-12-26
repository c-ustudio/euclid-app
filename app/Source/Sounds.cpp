#include "Sounds.h"
#include "ScopeView.h"
#include <set>

using namespace juce;
using euclid::Ring; using euclid::RingSound; using euclid::SynthSettings;

namespace sounds {

// lo, hi: where it sounds right (a MIDI note as it's heard); at: the note a drum gets it near, and its picture
struct Start { const char* name; const char* k; int m; double ha, ti, mo, pd; bool hd; double co, sh; bool mono; int lo, hi, at; };
static const Start S[N] = {
  { "Kit",    "",       0,  0, 0, 0, 0, false, 0, 0, false, 0, 127, 60 },
  { "Bass",   "plaits", 0,  .35, .45, .35, .45, false, 0, 0, true, 26, 50, 36 },    // an analog oscillator through a lowpass filter
  { "Pluck",  "plaits", 19, .15, .70, .60, .70, false, 0, 0, false, 45, 88, 60 },   // a plucked string, modelled
  { "Bell",   "plaits", 10, .70, .30, .50, .65, false, 0, 0, false, 57, 96, 72 },   // two sines, one bending the other, at 1 to 3.5
  { "String", "braids", 29, 0, .70, 0, 0, false, .40, .68, false, 45, 86, 57 },     // a bowed string, modelled
  { "Pad",    "plaits", 6,  0, .35, .60, .80, true, 0, 0, false, 43, 84, 57 },      // a string machine, in octaves, held, with a long release
  { "Noise",  "braids", 41, 0, .35, 0, 0, false, .65, .30, false, 72, 108, 93 },    // noise through a filter that follows the note
  { "Grains", "beads",  0,  0, 0, 0, 0, false, 0, 0, false, 43, 88, 60 },           // grains of a wavetable
};
const char* name(int k){ return k >= 0 && k < N ? S[k].name : ""; }
SynthSettings settings(int k){
  SynthSettings s; const Start& d = S[jlimit(1, N - 1, k)]; s.k = d.k; s.m = d.m;
  if (s.k == "plaits"){ s.ha = d.ha; s.ti = d.ti; s.mo = d.mo; s.pd = d.pd; s.hd = d.hd; }
  else if (s.k == "braids"){ s.ti = d.ti; s.co = d.co; s.sh = d.sh; }
  else { s.tm = 0.3; s.sz = 0.65; s.sp = 0.5; s.dn = 0.8; s.dw = 1; s.rv = 0.3; }
  return s;
}
int which(const RingSound& r){
  if (!r.hasSyn) return 0;
  for (int k = 1; k < N; k++) if (r.syn.k == S[k].k && (r.syn.k == "beads" || (int)r.syn.m == S[k].m) && r.syn.hd == S[k].hd) return k;
  return -1;
}
double middle(const std::vector<euclid::NoteEvent>& n, double other){
  if (n.empty()) return other;
  double s = 0; for (auto& e : n) s += e.note;
  return s / (double)n.size();
}
void give(const euclid::Engine& E, Ring& t, RingSound& s, int k, double notes){
  if (k < 0 || k >= N || k == which(s)) return;
  const bool drum = !s.hasSyn, one = t.role == "note" && t.scale == "off"; const Start& d = S[k];
  if (k == 0){ s.hasSyn = false; s.pitch = 0; s.choke = false; return; }
  auto x = settings(k);
  if (s.hasSyn && s.syn.k == x.k){ x.dx = s.syn.dx; x.terrain = s.syn.terrain; x.wavetable = s.syn.wavetable; }   // (your files stay with it)
  if (drum && one && t.mode != euclid::Mode::Reply){
    const int root = ((E.harm.root % 12) + 12) % 12; int n = d.at - (((d.at - root) % 12) + 12) % 12; if (d.at - n > 6) n += 12;
    t.note = n; notes = n;
  }
  while (x.oc > -2 && notes + 12 * x.oc > d.hi) x.oc--;
  while (x.oc < 2 && notes + 12 * x.oc < d.lo) x.oc++;
  s.syn = x; s.hasSyn = true; s.bzRaw.clear(); s.pitch = 0; s.choke = d.mono;
}

double mainOf(const RingSound& s){ return !s.hasSyn ? s.pitch : s.syn.k == "beads" ? s.syn.sz : s.syn.ti; }
void nudge(RingSound& s, int d){
  if (!s.hasSyn){ s.pitch = jlimit(-24, 24, s.pitch + d); return; }
  double& v = s.syn.k == "beads" ? s.syn.sz : s.syn.ti; v = jlimit(0.0, 1.0, std::round(v * 100 + 3 * d) / 100);
}
String value(const RingSound& s){
  if (!s.hasSyn) return String(s.custom ? "Yours" : "Kit") + (s.pitch ? String(s.pitch > 0 ? " +" : " ") + String(s.pitch) : String());
  return model(s.syn) + " " + String(roundToInt(mainOf(s) * 100)) + "%";
}

String engine(const std::string& k){ return k == "plaits" ? "Tone" : k == "braids" ? "Wave" : k == "beads" ? "Grains" : "Kit"; }
const StringArray& models(const std::string& k){
  // (Euclid's own words for the engines' models, in the engines' order: what each is made of, or sounds like)
  static const StringArray T{ "Ladder", "Bend", "Keys", "Mallet", "Organ", "Terrain", "Strings", "Chip", "Twin", "Fold", "Bell", "Vowel", "Partials", "Table", "Chord", "Talk", "Swarm", "Wind", "Dust", "Wire", "Metal", "Kick", "Snare", "Hat" },
    W{ "Saw", "Melt", "Pulse", "Crease", "Buzz", "Anchor", "Keel", "Sync", "Tear", "Trio", "Hollow", "Pipes", "Hum", "Clang", "Hive", "Comb", "Toy", "Round", "Peak", "Band", "Thin", "Throat", "Mouth", "Choir", "Overtone", "Tine", "Growl", "Storm", "Harp", "Bow", "Reed", "Flute", "Gong", "Drum", "Thump", "Cymbal", "Crack", "Scan", "Atlas", "Trail", "Quartet", "Breath", "Whistle", "Static", "Mist", "Sparks", "Modem" },
    G{ "A Harmonics", "B Tri stacks", "C Drawbars", "D Tri-saw", "E Bursts", "F Formants", "G Digi & metal", "H Wave set", "I FM 2:1", "J FM 1:1/2", "K FM 1:3", "L FM 1:8" };
  return k == "plaits" ? T : k == "braids" ? W : G;
}
String model(const SynthSettings& s){
  RingSound r; r.hasSyn = true; r.syn = s; const int k = which(r); if (k > 0) return name(k);
  const auto& M = models(s.k); return M[jlimit(0, M.size() - 1, (int)s.m)];
}

// ----- the pictures -----
Shape shape(const float* x, size_t n, int bins){
  Shape s; if (!x || !n) return s;
  s.up.assign((size_t)bins, 0.f); s.down = s.up; float top = 1e-6f;
  for (int b = 0; b < bins; b++){
    const size_t a = n * (size_t)b / (size_t)bins, z = jmin(n, jmax(a + 1, n * (size_t)(b + 1) / (size_t)bins)); float hi = 0, lo = 0;
    for (size_t j = a; j < z; j++){ hi = jmax(hi, x[j]); lo = jmin(lo, x[j]); }
    s.up[(size_t)b] = hi; s.down[(size_t)b] = -lo; top = jmax(top, hi, -lo);
  }
  for (auto* v : { &s.up, &s.down }) for (auto& q : *v) q = jlimit(0.f, 1.f, 1 + 20 * std::log10(jmax(1e-6f, q / top)) / 42);
  return s;
}
Shape play(const RingSound& s, int note, double sr, std::vector<uint8_t> dx7, std::shared_ptr<const euclid::UserDataStore> yours){
  euclid::Engine E; E.loadPattern("{}"); euclid::Sound X(sr, euclid::Sound::KitLoader([](const std::string&, int, int, euclid::wa::Buffer&){ return false; }));
  X.sync(E); X.master.fx.dlv = X.master.fx.rlv = 0;
  if (!dx7.empty()) X.setDx7Pack(std::move(dx7)); if (yours) X.setUserData(std::move(yours));
  if (X.rings.empty()) return {};
  X.rings[0].hasSyn = true; X.rings[0].syn = s.syn; X.rings[0].syn.oc = 0; X.rings[0].ins = s.ins; X.rings[0].insOn = s.insOn; X.sync(E);
  euclid::NoteEvent e; e.ring = 0; e.note = note; e.vel = 100; e.at = 0.01; e.dur = 0.25; e.hasLen = true; e.pitched = true; X.play(e, E);
  const int n = (int)(0.9 * sr) / 128 * 128, from = (int)(0.01 * sr); std::vector<float> L((size_t)n), R((size_t)n); X.process(L.data(), R.data(), n, E);
  return shape(L.data() + from, (size_t)(n - from));
}
Shape play(int k, double sr){ if (k < 1 || k >= N) return {}; RingSound r; r.syn = settings(k); return play(r, S[k].at, sr); }
static struct { std::array<Shape, N> s; std::array<std::atomic<bool>, N> done{}; std::atomic<bool> asked{ false }; } MADE;
void prepare(ThreadPool& pool, double sr){
  if (MADE.asked.exchange(true)) return;
  for (int k = 1; k < N; k++) pool.addJob([k, sr]{ MADE.s[(size_t)k] = play(k, sr); MADE.done[(size_t)k] = true; });
}
const Shape& ready(int k){ static const Shape none; return k > 0 && k < N && MADE.done[(size_t)k].load() ? MADE.s[(size_t)k] : none; }
void draw(Graphics& g, Rectangle<float> a, Colour ink, const Shape& s){
  if (s.empty() || a.getWidth() < 8 || a.getHeight() < 6) return;
  a = a.withSizeKeepingCentre(a.getWidth(), jmin(a.getHeight(), 46.f));
  const int n = jmin((int)s.up.size(), jmax(8, (int)(a.getWidth() / 2.f))); const float w = a.getWidth() / (float)n, m = a.getCentreY(), h = a.getHeight() / 2; g.setColour(ink);
  for (int b = 0; b < n; b++){
    float u = 0, d = 0; const size_t p = s.up.size() * (size_t)b / (size_t)n, z = jmax(p + 1, s.up.size() * (size_t)(b + 1) / (size_t)n); for (size_t j = p; j < z; j++){ u = jmax(u, s.up[j]); d = jmax(d, s.down[j]); }
    const float y0 = m - jmax(0.5f, u * h), y1 = m + jmax(0.5f, d * h); g.fillRect(a.getX() + (float)b * w, y0, jmax(0.8f, w * 0.62f), y1 - y0);
  }
}

// ----- a sound opened up -----
bool same(const SynthSettings& a, const SynthSettings& b){
  auto t = [](const SynthSettings& s){ return std::tie(s.k, s.m, s.ti, s.co, s.sh, s.ha, s.mo, s.pd, s.pc, s.fa, s.ta, s.ma, s.ax, s.oc, s.hd, s.bt, s.rt, s.aa, s.ad, s.af, s.at, s.ac, s.dr, s.sg, s.av, s.fl, s.sd); };
  auto g = [](const SynthSettings& s){ return std::tie(s.tm, s.sz, s.sp, s.dn, s.dw, s.rv, s.tr, s.zr, s.hr, s.pr, s.q, s.gm, s.fz, s.dx, s.terrain, s.wavetable); };
  return t(a) == t(b) && g(a) == g(b);
}
void Voice::data(std::vector<uint8_t> dx7, std::shared_ptr<const euclid::UserDataStore> f){ dx7_ = std::move(dx7); files_ = std::move(f); ud_ = {}; tone_.reset(); }
void Voice::play(const SynthSettings& s, int note, double secs, std::vector<float>& x, bool untilOver){
  constexpr int Q = 128; const int n = jmax(Q, (int)(secs * RATE)); x.clear(); x.reserve((size_t)(n + Q));
  float top = 0; int quiet = 0;
  auto more = [&](const float* a){   // false: it's over
    float m = 0; for (int i = 0; i < Q; i++) m = jmax(m, std::abs(a[i])); top = jmax(top, m); quiet = m < top * 0.008f ? quiet + Q : 0;
    return !untilOver || quiet < (int)(0.15 * RATE);
  };
  float L[Q], R[Q];
  if (s.k == "beads"){
    euclid::BeadsProc g(0, RATE); euclid::ProcNote p; p.at = 0; p.len = 0.225; p.hasNote = true; p.note = note; p.nc.vel = 0.8; euclid::grainsNote(s, p.k); g.note(p);
    for (int64_t f = 0; f < n; f += Q){ g.process(nullptr, nullptr, L, R, Q, f); for (int i = 0; i < Q; i++) L[i] = 0.5f * (L[i] + R[i]); x.insert(x.end(), L, L + Q); if (!more(L)) break; }
    return;
  }
  const bool tone = s.k == "plaits"; auto& p = tone ? tone_ : wave_;
  if (!p){ p = std::make_unique<euclid::SynthProc>(tone ? euclid::SynthProc::Plaits : euclid::SynthProc::Braids, RATE); if (tone) ud_ = {}; }
  p->fresh(dice);
  if (tone){   // your files, as Sound::sync has them
    const std::string* want[5] = { &s.dx[0], &s.dx[1], &s.dx[2], &s.terrain, &s.wavetable }; const int slot[5] = { euclid::UD_DX[0], euclid::UD_DX[1], euclid::UD_DX[2], euclid::UD_TR, euclid::UD_WT };
    for (int k = 0; k < 5; k++) if (ud_[(size_t)slot[k]] != *want[k]){
      ud_[(size_t)slot[k]] = *want[k]; std::array<uint8_t, 4096> page; const bool ok = !want[k]->empty() && euclid::plaitsUserData(*want[k], dx7_, files_.get(), page);
      p->userData(slot[k], ok ? page.data() : nullptr);
    }
  }
  euclid::SynthNote e = euclid::synthNote(s, 100 / 127.0); e.at = 0; e.note = note; e.len = 0.225; e.amp = 1; e.nc.vel = 100 / 127.0; p->note(e);
  for (int64_t f = 0; f < n; f += Q){ FloatVectorOperations::clear(L, Q); p->process(L, Q, f); x.insert(x.end(), L, L + Q); if (!more(L) || (untilOver && !p->busy())) break; }
}
static double hzOf(int note){ return 440 * std::pow(2.0, (note - 69) / 12.0); }
std::shared_ptr<const Note> open(Voice& v, const SynthSettings& s, int note){
  auto out = std::make_shared<Note>(); Note& N = *out; N.of = s; N.note = note; N.hz = hzOf(note);
  v.play(s, note, SPAN, N.x, true); const float* x = N.x.data(); const size_t n = N.x.size(); constexpr double sr = Voice::RATE;
  float top = 1e-6f;
  for (int c = 0; c < COLS; c++){
    const auto at = [&](int k){ const double u = (double)k / COLS; return (size_t)(u * u * SPAN * sr); };
    const size_t a = at(c), z = jmax(a + 48, at(c + 1)); float m = 0; int turns = 0;
    for (size_t i = a; i < z && i < n; i++){ m = jmax(m, std::abs(x[i])); if (i > a && (x[i] >= 0) != (x[i - 1] >= 0)) turns++; }
    N.loud[(size_t)c] = m; top = jmax(top, m); N.bright[(size_t)c] = m > 1e-5f ? std::log2(jmax(1.f, (float)(turns / (double)(z - a) * sr / 2 / N.hz))) : 0.f;
  }
  for (auto& q : N.loud) q /= top;
  const size_t H = 120; float e0 = 0; std::vector<float> e; e.reserve(n / H + 1);
  for (size_t i = 0; i < n; i += H){ float m = 0; for (size_t j = i; j < jmin(n, i + H); j++) m = jmax(m, std::abs(x[j])); e.push_back(m); e0 = jmax(e0, m); }
  for (size_t k = 0; k < e.size(); k++){ if (e[k] > e0 * 0.01f) N.end = (double)((k + 1) * H) / sr; if (e[k] > e0 * 0.1f) N.length = (float)((double)((k + 1) * H) / sr); }
  std::vector<std::complex<float>> f(2048); for (size_t i = 0; i < 2048; i++) f[i] = { (600 + i < n ? x[600 + i] : 0.f) * (0.5f - 0.5f * std::cos(MathConstants<float>::twoPi * (float)i / 2048)), 0 };
  eui::scope::fft(f); double a = 0, b = 1e-9; for (int i = 2; i < 1024; i++){ const double m = std::abs(f[(size_t)i]); a += m * i; b += m; }
  N.colour = (float)std::log2(jmax(40.0, a / b * sr / 2048) / N.hz);
  return out;
}
String called(const Note& n){
  const float c = n.colour; const auto& M = models(n.of.k);
  return String(c < 1.1f ? "Dark" : c < 2 ? "Warm" : c < 3 ? "Clear" : c < 4 ? "Bright" : "Sharp") + (n.length < 0.11f ? " short " : n.length > 0.45f ? " long " : " ")
    + (n.of.k == "beads" ? String("grains") : M[jlimit(0, M.size() - 1, (int)n.of.m)].toLowerCase());
}

// ----- pulling the wave -----
static std::array<double SynthSettings::*, 3> axes(const SynthSettings& s){ return { &SynthSettings::ti, s.k == "plaits" ? &SynthSettings::mo : &SynthSettings::co, &SynthSettings::ha }; }
void Pull::begin(const SynthSettings& s, int note, double t){
  const bool again = same(s, s0_) && note == note_ && t == t_;   // (the same sound once more: what's near it is known)
  s0_ = now_ = s; note_ = note; t_ = t; n_ = s.k == "plaits" ? 3 : 2; have_ = false; i_ = STEPS; dice_ = 0x9E3779B1u; if (!again) near_.clear();
  const auto X = axes(s); for (int k = 0; k < 3; k++) a0_[(size_t)k] = s.*X[(size_t)k]; at_ = a0_;
}
Pull::At Pull::around(const At& a, double r){
  At b = a, v{}; double l = 0; for (int k = 0; k < n_; k++){ v[(size_t)k] = rnd() * 2 - 1; l += v[(size_t)k] * v[(size_t)k]; }
  for (int k = 0; k < n_; k++) b[(size_t)k] = jlimit(0.0, 1.0, a[(size_t)k] + v[(size_t)k] / std::sqrt(l > 0 ? l : 1) * r);
  return b;
}
Pull::W Pull::slice(Voice& v, const At& a){
  SynthSettings s = s0_; const auto X = axes(s); for (int k = 0; k < n_; k++) s.*X[(size_t)k] = a[(size_t)k];
  const double hz = hzOf(note_); v.play(s, note_, t_ + 3.2 / hz + 0.004, buf_);
  W w{}; eui::scope::turns(buf_.data(), buf_.size(), Voice::RATE, hz, t_, w.data(), TURN); return w;
}
void Pull::prepare(Voice& v){ if (!ready()){ Near q; q.a = around(a0_, 0.06 + 0.44 * (double)near_.size() / NEAR); q.w = slice(v, q.a); near_.push_back(q); } }
float Pull::miss(const W& w, const std::vector<Finger>& at){
  float e = 0; for (auto& p : at){ const float u = jlimit(0.f, 1.f, p.u) * (float)(TURN - 1); const int i = jmin(TURN - 2, (int)u); const float d = w[(size_t)i] + (w[(size_t)i + 1] - w[(size_t)i]) * (u - (float)i) - p.y; e += d * d; }
  return at.empty() ? 0.f : e / (float)at.size();
}
bool Pull::take(const At& a, const W& w){   // nearer the fingers, and not too far from where it was
  const double c = miss(w, to_) / 0.01 + far(a, a0_) / 0.9 + far(a, from_) / 0.22; if (c >= best_) return false;
  best_ = c; at_ = a; w_ = w; const auto X = axes(now_); for (int k = 0; k < n_; k++) now_.*X[(size_t)k] = std::round(a[(size_t)k] * 1000) / 1000;
  return true;
}
void Pull::move(Voice& v, const std::vector<Finger>& at){
  if (!have_){ w_ = slice(v, at_); have_ = true; }
  to_ = at; from_ = at_; i_ = 0; best_ = 1e30; const At a = at_; const W w = w_; take(a, w);
  for (auto& q : near_) take(q.a, q.w);
}
bool Pull::refine(Voice& v){ if (done()) return false; const At a = around(at_, 0.12 * std::pow(0.8, i_++)); return take(a, slice(v, a)); }
// (measured: Euclid --pulltest. Here a finger's pull brings the next hit less than halfway to the finger: every hit is other noise, or
// the wave hardly answers to Tone and Shape)
bool pulls(const SynthSettings& s){
  static const std::set<int> TONE{ 16, 17, 18, 19 },                                   // Swarm, Wind, Dust, Wire
    WAVE{ 0, 14, 28, 30, 33, 36, 40, 41, 42, 43, 44, 45, 46 };                      // Saw, Hive, Harp, Reed, Drum, Crack, Quartet, Breath, Whistle, Static, Mist, Sparks, Modem
  return s.k == "plaits" ? !TONE.count((int)s.m) : s.k == "braids" && !WAVE.count((int)s.m);
}


// ----- on a thread of its own -----
double SynthSettings::* lengthOf(const SynthSettings& s){ return s.k == "plaits" ? &SynthSettings::pd : s.k == "braids" ? &SynthSettings::sh : nullptr; }
Lab::Lab() : Thread("sound lab"){ startThread(); }
Lab::~Lab(){ signalThreadShouldExit(); go_.signal(); stopThread(4000); }
void Lab::files(std::vector<uint8_t> d, std::shared_ptr<const euclid::UserDataStore> y){ { const ScopedLock l(m_); dx7_ = std::move(d); yours_ = std::move(y); filesNew_ = true; } go_.signal(); }
void Lab::look(const SynthSettings& s, int note){ { const ScopedLock l(m_); look_ = Ask{ s, note, 0 }; } go_.signal(); }
void Lab::near(const SynthSettings& s, int note, double t){ { const ScopedLock l(m_); near_ = Ask{ s, note, t }; } go_.signal(); }
void Lab::lengths(const SynthSettings& s, int note){ { const ScopedLock l(m_); ends_ = Ask{ s, note, 0 }; } go_.signal(); }
void Lab::pull(const std::vector<Finger>& at){ { const ScopedLock l(m_); at_ = at; atN_++; if (at.empty()) fresh_ = false; } go_.signal(); }
std::shared_ptr<const Note> Lab::seen() const { const ScopedLock l(m_); return note_; }
std::shared_ptr<const Lab::Ends> Lab::ends() const { const ScopedLock l(m_); return len_; }
bool Lab::got(Got& g){ const ScopedLock l(m_); if (!fresh_) return false; g = got_; fresh_ = false; return true; }
bool Lab::idle() const { const ScopedLock l(m_); return !busy_ && !look_ && !near_ && !ends_ && !filesNew_; }
void Lab::run(){
  constexpr double SLICE = 14, EVERY = 11, BETWEEN = 220;   // ms: an answer to a finger at least this often, and no oftener; the whole note while one pulls
  Voice V; Pull P; bool begun = false; int seen = 0, still = 0; std::vector<Finger> at; double lookAt = -1e9;
  std::optional<Ask> E; std::shared_ptr<Ends> L; int n = 0; auto now = []{ return Time::getMillisecondCounterHiRes(); };
  auto answer = [&]{ const ScopedLock l(m_); if (at_.empty()) return; got_ = { P.now(), P.wave() }; fresh_ = true; moves++; };
  while (!threadShouldExit()){
    std::optional<Ask> look; bool moved = false, files = false; std::vector<uint8_t> dx7; std::shared_ptr<const euclid::UserDataStore> yours;
    {
      const ScopedLock l(m_); busy_ = true;
      if (filesNew_){ filesNew_ = false; files = true; dx7 = dx7_; yours = yours_; }
      if (near_ && at.empty()){ P.begin(near_->s, near_->note, near_->t); near_.reset(); begun = true; }   // (never under a finger)
      if (atN_ != seen){ seen = atN_; at = at_; moved = !at.empty(); still = 0; }
      if (look_ && (at.empty() || now() - lookAt > BETWEEN)){ look = look_; look_.reset(); lookAt = now(); }
      if (ends_){ E = ends_; ends_.reset(); L = std::make_shared<Ends>(); L->of = E->s; L->note = E->note; n = 0; }
    }
    if (files) V.data(std::move(dx7), std::move(yours));
    if (begun && !at.empty() && (moved || still < 5)){    // a finger: where it is now, then nearer and nearer while it stays
      const double t0 = now(); if (moved || P.done()){ P.move(V, at); if (!moved) still++; }
      while (!P.done() && now() - t0 < SLICE) P.refine(V);
      answer(); if (!look){ const double left = EVERY - (now() - t0); if (left > 1) Thread::sleep((int)left); continue; }
    }
    if (look){ auto o = open(V, look->s, look->note); const ScopedLock l(m_); note_ = o; continue; }
    if (begun && !P.ready()){ P.prepare(V); continue; }
    if (E && at.empty()){
      SynthSettings s = E->s; if (auto m = lengthOf(s)){ s.*m = (double)n / (LENGTHS - 1); L->at[(size_t)n] = open(V, s, E->note)->end; if (n) L->at[(size_t)n] = jmax(L->at[(size_t)n], L->at[(size_t)n - 1]); }
      if (++n >= LENGTHS || !lengthOf(s)){ const ScopedLock l(m_); len_ = L; L.reset(); E.reset(); }
      continue;
    }
    { const ScopedLock l(m_); busy_ = false; }
    go_.wait(at.empty() ? -1 : 30);
  }
}

// ----- your own sounds -----
static std::array<Saved, N> MINE; static int CHANGED = 0; static File FOLDER; static ThreadPool* POOL = nullptr;
const Shape& Saved::picture() const { static const Shape none; return pic && pic->done.load() ? pic->shape : none; }
const Saved& mine(int k){ return MINE[(size_t)jlimit(0, N - 1, k)]; }
int mineFree(){ for (int k = 0; k < N; k++) if (!MINE[(size_t)k].used) return k; return -1; }
static std::string bare(const RingSound& s){ RingSound r; r.hasSyn = s.hasSyn; r.syn = s.syn; r.syn.oc = 0; r.ins = s.ins; r.insOn = s.insOn; return euclid::soundJson(r) + (s.choke ? "c" : ""); }
int mineOf(const RingSound& s){ if (!s.hasSyn) return -1; const auto j = bare(s); for (int k = 0; k < N; k++) if (MINE[(size_t)k].used && MINE[(size_t)k].bare == j) return k; return -1; }
static File fileOf(int k){ return FOLDER.getChildFile("sound-" + String(k + 1) + ".json"); }
static bool readOne(int k){
  CHANGED++; auto& M = MINE[(size_t)k]; M = {}; const auto f = fileOf(k); if (!f.existsAsFile()) return false;
  const String t = f.loadFileAsString(); const auto v = JSON::parse(t); RingSound r;
  if (!v.isObject() || !euclid::readSound(t.toStdString(), r)) return false;
  M.s = r; M.s.choke = (int)v["ck"] == 1; M.at = jlimit(0.0, 127.0, v.hasProperty("at") ? (double)v["at"] : 60.0); M.name = v["name"].toString().trim().substring(0, 40); if (M.name.isEmpty()) M.name = "Sound " + String(k + 1);
  M.bare = bare(M.s); M.used = true; M.pic = std::make_shared<Saved::Pic>(); if (POOL) POOL->addJob([p = M.pic, s = M.s, n = roundToInt(M.at)]{ p->shape = play(s, n, 24000); p->done = true; });
  return true;
}
void readMine(const File& folder, ThreadPool& pool){ FOLDER = folder; POOL = &pool; for (int k = 0; k < N; k++) readOne(k); }
static bool writeOne(int k, const String& name, const RingSound& s, double at){
  RingSound r; r.hasSyn = true; r.syn = s.syn; r.ins = s.ins; r.insOn = s.insOn;
  const String body(euclid::soundJson(r)); if (!body.startsWith("{") || FOLDER == File() || !FOLDER.createDirectory()) return false;
  return whole::write(fileOf(k), "{\"v\":1,\"name\":" + JSON::toString(name.trim().substring(0, 40)) + ",\"at\":" + String(at, 2) + ",\"ck\":" + String(s.choke ? 1 : 0) + "," + body.substring(1));   // (written beside it, then put in its place)
}
bool keepMine(int k, const String& name, const RingSound& s, double at){ return k >= 0 && k < N && s.hasSyn && writeOne(k, name, s, at) && readOne(k); }
bool renameMine(int k, const String& name){ if (k < 0 || k >= N || !MINE[(size_t)k].used || name.trim().isEmpty()) return false; const Saved m = MINE[(size_t)k]; return writeOne(k, name, m.s, m.at) && readOne(k); }
String takeMine(int k){
  if (k < 0 || k >= N || !MINE[(size_t)k].used) return {};
  const auto f = fileOf(k); const String t = f.loadFileAsString(); if (t.isEmpty() || !f.deleteFile()) return {};
  readOne(k); return t;
}
bool putMine(int k, const String& text){
  if (k < 0 || k >= N || MINE[(size_t)k].used) k = mineFree();
  return k >= 0 && text.isNotEmpty() && FOLDER != File() && FOLDER.createDirectory() && whole::write(fileOf(k), text) && readOne(k);
}
int mineChanged(){ return CHANGED; }
void giveMine(const euclid::Engine& E, Ring& t, RingSound& s, int k, double notes){
  const auto& M = mine(k); if (!M.used) return;
  const bool drum = !s.hasSyn, one = t.role == "note" && t.scale == "off"; auto x = M.s.syn;
  if (drum && one && t.mode != euclid::Mode::Reply){   // a drum's note means nothing to it: the key's root, about where it was saved
    const int root = ((E.harm.root % 12) + 12) % 12, at = jlimit(0, 127, roundToInt(M.at) - 12 * x.oc); int n = at - (((at - root) % 12) + 12) % 12; if (at - n > 6) n += 12;
    t.note = jlimit(0, 127, n); notes = t.note;
  }
  while (x.oc > -2 && notes + 12 * x.oc > M.at + 18) x.oc--;
  while (x.oc < 2 && notes + 12 * x.oc < M.at - 18) x.oc++;
  s.syn = x; s.hasSyn = true; s.bzRaw.clear(); s.pitch = 0; s.choke = M.s.choke; s.ins = M.s.ins; s.insOn = M.s.insOn;
}

}  // namespace sounds
