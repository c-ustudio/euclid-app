// Beads, per instance: beads/beads_wasm.cc as an object. Either the synth (Beads with nothing patched into its inputs:
// grains of its own wavetables) or the processor (a granular texture processor on a ring's or the mix's sound).
#include "euclid/mi.h"
#include "beads/dsp/processor.h"
#include "beads/dsp/synth.h"

using namespace beads;
using namespace stmlib;

#include "stmlib/utils/random.h"
namespace euclid {
namespace mi {
// each module object has its own random state (each WebAssembly instance in the web app has its own)
struct RngScope { uint32_t& s; explicit RngScope(uint32_t& x) : s(x){ stmlib::Random::Seed(s); } ~RngScope(){ s = stmlib::Random::state(); } };

struct Beads::Impl {
  uint32_t rng = 0x21;
  uint8_t delay_buffer_1[512 * 1024];
  uint8_t delay_buffer_2[256 * 1024];
  uint16_t reverb_buffer[32768];
  Processor processor;
  beads::Synth synth;
  Parameters P;
  ModulatedParameter D;
  Processor::MixParameters M;
  FloatFrame fin[kMaxBlock], fout[kMaxBlock];
  float io[kMaxBlock * 4];
  GateFlags seed[kMaxBlock];
  bool frz[kMaxBlock];
  GateFlags prev_seed = GATE_FLAG_LOW;
  bool synth_mode = true, freeze_on = false;
  int grain_mode = 0;      // 0: hits are the SEED input; 1: the same, with SEED locked; 2: SEED locked, nothing patched (free running)
  int seed_left = 0;       // samples the seed gate stays high
  int quality = 3;
  bool seed_gap = false;
};

Beads::Beads(int mode) : p(new Impl()){ RngScope rs_(p->rng);
  Impl& b = *p;
  b.prev_seed = GATE_FLAG_LOW; b.quality = 3;
  b.synth_mode = mode == 0;
  uint8_t* buffers[3] = { b.delay_buffer_1, b.delay_buffer_1 + 256 * 1024, b.delay_buffer_2 };
  if (b.synth_mode) b.synth.Init(b.reverb_buffer); else b.processor.Init(buffers, b.reverb_buffer);
  Parameters& P = b.P;
  P.time.base = 0.5f; P.size.base = 0.5f; P.shape.base = 0.5f; P.pitch.base = 0.0f;
  P.time.attenuverter = P.size.attenuverter = P.shape.attenuverter = P.pitch.attenuverter = 0.0f;
  P.time.cv = P.size.cv = P.shape.cv = P.pitch.cv = 0.0f;
  P.time.has_cv = P.size.has_cv = P.shape.has_cv = P.pitch.has_cv = false;
  P.monophonic_mode = false;
  b.D.base = 0.5f; b.D.cv = 0.0f;
  b.M.feedback = 0.0f; b.M.dry_wet = 1.0f; b.M.reverb_amount = 0.0f; b.M.output_gate = false;
}
Beads::~Beads() = default;
void Beads::quality(int q, bool mono){ RngScope rs_(p->rng);
  p->quality = q < 0 ? 0 : q > 3 ? 3 : q;
  if (!p->synth_mode) p->processor.Configure(Processor::Media(p->quality), mono);
}
float Beads::rate() const { return p->synth_mode ? 48000.0f : p->processor.sample_rate(); }
void Beads::set(float time, float time_a, float size, float size_a, float shape, float shape_a, float pitch, float pitch_a,
                float density, float feedback, float dry_wet, float reverb){ RngScope rs_(p->rng);
  Parameters& P = p->P;
  P.time.base = time; P.time.attenuverter = time_a;
  P.size.base = size; P.size.attenuverter = size_a;
  P.shape.base = shape; P.shape.attenuverter = shape_a;
  P.pitch.base = pitch; P.pitch.attenuverter = pitch_a;
  p->D.base = density;
  p->M.feedback = feedback; p->M.dry_wet = dry_wet; p->M.reverb_amount = reverb;
}
void Beads::grains(int m){ RngScope rs_(p->rng); p->grain_mode = m < 0 ? 0 : m > 2 ? 2 : m; }
void Beads::seed(int samples){ RngScope rs_(p->rng); if (samples <= 0){ p->seed_left = 0; return; } p->seed_left = samples < 8 ? 8 : samples; p->seed_gap = true; }
void Beads::freeze(bool on){ RngScope rs_(p->rng); p->freeze_on = on; }
float* Beads::io(){ return p->io; }
void Beads::render(int n){ RngScope rs_(p->rng);
  Impl& b = *p;
  if (n > kMaxBlock) n = kMaxBlock;
  for (int i = 0; i < n; ++i){
    b.fin[i].l = b.io[2 * i]; b.fin[i].r = b.io[2 * i + 1];
    bool high = b.seed_left > 0 && !b.seed_gap; if (b.seed_gap) b.seed_gap = false; else if (b.seed_left > 0) --b.seed_left;
    b.prev_seed = b.seed[i] = ExtractGateFlags(b.prev_seed, high);
    b.frz[i] = b.freeze_on;
  }
  const GateFlags* s = b.grain_mode == 2 ? 0 : b.seed;
  const SeedButtonState st = b.grain_mode == 0 ? SEED_BUTTON_STATE_OFF : SEED_BUTTON_STATE_LOCKED;
  if (b.synth_mode) b.synth.Render(st, s, b.frz, beads::Synth::Resolution(b.quality), b.D, b.P, b.M, b.fout, n);
  else b.processor.Process(st, s, b.frz, b.D, b.P, b.M, b.fin, b.fout, n);
  for (int i = 0; i < n; ++i){ b.io[2 * kMaxBlock + 2 * i] = b.fout[i].l; b.io[2 * kMaxBlock + 2 * i + 1] = b.fout[i].r; }
}

}  // namespace mi
}  // namespace euclid
