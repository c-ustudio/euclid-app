// Turning the engine's notes into MIDI a host can send, and following a host's transport.
//  - MidiWriter: note-offs, the voice cap per channel and CC thinning, the way the web app sends MIDI
//    (midiNoteOut / ccSendTo in src/js/40-midi.js).
//  - HostClock: run the engine against a DAW's playhead, one audio block at a time, and hand back
//    sample-accurate MIDI. Handles tempo changes, starting mid-song, loops and jumps.
#pragma once
#include "euclid/core.h"
#include <deque>
#include <map>

namespace euclid {

// one MIDI message, at a position in sixteenth steps of the engine's run
struct MidiMsg { double atStep = 0; uint8_t b[3] = {0, 0, 0}; int len = 3; int ring = -1; };

class MidiWriter {
public:
  int voiceCap = 8;                      // notes held at once per channel (the Harmony's Voices)
  // a note: on now, off after the step's gate (all of it less 4 ms) or half the step; at least 10 ms
  void note(const NoteEvent& e, double stepDur, std::vector<MidiMsg>& out);
  // a CC: rounded, a repeat of the same value dropped, at most one per 15 ms per lane unless forced (a step lock)
  void cc(const CcEvent& e, double stepDur, std::vector<MidiMsg>& out);
  void reset(){ live_.clear(); ccState_.clear(); }
private:
  std::map<int, std::vector<double>> live_;              // channel -> note-off times (steps)
  struct CcState { int v; double atSec; };
  std::map<int, CcState> ccState_;                        // ch*128+cc
};

class LiveBus;

class HostClock {
public:
  explicit HostClock(Engine& e) : E(e) {}
  LiveBus* live = nullptr;              // set: every step and note the engine makes goes to the live view too (live.h)
  // the engine's clock at a host position (sixteenths), for the live view's "heard now"; false: not running, or
  // further back than the engine remembers
  bool engineTime(double hostStep, double& t) const;
  enum class OnJump { Restart, KeepGoing };
  OnJump onJump = OnJump::Restart;      // Restart: a position always plays the same (the seed is kept); KeepGoing: the run carries on
  uint32_t seed = 1;                    // the run's dice; a host can keep it or draw a new one per play
  double lookaheadSteps = 3.0;          // the engine works this far ahead: swing, groove and Timing can move a slow ring's note up to ~2.5 sixteenths early

  struct Out { int sample; uint8_t b[3]; int len; };
  // one audio block: is the host playing, where does the block start (quarter notes), tempo, block length, sample rate
  void process(bool playing, double ppqStart, double bpm, int numSamples, double sampleRate, std::vector<Out>& out);
  // stop everything now (transport stopped, plugin bypassed)
  void allNotesOff(std::vector<Out>& out, int sample = 0);

  bool running() const { return running_; }
  double stepOffset() const { return offset_; }    // host step = engine step + offset

private:
  Engine& E;
  MidiWriter W;
  bool running_ = false;
  double offset_ = 0;                   // host sixteenth = engine step + offset_
  double expectPpq_ = -1;               // where the next block should start if nothing jumped
  double dropBefore_ = -1e300;          // after a (re)start: notes the run made for before that point stay silent
  std::vector<MidiMsg> pending_;        // waiting for their block, sorted by atStep
  std::map<int, int> held_;             // (ch<<7|note) -> count of note-ons not yet off, for a clean stop
  void startAt(double hostStep, std::vector<Out>& out, int sample);
  void schedule(double untilEngineStep);
};

}  // namespace euclid
