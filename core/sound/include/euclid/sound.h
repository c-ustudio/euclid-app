// Euclid's sound engine: everything the web app plays, for a phone or a plugin.
//   Sound S(sampleRate, kitsDir);
//   S.loadPattern(json, engine);          // the rings' sounds, inserts, levels, sends, kit, delay, reverb, Beads
//   engine.run(until, notes, ccs);  for (auto& n : notes) S.play(n, engine);
//   S.process(L, R, frames, engine);      // in 128-frame render quanta, like Web Audio
// Each ring: its sound (a kit or recorded sample, Plaits, Braids or Beads) -> its rack (three inserts, level, pan,
// the delay, reverb and Beads sends) -> the master bus. Modulation (the ring's routes into s.*, x1..x3.*, a.*, k.*)
// runs where the sound is made, as in the web app.
#pragma once
#include "euclid/core.h"
#include "euclid/synth.h"
#include "euclid/sound_procs.h"
#include "euclid/voices.h"
#include "euclid/master.h"
#include "euclid/plaits_data.h"
#include "euclid/scope.h"
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace euclid {

struct LiveState;

// a ring's synth settings, as the web app keeps them (t.syn): Braids, Plaits or Beads
struct SynthSettings {
  std::string k = "braids";   // "braids", "plaits", "beads"
  double m = 0, ti = 0.4, co = 0.4, sh = 0.3, ha = 0.5, mo = 0.5, pd = 0.5, pc = 0.5, fa = 0, ta = 0, ma = 0, ax = 0; int oc = 0; bool hd = false;
  int bt = 6, rt = 6, aa = 0, ad = 7, af = 0, at = 0, ac = 0, dr = 0, sg = 0; bool av = false, fl = false; int sd = 0;   // Braids' menu
  double tm = 0.5, sz = 0.45, sp = 0.5, dn = 0.5, dw = 1, rv = 0.25, tr = 0, zr = 0, hr = 0, pr = 0; int q = 3, gm = 0; bool fz = false;   // Beads
  std::array<std::string, 3> dx; std::string terrain, wavetable;   // Plaits' user data, as ids (euclid/plaits_data.h); "" = its own
};
struct RingSound {
  bool hasSyn = false; SynthSettings syn;
  std::array<InsSlot, 3> ins; std::array<bool, 3> insOn{ { false, false, false } };
  double vol = 1, pan = 0, dly = 0, rev = 0, bds = 0; int pitch = 0; bool choke = false;
  // DUCK: ring dkBy's hits push this one down by dk (0 off, 1 to silence), and it comes back in about duckMs(dkBack). The hits
  // count when that ring is muted, or quiet because another is solo, too: a kick nobody hears can still make a bass breathe
  int dkBy = 0; double dk = 0, dkBack = 0.35;
  static double duckTau(double back){ return 0.03 + back * back * 0.55; }        // seconds
  static int duckMs(double back){ return (int)(duckTau(back) * 3000 + 0.5); }    // what a screen shows: 95% of the way back
  bool custom = false; std::shared_ptr<const wa::Buffer> buffer; double start = 0, end = 0;   // your own sound
  std::string bzRaw;                    // the synth settings as loaded (saving writes what the web app's loader keeps of them)
};

// an insert as the web app makes a new one (insNew): the kind's panel at its defaults ("filter", "drive", "crush",
// "delay", "beads", "rings", "warps"; anything else: an empty slot)
InsSlot insNew(const std::string& kind);
// one ring's synth and inserts on their own, as a saved pattern has them ({ "bz", "in" }), and back with the loader's
// ranges (false: there's no synth in it; the ring is as it was)
std::string soundJson(const RingSound& r);
bool readSound(const std::string& json, RingSound& r);
// a note of a synth ring as Sound::play starts it: every knob and the envelope (its time, pitch and length are the caller's);
// Grains' panel
SynthNote synthNote(const SynthSettings& s, double vel);
void grainsNote(const SynthSettings& s, Knobs& k);
bool kitKnown(const std::string& name);   // one of the web app's kits ("default", "808", ... "dub")

using KitBufs = std::array<std::shared_ptr<const wa::Buffer>, 8>;
bool songKit(const std::string& name);   // made for the songs: up to eight sounds
class Sound {
public:
  // kits from somewhere other than a folder (an app's bundled data): name, slot 0..3, rate 44100 or 48000 -> buffer
  using KitLoader = std::function<bool(const std::string& name, int slot, int rate, wa::Buffer& out)>;
  Sound(double sampleRate, const std::string& kitsDir);
  Sound(double sampleRate, KitLoader loader);
  ~Sound();
  double sampleRate() const { return sr_; }
  std::vector<RingSound> rings;
  std::string kit = "default"; double chordBend = 0, chordWobble = 0;
  Master master;
  // the sound side of a saved pattern (tracks[].bz, in, v, p, d, rv, bd, pn, ck; mix.kit, fx, bfx, bend, wobble)
  bool loadPattern(const std::string& json, const Engine& E);
  // the whole pattern as the web app saves it: the engine's part (Engine::savePattern) and the sound's
  std::string savePattern(const Engine& E) const;
  // what of it is saved, copied (in no time: a lock can be held for it, and the text, which takes far longer, written without one)
  struct Kept { std::vector<RingSound> rings; std::string kit; FxSettings fx; BeadsFxSettings bfx; double chordBend = 0, chordWobble = 0; };
  Kept kept() const { return { rings, kit, master.fx, master.bfx, chordBend, chordWobble }; }
  static std::string patternText(const Engine& E, const Kept& K);
  void setKit(const std::string& name);
  // a pattern's sound worked out ahead, off the audio thread (kits loaded), so a Song part or a queued pattern can
  // take over on the bar it lands, under what's still ringing. adopt() swaps it in (P gets the old settings back, to
  // be freed elsewhere); a new reverb size is the caller's to build (Master::makeReverb, swapReverb)
  struct Rings;
  struct Part {
    std::vector<RingSound> rings; std::string kit; KitBufs kitBufs;
    double chordBend = 0, chordWobble = 0; FxSettings fx; BeadsFxSettings bfx; bool ok = false;
    std::shared_ptr<Rings> ready;           // its rings, made (after adopt(): what it had, to be freed elsewhere)
  };
  static Part preparePart(const std::string& json, const Engine& E, double sampleRate, const KitLoader& loader, const std::string& kitsDir = {});
  void adopt(Part& P, const Engine& E);
  void setDx7Pack(std::vector<uint8_t> bytes){ dx7Pack_ = std::move(bytes); }   // dx7.bin: the DX7 cartridges "r:..." ids name
  // the files "u:KEY" ids name (.syx banks, wavetables, terrains); then sync() sends what changed
  void setUserData(std::shared_ptr<const UserDataStore> s);
  void setCustom(int ring, std::shared_ptr<const wa::Buffer> b, double start = 0, double end = 0);
  void sync(const Engine& E);                    // after any change to rings[], or to the engine's rings or routes
  // Another engine for a ring while it plays. Making one is far too slow for the audio thread, and the one it had would
  // stop dead. A Spare is one of each, made ahead on any thread; a ring that has it changes engine at once: what was
  // sounding fades in its own time (a third of a second at most), and its engine waits there for the ring to come back.
  // Without one (a pattern that lands, the plugin) the ring as it was plays out beside the new one: playOut()
  struct Spare {
    double sr = 0; std::unique_ptr<SynthProc> plaits, braids; std::unique_ptr<BeadsProc> beads;
    std::array<std::string, 24> ud;                 // the user data this Plaits has
    std::unique_ptr<SynthProc> over; std::unique_ptr<BeadsProc> overBeads;   // one too many (the ring came with its own): freed with the rest
    ~Spare();
    bool whole() const { return plaits && braids && beads; }
  };
  static std::unique_ptr<Spare> makeSpare(double sampleRate);
  // into ring i (null: out of it); the one it had comes back, to be kept or freed elsewhere. Then sync()
  std::unique_ptr<Spare> swapSpare(int ring, std::unique_ptr<Spare> s);
  bool hasSpare(int ring) const;
  bool spareQuiet(int ring) const;               // nothing of the ring's other engines still sounds
  // the inserts of another sound for ring i, made ahead (FxChain::make) and swapped in under what it had; what comes back is
  // to be freed off the audio thread. Then rings[i]'s inserts and sync(). fxFaded(): the last one to go, once it's gone
  std::unique_ptr<FxChain> swapFx(int ring, std::unique_ptr<FxChain> c);
  std::unique_ptr<FxChain> fxFaded(int ring);
  void play(const NoteEvent& e, const Engine& E);   // trigger(): a note from the sequencer
  void stop(double at);                          // Stop: synths let go, Beads fades
  // one block of audio (any length; worked through in 128-frame quanta); the engine gives the clock and the hands
  void process(float* L, float* R, int n, const Engine& E);
  int64_t frame() const { return frame_; }
  void continueFrom(const Sound& o){ frame_ = o.frame_; }   // a new Sound taking over another's clock (a host swapping patterns)
  double now() const { return frame_ / sr_; }
  uint32_t plays = 0;                               // how many notes were asked for so far (a host that lets the sound rest wakes it by this)
  double level(int ring) const;                  // fol:N, 0..1
  // each ring's own output, and the effects' returns, exactly as they go into the mix: for an export, a file each (null:
  // nothing). ring -1: the delay, -2: the reverb, -3: Beads. Their sum x MIX is what the DJ filter and the compressor get
  struct Taps { virtual ~Taps() = default; virtual void out(int ring, const float* L, const float* R, int n) = 0; };
  static constexpr float MIX = 0.85f;
  Taps* taps = nullptr;
  // what each ring sounds like, for a screen (set by the host; null: nothing kept)
  ScopeTap* scope = nullptr;
  // the sample a ring plays (its own, or the kit's; null for a synth, or a kit that plays live voices), and the part
  // of it that plays (seconds; end 0: to the end)
  std::shared_ptr<const wa::Buffer> sampleOf(int ring, double* start = nullptr, double* end = nullptr) const;
  // a kit has four sounds, rings 5 to 8 play them again; a song's kit (songKit) may have some of its own for those
  bool ownKitSound(int ring) const { return ring >= 4 && ring < 8 && kitBufs_[(size_t)ring]; }
  std::shared_ptr<const wa::Buffer> kitSample(int ring) const { return ring < 0 ? nullptr : ownKitSound(ring) ? kitBufs_[(size_t)ring] : kitBufs_[(size_t)(ring % 4)]; }   // the kit's, whatever the ring plays now
  void live(LiveState& s) const;                 // the sound's part of the live view: each ring's level and LFOs at s.time
private:
  struct RT;
  std::vector<uint8_t> dx7Pack_; std::shared_ptr<const UserDataStore> ud_;
  double sr_; std::string kitsDir_; KitLoader loader_; int64_t frame_ = 0; unsigned masterHad_ = 0;
  std::vector<std::unique_ptr<RT>> rt_, gone_;      // gone_: rings just taken away, on their way out (freed at a later sync)
  static constexpr int GONE = 1024;
  void playOut(size_t ring, std::unique_ptr<RT>* ready = nullptr);
  KitBufs kitBufs_;
  void quantum(float* L, float* R, const Engine& E);
  void duck(size_t ring, const Engine& E, int Q);
  void modsToAll(const Engine& E);
};

// The Drone and Live starting points (the web app's buildDrone, buildLive), built on the pattern E and S hold now as
// the web app builds them on the one it has: the rings it keeps or adds, a fresh key (Drone) and progression seed
// from rnd (the web app's Math.random), the Turing and Life loops from E's run dice (E.start(seed) first for a
// repeatable one), then saved and loaded again like any saved pattern. Returns that saved pattern (Sound::savePattern)
std::string buildDrone(Engine& E, Sound& S, const Rand& rnd);
std::string buildLive(Engine& E, Sound& S, const Rand& rnd);
// the demos: a genre each, built from Euclid's own parts with the macros already routed (demoNames: what there is;
// buildDemo: "" for a name it doesn't know)
std::vector<std::string> demoNames();
// the evolving patches: each built around one generator (Order to chaos, the drum maps, Stochastic with Deja vu, Life,
// Turing) and changing as it plays, all in one layout (rings 1-4 drums, 5 bass, 6 chords, 7 lead, 8 texture); buildDemo
// builds them too
std::vector<std::string> patchNames();
std::string buildDemo(const std::string& name, Engine& E, Sound& S, const Rand& rnd);

}  // namespace euclid
