// Braids, per ring: braids/braids_wasm.cc as an object. b_render follows braids.cc's RenderBlock(): the AD envelope
// to timbre, color and FM, VCO drift, flatten, sample-rate and bit reduction, the AD as a VCA, the signature waveshaper.
#include "euclid/mi.h"
#include <cstring>
#include "braids/macro_oscillator.h"
#include "braids/envelope.h"
#include "braids/vco_jitter_source.h"
#include "braids/signature_waveshaper.h"
#include "stmlib/utils/dsp.h"

using namespace braids;
using namespace stmlib;

#include "stmlib/utils/random.h"
namespace euclid {
namespace mi {
// each module object has its own random state (each WebAssembly instance in the web app has its own)
struct RngScope { uint32_t& s; explicit RngScope(uint32_t& x) : s(x){ stmlib::Random::Seed(s); } ~RngScope(){ s = stmlib::Random::state(); } };

namespace {
const uint16_t bit_masks[] = { 0xc000, 0xe000, 0xf000, 0xf800, 0xff00, 0xfff0, 0xffff };   // 2, 3, 4, 6, 8, 12, 16 bits
const uint8_t decimation[] = { 24, 12, 6, 4, 3, 2, 1 };                                       // 4, 8, 16, 24, 32, 48, 96 kHz
struct VoiceSettings { int bits = 6, rate = 6, att = 0, dec = 7, ad_fm = 0, ad_tim = 0, ad_col = 0, ad_vca = 0, drift = 0, sign = 0, flat = 0; };
}

struct Braids::Impl {
  uint32_t rng = 0x21;
  struct V { MacroOscillator osc; Envelope env; VcoJitterSource jitter; SignatureWaveshaper ws; VoiceSettings set; int16_t timbre, color, pitch; uint16_t gain_lp; int16_t out[kBlock]; };
  V v[kVoices];
  uint8_t sync_buf[kBlock];
};

Braids::Braids() : p(new Impl()){ RngScope rs_(p->rng); for (int i = 0; i < kVoices; i++) init(i); }
Braids::~Braids() = default;
void Braids::init(int i){ RngScope rs_(p->rng);
  auto& V = p->v[i];
  V.osc.Init(); V.osc.set_shape(MACRO_OSC_SHAPE_CSAW); V.env.Init(); V.jitter.Init(); V.ws.Init(0x5eed + i); V.gain_lp = 0; V.set = VoiceSettings();
  V.timbre = V.color = 16384; V.pitch = 60 << 7;
}
void Braids::shape(int i, int s){ RngScope rs_(p->rng); p->v[i].osc.set_shape((MacroOscillatorShape)s); }
void Braids::pitch(int i, int q){ RngScope rs_(p->rng); p->v[i].pitch = (int16_t)q; }
void Braids::params(int i, int a, int b){ RngScope rs_(p->rng); p->v[i].timbre = (int16_t)a; p->v[i].color = (int16_t)b; }
void Braids::settings(int i, int bits, int rate, int att, int dec, int ad_fm, int ad_tim, int ad_col, int ad_vca, int drift, int sign, int flat){ RngScope rs_(p->rng);
  VoiceSettings& s = p->v[i].set; s.bits = bits; s.rate = rate; s.att = att; s.dec = dec; s.ad_fm = ad_fm; s.ad_tim = ad_tim; s.ad_col = ad_col; s.ad_vca = ad_vca; s.drift = drift; s.sign = sign; s.flat = flat;
}
void Braids::seed(int i, uint32_t sd){ RngScope rs_(p->rng); p->v[i].ws.Init(sd); }
void Braids::dice(uint32_t s){ p->rng = s; }
void Braids::strike(int i){ RngScope rs_(p->rng); p->v[i].osc.Strike(); p->v[i].env.Trigger(ENV_SEGMENT_ATTACK); }
const int16_t* Braids::render(int i){ RngScope rs_(p->rng);
  auto& V = p->v[i]; VoiceSettings& s = V.set;
  V.env.Update(s.att * 8, s.dec * 8);
  uint32_t ad = V.env.Render();
  int32_t p0 = V.timbre + (int32_t)(ad * s.ad_tim >> 5); CONSTRAIN(p0, 0, 32767);
  int32_t p1 = V.color + (int32_t)(ad * s.ad_col >> 5); CONSTRAIN(p1, 0, 32767);
  V.osc.set_parameters(p0, p1);
  int32_t q = V.pitch;
  q += V.jitter.Render(s.drift);
  q += ad * s.ad_fm >> 7;
  CONSTRAIN(q, 0, 16383);
  if (s.flat) q = Interpolate88(lut_vco_detune, q << 2);
  V.osc.set_pitch(q);
  if (s.ad_vca || s.ad_tim || s.ad_col || s.ad_fm) std::memset(p->sync_buf, 0, kBlock);
  V.osc.Render(p->sync_buf, V.out, kBlock);
  int16_t held = 0;
  const size_t dec = decimation[s.rate];
  const uint16_t mask = bit_masks[s.bits];
  const int32_t gain = s.ad_vca ? ad : 65535;
  const uint16_t signature = s.sign * s.sign * 4095;
  for (size_t k = 0; k < (size_t)kBlock; ++k){
    if ((k % dec) == 0) held = V.out[k] & mask;
    int16_t sample = held * V.gain_lp >> 16;
    V.gain_lp += (gain - V.gain_lp) >> 4;
    int16_t warped = V.ws.Transform(sample);
    V.out[k] = Mix(sample, warped, signature);
  }
  return V.out;
}

}  // namespace mi
}  // namespace euclid
