// BeadsCore, BeadsProc, the inserts and RingProc from the web app's audio thread (src/js/23-braids.js), line by line.
#include "euclid/sound_procs.h"
#include <algorithm>
#include <cmath>

namespace euclid {
namespace {
const double PI = 3.14159265358979323846;
inline double clampd3(double u, double lo, double hi){ return u < lo ? lo : u > hi ? hi : u; }
const char* BD_ALL[] = { "tm", "tr", "sz", "zr", "sp", "hr", "pt", "pr", "dn", "fb", "dw", "rv", "fz", "gm", "q" };
// "x1." + "tm" without allocating
struct Id { char s[16]; Id(const char* pre, const char* k){ int i = 0; while (*pre && i < 15) s[i++] = *pre++; while (*k && i < 15) s[i++] = *k++; s[i] = 0; } };   // "x1." + "tm", no formatting
// insertion into a time-ordered queue (Array.sort is stable: equal times keep their arrival order)
void enqueue(std::vector<ProcNote>& q, const ProcNote& n){ auto it = std::upper_bound(q.begin(), q.end(), n.at, [](double at, const ProcNote& x){ return at < x.at; }); q.insert(it, n); }
}

// ======================= BeadsCore =======================
BeadsCore::BeadsCore(int mode, double sampleRate) : mode_(mode), sr_(sampleRate), fifo_(8192, 0.f){
  x_.reset(new mi::Beads(mode));
  io_ = x_->io(); MX_ = mi::Beads::kMaxBlock;
  setRate();
}
void BeadsCore::setBase(const Knobs& d){
  for (const char* k : BD_ALL){ const int i = d.find(k); if (i >= 0) base_.set(k, d.val[i]); }
  const int qi = d.find("q");
  if (qi >= 0 && (int)d.val[qi] != qq_){ qq_ = (int)d.val[qi]; x_->quality(qq_, false); setRate(); }
}
void BeadsCore::setRate(){ rp_ = (double)w_ - 96;   // (each new quality reads ahead a little: without this it came nearer to what isn't written yet every time)
  const double r = x_->rate(); step_ = r / sr_; B_ = std::max(4, std::min(MX_, (int)jsRound(r / 4000))); k_ = 1 << 30; }
// the knobs as the module gets them: panel (with the last note's locks), plus every route into each knob (prefix: s. for a ring, x1. for an insert)
void BeadsCore::apply(const ModRuntime* M, const char* pre, double now){
  Knobs b = base_; if (hasPin_) b.assign(pin_);
  const bool live = pre && pre[0] && M && M->any();
  const ModNote* n = hasN_ ? &n_ : nullptr;
  auto m = [&](const char* k){ if (!live) return 0.0; Id id(pre, k); return M->has(id.s) ? M->sum(id.s, n, now) : 0.0; };
  auto c = clampd3;
  const double pitch = (mode_ == 0 ? note_ - 48 : 0) + b.get("pt", 0) + m("pt") * 24;
  double fb;
  if (mode_ == 0 && live && M->has(Id(pre, "m").s)) fb = (std::max(0.0, std::min(11.0, jsRound(b.get("fb", 0) * 12 - 0.5 + m("m") * 12))) + 0.5) / 12;
  else fb = c(b.get("fb", 0) + (mode_ == 1 ? m("fb") : 0), 0, 1);
  x_->set((float)c(b.get("tm", 0.5) + m("tm"), 0, 1), (float)c(b.get("tr", 0) + m("tr") * 2, -1, 1), (float)c(b.get("sz", 0.5) + m("sz"), 0, 1), (float)c(b.get("zr", 0) + m("zr") * 2, -1, 1),
          (float)c(b.get("sp", 0.5) + m("sp"), 0, 1), (float)c(b.get("hr", 0) + m("hr") * 2, -1, 1), (float)pitch, (float)c(b.get("pr", 0) + m("pr") * 2, -1, 1), (float)c(b.get("dn", 1) + m("dn"), 0, 1),
          (float)fb, (float)c(b.get("dw", 1) + m("dw"), 0, 1), (float)c(b.get("rv", 0) + m("rv"), 0, 1));
  x_->grains((int)b.get("gm", 0)); x_->freeze(b.get("fz", 0) != 0);
}
void BeadsCore::start(const ProcNote& d, const ModRuntime* M, const char* pre, double now){
  setBase(d.k); note_ = d.hasNote ? d.note : 0; pin_ = d.pin; hasPin_ = d.hasPin;
  n_ = ModRuntime::note(d.at, M ? M->beat(d.at) : 0, d.len, d.nc); hasN_ = true;
  apply(M, pre, now); x_->seed((int)jsRound((d.len ? d.len : 0.05) * x_->rate()));   // the SEED gate stays high for the note
}
void BeadsCore::block(const ModRuntime* M, const char* pre, double now){
  const int B = B_; const double inv = 1 / step_;
  if (mode_ == 1) for (int j = 0; j < B; j++){   // the input, resampled from the host rate
    const double p = rp_ + j * inv; const int64_t i = (int64_t)std::floor(p); const double f = p - i; const int64_t N = (int64_t)fifo_.size() / 2;
    const int64_t a = ((i % N) + N) % N, b2 = (((i + 1) % N) + N) % N;
    io_[2 * j] = (float)(fifo_[2 * a] + (fifo_[2 * b2] - fifo_[2 * a]) * f);
    io_[2 * j + 1] = (float)(fifo_[2 * a + 1] + (fifo_[2 * b2 + 1] - fifo_[2 * a + 1]) * f);
  }
  rp_ += B * inv;
  apply(M, pre, now); x_->render(B);
  out_ = io_ + 2 * MX_; k_ = 0;
}
const double* BeadsCore::tick(double l, double r, const ModRuntime* M, const char* pre, double now){
  if (mode_ == 1){ const int64_t N = (int64_t)fifo_.size() / 2, w = w_ % N; fifo_[2 * w] = (float)l; fifo_[2 * w + 1] = (float)r; w_++; }
  carry_ += step_;
  while (carry_ >= 1){
    if (k_ >= B_) block(M, pre, now);
    a0_[0] = a1_[0]; a0_[1] = a1_[1];
    a1_[0] = out_[2 * k_]; a1_[1] = out_[2 * k_ + 1]; k_++; carry_ -= 1;
  }
  const double ol = a0_[0] + (a1_[0] - a0_[0]) * carry_, orr = a0_[1] + (a1_[1] - a0_[1]) * carry_;
  o_[0] = ol == ol ? ol : 0; o_[1] = orr == orr ? orr : 0;   // never NaN
  return o_;
}

// ======================= BeadsProc =======================
BeadsProc::BeadsProc(int mode, double sampleRate) : mode_(mode), sr_(sampleRate){
  on_ = mode == 1; gain_ = mode == 1 ? 1 : 0; q_.reserve(256);
  c_.reset(new BeadsCore(mode, sampleRate));
}
void BeadsProc::note(const ProcNote& n){ leaving_ = false; enqueue(q_, n); }
void BeadsProc::params(const Knobs& k){ c_->setBase(k); }
void BeadsProc::stop(){ q_.clear(); c_->seed(0); if (mode_ == 0) on_ = false; }
void BeadsProc::off(){ c_->clearPin(); c_->seed(0); if (mode_ == 0) on_ = false; }
void BeadsProc::leave(){ leaving_ = true; left_ = q_.empty() ? 0 : q_.back().at + 0.12; }   // (0: from the next block on)
void BeadsProc::process(const float* il, const float* ir, float* L, float* R, int n, int64_t frame){
  const double sr = sr_, now = frame / sr; const char* pre = mode_ == 0 ? "s." : "";
  if (!ir) ir = il;
  M.glide();
  std::fill(L, L + n, 0.f); std::fill(R, R + n, 0.f);
  if (mode_ == 0 && !on_ && q_.empty() && gain_ < 1e-4){ leaving_ = false; return; }
  if (leaving_ && q_.empty() && now >= left_){ leaving_ = false; c_->seed(0); on_ = false; }
  for (int i = 0; i < n; i++){
    while (!q_.empty() && q_.front().at <= now + i / sr){ on_ = true; ProcNote d = q_.front(); q_.erase(q_.begin()); c_->start(d, &M, pre, now); }
    const double* v = c_->tick(il ? il[i] : 0, ir ? ir[i] : 0, &M, pre, now);
    gain_ += ((on_ ? 1 : 0) - gain_) * 0.002;   // Stop fades a synth ring out
    L[i] = (float)(v[0] * gain_); R[i] = (float)(v[1] * gain_);
  }
}

// ======================= inserts =======================
namespace {
const std::vector<const char*> K_FILTER = { "cut", "res", "drv", "kt" }, K_DRIVE = { "drv", "fold", "tone", "mix" }, K_CRUSH = { "bits", "rate", "mix" },
  K_DELAY = { "fb", "tone", "wob", "mix" }, K_BEADS = { "tm", "sz", "sp", "dn", "pt", "fb", "dw", "rv" }, K_RINGS = { "st", "br", "dm", "ps", "pt", "mix" },
  K_WARPS = { "al", "ti", "lc", "lm", "pt", "mix" }, K_NONE = {};

class FxFilter : public Fx {   // a state-variable filter (topology-preserving), with drive and key tracking
  double s[2][2] = {{0, 0}, {0, 0}}, cs = 0.6, k = 0, a1 = 0, a2 = 0, a3 = 0, dg = 1, dm = 1; int mode = 0; double sr;
public:
  explicit FxFilter(double r) : sr(r){}
  void prep(const Knobs* P, const Knobs& p, const FxCtx& ctx) override {
    cs += (P->get("cut", 0) - cs) * 0.5;
    double fc = 20 * std::pow(1000.0, cs) * std::pow(2.0, ctx.key * 24 * P->get("kt", 0) / 12);
    fc = std::min(fc, sr * 0.45);
    const double g = std::tan(PI * fc / sr); k = 2 - 1.96 * std::min(1.0, P->get("res", 0));
    a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2;
    const double drv = P->get("drv", 0); dg = 1 + drv * 8; dm = drv > 0 ? 1 / std::sqrt(dg) : 1; mode = (int)p.get("mode", 0);
  }
  double ch(double x, int c){
    double* st = s[c]; x = dg > 1 ? std::tanh(x * dg) * dm : x;
    const double v3 = x - st[1], v1 = a1 * st[0] + a2 * v3, v2 = st[1] + a2 * st[0] + a3 * v3;
    st[0] = 2 * v1 - st[0]; st[1] = 2 * v2 - st[1];
    switch (mode){ case 1: return v1; case 2: return x - k * v1 - v2; case 3: return x - k * v1; default: return v2; }
  }
  void run(double l, double r, double* o, const ModRuntime&, double) override { o[0] = ch(l, 0); o[1] = ch(r, 1); }
};
class FxDrive : public Fx {    // soft clip into a wavefolder, then a tone filter
  double lp[2] = {0, 0}, g = 1, f = 0, c = 0, mix = 1, mk = 1, sr;
public:
  explicit FxDrive(double r) : sr(r){}
  void prep(const Knobs* P, const Knobs&, const FxCtx&) override {
    const double drv = P->get("drv", 0); g = 1 + drv * 30; f = P->get("fold", 0); c = 1 - std::exp(-2 * PI * 500 * std::pow(40.0, P->get("tone", 0)) / sr); mix = P->get("mix", 0); mk = 1 / (1 + drv * 1.5);
  }
  double ch(double x, int k){
    double y = std::tanh(x * g); if (f > 0) y = y * (1 - f) + std::sin(x * g * (1 + 3 * f) * PI / 2) * f;
    lp[k] += (y - lp[k]) * c; return x + (lp[k] * mk - x) * mix;
  }
  void run(double l, double r, double* o, const ModRuntime&, double) override { o[0] = ch(l, 0); o[1] = ch(r, 1); }
};
class FxCrush : public Fx {    // fewer bits, a lower sample rate
  double h[2] = {0, 0}, q = 1, mix = 1; int n = 0, N = 1;
public:
  void prep(const Knobs* P, const Knobs&, const FxCtx&) override {
    q = std::pow(2.0, 16 - P->get("bits", 0) * 14) / 2; const double rt = P->get("rate", 0); N = 1 + (int)std::floor(rt * rt * 47); mix = P->get("mix", 0);
  }
  void run(double l, double r, double* o, const ModRuntime&, double) override {
    if (++n >= N){ n = 0; h[0] = jsRound(l * q) / q; h[1] = jsRound(r * q) / q; }
    o[0] = l + (h[0] - l) * mix; o[1] = r + (h[1] - r) * mix;
  }
};
const double DL_BEATS[] = { 0.25, 0.5, 0.75, 1, 1.5, 2 };
class FxDelay : public Fx {    // the tape delay, per ring: ping-pong, synced, with tone and wobble in the repeats
  int64_t N = 1, mk = 0, w = 0; std::vector<float> b0, b1; double lp[2] = {0, 0}, ph = 0, d = 0, fb = 0, c = 0, wob = 0, mix = 0, sr;
public:
  explicit FxDelay(double r) : sr(r){ while (N < sr * 2.6) N *= 2; mk = N - 1; b0.assign(N, 0.f); b1.assign(N, 0.f); }
  void prep(const Knobs* P, const Knobs& p, const FxCtx& ctx) override {
    const int ti = std::max(0, std::min(5, (int)p.get("time", 2)));
    const double want = DL_BEATS[ti] * 60 / (ctx.bpm ? ctx.bpm : 120) * sr;
    d = d ? d + (want - d) * 0.05 : want;
    fb = std::min(0.92, P->get("fb", 0)); c = 1 - std::exp(-2 * PI * 600 * std::pow(25.0, P->get("tone", 0)) / sr); wob = P->get("wob", 0) * 0.004 * sr; mix = P->get("mix", 0);
  }
  double rd(const std::vector<float>& buf, double dd) const { const double p = w - dd; const int64_t i = (int64_t)std::floor(p); const double f = p - i; const double a = buf[i & mk], b = buf[(i + 1) & mk]; return a + (b - a) * f; }
  void run(double l, double r, double* o, const ModRuntime&, double) override {
    if ((ph += 0.9 / sr) > 1) ph -= 1;
    const double dd = std::max(16.0, std::min((double)(N - 4), d + (wob ? std::sin(2 * PI * ph) * wob : 0)));
    const double dl = rd(b0, dd), dr = rd(b1, dd); const int64_t wi = w & mk;
    lp[0] += (dl - lp[0]) * c; lp[1] += (dr - lp[1]) * c;
    b0[wi] = (float)((l + r) * 0.5 + fb * lp[1]); b1[wi] = (float)(fb * lp[0]); w = (w + 1) & mk;
    o[0] = l + dl * mix; o[1] = r + dr * mix;
  }
};
class FxBeads : public Fx {    // Beads on the ring's own sound, seeded by the ring's hits
  BeadsCore c; char pre[4];
public:
  FxBeads(int slot, double sr) : c(1, sr){ pre[0] = 'x'; pre[1] = (char)('1' + slot); pre[2] = '.'; pre[3] = 0; }
  void prep(const Knobs*, const Knobs& p, const FxCtx&) override {
    Knobs b;
    for (const char* k : { "tm", "sz", "sp", "dn", "pt", "fb", "dw", "rv" }){ const int i = p.find(k); if (i >= 0) b.set(k, p.val[i]); }
    b.set("gm", (double)(int)p.get("gm", 0)); b.set("fz", p.get("fz", 0) ? 1 : 0); b.set("q", p.get("q", 2));
    c.setBase(b);
  }
  bool takesNotes() const override { return true; }
  void note(const ProcNote& d, const ModRuntime& M, double now) override { c.start(d, &M, pre, now); }
  void run(double l, double r, double* o, const ModRuntime& M, double now) override { const double* v = c.tick(l, r, &M, pre, now); o[0] = v[0]; o[1] = v[1]; }
};
// a module that works in fixed blocks, run one sample at a time: the output is one block late (0.5 ms for Rings)
class FxRings : public Fx {    // Rings: the ring's sound (or Rings' own exciter) strikes the resonator at the ring's notes
  mi::Rings x; int N; float* io; int k = 0; double tune, nn = 48, mix = 1;
public:
  explicit FxRings(double sr){ N = x.maxBlock(); io = x.io(); tune = 12 * std::log2(48000 / sr); }
  void prep(const Knobs* P, const Knobs& p, const FxCtx&) override {
    const double po = p.get("po", 0);
    x.set((float)P->get("st", 0), (float)P->get("br", 0), (float)P->get("dm", 0), (float)P->get("ps", 0), (int)p.get("md", 0), po ? (int)po : 1, 0, (int)p.get("ex", 0));
    x.fm((float)(P->get("pt", 0) + tune)); mix = P->get("mix", 0);
  }
  bool takesNotes() const override { return true; }
  void note(const ProcNote& d, const ModRuntime&, double) override { x.note((float)(d.hasNote ? d.note : nn), true); if (d.hasNote) nn = d.note; }
  void run(double l, double r, double* o, const ModRuntime&, double) override {
    const double wl = io[N + k], wr = io[2 * N + k];
    io[k] = (float)((l + r) * 0.5);
    if (++k >= N){ k = 0; x.render(N); }
    o[0] = l + (wl - l) * mix; o[1] = r + (wr - r) * mix;
  }
};
class FxWarps : public Fx {    // Warps: the ring's sound modulates Warps' own oscillator, which plays the ring's notes
  mi::Warps x; int N = 32, M; float* io; int k = 0; double nn = 48, mix = 1;
public:
  explicit FxWarps(double sr) : x((float)sr){ M = x.maxBlock(); io = x.io(); }
  void prep(const Knobs* P, const Knobs& p, const FxCtx&) override {
    const double sh = p.get("sh", 0);
    x.set((float)P->get("al", 0), (float)P->get("ti", 0), (float)P->get("lc", 0), (float)P->get("lm", 0), sh ? (int)sh : 1, (float)(nn + P->get("pt", 0))); mix = P->get("mix", 0);
  }
  bool takesNotes() const override { return true; }
  void note(const ProcNote& d, const ModRuntime&, double) override { if (d.hasNote) nn = d.note; }
  void run(double l, double r, double* o, const ModRuntime&, double) override {
    const int ob = 2 * M; const double wl = io[ob + 2 * k], wr = wl;   // the main output, both sides (aux is the bare oscillator)
    io[2 * k] = (float)l; io[2 * k + 1] = (float)r;
    if (++k >= N){ k = 0; x.render(N); }
    o[0] = l + (wl - l) * mix; o[1] = r + (wr - r) * mix;
  }
};
}  // namespace

const std::vector<const char*>& fxKeys(const std::string& k){
  if (k == "filter") return K_FILTER; if (k == "drive") return K_DRIVE; if (k == "crush") return K_CRUSH; if (k == "delay") return K_DELAY;
  if (k == "beads") return K_BEADS; if (k == "rings") return K_RINGS; if (k == "warps") return K_WARPS; return K_NONE;
}
std::unique_ptr<Fx> makeFx(const std::string& k, int slot, double sr){
  std::unique_ptr<Fx> m;
  if (k == "filter") m.reset(new FxFilter(sr)); else if (k == "drive") m.reset(new FxDrive(sr)); else if (k == "crush") m.reset(new FxCrush());
  else if (k == "delay") m.reset(new FxDelay(sr)); else if (k == "beads") m.reset(new FxBeads(slot, sr)); else if (k == "rings") m.reset(new FxRings(sr));
  else if (k == "warps") m.reset(new FxWarps(sr));
  if (m) m->kind = k;
  return m;
}

// ======================= RingProc =======================
RingProc::RingProc(double sampleRate) : sr_(sampleRate), bl_(128), br_(128){ q_.reserve(256); }
void RingProc::note(const ProcNote& n){ enqueue(q_, n); }
void RingProc::setFx(const std::array<const InsSlot*, 3>& slots){
  for (int i = 0; i < 3; i++){
    const InsSlot* sl = slots[i];
    if (!sl){ fx_[i].reset(); fxp_[i] = Knobs(); continue; }
    if (!fx_[i] || fx_[i]->kind != sl->k) fx_[i] = makeFx(sl->k, i, sr_);
    fxp_[i] = sl->p;
  }
}
std::unique_ptr<FxChain> FxChain::make(const std::array<const InsSlot*, 3>& slots, double sr){
  auto c = std::make_unique<FxChain>(); c->sr = sr;
  for (int i = 0; i < 3; i++) if (slots[i]){ c->fx[i] = makeFx(slots[i]->k, i, sr); c->p[i] = slots[i]->p; }
  return c;
}
std::unique_ptr<FxChain> RingProc::swapFx(std::unique_ptr<FxChain> c){
  if (!c || c->sr != sr_) return c;
  std::swap(c->fx, fx_); std::swap(c->p, fxp_);       // (c: what it had)
  std::swap(c, old_); fade_ = FADE;
  return c;
}
// an insert's knobs now: its panel values plus routes (pitch moves in semitones)
void RingProc::fxVals(const Fx& fx, const Knobs& p, int i, const ModNote* n, double now, Knobs& P) const {
  P = Knobs(); const bool live = M.any();
  for (const char* k : fxKeys(fx.kind)){
    const char pre[4] = { 'x', (char)('1' + i), '.', 0 }; Id id(pre, k);
    const double m = live && M.has(id.s) ? M.sum(id.s, n, now) : 0;
    P.set(k, std::strcmp(k, "pt") == 0 ? p.get(k, 0) + m * 24 : clampd3(p.get(k, 0) + m, 0, 1));
  }
}
// the amp's knobs now: base plus routes
RackBase RingProc::vals(double now) const {
  const RackBase& b = base; const bool live = M.any(); const ModNote* n = hasN_ ? &n_ : nullptr;
  auto m = [&](const char* id){ return live && M.has(id) ? M.sum(id, n, now) : 0.0; };
  RackBase v;
  v.lv = clampd3(b.lv + m("a.lv") * 1.5, 0, 1.5); v.pan = clampd3(b.pan + m("a.pan") * 2, -1, 1);
  v.sd = clampd3(b.sd + m("a.sd"), 0, 1); v.sr = clampd3(b.sr + m("a.sr"), 0, 1); v.sb = clampd3(b.sb + m("a.sb"), 0, 1);
  return v;
}
void RingProc::through(std::array<std::unique_ptr<Fx>, 3>& fx, const std::array<Knobs, 3>& p, float* l, float* r, int n, double now, double t0){
  const ModNote* nn = hasN_ ? &n_ : nullptr; FxCtx ctx; ctx.key = hasN_ ? n_.key : 0; ctx.bpm = M.bpm(); Knobs P;
  for (int k = 0; k < 3; k++) if (fx[k]){ const bool bd = fx[k]->kind == "beads"; if (!bd) fxVals(*fx[k], p[k], k, M.any() ? nn : nullptr, now, P); fx[k]->prep(bd ? nullptr : &P, p[k], ctx); }
  for (int k = 0; k < 3; k++){
    Fx* f = fx[k].get(); if (!f) continue; double o[2];
    for (int i = 0; i < n; i++){ f->run(l[i], r[i], o, M, t0); const double x = o[0], y = o[1]; if (x == x && y == y){ l[i] = (float)x; r[i] = (float)y; } }   // NaN never leaves an insert
  }
}
void RingProc::process(const float* iL, const float* iR, float* const out[4][2], int n, int64_t frame){
  const double sr = sr_, t0 = frame / sr;
  if (!iR) iR = iL;
  M.glide();
  if ((int)bl_.size() < n){ bl_.resize(n); br_.resize(n); }
  for (int j = 0; j < n; j += 32){
    const double now = t0 + j / sr; const int e = std::min(n, j + 32);
    while (!q_.empty() && q_.front().at <= now){
      ProcNote d = q_.front(); q_.erase(q_.begin());
      n_ = ModRuntime::note(d.at, M.beat(d.at), d.len, d.nc); hasN_ = true;
      for (int k = 0; k < 3; k++) if (fx_[k] && fx_[k]->takesNotes()) fx_[k]->note(d, M, t0);
      if (fade_ > 0) for (auto& f : old_->fx) if (f && f->takesNotes()) f->note(d, M, t0);
    }
    const RackBase to = vals(now), from = hasCur_ ? cur_ : to; cur_ = to; hasCur_ = true;
    // the sound through the inserts, one effect at a time over this short block
    float* bl = bl_.data(); float* br = br_.data();
    for (int i = j; i < e; i++){ const double a = iL ? iL[i] : 0, b = iR ? iR[i] : 0; bl[i] = (float)(a == a ? a : 0); br[i] = (float)(b == b ? b : 0); }   // a NaN from the sound stops here
    const bool fade = fade_ > 0; if (fade){ std::copy(bl + j, bl + e, ol_.data()); std::copy(br + j, br + e, or_.data()); }
    if (anyFx()) through(fx_, fxp_, bl + j, br + j, e - j, now, t0);
    if (fade){   // the inserts it had, on their way out
      through(old_->fx, old_->p, ol_.data(), or_.data(), e - j, now, t0);
      for (int i = j; i < e; i++){ const float u = (float)std::max(0, fade_ - (i - j)) / FADE, a = u * u * (3 - 2 * u); bl[i] += (ol_[(size_t)(i - j)] - bl[i]) * a; br[i] += (or_[(size_t)(i - j)] - br[i]) * a; }
      fade_ = std::max(0, fade_ - (e - j));
    }
    if (folOn_){   // the ring's level after its inserts, for other rings to follow: fast up, slow down
      double pk = 0; for (int i = j; i < e; i++){ const double a = std::fabs(bl[i]), b = std::fabs(br[i]); if (a > pk) pk = a; if (b > pk) pk = b; }
      fol_ += (pk - fol_) * (pk > fol_ ? 0.5 : 0.012);
    }
    // level and pan as left/right gains, and the three sends, each ramped across the block
    auto gL = [](const RackBase& v){ return v.lv * (v.pan > 0 ? 1 - v.pan : 1); };
    auto gR = [](const RackBase& v){ return v.lv * (v.pan < 0 ? 1 + v.pan : 1); };
    const double g0[5] = { gL(from), gR(from), from.sd, from.sr, from.sb }, g1[5] = { gL(to), gR(to), to.sd, to.sr, to.sb };
    const int len = e - j;
    for (int o = 0; o < 4; o++){
      float* oL = out[o][0]; float* oR = out[o][1]; if (!oL) continue;
      const double s0 = o ? g0[o + 1] : 1, s1 = o ? g1[o + 1] : 1;
      for (int i = j; i < e; i++){
        const double f = (double)(i - j + 1) / len, sd = s0 + (s1 - s0) * f;
        oL[i] = (float)(bl[i] * (g0[0] + (g1[0] - g0[0]) * f) * sd); if (oR) oR[i] = (float)(br[i] * (g0[1] + (g1[1] - g0[1]) * f) * sd);
      }
    }
  }
}

}  // namespace euclid
