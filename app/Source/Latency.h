// How much later a MIDI device sounds than the phone, heard through the mic (the web app's latFind,
// src/js/41-latency.js). The phone plays a click at Tp and sends a note for Ts = Tp + 0.45 s; the mic hears both.
// The device's delay is (heard - Ts) - (heard - Tp): the mic's own delay and the clock mapping cancel out.
#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace lat {
struct Result { int ms = 0, jitter = 0, n = 0; bool failPhone = false, failDevice = false; };
// where the sound starts in [a, b] (seconds); env: 1 ms peak levels from time t0
inline std::optional<double> onset(const std::vector<float>& env, double t0, double fr, double a, double b, double floor){
  const long i0 = std::max(0L, (long)std::floor((a - t0) * fr)), i1 = std::min((long)env.size(), (long)std::ceil((b - t0) * fr));
  if (i1 - i0 < 5) return std::nullopt;
  double peak = 0; for (long i = i0; i < i1; i++) peak = std::max(peak, (double)env[(size_t)i]);
  std::vector<float> pre(env.begin() + std::max(0L, i0 - 30), env.begin() + i0); std::sort(pre.begin(), pre.end());
  const double local = pre.empty() ? floor : pre[pre.size() >> 1];
  if (peak < std::max({ floor * 5, local * 3, 0.004 })) return std::nullopt;   // nothing heard over the noise
  const double thr = std::max({ peak * 0.3, local * 2.5, floor * 4 });
  for (long i = i0; i < i1; i++) if (env[(size_t)i] >= thr) return t0 + i / fr;
  return std::nullopt;
}
// data: mic samples from time t0 at rate sr; marks: (Tp, Ts) pairs
inline Result find(const std::vector<float>& data, double sr, double t0, const std::vector<std::pair<double, double>>& marks){
  Result R; if (marks.empty()) { R.failPhone = true; return R; }
  const int F = std::max(1, (int)std::lround(sr / 1000)); const double fr = sr / F;
  std::vector<float> env(data.size() / (size_t)F);
  for (size_t i = 0; i < env.size(); i++){ float m = 0; for (size_t k = i * F, e = k + F; k < e; k++) m = std::max(m, std::fabs(data[k])); env[i] = m; }
  const size_t nq = std::min(env.size(), (size_t)std::max(10L, (long)std::floor((marks[0].first - 0.05 - t0) * fr)));
  std::vector<float> quiet(env.begin(), env.begin() + (long)nq); std::sort(quiet.begin(), quiet.end());
  const double floor = !quiet.empty() && quiet[quiet.size() >> 1] > 0 ? quiet[quiet.size() >> 1] : 0.0005;
  std::vector<double> d; int heardPhone = 0, heardDev = 0;
  for (auto& [tp, ts] : marks){
    const auto p = onset(env, t0, fr, tp - 0.05, tp + 0.25, floor), s = onset(env, t0, fr, ts - 0.05, ts + 0.42, floor);
    if (p) heardPhone++; if (s) heardDev++;
    if (p && s) d.push_back(((*s - ts) - (*p - tp)) * 1000);
  }
  if ((double)d.size() < std::ceil(marks.size() / 2.0)){ (heardPhone < marks.size() / 2.0 ? R.failPhone : R.failDevice) = true; return R; }
  std::sort(d.begin(), d.end());
  const double ms = d[d.size() >> 1]; std::vector<double> keep; for (double x : d) if (std::fabs(x - ms) < 40) keep.push_back(x);   // drop the odd mis-hear
  double mean = 0; for (double x : keep) mean += x / keep.size();
  double var = 0; for (double x : keep) var += (x - mean) * (x - mean) / keep.size();
  R.ms = (int)std::lround(ms); R.jitter = (int)std::lround(std::sqrt(var)); R.n = (int)keep.size();
  return R;
}
}  // namespace lat
