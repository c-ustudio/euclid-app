// A ring's sound as you shape it, M8-style: the wave held still on its note, its spectrum (the note's harmonics marked),
// or XY (the wave against itself a quarter cycle on); a sample ring's sample, the part that plays lit. Tap it for the
// next view; hold it while stopped and the ring plays again and again, so you can turn its knobs with the other hand.
// It reads the sound through a callback each frame (the host's scope tap), so it knows nothing of the app.
//
// Opened up (the app's Wave view) it's the sound itself, large, to put your fingers on: one moment of the wave, two turns of
// it, over the whole note from left to right, with time as a square root so the strike has room; or a sample, whole. What a
// finger does there goes out through callbacks, and what it did comes back in Opened.
#pragma once
#include <JuceHeader.h>
#include <complex>
#include <optional>
#include <vector>

namespace eui {

namespace scope {
void fft(std::vector<std::complex<float>>& a);                 // radix 2, in place (a power of two long)
juce::String noteOfHz(float hz);                               // "A4"
// where to look so a wave stands still: from a peak of its cycle, a whole number of cycles at least minLen samples
// long (pitched), or from a rising zero (not); within the last n samples of b. false: no pitch to hold to
bool hold(const float* b, int n, double rate, float hz, double minLen, double& t0, double& win);
// a sample's peaks over bins, in dB (0..1 over 48 dB down from its loudest)
std::vector<float> peaks(const float* data, size_t n, int bins);
// two turns of a note's wave from the turn nearest t seconds in (hz: its pitch), as n points about as high as a picture
// however loud it is (-1.1..1.1). Where that turn begins, in seconds; -1: the note doesn't last that long
double turns(const float* x, size_t len, double rate, double hz, double t, float* w, int n);
}

class ScopeView : public juce::Component {
public:
  ScopeView();
  std::function<int(int ring, float* out, int n, float& hz)> readWave;   // the latest n samples of a ring, oldest first; and its note's pitch
  std::function<bool()> isPlaying;
  std::function<void()> onHear;          // held while stopped: play the ring once (again every so often)
  std::function<void(int mode)> onMode;  // tapped: the view it's now on
  double rate = 48000; int ring = 0; juce::Colour colour{ 0xff86EB98 };
  struct Sample { std::vector<float> peaks; double dur = 0, start = 0, end = 0; };
  Sample sample;                         // a sample ring's sample (empty for a synth)
  int mode = 0;                          // 0 the wave (a sample ring: the sample), 1 spectrum, 2 XY
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void frame();                          // read the sound and repaint (a vblank calls it; snapshots call it by hand)

  // ----- opened up -----
  static constexpr int TURN = 256, COLS = 128;
  struct Opened {
    bool on = false, has = false;        // has: there's a wave to show yet
    std::array<float, TURN> wave{};      // the moment, two turns, -1.1 to 1.1
    std::array<float, COLS> loud{}, bright{}; double span = 2.4, at = 0, end = 0;   // the note: how loud (0..1), how bright (octaves over it); the moment shown; when it's over (seconds)
    bool holds = true, ends = true, trims = false;   // a finger can hold the wave (not: a drag is two controls); its end can be dragged; the sample's ends
    juce::String across, up, words;      // those two controls; what's written under the wave
    int head = 52;                       // left free at the top, for the host's keys
    int foot = 0, left = 0;              // and at the foot: the note goes over it (or, left > 0, beside it, from there on: a wide, low screen)
  } opened;
  void show();                           // opened has changed
  void settle();                         // at the end of any motion (snapshots, tests)
  std::function<void()> onFrame;                                       // before each frame's drawing
  std::function<void()> onHold;                                        // a finger's come down on the wave
  std::function<void(const std::vector<juce::Point<float>>&)> onPull;  // it moved: each finger, across the two turns (0..1) and up (-1.1..1.1)
  std::function<void(float dx, float dy)> onDrag;                      // no wave to hold: how far it's gone, in pixels, up +
  std::function<void(double secs)> onMoment, onEnd;                    // a moment of the note touched; its end dragged there
  std::function<void(int which, double secs)> onTrim;                  // the sample's start (0) or end (1) dragged there
  std::function<void(bool keep)> onDone;                               // the last finger's gone (not keep: it was taken away)
  std::function<void()> onTap;                                         // the wave tapped
  bool busy() const { return moved_; }                                 // a drag is under way
  void cancel();                                                       // let go of everything, as it was
  static void cancelTouch(int index = -1);                             // the system took this finger away (-1: all of them)
  juce::Rectangle<float> waveArea() const, noteArea() const;           // where they are
  float xOf(double secs) const; double secsAt(float x) const;          // along the note, or along the sample
  void mouseDrag(const juce::MouseEvent&) override;
  ~ScopeView() override;
private:
  enum class Grip { None, Wave, Moment, End, From, To };
  struct Hand { std::optional<juce::MouseInputSource> source; Grip grip = Grip::None; juce::Point<float> from, at; bool moved = false; };
  std::array<Hand, 5> hands_; bool moved_ = false, stale_ = true, stirred_ = false, wasLow_ = false; std::array<float, TURN> drawn_{}; bool drew_ = false;
  void paintOpened(juce::Graphics&); void openedDown(const juce::MouseEvent&); void openedUp(const juce::MouseEvent&);
  void pulled();
  bool low() const;                                                    // a finger on the wave whose mark reaches the note
  Hand* hand(const juce::MouseInputSource& s){ for (auto& h : hands_) if (h.grip != Grip::None && *h.source == s) return &h; return nullptr; }

  juce::VBlankAttachment vb_;
  std::vector<float> buf_, held_; float hz_ = 0, heldHz_ = 0; double heldAt_ = -10, downAt_ = -10, heardAt_ = -10; bool down_ = false;
};

}  // namespace eui
