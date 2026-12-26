// Mutable Instruments' modules (MIT licence, (c) Emilie Gillet), as objects: one per ring or insert.
// Each class mirrors the web app's WebAssembly glue (plaits/plaits_wasm.cc and the others) call for call, so the
// audio code that drives them is a line-by-line port of the web app's audio thread. The difference: the web app
// runs one WebAssembly instance per node; here every object has its own state.
#pragma once
#include <cstdint>
#include <memory>

namespace euclid {
namespace mi {

// Plaits: 4 voices, float out at 48 kHz in blocks of 12 (out then aux, -1..1)
class Plaits {
public:
  static constexpr int kVoices = 4, kBlock = 12;
  Plaits(); ~Plaits();
  void init(int v);
  void set(int v, int engine, float note, float harm, float timbre, float morph, float decay, float colour);
  void gate(int v, float g);
  void mods(int v, float fm, float timbre, float morph);
  void accent(int v, float a);
  const float* render(int v);                 // kBlock out, then kBlock aux
  uint8_t* udbuf(int slot);                   // a 4 KB page: 6-OP I-III (2-4, DX7 banks), TERRAIN (5), WTABLE (13)
  void udset(int slot, bool on);
  void dice(uint32_t seed);                   // the module's random state (0x21 when new): from the same one, the same noise
private:
  struct Impl; std::unique_ptr<Impl> p;
};

// Braids: 8 voices, int16 at 96 kHz in blocks of 24
class Braids {
public:
  static constexpr int kVoices = 8, kBlock = 24;
  Braids(); ~Braids();
  void init(int v);
  void shape(int v, int s);
  void pitch(int v, int p);                   // MIDI note x 128
  void params(int v, int timbre, int color);  // 0..32767
  void settings(int v, int bits, int rate, int att, int dec, int adFm, int adTim, int adCol, int adVca, int drift, int sign, int flat);
  void seed(int v, uint32_t seed);
  void dice(uint32_t seed);                   // as Plaits'
  void strike(int v);
  const int16_t* render(int v);
private:
  struct Impl; std::unique_ptr<Impl> p;
};

// Beads: mode 0 the synth (grains of its own wavetables), 1 the processor (an effect). Blocks of up to 32 frames.
class Beads {
public:
  static constexpr int kMaxBlock = 32;
  explicit Beads(int mode); ~Beads();
  void quality(int q, bool mono);
  float rate() const;                         // 48 kHz for the synth; 24, 32 or 48 for the processor
  void set(float time, float timeA, float size, float sizeA, float shape, float shapeA, float pitch, float pitchA,
           float density, float feedback, float dryWet, float reverb);
  void grains(int m);
  void seed(int samples);
  void freeze(bool on);
  float* io();                                // in: l, r interleaved [0, 2n); out after kMaxBlock frames: [2*kMaxBlock, 2*kMaxBlock + 2n)
  void render(int n);
private:
  struct Impl; std::unique_ptr<Impl> p;
};

// Rings: the resonator at 48 kHz in blocks of up to 24 (in, then out, then aux)
class Rings {
public:
  Rings(); ~Rings();
  int maxBlock() const;
  float* io();
  void set(float structure, float brightness, float damping, float position, int model, int poly, int chord, int internal);
  void note(float note, bool strum);
  void fm(float semis);
  void render(int n);
private:
  struct Impl; std::unique_ptr<Impl> p;
};

// Warps: the meta-modulator at the host's rate (in: l, r interleaved; out after maxBlock frames)
class Warps {
public:
  explicit Warps(float sampleRate); ~Warps();
  int maxBlock() const;
  float* io();
  void set(float algo, float timbre, float lc, float lm, int shape, float note);
  void render(int n);
private:
  struct Impl; std::unique_ptr<Impl> p;
};

}  // namespace mi
}  // namespace euclid
