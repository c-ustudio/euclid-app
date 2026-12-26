// Ableton Link: share tempo, the bar and Start/Stop with Bitwig, Live or other apps on the same Wi-Fi.
// (Link itself is GPL v2+; fine for your own builds; a store release needs Ableton's licence or a GPL app.)
// EUCLID_LINK=0 leaves it out, for the store: none of its code, its switch isn't in MIDI, and it isn't in About
// (app/android/store.py sets it). LinkSync is still here then, always off, so nothing else needs to know.
#pragma once
#ifndef EUCLID_LINK
 #define EUCLID_LINK 1
#endif
#include <cstdint>
#include <memory>

class LinkSync {
public:
  LinkSync();
  ~LinkSync();
  void enable(bool on);                       // message thread
  bool enabled() const;
  int peers() const;
  int64_t micros() const;                     // Link's clock now

  // the audio thread (realtime-safe)
  struct State { double tempo = 120, beat = 0; bool playing = false; };
  State at(int64_t us) const;                 // tempo and beat (quantum 4) at Link time us
  void setTempo(double bpm, int64_t us);
  int64_t nextBar(int64_t us) const;          // the Link time of the first bar line after us
  // start/stop shared with the others
  void setPlaying(bool playing, int64_t us);
  bool sessionPlaying() const;
private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
