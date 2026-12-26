// What's playing, sent as OSC (to TouchDesigner, or anything listening on the network), each thing as it's heard.
// One number per address on the port (an OSC In CHOP makes each a channel); text on port + 1 (an OSC In DAT).
//   /euclid/ring/N/hit      velocity 0..1 as each hit is heard, back to 0 after 50 ms (a gate; N from 1)
//   /euclid/ring/N/count    hits heard so far (it goes up by one each hit: two hits in one frame still show)
//   /euclid/ring/N/note     the last hit's MIDI note     /euclid/ring/N/step  its step
//   /euclid/ring/N/level    its sound, 0..1              /euclid/ring/N/lfo1, /lfo2  its LFOs, -1..1
//   /euclid/ring/N/pos      the step heard now, with how far through it    /euclid/ring/N/phase  0..1 round the ring
//   /euclid/ring/N/len      its steps                    /euclid/ring/N/mute  1 when not heard
//   /euclid/beat            the beat heard (fractional)  /euclid/phase  0..1 through the beat   /euclid/bar
//   /euclid/step            the global sixteenth         /euclid/bpm    /euclid/playing  1 or 0
//   /euclid/macro/1..4      0..1    /euclid/x, /euclid/y  the XY pad    /euclid/arc
//   /euclid/deja            Deja vu, how much            /euclid/deja/bar  which bar of its loop (-1 off)
//   /euclid/chord/root      semitones over C             /euclid/chord/size  how many notes
// On port + 1: /euclid/hit (ring note velocity duration, a row each in a DAT), /euclid/chord/name,
// /euclid/ring/N/name, /euclid/pattern (when they change, and every few seconds for a listener that joined late).
// Continuous values go about 60 times a second, in one bundle; hits, steps and chords go the moment they're heard
// (lead: that much earlier, to make up for the network and the visuals' own frame). A broadcast address works
// (192.168.1.255: every machine on the network).
#pragma once
#include <JuceHeader.h>
#include "euclid/live.h"
#include <atomic>
#include <mutex>

namespace eui {

class OscOut : private juce::Thread {
public:
  explicit OscOut(euclid::LiveBus& bus);
  ~OscOut() override;
  // on: where to (an address on the network, a port; text goes to port + 1); off: nothing sent
  bool start(const juce::String& host, int port, double leadMs = 0);
  void stop();
  bool running() const { return on_.load(); }
  juce::String target() const;
  // names that aren't in the live view (the rings', the pattern's): sent on the text port when they change
  void setNames(const juce::StringArray& rings, const juce::String& pattern);
  uint32_t sent() const { return sent_.load(); }     // messages sent (a screen can show it's alive)
private:
  euclid::LiveBus& bus_;
  juce::OSCSender num_, txt_;
  std::atomic<bool> on_{ false }; std::atomic<uint32_t> sent_{ 0 };
  juce::String host_; int port_ = 9000; double lead_ = 0;
  mutable std::mutex m_; juce::StringArray names_, sentNames_; juce::String pattern_, sentPattern_, sentChord_;
  int sub_ = -1;
  double gateOff_[euclid::MAX_RINGS] = {}; float count_[euclid::MAX_RINGS] = {};
  void run() override;
  void send(juce::OSCBundle& b, const juce::String& addr, float v);
};

}  // namespace eui
