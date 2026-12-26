// The few Web Audio pieces the web app builds its live voices and master bus from, done the way the Web Audio
// spec (and Chromium) does them, so the phone sounds like the browser:
//   Param      an AudioParam's timeline (setValueAtTime, linear and exponential ramps, setTargetAtTime, value curves)
//   Biquad     BiquadFilterNode (low-pass and high-pass with Q in dB, band-pass with plain Q), double precision
//   Osc        OscillatorNode (sine, triangle, sawtooth, square), band-limited
//   Player     AudioBufferSourceNode: a buffer at a playback rate, from a start offset for a duration
// Times are seconds on the engine clock; everything renders at a frame position (frame / sampleRate).
#pragma once
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace euclid {
namespace wa {

class Param {
public:
  explicit Param(double v = 0) : value_(v) { events_.reserve(8); }
  void setValue(double v){ value_ = v; events_.clear(); }   // .value = v (with nothing scheduled)
  void setValueAtTime(double v, double t){ add({ SET, t, v, 0, 0, nullptr }); }
  void linearRampToValueAtTime(double v, double t){ add({ LIN, t, v, 0, 0, nullptr }); }
  void exponentialRampToValueAtTime(double v, double t){ add({ EXP, t, v, 0, 0, nullptr }); }
  void setTargetAtTime(double v, double t, double tc){ add({ TGT, t, v, tc, 0, nullptr }); }
  void setValueCurveAtTime(std::shared_ptr<std::vector<float>> curve, double t, double dur){ add({ CURVE, t, 0, 0, dur, std::move(curve) }); }
  double at(double t){ return events_.empty() ? value_ : atTimeline(t); }   // the value at time t (call with non-decreasing t)
  bool automated() const { return !events_.empty(); }
private:
  enum Type { SET, LIN, EXP, TGT, CURVE };
  struct Ev { Type type; double time, value, tc, dur; std::shared_ptr<std::vector<float>> curve; double v0 = 0; };   // v0: a target's start value, once known
  void add(Ev e);
  double atTimeline(double t);
  double value_;
  std::vector<Ev> events_;
};

class Biquad {
public:
  enum Type { Lowpass, Highpass, Bandpass };
  Biquad(Type t, double sampleRate) : type(t), sr_(sampleRate) {}
  Type type;
  Param frequency{ 350 }, Q{ 1 };
  double process(double x, double t, int ch = 0);   // one sample of channel ch at time t
  void reset(){ for (auto& s : z_) s[0] = s[1] = s[2] = s[3] = 0; lastF_ = lastQ_ = -1; }
  bool quiet() const { for (const auto& s : z_) for (double x : s) if (x != 0) return false; return true; }   // nothing left ringing in it
  void pass(double t){ frequency.at(t); Q.at(t); }   // time goes by and nothing comes in
private:
  double sr_; double lastF_ = -1, lastQ_ = -1, b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;
  double z_[2][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };   // x1, x2, y1, y2 per channel
  void coeffs(double f, double q);
};

class Osc {
public:
  enum Wave { Sine, Triangle, Sawtooth, Square };
  Osc(Wave w, double sampleRate) : wave(w), sr_(sampleRate) {}
  Wave wave;
  Param frequency{ 440 }, detune{ 0 };
  void reset(){ start_ = stop_ = 1e300; phase_ = 0; on_ = false; frequency.setValue(440); detune.setValue(0); }
  void start(double t){ start_ = t; }
  void stop(double t){ stop_ = t; }
  double next(double t);                        // one sample at time t (0 before start, after stop)
  bool done(double t) const { return t >= stop_; }
private:
  double sr_, start_ = 1e300, stop_ = 1e300, phase_ = 0; bool on_ = false;
};

// a mono buffer (one channel of float samples at its own rate)
struct Buffer { std::vector<float> data; double sampleRate = 48000; double duration() const { return data.size() / sampleRate; } };
// a WAV file's first channel (16, 24 or 32-bit integer PCM, or 32-bit float); false if it isn't one
bool loadWav(const std::string& path, Buffer& out);
bool parseWav(const uint8_t* bytes, size_t n, Buffer& out);
// your own sound, as the web app takes a recording or a file (shape() in src/js/50-samples.js): mixed to mono, at most
// maxSec, normalised to 0.9, and a trim that skips the silence at either end; nothing if it's too quiet to use
struct Shaped { std::shared_ptr<Buffer> buf; double start = 0, end = 0; };
bool shapeSample(const float* const* ch, int channels, size_t length, double sampleRate, double maxSec, Shaped& out);

class Player {
public:
  Player(std::shared_ptr<const Buffer> b, double sampleRate) : buf_(std::move(b)), sr_(sampleRate) {}
  void reset(std::shared_ptr<const Buffer> b){ buf_ = std::move(b); rate = 1; when_ = 1e300; pos_ = 0; end_ = 0; stop_ = 1e300; started_ = ended_ = false; }
  double rate = 1;
  void start(double when, double offset = 0, double duration = -1);   // duration in buffer seconds; -1 = to the end
  void stop(double t){ if (t < stop_) stop_ = t; }
  double next(double t);
  bool done(double t) const { return t >= stop_ || ended_; }
private:
  std::shared_ptr<const Buffer> buf_; double sr_; double when_ = 1e300, pos_ = 0, end_ = 0, stop_ = 1e300; bool started_ = false, ended_ = false;
};

}  // namespace wa
}  // namespace euclid
