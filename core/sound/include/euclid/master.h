// The master bus of the web app (src/js/20-audio.js buildFx/applyFx/buildIR/applyDJ/ensureCtx):
//   delay send -> tempo-synced ping-pong tape delay (low-passed repeats, wow and flutter)
//   reverb send -> a generated stereo impulse (decaying noise that darkens), convolved
//   Beads send -> Beads as an effect
//   mix -> master gain 0.85 -> DJ filter (low-pass, high-pass) -> compressor (threshold -10 dB, ratio 4) -> out
#pragma once
#include "euclid/sound_procs.h"
#include "euclid/wa.h"
#include "euclid/fft.h"
#include <complex>
#include <memory>
#include <vector>

namespace euclid {

struct FxSettings { int steps = 3; double fb = 45, tone = 55; bool pp = true; double size = 22, dlv = 100, rlv = 100; };   // the web app's fx
struct BeadsFxSettings { double tm = 0.5, tr = 0, sz = 0.5, zr = 0, sp = 0.5, hr = 0, pt = 0, pr = 0, dn = 0.75, fb = 0.3, dw = 1, rv = 0.3; int q = 3; bool fz = false; int sd = -1; double lv = 80; };

// stereo convolution with a long impulse (left with its own, right with its own), in partitions that grow along
// the impulse: 128 frames for the first 2048 (no added latency), 2048 up to 32768, then 16384. Both channels share
// each FFT (left real, right imaginary), and only the half spectrum a real signal needs is multiplied.
// The last partitions' result isn't needed for another 16384 frames, so their work (an FFT of 32768 and back: 30 ms and
// more on a warm phone) is done a piece at each block instead of all in one, where it came too late to be heard in time.
class StereoConvolver {
public:
  void setImpulse(const std::vector<float>& irL, const std::vector<float>& irR);
  void process(const float* inL, const float* inR, float* outL, float* outR, int n);
  bool atOnce = false;                          // (tests: all of it in one block, as it was. The same samples)
  bool rests = true;                            // nothing sent to it for longer than it rings: it does nothing, and nothing is what it gives (false: tests)
private:
  using cf = std::complex<float>;
  struct Stage {
    int B = 0, N = 0, H2 = 0, nParts = 0, pos = 0, fill = 0, passes = 0, step = -1; int64_t at = 0; size_t from = 0;   // step: the next piece of a block spread out (-1: none), its result due from at
    std::unique_ptr<FFT> fft;
    std::vector<cf> HL, HR, XL, XR;             // nParts x (N/2 + 1), flat
    std::vector<double> inL, inR;               // [previous block, this block]
    std::vector<float> outL, outR;              // the block's result
    std::vector<std::complex<double>> z; std::vector<cf> aL, aR;
  };
  std::vector<std::unique_ptr<Stage>> st_; bool on_ = false;
  std::vector<float> ringL_, ringR_; int64_t t_ = 0; int64_t mask_ = 0;   // results waiting for their time
  int64_t quiet_ = 0, rings_ = 0;               // frames since anything came in; how long the last of it can be heard, and be anywhere in here
  void init(Stage& s, int B, const std::vector<float>& irL, const std::vector<float>& irR, size_t from, size_t to);
  void block(Stage& s);                         // a whole block, or its parts:
  void take(Stage& s); void split(Stage& s); void multiply(Stage& s, int p); void join(Stage& s); void finish(Stage& s);
  void piece(Stage& s);
};

// Chromium's DynamicsCompressor (knee, ratio, adaptive release, 6 ms look-ahead), stereo
class Compressor {
public:
  explicit Compressor(double sampleRate);
  double threshold = -10, knee = 30, ratio = 4, attack = 0.003, release = 0.25;
  void process(float* L, float* R, int n);
  int latency() const { return preFrames_; }     // frames: what goes in comes out this much later
private:
  double sr_; std::vector<float> dl_[2]; int rd_ = 0, wr_ = 0; int preFrames_ = 0;
  double detectorAverage_ = 0, compressorGain_ = 1, maxAttackDiff_ = -1, postAt_ = -1, post_ = 0;   // postAt_: the gain post_ was worked out for
  double linThr_ = 0, slope_ = 0, k_ = 0, kneeThrDb_ = 0, kneeThr_ = 0, ykneeThrDb_ = 0; double lastThr_ = 1e9, lastKnee_ = -1, lastRatio_ = -1;
  double kneeCurve(double x, double k) const; double saturate(double x, double k) const; double slopeAt(double x, double k) const; double kAtSlope(double s) const;
  void curve(double thr, double knee, double ratio);
  float frameBuf_[2][32];
};

class Master {
public:
  explicit Master(double sampleRate);
  FxSettings fx; BeadsFxSettings bfx; double dj = 0, wobble = 0, bpm = 120;
  void apply(double now);                         // applyFx + applyDJ + Beads levels: after any change
  void rebuildReverb();                           // buildIR: after a size change
  // the same in two halves, for a host that can't stall its audio: the impulse for a size (heavy; touches nothing,
  // any thread), then put in place (a pointer swap; the old one comes back to be freed off the audio thread)
  std::unique_ptr<StereoConvolver> makeReverb(double size) const;
  // the one it had goes on for a moment, fading, with nothing new sent to it (its tail stopped dead before); what comes back is the one before that. fadedReverb(): it, once it's gone
  std::unique_ptr<StereoConvolver> swapReverb(std::unique_ptr<StereoConvolver> c){ std::swap(c, conv_); std::swap(c, was_); wasLeft_ = WAS; return c; }
  std::unique_ptr<StereoConvolver> fadedReverb(){ return wasLeft_ <= 0 ? std::move(was_) : nullptr; }
  bool rests = true;                              // (tests: false, everything worked out all the time. The same samples)
  void masterMods(double now, double ddj, double dfb, double dtn, double dwb, double dlv, double drl, unsigned has);   // g.* routes
  int latency() const { return comp_.latency(); }
  float* tap[3][2] = {};                          // where the effects' returns are copied as they go into the mix: delay, reverb, Beads (null: nowhere)
  BeadsProc* beads(){ return beads_.get(); }      // made the first time a ring sends to it
  void wantBeads();
  // one block: the four buses in (stereo, n frames), the result out
  void process(const float* const mix[2], const float* const dly[2], const float* const rev[2], const float* const bds[2], float* outL, float* outR, int n, int64_t frame);
private:
  double sr_;
  // delay
  std::vector<float> dlL_, dlR_, drL_, drR_; int64_t w_ = 0; int64_t mask_;
  // starting where the web app's nodes start (Web Audio's defaults), then eased to the settings as it does
  wa::Param dTime_{ 0 }, fbG_{ 1 }, dOut_{ 0.8 }, rOut_{ 0.9 }, bOut_{ 1 }, wowD_{ 0 }, flutD_{ 0 };
  wa::Biquad flL_, flR_, frL_, frR_;
  // reverb
  static constexpr int WAS = 2048; std::unique_ptr<StereoConvolver> was_; int wasLeft_ = 0; std::vector<float> none_, wl_, wr_;
  std::unique_ptr<StereoConvolver> conv_{ new StereoConvolver() }; std::vector<float> rl_, rr_, bl_, br_;
  std::unique_ptr<BeadsProc> beads_;
  wa::Biquad djLP_, djHP_;
  Compressor comp_; int64_t still_ = 0;          // frames since anything was written into the delay
  double readDelay(const std::vector<float>& b, double d) const;
};

}  // namespace euclid
