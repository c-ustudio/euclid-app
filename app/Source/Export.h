// A pattern or the whole song as files: the finished mix, a file per ring (and one each for the delay and the reverb), and the
// notes as MIDI, all from one run, so they line up to the sample. Not in real time: as fast as the phone can.
//
// Everything it needs is copied first (App::exportSource, on the message thread), so playing and editing go on untouched. Then
// it runs in a thread of its own. The run is the last one played, from its start: the same dice, so generative rings do what
// you heard. (Edits since then count.)
#pragma once
#include <JuceHeader.h>
#include "euclid/sound.h"
#include <array>
#include <atomic>

struct ExportSpec {
  bool song = false;                     // the whole song, once through; otherwise the pattern, this many bars
  int bars = 8;
  bool loop = true;                      // cut to the bar, what still rings at the end wrapped round to the start: it repeats without a seam. Otherwise it rings out
  bool mix = true, rings = false, midi = true;
};

struct ExportSource {
  bool piece = false;                    // the song is this pattern's own (its parts and sections), not one of saved patterns
  euclid::Engine E; std::string json, kit; std::vector<euclid::RingSound> rings; euclid::FxSettings fx; double dj = 0, sr = 48000;
  uint32_t seed = 0; bool keep = false; juce::String name;
  struct Own { std::shared_ptr<const euclid::wa::Buffer> buf; double start = 0, end = 0; }; std::vector<Own> own; std::array<int, 8> aside{};   // your own sounds, ring by ring: they stay through a song's parts, but on the rings (a bit each) a saved pattern plays its own on
  std::array<std::string, 8> slots; std::vector<std::string> ringNames;
  double seconds = 0; int tracks = 0;    // about how long it is, and how many rings and effects can sound (App::exportPlan): is there room for it?
  std::vector<uint8_t> dx7; std::shared_ptr<const euclid::UserDataStore> ud; euclid::Sound::KitLoader loader;
};

class Exporter : public juce::Thread {
public:
  Exporter(std::unique_ptr<ExportSource> s, ExportSpec spec, juce::File folder);
  ~Exporter() override { stopThread(10000); }
  void run() override;                   // startThread(juce::Thread::Priority::low); cancel: signalThreadShouldExit()
  // any thread
  std::atomic<float> progress{ 0 };      // 0..1
  std::atomic<bool> done{ false };
  bool seen = false;                     // (the page's) it has shown what came of it
  // once done
  juce::String error;                    // "" when it worked
  juce::Array<juce::File> files;         // what it wrote, the mix first
  double seconds = 0, bpm = 120; int bars = 0;   // how long it is; its first tempo; how many bars (a song with a chance in it can end sooner than was thought)
  static int songBars(const euclid::Engine& E, const std::array<std::string, 8>& slots);   // 0: no song to export
  static inline juce::int64 roomForTests = -1;   // tests: as if this were what's left on the disk
private:
  std::unique_ptr<ExportSource> s_; ExportSpec spec_; juce::File folder_;
};

// Files as one zip, to share. WAVs hardly get smaller, so they go in as they are: it takes no longer than copying them, and no
// memory. A thread of its own; when it doesn't work, there's no zip left behind
class ZipMaker : public juce::Thread {
public:
  ZipMaker(juce::Array<juce::File> in, juce::File out) : Thread("Euclid zip"), in_(std::move(in)), out_(std::move(out)) {}
  ~ZipMaker() override { stopThread(10000); }
  void run() override;
  const juce::Array<juce::File>& in() const { return in_; }
  const juce::File& out() const { return out_; }
  std::atomic<float> progress{ 0 };
  std::atomic<bool> done{ false };
  juce::String error;                    // once done: "" when it worked
private:
  juce::Array<juce::File> in_; juce::File out_;
};
