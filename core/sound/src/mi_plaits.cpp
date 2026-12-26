// Plaits, per ring: plaits/plaits_wasm.cc as an object.
#include "euclid/mi.h"
#include "plaits/dsp/voice.h"
#include <cstring>

using namespace plaits;

// the accent each voice renders with (voice.cc reads it when LEVEL isn't patched), and the user data of the ring
// being rendered (user_data.h reads it): set just before each call into Plaits, by the thread that makes the call
#include "stmlib/utils/random.h"
EUCLID_PER_THREAD float euclid_accent = 0.8f;
static EUCLID_PER_THREAD const uint8_t (*g_ud)[4096] = nullptr;
static EUCLID_PER_THREAD const bool* g_udOn = nullptr;
extern "C" const uint8_t* euclid_user_data(int slot){ return g_ud && slot >= 0 && slot < 24 && g_udOn[slot] ? g_ud[slot] : nullptr; }

namespace euclid {
namespace mi {
// each module object has its own random state (each WebAssembly instance in the web app has its own)
struct RngScope { uint32_t& s; explicit RngScope(uint32_t& x) : s(x){ stmlib::Random::Seed(s); } ~RngScope(){ s = stmlib::Random::state(); } };

struct Plaits::Impl {
  uint32_t rng = 0x21;
  static constexpr int kRam = 16384;
  struct V { Voice voice; char ram[kRam]; stmlib::BufferAllocator alloc; Patch patch; Modulations mods; Voice::Frame frames[kBlockSize]; float outf[kBlockSize * 2]; float accent; };
  V v[kVoices];
  uint8_t ud[24][4096]; bool udOn[24];
  void use(){ g_ud = ud; g_udOn = udOn; }
};
static_assert(Plaits::kBlock == (int)plaits::kBlockSize, "Plaits block size");

Plaits::Plaits() : p(new Impl()){ RngScope rs_(p->rng); std::memset(p->ud, 0, sizeof p->ud); std::memset(p->udOn, 0, sizeof p->udOn); for (int i = 0; i < kVoices; i++) init(i); }
Plaits::~Plaits() = default;
void Plaits::init(int i){ RngScope rs_(p->rng);
  auto& V = p->v[i]; p->use();
  V.alloc.Init(V.ram, Impl::kRam); V.voice.Init(&V.alloc);
  Patch& q = V.patch; q.note = 48.f; q.harmonics = .5f; q.timbre = .5f; q.morph = .5f; q.engine = 8; q.decay = .5f; q.lpg_colour = .5f;
  q.frequency_modulation_amount = 0.f; q.timbre_modulation_amount = 0.f; q.morph_modulation_amount = 0.f;
  Modulations& m = V.mods; m.engine = m.note = m.frequency = m.harmonics = m.timbre = m.morph = m.trigger = 0.f; m.level = 1.f;
  m.frequency_patched = m.timbre_patched = m.morph_patched = m.level_patched = false; m.trigger_patched = true;
  V.accent = 0.8f;
}
void Plaits::set(int i, int engine, float note, float harm, float timbre, float morph, float decay, float colour){ RngScope rs_(p->rng);
  Patch& q = p->v[i].patch; q.engine = engine; q.note = note; q.harmonics = harm; q.timbre = timbre; q.morph = morph; q.decay = decay; q.lpg_colour = colour;
}
void Plaits::gate(int i, float g){ RngScope rs_(p->rng); p->v[i].mods.trigger = g; }
void Plaits::mods(int i, float fm, float timbre, float morph){ RngScope rs_(p->rng);
  Patch& q = p->v[i].patch; q.frequency_modulation_amount = fm; q.timbre_modulation_amount = timbre; q.morph_modulation_amount = morph;
}
void Plaits::accent(int i, float a){ RngScope rs_(p->rng); p->v[i].accent = a; }
const float* Plaits::render(int i){ RngScope rs_(p->rng);
  auto& V = p->v[i]; p->use();
  euclid_accent = V.accent;
  V.voice.Render(V.patch, V.mods, V.frames, kBlockSize);
  for (size_t k = 0; k < kBlockSize; ++k){ V.outf[k] = V.frames[k].out / 32768.f; V.outf[kBlockSize + k] = V.frames[k].aux / 32768.f; }
  return V.outf;
}
void Plaits::dice(uint32_t s){ p->rng = s; }
uint8_t* Plaits::udbuf(int slot){ return p->ud[slot]; }
void Plaits::udset(int slot, bool on){ RngScope rs_(p->rng); p->udOn[slot] = on; p->use(); for (auto& V : p->v) V.voice.ReloadUserData(); }

}  // namespace mi
}  // namespace euclid
