// trigger()'s sample paths (src/js/20-audio.js), acidVoice and chordVoice (src/js/21-kits.js), and chokeInto.
#include "euclid/voices.h"
#include <algorithm>
#include <cmath>

namespace euclid {
namespace { const double PI = 3.14159265358979323846; }

// ----- the voices -----
struct RingVoices::KitV : Voice {
  wa::Player p; wa::Param g{ 1 }; bool env = false; double amp = 1;
  explicit KitV(double sr) : p(nullptr, sr) {}
  void reset(std::shared_ptr<const wa::Buffer> b){ p.reset(std::move(b)); g.setValue(1); env = false; amp = 1; cut.setValue(1); hasCut = false; }
  double next(double t) override { const double x = p.next(t); return env ? x * g.at(t) : x * amp; }
  bool done(double t) const override { return p.done(t); }
  void stop(double t) override { p.stop(t); }
};
struct RingVoices::CustomV : KitV { using KitV::KitV; };   // the same, kept apart so a busy kit can't take the recordings' voices
struct RingVoices::AcidV : Voice {
  wa::Osc o; wa::Biquad lp; wa::Param g{ 1 };
  AcidV(double sr) : o(wa::Osc::Sawtooth, sr), lp(wa::Biquad::Lowpass, sr) {}
  void reset(){ o.reset(); lp.reset(); lp.frequency.setValue(350); lp.Q.setValue(1); g.setValue(1); cut.setValue(1); hasCut = false; }
  double next(double t) override { return lp.process(o.next(t), t) * g.at(t); }
  bool done(double t) const override { return o.done(t); }
  void stop(double t) override { o.stop(t); }
};
struct RingVoices::DubV : Voice {
  std::vector<std::unique_ptr<wa::Osc>> o; std::vector<std::shared_ptr<std::vector<float>>> curves; int used = 0; wa::Biquad lp; wa::Param g{ 1 };
  DubV(double sr) : lp(wa::Biquad::Lowpass, sr) { for (int i = 0; i < 16; i++){ o.emplace_back(new wa::Osc(wa::Osc::Sawtooth, sr)); curves.push_back(std::make_shared<std::vector<float>>(64)); } }   // up to 8 notes, two saws each
  void reset(){ for (auto& x : o) x->reset(); used = 0; lp.reset(); lp.frequency.setValue(350); lp.Q.setValue(1); g.setValue(1); cut.setValue(1); hasCut = false; }
  double next(double t) override { double s = 0; for (int i = 0; i < used; i++) s += o[i]->next(t); return lp.process(s, t) * g.at(t); }
  bool done(double t) const override { for (int i = 0; i < used; i++) if (!o[i]->done(t)) return false; return true; }
  void stop(double t) override { for (int i = 0; i < used; i++) o[i]->stop(t); }
};

enum { KIND_KIT, KIND_CUSTOM, KIND_ACID, KIND_DUB };
RingVoices::RingVoices(double sr) : sr_(sr){
  v_.reserve(96); group_.reserve(32); for (auto& f : free_) f.reserve(96);
  for (int i = 0; i < 32; i++){ free_[KIND_KIT].emplace_back(new KitV(sr)); free_[KIND_KIT].back()->kind = KIND_KIT; }
  for (int i = 0; i < 16; i++){ free_[KIND_CUSTOM].emplace_back(new CustomV(sr)); free_[KIND_CUSTOM].back()->kind = KIND_CUSTOM; }
  for (int i = 0; i < 16; i++){ free_[KIND_ACID].emplace_back(new AcidV(sr)); free_[KIND_ACID].back()->kind = KIND_ACID; }
  for (int i = 0; i < 16; i++){ free_[KIND_DUB].emplace_back(new DubV(sr)); free_[KIND_DUB].back()->kind = KIND_DUB; }
}
// a voice of this kind: a free one; the pool only grows (allocating) if more are scheduled at once than it holds
template <class V> V* RingVoices::take(int kind){
  std::unique_ptr<Voice> v;
  if (!free_[kind].empty()){ v = std::move(free_[kind].back()); free_[kind].pop_back(); }
  else { v.reset(new V(sr_)); v->kind = kind; }
  V* p = static_cast<V*>(v.get()); v_.push_back(std::move(v)); return p;
}

// chokeInto: each voice runs through its own "cut" gain; cutting fades only that gain. Notes of one hit share a group.
void RingVoices::choke(Voice* v, double time, double grp){
  v->hasCut = true;
  if (!group_.empty() && std::fabs(grp_ - grp) < 1e-4){ group_.push_back(v); return; }
  for (Voice* w : group_){ w->cut.setValueAtTime(1, time); w->cut.linearRampToValueAtTime(0, time + 0.01); w->stop(time + 0.02); }
  grp_ = grp; group_.assign(1, v);
}
void RingVoices::forget(Voice* v){ group_.erase(std::remove(group_.begin(), group_.end(), v), group_.end()); }

void RingVoices::kit(std::shared_ptr<const wa::Buffer> b, double time, double rate, double amp, double kst, double kdc){
  KitV* v = take<KitV>(KIND_KIT); v->reset(b); v->p.rate = rate;
  if (kdc || kst){   // the kit sound, with its start or length modulated: through a short envelope
    const double full = b->duration(), st0 = std::max(0.0, std::min(0.95, kst)) * full;
    const double ln = std::max(0.01, (full - st0) * std::max(0.02, std::min(1.0, 1 + kdc))) / rate;
    v->env = true; v->g.setValueAtTime(amp, time); v->g.setValueAtTime(amp, time + std::max(0.002, ln - 0.008)); v->g.linearRampToValueAtTime(0, time + ln);
    v->p.start(time, st0); v->p.stop(time + ln + 0.02);
  } else { v->amp = amp; v->p.start(time); }
}
void RingVoices::custom(std::shared_ptr<const wa::Buffer> b, double time, double rate, double amp, double s0, double en, double kst, double kdc, bool chk, double grp){
  if (!(en > s0)) en = b->duration();
  const double st = s0 + std::max(0.0, std::min(0.95, kst)) * (en - s0);
  const double dur = std::max(0.01, (en - st) * std::max(0.02, std::min(1.0, 1 + kdc))), len = dur / rate;
  CustomV* v = take<CustomV>(KIND_CUSTOM); v->reset(b); v->p.rate = rate; v->env = true;
  const double fo = std::min(0.025, len / 4);
  v->g.setValueAtTime(0, time); v->g.linearRampToValueAtTime(amp, time + 0.003);
  v->g.setValueAtTime(amp, time + std::max(0.004, len - fo)); v->g.linearRampToValueAtTime(0, time + std::max(0.005, len));
  v->p.start(time, st, dur);
  Voice* raw = v;
  if (chk) choke(raw, time, grp); else { grp_ = -1e300; group_.clear(); }   // t.voice = null
}
void RingVoices::acid(double time, double f, double fromF, bool acc, double lvl, double dur, double grp){
  AcidV* v = take<AcidV>(KIND_ACID); v->reset();
  if (fromF > 0){ v->o.frequency.setValueAtTime(fromF, time); v->o.frequency.exponentialRampToValueAtTime(f, time + 0.06); }
  else v->o.frequency.setValueAtTime(f, time);
  v->lp.Q.setValue(acc ? 18 : 13);
  const double base = 320 + 1800 * (0.5 - 0.5 * std::cos(2 * PI * time / 9.6));   // the slow squelch sweep
  v->lp.frequency.setValueAtTime(base * (acc ? 4.2 : 2.6), time); v->lp.frequency.exponentialRampToValueAtTime(base, time + (acc ? 0.12 : 0.18));
  v->g.setValueAtTime(0.0001, time); v->g.exponentialRampToValueAtTime(lvl, time + 0.004);
  v->g.setValueAtTime(lvl, time + dur * 0.8); v->g.exponentialRampToValueAtTime(0.0001, time + dur);
  v->o.start(time); v->o.stop(time + dur + 0.02);
  choke(v, time, grp);   // mono: a new note cuts the last
}
void RingVoices::dub(double time, const std::vector<int>& notes, double vel, double level, double a, double wobble, double bpm, double grp){
  const double dur = std::min(0.22, 60 / bpm / 4 * 1.6);
  DubV* v = take<DubV>(KIND_DUB); v->reset();
  if (a > 0){
    const double sweep = 300 + 3200 * (0.5 - 0.5 * std::cos(2 * PI * time / (10 - 4 * a)));   // ~10 s cycle at low amounts, ~6 s at full
    const double base = 1100 + (sweep - 1100) * a;
    v->lp.Q.setValue(1.2 + 10 * a); v->lp.frequency.setValueAtTime(base * (2.4 + a), time); v->lp.frequency.exponentialRampToValueAtTime(base, time + dur);
  } else { v->lp.Q.setValue(1.2); v->lp.frequency.setValueAtTime(3400, time); v->lp.frequency.exponentialRampToValueAtTime(1100, time + dur); }
  const double lvl = 0.055 / (1 + 0.2 * a) * level * vel;   // the resonant sweep changes level a little; keep it roughly even
  v->g.setValueAtTime(0.0001, time); v->g.exponentialRampToValueAtTime(lvl, time + 0.006);
  v->g.setValueAtTime(lvl, time + dur * 0.6); v->g.exponentialRampToValueAtTime(0.0001, time + dur);
  for (int n : notes) for (int cents : { -5, 5 }){   // two slightly detuned saws per note
    if (v->used >= (int)v->o.size()) break;
    wa::Osc* o = v->o[v->used].get(); auto& curve = v->curves[v->used]; v->used++;
    o->frequency.setValue(440 * std::pow(2.0, (n - 69) / 12.0));
    if (a > 0 || wobble > 0){
      // one pitch curve per stab: the scoop (up to a whole tone, sliding into tune) plus the wobble
      const double len = dur + 0.02, glide = 0.02 + 0.13 * a; const int N = 64;
      if (!curve) curve = std::make_shared<std::vector<float>>(N);
      for (int k = 0; k < N; k++){
        const double tt = (double)k / (N - 1) * len, at = time + tt, wob = 45 * std::sin(2 * PI * 0.9 * at) + 15 * std::sin(2 * PI * 5.5 * at);
        (*curve)[k] = (float)(cents - 200 * a * std::max(0.0, 1 - tt / glide) + wobble * wob);
      }
      o->detune.setValueCurveAtTime(curve, time, len);
    } else o->detune.setValue(cents);
    o->start(time); o->stop(time + dur + 0.02);
  }
  choke(v, time, grp);
}

// acidVoice: a 303-style mono line. Written notes play as written (accent above velocity 110), else the kit's own line
static const int ACID_SEQ[16] = { 0, 0, 12, 0, 3, 0, 7, 10, 0, 12, 0, 5, 0, 3, 15, 0 };   // semitones over A2, by step in the bar
void RingVoices::acidHit(double time, int64_t gs, bool written, int evNote, int vel, bool hasVel, int pitch, double bpm, double grp){
  const int step = (int)(((gs % 16) + 16) % 16);
  const int note = written ? std::max(0, std::min(127, evNote + pitch)) : std::max(0, std::min(127, 45 + ACID_SEQ[step] + pitch));
  const double f = 440 * std::pow(2.0, (note - 69) / 12.0); const bool acc = written ? vel > 110 : ACID_SEQ[step] >= 10;
  const bool slide = acidLast_ == gs - 1 && acidFreq_ != 0;
  const double dur = 60 / bpm / 4 * 0.95, lvl = (acc ? 0.26 : 0.17) * (hasVel && vel < 100 ? std::max(0.3, vel / 100.0) : 1);
  acid(time, f, slide ? acidFreq_ : 0, acc, lvl, dur, grp);
  acidLast_ = gs; acidFreq_ = f;
}
// chordVoice: Am7 for two bars, then Dm7 for two (close voicings), or a harmony note
static const int DUB_CHORDS[2][4] = { { 57, 60, 64, 67 }, { 57, 60, 62, 65 } };
void RingVoices::dubHit(double time, int64_t gs, const std::vector<int>* notes, int vel, bool hasVel, int pitch, double level, double bend, double wobble, double bpm, double grp){
  std::vector<int> ns;
  if (notes) ns = *notes;
  else { const int c = (int)(((gs / 32) % 2 + 2) % 2); for (int n : DUB_CHORDS[c]) ns.push_back(std::max(0, std::min(127, n + pitch))); }
  const double v = hasVel && vel != 100 ? std::max(0.2, vel / 100.0) : 1;
  dub(time, ns, v, level, bend, wobble, bpm, grp);
}

void RingVoices::render(float* mono, int n, int64_t frame){
  for (int i = 0; i < n; i++){
    const double t = (double)(frame + i) / sr_; double s = 0;
    for (auto& v : v_){ double x = v->next(t); if (v->hasCut) x *= v->cut.at(t); s += x; }
    mono[i] += (float)s;
  }
  const double tEnd = (double)(frame + n) / sr_;
  for (size_t k = 0; k < v_.size();){
    if (v_[k]->done(tEnd)){ forget(v_[k].get()); const int kind = v_[k]->kind; free_[kind].push_back(std::move(v_[k])); v_.erase(v_.begin() + k); } else k++;
  }
}

// trigger() in src/js/20-audio.js, the sample side
void triggerSample(RingVoices& V, const SampleRing& t, const std::string& kit, double time, const TrigEv& ev, int64_t gs, double grp,
                   double kpt, double kdc, double kst, double bpm, double chordBend, double chordWobble){
  if (!t.custom && t.index == 3){
    if (kit == "acid" && t.noteRole){ V.acidHit(time, gs, ev.has && ev.pitched, ev.note, ev.vel, ev.has, t.pitch, bpm, grp); return; }
    if (kit == "dub"){
      if (t.noteRole){ V.dubHit(time, gs, nullptr, ev.vel, ev.has, t.pitch, 1, chordBend, chordWobble, bpm, grp); return; }
      const std::vector<int> one{ std::max(0, std::min(127, ev.note + t.pitch)) };   // harmony notes as dub stabs
      V.dubHit(time, gs, &one, ev.vel, ev.has, t.pitch, std::min(1.2, (ev.gain ? ev.gain : 1) * 2), chordBend, chordWobble, bpm, grp); return;
    }
  }
  if (!t.buffer) return;
  // the pitch a ring's sound has as recorded: the Blip synth is an E5, everything else counts as middle C
  const int root = (!t.custom && t.index % 4 == 3 && (kit == "default" || kit == "acid" || kit == "dub")) ? 76 : 60;
  double rate = std::pow(2.0, (t.pitch + kpt) / 12);   // sampler-style: higher is also shorter
  if (ev.has && ev.pitched) rate *= std::pow(2.0, (ev.note - root) / 12.0);
  const double amp = ev.has ? (ev.vel != 100 ? std::pow(std::max(0.04, ev.vel / 127.0), 1.5) : 1) * (ev.gain ? ev.gain : 1) : 1;
  if (!t.custom && !(t.own && t.choke)){ V.kit(t.buffer, time, rate, amp, kst, kdc); return; }
  V.custom(t.buffer, time, rate, amp, t.start, t.end, kst, kdc, t.choke, grp);
}

}  // namespace euclid
