// Web Audio pieces, as the spec describes them (https://webaudio.github.io/web-audio-api/).
#include "euclid/wa.h"
#include <algorithm>
#include <cstring>
#include <fstream>

namespace euclid {
namespace wa {
namespace { const double PI = 3.14159265358979323846; }

// ----- Param: the automation timeline -----
// events at the same time keep the order they were added in
void Param::add(Ev e){
  auto it = std::upper_bound(events_.begin(), events_.end(), e.time, [](double t, const Ev& x){ return t < x.time; });
  events_.insert(it, std::move(e));
}
double Param::atTimeline(double t){
  // V0 of a target event is cached the first time its start is passed, so older events can be dropped
  struct Run { double prevT = 0, prevV; Ev* active = nullptr; };
  Run r; r.prevV = value_;
  auto curveAt = [](const Ev& e, double x){
    const auto& c = *e.curve; const size_t n = c.size(); if (!n) return 0.0;
    if (x >= e.time + e.dur || n == 1) return (double)c[n - 1];
    const double pos = (x - e.time) * (n - 1) / e.dur; const size_t k = (size_t)std::floor(pos);
    if (k + 1 >= n) return (double)c[n - 1];
    return c[k] + (c[k + 1] - c[k]) * (pos - k);
  };
  auto cur = [&](double x){
    if (!r.active) return r.prevV;
    const Ev& e = *r.active;
    if (e.type == TGT) return e.value + (e.tc > 0 ? (e.v0 - e.value) * std::exp(-(x - e.time) / e.tc) : 0.0);
    return curveAt(e, x);
  };
  double result = 0; bool done = false;
  for (size_t i = 0; i < events_.size() && !done; i++){
    Ev& e = events_[i];
    if (e.type == LIN || e.type == EXP){
      const double V0 = r.active ? (r.active->type == TGT ? r.active->v0 : (r.active->curve && !r.active->curve->empty() ? r.active->curve->back() : 0.0)) : r.prevV;
      const double T0 = r.prevT, T1 = e.time, V1 = e.value;
      if (t < T1){
        if (T1 <= T0) result = V1;
        else if (e.type == LIN) result = V0 + (V1 - V0) * (t - T0) / (T1 - T0);
        else result = (V0 == 0 || V0 * V1 < 0) ? V0 : V0 * std::pow(V1 / V0, (t - T0) / (T1 - T0));
        done = true; break;
      }
      r.prevV = V1; r.prevT = T1; r.active = nullptr;
    } else {
      if (t < e.time){ result = cur(t); done = true; break; }
      const double V0 = cur(e.time);
      if (e.type == SET){ r.prevV = e.value; r.prevT = e.time; r.active = nullptr; }
      else if (e.type == TGT){ if (e.dur == 0){ e.v0 = V0; e.dur = -1; } r.active = &e; r.prevT = e.time; }   // dur = -1 marks v0 as set
      else { r.active = &e; r.prevT = e.time + e.dur; r.prevV = e.curve && !e.curve->empty() ? e.curve->back() : V0; }
    }
  }
  if (!done) result = cur(t);
  // drop what can no longer matter: everything before the last event that has started and needs nothing before it
  size_t j = 0;
  for (size_t i = 0; i < events_.size() && events_[i].time <= t; i++){
    const Ev& e = events_[i];
    if (e.type == SET || e.type == CURVE || (e.type == TGT && e.dur == -1) || e.type == LIN || e.type == EXP) j = i;
  }
  if (j > 0){
    if (events_[j].type == LIN || events_[j].type == EXP) events_[j].type = SET;   // the ramp is over: its end value holds
    events_.erase(events_.begin(), events_.begin() + j);
  }
  // a target approached for 15 time constants is there (within 3e-7 of the step): it holds from now on,
  // so a filter following it stops recomputing its coefficients
  if (events_.size() == 1 && events_[0].type == TGT && events_[0].dur == -1 && t - events_[0].time > 15 * events_[0].tc){
    const double v = events_[0].value; events_.clear(); value_ = v;
  } else if (events_.size() == 1 && events_[0].type == SET && events_[0].time <= t){ value_ = events_[0].value; events_.clear(); }
  return result;
}

// ----- Biquad -----
void Biquad::coeffs(double f, double q){
  lastF_ = f; lastQ_ = q;
  const double nyq = sr_ / 2; f = std::max(0.0, std::min(f, nyq));
  const double w = f / nyq;   // normalised 0..1
  double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
  if (type == Lowpass){
    if (w >= 1){ b0 = 1; } else if (w <= 0){ b0 = 0; }
    else {
      const double w0 = PI * w, alpha = std::sin(w0) / 2 * std::pow(10.0, -q / 20), k = std::cos(w0);
      b0 = (1 - k) / 2; b1 = 1 - k; b2 = (1 - k) / 2; a0 = 1 + alpha; a1 = -2 * k; a2 = 1 - alpha;
    }
  } else if (type == Highpass){
    if (w >= 1){ b0 = 0; } else if (w <= 0){ b0 = 1; }
    else {
      const double w0 = PI * w, alpha = std::sin(w0) / 2 * std::pow(10.0, -q / 20), k = std::cos(w0);
      b0 = (1 + k) / 2; b1 = -(1 + k); b2 = (1 + k) / 2; a0 = 1 + alpha; a1 = -2 * k; a2 = 1 - alpha;
    }
  } else {
    if (w > 0 && w < 1){
      if (q > 0){
        const double w0 = PI * w, alpha = std::sin(w0) / (2 * q), k = std::cos(w0);
        b0 = alpha; b1 = 0; b2 = -alpha; a0 = 1 + alpha; a1 = -2 * k; a2 = 1 - alpha;
      } else { b0 = 1; }   // Q 0: a pass-through, as the spec says
    } else b0 = 0;
  }
  b0_ = b0 / a0; b1_ = b1 / a0; b2_ = b2 / a0; a1_ = a1 / a0; a2_ = a2 / a0;
}
double Biquad::process(double x, double t, int ch){
  const double f = frequency.at(t), q = Q.at(t);
  if (f != lastF_ || q != lastQ_) coeffs(f, q);
  double* z = z_[ch];
  const double y = b0_ * x + b1_ * z[0] + b2_ * z[1] - a1_ * z[2] - a2_ * z[3];
  z[1] = z[0]; z[0] = x; z[3] = z[2]; z[2] = y;
  return y;
}

// ----- Osc: band-limited with PolyBLEP corrections -----
namespace {
inline double blep(double p, double dt){
  if (p < dt){ p /= dt; return p + p - p * p - 1; }
  if (p > 1 - dt){ p = (p - 1) / dt; return p * p + p + p + 1; }
  return 0;
}
}
// Chromium normalises its band-limited waves to a peak of 1; the Gibbs overshoot of a saw or square (about 18 %)
// makes them that much quieter than a plain -1..1 wave
const double kGibbs = 1 / 1.1789797;
double Osc::next(double t){
  if (t < start_ || t >= stop_) return 0;
  const double f = frequency.at(t) * std::pow(2.0, detune.at(t) / 1200), dt = std::min(0.5, std::fabs(f) / sr_);
  if (!on_){ on_ = true; phase_ = 0; }
  const double p = phase_;
  double y;
  switch (wave){
    case Sine: y = std::sin(2 * PI * p); break;
    case Square: { y = p < 0.5 ? 1 : -1; y += blep(p, dt); double q = p + 0.5; q -= std::floor(q); y -= blep(q, dt); y *= kGibbs; break; }
    case Triangle: y = p < 0.25 ? 4 * p : p < 0.75 ? 2 - 4 * p : 4 * p - 4; break;
    default: { double q = p + 0.5; q -= std::floor(q); y = (2 * q - 1 - blep(q, dt)) * kGibbs; break; }   // Web Audio's sawtooth: 0 at the start, rising
  }
  phase_ += f / sr_; phase_ -= std::floor(phase_);
  return y;
}

// ----- Player -----
void Player::start(double when, double offset, double duration){
  when_ = when; const double br = buf_->sampleRate;
  pos_ = std::max(0.0, offset) * br;
  const double len = (double)buf_->data.size();
  end_ = duration < 0 ? len : std::min(len, pos_ + duration * br);
}
double Player::next(double t){
  if (t < when_ || t >= stop_ || ended_) return 0;
  const double br = buf_->sampleRate, step = rate * br / sr_;
  if (!started_){ started_ = true; pos_ += (t - when_) * sr_ * step; }   // sub-sample start
  if (pos_ >= end_){ ended_ = true; return 0; }
  const auto& d = buf_->data; const size_t i = (size_t)pos_; const double f = pos_ - i;
  const double a = d[i], b = i + 1 < d.size() && i + 1 < (size_t)std::ceil(end_) ? d[i + 1] : 0.0;
  pos_ += step;
  return a + (b - a) * f;
}

// ----- WAV -----
bool parseWav(const uint8_t* b, size_t n, Buffer& out){
  auto u32 = [&](size_t p){ uint32_t v; std::memcpy(&v, b + p, 4); return v; };
  auto u16 = [&](size_t p){ uint16_t v; std::memcpy(&v, b + p, 2); return v; };
  if (n < 12 || std::memcmp(b, "RIFF", 4) || std::memcmp(b + 8, "WAVE", 4)) return false;
  int fmt = 0, ch = 0, bits = 0; uint32_t sr = 0; size_t p = 12;
  while (p + 8 <= n){
    const uint32_t len = u32(p + 4); const size_t body = p + 8;
    if (!std::memcmp(b + p, "fmt ", 4) && body + 16 <= n){ fmt = u16(body); ch = u16(body + 2); sr = u32(body + 4); bits = u16(body + 14); if (fmt == 0xFFFE && body + 26 <= n) fmt = u16(body + 24); }
    else if (!std::memcmp(b + p, "data", 4) && ch > 0){
      const size_t bytes = std::min<size_t>(len, n - body), frame = (size_t)ch * bits / 8, frames = frame ? bytes / frame : 0;
      out.data.resize(frames); out.sampleRate = sr;
      for (size_t i = 0; i < frames; i++){
        const uint8_t* s = b + body + i * frame;
        if (fmt == 3 && bits == 32){ float f; std::memcpy(&f, s, 4); out.data[i] = f; }
        else if (fmt == 1 && bits == 16){ int16_t v; std::memcpy(&v, s, 2); out.data[i] = v / 32768.0f; }
        else if (fmt == 1 && bits == 24){ int32_t v = (s[0] << 8 | s[1] << 16 | s[2] << 24) >> 8; out.data[i] = v / 8388608.0f; }
        else if (fmt == 1 && bits == 32){ int32_t v; std::memcpy(&v, s, 4); out.data[i] = (float)(v / 2147483648.0); }
        else return false;
      }
      return sr > 0;
    }
    p = body + len + (len & 1);
  }
  return false;
}
bool shapeSample(const float* const* ch, int nch, size_t length, double sr, double maxSec, Shaped& res){
  if (nch < 1 || sr <= 0) return false;
  const size_t len = std::min(length, (size_t)std::floor(sr * maxSec));
  std::vector<float> mono(len, 0.f);
  for (int c = 0; c < nch; c++){ const float* d = ch[c]; for (size_t i = 0; i < len; i++) mono[i] = (float)((double)mono[i] + (double)d[i] / nch); }
  double peak = 0; for (size_t i = 0; i < len; i++) peak = std::max(peak, (double)std::fabs(mono[i]));
  if (peak < 0.01) return false;
  const double thr = std::max(0.02, peak * 0.12);
  size_t a = 0; while (a < len && std::fabs(mono[a]) < thr) a++;
  long b = (long)len - 1; while (b > (long)a && std::fabs(mono[(size_t)b]) < thr * 0.5) b--;
  const long a2 = std::max(0L, (long)a - (long)std::floor(sr * 0.004));
  const long b2 = std::min((long)len, b + (long)std::floor(sr * 0.04));
  auto out = std::make_shared<Buffer>(); out->sampleRate = sr; out->data.resize(len);
  for (size_t i = 0; i < len; i++) out->data[i] = (float)(mono[i] / peak * 0.9);
  res.buf = out; res.start = a2 / sr; res.end = std::min(len / sr, std::max((double)b2, a2 + sr * 0.02) / sr);
  return true;
}
bool loadWav(const std::string& path, Buffer& out){
  std::ifstream f(path, std::ios::binary); if (!f) return false;
  std::vector<uint8_t> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  return parseWav(v.data(), v.size(), out);
}

}  // namespace wa
}  // namespace euclid
