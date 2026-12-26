// The sounds the SOUND key offers: this ring's kit, and seven to start from, each a ready setting of the engines there are.
// They're chosen by what they sound like. The engines go by Euclid's own names wherever they're shown (whose work they
// are is in About, Credits.cpp); what's saved keeps the ids it always had.
#pragma once
#include "App.h"
#include <optional>

namespace sounds {

constexpr int N = 8;                                  // 0: the ring's kit
const char* name(int k);
euclid::SynthSettings settings(int k);                // 1 .. 7
int which(const euclid::RingSound& s);                // the one it is now, whatever its knobs say; -1: another
// ring t and its sound s given sound k. notes: about where the ring's notes are (a MIDI note, before its sound's own octave
// and pitch): the sound goes to its register by octaves. A drum's note means nothing to it, so a ring that was a drum
// gets the key's root instead
void give(const euclid::Engine& E, euclid::Ring& t, euclid::RingSound& s, int k, double notes);
double middle(const std::vector<euclid::NoteEvent>& notes, double otherwise);

// what a sideways drag on the key changes: a synth's timbre (a grain's size), a kit's pitch
double mainOf(const euclid::RingSound& s);
void nudge(euclid::RingSound& s, int d);
juce::String value(const euclid::RingSound& s);       // "Pluck 54%", "Kit +3"

// Euclid's own names for the engines ("plaits", "braids", "beads", as they're saved) and their models
juce::String engine(const std::string& k);
const juce::StringArray& models(const std::string& k);
juce::String model(const euclid::SynthSettings& s);   // the sound's name if it's one of the seven, else its model's

// how a sound goes, small: the loudest it gets from one moment to the next, up and down, 0 to 1 (in dB, so a tail shows)
struct Shape { std::vector<float> up, down; bool empty() const { return up.empty(); } };
Shape shape(const float* x, size_t n, int bins = 72);
Shape play(const euclid::RingSound& s, int note, double sampleRate, std::vector<uint8_t> dx7 = {}, std::shared_ptr<const euclid::UserDataStore> yours = {});   // a sound, played (with these DX7 banks and files of yours): slow, off the message thread
Shape play(int k, double sampleRate);                 // starting sound k
void prepare(juce::ThreadPool& pool, double sampleRate);   // all of them, once, in the background ...
const Shape& ready(int k);                            // ... and how sound k goes (nothing yet: empty)
void draw(juce::Graphics& g, juce::Rectangle<float> a, juce::Colour ink, const Shape& s);

// ----- a sound opened up: what the glass draws in the Wave view, and what a finger on the wave asks for -----
bool same(const euclid::SynthSettings& a, const euclid::SynthSettings& b);

// one voice of each engine, its own: a note of a synth as its ring plays it (the engine and Euclid's envelope, before the
// ring's effects and routes). The same settings are the same wave every time. One thread at a time
class Voice {
public:
  static constexpr double RATE = 48000;
  void data(std::vector<uint8_t> dx7, std::shared_ptr<const euclid::UserDataStore> files);
  void play(const euclid::SynthSettings& s, int note, double secs, std::vector<float>& x, bool untilOver = false);   // (untilOver: no further than it's heard)
  uint32_t dice = 0x21;                               // (what noise it draws: always the same, but for the tests)
private:
  std::unique_ptr<euclid::SynthProc> tone_, wave_; std::vector<uint8_t> dx7_; std::shared_ptr<const euclid::UserDataStore> files_; std::array<std::string, 24> ud_;
};

constexpr double SPAN = 2.4;                          // how much of a note there's room for, in seconds, drawn as a square root of the time
constexpr int COLS = 128, TURN = 256;                 // the note's columns; the points of two turns of its wave
struct Note {
  euclid::SynthSettings of; int note = 48; double hz = 131;
  std::vector<float> x;                               // at Voice::RATE
  std::array<float, COLS> loud{}, bright{};           // each column: how loud (0 to 1), and how bright (octaves over the note)
  double end = 0;                                     // when it's over (a hundredth of its loudest), in seconds
  float colour = 0, length = 0;                       // for its name: where its middle is (octaves over the note), how long it sounds
};
std::shared_ptr<const Note> open(Voice& v, const euclid::SynthSettings& s, int note);
juce::String called(const Note& n);                   // a name made from what it is: "Warm short wire"

// Pulling the wave: which Tone, Shape (and Body) bring this moment of it closest to the fingers? Forty-four sounds near by
// first, then small steps from the best of them at every move, so it follows without jumping
struct Finger { float u = 0, y = 0; };                // across the two turns (0 to 1), and up (-1.1 to 1.1)
class Pull {
public:
  static constexpr int NEAR = 44, STEPS = 14;
  void begin(const euclid::SynthSettings& s, int note, double t);
  bool ready() const { return near_.size() >= (size_t)NEAR; }
  void prepare(Voice& v);                             // one more of the forty-four
  void move(Voice& v, const std::vector<Finger>& at);  // the fingers are here now ...
  bool refine(Voice& v);                              // ... one of the small steps towards them (false: no better)
  bool done() const { return i_ >= STEPS; }
  void step(Voice& v, const std::vector<Finger>& at){ while (!ready()) prepare(v); move(v, at); while (!done()) refine(v); }
  const euclid::SynthSettings& now() const { return now_; }
  const std::array<float, TURN>& wave() const { return w_; }
  static float miss(const std::array<float, TURN>& w, const std::vector<Finger>& at);   // how far it passes from the fingers (squared)
private:
  using W = std::array<float, TURN>; using At = std::array<double, 3>;
  struct Near { At a; W w; };
  euclid::SynthSettings s0_, now_; At a0_{}, at_{}; int note_ = 48, n_ = 3; double t_ = 0; W w_{}; bool have_ = false;
  std::vector<Near> near_; std::vector<float> buf_; uint32_t dice_ = 1;
  std::vector<Finger> to_; At from_{}; double best_ = 0; int i_ = STEPS;
  double far(const At& a, const At& b) const { double s = 0; for (int k = 0; k < n_; k++) s += (a[(size_t)k] - b[(size_t)k]) * (a[(size_t)k] - b[(size_t)k]); return s; }
  bool take(const At& a, const W& w);
  float rnd(){ dice_ ^= dice_ << 13; dice_ ^= dice_ >> 17; dice_ ^= dice_ << 5; return (float)(dice_ & 0xffffff) / (float)0xffffff; }
  At around(const At& a, double r);
  W slice(Voice& v, const At& a);
};
// all of it on a thread of its own, never the audio's: ask, and look every frame for what's come. The newest question is the
// one that counts. First a finger's; then the note of the sound there is now; then what may be asked next (the forty-four
// sounds near it, how long it is at each Length)
class Lab : private juce::Thread {
public:
  Lab(); ~Lab() override;
  void files(std::vector<uint8_t> dx7, std::shared_ptr<const euclid::UserDataStore> yours);
  void look(const euclid::SynthSettings& s, int note);            // ... opened up:
  std::shared_ptr<const Note> seen() const;
  void near(const euclid::SynthSettings& s, int note, double t);  // a pull may begin here
  void pull(const std::vector<Finger>& at);                       // the fingers are here; none: they've gone
  struct Got { euclid::SynthSettings s; std::array<float, TURN> w{}; };
  bool got(Got& g);                                                // a new answer (each once)
  static constexpr int LENGTHS = 9;
  struct Ends { euclid::SynthSettings of; int note = 0; std::array<double, LENGTHS> at{}; };   // when it's over, Length 0 to 1
  void lengths(const euclid::SynthSettings& s, int note);
  std::shared_ptr<const Ends> ends() const;
  bool idle() const;                                               // (tests: everything asked for has come)
  std::atomic<int> moves{ 0 };                                     // answers so far
private:
  void run() override;
  mutable juce::CriticalSection m_; juce::WaitableEvent go_;
  struct Ask { euclid::SynthSettings s; int note = 48; double t = 0; };
  std::optional<Ask> look_, near_, ends_; std::vector<Finger> at_; int atN_ = 0; bool busy_ = false, fresh_ = false; Got got_;
  std::shared_ptr<const Note> note_; std::shared_ptr<const Ends> len_;
  bool filesNew_ = false; std::vector<uint8_t> dx7_; std::shared_ptr<const euclid::UserDataStore> yours_;
};
double euclid::SynthSettings::* lengthOf(const euclid::SynthSettings& s);   // what Length is on this engine (Grains: none)

// ----- your own sounds: up to eight, each a file in the app's folder. The synth and its effects, and whether its notes cut
// each other off; not the ring's Level, Pan or sends -----
struct Saved {
  bool used = false; juce::String name; euclid::RingSound s; double at = 60;   // at: about where its notes were
  std::string bare;                                   // what it is, to know it by
  struct Pic { Shape shape; std::atomic<bool> done{ false }; }; std::shared_ptr<Pic> pic;   // (worked out in the background)
  const Shape& picture() const;
};
void readMine(const juce::File& folder, juce::ThreadPool& pool);
const Saved& mine(int k);
int mineFree();                                       // the first empty place; -1: all eight are taken
int mineOf(const euclid::RingSound& s);               // which of them this is, in whatever octave; -1: none
bool keepMine(int k, const juce::String& name, const euclid::RingSound& s, double at);   // (false: it couldn't be written, and nothing's changed)
bool renameMine(int k, const juce::String& name);
juce::String takeMine(int k);                         // out of its place: its file's text, to put it back with (empty: it couldn't go)
bool putMine(int k, const juce::String& text);        // back in its place, or if that's taken the first empty one
int mineChanged();                                    // counts every change to them
void giveMine(const euclid::Engine& E, euclid::Ring& t, euclid::RingSound& s, int k, double notes);   // as give
// has it a steady wave to hold? Noise hasn't: there (and on Grains) a drag is two controls instead
bool pulls(const euclid::SynthSettings& s);

}  // namespace sounds
