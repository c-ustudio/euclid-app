// The app's model: Euclid's engine and sound engine on the audio device, what the screens show (a snapshot taken
// 30 times a second), the selected ring, undo, recording, and the presets.
#pragma once
#include <JuceHeader.h>
#include "euclid/core.h"
#include "euclid/sound.h"
#include "euclid/live.h"
#include "Midi.h"
#include "LinkSync.h"
#include "Export.h"
#include "SafetyLimiter.h"
#include "Moves.h"
#include "Whole.h"
#include <array>
#include <map>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace eui { class OscOut; }
using euclid::Engine;
using euclid::Sound;

enum class Lane { Hits, Velocity, Chance, Repeat, Gate, Timbre, LaneA, LaneB };

struct RingView {
  juce::String name, info, mode;
  int n = 16, hits = 0; euclid::Mode m = euclid::Mode::Euclid;
  std::array<bool, euclid::STEPS_MAX> hit{};
  std::array<float, euclid::STEPS_MAX> lane{};   // the selected lane's values, 0..1 (-1: unset)
  int pos = -1;                                  // the step playing now, or -1
  bool mute = false, solo = false, hushed = false, syn = false, roll = false;
  float level = 0;
  std::vector<eui::Move> moves; uint64_t movesOf = 0;   // what moves it, the strongest first (WhatMoves.h); made again when that number changes
};
struct View {
  std::vector<RingView> rings;
  double bpm = 120; bool playing = false; int bar = 0;
  juce::String chord, nextChord, key, pattern;
  double arc = 0; bool arcOn = false; int arcLen = 32;
  bool flow = false, frozen = false, fill = false, evolve = false, rec = false;
  int evolveBars = 4, evolveWaits = 0, evolvedRing = -1; uint32_t evolves = 0;   // Evolve: how often, what it waits for (Engine::evolveWaits), the ring it changed last and how many so far
  double dejaVu = 0; int dejaLen = 4;
  std::array<float, 4> macro{}; float x = 0.5f, y = 0.5f; double dj = 0;
  bool scene[2] = { false, false }; int activeScene = -1, pendingScene = -1;
  double pieceAt = 0; int pieceNext = -1;           // how far into its section the song is, in 16ths, as it's heard; the section it jumps to on the bar
  int parts = 1, part = 0, pendingPart = -1; bool pieceOn = false; int pieceRow = -1, pieceBar = 0, sections = 1, pieceBars = 8, playedBars = 0, pieceTime = 0, pieceComes = -1;   // the song's parts, and where it is (row -1: it doesn't lead now); which of its times; what comes after it, once that's decided (Engine::pieceComes)
  std::array<int, euclid::MAX_RINGS> on{}, wants{}; std::array<euclid::ByItself, euclid::MAX_RINGS> self{}; bool mixed = false;   // LIVE: the part each ring's block is from, what it waits for (Engine::waitsFor); not all as the part has it
  int maxN = 16; float cpu = 0; double recSecs = 0; int randomDepth = 0;
  bool songOn = false; int songRow = -1, songBar = 0, songParts = 0, pendingSlot = -1, curSlot = -1;
  int transpose = 0, rollRate = 1; bool runKept = false; uint32_t runSeed = 0;
};

// a ring's own step j: does it play there? (what an answering ring plays isn't its own)
inline bool stepOn(const euclid::Ring& t, int j){
  if (j < 0 || j >= t.n || t.mode == euclid::Mode::Reply) return false;
  return t.mode == euclid::Mode::Euclid ? j < (int)t.pat.size() && t.pat[(size_t)j] : t.mode == euclid::Mode::Grid ? t.cells[(size_t)j].on : j < (int)t.sq.size() && t.sq[(size_t)j].on;
}
// anything on screen that follows the engine: pull() runs with the engine locked, tick() after, on the message thread
struct Watcher {
  virtual ~Watcher() = default;
  virtual void pull(const Engine&, const Sound&) {}
  virtual void tick() {}
};

// How much room the sound has, in ms: a longer way from the finger to the ear, and less to run dry on. Android gives a quick stream to its own speaker and to a
// cable, and none to Bluetooth (patch-juce.sh, the sixth). 22 ms are the 1024 samples of before. Automatic starts there and takes more when it runs dry; Short and Long stay as they are
enum class Room { Auto, Short, Long };
constexpr int NEAR_MS[3] = { 22, 12, 60 }, FAR_MS[3] = { 120, 80, 240 };

// The phone ran out of sound while something was heard: is it time to ask for more room, and how? Three times within two seconds is enough
// to ask; then half a second to see whether it helped. While the stream has room left it just uses more of it (nobody hears that). When it
// has none, it's opened again with more, twice at the most until the sound goes another way out.
struct SoundRoom {
  enum Ask { Nothing, More, Reopen };
  static constexpr int DRY = 3, REOPENS = 2;
  Ask ran(int dry, int frames, double sr, bool roomLeft){
    since_ += frames / sr; if (wait_ > 0) wait_ -= frames / sr;
    if (since_ > 2){ since_ = 0; dry_ = 0; }
    if (wait_ > 0) return Nothing;
    dry_ += dry; if (dry_ < DRY) return Nothing;
    dry_ = 0; since_ = 0; wait_ = 0.5;
    if (roomLeft) return More;
    if (reopened_ >= REOPENS) return Nothing;
    reopened_++; wait_ = 3; return Reopen;   // (opening takes a moment, and what it misses meanwhile says nothing)
  }
  void anotherWayOut(){ since_ = 0; dry_ = 0; wait_ = 1; reopened_ = 0; }
private:
  double since_ = 0, wait_ = 1; int dry_ = 0, reopened_ = 0;
};
#if JUCE_ANDROID
namespace juce { struct EuclidStream { static std::atomic<int> nearMs, farMs, wanted, roomy, more, size, capacity, burst, quick, device, opened; }; }   // (patch-juce.sh, the sixth: juce_Oboe_android.cpp)
#endif

class App : public juce::AudioIODeviceCallback, private juce::Timer {
public:
  App();
  ~App() override;
  static App& get();
  static bool alive();                            // (Android may have a word for us as Euclid opens or closes)

  // ----- audio, MIDI, settings -----
  juce::AudioDeviceManager devices;
  MidiOut midi;
  LinkSync link;
  std::atomic<bool> linkOn{ false };
  void setLink(bool on);
  std::unique_ptr<juce::PropertiesFile> props;
  void saveSettings();
  void startAudio();
  double renderOffline(double seconds, std::vector<float>* left = nullptr);            // no device (tests, snapshots): run the clock and the sound

  // ----- what the screens show -----
  bool showMoves = true; void setShowMoves(bool on);   // MENU, "Show what moves": the cables, links, beads and dots on the rings and the rows (the controls keep their marks and names)
  euclid::LiveState heard;                        // the live view as of the last refresh: where the marks on the controls are
  // the live view: what is heard now, written each audio block, and every hit and step as it comes (live.h).
  // Any thread reads it without the lock: live.read(state), or subscribe() for a queue of its own
  euclid::LiveBus live;
  double heardNow();                              // the engine's time being heard now (Keep that keeps what was heard by then)
  View view;
  int sel = 0;                                    // the selected ring
  Lane lane = Lane::Hits;
  void watch(Watcher* w){ watchers.push_back(w); }
  void unwatch(Watcher* w){ watchers.erase(std::remove(watchers.begin(), watchers.end(), w), watchers.end()); }
  void refresh();                                 // take a new snapshot now (after an edit)
  void select(int i);

  // ----- a keyboard coming in: 0 off, 1 plays the selected ring (and records into it with recKeys), 2 transposes -----
  std::atomic<int> keyMode{ 0 };
  std::atomic<bool> recKeys{ false };
  void setRecKeys(bool on);
  int transpose() const { return transpose_; }
  void keysUi();                                  // (the timer's; tests call it)
  void timerTick(){ timerCallback(); }            // (tests)
  const Engine* engineForTests() const { return E_.get(); }   // (nothing else running)

  // ----- changing things: f runs with the engine locked; the rings' sounds follow (Sound::sync) -----
  void edit(const std::function<void(Engine&, Sound&)>& f, bool undoable = true, bool plays = true);   // plays: it may change what a ring plays (its part keeps that as done by hand); not where a ring or the song goes
  const euclid::ScopeTap& scope() const { return scope_; }   // no lock: the audio thread writes it, a screen draws from it
  void read(const std::function<void(const Engine&, const Sound&)>& f){ const juce::SpinLock::ScopedLockType l(lock_); f(*E_, *S_); }
  // mute and solo: heard at once, never a step for Undo, and nothing that puts a ring back as it was (a step undone, a tile or a wave let go)
  // takes them back with it: an S held while a fader moves would come back on its own
  void quiet(const std::function<void(std::vector<euclid::Ring>&)>& f);
  // AUTOMATE lit: a hand on a control writes what it does in the block, while it plays (core.h: motion; Widgets.h: Writes)
  bool recMoves = false; int moveBars = 4;        // how long a new line is
  void gesture();                                 // a drag starts: one undo step for all of it
  bool canUndo() const { return !undo_.empty(); }
  int undoDepth() const { return (int)undo_.size(); }
  bool removeMine(int k);                         // one of your own eight sounds: one undo step
  void undo();

  // ----- hearing a change to one ring before keeping it (a key's tiles, its sideways drag) -----
  // beginPreview copies the ring (its Ring and its RingSound). What happens to it after that is only heard: no undo
  // step, no autosave, and an undo step somebody else makes meanwhile has the copy in it. Then keepPreview makes it all
  // one undo step (false: there was nothing to keep), or cancelPreview puts the copy back. Another pattern landing
  // meanwhile (a load, a queued pattern, a Song part, a scene) ends it, and nothing is put back into that one
  bool beginPreview(int ring);
  // The ring going to another block (LIVE, a section) ends it too: its sound is as it was again, and the block it left has nothing of it
  bool previewing() const { return preview_.on && preview_.gen == patternGen_.load() && !tryGone_.load(); }
  void hear(const euclid::Ring& t);               // this in the ring's place, from the next step on
  // the ring as it was, with this done to it. as: a sound whose effects it brings (made out here, and faded in over the
  // ones there); none: the ring's own
  void hearEdit(const std::function<void(Engine&, Sound&)>& f, const euclid::RingSound* as = nullptr);
  uint32_t previewId() const { return previewId_; }   // which try this is: another one began, and the last is over
  bool keepPreview();
  void cancelPreview();
  // ring i can now go to any engine at once, without a click (Sound::Spare, made ahead in the background). For a while
  void readySound(int i);
  bool spareMade() const { return spareState_.load() == 2; }   // (tests)
  uint32_t loads() const { return loads_.load(); }             // counts the patterns opened, or landed from a slot: not the parts of one
  uint32_t patternGen() const { return patternGen_.load(); }   // counts the patterns that took over from another
  // what ring i would be with each of these generators, as setMode makes it: worked out on a copy, so the run's dice and
  // the sound are left alone. Hearing one of these is hearing exactly what was drawn
  static constexpr int GENS = 8;
  std::array<euclid::Ring, GENS> withGenerators(int i, const std::array<euclid::Mode, GENS>& modes);
  // what a ring plays, step by step: how loud (0: nothing). An answering ring: a bar of what it answers
  struct Picture { int n = 0; std::array<float, euclid::STEPS_MAX> v{}; };
  static Picture picture(const Engine& E, const euclid::Ring& t, int bar = 0);
  // what ring i would play next, were it each of these rings instead: two bars from the next step on, worked out on
  // copies of the engine as it is now (its run, its chords, its dice), so it's what would really be heard. A ring with
  // nothing to play in it: on every beat, to see what it would be (beats)
  struct Ahead { static constexpr int STEPS = 32; std::vector<euclid::NoteEvent> notes; int from = 0; bool beats = false; };
  std::vector<Ahead> ahead(int i, const std::vector<euclid::Ring>& as);
  // a step tapped on or off. A hit put into a ring whose generator gives none: it's yours by hand from then on
  static void tapStep(Engine& E, int ring, int step);
  bool keepRing(int i);                           // Keep that, one ring: what it just played becomes its steps (false: nothing heard yet)

  // ----- transport and the rest -----
  bool playing() const { return playing_; }
  void setUnseen(bool u){ unseen_ = u; if (!u) wake(); }   // nothing of it on the glass: playing or not, the screens twice a second
  void setAway(bool off){ away_ = off; if (!off){ unseen_ = false; wake(); } }   // off the screen (another app in front, or the screen dark): stopped and silent, the sound may rest
  // nobody there: stopped, silent and not touched for STILL_AFTER ms, it rests on the screen too. The light round the triangle comes to a stand, and then nothing is drawn
  void touched(){ touchedAt_ = juce::Time::getMillisecondCounter(); still_ = false; }   // any thread: a finger, a note, a clock, a change
  void wake(){ touched(); eui::asleep = eui::calm = false; }                          // (the message thread: seen in the very next frame)
  bool still() const { return still_; }
  void makeSoundAgain(){ const juce::SpinLock::ScopedLockType l(lock_); makeSound(sr_); }   // (the checks: its clock from the start)
  int stillAfter = STILL_AFTER;                   // (the checks don't wait that long)
  static constexpr int STILL_AFTER = 10000;
  bool resting() const { return resting_; }
  void play();
  void stop();
  void setReverbSize(double size);
  void toggle(){ playing_ ? stop() : play(); }
  // ----- the phone's sound, shared with calls, alarms and other apps (Android's audio focus) -----
  // asked for at PLAY and given back a little after STOP; not while only MIDI goes out. A no changes nothing: Euclid plays anyway
  enum class Taken { Away,                        // a call, an alarm: silent while it lasts. Everything runs on, so it comes back in time with itself
                     Gone,                        // another app's music: as if STOP was pressed
                     Back };
  void soundTaken(Taken t);                       // Android's word on it (a short sound, a message's, isn't even passed on: nothing dips)
  bool hushed() const { return hush_.load(); }
  juce::StringArray presets() const;
  static juce::StringArray demos();              // two whole songs, then a genre each: the core's built fresh, ours from files (Resources/presets)
  static inline juce::File patternsForTests;     // patterns of our own that aren't in the app (app/tests/patterns): the desktop checks play them
  // the web app's rhythm presets (the first four rings, as Euclid rings) and Generative (a new one each time)
  static juce::StringArray rhythms();
  void applyRhythm(int i);
  void loadGenerative();
  void loadPreset(const juce::String& name);       // Drone and Live built fresh each time, as the web app's
  void randomAll();                               // Random under the wheel: every ring (hand-made Grid rings left alone)
  void randomRing(int i);                         // a ring's New pattern / steps / loop / seed (by its mode)
  void rerollChord(int c);                        // a looped progression: draw that chord again
  void newProgression();
  std::vector<juce::String> chordNames(int n);    // the progression's first n chords, as the Harmony tab names them
  // the chords from the one playing at bar `bar` on: each with the bar it starts on and how many bars it lasts, up to n
  struct ChordAt { juce::String name; int bar = 0, bars = 1, idx = -1; };   // idx: its place in a looped progression (-1: not looped)
  void hearChord(int bar);                        // the chord at that bar, once, on a synth ring
  std::vector<ChordAt> chordsAhead(int bar, int n);
  // aside: the rings that play the pattern's own sound though there's a recording of yours for them (a bit each, see samples_)
  static constexpr int ALL_ASIDE = 0xff;          // a demo, a built-in pattern: as it was made
  void loadPattern(const juce::String& json, const juce::String& name, int aside = 0);
  void sayNoRoom(const juce::String& title, const juce::String& what);   // a full phone, in words
  static constexpr juce::int64 REC_ROOM = 30000000;   // a take ends by itself with this much room left (a minute is 17 MB), so that its file is whole
  void toggleRec();                               // what you hear to a WAV, and the notes to a .mid beside it, lined up; starts Play
  bool recording() const { return rec_ != nullptr; }
  static inline int REC_MAX = 600, REC_SAY = 30;      // seconds (the checks have shorter ones): a take ends by itself then, and says so this long before
  static int recLeft(const View& v){ const int left = REC_MAX - (int)v.recSecs; return v.rec && left <= REC_SAY ? juce::jmax(0, left) : -1; }   // to show, counting down (-1: nothing to say yet)
  static juce::String recTime(const View& v){ const int left = recLeft(v), s = left >= 0 ? left : (int)v.recSecs; return juce::String(left >= 0 ? "-" : "") + juce::String(s / 60) + ":" + juce::String(s % 60).paddedLeft('0', 2); }   // "4:05", and in the last half minute what's left: "-0:29"
  bool takeFull = false;                          // the last take ended by itself at ten minutes
  void audition(int ring);                        // stopped: hear the ring's sound once (after changing it)
  void audition(int ring, const Ahead& a);        // ... or the first hit of what it would play
  void setKitNamed(const std::string& kit);       // the Dub kit brings its echo, room and sends
  // the XY pad's axes, as the web app's: one of these, or a MIDI CC number (0..127) sent to xyRing's channel
  enum { XY_TENSION = -1, XY_COLOUR = -2, XY_FILTER = -3, XY_ECHO = -4, XY_GROOVE = -5, XY_SWING = -6, XY_TIMBRE = -7, XY_COLOR = -8, XY_MAP = -9 };
  int xyX = XY_FILTER, xyY = XY_TENSION, xyRing = 0;
  void xyMove(double x, double y);
  void setXyAxes(int x, int y, int ring);
  juce::String xyAxisName(int axis) const;
  // a run's seed: keep it and Play replays this run from the top (saved with the pattern)
  uint32_t runSeed() const { return runSeed_; }
  void keepRun(bool on);
  void resetTranspose();
  void setRollRate(int r);
  static juce::File takesDir();                   // Documents/Euclid, or the app's own where that isn't writable
  juce::File lastRecording;

  // ----- your patterns: kept as you go (autosave), eight slots, files the web app opens -----
  static constexpr int SLOTS = 8;
  juce::File dataDir() const;
  juce::String currentJson();                     // the pattern as it is now, in the web app's format
  juce::String patternName() const { return patternName_; }
  bool saveSlot(int i, const juce::String& name);   // false: no room for it
  bool loadSlot(int i);
  void clearSlot(int i);
  void renameSlot(int i, const juce::String& name);
  juce::String slotName(int i) const { return i >= 0 && i < SLOTS ? slotNames_[(size_t)i] : juce::String(); }
  bool slotUsed(int i) const { return slotName(i).isNotEmpty(); }
  int curSlot = -1;
  juce::File exportFile();                        // the pattern now, written as a .json for sharing (none: it couldn't be written whole)
  // the pattern or the song as files (Export.h): everything it needs, copied; then one that's running, into a folder of its own
  // in Documents/Euclid (or the app's, where that isn't writable). Its progress and its files are there to read; null: stop it, or let it go
  std::unique_ptr<ExportSource> exportSource();
  bool canExportSong();
  std::unique_ptr<Exporter> exporter;
  juce::ScopedMessageBox noRoom_;
  Exporter* startExport(const ExportSpec& spec, juce::File folder = {});
  // what that would make, to say before it's made. Files: with a file per ring, the most there can be (one that never sounds gets none)
  juce::String songsWay(int bars, bool made);          // a song that goes its own way: what an export of it is, in a line ("": it goes the same way each time)
  struct ExportPlan { int bars = 0, files = 0, tracks = 0; bool most = false; double seconds = 0, bytes = 0; };
  ExportPlan exportPlan(const ExportSpec& spec);
  ExportSpec exportChoice() const; void setExportChoice(const ExportSpec&);   // the choices, as they were left (kept)
  // what's been made: one or two files are shared as they are, more as one zip, which is made first (true: it's being made; then ask again)
  std::unique_ptr<ZipMaker> zip;
  bool shareExport();
  void shareTake();                               // the last take, its notes with it
  juce::uint32 takeSaved = 0;                     // when it was (Time::getMillisecondCounter; 0: none yet)
  static juce::String placeOf(const juce::File& folder);   // "Documents/Euclid/Soft drill"
  juce::String shareLink();                       // the pattern as a link the web app opens (#s=...)
  bool openLink(const juce::String& text);        // a link from the web app (or this): false if it isn't one
  bool importText(const juce::String& text, const juce::String& fallbackName);
  void autosave();
  void keepNow(){ if (dirty_) autosave(); }   // leaving the screen, or closing: Android may end Euclid before the timer gets to it

  // ----- all of it in one file (Everything.cpp): the pattern that's open, the slots, the song, MINE, and what they need -----
  struct Everything {
    using Files = std::map<juce::String, juce::MemoryBlock>;   // the app's own files, by their names in its folder
    bool ok = false; juce::String why;            // not ok: why not, to show
    Files files; int patterns = 0, sounds = 0, recordings = 0; bool song = false;
    int slot = -1, roll = 1; bool evolve = false; double dj = 0;
    bool empty() const { return !patterns && !sounds && !recordings && !song; }
    juce::String what() const;                    // "6 patterns, a set and 3 sounds in MINE"
  };
  struct Added { Everything::Files files; int patterns = 0, already = 0, noRoom = 0, sounds = 0, noRoomSounds = 0; bool song = false; };
  juce::String everything();                      // what the file says
  juce::File everythingFile();                    // the file, to share (none: it couldn't be written)
  Everything readEverything(const juce::String& json) const;   // read and checked whole; nothing changes
  Everything hereNow() const;                     // what there is here to replace
  Added besides(const Everything& e, const Everything::Files& here) const;   // what opening it beside what's here would make
  juce::String openEverything(const Everything& e, bool replace);   // beside what's here, or in its place; what to say then
  void readAgain(bool samples = true);            // the slots, the song, MINE and your files, from the app's folder (samples: the rings' own too)
  bool addRing();
  bool removeRing();
  void queueSlot(int i);                          // playing: the pattern changes on the next bar (again: it doesn't); stopped: now

  // ----- Song: saved patterns one after another, each for some bars, each in its own key (the web app's). Each part
  // changes on the bar line, its own sound with it, under what's still ringing -----
  euclid::Song song();
  void setSong(const euclid::Song& s, bool keep = true);   // kept (song.json, as the web app keeps it); on or off: from the top

  // ----- your own Plaits data: a DX7 bank (.syx), a wavetable (.wav), a terrain (a picture), as the web app loads them -----
  struct UserFile { juce::String key, kind, name; };   // kind: "dx", "wt", "tr"; a pattern names it "u:" + key
  juce::Array<UserFile> userFiles(const juce::String& kind) const;
  int userFileCount() const { return userFiles_.size(); }
  juce::String loadUserFile(int ring, int slot, const juce::URL& url);   // slot 0..2 DX7 banks, 3 wavetable, 4 terrain; "" when it worked

  // ----- your own sound on a ring, instead of its kit sound: kept with the app, ring by ring (as the web app keeps them) -----
  juce::String loadSample(int ring, const juce::URL& url);   // "" when it worked, else what went wrong
  void clearSample(int ring);
  bool sampleAside(int ring) const { return ring >= 0 && ring < 8 && samples_[(size_t)ring].buf && ((aside_ >> ring) & 1); }   // there's one, but this pattern came with its own sound
  void takeSample(int ring);                      // that one on the ring after all
  // hold to record: the mic into a ring (asks for the mic the first time); report gets what went wrong, if anything
  void startMicRec(int ring, std::function<void(const juce::String&)> report);
  juce::String stopMicRec();                      // "" when the ring has its recording
  bool micRecording() const { return micOn_.load(); }
  // MIDI timing: measure with the mic how much later the device sounds, and send MIDI that much early
  void latencyTest(std::function<void(const juce::String&)> report);
  juce::String sampleName(int ring) const { return ring >= 0 && ring < 8 && onRing(ring) ? samples_[(size_t)ring].name : juce::String(); }
  juce::String sampleKept(int ring) const { return sampleAside(ring) ? samples_[(size_t)ring].name : juce::String(); }
  double sampleLength(int ring) const { return ring >= 0 && ring < 8 && onRing(ring) ? samples_[(size_t)ring].buf->duration() : 0.0; }
  void randomize();
  void randomBack();                              // the last shake taken back; none left since Evolve was turned on: how it was then (that one's a step for Undo)
  void setEvolve(int bars);                       // a change every so many bars, rings made by hand too (0: off)
  void scene(int i, bool capture);                // the two pads of before: part A and part B
  // ----- parts and the song made of them (Engine has the words for it). What changes the song can be undone; going from part to part is playing -----
  int newPart();                                  // +: a copy of the part that plays, and it's the one that plays now (-1: there are sixteen)
  void goPart(int i); bool partBack(int i); int copyPart(int i); bool deletePart(int i);
  int newPartAt(int section);                     // a new part, a copy of what that section plays, and it plays that one now (-1: there are sixteen)
  euclid::Piece piece();
  void setSection(int i, const euclid::Section& s, bool undoable = true); int addSection(int at, const euclid::Section& s); void moveSection(int from, int to, bool undoable = true); bool deleteSection(int i);
  void setPieceLoop(bool loop); void playPiece(bool on, int from = 0); bool keepPlayed();   // (keepPlayed: false, nothing's been played yet)
  // LIVE (Engine::launch): a ring on a part's block, or silent; the song lets go and nothing changes; and when it all lands: 0 the beat, 1 the bar, 2 four bars (a setting)
  void launch(int ring, int what); void dice(); void together(); void takeOver(); void setLaunchOn(int k); int launchOn() const;
  bool hasPiece();                                // more of a song than eight bars of one part
  double sampleRate() const { return sr_; }
  juce::ThreadPool& background(){ return work_; } // slow things, made ahead
  std::shared_ptr<const euclid::UserDataStore> userData() const { return ud_; }   // your files for the Tone models (another one once a file's loaded)
  static std::vector<uint8_t> cartridges();       // the DX7 sounds that come with it

  // ----- OSC out: what's playing, to TouchDesigner or anything listening on the network (OscOut.h). Kept on or off,
  // with the address, port and lead (ms early: the network's and the visuals' own delay made up) -----
  bool setOsc(bool on, const juce::String& host = {}, int port = 9000, int leadMs = 30);   // false: that address won't do
  bool oscOn() const;
  juce::String oscHost() const;
  int oscPort() const;
  int oscLead() const;
  uint32_t oscSent() const;                       // messages sent so far (the dialog shows it's alive)

  // names the web app uses
  static juce::String ringName(int i, const euclid::Ring& t, const Sound& S);   // the user's name for it, or ours
  static juce::String ownName(int i, const euclid::Ring& t, const Sound& S);    // ours: the first four by their place, the others by what's heard on them
  static juce::String kitName(int i, const std::string& kit, bool own);         // the kit's sound on that ring (own: the kit has one for it alone; else one of the four again)
  void renameRing(int i, const juce::String& name); // (empty, or ours: ours again) one Undo
  juce::String soundName(int i);                  // what sounds on it: your recording's name, or its model's; none for the kit
  static juce::String modeWord(euclid::Mode m);
  static juce::String srcName(const std::string& id, const Engine& E, const Sound* S = nullptr);
  static juce::String destName(const std::string& id);

  // where the sound goes and how much room it has there (MENU, Audio settings: AudioPage). A choice is heard at once and kept
  void setWayOut(const juce::String& key);        // one of phone::ways() by its key ("": Automatic, as Android sends it)
  void setRoom(Room r);
  juce::String wayOut() const { return way_; } Room room() const { return roomIs_; }
  struct SoundNow { juce::String where; int ms = 0; bool quick = true; bool grown = false; };   // where it goes now, the room it has, and whether that's more than it began with
  SoundNow soundNow() const;
  void waysChanged(){ waysAt_ = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter()); }   // (Android's: earbuds came or went)

  // juce::AudioIODeviceCallback
  void audioDeviceIOCallbackWithContext(const float* const* in, int nIn, float* const* out, int nOut, int n,
                                        const juce::AudioIODeviceCallbackContext&) override;
  void audioDeviceAboutToStart(juce::AudioIODevice* d) override;
  void audioDeviceStopped() override { device_ = nullptr; }
  std::vector<float>* intoLimiter = nullptr;      // (the checks: what the limiter was given, left and right by turns)
  // the times the phone ran out of sound while something was sounding, since the app opened (or since the count was set back to 0)
  int dropouts() const { return dropouts_; }
  void clearDropouts(){ dropouts_ = 0; }
  void countDropouts(int sinceStart){ if (sinceStart < 0) return; if (sinceStart < xruns_) xruns_ = 0; dropouts_ += sinceStart - xruns_; xruns_ = sinceStart; }   // (the device counts from 0 each time it starts)

private:
  std::unique_ptr<eui::OscOut> osc_;              // (after live: goes first)
  int oscLead_ = 30;
  void timerCallback() override;
  void pullView();
  void makeSound(double sr);
  void process(float* L, float* R, int n);
  struct Snap { std::vector<euclid::Ring> rings; std::vector<euclid::RingSound> snd; euclid::Harmony harm; double bpm = 120; std::string kit; Engine::PartsKept parts;
                std::string whole; juce::String name; int slot = -1, aside = 0;   // whole: a pattern load undone by loading what was there
                juce::String mine; int mineAt = -1; };   // mine: one of your own sounds, removed from this place; nothing else changed
  Snap snap() const;                              // (a ring being previewed: as it was before)
  Everything::Files filesHere() const;
  bool writeFiles(const Everything::Files& want, const Everything::Files& here) const;   // (false: some couldn't be written)
  void pushUndo(Snap s){ undo_.push_back(std::move(s)); if (undo_.size() > 40) undo_.erase(undo_.begin()); }
  std::atomic<bool> tryGone_{ false };   // the ring it's tried on has gone to another block (written with the engine locked)
  struct Preview { bool on = false; int ring = -1; uint32_t gen = 0, load = 0, runs = 0; euclid::Ring t; euclid::RingSound s; } preview_; uint32_t previewId_ = 0;
  std::array<bool, euclid::MAX_RINGS> fxFading_{};   // a ring whose last effects are on their way out (freed by spares)
  std::unique_ptr<euclid::FxChain> effects(int ring, const euclid::RingSound& s);   // that sound's, made ahead; none if the ring has the same ones
  std::atomic<uint32_t> patternGen_{ 0 }, loads_{ 0 };         // written with the engine locked
  std::unique_ptr<Engine> genLab_;               // withGenerators' own
  std::atomic<int> spareState_{ 0 };              // the next spare: 0 none, 1 being made (work_'s), 2 made (the message thread's again)
  std::unique_ptr<Sound::Spare> spare_; std::array<juce::uint32, euclid::MAX_RINGS> spareAt_{};   // which ring has one, since when
  void spares();                                  // (the timer's) the next one made, those not needed any more taken back

  juce::SpinLock lock_;
  std::unique_ptr<Engine> E_;
  euclid::ScopeTap scope_;                        // what each ring sounds like, for the screen (the sound writes it)
  std::unique_ptr<Sound> S_;
  double sr_ = 48000;
  std::atomic<bool> playing_{ false };
  std::vector<euclid::NoteEvent> notes_;
  std::vector<euclid::CcEvent> ccs_;
  std::vector<Watcher*> watchers;
  std::vector<Snap> undo_;
  std::string json_;                              // the pattern as loaded, to rebuild the sound at another rate
  juce::String patternName_;
  std::vector<float> scratch_;
  // recording
  juce::TimeSliceThread recThread_{ "Euclid recorder" };
  std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> rec_;
  juce::SpinLock recLock_;
  std::atomic<int64_t> recFrames_{ 0 };
  // the take's notes: logged by the audio thread (into room made beforehand), written as a .mid when it stops
  struct TakeNote { int ring, ch, note, vel; double at, dur; };
  std::vector<TakeNote> blockNotes_, takeNotes_;
  std::vector<std::pair<double, double>> takeTempos_;   // (sound time, bpm) where the tempo changed
  std::atomic<bool> recOn_{ false };
  double takeT0_ = -1, blockAt_ = 0, takeBpm_ = 0, curBpm_ = 120;   // curBpm_: the tempo, without Link's small pulls
  juce::ThreadPool work_{ 1 };                    // slow things, made ahead
  juce::String slug() const;
  void writeTakeMidi(const juce::File& wav, std::vector<TakeNote> notes, std::vector<std::pair<double, double>> tempos, double t0, double secs);
  std::atomic<float> cpu_{ 0 };
  // The rest: stopped, silent for REST_AFTER seconds, and off the screen or not touched for a while, the sound stays as it is (its clock too)
  // and costs nothing. PLAY, a note, REC, a recording, a finger or the screen coming back wakes it in the same block, where it left off
  static constexpr double REST_AFTER = 3; static constexpr float REST_UNDER = 1e-5f;   // (-100 dB)
  std::atomic<bool> unseen_{ false }, away_{ false }, still_{ false }, resting_{ false }; double silent_ = 0; uint32_t playsSeen_ = 0;
  std::atomic<juce::uint32> touchedAt_{ 0 }; int calmFor_ = 0;   // calmFor_: ticks the light has had to come to a stand
  bool anyoneThere();                             // something goes on that a screen or the sound is needed for
  struct Fingers : juce::MouseListener { App& a; explicit Fingers(App& x) : a(x) {} void mouseDown(const juce::MouseEvent&) override { a.wake(); } void mouseDrag(const juce::MouseEvent&) override { a.wake(); } void mouseUp(const juce::MouseEvent&) override { a.wake(); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override { a.wake(); } } fingers_{ *this };   // (every window's, menus and boxes too)
  SafetyLimiter limit_;
  SoundRoom room_; std::atomic<bool> roomier_{ false }; std::atomic<int> deviceHeard_{ -1 }; std::atomic<bool> roomAnew_{ false }; int deviceSeen_ = -1;   // more room for the sound where the phone runs out of it (roomForSound)
  void roomForSound(int dry, int frames);
  juce::String way_; Room roomIs_ = Room::Auto; int more_ = 0; juce::uint32 waysAt_ = 0;   // more_: how many times it was opened again with more room, on this way out
  std::atomic<uint32_t> blocks_{ 0 }; uint32_t blocksSeen_ = 0; int stoodFor_ = 0;          // the sound's own pulse: Android may leave a stream standing, or not give another one
  void startStream(); void askStream(); void openSound(); void watchSound();
  std::atomic<double> outLat_{ -1 }; double measureLatency();
  std::atomic<float> longBlock_{ 0 }, longWait_{ 0 }, longGap_{ 0 }; int driesSeen_ = 0;   // ms, since watchSound last looked: the longest a block took to make, waited for the lock, and came after the one before
  std::atomic<int> dropouts_{ 0 }, xruns_{ 0 }; int sounding_ = 0;   // sounding_: frames left of "something was just heard"
  std::array<std::atomic<int>, 128> ccIn_;
  int seenStart_ = 0, seenStop_ = 0, ticks_ = 0;
  bool playUnlocked(double at = -1, int64_t from = 0);
  void stopUnlocked();
  void followClock();
  double clockStepTime(int64_t k) const;
  struct ClockFit { bool armed = false, ok = false; int64_t pos = 0, spp = 0, n = 0; int m = 0; double a = 0, b = 0, lastWall = 0;
    std::array<double, 48> px{}, py{};
    void add(double x, double y){ if (m == 48){ std::copy(px.begin() + 1, px.end(), px.begin()); std::copy(py.begin() + 1, py.end(), py.begin()); m = 47; } px[(size_t)m] = x; py[(size_t)m] = y; m++; } } xc_;
  std::atomic<double> wallAtBlock_{ 0 }; bool wasPlaying_ = false;
  // the phone's sound (the message thread's, but for the first line)
  std::atomic<bool> hush_{ false }, cut_{ false }; std::atomic<float> level_{ 0 }; float hushG_ = 1;   // hush_: nothing to the speaker. cut_: stopped where the sound had to be made anew. hushG_: the way there, 20 ms
  enum class Focus { None, Ours, Refused, Gone } focus_ = Focus::None; juce::uint32 letGoAt_ = 0, backAt_ = 0;
  static constexpr juce::uint32 GIVE_BACK = 3000;   // ms after STOP
  bool heardHere() const { return midi.mode.load() == MidiOut::Off || midi.phoneSound.load(); }
  void askSound(bool pressed);
  bool dirty_ = false; juce::uint32 dirtyAt_ = 0;
  uint32_t runSeed_ = 0; bool loadingUndo_ = false; juce::uint32 recStopAt_ = 0;
  struct Key { int note, vel; double ms; };
  juce::AbstractFifo keyFifoA_{ 256 }, keyFifoU_{ 256 }; std::array<Key, 256> keyA_{}, keyU_{};
  std::array<int, 128> thruCh_{};                 // audio thread: the channel a key went through on, or -1
  struct Held { int ring, step; double at, rDur; };
  std::map<int, Held> held_; int chordStep_ = -1, cursor_ = 0, transpose_ = 0;
  std::atomic<int> selA_{ 0 };
  void keysAudio();
  double heardAt(double ms) const;                // the sound clock's time a key was heard (engine locked)
  std::array<juce::String, 8> slotNames_, slotJson_;
  juce::Array<UserFile> userFiles_;
  std::shared_ptr<const euclid::UserDataStore> ud_ = std::make_shared<euclid::UserDataStore>();
  void restoreUserFiles();
  std::array<Sound::Part, 8> parts_;              // each slot's sound, worked out ahead for when it lands
  std::atomic<int> landed_{ -1 };
  std::atomic<bool> rePrepare_{ false };
  double reverbSize_ = -1;
  void prepareSlot(int i);
  void prepareSlots(){ for (int i = 0; i < SLOTS; i++) prepareSlot(i); }
  void afterLanding(int k);
  void readSong();
  void readSlots();
  struct Sample { std::shared_ptr<const euclid::wa::Buffer> buf; double start = 0, end = 0; juce::String name; bool trimDirty = false; };
  std::array<Sample, 8> samples_;                 // your recordings, a ring each: they stay when the pattern changes
  int aside_ = 0; std::array<int, SLOTS> slotAside_{};   // ... but for the rings (a bit each) of a pattern that came with its own sounds. Kept beside the pattern, never in it
  bool onRing(int i) const { return samples_[(size_t)i].buf && !((aside_ >> i) & 1); }
  void restoreSamples();
  void useSample(int ring, const euclid::wa::Shaped& sh, const juce::String& name);
  juce::SpinLock micLock_; std::vector<float> micL_, micR_; std::atomic<int> micPos_{ 0 }; std::atomic<bool> micOn_{ false };
  int micChans_ = 0, micRing_ = 0; double micSr_ = 48000, micStartMs_ = 0; bool micWanted_ = false;
  std::function<void(const juce::String&)> micReport_; juce::AudioDeviceManager::AudioDeviceSetup micSetupBefore_;
  bool micNeedT0_ = false; double micT0_ = 0;
  void openMic(std::function<void(const juce::String&)> then);
public:
  static juce::AudioDeviceManager::AudioDeviceSetup micSetup(juce::AudioDeviceManager& d);   // what plays now, with the microphone open as well
private:
  int closeMic(std::vector<float>& L, std::vector<float>& R, int& chans);
  struct LatMark { double tp, ts; bool sent; };
  std::vector<LatMark> latMarks_; std::vector<float> latClick_; std::atomic<bool> latOn_{ false }; int latCh_ = 1, latNote_ = 36; double latKeep_ = 0;
  void applySamples(Sound& S);
  void syncSampleTrim();
  void writeSampleTrims();
  bool restoreSession();
  std::atomic<int> declick_{ 0 }; float lastL_ = 0, lastR_ = 0, easeL_ = 0, easeR_ = 0; std::unique_ptr<euclid::StereoConvolver> reverbGone_; juce::AudioIODevice* device_ = nullptr;
  std::atomic<int64_t> outLatUs_{ 0 }; int64_t hostAtBlock_ = 0; double soundAtBlock_ = 0, lastBpm_ = 0; bool linkWasPlaying_ = false;
};
