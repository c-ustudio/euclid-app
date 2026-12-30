// The screens' parts: the wheel, the ring list, the header, the step grid, the ring's Rhythm / Notes / Sound / Mod
// pages, Harmony, Mix, Song, and Perform. MainView (Main.cpp) puts them together for a phone, an iPad held upright,
// or an iPad on its side.
#pragma once
#include "Widgets.h"
#include "ScopeView.h"
#include "PartStrip.h"

// ----- the wheel: every ring's steps around one middle; tap a ring to pick it, the middle to play -----
void nameRing(juce::Component* at, int ring);   // what a ring is called: write it, or pick one
juce::PopupMenu ringNameMenu(int ring); void ringNamed(int ring, int item);   // (what it shows, and what a touch on it does)
void clearOfKeyboard(juce::AlertWindow& box);        // a box with something to write in it: at the top, the keyboard comes up over the lower half
void askName(const juce::String& title, const juce::String& now, std::function<void(const juce::String&)> then, int most = 0);   // a name (most: so many letters, the field takes no more), then then(name)

class Wheel : public juce::Component, public Watcher {
public:
  Wheel(){ App::get().watch(this); }
  ~Wheel() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override;
private:
  juce::int64 sig_ = 0;
  float radius(int i, int N, float R) const;
};

// ----- the ring list: name, what it does, solo and mute -----
class RingList : public juce::Component, public Watcher {
public:
  RingList(){ App::get().watch(this); }
  ~RingList() override { App::get().unwatch(this); }
  int rowH = 44;                         // at most: rows shrink to fit (down to 30)
  static int rows(){ const int n = (int)App::get().view.rings.size(); return n + (n < euclid::MAX_RINGS ? 1 : 0); }   // and the add row
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override { downAt_ = juce::Time::getMillisecondCounter(); }
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override;
private:
  juce::int64 sig_ = 0; juce::uint32 downAt_ = 0;
  int rh() const { return juce::jlimit(30, rowH, (getHeight() - (rows() - 1) * 6) / juce::jmax(1, rows())); }
};

// ----- the header: pattern, readout, undo, record, tempo, transport, Perform, settings -----
class BpmBox : public juce::Component, public Watcher {
public:
  BpmBox(){ App::get().watch(this); }
  ~BpmBox() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override { if (App::get().view.bpm != shown_){ shown_ = App::get().view.bpm; repaint(); } }
private:
  double shown_ = 0, b0_ = 0; bool dragged_ = false; std::vector<double> taps_;
};
class Header : public juce::Component, public Watcher {
public:
  Header();
  ~Header() override { App::get().unwatch(this); }
  bool compact = false, perform = false, extras = true;
  std::function<void()> onPerform, onNewScreen;
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override;
  Btn undo{ "UNDO" }, rec{ "REC" }, play, performBtn{ "PERFORM" }, settings, back;
  BpmBox bpm;
private:
  juce::Rectangle<int> name_;
  juce::String readout_;
  void showSettings();
};

// ----- the step grid: every ring's steps; the selected ring's lane (velocity, chance ...) under it -----
class StepGrid : public juce::Component, public Watcher, private juce::Timer {
public:
  StepGrid();
  ~StepGrid() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override { repaint(); }
  bool showLabels = true;
private:
  std::vector<std::unique_ptr<Btn>> lanes_;
  Btn recKeys_{ "REC KEYS" };
  juce::Rectangle<int> rows_, strip_, nums_;
  int labelW_ = 108, cols_ = 16, dragRing_ = -1; bool paintOn_ = true, dragLane_ = false;
  juce::Point<int> downAt_; bool onCell_ = false, moved_ = false, held_ = false;
  void timerCallback() override;   // held on a step: everything about it
  juce::Rectangle<float> cell(int ring, int step) const;
  int rowH() const;
  void hitAt(juce::Point<int> p, bool first);
  void laneAt(juce::Point<int> p);
};

// ----- one step, everything about it (hold a step in the grid) -----
class StepEditor : public juce::Component, public Watcher {
public:
  StepEditor(int ring, int step);
  ~StepEditor() override { App::get().unwatch(this); }
  void resized() override { col.setBounds(getLocalBounds().reduced(14).withTrimmedTop(40)); }
  void paint(juce::Graphics&) override;
  void tick() override { repaint(0, 0, getWidth(), 50); }
  static void open(int ring, int step, juce::Component* near);
private:
  int i_, j_; Column col;
};

// ----- pages built from controls for the selected ring; built again when the ring (or what it is) changes -----
class RingPage : public juce::Component, public Watcher {
public:
  RingPage(){ addAndMakeVisible(col); App::get().watch(this); }
  ~RingPage() override { App::get().unwatch(this); }
  void resized() override { col.setBounds(getLocalBounds()); }
  void pull(const Engine& E, const Sound& S) override { key_ = keyOf(E, S); }
  void tick() override { if (key_ != built_){ built_ = key_; col.clear(); build(); col.resized(); } }
protected:
  Column col;
  virtual juce::String keyOf(const Engine& E, const Sound&) const;   // what decides the page's controls
  virtual void build() = 0;
  juce::String key_, built_ = "-";
};
class RhythmPage : public RingPage { protected: void build() override; juce::String keyOf(const Engine&, const Sound&) const override; };
class NotesPage : public RingPage { protected: void build() override; juce::String keyOf(const Engine&, const Sound&) const override; };
// the ring's sound: a scope on top (what you're shaping, as you shape it), its sound's controls under it
class SoundPage : public RingPage {
public:
  SoundPage();
  void resized() override;
  void tick() override;
protected: void build() override; juce::String keyOf(const Engine&, const Sound&) const override; std::unique_ptr<juce::FileChooser> chooser_;
private:
  eui::ScopeView scope_; const void* sampleBuf_ = nullptr;
};
class HarmonyPage : public RingPage {
public:
  void paint(juce::Graphics&) override;
  void resized() override { col.setBounds(getLocalBounds().withTrimmedTop(70)); }
  void tick() override { RingPage::tick(); repaint(0, 0, getWidth(), 70); }
protected: void build() override; juce::String keyOf(const Engine& E, const Sound&) const override;
};

// ----- Mod: the ring's LFOs and Tides, its routes, the four macros -----
class RouteList : public juce::Component, public Watcher {
public:
  RouteList(){ App::get().watch(this); }
  ~RouteList() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound& S) override;
  void tick() override;
  int wanted() const { return (int)rows_.size() * 46 + 40; }
  juce::Rectangle<float> liveBar(int k) const;     // what a route adds right now, from the middle (empty: nothing now, or it's off or reaches nothing)
  std::function<void()> onSize;
private:
  struct R { juce::String s, d; double a; bool x; };
  std::vector<R> rows_; bool dirty_ = true; std::vector<juce::Rectangle<float>> was_;
  int drag_ = -1; double a0_ = 0; bool moved_ = false; juce::uint32 downAt_ = 0;
  void addRoute();
};
// the ring's modulation sources in full: two LFOs, the envelope, Tides, Marbles
class ModSources : public juce::Component {
public:
  explicit ModSources(int ring);
  void resized() override { col.setBounds(getLocalBounds().reduced(14)); }
  void paint(juce::Graphics& g) override { g.fillAll(look::panel); }
  static void open(int ring, juce::Component* near);
private:
  Column col;
};
class ModPage : public juce::Component, public Watcher {
public:
  ModPage();
  void mouseUp(const juce::MouseEvent& e) override { if (cards_.contains(e.getPosition())) ModSources::open(App::get().sel, this); }
  ~ModPage() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void resized() override;
  void pull(const Engine& E, const Sound& S) override;
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
  bool macros = true;
private:
  RouteList routes; juce::Viewport vp;
  std::unique_ptr<Choice> w1, r1;
  std::array<std::unique_ptr<Fader>, 4> m;
  juce::String ring_, lfo1_, tides_, l1w_ = "sin", tdm_ = "loop"; juce::Colour col_; bool dirty_ = true;
  juce::Rectangle<int> cards_; bool low_ = false;
};

// ----- Mix: a fader per ring, then the master bus -----
class MixPage : public juce::Component, public Watcher {
public:
  MixPage();
  ~MixPage() override { App::get().unwatch(this); }
  void resized() override;
  void paint(juce::Graphics&) override;
  void pull(const Engine& E, const Sound&) override { n_ = (int)E.rings.size(); }
  void tick() override;
private:
  std::vector<std::unique_ptr<Fader>> faders_;
  Column master_;
  int n_ = 0, built_ = -1;
};

// ----- Set: the presets, your patterns, a set of them, the parts, recordings -----
class SongPage : public juce::Component, public Watcher {
public:
  SongPage();
  ~SongPage() override { App::get().unwatch(this); }
  void resized() override;
  void tick() override;
  PartStrip letters;
private:
  struct Body : juce::Component { SongPage* owner = nullptr; void paint(juce::Graphics&) override; } body_;
  juce::Viewport vp_;
  std::vector<std::unique_ptr<Btn>> presets_, slots_;
  Btn save_{ "SAVE" }, open_{ "OPEN FILE" }, export_{ "SHARE FILE" }, files_{ "EXPORT" }, link_{ "SHARE A LINK" }, paste_{ "PASTE A LINK" }, allOut_{ "SAVE EVERYTHING" }, allIn_{ "OPEN EVERYTHING" }, rhythms_{ "RHYTHMS: POLY, FOUR, TRESILLO, DUB, DNB..." };
  Btn recBtn{ "RECORD" }, share{ "SHARE LAST RECORDING" };
  juce::String recInfo_, sig_;
  juce::ScopedMessageBox shareBox_;
  static void keepIn(int slot, const juce::String& name);   // SAVE, and in words when the phone is full
  std::unique_ptr<juce::FileChooser> chooser_;
  juce::Rectangle<int> capPre_, capSlots_, capAll_, capScenes_, capRec_, info_, capSong_, songInfo_, linkInfo_;
  bool many_ = false;                              // more than one part: the link says what it leaves out
  // the Set: your patterns in turn, each for some bars, in its own key (the Song is one pattern's parts: PartStrip, SongView)
  Btn songOn_{ "SET OFF" }, songLoop_{ "LOOP" }, songAdd_{ "+ ADD A PATTERN" };
  struct PartRow { std::unique_ptr<Btn> pat, bars, key, del; };
  std::vector<PartRow> parts_;
  juce::String songSig_, songText_;
  void rebuildSong();
  int layout(int w);   // places everything, returns the height
  void slotTapped(int i);
  void slotHeld(int i);
  void saveAs(int i);
  void choose(const juce::String& title, std::function<void(const juce::String& text, const juce::String& name)> then);   // a .json, read
  void openAll(const juce::String& text);   // all of it, from a file: asks before anything here goes
};

// ----- Perform: ring pads, the XY pad, the parts and the live buttons, macros, the DJ filter, the arc -----
class XYPad : public juce::Component, public Watcher {
public:
  XYPad(){ App::get().watch(this); }
  ~XYPad() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent& e) override;
  void mouseDrag(const juce::MouseEvent& e) override { if (!onTag_) set(e.position); }
  void mouseDoubleClick(const juce::MouseEvent&) override { set({ getWidth() * 0.5f, getHeight() * 0.5f }); }   // centred
  void pull(const Engine& E, const Sound&) override;
  void tick() override { if (dirty_){ dirty_ = false; repaint(); } }
  juce::Rectangle<float> tag(bool y) const { return y ? tagY_ : tagX_; }   // what an axis moves: tapped, a list
private:
  void set(juce::Point<float> p);
  void pickAxis(bool y);
  juce::String xl_, yl_; float x_ = 0.5f, y_ = 0.5f; bool dirty_ = true, onTag_ = false;
  juce::Rectangle<float> tagX_, tagY_;
};
class Pads : public juce::Component, public Watcher, private juce::Timer {
public:
  Pads(){ App::get().watch(this); }
  ~Pads() override { App::get().unwatch(this); }
  int cols = 2;
  bool whole(int i) const;                          // its words stand there uncut: its name, on one line or two, and the small line under it
  juce::String line(int i) const;                   // that one: what it does, or how many hits in how many steps
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void tick() override { repaint(); }
private:
  int down_ = -1; bool held_ = false;
  void timerCallback() override;
public:
  bool soloMode = false;                          // tap solos instead of muting
  int padAt(juce::Point<int> p) const;
  juce::Rectangle<int> box(int i) const; int margin() const; juce::Font font(int h) const;   // a pad, how far in its words start, and its name's font
};
class ArcView : public juce::Component, public Watcher {
public:
  ArcView(){ App::get().watch(this); }
  ~ArcView() override { App::get().unwatch(this); }
  void paint(juce::Graphics&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void pull(const Engine& E, const Sound&) override { sh_ = E.harm.arc.sh; }
  void tick() override { repaint(); }
private:
  std::string sh_ = "arch";
};
class Perform : public juce::Component, public Watcher {
public:
  const Pads& ringPads() const { return pads; }
  Perform();
  ~Perform() override { App::get().unwatch(this); }
  void resized() override;
  void paint(juce::Graphics&) override;
  void pull(const Engine& E, const Sound&) override;
  void tick() override;
  bool phone = false;
  static bool twoRows(int width);                    // RANDOM, BACK, LOCK RUN and RESET ACCUMULATE don't all fit side by side in it
  PartStrip letters;
private:
  Pads pads; XYPad xy; ArcView arc;
  Btn flow{ "FLOW" }, fill{ "FILL" }, freeze{ "FREEZE" }, roll{ "ROLL" }, rnd{ "RANDOM" }, back{ "BACK" };
  Btn trBtn{ "" }, keep{ "LOCK RUN" }, padMode{ "PADS MUTE" }, acc{ "RESET ACCUMULATE" };
  std::array<std::unique_ptr<Btn>, 8> slot;
  double flowT0_ = 0; bool flowWas_ = false, flowLatch_ = false, rollHeld_ = false; juce::uint32 rollT0_ = 0;
  juce::String slotSig_;
  std::array<std::unique_ptr<Fader>, 4> m;
  std::unique_ptr<ValueBar> dj;
  std::array<juce::String, 4> mWhat_;
  juce::Rectangle<int> capM_, capDj_, capArc_;
};

// ----- MIDI: where notes and clock go, what to listen to -----
class MidiPage : public juce::Component, private juce::Timer {
public:
  MidiPage();
  void resized() override;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void fit(int w, int room);                          // as high as it needs to be, and at least as high as its room: a list of devices makes it scroll
private:
  int lay(int w);                                     // everything in its place; how high that is
  void again();                                       // what's on it changed: laid out again, and as high as it is now
  int room_ = 0;
  void rebuild();
  void timerCallback() override;
  std::vector<std::unique_ptr<Btn>> outs_, ins_;
  juce::Array<juce::MidiDeviceInfo> outInfo_, inInfo_;
  Tabs mode_{ { "Off", "Notes", "Notes + clock" } }, sound_{ { "Phone sound on", "MIDI only" } }, follow_{ { "Own tempo", "Follow clock in" } };
 #if EUCLID_LINK
  Tabs link_{ { "Link off", "Ableton Link" } }; juce::Rectangle<int> capLink_; int peers_ = -1;
 #endif
  Tabs keys_{ { "Keys off", "Play ring", "Transpose" } }; Btn keyCh_{ "ANY CHANNEL" }, recKeys_{ "RECORD KEYS" }; juce::Rectangle<int> capKeys_;
  Btn pair_{ "PAIR BLUETOOTH" }, refresh_{ "REFRESH" };
  juce::Rectangle<int> offset_, capOut_, capIn_, capOpt_, clockOff_, latInfoR_;
  double off0_ = 0; int drag_ = 0; bool ours_ = false; juce::String sig_, latInfo_;
  Btn latTest_{ "MEASURE THE DELAY WITH THE MIC" };
};
std::unique_ptr<juce::Component> makeMidi();          // the MIDI page, scrolling when it's higher than its room
void showMidi(juce::Component* over);                 // MENU > MIDI...

// ----- Audio settings: where the sound goes and how much room it has (AudioPage.cpp) -----
class AudioPage : public juce::Component, private juce::Timer {
public:
  AudioPage();
  void resized() override { lay(getWidth()); }
  void paint(juce::Graphics&) override;
  void fit(int w, int room);
  void tick();                                        // (its timer's part: the checks call it)
  std::vector<std::unique_ptr<Btn>> ways; juce::StringArray keys;   // Automatic, and each way out by its name
  Tabs room{ { "Automatic", "Short", "Long" } }; Btn zero{ "BACK TO 0" };
  juce::String now, about, extra, drops;
private:
  void timerCallback() override { tick(); }
  void rebuild(); int lay(int w); void again();
  juce::String sig_; int room_ = 0; juce::Rectangle<int> capWay_, now_, capRoom_, about_, extra_, drops_, dry_;
};
std::unique_ptr<juce::Component> makeAudioPage();     // the page, scrolling when it's higher than its room
void showAudioPage(juce::Component* over);            // MENU > Audio settings...

// ----- Export: the pattern or the song as files (ExportPage.cpp) -----
// the big button. Our mark on it: while it works that fills round like a clock, and a tap stops it
class ExportKey : public juce::Component {
public:
  std::function<void()> onClick;
  void set(bool working, bool filled, float progress){ if (working != working_ || filled != filled_ || std::abs(progress - at_) > 0.002f){ working_ = working; filled_ = filled; at_ = progress; repaint(); } }
  bool working() const { return working_; }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
private:
  bool working_ = false, filled_ = true, down_ = false; float at_ = 0;
  juce::Component::SafePointer<juce::Viewport> page_; juce::Point<int> pageAt_;
};
class ExportPage : public juce::Component, private juce::Timer {
public:
  ExportPage();
  ~ExportPage() override;
  void resized() override { lay(getWidth()); }
  void paint(juce::Graphics&) override;
  void fit(int w, int room);
  void tick();                                        // (its timer's part: the checks call it)
  Tabs what{ { "Pattern", "Song" } }, bars{ { "1", "2", "4", "8", "16", "32" } }, end{ { "Loop", "Ring out" } };
  Btn mix{ "MIX" }, rings{ "EACH RING" }, midi{ "MIDI" }, share{ "SHARE", Btn::Filled };
  ExportKey go;
  juce::String line, way, note; bool bad = false;     // under the choices, and there what a song with dice or roads comes to; under the button (bad: why it didn't work)
  ExportSpec spec() const;                            // what's chosen, as it can be made now
private:
  void timerCallback() override { tick(); }
  int lay(int w);
  juce::String shown_;
  void again();
  void chosen();                                      // a choice was made: kept, and what it would make
  void plan();
  ExportSpec pick_; int room_ = 0; juce::uint32 planned_ = 0; bool sharing_ = false, was_ = false, made_ = false;
  juce::Rectangle<int> capWhat_, capBars_, capFiles_, capEnd_, line_, way_, note_;
};
std::unique_ptr<juce::Component> makeExport();        // the page, scrolling when it's higher than its room
void showExport(juce::Component* over);               // MENU > Export... and Patterns (null: over the app's window)
