// Rings and Warps as inserts: rings/rings_wasm.cc and warps/warps_wasm.cc as objects.
#include "euclid/mi.h"
#include "rings/dsp/part.h"
#include "rings/dsp/strummer.h"
#include "warps/dsp/modulator.h"

#include "stmlib/utils/random.h"
namespace euclid {
namespace mi {
// each module object has its own random state (each WebAssembly instance in the web app has its own)
struct RngScope { uint32_t& s; explicit RngScope(uint32_t& x) : s(x){ stmlib::Random::Seed(s); } ~RngScope(){ s = stmlib::Random::state(); } };

// ----- Rings: the ring's sound excites the resonator (or Rings' own exciter does), each hit strums it at the ring's note -----
struct Rings::Impl {
  uint32_t rng = 0x21;
  uint16_t reverb_buffer[32768];
  rings::Part part;
  rings::Strummer strummer;
  rings::PerformanceState S;
  rings::Patch Pt;
  float io[rings::kMaxBlockSize * 3];   // in, then out, then aux
  float in_level = 0.0f;
  int strum_pending = 0;
};
Rings::Rings() : p(new Impl()){ RngScope rs_(p->rng);
  using namespace rings;
  Impl& r = *p;
  r.strummer.Init(0.01f, kSampleRate / kMaxBlockSize);
  r.part.Init(r.reverb_buffer);
  r.part.set_polyphony(1); r.part.set_model(RESONATOR_MODEL_MODAL);
  r.S.strum = false; r.S.internal_exciter = false; r.S.internal_strum = false; r.S.internal_note = false;
  r.S.tonic = 12.0f; r.S.note = 36.0f; r.S.fm = 0.0f; r.S.chord = 0;
  r.Pt.structure = 0.4f; r.Pt.brightness = 0.5f; r.Pt.damping = 0.5f; r.Pt.position = 0.5f;
}
Rings::~Rings() = default;
int Rings::maxBlock() const { return (int)rings::kMaxBlockSize; }
float* Rings::io(){ return p->io; }
void Rings::set(float structure, float brightness, float damping, float position, int model, int poly, int chord, int internal){ RngScope rs_(p->rng);
  using namespace rings;
  Impl& r = *p;
  r.Pt.structure = structure < 0 ? 0 : structure > 0.9995f ? 0.9995f : structure;
  r.Pt.brightness = brightness < 0 ? 0 : brightness > 1 ? 1 : brightness;
  r.Pt.damping = damping < 0 ? 0 : damping > 1 ? 1 : damping;
  r.Pt.position = position < 0 ? 0 : position > 1 ? 1 : position;
  if (model >= 0 && model < RESONATOR_MODEL_LAST) r.part.set_model((ResonatorModel)model);
  if (poly != r.part.polyphony() && (poly == 1 || poly == 2 || poly == 4)) r.part.set_polyphony(poly);
  r.S.chord = chord < 0 ? 0 : chord > 10 ? 10 : chord;
  r.S.internal_exciter = internal != 0;
}
void Rings::note(float note, bool strum){ RngScope rs_(p->rng); p->S.note = note - 12.0f; if (strum) p->strum_pending = 1; }
void Rings::fm(float semis){ RngScope rs_(p->rng); p->S.fm = semis; }
void Rings::render(int n){ RngScope rs_(p->rng);
  Impl& r = *p; const int N = (int)rings::kMaxBlockSize;
  if (n > N) n = N;
  float* in = r.io; float* out = r.io + N; float* aux = r.io + 2 * N;
  for (int i = 0; i < n; ++i){   // Rings' noise gate on the input
    float x = in[i], error = x * x - r.in_level;
    r.in_level += error * (error > 0.0f ? 0.1f : 0.0001f);
    float gain = r.in_level <= 0.00003f ? (1.0f / 0.00003f) * r.in_level : 1.0f;
    in[i] = gain * x;
  }
  rings::PerformanceState s = r.S; s.strum = r.strum_pending != 0; r.strum_pending = 0;
  r.part.Process(s, r.Pt, in, out, aux, n);
}

// ----- Warps: the ring's sound is the modulator, Warps' own oscillator (following the ring's notes) the carrier -----
struct Warps::Impl {
  uint32_t rng = 0x21;
  warps::Modulator mod;
  warps::ShortFrame fin[warps::kMaxBlockSize], fout[warps::kMaxBlockSize];
  float io[warps::kMaxBlockSize * 4];
};
Warps::Warps(float sampleRate) : p(new Impl()){ RngScope rs_(p->rng);
  p->mod.Init(sampleRate);
  warps::Parameters* q = p->mod.mutable_parameters();
  q->channel_drive[0] = 0.0f; q->channel_drive[1] = 0.6f; q->modulation_algorithm = 0.25f; q->modulation_parameter = 0.5f;
  q->frequency_shift_pot = 0.5f; q->frequency_shift_cv = 0.0f; q->phase_shift = 0.0f; q->note = 48.0f; q->carrier_shape = 1;
}
Warps::~Warps() = default;
int Warps::maxBlock() const { return (int)warps::kMaxBlockSize; }
float* Warps::io(){ return p->io; }
void Warps::set(float algo, float timbre, float lc, float lm, int shape, float note){ RngScope rs_(p->rng);
  warps::Parameters* q = p->mod.mutable_parameters();
  auto c01 = [](float x){ return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; };
  q->modulation_algorithm = c01(algo); q->modulation_parameter = c01(timbre);
  q->channel_drive[0] = c01(lc) * c01(lc); q->channel_drive[1] = c01(lm) * c01(lm);
  q->carrier_shape = shape < 1 ? 1 : shape > 3 ? 3 : shape;
  q->note = note < 0.0f ? 0.0f : note > 120.0f ? 120.0f : note;
}
void Warps::render(int n){ RngScope rs_(p->rng);
  const int N = (int)warps::kMaxBlockSize; if (n > N) n = N;
  float* io = p->io;
  for (int i = 0; i < n; ++i){
    float m = (io[2 * i] + io[2 * i + 1]) * 0.5f * 32767.0f;
    m = m > 32767.0f ? 32767.0f : m < -32768.0f ? -32768.0f : m;
    p->fin[i].l = 0; p->fin[i].r = (short)m;   // carrier jack empty (the internal oscillator), modulator = the ring
  }
  p->mod.Process(p->fin, p->fout, n);
  for (int i = 0; i < n; ++i){ io[2 * N + 2 * i] = p->fout[i].l / 32768.0f; io[2 * N + 2 * i + 1] = p->fout[i].r / 32768.0f; }
}

}  // namespace mi
}  // namespace euclid
