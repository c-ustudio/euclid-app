// What a ring plays on the main thread in the web app (src/js/20-audio.js trigger(), src/js/21-kits.js):
// kit and recorded samples, the acid kit's 303-style line and the dub kit's chord stabs, each built from
// Web Audio pieces (wa.h) exactly as the web app builds them, with its choke (a new hit cuts the last one off).
#pragma once
#include "euclid/wa.h"
#include <memory>
#include <string>
#include <vector>

namespace euclid {

class RingVoices {
public:
  explicit RingVoices(double sampleRate);
  // a kit sound: plain (rate, amp), or with its start (kst) or length (kdc) moved, through a short envelope
  void kit(std::shared_ptr<const wa::Buffer> b, double time, double rate, double amp, double kst, double kdc);
  // your own sound: only the trimmed part (s0..en seconds), with tiny fades; choke: each new hit cuts the last
  void custom(std::shared_ptr<const wa::Buffer> b, double time, double rate, double amp, double s0, double en, double kst, double kdc, bool choke, double grp);
  // the acid line: a sawtooth into a resonant low-pass; fromF > 0 slides from the last note
  void acid(double time, double f, double fromF, bool acc, double lvl, double dur, double grp);
  // a dub chord stab: two detuned saws per note into a swept low-pass; bend and wobble 0..1
  void dub(double time, const std::vector<int>& notes, double vel, double level, double bend, double wobble, double bpm, double grp);
  // the acid kit's live line on the Blip ring (acidVoice): a written note, or the kit's own pattern by step gs
  void acidHit(double time, int64_t gs, bool written, int note, int vel, bool hasVel, int pitch, double bpm, double grp);
  // the dub kit's stabs (chordVoice): the role's chord by step (notes empty), or one harmony note at a level
  void dubHit(double time, int64_t gs, const std::vector<int>* notes, int vel, bool hasVel, int pitch, double level, double bend, double wobble, double bpm, double grp);
  void render(float* mono, int n, int64_t frame);     // adds into mono
  int active() const { return (int)v_.size(); }
private:
  struct Voice {
    virtual ~Voice() = default;
    int kind = 0;
    wa::Param cut{ 1 }; bool hasCut = false;
    virtual double next(double t) = 0;
    virtual bool done(double t) const = 0;
    virtual void stop(double t) = 0;
  };
  struct KitV; struct CustomV; struct AcidV; struct DubV;
  double sr_;
  std::vector<std::unique_ptr<Voice>> v_;                 // sounding
  std::vector<std::unique_ptr<Voice>> free_[4];           // ready to reuse, by kind: made up front, so a note never allocates
  template <class V> V* take(int kind);
  // chokeInto: the voices of the last hit (one group: a chord or a strum doesn't cut itself)
  double grp_ = -1e300; std::vector<Voice*> group_;
  int64_t acidLast_ = -1000; double acidFreq_ = 0;
  void choke(Voice* v, double time, double grp);
  void forget(Voice* v);
};

// trigger()'s sound paths for a ring that plays samples (not a synth): which voice, at what rate and level
struct SampleRing {
  int index = 0;                                  // its place among the rings (the fourth, index 3, is the kit's special voice)
  bool custom = false;                            // your own recording rather than the kit's sound
  std::shared_ptr<const wa::Buffer> buffer;       // the sound
  double start = 0, end = 0;                      // trims (seconds), custom only
  bool choke = false;                             // custom, and a song kit's own sounds for rings 5 to 8: a new hit cuts the last
  bool own = false;                               // one of those
  int pitch = 0;                                  // the ring's pitch, semitones
  bool noteRole = false;                          // role "note"
};
struct TrigEv { bool has = true; int note = 60, vel = 100; double gain = 1; bool pitched = false; };
// kpt (semitones), kdc, kst: the k.* routes now; kit: "default", "acid", "dub", ...; chordBend, chordWobble 0..1
void triggerSample(RingVoices& V, const SampleRing& t, const std::string& kit, double time, const TrigEv& ev, int64_t gs, double grp,
                   double kpt, double kdc, double kst, double bpm, double chordBend, double chordWobble);

}  // namespace euclid
