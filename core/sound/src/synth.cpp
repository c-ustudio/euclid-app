// class Synth from the web app's audio thread (src/js/23-braids.js), line by line.
#include "euclid/synth.h"
#include <algorithm>
#include <cmath>

namespace euclid {
namespace {
inline double c01(double u){ return u < 0 ? 0 : u > 1 ? 1 : u; }
inline double c11(double u){ return u < -1 ? -1 : u > 1 ? 1 : u; }
const char* SKEY[] = { "s.m", "s.ha", "s.ti", "s.mo", "s.co", "s.dc", "s.pc", "s.fa", "s.ta", "s.ma", "s.ax", "s.acc" };
}

SynthProc::SynthProc(Kind kind, double sampleRate) : kind_(kind), sr_(sampleRate){
  rate_ = kind == Plaits ? 48000 : 96000; B_ = kind == Plaits ? 12 : 24;
  step_ = rate_ / sr_;
  gain_ = kind == Plaits ? 1.4 : 0.8;   // even out the two modules' levels
  N_ = kind == Plaits ? 24 : 47;        // models
  const int n = kind == Plaits ? mi::Plaits::kVoices : mi::Braids::kVoices;
  if (kind == Plaits){ P_.reset(new mi::Plaits()); plaits_ = P_.get(); } else { Bz_.reset(new mi::Braids()); braids_ = Bz_.get(); }
  v_.resize(n); q_.reserve(256);
  for (int i = 0; i < n; i++){ v_[i].i = i; if (plaits_) plaits_->init(i); else braids_->init(i); }
}

void SynthProc::note(const SynthNote& n){
  auto it = std::upper_bound(q_.begin(), q_.end(), n.at, [](double at, const SynthNote& x){ return at < x.at; });
  q_.insert(it, n);
}
void SynthProc::params(const SynthKnobs& k){
  for (auto& v : v_) if (v.st && v.hasD){ v.d.k.assign(k); v.d.k.assign(v.d.pin); setParams(v); }
}
void SynthProc::off(double grp){
  for (auto& v : v_) if (v.st && v.st != 3 && v.hasD && v.d.grp == grp){ v.gateOpen = false; gate(v, 0); v.st = 3; }
}
void SynthProc::stop(){
  q_.clear();
  for (auto& v : v_) if (v.st){ gate(v, 0); v.st = 3; v.rel = std::exp(-1 / (0.01 * sr_)); }
}
void SynthProc::leave(){
  const double D = 0.35, L = 0.12, R = 0.3;           // seconds: a decay (to -40 dB), what's left of a held note, its release
  const double dec = std::exp(-1 / (D * sr_ / 4.6)), rel = std::exp(-1 / (R * sr_ / 4.6));
  for (auto& v : v_) if (v.st){
    if (v.d.hold && v.st != 3){ v.end = std::min(v.end, (double)frame_ + L * sr_); v.rel = std::min(v.rel, rel); }
    else if (v.st == 3) v.rel = std::min(v.rel, rel);
    else v.dec = std::min(v.dec, dec);
  }
  for (auto& n : q_){ n.d = std::min(n.d, D); n.len = std::min(n.len, L); n.r = std::min(n.r, R); }
}
void SynthProc::fresh(uint32_t dice){
  q_.clear(); lastGrp_ = -1;
  for (auto& v : v_) if (v.st || v.i == 0){ const int i = v.i; v = Voice(); v.i = i; }
  if (plaits_){ plaits_->dice(dice); plaits_->init(0); } else { braids_->dice(dice); braids_->init(0); }
}
void SynthProc::userData(int slot, const uint8_t* data){
  if (!plaits_ || slot < 0 || slot >= 24) return;
  if (data) std::copy(data, data + 4096, plaits_->udbuf(slot));
  plaits_->udset(slot, data != nullptr);
}

// the panel (with the step's locks), plus every route into each knob: the module's CV inputs
void SynthProc::setParams(Voice& v){
  const SynthKnobs& d = v.d.k; const bool live = M.any();
  auto mod = [&](const char* id){ return live && M.has(id) ? M.sum(id, &v.n, now_) : 0.0; };
  const int m = std::max(0, std::min(N_ - 1, (int)jsRound(d.get(SF_M, 0) + mod("s.m") * N_)));
  const double note = v.d.note + mod("s.pt") * 24;   // full amount: two octaves
  if (plaits_){
    plaits_->set(v.i, m, (float)note, (float)c01(d.get(SF_HA, 0) + mod("s.ha")), (float)c01(d.get(SF_TI, 0) + mod("s.ti")), (float)c01(d.get(SF_MO, 0) + mod("s.co")),
                 (float)c01(d.get(SF_DECAY, 0) + mod("s.dc")), (float)c01(d.get(SF_COLOUR, 0) + mod("s.pc")));
    plaits_->mods(v.i, (float)c11(d.get(SF_FA, 0) + mod("s.fa") * 2), (float)c11(d.get(SF_TA, 0) + mod("s.ta") * 2), (float)c11(d.get(SF_MA, 0) + mod("s.ma") * 2));
    plaits_->accent(v.i, (float)c01(d.get(SF_ACC, 0.8) + mod("s.acc")));
    v.ax = c01(d.get(SF_AX, 0) + mod("s.ax")); v.axSet = true;
  } else {
    auto i16 = [](double u){ return (int)jsRound(c01(u) * 32767); };
    if (m != v.m){ v.m = m; braids_->shape(v.i, m); }
    braids_->params(v.i, i16(d.get(SF_TI, 0) + mod("s.ti")), i16(d.get(SF_CO, 0) + mod("s.co")));
    braids_->pitch(v.i, (int)jsRound(note * 128));
    if (d.hasBs){   // BITS, RATE, the AD envelope and its routings, DRFT, SIGN: integers, as on the module's menu
      std::array<int, 11> bs = d.bs;
      auto q = [&](int i, const char* id, int hi){ if (live && M.has(id)) bs[i] = std::max(0, std::min(hi, (int)jsRound(bs[i] + M.sum(id, &v.n, now_) * hi))); };
      q(0, "s.bt", 6); q(1, "s.rt", 6); q(2, "s.aa", 15); q(3, "s.ad", 15); q(4, "s.af", 15); q(5, "s.at", 15); q(6, "s.ac", 15); q(8, "s.dr", 4); q(9, "s.sg", 4);
      if (!v.bskSet || bs != v.bsk){ v.bsk = bs; v.bskSet = true; braids_->settings(v.i, bs[0], bs[1], bs[2], bs[3], bs[4], bs[5], bs[6], bs[7], bs[8], bs[9], bs[10]); }
    }
    if (d.on(SF_SD) && (!v.sdSet || v.sd != (int)d.v[SF_SD])){ v.sd = (int)d.v[SF_SD]; v.sdSet = true; braids_->seed(v.i, (uint32_t)v.sd); }
  }
  (void)SKEY;
}
void SynthProc::gate(Voice& v, float on){ if (plaits_) plaits_->gate(v.i, on); }

void SynthProc::start(const SynthNote& d){
  const double sr = sr_;
  if (d.mono && d.grp != lastGrp_) for (auto& v : v_) if (v.st && v.st != 3){ gate(v, 0); v.st = 3; v.rel = std::exp(-1 / (0.004 * sr)); }
  lastGrp_ = d.grp;
  Voice* vp = nullptr;
  for (auto& w : v_) if (!w.st){ vp = &w; break; }
  if (!vp){ vp = &v_[0]; for (auto& w : v_) if (w.age < vp->age) vp = &w; }
  Voice& v = *vp;
  v.d = d; v.hasD = true; v.bskSet = false;
  v.n = ModRuntime::note(d.at, M.beat(d.at), d.len, d.nc);
  if (plaits_){ setParams(v); gate(v, 0); render(v); gate(v, 1); }   // a fresh rising edge
  else { v.m = -1; setParams(v); braids_->strike(v.i); }
  v.age = frame_; v.amp = d.amp; v.st = 1;
  v.att = 1 / std::max(1.0, d.a * sr);
  v.dec = d.hold ? 1 : std::exp(-1 / (std::max(0.01, d.d) * sr / 4.6));   // to -40 dB in d seconds
  v.end = frame_ + std::max(0.01, d.len) * sr;                          // gate length (Plaits), hold length (held shapes)
  v.rel = std::exp(-1 / (std::max(0.01, d.r) * sr / 4.6));
  v.gateOpen = true;
}

void SynthProc::render(Voice& v){
  const int B = B_;
  if (M.anyS() && v.hasD && v.st && v.pt != now_){ v.pt = now_; setParams(v); }   // routes move the module, once per audio block
  if (plaits_){
    const float* f = plaits_->render(v.i);
    const double mix = v.hasD ? v.d.k.get(SF_AX, 0) : 0;   // d.ax (undefined counts as 0)
    const double mx = v.axSet ? v.ax : mix;
    for (int k = 0; k < B; k++) v.f[k] = mx ? (float)(f[k] * (1 - mx) + f[B + k] * mx) : f[k];
  } else {
    const int16_t* b = braids_->render(v.i);
    for (int k = 0; k < B; k++) v.f[k] = (float)(b[k] / 32768.0);
  }
  v.buf = v.f; v.k = 0;
}

void SynthProc::process(float* out, int n, int64_t frame){
  frame_ = frame; now_ = frame / sr_;
  M.glide();
  int i0 = 0;
  while (true){
    const int due = !q_.empty() ? (int)std::max(0.0, jsRound((q_.front().at - now_) * sr_)) : n;
    const int upto = std::min(n, due);
    renderSpan(out, i0, upto);
    i0 = upto;
    if (upto >= n) break;
    SynthNote d = q_.front(); q_.erase(q_.begin());
    start(d);
  }
}

void SynthProc::renderSpan(float* out, int a, int b){
  if (a >= b) return;
  const double step = step_; const bool avg = step >= 1.5;
  for (auto& v : v_){
    if (!v.st) continue;
    for (int i = a; i < b; i++){
      double s;
      if (avg){   // Braids at 96 kHz: average down
        const double want = v.carry + step; const int k = (int)std::floor(want); v.carry = want - k;
        s = 0; for (int j = 0; j < k; j++) s += next(v); s = k ? s / k : 0;
      } else {    // Plaits at 48 kHz: interpolate
        v.carry += step;
        while (v.carry >= 1){ v.a0 = v.a1; v.a1 = next(v); v.carry -= 1; }
        s = v.a0 + (v.a1 - v.a0) * v.carry;
      }
      const int64_t now = frame_ + i;
      if (v.gateOpen && now >= v.end){ v.gateOpen = false; gate(v, 0); if (v.d.hold) v.st = 3; }
      if (v.st == 1){ v.lvl += v.att; if (v.lvl >= 1){ v.lvl = 1; v.st = 2; } }
      else if (v.st == 2){ if (!v.d.hold) v.lvl *= v.dec; }
      else v.lvl *= v.rel;
      out[i] = (float)(out[i] + s * v.lvl * v.amp * gain_);
      if (v.st >= 2 && v.lvl < 0.0005){ v.st = 0; v.lvl = 0; gate(v, 0); break; }
    }
  }
}

}  // namespace euclid
