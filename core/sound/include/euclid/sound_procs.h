// The rest of the web app's audio thread (src/js/23-braids.js, SYNTH_PROC), line by line:
//  - BeadsCore / BeadsProc: Beads as a ring's synth (mode 0), the Beads send (mode 1), and inside a Beads insert
//  - the inserts: Filter, Drive, Crush, Tape delay, Beads, Rings, Warps
//  - RingProc: a ring's rack (inserts, then level and pan, and the delay, reverb and Beads sends)
// All run in the same 128-frame render quanta as the web app, so they play exactly what it plays.
#pragma once
#include "euclid/core.h"
#include "euclid/mi.h"
#include <array>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace euclid {

// a small fixed set of named knobs (an insert's panel, Beads' knobs): no allocation on the audio thread
struct Knobs {
  static constexpr int MAX = 16;
  std::array<std::array<char, 8>, MAX> key{}; std::array<double, MAX> val{}; int n = 0;
  int find(const char* k) const { for (int i = 0; i < n; i++) if (std::strncmp(key[i].data(), k, 8) == 0) return i; return -1; }
  bool has(const char* k) const { return find(k) >= 0; }
  double get(const char* k, double df) const { int i = find(k); return i < 0 ? df : val[i]; }
  void set(const char* k, double v){ int i = find(k); if (i < 0 && n < MAX){ i = n++; std::strncpy(key[i].data(), k, 7); key[i][7] = 0; } if (i >= 0) val[i] = v; }
  void erase(const char* k){ int i = find(k); if (i < 0) return; for (int j = i; j < n - 1; j++){ key[j] = key[j + 1]; val[j] = val[j + 1]; } n--; }
  void assign(const Knobs& o){ for (int i = 0; i < o.n; i++) set(o.key[i].data(), o.val[i]); }
};

// a note as the audio thread gets it (beads synth, rack): when, how long, which, and its modulation context
struct ProcNote { double at = 0, len = 0, note = 0; bool hasNote = false; NoteCtx nc; Knobs k; Knobs pin; bool hasPin = false; };

// ----- Beads' engine at the host rate, one sample in and out -----
class BeadsCore {
public:
  BeadsCore(int mode, double sampleRate);
  void setBase(const Knobs& d);
  void start(const ProcNote& d, const ModRuntime* M, const char* pre, double now);
  const double* tick(double l, double r, const ModRuntime* M, const char* pre, double now);   // [l, r]
  void seed(int samples){ x_->seed(samples); }
  void clearPin(){ pin_.n = 0; hasPin_ = false; }
private:
  int mode_; double sr_; Knobs base_; double note_ = 0; Knobs pin_; bool hasPin_ = false; ModNote n_; bool hasN_ = false; int B_ = 12;
  std::vector<float> fifo_; int64_t w_ = 0; double rp_ = -96; int k_ = 1 << 30; double carry_ = 0, a0_[2] = {0, 0}, a1_[2] = {0, 0}, o_[2] = {0, 0};
  std::unique_ptr<mi::Beads> x_; float* io_; int MX_; double step_ = 1; int qq_ = -1; const float* out_ = nullptr;
  void setRate();
  void apply(const ModRuntime* M, const char* pre, double now);
  void block(const ModRuntime* M, const char* pre, double now);
};

// ----- BeadsProc: a Beads ring (mode 0) or the Beads send (mode 1), stereo out -----
class BeadsProc {
public:
  BeadsProc(int mode, double sampleRate);
  ModRuntime M;
  void note(const ProcNote& n);
  void params(const Knobs& k);
  void stop();
  void off();
  void leave();             // (mode 0) the ring has gone to another engine: what's queued still plays, then it fades and rests
  bool busy() const { return on_ || !q_.empty() || gain_ >= 1e-4; }
  // one render quantum; in may be null (no input); writes L, R
  void process(const float* inL, const float* inR, float* L, float* R, int n, int64_t frame);
private:
  int mode_; double sr_; std::unique_ptr<BeadsCore> c_; std::vector<ProcNote> q_; bool on_; double gain_; bool leaving_ = false; double left_ = 0;
};

// ----- the inserts -----
struct FxCtx { double key = 0, bpm = 120; };
class Fx {
public:
  virtual ~Fx() = default;
  std::string kind;
  virtual void prep(const Knobs* P, const Knobs& p, const FxCtx& c) = 0;   // once per 32 frames: the knobs now (P, with routes), the panel (p)
  virtual void note(const ProcNote&, const ModRuntime&, double){ }
  virtual bool takesNotes() const { return false; }
  virtual void run(double l, double r, double* o, const ModRuntime& M, double now) = 0;
};
std::unique_ptr<Fx> makeFx(const std::string& kind, int slot, double sampleRate);
const std::vector<const char*>& fxKeys(const std::string& kind);   // FX_KEYS: the knobs that are modulation destinations

// ----- RingProc: a ring's rack. Four stereo outputs: the mix, and the delay, reverb and Beads sends -----
struct RackBase { double lv = 0.8, pan = 0, sd = 0, sr = 0, sb = 0; };
struct InsSlot { std::string k; Knobs p; };
// three inserts made ahead of being needed (some are far too slow to make for the audio thread to wait for)
struct FxChain {
  std::array<std::unique_ptr<Fx>, 3> fx; std::array<Knobs, 3> p; double sr = 0;
  static std::unique_ptr<FxChain> make(const std::array<const InsSlot*, 3>& slots, double sampleRate);
};
class RingProc {
public:
  explicit RingProc(double sampleRate);
  ModRuntime M;
  RackBase base;
  void note(const ProcNote& n);
  void setFx(const std::array<const InsSlot*, 3>& slots);   // a slot's same effect keeps its state (a delay's tail); a new one starts fresh
  // other inserts while it plays, without a click: the ones it had go on hearing the ring and fade out under the new ones
  // (FADE frames). What comes back is what faded out the time before, to be freed off the audio thread
  static constexpr int FADE = 1024;
  std::unique_ptr<FxChain> swapFx(std::unique_ptr<FxChain> c);
  bool fading() const { return fade_ > 0; }
  std::unique_ptr<FxChain> faded(){ return fade_ > 0 ? nullptr : std::move(old_); }
  bool hasFaded() const { return old_ && fade_ <= 0; }
  void follow(bool on){ if (on != folOn_) fol_ = 0; folOn_ = on; }   // (an edit doesn't drop the level heard)
  double level() const { return std::min(1.0, fol_ * 2); }   // what fol:N rings hear, 0..1
  // one render quantum: in (stereo, or null), out[4][2] channels of n frames
  void process(const float* inL, const float* inR, float* const out[4][2], int n, int64_t frame);
  bool anyFx() const { return fx_[0] || fx_[1] || fx_[2]; }
private:
  double sr_; bool hasCur_ = false; RackBase cur_; ModNote n_; bool hasN_ = false; std::vector<ProcNote> q_;
  bool folOn_ = false; double fol_ = 0;
  std::array<std::unique_ptr<Fx>, 3> fx_; std::array<Knobs, 3> fxp_;
  std::vector<float> bl_, br_;
  std::unique_ptr<FxChain> old_; int fade_ = 0; std::array<float, 32> ol_{}, or_{};
  RackBase vals(double now) const;
  void fxVals(const Fx& fx, const Knobs& p, int i, const ModNote* n, double now, Knobs& P) const;
  void through(std::array<std::unique_ptr<Fx>, 3>& fx, const std::array<Knobs, 3>& p, float* l, float* r, int n, double now, double t0);
};

}  // namespace euclid
