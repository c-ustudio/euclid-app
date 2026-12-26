// MIDI out and in: Euclid's notes and CC lanes to a SEQTRAK (or anything) over USB or Bluetooth, its clock out,
// and following a clock, Start/Stop and CCs coming in. The audio thread hands what it schedules to a MIDI thread
// through a lock-free queue; that thread sends each message when it's due (and the clock ticks), so MIDI keeps time
// within a millisecond or so without the audio thread ever waiting on a device.
#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <vector>

class MidiOut : private juce::Thread, private juce::MidiInputCallback {
public:
  MidiOut();
  ~MidiOut() override;

  // ----- settings (message thread) -----
  enum Mode { Off = 0, Notes = 1, NotesClock = 2 };
  std::atomic<int> mode{ Off };
  std::atomic<bool> phoneSound{ true };      // play Euclid's own sound as well
  std::atomic<bool> followClock{ false };    // take tempo, Start and Stop from a clock coming in
  std::atomic<double> latencyMs{ 0 };        // the device sounds this much later than the phone: MIDI goes out this early (-100..250, as the web app)
  std::atomic<double> clockOffsetMs{ 0 };    // following a clock: play this much later (+) or earlier (-) than its ticks (-100..100)
  std::atomic<int> voiceCap{ 8 };            // notes held at once per channel (the harmony's cap)
  juce::StringArray outputs() const;         // the names of the devices sending to now
  juce::StringArray inputs() const;
  void setOutput(const juce::MidiDeviceInfo& d, bool on);
  void setInput(const juce::MidiDeviceInfo& d, bool on);
  bool isOutputOn(const juce::String& id) const;
  bool isInputOn(const juce::String& id) const;
  void save(juce::PropertiesFile& p) const;
  void load(juce::PropertiesFile& p);
  void reconnect();                          // open what was chosen before, when it's around (devices come and go)

  // ----- from the audio thread: no locks, no allocation -----
  // a note (seconds from now), its length; a CC; transport
  void note(int ch, int note, int vel, double inSec, double lenSec);
  void cc(int ch, int cc, int value, double inSec, bool force);
  void start(double inSec, double bpm);
  void stop();
  void tempo(double bpm){ bpm_ = bpm; }
  void now(juce::uint8 a, juce::uint8 b, juce::uint8 c){ if (mode.load() != Off) push({ juce::Time::getMillisecondCounterHiRes(), { a, b, c }, 3 }); }   // a key played through

  // ----- coming in, for the app to act on (the message thread polls these) -----
  std::atomic<double> inBpm{ 0 };            // the incoming clock's tempo, 0 if none
  // following a clock: ticks, Start, Continue, Stop and song position as they came in, for the audio thread
  struct ClockEv { int type = 0, value = 0; double ms = 0; };   // type: 0xF8 tick, 0xFA, 0xFB, 0xFC, 0xF2 (value: sixteenths)
  bool popClock(ClockEv& e);
  void injectClock(const ClockEv& e){ pushClock(e); }   // tests: as if it came in
  std::atomic<int> inStart{ 0 }, inStop{ 0 };   // counts: Start and Stop seen
  std::function<void(int cc, int value)> onCc;  // called on the MIDI input thread
  void heard(const juce::MidiMessage& m){ handleIncomingMidiMessage(nullptr, m); }   // (as if a device had sent it: the checks)
  std::function<void()> onAny;                  // (there too) anything at all but "I'm still here", and a clock nobody follows
  // a key on a keyboard (vel 0: let go), on the MIDI input thread; notes Euclid sent and that come straight back
  // (a device echoing its input) are left out
  std::function<void(int ch, int note, int vel, double ms)> onNote;
  int keyChannel = 0;                        // 0 any, else 1-16
  std::function<void(const juce::uint8* b, int n, double ms)> tap;   // tests: everything sent, as it's sent

private:
  struct Ev { double t; juce::uint8 b[3]; int n; };
  static constexpr int Q = 4096;
  juce::AbstractFifo fifo_{ Q };
  std::array<Ev, Q> q_;
  void push(const Ev& e);
  void run() override;
  void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override;
  void sendNow(const juce::uint8* b, int n);
  void panic();

  mutable juce::CriticalSection lock_;
  std::vector<std::unique_ptr<juce::MidiOutput>> outs_;
  std::vector<std::unique_ptr<juce::MidiInput>> ins_;
  juce::StringArray wantOut_, wantIn_;       // by name, so a device that comes back is found again
  std::vector<Ev> pending_;                  // the MIDI thread's own
  std::map<int, std::vector<double>> held_;  // channel -> note-off times (the voice cap)
  std::map<int, std::pair<int, double>> ccLast_;   // ch*128+cc -> value, when
  std::atomic<double> bpm_{ 120 };
  std::atomic<double> clockStart_{ -1 };     // ms; -1: not running
  double nextTick_ = -1;
  // clock in
  double lastTick_ = 0; double tickAvg_ = 0; int ticks_ = 0;
  juce::AbstractFifo clkFifo_{ 1024 }; std::array<ClockEv, 1024> clk_{};
  void pushClock(const ClockEv& e);
  // what was sent, for telling an echo from a key (ch*128+note -> when, the last 8)
  juce::SpinLock sentLock_; std::array<std::array<double, 8>, 2048> sent_{}; std::array<int, 2048> sentN_{};
  bool isEcho(int ch, int note, double ms);
};
