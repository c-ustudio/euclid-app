// What each ring sounds like, for a screen to draw: every ring's own sound (after its inserts, level and pan, the dry
// part that goes to the mix) kept as the last few thousand samples, and the pitch of the notes it started, so a
// scope can hold a wave still. The sound engine writes it on the audio thread; a screen reads it whenever it draws,
// without locks (a read can catch a block half written: it's a picture, not audio).
#pragma once
#include "euclid/core.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace euclid {

class ScopeTap {
public:
  static constexpr int N = 4096;        // per ring: about 85 ms at 48 kHz
  // the audio thread: one block of a ring's sound (mixed to mono), and the clock after it
  void write(int ring, const float* L, const float* R, int n){
    if (ring < 0 || ring >= MAX_RINGS) return;
    auto& b = buf_[(size_t)ring]; uint32_t w = w_[(size_t)ring].load(std::memory_order_relaxed);
    for (int i = 0; i < n; i++){ b[w % N] = 0.5f * (L[i] + R[i]); w++; }
    w_[(size_t)ring].store(w, std::memory_order_release);
  }
  void clock(double now){ now_.store(now, std::memory_order_release); }
  // a note starting at `at` (seconds of the sound's clock) at frequency hz (0: no pitch to hold to)
  void note(int ring, double at, float hz){
    if (ring < 0 || ring >= MAX_RINGS) return;
    const uint32_t k = nn_[(size_t)ring].load(std::memory_order_relaxed);
    auto& q = q_[(size_t)ring][k % Q]; q.at.store(at, std::memory_order_relaxed); q.hz.store(hz, std::memory_order_relaxed);
    nn_[(size_t)ring].store(k + 1, std::memory_order_release);
  }
  // a screen: the latest n samples of a ring (n <= N), oldest first; how many there were (0: nothing yet)
  int read(int ring, float* out, int n) const {
    if (ring < 0 || ring >= MAX_RINGS || n <= 0) return 0;
    n = n > N ? N : n;
    const uint32_t w = w_[(size_t)ring].load(std::memory_order_acquire);
    if (w == 0) return 0;
    const auto& b = buf_[(size_t)ring];
    for (int i = 0; i < n; i++) out[i] = b[(w - (uint32_t)n + (uint32_t)i) % N];
    return n;
  }
  // the pitch of the latest note that has started by now (0: none, or unpitched)
  float pitch(int ring) const {
    if (ring < 0 || ring >= MAX_RINGS) return 0;
    const double now = now_.load(std::memory_order_acquire); const uint32_t k = nn_[(size_t)ring].load(std::memory_order_acquire);
    double best = -1; float hz = 0;
    for (uint32_t j = 0; j < Q && j < k; j++){
      const auto& q = q_[(size_t)ring][(k - 1 - j) % Q]; const double at = q.at.load(std::memory_order_relaxed);
      if (at <= now && at > best){ best = at; hz = q.hz.load(std::memory_order_relaxed); }
    }
    return hz;
  }
  double now() const { return now_.load(std::memory_order_acquire); }
  static float hzOf(int note){ return 440.f * std::pow(2.f, (note - 69) / 12.f); }
private:
  static constexpr uint32_t Q = 8;
  struct Note { std::atomic<double> at{ -1 }; std::atomic<float> hz{ 0 }; };
  std::array<std::array<float, N>, MAX_RINGS> buf_{};
  std::array<std::atomic<uint32_t>, MAX_RINGS> w_{};
  std::array<std::array<Note, Q>, MAX_RINGS> q_{};
  std::array<std::atomic<uint32_t>, MAX_RINGS> nn_{};
  std::atomic<double> now_{ 0 };
};

}  // namespace euclid
