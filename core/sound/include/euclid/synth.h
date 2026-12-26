// A ring's synth: Plaits (4 voices) or Braids (8 voices), with Euclid's envelopes, voice stealing and the ring's
// routes into the module's knobs. A line-by-line port of the web app's "synth" audio-thread processor
// (class Synth in src/js/23-braids.js), run in the same 128-frame render quanta.
#pragma once
#include "euclid/core.h"
#include "euclid/mi.h"
#include <array>
#include <vector>

namespace euclid {

// the knobs a note or a panel change carries (any subset): the message fields of the web app
enum SynthField { SF_M, SF_HA, SF_TI, SF_MO, SF_CO, SF_DECAY, SF_COLOUR, SF_FA, SF_TA, SF_MA, SF_AX, SF_ACC, SF_SD, SF_N };
struct SynthKnobs {
  std::array<double, SF_N> v{};
  uint32_t has = 0;
  std::array<int, 11> bs{}; bool hasBs = false;   // Braids: bits, rate, AD attack/decay, AD to FM/TIM/COL, AD VCA, drift, sign, flat
  void set(SynthField f, double x){ v[f] = x; has |= 1u << f; }
  bool on(SynthField f) const { return (has >> f) & 1u; }
  double get(SynthField f, double df) const { return on(f) ? v[f] : df; }
  void assign(const SynthKnobs& o){ for (int f = 0; f < SF_N; f++) if (o.on((SynthField)f)) set((SynthField)f, o.v[f]); if (o.hasBs){ bs = o.bs; hasBs = true; } }
};
struct SynthNote {
  double at = 0, len = 0.1, amp = 1, grp = 0; double note = 60; bool mono = false;
  NoteCtx nc;
  SynthKnobs k;                 // the knobs for this note
  SynthKnobs pin;               // what the step locked: stays put when the panel moves under the note
  double a = 0.001, d = 0.1, r = 0.02; bool hold = false;   // Euclid's envelope: attack, decay (to -40 dB), release, held for the note
};

class SynthProc {
public:
  enum Kind { Plaits, Braids };
  SynthProc(Kind kind, double sampleRate);
  Kind kind() const { return kind_; }
  ModRuntime M;                 // the ring's modulation, as this processor sees it
  void note(const SynthNote& n);            // "n": queued, starts at n.at
  void params(const SynthKnobs& k);         // "p": the panel moved
  void off(double grp);                     // "off": the notes of one hit let go
  void stop();                              // "stop"
  // the ring has gone to another engine: what's queued still plays, and it all fades out in its own time, a third of a
  // second at most. Nothing is cut. Then it rests, and can be played again
  void leave();
  // as new, for one note: nothing queued or sounding, the first voice and the dice as they were made. For a picture of a
  // sound, worked out off the audio thread by an engine of its own: the same note is the same wave every time
  void fresh(uint32_t dice = 0x21);
  bool busy() const { if (!q_.empty()) return true; for (auto& v : v_) if (v.st) return true; return false; }
  void userData(int slot, const uint8_t* data);   // Plaits: a DX7 bank, a terrain, a wavetable (4096 bytes), or null to clear
  // one render quantum (n <= 128 frames) starting at frame `frame` (time frame / sampleRate); adds into out
  void process(float* out, int n, int64_t frame);
private:
  struct Voice {
    int i = 0; const float* buf = nullptr; int k = 1 << 30; double carry = 0, a0 = 0, a1 = 0; int st = 0; double lvl = 0; int64_t age = 0;
    double rel = 0, att = 0, dec = 0, end = 0, amp = 0;
    bool hasD = false; SynthNote d; ModNote n;
    int m = -1; std::array<int, 11> bsk{}; bool bskSet = false; int sd = -1; bool sdSet = false;
    double ax = 0; bool axSet = false; double pt = -1; bool gateOpen = false;
    float f[24];
  };
  Kind kind_; double sr_; double rate_; int B_; double step_; double gain_; int N_;
  mi::Plaits* plaits_ = nullptr; mi::Braids* braids_ = nullptr;
  std::unique_ptr<mi::Plaits> P_; std::unique_ptr<mi::Braids> Bz_;
  std::vector<Voice> v_;
  std::vector<SynthNote> q_;
  double lastGrp_ = -1;
  double now_ = 0; int64_t frame_ = 0;      // currentTime and currentFrame of the quantum
  void setParams(Voice& v);
  void gate(Voice& v, float on);
  void start(const SynthNote& d);
  void render(Voice& v);
  float next(Voice& v){ if (v.k >= B_) render(v); return v.buf[v.k++]; }
  void renderSpan(float* out, int a, int b);
};

}  // namespace euclid
