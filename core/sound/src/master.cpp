// The master bus (src/js/20-audio.js) and Chromium's DynamicsCompressor.
#include "euclid/master.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace euclid {
namespace { const double PI = 3.14159265358979323846; }

// ======================= StereoConvolver =======================
void StereoConvolver::init(Stage& s, int B, const std::vector<float>& irL, const std::vector<float>& irR, size_t from, size_t to){
  s.B = B; s.N = 2 * B; s.H2 = B + 1; s.fft.reset(new FFT(s.N)); s.from = from; s.step = -1; s.passes = 0; while ((1 << s.passes) < s.N) s.passes++;
  s.nParts = to > from ? (int)((to - from + B - 1) / B) : 0;
  s.HL.assign((size_t)s.nParts * s.H2, cf()); s.HR.assign((size_t)s.nParts * s.H2, cf()); s.XL = s.HL; s.XR = s.HR;
  std::vector<std::complex<double>> h(s.N);
  for (int k = 0; k < s.nParts; k++){
    for (int c = 0; c < 2; c++){
      const std::vector<float>& ir = c ? irR : irL;
      for (int i = 0; i < s.N; i++){ const size_t j = from + (size_t)k * B + i; h[i] = i < B && j < to && j < ir.size() ? ir[j] : 0.f; }
      s.fft->run(h.data(), false);
      cf* H = (c ? s.HR : s.HL).data() + (size_t)k * s.H2; for (int i = 0; i < s.H2; i++) H[i] = cf((float)h[i].real(), (float)h[i].imag());
    }
  }
  s.inL.assign(s.N, 0); s.inR.assign(s.N, 0); s.outL.assign(B, 0.f); s.outR.assign(B, 0.f); s.pos = 0; s.fill = 0;
  s.z.assign(s.N, 0); s.aL.assign(s.H2, cf()); s.aR.assign(s.H2, cf());
}
void StereoConvolver::setImpulse(const std::vector<float>& irL, const std::vector<float>& irR){
  const size_t len = std::max(irL.size(), irR.size());
  st_.clear();
  const struct { int B; size_t from, to; } plan[3] = { { 128, 0, 2048 }, { 2048, 2048, 32768 }, { 16384, 32768, (size_t)-1 } };
  for (const auto& p : plan){
    if (p.from >= len) break;
    std::unique_ptr<Stage> s(new Stage()); init(*s, p.B, irL, irR, p.from, std::min(len, p.to)); st_.push_back(std::move(s));
  }
  ringL_.assign(65536, 0.f); ringR_.assign(65536, 0.f); mask_ = 65535; t_ = 0; on_ = len > 0;
  int B = 128; for (const auto& s : st_) B = std::max(B, s->B); rings_ = (int64_t)len + 4 * (int64_t)B; quiet_ = 0;
}
void StereoConvolver::take(Stage& s){
  for (int i = 0; i < s.N; i++) s.z[i] = std::complex<double>(s.inL[i], s.inR[i]);
  std::copy(s.inL.begin() + s.B, s.inL.end(), s.inL.begin()); std::copy(s.inR.begin() + s.B, s.inR.end(), s.inR.begin());
}
void StereoConvolver::split(Stage& s){
  const int N = s.N, H2 = s.H2;
  cf* XL = s.XL.data() + (size_t)s.pos * H2; cf* XR = s.XR.data() + (size_t)s.pos * H2;
  for (int k = 0; k < H2; k++){   // the two real signals' spectra out of the one complex one
    const std::complex<double> a = s.z[(size_t)k], b = s.z[(size_t)(k ? N - k : 0)];   // (written out: std::complex's own multiply looks for infinities each time)
    XL[k] = cf((float)((a.real() + b.real()) * 0.5), (float)((a.imag() - b.imag()) * 0.5)); XR[k] = cf((float)((a.imag() + b.imag()) * 0.5), (float)((a.real() - b.real()) * -0.5));
  }
  std::fill(s.aL.begin(), s.aL.end(), cf()); std::fill(s.aR.begin(), s.aR.end(), cf());
}
void StereoConvolver::multiply(Stage& s, int p){
  const int H2 = s.H2, q = ((s.pos - p) % s.nParts + s.nParts) % s.nParts;
  const cf* xl = s.XL.data() + (size_t)q * H2; const cf* xr = s.XR.data() + (size_t)q * H2;
  const cf* hl = s.HL.data() + (size_t)p * H2; const cf* hr = s.HR.data() + (size_t)p * H2;
  float* al = reinterpret_cast<float*>(s.aL.data()); float* ar = reinterpret_cast<float*>(s.aR.data());
  const float* XLf = reinterpret_cast<const float*>(xl); const float* XRf = reinterpret_cast<const float*>(xr);
  const float* HLf = reinterpret_cast<const float*>(hl); const float* HRf = reinterpret_cast<const float*>(hr);
  for (int k = 0; k < 2 * H2; k += 2){   // complex multiply-add, written out so it vectorises
    al[k] += XLf[k] * HLf[k] - XLf[k + 1] * HLf[k + 1]; al[k + 1] += XLf[k] * HLf[k + 1] + XLf[k + 1] * HLf[k];
    ar[k] += XRf[k] * HRf[k] - XRf[k + 1] * HRf[k + 1]; ar[k + 1] += XRf[k] * HRf[k + 1] + XRf[k + 1] * HRf[k];
  }
}
void StereoConvolver::join(Stage& s){   // back as one complex spectrum: left real, right imaginary
  const int N = s.N, H2 = s.H2;
  for (int k = 0; k < H2; k++) s.z[(size_t)k] = { (double)s.aL[(size_t)k].real() - s.aR[(size_t)k].imag(), (double)s.aL[(size_t)k].imag() + s.aR[(size_t)k].real() };
  for (int k = H2; k < N; k++) s.z[(size_t)k] = { (double)s.aL[(size_t)(N - k)].real() + s.aR[(size_t)(N - k)].imag(), -(double)s.aL[(size_t)(N - k)].imag() + s.aR[(size_t)(N - k)].real() };
}
void StereoConvolver::finish(Stage& s){
  const int N = s.N;
  for (int i = 0; i < s.B; i++){ s.outL[i] = (float)(s.z[s.B + i].real() / N); s.outR[i] = (float)(s.z[s.B + i].imag() / N); }
  s.pos = (s.pos + 1) % s.nParts; s.step = -1;
  for (int k = 0; k < s.B; k++){ const int64_t j = (s.at + k) & mask_; ringL_[j] += s.outL[k]; ringR_[j] += s.outR[k]; }
}
void StereoConvolver::block(Stage& s){
  take(s); s.fft->run(s.z.data(), false); split(s); for (int p = 0; p < s.nParts; p++) multiply(s, p);
  join(s); s.fft->run(s.z.data(), true); finish(s);
}
void StereoConvolver::piece(Stage& s){   // the next piece of the same sums, in the same order
  int k = s.step++; const int P = 2 * s.passes; auto* z = s.z.data();
  if (k == 0){ s.fft->order(z); return; }
  if ((k -= 1) < P){ s.fft->pass(z, 2 << (k / 2), k & 1, false); return; }
  if ((k -= P) == 0){ split(s); return; }
  if ((k -= 1) < s.nParts){ multiply(s, k); return; }
  if ((k -= s.nParts) == 0){ join(s); return; }
  if ((k -= 1) == 0){ s.fft->order(z); return; }
  if ((k -= 1) < P){ s.fft->pass(z, 2 << (k / 2), k & 1, true); return; }
  finish(s);
}
void StereoConvolver::process(const float* inL, const float* inR, float* outL, float* outR, int n){
  if (!on_){ std::fill(outL, outL + n, 0.f); std::fill(outR, outR + n, 0.f); return; }
  bool silent = true; for (int i = 0; i < n && silent; i++) silent = inL[i] == 0.f && inR[i] == 0.f;
  quiet_ = silent ? quiet_ + n : 0;
  if (rests && quiet_ > rings_ + n){   // every sum in here is of zeros by now: only its clock goes on
    for (auto& sp : st_){ sp->fill = (int)((sp->fill + n) % sp->B); sp->step = -1; }
    std::fill(outL, outL + n, 0.f); std::fill(outR, outR + n, 0.f); t_ += n; return;
  }
  for (int i = 0; i < n; i++){
    for (auto& sp : st_){
      Stage& s = *sp;
      s.inL[s.B + s.fill] = inL[i]; s.inR[s.B + s.fill] = inR[i];
      if (++s.fill == s.B){
        s.fill = 0; if (!s.nParts) continue;
        while (s.step >= 0) piece(s);           // (the one before: always done by now)
        // this block ends at T = t_ + i + 1; its result belongs to [T - B + from, T + from)
        s.at = t_ + i + 1 - s.B + (int64_t)s.from;
        if (s.from >= 2 * (size_t)s.B && !atOnce){ take(s); s.step = 0; } else block(s);
      }
    }
  }
  // the pieces: 65 and one for each partition (the longest reverb has 13 at 48 kHz), in the 128 blocks there are before the result is due.
  // It's in place before a shorter partition adds to the same frames, so even the rounding is as it was
  for (auto& sp : st_) for (int k = 0; k < n && sp->step >= 0; k += 128) piece(*sp);
  for (int i = 0; i < n; i++){ const int64_t j = (t_ + i) & mask_; outL[i] = ringL_[j]; outR[i] = ringR_[j]; ringL_[j] = ringR_[j] = 0.f; }
  t_ += n;
}

// ======================= Compressor (Chromium's DynamicsCompressorKernel) =======================
namespace {
inline double dbToLin(double db){ return std::pow(10.0, 0.05 * db); }
inline double linToDb(double x){ return x > 0 ? 20 * std::log10(x) : -1000; }
}
Compressor::Compressor(double sr) : sr_(sr){
  for (auto& d : dl_) d.assign(1024, 0.f);
  preFrames_ = std::min(1023, (int)(0.006 * sr));   // 6 ms look-ahead
  rd_ = 0; wr_ = preFrames_;
}
double Compressor::kneeCurve(double x, double k) const { if (x < linThr_) return x; return linThr_ + (1 - std::exp(-k * (x - linThr_))) / k; }
double Compressor::saturate(double x, double k) const {
  if (x < kneeThr_) return kneeCurve(x, k);
  const double xDb = linToDb(x), yDb = ykneeThrDb_ + slope_ * (xDb - kneeThrDb_);
  return dbToLin(yDb);
}
double Compressor::slopeAt(double x, double k) const {
  if (x < linThr_) return 1;
  const double x2 = x * 1.001, xDb = linToDb(x), x2Db = linToDb(x2), yDb = linToDb(kneeCurve(x, k)), y2Db = linToDb(kneeCurve(x2, k));
  return (y2Db - yDb) / (x2Db - xDb);
}
double Compressor::kAtSlope(double desired) const {
  const double x = dbToLin(lastThr_ + lastKnee_);
  double minK = 0.1, maxK = 10000, k = 5;
  for (int i = 0; i < 15; i++){ const double s = slopeAt(x, k); if (s < desired) maxK = k; else minK = k; k = std::sqrt(minK * maxK); }
  return k;
}
void Compressor::curve(double thr, double kn, double ratio){
  if (thr == lastThr_ && kn == lastKnee_ && ratio == lastRatio_) return;
  lastThr_ = thr; lastKnee_ = kn; lastRatio_ = ratio;
  linThr_ = dbToLin(thr); slope_ = 1 / ratio;
  k_ = kAtSlope(1 / ratio);
  kneeThrDb_ = thr + kn; kneeThr_ = dbToLin(kneeThrDb_);
  ykneeThrDb_ = linToDb(kneeCurve(kneeThr_, k_));
}
void Compressor::process(float* L, float* R, int n){
  curve(threshold, knee, ratio);
  const double k = k_;
  const double fullRangeGain = saturate(1, k), makeup = std::pow(1 / fullRangeGain, 0.6), masterGain = makeup;   // post gain 0 dB
  const double attackFrames = std::max(0.001, attack) * sr_, releaseFrames = sr_ * release, satReleaseFrames = 0.0025 * sr_, slowest = dbToLin(2.0 / satReleaseFrames) - 1;
  const double y1 = releaseFrames * 0.09, y2 = releaseFrames * 0.16, y3 = releaseFrames * 0.42, y4 = releaseFrames * 0.98;
  const double kA = 0.9999999999999998 * y1 + 1.8432219684323923e-16 * y2 - 1.9373394351676423e-16 * y3 + 8.824516011816245e-18 * y4;
  const double kB = -1.5788320352845888 * y1 + 2.3305837032074286 * y2 - 0.9141194204840429 * y3 + 0.1623677525612032 * y4;
  const double kC = 0.5334142869106424 * y1 - 1.272736789213631 * y2 + 0.9258856042207512 * y3 - 0.18656310191776226 * y4;
  const double kD = 0.08783463138207234 * y1 - 0.1694162967925622 * y2 + 0.08588057951595272 * y3 - 0.00429891410546283 * y4;
  const double kE = -0.042416883008123074 * y1 + 0.1115693827987602 * y2 - 0.09764676325265872 * y3 + 0.03050478090101784 * y4;
  float* ch[2] = { L, R };
  for (int div = 0; div + 32 <= n; div += 32){
    if (!std::isfinite(detectorAverage_)) detectorAverage_ = 1;
    const double desiredGain = detectorAverage_;
    const double scaledDesired = std::asin(desiredGain) / (0.5 * PI);
    double envelopeRate;
    const bool releasing = scaledDesired > compressorGain_;
    double diffDb = linToDb(compressorGain_ / scaledDesired);
    if (releasing){
      maxAttackDiff_ = -1;
      if (!std::isfinite(diffDb)) diffDb = -1;
      double x = std::max(-12.0, std::min(0.0, diffDb)); x = 0.25 * (x + 12);
      const double x2 = x * x, x3 = x2 * x, x4 = x2 * x2;
      const double rf = kA + kB * x + kC * x2 + kD * x3 + kE * x4;
      envelopeRate = dbToLin(5 / rf);
    } else {
      if (!std::isfinite(diffDb)) diffDb = 1;
      if (maxAttackDiff_ == -1 || maxAttackDiff_ < diffDb) maxAttackDiff_ = diffDb;
      const double eff = std::max(0.5, maxAttackDiff_), x = 0.25 / eff;
      envelopeRate = 1 - std::pow(x, 1 / attackFrames);
    }
    for (int i = div; i < div + 32; i++){
      double in = 0;
      for (int c = 0; c < 2; c++){ dl_[c][wr_] = ch[c][i]; in = std::max(in, (double)std::fabs(ch[c][i])); }
      // (what isn't used isn't worked out: the release's rate only while it lets go, and it's the slowest one until 2 dB, which is an atten of 0.794)
      const double atten = in <= 0.0001 ? 1 : saturate(in, k) / in;
      const double rate = !(atten > detectorAverage_) ? 1 : atten > 0.8 ? slowest : dbToLin(std::max(2.0, -linToDb(atten)) / satReleaseFrames) - 1;
      detectorAverage_ += (atten - detectorAverage_) * rate; detectorAverage_ = std::min(1.0, detectorAverage_);
      if (!std::isfinite(detectorAverage_)) detectorAverage_ = 1;
      if (envelopeRate < 1) compressorGain_ += (scaledDesired - compressorGain_) * envelopeRate;
      else { compressorGain_ *= envelopeRate; compressorGain_ = std::min(1.0, compressorGain_); }
      if (compressorGain_ != postAt_){ postAt_ = compressorGain_; post_ = std::sin(0.5 * PI * compressorGain_); }
      const double total = masterGain * post_;
      for (int c = 0; c < 2; c++) ch[c][i] = (float)(dl_[c][rd_] * total);
      rd_ = (rd_ + 1) & 1023; wr_ = (wr_ + 1) & 1023;
    }
  }
}

// ======================= Master =======================
Master::Master(double sr) : sr_(sr), flL_(wa::Biquad::Lowpass, sr), flR_(wa::Biquad::Lowpass, sr), frL_(wa::Biquad::Lowpass, sr), frR_(wa::Biquad::Lowpass, sr),
  djLP_(wa::Biquad::Lowpass, sr), djHP_(wa::Biquad::Highpass, sr), comp_(sr){
  int64_t N = 1; while (N < (int64_t)(sr * 2.1)) N *= 2; mask_ = N - 1;
  dlL_.assign(N, 0.f); dlR_.assign(N, 0.f); drL_.assign(N, 0.f); drR_.assign(N, 0.f);
  djLP_.Q.setValue(1.4); djHP_.Q.setValue(1.4);   // frequencies start at Web Audio's 350 Hz and ease to the DJ setting, as in the web app
  none_.assign(128, 0.f); wl_.assign(128, 0.f); wr_.assign(128, 0.f);
  apply(0); rebuildReverb();
}
static int toneHz(double v){ return (int)jsRound(600 * std::pow(10000.0 / 600, v / 100)); }
void Master::apply(double now){
  const double d = 60 / bpm / 4 * fx.steps, g = fx.fb / 100, f = toneHz(fx.tone);
  dTime_.setTargetAtTime(d, now, 0.03); fbG_.setTargetAtTime(g, now, 0.03);
  for (auto* b : { &flL_, &flR_, &frL_, &frR_ }) b->frequency.setTargetAtTime(f, now, 0.03);
  dOut_.setTargetAtTime(0.8 * fx.dlv / 100, now, 0.03); rOut_.setTargetAtTime(0.9 * fx.rlv / 100, now, 0.03);
  wowD_.setTargetAtTime(0.006 * wobble, now, 0.05); flutD_.setTargetAtTime(0.00015 * wobble, now, 0.05);
  // the DJ filter: -100..0 closes a low-pass, 0..100 opens a high-pass
  const double lp = dj < 0 ? 20000 * std::pow(200.0 / 20000, -dj / 100) : 20000, hp = dj > 0 ? 20 * std::pow(4000.0 / 20, dj / 100) : 20;
  djLP_.frequency.setTargetAtTime(lp, now, 0.02); djHP_.frequency.setTargetAtTime(hp, now, 0.02);
  bOut_.setTargetAtTime(bfx.lv / 100, now, 0.03);
  if (beads_){ Knobs k; k.set("tm", bfx.tm); k.set("tr", bfx.tr); k.set("sz", bfx.sz); k.set("zr", bfx.zr); k.set("sp", bfx.sp); k.set("hr", bfx.hr); k.set("pt", bfx.pt);
    k.set("pr", bfx.pr); k.set("dn", bfx.dn); k.set("fb", bfx.fb); k.set("dw", bfx.dw); k.set("rv", bfx.rv); k.set("q", bfx.q); k.set("fz", bfx.fz ? 1 : 0); k.set("gm", bfx.sd == -1 ? 2 : 0); beads_->params(k); }
}
void Master::masterMods(double now, double ddj, double dfb, double dtn, double dwb, double dlv, double drl, unsigned has){
  const double k = 0.015;
  if (has & 1){ const double v = std::max(-100.0, std::min(100.0, dj + ddj * 100)); const double lp = v < 0 ? 20000 * std::pow(200.0 / 20000, -v / 100) : 20000, hp = v > 0 ? 20 * std::pow(4000.0 / 20, v / 100) : 20;
    djLP_.frequency.setTargetAtTime(lp, now, k); djHP_.frequency.setTargetAtTime(hp, now, k); }
  if (has & 2) fbG_.setTargetAtTime(std::max(0.0, std::min(0.95, fx.fb / 100 + dfb)), now, k);
  if (has & 4){ const double f = toneHz(std::max(0.0, std::min(100.0, fx.tone + dtn * 100))); for (auto* b : { &flL_, &flR_, &frL_, &frR_ }) b->frequency.setTargetAtTime(f, now, k); }
  if (has & 8){ const double w = std::max(0.0, std::min(1.0, wobble + dwb)); wowD_.setTargetAtTime(0.006 * w, now, 0.05); flutD_.setTargetAtTime(0.00015 * w, now, 0.05); }
  if (has & 16) dOut_.setTargetAtTime(0.8 * std::max(0.0, std::min(1.25, fx.dlv / 100 + dlv)), now, k);
  if (has & 32) rOut_.setTargetAtTime(0.9 * std::max(0.0, std::min(1.25, fx.rlv / 100 + drl)), now, k);
}
// reverb impulse: decaying stereo noise that gets darker as it fades, normalised as a ConvolverNode does
void Master::rebuildReverb(){ swapReverb(makeReverb(fx.size)); }
std::unique_ptr<StereoConvolver> Master::makeReverb(double size) const {
  const size_t len = (size_t)std::floor(sr_ * size / 10); const double fade = sr_ * 0.004;
  std::vector<float> ir[2]; uint32_t s = 0x5eed1234;
  auto rnd = [&](){ s += 0x6D2B79F5; uint32_t t = s; t = (t ^ (t >> 15)) * (1 | t); t = (t + ((t ^ (t >> 7)) * (61 | t))) ^ t; return ((t ^ (t >> 14)) & 0xffffffffu) / 4294967296.0; };
  double power = 0;
  for (int c = 0; c < 2; c++){
    ir[c].resize(len); double lp = 0;
    for (size_t i = 0; i < len; i++){
      const double t = (double)i / len; lp += (rnd() * 2 - 1 - lp) * (0.85 - 0.8 * t);
      ir[c][i] = (float)(lp * std::pow(1 - t, 2.2) * (i < fade ? i / fade : 1));
      power += (double)ir[c][i] * ir[c][i];
    }
  }
  power = std::sqrt(power / (2.0 * std::max<size_t>(1, len)));
  if (!std::isfinite(power) || power < 0.000125) power = 0.000125;
  const double scale = 1 / power * 0.00125 * 44100 / sr_;
  for (int c = 0; c < 2; c++) for (auto& x : ir[c]) x = (float)(x * scale);
  auto c = std::make_unique<StereoConvolver>(); c->setImpulse(ir[0], ir[1]);
  return c;
}
void Master::wantBeads(){ if (!beads_){ beads_.reset(new BeadsProc(1, sr_)); apply(0); } }
double Master::readDelay(const std::vector<float>& b, double d) const {
  const double p = (double)w_ - d; const int64_t i = (int64_t)std::floor(p); const double f = p - i;
  const double a = b[i & mask_], c = b[(i + 1) & mask_]; return a + (c - a) * f;
}
void Master::process(const float* const mix[2], const float* const dly[2], const float* const rev[2], const float* const bds[2], float* L, float* R, int n, int64_t frame){
  // Beads on its send
  if ((int)bl_.size() < n){ bl_.assign(n, 0.f); br_.assign(n, 0.f); rl_.assign(n, 0.f); rr_.assign(n, 0.f); }
  float* bl = bl_.data(); float* br = br_.data();
  if (beads_) beads_->process(bds[0], bds[1], bl, br, n, frame); else { std::fill(bl, bl + n, 0.f); std::fill(br, br + n, 0.f); }
  // the reverb, per channel
  float* rl = rl_.data(); float* rr = rr_.data(); conv_->process(rev[0], rev[1], rl, rr, n);
  if (was_ && wasLeft_ > 0){
    if ((int)none_.size() < n){ none_.assign(n, 0.f); wl_.assign(n, 0.f); wr_.assign(n, 0.f); }
    was_->process(none_.data(), none_.data(), wl_.data(), wr_.data(), n);
    for (int i = 0; i < n; i++){ const float g = (float)std::max(0, wasLeft_ - i) / WAS; rl[i] += wl_[i] * g; rr[i] += wr_[i] * g; }
    wasLeft_ -= n;
  }
  // a delay with nothing in it, nothing coming and nothing left in its filters gives nothing: only its clock goes on
  bool dry = rests && still_ > mask_ + 1 && flL_.quiet() && flR_.quiet() && frL_.quiet() && frR_.quiet();
  for (int i = 0; i < n && dry; i++) dry = dly[0][i] == 0.f && dly[1][i] == 0.f;
  if (dry){ const double t = (double)(frame + n - 1) / sr_; for (auto* p : { &wowD_, &flutD_, &dTime_, &fbG_ }) p->at(t); for (auto* b : { &flL_, &flR_, &frL_, &frR_ }) b->pass(t); w_ += n; }
  bool wrote = false;
  for (int i = 0; i < n; i++){
    const double t = (double)(frame + i) / sr_;
    double oL = 0, oR = 0;
    if (!dry){
    // ping-pong delay: left repeats feed the right, right feeds back to the left
    const double wd = wowD_.at(t), fd = flutD_.at(t);   // tape wobble only when it's on
    const double D = std::max(1.0 / sr_, std::min(2.0, dTime_.at(t) + (wd ? wd * std::sin(2 * PI * 0.9 * t) : 0.0) + (fd ? fd * std::sin(2 * PI * 5.5 * t) : 0.0))) * sr_;
    const double fb = fbG_.at(t);
    // Web Audio runs a feedback loop a render quantum late where it closes it: in Chromium that is at the second delay,
    // so its repeats come 128 frames later each time round (a hair of extra spread the web app has always had)
    // (and a delay inside a loop never goes below one render quantum)
    const double D1 = std::max(D, 128.0), D2 = D1 + 128;
    const double x1L = readDelay(dlL_, D1), x1R = readDelay(dlR_, D1), x2L = readDelay(drL_, D2), x2R = readDelay(drR_, D2);
    const double y1L = flL_.process(x1L, t, 0), y1R = flL_.process(x1R, t, 1), y2L = frL_.process(x2L, t, 0), y2R = frL_.process(x2R, t, 1);
    const int64_t w = w_ & mask_;
    dlL_[w] = (float)(dly[0][i] + fb * y2L); dlR_[w] = (float)(dly[1][i] + fb * y2R);
    drL_[w] = (float)(fb * y1L); drR_[w] = (float)(fb * y1R);
    wrote = wrote || dlL_[w] != 0.f || dlR_[w] != 0.f || drL_[w] != 0.f || drR_[w] != 0.f;
    w_++;
    if (fx.pp){   // StereoPanner on a stereo signal: -0.8 on the first tap, +0.8 on the second
      const double a = 0.2 * PI / 2, b = 0.8 * PI / 2;
      oL = (y1L + y1R * std::cos(a)) + (y2L * std::cos(b)); oR = (y1R * std::sin(a)) + (y2R + y2L * std::sin(b));
    } else { oL = y1L + y2L; oR = y1R + y2R; }
    }
    const double dg = dOut_.at(t), rg = rOut_.at(t), bg = bOut_.at(t);
    const double rL = rl[i], rR = rr[i];
    if (tap[0][0]){ tap[0][0][i] = (float)(oL * dg); tap[0][1][i] = (float)(oR * dg); tap[1][0][i] = (float)(rL * rg); tap[1][1][i] = (float)(rR * rg); tap[2][0][i] = (float)(bl[i] * bg); tap[2][1][i] = (float)(br[i] * bg); }
    double l = (mix[0][i] + oL * dg + rL * rg + bl[i] * bg) * 0.85, r = (mix[1][i] + oR * dg + rR * rg + br[i] * bg) * 0.85;
    l = djHP_.process(djLP_.process(l, t, 0), t, 0); r = djHP_.process(djLP_.process(r, t, 1), t, 1);
    L[i] = (float)l; R[i] = (float)r;
  }
  still_ = wrote ? 0 : still_ + n;
  comp_.process(L, R, n);
}

}  // namespace euclid
