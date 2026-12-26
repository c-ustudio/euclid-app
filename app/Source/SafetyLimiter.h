// The last thing before the speaker: nothing may go over full scale, or the phone chops the tops off and it crackles.
// It looks 72 samples ahead (1.5 ms at 48 kHz) and turns both sides down just enough, then lets go over about 80 ms.
// Below the ceiling it changes nothing: the same samples, 72 later. No allocation, no locks: safe on the audio thread.
#pragma once
#include <algorithm>
#include <cmath>

struct SafetyLimiter {
  static constexpr int AHEAD = 72;
  float ceiling = 0.97f;                                  // about -0.3 dB
  explicit SafetyLimiter(double sampleRate = 48000){ prepare(sampleRate); }
  void prepare(double sampleRate){
    release_ = (float)(1 - std::exp(-1 / (sampleRate * 0.08)));
    for (int i = 0; i < AHEAD; i++){ l_[i] = r_[i] = 0; need_[i] = gain_[i] = 1; }
    sum_ = AHEAD; env_ = 1; at_ = 0; least = 1;
  }
  void process(float* L, float* R, int n){
    for (int i = 0; i < n; i++){
      const float a = std::max(std::fabs(L[i]), std::fabs(R[i]));
      need_[at_] = a > ceiling ? ceiling / a : 1.f;       // what this sample would need, and the least of what's coming
      float m = 1; for (float x : need_) m = std::min(m, x);
      env_ = m < env_ ? m : env_ + (m - env_) * release_; if (env_ > 0.99999f) env_ = 1;
      sum_ += (double)env_ - gain_[at_]; gain_[at_] = env_;   // averaged over the look-ahead, so the gain never jumps
      const float g = (float)(sum_ / AHEAD), l = l_[at_], r = r_[at_];
      l_[at_] = L[i]; r_[at_] = R[i]; L[i] = l * g; R[i] = r * g; least = std::min(least, g);
      at_ = at_ + 1 == AHEAD ? 0 : at_ + 1;
    }
  }
  float least = 1;                                        // the most it has turned down since it was last read (for a test)
private:
  float l_[AHEAD], r_[AHEAD], need_[AHEAD], gain_[AHEAD], env_ = 1, release_ = 0; double sum_ = AHEAD; int at_ = 0;
};
