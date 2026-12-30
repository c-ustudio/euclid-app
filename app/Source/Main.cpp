// Euclid for phones and tablets: the window, the three layouts, and a snapshot mode for checking the screens.
//   Euclid --snapshot <w> <h> <out.png> [preset=Live] [nav=Play] [edit=Grid] [side=Mod] [sel=0] [lane=Hits] [secs=4]
#include "Opening.h"
#include "Panels.h"
#include "Screen.h"
#include "WaveView.h"
#include "LineView.h"
#include "Blocks.h"
#include "Phone.h"
#include "Kept.h"
#include "Crash.h"
#include "Latency.h"
#include "ScopeView.h"
#include <thread>
#if JUCE_LINUX
 #include <csignal>
 #include <sys/resource.h>
#endif
#include <map>
#include <set>

#if JUCE_LINUX
namespace juce::detail { bool dispatchNextMessageOnSystemQueue(bool); }
#endif
using namespace juce;
// the messages that wait, and those of the next ms, as the app gets them (the checks only, on a desktop: they run inside one message themselves)
static void turnLoop(int ms){
 #if JUCE_LINUX
  for (const auto end = Time::getMillisecondCounter() + (uint32)ms; Time::getMillisecondCounter() < end;) if (!juce::detail::dispatchNextMessageOnSystemQueue(true)) Thread::sleep(1);
 #else
  ignoreUnused(ms);
 #endif
}

// the bar along the bottom (phone, iPad upright)
class NavBar : public Component {
public:
  StringArray names; String current;
  std::function<void(const String&)> onChange;
  void paint(Graphics& g) override {
    g.setColour(look::bg); g.fillAll(); g.setColour(look::line); g.fillRect(0, 0, getWidth(), 1);
    const float w = (float)getWidth() / jmax(1, names.size());
    for (int i = 0; i < names.size(); i++){
      Rectangle<float> c(i * w, 0, w, (float)getHeight());
      const bool on = names[i] == current; const Colour ink = on ? look::accent : look::dim;
      auto ir = Rectangle<float>(20, 20).withCentre({ c.getCentreX(), c.getY() + 22 });
      icon(g, names[i], ir, ink);
      g.setColour(ink); g.setFont(look::mono(10.5f, on)); g.drawText(names[i].toUpperCase(), c.withTrimmedTop(38).withHeight(16), Justification::centred);
    }
  }
  void mouseUp(const MouseEvent& e) override {
    if (!getLocalBounds().contains(e.getPosition())) return;
    const int i = jlimit(0, names.size() - 1, (int)(e.x / ((float)getWidth() / jmax(1, names.size()))));
    if (names[i] != current){ current = names[i]; repaint(); if (onChange) onChange(current); }
  }
private:
  static void icon(Graphics& g, const String& n, Rectangle<float> r, Colour c){
    g.setColour(c); const PathStrokeType st(1.8f);
    if (n == "Play"){ g.drawEllipse(r.reduced(1), 1.8f); g.drawEllipse(r.reduced(6), 1.8f); }
    else if (n == "Edit"){ for (int k = 0; k < 3; k++) for (int j = 0; j < 3; j++) g.drawRect(r.getX() + j * 7.f, r.getY() + k * 7.f, 5.f, 5.f, 1.4f); }
    else if (n == "Mix"){ for (int k = 0; k < 3; k++){ const float x = r.getX() + 3 + k * 7.f; g.drawLine(x, r.getY(), x, r.getBottom(), 1.8f); g.fillRect(x - 3, r.getY() + (k == 1 ? 12.f : k == 0 ? 4.f : 8.f), 6.f, 2.5f); } }
    else if (n == "Perform"){ const float s = 8; for (int k = 0; k < 4; k++) g.drawRect(r.getX() + (k % 2) * (r.getWidth() - s), r.getY() + (k / 2) * (r.getHeight() - s), s, s, 1.6f); }
    else { g.drawLine(r.getX(), r.getY() + 4, r.getRight(), r.getY() + 4, 1.8f); g.drawLine(r.getX(), r.getCentreY(), r.getX() + 12, r.getCentreY(), 1.8f); g.drawLine(r.getX(), r.getBottom() - 4, r.getX() + 15, r.getBottom() - 4, 1.8f); }
  }
};

class MainView : public Component, public Watcher {
public:
  enum Layout { Phone, Portrait, Landscape };
  MainView(){
    App::get().watch(this);
    for (auto* c : std::initializer_list<Component*>{ &header, &wheel, &list, &grid, &rhythm, &notes, &sound, &mod, &harmony, &mix, &song, &perform,
                                                       &editTabs, &sideTabs, &nav, &rnd, &evo, &fil, &und, &rc })
      addChildComponent(c);
    header.onPerform = [this]{ performing = !performing; resized(); repaint(); };
    editTabs.onChange = [this](int i){ editSel = editNames()[i]; resized(); };
    sideTabs.onChange = [this](int i){ sideSel = sideNames()[i]; resized(); };
    nav.onChange = [this](const String& s){ navSel = s; performing = s == "Perform"; resized(); repaint(); };
    rnd.onClick = []{ App::get().randomize(); };
    evo.onClick = []{ App::get().setEvolve(App::get().view.evolve ? 0 : 4); };
    fil.onDown = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = true; }, false); };
    fil.onUp = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = false; }, false); };
    und.onClick = []{ App::get().undo(); };
    rc.tint = look::red; rc.icon = [](Graphics& g, Rectangle<float> r, Colour){ g.setColour(look::red); g.fillEllipse(r.withSizeKeepingCentre(9, 9)); };
    rc.onClick = []{ App::get().toggleRec(); App::get().refresh(); };
    addChildComponent(screen);
    screen.onClassic = [this]{ setNew(false); };
    header.onNewScreen = [this]{ setNew(true); };
    if (auto* p = App::get().props.get()) useNew = p->getBoolValue("newScreen", true);
    look::setGraphite(useNew); setOpaque(useNew);
   #if JUCE_ANDROID
    setCachedComponentImage(new Kept(*this));   // (it's told what changed by every repaint())
   #endif
  }
  // the opening (../ui/Opening.h): over everything, once, as the app starts
  std::unique_ptr<eui::Opening> opening;
  void open(){ opening = std::make_unique<eui::Opening>(screen.rings); addAndMakeVisible(*opening); opening->setBounds(getLocalBounds()); opening->toFront(false); opening->onDone = [this]{ opening.reset(); };
   #if JUCE_ANDROID
    // Android's picture is in the middle of the whole display. This window starts without the system bars' room and grows a moment later: until then its own middle is another
    auto whole = []{ auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay(); return d ? d->totalArea : Rectangle<int>(); };
    opening->middle = [this, whole]{ const auto d = whole(); return opening && !d.isEmpty() ? opening->getLocalPoint(nullptr, d.toFloat().getCentre()) : getLocalBounds().toFloat().getCentre(); };
    opening->ready = [this, whole]{ const auto d = whole(), here = getScreenBounds(); return phone::startGone() && here.getWidth() >= d.getWidth() - 1 && here.getHeight() >= d.getHeight() - 1; };
   #endif
  }
  // the new screen (Screen.h) or the classic ones; kept as chosen
  bool useNew = true;
  // the new screen turns with the phone (on its side: its own layout); the classic ones stay upright on a phone
  static void allowTurning(bool newScreen){
   #if JUCE_ANDROID || JUCE_IOS
    bool phone = true;
    if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) phone = jmin(d->totalArea.getWidth(), d->totalArea.getHeight()) < 600;
    Desktop::getInstance().setOrientationsEnabled(newScreen || !phone ? Desktop::allOrientations : Desktop::upright);
   #else
    ignoreUnused(newScreen);
   #endif
  }
  void setNew(bool on){
    useNew = on; look::setGraphite(on); setOpaque(on); allowTurning(on);
    for (auto* c : getChildren()) c->repaint();
    if (auto* p = App::get().props.get()){ p->setValue("newScreen", on); p->saveIfNeeded(); }
    resized(); repaint();
  }
  ~MainView() override { App::get().unwatch(this); }

  String navSel = "Play", editSel = "Grid", sideSel = "Mod"; bool performing = false;
  BorderSize<int> insets;

  Layout layout() const { const int w = getWidth(), h = getHeight(); return w >= 900 && w > h ? Landscape : w >= 600 ? Portrait : Phone; }
  StringArray editNames() const {
    switch (layout()){ case Landscape: return { "Grid", "Notes", "Rhythm", "Sound" }; case Portrait: return { "Grid", "Rhythm", "Notes", "Sound", "Mod", "Harmony" };
      default: return { "Grid", "Rhythm", "Notes", "Sound", "Mod" }; }
  }
  StringArray sideNames() const { return layout() == Landscape ? StringArray{ "Mod", "Harmony", "Mix", "Set" } : StringArray{ "Harmony", "Set" }; }
  Component* page(const String& n){
    if (n == "Grid") return &grid; if (n == "Rhythm") return &rhythm; if (n == "Notes") return &notes; if (n == "Sound") return &sound;
    if (n == "Mod") return &mod; if (n == "Harmony") return &harmony; if (n == "Mix") return &mix; if (n == "Set") return &song; return nullptr;
  }

  void paint(Graphics& g) override {
    if (useNew) return;
    look::backdrop(g, getLocalBounds());
    if (!side_.isEmpty()){ g.setColour(look::panel); g.fillRect(side_); g.setColour(look::line); g.fillRect(side_.getX(), side_.getY(), 1, side_.getHeight()); }
    if (!leftEdge_.isEmpty()){ g.setColour(look::line); g.fillRect(leftEdge_); }
    if (!editorBg_.isEmpty()){ g.setColour(look::panel); g.fillRect(editorBg_); g.setColour(look::line); g.fillRect(editorBg_.getX(), editorBg_.getY(), editorBg_.getWidth(), 1); }
    if (!hint_.isEmpty()){ g.setColour(look::dim); g.setFont(look::mono(11)); g.drawText("Drag across steps to paint them", hint_, Justification::centredRight); }
  }

  void resized() override {
    App::get().wake(); for (auto* c : getChildren()) c->setVisible(false);   // (turned: the rings glide to their new place)
    side_ = leftEdge_ = editorBg_ = hint_ = {};
    if (opening){ opening->setBounds(getLocalBounds()); opening->setVisible(true); }   // (hidden above, with the rest)
    if (useNew){ screen.insets = insets; screen.setBounds(getLocalBounds()); screen.setVisible(true); screen.resized(); return; }
    auto r = getLocalBounds();
    r = insets.subtractedFrom(r);
    const Layout L = layout();
    header.compact = L == Phone; header.extras = L == Landscape; header.perform = performing && L == Landscape;
    header.setBounds(r.removeFromTop(L == Phone ? 56 : 64)); header.setVisible(true); header.resized();
    if (!editNames().contains(editSel)) editSel = "Grid";
    if (!sideNames().contains(sideSel)) sideSel = sideNames()[0];
    editTabs.names = editNames(); editTabs.current = editTabs.names.indexOf(editSel); editTabs.bold = true;
    sideTabs.names = sideNames(); sideTabs.current = sideTabs.names.indexOf(sideSel);
    auto show = [](Component& c, Rectangle<int> b){ c.setBounds(b); c.setVisible(true); };

    if (L == Landscape){
      if (performing){ show(perform, r); perform.phone = false; perform.resized(); return; }
      auto left = r.removeFromLeft(300); leftEdge_ = Rectangle<int>(left.getRight(), left.getY(), 1, left.getHeight());
      side_ = r.removeFromRight(290);
      left.reduce(16, 14);
      const int ws = jmin(268, left.getHeight() - 6 * 50 - 60);
      show(wheel, left.removeFromTop(jmax(160, ws)).withSizeKeepingCentre(jmax(160, ws), jmax(160, ws))); left.removeFromTop(12);
      list.rowH = 44; show(list, left);
      auto ed = r.reduced(16, 14);
      editTabs.names = StringArray{ "Grid", "Notes", "Rhythm", "Sound" }; editTabs.fontSize = 12;
      show(editTabs, ed.removeFromTop(36).withWidth(330)); ed.removeFromTop(12);
      auto act = ed.removeFromBottom(44); ed.removeFromBottom(12);
      rnd.text = "RANDOM"; evo.text = "EVOLVE"; fil.text = "FILL";
      show(rnd, act.removeFromLeft(110)); act.removeFromLeft(8); show(evo, act.removeFromLeft(110)); act.removeFromLeft(8); show(fil, act.removeFromLeft(90));
      hint_ = act;
      if (auto* p = page(editSel)) show(*p, ed);
      auto sd = side_.reduced(16, 14);
      sideTabs.fontSize = 11; show(sideTabs, sd.removeFromTop(36)); sd.removeFromTop(12);
      mod.macros = true;
      if (auto* p = page(sideSel)) show(*p, sd);
    } else if (L == Portrait){
      auto nb = r.removeFromBottom(72); nav.names = StringArray{ "Play", "Mix", "Perform", "Set" }; if (!nav.names.contains(navSel)) navSel = "Play"; nav.current = navSel; show(nav, nb);
      if (performing){ show(perform, r); perform.phone = false; perform.resized(); return; }
      auto top = r.removeFromTop(318).reduced(18, 6);
      show(wheel, top.removeFromLeft(300)); top.removeFromLeft(16); list.rowH = 44; show(list, top);
      auto act = r.removeFromTop(48 + 12).reduced(18, 0).withTrimmedBottom(12);
      const int w = (act.getWidth() - 24) / 4;
      rc.text = "REC"; rnd.text = "RANDOM"; evo.text = "EVOLVE"; und.text = "UNDO";
      int x = act.getX(); for (auto* b : { &rc, &rnd, &evo, &und }){ show(*b, { x, act.getY(), w, act.getHeight() }); x += w + 8; }
      editorBg_ = r;
      auto ed = r.reduced(18, 12);
      if (navSel == "Play"){
        editTabs.fontSize = 12; show(editTabs, ed.removeFromTop(40)); ed.removeFromTop(10);
        if (auto* p = page(editSel)) show(*p, ed);
      } else if (navSel == "Mix") show(mix, ed);
      else if (navSel == "Set"){ sideTabs.names = StringArray{ "Harmony", "Set" }; sideTabs.current = sideSel == "Set" ? 1 : 0; show(sideTabs, ed.removeFromTop(40)); ed.removeFromTop(10); if (auto* p = page(sideTabs.names[sideTabs.current])) show(*p, ed); }
      mod.macros = true;
    } else {
      auto nb = r.removeFromBottom(64); nav.names = StringArray{ "Play", "Edit", "Mix", "Perform", "Set" }; if (!nav.names.contains(navSel)) navSel = "Play"; nav.current = navSel; show(nav, nb);
      auto c = r.reduced(12, 8);
      if (navSel == "Perform"){ show(perform, r); perform.phone = true; perform.resized(); return; }
      if (navSel == "Play"){
        auto act = c.removeFromBottom(48); c.removeFromBottom(10);
        const int w = (act.getWidth() - 24) / 4; rnd.text = "RANDOM"; evo.text = "EVOLVE"; fil.text = "FILL"; und.text = "UNDO";
        int x = act.getX(); for (auto* b : { &rnd, &evo, &fil, &und }){ b->fontSize = 11; show(*b, { x, act.getY(), w, 48 }); x += w + 8; }
        list.rowH = 40; const int lh = RingList::rows() * 46 - 6;
        const int ws = jlimit(200, c.getWidth(), c.getHeight() - lh - 12);
        show(wheel, c.removeFromTop(ws).withSizeKeepingCentre(ws, ws)); c.removeFromTop(12);
        show(list, c);
      } else if (navSel == "Edit"){
        editTabs.fontSize = 10.5f; show(editTabs, c.removeFromTop(38)); c.removeFromTop(10);
        mod.macros = false;
        if (auto* p = page(editSel)) show(*p, c);
      } else if (navSel == "Mix") show(mix, c);
      else { sideTabs.fontSize = 11; show(sideTabs, c.removeFromTop(38)); c.removeFromTop(10); if (auto* p = page(sideSel)) show(*p, c); }
    }
  }
  void tick() override {
    const View& v = App::get().view;
    evo.setActive(v.evolve); fil.setActive(v.fill); rc.setActive(v.rec); und.dimmed = !App::get().canUndo();
    if ((int)v.rings.size() != nRings_){ nRings_ = (int)v.rings.size(); resized(); }
   #if JUCE_ANDROID || JUCE_IOS
    // the camera cutout and the gesture bar: Android reports them after the window appears, and again on changes
    if (auto* d = Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds()))
    {   // (an app for Android 16 is always told of the camera, one for 14 isn't: the same screen in both, unless a key would be under it)
      auto in = d->safeAreaInsets; if (useNew && in != BorderSize<int>()) if (const auto at = phone::hole(); at.x >= 0 && screen.clearAt(at)) in = {};
      if (in != insets){ insets = in; resized(); }
    }
    // and what it keeps for its own gestures: the home swipe's strip (the keys stay above it), Back's edges (not over the keys)
    if (++ticks_ % 15 == 1){ const int f = phone::homeSwipe(); if (f != screen.foot){ screen.foot = f; if (useNew) screen.resized(); } }
    phone::watch(*this, useNew && screen.isShowing() ? screen.notBack() : Rectangle<int>());
   #endif
  }

  Header header; Wheel wheel; RingList list; StepGrid grid; RhythmPage rhythm; NotesPage notes; SoundPage sound; ModPage mod; HarmonyPage harmony; MixPage mix; SongPage song; Perform perform;
  Tabs editTabs{ {} }, sideTabs{ {} }; NavBar nav;
  Screen screen;
  Btn rnd{ "RANDOM" }, evo{ "EVOLVE" }, fil{ "FILL" }, und{ "UNDO" }, rc{ "REC" };
private:
  Rectangle<int> side_, leftEdge_, editorBg_, hint_;
  int nRings_ = -1, ticks_ = 0;
};

// Android's Back: the topmost open thing closes, and nothing else. false: nothing was open, on the main screen
// a pattern where a lot moves a lot: eight rings, two LFOs, three rings that duck, a macro on two sounds (the checks, the pictures, the phone)
static void everyMove(App& A){
  if (A.previewing()) A.cancelPreview(); A.loadPreset("Soft drill"); for (int k = 0; k < 8 && (int)A.view.rings.size() < 8 && A.addRing(); k++) A.refresh();
  A.edit([](Engine& E, Sound& S){
    auto add = [&](int i, const char* s, const char* d, double a, const char* v = ""){ euclid::ModRoute r; r.s = s; r.d = d; r.a = a; r.v = v; E.rings[(size_t)i].mod.routes.push_back(r); };
    for (auto& t : E.rings){ t.mod.routes.clear(); t.mute = t.solo = false; } for (auto& r : S.rings) r.dk = 0;
    for (int i = 4; i < 8 && i < (int)S.rings.size(); i++) if (!S.rings[(size_t)i].hasSyn){ auto& r = S.rings[(size_t)i]; r.hasSyn = true; r.syn = {}; r.syn.k = i == 7 ? "beads" : "plaits"; r.syn.m = i == 5 ? 14 : i == 7 ? 0 : 6; r.vol = 0.6; auto& t = E.rings[(size_t)i]; t.role = i == 5 ? "chords" : i == 4 ? "bass" : "melody"; t.style = i == 5 ? "pad" : i == 4 ? "root" : "up"; t.k = 5 + i % 3; E.ringChanged(i); }
    auto duck = [&](int i, int by, double a, double back){ auto& r = S.rings[(size_t)i]; r.dk = a; r.dkBy = by; r.dkBack = back; };
    duck(4, 0, 0.62, 0.35); duck(5, 0, 0.5, 0.45); duck(7, 1, 0.7, 0.5);
    add(4, "lfo1", "s.ti", 0.38); add(4, "m1", "s.co", 0.45); add(4, "hit:2", "s.ha", -0.3); add(4, "lfo2", "a.pan", 0.25);
    add(5, "lfo2", "s.ti", 0.4); add(5, "m1", "s.co", 0.4); add(6, "lfo1", "a.pan", 0.45); add(6, "fol:0", "a.sr", 0.5); add(2, "rnd", "q.vel", 0.3); add(3, "hit:0", "k.pt", 0.2);
    E.globals["m1"] = 0.6; for (auto& t : E.rings){ t.mod.lfo[0].r = 4; t.mod.lfo[1].r = 16; }
  }, false);
  A.refresh();
}
static bool goBack(MainView& v){
  auto* mm = ModalComponentManager::getInstance();
  if (auto* top = mm->getModalComponent(0)){
    if (auto* l = dynamic_cast<List*>(top)) l->back();                                                                      // a list inside MENU: MENU again; MENU: closed
    else if (top->getName() == "menu") top->keyPressed(KeyPress(KeyPress::escapeKey));                                      // (JUCE's own menu window, its class is private: the audio settings' lists)
    else if (dynamic_cast<CallOutBox*>(top)){ top->exitModalState(0); top->setVisible(false); }                               // Patterns
    else top->exitModalState(0);                                                                                          // MIDI, Audio, About; a question: no
    return true;
  }
  if (v.useNew) return v.screen.back();   // the tour, a key's tiles, a page, a step, the sheet, a key's controls, a ring or a row, the grid
  if (v.navSel == "Play" && !v.performing) return false;
  v.navSel = "Play"; v.performing = false; v.resized(); v.repaint(); return true;
}

// A script of touches, played on this PC first: the same places
// in dp, in real time, two fingers and menus and all. What the pattern is by then is printed at each "s" and at the end;
// "p" takes a picture. (no sound: it's worked out as fast as it's needed)
class SetPlayer : private Timer {
public:
  SetPlayer(const File& script, const File& out, int w, int h, int foot) : out_(out), h_(h){
    for (auto l : StringArray::fromLines(script.loadFileAsString())){
      l = l.upToFirstOccurrenceOf("#", false, false).trim(); if (l.isEmpty()) continue;
      auto p = StringArray::fromTokens(l, " ", ""); p.removeEmptyStrings(); const auto f = [&](int k){ return p[k].getFloatValue(); };
      if (p[0] == "t" || p[0] == "h"){ add({ 'd', 0, f(1), f(2) }); add({ 'w', p[0] == "t" ? 60 : p.size() > 3 ? (int)f(3) : 650 }); add({ 'u', 0 }); add({ 'w', p[0] == "h" ? 300 : p.size() > 3 ? (int)f(3) : 260 }); }
      else if (p[0] == "d") add({ 'd', (int)f(1), f(2), f(3) });
      else if (p[0] == "m") add({ 'm', (int)f(1), f(2), f(3), (int)f(4) });
      else if (p[0] == "u") add({ 'u', (int)f(1) });
      else if (p[0] == "w") add({ 'w', (int)f(1) });
      else if (p[0] == "k") add({ 'k', (int)f(1) });          // 4: Android's Back
      else if (p[0] == "load") add({ 'l', 0, 0, 0, 0, l.substring(5) });   // (here only: the short way to a demo; the phone skips this line)
      else if (p[0] == "key" || p[0] == "hold"){ const bool h = p[0] == "hold"; add({ 'f', 0, 0, 0, 0, l.substring(h ? 5 : 4) }); add({ 'w', h ? 650 : 60 }); add({ 'u', 0 }); add({ 'w', 300 }); }   // a tap on (or a finger that stays on) the key that says so, wherever this size puts it
      else if (p[0] == "ring") add({ 'r', (int)f(1) });      // (here only: that ring in hand, 1 to 8; 0: all of them again)
      else if (p[0] == "names") add({ 'N' });                // (here only: the names' menu of the ring in hand)
      else if (p[0] == "line"){ add({ 'e', 0, 0, 0, 0, l.substring(5) }); add({ 'w', 60 }); add({ 'u', 0 }); add({ 'w', 260 }); }   // a tap on the line of the open list that begins so, wherever this size puts it (the phone's script needs its place: t x y)
      else if (p[0] == "name") { add({ 'n', (int)f(1) }); if (p.size() > 2) add({ 'x', 0, 0, 0, 0, l.fromFirstOccurrenceOf(" ", false, false).fromFirstOccurrenceOf(" ", false, false) }); }       // (here only, as well: that line of the ring's name menu; "name 1 Vox one": the box, with that written in it)
      else if (p[0] == "p" || p[0] == "s") add({ p[0] == "p" ? 'p' : 's', 0, 0, 0, 0, l.substring(2) });
    }
    look::setGraphite(true); view_.useNew = true; view_.setSize(w, h); view_.screen.foot = foot; view_.resized();
    view_.setTopLeftPosition(0, 0); view_.addToDesktop(0); view_.setVisible(true); view_.toFront(true); Process::makeForegroundProcess();
    auto* peer = view_.getPeer(); for (auto t : { MouseInputSource::InputSourceType::mouse, MouseInputSource::InputSourceType::pen }) peer->handleMouseEvent(t, { 1, 1 }, {}, 0, 0, Time::currentTimeMillis());
    List::fingerAt = [this](const MouseInputSource& s){ return at_[s.getType() == MouseInputSource::InputSourceType::pen ? 1 : 0]; };
    t0_ = last_ = Time::getMillisecondCounterHiRes(); next_ = t0_ + 500; startTimer(6);
  }
private:
  struct Do { char what; int n = 0; float x = 0, y = 0; int ms = 0; String s; };
  void add(Do d){ todo_.push_back(std::move(d)); }
  void send(int f, bool down){
    auto& d = Desktop::getInstance(); Component::SafePointer<Component> on = held_[f];   // a finger stays with the window it came down on
    if (!on) for (int i = d.getNumComponents(); --i >= 0;){ auto* c = d.getComponent(i); if (c->isVisible() && c->getScreenBounds().toFloat().contains(at_[f])){ on = c; break; } }
    if (!on) return;
    const bool fresh = down && !held_[f]; held_[f] = down ? on : nullptr;
    for (bool press : { false, true }){ auto* peer = on->getPeer(); if (!peer) return; if (!press && !fresh) continue;   // (a mouse gets there before it's pressed; a menu wants to see that)
      peer->handleMouseEvent(f ? MouseInputSource::InputSourceType::pen : MouseInputSource::InputSourceType::mouse, peer->globalToLocal(at_[f]), press && down ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, Time::currentTimeMillis()); if (!held_[f]) return; }
  }
  // the key in sight that says it (its word, or a name it was given), the topmost first
  static Component* saying(Component& c, const String& s){
    for (int i = c.getNumChildComponents(); --i >= 0;) if (auto* k = c.getChildComponent(i); k->isVisible() && k->getWidth() > 0) if (auto* f = saying(*k, s)) return f;
    String t = c.getName(); if (auto* b = dynamic_cast<Btn*>(&c)) t = b->text; else if (auto* h = dynamic_cast<HwKey*>(&c)) t = h->text; else if (auto* o = dynamic_cast<Choice*>(&c)) t = o->label; else if (auto* l = dynamic_cast<eui::LivingKey*>(&c)) t = l->name;
    return t.replaceCharacter('\n', ' ').equalsIgnoreCase(s) ? &c : nullptr;
  }
  void say(const String& s){
    auto& A = App::get(); String o; A.read([&](const Engine& E, const Sound& S){ for (size_t i = 0; i < E.rings.size(); i++){ const auto& t = E.rings[i]; int n = 0; for (int k = 0; k < t.n; k++) n += E.stepHit(t, k) ? 1 : 0; const auto& r = S.rings[i];
      static const char* G[] = { "euclid", "hand", "chance", "turing", "map", "life", "reply", "chaos" }; o << (i ? " | " : "") << (i < A.view.rings.size() ? A.view.rings[i].name : String()) << " " << G[jlimit(0, 7, (int)t.mode)] << " " << n << (t.mute ? " muted" : "") << " " << rows::notesValue(t) << ", " << sounds::value(r) << (r.vol != 1 ? " level " + String(roundToInt(r.vol * 100)) : String()); } });
    std::printf("%6.1f s  %2d touches  %-34s %s%s [%s]\n", (Time::getMillisecondCounterHiRes() - t0_) / 1000, touches_, s.toRawUTF8(), A.playing() ? "playing" : "stopped", A.view.parts > 1 ? (", " + String::charToString((juce_wchar)('A' + A.view.part))).toRawUTF8() : "", o.toRawUTF8()); std::fflush(stdout);
  }
  void timerCallback() override {
    const double now = Time::getMillisecondCounterHiRes(); if (now - last_ > 4) last_ += App::get().renderOffline((now - last_) / 1000) * 1000;   // (what was rendered, not what was asked for: rounded up each time, it ran up to 1.8 times too fast)
    while (k_ < todo_.size() && now >= next_){
      const Do& d = todo_[k_]; const double was = next_; const int f = jlimit(0, 1, d.n);
      if (d.what == 'd'){ at_[f] = { d.x, d.y }; touches_++; held_[f] = nullptr; send(f, true); }
      else if (d.what == 'u') send(f, false);
      else if (d.what == 'e'){ auto* o = List::top(); int at = -1; if (o) for (int q = 0; q < (int)o->lines().size() && at < 0; q++) if (o->lines()[(size_t)q].text.startsWithIgnoreCase(d.s)) at = q; if (at < 0) say("no line " + d.s); else { at_[0] = o->localPointToGlobal(o->lineArea(at).getCentre()).toFloat(); touches_++; held_[0] = nullptr; send(0, true); } }
      else if (d.what == 'r'){ auto& R = view_.screen.rings; if (d.n){ App::get().select(d.n - 1); R.setZoom(2); } else R.setZoom(0); view_.screen.resized(); next_ = was + 500; }
      else if (d.what == 'N') nameRing(&view_.screen, App::get().sel);
      else if (d.what == 'f'){ Component* on = nullptr; auto& D = Desktop::getInstance(); for (int i = D.getNumComponents(); --i >= 0 && !on;) if (D.getComponent(i)->isVisible()) on = saying(*D.getComponent(i), d.s);
        if (!on) say("no key " + d.s); else { at_[0] = on->localPointToGlobal(on->getLocalBounds().getCentre()).toFloat(); touches_++; held_[0] = nullptr; send(0, true); } }
      else if (d.what == 'w') next_ = was + d.n;
      else if (d.what == 'm'){ if (move_ == 0) from_ = at_[f]; const int n = jmax(1, d.ms / 12); move_++; at_[f] = from_ + (Point<float>(d.x, d.y) - from_) * ((float)move_ / (float)n); send(f, true); next_ = was + 12; if (move_ < n) return; move_ = 0; }
      else if (d.what == 'k'){ if (d.n == 4 && !goBack(view_)) say("Back: it leaves Euclid"); }
      else if (d.what == 's') say(d.s);
      else if (d.what == 'l'){ List::closeAll(); App::get().loadPreset(d.s); next_ = was + 300; }
      else if (d.what == 'n'){ List::closeAll(); ringNamed(App::get().sel, d.n); next_ = was + 300; }
      else if (d.what == 'x'){ if (auto* aw = dynamic_cast<AlertWindow*>(ModalComponentManager::getInstance()->getModalComponent(0))) if (auto* t = aw->getTextEditor("name")){ t->selectAll(); t->insertTextAtCaret(d.s); } }   // (not at once: JUCE sets a new field's text again a moment later)
      else if (d.what == 'p'){ Image img(Image::RGB, view_.getWidth() * 2, view_.getHeight() * 2, true); Graphics g(img); auto& D = Desktop::getInstance();
        for (int i = 0; i < D.getNumComponents(); i++){ auto* c = D.getComponent(i); if (c->isVisible()) g.drawImageTransformed(c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f), AffineTransform::translation((float)c->getScreenX() * 2, (float)c->getScreenY() * 2)); }
        const File to = out_.getChildFile(d.s + ".png"); to.deleteFile(); FileOutputStream os(to); PNGImageFormat().writeImageToStream(img, os); }
      k_++;
    }
    if (k_ >= todo_.size() && now >= next_){ stopTimer(); const int over = ModalComponentManager::getInstance()->getNumModalComponents(); say("the end" + (over ? ", " + String(over) + " open" : String())); JUCEApplication::getInstance()->quit(); }
  }
  MainView view_; File out_; int h_; std::vector<Do> todo_; size_t k_ = 0; double t0_, last_, next_; int touches_ = 0, move_ = 0;
  Point<float> at_[2], from_; Component::SafePointer<Component> held_[2];
};

class EuclidApplication : public JUCEApplication {
public:
  const String getApplicationName() override { return "Euclid"; }
  const String getApplicationVersion() override { return "0.20.1"; }
  bool moreThanOneInstanceAllowed() override { return getCommandLineParameters().contains("--snapshot") || getCommandLineParameters().contains("--playset") || getCommandLineParameters().contains("test"); }   // (tests side by side: each with a HOME of its own)

  void initialise(const String& cmd) override {
    app = std::make_unique<App>();
    crash::install(app->dataDir().getChildFile("crashes"), getApplicationVersion());   // a crash leaves a report for next time
    auto args = StringArray::fromTokens(cmd, true);
    if (args.contains("--crashtest")){ crash::crumb("about to crash on purpose"); volatile int* p = nullptr; *p = 1; }   // (the report's own test)
    for (auto* a : { "--snapshot", "--playset", "--miditest", "--linktest", "--osctest", "--savetest", "--screentest" }) if (args.contains(a)) Screen::guideOff = true;   // no tour over tests
   #if ! (JUCE_ANDROID || JUCE_IOS)
    for (auto& a : args) if (a.startsWith("--") && (a.endsWith("test") || a == "--snapshot" || a == "--playset")) App::patternsForTests = File(CharPointer_UTF8(EUCLID_TEST_PATTERNS));   // (four patterns of our own that the app doesn't have)
    if (args.contains("--snapshot")){ snapshot(args); return; }
    if (const int k = args.indexOf("--playset"); k >= 0){ const auto cwd = File::getCurrentWorkingDirectory(); int w = 411, h = 914; for (auto& q : args) if (q.startsWith("size=")){ w = q.substring(5).getIntValue(); h = q.fromFirstOccurrenceOf("x", false, false).getIntValue(); } set = std::make_unique<SetPlayer>(cwd.getChildFile(args[k + 1]), cwd.getChildFile(args[k + 2]), w, h, 24); return; }
    if (args.contains("--miditest")){ midiTest(); return; }
    if (args.contains("--linktest")){ linkTest(); return; }
    if (args.contains("--osctest")){ oscTest(args); return; }
    if (args.contains("--savetest")){ saveTest(); return; }
    if (args.contains("--leveltest")){ levelTest(); return; }
    if (args.contains("--exporttest")){ exportTest(); return; }
    if (args.contains("--pulltest")){ pullTest(); return; }
    if (args.contains("--screentest")){ String part; for (auto& a : args) if (a.startsWith("only=")) part = a.substring(5); screenTest(part); return; }
   #endif   // (a phone never asks for the checks: not called there, they aren't in its library either)
    app->startAudio();
    window = std::make_unique<Window>();
    if (auto f = crash::takePending(); f.existsAsFile())   // it crashed last time: offer the report
      Timer::callAfterDelay(1200, [f]{
        static ScopedMessageBox box;
        box = AlertWindow::showScopedAsync(MessageBoxOptions().withIconType(MessageBoxIconType::NoIcon).withTitle("Euclid closed unexpectedly")
                .withMessage("It wrote down what happened. Share the report so it can be fixed?").withButton("SHARE").withButton("NOT NOW"),
              [f](int r){ if (r == 1) shareCrashes({ f }); });
      });
  }
  void shutdown() override {
    // dialogs (Audio, MIDI) hold on to the audio device manager: they go first
    for (int i = Desktop::getInstance().getNumComponents(); --i >= 0;)
      if (auto* d = dynamic_cast<DialogWindow*>(Desktop::getInstance().getComponent(i))) delete d;
    ModalComponentManager::deleteInstance();   // (and what's open over the screen: a page, a list, a box. JUCE keeps those itself and would let go of them last, after the app they ask)
    set.reset(); window.reset(); app.reset();
  }
  void systemRequestedQuit() override { quit(); }
  // Android's Back: what's open closes, one thing at a time (goBack). On the main screen it leaves Euclid, as Home does: the music goes on
  bool backButtonPressed() override {
    MessageManager::callAsync([]{ auto* a = dynamic_cast<EuclidApplication*>(JUCEApplication::getInstance());   // (later: what closes may be the window this came from)
      if (a && a->window && a->window->view && !goBack(*a->window->view)) phone::leave(); });
    return true;
  }
  void suspended() override {   // off the screen: a finger that was on a key is gone with it
    eui::LivingKey::cancelTouch(); eui::ScopeView::cancelTouch(); Screen::touchesLost();
    if (app){ app->cancelPreview(); app->keepNow(); app->saveSettings(); app->setAway(true); }
  }
  void resumed() override {   // opened behind the lock screen (Android does that after an update), it was laid out without the system bars' room, and stayed so
    if (app) app->setAway(false);
    MessageManager::callAsync([]{ phone::shareDone(); });
   #if JUCE_ANDROID
    for (int ms : { 700, 1800 }) Timer::callAfterDelay(ms, [this]{
      auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay(); auto* p = window ? window->getPeer() : nullptr; if (!d || !p || Desktop::getInstance().getKioskModeComponent() != window.get()) return;
      if (p->getBounds().getHeight() >= d->totalArea.getHeight() && p->getBounds().getWidth() >= d->totalArea.getWidth()) return;
      p->setFullScreen(true); window->setBounds(d->totalArea);
    });
   #endif
  }

private:
  struct Window : public DocumentWindow {
    Window() : DocumentWindow("Euclid", look::bg, DocumentWindow::allButtons){
      setUsingNativeTitleBar(true);
      setContentOwned(view = new MainView(), true);
     #if JUCE_ANDROID || JUCE_IOS
      setFullScreen(true);
      Desktop::getInstance().setKioskModeComponent(this, false);
      MainView::allowTurning(view->useNew);
     #else
      setResizable(true, false); centreWithSize(1133, 744);
     #endif
      if (view->useNew && phone::animations()) view->open();   // (before it's seen: its first picture is the start screen's)
      setVisible(true);
    }
    void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    MainView* view = nullptr;
  };

  void snapshot(const StringArray& a){
    const int i = a.indexOf("--snapshot");
    const int w = a[i + 1].getIntValue(), h = a[i + 2].getIntValue(); const File out(File::getCurrentWorkingDirectory().getChildFile(a[i + 3].unquoted()));
    auto opt = [&](const String& k, const String& d){ for (auto& s : a) if (s.startsWith(k + "=")) return s.fromFirstOccurrenceOf("=", false, false); return d; };
    look::setGraphite(opt("screen", "classic") == "new");
    app->loadPreset(opt("preset", "Live").replaceCharacter('_', ' '));   // (a demo: underscores for its spaces)
    if (opt("moves", "0") == "1") everyMove(*app);
    { const auto nm = StringArray::fromTokens(opt("names", "").replaceCharacter('_', ' '), ",", ""); for (int k = 0; k < nm.size(); k++) app->renameRing(k, nm[k]); }   // the rings called these: names=Loop,Vox_one
    if (const String ow = opt("lanes", ""); ow.isNotEmpty()) app->edit([&](Engine& E, Sound&){ auto& t = E.rings[(size_t)opt("sel", "0").getIntValue()];   // values with a length of their own: lanes=0:3,2:5 (which:how long); lanepage=1: the lit one's page
      for (auto& q : StringArray::fromTokens(ow, ",", "")){ auto& L = t.own[(size_t)jlimit(0, 3, q.getIntValue())]; const int l = jlimit(0, 3, q.getIntValue()); L.n = q.fromFirstOccurrenceOf(":", false, false).getIntValue(); for (int k = 0; k < L.n; k++) L.a[(size_t)k] = l == 0 ? 120 - 25 * (k % 4) : l == 1 ? 1 - 0.25 * (k % 4) : l == 2 ? 1 + k % 3 : 0.5 * (k % 4); } });
    if (const String to = opt("hand", ""); to.isNotEmpty()) app->edit([&](Engine& E, Sound&){ const int i = opt("sel", "0").getIntValue();   // hand=s.ti,a.lv: what a hand did to those, on the ring; lit=1: AUTOMATE lit; large=1: the line under Tone, large
      for (auto& d : StringArray::fromTokens(to, ",", "")) if (const int l = E.motionLane(i, d.toStdString(), true); l >= 0){ euclid::MotionLine q; q.bars = 2; E.setMotion(i, l, q.drawn(0, -0.3, 0.3, 0.4).drawn(0.3, 0.4, 0.6, -0.2).drawn(0.6, -0.2, 1, 0.3)); } });
    if (opt("lit", "0") == "1") app->recMoves = true;
    if (opt("locked", "0") == "1") app->edit([](Engine& E, Sound&){ E.keepSeed = 7; });   // locked=1: RUN LOCKED
    if (opt("line", "").isNotEmpty()) app->edit([&](Engine& E, Sound&){ const int i = opt("sel", "0").getIntValue(); E.setLine(i, true); euclid::lengthTo(E.rings[(size_t)i].line, opt("line", "5").getIntValue()); });   // the ring's notes from a line, so long
    for (int k = 1; k < opt("parts", "1").getIntValue(); k++){ app->refresh(); app->newPart(); app->edit([k](Engine& E, Sound&){ auto& t = E.rings[(size_t)k % E.rings.size()]; t.mute = !t.mute; auto& q = E.rings[(size_t)(k * 3) % E.rings.size()]; q.k = 1 + (q.k + 2 * k) % jmax(2, q.n / 2); E.ringChanged((k * 3) % (int)E.rings.size()); }, false); }   // parts=3: A, B and C, each a little other
    if (opt("part", "").isNotEmpty()){ app->refresh(); app->goPart(opt("part", "0").getIntValue()); }
    app->sel = opt("sel", "0").getIntValue();
    const String lane = opt("lane", "Hits"); static const char* L[] = { "Hits", "Velocity", "Chance", "Repeat", "Gate", "Tone", "Lane A", "Lane B" };
    for (int k = 0; k < 8; k++) if (lane == L[k]) app->lane = (Lane)k;
    if (opt("x", "").isNotEmpty()) app->edit([&](Engine& E, Sound&){ E.globals["xy.x"] = opt("x", "0.5").getDoubleValue(); E.globals["xy.y"] = opt("y", "0.5").getDoubleValue(); E.globals["m1"] = 0.35; E.globals["m4"] = 0.6; }, false);
    app->play(); app->renderOffline(opt("secs", "4").getDoubleValue());
    if (opt("dialog", "") == "osc"){
      if (opt("osc", "") .isNotEmpty()) app->setOsc(true, opt("osc", ""), 9000, 30);
      std::unique_ptr<AlertWindow> aw(makeOscDialog()); aw->setVisible(true);
      auto img = aw->createComponentSnapshot(aw->getLocalBounds(), true, 2.0f);
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os);
      app->setOsc(false);
      MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); }); return;
    }
    if (opt("page", "") == "step"){
      StepEditor se(opt("sel", "0").getIntValue(), opt("step", "0").getIntValue()); se.setSize(w, h); app->refresh(); se.resized(); app->refresh();
      auto img = se.createComponentSnapshot(se.getLocalBounds(), true, 2.0f);
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os);
      MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); }); return;
    }
    if (opt("page", "") == "about"){
      look::setGraphite(true); auto p = makeAbout(); p->setSize(w, h); Image img(Image::RGB, w * 2, h * 2, true); { Graphics g(img); g.fillAll(look::panel); g.drawImageTransformed(p->createComponentSnapshot(p->getLocalBounds(), true, 2.0f), {}); }
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os); quit(); return;
    }
    if (opt("page", "") == "patterns"){   // (as high as asked: all of it, without scrolling)
      SongPage sp; sp.setSize(w - 28, h); sp.resized(); sp.tick(); Image img(Image::RGB, w * 2, h * 2, true); { Graphics g(img); g.fillAll(look::panel); g.drawImageAt(sp.createComponentSnapshot(sp.getLocalBounds(), true, 2.0f), 28, 0); }
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os); quit(); return;
    }
    if (opt("page", "") == "export"){   // files=7 (1 the mix, 2 the rings, 4 MIDI) song=1 bars=8 loop=0 state=working|done|full
      look::setGraphite(true); ExportSpec sp; sp.bars = opt("bars", "8").getIntValue(); sp.loop = opt("loop", "1") == "1"; const int f = opt("files", "5").getIntValue(); sp.mix = f & 1; sp.rings = f & 2; sp.midi = f & 4; sp.song = opt("song", "0") == "1";
      if (opt("slots", "0") == "1"){ app->saveSlot(0, "One"); app->saveSlot(1, "Two"); euclid::Song sg; sg.rows = { { 0, 8, 0 }, { 1, 16, 0 }, { 0, 8, 0 } }; app->setSong(sg); } else app->setSong({});
      if (opt("way", "0") == "1"){ app->refresh(); app->newPart(); euclid::Section x; x.p = 1; x.b = 8; app->setSection(1, x); x.then = euclid::Section::GO_TO; x.to = 0; x.chance = 50; app->addSection(2, x); }   // way=1: a song with a road in it, half the times
      app->setExportChoice(sp); const String st = opt("state", ""); ExportPage p; p.fit(w, h);
      if (st == "done" || st == "full"){ if (st == "full") Exporter::roomForTests = 90000000; p.go.onClick(); while (!app->exporter->done) Thread::sleep(10); p.tick(); }
      if (st == "working") p.go.set(true, false, 0.62f);
      auto img = p.createComponentSnapshot(p.getLocalBounds().withHeight(h), true, 2.0f); if (app->exporter && !app->exporter->files.isEmpty()) app->exporter->files[0].getParentDirectory().deleteRecursively();
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os); app->exporter.reset(); quit(); return;
    }
    if (opt("page", "") == "audio"){   // ways=... (phone::waysForTests, | between the lines and _ in it) way=<key> room=0..2 drops=12
      if (opt("ways", "").isNotEmpty()) phone::waysForTests() = opt("ways", "").replace("|", "\n").replace(",", "\t").replace("_", " ");
      if (opt("way", "").isNotEmpty()) app->setWayOut(opt("way", "").replace("_", " ")); app->setRoom((Room)opt("room", "0").getIntValue()); app->countDropouts(opt("drops", "0").getIntValue());
      AudioPage p; p.fit(w, h); p.tick();
      auto img = p.createComponentSnapshot(p.getLocalBounds().withHeight(h), true, 2.0f); out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os);
      MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); }); return;
    }
    if (opt("page", "") == "midi"){
      auto mp = makeMidi(); mp->setSize(w, h);
      auto img = mp->createComponentSnapshot(mp->getLocalBounds(), true, 2.0f);
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os);
      MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); }); return;
    }
    auto view = std::make_shared<MainView>(); MainView& v = *view; v.useNew = opt("screen", "classic") == "new"; look::setGraphite(v.useNew);
    if (opt("inset", "").isNotEmpty()){ auto q = StringArray::fromTokens(opt("inset", ""), ",", ""); v.insets = BorderSize<int>(q[0].getIntValue(), q[1].getIntValue(), q[2].getIntValue(), q[3].getIntValue()); }   // top,left,bottom,right
    v.screen.foot = opt("foot", "0").getIntValue();   // the home swipe's strip
    v.setSize(w, h);
    if (opt("lead", "0") == "1") app->playPiece(true); if (opt("next", "").isNotEmpty()){ app->refresh(); app->goPart(opt("next", "0").getIntValue()); }   // (the song leading; a letter waiting for its bar)
    v.screen.ctx.setTab(opt("tab", "0").getIntValue());
    v.screen.sheet = opt("sheet", "0").getIntValue();
    v.navSel = opt("nav", "Play"); v.editSel = opt("edit", "Grid"); v.sideSel = opt("side", "Mod"); v.performing = opt("perform", "0") == "1" || v.navSel == "Perform";
    app->refresh(); v.resized(); app->refresh(); app->refresh();
    app->refresh(); v.resized();
    if (v.useNew){
      if (opt("master", "0") == "1" && v.screen.rings.onHoldHub) v.screen.rings.onHoldHub();
      v.screen.ctx.setTab(opt("tab", "0").getIntValue());
      if (opt("lock", "").isNotEmpty()) v.screen.setLock(opt("lock", "0.0").upToFirstOccurrenceOf(".", false, false).getIntValue(), opt("lock", "0.0").fromFirstOccurrenceOf(".", false, false).getIntValue());
      if (opt("deja", "").isNotEmpty()) app->edit([&](Engine& E, Sound&){ E.dejaVu = opt("deja", "0").getDoubleValue(); });
      if (opt("lfo", "0") == "1") app->edit([](Engine& E, Sound&){ for (int i : { 0, 4 }) if (i < (int)E.rings.size()){ euclid::ModRoute r; r.s = "lfo1"; r.d = "q.vel"; r.a = 0.8; E.rings[(size_t)i].mod.routes.push_back(r); E.rings[(size_t)i].mod.lfo[0].r = 2; } });
      if (opt("chaos", "").isNotEmpty()){ const int ci = opt("chaos", "0").getIntValue(); const double cc = opt("c", "0.8").getDoubleValue();
        app->edit([ci, cc](Engine& E, Sound&){ if (ci < (int)E.rings.size()){ E.setMode(ci, euclid::Mode::Chaos); E.rings[(size_t)ci].lg.c = cc; E.ringChanged(ci); } }); }
      if (opt("macros", "0") == "1") app->edit([](Engine& E, Sound&){   // M1 into two rings' sound, M2 into a ring's chance
        auto add = [&](int i, const char* s, const char* d, double a){ if (i < (int)E.rings.size()){ euclid::ModRoute r; r.s = s; r.d = d; r.a = a; E.rings[(size_t)i].mod.routes.push_back(r); } };
        add(0, "m1", "k.dc", 0.5); add(4, "m1", "s.ti", 0.7); add(4, "m1", "s.co", 0.4); add(2, "m2", "q.ch", -0.6);
        E.globals["m1"] = 0.7; E.globals["m2"] = 0.3; });
      if (opt("cond", "").isNotEmpty()) app->edit([&](Engine& E, Sound&){ for (auto& t : E.rings) for (auto& c : t.cells){ c.pin = c.pin ? c.pin : 1; c.cd = opt("cond", "").replaceCharacter('.', ':').toStdString(); } });   // a condition on every step (1.4 for 1 of 4)
      if (opt("accent", "").isNotEmpty()) app->edit([&](Engine& E, Sound&){ for (auto& t : E.rings) t.ac = opt("accent", "0").getDoubleValue(); });
      if (opt("sound", "").isNotEmpty()) app->edit([&](Engine&, Sound& S){   // the ring's sound: a starting one (sound=2), or an engine's model (sound=plaits:9)
        auto& r = S.rings[(size_t)app->sel]; const String q = opt("sound", "1"); const bool own = q.contains(":"); r.hasSyn = true; r.syn = sounds::settings(own ? 1 : q.getIntValue()); if (own){ r.syn = {}; r.syn.k = q.upToFirstOccurrenceOf(":", false, false).toStdString(); r.syn.m = q.fromFirstOccurrenceOf(":", false, false).getIntValue(); } });
      v.screen.rings.setZoom(opt("zoom", "0").getIntValue());
      if (opt("face", "").isNotEmpty()) v.screen.setFace(opt("face", "-1").getIntValue());   // the key whose controls show (-1: the play keys)
      if (opt("scope", "").isNotEmpty()) v.screen.rings.scopeMode = opt("scope", "0").getIntValue();
      if (opt("page", "").isNotEmpty()){ v.screen.openPage(opt("page", "0").getIntValue()); if (opt("tab", "").isNotEmpty()) v.screen.ctx.setTab(opt("tab", "0").getIntValue()); }
      if (opt("lock", "").isNotEmpty()) v.screen.setLock(opt("lock", "0.0").upToFirstOccurrenceOf(".", false, false).getIntValue(), opt("lock", "0.0").fromFirstOccurrenceOf(".", false, false).getIntValue());
      v.screen.resized(); v.screen.rings.settle();
      for (int k = 0; k < 4; k++){ app->renderOffline(0.02); app->refresh(); v.screen.frame(); }
      if (opt("kept", "0") == "1") v.screen.rings.flash();
      if (const String ow = opt("own", ""); ow.isNotEmpty()){   // own=1:sound.wav, your own sound on the ring; 2:sound.wav, kept, under a demo that has its own
        app->loadSample(app->sel, URL(File(ow.substring(2)))); if (ow[0] == '2') app->loadPreset(opt("preset", "Live").replaceCharacter('_', ' ')); app->refresh(); v.screen.frame(); }
      if (opt("opening", "").isNotEmpty()){ v.addToDesktop(0); v.setVisible(true); v.open(); v.opening->at(opt("opening", "0").getDoubleValue()); }   // the opening, so many seconds in
      if (const String rc = opt("rec", ""); rc.isNotEmpty()){ if (rc == "3") App::REC_MAX = 37; if (rc == "4") App::REC_MAX = 8; app->toggleRec(); std::vector<float> l(256), r(256); float* o[2] = { l.data(), r.data() }; for (int k = 0; k < 1500; k++) app->audioDeviceIOCallbackWithContext(nullptr, 0, o, 2, 256, {}); app->timerTick(); if (rc == "2") app->toggleRec(); app->timerTick(); v.screen.top.tick(); }   // a take on its way; (2) just stopped; (3) in its last half minute; (4) ended by itself
      if (opt("guide", "").isNotEmpty()){ v.screen.showGuide(); for (int k = 0; k < opt("guide", "0").getIntValue(); k++) v.screen.guide.next(); v.screen.guide.settle(); }
      if (opt("touch", "").isNotEmpty()){ const int k = opt("touch", "1").getIntValue(); v.screen.bank->setActive(k); if (k > 0) v.screen.rings.touchMacro(k - 1, true); v.screen.frame(); }
      if (opt("row", "0") == "1"){ v.screen.rings.openRow(true); if (opt("face", "").isNotEmpty()) v.screen.setFace(opt("face", "-1").getIntValue()); v.screen.frame(); v.screen.rings.settle(); v.screen.frame(); }   // the grid: the selected ring's row, opened
      if (opt("rowlane", "").isNotEmpty()) v.screen.rings.rowLane = opt("rowlane", "0").getIntValue();
      if (opt("lanepage", "0") == "1"){ app->refresh(); v.screen.setLane(v.screen.rings.rowLane); v.screen.frame(); v.screen.rings.settle(); }
      if (opt("row", "0") == "1" && opt("lock", "").isNotEmpty()){ v.screen.setLock(app->sel, opt("lock", "0.0").fromFirstOccurrenceOf(".", false, false).getIntValue()); v.screen.frame(); }
      for (int k = opt("pg", "0").getIntValue(); --k >= 0;) v.screen.panel.nextPage();
      if (opt("turn", "").isNotEmpty()) for (auto* c : v.screen.panel.getChildren()) if (c->isVisible() && c->getName() == opt("turn", "")){ app->refresh(); if (auto* b = dynamic_cast<ValueBar*>(c)) b->moved.tap(); else if (auto* n = dynamic_cast<rows::NumRow*>(c)) n->moved.tap(); c->repaint(); }   // that row's name tapped
      if (opt("large", "0") == "1"){ app->refresh(); for (auto* c : v.screen.panel.getChildren()) if (auto* b = dynamic_cast<ValueBar*>(c)) if (b->isVisible() && b->p.dst == "s.ti") v.screen.openLine(b->p, app->sel); }
      if (opt("list", "").isNotEmpty()){   // the k-th list on the page, opened
        int k = opt("list", "0").getIntValue(); for (auto* c : v.screen.panel.getChildren()) if (auto* p = dynamic_cast<rows::PickRow*>(c)) if (p->isVisible() && k-- == 0) p->showAll();
        v.screen.surface.settle();
      }
      if (opt("row", "0") == "1"){ v.screen.frame(); v.screen.rings.settle(); }
      if (opt("open", "0") != "0"){   // a key's tiles (1 Rhythm, 2 Notes, 3 Sound), left open; hover=k: a finger on tile k
        v.screen.faces()[(size_t)jlimit(0, 2, opt("open", "1").getIntValue() - 1)]->open(); v.screen.surface.settle(); v.screen.frame();
        if (opt("mine", "0") != "0"){   // SOUND's tiles: your own (mine=n: n of them saved first)
          static const int K[4] = { 9, 19, 6, 10 }; for (int k = 0; k < opt("mine", "0").getIntValue() - 1; k++){ euclid::RingSound r; r.hasSyn = true; r.syn.k = "plaits"; r.syn.m = K[k % 4]; r.syn.pd = 0.3 + 0.1 * k; sounds::Voice V; sounds::keepMine(k, sounds::called(*sounds::open(V, r.syn, 48)), r, 48); }
          const auto p = v.screen.surface.sideRect().getCentre(); auto e = MouseEvent(Desktop::getInstance().getMainMouseSource(), p, ModifierKeys(), 0, 0, 0, 0, 0, &v.screen.surface, &v.screen.surface, Time::getCurrentTime(), p, Time::getCurrentTime(), 1, false);
          v.screen.surface.mouseDown(e); v.screen.surface.mouseUp(e); v.screen.surface.settle(); v.screen.frame();
        }
        if (opt("hover", "").isNotEmpty()){
          const auto p = v.screen.surface.tileRect(opt("hover", "0").getIntValue()).getCentre();
          v.screen.surface.mouseDown(MouseEvent(Desktop::getInstance().getMainMouseSource(), p, ModifierKeys(), 0, 0, 0, 0, 0, &v.screen.surface, &v.screen.surface, Time::getCurrentTime(), p, Time::getCurrentTime(), 1, false));
          v.screen.surface.settle(); app->renderOffline(0.02); app->refresh(); v.screen.frame();
          if (opt("rest", "0") == "1"){ Thread::sleep(650); v.screen.frame(); v.screen.surface.settle(); }   // (rested on: one of your own can go)
        }
      }
      if (opt("glass", "0") != "0"){   // the glass as the sound; pull=u,y: a finger on the wave there (0..1 across, -1..1 up)
        v.screen.setWave(true); auto& W = *v.screen.wave; auto run = [&W, &v]{ for (int k = 0; k < 400 && !(k > 5 && W.ready()); k++){ Thread::sleep(5); v.screen.frame(); } }; run();
        if (opt("pull", "").isNotEmpty()){
          auto& c = W.scope; const auto a = c.waveArea(); const float u = opt("pull", "").upToFirstOccurrenceOf(",", false, false).getFloatValue(), y = opt("pull", "").fromFirstOccurrenceOf(",", false, false).getFloatValue();
          const Point<float> p(a.getX() + a.getWidth() * u, a.getCentreY() - y * a.getHeight() * 0.42f), q = p.translated(-20, 40);
          auto at = [&](Point<float> z){ return MouseEvent(Desktop::getInstance().getMainMouseSource(), z, ModifierKeys(), 0, 0, 0, 0, 0, &c, &c, Time::getCurrentTime(), q, Time::getCurrentTime(), 1, false); };
          c.mouseDown(at(q)); c.mouseDrag(at(p)); for (int k = 0; k < 60; k++){ Thread::sleep(8); v.screen.frame(); }
        }
        for (int k = 0; k < 20; k++) W.scope.frame();
      }
      if (opt("evolve", "").isNotEmpty()){ app->setEvolve(opt("evolve", "4").getIntValue()); if (opt("frozen", "").isNotEmpty()) app->edit([](Engine& E, Sound&){ E.dejaVu = 0.5; }, false); app->renderOffline(0.05); v.screen.frame(); app->refresh(); if (opt("flash", "").isNotEmpty()) for (int i = 0; i < 8; i++) v.screen.rings.evolved(i); }   // Evolve on; its flash
      if (const String so = opt("solo", ""), mu = opt("mute", ""); so.isNotEmpty() || mu.isNotEmpty()){   // rings solo or muted (solo=0,2)
        app->quiet([&](std::vector<euclid::Ring>& R){ for (auto& k : StringArray::fromTokens(so, ",", "")) R[(size_t)k.getIntValue() % R.size()].solo = true; for (auto& k : StringArray::fromTokens(mu, ",", "")) R[(size_t)k.getIntValue() % R.size()].mute = true; }); app->renderOffline(0.05); v.screen.frame(); }
      if (opt("wait", "").isEmpty()) v.screen.ctx.settle();
      if (opt("wait", "").isEmpty() && v.screen.rings.zoom() == 1) v.screen.rings.settle();
      if (opt("hear", "0") == "1"){   // stopped, the ring heard once (the sound face's scope, the Sound page's)
        if (app->playing()) app->toggle(); app->audition(app->sel);
        std::function<void(Component&)> scopes = [&](Component& c){ for (auto* ch : c.getChildren()){ if (auto* sv = dynamic_cast<eui::ScopeView*>(ch)) sv->frame(); scopes(*ch); } };
        for (int k = 0; k < 4; k++){ app->renderOffline(0.025); app->refresh(); v.screen.frame(); scopes(v); }
      }
    }
    for (auto& k : StringArray::fromTokens(opt("by", ""), ",", "")){ const int r = k[0] - '1'; app->edit([r, k](Engine& E, Sound&){ E.setSelf(r, { k[1] == '?' ? euclid::ByItself::RANDOM : euclid::ByItself::NEXT, (int)(k[2] - '0'), k.substring(3).getIntValue() }); }); }   // by=3?250,5n4100: ring 3 random, every 2, 50%; ring 5 next, every 4, 100%
    if (opt("live", "").isNotEmpty()){   // LIVE: which block each ring is on, "ABC.A" ('.': silent); wait="ABC.A": what they wait for, playing
      const String on = opt("live", ""), wt = opt("waits", ""); v.screen.openSong(true); v.screen.setSide(true); for (int i = 0; i < on.length() && i < (int)app->view.rings.size(); i++) app->launch(i, on[i] == '.' ? Engine::SILENCE : (int)(on[i] - 'A')); if (wt.isNotEmpty() || opt("plays", "0") == "1"){ if (!app->playing()) app->toggle(); app->renderOffline(1.3); for (int i = 0; i < wt.length() && i < (int)app->view.rings.size(); i++) if (wt[i] != '-') app->launch(i, wt[i] == '.' ? Engine::SILENCE : (int)(wt[i] - 'A')); } app->refresh(); if (opt("who", "").isNotEmpty()) v.screen.mix.setWho(opt("who", "0").getIntValue() - 1);   if (opt("back", "0") == "1"){ app->renderOffline(2.5); v.screen.openSong(false); v.screen.rings.setZoom(opt("zoom", "0").getIntValue()); if (opt("row", "0") == "1") v.screen.rings.openRow(true); for (int k = 0; k < 4; k++){ app->renderOffline(0.02); app->refresh(); v.screen.frame(); } v.screen.rings.settle(); } }   // (back=1: and out of it again, to RINGS or GRID)
    if (opt("song", "").isNotEmpty()){   // SONG, on section 1, 2...; more=20: that many sections in all, of other lengths, keys, silent rings and fills
      static const int LEN[6] = { 8, 4, 16, 2, 8, 1 }, FI[4] = { 0, 0, 8, 16 }; const int np = app->view.parts; for (int k = (int)app->piece().rows.size(); k < opt("more", "0").getIntValue(); k++) app->addSection(k, { k % np, LEN[k % 6], k % 5 == 3 ? -2 : 0, k % 3 == 1 ? (k * 37) & 63 : -1, FI[k % 4] });
      for (auto& k : StringArray::fromTokens(opt("roads", ""), ",", "")){   // roads=3g1:50x2,2r: section 3 goes to section 1, half the times, after two times; 2 anywhere (s stay, r random, g go to, e end)
        const int s = k.getIntValue() - 1; auto rows = app->piece().rows; if (!isPositiveAndBelow(s, (int)rows.size())) continue; auto w = rows[(size_t)s]; const String q = k.trimCharactersAtStart("0123456789"); w.then = q[0] == 's' ? euclid::Section::STAY : q[0] == 'r' ? euclid::Section::RANDOM : q[0] == 'e' ? euclid::Section::END : q[0] == 'g' ? euclid::Section::GO_TO : euclid::Section::NEXT; if (q[0] == 'g') w.to = q.substring(1).getIntValue() - 1; if (q.contains(":")) w.chance = q.fromFirstOccurrenceOf(":", false, false).getIntValue(); if (q.contains("x")) w.times = q.fromFirstOccurrenceOf("x", false, false).getIntValue(); app->setSection(s, w); }
      for (auto& k : StringArray::fromTokens(opt("blocks", ""), ",", "")){ const int s = k[0] - '1'; auto rows = app->piece().rows; if (isPositiveAndBelow(s, (int)rows.size())){ auto w = rows[(size_t)s]; w.on[(size_t)jlimit(0, 7, (int)(k[1] - '1'))] = (int8_t)(k[2] == '?' ? (int)euclid::Section::ANY : k[2] - 'A'); app->setSection(s, w); } }   // blocks=23C,14?: section 2, ring 3 has C's block; section 1, ring 4 a random one
      v.screen.openSong(true); v.screen.setSide(false); v.screen.song.pick(opt("song", "1").getIntValue() - 1); if (opt("lead", "0") == "1"){ app->playPiece(true, 1); app->renderOffline(3.2); v.screen.song.follow = true; } app->refresh(); if (const String h = opt("held", ""); h.length() > 1) v.screen.song.own(h[0] - '1', h[1] - '1');
      if (opt("back", "0") == "1"){ v.screen.openSong(false); v.screen.rings.setZoom(opt("zoom", "0").getIntValue()); for (int k = 0; k < 4; k++){ app->renderOffline(0.02); app->refresh(); v.screen.frame(); } v.screen.rings.settle(); } }   // (and back: RINGS, the song round it)
    if (opt("letter", "").isNotEmpty()) v.screen.letters.hold(opt("letter", "0").getIntValue()); if (opt("say", "").isNotEmpty()) v.screen.letters.onSay(opt("say", "").replaceCharacter('_', ' '));   // (a letter's own keys; the short line)
    auto write = [view, w, h, out]{
      auto img = view->createComponentSnapshot(view->getLocalBounds(), true, 2.0f);
      out.deleteFile(); FileOutputStream os(out); PNGImageFormat().writeImageToStream(img, os);
      std::printf("snapshot %dx%d -> %s  (cpu render ok)\n", w, h, out.getFullPathName().toRawUTF8());
      MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
    };
    if (const int ms = opt("wait", "0").getIntValue(); ms > 0) Timer::callAfterDelay(ms, write);   // wait=ms: the animations run first, as they do on a phone
    else write();
  }

  // MIDI out against the clock: play Live for 4 s in real time, check what was sent and when
  void midiTest(){
    struct M { uint8 b0, b1, b2; double t; };
    auto log = std::make_shared<std::vector<M>>(); auto lk = std::make_shared<CriticalSection>();
    app->setLink(false);
    app->midi.mode = MidiOut::NotesClock;
    app->midi.tap = [log, lk](const uint8* b, int n, double t){ const ScopedLock l(*lk); log->push_back({ b[0], n > 1 ? b[1] : (uint8)0, n > 2 ? b[2] : (uint8)0, t }); };
    app->loadPreset("Live");
    const double t0 = Time::getMillisecondCounterHiRes();
    app->play();
    const int B = 256; std::vector<float> L(B), R(B); const float* in[1] = { nullptr }; float* out[2] = { L.data(), R.data() };
    for (int k = 0; k < (int)(4.0 * 48000 / B); k++){
      while (Time::getMillisecondCounterHiRes() - t0 < k * B / 48.0) Thread::sleep(1);
      app->audioDeviceIOCallbackWithContext(in, 0, out, 2, B, {});
    }
    app->stop(); Thread::sleep(300);
    const ScopedLock l(*lk);
    int on = 0, off = 0, clk = 0, start = 0, stop = 0, cc = 0; double firstClock = -1, lastClock = 0; std::map<int, int> perCh;
    for (auto& m : *log){ const int ty = m.b0 & 0xF0;
      if (m.b0 == 0xF8){ clk++; if (firstClock < 0) firstClock = m.t; lastClock = m.t; } else if (m.b0 == 0xFA) start++; else if (m.b0 == 0xFC) stop++;
      else if (ty == 0x90){ on++; perCh[(m.b0 & 15) + 1]++; } else if (ty == 0x80) off++; else if (ty == 0xB0) cc++; }
    const double bpm = clk > 1 ? 60000.0 / ((lastClock - firstClock) / (clk - 1) * 24) : 0;
    double prev = -1, worst = 0; const double want = 60000.0 / (124 * 24);
    for (auto& m : *log) if (m.b0 == 0xF8){ if (prev >= 0) worst = jmax(worst, std::abs(m.t - prev - want)); prev = m.t; }
    std::printf("clock jitter: worst %.2f ms off the %.2f ms tick\n", worst, want);
    std::printf("midi test: %d note-ons, %d note-offs, %d CCs, start %d, stop %d, %d clock ticks (%.2f BPM measured)\n", on, off, cc, start, stop, clk, bpm);
    for (auto& [ch, n] : perCh) std::printf("  channel %d: %d notes\n", ch, n);
    MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }

  // Link against a second peer in this process at 98 BPM: tempo taken, start on its bar, beat kept
  void linkTest(){
    LinkSync other; other.enable(true);
    { const auto t = other.micros(); other.setTempo(98, t); }
    app->setLink(true);
    const int B = 256; std::vector<float> L(B), R(B); const float* in[1] = { nullptr }; float* out[2] = { L.data(), R.data() };
    const double t0 = Time::getMillisecondCounterHiRes(); int k = 0;
    auto runFor = [&](double secs){ const int end = k + (int)(secs * 48000 / B); for (; k < end; k++){ while (Time::getMillisecondCounterHiRes() - t0 < k * B / 48.0) Thread::sleep(1); app->audioDeviceIOCallbackWithContext(in, 0, out, 2, B, {}); } };
    runFor(3);
    std::printf("link test: peers %d, tempo here %.2f (other 98)\n", app->link.peers(), app->view.bpm);
    app->refresh(); std::printf("  view bpm %.2f\n", app->view.bpm);
    app->play(); runFor(8);
    double worst = 0;
    for (int j = 0; j < 20; j++){
      runFor(0.25);
      double gs = 0, bpm = 0; app->read([&](const Engine& E, const Sound& S){ gs = E.stepCount() - (E.nextTime() - S.now()) / E.stepDur(); bpm = E.bpm; });
      const auto st = other.at(other.micros());
      double err = std::fmod(st.beat - gs / 4.0, 4.0); if (err > 2) err -= 4; if (err < -2) err += 4;
      worst = jmax(worst, std::abs(err));
      if (j % 5 == 0) std::printf("  beat other %.3f, here %.3f, bpm here %.3f\n", st.beat, gs / 4, bpm);
    }
    app->setLink(false);
    std::printf("  worst beat difference over 5 s: %.3f beats (%.1f ms; includes the %.1f ms output latency of this test)\n", worst, worst * 60000 / 98, 0.0);
    MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }

  // every model of the two synths: has it a steady wave to hold (how alike one turn is to the next, 0 to 1), and how much of
  // the way to a finger a pull brings its next hit (the median of 24 pulls, five moves each, from three settings)? Ten seconds
  void pullTest(){
    struct Line { String text; }; std::vector<std::pair<const char*, int>> all; for (const char* k : { "plaits", "braids" }) for (int m = 0; m < sounds::models(k).size(); m++) all.push_back({ k, m });
    std::vector<Line> out(all.size()); std::atomic<size_t> next{ 0 }; std::vector<std::thread> pool; const double t0 = Time::getMillisecondCounterHiRes();
    for (int w = 0; w < jmax(2, (int)std::thread::hardware_concurrency() / 2); w++) pool.emplace_back([&]{
      sounds::Voice V;
      for (size_t i; (i = next++) < all.size();){
        euclid::SynthSettings s; s.k = all[i].first; s.m = all[i].second; s.pd = 0.6; s.sh = 0.4; std::vector<float> x, gain, two, alike; uint32_t d = 7 + (uint32_t)i;
        auto rnd = [&]{ d ^= d << 13; d ^= d >> 17; d ^= d << 5; return (float)(d & 0xffff) / 65535.f; };
        for (int g = 0; g < 3; g++){
          static const double SET[3][3] = { { .4, .4, .5 }, { .65, .3, .35 }, { .3, .7, .65 } }; s.ti = SET[g][0]; s.mo = s.co = SET[g][1]; s.ha = SET[g][2];
          V.play(s, 48, 0.4, x); const double P = 48000 / 130.8128;
          for (double t : { 0.054, 0.2 }){ const int a = (int)std::round(std::round(t * 130.8128) * P), n = (int)(2 * P); double best = 0;
            for (int lag = n - 40; lag <= n + 40; lag++){ double xy = 0, xx = 1e-12, yy = 1e-12; for (int j = 0; j < n; j++){ const double p = x[(size_t)(a + j)], q = x[(size_t)(a + j + lag)]; xy += p * q; xx += p * p; yy += q * q; } best = jmax(best, xy / std::sqrt(xx * yy)); } alike.push_back((float)best); }
          for (int q = 0; q < 12; q++){
            sounds::Pull L; L.begin(s, 48, 0.054); std::vector<sounds::Finger> at{ { 0.1f + 0.8f * rnd(), 1.6f * rnd() - 0.8f } }; if (q >= 8) at.push_back({ 0.1f + 0.8f * rnd(), 1.6f * rnd() - 0.8f });
            std::array<float, sounds::TURN> w; V.play(s, 48, 0.1, x); eui::scope::turns(x.data(), x.size(), 48000, 130.8128, 0.054, w.data(), sounds::TURN);
            const float before = std::sqrt(sounds::Pull::miss(w, at)); for (int k = 0; k < 5; k++) L.step(V, at);
            V.dice = 4711 + (uint32_t)q; V.play(L.now(), 48, 0.1, x); V.dice = 0x21; eui::scope::turns(x.data(), x.size(), 48000, 130.8128, 0.054, w.data(), sounds::TURN);   // (the next hit, its noise other noise: is it still there?)
            (q < 8 ? gain : two).push_back(1 - std::sqrt(sounds::Pull::miss(w, at)) / jmax(0.02f, before)); }
        }
        for (auto* v : { &gain, &two, &alike }) std::sort(v->begin(), v->end());
        out[i].text = String(all[i].first[0] == 'p' ? "Tone " : "Wave ") + String(all[i].second).paddedLeft(' ', 2) + " " + sounds::models(all[i].first)[all[i].second].paddedRight(' ', 10) + " alike " + String(alike[alike.size() / 2], 2) + " (least " + String(alike[0], 2) + ")  one finger " + String(roundToInt(gain[12] * 100)).paddedLeft(' ', 4) + "%  two " + String(roundToInt(two[6] * 100)).paddedLeft(' ', 4) + "%"
          + (sounds::pulls(s) ? "" : "  a plain drag");
      }
    });
    for (auto& t : pool) t.join();
    for (auto& l : out) std::printf("%s\n", l.text.toRawUTF8());
    std::printf("%.0f s\n", (Time::getMillisecondCounterHiRes() - t0) / 1000); MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }

  // OSC out to this machine, as TouchDesigner would get it: hits as gates and counts, the beat, each ring, the names
  void oscTest(const StringArray& a){
    auto opt = [&](const String& k, const String& d){ for (auto& x : a) if (x.startsWith(k + "=")) return x.fromFirstOccurrenceOf("=", false, false); return d; };
    if (opt("send", "").isNotEmpty()){   // just send, for a listener outside (td/osc_listen.py)
      app->setLink(false); app->loadPreset(opt("preset", "Broken_techno").replaceCharacter('_', ' '));
      app->setOsc(true, opt("host", "127.0.0.1"), opt("send", "9000").getIntValue(), 0); app->play();
      const int B = 256; std::vector<float> L(B), R(B); const float* in[1] = { nullptr }; float* out[2] = { L.data(), R.data() };
      const double t0 = Time::getMillisecondCounterHiRes(), secs = opt("secs", "4").getDoubleValue();
      for (int k = 0; k < (int)(secs * 48000 / B); k++){ while (Time::getMillisecondCounterHiRes() - t0 < k * B / 48.0) Thread::sleep(1); app->audioDeviceIOCallbackWithContext(in, 0, out, 2, B, {}); if (k % 160 == 0) app->timerTick(); }
      std::printf("sent %u messages\n", app->oscSent()); app->setOsc(false); app->stop();
      MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); }); return;
    }
    struct Rx : OSCReceiver::Listener<OSCReceiver::RealtimeCallback> {
      CriticalSection lk; std::map<String, std::vector<float>> num; std::map<String, StringArray> text;
      void one(const OSCMessage& m){
        const ScopedLock l(lk); const String a = m.getAddressPattern().toString();
        if (m.size() == 1 && m[0].isFloat32()){ num[a].push_back(m[0].getFloat32()); return; }
        String t; for (auto& x : m) t << (x.isString() ? x.getString() : x.isFloat32() ? String(x.getFloat32(), 3) : x.isInt32() ? String(x.getInt32()) : String("?")) << " ";
        text[a].add(t.trim());
      }
      void all(const OSCBundle& b){ for (auto& e : b){ if (e.isMessage()) one(e.getMessage()); else if (e.isBundle()) all(e.getBundle()); } }
      void oscMessageReceived(const OSCMessage& m) override { one(m); }
      void oscBundleReceived(const OSCBundle& b) override { all(b); }
    } rx;
    OSCReceiver numR, txtR;
    int fails = 0;
    auto check = [&](bool ok, const String& what){ std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (!ok) fails++; };
    check(numR.connect(9310) && txtR.connect(9311), "listening on 9310 and 9311");
    numR.addListener(&rx); txtR.addListener(&rx);
    app->setLink(false);
    app->loadPreset("Broken techno");
    check(!app->setOsc(true, "", 9310, 0), "no address: refused");
    check(app->setOsc(true, "127.0.0.1", 9310, 0) && app->oscOn(), "sending to 127.0.0.1:9310");
    app->play();
    const int B = 256; std::vector<float> L(B), R(B); const float* in[1] = { nullptr }; float* out[2] = { L.data(), R.data() };
    const double t0 = Time::getMillisecondCounterHiRes();
    for (int k = 0; k < (int)(3.0 * 48000 / B); k++){
      while (Time::getMillisecondCounterHiRes() - t0 < k * B / 48.0) Thread::sleep(1);
      app->audioDeviceIOCallbackWithContext(in, 0, out, 2, B, {});
      if (k % 160 == 0){ app->timerTick(); }
    }
    Thread::sleep(150);
    app->setOsc(false);
    check(!app->oscOn(), "off");
    Thread::sleep(100);
    const ScopedLock l(rx.lk);
    auto nums = [&](const String& a) -> const std::vector<float>& { static const std::vector<float> none; auto it = rx.num.find(a); return it == rx.num.end() ? none : it->second; };
    const auto& hit = nums("/euclid/ring/1/hit"); const auto& cnt = nums("/euclid/ring/1/count");
    int up = 0, down = 0; for (float v : hit){ if (v > 0) up++; else down++; }
    check(up > 4 && down > 4, "ring 1's hit goes up and back to 0 (" + String(up) + " up, " + String(down) + " down)");
    check(!cnt.empty() && (int)cnt.back() == up && cnt.front() == 1, "ring 1's count goes 1, 2, 3... (" + String(cnt.empty() ? 0.f : cnt.back()) + ")");
    const auto& bpm = nums("/euclid/bpm"); double view = app->view.bpm;
    check(!bpm.empty() && std::abs(bpm.back() - view) < 0.01, "bpm " + String(bpm.empty() ? 0.f : bpm.back()) + " (the pattern's " + String(view) + ")");
    const auto& beat = nums("/euclid/beat"); bool rising = beat.size() > 100; for (size_t i = 1; i < beat.size(); i++) if (beat[i] < beat[i - 1] - 1e-4f) rising = false;
    check(rising && beat.back() > 4, "the beat goes up smoothly (" + String((int)beat.size()) + " values, to " + String(beat.empty() ? 0.f : beat.back(), 2) + ")");
    const auto& ph = nums("/euclid/ring/2/phase"); bool in01 = !ph.empty(); for (float v : ph) if (v < 0 || v >= 1) in01 = false;
    check(in01, "ring 2's phase stays in 0..1 (" + String((int)ph.size()) + " values)");
    check(!nums("/euclid/ring/1/level").empty() && !nums("/euclid/macro/1").empty() && !nums("/euclid/x").empty() && !nums("/euclid/ring/1/len").empty(), "level, macros, x, len there");
    float maxLevel = 0; for (float v : nums("/euclid/ring/1/level")) maxLevel = jmax(maxLevel, v);
    check(maxLevel > 0.01f, "ring 1's level moves (" + String(maxLevel, 3) + " at most)");
    check(rx.text["/euclid/pattern"].contains("Broken techno"), "the pattern's name on the text port");
    check(rx.text["/euclid/ring/1/name"].size() > 0, "ring 1's name: " + rx.text["/euclid/ring/1/name"][0]);
    check(rx.text["/euclid/hit"].size() >= up, "each hit as a row on the text port (" + String(rx.text["/euclid/hit"].size()) + ", e.g. " + rx.text["/euclid/hit"][0] + ")");
    check(rx.text.count("/euclid/chord/name") > 0, "the chord's name");
    // timing: every hit's count arrives about when it's heard (wall clock, from the first)
    std::printf("addresses: %d numeric, %d text\n", (int)rx.num.size(), (int)rx.text.size());
    std::printf("osc test: %d failed\n", fails);
    app->stop();
    MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }

#if defined(__GNUC__) && !defined(__clang__)   // (the checks from here on aren't optimised in the desktop build: they took 40 s of every one. What they check and time is, as ever; Android's compiler is another)
 #pragma GCC push_options
 #pragma GCC optimize ("O0")
#endif
  // the new screen, played with synthetic touches: what each gesture does to the engine, and how long a frame takes
  void screenTest(const String& part){   // only=key: the Rhythm key; only=grid: the grid's open row, a step's pages, the lists; only=play: the play keys always there, one place for each job, one way to edit a step; only=fix: an empty pattern, hits by hand, scenes with their mutes; only=rest: all the others (they can run side by side, each with a HOME of its own)
    auto& A = *app; int fails = 0;
    auto check = [&](bool ok, const String& what){ std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (!ok) fails++; };
    A.loadPreset("Live");
    MainView v; v.useNew = true; look::setGraphite(true); v.setSize(1133, 744); v.resized();
    Screen& sc = v.screen; auto& R = sc.rings;
    auto pump = [&](double secs){ for (double t = 0; t < secs; t += 0.02){ A.renderOffline(0.02); A.timerTick(); sc.frame(); } };
    auto ev = [&](Component& c, Point<float> p, Point<float> down){
      return MouseEvent(Desktop::getInstance().getMainMouseSource(), p, ModifierKeys(), MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation,
                        MouseInputSource::defaultRotation, MouseInputSource::defaultTiltX, MouseInputSource::defaultTiltY, &c, &c, Time::getCurrentTime(), down, Time::getCurrentTime(), 1, false); };
    auto tap = [&](Component& c, Point<float> p){ c.mouseDown(ev(c, p, p)); c.mouseUp(ev(c, p, p)); };
    auto dragPath = [&](Component& c, std::vector<Point<float>> pts, int msEach, bool release = true){
      c.mouseDown(ev(c, pts[0], pts[0]));
      for (size_t k = 1; k < pts.size(); k++){ if (msEach) Thread::sleep(msEach); c.mouseDrag(ev(c, pts[k], pts[0])); }
      if (release) c.mouseUp(ev(c, pts.back(), pts[0]));
    };
    auto ring = [&](int i){ euclid::Ring t; A.read([&](const Engine& E, const Sound&){ t = E.rings[(size_t)i]; }); return t; };
    auto bit = [&](int i, int p){ return R.state().rings[i].hit(p); };
    String untidy; auto tidy = [&]{   // everything showing sits inside the screen, and nothing covers anything else (the chords sit in the top bar's gap)
      std::vector<Component*> vis; for (auto* c : sc.getChildren()) if (c->isVisible()) vis.push_back(c);
      for (size_t a = 0; a < vis.size(); a++){
        if (!sc.getLocalBounds().contains(vis[a]->getBounds())) return false;
        for (size_t b = a + 1; b < vis.size(); b++){
          const bool pair = (vis[a] == &sc.top && vis[b] == &sc.ribbon) || (vis[a] == &sc.ribbon && vis[b] == &sc.top);
          auto quiet = [&](Component* c){ return c == &sc.quietM || c == &sc.quietS || c == &sc.quietWhy || c == &sc.count || c == &sc.movesKey || c == &sc.hint; };   // (M and S, - 6 + and AUTOMATE lie over the glass, on what the rings leave free: the "quiet" and "count" parts see to that)
          if (quiet(vis[a]) != quiet(vis[b]) && (vis[a] == &R || vis[b] == &R || vis[a] == &sc.song || vis[b] == &sc.song || vis[a] == &sc.mix || vis[b] == &sc.mix || vis[a] == sc.wave.get() || vis[b] == sc.wave.get() || vis[a] == &sc.ctx || vis[b] == &sc.ctx)) continue;
          if (pair || vis[a] == &sc.surface || vis[b] == &sc.surface) continue;   // (a key's tiles open over what's there; shut, the surface isn't)
          if (vis[a]->getBounds().intersects(vis[b]->getBounds())){ untidy = "[" + vis[a]->getName() + " " + vis[a]->getBounds().toString() + " / " + vis[b]->getName() + " " + vis[b]->getBounds().toString() + (vis[b] == &sc.hint ? ", the line" : "") + "]"; return false; }
        }
      }
      return !sc.surface.isVisible() || !(sc.surface.getBounds().intersects(R.getBounds()) || sc.surface.getBounds().intersects(sc.faceR.getBounds()));
    };
    auto listFault = [&](List& l, Component& on){   // what's wrong with an open list: a line lower than a key, words cut short, lines over each other or outside, the list off the screen (and none: nothing)
      String w; const auto b = l.getBounds(), in = l.getLocalBounds(); if (!on.getLocalBounds().contains(b)) w << " off the screen " << b.toString();
      for (int k = 0; k < (int)l.lines().size(); k++){ const auto r = l.lineArea(k); const auto& t = l.lines()[(size_t)k].text; if (r.getHeight() < 44) w << " low: " << t; if (r.getWidth() < 60) w << " narrow: " << t; if (!l.whole(k)) w << " cut: " << t; if (r.getX() < 0 || r.getRight() > in.getRight() || (!l.slides() && !in.contains(r))) w << " outside: " << t;
        for (int j = 0; j < k; j++) if (l.lineArea(j).intersects(r)) w << " over another: " << t; if (!l.slides() && (l.titleArea().intersects(r) || (l.foot() && l.foot()->getBounds().intersects(r)))) w << " over the top or the foot: " << t; }
      if (l.titleArea().getHeight() > 0 && l.titleArea().getHeight() < 44) w << " a low top"; if (l.foot() && l.foot()->getHeight() < 44) w << " a low foot"; return w; };
    auto playUp = [&]{ return sc.legend.isVisible() && sc.bank->isVisible() && sc.deck.isVisible() && !sc.panel.isVisible(); };   // the play keys, all of them, and not a key's controls
    if (part.isEmpty() || part == "rest"){
    pump(0.2);
    check(R.state().nRings >= 4, "the rings view reads the live view (" + String(R.state().nRings) + " rings)");

    // the middle: play and stop
    tap(R, R.hubCentre()); pump(0.1); check(A.playing(), "tap the middle: it plays");
    tap(R, R.hubCentre()); pump(0.05); check(!A.playing(), "tap it again: it stops");
    tap(R, R.hubCentre()); pump(0.3);

    // a step: on, then off; undo puts the ring back as it was
    const int hi = 2; const euclid::Mode m0 = ring(hi).mode; int p = -1;
    for (int k = 0; k < R.state().rings[hi].n; k++) if (!bit(hi, k)){ p = k; break; }
    tap(R, R.stepCentre(hi, p)); pump(0.06);
    const bool gridRing = m0 == euclid::Mode::Grid;
    check(ring(hi).mode == m0 && bit(hi, p) && (gridRing ? ring(hi).cells[(size_t)p].on : ring(hi).cells[(size_t)p].pin == 1) && A.sel == hi,
          "tap an empty step: a hit there (yours, over the generator: the ring stays as it was), and the ring is selected");
    tap(R, R.stepCentre(hi, p)); pump(0.06);
    check(!bit(hi, p) && ring(hi).cells[(size_t)p].pin == 0, "tap it again: gone");
    A.undo(); A.undo(); pump(0.06);
    check(ring(hi).mode == m0, "undo twice: the ring is as it was");

    // rotate a Euclid ring by dragging along it, then flick it
    int eu = -1; for (int i = 0; i < R.state().nRings; i++) if (ring(i).mode == euclid::Mode::Euclid){ eu = i; break; }
    if (eu < 0){ A.edit([](Engine& E, Sound&){ E.setMode(1, euclid::Mode::Euclid); E.rings[1].k = 5; E.rings[1].n = 16; E.ringChanged(1); }); eu = 1; pump(0.06); }
    {
      const int n = ring(eu).n, r0 = ring(eu).r; std::vector<bool> before; for (int k = 0; k < n; k++) before.push_back(bit(eu, k));
      const float rad = R.ringRadius(eu); const auto c = R.hubCentre();
      std::vector<Point<float>> pts; for (int k = 0; k <= 20; k++){ const double a = -MathConstants<double>::halfPi + MathConstants<double>::twoPi * (0.2 + 2.0 * k / 20) / n; pts.push_back({ c.x + rad * (float)std::cos(a), c.y + rad * (float)std::sin(a) }); }
      dragPath(R, pts, 0, false); Thread::sleep(100); R.mouseUp(ev(R, pts.back(), pts[0])); pump(0.3);   // (it rests before it lifts: a flick is the next check, and a PC that stalls for a ms made this one)
      bool shifted = true; for (int k = 0; k < n; k++) shifted = shifted && bit(eu, (k + 2) % n) == before[(size_t)k];
      check(ring(eu).r == ((r0 - 2) % n + n) % n && shifted, "drag a Euclid ring two steps clockwise: its hits move two steps on (rotation " + String(r0) + " -> " + String(ring(eu).r) + ")");
      const int r1 = ring(eu).r; pts.clear();
      for (int k = 0; k <= 6; k++){ const double a = -MathConstants<double>::halfPi + MathConstants<double>::twoPi * (0.2 + 1.5 * k / 6) / n; pts.push_back({ c.x + rad * (float)std::cos(a), c.y + rad * (float)std::sin(a) }); }
      dragPath(R, pts, 10); pump(2.0);
      const int moved = ((r1 - ring(eu).r) % n + n) % n;
      check(moved >= 3, "flick it: it spins on and settles on a step (" + String(moved) + " steps)");
      A.undo(); pump(0.05);
    }

    // drag a ring into the middle: muted; out past the edge: solo
    {
      const int i = 3; const bool mu = ring(i).mute; const auto c = R.hubCentre(); const auto s0 = R.stepCentre(i, 0);
      std::vector<Point<float>> in; for (int k = 0; k <= 10; k++) in.push_back(s0 + (c - s0) * (k / 10.f));
      dragPath(R, in, 0); pump(0.06);
      check(ring(i).mute != mu, "drag a ring into the middle: muted");
      dragPath(R, in, 0); pump(0.06);
      check(ring(i).mute == mu, "again: back");
      std::vector<Point<float>> out; for (int k = 0; k <= 10; k++) out.push_back(s0 + (s0 - c) * (k / 10.f * 0.9f));
      dragPath(R, out, 0); pump(0.06);
      check(ring(i).solo, "drag it out past the edge: solo");
      dragPath(R, out, 0); pump(0.06);
      check(!ring(i).solo, "again: back");
    }

    // the middle dragged up: faster; held: the master on the knobs
    {
      double b0 = 0; A.read([&](const Engine& E, const Sound&){ b0 = E.bpm; });
      const auto c = R.hubCentre(); dragPath(R, { c, c.translated(0, -20), c.translated(0, -40) }, 0); pump(0.05);
      double b1 = 0; A.read([&](const Engine& E, const Sound&){ b1 = E.bpm; });
      check(std::abs(b1 - (b0 + 10)) < 0.01, "drag the middle up 40 px: 10 BPM faster (" + String(b0) + " -> " + String(b1) + ")");
      A.edit([b0](Engine& E, Sound&){ E.bpm = b0; }, false);
      R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.06);
      check(R.hubFocus && sc.strip.knob(0).param() && sc.strip.knob(0).param()->label == "Tempo", "hold the middle: the master's on the knobs (tempo first)");
      R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.06);
      check(!R.hubFocus && sc.strip.knob(4).param() && sc.strip.knob(4).param()->label == "Level", "hold it again: the ring's back");
    }

    // a knob: turned up, the selected ring's level follows; while held, the ring lights in its colour
    {
      A.select(1); pump(0.06);
      auto& K = sc.strip.knob(4); double v0 = 0; A.read([&](const Engine&, const Sound& S){ v0 = S.rings[1].vol; });
      const Point<float> k0(K.getWidth() / 2.f, 30);
      K.mouseDown(ev(K, k0, k0)); K.mouseDrag(ev(K, k0.translated(0, -60), k0));
      const bool lit = R.knob == 4;
      K.mouseUp(ev(K, k0.translated(0, -60), k0)); pump(0.05);
      double v1 = 0; A.read([&](const Engine&, const Sound& S){ v1 = S.rings[1].vol; });
      check(std::abs(v1 - jmin(1.5, v0 + 0.5)) < 0.011 && lit && R.knob == -1, "turn LEVEL up 60 px: a third of its range (" + String(v0, 2) + " -> " + String(v1, 2) + "), the ring lit while held");
      A.undo(); pump(0.05);
    }

    // the ring keys: M mutes; the deck: FILL while held, FLOW on and off, another part and back
    {
      auto& L = sc.legend; const bool mu = ring(0).mute;
      HwKey* fill = nullptr; HwKey* flow = nullptr;
      for (auto* ch : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(ch)){ if (k->text == "FILL") fill = k; if (k->text == "FLOW") flow = k; }
      // M on the first row: right end of the row
      Point<float> mp; for (int y = 0; y < L.getHeight(); y++){ mp = { (float)L.getWidth() - 24, (float)y }; break; }
      { bool found = false; for (int y = 0; y < L.getHeight() && !found; y += 2){ Point<float> q((float)L.getWidth() - 24, (float)y);
          L.mouseDown(ev(L, q, q)); L.mouseUp(ev(L, q, q)); pump(0.03); if (ring(0).mute != mu) found = true; }
        check(found, "M on the first ring key: muted"); }
      A.edit([mu](Engine& E, Sound&){ E.rings[0].mute = mu; }, false);
      bool fa = false, fb = true; Point<float> c(10, 10);
      if (fill){ fill->mouseDown(ev(*fill, c, c)); A.read([&](const Engine& E, const Sound&){ fa = E.fillAll; }); fill->mouseUp(ev(*fill, c, c)); A.read([&](const Engine& E, const Sound&){ fb = E.fillAll; }); }
      check(fill && fa && !fb, "FILL fills while it's held");
      bool f1 = false, f2 = true;
      if (flow){ tap(*flow, c); A.read([&](const Engine& E, const Sound&){ f1 = E.flowOn; }); tap(*flow, c); A.read([&](const Engine& E, const Sound&){ f2 = E.flowOn; }); }
      check(flow && f1 && !f2, "FLOW on, then off");
      const int was = A.view.parts; auto& C = sc.letters; tap(C, C.plus().getCentre().toFloat()); pump(0.05); const bool more = A.view.parts == was + 1 && A.view.part == was; A.undo(); pump(0.05);
      check(C.isVisible() && more && A.view.parts == was, "+ under the glass: another part, and Undo has it gone");
    }

    // the matrix: the zoom keys; tap a cell, M beside a name, drag a row sideways
    {
      int eu2 = -1; for (int i = 0; i < R.state().nRings; i++) if (ring(i).mode == euclid::Mode::Euclid){ eu2 = i; break; }
      tap(sc.top.zMatrix, { 10, 10 }); pump(0.8);
      check(R.zoom() == 1, "MATRIX: the rings unroll into rows");
      const int i = 2; int p = -1; for (int k = 0; k < R.state().rings[i].n; k++) if (!bit(i, k)){ p = k; break; }
      tap(R, R.stepCentre(i, p)); pump(0.06);
      check(bit(i, p), "tap an empty cell: a hit");
      A.undo(); pump(0.06);
      const bool mu = ring(i).mute; tap(R, R.muteChip(i, false).getCentre()); pump(0.06);
      check(ring(i).mute != mu, "M beside its name: muted");
      tap(R, R.muteChip(i, false).getCentre()); pump(0.06);
      const auto a = R.stepCentre(eu2, 0); const float cw = R.stepCentre(eu2, 1).x - a.x; const int n = ring(eu2).n, r0 = ring(eu2).r;
      dragPath(R, { a, a.translated(cw * 0.6f, 0), a.translated(cw * 1.4f, 0), a.translated(cw * 2.f, 0) }, 0); pump(0.3);
      check(ring(eu2).r == ((r0 - 2) % n + n) % n, "drag a Euclid row two cells right: rotated two steps (" + String(r0) + " -> " + String(ring(eu2).r) + ")");
      A.undo(); pump(0.06);
      // one ring: velocity painted, repeats tapped
      A.select(eu2); pump(0.05); tap(sc.top.zRing, { 10, 10 }); pump(0.8);
      check(R.zoom() == 2, "RING: just the selected ring, with its lanes");
      const auto va = R.laneArea(0); const float lw = va.getWidth() / n;
      const int rotN = ((ring(eu2).r % n) + n) % n; (void)rotN;
      int h0 = -1; for (int k = 0; k < n && h0 < 0; k++) if (bit(eu2, k)) h0 = k;   // a hit: painting reaches it (a rest stays the generator's)
      std::vector<Point<float>> pts; for (int k = 0; k < n; k++) pts.push_back({ va.getX() + (k + 0.5f) * lw, va.getY() + va.getHeight() * 0.75f });
      dragPath(R, pts, 0); pump(0.06);
      const auto t = ring(eu2); bool rests = true; for (int k = 0; k < n; k++) if (!bit(eu2, k)) rests = rests && t.cells[(size_t)k].pin == 0;
      check(t.mode == euclid::Mode::Euclid && h0 >= 0 && t.cells[(size_t)h0].pin == 1 && std::abs(t.cells[(size_t)h0].vel - 32) <= 1 && rests,
            "paint velocity a quarter high along the row: its hits become yours at " + String(t.cells[(size_t)jmax(0, h0)].vel) + ", the rests stay the generator's, the ring stays Euclid");
      const auto ra = R.laneArea(2); tap(R, { ra.getX() + (h0 + 0.5f) * lw, ra.getCentreY() }); pump(0.05);
      check(ring(eu2).cells[(size_t)h0].rat == 2, "tap a hit's repeats: two");
      A.undo(); pump(0.05);
      check(ring(eu2).cells[(size_t)h0].rat == 1 && ring(eu2).cells[(size_t)h0].pin == 1, "undo: the repeats back, the painting kept (each gesture its own step)");
      A.undo(); pump(0.05);
      check(ring(eu2).mode == euclid::Mode::Euclid && ring(eu2).cells[(size_t)h0].pin == 0, "undo again: the ring as it was");
      tap(sc.top.zRings, { 10, 10 }); pump(0.8);
      check(R.zoom() == 0, "RINGS: back");
    }
    // a ring with an LFO routed: the rings view knows, and the LFO moves as heard
    {
      A.edit([](Engine& E, Sound&){ euclid::ModRoute r; r.s = "lfo1"; r.d = "q.vel"; r.a = 0.6; E.rings[0].mod.routes.push_back(r); E.rings[0].mod.lfo[0].r = 1; });
      pump(0.1);
      check(!R.info.empty() && R.info[0].lfo1 && R.info[0].depth > 0.5f, "a ring with LFO 1 routed: it breathes with it, and the cable shows it");
      float lo = 2, hi = -2; for (int k = 0; k < 30; k++){ pump(0.04); lo = jmin(lo, R.state().rings[0].lfo1); hi = jmax(hi, R.state().rings[0].lfo1); }
      check(hi - lo > 0.5f, "its LFO moves as heard (" + String(lo, 2) + " to " + String(hi, 2) + ")");
      A.undo(); pump(0.05);
    }
    // the chords: tap one to hear it, hold it to draw it again
    {
      A.edit([](Engine& E, Sound&){ E.harm.loop = 4; E.harmTouched(true, true); }); pump(0.2); A.timerTick();
      auto& rb = sc.ribbon; const int sub = A.live.subscribe(); euclid::LiveEvent e0; while (A.live.pop(sub, e0)){}
      const auto before = rb.chords();
      tap(rb, rb.cell(1).getCentre()); pump(0.05);
      int heard = 0; euclid::LiveEvent e; while (A.live.pop(sub, e)) if (e.type == euclid::LiveType::Hit && e.dur > 0.8f) heard++;
      check(heard >= 3, "tap the next chord: you hear it (" + String(heard) + " notes)");
      A.live.unsubscribe(sub);
      String was; std::vector<String> n0 = A.chordNames(4); bool changed = false;
      if (before.size() > 1 && before[1].idx >= 0){ was = n0[(size_t)before[1].idx]; for (int k = 0; k < 4 && !changed; k++){ rb.hold(1); changed = A.chordNames(4)[(size_t)before[1].idx] != was; } }
      check(changed, "hold it: drawn again (" + was + " -> " + (before.size() > 1 && before[1].idx >= 0 ? A.chordNames(4)[(size_t)before[1].idx] : String("?")) + ")");
    }

    // UNDO and REC on the top bar
    {
      const int i = 1; int p = -1; for (int k = 0; k < R.state().rings[i].n; k++) if (!bit(i, k)){ p = k; break; }
      const euclid::Mode m0 = ring(i).mode;
      tap(R, R.stepCentre(i, p)); pump(0.06);
      tap(sc.top.undo, { 10, 10 }); pump(0.06);
      check(ring(i).mode == m0 && !bit(i, p), "UNDO on the top bar takes back the last step tapped");
      tap(sc.top.rec, { 10, 10 }); const bool on = A.recording(); pump(0.2);
      tap(sc.top.rec, { 10, 10 }); const bool off = !A.recording();
      check(on && off, "REC records what you hear, and stops");
      if (A.lastRecording.existsAsFile()){ A.lastRecording.withFileExtension("mid").deleteFile(); A.lastRecording.deleteFile(); }
    }
    // hold a step: it's on the knobs and on the right, it pulses; DONE lets go
    {
      const int i = 2; int p = 3; for (int k = 0; k < R.state().rings[i].n; k++) if (bit(i, k)){ p = k; break; }
      const auto c = R.stepCentre(i, p);
      R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.06);
      check(sc.strip.lockRing == i && sc.strip.lockStep == p && R.lockRing == i && sc.ctx.stepShown() && sc.strip.knob(0).param() && sc.strip.knob(0).param()->label == "Velocity",
            "hold a step: its velocity, chance, repeats and pitch on the knobs, everything about it on the right");
      auto& K = sc.strip.knob(0); const Point<float> k0(K.getWidth() / 2.f, 30);
      K.mouseDown(ev(K, k0, k0)); K.mouseDrag(ev(K, k0.translated(0, 45), k0)); K.mouseUp(ev(K, k0.translated(0, 45), k0)); pump(0.05);
      const auto t = ring(i);
      check((t.mode == euclid::Mode::Grid || t.cells[(size_t)p].pin == 1) && t.cells[(size_t)p].vel < 100 && t.cells[(size_t)p].vel > 60, "turn VELOCITY down: that step only, now yours (" + String(t.cells[(size_t)p].vel) + ")");
      A.undo(); pump(0.05);
      sc.ctx.onDone(); pump(0.05);
      check(sc.strip.lockRing < 0 && !sc.ctx.stepShown() && sc.strip.knob(4).param() && sc.strip.knob(4).param()->label == "Level", "DONE: the ring's knobs and pages back");
      R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.05);
      const auto o = R.stepCentre(0, 0); tap(R, o); pump(0.05);
      check(sc.strip.lockRing < 0, "tapping another step lets go too");
      A.undo(); pump(0.05);
    }
    // Deja vu: the pad locks the last bars into a loop and lets go; the master's knobs set how much and how long;
    // the middle shows the loop's bars
    {
      HwKey* dj = nullptr; for (auto* ch : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(ch)) if (k->text.startsWith("D") && k->text.contains("VU")) dj = k;
      double d1 = -1, d2 = -1;
      if (dj){ tap(*dj, { 10, 10 }); A.read([&](const Engine& E, const Sound&){ d1 = E.dejaVu; }); }
      if (!A.playing()) tap(R, R.hubCentre());
      std::set<int> seen; for (int k = 0; k < 110; k++){ pump(0.1); if (R.state().dejaBar >= 0) seen.insert(R.state().dejaBar); }
      check(dj && d1 == 0.5 && seen.size() == 4 && R.state().dejaLen == 4, "DEJA VU: tap locks the last 4 bars into a loop, and the middle shows which bar (" + String((int)seen.size()) + " seen)");
      R.onHoldHub(); pump(0.05);
      check(sc.strip.knob(5).param() && sc.strip.knob(5).param()->label.containsIgnoreCase("VU") && sc.strip.knob(6).param() && sc.strip.knob(6).param()->label == "Loop",
            "the master's knobs: how much deja vu, and how long the loop");
      R.onHoldHub(); pump(0.05);
      if (dj){ tap(*dj, { 10, 10 }); A.read([&](const Engine& E, const Sound&){ d2 = E.dejaVu; }); }
      check(d2 == 0, "tap it again: every draw new again");
    }
    // the master's Perform tab: everything the classic Perform had, scrolling
    {
      R.onHoldHub(); pump(0.05); sc.ctx.setTab(3); pump(0.05);
      check(sc.ctx.performShown() && sc.ctx.perform().getHeight() >= 700, "hold the middle, PERFORM: pads, XY, parts, Roll, slots, macros, DJ, arc");
      R.onHoldHub(); pump(0.05);
    }

    // the phone: the sheets open and close; frame times at both sizes
    {
      v.setSize(412, 915); v.resized(); pump(0.1);
      check(sc.layout() == Screen::Phone && R.phone && sc.legend.isVisible() && sc.deck.isVisible() && sc.bank->isVisible() && sc.ribbon.isVisible() && !sc.strip.isVisible(),
            "phone: all the rings to play; the ring keys, Tension and the perform keys below, the chords along the foot, no knobs");
      {   // the ring keys: tap mutes, hold solos
        auto& L = sc.legend; const int nr = R.state().nRings, cols = jmax(1, (nr + 1) / 2);
        const Point<float> k1((1.5f) * L.getWidth() / cols, L.getHeight() * 0.25f); const bool mu = ring(1).mute;
        tap(L, k1); pump(0.03); const bool m1 = ring(1).mute; tap(L, k1); pump(0.03);
        check(m1 != mu && ring(1).mute == mu, "tap a ring key: muted; again: back");
        L.mouseDown(ev(L, k1, k1)); Thread::sleep(500); L.mouseUp(ev(L, k1, k1)); pump(0.03); const bool so = ring(1).solo;
        L.mouseDown(ev(L, k1, k1)); Thread::sleep(500); L.mouseUp(ev(L, k1, k1)); pump(0.03);
        check(so && !ring(1).solo, "hold it: solo; again: back");
      }
      A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Euclid); E.rings[0].n = 16; E.rings[0].k = 4; E.rings[0].r = 0; E.ringChanged(0); }); pump(0.06);
      tap(R, R.stepCentre(0, 1)); pump(0.3);
      check(R.zoom() == 3 && A.sel == 0 && playUp() && sc.faceR.isVisible() && sc.more.isVisible() && !sc.ribbon.isVisible() && sc.top.inRing,
            "tap a ring: it comes up big, its keys along the foot, the play keys where they were");
      {   // a Euclid ring big: an empty key tapped is yours; the middle dragged up, more hits; yours kept
        int p = -1; for (int k = 0; k < 16 && p < 0; k++) if (!bit(0, k)) p = k;
        tap(R, R.keyCentre(p)); pump(0.06);
        check(ring(0).mode == euclid::Mode::Euclid && ring(0).cells[(size_t)p].pin == 1 && bit(0, p), "tap an empty key: a hit of yours; still a Euclid ring");
        const auto c = R.hubCentre(); dragPath(R, { c, c.translated(0, -16), c.translated(0, -32), c.translated(0, -48) }, 0); pump(0.06);
        check(ring(0).k == 7 && ring(0).cells[(size_t)p].pin == 1, "drag the middle up: more hits (4 -> " + String(ring(0).k) + "), yours kept");
        A.undo(); A.undo(); pump(0.06);
      }
      {   // hold a key: the step under the ring; tap another key: that one; DONE
        int p = 0, q = 4; const auto c = R.keyCentre(p);
        R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.06);
        check(sc.panel.editing() && sc.panel.isVisible() && sc.faceR.isVisible() && !sc.faceR.isActive() && R.lockStep == p && R.lockRing == 0, "hold a key: everything about that step under the ring, the ring and the keys still there");
        tap(R, R.keyCentre(q)); pump(0.06);
        check(R.lockStep == q && sc.panel.editing(), "tap another key: that step instead");
        sc.panel.onDone(); pump(0.06);
        check(!sc.panel.editing() && sc.faceR.isVisible() && R.lockRing < 0 && playUp(), "DONE: the play keys again");
      }
      {   // notes: a melodic ring's note pulled out
        A.edit([](Engine& E, Sound&){ euclid::Ring& t = E.rings[3]; E.setMode(3, euclid::Mode::Grid); t.role = "note"; t.scale = "min"; t.n = 16;
          for (int k = 0; k < 16; k++) t.cells[(size_t)k].on = false; t.cells[0].on = true; t.cells[0].deg = 2; E.ringChanged(3); });
        A.select(3); pump(0.06); tap(sc.faceN, { 10, 10 }); pump(0.06);
        const auto k = R.keyCentre(0), c = R.hubCentre(); const float d = k.getDistanceFrom(c); const Point<float> u((k.x - c.x) / d, (k.y - c.y) / d);
        dragPath(R, { k, k + u * 12.f, k + u * 24.f, k + u * 54.f }, 0); pump(0.06);
        check(R.melodic && ring(3).cells[0].deg == 5, "NOTES: pull a note out three steps (2 -> " + String(ring(3).cells[0].deg) + ")");
        A.undo(); A.undo(); pump(0.06);
      }
      {   // sound: the middle is a pad
        tap(sc.faceS, { 10, 10 }); pump(0.06);
        double a0 = 0, b0 = 0; auto two = [&](double& a, double& b){ A.read([&](const Engine&, const Sound& S){ const auto& r = S.rings[3];
          if (!r.hasSyn){ a = r.dly; b = r.rev; } else if (r.syn.k == "plaits"){ a = r.syn.ti; b = r.syn.mo; } else if (r.syn.k == "beads"){ a = r.syn.sz; b = r.syn.dn; } else { a = r.syn.ti; b = r.syn.co; } }); };
        two(a0, b0); const auto c = R.hubCentre();
        dragPath(R, { c.translated(30, -30), c.translated(36, -36) }, 0); pump(0.06);
        double a1 = 0, b1 = 0; two(a1, b1);
        check(a1 > 0.5 && b1 > 0.5 && (a1 != a0 || b1 != b0), "SOUND: the middle is a pad (" + R.voice.lx + " " + String(a1, 2) + ", " + R.voice.ly + " " + String(b1, 2) + ")");
        A.undo(); pump(0.06);
        // as on the glass: Tone is up, Shape across
        bool dir = true; String said; for (const char* e : { "plaits", "braids" }){
          A.edit([e](Engine&, Sound& S){ auto& r = S.rings[3]; r.hasSyn = true; r.syn = {}; r.syn.k = e; r.syn.m = 0; r.syn.ti = r.syn.mo = r.syn.co = 0.5; }); pump(0.06); auto y = [&]{ euclid::SynthSettings s; A.read([&](const Engine&, const Sound& S){ s = S.rings[3].syn; }); return s; };
          auto shape = [&](const euclid::SynthSettings& s){ return String(e) == "plaits" ? s.mo : s.co; };
          dragPath(R, { c.translated(0, -24), c.translated(0, -48) }, 0); pump(0.06); const auto up = y(); A.undo(); dragPath(R, { c.translated(24, 0), c.translated(48, 0) }, 0); pump(0.06); const auto rt = y(); A.undo(); A.undo();
          const bool ok = R.voice.lx == "SHAPE" && R.voice.ly == "TONE" && up.ti > 0.7 && std::abs(shape(up) - 0.5) < 0.05 && shape(rt) > 0.7 && std::abs(rt.ti - 0.5) < 0.05; dir = dir && ok; said << " " << sounds::engine(e) << " up " << String(up.ti, 2) << " right " << String(shape(rt), 2); }
        check(dir, "SOUND's pad matches the glass: up is Tone, across is Shape (" + said.trim() + ")");
        pump(0.06); tap(sc.faceR, { 10, 10 }); pump(0.06);
      }
      tap(sc.more, { 10, 10 }); pump(0.06);
      check(sc.page == 1 && sc.ctx.isVisible() && !R.isVisible() && sc.pageDone.isVisible(), "the dots: the ring's full pages, over it all");
      tap(sc.pageDone, { 10, 10 }); pump(0.06);
      check(sc.page == 0 && R.isVisible() && sc.panel.isVisible(), "DONE: back in the ring");
      const bool b1 = sc.back() && R.zoom() == 3 && playUp();
      check(b1 && sc.back() && R.zoom() == 0 && playUp(), "back: the play keys; again: all the rings");
      { const auto c = R.hubCentre(); R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.06); }
      check(sc.page == 2 && sc.master() && sc.ctx.isVisible(), "hold the middle: the master's pages");
      sc.back(); pump(0.05);
      check(sc.page == 0 && !sc.master(), "back: closed");
      tap(sc.top.zMatrix, { 10, 10 }); pump(0.3);
      check(R.zoom() == 1 && sc.legend.isVisible(), "GRID: the same rings, as rows");
      {   // a ring that plays notes has its piano roll in the grid; any other has none
        A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Euclid); E.rings[0].n = 16; E.rings[0].k = 4; E.rings[0].r = 0; E.rings[0].scale = "off"; E.ringChanged(0); }); A.select(1); pump(0.1);
        const auto c0 = R.stepCentre(0, 0); tap(R, { 200.f, c0.y }); pump(0.3); const bool row = R.rowOpen() && A.sel == 0 && !R.melodic && R.rowHead(eui::RingsView::Notes).isEmpty();
        const auto solo = R.rowHead(eui::RingsView::Solo); R.setZoom(2); pump(0.05); const bool stays = R.zoom() == 1 && R.rowOpen();
        for (int z : { 0, 3 }){ R.setZoom(z); R.setZoom(2); pump(0.03); }
        check(row && stays && solo.getRight() > (float)R.getWidth() - 20 && R.zoom() == 1 && R.rowOpen(), "a ring with a drum's sound: M and S in its row's head, no piano roll to open, and no other view behind it");
        A.edit([](Engine& E, Sound&){ euclid::Ring& t = E.rings[3]; E.setMode(3, euclid::Mode::Grid); t.role = "note"; t.scale = "min"; t.n = 16;
          for (int k = 0; k < 16; k++) t.cells[(size_t)k].on = false; t.cells[0].on = true; t.cells[0].deg = 2; t.cells[4].on = true; t.cells[4].deg = 4; E.ringChanged(3); });
        A.select(3); pump(0.3); const auto nk = R.rowHead(eui::RingsView::Notes); const bool has = R.melodic && nk.getWidth() >= 44; tap(R, nk.getCentre()); pump(0.3);
        const bool plays = R.zoom() == 2 && R.rollUp() && playUp(); tap(sc.faceN, { 10, 10 }); pump(0.1);
        check(has && plays && R.zoom() == 2 && R.face == 1, "one that plays notes: the key in its head opens its piano roll, the play keys (or NOTES' own) under it");
        tap(R, R.rollCell(2, 6).getCentre()); pump(0.06);
        check(ring(3).cells[2].on && ring(3).cells[2].deg == 6, "tap an empty square: a note there (step 3, degree " + String(ring(3).cells[2].deg) + ")");
        const auto n0 = R.rollCell(0, 2).getCentre(), n1 = R.rollCell(0, 4).getCentre();
        dragPath(R, { n0, n0 + (n1 - n0) * 0.5f, n1 }, 0); pump(0.06);
        check(ring(3).cells[0].deg == 4, "drag a note up two rows: two degrees higher (2 -> " + String(ring(3).cells[0].deg) + ")");
        tap(R, R.rollCell(4, 4).getCentre()); pump(0.06);
        check(!ring(3).cells[4].on, "tap a note: gone");
        tap(R, R.rollPageKey(1, 2).getCentre()); pump(0.03);
        check(R.rollPage() == 1, "9-16: the second eight steps");
        tap(R, R.rollPageKey(0, 2).getCentre()); pump(0.03);
        sc.back(); pump(0.06); const bool b2 = R.zoom() == 2 && playUp(); sc.back(); pump(0.3); const bool b3 = R.zoom() == 1 && R.rowOpen(); sc.back(); pump(0.3);
        check(b2 && b3 && R.zoom() == 1 && !R.rowOpen(), "back: the play keys; again: its row; again: all the rows");
        tap(R, { 200.f, R.rowArea(3).getCentreY() }); pump(0.3); R.setZoom(2); pump(0.1); const bool in = R.zoom() == 2;
        A.edit([](Engine& E, Sound&){ E.rings[3].role = "chord"; E.ringChanged(3); }); pump(0.1);
        check(in && R.zoom() == 1 && R.rowOpen(), "chords now, no notes of its own to draw: its row again"); sc.back(); pump(0.2);
        for (int k = 0; k < 5; k++) A.undo();
      }
      tap(sc.top.zRings, { 10, 10 }); pump(0.3);
      check(R.zoom() == 0, "RINGS: back");
      {   // deja vu dragged up: how much
        HwKey* dj = nullptr; for (auto* ch : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(ch)) if (k->text.startsWith("D") && k->text.contains("VU")) dj = k;
        A.edit([](Engine& E, Sound&){ E.dejaVu = 0; }, false);
        double d = -1;
        if (dj){ const Point<float> a(20, 30); dj->mouseDown(ev(*dj, a, a)); dj->mouseDrag(ev(*dj, a.translated(0, -40), a)); dj->mouseDrag(ev(*dj, a.translated(0, -78), a)); dj->mouseUp(ev(*dj, a.translated(0, -78), a)); A.read([&](const Engine& E, const Sound&){ d = E.dejaVu; }); }
        check(dj && d == 0.5, "drag DEJA VU up: more of it, the exact loop caught at the middle (" + String(d, 2) + ")");
        A.edit([](Engine& E, Sound&){ E.dejaVu = 0; }, false);
      }
      {   // CAPTURE: what every ring sounding just played becomes its steps; one undo puts it back
        HwKey* kp = nullptr; for (auto* ch : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(ch)) if (k->text == "CAPTURE") kp = k;
        A.edit([](Engine& E, Sound&){ for (auto& t : E.rings) t.mute = false; E.setMode(1, euclid::Mode::Stoch); E.rings[1].so.c = 0.5; E.setMode(0, euclid::Mode::Euclid); E.ringChanged(0); E.ringChanged(1); });
        if (!A.playing()) tap(R, R.hubCentre());
        pump(2.5);
        if (kp) tap(*kp, { 10, 10 }); pump(0.05);
        bool all = true; for (int i = 0; i < R.state().nRings; i++) all = all && (ring(i).mode == euclid::Mode::Grid || ring(i).mode == euclid::Mode::Reply);
        check(kp && kp->isVisible() && all, "CAPTURE: every ring sounding is now what it just played, as steps");
        A.undo(); pump(0.05);
        check(ring(1).mode == euclid::Mode::Stoch && ring(0).mode == euclid::Mode::Euclid, "undo: the generators back");
      }
      {   // the big ring's Rhythm face: ACCENT under the speed keys
        tap(R, R.stepCentre(0, 1)); pump(0.3); tap(sc.faceR, { 10, 10 }); pump(0.06);
        HwFader* acf = nullptr; for (auto* ch : sc.panel.getChildren()) if (auto* f = dynamic_cast<HwFader*>(ch)) if (f->isVisible()) acf = f;
        const double a0 = ring(0).ac;
        if (acf){ const Point<float> a(acf->getWidth() * 0.2f, acf->getHeight() / 2.f), b(acf->getWidth() * 0.8f, acf->getHeight() / 2.f); acf->mouseDown(ev(*acf, a, a)); acf->mouseDrag(ev(*acf, b, a)); acf->mouseUp(ev(*acf, b, a)); }
        pump(0.05);
        check(acf && acf->getBottom() <= sc.panel.getHeight() && ring(0).ac > a0 + 0.2, "RHYTHM: an ACCENT fader under the speed keys (" + String(a0, 2) + " -> " + String(ring(0).ac, 2) + ")");
        A.undo(); A.edit([](Engine& E, Sound&){ E.rings[0].ac = 0; }, false);
        // Order to chaos: its middle is a pad over the map's own picture: across, order to chaos; up, density
        A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Chaos); E.rings[0].lg.c = 0.2; E.rings[0].lg.d = 0.5; E.ringChanged(0); }); pump(0.1);
        check(R.centre.chaos && R.centre.xy && R.centre.gen == "Chaos", "Order to chaos: the middle is its pad (" + R.centre.value + ")");
        const auto c = R.hubCentre(); dragPath(R, { c.translated(20, -10), c.translated(40, -20), c.translated(60, -30) }, 0); pump(0.06);
        check(ring(0).lg.c > 0.6 && ring(0).lg.d > 0.6 && R.centre.value != "2", "drag it right and up: towards chaos, denser (" + String(ring(0).lg.c, 2) + ", " + String(ring(0).lg.d, 2) + ": " + R.centre.value + ")");
        A.undo(); A.undo(); pump(0.05);
        sc.back(); pump(0.3);
      }
      {   // what the rings sound like: their lines shiver with it; the sound face's scope; the Sound page's
        if (!A.playing()) tap(R, R.hubCentre());
        int shiver = 0; for (int k = 0; k < 40; k++){ pump(0.05); int now = 0; for (int i = 0; i < R.state().nRings; i++) if (R.sounding(i)) now++; shiver = jmax(shiver, now); }
        check(shiver >= 3, "playing: the rings' lines shiver with their own sound (" + String(shiver) + " at once)");
        tap(R, R.stepCentre(4, 1)); pump(0.3); tap(sc.faceS, { 10, 10 }); pump(0.1);
        const int m0 = R.scopeMode; const auto c = R.hubCentre(); const float pr = R.hubRadius();
        (void)pr; Point<float> pill; bool found = false;
        for (float y = c.y + 20; y < c.y + 200 && !found; y += 2){ const Point<float> q(c.x, y); R.mouseDown(ev(R, q, q)); R.mouseUp(ev(R, q, q)); pump(0.02); if (R.scopeMode != m0){ found = true; pill = q; } }
        check(found && R.scopeMode == (m0 + 1) % 3, "SOUND: tap the scope's readout under the pad: the next view (wave, spectrum, XY)");
        R.scopeMode = 0;
        {   // its words are inside its frame, whatever the note
          String out; const Font f = eui::theme().mono(10, 700);
          for (const char* n : { "", "E1  41.2 HZ  ", "G#2  103.8 HZ  ", "A#2  116.5 HZ  ", "D#6  1244 HZ  " }) for (const char* w : { "WAVE", "SPECTRUM", "XY", "SAMPLE" }){
            const String said = String(n) + w + String(CharPointer_UTF8("  \xe2\x96\xbe")); const float need = GlyphArrangement::getStringWidth(f, said) + 1.1f * (float)(said.length() - 1), has = R.scopeFrame(said, c.x, c.y, pr).getWidth();
            if (need + 16 > has && has < 167) out << " " << said << " " << need << "/" << has; if (need * 0.8f + 16 > has) out << " " << said << " much too long"; }
          check(out.isEmpty(), "SOUND: the note and the view are inside their frame" + out); }
        tap(sc.more, { 10, 10 }); pump(0.06); sc.ctx.setTab(2); pump(0.1);
        eui::ScopeView* sv = nullptr; std::function<void(Component&)> find = [&](Component& cc){ for (auto* ch : cc.getChildren()){ if (!ch->isVisible()) continue; if (auto* x = dynamic_cast<eui::ScopeView*>(ch)) sv = x; find(*ch); } };
        find(sc.ctx);
        check(sv && sv->getWidth() > 200 && sv->getY() < 140, "the ring's Sound page: a scope on top of its sound's controls");
        sc.back(); pump(0.05); sc.back(); pump(0.3);
      }
      {   // the tour: over the real screen, a step at a time; back (or SKIP) ends it
        sc.showGuide(); pump(0.05);
        const int n = sc.guide.steps(); bool lit = sc.guide.isVisible() && sc.guide.getBounds() == sc.getLocalBounds();
        sc.guide.next(); sc.guide.next(); pump(0.05); const int at = sc.guide.step();
        int most = 0; for (int k = 0; k < n; k++){ AttributedString s(sc.guide.body(k)); s.setFont(eui::theme().ui(13.5f * 0.95f, 500)); TextLayout l; l.createLayout(s, 360 - 32 - 36); most = jmax(most, l.getNumLines()); }
        String dark; for (int k = 0; k < n; k++){ const auto w = sc.guide.lit(k); if (w.getWidth() < 44 || w.getHeight() < 32 || !sc.getLocalBounds().expanded(2).contains(w)) dark << " " << k + 1 << " (" << w.toString() << ")"; } check(dark.isEmpty() && sc.guide.lit(5).expanded(1).contains(sc.getLocalArea(&sc.movesKey, sc.movesKey.face())) && sc.guide.lit(5).getWidth() < 140 && sc.guide.lit(8).getCentre() == sc.getLocalArea(&sc.top.zRing, sc.top.zRing.getLocalBounds()).getCentre(), "each step lights something that's there, the one about SONG its key, the one about AUTOMATION its lamp" + dark + " " + sc.guide.lit(5).toString());
        check(most <= 4, "each step's words fit its card at 360 wide (" + String(most) + " lines at most)");
        check(lit && n == 11 && at == 2, "How it works: a tour of " + String(n) + " steps over the real screen, NEXT moves the light on");
        check(sc.back() && !sc.guide.isVisible(), "back: the tour ends");
      }
      {   // macros, hard: routes added and taken away on every ring (as the Mod page does), the bank moved, the Mod page
          // open, rings chosen, a demo loaded; nothing breaks
        if (!A.playing()) tap(R, R.hubCentre());
        static const char* D[] = { "q.ch", "q.vel", "q.nt", "q.rp", "q.k", "a.lv", "a.sd", "g.dfb", "g.dj", "s.ti", "s.co", "k.dc", "x1.cut" };
        for (int round = 0; round < 3; round++){
          for (int i = 0; i < R.state().nRings; i++){
            A.select(i);
            for (int k = 0; k < 4; k++){ const std::string src = "m" + std::to_string(k + 1), dst = D[(i * 4 + k + round) % 13];
              A.edit([src, dst](Engine& E, Sound&){ const int s = App::get().sel; if (s < (int)E.rings.size() && E.rings[(size_t)s].mod.routes.size() < 16){ euclid::ModRoute rt; rt.s = src; rt.d = dst; rt.a = 0.5; E.rings[(size_t)s].mod.routes.push_back(rt); } }); }
            pump(0.03);
          }
          for (int k = 1; k <= 4; k++){ auto& B = *sc.bank; tap(B.key(k), { 10, 10 }); auto& F = B.fader(k);
            for (float x : { 0.1f, 0.5f, 0.9f, 0.3f }){ const Point<float> a(F.getWidth() * 0.5f, F.getHeight() / 2.f), b(F.getWidth() * x, F.getHeight() / 2.f); F.mouseDown(ev(F, a, a)); F.mouseDrag(ev(F, b, a)); pump(0.02); F.mouseUp(ev(F, b, a)); } }
          tap(R, R.stepCentre(round, 1)); pump(0.2); tap(sc.more, { 10, 10 }); pump(0.05); sc.ctx.setTab(3); pump(0.2); sc.ctx.setTab(2); pump(0.1); sc.back(); pump(0.05); sc.back(); pump(0.2);
          for (int i = 0; i < R.state().nRings; i++) A.edit([i](Engine& E, Sound&){ auto& rs = E.rings[(size_t)i].mod.routes; while (rs.size() > 2) rs.erase(rs.begin()); });
          pump(0.1);
        }
        A.loadPreset("Footwork"); pump(0.3); tap(sc.bank->key(2), { 10, 10 }); pump(0.5);
        A.loadPreset("Live"); pump(0.2); tap(sc.bank->key(0), { 10, 10 }); pump(0.1);
        check(true, "macros, hard: routes added and taken away on every ring, the bank moved, the Mod page open: nothing breaks");
        for (auto& k : { "m1", "m2", "m3", "m4" }) A.edit([k](Engine& E, Sound&){ E.globals[k] = 0; }, false);
      }
      {   // the fader bank: Tension, and the four macros; a macro moved
        auto& B = *sc.bank; double t0 = 0; A.read([&](const Engine& E, const Sound&){ t0 = E.harm.tension; });
        tap(B.key(1), { 10, 10 }); pump(0.05);
        auto& F = B.fader(1); const Point<float> a(F.getWidth() * 0.1f, F.getHeight() / 2.f), b(F.getWidth() * 0.9f, F.getHeight() / 2.f);
        F.mouseDown(ev(F, a, a)); F.mouseDrag(ev(F, b, a)); F.mouseUp(ev(F, b, a)); pump(0.05);
        double m1 = 0, t1 = 0; A.read([&](const Engine& E, const Sound&){ m1 = E.globals.at("m1"); t1 = E.harm.tension; });
        check(B.active == 1 && F.isVisible() && !B.fader(0).isVisible() && m1 > 0.3 && t1 == t0 && std::abs(R.macro[0] - (float)m1) < 0.01f,
              "M1 beside Tension: the fader is Macro 1 now (" + String(m1, 2) + "), Tension left alone, the rings know");
        A.undo(); tap(B.key(0), { 10, 10 }); pump(0.05);
        check(B.active == 0 && B.fader(0).isVisible(), "TENSION: back");
      }

      // on its side: the same zoom design, turned: the rings on the left, the ring keys, Tension and the perform keys on
      // the right, the chords in the top bar
      sc.back(); sc.back(); v.setSize(915, 412); v.resized(); pump(0.1);
      check(sc.layout() == Screen::Side && R.phone && R.zoom() == 0 && sc.rings.getRight() < sc.legend.getX() && sc.rings.getHeight() > 300 && sc.legend.isVisible() && sc.bank->isVisible() && sc.deck.isVisible() && !sc.strip.isVisible() && tidy(),
            "on its side: the rings on the left; the ring keys, Tension and the perform keys on the right; no knobs; nothing on top of anything");
      check(sc.ribbon.isVisible() && sc.ribbon.getBottom() <= sc.rings.getY() && sc.ribbon.getX() > sc.top.getX() + sc.top.zMatrix.getRight() && sc.ribbon.getRight() < sc.top.getX() + sc.top.menu.getX(),
            "the chords in the top bar, between GRID and the menu");
      tap(R, R.stepCentre(0, 1)); pump(0.3);
      check(R.zoom() == 3 && playUp() && sc.faceR.isVisible() && sc.legend.getX() > sc.rings.getRight() && tidy(),
            "tap a ring: it comes up big; the ring keys and its own keys beside it, the perform keys still under them");
      { const auto c = R.keyCentre(0); R.mouseDown(ev(R, c, c)); Thread::sleep(500); sc.frame(); R.mouseUp(ev(R, c, c)); pump(0.06); }
      check(sc.panel.editing() && sc.panel.isVisible() && sc.faceR.isVisible() && R.lockStep == 0 && tidy(), "hold a key: the step beside the ring, the keys still there");
      sc.panel.onDone(); pump(0.06);
      tap(sc.more, { 10, 10 }); pump(0.06);
      check(sc.page == 1 && sc.ctx.isVisible() && R.isVisible() && sc.ctx.getX() > R.getRight() && sc.pageDone.isVisible(), "the dots: the ring's pages over the right side, the ring still there to play");
      sc.back(); pump(0.05);
      sc.back(); pump(0.3);
      check(R.zoom() == 0 && sc.legend.isVisible(), "back: all the rings");
      tap(sc.top.zMatrix, { 10, 10 }); pump(0.3);
      A.edit([](Engine& E, Sound&){ euclid::Ring& t = E.rings[3]; E.setMode(3, euclid::Mode::Grid); t.role = "note"; t.scale = "min"; t.n = 16; t.cells[0].on = true; E.ringChanged(3); });
      A.select(3); pump(0.06); tap(R, { 200.f, R.rowArea(3).getCentreY() }); pump(0.3); const bool sideRow = R.rowOpen() && tidy(); tap(R, R.rowHead(eui::RingsView::Notes).getCentre()); pump(0.3);
      tap(sc.faceN, { 10, 10 }); pump(0.1);
      check(sideRow && R.zoom() == 2 && R.face == 1 && R.melodic && R.rollSpan() == 16 && tidy(), "GRID, a row opened on its side, then its piano roll: all 16 steps");
      sc.back(); sc.back(); sc.back(); pump(0.3); if (R.zoom() == 1) tap(sc.top.zRings, { 10, 10 }); pump(0.3); A.undo(); pump(0.05);
      v.setSize(1133, 744); v.resized(); check(sc.layout() == Screen::Wide, "a tablet on its side keeps the wide screen");
      v.setSize(412, 915); v.resized(); check(sc.layout() == Screen::Phone && sc.legend.getY() > sc.rings.getBottom() && tidy(), "turned back upright: the phone's own");
      for (auto sz : { std::pair<int, int>{ 1133, 744 }, std::pair<int, int>{ 412, 915 }, std::pair<int, int>{ 915, 412 }, std::pair<int, int>{ 1080 / 2, 2400 / 2 } }){
        v.setSize(sz.first, sz.second); v.resized(); pump(0.1);
        Image img(Image::ARGB, R.getWidth() * 2, R.getHeight() * 2, true);
        double worst = 0, sum = 0; const int N = 40;
        for (int k = 0; k < N; k++){
          A.renderOffline(0.016); R.frame();
          Graphics g(img); g.addTransform(AffineTransform::scale(2.f));
          const double t0 = Time::getMillisecondCounterHiRes(); R.paintEntireComponent(g, false); const double t = Time::getMillisecondCounterHiRes() - t0;
          sum += t; worst = jmax(worst, t);
        }
        std::printf("     the rings at %dx%d (x2 pixels): %.2f ms a frame on average, %.2f at worst\n", R.getWidth(), R.getHeight(), sum / N, worst);
      }
    }
      { // a pattern opened while nothing plays: its chords at once, not the last one's, and the same ones once it plays
        const bool on = A.playing(); if (on) A.toggle(); pump(0.05); auto& r = sc.ribbon; auto shown = [&]{ String s; for (auto& c : r.chords()) s << c.name << " "; return s.trim(); };
        String bad, seen; int n = 0; for (int round = 0; round < 2; round++) for (auto* w : { "Heavy dub", "Footwork", "Broken techno", "Start", "Heavy dub" }){ A.loadPreset(w); A.edit([](Engine& E, Sound&){ E.keepSeed = 3; }, false); pump(0.03); const String at = shown(); String is; for (auto& c : A.chordsAhead(A.view.bar, 4)) is << c.name << " "; is = is.trim();
          A.toggle(); pump(0.12); const String then = shown(); if (round) pump(0.4); A.toggle(); pump(0.03); n++; if (seen.isEmpty() || !seen.contains(at)) seen << (seen.isEmpty() ? "" : "; ") << at; if (at != is || at != then) bad << " " << w << ": shown " << at << ", its own " << is << ", playing " << then << ";"; }
        check(n == 10 && bad.isEmpty() && seen.containsChar(';'), "a pattern opened while it's stopped: its own chords at once, the same as when it plays (" + seen + ")" + bad); if (on) A.toggle(); pump(0.05); }
    }
    if (part.isEmpty() || part == "grid"){
    // ----- the grid on a phone: a row opens where it is, its steps big enough to play with a finger -----
    using RV = eui::RingsView; auto& F = sc.surface;
    auto grid4 = [&]{ while (A.canUndo()) A.undo(); A.edit([](Engine& E, Sound&){ euclid::Ring& t = E.rings[0]; E.setMode(0, euclid::Mode::Reply); E.setMode(0, euclid::Mode::Grid); t.n = 16; t.role = "note"; t.scale = "off";
      for (auto& c : t.cells) c = euclid::Cell(); for (int k : { 0, 4, 8, 12 }) t.cells[(size_t)k].on = true; E.ringChanged(0); }); pump(0.06); };
    auto at = [&](int p){ return R.openCell(p).getCentre(); };
    auto cell = [&](int i, int p){ return ring(i).cells[(size_t)p]; };
    auto chip = [&](int lane){ const auto c = R.rowChips(); for (int k = 0; k < (int)c.size(); k++) if (c[(size_t)k] == lane){ tap(R, R.rowChip(k).getCentre()); pump(0.02); return true; } return false; };
    auto held = [&](Point<float> p){ R.mouseDown(ev(R, p, p)); Thread::sleep(480); sc.frame(); R.mouseUp(ev(R, p, p)); pump(0.06); };
    auto shown = [&](auto* type, int k = 0){ using X = std::remove_pointer_t<decltype(type)>; X* out = nullptr; for (auto* c : sc.panel.getChildren()) if (auto* x = dynamic_cast<X*>(c)) if (x->isVisible() && k-- == 0) out = x; return out; };
    auto thumbs = [&]{ bool ok = true; for (auto* c : sc.panel.getChildren()) if (c->isVisible()) ok = ok && c->getHeight() >= 44 && c->getWidth() >= 44 && sc.panel.getLocalBounds().contains(c->getBounds()); return ok; };
    v.setSize(411, 891); v.resized(); pump(0.1); if (!A.playing()) tap(R, R.hubCentre()); A.select(1); tap(sc.top.zMatrix, { 10, 10 }); pump(0.3); grid4();
    for (auto sz : { std::pair<int, int>{ 891, 411 }, std::pair<int, int>{ 411, 891 } }){   // closed: every row on the screen, under the column numbers, its steps on it and nothing else to press (the ring keys mute and solo)
      v.setSize(sz.first, sz.second); v.resized(); pump(0.1); const int n = R.state().nRings; bool ok = n > 0 && R.rowArea(0).getY() >= 28;
      for (int i = 0; i < n; i++){ ok = ok && R.getLocalBounds().toFloat().contains(R.rowArea(i)) && R.rowArea(i).getHeight() >= 30 && R.muteChip(i, false).isEmpty() && R.muteChip(i, true).isEmpty() && std::abs(R.stepCentre(i, 0).y - R.rowArea(i).getCentreY()) < 1; if (i) ok = ok && std::abs(R.rowArea(i).getY() - R.rowArea(i - 1).getBottom()) < 0.5f; }
      check(ok, String("GRID, closed") + (sz.first > sz.second ? ", on its side" : "") + ": every row on the screen, its steps on it, no M and S");
    }
    {
      const float shut = R.stepCentre(0, 1).x - R.stepCentre(0, 0).x; tap(R, { 200.f, R.rowArea(0).getCentreY() }); pump(0.4);
      bool big = true, others = true; for (int k = 0; k < 16; k++) big = big && R.openCell(k).getWidth() >= 44 && R.openCell(k).getHeight() >= 44 && R.rowArea(0).contains(R.openCell(k));
      for (int i = 1; i < R.state().nRings; i++) others = others && R.rowArea(i).getHeight() >= 36 && !R.rowArea(i).intersects(R.rowArea(0)) && R.getLocalBounds().toFloat().contains(R.rowArea(i));
      check(R.zoom() == 1 && R.rowOpen() && A.sel == 0 && big && others && playUp() && sc.faceR.isVisible() && sc.faceN.isVisible() && sc.top.zRings.isVisible(),
            "tap a row: it opens where it is, its steps " + String(R.openCell(0).getWidth(), 0) + "x" + String(R.openCell(0).getHeight(), 0) + " px (closed: " + String(shut, 0) + " wide), the other rows still there, the play keys and its own under it");
      for (int k = 0; k < 13; k++){ Thread::sleep(16); sc.frame(); }
      check(std::abs(R.stepCentre(0, 5).x - at(5).x) < 1.5f && std::abs(R.stepCentre(0, 13).y - at(13).y) < 1.5f, "it glides there in under 200 ms: what's drawn is where the finger finds it");
    }
    {
      const int u = A.undoDepth(); tap(R, at(1)); pump(0.03); const bool on = cell(0, 1).on; const int u1 = A.undoDepth(); tap(R, at(1)); pump(0.03);
      check(on && u1 == u + 1 && !cell(0, 1).on && A.undoDepth() == u + 2 && R.rowOpen(), "tap an empty step: a note; tap it again: gone; an undo step each"); grid4();
      const int tk = phone::ticks(), u2 = A.undoDepth(); dragPath(R, { at(1), at(1).translated(14, 0), at(2), at(3), at(5), at(6) }, 0); pump(0.03); bool all = true; for (int k : { 1, 2, 3, 4, 5, 6 }) all = all && cell(0, k).on;
      if (!all || phone::ticks() != tk + 5) std::printf("     (on %d%d%d%d%d%d, ticks %d, undo %d)\n", cell(0, 1).on, cell(0, 2).on, cell(0, 3).on, cell(0, 4).on, cell(0, 5).on, cell(0, 6).on, phone::ticks() - tk, A.undoDepth() - u2);
      check(all && A.undoDepth() == u2 + 1 && phone::ticks() == tk + 5, "slide across empty steps: a note on each, a tick each, one undo step");
      dragPath(R, { at(4), at(4).translated(14, 0), at(5), at(6) }, 0); pump(0.03); check(!cell(0, 4).on && !cell(0, 5).on && !cell(0, 6).on && cell(0, 3).on && A.undoDepth() == u2 + 2, "slide off from a note: they go"); A.undo(); A.undo(); pump(0.03);
      check(cell(0, 4).on && !cell(0, 1).on, "undone in two"); grid4();
    }
    {
      const int u = A.undoDepth(); const auto c = at(4); dragPath(R, { c, c.translated(0, -10), c.translated(0, -20), c.translated(2, 60) }, 0); pump(0.03); const int soft = cell(0, 4).vel;
      check(cell(0, 4).on && soft < 60 && A.undoDepth() == u + 1 && cell(0, 5).vel == 100, "drag a note down: quieter (100 -> " + String(soft) + "), that one only, one undo step"); A.undo(); pump(0.03);
      const bool ch = chip(RV::Chance); dragPath(R, { c, c.translated(0, 10), c.translated(0, 75) }, 0); pump(0.03); const double pr = cell(0, 4).prob;
      const bool rp = chip(RV::Repeats); dragPath(R, { c, c.translated(0, -10), c.translated(0, -60) }, 0); pump(0.03); const int rat = cell(0, 4).rat;
      check(ch && rp && pr < 0.7 && pr > 0.2 && rat == 3 && cell(0, 4).vel == 100, "CHANCE, then REPEATS: the same drag changes those (" + String(pr, 2) + ", x" + String(rat) + ")");
      chip(-1); const bool g1 = chip(RV::Gate); dragPath(R, { c, c.translated(0, -10), c.translated(0, -64) }, 0); pump(0.03); const double gt = cell(0, 4).gt;
      const bool la = chip(RV::LaneA); dragPath(R, { c, c.translated(0, -10), c.translated(0, -75) }, 0); pump(0.03); const double ma = cell(0, 4).ma;
      check(g1 && la && gt > 0 && ma > 0.3, "MORE: GATE and the lanes too (" + String(gt, 2) + ", " + String(ma, 2) + ")");
      A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Turing); E.ringChanged(0); }); pump(0.05); const auto cs = R.rowChips(); check(std::find(cs.begin(), cs.end(), (int)RV::Gate) == cs.end() && std::find(cs.begin(), cs.end(), (int)RV::LaneA) != cs.end(), "a generator's steps have no gate of their own: not offered");
      chip(-1); chip(RV::Velocity); grid4();
    }
    {   // hold: everything about the step
      held(at(4)); const bool ed = sc.panel.editing() && R.lockStep == 4 && R.rowOpen() && R.isVisible() && sc.faceR.isVisible() && sc.panel.more.isVisible();
      check(ed && thumbs(), "hold a step: everything about it under the grid, the grid and the keys still there");
      tap(sc.panel.next, { 10, 10 }); pump(0.03); const int s5 = R.lockStep; tap(sc.panel.prev, { 10, 10 }); tap(sc.panel.prev, { 10, 10 }); pump(0.03); const int s3 = R.lockStep;
      const int u = A.undoDepth(); tap(sc.panel.onOff, { 10, 10 }); pump(0.03); const bool on = cell(0, 3).on; check(s5 == 5 && s3 == 3 && on && A.undoDepth() == u + 1 && sc.panel.onOff.text.contains("STEP 4"), "the steps beside it one tap away; ON and OFF"); A.undo(); pump(0.03);
      std::set<int> pg; bool fit = true; const int n = sc.panel.pages(); for (int k = 0; k < n; k++){ pg.insert(sc.panel.page()); fit = fit && thumbs(); tap(sc.panel.more, { 10, 10 }); pump(0.02); }
      check(n >= 3 && (int)pg.size() == n && sc.panel.page() == 0 && fit, "MORE goes through its " + String(n) + " pages and round again, nothing under 44 px");
      tap(R, at(8)); pump(0.03); check(R.lockStep == 8 && cell(0, 8).on, "tap another step: that one's");
      auto* fd = shown((HwFader*)nullptr, 1); const int u1 = A.undoDepth(); if (fd){ const Point<float> a(fd->getWidth() * 0.8f, 20), b(fd->getWidth() * 0.5f, 20); dragPath(*fd, { a, b }, 0); } pump(0.03);
      check(fd && cell(0, 8).prob < 0.9 && A.undoDepth() == u1 + 1, "CHANCE on its fader (" + String(cell(0, 8).prob, 2) + ")"); A.undo();
      auto* sg = shown((rows::SegRow*)nullptr); if (sg) tap(*sg, sg->chip(2).getCentre()); pump(0.03); check(sg && cell(0, 8).rat == 3, "REPEATS: 3, one tap"); A.undo(); pump(0.03);
      // a list opens as tiles: heard as the finger slides over them, kept when it lifts
      tap(sc.panel.more, { 10, 10 }); pump(0.03); auto* pk = shown((rows::PickRow*)nullptr); if (pk) tap(*pk, { pk->getWidth() / 2.f, 10 }); pump(0.03); const bool open = F.isOpen() && F.tiles().size() == 18 && F.getBounds() == sc.panel.getBounds();
      const int u2 = A.undoDepth(); const auto t2 = F.tileRect(1).getCentre(), t5 = F.tileRect(4).getCentre();
      F.mouseDown(ev(F, t2, t2)); pump(0.02); const std::string h1 = cell(0, 8).cd; F.mouseDrag(ev(F, t5, t2)); pump(0.02); const std::string h2 = cell(0, 8).cd; const int u3 = A.undoDepth(); F.mouseUp(ev(F, t5, t2)); pump(0.03);
      check(open && h1 == "1:2" && h2 == "2:3" && u3 == u2 && cell(0, 8).cd == "2:3" && A.undoDepth() == u2 + 1 && !F.isOpen() && sc.panel.editing(), "a list opens as tiles: slide to hear, lift to keep, one undo step");
      A.undo(); pump(0.03); if ((pk = shown((rows::PickRow*)nullptr))) tap(*pk, { pk->getWidth() / 2.f, 10 }); pump(0.02); F.mouseDown(ev(F, t2, t2)); pump(0.02); const Point<float> off(t2.x, F.getHeight() + 80.f); F.mouseDrag(ev(F, off, t2)); F.mouseUp(ev(F, off, t2)); sc.back(); pump(0.03);
      check(cell(0, 8).cd.empty() && !F.isOpen() && A.undoDepth() == u2 && sc.panel.editing(), "slid off it, and back: as it was, the step still in hand");
      tap(sc.faceN, { 10, 10 }); pump(0.05); check(!sc.panel.editing() && sc.panel.face == 1 && R.lockRing < 0 && R.rowOpen(), "from a step to NOTES: one tap, the grid still open");
    }
    {   // the notes: a note a step to drag, or the ones the harmony plays, as they're heard
      A.edit([](Engine& E, Sound&){ auto& t = E.rings[0]; t.scale = "min"; t.oct = 3; t.cells[4].deg = 2; E.ringChanged(0); }); pump(0.1);
      const auto c = at(4); const int u = A.undoDepth(); const bool own = R.rowLane == RV::Pitch; dragPath(R, { c, c.translated(0, -10), c.translated(0, -24), c.translated(0, -53) }, 0); pump(0.03);
      check(own && cell(0, 4).deg == 5 && A.undoDepth() == u + 1 && R.noteText(0, 4).isNotEmpty(), "NOTES, a ring with a scale: drag a step up for its note (2 -> " + String(cell(0, 4).deg) + ", " + R.noteText(0, 4) + ")");
      sc.faceN.open(); pump(0.02); const bool plays = sc.faceN.isOpen() && sc.surface.lit() < 0; tap(sc.surface, sc.surface.tileRect(1).getCentre()); pump(0.05); const bool chords = ring(0).role == "chord";
      bool fresh = R.noteText(0, 4).isEmpty(); if (!A.playing()) A.toggle(); pump(2.4);
      check(plays && chords && fresh && R.noteText(0, 4).isNotEmpty() && R.noteText(0, 5).isEmpty() && !R.melodic, "NOTES' tiles, Chords; each step shows what it last played (" + R.noteText(0, 4) + ")");
      tap(R, at(5)); pump(0.03); check(cell(0, 5).on, "and its steps still go on and off"); grid4(); tap(sc.faceN, { 10, 10 }); pump(0.05);
    }
    {   // the rest of the row
      const auto nm = R.rowHead(RV::Name); const Point<float> h(nm.getX() + 30, nm.getCentreY()); dragPath(R, { h, h.translated(20, 0), h.translated(40, 0), h.translated(60, 0) }, 0); pump(0.4);
      bool turned = !cell(0, 0).on; int hits = 0; for (int k = 0; k < 16; k++) hits += cell(0, k).on ? 1 : 0; check(turned && hits == 4 && R.rowOpen(), "drag its name sideways: the ring turns"); grid4();
      const bool m0 = ring(0).mute; tap(sc.quietM, { 20, 20 }); pump(0.03); const bool m1 = ring(0).mute; tap(sc.quietM, { 20, 20 }); pump(0.03); check(m0 != m1 && ring(0).mute == m0 && R.rowOpen(), "M in its head");
      tap(sc.faceS, { 10, 10 }); tap(R, { 20.f, R.rowArea(2).getCentreY() }); pump(0.4); check(A.sel == 2 && R.rowOpen() && playUp() && R.rowArea(2).getHeight() > R.rowArea(0).getHeight() * 2, "tap another row: that one opens, on the play keys");
      A.edit([](Engine& E, Sound&){ E.setMode(2, euclid::Mode::Euclid); auto& t = E.rings[2]; t.n = 16; t.k = 4; t.r = 0; for (auto& c : t.cells) c.pin = 0; E.ringChanged(2); }); pump(0.05); tap(R, at(1)); pump(0.03);
      check(ring(2).mode == euclid::Mode::Euclid && cell(2, 1).pin == 1 && R.state().rings[2].hit(1), "on a generator's row: yours over it, still a generator");
      A.edit([](Engine& E, Sound&){ E.rings[2].n = 48; E.ringChanged(2); }); pump(0.1); if (A.playing()) A.toggle(); pump(0.1); const bool pg = !R.rowHead(RV::Pages).isEmpty(), first = !R.openCell(3).isEmpty() && R.openCell(40).isEmpty(); tap(R, R.rowHead(RV::Pages).getCentre()); pump(0.05);
      check(pg && first && !R.openCell(40).isEmpty() && R.openCell(40).getHeight() >= 24, "48 steps: 32 at a time, the rest a tap away"); A.undo(); A.undo(); A.undo(); A.select(0); pump(0.3);
      check(sc.back() && !R.rowOpen() && R.zoom() == 1 && sc.legend.isVisible(), "back: the row closes"); tap(R, { 200.f, R.rowArea(0).getCentreY() }); pump(0.3); tap(R, { 60.f, R.rowHead(RV::Name).getCentreY() }); pump(0.3); check(!R.rowOpen(), "its name tapped: closed too");
      tap(R, { 200.f, R.rowArea(0).getCentreY() }); pump(0.3); tap(sc.top.zRings, { 10, 10 }); pump(0.3); check(R.zoom() == 0 && !R.rowOpen() && sc.legend.isVisible(), "RINGS from an open row: all the rings, one tap");
    }
    {   // the keys: from any to any, the lit one again for its next page; the ring's name; along the dots
      A.loadPreset("Live"); A.select(0); pump(0.1); tap(R, R.stepCentre(0, 1)); pump(0.3); check(sc.top.dots.name.isNotEmpty() && sc.top.dots.name == A.view.rings[0].name.toUpperCase(), "inside a ring, its name is on top (" + sc.top.dots.name + ")");
      auto& D = sc.top.dots; const float w = (float)D.getWidth() / (float)D.n; D.mouseDown(ev(D, { w * 1.5f, 10 }, { w * 1.5f, 10 })); pump(0.02); const int s1 = A.sel; D.mouseDrag(ev(D, { w * 2.5f, 10 }, { w * 1.5f, 10 })); pump(0.02); const int s2 = A.sel; D.mouseUp(ev(D, { w * 2.5f, 10 }, { w * 1.5f, 10 }));
      check(s1 == 1 && s2 == 2 && R.zoom() == 3, "the dots: a ring as the finger lands, the next as it slides on"); A.select(0); pump(0.05);
      bool each = true; for (auto* k : std::initializer_list<Component*>{ &sc.faceS, &sc.faceN, &sc.faceR, &sc.faceN, &sc.faceS, &sc.faceR }){ tap(*k, { 10, 20 }); pump(0.02); each = each && sc.panel.face == (k == &sc.faceR ? 0 : k == &sc.faceN ? 1 : 2) && thumbs(); } check(each, "any key to any other: one tap, nothing to close first");
    }
    {   // two fingers: one drags a note's value, the other a fader below it
      tap(sc.top.back, { 10, 10 }); pump(0.3); tap(sc.top.zMatrix, { 10, 10 }); pump(0.2); grid4(); tap(R, { 200.f, R.rowArea(0).getCentreY() }); pump(0.4);
      v.addToDesktop(0); v.setVisible(true); auto* peer = v.getPeer(); auto on = [&](Component& c, Point<float> p){ return v.getLocalPoint(&c, p); }; using IT = MouseInputSource::InputSourceType; int64 t = Time::currentTimeMillis();
      auto mv = [&](int f, Point<float> p, bool dn){ peer->handleMouseEvent(f ? IT::pen : IT::mouse, p, dn ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, t += 8); }; mv(1, { 1, 1 }, false);
      tap(sc.faceR, { 10, 10 }); pump(0.05); auto* fd = shown((HwFader*)nullptr); const auto c = on(R, at(4)); const double ac0 = ring(0).ac; mv(0, c, false); mv(0, c, true); mv(0, c.translated(0, 12), true); mv(0, c.translated(0, 40), true); pump(0.02); const int v1 = cell(0, 4).vel;
      if (fd){ const auto a = on(*fd, { fd->getWidth() * 0.4f, 20 }); mv(1, a, false); mv(1, a, true); mv(1, a.translated(60, 0), true); mv(1, a.translated(90, 0), true); } mv(0, c.translated(0, 70), true); pump(0.02); const int v2 = cell(0, 4).vel; const double ac1 = ring(0).ac;
      mv(1, { 1, 1 }, false); mv(0, c.translated(0, 70), false); pump(0.03); check(fd && v1 < 100 && v2 < v1 && ac1 > ac0, "two fingers: a note's velocity (" + String(v1) + ", " + String(v2) + ") and ACCENT (" + String(ac1, 2) + ") at once"); v.removeFromDesktop(); grid4();
    }
    {   // on its side
      v.setSize(891, 411); v.resized(); pump(0.4); bool in = R.rowOpen(); for (int k = 0; k < 16; k++) in = in && R.openCell(k).getWidth() >= 44 && R.openCell(k).getHeight() >= 36 && R.getLocalBounds().toFloat().contains(R.openCell(k));
      tap(R, at(1)); pump(0.03); const bool on = cell(0, 1).on; held(at(4)); check(in && on && sc.panel.editing() && sc.faceR.isVisible() && sc.deck.isVisible() && thumbs() && !sc.panel.getBounds().intersects(R.getBounds()) && !sc.panel.getBounds().intersects(sc.faceR.getBounds()), "on its side: the same row, the same step, beside it"); sc.panel.onDone(); grid4();
    }
    {   // how long a frame takes, open
      for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 891, 411 } }){ v.setSize(sz.first, sz.second); v.resized(); pump(0.2); Image img(Image::ARGB, R.getWidth() * 2, R.getHeight() * 2, true); double sum = 0, worst = 0;
        for (int k = 0; k < 40; k++){ A.renderOffline(0.016); R.frame(); Graphics g(img); g.addTransform(AffineTransform::scale(2.f)); const double t0 = Time::getMillisecondCounterHiRes(); R.paintEntireComponent(g, false); const double q = Time::getMillisecondCounterHiRes() - t0; sum += q; worst = jmax(worst, q); }
        std::printf("     the open row at %dx%d (x2 pixels): %.2f ms a frame on average, %.2f at worst\n", R.getWidth(), R.getHeight(), sum / 40, worst); }
      sc.back(); sc.back(); tap(sc.top.zRings, { 10, 10 }); pump(0.2);
    }
    }
    if (part.isEmpty() || part == "quiet"){
    // ----- M and S of the ring in hand, and the ring keys: with fingers of their own, through the window -----
    using RV = eui::RingsView; using IT = MouseInputSource::InputSourceType; using QK = QuietKey;
    auto shut = [&]{ for (int k = 0; k < 8 && (R.zoom() != 0 || sc.page || sc.sheet); k++){ if (R.zoom() == 1 && !R.rowOpen() && !sc.page) tap(sc.top.zRings, { 10, 10 }); else sc.back(); pump(0.1); R.settle(); } };
    auto toRow = [&](int i){ shut(); tap(sc.top.zMatrix, { 10, 10 }); pump(0.25); tap(R, { 200.f, R.rowArea(i).getCentreY() }); pump(0.1); R.settle(); };
    auto toRing = [&](int i){ shut(); tap(R, R.stepCentre(i, 1)); pump(0.1); R.settle(); };
    auto all = [&](bool mute, std::initializer_list<int> solo){ A.edit([&](Engine& E, Sound&){ for (auto& t : E.rings) t.mute = t.solo = false; if (mute) E.rings[(size_t)A.sel].mute = true; for (int i : solo) E.rings[(size_t)i].solo = true; }, false); pump(0.04); };
    auto solos = [&]{ String o; A.read([&](const Engine& E, const Sound&){ for (size_t i = 0; i < E.rings.size(); i++) if (E.rings[i].solo) o << (int)i; }); return o; };
    auto mutes = [&]{ String o; A.read([&](const Engine& E, const Sound&){ for (size_t i = 0; i < E.rings.size(); i++) if (E.rings[i].mute) o << (int)i; }); return o; };
    v.setSize(411, 891); v.resized(); v.addToDesktop(0); v.setVisible(true); auto* peer = v.getPeer(); int64 clock = Time::currentTimeMillis();
    auto on = [&](Component& c, Point<float> p){ return v.getLocalPoint(&c, p); }; auto mid = [&](Component& c){ return on(c, c.getLocalBounds().toFloat().getCentre()); };
    std::array<bool, 2> isDown{}; auto finger = [&](int f, Point<float> p, bool dn){   // two fingers: the mouse and the pen (this desktop has no touch)
      auto send = [&](bool d){ peer->handleMouseEvent(f ? IT::pen : IT::mouse, p, d ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, clock += 8); }; if (dn && !isDown[(size_t)f]) send(false); send(dn); isDown[(size_t)f] = dn; };
    auto press = [&](Component& c, int ms, int f = 0){ const auto p = mid(c); finger(f, p, true); if (ms) Thread::sleep(ms); sc.frame(); finger(f, p, false); pump(0.03); };
    auto name = [&](int i){ return A.view.rings[(size_t)i].name.toUpperCase(); };
    shut(); all(false, {}); if (!A.playing()) A.toggle(); pump(0.1);

    {   // where they are: the same place on every one of the ring's screens, big enough, over nothing
      struct At { String name; std::function<void()> go; };
      for (auto sz : { std::pair<int, int>{ 411, 891 }, { 411, 914 }, { 360, 740 }, { 891, 411 }, { 914, 411 }, { 740, 360 } }){
        const bool side = sz.first > sz.second; v.setSize(sz.first, sz.second); v.resized(); shut(); all(false, {}); String wrong; Rectangle<float> m0, s0;
        const bool main = !sc.quietM.isVisible() && !sc.quietS.isVisible() && !sc.quietWhy.isVisible(); toRing(3);
        const std::vector<At> ats = { { "play keys", []{} }, { "RHYTHM", [&]{ tap(sc.faceR, { 10, 10 }); } }, { "NOTES", [&]{ tap(sc.faceN, { 10, 10 }); } }, { "SOUND", [&]{ tap(sc.faceS, { 10, 10 }); } },
          { "Wave", [&]{ tap(sc.faceS, { 10, 10 }); pump(0.05); sc.setWave(true); } }, { "a step", [&]{ sc.setLock(3, 4); } } };
        auto face = [&](QK& k){ return k.face() + k.getPosition().toFloat(); };
        auto good = [&](QK& k, float w, float h){ const auto f = face(k); return k.isVisible() && f.getWidth() >= w && f.getHeight() >= h && k.getHeight() >= 44 && k.getWidth() >= 44 && sc.getLocalBounds().contains(k.getBounds()) && sc.getComponentAt(k.getBounds().getCentre()) == &k; };
        for (auto& a : ats){
          toRing(3); if (sc.shown >= 0) sc.setFace(-1); a.go(); pump(0.05); String no; const auto m = face(sc.quietM), s = face(sc.quietS);
          if (m0.isEmpty()){ m0 = m; s0 = s; }
          if (m != m0 || s != s0) no << " moved"; if (!good(sc.quietM, 49, 48) || !good(sc.quietS, 49, 48)) no << " small or covered"; if (sc.quietM.getBounds().intersects(sc.quietS.getBounds())) no << " on each other"; if (!sc.rings.getBounds().toFloat().contains(m.getUnion(s))) no << " off the glass"; if (!tidy()) no << " untidy";
          if (side ? !(m.getY() == s.getY() && s.getX() - m.getRight() < 8 && m.getX() < sc.getWidth() / 4) : !(m.getWidth() == 66 && s.getWidth() == 66 && m.getCentreX() - (float)R.getX() < 50 && (float)R.getRight() - s.getCentreX() < 50)) no << " elsewhere";
          for (bool so : { false, true }) for (int say = 0; say < 3; say++){   // the ring, the tabs and what they say: clear of each other, whatever it says
            all(say == 1, say == 2 ? std::initializer_list<int>{ 0, 1 } : say == 0 ? std::initializer_list<int>{ 5 } : std::initializer_list<int>{});
            const auto k = (so ? s : m).translated((float)-R.getX(), (float)-R.getY()), big = R.bigRing(), w = sc.quietWhy.getBounds().toFloat().translated((float)-R.getX(), (float)-R.getY()); const auto c = big.getCentre();
            if (!sc.waveOn() && c.getDistanceFrom(k.getConstrainedPoint(c)) < big.getWidth() / 2) no << " on the ring";
            if (!sc.waveOn()) for (int t = 0; t < (int)R.rowChips().size(); t++) if (R.rowChip(t).intersects(k) || (side && t && R.rowChip(t).getY() - R.rowChip(t - 1).getY() < 43.5f)) no << " on a tab (" << t << ")";
            if (!sc.quietWhy.isVisible() || sc.quietWhy.lines().isEmpty() || w.intersects(k)) no << " says nothing (" << say << ")"; if (say != 1 && (!sc.quietWhy.can() || sc.quietWhy.getHeight() < (side ? 34 : 40))) no << " can't be tapped (" << sc.quietWhy.getHeight() << ")"; }
          all(false, {}); if (no.isNotEmpty()) wrong << " " << a.name << ":" << no; if (sc.waveOn()) sc.setWave(false); sc.setLock(-1, -1); }
        toRow(3); const auto open = R.rowHead(RV::Mute) + R.getPosition().toFloat(); if (!good(sc.quietM, 38, 34) || !good(sc.quietS, 38, 34) || face(sc.quietM) != open || !tidy()) wrong << " the open row";
        tap(R, R.rowHead(RV::Notes).getCentre()); pump(0.1); R.settle(); pump(0.03); if (R.zoom() != 2 || !good(sc.quietM, 38, 34) || !good(sc.quietS, 38, 34) || std::abs(face(sc.quietM).getX() - open.getX()) > 0.6f || !tidy()) wrong << " the piano roll";
        tap(R, R.rollHead(RV::Notes).getCentre()); pump(0.1); R.settle(); if (R.zoom() != 1 || !R.rowOpen()) wrong << " (its key back to the row)";
        toRing(3); for (int pg : { 1, 2 }){ sc.openPage(pg); pump(0.05); const bool here = pg == 1 || side;
          if (here ? !(good(sc.quietM, 44, 34) && good(sc.quietS, 44, 34)) : (sc.quietM.isVisible() || sc.quietS.isVisible())) wrong << " page " << pg;
          if (pg == 1 && !side && (sc.quietS.getRight() > sc.pageDone.getX() || sc.quietS.getBounds().intersects(sc.pageDone.getBounds()) || std::abs(face(sc.quietS).getCentreY() - (float)sc.pageDone.getBounds().getCentreY()) > 1)) wrong << " not beside DONE";
          if (pg == 1 && !side) for (int i : { 3, 5 }){ A.select(i); all(false, { 0 }); if (!sc.quietWhy.isVisible() || !sc.quietWhy.can() || sc.quietWhy.lines().isEmpty() || sc.quietWhy.getRight() > sc.quietM.getX() || sc.quietWhy.getHeight() < 44) wrong << " no word on " << A.view.rings[(size_t)i].name; all(false, {}); A.select(3); pump(0.03); }
          if (pg == 1 && side && face(sc.quietM) != m0) wrong << " moved beside its page"; }
        sc.openPage(0); pump(0.03);
        check(main && wrong.isEmpty(), String(sz.first) + "x" + String(sz.second) + ": M and S in one place (" + String(m0.getWidth(), 0) + "x" + String(m0.getHeight(), 0) + ") with the play keys, RHYTHM, NOTES, SOUND, the wave and a step; in the row's head, the piano roll's, by a page's DONE; over nothing; none on the main screen" + wrong);
      }
      v.setSize(411, 891); v.resized();
    }
    {   // the wave's own finger: the envelope is over them
      toRing(4); tap(sc.faceS, { 10, 10 }); pump(0.05); sc.setWave(true); pump(0.1); auto& W = sc.wave->scope; const int foot = W.getBottom() + sc.wave->getY() - (sc.quietM.getY()); check(W.opened.foot >= sc.rings.getBottom() - sc.quietM.getY() && foot >= 0 && sc.wave->getBounds() == R.getBounds(), "the Wave view: the envelope ends over M and S (" + String(W.opened.foot) + " left free)"); sc.setWave(false);
    }
    {   // how they work: the sound as the finger lands; a tap stays, a hold gives back
      String wrong; const int u = A.undoDepth();
      for (int w = 0; w < 5; w++){
        if (w == 0) toRing(4); else if (w == 1) toRow(4); else if (w == 2){ toRow(3); tap(R, R.rowHead(RV::Notes).getCentre()); pump(0.1); R.settle(); } else if (w == 3){ toRing(4); sc.openPage(1); } else { toRing(4); tap(sc.faceS, { 10, 10 }); pump(0.03); sc.setWave(true); } pump(0.05);
        const int me = A.sel; const String m(me);
        for (bool so : { false, true }){
          all(false, {}); QK& k = so ? sc.quietS : sc.quietM; auto is = [&]{ return so ? solos() == m && mutes().isEmpty() : mutes() == m && solos().isEmpty(); }; auto none = [&]{ return solos().isEmpty() && mutes().isEmpty(); };
          const int rn = ring(me).r, z = R.zoom(); bool ok = none(); const auto p = mid(k);
          finger(0, p, true); ok = ok && is() && (so ? A.view.rings[(size_t)(me ? 0 : 1)].hushed && !A.view.rings[(size_t)me].hushed : A.view.rings[(size_t)me].hushed); finger(0, p, false); pump(0.03); ok = ok && is() && k.isOn();   // tap: on, and it stays
          finger(0, p, true); ok = ok && none(); Thread::sleep(360); pump(0.04); ok = ok && none() && k.held(); finger(0, p, false); ok = ok && is(); pump(0.03);         // held while it's lit: off for as long
          press(k, 0); ok = ok && none(); finger(0, p, true); ok = ok && is(); Thread::sleep(360); pump(0.02); ok = ok && is(); finger(0, p, false); ok = ok && none(); pump(0.03);                       // tapped off; held: on for as long
          finger(0, p, true); finger(0, p.translated(0, -90), true); finger(0, p.translated(60, -120), true); finger(0, p.translated(60, -120), false); pump(0.03); ok = ok && is() && ring(me).r == rn && R.zoom() == z && A.sel == me;   // (a finger that slides off it turns nothing)
          if (!ok) wrong << " " << w << (so ? "S" : "M"); }
      }
      all(false, {}); check(wrong.isEmpty() && A.undoDepth() == u, "M and S on the big ring, the open row, the piano roll, its page and the wave: heard as the finger lands; a tap stays, a hold gives back, lit or not; no step for Undo, and never the ring turned" + wrong);
    }
    {   // two thumbs: S held while the other moves a fader, and what Undo gives back
      toRing(4); while (A.canUndo()) A.undo(); all(false, {}); tap(sc.faceS, { 10, 10 }); pump(0.1); HwFader* fd = nullptr; for (auto* c : sc.panel.getChildren()) if (auto* x = dynamic_cast<HwFader*>(c)) if (x->isVisible()){ fd = x; break; }
      auto tone = [&]{ double x = 0; A.read([&](const Engine&, const Sound& S){ const auto& y = S.rings[4].syn; x = y.ti + y.co * 3 + y.sh * 7 + y.ha * 11 + y.mo * 13 + y.tm * 17 + y.sz * 19; }); return x; };
      bool ok = fd != nullptr; double a = 0, b = 0, c = 0; if (fd){
        const auto p = mid(sc.quietS), q = on(*fd, { fd->getWidth() * 0.45f, fd->getHeight() / 2.f }); a = tone(); finger(0, p, true); pump(0.02); finger(1, q, true); finger(1, q.translated(20, 0), true); finger(1, q.translated(45, 0), true); pump(0.03);
        ok = solos() == "4" && sc.quietS.held(); b = tone(); Thread::sleep(330); finger(1, q.translated(70, 0), true); pump(0.02); c = tone(); ok = ok && b != a && c != b && solos() == "4"; finger(0, p, false); pump(0.03); ok = ok && solos().isEmpty();
        finger(1, q.translated(90, 0), true); pump(0.02); ok = ok && tone() != c; finger(1, q.translated(90, 0), false); pump(0.03);
        // the other way round: the fader first; and its step undone doesn't bring the solo back
        finger(1, q, true); finger(1, q.translated(-15, 0), true); finger(0, p, true); finger(1, q.translated(-40, 0), true); pump(0.02); ok = ok && solos() == "4"; finger(1, q.translated(-40, 0), false); Thread::sleep(330); finger(0, p, false); pump(0.03); ok = ok && solos().isEmpty();
        finger(0, p, true); finger(1, q, true); finger(1, q.translated(-30, 0), true); finger(1, q.translated(-30, 0), false); Thread::sleep(330); finger(0, p, false); pump(0.02); const double d = tone(); A.undo(); pump(0.03); ok = ok && tone() != d && solos().isEmpty() && mutes().isEmpty(); while (A.canUndo()) A.undo(); pump(0.03); ok = ok && tone() == a && solos().isEmpty(); }
      check(ok, "two thumbs: S held while the other moves TONE (" + String(a, 2) + ", " + String(b, 2) + ", " + String(c, 2) + "), both at once, either first; Undo gives back the fader and no solo");
      const auto pm = mid(sc.quietM), ps = mid(sc.quietS); finger(0, pm, true); finger(1, ps, true); const bool both = solos() == "4" && mutes() == "4"; Thread::sleep(330); finger(0, pm, false); const bool one = solos() == "4" && mutes().isEmpty(); finger(1, ps, false); pump(0.03); check(both && one && solos().isEmpty(), "M and S under two fingers: each its own");
      finger(0, ps, true); Screen::touchesLost(); pump(0.02); const bool lost = solos().isEmpty() && !sc.quietS.held(); finger(0, ps, false); pump(0.02); check(lost && solos().isEmpty(), "the system takes the finger away: as it was before");
      finger(0, ps, true); Thread::sleep(330); A.loadPreset("Live"); A.edit([](Engine& E, Sound&){ E.rings[4].solo = true; }, false); pump(0.05); finger(0, ps, false); pump(0.03); check(solos() == "4", "another pattern under a held S: letting go leaves that one alone"); all(false, {});
    }
    {   // solo comes along with the ring in hand
      auto& D = sc.top.dots; auto dot = [&](int i){ const float w = (float)D.getWidth() / (float)D.n; tap(D, { w * ((float)i + 0.5f), 10 }); pump(0.05); };
      toRing(4); all(false, { 4 }); dot(2); const bool d = A.sel == 2 && solos() == "2"; toRow(2); all(false, { 2 }); tap(R, { 200.f, R.rowArea(0).getCentreY() }); pump(0.3); const bool row = A.sel == 0 && solos() == "0";
      toRing(4); all(false, { 1, 4 }); dot(2); const bool two = A.sel == 2 && solos() == "14"; all(false, { 1 }); dot(3); const bool other = solos() == "1"; all(false, {}); dot(4); const bool none = solos().isEmpty();
      const auto p = mid(sc.quietS); finger(0, p, true); dot(2); const bool heldOn = solos() == "2"; Thread::sleep(330); finger(0, p, false); pump(0.03); const bool gone = solos().isEmpty();
      shut(); A.select(4); all(false, { 4 }); toRing(1); const bool mainScreen = solos() == "4"; all(false, {});
      check(d && row && two && other && none, "the only solo comes along: by a dot, by another row; with two solo, or another one's, nothing moves"); check(heldOn && gone, "S held while a dot is tapped: that ring is solo, and let go, none is"); check(mainScreen, "a ring opened from the main screen: the solo stays where it is");
    }
    {   // why it's quiet
      toRing(4); auto& W = sc.quietWhy; all(false, {}); const bool nothing = !W.isVisible(); all(false, { 4 }); const bool own = !W.isVisible(); all(false, { 0 }); const String one = W.text(); all(false, { 0, 1 }); const String two = W.text(); all(false, { 0, 1, 2 }); const String three = W.text(); const bool can = W.can();
      all(true, { 0 }); const bool muted = W.text() == "MUTED" && !W.can(); press(W, 0); const bool stays = solos() == "0"; all(false, { 0, 1 }); const int u = A.undoDepth(); press(W, 0); const bool ends = solos().isEmpty() && !W.isVisible() && A.undoDepth() == u;
      check(nothing && own && one == name(0) + " IS SOLO" && two == name(0) + " + " + name(1) + " ARE SOLO" && three == "3 RINGS ARE SOLO" && can && muted && stays, "between them, why it's quiet: " + one + ", " + two + ", " + three + ", MUTED; nothing when it isn't"); check(ends, "tapped, it ends every solo");
    }
    {   // the ring keys: a hold solos while the finger is still down, a tap on a solo only ends it
      shut(); all(false, {}); auto& L = sc.legend; auto key = [&](int i){ return on(L, L.rowArea(i).getCentre()); }; const int u = A.undoDepth(); auto wait = [&](int ms){ const auto t0 = Time::getMillisecondCounter(); while (Time::getMillisecondCounter() - t0 < (uint32)ms){ Thread::sleep(10); pump(0.02); } };
      finger(0, key(1), true); wait(200); const bool notYet = solos().isEmpty() && mutes().isEmpty(); wait(160); const bool down = solos() == "1"; finger(0, key(1), false); pump(0.03); const bool stays = solos() == "1" && mutes().isEmpty();
      finger(0, key(1), true); finger(0, key(1), false); pump(0.03); const bool ends = solos().isEmpty() && mutes().isEmpty(); finger(0, key(1), true); finger(0, key(1), false); pump(0.03); const bool mute = mutes() == "1"; finger(0, key(1), true); finger(0, key(1), false); pump(0.03);
      all(false, { 1 }); finger(0, key(1), true); wait(360); const bool off = solos().isEmpty(); finger(0, key(1), false); pump(0.03);
      finger(0, key(0), true); finger(1, key(2), true); wait(360); const bool two = solos() == "02"; finger(0, key(0), false); finger(1, key(2), false); pump(0.03); all(false, {});
      finger(0, key(0), true); finger(0, key(1), true); wait(360); finger(0, key(1), false); pump(0.03); const bool slid = solos().isEmpty() && mutes().isEmpty();
      check(notYet && down && stays && off, "a ring key held: its solo comes at 0.3 s, the finger still down, and stays (held again: it ends)"); check(ends && mute, "a tap on one that's solo ends its solo and doesn't mute it; the next tap mutes"); check(two && slid && A.undoDepth() == u, "two at once, each its own; slid off its key: nothing; no steps for Undo");
    }
    all(false, {}); v.removeFromDesktop(); if (A.playing()) A.toggle(); pump(0.05);
    }

    if (part.isEmpty() || part == "evolve"){
    // ----- Evolve, on RANDOM -----
    using RV = eui::RingsView; auto& D = sc.deck; auto shut = [&]{ for (int k = 0; k < 8 && (R.zoom() != 0 || sc.page || sc.sheet); k++){ if (R.zoom() == 1 && !R.rowOpen() && !sc.page) tap(sc.top.zRings, { 10, 10 }); else sc.back(); pump(0.1); R.settle(); } };
    auto key = [&](const String& t){ HwKey* out = nullptr; for (auto* c : D.getChildren()) if (auto* k = dynamic_cast<HwKey*>(c)) if (k->isVisible() && k->text == t) out = k; return out; };
    struct Ev { bool on, hand; int bars; }; auto ev = [&]{ Ev e{}; A.read([&](const Engine& E, const Sound&){ e = { E.evolving, E.evolveHand, E.evolveBars }; }); return e; };
    auto at = [&](Component& c, Point<float> p, Point<float> down){ return MouseEvent(Desktop::getInstance().getMainMouseSource(), p, ModifierKeys(), MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation, MouseInputSource::defaultRotation, MouseInputSource::defaultTiltX, MouseInputSource::defaultTiltY, &c, &c, Time::getCurrentTime(), down, Time::getCurrentTime(), 1, p != down); };
    auto pats = [&]{ String o; A.read([&](const Engine& E, const Sound&){ for (auto& t : E.rings){ o << (int)t.mode << "/" << t.n << "/" << (t.mode == euclid::Mode::Grid ? 0 : t.k) << "/" << (t.mode == euclid::Mode::Grid ? 0 : t.r) << ":"; for (int j = 0; j < t.n; j++) o << (t.cells[(size_t)j].on ? String(t.cells[(size_t)j].vel) : String(".")) << ","; o << "\n"; } }); return o; };
    auto wipe = [&]{ while (A.canUndo()) A.undo(); A.setEvolve(0); A.edit([](Engine& E, Sound&){ E.dejaVu = 0; E.frozen = false; }, false); pump(0.03); };
    v.setSize(411, 891); v.resized(); shut(); wipe(); A.loadPreset("Empty"); while (A.undoDepth() > 1) A.undo(); if (!A.playing()) A.toggle(); pump(0.05);
    const char* words[5] = { "OFF", "8 BARS", "4 BARS", "2 BARS", "1 BAR" }; const int every[5] = { 0, 8, 4, 2, 1 };
    for (auto sz : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 } }){
      v.setSize(sz.first, sz.second); v.resized(); wipe(); shut(); pump(0.05); String wrong; auto* K = key("RANDOM"); if (!K){ check(false, "RANDOM is there"); continue; }
      const auto c = K->getLocalBounds().toFloat().getCentre(); const float room = (float)sc.getWidth() - sc.getLocalPoint(K, c).x; const int u = A.undoDepth();
      auto drag = [&](int from, std::vector<Point<float>> pts, std::function<void(int)> each){ A.setEvolve(every[from]); pump(0.02); K->mouseDown(at(*K, c, c)); for (size_t k = 0; k < pts.size(); k++){ K->mouseDrag(at(*K, c + pts[k], c)); each((int)k); } K->mouseUp(at(*K, c + pts.back(), c)); pump(0.03); };
      auto is = [&](int want){ const auto e = ev(); return e.on == (want > 0) && (!want || (e.bars == every[want] && e.hand)) && K->text == words[want] && K->sub == "EVOLVE" && std::abs(K->level - (want ? (float)want / 4 : -1.f)) < 0.01f && K->active == (want > 0); };
      drag(0, { { -24, 0 }, { -48, 0 }, { -72, 0 }, { -96, 0 }, { -48, 0 }, { -2, 0 }, { -300, 0 } }, [&](int k){ const int w[7] = { 1, 2, 3, 4, 2, 0, 4 }; if (!is(w[k])) wrong << " left " << k; });
      if (K->text != "RANDOM" || K->sub != "EVOLVE" || K->level != 1) wrong << " (let go: " << K->text << ")";
      drag(4, { { -24, 0 }, { -72, 0 }, { -120, 0 } }, [&](int k){ const int w[3] = { 3, 1, 0 }; if (!is(w[k])) wrong << " less " << k; }); if (ev().on || K->text != "RANDOM" || K->sub.isNotEmpty() || K->level >= 0 || K->active) wrong << " off";
      drag(0, { { room * 0.45f, 0 }, { room - 3, 0 } }, [&](int k){ if (k == 0 ? !ev().on : !is(4)) wrong << " right " << k << " (" << K->text << ")"; });   // (all of it before the screen ends)
      drag(1, { { room - 3, 0 } }, [&](int){ if (!is(4)) wrong << " right from 8"; }); drag(2, { { 3, -24 }, { 0, -60 }, { 0, 30 } }, [&](int k){ const int w[3] = { 3, 4, 1 }; if (!is(w[k])) wrong << " up " << k; });
      const String p0 = pats(); wipe(); K->mouseDown(at(*K, c, c)); K->mouseUp(at(*K, c, c)); pump(0.02); const bool shook = pats() != p0 && !ev().on; K->onHold(); if (!shook || pats() != p0) wrong << " tap or hold";
      check(wrong.isEmpty() && K->getWidth() >= 44 && K->getHeight() >= 44, String(sz.first) + "x" + String(sz.second) + ": RANDOM dragged sideways: OFF, 8 BARS, 4 BARS, 2 BARS, 1 BAR, either way from off and all of it before the screen's edge; lit, with its level; tap and hold as before" + wrong);
      ignoreUnused(u);
    }
    v.setSize(411, 891); v.resized(); shut();
    {   // Empty, a few steps drawn, 1 BAR: the ring changes, flashes, and one hold is back
      wipe(); A.loadPreset("Empty"); A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Grid); E.setBpm(200); for (int j = 0; j < 16; j++) E.rings[0].cells[(size_t)j].on = j == 0 || j == 4 || j == 7 || j == 10 || j == 12; E.ringChanged(0); }); pump(0.05); const String p0 = pats(); if (A.playing()) A.toggle(); A.toggle(); pump(0.03);
      auto* K = key("RANDOM"); const auto c = K->getLocalBounds().toFloat().getCentre(); K->mouseDown(at(*K, c, c)); K->mouseDrag(at(*K, c.translated(-60, 0), c)); K->mouseDrag(at(*K, c.translated(-100, 0), c)); K->mouseUp(at(*K, c.translated(-100, 0), c)); A.edit([](Engine& E, Sound&){ E.setBpm(200); }, false);
      int changed = 0, lit = 0, wrongRing = 0; bool one = true; String was = p0; float most = 0; for (int k = 0; k < 420; k++){ pump(0.02); const String is = pats(); if (is != was){ changed++; if (R.evolvedFlash(0) > 0.5f) lit++; for (int i = 1; i < R.state().nRings; i++) if (R.evolvedFlash(i) > 0) wrongRing++; } was = is; one = one && ring(0).cells[0].on; most = jmax(most, R.evolvedFlash(0)); }
      check(changed >= 4 && one && lit == changed && !wrongRing, "Empty, five steps drawn, RANDOM to 1 BAR: the ring changes each bar (" + String(changed) + " in 7 bars), keeps step 1 and flashes, only that ring" + (changed >= 4 && one && lit == changed && !wrongRing ? String() : ": step 1 " + String((int)one) + ", lit " + String(lit) + ", another ring " + String(wrongRing) + "\n" + p0 + was));
      if (A.playing()) A.toggle(); const auto t0 = Time::getMillisecondCounter(); R.evolved(0); const float f0 = R.evolvedFlash(0); Thread::sleep(250); const float f1 = R.evolvedFlash(0); while (Time::getMillisecondCounter() - t0 < 520) Thread::sleep(5); check(f0 > 0.95f && f1 > 0.5f && f1 < f0 && R.evolvedFlash(0) == 0, "the flash: once, for half a second");
      const String now = pats(); A.randomize(); A.randomize(); A.randomBack(); A.randomBack(); const bool shakes = pats() == now; const int u = A.undoDepth(); A.randomBack(); const bool exact = pats() == p0; const bool step = A.undoDepth() == u + 1; A.undo(); const bool undone = pats() == now; A.randomBack(); check(shakes && exact && step && undone && pats() == p0 && ev().on && ev().bars == 1, "hold: the shakes since, then the pattern exactly as drawn; Undo has what was there; Evolve stays on");
    }
    {   // it waits, and says why
      auto* K = key("RANDOM"); const auto c = K->getLocalBounds().toFloat().getCentre(); String wrong;
      for (int w = 0; w < 4; w++){ A.setEvolve(4); A.edit([w](Engine& E, Sound&){ E.dejaVu = w == 1 ? 0.5 : w == 3 ? 0.3 : 0; E.frozen = w == 2; }, false); pump(0.04); const bool dim = K->waits; K->mouseDown(at(*K, c, c)); K->mouseDrag(at(*K, c.translated(-30, 0), c)); const String said = sc.hint.isVisible() ? sc.hint.text : String(); const auto b = sc.hint.getBounds();
        if (said.isNotEmpty() && (!sc.getLocalBounds().contains(b) || b.intersects(R.getBounds()) || b.getBottom() > D.getY() + 1)) wrong << " covers " << w; K->mouseUp(at(*K, c.translated(-30, 0), c)); const String want = w == 1 ? String(CharPointer_UTF8("Waits while D\xc3\x89J\xc3\x80 VU loops")) : w == 2 ? String("Waits while FREEZE is on") : String(); if (dim != (w == 1 || w == 2) || said != want) wrong << " " << w << " (" << said << ")"; sc.hint.setVisible(false); }
      check(wrong.isEmpty(), "DÉJÀ VU loops or FREEZE: its level dimmed, and dragged then, it says why over the keys; not at 30%" + wrong);
      A.edit([](Engine& E, Sound&){ E.dejaVu = 0; E.frozen = false; }, false); pump(0.02);
    }
    {   // a pattern from before asks for what it always did; a saved one keeps its setting
      A.setEvolve(2); const String mine = A.currentJson(); const auto now0 = JSON::parse(mine); auto* m0 = now0["mix"].getDynamicObject(); const bool has = m0 && (int)m0->getProperty("eb") == 2 && (int)m0->getProperty("eh") == 1; auto old = JSON::parse(mine); if (auto* m = old["mix"].getDynamicObject()){ m->removeProperty("eb"); m->removeProperty("eh"); }
      A.setEvolve(0); A.loadPattern(JSON::toString(old, true), "Old"); pump(0.03); const auto o = ev(); auto* K = key("RANDOM"); const bool lit = K && K->active && K->level == 0.5f; A.loadPattern(mine, "Mine"); pump(0.03); const auto e = ev(); check(has && o.on && o.bars == 4 && !o.hand && lit && e.on && e.bars == 2 && e.hand, "a pattern saved before, with Evolve on: every 4 bars, its hand-made rings left alone, the key lit; one saved now keeps 2 BARS");
      A.setEvolve(1); A.loadPreset("Empty"); const auto n = ev(); A.loadPreset("Turing drift"); const auto t = ev(); check(n.on && n.bars == 1 && n.hand && t.on && t.bars == 4 && !t.hand, "a new empty pattern keeps your setting; Turing drift asks for its own"); A.loadPreset("Live"); wipe();
    }
    {   // a tablet: its own key, the same drag
      v.setSize(1133, 744); v.resized(); shut(); pump(0.1); auto* K = key("EVOLVE"); auto* N = key("RANDOM"); bool ok = K && N; if (ok){ const auto c = K->getLocalBounds().toFloat().getCentre(), q = N->getLocalBounds().toFloat().getCentre(); tap(*K, c); pump(0.03); ok = ev().on && ev().bars == 4 && ev().hand && K->active && K->level == 0.5f; tap(*K, c); pump(0.03); ok = ok && !ev().on && K->level < 0;
        K->mouseDown(at(*K, c, c)); K->mouseDrag(at(*K, c.translated(96, 0), c)); ok = ok && K->text == "1 BAR" && ev().bars == 1; K->mouseUp(at(*K, c.translated(96, 0), c)); pump(0.03); ok = ok && K->text == "EVOLVE" && ev().on; tap(*K, c); N->mouseDown(at(*N, q, q)); N->mouseDrag(at(*N, q.translated(90, 0), q)); N->mouseUp(at(*N, q.translated(90, 0), q)); pump(0.02); ok = ok && !ev().on && N->text == "RANDOM"; }
      check(ok, "a tablet: EVOLVE keeps its key: tapped, every 4 bars; dragged, how often; RANDOM as it was"); v.setSize(411, 891); v.resized(); pump(0.05);
    }
    wipe(); if (A.playing()) A.toggle(); pump(0.05); ignoreUnused(sizeof(RV));
    }

    if (part.isEmpty() || part == "away"){   // stopped, off the screen and silent, the sound rests; anything that should be heard wakes it, and nobody hears it was away
      auto run = [&](double secs){ std::vector<float> x; A.renderOffline(secs, &x); return x; }; auto top = [](const std::vector<float>& x){ float m = 0; for (float q : x) m = jmax(m, std::abs(q)); return m; };
      auto until = [&](double most){ double t = 0; for (; t < most && !A.resting(); t += 0.25) A.renderOffline(0.25); return t; };
      auto jump = [&](const std::vector<float>& x){ float m = 0; for (size_t i = 1; i < jmin(x.size(), (size_t)96); i++) m = jmax(m, std::abs(x[i] - x[i - 1])); return x.empty() ? 1.f : jmax(m, std::abs(x[0])); };   // (the first 2 ms after it wakes: PLAY itself comes 50 ms later)
      for (const char* n : { "Heavy dub", "Dark breaks" }){
        A.loadPreset(n); A.setAway(false); if (A.playing()) A.toggle(); A.toggle(); run(4); A.setAway(true); run(4); const bool plays = !A.resting() && top(run(0.5)) > 0.001f; A.toggle();
        const double slept = until(120); check(plays && A.resting() && slept > 2, String(n) + ": plays on with another app in front, and rests " + String(slept, 1) + " s after STOP");
        const auto t0 = Time::getMillisecondCounterHiRes(); const auto z = run(20); const double cost = (Time::getMillisecondCounterHiRes() - t0) / 20000; check(top(z) == 0 && A.resting() && cost < 0.002, String(n) + ": resting costs " + String(cost * 100, 3) + "% of the time, and is silent");
        A.toggle(); const auto w = run(0.04), p = run(1.5); check(!A.resting() && jump(w) < 2e-5f && top(p) > 0.01f, String(n) + ": PLAY wakes it, no click (" + String(jump(w), 7) + "), and it plays (" + String(top(p), 2) + ")");
        A.toggle(); until(120); const bool r1 = A.resting(); A.audition(0); const auto h = run(0.4); check(r1 && !A.resting() && top(h) > 0.005f, String(n) + ": a ring's sound wakes it (" + String(top(h), 3) + ")");
        until(120); const bool r2 = A.resting(); A.setAway(false); A.renderOffline(0.01); check(r2 && !A.resting(), String(n) + ": back on the screen it's awake"); run(8); check(!A.resting(), String(n) + ": and stays so, just back (the \"still\" part: when nobody touches it)"); }
      {   // left, or closed, just after a change: it's kept at once, not when the timer gets to it 2.5 s later (Android may end Euclid before that)
        A.loadPreset("Start"); A.autosave(); const auto kept = [&]{ return JSON::toString(JSON::parse(A.dataDir().getChildFile("current.json").loadFileAsString())["pattern"], true); }; const auto open = [&]{ return JSON::toString(JSON::parse(A.currentJson()), true); };
        const String before = kept(); A.edit([](Engine& E, Sound&){ E.rings[1].n = 13; E.rings[1].k = 5; E.ringChanged(1); }); const bool waits = kept() == before; suspended(); const bool now = kept() == open() && kept() != before; resumed();
        check(waits && now, String("a change made just before leaving Euclid is kept as it leaves") + (waits ? "" : " (the timer had it already)") + (now ? "" : " (lost)")); }
      { struct Looks : Watcher { int n = 0; void tick() override { n++; } } looks; A.watch(&looks); auto in = [&](int ticks){ looks.n = 0; for (int k = 0; k < ticks; k++) A.timerTick(); return looks.n; };   // (30 a second)
        A.loadPreset("Heavy dub"); A.setAway(false); const int seen = in(30); A.setAway(true); A.toggle(); run(0.5); const int plays = in(30); A.toggle(); until(120); const bool r = A.resting(); const int rests = in(30); const bool z1 = eui::asleep; A.toggle(); run(0.05); in(1); const bool z2 = eui::asleep; A.toggle(); until(120); in(1); const bool z3 = eui::asleep; A.setAway(false); const bool z4 = eui::asleep; const int back = in(1);
        check(z1 && !z2 && z3 && !z4, "what's drawn frame by frame waits while it rests, not while it plays behind another app, and goes on as it comes back");
        { A.loadPreset("Heavy dub"); A.setAway(true); A.setUnseen(true); A.toggle(); run(0.5); const int dark = in(30); const bool z = eui::asleep; const auto x = run(1); const bool sounds = top(x) > 0.01f && !A.resting(); A.setUnseen(false); A.setAway(false); in(1); const bool up = !eui::asleep; const int again = in(30); A.toggle();
          check(dark == 2 && z && sounds && up && again == 30, "with the display dark it plays on and the screens are worked out twice a second (" + String(dark) + "), and as ever once it's seen again (" + String(again) + ")"); A.loadPreset("Heavy dub"); }
        A.unwatch(&looks); check(seen == 30 && plays == 30 && r && rests == 2 && back == 1, "the screens are kept up 30 times a second, resting 2 (" + String(seen) + ", playing behind another app " + String(plays) + ", resting " + String(rests) + "), and at once when it's back"); }
      while (A.canUndo()) A.undo(); }
    if (part.isEmpty() || part == "still" || part == "wakes" || part == "after"){   // nobody there: stopped, silent and not touched for ten seconds, Euclid rests on the screen too, and anything at all wakes it
      struct Told : CachedComponentImage { int n = 0; Rectangle<int> where; void paint(Graphics&) override {} bool invalidateAll() override { n++; return true; } bool invalidate(const Rectangle<int>& r) override { n++; where = r; return true; } void releaseResources() override {} };   // (how often something asked to be drawn)
      struct Win : Component { void paint(Graphics&) override {} } win; win.setSize(411, 891); win.setVisible(true); win.addAndMakeVisible(v); v.setTopLeftPosition(0, 0); v.setSize(411, 891); v.resized(); win.addToDesktop(0); auto* told = new Told; v.setCachedComponentImage(told);
      auto run = [&](double secs){ std::vector<float> x; A.renderOffline(secs, &x); return x; }; auto top = [](const std::vector<float>& x){ float m = 0; for (float q : x) m = jmax(m, std::abs(q)); return m; };
      auto go = [&](double secs, int wall = 33){ for (double t = 0; t < secs; t += 0.033){ A.renderOffline(0.033); A.timerTick(); sc.frame(); Thread::sleep(wall); } };
      auto draws = [&](double secs){ told->n = 0; go(secs); return told->n; };
      auto leave = [&](double most = 40){ if (A.playing()) A.toggle(); const double t0 = Time::getMillisecondCounterHiRes(); while (!eui::asleep && Time::getMillisecondCounterHiRes() - t0 < most * 1000){ A.renderOffline(0.12); A.timerTick(); sc.frame(); Thread::sleep(30); } return eui::asleep && A.resting() && A.still(); };
      auto finger = [&](Point<float> p, bool down){ auto* peer = win.getPeer(); peer->handleMouseEvent(MouseInputSource::InputSourceType::mouse, p, down ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, Time::currentTimeMillis()); };
      A.setAway(false); A.loadPreset("Heavy dub"); R.settle();
      if (part.isEmpty() || part == "still"){   // (real seconds gone by, most of it: in three, side by side)
      check(A.stillAfter == 10000, "ten seconds without a touch");
      { A.stillAfter = 1500; if (A.playing()) A.toggle(); while (A.renderOffline(0.2), !([&]{ return top(run(0.3)) < 1e-5f; }())){} run(4); A.wake(); go(0.9); const bool early = A.resting() || eui::calm; const int breathes = draws(0.3); A.wake(); go(0.9); const bool again = A.resting(); go(1.0); const bool then = A.resting() && eui::calm && !eui::asleep; check(!early && !again && then && breathes >= 8, "silent for long: it waits for the time without a touch, from the last one on (" + String(breathes) + " drawn while it does)"); }
      A.stillAfter = 300;
      for (const bool grid : { false, true }){ A.loadPreset("Heavy dub"); R.setZoom(grid ? 1 : 0); sc.resized(); R.settle(); A.toggle(); go(1.0, 4); const String at = grid ? " (GRID)" : " (RINGS)"; const bool rests = leave(); const int n = draws(1.5); const auto x = run(3); check(rests && n == 0 && top(x) == 0 && A.resting(), "left alone, it rests on the screen: nothing drawn (" + String(n) + (n ? " at " + told->where.toString() : String()) + "), nothing heard" + at); }
      R.setZoom(0); sc.resized(); R.settle();
      { // the light: from breathing to a still ring, as bright as its middle, without a jump
        auto light = [&]{ const auto c = R.hubCentre(); const Image im = R.createComponentSnapshot(R.getLocalBounds(), true, 2); float m = 0, at = 0; for (float r = R.hubRadius() + 4; r < R.hubRadius() + 17; r += 0.25f){ const auto p = (c + Point<float>(0.6f, 0.8f) * r) * 2; const float b = im.getPixelAt((int)p.x, (int)p.y).getBrightness(); if (b > m){ m = b; at = r - R.hubRadius(); } } return std::pair<float, float>{ m, at }; };
        A.wake(); std::vector<std::pair<float, float>> l; float lo = 1, hi = 0; for (int k = 0; k < 70; k++){ A.touched(); go(0.033); const auto q = light(); lo = jmin(lo, q.first); hi = jmax(hi, q.first); } const double t0 = Time::getMillisecondCounterHiRes(); while (!eui::asleep && Time::getMillisecondCounterHiRes() - t0 < 6000){ go(0.033); l.push_back(light()); }
        float jump = 0; for (size_t k = 1; k < l.size(); k++) jump = jmax(jump, std::abs(l[k].second - l[k - 1].second)); const auto end = l.back(); check(end.first > lo + 0.02f && end.first < hi - 0.02f && std::abs(end.second - 10) < 1.2f && jump < 1.6f, "the light comes to a stand halfway, without a jump (from " + String(lo, 2) + ".." + String(hi, 2) + " to " + String(end.first, 2) + ", " + String(end.second, 1) + " px out)"); }
      }
      A.stillAfter = 300;
      if (part.isEmpty() || part == "wakes"){ // what wakes it: each of them, both the picture and the sound
        String no; auto wakes = [&](const char* what, std::function<void()> f, std::function<void()> back = {}){ if (!leave()){ no << " (not asleep before " << what << ")"; return; } f(); run(0.02); A.timerTick(); sc.frame(); const bool up = !eui::asleep && !A.resting(); if (back) back(); if (!up) no << " " << what; };
        wakes("a finger", [&]{ finger({ 3, 400 }, true); }, [&]{ finger({ 3, 400 }, false); }); wakes("PLAY", [&]{ A.toggle(); }); wakes("a change", [&]{ A.edit([](Engine& E, Sound&){ E.rings[0].r = 1; E.ringChanged(0); }); }); wakes("the screen turned", [&]{ v.setSize(891, 411); v.resized(); }, [&]{ v.setSize(411, 891); v.resized(); }); wakes("a controller", [&]{ A.midi.heard(MidiMessage::controllerEvent(1, 20, 64)); });
        A.keyMode = 1; wakes("a key", [&]{ A.midi.heard(MidiMessage::noteOn(1, 60, (uint8)100)); }); A.keyMode = 0; A.midi.followClock = true; wakes("a clock", [&]{ A.midi.heard(MidiMessage::midiClock()); }); A.midi.followClock = false; wakes("REC", [&]{ A.toggleRec(); }, [&]{ A.toggleRec(); if (A.lastRecording.existsAsFile()) A.lastRecording.deleteFile(); });
        check(no.isEmpty(), "a finger, PLAY, a change, the screen turned, a controller, a key, a clock and REC wake both" + (no.isEmpty() ? String() : ": not" + no));
        const bool z = leave(); for (int k = 0; k < 40; k++){ A.midi.heard(MidiMessage(0xFE)); A.midi.heard(MidiMessage::midiClock()); go(0.033); } check(z && eui::asleep && A.resting(), "a device that only says it's there, and a clock Euclid doesn't follow, don't");
        finger({ 3, 400 }, true); go(1.5); const bool held = !A.still() && !A.resting() && !eui::asleep; finger({ 3, 400 }, false); check(held, "a finger that stays down keeps it awake"); }
      if (part.isEmpty() || part == "after"){ // the first note after the rest is the one there would have been: the same run with a rest, and twice without one for as long as the sound's own clock went on. (Only patterns without chance in them: Pendulum, Live and Heavy dub aren't the same twice without a rest either)
        String off, told2; int good = 0; double worst = 0; for (const char* n : { "Start", "Dark breaks", "Jungle", "Soft drill" }){ std::array<std::vector<float>, 3> x; std::array<double, 3> at{}; double went = 0; auto clock = [&]{ double t = 0; A.read([&](const Engine&, const Sound& S){ t = S.now(); }); return t; };
          for (int k : { 0, 0, 1, 2 }){ A.loadPreset("Empty"); A.makeSoundAgain();   // (the very first is only to have everything made)
             A.loadPreset(n); A.edit([](Engine& E, Sound&){ E.keepSeed = 7; E.setEvolve(0); }, false); A.stillAfter = k ? 1 << 30 : 300; A.wake(); A.timerTick(); A.toggle(); run(2); A.toggle(); const double c = clock();
            if (!k){ if (!leave()) off << " " << n << " never slept"; went = clock() - c; run(20); } else for (int q = 0; clock() - c < went - 1e-6; q++){ run(0.004); if (q % 23 == 22){ A.timerTick(); sc.frame(); } }
            at[(size_t)k] = clock() - c; A.toggle(); x[(size_t)k] = run(1.2); A.toggle(); }
          auto far = [&](int a, int b){ float d = 0, loud = 0; for (size_t i = 0; i < x[0].size(); i++){ d = jmax(d, std::abs(x[(size_t)a][i] - x[(size_t)b][i])); loud = jmax(loud, std::abs(x[(size_t)a][i])); } return d / jmax(1e-6f, loud); };
          if (far(1, 2) > 0.001f) continue; good++; told2 << (told2.isEmpty() ? "" : ", ") << n; worst = jmax(worst, (double)far(1, 0)); if (far(1, 0) > 0.001f) off << " " << n << " " << String(far(1, 0), 4) << " (rested " << String(at[0], 6) << " s, not " << String(at[1], 6) << " and " << String(at[2], 6) << ")"; }
        check(off.isEmpty() && good == 4, "PLAY after the rest: what's heard is what would have been, from the first note on (" + told2 + "; at most " + String(worst * 100, 4) + "% off)" + off); }
      A.stillAfter = App::STILL_AFTER; A.wake(); v.setCachedComponentImage(nullptr); win.removeFromDesktop(); win.removeChildComponent(&v); while (A.canUndo()) A.undo(); pump(0.05); }
    if (part.isEmpty() || part == "lent" || part == "call"){   // the phone's sound, shared with calls, alarms and other apps' music. (What Android says is said here by hand)
      struct Rate : AudioIODevice { double sr; explicit Rate(double r) : AudioIODevice("test", "test"), sr(r) {} StringArray getOutputChannelNames() override { return { "L", "R" }; } StringArray getInputChannelNames() override { return {}; } Array<double> getAvailableSampleRates() override { return { sr }; } Array<int> getAvailableBufferSizes() override { return { 192 }; } int getDefaultBufferSize() override { return 192; }
          String open(const BigInteger&, const BigInteger&, double, int) override { return {}; } void close() override {} bool isOpen() override { return true; } void start(AudioIODeviceCallback*) override {} void stop() override {} bool isPlaying() override { return true; } String getLastError() override { return {}; } int getCurrentBufferSizeSamples() override { return 192; } double getCurrentSampleRate() override { return sr; } int getCurrentBitDepth() override { return 16; }
          BigInteger getActiveOutputChannels() const override { return 3; } BigInteger getActiveInputChannels() const override { return 0; } int getOutputLatencyInSamples() override { return 480; } int getInputLatencyInSamples() override { return 0; } } d44(44100), d48(48000);
      auto& log = phone::soundLog(); std::vector<float> R; using T = App::Taken; const int B = 256;
      auto run = [&](double secs){ std::vector<float> L; for (double t = 0; t < secs; t += B / A.sampleRate()){ std::vector<float> l((size_t)B), r((size_t)B); float* o[2] = { l.data(), r.data() }; A.audioDeviceIOCallbackWithContext(nullptr, 0, o, 2, B, {}); L.insert(L.end(), l.begin(), l.end()); } return L; };
      auto top = [](const std::vector<float>& x){ float m = 0; for (float q : x) m = jmax(m, std::abs(q)); return m; };
      auto wait = [&](int ms){ const auto t0 = Time::getMillisecondCounter(); while (Time::getMillisecondCounter() - t0 < (uint32)ms){ run(0.02); A.timerTick(); Thread::sleep(29); } };   // (about the timer's own 30 a second)
      auto steps = [&]{ int64_t s = 0; A.read([&](const Engine& E, const Sound&){ s = E.stepCount(); }); return s; };
      auto calm = [&]{ log.answer = 1; if (A.playing()) A.stop(); A.midi.mode = MidiOut::Off; A.midi.phoneSound = true; wait(3300); for (int k = 0; k < 60 && A.hushed(); k++) wait(300); log = {}; };
      if (A.playing()) A.toggle(); A.setAway(false); A.loadPreset("Heavy dub"); A.edit([](Engine& E, Sound&){ E.keepSeed = 7; E.setEvolve(0); }, false); calm();
      if (part != "call"){   // (most of it is real seconds gone by: in two halves, side by side)
      A.play(); const bool once = log.asked == 1; wait(300); const float p1 = top(run(1)); A.stop(); const int g0 = log.given; wait(1500); const int g1 = log.given; wait(1900); const int g2 = log.given; wait(1500);
      check(once && log.asked == 1 && p1 > 0.01f && g0 == 0 && g1 == 0 && g2 == 1 && log.given == 1, "PLAY asks for the phone's sound once, STOP gives it back three seconds later, once");
      A.play(); A.stop(); A.play(); wait(3300); check(log.asked == 2 && log.given == 1 && A.playing(), "STOP and PLAY again at once: still ours, not asked twice, not given back under the music"); calm();
      log.answer = 0; A.play(); wait(1500); const float no = top(run(1)); check(A.playing() && no > 0.01f && log.asked == 1, "refused: it plays anyway (" + String(no, 2) + "), and doesn't go on asking"); A.stop(); wait(200); log.answer = 1; A.play(); check(log.asked == 2, "the next PLAY asks again"); calm();
      log.answer = -1; A.play(); wait(2600); const int tries = log.asked; const bool on = A.playing() && top(run(0.5)) > 0.001f; log.answer = 1; wait(1200); const int then = log.asked; wait(1300); check(on && tries >= 2 && tries <= 5 && then == tries + 1 && log.asked == then, "nobody there to ask: it plays, and asks again once a second until there is (" + String(tries) + ")"); calm();
      A.midi.phoneSound = false; A.midi.mode = MidiOut::Notes; A.play(); wait(400); const int only = log.asked; A.midi.phoneSound = true; wait(1200); const int both = log.asked; A.midi.phoneSound = false; wait(3400); check(only == 0 && both == 1 && log.given == 1 && A.playing(), "only MIDI: not asked for. The phone's sound on as well: it is, and given back when that goes off, playing on"); calm();
      }
      if (part != "lent"){
      // a call: silent within 20 ms, and back in the very samples it would have been in without it
      const String same = A.currentJson(); auto fresh = [&]{ if (A.playing()) A.stop(); log.answer = 1; wait(3300); A.audioDeviceAboutToStart(&d44); A.audioDeviceAboutToStart(&d48); A.importText(same, "Same"); A.edit([](Engine& E, Sound&){ E.keepSeed = 7; E.setEvolve(0); }, false); run(1); };   // (the sound made anew: the same dice for both)
      { fresh(); A.play(); const int64_t s0 = steps(); const auto a = run(2); A.soundTaken(T::Away); const auto b = run(6); const bool plays = A.playing(); const int64_t s1 = steps(); A.soundTaken(T::Back); const auto c = run(3); std::vector<float> with(a); with.insert(with.end(), b.begin(), b.end()); with.insert(with.end(), c.begin(), c.end());
        fresh(); A.play(); std::vector<float> all = run(2); { const auto x = run(6), y = run(3); all.insert(all.end(), x.begin(), x.end()); all.insert(all.end(), y.begin(), y.end()); }
        const size_t in = (size_t)(0.021 * A.sampleRate()), n1 = a.size(), n2 = n1 + b.size(); float quiet = 0, other = 0, jump = 0, own = 0, first = 0; for (size_t i = 0; i < n1; i++) first = jmax(first, std::abs(with[i] - all[i])); for (size_t i = n1 + in; i < n2; i++) quiet = jmax(quiet, std::abs(with[i]));
        for (size_t i = n2 + in; i < with.size() && i < all.size(); i++) other = jmax(other, std::abs(with[i] - all[i])); for (size_t i = 1; i < with.size(); i++) jump = jmax(jump, std::abs(with[i] - with[i - 1])); for (size_t i = 1; i < all.size(); i++) own = jmax(own, std::abs(all[i] - all[i - 1]));
        check(plays && s1 > s0 + 20 && quiet == 0 && top(std::vector<float>(all.begin() + (long)n1, all.begin() + (long)n2)) > 0.01f, "a call: silent within 20 ms, and it runs on (" + String(s1 - s0) + " steps)");
        check(with.size() == all.size() && first == 0 && other < 1e-6f && top(c) > 0.01f, "afterwards it's back in time with itself: the same samples as without the call (" + String(other, 8) + " apart; before it " + String(first, 8) + ")"); check(jump <= own * 1.05f, "no click on the way out or in (" + String(jump, 3) + ", its own " + String(own, 3) + ")"); }
      { A.toggleRec(); A.soundTaken(T::Away); run(0.1); const float spk = top(run(1.5)); A.soundTaken(T::Back); A.toggleRec(); Thread::sleep(100); const File t = A.lastRecording; WavAudioFormat w; std::unique_ptr<AudioFormatReader> rd(w.createReaderFor(t.createInputStream().release(), true)); float tk = 0;
        if (rd){ AudioBuffer<float> x(2, (int)rd->lengthInSamples); rd->read(&x, 0, x.getNumSamples(), 0, true, true); tk = x.getMagnitude(0, x.getNumSamples() / 3, x.getNumSamples() / 3); } check(spk == 0 && tk > 0.005f, "a take made during a call keeps the music (" + String(tk, 2) + ")"); t.withFileExtension("mid").deleteFile(); t.deleteFile(); A.takeSaved = 0; }
      // STOP and PLAY in the middle of a call
      A.soundTaken(T::Away); run(0.1); A.stop(); const float t1 = top(run(0.5)); A.soundTaken(T::Back); const float t2 = top(run(1)); wait(3300); check(t1 == 0 && t2 == 0, "STOP in a call: its tail isn't heard after it"); for (int k = 0; k < 60 && A.hushed(); k++) wait(300); check(!A.hushed(), "and Euclid isn't left silent"); { const int n = log.asked; A.play(); run(0.1); A.soundTaken(T::Away); run(0.1); A.stop(); A.play(); run(0.05); const float t3 = top(run(1.5)); check(log.asked == n + 2 && t3 > 0.01f && !A.hushed(), "STOP, PLAY in a call: asked anew, and it sounds. PLAY is never dead (" + String(t3, 2) + ")"); }
      // another app's music; a word that comes too late
      calm(); A.play(); run(1); A.soundTaken(T::Gone); wait(50); const bool off = !A.playing(); wait(3400); const int n4 = log.asked; A.play(); run(0.1); check(off && log.asked == n4 + 1 && A.playing() && top(run(1)) > 0.01f, "another app's music: it stops, as STOP does, and the next PLAY asks again and sounds");
      A.toggleRec(); run(0.5); A.soundTaken(T::Gone); wait(1200); check(!A.recording() && A.lastRecording.getSize() > 50000, "a take in progress ends with it, whole"); { const File t = A.lastRecording; t.withFileExtension("mid").deleteFile(); t.deleteFile(); A.takeSaved = 0; }
      calm(); A.soundTaken(T::Away); const bool l1 = A.hushed(); A.soundTaken(T::Gone); check(!l1 && !A.hushed(), "a word that comes after it was given back changes nothing"); A.audition(0); check(top(run(0.4)) > 0.005f, "a ring tried out while stopped is heard");
      // the sound that doesn't start again after a call; another rate in the middle of it
      A.play(); run(0.5); A.soundTaken(T::Away); run(0.5); A.soundTaken(T::Back); { const auto t0 = Time::getMillisecondCounter(); while (Time::getMillisecondCounter() - t0 < 1900){ A.timerTick(); Thread::sleep(20); } } check(!A.playing(), "Android leaves the sound standing after a call: it stops, instead of playing nothing");
      calm(); A.play(); run(3); {
        A.audioDeviceAboutToStart(&d44); const bool s = !A.playing(); A.timerTick(); A.play(); run(0.1); const float again = top(run(1.5)); check(s && again > 0.01f, "another sample rate while it plays: stopped cleanly, and PLAY sounds at once (" + String(again, 2) + ")"); A.stop(); A.audioDeviceAboutToStart(&d48); A.audioDeviceStopped(); A.timerTick(); }
      }
      calm(); log = {}; A.edit([](Engine& E, Sound&){ E.keepSeed = -1; }, false);
    }
    if (part.isEmpty() || part == "song"){   // parts, and the song made of them, through the app: what plays, what's undone, saved, exported
      while (A.canUndo()) A.undo(); if (A.playing()) A.toggle(); A.setSong({}); A.loadPreset("Start"); pump(0.1);
      auto k0 = [&]{ return ring(0).k; }; auto setK = [&](int k){ A.edit([k](Engine& E, Sound&){ E.rings[0].k = k; E.ringChanged(0); }); pump(0.02); };
      auto hush = [&](int i, bool m){ A.quiet([i, m](std::vector<euclid::Ring>& r){ r[(size_t)i].mute = m; }); pump(0.02); };
      auto mutes = [&]{ String o; for (auto& t : A.view.rings) o << (t.mute ? "m" : "-"); return o; };
      auto rows = [&]{ String o; for (auto& w : A.piece().rows) o << String::charToString((juce_wchar)('A' + w.p)) << w.b << (w.m >= 0 ? "/" + String(w.m) : String()) << (w.f ? "f" : "") << " "; return o.trim(); };
      auto untilBar = [&](std::function<bool()> f, double most){ double t = 0; while (!f() && t < most){ pump(0.02); t += 0.02; } return t; };
      const int kA = k0(); check(A.view.parts == 1 && A.view.part == 0 && !A.hasPiece(), "a pattern is one part, and no song yet");
      setK(3); A.newPart(); setK(7); check(A.view.parts == 2 && A.view.part == 1 && rows() == "A8 B8", "+: part B, and the song has it"); hush(1, true); A.goPart(0); pump(0.02); check(k0() == 3 && mutes() == "----", "A as it was, its mutes too"); A.goPart(1); pump(0.02); check(k0() == 7 && mutes() == "-m--", "B with its own");
      A.goPart(0); pump(0.02); A.undo(); pump(0.02); check(A.view.part == 1 && k0() == 3 && A.view.parts == 2, "Undo after going to another part: it goes back there, and undoes it"); A.undo(); pump(0.02); check(A.view.parts == 1 && k0() == 3 && rows() == "A8", "and the + itself"); A.undo(); pump(0.02); check(k0() == kA, "and what came before it");
      // while it plays
      setK(3); A.newPart(); setK(7); A.edit([](Engine& E, Sound&){ E.bpm = 180; }, false); A.toggle(); pump(0.2); A.goPart(0); pump(0.05); const bool waits = A.view.pendingPart == 0 && A.view.part == 1; const double t = untilBar([&]{ return A.view.part == 0; }, 3); check(waits && k0() == 3 && t < 1.6, "playing, a part waits for the bar (" + String(t, 1) + " s)");
      A.newPart(); pump(0.05); check(A.playing() && A.view.parts == 3 && A.view.part == 2 && A.view.playedBars >= 1, "+ while it plays: it goes on"); A.undo(); pump(0.05); check(A.playing() && A.view.parts == 2 && A.view.part == 0, "... and undone, it goes on"); A.toggle(); pump(0.05);
      // the song: silent rings, the end, the mutes afterwards, what's saved meanwhile
      { auto w = A.piece().rows; while (w.size() > 1){ A.deleteSection(1); w.pop_back(); } A.setSection(0, { 0, 1, 0, 0b0110, 0 }); A.addSection(1, { 1, 1, 0, -1, 4 }); A.setPieceLoop(false); } pump(0.02); const String saved = A.currentJson(); check(A.hasPiece() && rows() == "A1/6 B1f", "two sections: " + rows());
      A.playPiece(true); A.toggle(); pump(0.4); const bool first = A.view.pieceRow == 0 && mutes() == "-mm-"; const auto meanwhile = JSON::parse(A.currentJson()); const bool clean = !(bool)meanwhile["tracks"][1]["mute"]; untilBar([&]{ return A.view.pieceRow == 1; }, 3); const bool second = A.view.part == 1 && k0() == 7 && mutes() == "----"; const double e = untilBar([&]{ return !A.playing(); }, 4);
      check(first && clean && second, "the song leads: its silent rings, then part B; and a file saved meanwhile has the parts' own mutes"); check(!A.playing() && e < 3.2 && mutes() == "----" && A.view.pieceOn, "once through, and it stops by itself"); A.playPiece(false); pump(0.02);
      A.playPiece(true); A.toggle(); pump(0.3); A.edit([](Engine& E, Sound&){ E.rings[3].k = 2; E.ringChanged(3); }); untilBar([&]{ return A.view.pieceRow == 1; }, 3); A.undo(); pump(0.05); const bool goes = A.view.pieceRow == 1 && A.view.part == 1 && A.playing(); A.stop(); pump(0.05); A.goPart(0); pump(0.02); check(goes && ring(3).k != 2, "a change made in A, undone when the song is in B: B goes on, and A has it undone");
      // what you played
      A.playPiece(false); A.goPart(0); A.toggle(); pump(0.3); hush(2, true); untilBar([&]{ return A.view.playedBars >= 1; }, 3); A.goPart(1); untilBar([&]{ return A.view.playedBars >= 2; }, 3); pump(0.2); const bool kept = A.keepPlayed(); A.stop(); pump(0.05); const auto P = A.piece().rows; check(kept && P.size() == 2 && P[0].p == 0 && P[1].p == 1 && !A.view.pieceOn, "Keep what I just played: " + rows()); A.undo(); pump(0.02); check(rows() == "A1/6 B1f", "and Undo has the one from before");
      // slots, files, a pattern opened over it
      A.saveSlot(7, "Whole song"); const String all = A.currentJson(); A.loadPreset("Drone"); pump(0.05); check(A.view.parts == 1 && !A.hasPiece(), "another pattern: one part"); A.toggle(); pump(0.2); A.queueSlot(7); untilBar([&]{ return A.curSlot == 7; }, 4); pump(0.05); const bool landed = A.view.parts == 2 && rows() == "A1/6 B1f"; A.stop(); pump(0.05); check(landed, "a slot with a song in it lands on the bar, all of it"); A.loadSlot(7); pump(0.05); check(A.currentJson() == all, "saved and opened the same"); A.undo(); pump(0.05); A.loadSlot(7); pump(0.05);
      { const String link = A.shareLink(); A.openLink(link); pump(0.05); check(A.view.parts == 1 && link.length() < 6000, "a link has the part that plays (" + String(link.length()) + " characters)"); A.loadSlot(7); pump(0.05); }
      { A.playPiece(false); A.goPart(0); pump(0.02); const int a0 = ring(0).k; const bool m2 = ring(3).mute; A.launch(0, 1); A.launch(3, Engine::SILENCE); pump(0.05); const int b0 = k0(); const String mix = A.currentJson(), link = A.shareLink(); const bool on = A.view.mixed; A.loadPreset("Drone"); pump(0.03); A.openLink(link); pump(0.05); const bool has = A.view.parts == 1 && k0() == b0 && a0 != b0 && ring(3).mute && !A.view.mixed; A.loadPattern(mix, "x"); pump(0.05); const bool back = A.currentJson() == mix && A.view.mixed && A.view.on[0] == 1 && ring(3).mute; A.goPart(0); pump(0.05); const bool h1 = !A.view.mixed, h2 = k0() == a0, h3 = ring(3).mute == m2 && !m2, home = h1 && h2 && h3; A.loadSlot(7); pump(0.05); check(on && has && back && home, "a mix: a link has what plays now, a file all of it; and a tap on the lit letter brings every ring home (" + String((int)on) + String((int)has) + String((int)back) + String((int)h1) + String((int)h2) + String((int)h3) + (m2 ? ", silent before" : "") + ")"); }
      // exported
      { const File to = File::getSpecialLocation(File::tempDirectory).getChildFile("euclid-song-" + String(Random::getSystemRandom().nextInt(1 << 30))); ExportSpec sp; sp.song = true; sp.rings = true; sp.loop = false; const auto plan = A.exportPlan(sp); auto* x = A.startExport(sp, to); while (!x->done) Thread::sleep(4);
        check(x->error.isEmpty() && plan.bars == 2 && std::abs(x->seconds - plan.seconds) < 0.02 && (int)x->files.size() <= plan.files && x->files.size() > 4, "exported: the whole song, " + String(x->seconds, 1) + " s, " + String(x->files.size()) + " files" + (x->error.isEmpty() ? String() : ", " + x->error)); A.exporter.reset(); to.deleteRecursively(); }
      { // a song that goes its own way: one take, the same for all its files, and again the same
        const auto was = A.piece().rows; const File to = File::getSpecialLocation(File::tempDirectory).getChildFile("euclid-way-" + String(Random::getSystemRandom().nextInt(1 << 30))); int k = 0; String no; std::set<int> lengths; using Sec = euclid::Section;
        auto song = [&](std::vector<Sec> v){ while (A.piece().rows.size() > 1) A.deleteSection(1); A.setSection(0, v[0]); for (size_t i = 1; i < v.size(); i++) A.addSection((int)i, v[i]); for (size_t i = 0; i < v.size(); i++) A.setSection((int)i, v[i]); pump(0.02); };   // (twice: a road to a section that isn't there yet is none)
        auto sec = [](int p, int then, int to2, int chance, int times = 1){ Sec w; w.p = p; w.b = 1; w.then = then; w.to = to2; w.chance = chance; w.times = times; return w; };
        auto make = [&](bool rings){ ExportSpec sp; sp.song = true; sp.rings = rings; sp.loop = false; auto* x = A.startExport(sp, to.getChildFile(String(k++))); while (!x->done) Thread::sleep(4); if (x->error.isNotEmpty()) no << " " << x->error; return std::make_tuple(x->bars, x->seconds, x->files); };
        song({ sec(0, Sec::GO_TO, 2, 50), sec(1, Sec::NEXT, 0, 100, 2), sec(0, Sec::END, 0, 100) }); const String said = A.songsWay(A.exportPlan([]{ ExportSpec s; s.song = true; return s; }()).bars, false);
        int takes = 0, shorts = 0; for (int run = 0; run < 10 || (lengths.size() < 2 && run < 40); run++){ A.playPiece(true); A.toggle(); pump(0.1); A.stop(); pump(0.02); const auto a = make(false), b = make(false); lengths.insert(std::get<0>(a)); takes++; shorts += std::get<0>(a) == 2;   // (up to the dice: ten alike come once in 500 times)
          const double one = 240 / A.view.bpm; if (std::get<0>(a) != std::get<0>(b) || !std::get<2>(a)[0].hasIdenticalContentTo(std::get<2>(b)[0]) || !std::get<2>(a)[1].hasIdenticalContentTo(std::get<2>(b)[1]) || std::abs(std::get<1>(a) - one * std::get<0>(a)) > 0.02 || (std::get<0>(a) != 2 && std::get<0>(a) != 4)) no << " run " << run << ": " << std::get<0>(a) << "/" << std::get<0>(b); }
        const auto all = make(true); juce::int64 size = 0; int wavs = 0; for (auto& f : std::get<2>(all)) if (f.hasFileExtension("wav")){ wavs++; if (size == 0) size = f.getSize(); else if (f.getSize() != size) no << " " << f.getFileName() << " is of another length"; }
        song({ sec(0, Sec::NEXT, 0, 100), sec(1, Sec::GO_TO, 0, 100) }); const String round = A.songsWay(2, false); const auto r = make(false); song({ sec(0, Sec::NEXT, 0, 100), sec(1, Sec::NEXT, 0, 100, 3) }); const auto s = make(false); const String straight = A.songsWay(4, false);
        A.exporter.reset(); to.deleteRecursively(); song(was); A.playPiece(false); A.loadSlot(7); pump(0.05);
        check(no.isEmpty() && wavs > 3 && lengths.size() == 2 && said == "This song goes its own way each time. This is one take, up to 4 bars." && round == "This song goes round without an end. This is 2 bars of it." && std::get<0>(r) == 2 && std::get<0>(s) == 4 && straight.isEmpty(), "a song that goes its own way: one take, all its files the same one, and the same one again (" + String((int)lengths.size()) + " lengths, " + String(shorts) + " short of " + String(takes) + ", the last " + String(std::get<0>(all)) + " bars; round: " + String(std::get<0>(r)) + ", straight: " + String(std::get<0>(s)) + ") " + said + " " + round + no); }
      A.clearSlot(7); A.playPiece(false); A.loadPreset("Start"); while (A.canUndo()) A.undo(); pump(0.05);
    }
    if (part.isEmpty() || part == "motion"){   // AUTOMATION: a hand's moves, written in the block, seen and drawn
      if (A.playing()) A.toggle(); A.setSong({}); while (A.canUndo()) A.undo(); A.loadPreset("Heavy dub"); A.recMoves = false; A.moveBars = 4; v.setSize(411, 891); v.resized(); pump(0.1);
      const int syn = [&]{ for (int i = 0; i < (int)A.view.rings.size(); i++) if (A.view.rings[(size_t)i].syn) return i; return 0; }();
      auto shut = [&]{ for (int k = 0; k < 9 && (R.zoom() != 0 || sc.page || sc.lineOn()); k++){ if (R.zoom() == 1 && !R.rowOpen() && !sc.page && !sc.lineOn()) tap(sc.top.zRings, { 10, 10 }); else sc.back(); pump(0.1); R.settle(); } };
      auto toRing = [&](int i){ shut(); tap(R, R.stepCentre(i, 1)); pump(0.2); R.settle(); if (sc.shown != 2) tap(sc.faceS, { 10, 10 }); pump(0.1); };
      auto fd = [&](const String& n) -> ValueBar* { for (auto* c : sc.panel.getChildren()) if (auto* f = dynamic_cast<ValueBar*>(c)) if (c->isVisible() && c->getName() == n) return f; return nullptr; };
      auto at = [&](ValueBar& f, float u){ const auto t = f.track(); return Point<float>(t.getX() + t.getWidth() * u, t.getCentreY()); };
      auto knob = [&](const String&){ double x = 0; A.read([&](const Engine&, const Sound& S){ x = S.rings[(size_t)syn].syn.ti; }); return x; };
      struct L { bool any = false; int bars = 0; double top = 0, low = 0; }; auto line = [&](int r, int l){ L o; A.read([&](const Engine& E, const Sound&){ if (const auto* m = E.motionOf(r, l)){ o.any = true; o.bars = m->bars; for (auto& q : m->p){ o.top = jmax(o.top, q.v / 1000.0); o.low = jmin(o.low, q.v / 1000.0); } } }); return o; };
      auto move = [&](ValueBar& f, std::vector<float> us, double each){ const auto a = at(f, us[0]); f.mouseDown(ev(f, a, a)); for (float u : us){ const auto was = at(f, u); f.mouseDrag(ev(f, was, a)); pump(each); } f.mouseUp(ev(f, at(f, us.back()), a)); pump(0.05); };
      toRing(syn); const String before = A.currentJson(); check(!before.contains("\"mo0\"") && !JSON::parse(before)["tracks"][syn].hasProperty("mo") && !JSON::parse(before)["harm"].hasProperty("mo"), "nothing of it in a pattern without any");
      auto* f = fd("Tone"); String has; for (auto* c : sc.panel.getChildren()) if (c->isVisible()) has << " " << c->getName(); check(f != nullptr, "a synth ring's SOUND keys, with TONE (ring " + String(syn) + ", zoom " + String(R.zoom()) + ", " + String(sc.shown) + ":" + has + ")"); if (f){
      check(sc.movesKey.isVisible() && !sc.movesKey.getBounds().reduced(6).intersects(sc.quietM.getBounds()) && sc.rings.getBounds().contains(sc.movesKey.getBounds().reduced(6)), "AUTOMATE's lamp is on the glass, clear of the ring's M");
      { const int u = A.undoDepth(); tap(sc.movesKey, { 20, 20 }); pump(0.05); check(A.recMoves && sc.top.play.armed && A.undoDepth() == u, "lit with a tap, PLAY says so too, and it isn't a step for Undo"); }
      { const double k = knob("Tone"); move(*f, { 0.5f, 0.6f, 0.7f }, 0.05); check(knob("Tone") > k + 0.05 && !line(syn, 0).any && !f->moved.line(), "stopped, a slider is a slider"); A.undo(); pump(0.05); check(A.currentJson() == before, "one Undo"); }
      A.toggle(); pump(0.3); f = fd("Tone"); const double stood = knob("Tone"); const int u0 = A.undoDepth();
      { const auto a = at(*f, 0.4f); f->mouseDown(ev(*f, a, a)); double shown = 0; bool lamp = false; for (int k = 0; k <= 20; k++){ f->mouseDrag(ev(*f, at(*f, 0.4f + 0.015f * (float)k), a)); pump(0.1); lamp = lamp || A.heard.rings[syn].moRec; shown = f->writes.at(); }
        const bool on = f->writes.on(); f->mouseUp(ev(*f, at(*f, 0.7f), a)); pump(0.1); const auto l = line(syn, 0);
        check(on && lamp && std::abs(knob("Tone") - stood) < 1e-9, "playing: a finger on TONE writes, and the knob stays where it stood"); check(l.any && l.bars == 4 && std::abs(l.top - (shown - stood)) < 0.03 && l.low > -0.02, "a line of four bars, as high as the finger went (" + String(l.top, 2) + " for " + String(shown - stood, 2) + ")"); check(A.undoDepth() == u0 + 1, "one step for Undo"); }
      { A.edit([&](Engine& E, Sound&){ euclid::MotionLine q = *E.motionOf(syn, 0); q.bars = 1; E.setMotion(syn, 0, q); E.bpm = 240; }, false); double lo = 9, hi = -9; for (int k = 0; k < 75; k++){ pump(0.02); Thread::sleep(20); lo = jmin(lo, f->moved.mark()); hi = jmax(hi, f->moved.mark()); } check(f->moved.any() && f->moved.name() == "AUTOMATION" && f->moved.line() && hi - lo > 0.08, "its name says AUTOMATION, with the line beside it, and the mark goes by itself (" + String(lo, 2) + " to " + String(hi, 2) + ")"); A.edit([&](Engine& E, Sound&){ euclid::MotionLine q = *E.motionOf(syn, 0); q.bars = 4; E.setMotion(syn, 0, q); }, false); }
      { bool other = false; A.newPart(); pump(0.1); other = line(syn, 0).any; A.edit([&](Engine& E, Sound&){ E.clearMotion(syn); }); pump(0.05); const bool none = !line(syn, 0).any && !(fd("Tone") && fd("Tone")->moved.any()); A.goPart(0); pump(2.5); check(other && none && line(syn, 0).any, "a new part is a copy, moves and all; cleared there, A keeps its own, and the slider in B says nothing of it"); }
      { blocks::Kept ka, kb; bool a1 = false, b1 = true; A.read([&](const Engine& E, const Sound&){ a1 = blocks::of(E, 0, ka)[(size_t)syn].moves; b1 = blocks::of(E, 1, kb)[(size_t)syn].moves; }); check(a1 && !b1, "SONG and LIVE draw it in A's block, not in B's"); }
      // large
      f = fd("Tone"); f->mouseDown(ev(*f, { 20, f->getHeight() * 0.75f }, { 20, f->getHeight() * 0.75f })); f->mouseUp(ev(*f, { 20, f->getHeight() * 0.75f }, { 20, f->getHeight() * 0.75f })); pump(0.05);
      check(sc.lineOn() && sc.line->isVisible() && !R.isVisible() && !sc.quietM.isVisible() && !sc.movesKey.isVisible(), "a tap on the word AUTOMATION: the line, large, on the glass"); auto& W = *sc.line;
      check(sc.notBack().contains(W.localAreaToGlobal(W.area().toNearestInt())) && sc.notBack().getX() == sc.getScreenX(), "a stroke that begins by the edge is the line's, not Back's (" + sc.notBack().toString() + ")");
      { const auto a = sc.getLocalArea(&W, W.area().toNearestInt()); check(sc.getComponentAt(2, a.getCentreY()) == &W && sc.getComponentAt(sc.getWidth() - 3, a.getCentreY()) == &W && sc.getComponentAt(sc.getWidth() / 2, W.getBottom() + 12) != &W && a.getX() > 24 && a.getRight() < sc.getWidth() - 24, "and a finger may come down out to the very edge (" + a.toString() + ")"); }
      { const auto a = W.area(); const int u = A.undoDepth(); const Point<float> p(a.getX() + a.getWidth() * 0.5f, a.getBottom() - 2), q(a.getX() + a.getWidth() * 0.75f, a.getBottom() - 2); W.mouseDown(ev(W, p, p)); W.mouseDrag(ev(W, q, p)); W.mouseUp(ev(W, q, p)); pump(0.05); double m = 0; A.read([&](const Engine& E, const Sound&){ if (auto* x = E.motionOf(syn, 0)) m = x->at(0.62); });
        check(std::abs(m + stood) < 0.02 && A.undoDepth() == u + 1, "a finger draws it: down to nothing where it went (" + String(m, 2) + "), one Undo"); }
      { const int u = A.undoDepth(); W.less.onClick(); pump(0.02); const int b2 = line(syn, 0).bars; W.less.onClick(); W.less.onClick(); pump(0.02); const int b1 = line(syn, 0).bars; check(b2 == 2 && b1 == 1 && A.undoDepth() == u + 2 && W.bars() == 1, "shorter: 4, 2, 1 bars, and no shorter"); W.more.onClick(); pump(0.02); }
      { W.weaker.onClick(); W.weaker.onClick(); pump(0.02); double am = 0; A.read([&](const Engine& E, const Sound&){ for (auto& r : E.rings[(size_t)syn].mod.routes) if (r.s == "mo0") am = r.a; }); check(std::abs(am - 0.8) < 1e-9, "weaker: 80%"); }
      { const bool on = A.playing(); if (on) A.toggle(); pump(0.05);   // (stopped: a Turing ring changes itself as it plays)
        const String s = A.currentJson(); A.saveSlot(6, "Moves"); A.loadPreset("Start"); pump(0.1); const bool shutBy = !sc.lineOn(); A.loadSlot(6); pump(0.1); const bool any = line(syn, 0).any, same = JSON::toString(JSON::parse(A.currentJson())["tracks"]) == JSON::toString(JSON::parse(s)["tracks"]); check(shutBy && any && same, "another pattern shuts it; saved and opened, it's all there" + (shutBy && any && same ? String() : " (shut " + String((int)shutBy) + ", a line " + String((int)any) + ", the same " + String((int)same) + ")")); if (on) A.toggle(); pump(0.05); }
      toRing(syn); f = fd("Tone"); pump(0.1); f->mouseDown(ev(*f, { 20, f->getHeight() * 0.75f }, { 20, f->getHeight() * 0.75f })); f->mouseUp(ev(*f, { 20, f->getHeight() * 0.75f }, { 20, f->getHeight() * 0.75f })); pump(0.05);
      if (sc.lineOn()){ W.clear.onClick(); pump(0.05); const bool gone = !line(syn, 0).any; A.undo(); pump(0.05); const bool back = line(syn, 0).any; sc.back(); pump(0.05); check(gone && back && !sc.lineOn() && R.isVisible(), "CLEAR, undone, and Back shuts it"); } else check(false, "it opens again"); }
      // a macro's
      shut(); A.loadPreset("Heavy dub"); if (!A.playing()) A.toggle(); A.recMoves = true; pump(0.2); tap(sc.bank->key(1), { 5, 5 }); pump(0.05); { auto& m = sc.bank->fader(1); move(m, { 0.1f, 0.3f, 0.5f, 0.7f, 0.9f }, 0.3); double hand = -1; A.read([&](const Engine& E, const Sound&){ auto it = E.globals.find("m1"); hand = it == E.globals.end() ? 0 : it->second; }); const auto l = line(-1, 0);
        check(l.any && l.top > 0.4 && hand == 0, "M1's fader writes too, in the part, and stays where it stood (" + String(l.top, 2) + ")"); pump(0.1); check(sc.bank->key(1).moved && !sc.bank->key(2).moved, "its key has a small line"); tap(sc.bank->key(1), { 5, 5 }); pump(0.05); check(sc.lineOn() && sc.line->ring() < 0 && !sc.line->weaker.isVisible(), "the lit key again: its line, large"); sc.back(); pump(0.05); check(!sc.lineOn(), "and gone"); }
      // a song goes on to its next section under the finger, and under the line, large
      { shut(); if (A.playing()) A.toggle(); A.loadPreset("Heavy dub"); A.newPart(); A.edit([&](Engine& E, Sound&){ E.bpm = 240; E.piece.rows = { euclid::Section{ 0, 1 }, euclid::Section{ 1, 1 } }; E.piece.loop = true; }); A.playPiece(true, 0); toRing(syn); if (!A.playing()) A.toggle(); pump(0.2); f = fd("Tone"); const double k0 = knob("Tone"); bool on = true; int first = -1; String when; std::set<int> been;
        if (f){ const auto a = at(*f, 0.3f); f->mouseDown(ev(*f, a, a)); for (int k = 5; k < 55; k++){ f->mouseDrag(ev(*f, at(*f, 0.3f + 0.006f * (float)k), a)); pump(0.05); if (fd("Tone") != f){ on = false; f = nullptr; break; } if (first < 0 && f->writes.on()) first = k; if (first >= 0 && !f->writes.on()){ on = false; when << " " << k; } A.read([&](const Engine& E, const Sound&){ been.insert(E.part()); }); } if (f) f->mouseUp(ev(*f, at(*f, 0.6f), a)); pump(0.05); }
        bool held = false, la = false, lb = false; A.read([&](const Engine& E, const Sound&){ held = E.motionHeld(syn, 0); la = Engine::motionOf(E.partRing(0, syn).mo, 0) != nullptr; lb = Engine::motionOf(E.partRing(1, syn).mo, 0) != nullptr; });
        check(f && on && first >= 0 && first < 10 && been.size() == 2 && !held && std::abs(knob("Tone") - k0) < 1e-9 && la && lb, "a song goes on to its next section under a finger: the slider stays there and writes on, in both, and lets go (from " + String(first) + ", not at" + when + "; held " + String((int)held) + ", knob " + String(knob("Tone") - k0, 2) + ", lines " + String((int)la) + String((int)lb) + ")");
        f = fd("Tone"); if (f) sc.openLine(f->p, syn); int open = 0, looks = 0; for (int k = 0; k < 60; k++){ pump(0.05); looks++; open += sc.lineOn(); } check(open == looks, "and its line, large, stays there with the block that plays (" + String(open) + " of " + String(looks) + " looks)"); sc.back(); A.playPiece(false); }
      // the ninth slider of a ring only turns, and says why
      { A.loadPreset("Heavy dub"); A.recMoves = true; if (!A.playing()) A.toggle(); toRing(syn); A.edit([&](Engine& E, Sound&){ static const char* D[] = { "q.ch", "q.vl", "q.nt", "q.oc", "q.rp", "q.gl", "a.lv", "a.pan" }; for (auto* d : D) E.motionLane(syn, d, true); }); pump(0.1); f = fd("Tone"); const double k0 = knob("Tone"); if (f) move(*f, { 0.3f, 0.5f, 0.7f }, 0.05);
        check(f && std::abs(knob("Tone") - k0) > 0.05 && sc.hint.isVisible() && sc.hint.text == "Eight sliders a ring is the most" && sc.getLocalBounds().contains(sc.hint.getBounds()) && !sc.hint.getBounds().intersects(sc.getLocalArea(f, f->getLocalBounds())), "a ninth slider only turns its knob, and says why, clear of the finger (" + sc.hint.text + ", " + sc.hint.getBounds().toString() + ")"); }
      // everywhere there's room for it
      { String bad; for (auto [w, h] : std::vector<std::pair<int, int>>{ { 411, 891 }, { 360, 740 }, { 360, 616 }, { 320, 711 }, { 891, 411 }, { 740, 360 }, { 834, 1194 }, { 1194, 834 } }){ v.setSize(w, h); v.resized(); shut(); pump(0.05); const auto k = sc.movesKey.getBounds(); if (!sc.movesKey.isVisible() || !sc.getLocalBounds().contains(k)) bad << " " << w << "x" << h << ": no key"; else if (sc.count.isVisible() && sc.count.getBounds().reduced(6).intersects(k.reduced(6))) bad << " " << w << "x" << h << ": over the count";
          if (w < 1000 && h < 1000){ toRing(syn); pump(0.05); if (sc.movesKey.isVisible() && (sc.movesKey.getBounds().reduced(6).intersects(sc.quietM.getBounds().reduced(3)) || sc.movesKey.getBounds().reduced(6).intersects(sc.quietS.getBounds().reduced(3)))) bad << " " << w << "x" << h << ": over M or S"; if (!sc.movesKey.isVisible()) bad << " " << w << "x" << h << ": no key in a ring"; } }
        check(bad.isEmpty(), "on every size: on the glass, over nothing" + bad); v.setSize(411, 891); v.resized(); }
      // a quiet ring's piano roll says why it's quiet beside the lamp, never under it (at 320 there's no room for the word, lamp or not)
      { String bad; int word = 0, lamp = 0, looks = 0; A.loadPreset("Heavy dub"); shut(); for (auto [w, h] : std::vector<std::pair<int, int>>{ { 411, 891 }, { 360, 740 }, { 320, 711 }, { 891, 411 }, { 740, 360 } }) for (int why = 0; why < 3; why++){
          v.setSize(w, h); v.resized(); A.quiet([&](std::vector<euclid::Ring>& r){ for (auto& t : r) t.mute = t.solo = false; if (why == 1) r[(size_t)syn].mute = true; if (why == 2) r[0].solo = true; }); A.select(syn); R.setZoom(2); sc.resized(); pump(0.1); R.settle(); pump(0.1); looks++;
          const bool says = sc.quietWhy.isVisible() && sc.quietWhy.lines().size() > 0, on = sc.movesKey.isVisible(); word += says; lamp += on; const bool fits = why > 0 && R.quietWhy(false).getWidth() - 3 >= GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), why == 1 ? "MUTED" : "SOLO"); if (says != fits) bad << " " << w << "x" << h << (says ? ": says" : ": doesn't say") << " why" << why; if (says && on && sc.quietWhy.getBounds().intersects(sc.movesKey.getBounds().reduced(6))) bad << " " << w << "x" << h << ": over the lamp" << why; if (!on && !fits) bad << " " << w << "x" << h << ": no lamp"; }
        check(bad.isEmpty(), "a quiet ring's piano roll says why beside the lamp, never under it (" + String(word) + " words, " + String(lamp) + " lamps in " + String(looks) + ")" + bad); A.quiet([](std::vector<euclid::Ring>& r){ for (auto& t : r) t.mute = t.solo = false; }); v.setSize(411, 891); v.resized(); shut(); }
      // the long words stand whole, as wide as their font makes them: AUTOMATE, AUTOMATION under a slider's name, a page's keys; and what CAPTURE says as it flashes is under the keys in the corners
      { String bad; int keys = 0; bool locked = false; const Font f12 = eui::theme().mono(12, 600); auto wide = [](const Font& f, const String& s){ float w = 0; for (auto& l : StringArray::fromLines(s)) w = jmax(w, GlyphArrangement::getStringWidth(f, l)); return w; };
        if (wide(f12, "AUTOMATE") > MovesKey::W - 28 - 6) bad << " AUTOMATE"; if (wide(f12, "AUTOMATION+1") > rows::LABEL - 4) bad << " AUTOMATION+1"; for (auto* s : { "SIDECHAIN", "ACCUMULATE", "RELEASE", "SOURCE" }) if (wide(f12, s) > rows::LABEL - 4) bad << " " << s;
        for (auto [w, h] : std::vector<std::pair<int, int>>{ { 411, 891 }, { 360, 740 }, { 320, 711 }, { 891, 411 }, { 834, 1194 }, { 1194, 834 } }){ v.setSize(w, h); v.resized(); shut(); pump(0.05); if (sc.count.isVisible() && R.keptY - 14 < (float)(sc.count.getBottom() - 6 - R.getY())) bad << " " << w << "x" << h << ": the flash over a key";
          A.edit([](Engine& E, Sound&){ E.keepSeed = 7; }, false); sc.openPage(2); sc.ctx.setTab(3); pump(0.1); auto& P = sc.ctx.perform(); for (auto* c : P.getChildren()) if (auto* b = dynamic_cast<Btn*>(c)) locked = locked || b->text == "RUN LOCKED"; for (auto* c : P.getChildren()) if (auto* b = dynamic_cast<Btn*>(c)) if (b->isVisible() && b->text.isNotEmpty() && b->text.length() > 1 && !b->text.startsWith("ROLL")){ keys++; const float need = wide(look::mono(b->fontSize * 0.95f, true), b->text), room = (float)b->getWidth() - 10; if (need * (w < 360 ? HwKey::TIGHT : 1.f) > room + 0.5f) bad << " " << w << "x" << h << " " << b->text.replace("\n", " ") << " " << String(need, 0) << "/" << String(room, 0); }
          sc.back(); }
        A.edit([](Engine& E, Sound&){ E.keepSeed = -1; }, false); check(bad.isEmpty() && keys > 40 && locked, "the long words are whole, in the size they're meant to be (" + String(keys) + " keys on six sizes, RUN LOCKED one of them)" + bad); v.setSize(411, 891); v.resized(); shut(); }
      A.recMoves = false; if (A.playing()) A.toggle(); shut(); pump(0.05);
    }
    if (part.isEmpty() || part == "lists"){   // every list that opens: its lines as high as a key, all of it to be seen, or sliding under a finger
      if (A.playing()) A.toggle(); A.setSong({}); while (A.canUndo()) A.undo(); A.loadPreset("Heavy dub"); pump(0.1);
      const std::vector<std::pair<int, int>> SIZES{ { 411, 891 }, { 412, 915 }, { 360, 740 }, { 360, 616 }, { 320, 711 }, { 891, 411 }, { 740, 360 }, { 740, 312 }, { 834, 1194 }, { 1194, 834 }, { 600, 960 } }; int seen = 0, low = 1000, most = 0; String bad, slid; StringArray which;
      auto look = [&](const String& name, Component& on, bool sight = true){   // the one that's open: right on this size; then gone
        auto* l = List::top(); if (!l){ bad << " " << name << ": no list"; return; } const String f = listFault(*l, on); if (f.isNotEmpty()) bad << " " << name << " " << on.getWidth() << "x" << on.getHeight() << ":" << f; if (l->slides()){ slid << " " << name << " " << on.getWidth() << "x" << on.getHeight(); if (sight) bad << " " << name << " " << on.getWidth() << "x" << on.getHeight() << ": not all in sight"; }
        for (int k = 0; k < (int)l->lines().size(); k++) low = jmin(low, l->lineArea(k).getHeight()); most = jmax(most, (int)l->lines().size()); seen++; which.addIfNotAlreadyThere(name); };
      auto shutAll = [&]{ List::closeAll(); pump(0.02); };
      // MENU and what's in it, on every size
      String order; for (auto [w, h] : SIZES){ v.setSize(w, h); v.resized(); R.setZoom(0); sc.resized(); pump(0.05); auto& M = sc.top.menu; if (M.onClick) M.onClick(); look("MENU", v); auto* l = List::top(); if (!l) continue;
        if (l->columns() < 2 || !l->foot() || l->foot()->getY() < l->lineArea(0).getY()) bad << " MENU " << w << ": " << l->columns() << " columns"; if (w == 411 && h == 891) for (auto& n : l->lines()) order << n.text << ", ";
        const int x0 = l->getX(), y0 = l->getY(); for (int k = 0; k < (int)l->lines().size(); k++) if (l->lines()[(size_t)k].inside){ const String t = l->lines()[(size_t)k].text; l->pick(k); look("MENU, " + t, v); if (l->title() != t) bad << " " << t << " has no way back"; if (l->getX() != x0 || (l->getY() != y0 && l->getBottom() < v.getHeight() - List::EDGE)) bad << " " << t << " " << w << "x" << h << ": somewhere else than MENU"; tap(*l, l->titleArea().getCentre().toFloat()); if (List::top() != l || l->title().isNotEmpty()) bad << " " << t << ": its top doesn't go back"; }
        shutAll(); }
      check(bad.isEmpty() && seen >= 44 && low >= 44, "MENU, Demos, Evolving and Rhythms: every line 44 high, whole, and all in sight at once on " + String((int)SIZES.size()) + " sizes (" + String(seen) + " looked at)" + bad);
      check(order == "Patterns..., Demos, Evolving, Rhythms, Generative, Record, Export..., Show what moves, MIDI..., OSC out..., Audio settings..., Classic screen, How it works, About, Crash reports..., " , "MENU: what's played with first, then what's set, then what's read (" + order + ")"); bad = {};
      // a tap does what it says: a demo plays, the rhythm is on the rings, a tick turns
      { v.setSize(411, 891); v.resized(); sc.resized(); pump(0.05); auto at = [&](const String& t){ auto* l = List::top(); if (l) for (int k = 0; k < (int)l->lines().size(); k++) if (l->lines()[(size_t)k].text == t) return k; return -1; };
        auto touch = [&](const String& t){ auto* l = List::top(); const int k = at(t); if (!l || k < 0) return false; auto& body = *l->page().getViewedComponent(); tap(body, l->lines()[(size_t)k].r.getCentre().toFloat()); pump(0.05); turnLoop(30); return true; };
        sc.top.menu.onClick(); const bool d = touch("Demos") && List::top() && List::top()->title() == "Demos" && touch("Junglist drill"); check(d && !List::top() && A.view.pattern == "Junglist drill" && A.playing(), "MENU, Demos, Junglist drill: three taps, and it plays (" + A.view.pattern + ")");
        for (const char* n : { "Midnight dubbie full", "London culling full" }){ sc.top.menu.onClick(); const bool t = touch("Demos") && touch(n); pump(0.05); check(t && !List::top() && A.view.pattern == n && A.playing() && A.view.pieceOn && A.view.pieceRow == 0 && sc.songUp() && !sc.liveUp(), "MENU, Demos, " + String(n) + ": it plays from its first section, on SONG"); }
        sc.top.menu.onClick(); { const bool t = touch("Demos") && touch("Junglist drill"); pump(0.05); check(t && A.playing() && !A.view.pieceOn, "and Junglist drill after it is a pattern again, not a song"); } sc.openSong(false);
        A.toggle(); sc.top.menu.onClick(); const bool r = touch("Rhythms") && touch("Tresillo"); check(r && A.view.pattern == "Tresillo" && ring(0).n == 8 && ring(0).k == 3, "Rhythms, Tresillo: on the rings"); const bool m0 = A.showMoves; sc.top.menu.onClick(); touch("Show what moves"); const bool m1 = A.showMoves; sc.top.menu.onClick(); touch("Show what moves"); check(m1 != m0 && A.showMoves == m0, "Show what moves: a tap turns it, and back");
        sc.top.menu.onClick(); if (auto* l = List::top()){ tap(*l->page().getViewedComponent(), { 5, 5 }); } pump(0.02); turnLoop(50); if (auto* c = dynamic_cast<CallOutBox*>(ModalComponentManager::getInstance()->getModalComponent(0))) c->exitModalState(0); turnLoop(50);
        // a line pressed and left, or a touch the system takes: nothing
        const String was = A.view.pattern; sc.top.menu.onClick(); touch("Demos"); if (auto* l = List::top()){ auto& body = *l->page().getViewedComponent(); const auto p = l->lines()[2].r.getCentre().toFloat(); body.mouseDown(ev(body, p, p)); List::touchesLost(); body.mouseUp(ev(body, p, p)); pump(0.02); } check(List::top() && A.view.pattern == was, "a touch that Android takes back picks nothing"); shutAll();
        sc.top.menu.onClick(); v.setSize(891, 411); v.resized(); const bool gone = !List::top() && ModalComponentManager::getInstance()->getNumModalComponents() == 0; pump(0.05); check(gone, "the phone turned: the list goes, and nothing is left in the way"); }
      // all the other lists, wherever they are
      std::function<void(Component&, const std::function<void(Component&)>&)> walk = [&](Component& c, const std::function<void(Component&)>& f){ std::vector<Component::SafePointer<Component>> kids; for (auto* k : c.getChildren()) kids.push_back(k); f(c); for (auto& k : kids) if (k) walk(*k, f); };
      auto choices = [&](Component& page, Component& on, const String& name){ walk(page, [&](Component& c){ if (auto* q = dynamic_cast<Choice*>(&c); q && q->isVisible() && q->lists() && q->getWidth() > 0){ q->mouseUp(ev(*q, { q->getWidth() - 20.f, q->getHeight() / 2.f }, {})); look(name + q->label, on); shutAll(); } }); };
      seen = 0; which.clear(); everyMove(A); A.refresh(); pump(0.05); for (int k = 0; k < 8; k++) A.saveSlot(k, "Slot of mine " + String(k + 1)); { euclid::Song sg; sg.rows = { { 0, 8, 0 }, { 1, 16, 2 } }; A.setSong(sg); }
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 740, 360 }, { 1194, 834 } }){ v.setSize(w, h); v.resized(); R.setZoom(0); sc.resized(); pump(0.05);
        for (int i : { 0, 4, 5, 6, 7 }){ A.select(i); sc.openPage(1); for (int t = 0; t < 4; t++){ sc.ctx.setTab(t); pump(0.05); choices(sc.ctx, v, "ring " + String(i + 1) + ", "); walk(sc.ctx, [&](Component& c){ if (auto* l = dynamic_cast<RouteList*>(&c); l && l->isShowing() == v.isShowing() && l->getHeight() > 40){ const Point<float> p(40, l->getHeight() - 10.f); l->mouseDown(ev(*l, p, p)); l->mouseUp(ev(*l, p, p)); if (List::top()){ look("a route's source", v); auto* s = List::top(); for (int k = 0; k < (int)s->lines().size(); k++) if (s->lines()[(size_t)k].inside){ s->pick(k); look("a route's source, inside", v); s->back(); } s->pick(0); s->pick(0); pump(0.02); turnLoop(30); if (auto* d = List::top()){ look("where a route goes", v); for (int k = 0; k < (int)d->lines().size(); k++) if (d->lines()[(size_t)k].inside){ d->pick(k); look("where a route goes, inside", v); d->back(); } } shutAll(); } } }); } sc.openPage(0); }
        sc.deck.dejaLoop(); look("Deja vu's bars", v); shutAll();
        { SongPage sp; v.addAndMakeVisible(sp); sp.setBounds(12, 40, jmin(400, w - 24), jmin(640, h - 90)); sp.resized(); sp.tick(); int k = 0; walk(sp, [&](Component& c){ if (auto* b = dynamic_cast<Btn*>(&c)){ const bool row = b->text == "KEY" || b->text == "+2" || b->text.endsWith(" BARS") || b->text.startsWith("RHYTHMS") || b->text.endsWith("Slot of mine 1") || b->text.endsWith("Slot of mine 2"); if (row && b->onClick && !(b->onHold && b->text.length() < 16)){ b->onClick(); if (List::top()){ look("Patterns: " + b->text, v); shutAll(); k++; } } if (b->onHold){ b->onHold(); if (List::top()){ look("Patterns, held", v); shutAll(); k++; } } } }); if (k < 12) bad << " Patterns: only " << k << " lists"; List::say("All eight slots are used: hold one to save over it", &sp); look("a message", v); shutAll(); List::say(phone::blocked(true), &sp); look("a message", v); shutAll(); }
        { auto mp = makeMidi(); v.addAndMakeVisible(*mp); mp->setBounds(10, 40, w - 20, h - 60); walk(*mp, [&](Component& c){ if (auto* b = dynamic_cast<Btn*>(&c); b && b->text == "ANY CHANNEL" && b->onClick){ b->onClick(); look("MIDI's channels", v); shutAll(); } }); }
        nameRing(&sc.legend, 4); look("a ring's name", v); shutAll(); }
      check(bad.isEmpty() && low >= 44 && which.size() >= 20, "every other list, on five sizes: the same (" + String(seen) + " looked at: " + which.joinIntoString("; ") + ")" + bad); bad = {};
      // the classic screens
      { seen = 0; v.setNew(false); for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 834, 1194 }, { 1194, 834 } }){ v.performing = false; v.setSize(w, h); v.resized(); pump(0.05); Image img(Image::RGB, w, h, true); { Graphics g(img); v.paintEntireComponent(g, false); }
          v.header.mouseUp(ev(v.header, { 60, v.header.getHeight() / 2.f }, {})); if (List::top()){ look("classic, the pattern", v, false); shutAll(); } else bad << " no list of patterns"; if (v.header.settings.onClick){ v.header.settings.onClick(); look("classic, settings", v); shutAll(); }
          v.list.mouseDown(ev(v.list, { 20, 20 }, {})); v.performing = true; v.resized(); { Graphics g(img); v.paintEntireComponent(g, false); } walk(v.perform, [&](Component& c){ if (auto* x = dynamic_cast<XYPad*>(&c); x && x->isVisible() && !x->tag(true).isEmpty()) for (const auto& p : { x->tag(false), x->tag(true) }){ x->mouseDown(ev(*x, p.getCentre(), p.getCentre())); look("what X and Y move", v); if (auto* s = List::top()) for (int k = 0; k < (int)s->lines().size(); k++) if (s->lines()[(size_t)k].inside){ s->pick(k); look("what X and Y move, inside", v); s->back(); } shutAll(); } }); }
        v.performing = false; v.setNew(true); check(bad.isEmpty() && seen >= 20, "the classic screens' lists too (" + String(seen) + " looked at)" + bad); bad = {}; }
      // JUCE's own boxes to choose from
      { auto& L = LookAndFeel::getDefaultLookAndFeel(); ComboBox box; for (int k = 0; k < 30; k++) box.addItem(String(8000 + k * 100) + " Hz", k + 1); Label lab; const auto o = L.getOptionsForComboBoxPopupMenu(box, lab); look::setGraphite(false); const auto c = LookAndFeel::getDefaultLookAndFeel().getOptionsForComboBoxPopupMenu(box, lab); look::setGraphite(true); check(o.getStandardItemHeight() == 44 && o.getMinimumNumColumns() > 1 && c.getStandardItemHeight() == 44, "the audio settings' lists: 44, and enough columns for all of it, in both looks"); }
      // one that doesn't fit: under a finger, in a real window
      { v.setSize(360, 640); v.resized(); v.addToDesktop(0); v.setTopLeftPosition(0, 0); v.setVisible(true); pump(0.05); PopupMenu m; for (int k = 0; k < 60; k++) m.addItem(k + 1, "A line of some length " + String(k + 1), true, k == 45); int got = 0; List::show(m, &sc.top.menu, [&](int r){ got = r; }); auto* l = List::top(); const bool s0 = l && l->slides(); const auto t0 = l ? l->lineArea(45) : Rectangle<int>(); const bool sight = l && l->page().getBounds().contains(t0.getCentre()); if (l) l->page().setViewPosition(0, 0);
        auto* peer = v.getPeer(); auto finger = [&](Point<float> p, bool down){ List::fingerAt = [q = peer->localToGlobal(p)](const MouseInputSource&){ return q; }; peer->handleMouseEvent(MouseInputSource::InputSourceType::pen, p, down ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, Time::currentTimeMillis()); turnLoop(12); };
        const auto a = l ? l->getBounds().getCentre().toFloat() : Point<float>(); finger(a, false); finger(a, true); for (int k = 1; k <= 12; k++) finger(a.translated(0, -12.f * k), true); const int y1 = l ? l->page().getViewPositionY() : 0; finger(a.translated(0, -144.f), false); turnLoop(600); const bool still = List::top() == l && got == 0; const int y2 = l && still ? l->page().getViewPositionY() : -1;
        finger(a, false); finger(a, true); finger(a, false); turnLoop(100); check(s0 && sight && y1 > 100 && still && y2 >= y1 && got > 0 && !List::top(), "sixty lines: they slide with the finger (" + String(y1) + ", then " + String(y2) + "), it picks none; the one that's on was in sight; then a tap picks (" + String(got) + ")");
        // held open, and on to a line with the same finger
        got = 0; PopupMenu q; for (int k = 0; k < 5; k++) q.addItem(k + 1, "Line " + String(k + 1)); const auto from = v.getLocalArea(&sc.top.menu, sc.top.menu.getLocalBounds()).getCentre().toFloat(); { Component hold; v.addAndMakeVisible(hold); hold.setBounds(Rectangle<int>(40, 40).withCentre(from.toInt())); hold.setAlwaysOnTop(true); finger(from, false); finger(from, true); List::show(q, &hold, [&](int r){ got = r; }); auto* h = List::top(); const auto to = h ? h->getPosition().toFloat() + h->lineArea(2).getCentre().toFloat() : from; for (int k = 1; k <= 8; k++) finger(from + (to - from) * (k / 8.f), true); finger(to, false); turnLoop(120); } check(got == 3 && !List::top(), "held open and slid on to a line with the same finger: that one (" + String(got) + ")");
        got = 0; List::show(q, &sc.top.menu, [&](int r){ got = r; }); finger({ 20, 600 }, false); finger({ 20, 600 }, true); finger({ 20, 600 }, false); turnLoop(60); check(got == 0 && !List::top(), "a tap beside it closes it, and does nothing else"); v.removeFromDesktop(); }
      A.setSong({}); for (int k = 0; k < 8; k++) A.clearSlot(k); A.loadPreset("Live"); while (A.canUndo()) A.undo(); v.setSize(412, 915); v.resized(); pump(0.05);
    }
    if (part.isEmpty() || part == "audio"){   // MENU, Audio settings: where the sound goes, how much room it has, and the dropouts
      const String mine = phone::waysForTests(), nine = "11\t1\tPixel 9a\n12\t2\tPixel 9a\n13\t18\tPixel 9a\n14\t24\tPixel 9a\n", buds = "31\t7\tSmall Earbuds 12\n32\t8\tSmall Earbuds 12\n", all = nine + buds + "40\t4\tPixel 9a\n41\t22\tA USB box with a long name of its own\n42\t26\tSmall Earbuds 12\n43\t9\tHDMI\n44\t7\tA headset for calls\nnonsense\n\n";
      { String s; for (const auto& w : phone::waysFrom(all)) s << w.key << "=" << w.id << (w.quick ? " quick; " : "; ");
        check(s == "speaker=12 quick; bt:Small Earbuds 12=32; cable=40 quick; usb:A USB box with a long name of its own=41 quick; hdmi=43 quick; ", "the ways out: each once, by what it is, and none that's for phone calls (" + s + ")"); }
      phone::waysForTests() = all; A.setWayOut({}); A.setRoom(Room::Auto);
      { String bad; for (auto [w, h] : { std::pair<int, int>{ 391, 560 }, { 400, 560 }, { 340, 560 }, { 300, 560 }, { 720, 371 }, { 720, 320 } }){ AudioPage p; p.fit(w, h); std::vector<Rectangle<int>> seen; int foot = 0;
          for (auto* c : p.getChildren()) if (c->isVisible()){ const auto r = c->getBounds(); if (r.getHeight() < 44 || r.getX() < 0 || r.getRight() > w) bad << " " << w << "x" << h << ": " << r.toString(); for (auto& o : seen) if (o.intersects(r)) bad << " " << w << "x" << h << ": one over another"; seen.push_back(r); foot = jmax(foot, r.getBottom()); }
          if (seen.size() != 8 || p.getHeight() < foot || p.getHeight() < h) bad << " " << w << "x" << h << ": " << (int)seen.size() << " keys, to " << foot << " in " << p.getHeight(); }
        check(bad.isEmpty(), "Audio, on six sizes: every key 44 high at least, whole, none over another, and the page as high as it needs" + bad); }
      auto on = [](AudioPage& p){ String s; for (size_t k = 0; k < p.ways.size(); k++) if (p.ways[k]->active) s << p.ways[k]->text << ";"; return s; };
      { phone::waysForTests() = nine + buds; AudioPage p; p.fit(391, 560); const bool first = on(p) == "Automatic;" && p.ways.size() == 3 && p.now == "Now: Speaker, 22 ms buffer" && p.extra.isEmpty();
        tap(*p.ways[2], { 40, 20 }); A.props->reload(); const bool kept = on(p) == "Small Earbuds 12;" && A.wayOut() == "bt:Small Earbuds 12" && A.props->getValue("wayOut") == A.wayOut() && p.now == "Now: Small Earbuds 12, 120 ms buffer" && p.extra.isNotEmpty(); const String said = p.now;
        phone::waysForTests() = nine; p.tick(); const bool gone = on(p) == "Small Earbuds 12, not here now;" && p.ways.size() == 3 && A.wayOut() == "bt:Small Earbuds 12"; phone::waysForTests() = nine + "77\t8\tSmall Earbuds 12\n"; p.tick(); const bool back = on(p) == "Small Earbuds 12;" && p.ways.size() == 3;
        tap(*p.ways[0], { 40, 20 }); A.props->reload(); check(first && kept && gone && back && on(p) == "Automatic;" && A.props->getValue("wayOut").isEmpty(), "Automatic at first; the earbuds by their name, kept; away: they stay chosen, and it says so; back under another number: them again; and Automatic again (" + said + "; " + on(p) + ")");
        String rooms; for (float x : { 0.5f, 0.84f, 0.16f }){ tap(p.room, { p.room.getWidth() * x, 20 }); A.props->reload(); rooms << (int)A.room() << A.props->getIntValue("room") << " " << A.soundNow().ms << "; "; } check(rooms == "11 12; 22 60; 00 22; ", "Buffer: Short, Long, Automatic: at once, and kept (" + rooms + ")");
        A.clearDropouts(); A.countDropouts(0); A.countDropouts(12); p.tick(); const String d = p.drops; tap(p.zero, { 20, 20 }); check(d == "DROPOUTS 12" && p.drops == "DROPOUTS 0" && A.dropouts() == 0, "the dropouts, and back to 0 (" + d + ", " + p.drops + ")"); A.countDropouts(0); }
      phone::waysForTests() = mine;
    }
    if (part.isEmpty() || part == "name"){   // the rings' names, the user's own
      if (A.playing()) A.toggle(); A.setSong({}); while (A.canUndo()) A.undo(); A.loadPreset("Heavy dub"); pump(0.1);   // (whatever the last run left open)
      auto nm = [&](int i){ return A.view.rings[(size_t)i].name; }; auto file = [&]{ return JSON::parse(A.currentJson()); }; const String before = A.currentJson(), drum = nm(0);
      check(drum == "Kick" && !before.contains("\"nm\""), "not named: ours, and nothing about it in the file");
      A.renameRing(0, "  Loop \n one "); pump(0.05); check(nm(0) == "Loop one" && file()["tracks"][0]["nm"].toString() == "Loop one", "a name: on one line, tidied, and in the file"); A.undo(); pump(0.05); check(nm(0) == "Kick" && A.currentJson() == before, "one Undo");
      A.renameRing(0, "Abcdefghijklmnop"); pump(0.02); const bool cut = nm(0) == "Abcdefghijkl"; A.renameRing(0, String(CharPointer_UTF8("Pand\xc3\xb3 \xe9\xbc\x93"))); pump(0.02); const bool any = nm(0) == String(CharPointer_UTF8("Pand\xc3\xb3 \xe9\xbc\x93")); A.renameRing(0, "kick"); pump(0.02); const bool own = nm(0) == "Kick" && A.currentJson() == before; A.renameRing(0, "Bass"); A.renameRing(0, "   "); pump(0.02);
      check(cut && any && own && nm(0) == "Kick", "twelve letters at most, any alphabet; our own name, or none, is ours again"); A.renameRing(9, "x"); A.renameRing(-1, "x");
      { // rings added with +: ours says what's heard on them, wherever their notes go
        A.loadPreset("Start"); while ((int)A.view.rings.size() < 8 && A.addRing()) pump(0.02); auto four = [&]{ pump(0.05); return nm(4) + ", " + nm(5) + ", " + nm(6) + ", " + nm(7); }; auto chs = [&]{ String s; A.read([&](const Engine& E, const Sound&){ for (int i = 4; i < 8; i++) s << E.rings[(size_t)i].ch << " "; }); return s; };
        auto put = [&](int i, int ch, bool syn, bool own){ A.edit([=](Engine& E, Sound& S){ E.rings[(size_t)i].ch = ch; auto& r = S.rings[(size_t)i]; r.hasSyn = syn; if (syn){ r.syn = {}; r.syn.k = "plaits"; } r.custom = own; }, false); };
        const String kit = four(), ch = chs(), saved = A.currentJson(); auto X = A.exportSource(); bool files = X->ringNames.size() == 8; for (int i = 0; files && i < 8; i++) files = nm(i) == String(X->ringNames[(size_t)i]);
        A.edit([](Engine&, Sound& S){ S.rings[7].dk = 0.5; S.rings[7].dkBy = 5; }, false); pump(0.05); auto who = [&]{ for (auto& m : A.view.rings[7].moves) if (m.route < 0) return m.who; return String(); }; const String by = who();
        A.setKitNamed("yard"); const String yard = four(), byYard = who(); X = A.exportSource(); bool metal = X->ringNames.size() == 8; for (int i = 0; metal && i < 8; i++) metal = nm(i) == String(X->ringNames[(size_t)i]);
        A.setKitNamed("default"); put(4, 2, true, false); put(5, 8, true, false); put(6, 10, true, false); put(7, 7, false, true); const String others = four();
        put(4, 2, false, false); A.renameRing(4, "Snare"); A.renameRing(5, "Kick 2"); const String mine = nm(4); A.renameRing(6, "Metal"); A.setKitNamed("yard"); const String kept = four(); const bool typed = JSON::parse(A.currentJson())["tracks"][6]["nm"].toString() == "Metal";
        check(kit == "Kick 2, Clap 2, Hat 2, Blip 2" && ch == "2 5 6 7 " && !saved.contains("\"nm\"") && files && by == "CLAP 2", "added with +: " + kit + ", the exported files and the cables too; on the channels they had (" + ch.trim() + "), and nothing about it in the file");
        check(yard == "Kick 2, Static, Metal, Drone" && metal && byYard == "STATIC", "Scrapyard has sounds of its own for the last three: " + yard);
        check(others == "Synth 5, Synth 1, DX, Sample 8", "a synth on a drum's channel, two on their own, your recording: " + others);
        check(kept.startsWith("Snare, Kick 2, Metal, ") && typed, "a name you wrote stays, ours or not, whatever sounds: " + kept);
        { String cut, lines; for (const bool syn : { false, true }){ A.loadPreset("Start"); while ((int)A.view.rings.size() < 8 && A.addRing()) pump(0.02); if (syn) for (int i = 4; i < 8; i++) put(i, 2, true, false); pump(0.05);   // on Perform's pads too, the numbers that tell them apart
            for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 320, 711 }, { 891, 411 }, { 834, 1194 }, { 1194, 834 } }){ v.setSize(w, h); v.resized(); R.setZoom(0); sc.resized(); sc.openPage(2); sc.ctx.setTab(3); pump(0.05); auto& P = sc.ctx.perform().ringPads(); for (int i = 0; i < 8; i++) if (!P.whole(i)) cut << " " << w << "x" << h << " " << nm(i) << ", " << P.line(i);
              if (w == 360 && !syn) lines << P.line(0) << ", " << P.line(1) << "; "; sc.back(); }
            if (!syn){ A.edit([](Engine& E, Sound&){ E.setMode(5, euclid::Mode::Reply); E.setMode(6, euclid::Mode::Chaos); E.rings[7].n = 64; E.rings[7].k = 20; E.ringChanged(7); E.rings[1].mute = true; }, false); pump(0.05); v.setSize(320, 711); v.resized(); sc.resized(); sc.openPage(2); sc.ctx.setTab(3); pump(0.05); auto& P = sc.ctx.perform().ringPads(); for (int i = 0; i < 8; i++){ lines << P.line(i) << (i < 7 ? ", " : ""); if (!P.whole(i)) cut << " 320 " << P.line(i); } sc.back(); } }
          check(cut.isEmpty() && lines.startsWith("4 / 16, 2 / 16; ") && lines.contains("muted") && lines.contains("reply") && lines.contains("20/64"), "Perform's pads have the whole of them, 320 to 1194 wide, and of the line under them (" + lines + ")" + cut); v.setSize(411, 891); v.resized(); R.setZoom(0); sc.resized(); pump(0.1); }
        A.loadPreset("Heavy dub"); while (A.canUndo()) A.undo(); A.loadPreset("Heavy dub"); pump(0.1); }
      // it's the ring's: in every part, in the song, in a slot, in a file
      A.renameRing(0, "Loop"); A.renameRing(4, "Vox"); pump(0.02); A.newPart(); A.goPart(0); pump(0.02); const bool parts = nm(0) == "Loop" && nm(4) == "Vox"; A.goPart(1); A.renameRing(1, "Rim"); A.goPart(0); pump(0.02); check(parts && nm(1) == "Rim" && nm(0) == "Loop", "the same in every part");
      A.saveSlot(7, "Names"); A.loadPreset("Start"); pump(0.05); const bool gone = nm(0) == "Kick" && nm(1) == "Clap"; A.loadSlot(7); pump(0.05); check(gone && nm(0) == "Loop" && nm(1) == "Rim" && nm(4) == "Vox", "kept with the pattern, and only there"); { const String link = A.shareLink(); A.loadPreset("Start"); A.openLink(link); pump(0.05); check(nm(0) == "Loop" && nm(4) == "Vox", "a link has them"); }
      A.edit([](Engine& E, Sound&){ E.keepSeed = 7; }, false); A.toggle(); pump(0.2); A.renameRing(0, "Break"); pump(0.05); A.toggle(); pump(0.05); A.toggle(); pump(0.2); check(nm(0) == "Break" && A.playing(), "renamed while it plays: a run that's kept starts again with the new name"); A.toggle(); pump(0.05); A.edit([](Engine& E, Sound&){ E.keepSeed = -1; }, false);
      // everywhere it's shown
      { auto X = A.exportSource(); check(X->ringNames.size() > 4 && X->ringNames[0] == "Break" && X->ringNames[1] == "Rim" && X->ringNames[4] == "Vox", "the exported files and MIDI tracks are called so"); }
      using RV = eui::RingsView; check(RV::shapeFor("Loop", 0, "Kick") == RV::shapeFor("Kick", 0) && RV::shapeFor("Snare 2", 0, "Kick") == RV::shapeFor("Snare", 0) && RV::shapeFor("Kick", 0) == RV::shapeFor("Kick", 0, "Kick") && RV::shapeFor("Zz", 4, "Yy") == RV::shapeFor("Zz", 4), "its mark: the name's, or the one it had");
      check(R.info.size() > 4 && R.info[0].name == "Break" && R.info[0].kind == "Kick", "on the glass");
      // the menu: a tap for the names most rings have, the sound's own, any other written, and ours back
      { auto items = [&](int i){ StringArray o; const auto m = ringNameMenu(i); for (PopupMenu::MenuItemIterator it(m); it.next();) if (it.getItem().itemID > 0) o.add(String(it.getItem().itemID) + it.getItem().text + (it.getItem().isTicked ? "*" : "")); return o; };
        A.renameRing(0, {}); pump(0.02); const auto a = items(0); ringNamed(0, 11); pump(0.02); const bool snare = nm(0) == "Snare"; const auto b = items(0); ringNamed(0, 3); pump(0.02); const bool back = nm(0) == "Kick"; int syn = -1; for (int i = 0; i < (int)A.view.rings.size(); i++) if (A.soundName(i).isNotEmpty()) syn = i; bool snd = syn < 0; if (syn >= 0){ ringNamed(syn, 2); pump(0.02); snd = ringNameMenu(syn).getNumItems() > 0 && nm(syn) == String::fromUTF8(Engine::cleanName(A.soundName(syn).toStdString()).c_str()); }
        check(a.contains("1Write a name...") && !a.contains("3Kick, as it was") && snare && b.contains("11Snare*") && b.contains("3Kick, as it was") && back && snd && syn >= 0, "the menu: Snare, Kick as it was, and its sound's name (" + (syn >= 0 ? nm(syn) : String("none")) + ")"); }
      // where it's touched
      { auto open = []{ return ModalComponentManager::getInstance()->getNumModalComponents(); }; v.setSize(411, 891); v.resized(); R.setZoom(3); sc.resized(); pump(0.3); auto& D = sc.top.dots; const bool there = D.isVisible() && D.onName != nullptr; const int m0 = open(); D.timerCallback(); const int m1 = open(); goBack(v); pump(0.05); const int m2 = open(); check(there && m1 == m0 + 1 && m2 == m0, "a ring open, its name held at the top: the menu, and Back closes it (" + String(m0) + String(m1) + String(m2) + ")"); }
      { auto open = []{ return ModalComponentManager::getInstance()->getNumModalComponents(); }; sc.openPage(1); pump(0.2); auto& C = sc.ctx; const auto t = C.title(); const int m0 = open(); if (!t.isEmpty()) tap(C, t.getCentre().toFloat()); const int m1 = open(); goBack(v); pump(0.05); const int m2 = open(); check(C.isVisible() && t.getWidth() >= 44 && t.getHeight() >= 44 && m1 == m0 + 1 && m2 == m0, "on the ring's pages, its name tapped: the menu (" + String(m0) + String(m1) + String(m2) + ")"); sc.back(); pump(0.1); }
      // what moves what names it too, at once
      { everyMove(A); pump(0.05); auto said = [&](int i, const String& w){ bool all = false; for (auto& m : A.view.rings[(size_t)i].moves) if (m.who == w) all = true; return all; }; const bool was = said(4, "KICK") && said(4, "HAT") && said(5, "KICK"); A.renameRing(0, "Loop"); A.renameRing(2, "Shaker"); pump(0.05); sc.frame(); bool glass = false; for (auto& m : R.moves[4]) glass = glass || m.who == "LOOP";
        check(was && said(4, "LOOP") && said(4, "SHAKER") && said(5, "LOOP") && !said(4, "KICK") && glass, "the cables, the links and MOD's words say the new name at once"); }
      // on the keys: whole words, on two lines where one is too narrow
      { A.loadPreset("Jungle"); pump(0.05); static const char* W[8] = { "Loop", "Snare roll 2", "Broken hats", "Vox chop one", "Sub bass low", "Hi hat open", "Rim", "Metal plates" }; for (int i = 0; i < 8; i++) A.renameRing(i, W[i]); pump(0.05); String cut2;
        for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 393, 852 }, { 360, 740 }, { 891, 411 }, { 740, 360 } }){ v.setSize(w, h); v.resized(); R.setZoom(0); sc.resized(); pump(0.05); auto& L = sc.legend; for (int i = 0; i < 8; i++){ const auto n = L.nameArea(i), l = L.lampArea(i), k = L.rowArea(i).withTrimmedBottom(3); const float corner = L.tight() ? n.getRight() - l.getX() + 3 : 0; const auto F = fitName(eui::theme().ui(12, 800), String(W[i]).toUpperCase(), n, corner);
            if (F.cut || F.lines.joinIntoString(" ") != String(W[i]).toUpperCase() || !k.contains(n.withSizeKeepingCentre(n.getWidth(), NameFit::LINE * (float)F.lines.size()))) cut2 << " " << w << ": " << F.lines.joinIntoString("/"); } }
        check(cut2.isEmpty(), "names of two and three words are whole on their keys, 360 to 891 wide" + cut2);
        const auto one = fitName(eui::theme().ui(12, 800), "UNDERWATERLY", { 0, 0, 56, 40 }), low = fitName(eui::theme().ui(12, 800), "SNARE ROLL 2", { 0, 0, 56, 20 }), two = fitName(eui::theme().ui(12, 800), "SNARE ROLL 2", { 0, 0, 56, 40 }); check(one.cut && one.lines.size() == 1 && one.lines[0].endsWith(".") && low.lines.size() == 1 && !two.cut && two.lines == StringArray{ "SNARE", "ROLL 2" }, "one word too long is cut with a stop; no room for two lines: one; parted where both fit best"); }
      // its menu on every size: each line as high as a key, and all of them to be seen
      { int syn = -1; for (int i = 0; i < (int)A.view.rings.size(); i++) if (A.soundName(i).isNotEmpty()) syn = i; A.renameRing(syn, "Something"); pump(0.03); String no;
        for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 360, 616 }, { 320, 616 }, { 891, 411 }, { 740, 360 }, { 740, 312 }, { 1194, 834 } }){ v.setSize(w, h); v.resized(); R.setZoom(3); sc.resized(); nameRing(&sc.top.dots, syn); String why = List::top() ? listFault(*List::top(), v) : String("none"); if (List::top() && (int)List::top()->lines().size() != ringNameMenu(syn).getNumItems() - 1) why << " lines missing"; if (List::top() && List::top()->slides()) why << " slides"; if (why.isNotEmpty()) no << " " << w << "x" << h << ":" << why; List::closeAll(); pump(0.05); }
        check(syn >= 0 && no.isEmpty(), "the menu's lines are 44 high at least, and all there at once, from 320 to 1194 wide" + no); A.renameRing(syn, {}); R.setZoom(0); }
      // the box to write it in: at the top, clear of a keyboard; twelve letters go in
      { ringNamed(0, 1); auto* M = ModalComponentManager::getInstance(); auto* aw = dynamic_cast<AlertWindow*>(M->getModalComponent(0)); auto* t = aw ? aw->getTextEditor("name") : nullptr; String got; int top = -1, field = -1, foot = -1;
        if (t){ top = aw->getY(); field = aw->getY() + t->getBottom(); foot = aw->getBottom(); t->selectAll(); t->insertTextAtCaret("Abcdefghijklmnop"); got = t->getText(); aw->exitModalState(0); }
        check(top >= 0 && top <= 8 && field <= 100 && foot <= 180 && got == "Abcdefghijkl", "the box to write it in: at the top (its field ends at " + String(field) + ", its keys at " + String(foot) + "), twelve letters and no more go in (" + got + ")"); }   // (SAVE is played as a set, in a real window)
      // held on the dots, and on to the menu: the ring stays
      { v.setSize(411, 891); v.resized(); R.setZoom(3); sc.resized(); A.select(2); pump(0.2); auto& D = sc.top.dots; const auto a = D.centre(2), b = D.centre(6).translated(0, 200); D.mouseDown(ev(D, a, a)); D.timerCallback(); D.mouseDrag(ev(D, b, a)); D.mouseUp(ev(D, b, a)); pump(0.05); const int held = A.sel; List::closeAll(); pump(0.05); D.mouseDown(ev(D, a, a)); D.mouseDrag(ev(D, D.centre(6), a)); D.mouseUp(ev(D, D.centre(6), a)); pump(0.05); check(held == 2 && A.sel == 6 && ModalComponentManager::getInstance()->getNumModalComponents() == 0, "held on the dots and slid on to the menu: the ring stays; slid at once: along them, as before"); R.setZoom(0); }
      { v.setSize(1194, 834); v.resized(); sc.resized(); pump(0.2); auto& L = sc.legend; const int m0 = ModalComponentManager::getInstance()->getNumModalComponents(); if (L.onHold) L.onHold(3); const int m1 = ModalComponentManager::getInstance()->getNumModalComponents(); goBack(v); pump(0.05); check(!L.mutes && m1 == m0 + 1 && ModalComponentManager::getInstance()->getNumModalComponents() == m0, "a tablet: a ring held in its list, the menu"); }
      // long ones, on every size: nothing over anything
      A.loadPreset("Heavy dub"); pump(0.05); for (int i = 0; i < (int)A.view.rings.size(); i++) A.renameRing(i, i % 2 ? "WWWWWWWWWWWW" : "Warm wide one"); pump(0.05); String bad;
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 740, 360 }, { 1194, 834 } }) for (int z : { 0, 1, 3 }){ v.setSize(w, h); v.resized(); R.setZoom(z); sc.resized(); pump(0.2); if (!tidy()) bad << " " << w << "x" << h << "/" << z; }
      check(bad.isEmpty(), "twelve wide letters on every ring: the screens stay tidy" + bad);
      v.setSize(412, 915); v.resized(); R.setZoom(0); sc.resized(); A.clearSlot(7); A.loadPreset("Start"); while (A.canUndo()) A.undo(); pump(0.05);
    }
    if (part.isEmpty() || part == "strip"){   // the parts' own keys: SONG A B C +, on every size, and a letter held
      auto& C = sc.letters; using PS = PartStrip; auto mid = [](Rectangle<int> r){ return r.getCentre().toFloat(); }; auto name = [](int k){ return String::charToString((juce_wchar)('A' + k)); };
      auto plus = [&]{ tap(C, mid(C.plus())); pump(0.04); }; auto key = [&](int p, PS::Tool t){ C.hold(p); pump(0.04); tap(C, mid(C.tool(t))); pump(0.04); };
      auto seen = [&](int k){ const auto r = C.letter(k).getIntersection(C.getLocalBounds()); return r.getWidth() >= PS::LETTER - 2 && r.getX() >= C.lamp().getRight() && (C.plus().getX() >= r.getRight() || C.plus().getRight() <= r.getX()); };
      auto to = [&](int k){ for (int n = 0; n < 12 && !seen(k); n++){ const float d = C.letter(k).getCentreX() < C.getWidth() / 2 ? 90.f : -90.f, x = C.getWidth() / 2.f; dragPath(C, { { x, 20 }, { x + d / 2, 20 }, { x + d, 20 } }, 0); pump(0.04); } const int was = A.view.parts; tap(C, mid(C.letter(k))); pump(0.04); return A.view.part == k && A.view.parts == was; };   // (slid there first, when it's out of sight)
      auto k0 = [&]{ return ring(0).k; }; auto setK = [&](int k){ A.edit([k](Engine& E, Sound&){ E.rings[0].k = k; E.ringChanged(0); }); pump(0.02); };
      if (A.playing()) A.toggle(); while (A.canUndo()) A.undo(); A.setSong({});
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 412, 915 }, { 393, 852 }, { 384, 832 }, { 360, 740 }, { 891, 411 }, { 740, 360 }, { 1194, 834 } }){
        v.setSize(w, h); v.resized(); A.loadPreset("Start"); R.setZoom(0); sc.resized(); pump(0.3); const String at = " (" + String(w) + "x" + String(h) + ")"; while (A.view.rings.size() < 8){ tap(sc.count, sc.count.half(1).getCentre().toFloat()); pump(0.02); }
        const bool there = C.isVisible() && C.getHeight() >= 44 && C.lit() == 0 && C.parts() == 1 && C.plus().getWidth() >= 44 && PS::LETTER >= 44 && !C.getBounds().intersects(R.getBounds()) && tidy(); C.hold(0); bool keys = C.held() == 0; for (int k = 0; k < PS::TOOLS; k++) keys = keys && C.tool(k).getWidth() >= 60 && C.getLocalBounds().contains(C.tool(k)); const bool back = sc.back() && C.held() < 0 && !sc.back();
        int good = 0; for (int k = 1; k < 16; k++){ plus(); setK(1 + k % 4); if (A.view.parts == k + 1 && A.view.part == k && C.lit() == k && seen(k) && sc.hint.isVisible() && sc.hint.text.startsWith("You're in " + name(k)) && sc.getLocalBounds().contains(sc.hint.getBounds()) && !sc.hint.getBounds().intersects(C.getBounds()) && !sc.hint.getBounds().intersects(sc.count.getBounds()) && C.plus().getRight() <= C.getWidth()) good++; }
        const String full = A.currentJson(); plus(); const bool most = A.view.parts == 16 && A.currentJson() == full && sc.hint.text.startsWith("Sixteen"); int reached = 0; for (int k : { 0, 7, 15, 3, 12, 1 }) reached += to(k) && k0() == (k ? 1 + k % 4 : k0());
        check(there && keys && back && good == 15 && most && reached == 6 && tidy(), "SONG A +: fifteen times + goes to P with eight rings, once more says there's no more, each letter can be reached; a letter's four keys, and Back" + at + (there && keys && back && good == 15 && most && reached == 6 && tidy() ? String() : ": tidy " + String((int)tidy()) + ", " + String((int)there) + String((int)keys) + String((int)back) + " " + String(good) + " " + String((int)most) + " " + String(reached)));
      }
      v.setSize(411, 891); v.resized(); A.loadPreset("Start"); pump(0.1);
      { // what a letter's keys do, and Undo after each
        setK(3); plus(); setK(5); C.hold(1); pump(0.03); const bool lit = C.held() == 1; tap(C, mid(C.tool(PS::Done))); pump(0.03); const bool done = C.held() < 0 && k0() == 5;
        key(1, PS::Back); const bool was = k0() == 3 && A.view.part == 1 && C.held() < 0; key(1, PS::Back); const bool nothing = C.held() == 1; C.shut(); A.undo(); pump(0.03); const bool again = k0() == 5;
        check(lit && done && was && again && nothing, "AS IT WAS takes back what was changed in B since you came, in one Undo; with nothing changed it does nothing (" + String((int)lit) + String((int)done) + String((int)was) + String((int)again) + String((int)nothing) + ")");
        key(1, PS::Copy); const bool copy = A.view.parts == 3 && sc.hint.text == "C is a copy of B"; const bool same = to(2) && k0() == 5; A.undo(); pump(0.02); const bool less = A.view.parts == 2; key(0, PS::Delete); const bool gone = A.view.parts == 1 && k0() == 5 && sc.hint.text.startsWith("A is gone"); A.undo(); pump(0.02); const bool two = A.view.parts == 2; to(0); check(copy && same && less && gone && two && k0() == 3, "COPY and DELETE, each one Undo (" + String((int)copy) + String((int)same) + String((int)less) + String((int)gone) + String((int)two) + ")");
        A.loadPreset("Start"); pump(0.05); key(0, PS::Delete); check(A.view.parts == 1 && C.held() == 0, "the only part can't be deleted"); C.shut(); }
      { // while it plays: the letter blinks until the bar; tapped again, it stays; a finger that slides off, or that the system takes, taps nothing
        A.loadPreset("Start"); pump(0.05); setK(3); plus(); setK(5); A.edit([](Engine& E, Sound&){ E.bpm = 180; }, false); A.toggle(); pump(0.2); tap(C, mid(C.letter(0))); pump(0.03); const bool waits = C.next() == 0 && C.lit() == 1; tap(C, mid(C.letter(0))); pump(0.03); const bool not_ = C.next() < 0; for (double t = 0; t < 1.5; t += 0.02) pump(0.02); const bool stays = C.lit() == 1;
        tap(C, mid(C.letter(0))); double t = 0; while (C.lit() != 0 && t < 2){ pump(0.02); t += 0.02; } check(waits && not_ && stays && C.lit() == 0 && k0() == 3 && C.next() < 0, "playing, A waits for the bar and blinks, tapped again it doesn't go, tapped once it's there on the bar");
        const Point<float> b = mid(C.letter(1)); C.mouseDown(ev(C, b, b)); C.mouseUp(ev(C, b.translated(0, -90), b)); const bool off = C.next() < 0; C.mouseDown(ev(C, b, b)); Screen::touchesLost(-1); C.mouseUp(ev(C, b, b)); pump(0.03); check(off && C.next() < 0, "lifted beside it, or taken by the system: nothing"); A.toggle(); pump(0.05); }
      { // the lamp
        A.loadPreset("Start"); pump(0.05); tap(C, mid(C.lamp())); pump(0.03); const bool alone = A.view.pieceOn && sc.hint.text.startsWith("The song is only A"); tap(C, mid(C.lamp())); pump(0.03); const bool off = !A.view.pieceOn; plus(); tap(C, mid(C.lamp())); pump(0.03); const bool on = A.view.pieceOn; plus(); check(alone && off && on && !A.view.pieceOn, "SONG lights and leads, says so when there's only A, and a + gives you the lead again"); }
      { // where it isn't, and on the pages
        A.loadPreset("Start"); pump(0.05); plus(); R.setZoom(3); sc.resized(); pump(0.3); const bool big = !C.isVisible(); R.setZoom(1); sc.resized(); pump(0.3); const bool grid = C.isVisible() && tidy(); C.hold(0); R.setZoom(3); sc.resized(); pump(0.2); R.setZoom(0); sc.resized(); pump(0.3); const bool shut = C.isVisible() && C.held() < 0;
        check(big && grid && shut, "under RINGS and GRID, not under one ring; a letter's keys don't stay open meanwhile");
        sc.openPage(2); sc.ctx.setTab(3); pump(0.05); auto& P = sc.ctx.perform().letters; const bool perf = P.isShowing() || P.isVisible(); tap(P, mid(P.letter(0))); pump(0.03); const bool went = A.view.part == 0; tap(P, mid(P.plus())); pump(0.03); const bool said = A.view.parts == 3 && sc.hint.isVisible() && sc.getLocalBounds().contains(sc.hint.getBounds()); sc.openPage(0); pump(0.05); check(perf && P.getHeight() >= 44 && went && said, "the same keys on the Perform page"); }
      A.loadPreset("Start"); while (A.canUndo()) A.undo(); v.setSize(411, 891); v.resized(); pump(0.05);
    }
    if (part.isEmpty() || part == "live"){   // LIVE: rings on blocks of different parts, launched by hand
      auto& G = sc.mix; auto& P = sc.mixKeys; auto mid = [](Rectangle<int> r){ return r.getCentre().toFloat(); }; auto key = [&](HwKey& k){ tap(k, { 10, 10 }); pump(0.04); }; auto pick = [&](Chips& c, int k){ tap(c, mid(c.chip(k))); pump(0.04); };
      auto rows = [&]{ String o; for (auto& w : A.piece().rows) o << String::charToString((juce_wchar)('A' + w.p)) << w.b << " "; return o.trim(); };
      auto mix = [&]{ String o; for (size_t i = 0; i < A.view.rings.size(); i++) o << (A.view.rings[i].mute ? String(".") : blocks::letter(A.view.on[i])); return o; }; auto wants = [&]{ String o; for (int i = 0; i < G.rings(); i++) o << (A.view.wants[(size_t)i] == Engine::NOTHING ? String("-") : A.view.wants[(size_t)i] == Engine::SILENCE ? String(".") : blocks::letter(A.view.wants[(size_t)i])); return o; };
      auto until = [&](std::function<bool()> f, double most){ double t = 0; while (!f() && t < most){ pump(0.02); t += 0.02; } return f() ? t : -1; };
      auto open = [&]{ if (!sc.songUp()) tap(sc.top.zRing, { 10, 10 }); if (!sc.liveUp()) pick(sc.side, 0); pump(0.05); return sc.liveUp() && G.isVisible(); };
      auto fresh = [&](int parts, double bpm = 180){ if (A.playing()) A.toggle(); if (sc.songUp()) sc.back(); A.setSong({}); A.loadPreset("Start"); A.edit([bpm](Engine& E, Sound&){ E.bpm = bpm; }, false); for (int k = 1; k < parts; k++) A.newPart(); A.goPart(0); A.setLaunchOn(1); P.when.setLit(1); pump(0.05); };
      while (A.canUndo()) A.undo(); double held = 0; String wide = "MMMMMMWWWWWW";
      { String no; for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 412, 915 }, { 393, 852 } }) for (const int n : { 4, 8 }){   // under the thumb: a ring chosen in LIVE, LIVE | SONG is where SONG has it
          v.setSize(w, h); v.resized(); fresh(2); while (A.view.rings.size() < (size_t)n) A.addRing(); pump(0.03); if (!open()) no << " LIVE didn't open"; tap(G, mid(G.name(1))); pump(0.05); const int at = sc.side.getY(); if (G.who() != 1 || G.under() > 0) no << " no ring chosen, or not all in sight";
          pick(sc.side, 1); pump(0.05); if (sc.liveUp() || sc.side.getY() != at) no << " " << w << "x" << h << ", " << n << " rings: it moves by " << sc.side.getY() - at; pick(sc.side, 0); pump(0.05); }
        check(no.isEmpty(), "LIVE | SONG stays where it is on an upright phone, from a ring of LIVE's to SONG" + no); }
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 412, 915 }, { 393, 852 }, { 384, 832 }, { 360, 740 }, { 891, 411 }, { 740, 360 }, { 834, 1194 }, { 1194, 834 }, { 900, 640 } }){   // eight rings with the longest names, sixteen parts
        v.setSize(w, h); v.resized(); fresh(1); while (A.view.rings.size() < 8) A.addRing(); for (int i = 0; i < 8; i++) A.renameRing(i, wide); while (A.view.parts < 16) A.newPart(); pump(0.03); const String at = " (" + String(w) + "x" + String(h) + ")"; String no; const bool phone = w < 900 || h < 600, up = h > w;
        if (phone || up) open(); else { tap(sc.top.zSong, { 10, 10 }); if (!sc.liveUp()) pick(sc.side, 0); pump(0.05); } if (!sc.liveUp() || !G.isVisible() || sc.song.isVisible() || sc.songKeys.isVisible()) no << " didn't open"; if (!tidy()) no << " untidy";
        for (auto* k : { P.fill.get(), P.dice.get(), P.home.get(), P.keep.get() }) if (k->getWidth() < 44 || k->getHeight() < 44 || !P.getLocalBounds().contains(k->getBounds())) no << " small " << k->text; for (auto* c : { &sc.side, &P.when }) for (int k = 0; k < c->size(); k++) if (c->chip(k).getWidth() < 44 || c->getHeight() < 44) no << " small " << c->getName() << k;
        if (G.head(0).getWidth() < 44 || G.head(0).getHeight() < 44 || G.block(0, 0).getHeight() < 44 || G.name(0).getHeight() < 44 || G.plus().getWidth() < 44) no << " small blocks"; if (G.name(7).getRight() > G.block(15, 0).getX()) no << " a name on a block"; if (up && G.under() > 0) no << " not all rings in sight";
        if (!G.getLocalBounds().contains(G.plus()) || G.head(G.parts() - 1).getRight() > G.plus().getX() + 1) no << " the last part under + (" << G.head(G.parts() - 1).getRight() << ", " << G.plus().getX() << ", slid " << G.slid() << ")"; { const float y = 25; for (int k = 0; k < 40 && G.slid() > 0; k++){ dragPath(G, { { 70, y }, { 110, y }, { (float)G.getWidth() - 60, y } }, 0); pump(0.02); } if (G.slid() != 0) no << " it doesn't slide back"; if (A.view.part != 15 || wants() != "--------") no << " sliding went somewhere"; }
        const int glass = G.getHeight(); for (const int r : { 7, 0, (int)LiveView::ALL }){   // BY ITSELF open, for the last ring, the first, all of them
          if (r >= 0){ if (r == 7 && G.under() > 0) dragPath(G, { { 20, (float)G.getHeight() - 20 }, { 20, 90 }, { 20, -300 } }, 0); if (r == 0 && G.under() > 0) dragPath(G, { { 20, 70 }, { 20, 200 }, { 20, 900 } }, 0); tap(G, mid(G.name(r))); } else tap(G, mid(G.all())); pump(0.05);
          if (G.who() != r || !P.how->isVisible() || !tidy() || sc.hint.isVisible()) no << " by itself: " << r << " isn't open"; if (r >= 0 && (G.name(r).getY() < G.TOP - 1 || G.name(r).getBottom() > G.getHeight())) no << " ring " << r << " out of sight"; if (up && G.getHeight() > glass) no << " a bigger glass";
          for (auto* c : std::initializer_list<Component*>{ P.how.get(), P.every.get(), P.chance.get(), P.fill.get(), P.dice.get(), P.home.get(), P.keep.get() }) if (!c->isVisible() || c->getHeight() < 44 || c->getWidth() < 44 || !P.getLocalBounds().contains(c->getBounds())) no << " small " << c->getName() << " " << c->getHeight();
          for (auto* a : P.getChildren()) for (auto* b : P.getChildren()) if (a != b && a->isVisible() && b->isVisible() && a->getBounds().intersects(b->getBounds())) no << " its rows over each other"; }
        if (!sc.back() || G.who() != LiveView::NOBODY || !sc.liveUp() || P.how->isVisible() || G.getHeight() != glass) no << " Back doesn't close it";
        if (G.under() > 0){ dragPath(G, { { 20, (float)G.getHeight() - 20 }, { 20, 90 }, { 20, -300 } }, 0); pump(0.02); } if (G.block(0, 7).getBottom() > G.getHeight()) no << " the last ring's out of reach"; tap(G, mid(G.block(1, 7))); pump(0.02); if (mix() != "PPPPPPPB") no << " its block (" << mix() << ")";
        { std::vector<double> took; for (int k = 0; k < 205; k++) A.read([&](const Engine& E, const Sound& Z){ const double t0 = Time::getMillisecondCounterHiRes(); G.pull(E, Z); if (k > 4) took.push_back(Time::getMillisecondCounterHiRes() - t0); }); std::sort(took.begin(), took.end()); if (took[100] > 0.05) no << " holds the sound up for " << String(took[100], 3) << " ms"; held = jmax(held, took[100]); }
        Image img(Image::ARGB, G.getWidth() * 2, G.getHeight() * 2, true); { double ms = 1e9; for (int k = 0; k < 3; k++){ Graphics g(img); g.addTransform(AffineTransform::scale(2)); const double t0 = Time::getMillisecondCounterHiRes(); G.paintEntireComponent(g, true); ms = jmin(ms, Time::getMillisecondCounterHiRes() - t0); } std::printf("     (drawn whole in %.1f ms%s)\n", ms, at.toRawUTF8()); if (ms > 60 * jmax(1.f, (float)(G.getWidth() * G.getHeight()) / 250000.f)) no << " slow to draw: " << String(ms, 1) << " ms"; }
        const auto was = A.view.parts; tap(G, mid(G.plus())); pump(0.02); if (A.view.parts != was || !sc.hint.text.startsWith("Sixteen") || !sc.getLocalBounds().contains(sc.hint.getBounds())) no << " a 17th part"; if (up && !sc.notBack().contains(G.localAreaToGlobal(G.getLocalBounds().withHeight(G.TOP)))) no << " Back is over its letters";
        if (!tidy()) no << " untidy at the end " << untidy; check(no.isEmpty(), "LIVE with eight rings of twelve wide letters and sixteen parts: every key and block 44 px, all in reach, nothing over anything" + at + (no.isEmpty() ? String() : ":" + no));
      }
      std::printf("     (read under the sound's lock in %.3f ms, the slowest size)\n", held); v.setSize(411, 891); v.resized();
      { // stopped: there at once; the bright one again is silence; no Undo step
        fresh(3); open(); const int u = A.undoDepth(); tap(G, mid(G.block(1, 0))); pump(0.03); const String a = mix(); tap(G, mid(G.block(2, 2))); pump(0.03); const String b = mix(); tap(G, mid(G.block(1, 0))); pump(0.03); const String c = mix(); tap(G, mid(G.block(1, 0))); pump(0.03); const String d = mix(); check(a == "BAAA" && b == "BACA" && c == ".ACA" && d == "BACA" && A.undoDepth() == u && A.view.mixed && G.is(1, 0) == LiveView::Plays && G.is(0, 0) == LiveView::Rests, "stopped, a block tapped plays at once, the bright one again is silent, and none is an Undo step (" + a + " " + b + " " + c + " " + d + ")");
        tap(G, mid(G.head(1))); pump(0.03); check(mix() == "BBBB" && A.view.part == 1 && !A.view.mixed, "a letter: all of them go (" + mix() + ")"); }
      { // playing: on the beat, the bar, four bars; what waits, and never mind
        String no, said; for (int on = 0; on < 3; on++){ fresh(3, 240); open(); pick(P.when, on); if (A.launchOn() != on || P.when.lit() != on || A.props->getIntValue("launchOn", -1) != on) no << " not kept"; tap(sc.top.play, { 10, 10 }); pump(0.1); if (A.view.pieceOn || !A.playing()) no << " the song leads"; tap(G, mid(G.block(1, 1))); pump(0.02); const bool waits = G.waits(1) && G.is(1, 1) == LiveView::Comes && G.is(0, 1) == LiveView::Leaves && mix() == "AAAA"; const double t = until([&]{ return mix() == "ABAA"; }, 5); const double most[3] = { 0.27, 1.02, 4.02 }, least[3] = { 0.02, 0.75, 3.6 }; said << String(t, 2) << " "; if (!waits || t < least[on] || t > most[on] || G.waits(1)) no << " " << on << " (" << String(t, 2) << (waits ? "" : ", didn't wait") << ")"; }
        check(no.isEmpty(), "at 240, a block tapped 0.1 s in comes on the beat, the bar, four bars: after " + said + "s; until then it's the one that comes, and the other leaves" + no);
        fresh(3); open(); tap(sc.top.play, { 10, 10 }); pump(0.1); tap(G, mid(G.block(1, 0))); pump(0.02); const String w1 = wants(); tap(G, mid(G.block(1, 0))); pump(0.02); const String w2 = wants(); tap(G, mid(G.block(0, 0))); pump(0.02); const String w3 = wants(); const bool goes = G.is(0, 0) == LiveView::Leaves; tap(G, mid(G.block(0, 0))); pump(0.02); const String w4 = wants(); tap(G, mid(G.block(1, 0))); tap(G, mid(G.block(2, 0))); pump(0.02); const String w5 = wants(); tap(G, mid(G.block(0, 0))); pump(0.02); const String w6 = wants();
        check(w1 == "B---" && w2 == "----" && w3 == ".---" && goes && w4 == "----" && w5 == "C---" && w6 == "----", "tapped again, never mind: a block that waits, a ring that was to go silent; another block instead; and its own, it stays (" + w1 + " " + w2 + " " + w3 + " " + w4 + " " + w5 + " " + w6 + ")"); }
      { // slid over, and several fingers
        fresh(3); open(); tap(sc.top.play, { 10, 10 }); pump(0.1); dragPath(G, { mid(G.block(1, 0)), mid(G.block(1, 3)) }, 0); pump(0.02); const String down = wants(); until([&]{ return mix() == "BBBB"; }, 2); pump(0.05); dragPath(G, { mid(G.block(1, 0)), mid(G.block(1, 2)), mid(G.block(2, 2)) }, 0); pump(0.02); const String hush = wants(); until([&]{ return mix() == "...B"; }, 2);
        check(down == "BBBB" && hush == "...-" && mix() == "...B", "slid down over four blocks, each is launched; begun on a bright one, they go silent, and nothing else is launched (" + down + ", " + hush + ")");
        fresh(3); open(); tap(sc.top.play, { 10, 10 }); pump(0.1); G.down(0, mid(G.block(1, 0))); G.down(1, mid(G.block(2, 1))); G.down(2, mid(G.block(0, 2))); G.down(3, mid(G.block(1, 3))); G.drag(1, mid(G.block(2, 1)).translated(2, 1)); pump(0.02); const String four = wants(); for (int k : { 2, 0, 3, 1 }) G.up(k, mid(G.block(1, k))); pump(0.02); const String after = wants(); until([&]{ return mix() == "BC.B"; }, 2); check(four == "BC.B" && after == four && mix() == "BC.B", "four fingers, each with a block of its own, on the same bar (" + four + ")");
        G.down(0, mid(G.block(1, 0))); G.down(1, mid(G.block(1, 1))); Screen::touchesLost(-1); pump(0.02); const String lost = wants(); G.drag(0, mid(G.block(1, 3))); G.up(0, mid(G.block(1, 3))); pump(0.02); check(lost == ".B--" && wants() == lost, "fingers the system takes: what they launched comes, nothing more (" + wants() + ")"); }
      { // where each ring is, the dots' rings, and how little is drawn
        fresh(2, 120); A.edit([](Engine& E, Sound&){ E.rings[1].n = 7; E.rings[2].dir = euclid::Dir::Rev; E.ringChanged(1); E.ringChanged(2); }, false); open(); pump(0.4); G.drawn = 0; pump(1); const int idle = G.drawn; bool none = true; for (int i = 0; i < 4; i++) none = none && G.line(i) < 0; tap(G, mid(G.block(1, 3))); pump(0.05); G.drawn = 0; tap(sc.top.play, { 10, 10 }); pump(0.3); G.drawn = 0; std::array<float, 4> last{}; std::array<int, 4> fwd{}, back{}, turns{}; bool in = true;
        for (int i = 0; i < 4; i++) last[(size_t)i] = G.line(i); for (double t = 0; t < 4; t += 0.02){ pump(0.02); for (int i = 0; i < 4; i++){ const float x = G.line(i), d = x - last[(size_t)i]; const auto b = G.block(i == 3 ? 1 : 0, i); in = in && x + (float)G.LEFT >= (float)b.getX() + 4 && x + (float)G.LEFT <= (float)b.getRight() - 4; if (std::abs(d) > (float)b.getWidth() / 2) turns[(size_t)i]++; else if (d > 0) fwd[(size_t)i]++; else if (d < 0) back[(size_t)i]++; last[(size_t)i] = x; } } const int going = G.drawn;
        check(idle == 0 && none && in && fwd[0] > 40 && back[0] == 0 && fwd[1] > 40 && turns[1] > turns[0] && back[2] > 40 && fwd[2] == 0 && going == 0, "a line along each ring's own block, at its own speed and its own way round; only the lines move: " + String(going) + " blocks drawn in 4 s, stopped " + String(idle) + " (" + String(turns[0]) + ", " + String(turns[1]) + " turns)"); G.drawn = 0; tap(G, mid(G.block(1, 0))); pump(0.04); const int one = G.drawn; A.stop(); pump(0.05); check(one == 2, "one tapped: that ring's two blocks are drawn again (" + String(one) + ")"); }
      { // + : the mix is the next part
        fresh(3); open(); tap(G, mid(G.block(2, 1))); tap(G, mid(G.block(0, 3))); pump(0.03); std::vector<int> hits; A.edit([](Engine& E, Sound&){ E.rings[1].k = 7; E.ringChanged(1); }, false); pump(0.03); const String was = mix(), song = rows(); tap(G, mid(G.plus())); pump(0.4); const bool said = sc.hint.isVisible() && sc.hint.text.startsWith("This mix of A and C is part D now") && sc.getLocalBounds().contains(sc.hint.getBounds()); const String now = mix(), then = rows(); const bool lit = A.view.part == 3 && A.view.parts == 4 && G.is(3, 1) == LiveView::Plays && !A.view.mixed; tap(sc.top.undo, { 10, 10 }); pump(0.05); check(was == "ACA." && now == "DDD." && said && lit && then == "A8 B8 C8 D8" && mix() == was && rows() == song && A.view.parts == 3, "+: this mix of A and C is part D, on its own, and in the song; one Undo has the mix again (" + was + " > " + now + " > " + mix() + ")");
        fresh(2); open(); tap(G, mid(G.plus())); pump(0.1); check(sc.hint.text.startsWith("You're in C now, a copy of A. A stays as it was") && mix() == "CCCC", "+ without a mix: a copy of the part you're in"); }
      { // the two sides, while it plays
        fresh(3); open(); tap(G, mid(G.block(1, 0))); tap(G, mid(G.block(2, 2))); pump(0.03); tap(sc.top.play, { 10, 10 }); pump(0.3); const String own = mix(); const bool mine = !A.view.pieceOn; pick(sc.side, 1); const bool wait = sc.song.isVisible() && !sc.liveUp() && sc.letters.isVisible() && !P.when.isVisible() && mix() == own && tidy(); sc.song.pick(0); const double t = until([&]{ return A.view.pieceOn && A.view.pieceRow >= 0; }, 2); pump(0.05); const String led = mix(); const bool leads = t >= 0 && led == "AAAA"; pump(0.4); const int row = A.view.pieceRow; pick(sc.side, 0); pump(0.1); const bool back = !A.view.pieceOn && A.playing() && mix() == led; until([&]{ return false; }, 1.5); const bool stays = mix() == led && !A.view.pieceOn; juce::ignoreUnused(row);
        check(own == "BACA" && mine && wait && leads && back && stays, "PLAY under LIVE plays the mix; to SONG, the song leads from the next bar; back to LIVE, all goes on as it was (" + own + " > " + led + ", " + String((int)mine) + String((int)wait) + String((int)leads) + String((int)back) + String((int)stays) + ")");
        sc.back(); pump(0.05); A.stop(); pump(0.05); const bool out = !sc.songUp() && R.isVisible(); A.playPiece(true, 0); if (!A.playing()) A.toggle(); pump(0.1); tap(sc.top.zRing, { 10, 10 }); pump(0.05); const bool toSong = !sc.liveUp() && sc.songUp(); A.toggle(); sc.back(); A.playPiece(false); open(); sc.back(); A.toggle(); pump(0.05); tap(sc.top.zRing, { 10, 10 }); pump(0.05); const bool toLive = sc.liveUp(); check(out && toSong && toLive, "opened while it plays: the side that leads"); 
        v.setSize(891, 411); v.resized(); const bool side = sc.liveUp() && G.isVisible() && tidy(); v.setSize(1194, 834); v.resized(); const bool big = sc.liveUp() && G.isVisible() && tidy(); v.setSize(411, 891); v.resized(); pump(0.05); check(side && big && sc.liveUp() && tidy(), "turned, or a tablet's size: LIVE stays"); A.stop(); pump(0.05); }
      { // BY ITSELF: whose, how, how often; each one Undo
        using By = euclid::ByItself; fresh(3); open(); auto self = [&]{ String o; for (int i = 0; i < 4; i++){ const auto& s = A.view.self[(size_t)i]; o << "HNR"[s.how] << s.every << (s.chance < 100 ? "/" + String(s.chance) : String()) << " "; } return o.trim(); }; auto seg = [&](rows::SegRow& q, int k){ tap(q, q.chip(k).getCentre()); pump(0.04); };
        String no, all; const auto first = self(); int steps = 0; auto does = [&](const char* what, std::function<void()> f, const String& to){ const int u = A.undoDepth(); f(); pump(0.03); steps++; if (self() != to || A.undoDepth() != u + 1) no << " " << what << " (" << self() << ")"; }; while (A.undoDepth() > 20) A.undo(); fresh(3); open();
        tap(G, mid(G.name(2))); pump(0.05); does("RANDOM", [&]{ seg(*P.how, 2); }, "H2 H2 R2 H2"); does("EVERY 4", [&]{ seg(*P.every, 2); }, "H2 H2 R4 H2"); for (const char* to : { "H2 H2 R4/90 H2", "H2 H2 R4/80 H2" }) does("CHANCE -", [&]{ key(P.chance->key(false)); }, to); const String tag = LiveView::goes(A.view.self[2]);
        tap(G, mid(G.name(0))); pump(0.05); const bool other = G.who() == 0 && P.how->value() == 0 && P.chance->isVisible(); tap(G, mid(G.name(0))); pump(0.05); const bool shut = G.who() == LiveView::NOBODY; tap(G, mid(G.all())); pump(0.05); const bool differ = P.how->value() < 0 && P.every->value() < 0; does("ALL NEXT", [&]{ seg(*P.how, 1); }, "N2 N2 N4/80 N2"); const bool lit = P.how->value() == 1 && P.every->value() < 0; does("ALL 1 BAR", [&]{ seg(*P.every, 0); }, "N1 N1 N1/80 N1"); does("ALL CHANCE +", [&]{ key(P.chance->key(true)); }, "N1 N1 N1 N1");
        for (int k = 0; k < steps; k++) A.undo(); pump(0.05); check(no.isEmpty() && tag == "? 4 80%" && other && shut && differ && lit && self() == first, "BY ITSELF for one ring, another, none, all of them (they differ: none is lit); each touch one Undo" + (no.isEmpty() ? String() : ": NOT" + no) + " (" + tag + ", " + String((int)other) + String((int)shut) + String((int)differ) + String((int)lit) + ")");
        // it goes, a bar at a time, seen a beat before; a silent one stays silent
        fresh(3, 240); A.edit([](Engine& E, Sound&){ E.setSelf(1, { By::NEXT, 1, 100 }); E.setSelf(2, { By::NEXT, 1, 100 }); }); A.quiet([](std::vector<euclid::Ring>& r){ r[2].mute = true; }); open(); tap(sc.top.play, { 10, 10 }); String way, seen; double before = 0; for (int k = 0; k < 6; k++){ const String was = mix(); double at = -1; const double t = until([&]{ if (at < 0 && wants() != "----"){ at = 0; seen << wants()[1]; } else if (at >= 0) at += 0.02; return mix() != was; }, 2.5); if (t < 0) break; before = jmax(before, at); way << mix() << " "; }
        check(way == "AB.A AC.A AA.A AB.A AC.A AA.A " && seen == "BCABCA" && before > 0.15 && before < 0.4, "NEXT, every bar: " + way.trim() + ", a white line there " + String(before, 2) + " s before; the silent one stays silent"); }
      { // SCATTER and TOGETHER
        fresh(1); open(); key(*P.dice); const bool one = mix() == "AAAA" && sc.hint.isVisible() && sc.hint.text.startsWith("There's only part A so far"); fresh(4); open(); tap(G, mid(G.block(0, 1))); pump(0.03); const int u = A.undoDepth(); int away = 0, runs = 0, still = 0; std::set<String> ways; for (int k = 0; k < 20; k++){ const String was = mix(); key(*P.dice); const String now = mix(); runs++; still += now[1] == '.'; for (int i : { 0, 2, 3 }) away += now[i] != was[i]; ways.insert(now); }
        const bool none = A.undoDepth() == u; tap(sc.top.play, { 10, 10 }); pump(0.1); const String was = mix(); key(*P.dice); const String w = wants(); const bool waits = mix() == was && w[1] == '-' && w[0] != '-' && w[2] != '-' && w[3] != '-'; until([&]{ return wants() == "----"; }, 2); const bool there = mix()[0] == w[0] && mix()[2] == w[2]; check(one && away == 60 && still == 20 && ways.size() > 5 && none && waits && there, "RANDOM: every ring that plays goes somewhere else, on the bar; the silent one doesn't; with one part, it says so (" + String(away) + ", " + String((int)ways.size()) + " ways)");
        A.edit([](Engine& E, Sound&){ E.setSelf(3, { euclid::ByItself::RANDOM, 1, 100 }); }); const int d = A.undoDepth(); key(*P.home); until([&]{ return mix() == "AAAA"; }, 2); pump(0.1); const bool home = mix() == "AAAA" && A.view.self[3].how == euclid::ByItself::HAND && P.home->text == "TOGETHER A" && !A.view.mixed; const bool step = A.undoDepth() == d + 1; tap(sc.top.undo, { 10, 10 }); pump(0.03); const bool back = A.view.self[3].how == euclid::ByItself::RANDOM; key(*P.home); A.stop(); pump(0.05); const int d2 = A.undoDepth(); tap(G, mid(G.block(2, 2))); key(*P.home); check(home && step && back && A.undoDepth() == d2 && mix() == "AAAA", "TOGETHER A: all of them home, and by hand; one Undo has what went by itself again, and without any there's nothing to undo (" + String((int)home) + String((int)step) + String((int)back) + ")"); }
      { // no click: a long note goes on when its ring goes to another block, and back home
        fresh(2, 240); A.edit([](Engine& E, Sound& Z){ for (int i = 0; i < 4; i++) E.rings[(size_t)i].mute = i != 3; auto& r = Z.rings[3]; r.hasSyn = true; r.syn = euclid::SynthSettings(); r.syn.k = "plaits"; r.vol = 1; r.dly = r.rev = 0; }); A.newPart(); A.goPart(0); A.setLaunchOn(0); open(); float usual = 0, worst = 0; for (const bool go : { false, true }){ A.renderOffline(1.0); if (A.playing()) A.toggle(); A.goPart(0); A.toggle(); std::vector<float> x; for (int k = 0; k < 24; k++){ if (go) A.launch(3, k % 3); A.renderOffline(0.21, &x); } A.stop(); float& to = go ? worst : usual; for (size_t i = 2; i < x.size(); i++) to = jmax(to, std::abs(x[i] - 2 * x[i - 1] + x[i - 2])); }
        check(usual > 1e-5f && worst < usual * 1.6f, "launched on the beat, twenty-four times, in the middle of its notes: nothing sharper than the notes themselves (" + String(worst, 5) + ", " + String(usual, 5) + ")"); }
      { // FILL held, and CAPTURE: what was played is the song, and it plays from the start
        fresh(1); A.toggle(); A.toggle(); pump(0.05); open(); const auto s0 = rows(); key(*P.keep); const bool none = rows() == s0 && sc.liveUp() && sc.hint.isVisible() && sc.hint.text.startsWith("Play a few bars first"); 
        fresh(3); while (A.undoDepth() > 20) A.undo(); fresh(3); open(); const String before = rows(); const int u = A.undoDepth(); tap(sc.top.play, { 10, 10 }); auto bars = [&](int n){ until([&]{ return A.view.playedBars >= n; }, 4); }; bars(1); tap(G, mid(G.block(1, 0))); bars(2); tap(G, mid(G.block(2, 1))); tap(G, mid(G.block(0, 3))); bars(4); const auto f = P.fill->getLocalBounds().getCentre().toFloat(); pump(0.9); P.fill->mouseDown(ev(*P.fill, f, f)); pump(0.05); const bool fill = A.view.fill && P.fill->active; bars(5); P.fill->mouseUp(ev(*P.fill, f, f)); tap(G, mid(G.head(1))); pump(0.05); const bool off = !A.view.fill; bars(7); const int n = A.view.playedBars; tap(sc.side, mid(sc.side.chip(0))); pump(0.02); key(*P.keep); pump(0.03);
        const auto r = A.piece().rows; int all = 0; for (auto& w : r) all += w.b * w.times; const bool said = sc.hint.isVisible() && sc.hint.text.startsWith(String(all) + " bars, just as you played them. Undo"), there = !sc.liveUp() && sc.song.isVisible() && A.playing(); const double t = until([&]{ return A.view.pieceOn && A.view.pieceRow == 0; }, 2); const int depth = A.undoDepth() - u; bool own = false; for (int k = 0; k < (int)r.size(); k++) for (int i = 0; i < 4; i++) if (r[(size_t)k].on[(size_t)i] == 1){ own = true; } A.stop(); pump(0.05); tap(sc.top.undo, { 10, 10 }); pump(0.05); check(none && fill && off && n >= 7 && all == n && said && there && t >= 0 && own && depth == 1 && rows() == before, "seven bars of launching, FILL and a letter, kept: " + String(all) + " bars in " + String((int)r.size()) + " sections, played from the start at once; one Undo has the song from before (" + sc.hint.text + " " + String((int)none) + String((int)fill) + String((int)off) + String((int)said) + String((int)there) + String((int)own) + String(depth) + ")"); }
      { // BY ITSELF open, then SONG and back: it's closed, and the keys under the glass know
        fresh(2); open(); tap(G, mid(G.name(1))); pump(0.05); const bool on = G.who() == 1 && P.how->isVisible() && P.how->value() == 0; tap(sc.side, mid(sc.side.chip(1))); pump(0.05); tap(sc.side, mid(sc.side.chip(0))); pump(0.05); const bool shut = sc.liveUp() && G.who() == LiveView::NOBODY && !P.how->isVisible(); tap(G, mid(G.name(1))); pump(0.05); const bool again = P.how->isVisible() && P.how->value() == 0; sc.back(); pump(0.03);
        check(on && shut && again, "BY ITSELF left open, SONG and back to LIVE: closed, its keys too (" + String((int)on) + String((int)shut) + String((int)again) + ")"); }
      { // RINGS and GRID: a ring on another part's block says whose, beside its name; the lit letter brings them all home; and the song ring is where the song is, also after a jump
        fresh(3); A.stop(); sc.openSong(false); pump(0.6); auto& R = sc.rings; auto pic = [&](int i){ for (int k = 0; k < 30; k++){ pump(0.02); sc.frame(); } R.settle(); sc.frame(); R.settle(); auto r = (R.zoom() == 2 ? R.rollHead(eui::RingsView::Name) : R.rowHead(eui::RingsView::Name)).getSmallestIntegerContainer(); ignoreUnused(i); return r.isEmpty() ? Image() : R.createComponentSnapshot(r.withTrimmedLeft(30), true, 2); };
        auto same = [](const Image& a, const Image& b){ if (a.getBounds() != b.getBounds() || !a.isValid()) return false; for (int y = 0; y < a.getHeight(); y++) for (int x = 0; x < a.getWidth(); x++) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return false; return true; };
        String no; for (int z : { 1, 2 }){ R.setZoom(z); A.sel = 2; A.refresh(); if (z == 1) R.openRow(true); const Image home = pic(2); A.launch(2, 2); A.refresh(); const Image away = pic(2); const auto& I = R.info; const bool says = I.size() > 3 && I[2].block == "C" && I[0].block.isEmpty() && I[1].block.isEmpty(); tap(sc.letters, mid(sc.letters.letter(A.view.part))); pump(0.05); const bool back = !A.view.mixed && A.view.on[2] == A.view.part; const Image again = pic(2); if (const char* d = std::getenv("PICS")) for (auto& [m, nm] : { std::pair<const Image&, const char*>{ home, "home" }, { away, "away" }, { again, "again" } }){ const File f = File(String(d)).getChildFile(String(nm) + String(z) + ".png"); f.deleteFile(); FileOutputStream os(f); PNGImageFormat().writeImageToStream(m, os); } if (!says || !back || !home.isValid() || same(home, away) || !same(home, again)) no << " zoom " << z << " " << (int)says << (int)back << (int)home.isValid() << (int)same(home, away) << (int)same(home, again); }
        R.setZoom(3); A.sel = 2; A.launch(2, 2); pump(0.3); const String in = sc.top.dots.name; A.launch(2, A.view.part); pump(0.1); if (in != "HAT" + String(CharPointer_UTF8(" \xc2\xb7 ")) + "C" || sc.top.dots.name != "HAT") no << " inside: " << in << ", " << sc.top.dots.name;
        R.setZoom(0); check(no.isEmpty(), "a ring open in GRID, its piano roll or itself: whose block it plays, beside its name, and gone when the lit letter brings it home" + no); }
      { // a tile or a pull only being heard, and its ring goes to another block by itself: nothing's kept without asking, nothing's lost, and its sound is as it was
        String no; for (int how = 0; how < 3; how++){ fresh(2, 240); A.goPart(1); A.edit([](Engine& E, Sound&){ E.rings[0].k = 7; E.ringChanged(0); }); A.goPart(0); const auto a = ring(0); double pitch = 0; A.read([&](const Engine&, const Sound& Z){ pitch = Z.rings[0].pitch; }); if (!A.playing()) A.toggle(); pump(0.1); const int u = A.undoDepth();
          A.beginPreview(0); A.hearEdit([](Engine& E, Sound& Z){ E.rings[0].k = 2; Z.rings[0].pitch += 7; }); pump(0.1); const bool heard = A.previewing() && ring(0).k == 2; A.edit([how](Engine& E, Sound&){ if (how == 2) E.goPart(1, true); else E.launch(0, 1, true); }, false, false); const bool went = until([&]{ return ring(0).k == 7; }, 3) >= 0; const bool over = !A.previewing(); const bool kept = how == 0 ? A.keepPreview() : (A.cancelPreview(), false); pump(0.1);
          int ka = -1, kb = -1; double now = 0; A.read([&](const Engine& E, const Sound& Z){ ka = E.partRing(0, 0).k; kb = E.partRing(1, 0).k; now = Z.rings[0].pitch; }); if (!heard || !went || !over || kept || ka != a.k || kb != 7 || ring(0).k != 7 || now != pitch || A.undoDepth() != u) no << " " << how << " (" << (int)heard << (int)went << (int)over << (int)kept << ", " << ka << " " << kb << " " << ring(0).k << ", " << now - pitch << ", " << A.undoDepth() - u << ")"; }
        fresh(2, 240); A.edit([](Engine& E, Sound&){ E.evolving = true; }, false); A.beginPreview(0); auto t = ring(0); t.k = 9; A.hear(t); const bool ok1 = A.keepPreview(); A.launch(0, 1); int ka = -1; A.read([&](const Engine& E, const Sound&){ ka = E.partRing(0, 0).k; }); if (!ok1 || ka != 9) no << " Evolve on: " << ka; A.edit([](Engine& E, Sound&){ E.evolving = false; }, false);
        check(no.isEmpty(), "a tile being heard while its ring goes to another block, or a whole part lands: neither block has it, the sound comes back, no Undo; kept with Evolve on, the block has it" + no); }
      { // slid to the last parts: it stays there when a part lands, and another pattern begins at the first
        fresh(1); while (A.view.parts < 16) A.newPart(); A.goPart(12); open(); const float y = 25; for (int k = 0; k < 30; k++){ dragPath(G, { { (float)G.getWidth() - 70, y }, { (float)G.getWidth() - 110, y }, { 70, y } }, 0); pump(0.02); } const float far = G.slid(); if (!A.playing()) A.toggle(); pump(0.1); A.goPart(14); until([&]{ return A.view.part == 14; }, 3); pump(0.2); const float then = G.slid(); A.stop(); A.loadPreset("Start"); pump(0.1);
        check(far > 100 && then == far && G.slid() == 0, "LIVE slid to its last parts stays there when one of them lands (" + String((int)far) + ", " + String((int)then) + ", another pattern " + String((int)G.slid()) + ")"); }
      fresh(1);
    }
    if (part.isEmpty() || part == "roads"){   // SONG: how many times, where a section goes then, and how often it does
      using Sec = euclid::Section; auto& G = sc.song; auto& P = sc.songKeys; auto mid = [](Rectangle<int> r){ return r.getCentre().toFloat(); }; auto key = [&](HwKey& k){ tap(k, { 10, 10 }); pump(0.04); };
      auto rows = [&]{ String o; for (auto& w : A.piece().rows){ o << blocks::letter(w.p) << w.b; if (w.times > 1) o << "x" << w.times; if (w.then) o << "nsrge"[w.then]; if (w.then == Sec::GO_TO) o << w.to + 1; if (w.chance < 100) o << ":" << w.chance; for (int r = 0; r < 8; r++) if (const int q = w.on[(size_t)r]; q != Sec::OWN) o << "/" << r + 1 << (q == Sec::ANY ? String("?") : blocks::letter(q)); if (w.m >= 0) o << "m" << w.m; o << " "; } return o.trim(); };
      auto until = [&](std::function<bool()> f, double most){ double t = 0; while (!f() && t < most){ pump(0.02); t += 0.02; } return f() ? t : -1; };
      auto open = [&]{ if (!sc.songUp()) tap(sc.top.zRing, { 10, 10 }); if (sc.liveUp()) tap(sc.side, mid(sc.side.chip(1))); pump(0.05); return sc.songUp() && !sc.liveUp() && G.isVisible(); };
      auto fresh = [&](int parts, double bpm = 180){ if (A.playing()) A.toggle(); if (sc.songUp()) sc.openSong(false); A.setSong({}); A.loadPreset("Start"); A.edit([bpm](Engine& E, Sound&){ E.bpm = bpm; }, false); for (int k = 1; k < parts; k++) A.newPart(); A.goPart(0); pump(0.05); };
      auto put = [&](int s, std::function<void(Sec&)> f){ auto r = A.piece().rows; if (s < (int)r.size()){ f(r[(size_t)s]); A.setSection(s, r[(size_t)s], false); } }; auto then = [&](int k){ tap(P.then, mid(P.then.chip(k))); pump(0.04); };
      while (A.canUndo()) A.undo(); v.setSize(411, 891); v.resized();
      { // each touch one Undo; GO TO asks where, and never mind
        fresh(3); open(); G.pick(1); A.refresh(); String no; auto does = [&](const char* what, std::function<void()> f, const String& to){ const String was = rows(); const int u = A.undoDepth(); f(); pump(0.03); const String now = rows(); const int n = A.undoDepth() - u; if (n > 0) A.undo(); pump(0.03); if (now != to || n != (to == was ? 0 : 1) || rows() != was) no << " " << what << " (" << now << ", " << n << ")"; };
        does("TIMES +", [&]{ key(P.times->key(true)); }, "A8 B8x2 C8"); does("TIMES -", [&]{ key(P.times->key(false)); }, "A8 B8 C8"); does("STAY", [&]{ then(1); }, "A8 B8s C8"); does("RANDOM", [&]{ then(2); }, "A8 B8r C8"); does("END", [&]{ then(4); }, "A8 B8e C8"); put(1, [](Sec& w){ w.then = Sec::STAY; }); pump(0.03); does("CHANCE -", [&]{ key(P.chance->key(false)); }, "A8 B8s:90 C8"); does("NEXT", [&]{ then(0); }, "A8 B8 C8");
        const String was = rows(); const int u = A.undoDepth(); then(3); const bool asks = G.aiming() && sc.hint.isVisible() && sc.hint.text.startsWith("Tap the top of the part it goes to") && P.then.lit() == 3 && P.then.word(3) == "GO TO" && rows() == was; tap(G, mid(G.head(0))); pump(0.04); const bool there = !sc.hint.isVisible() && rows() == "A8 B8g1 C8" && P.then.word(3) == "TO A" && P.then.lit() == 3 && G.picked == 1 && !G.aiming() && A.undoDepth() == u + 1; A.undo(); pump(0.04);
        String mind; auto never = [&](const char* what, std::function<void()> f){ then(3); if (!G.aiming()) mind << " it doesn't ask"; f(); pump(0.04); if (G.aiming() || rows() != was || !sc.songUp()) mind << " " << what << " (" << rows() << ")"; }; never("Back", [&]{ sc.back(); }); never("GO TO again", [&]{ then(3); }); never("a block", [&]{ tap(G, mid(G.block(1, 1))); }); never("the other side", [&]{ tap(sc.side, mid(sc.side.chip(0))); pump(0.02); open(); }); G.pick(1); never("+", [&]{ tap(G, mid(G.plus())); });
        then(3); key(P.bars->key(true)); const bool other = !G.aiming() && rows() == "A8 B12s C8"; A.undo(); then(3); then(1); const bool same = !G.aiming() && rows() == was; pump(0.04); check(no.isEmpty() && asks && there && mind.isEmpty() && other && same, "TIMES, THEN and CHANCE, each touch one Undo; GO TO asks for a header, then says TO A; Back, another key or a block: never mind" + (no + mind).trim() + " (" + String((int)asks) + String((int)there) + String((int)other) + String((int)same) + ")");
        fresh(1); open(); const String one = rows(); then(3); check(rows() == one && !G.aiming() && sc.hint.isVisible() && sc.hint.text.startsWith("There's only one section"), "GO TO with one section: it says so"); }
      { // what it says, and how long it is
        fresh(3); open(); put(0, [](Sec& w){ w.b = 2; w.times = 2; w.k = 3; }); put(1, [](Sec& w){ w.b = 1; w.times = 3; }); put(2, [](Sec& w){ w.b = 1; }); pump(0.04); const String x = String::charToString((juce_wchar)0xd7); const bool tops = G.top(0) == "2" + x + "2 +3" && G.top(1) == "1" + x + "3" && G.top(2) == "1"; const bool eight = A.view.pieceBars == 8; int len = 0; auto length = [&]{ A.read([&](const Engine& E, const Sound&){ len = E.pieceLength(); }); return len; }; const bool fixed = length() == 8; put(1, [](Sec& w){ w.then = Sec::RANDOM; w.chance = 50; }); const bool open2 = length() == -1; put(1, [](Sec& w){ w.then = Sec::NEXT; w.chance = 100; });
        G.pick(0); tap(sc.top.play, { 10, 10 }); String way; int last = -1; double early = 9; for (double t = 0; t < 12; t += 0.02){ pump(0.02); if (A.view.pieceRow < 0) continue; const int at = A.view.pieceRow * 10 + A.view.pieceTime; if (at != last){ way << G.top(A.view.pieceRow) << " "; last = at; } if (A.view.pieceRow == 0 && G.comes() == 1) early = jmin(early, A.view.pieceAt / 16 + A.view.pieceTime * 2); if (way.endsWith("1 1/2 +3 ")) break; } A.stop(); pump(0.05);
        check(tops && eight && fixed && open2 && way == "1/2 +3 2/2 +3 1/3 2/3 3/3 1 1/2 +3 " && early > 2.8 && early < 3.3, "its header: bars, times and key; which time it is while it plays, and what comes next blinks one bar before: " + way.trim() + " (from bar " + String(early, 1) + "); with a chance it has no length (" + String((int)tops) + String((int)eight) + String((int)fixed) + String((int)open2) + ")"); }
      { // it goes there: TO, STAY, RANDOM, END; tapped, another one instead
        auto ways = [&](int from, int n){ G.pick(from); A.refresh(); tap(sc.top.play, { 10, 10 }); String o; int last = -1, bar = -1; for (double t = 0; t < 20 && o.length() < n && (A.playing() || t < 1); t += 0.02){ pump(0.02); const int s = A.view.pieceRow, b = A.view.pieceBar + 100 * s; if (s >= 0 && (b != bar || s != last) && A.view.pieceBar == 0){ o << blocks::letter(A.piece().rows[(size_t)s].p); } last = s; bar = b; } const bool on = A.playing(); A.stop(); pump(0.05); return o + (on ? "" : "!"); };
        fresh(4, 240); open(); for (int k = 0; k < 4; k++) put(k, [](Sec& w){ w.b = 1; }); put(2, [](Sec& w){ w.then = Sec::GO_TO; w.to = 0; }); pump(0.03); const String go = ways(0, 7); put(2, [](Sec& w){ w.then = Sec::END; w.to = -1; }); const String end = ways(1, 7); put(0, [](Sec& w){ w.then = Sec::RANDOM; }); put(1, [](Sec& w){ w.then = Sec::RANDOM; }); put(2, [](Sec& w){ w.then = Sec::RANDOM; }); put(3, [](Sec& w){ w.then = Sec::RANDOM; }); const String ran = ways(0, 12); bool twice = false; for (int k = 1; k < ran.length(); k++) twice = twice || ran[k] == ran[k - 1];
        for (int k = 0; k < 4; k++) put(k, [](Sec& w){ w.then = Sec::NEXT; }); put(0, [](Sec& w){ w.then = Sec::STAY; }); G.pick(0); tap(sc.top.play, { 10, 10 }); pump(5); const bool stays = A.view.pieceRow == 0; tap(G, mid(G.head(3))); pump(0.03); tap(G, mid(G.head(3))); pump(0.05); const bool asked = G.comes() == 3; until([&]{ return A.view.pieceRow == 3; }, 1.5); const bool there = A.view.pieceRow == 3; A.stop(); pump(0.05);
        check(go == "ABCABCA" && end == "BC!" && !twice && ran.length() == 12 && stays && asked && there, "GO TO goes there, END stops, RANDOM never the same twice, STAY until another is tapped twice (" + go + " " + end + " " + ran + " " + String((int)stays) + String((int)asked) + String((int)there) + ")"); }
      { // the roads on the glass: a line, a mark and a per cent never over another one; sixty songs, any roads
        String no; int all = 0, lines = 0, marked = 0; Random dice(5); double slow = 0; for (int k = 0; k < 60 && no.length() < 300; k++){ v.setSize(k % 3 == 0 ? 360 : k % 3 == 1 ? 411 : 891, k % 3 == 0 ? 740 : k % 3 == 1 ? 891 : 411); v.resized(); if (k % 12 == 0){ fresh(5); open(); } const int n = k < 50 ? 2 + dice.nextInt(12) : 64; while ((int)A.piece().rows.size() < n) A.addSection((int)A.piece().rows.size(), Sec{ dice.nextInt(5), 1 + dice.nextInt(16) }); while ((int)A.piece().rows.size() > n) A.deleteSection(0);
          for (int s = 0; s < n; s++) put(s, [&](Sec& w){ w.then = dice.nextInt(3) ? dice.nextInt(5) : 0; w.chance = dice.nextBool() ? 100 : 10 + 10 * dice.nextInt(9); w.to = w.then == Sec::GO_TO ? dice.nextInt(n) : -1; w.times = 1 + dice.nextInt(3); }); open(); pump(0.04); const auto t0 = Time::getMillisecondCounterHiRes(); { Image img(Image::ARGB, G.getWidth(), G.getHeight(), true); Graphics g(img); G.paintEntireComponent(g, true); } slow = jmax(slow, Time::getMillisecondCounterHiRes() - t0);
          const auto& R2 = G.roads(); int want = 0; for (auto& w : A.piece().rows) want += w.then != Sec::NEXT; if ((int)R2.size() != want) no << " " << (int)R2.size() << " of " << want; const float yTop = (float)G.TOP; if (G.block(0, 0).getY() < G.TOP + G.roadsH() - 1 && G.block(0, 0).getY() >= G.TOP) no << " over the rows"; if (G.roadsH() > 5 * G.LANE + 4) no << " too deep";
          for (auto& a : R2){ all++; lines += a.line; const auto b = G.beside(a); if (!b.isEmpty()){ marked++; if (b.getY() < yTop - 1 || b.getBottom() > yTop + (float)G.roadsH() + 1) no << " a mark outside"; }
            for (auto& o : R2) if (&a != &o){ if (a.line && o.line && a.lane == o.lane && jmax(a.from, a.to) >= jmin(o.from, o.to) && jmax(o.from, o.to) >= jmin(a.from, a.to)) no << " two lines in one lane"; const auto c = G.beside(o); if (!b.isEmpty() && !c.isEmpty() && b.reduced(1).intersects(c)) no << " two marks";
              if (o.line && !a.line){ const auto e = G.ends(o); const float y = yTop + 2 + (float)(o.lane * G.LANE) + G.LANE * 0.5f; if (b.intersects(Rectangle<float>::leftTopRightBottom(jmin(e.x, e.y), y - 0.5f, jmax(e.x, e.y), y + 0.5f))) no << " a line through a mark"; for (float x : { e.x, e.y }) if (b.reduced(1).intersects(Rectangle<float>::leftTopRightBottom(x - 0.5f, yTop, x + 0.5f, y))) no << " a line's end through a mark"; } } } }
        check(no.isEmpty() && all > 400 && lines > 60, "roads: " + String(all) + " on sixty songs of up to sixty-four sections, " + String(lines) + " lines, " + String(marked) + " marks and per cents, none over another" + no.substring(0, 300) + " (" + String(slow, 1) + " ms the slowest)"); v.setSize(411, 891); v.resized(); }
      { // a block of its own: held, its letters come; a short tap takes it out, as ever
        while (A.undoDepth() > 5) A.undo(); fresh(3); open(); String no; const auto b = mid(G.block(1, 2)); auto hold = [&](int s, int r){ const auto q = mid(G.block(s, r)); G.mouseDown(ev(G, q, q)); G.inHand(); G.mouseUp(ev(G, q, q)); pump(0.04); }; auto& C = sc.letters; const String was = rows(); hold(1, 2); const bool up = C.whose() && !sc.side.isVisible() && C.lit() == 1 && G.picked == 1 && G.ownS() == 1 && G.ownR() == 2 && rows() == was && tidy();
        auto does = [&](const char* what, std::function<void()> f, const String& to){ const int u = A.undoDepth(); f(); pump(0.03); if (rows() != to || A.undoDepth() != u + (to == was ? 0 : 1)) no << " " << what << " (" << rows() << ")"; }; does("C", [&]{ tap(C, mid(C.letter(2))); }, "A8 B8/3C C8"); const bool lit = C.lit() == 2; does("?", [&]{ tap(C, mid(C.plus())); }, "A8 B8/3? C8"); const bool any = C.lit() == PartStrip::ANY && G.marks(1, 2).empty(); does("A", [&]{ tap(C, mid(C.letter(0))); }, "A8 B8/3A C8"); const bool marks = !G.marks(1, 2).empty() && G.marks(1, 2).size() == G.marks(0, 2).size(); A.undo(); A.undo(); A.undo(); pump(0.03); const bool back = rows() == was && C.lit() == 1; does("B", [&]{ tap(C, mid(C.letter(1))); }, was);
        tap(C, mid(C.done())); pump(0.03); const bool done = !C.whose() && sc.side.isVisible() && C.lit() == 1 && tidy(); hold(0, 0); const bool other = C.whose() && G.picked == 0; sc.back(); pump(0.03); const bool out = !C.whose() && sc.songUp(); hold(0, 0); tap(G, mid(G.head(2))); pump(0.03); const bool head = !C.whose() && G.picked == 2; hold(1, 1); tap(sc.top.zRings, { 10, 10 }); pump(0.2); const bool left = !C.whose() && C.isVisible() && !C.picks(); open(); const bool again = !C.whose();
        G.mouseDown(ev(G, b, b)); pump(0.02); const bool wait = rows() == was; G.mouseUp(ev(G, b, b)); pump(0.03); const bool tapped = rows() == "A8 B8m4 C8"; hold(1, 2); tap(C, mid(C.letter(2))); pump(0.03); const String woken = rows(); A.undo(); A.undo(); pump(0.03);
        check(no.isEmpty() && up && lit && any && marks && back && done && other && out && head && left && again && wait && tapped && woken == "A8 B8/3C C8", "a block held: its letters, ? and DONE under the glass, each touch one Undo; DONE, Back, a header or RINGS: gone; a short tap takes it out when the finger leaves; a silent one given a letter is heard" + no + " (" + String((int)up) + String((int)lit) + String((int)any) + String((int)marks) + String((int)back) + String((int)done) + String((int)other) + String((int)out) + String((int)head) + String((int)left) + String((int)again) + String((int)wait) + String((int)tapped) + " " + woken + ")");
        for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 740, 360 }, { 834, 1194 }, { 1194, 834 } }){ v.setSize(w, h); v.resized(); fresh(1); while (A.view.rings.size() < 8) A.addRing(); for (int i = 0; i < 8; i++) A.renameRing(i, "MMMMMMWWWWWW"); while (A.view.parts < 16) A.newPart(); if (w < h || h < 600) open(); else { tap(sc.top.zSong, { 10, 10 }); if (sc.liveUp()) tap(sc.side, mid(sc.side.chip(1))); pump(0.05); } hold(G.picked, 0); if (!C.whose() || !tidy() || !C.getLocalBounds().contains(C.done()) || C.done().getWidth() < 44 || C.plus().getWidth() < 44 || C.plus().intersects(C.done()) || C.letter(G.picked).getX() < C.x0() - 1 || C.letter(G.picked).getRight() > C.plus().getX()) no << " " << w << "x" << h; sc.back(); sc.back(); }
        v.setSize(411, 891); v.resized(); check(no.isEmpty(), "a block's letters with sixteen parts and long names, on every size: the lit one, ? and DONE in sight, nothing over anything" + no);
        fresh(3, 240); open(); for (int k = 0; k < 3; k++) put(k, [](Sec& w){ w.b = 1; w.times = 2; }); put(1, [](Sec& w){ w.on[0] = 2; w.on[3] = Sec::ANY; }); G.pick(0); tap(sc.top.play, { 10, 10 }); std::set<int> seen; String heard; bool shown = true; int last = -1; for (double t = 0; t < 24; t += 0.02){ pump(0.02); const int r = A.view.pieceRow; if (r != 1) { last = -1; continue; } if (A.view.pieceTime != last){ last = A.view.pieceTime; if (heard.isEmpty()) for (int i = 0; i < 4; i++) heard << blocks::letter(A.view.on[(size_t)i]); seen.insert(A.view.on[3]); shown = shown && (G.marks(1, 3).size() > 0); } } A.stop(); pump(0.05);
        check(heard.startsWith("CBB") && seen.size() >= 2 && shown, "played: that ring has C's block there, and ? another one now and then, seen on its block (" + heard + ", " + String((int)seen.size()) + ")"); }
      { // a low screen: the panel slides under the finger, and what's under it still works
        v.setSize(740, 360); v.resized(); fresh(3); open(); G.pick(1); A.refresh(); auto& c = P.hand(); auto over = [&](Component& k){ return k.getBounds().getCentre().toFloat(); }; const String was = rows(); const bool can = P.over() > 20 && c.isVisible() && !P.getLocalBounds().contains(P.keep->getBounds()); tap(c, over(*P.bars).withX((float)P.bars->getRight() - 15)); pump(0.04); const String more = rows(); A.undo(); pump(0.03); tap(c, P.then.getPosition().toFloat() + mid(P.then.chip(4))); pump(0.04); const String end = rows(); A.undo(); pump(0.03);
        dragPath(c, { over(P.then), over(P.then).translated(0, -10), over(P.then).translated(0, -150) }, 0); pump(0.04); const bool down = P.slid() == P.over() && rows() == was && P.getLocalBounds().contains(P.keep->getBounds()); tap(c, over(*P.del)); pump(0.04); const String gone = rows(); A.undo(); pump(0.03); const auto f = over(*P.fill); dragPath(c, { f, f.translated(20, 0), P.fill->getPosition().toFloat() + P.fill->chip(3).getCentre() }, 0); pump(0.03); const bool filled = A.piece().rows[1].f == 16; A.undo(); pump(0.03); dragPath(c, { over(*P.del), over(*P.del).translated(0, 12), over(*P.del).translated(0, 200) }, 0); pump(0.03);
        check(can && more == "A8 B12 C8" && end == "A8 B8e C8" && down && gone == "A8 C8" && filled && P.slid() == 0 && rows() == was, "740x360: the panel slides up and down under the finger and changes nothing; a tap and a sideways pull are its rows' (" + more + ", " + end + ", " + gone + ", " + String((int)can) + String((int)down) + String((int)filled) + ")"); v.setSize(411, 891); v.resized(); }
      { // a block that's partly out of sight; and the letters, when the song under them changes
        String no; fresh(3); open(); for (int k = 0; k < 3; k++) put(k, [](Sec& w){ w.b = 64; }); pump(0.1); { const float y = 25, x = (float)G.getWidth() - 40; dragPath(G, { { x, y }, { x - 20, y }, { x - 20 - (float)G.head(0).getWidth() * 0.7f, y } }, 0); pump(0.05); } const auto b = G.block(0, 1); const bool out = b.getCentreX() < SongView::LEFT && b.getRight() > SongView::LEFT + 20; tap(G, { (float)SongView::LEFT + 8, (float)b.getCentreY() }); pump(0.03); if (!out || A.piece().rows[0].m != 2) no << " a block's end (" << (int)out << ", " << A.piece().rows[0].m << ")";
        auto& C = sc.letters; auto hold = [&](int s, int r){ const auto q = mid(G.block(s, r)); G.mouseDown(ev(G, q, q)); G.inHand(); G.mouseUp(ev(G, q, q)); pump(0.04); }; auto shut = [&](const char* what, std::function<void()> f){ fresh(4); open(); hold(1, 0); if (!C.whose() || G.ownS() != 1) no << " " << what << ": no letters"; f(); pump(0.05); if (C.whose() || G.ownS() >= 0 || !sc.songUp()) no << " " << what; };
        shut("DELETE", [&]{ key(*P.del); }); shut("earlier", [&]{ key(*P.earlier); }); shut("Undo", [&]{ A.edit([](Engine& E, Sound&){ E.deleteSection(0); }); }); shut("carried", [&]{ const auto a = mid(G.head(0)); G.mouseDown(ev(G, a, a)); G.inHand(); G.mouseDrag(ev(G, mid(G.head(2)), a)); G.mouseUp(ev(G, mid(G.head(2)), a)); });
        fresh(2, 240); A.toggle(); until([&]{ return A.view.playedBars >= 3; }, 5); A.stop(); pump(0.05); open(); hold(0, 0); const bool up = C.whose(); key(*P.keep); pump(0.05); if (!up || C.whose() || sc.liveUp()) no << " CAPTURE (" << (int)up << (int)C.whose() << ")";
        check(no.isEmpty(), "a block whose middle is out of sight takes a tap like any other; a block's letters go when its section is deleted, carried, or another song is kept" + no); }
      { // GO TO asks while the song plays on; a section taken out from under a finger
        fresh(3, 240); open(); for (int k = 0; k < 3; k++) put(k, [](Sec& w){ w.b = 1; }); G.pick(0); if (!A.playing()) tap(sc.top.play, { 10, 10 }); until([&]{ return A.view.pieceRow == 0 && A.view.pieceOn; }, 2); G.pick(1); then(3); const int from = A.view.part; const bool on = until([&]{ return A.view.part != from; }, 4) >= 0; pump(0.1); const bool asks = G.aiming() && G.picked == 1 && sc.hint.isVisible(); tap(G, mid(G.head(0))); pump(0.05); const bool there = rows().startsWith("A1 B1g1"); A.stop(); pump(0.05);
        fresh(3); open(); G.pick(2); pump(0.3); const auto h = G.head(2); const Point<float> e((float)h.getRight() - 4, 25); G.mouseDown(ev(G, e, e)); A.deleteSection(2); G.mouseDrag(ev(G, e.translated(60, 0), e)); pump(0.05); G.mouseDrag(ev(G, e.translated(90, 0), e)); G.mouseUp(ev(G, e.translated(90, 0), e)); pump(0.03); const bool gone = rows() == "A8 B8"; A.undo(); pump(0.03); const auto q = mid(G.block(2, 0)); G.mouseDown(ev(G, q, q)); A.deleteSection(1); G.mouseUp(ev(G, q, q)); pump(0.03); const bool none = rows() == "A8 C8"; fresh(2); open(); G.pick(1); pump(0.3);
        const auto k = G.head(1); const Point<float> f((float)k.getRight() - 4, 25); G.mouseDown(ev(G, f, f)); G.mouseDrag(ev(G, f.translated(60, 0), f)); G.mouseUp(ev(G, f.translated(60, 0), f)); pump(0.03); const bool pulls = A.piece().rows[1].b > 8;
        check(on && asks && there && gone && none && pulls, "GO TO goes on asking when the song comes to another part; a section deleted under the finger that pulls its edge or taps it: nothing (" + String((int)on) + String((int)asks) + String((int)there) + String((int)gone) + String((int)none) + String((int)pulls) + ", " + rows() + ")"); }
      fresh(1);
    }
    if (part.isEmpty() || part == "blocks"){   // SONG: its blocks, its keys, and what was played kept as the song
      auto& G = sc.song; auto& P = sc.songKeys; auto& C = sc.letters; auto mid = [](Rectangle<int> r){ return r.getCentre().toFloat(); }; auto key = [&](HwKey& k){ tap(k, { 10, 10 }); pump(0.04); };
      auto rows = [&]{ String o; for (auto& w : A.piece().rows) o << String::charToString((juce_wchar)('A' + w.p)) << w.b << (w.m >= 0 ? "/" + String(w.m) : String()) << (w.k ? "k" + String(w.k) : String()) << (w.f ? "f" + String(w.f) : String()) << " "; return o.trim(); };
      auto undos = [&](const String& to, int most){ int n = 0; while (n < most && rows() != to && A.canUndo()){ A.undo(); n++; } pump(0.03); return rows() == to ? n : -1; };   // how many Undos bring that song back
      auto untilRow = [&](std::function<bool()> f, double most){ double t = 0; while (!f() && t < most){ pump(0.02); t += 0.02; } return f(); };
      auto open = [&]{ tap(sc.top.zRing, { 10, 10 }); if (sc.liveUp()) tap(sc.side, sc.side.chip(1).getCentre().toFloat()); pump(0.05); return sc.songUp() && G.isVisible(); }; auto fresh = [&](int parts){ if (A.playing()) A.toggle(); if (sc.songUp()) sc.back(); A.setSong({}); A.loadPreset("Start"); A.edit([](Engine& E, Sound&){ E.bpm = 180; }, false); for (int k = 1; k < parts; k++) A.newPart(); A.goPart(0); pump(0.05); };
      if (A.playing()) A.toggle(); while (A.canUndo()) A.undo();
      double held = 0;
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 412, 915 }, { 393, 852 }, { 384, 832 }, { 360, 740 }, { 891, 411 }, { 740, 360 } }){   // eight rings, sixteen parts, sixty-four sections, on every phone
        v.setSize(w, h); v.resized(); fresh(1); while (A.view.rings.size() < 8) A.addRing(); while (A.view.parts < 16) A.newPart(); pump(0.03); const String at = " (" + String(w) + "x" + String(h) + ")"; String no; if (!open()) no << " didn't open"; if (!tidy()) no << " untidy";
        for (auto* k : { &sc.top.zRings, &sc.top.zMatrix, &sc.top.zRing, &sc.top.menu, &sc.top.undo, &sc.top.play }) if (k->getWidth() < 44) no << " narrow " << k->text; auto slide = [&](int to){ auto& c = P.hand(); for (int k = 0; k < 20 && P.over() > 0 && P.slid() != to; k++){ const float y = (float)P.getHeight() / 2, x = 60, d = (float)jlimit(-90, 90, P.slid() - to), s = d < 0 ? -9.f : 9.f; dragPath(c, { { x, y }, { x, y + s }, { x, y + s + d } }, 0); pump(0.02); } return P.over() == 0 || P.slid() == to; };
        const String before = rows(); String seen; for (const int to : { 0, P.over() }){ if (!slide(to)) no << " the panel doesn't slide to " << to; for (auto* c : P.getChildren()) if (c != &P.hand() && c->isVisible() && c->getHeight() >= 44 && c->getWidth() >= 44 && P.getLocalBounds().contains(c->getBounds()) && !seen.contains("[" + String::toHexString((pointer_sized_int)c) + "]")) seen << "[" << String::toHexString((pointer_sized_int)c) << "]"; }
        if (int n = 0; true){ for (int k = 0; k < seen.length(); k++) n += seen[k] == '['; if (n != 12) no << " only " << n << " of the panel's twelve things whole and in reach"; } if (rows() != before) no << " sliding the panel changed the song"; for (auto* a : P.getChildren()) for (auto* b : P.getChildren()) if (a < b && a != &P.hand() && b != &P.hand() && a->getBounds().intersects(b->getBounds())) no << " its rows over each other"; slide(0); if (sc.legend.isVisible() || sc.bank->isVisible() || sc.deck.isVisible() || R.isVisible() || sc.count.isVisible()) no << " the play keys under it";
        auto end = [&]{ for (int k = 0; k < 40 && G.plus().getRight() > G.getWidth() + 4; k++){ const float x = (float)G.getWidth(); dragPath(G, { { x - 10, 25 }, { x - 40, 25 }, { (float)G.LEFT + 4, 25 } }, 0); pump(0.02); } }; end(); while (G.sections() < 64){ const int n = G.sections(); tap(G, mid(G.plus())); pump(0.25); if (G.sections() != n + 1 || G.picked != n) { no << " + at " << n; break; } } end(); const String full = rows(); tap(G, mid(G.plus())); pump(0.02); if (rows() != full || !sc.hint.text.startsWith("Sixty-four") || !sc.getLocalBounds().contains(sc.hint.getBounds())) no << " a 65th";
        key(*P.copy); if (rows() != full) no << " a copy as the 65th"; pump(0.4); if (!G.getLocalBounds().contains(G.head(63).getCentre())) no << " the last one's out of sight"; const auto h0 = G.head(G.picked); if (h0.getWidth() < 44 || h0.getHeight() < 44 || G.block(0, 0).getHeight() < 44) no << " small blocks";
        { const float y = 25; for (int k = 0; k < 40 && G.slid() > 0; k++){ dragPath(G, { { (float)G.LEFT + 20, y }, { (float)G.LEFT + 60, y }, { (float)G.getWidth() - 10, y } }, 0); pump(0.02); } if (G.slid() != 0 || rows() != full) no << " it doesn't slide back"; }
        if (const auto last = G.block(0, 7); last.getBottom() > G.getHeight()){ dragPath(G, { { 20, (float)G.getHeight() - 20 }, { 20, 90 }, { 20, -200 } }, 0); pump(0.02); } if (G.block(0, 7).getBottom() > G.getHeight()) no << " the last ring's out of reach"; tap(G, mid(G.block(1, 7))); pump(0.02); if (A.piece().rows[1].m != 128) no << " its block";
        Image img(Image::ARGB, G.getWidth() * 2, G.getHeight() * 2, true); { Graphics g(img); g.addTransform(AffineTransform::scale(2)); const double t0 = Time::getMillisecondCounterHiRes(); G.paintEntireComponent(g, true); const double ms = Time::getMillisecondCounterHiRes() - t0; if (ms > 40) no << " slow to draw: " << String(ms, 1) << " ms"; }
        { std::vector<double> took; for (int k = 0; k < 205; k++) A.read([&](const Engine& E, const Sound& Z){ const double t0 = Time::getMillisecondCounterHiRes(); G.pull(E, Z); if (k > 4) took.push_back(Time::getMillisecondCounterHiRes() - t0); }); std::sort(took.begin(), took.end()); std::printf("     (under the sound's lock%s: half of 200 in %.3f ms, nine in ten in %.3f, the longest %.3f)\n", at.toRawUTF8(), took[100], took[180], took.back()); if (took[100] > 0.05) no << " holds the sound up for " << String(took[100], 3) << " ms"; held = jmax(held, took[100]); }
        if (!sc.notBack().contains(G.localAreaToGlobal(G.getLocalBounds().withHeight(G.TOP)))) no << " Back is over its headers";
        if (!tidy()) no << " untidy at the end"; check(no.isEmpty(), "SONG with eight rings, sixteen parts and sixty-four sections: every key and block 44 px, all in reach, nothing over anything" + at + (no.isEmpty() ? String() : ":" + no));
      }
      std::printf("     (read under the sound's lock in %.3f ms, the slowest size)\n", held);
      v.setSize(411, 891); v.resized(); fresh(3); open(); check(rows() == "A8 B8 C8" && G.sections() == 3 && C.lit() == 0, "the parts are its sections already: " + rows());
      { // blocks
        const auto was = rows(); tap(G, mid(G.block(1, 0))); pump(0.03); const bool one = rows() == "A8 B8/1 C8"; tap(G, mid(G.block(1, 0))); pump(0.03); const bool back = rows() == was; A.undo(); A.undo(); pump(0.03);
        const auto a = mid(G.block(0, 1)), b = mid(G.block(2, 1)), c = mid(G.block(2, 3)); dragPath(G, { a, b, c }, 0); pump(0.03); const String slid = rows(); const int n = undos(was, 3); A.quiet([](std::vector<euclid::Ring>& r){ r[2].mute = true; }); A.goPart(0); pump(0.03);
        check(one && back && slid == "A8/2 B8/2 C8/14" && n == 1, "a tap silences a ring just there, another brings it back and the section goes along with its part again; a quick slide over five blocks, one Undo (" + slid + ", " + String(n) + ")");
        fresh(2); A.quiet([](std::vector<euclid::Ring>& r){ r[0].mute = true; }); pump(0.03); open(); const auto silent = rows(); dragPath(G, { mid(G.block(0, 0)), mid(G.block(1, 0)) }, 0); pump(0.03); check(rows() == "A8/0 B8", "started on a silent one, it only wakes (" + silent + " > " + rows() + ")"); }
      { // headers
        fresh(3); open(); const auto was = rows(); tap(G, mid(G.head(1))); pump(0.05); const bool picked = G.picked == 1 && C.lit() == 1; const auto e = G.head(1); const Point<float> r((float)e.getRight() - 6, 25); G.mouseDown(ev(G, r, r)); float off = 0; for (int k = 1; k <= 8; k++){ G.mouseDrag(ev(G, r.translated((float)k * 9, 0), r)); pump(0.02); off = jmax(off, std::abs((float)G.head(1).getRight() - 6 - (r.x + (float)k * 9))); } const int b = A.piece().rows[1].b; G.mouseUp(ev(G, r.translated(72, 0), r)); pump(0.03); const int n = undos(was, 3); check(picked && b > 10 && off < 8 && n == 1, "a header picked, its edge pulled: " + String(b) + " bars, the edge under the finger all the way, one Undo (" + String(off, 1) + " px, " + String(n) + ")");
        const auto h = mid(G.head(0)), t = mid(G.head(2)); G.mouseDown(ev(G, h, h)); G.inHand(); G.mouseDrag(ev(G, h.translated(40, 0), h)); G.mouseDrag(ev(G, mid(G.head(1)), h)); pump(0.02); G.mouseDrag(ev(G, t, h)); pump(0.02); G.mouseUp(ev(G, t, h)); pump(0.03); const String moved = rows(); const int m = undos(was, 3); check(moved == "B8 C8 A8" && G.picked == 2 && m == 1, "a header held and carried to the end: " + moved + ", one Undo");
        tap(G, mid(G.head(0))); dragPath(G, { h, h.translated(30, 0), h.translated(60, 0) }, 0); pump(0.02); check(rows() == was && G.picked == 0, "slid sideways without holding: nothing moves"); G.mouseDown(ev(G, h, h)); Screen::touchesLost(-1); G.mouseUp(ev(G, h, h)); const auto q = mid(G.block(1, 1)); G.mouseDown(ev(G, q, q)); Screen::touchesLost(-1); G.mouseDrag(ev(G, mid(G.block(2, 1)), q)); G.mouseUp(ev(G, mid(G.block(2, 1)), q)); pump(0.02); const bool none = rows() == was; G.mouseDown(ev(G, q, q)); G.mouseDrag(ev(G, mid(G.block(2, 1)), q)); Screen::touchesLost(-1); G.mouseDrag(ev(G, mid(G.block(0, 1)), q)); pump(0.02); check(none && rows() == "A8 B8/2 C8/2", "a finger the system takes: before it left its block nothing's changed; what was painted stays, nothing more"); A.undo(); pump(0.02); }
      { // its keys, each one Undo
        String no; auto does = [&](const char* what, std::function<void()> f, const String& to){ const auto was = rows(); f(); pump(0.03); const auto now = rows(); const int n = undos(was, 3); if (now != to || n != 1) no << " " << what << " (" << now << ", " << n << ")"; }; auto at = [&](int s){ G.pick(s); A.refresh(); }; fresh(3); open(); at(1);
        does("BARS +", [&]{ key(P.bars->key(true)); }, "A8 B12 C8"); does("BARS -", [&]{ key(P.bars->key(false)); }, "A8 B7 C8"); does("KEY +", [&]{ key(P.key->key(true)); }, "A8 B8k1 C8"); does("KEY -", [&]{ key(P.key->key(false)); }, "A8 B8k-1 C8"); does("FILL HALF", [&]{ tap(*P.fill, P.fill->chip(2).getCentre()); }, "A8 B8f8 C8");
        does("earlier", [&]{ key(*P.earlier); }, "B8 A8 C8"); at(1); does("later", [&]{ key(*P.later); }, "A8 C8 B8"); at(1); does("COPY", [&]{ key(*P.copy); }, "A8 B8 B8 C8"); at(1); does("DELETE", [&]{ key(*P.del); }, "A8 C8"); at(1); does("PLAYS C", [&]{ tap(C, mid(C.letter(2))); }, "A8 C8 C8"); at(1);
        does("PLAYS +", [&]{ tap(C, mid(C.plus())); if (A.view.parts != 4 || A.view.part != 0 || !sc.hint.text.startsWith("This section plays D now, a copy of B")) no << " (parts " << A.view.parts << ", " << sc.hint.text << ")"; }, "A8 D8 C8"); if (A.view.parts != 3) no << " D's still there"; at(0); key(*P.earlier); if (rows() != "A8 B8 C8") no << " the first goes no further"; key(*P.loop); const bool once = !A.piece().loop && P.loop->text == "ONCE"; A.undo(); pump(0.03); check(no.isEmpty() && once && A.piece().loop, "BARS, KEY, FILL, its place, COPY, DELETE, PLAYS and LOOP, each one Undo" + (no.isEmpty() ? String() : ": not" + no)); }
      { // played: from the picked one, the line goes along, tapped again it jumps, ONCE stops at the end; drawn only when something changed
        fresh(3); for (int k = 0; k < 3; k++){ auto w = A.piece().rows[(size_t)k]; w.b = k == 1 ? 2 : 1; A.setSection(k, w, false); } A.setPieceLoop(false); open(); tap(G, mid(G.head(1))); pump(0.3); G.drawn = 0; for (double t = 0; t < 2; t += 0.02) pump(0.02); const int idle = G.drawn; const bool noLine = G.playhead() < 0; tap(sc.top.play, { 10, 10 }); pump(0.3); const bool from = A.playing() && A.view.pieceOn && A.view.pieceRow == 1 && G.picked == 1; const float x0 = G.playhead(); G.drawn = 0; pump(0.5); const float x1 = G.playhead(); const int going = G.drawn; const bool in = x0 >= (float)G.head(1).getX() && x1 > x0 + 4 && x1 < (float)G.head(1).getRight();
        const bool next = untilRow([&]{ return A.view.pieceRow == 2; }, 4); pump(0.05); const bool follows = G.picked == 2; const bool ends = untilRow([&]{ return !A.playing(); }, 4); pump(0.05); check(idle == 0 && noLine && from && in && going <= 1 && next && follows && ends && G.playhead() < 0, "PLAY goes from the picked section, the line along it, the picked one follows, ONCE stops at the end; stopped nothing's drawn (" + String(idle) + " times, playing " + String(going) + ")");
        A.setPieceLoop(true); tap(G, mid(G.head(1))); tap(sc.top.play, { 10, 10 }); pump(0.3); tap(G, mid(G.head(0))); pump(0.05); const bool mine = G.picked == 0 && A.view.pieceRow == 1 && A.view.pieceNext < 0; tap(G, mid(G.head(0))); pump(0.05); const bool asked = A.view.pieceNext == 0 && A.view.pieceRow == 1; const bool there = untilRow([&]{ return A.view.pieceRow == 0; }, 1.6); tap(G, mid(G.block(0, 0))); pump(0.05); const bool heard = ring(0).mute; A.undo(); pump(0.05); const bool again = !ring(0).mute;
        check(mine && asked && there && heard && again && A.playing(), "a header picks, tapped again it goes there on the next bar; a block tapped where it plays is heard at once, and undone (" + String((int)mine) + String((int)asked) + String((int)there) + String((int)heard) + String((int)again) + ")"); A.toggle(); pump(0.05);
        fresh(2); tap(sc.top.play, { 10, 10 }); pump(0.2); const bool part = A.playing() && !A.view.pieceOn; A.toggle(); pump(0.05); check(part, "PLAY under RINGS plays the part, as before"); }
      { // CAPTURE WHAT I PLAYED
        fresh(1); A.toggle(); A.toggle(); pump(0.05); open(); const auto was = rows(); key(*P.keep); const bool none = rows() == was && sc.hint.text.startsWith("Play a few bars first") && sc.getLocalBounds().contains(sc.hint.getBounds()); sc.back(); A.toggle(); untilRow([&]{ return A.view.playedBars >= 1; }, 3); A.stop(); pump(0.05); open(); key(*P.keep); const bool one = rows() == was && A.view.playedBars == 1; check(none && one, "nothing played, or one bar: it says what to do, and the song stays (" + String(A.view.playedBars) + ")");
        fresh(3); const String before = rows(); tap(sc.top.play, { 10, 10 }); auto bars = [&](int n){ untilRow([&]{ return A.view.playedBars >= n; }, 4); }; bars(1); A.quiet([](std::vector<euclid::Ring>& r){ r[0].mute = true; }); bars(2); tap(C, mid(C.letter(1))); bars(3); HwKey* fill = nullptr; for (auto* c : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(c)) if (k->text == "FILL") fill = k; pump(0.7); fill->mouseDown(ev(*fill, { 5, 5 }, { 5, 5 })); bars(4); fill->mouseUp(ev(*fill, { 5, 5 }, { 5, 5 })); tap(C, mid(C.letter(2))); bars(6); open(); key(*P.keep); pump(0.05); const auto r = A.piece().rows; const String now = rows(); const bool goes = A.playing() && A.view.pieceOn; A.stop(); pump(0.05); int all = 0; bool fills = false, B = false, Cc = false, hush = false; for (auto& w : r){ all += w.b; fills = fills || w.f; B = B || w.p == 1; Cc = Cc || w.p == 2; hush = hush || w.p == 0; }
        const bool said = sc.hint.text.startsWith(String(all) + " bars, just as you played them") && sc.hint.isVisible(); tap(sc.top.undo, { 10, 10 }); pump(0.03); const bool hushed = !sc.hint.isVisible() && rows() == before; const int n = hushed ? 1 : -1; check(all >= 6 && fills && B && Cc && hush && r.front().p == 0 && goes && said && n == 1 && G.picked == 0, "a run of parts, a mute and FILL, kept as the song while it goes on: " + now + "; one Undo has the one from before (" + String(n) + ")"); }
      { // the marks: every ring that's heard in a section has at least one there, on its block, and its whole turn is drawn, however narrow
        String no; int seen = 0, late = 0; auto names = App::demos(); names.add("Start");
        for (const auto& d : names){
          if (A.playing()) A.toggle(); if (sc.songUp()) sc.back(); v.setSize(411, 891); v.resized(); A.loadPreset(d); A.edit([](Engine& E, Sound&){ E.bpm = 180; }, false); while (A.view.parts < 6) A.newPart(); A.goPart(0); pump(0.05); open(); if (G.head(1).getWidth() > 60) no << " " << d << " isn't narrow";
          std::array<bool, 8> heard{}; for (auto& t : A.view.rings) if (t.mute) A.quiet([](std::vector<euclid::Ring>& r){ for (auto& q : r) q.mute = q.solo = false; }); A.toggle(); std::array<double, 8> last{}; for (int i = 0; i < 8; i++) last[(size_t)i] = R.state().rings[i].lastAt; for (double t = 0; t < 2.7; t += 0.06){ pump(0.06); for (int i = 0; i < R.state().nRings; i++) if (const double at = R.state().rings[i].lastAt; at >= 0 && at != last[(size_t)i]) heard[(size_t)i] = true; } A.stop();   // (-1: not since this pattern was opened)
          pump(0.05);
          for (const int w : { 411, 360 }){ v.setSize(w, w == 411 ? 891 : 740); v.resized(); pump(0.02); for (int i = 0; i < (int)A.view.rings.size(); i++){ const auto m = G.marks(0, i); const auto b = G.block(0, i).toFloat(); if (heard[(size_t)i]){ seen++; if (m.empty()) no << " " << d << " " << A.view.rings[(size_t)i].name; } for (auto& q : m) if (!b.contains(q) || q.getWidth() < 1.4f) no << " " << d << " off its block"; } } }
        v.setSize(411, 891); v.resized(); fresh(3); for (const int n : { 1, 7, 9, 16, 33, 64 }) for (const int at : { 0, n / 2, n - 1 }){ A.edit([n, at](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Grid); auto& t = E.rings[0]; t.n = n; for (int j = 0; j < 64; j++) t.cells[(size_t)j].on = j == at; E.ringChanged(0); }, false); A.newPart(); A.goPart(0); while (A.view.parts > 6) A.deletePart(A.view.parts - 1); open(); A.refresh(); pump(0.02);
          const auto m = G.marks(0, 0); const auto b = G.block(0, 0).toFloat(); if (m.size() != 1 || !b.contains(m[0]) || std::abs((m[0].getX() - b.getX()) / b.getWidth() - (float)at / (float)n) > 0.24f) no << " step " << at + 1 << " of " << n << " (" << (int)m.size() << ")"; else late++; }
        { A.edit([](Engine& E, Sound&){ E.setMode(1, euclid::Mode::Reply); E.rings[1].rp.src = 0; E.rings[1].rp.fx = "rev"; E.ringChanged(1); }, false); pump(0.02); const auto a = G.marks(0, 0), b = G.marks(0, 1); if (a.size() != 1 || b.size() != 1 || std::abs((a[0].getCentreX() + b[0].getCentreX()) / 2 - G.block(0, 0).toFloat().getCentreX()) > 4) no << " an answer"; }
        check(no.isEmpty() && seen > 60 && late == 18, "every ring heard in a section has a mark on its block, narrow too: " + String(seen) + " rings of the demos; and one hit, wherever it is in its turn, is there (" + String(late) + ")" + (no.isEmpty() ? String() : ": NOT" + no)); }
      { // in and out
        fresh(2); R.setZoom(1); sc.resized(); pump(0.2); open(); const bool out = sc.back() && !sc.songUp() && R.isVisible() && playUp() && !sc.back(); open(); tap(sc.top.zMatrix, { 10, 10 }); pump(0.3); const bool grid = !sc.songUp() && R.zoom() == 1 && R.isVisible() && playUp() && tidy(); tap(sc.top.zRings, { 10, 10 }); pump(0.3); open(); v.setSize(891, 411); v.resized(); const bool side = sc.songUp() && G.isVisible() && tidy(); v.setSize(1194, 834); v.resized(); const bool wide = sc.songUp() && G.isVisible() && tidy(); v.setSize(411, 891); v.resized(); pump(0.05); check(out && grid && side && wide, "Back and RINGS and GRID go out of it, turning the phone doesn't, nor a tablet's size (" + String((int)out) + String((int)grid) + String((int)side) + String((int)wide) + ")"); }
      fresh(1); while (A.canUndo()) A.undo(); v.setSize(411, 891); v.resized(); R.setZoom(0); sc.resized(); pump(0.05);
    }
    if (part.isEmpty() || part == "round"){   // the song, a ring round the others; and SONG on a tablet
      using RV = eui::RingsView; auto fresh = [&](int n){ while (A.canUndo()) A.undo(); if (A.playing()) A.toggle(); A.playPiece(false); A.setSong({}); A.loadPreset("Start"); pump(0.05); static const int LEN[6] = { 8, 4, 16, 2, 8, 1 }; if (n > 1){ A.newPart(); while ((int)A.piece().rows.size() < n) A.addSection((int)A.piece().rows.size(), { (int)A.piece().rows.size() % 2, LEN[A.piece().rows.size() % 6], 0, -1, 0 }); } R.setZoom(0); sc.resized(); pump(0.3); R.settle(); };
      auto out = [&]{ return R.ringRadius(0) + RV::SONG_R; };
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 640, 360 }, { 1133, 744 } }){ v.setSize(w, h); v.resized(); const String at = " (" + String(w) + "x" + String(h) + ")"; fresh(1); const bool none = R.song.n == 0 && !R.songUp(); const float before = R.ringRadius(0);
        fresh(2); while ((int)A.view.rings.size() < 8 && A.addRing()) pump(0.02); pump(0.3); R.settle(); const auto o = R.hubCentre(); const float r = out() + 2.5f; const auto f = (sc.count.face() + sc.count.getPosition() - R.getPosition()).toFloat(); float near = 1e6f; for (float a = 0; a < 6.2832f; a += 0.02f){ const auto p = o + Point<float>(std::cos(a), std::sin(a)) * r; near = jmin(near, f.getConstrainedPoint(p).getDistanceFrom(p)); }
        const bool in = R.getLocalBounds().toFloat().reduced(2).contains(Rectangle<float>(2 * r, 2 * r).withCentre(o)), big = R.ringRadius(0) > before * 0.86f; check(none && R.songUp() && R.song.n == 2 && in && near >= 6 && big, "one section: no ring round the others; two: there is, in the glass, " + String(near, 0) + " from - 8 +, the rings hardly smaller" + at); }
      v.setSize(411, 891); v.resized();
      { fresh(9); const auto a = R.songArcs(); int all = 0; for (auto& w : A.piece().rows) all += w.b; bool right = R.song.n == 9 && a[0] == 0 && std::abs(a[9] - 1) < 1e-4f; for (int k = 0; k < 9; k++) right = right && std::abs((a[(size_t)k + 1] - a[(size_t)k]) - (float)A.piece().rows[(size_t)k].b / (float)all) < 0.02f; fresh(64); const auto b = R.songArcs(); float least = 1; for (int k = 0; k < 64; k++) least = jmin(least, b[(size_t)k + 1] - b[(size_t)k]); check(right && R.song.n == 64 && least * 6.2832f * out() >= 4.5f, "an arc a section, as long as it is; sixty-four, and each can be seen (the smallest " + String(least * 6.2832f * out(), 1) + " px)"); }
      { fresh(3); R.setZoom(3); pump(0.2); R.settle(); const bool open = !R.songUp(); R.setZoom(1); pump(0.3); const bool grid = !R.songUp(); R.setZoom(0); pump(0.3); R.settle(); const float r = out(); const auto p = R.hubCentre().translated(r, 0); const String j = A.currentJson(); const int u = A.undoDepth(); check(open && grid && R.songUp(), "not with a ring open, nor in GRID"); juce::ignoreUnused(p, j, u); }
      { fresh(3); A.edit([](Engine& E, Sound&){ E.bpm = 240; E.piece.rows[0].b = 1; E.piece.rows[1].b = 2; }); A.toggle(); pump(0.3); const bool quiet = R.song.at < 0; A.toggle(); A.playPiece(true, 0); if (!A.playing()) A.toggle(); int seen = 0; bool with = true, on = true; float last = -1; int was = 0; for (int q = 0; q < 150; q++){ pump(0.02); if (R.song.at < 0) continue; with = with && R.song.at == A.view.pieceRow; if (R.song.at == was) on = on && R.song.u >= last - 0.02f; else { seen++; was = R.song.at; } last = R.song.u; }
        A.toggle(); pump(0.05); check(quiet && with && on && seen >= 2 && R.song.at < 0, "its dot goes round with the song, section after section; the song not leading, or stopped: no dot"); A.playPiece(false); }
      { // SONG on a tablet
        bool ok = true; String said; for (auto [w, h] : { std::pair<int, int>{ 1133, 744 }, { 900, 640 }, { 1280, 800 } }){ v.setSize(w, h); v.resized(); fresh(3); auto& T = sc.top; const bool keys = T.zSong.isVisible() && T.zSong.text == "SONG" && T.zRing.text == "RING" && !T.zSong.getBounds().intersects(T.zRing.getBounds()) && T.zSong.getRight() < T.classic.getX();
          tap(T.zSong, { 10, 10 }); if (sc.liveUp()) tap(sc.side, sc.side.chip(1).getCentre().toFloat()); pump(0.1); const bool up = sc.songUp() && sc.song.isVisible() && sc.songKeys.isVisible() && !R.isVisible() && !sc.ctx.isVisible() && sc.letters.isVisible() && sc.deck.isVisible() && tidy() && T.zSong.active && !T.zRings.active; const int b0 = A.piece().rows[0].b; sc.song.pick(0); tap(sc.songKeys.bars->key(true), { 10, 10 }); pump(0.05); const bool more = A.piece().rows[0].b > b0; A.undo(); pump(0.05); const bool back = A.piece().rows[0].b == b0;
          const auto c = sc.song.block(1, 0).getCentre().toFloat(); const int m0 = A.piece().rows[1].m; tap(sc.song, c); pump(0.05); const bool hush = A.piece().rows[1].m != m0; A.undo(); pump(0.05); tap(T.play, { 10, 10 }); pump(0.3); const bool leads = A.playing() && A.view.pieceRow >= 0; tap(T.play, { 10, 10 }); pump(0.05); tap(T.zMatrix, { 10, 10 }); pump(0.1); const bool gone = !sc.songUp() && R.isVisible() && R.zoom() == 1 && sc.ctx.isVisible() && !sc.songKeys.isVisible(); tap(T.zSong, { 10, 10 }); pump(0.05); const bool again = sc.songUp() && sc.back() && !sc.songUp() && tidy();
          if (!(keys && up && more && back && hush && leads && gone && again)){ ok = false; said << " " << w << "x" << h << ": " << (int)keys << (int)up << (int)more << (int)back << (int)hush << (int)leads << (int)gone << (int)again; } A.playPiece(false); }
        check(ok, "SONG on a tablet: a key of its own, the blocks and their panel side by side; changed, undone, played, and back" + said);
        fresh(3); v.setSize(1133, 744); v.resized(); sc.openSong(true); sc.setSide(false); v.setSize(744, 1133); v.resized(); pump(0.1); const bool t = sc.songUp() && sc.song.isVisible() && tidy(); v.setSize(1133, 744); v.resized(); pump(0.1); check(t && sc.songUp() && sc.song.isVisible() && tidy(), "turned either way, SONG stays"); sc.openSong(false); }
      A.setSong({}); v.setSize(411, 891); v.resized();
    }
    if (part.isEmpty() || part == "count"){   // - 6 +: rings added and taken away on the glass, on every size, over nothing else you can touch or read
      using RV = eui::RingsView; auto& C = sc.count; auto n = [&]{ return (int)A.view.rings.size(); }; auto side = [&](int by){ return C.half(by).getCentre().toFloat(); }; auto press = [&](int by){ tap(C, side(by)); pump(0.05); };
      if (A.playing()) A.toggle(); while (A.canUndo()) A.undo();
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 412, 915 }, { 393, 852 }, { 384, 832 }, { 360, 740 }, { 891, 411 }, { 740, 360 }, { 1194, 834 } }){
        v.setSize(w, h); v.resized(); A.loadPreset("Start"); R.setZoom(0); sc.resized(); pump(0.3); const String at = " (" + String(w) + "x" + String(h) + ")"; const bool phone = sc.zoomUi();
        press(-1); const bool least = n() == 4 && sc.hint.isVisible() && sc.hint.text.startsWith("Four"); int good = 0; for (int k = 5; k <= 8; k++){ press(1); good += n() == k && A.sel == k - 1 && sc.hint.text.contains("added") && R.zoom() == 0; }
        const auto full = A.currentJson(); press(1); const bool most = n() == 8 && A.currentJson() == full && sc.hint.text.startsWith("Eight"), in = sc.getLocalBounds().contains(sc.hint.getBounds()) && !sc.hint.getBounds().intersects(C.getBounds());
        check(least && good == 4 && most && in, "+ goes from four rings to eight, and says when there's no more" + at);
        R.frame(); const auto f = (C.face() + C.getPosition() - R.getPosition()).toFloat(); float near = 1e9f; for (float a = 0; a < 6.2832f; a += 0.02f) near = jmin(near, f.getConstrainedPoint(R.hubCentre() + Point<float>(std::cos(a), std::sin(a)) * R.ringRadius(0)).getDistanceFrom(R.hubCentre() + Point<float>(std::cos(a), std::sin(a)) * R.ringRadius(0)));
        bool under = false; for (auto* c : sc.getChildren()) if (c != &C && c != &R && c != &sc.hint && c->isVisible() && c->getBounds().intersects(C.getBounds())) under = true;
        check(near > 8 && !under && C.isVisible() && C.half(-1).getWidth() >= 40 && C.half(1).getWidth() >= 40 && C.getHeight() >= 44, "eight rings: " + String(near, 0) + " from the outer ring, over no other key" + at);
        if (phone){ R.setZoom(1); sc.resized(); pump(0.5); const auto g = (C.face() + C.getPosition() - R.getPosition()).toFloat(); const auto row = R.rowArea(0); check(C.isVisible() && g.getBottom() <= row.getCentreY() - 7, "GRID with eight rows: over the first name, not on it" + at); press(-1); check(n() == 7 && R.zoom() == 1, "- in GRID takes one away" + at); press(1); R.setZoom(0); sc.resized(); pump(0.3); }
      }
      v.setSize(412, 915); v.resized(); A.loadPreset("Jungle"); pump(0.3); { const String was = A.currentJson(), last = A.view.rings.back().name; const int n0 = n();   // a full ring, its sound and what points at it
        A.toggle(); pump(0.4); press(-1); const bool gone = n() == n0 - 1 && sc.hint.text.startsWith(last) && A.sel < n(); pump(0.5); A.undo(); pump(0.1); const bool back = n() == n0 && A.currentJson() == was; for (int k = 0; k < 4; k++) press(-1); const bool four = n() == 4; pump(0.6); for (int k = 0; k < 4; k++) press(1); pump(0.6); for (int k = 0; k < 8; k++) A.undo();
        check(gone && back && four && A.currentJson() == was, "Jungle, playing: the last ring goes and Undo brings it back whole; four gone, four new, all undone: the same pattern"); A.toggle(); }
      { A.loadPreset("Start"); pump(0.1); press(1); A.edit([](Engine& E, Sound& S){ for (int i = 0; i < 5; i++) E.rings[(size_t)i].mute = i < 4; auto& r = S.rings[4]; r.hasSyn = true; r.syn = euclid::SynthSettings(); r.syn.k = "plaits"; r.vol = 1; r.dly = r.rev = 0; }); 
        float worst = 0, usual = 0; double held = 0;   // (the last ring alone, a long note, taken away in the middle of it: nothing sharper than the note itself)
        for (int k = 0; k < 12; k++){ A.renderOffline(0.8); A.audition(4); std::vector<float> a, b; A.renderOffline(0.15 + 0.013 * k, &a); const double t0 = Time::getMillisecondCounterHiRes(); tap(C, side(-1)); held = jmax(held, Time::getMillisecondCounterHiRes() - t0); A.renderOffline(0.1, &b);
          std::vector<float> x(a.end() - 1024, a.end()); const size_t cut = x.size(); x.insert(x.end(), b.begin(), b.begin() + 2048); for (size_t i = 2; i < x.size(); i++){ const float d = std::abs(x[i] - 2 * x[i - 1] + x[i - 2]); if (i < cut) usual = jmax(usual, d); else worst = jmax(worst, d); } A.undo(); pump(0.05); }
        check(usual > 1e-5f && worst < usual * 2, "the last ring gone in the middle of its note: no click (" + String(worst, 5) + ", the note itself " + String(usual, 5) + "; " + String(held, 1) + " ms)"); }
      { A.loadPreset("Jungle"); pump(0.1); if (!A.playing()) A.toggle();   // the ring that goes is one the others listen to: SIDECHAIN by it, a Reply to it, cables from its hits and its level
        A.edit([](Engine& E, Sound& S){ S.rings[4].dk = 0.8; S.rings[4].dkBy = 7; E.setMode(5, euclid::Mode::Reply); E.rings[5].rp.src = 7; for (const char* from : { "hit:7", "fol:7" }){ euclid::ModRoute m; m.s = from; m.d = "a.lv"; m.a = 0.5; E.rings[3].mod.routes.push_back(m); } });
        pump(0.4); const String was = A.currentJson(); A.select(7); tap(C, side(-1)); std::vector<float> x; A.renderOffline(1.0, &x); pump(0.2); float top = 0; bool fine = true; for (float q : x){ fine = fine && std::isfinite(q); top = jmax(top, std::abs(q)); }
        String ducks; for (auto& m : A.view.rings[4].moves) ducks << (m.route < 0 ? "duck " : "") << "by " << m.who << "; "; const bool less = n() == 7 && A.sel == 6 && !ducks.contains("duck"); for (int k = 0; k < 3; k++) press(-1); pump(0.3); const bool four = n() == 4; for (int k = 0; k < 4; k++) A.undo(); pump(0.2);
        check(fine && top > 0.05f && less && four && A.currentJson() == was, "a ring the others duck by, answer and listen to goes while it plays: they play on, and Undo brings all of it back (" + String(top, 2) + (fine ? "" : ", not a number") + (less ? "" : ", 7 rings: " + String(A.sel) + " " + ducks) + (four ? "" : ", not four") + (A.currentJson() == was ? "" : ", not the same") + ")"); A.toggle(); }
      { A.loadPreset("Start"); pump(0.1); press(1); press(1); A.newPart(); A.edit([](Engine& E, Sound&){ E.freezeToGrid(5); for (int j = 0; j < E.rings[5].n; j++) E.rings[5].cells[(size_t)j].on = j < 7; }); const String six = A.currentJson(); A.saveSlot(6, "Six"); A.loadPreset("Live"); const bool in = A.loadSlot(6); pump(0.1);   // four rings made into six, everywhere a pattern goes
        const bool slot = in && n() == 6 && A.currentJson() == six; A.goPart(0); pump(0.1); const int a = A.view.rings[5].hits; A.goPart(1); pump(0.1); const int b = A.view.rings[5].hits; press(-1); press(-1); A.goPart(0); pump(0.1); const bool less = n() == 4; press(1); press(1); const bool there = !A.view.rings[5].mute; A.goPart(1); pump(0.1); const bool more = n() == 6 && there && A.view.rings[5].mute; A.loadSlot(6); pump(0.1);
        check(slot && a != 7 && b == 7 && less && more, "six rings: the slot has them, and so do parts A and B; one taken away goes from both, a new one is silent in the other");
        const File to = File::getSpecialLocation(File::tempDirectory).getChildFile("euclid-count-" + String(Random::getSystemRandom().nextInt(1 << 30))); euclid::Song sg; sg.rows = { { 6, 1, 0 } }; A.setSong(sg); String said; bool all = true;
        for (const bool song : { false, true }){ if (song){ A.loadPreset("Start"); pump(0.05); press(1); press(1); } ExportSpec sp; sp.bars = 2; sp.rings = true; sp.song = song; auto* e = A.startExport(sp, to.getChildFile(song ? "song" : "bars")); while (!e->done) Thread::sleep(4); int rings = 0; for (auto& f : e->files) for (auto* w : { "Kick", "Clap", "Hat", "Blip", "Kick 2", "Clap 2" }) if (f.getFileNameWithoutExtension().endsWithIgnoreCase(w)){ rings++; break; }
          all = all && e->error.isEmpty() && rings == 6; said << (song ? ", the song " : "") << rings << " of " << e->files.size() << " files" << e->error; }
        A.exporter.reset(); to.deleteRecursively(); A.setSong({}); A.clearSlot(6); check(all, "six rings exported each by itself, the pattern and the song (" + said + ")"); }
      { const auto c = side(1); const int n0 = n(); C.mouseDown(ev(C, c, c)); C.mouseUp(ev(C, c.translated(0, 80), c)); const bool slid = n() == n0; C.mouseDown(ev(C, c, c)); Screen::touchesLost(); C.mouseUp(ev(C, c, c)); tap(C, C.getLocalBounds().getCentre().toFloat()); pump(0.05); check(slid && n() == n0, "slid off it, taken by the system, or on the number: nothing"); }
      A.loadPreset("Start"); pump(0.1); tap(R, R.stepCentre(0, 1)); pump(0.3); const bool ringOpen = !C.isVisible(); sc.back(); pump(0.3); const bool again = C.isVisible(); sc.openPage(2); pump(0.1); const bool page = !C.isVisible(); sc.openPage(0); pump(0.1); check(ringOpen && again && page && C.isVisible(), "a ring open or a full page: it isn't there; back: it is");
      while (A.canUndo()) A.undo(); ignoreUnused(sizeof(RV)); }
    if (part.isEmpty() || part == "play"){
    // ----- the play keys always there, one place for each job, one way to edit a step -----
    using RV = eui::RingsView; auto& F = sc.surface; auto& K = sc.faceR;
    struct Place { String name; std::function<void()> go; std::function<Point<float>(int)> at, up; };
    auto shut = [&]{ for (int k = 0; k < 8 && (R.zoom() != 0 || sc.page || sc.sheet); k++){ if (R.zoom() == 1 && !R.rowOpen() && !sc.page) tap(sc.top.zRings, { 10, 10 }); else sc.back(); pump(0.1); R.settle(); } };
    auto toRow = [&](int i){ shut(); tap(sc.top.zMatrix, { 10, 10 }); pump(0.25); tap(R, { 200.f, R.rowArea(i).getCentreY() }); pump(0.1); R.settle(); };
    const std::vector<Place> places = {
      { "the open row", [&]{ toRow(0); }, [&](int p){ return R.openCell(p).getCentre(); }, [&](int){ return Point<float>(0, -1); } },
      { "the big ring", [&]{ shut(); tap(R, R.stepCentre(0, 1)); pump(0.1); R.settle(); }, [&](int p){ return R.keyCentre(p); }, [&](int p){ const auto d = R.keyCentre(p) - R.hubCentre(); return d / d.getDistanceFromOrigin(); } } };
    auto grid4 = [&]{ while (A.canUndo()) A.undo(); A.edit([](Engine& E, Sound&){ euclid::Ring& t = E.rings[0]; E.setMode(0, euclid::Mode::Reply); E.setMode(0, euclid::Mode::Grid); t.n = 16; t.role = "note"; t.scale = "off"; t.mute = t.solo = false;
      for (auto& c : t.cells) c = euclid::Cell(); for (int k : { 0, 4, 8, 12 }) t.cells[(size_t)k].on = true; E.ringChanged(0); }); pump(0.06); };
    auto cell = [&](int p){ return ring(0).cells[(size_t)p]; };
    auto held = [&](Component& c, Point<float> p){ c.mouseDown(ev(c, p, p)); Thread::sleep(480); sc.frame(); c.mouseUp(ev(c, p, p)); pump(0.06); };
    auto whole = [&]{ return sc.legend.getBounds().getUnion(sc.bank->getBounds()).getUnion(sc.deck.getBounds()); };
    using Block = std::array<Rectangle<int>, 3>; auto block = [&]{ return Block{ sc.legend.getBounds(), sc.bank->getBounds(), sc.deck.getBounds() }; };
    auto chip = [&](int lane){ const auto c = R.rowChips(); for (int k = 0; k < (int)c.size(); k++) if (c[(size_t)k] == lane){ tap(R, R.rowChip(k).getCentre()); pump(0.02); return true; } return false; };
    auto deck = [&](const String& t){ HwKey* out = nullptr; for (auto* c : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(c)) if (k->isVisible() && (k->text == t || (t == "DEJA" && k->text.endsWith("VU")))) out = k; return out; };
    auto mid = [&](Component& c){ return c.getLocalBounds().toFloat().getCentre(); };
    auto holdKey = [&](int tile){   // the Rhythm key held till its tiles are up, then let go: on the key (-1), or on a tile
      const auto c = mid(K); K.mouseDown(ev(K, c, c)); Thread::sleep(200); pump(0.02); const bool open = K.isOpen() && F.isOpen();
      const auto to = tile < 0 ? c : K.getLocalPoint(&F, F.tileRect(tile).getCentre()); if (tile >= 0) K.mouseDrag(ev(K, to, c)); pump(0.02); K.mouseUp(ev(K, to, c)); pump(0.05); return open && !K.isOpen(); };
    v.setSize(411, 891); v.resized(); pump(0.1); if (!A.playing()) tap(R, R.hubCentre()); A.select(0); pump(0.05);

    // 1. play is always there
    for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 411, 914 }, std::pair<int, int>{ 360, 740 } }){
      v.setSize(sz.first, sz.second); v.resized(); shut(); grid4(); const Block home = block(); bool ok = playUp() && tidy() && sc.ribbon.isVisible() && whole().getHeight() == Screen::PLAY_H; String wrong;
      tap(sc.top.zMatrix, { 10, 10 }); pump(0.25); if (!(playUp() && block() == home && tidy())){ ok = false; wrong << " GRID"; }
      for (auto& pl : places){ pl.go(); if (!(playUp() && block() == home && tidy() && !sc.ribbon.isVisible() && K.isVisible() && !K.isActive())){ ok = false; wrong << " " << pl.name; } }
      check(ok, "upright, " + String(sz.first) + "x" + String(sz.second) + ": the play keys are on every screen, the same place and size to the pixel" + wrong);
    }
    v.setSize(411, 891); v.resized();
    for (auto& pl : places){
      pl.go(); const Block home = block(); const auto area = whole(); const int z = R.zoom();
      auto same = [&]{ return playUp() && block() == home && R.zoom() == z; };
      auto ctl = [&](int f){ return sc.panel.isVisible() && !sc.panel.editing() && sc.panel.face == f && sc.panel.getBounds() == area && !sc.legend.isVisible() && !sc.bank->isVisible() && !sc.deck.isVisible(); };
      bool taps = same(); tap(K, mid(K)); pump(0.05); taps = taps && ctl(0) && K.isActive(); tap(K, mid(K)); pump(0.05); taps = taps && same() && !K.isActive();
      tap(sc.faceN, { 10, 10 }); pump(0.05); taps = taps && ctl(1); tap(sc.faceS, { 10, 10 }); pump(0.05); taps = taps && ctl(2); tap(sc.faceS, { 10, 10 }); pump(0.05); taps = taps && same();
      check(taps, pl.name + ": RHYTHM tapped, its controls in the play keys' place; again, the play keys. NOTES and SOUND the same");
      const euclid::Mode m0 = ring(0).mode; const int u = A.undoDepth();
      bool lets = holdKey(-1) && same(); tap(sc.faceN, { 10, 10 }); pump(0.05); lets = lets && holdKey(-1) && ctl(1); tap(K, mid(K)); pump(0.05); lets = lets && holdKey(-1) && ctl(0) && ring(0).mode == m0 && A.undoDepth() == u;
      lets = lets && holdKey(3) && ctl(0) && ring(0).mode == euclid::Mode::Turing; A.undo(); tap(K, mid(K)); pump(0.05); lets = lets && holdKey(3) && same() && ring(0).mode == euclid::Mode::Turing; A.undo(); pump(0.05);
      check(lets, pl.name + ": RHYTHM held, its tiles; let go, on the key or on a tile, and what was there is back (the play keys, NOTES, RHYTHM)");
      held(R, pl.at(4)); bool step = sc.panel.editing() && sc.panel.getBounds() == area; sc.panel.onDone(); pump(0.05); step = step && same();
      tap(sc.faceN, { 10, 10 }); pump(0.05); held(R, pl.at(4)); step = step && sc.panel.editing() && R.lockStep == 4; sc.panel.onDone(); pump(0.05); step = step && ctl(1); const bool b = sc.back(); pump(0.05);
      check(step && b && same(), pl.name + ": a step held, its controls there; DONE, and what was there is back; Back closes a key's controls first");
    }
    {   // opening one always starts on the play keys
      toRow(0); tap(sc.faceS, { 10, 10 }); pump(0.05); const bool s0 = sc.panel.isVisible(); tap(R, { 200.f, R.rowArea(2).getCentreY() }); pump(0.3); const bool row2 = A.sel == 2 && R.rowOpen() && playUp();
      tap(sc.faceS, { 10, 10 }); pump(0.05); places[1].go(); const bool rg = R.zoom() == 3 && playUp(); tap(sc.faceS, { 10, 10 }); pump(0.05);
      auto& D = sc.top.dots; const float w = (float)D.getWidth() / (float)D.n; tap(D, { w * 1.5f, 10 }); pump(0.1); const bool dot = A.sel == 1 && playUp(); A.select(0); pump(0.05);
      check(s0 && row2 && rg && dot, "another row, a ring, another ring by its dot: each opens on the play keys, whatever was there before");
      // and they work there: a ring muted and soloed, a macro, FILL, A, with the row open
      toRow(0); auto& L = sc.legend; const Point<float> k1(L.rowArea(1).getCentre()); const bool mu = ring(1).mute; tap(L, k1); pump(0.03); const bool m1 = ring(1).mute; tap(L, k1); pump(0.03); held(L, k1); const bool so = ring(1).solo; held(L, k1);
      bool f1 = false, f2 = true; if (auto* fl = deck("FILL")){ const auto c = mid(*fl); fl->mouseDown(ev(*fl, c, c)); A.read([&](const Engine& E, const Sound&){ f1 = E.fillAll; }); fl->mouseUp(ev(*fl, c, c)); A.read([&](const Engine& E, const Sound&){ f2 = E.fillAll; }); }
      check(m1 != mu && ring(1).mute == mu && so && !ring(1).solo && f1 && !f2 && R.rowOpen() && A.sel == 0, "with a row open: the ring keys mute and solo, FILL fills, the row stays");
    }
    {   // on its side: the ring keys too
      v.setSize(891, 411); v.resized(); shut(); bool ok = true, thumbs = true; String wrong;
      for (auto& pl : places){
        pl.go(); const Block home = block(); auto& L = sc.legend; bool here = playUp() && tidy() && L.getX() > R.getRight();
        for (int i = 0; i < R.state().nRings; i++) thumbs = thumbs && L.rowArea(i).getWidth() >= 44 && L.rowArea(i).getHeight() >= 44;
        tap(K, mid(K)); pump(0.05); here = here && sc.panel.isVisible() && !L.isVisible() && sc.panel.getBounds() == home[0] && sc.deck.isVisible() && sc.deck.getBounds() == home[2] && tidy();
        tap(K, mid(K)); pump(0.05); here = here && playUp() && block() == home; if (!here){ ok = false; wrong << " " << pl.name; }
      }
      check(ok && thumbs, "on its side: the ring keys beside every one of them, Tension and the perform keys under; RHYTHM's controls take the ring keys' place" + wrong); v.setSize(411, 891); v.resized(); shut();
    }

    {   // 2. one place for each job
      A.edit([](Engine& E, Sound&){ for (auto& t : E.rings) t.mute = t.solo = false; }, false); bool none = true, opens = true;
      for (int i = 0; i < R.state().nRings; i++) for (float y : { -12.f, 0.f, 12.f }) for (float x : { 28.f, 74.f }){   // (where M and S were)
        shut(); tap(sc.top.zMatrix, { 10, 10 }); pump(0.02); R.settle(); none = none && R.muteChip(i, false).isEmpty() && R.muteChip(i, true).isEmpty(); tap(R, { x, R.rowArea(i).getCentreY() + y }); pump(0.02); opens = opens && R.rowOpen() && A.sel == i && !ring(i).mute && !ring(i).solo; }
      check(none && opens, "GRID, closed: no M or S on a row; a tap anywhere on it opens it");
      toRow(1); const bool m0 = ring(1).mute; tap(sc.quietM, { 20, 20 }); pump(0.03); const bool m1 = ring(1).mute; tap(sc.quietM, { 20, 20 }); tap(sc.quietS, { 20, 20 }); pump(0.03); const bool so = ring(1).solo; tap(sc.quietS, { 20, 20 }); pump(0.03);
      check(m0 != m1 && ring(1).mute == m0 && so && !ring(1).solo, "M and S on the open row, as they were");
      places[1].go(); A.select(0); pump(0.05); grid4(); bool same = true; String wrong;
      for (auto m : { euclid::Mode::Euclid, euclid::Mode::Grid, euclid::Mode::Stoch, euclid::Mode::Turing, euclid::Mode::Map, euclid::Mode::Life, euclid::Mode::Chaos, euclid::Mode::Reply }){
        A.edit([m](Engine& E, Sound&){ E.setMode(0, m); E.ringChanged(0); }); pump(0.06); const auto c = mid(K); K.mouseDown(ev(K, c, c)); Thread::sleep(200); pump(0.02);
        StringArray byKey, byPill; const auto where = F.getBounds(); for (auto& q : F.tiles()) byKey.add(q.name); K.mouseUp(ev(K, c, c)); pump(0.03); const bool shutNow = !F.isOpen(); const int kids = Desktop::getInstance().getNumComponents();
        tap(R, R.genChip().getCentre()); pump(0.03); for (auto& q : F.tiles()) byPill.add(q.name); const bool open = F.isOpen() && F.owner() == &K, list = List::closeAll() || PopupMenu::dismissAllActiveMenus() || Desktop::getInstance().getNumComponents() != kids;
        tap(R, R.genChip().getCentre()); pump(0.03);
        if (!(shutNow && open && !list && byKey.size() == 8 && byKey == byPill && F.getBounds() == where && !F.isOpen() && playUp() && ring(0).mode == m)){ same = false; wrong << " " << K.value(); } A.undo(); }
      tap(R, R.genChip().getCentre()); pump(0.03); tap(F, F.tileRect(3).getCentre()); pump(0.05); const bool kept = ring(0).mode == euclid::Mode::Turing && !F.isOpen() && playUp(); A.undo(); pump(0.05);
      check(same && kept, "the generator's name in the big ring: the same eight tiles as RHYTHM, in the same place, never a list, on every generator; a tile tapped is kept" + wrong);
    }

    {   // 3. one way to edit a step: the same hand in all three, and the same ring after it
      std::vector<StringArray> did; std::vector<std::vector<int>> tabs; bool fine = true; String wrong;
      for (auto& pl : places){
        grid4(); A.select(0); pl.go(); chip(RV::Velocity); StringArray log; std::vector<int> tb; auto& P = pl;
        auto note = [&](const String& what){ pump(0.04); String t = what + ":"; for (int k = 0; k < 16; k++){ const auto c = cell(k); t << (c.on ? "x" : "."); if (c.vel != 100) t << "v" << c.vel; if (c.prob < 1) t << "p" << String(c.prob, 2); if (c.rat > 1) t << "r" << c.rat; if (c.gt != 0) t << "g" << String(c.gt, 2); if (c.ma >= 0) t << "a" << String(c.ma, 2); if (c.deg != 0) t << "d" << c.deg; } log.add(t + " undo " + String(A.undoDepth())); };
        auto pull = [&](int p, float by){ const auto a = P.at(p), d = P.up(p); std::vector<Point<float>> pts{ a }; for (int k = 1; k <= 10; k++) pts.push_back(a + d * (by * (float)k / 10)); dragPath(R, pts, 0); };
        auto slide = [&](int a, int b){ std::vector<Point<float>> pts{ P.at(a) }; for (int s = a; s < b; s++) for (int k = 1; k <= 4; k++) pts.push_back(P.at(s) + (P.at(s + 1) - P.at(s)) * ((float)k / 4)); dragPath(R, pts, 0); };
        auto see = [&]{ for (int c : R.rowChips()) tb.push_back(c); };
        tap(R, P.at(1)); note("tap"); tap(R, P.at(1)); note("tap again"); slide(1, 3); note("slide"); slide(4, 6); note("slide from a hit"); see();
        pull(8, -50); note("velocity down"); chip(RV::Chance); pull(8, -60); note("chance down"); chip(RV::Repeats); pull(0, 60); note("repeats up"); pull(0, -34); note("repeats down");
        chip(-1); see(); chip(RV::Gate); pull(0, 60); note("gate up"); chip(RV::LaneA); pull(0, 70); note("lane A up"); chip(-1); chip(RV::Velocity);
        held(R, P.at(8)); log.add(String(sc.panel.editing() ? "holds " : "no ") + String(R.lockStep)); tap(R, P.at(12)); pump(0.03); log.add("then " + String(R.lockStep)); note("held"); slide(13, 15); note("slide, one held"); log.add(sc.panel.editing() ? "still" : "gone"); sc.back(); pump(0.05);
        A.edit([](Engine& E, Sound&){ E.rings[0].scale = "min"; E.ringChanged(0); }); pump(0.1); tap(sc.faceN, { 10, 10 }); pump(0.1); see(); log.add("notes tab " + String(R.rowLane)); chip(RV::Velocity); pull(12, -40); note("velocity, among the notes"); chip(RV::Pitch);
        did.push_back(log); tabs.push_back(tb);
        if (did.size() > 1 && (did.back() != did[0] || tabs.back() != tabs[0])){ fine = false; wrong << " " << P.name; for (int k = 0; k < jmin(did[0].size(), log.size()); k++) if (log[k] != did[0][k]) std::printf("     %s\n       row  %s\n       here %s\n", P.name.toRawUTF8(), did[0][k].toRawUTF8(), log[k].toRawUTF8()); }
      }
      if (fine) for (auto& l : did[0]) std::printf("     %s\n", l.toRawUTF8());
      check(fine && tabs[0].size() > 10, "tap, slide, drag up and down, hold: the open row and the big ring do the same to the ring, step for step" + wrong);
      check(fine && tabs[0].front() == RV::Velocity, "and the tabs over them are the same, in the same order");
    }
    {   // the big ring's sides: the glass ends 20 px away, and the whole range is still there; outside its keys it turns
      grid4(); places[1].go(); bool all = true; String got; chip(RV::Repeats);
      for (int p : { 0, 4, 8, 12 }){ const auto a = R.keyCentre(p), d = places[1].up(p); const auto w = v.getLocalPoint(&R, a); const float room = jmin(d.x > 0.5f ? 411 - w.x : d.x < -0.5f ? w.x : 200.f, 150.f) - 4; std::vector<Point<float>> pts{ a }; for (int k = 1; k <= 20; k++) pts.push_back(a + d * (room * (float)k / 20)); dragPath(R, pts, 0); pump(0.03); all = all && cell(p).rat == 8; got << " x" << cell(p).rat; }
      check(all, "round the big ring, top, right, foot, left: a drag outwards reaches x8 before the glass ends (" + got.trim() + ")"); chip(RV::Velocity);
      A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Euclid); auto& t = E.rings[0]; t.n = 16; t.k = 4; t.r = 0; for (auto& c : t.cells) c.pin = 0; E.ringChanged(0); }); pump(0.06); const auto c = R.hubCentre(); const float rad = R.keyCentre(0).getDistanceFrom(c) + 48;
      std::vector<Point<float>> pts; for (int k = 0; k <= 20; k++){ const double a = MathConstants<double>::pi * 0.25 + MathConstants<double>::twoPi * (-1.0 + 2.0 * k / 20) / 16; pts.push_back({ c.x + rad * (float)std::cos(a), c.y + rad * (float)std::sin(a) }); }
      dragPath(R, pts, 0); pump(0.3); check(ring(0).r == 14, "outside its keys, the big ring turns: two steps on (rotation 0 -> " + String(ring(0).r) + ")"); A.undo(); pump(0.05);
    }
    {   // two fingers on the glass (here a mouse and a pen: a desktop has no touch): FILL held by one, a step edited by the other
      v.addToDesktop(0); v.setVisible(true); auto* peer = v.getPeer(); using IT = MouseInputSource::InputSourceType; int64 t = Time::currentTimeMillis(); String wrong;
      auto on = [&](Component& c, Point<float> p){ return v.getLocalPoint(&c, p); };
      auto mv = [&](int f, Point<float> p, bool dn){ peer->handleMouseEvent(f ? IT::pen : IT::mouse, p, dn ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, t += 8); }; mv(1, { 1, 1 }, false);
      auto fills = [&]{ bool x = false; A.read([&](const Engine& E, const Sound&){ x = E.fillAll; }); return x; };
      for (auto& pl : places){
        grid4(); pl.go(); R.settle(); auto* fl = deck("FILL"); if (!fl){ wrong << " " << pl.name; continue; } const auto fp = on(*fl, mid(*fl)); auto put = [&](int f, Point<float> p){ mv(f, p, false); mv(f, p, true); };
        put(0, fp); pump(0.05); const bool f0 = fills(); const auto s1 = on(R, pl.at(1)), s4 = on(R, pl.at(4)), up = pl.up(4);
        put(1, s1); mv(1, s1, false); pump(0.05); const bool tapped = cell(1).on && fills();
        put(1, s4); for (int k = 1; k <= 6; k++) mv(1, s4 - up * (float)(k * 9), true); mv(1, s4 - up * 54.f, false); pump(0.05); const bool drawn = cell(4).vel < 80 && cell(4).on && fills();
        put(1, s4); Thread::sleep(480); sc.frame(); pump(0.02); mv(1, s4, false); pump(0.05); const bool heldNow = sc.panel.editing() && fills();   // (the step's controls cover FILL: it's still held)
        mv(0, fp, false); pump(0.05); const bool off = !fills(); sc.panel.onDone(); pump(0.05);
        put(0, s1); mv(0, s1, false); pump(0.05);   // and the glass is still good for one finger
        if (!(f0 && tapped && drawn && heldNow && off && !cell(1).on && playUp())){ std::printf("     %s: fill %d tap %d drag %d hold %d off %d (vel %d) after %d\n", pl.name.toRawUTF8(), f0, tapped, drawn, heldNow, off, cell(4).vel, cell(1).on); wrong << " " << pl.name; }
      }
      {   // both taken away by the system, and only the first one told so: the next touch is the only finger there is
        grid4(); places[0].go(); const auto s1 = on(R, places[0].at(1)), s6 = on(R, places[0].at(6)); mv(0, { 2, 2 }, false); mv(1, s6, false); mv(1, s6, true); RV::touchesLost(); Thread::sleep(480); sc.frame(); pump(0.03); const bool quiet = !sc.panel.editing();
        mv(0, s1, false); mv(0, s1, true); mv(0, s1, false); pump(0.05); check(quiet && cell(1).on && !cell(6).on, "fingers the system takes away hold nothing, and the next tap is a tap"); mv(1, { 1, 1 }, false); pump(0.03);
      }
      check(wrong.isEmpty(), "FILL held by one finger: another taps a step, drags one and holds one, in the open row and round the big ring; FILL ends when its finger lifts" + wrong); v.removeFromDesktop(); grid4();
    }
    {   // one meaning per word, conditions as pictures, and the four words the same size
      places[1].go(); K.open(); pump(0.03); StringArray gens; for (auto& q : F.tiles()) gens.add(q.name); K.cancel(); pump(0.03);
      held(R, R.keyCentre(4)); const bool words = !sc.panel.more.text.containsAnyOf("0123456789") && !gens.contains("Steps") && gens.contains("By hand") && K.value() == "By hand" && sc.panel.more.icon != nullptr;
      if (!words) std::printf("     (more %s, tiles %s, %s, editing %d)\n", sc.panel.more.text.toRawUTF8(), gens.joinIntoString("/").toRawUTF8(), K.value().toRawUTF8(), sc.panel.editing()); check(words, "the generator you set yourself is called By hand (STEPS is only the length), and the step's pages have no numbers");
      tap(sc.panel.more, { 10, 10 }); pump(0.03); rows::PickRow* pk = nullptr; for (auto* c : sc.panel.getChildren()) if (auto* x = dynamic_cast<rows::PickRow*>(c)) if (x->isVisible() && !pk) pk = x;
      int pics = 0, said = 0; if (pk){ pk->showAll(); pump(0.02); for (auto& q : F.tiles()){ if (q.name.isEmpty() && q.picture) pics++; else if (q.name.isNotEmpty() && !q.name.containsAnyOf("0123456789") && !q.picture) said++; } sc.back(); } sc.back(); pump(0.03);
      check(pics == 11 && said == 7, "a step's conditions: " + String(pics) + " as dots, " + String(said) + " in words, none in both");
      bool ok = true; String got; const Font f = eui::theme().ui(13, 800);
      for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 360, 740 }, std::pair<int, int>{ 891, 411 }, std::pair<int, int>{ 914, 411 } }){
        v.setSize(sz.first, sz.second); v.resized(); shut();
        for (auto* n : { "FILL", "DEJA", "CAPTURE", "RANDOM" }){ auto* k = deck(n); if (!k){ ok = false; continue; } float need = 0; for (auto& l : StringArray::fromLines(k->text)) need = jmax(need, GlyphArrangement::getStringWidth(f, l)); const float room = (float)k->getWidth() - 2; got << " " << String(need, 0) << "/" << String(room, 0); ok = ok && k->fontSize == 13.f && k->centred && need * HwKey::TIGHT <= room; }
        std::vector<HwKey*> four; for (auto* c : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(c)) if (k->isVisible()) four.push_back(k);
        bool eq = four.size() == 4; for (auto* k : four) eq = eq && k->getWidth() == four[0]->getWidth() && k->getWidth() >= 72 && k->getHeight() >= 44; got << (eq ? " four of " : " NOT ") << (four.empty() ? 0 : four[0]->getWidth()); ok = ok && eq && deck("DEJA") && StringArray::fromLines(deck("DEJA")->text).size() == 2;
        for (int k = 0; k < 5; k++) ok = ok && sc.bank->key(k).fontSize >= 13 && (float)sc.bank->key(k).getWidth() >= GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), sc.bank->key(k).text); }
      check(ok, "the four play keys as wide as each other, 72 px or more; the words 13 px, never made smaller to fit, DEJA VU in two lines; TENSION and M1 to M4 12 px too (width of the word / room:" + got + ")"); v.setSize(411, 891); v.resized(); shut();
    }
    v.setSize(412, 915); v.resized(); pump(0.05); A.loadPreset("Live"); pump(0.2);
    }
    if (part.isEmpty() || part == "key"){
    // ----- the Rhythm key: its menu inside a ring -----
    auto& K = sc.faceR; auto& F = sc.surface;
    auto key = [&]{ return K.getLocalBounds().toFloat().getCentre(); };
    auto tile = [&](int k){ return K.getLocalPoint(&F, F.tileRect(k).getCentre()); };       // a tile, as the key's finger has it
    auto kd = [&](Point<float> p){ K.mouseDown(ev(K, p, p)); };
    auto km = [&](Point<float> p){ K.mouseDrag(ev(K, p, key())); };
    auto ku = [&](Point<float> p){ K.mouseUp(ev(K, p, key())); };
    auto hold = [&]{ kd(key()); Thread::sleep(200); pump(0.02); };
    auto same = [&](const euclid::Ring& a, const euclid::Ring& b){   // the same ring, step for step, pins and all
      bool ok = a.mode == b.mode && a.n == b.n && a.k == b.k && a.r == b.r && a.spd == b.spd && a.ac == b.ac && a.im == b.im && a.so.d == b.so.d && a.tu.lk == b.tu.lk && a.ca.d == b.ca.d && a.rp.src == b.rp.src && a.rp.tr == b.rp.tr;
      for (size_t j = 0; j < a.cells.size() && j < b.cells.size(); j++){ const auto &x = a.cells[j], &y = b.cells[j]; ok = ok && x.on == y.on && x.pin == y.pin && x.vel == y.vel && x.deg == y.deg && x.prob == y.prob && x.rat == y.rat; }
      return ok && a.cells.size() == b.cells.size(); };
    auto euclid4 = [&]{ while (A.canUndo()) A.undo(); A.edit([](Engine& E, Sound&){ euclid::Ring& t = E.rings[0]; E.setMode(0, euclid::Mode::Reply); E.setMode(0, euclid::Mode::Euclid); t.n = 16; t.k = 4; t.r = 0; for (auto& c : t.cells) c.pin = 0; E.ringChanged(0); }); pump(0.06); };
    sc.back(); sc.back(); v.setSize(411, 891); v.resized(); pump(0.1);
    if (R.zoom() != 0){ tap(sc.top.zRings, { 10, 10 }); pump(0.3); }
    if (!A.playing()) tap(R, R.hubCentre());
    euclid4(); tap(R, R.stepCentre(0, 1)); pump(0.3);
    check(R.zoom() == 3 && K.isVisible() && R.getHeight() >= R.getWidth() && playUp() && F.getHeight() == Screen::PLAY_H && F.getBounds() == sc.legend.getBounds().getUnion(sc.bank->getBounds()).getUnion(sc.deck.getBounds()),
          "upright in a ring: its keys along the foot, the play keys over them, the tiles' place the same as theirs");
    {   // tap
      tap(sc.faceN, { 10, 10 }); pump(0.05); const int u = A.undoDepth(); const bool notes = sc.panel.face == 1;
      kd(key()); ku(key()); pump(0.05);
      check(notes && sc.panel.face == 0 && K.isActive() && !K.isOpen() && A.undoDepth() == u, "RHYTHM tapped: its controls on the surface, no tiles");
    }
    {   // sideways
      const int u = A.undoDepth(); const auto c = key(); const float y = c.y;
      kd(c); km({ c.x + 8, y }); const int k0 = ring(0).k; km({ c.x + 12, y }); km({ c.x + 50, y }); pump(0.05); const int k1 = ring(0).k, u1 = A.undoDepth(); const bool shut = !K.isOpen();
      km({ c.x + 26, y }); const int k2 = ring(0).k; ku({ c.x + 26, y }); pump(0.05);
      check(k0 == 4 && k1 == 7 && k2 == 5 && shut && u1 == u && ring(0).k == 5 && A.undoDepth() == u + 1 && K.value() == "Euclid 5/16",
            "drag it sideways: more hits (4 -> " + String(k1) + "), back again (" + String(k2) + "), nothing opens; one undo step");
      A.undo(); pump(0.05); const bool back = ring(0).k == 4;
      kd(c); km({ c.x + 12, y }); km({ c.x + 50, y }); km(c); ku(c); pump(0.05); check(ring(0).k == 4 && A.undoDepth() == u, "out, and back to the very spot it was touched: the same hits, no undo step");
      kd(c); km({ c.x + 12, y }); km({ c.x + 50, y }); const int k3 = ring(0).k; km({ c.x + 12, y }); ku({ c.x + 12, y }); pump(0.05);
      check(back && k3 == 7 && ring(0).k == 4 && A.undoDepth() == u, "undone in one; out and back to where it was: no undo step at all");
      kd(c); km({ c.x + 12, y }); km({ c.x + 60, y }); const int k4 = ring(0).k; eui::LivingKey::cancelTouch(); ku({ c.x + 60, y }); pump(0.05);
      check(k4 > 4 && ring(0).k == 4 && A.undoDepth() == u && !K.inHand(), "a touch the system takes away mid-drag: as it was");
      for (auto m : { euclid::Mode::Grid, euclid::Mode::Stoch, euclid::Mode::Turing, euclid::Mode::Map, euclid::Mode::Life, euclid::Mode::Chaos, euclid::Mode::Reply }){
        A.edit([m](Engine& E, Sound&){ E.setMode(0, m); E.rings[0].so.d = E.rings[0].tu.lk = E.rings[0].ca.d = E.rings[0].mp.x = E.rings[0].lg.c = 0.4; E.ringChanged(0); }); pump(0.05);
        const String v0 = K.value(); kd(c); km({ c.x + 12, y }); km({ c.x + 50, y }); pump(0.03); const String v1 = K.value(); ku({ c.x + 50, y }); pump(0.03);
        if (v0 == v1) check(false, "sideways on " + v0 + " changes its main value"); A.undo(); A.undo();
      }
      check(true, "sideways works on all eight generators"); euclid4();
    }
    {   // hold, slide, let go
      const int u = A.undoDepth(), tk = phone::ticks(); const auto was = ring(0);
      kd(key()); Thread::sleep(80); pump(0.02); const bool early = K.isOpen(); Thread::sleep(120); pump(0.02);
      check(!early && K.isOpen() && F.tiles().size() == 8 && phone::ticks() == tk + 1 && ring(0).mode == euclid::Mode::Euclid, "hold it: eight tiles, a tick; the ring as it was");
      std::set<int> heard; bool drawn = true; int most = 0;
      for (int k : { 0, 1, 2, 3, 7, 6, 5, 4, 5, 2 }){ km(tile(k)); pump(0.02); heard.insert((int)ring(0).mode); most = jmax(most, A.undoDepth()); if (F.lit() != k) drawn = false; }
      const int tk2 = phone::ticks();
      check(heard.size() == 8 && drawn && most == u && tk2 == tk + 11, "slide over all eight: each one heard in the ring's place, a tick each, no undo steps");
      km(tile(3)); pump(0.02); ku(tile(3)); pump(0.05);
      check(ring(0).mode == euclid::Mode::Turing && !K.isOpen() && A.undoDepth() == u + 1 && K.value().startsWith("Turing") && sc.panel.face == 0, "let go on Turing: kept, one undo step, the tiles gone");
      A.undo(); pump(0.05); check(same(ring(0), was) && A.undoDepth() == u, "undo: the ring as it was"); euclid4();
      // what's drawn is what plays, and what's kept
      bool right = true; String wrong; std::vector<euclid::Ring> rest; if (A.playing()) A.toggle(); pump(0.02); for (int i = 1; i < R.state().nRings; i++) rest.push_back(ring(i));
      for (int k : { 1, 2, 3, 4, 5, 6 }){
        if (A.playing()) A.toggle(); pump(0.02);
        hold(); km(tile(k)); pump(0.02); const auto h1 = R.state().rings[0].pat; ku(tile(k)); pump(0.04); const auto h2 = R.state().rings[0].pat;
        euclid::Ring t = ring(0); uint64_t pic = 0; const auto P = App::picture(*A.engineForTests(), t); for (int j = 0; j < P.n; j++) if (P.v[(size_t)j] > 0) pic |= (uint64_t)1 << j;
        if (h1 != h2 || h1 != pic){ right = false; wrong << " " << F.tiles()[(size_t)k].name; }
        A.undo(); pump(0.02);
      }
      check(right, "what a tile draws is what's heard, and what's kept" + wrong);
      bool alone = true; for (int i = 1; i < R.state().nRings; i++) alone = alone && same(ring(i), rest[(size_t)i - 1]) && ring(i).tu.b == rest[(size_t)i - 1].tu.b; check(alone, "and no other ring is touched"); A.toggle(); pump(0.1);
    }
    {   // back to the key; off the tiles; the current one; up instead of a hold
      const int u = A.undoDepth(); const auto was = ring(0);
      hold(); km(tile(5)); pump(0.05); const bool life = ring(0).mode == euclid::Mode::Life; km(key()); const bool back = same(ring(0), was) && K.isOpen(); ku(key()); pump(0.05);
      check(life && back && same(ring(0), was) && !K.isOpen() && A.undoDepth() == u, "slide back to the key and let go: everything as it was, no undo step");
      kd(key()); km(key().translated(1, -9)); const bool no = K.isOpen(); km(key().translated(2, -16)); const bool up = K.isOpen(); km(tile(0)); ku(tile(0)); pump(0.05);
      check(!no && up && same(ring(0), was) && A.undoDepth() == u, "slide up: open at once; let go on the one it has: nothing changes, no undo step");
      hold(); km(tile(6)); pump(0.02); eui::LivingKey::cancelTouch(); pump(0.02); const bool shut = !K.isOpen(); ku(tile(6)); pump(0.05);
      check(shut && same(ring(0), was) && A.undoDepth() == u, "a touch the system takes away over a tile: as it was, closed");
    }
    {   // lift, then tap
      const int u = A.undoDepth(); const auto was = ring(0);
      hold(); ku(key()); pump(0.05); const bool stays = K.isOpen() && !K.inHand();
      const bool closed = !K.isOpen();
      check(!stays && closed && same(ring(0), was) && A.undoDepth() == u, "lift without leaving the key: the tiles go, all as it was");
      while (sc.shown >= 0) sc.back(); K.open(); pump(0.05); const bool up2 = K.isOpen() && !K.inHand(); tap(K, key()); pump(0.05); check(up2 && !K.isOpen() && playUp(), "opened from the ring's middle, they stay; the key: closed, the play keys again");
      K.open(); pump(0.05); const auto p2 = F.tileRect(2).getCentre(), off = Point<float>(p2.x, F.getHeight() + 60.f);
      F.mouseDown(ev(F, p2, p2)); pump(0.02); const bool hears = ring(0).mode == euclid::Mode::Stoch; F.mouseDrag(ev(F, off, p2)); const bool let = same(ring(0), was); F.mouseUp(ev(F, off, p2)); pump(0.03); const bool still = K.isOpen();
      tap(F, F.tileRect(4).getCentre()); pump(0.05);
      check(hears && let && still && ring(0).mode == euclid::Mode::Map && !K.isOpen() && A.undoDepth() == u + 1, "tap a tile: kept, one undo step (slid off it first: not kept, still open)");
      A.undo(); pump(0.05);
      R.onGenPick(); pump(0.05); const bool pill = K.isOpen(); sc.back(); pump(0.03);
      check(pill && !K.isOpen() && R.zoom() == 3, "the generator's name in the middle opens the same tiles; back closes them, still in the ring");
      R.onGenPick(); pump(0.05); tap(sc.faceN, { 10, 10 }); pump(0.05); check(!K.isOpen() && sc.panel.face == 1, "NOTES while they're open: closed, and its controls"); tap(K, key()); pump(0.05);
    }
    {   // steps you pinned over a generator, and steps drawn by hand: a cancel has them all back
      A.edit([](Engine& E, Sound&){ E.pinStep(0, 1); E.rings[0].cells[1].vel = 37; E.rings[0].cells[1].pin = 1; E.rings[0].cells[4].pin = -1; E.ringChanged(0); }); pump(0.05);
      const auto pinned = ring(0); hold(); for (int k : { 1, 2, 1, 0, 1 }){ km(tile(k)); pump(0.03); } const bool froze = ring(0).mode == euclid::Mode::Grid; km(key()); ku(key()); pump(0.05);
      check(froze && same(ring(0), pinned) && ring(0).cells[1].pin == 1 && ring(0).cells[1].vel == 37 && ring(0).cells[4].pin == -1, "over Steps and back: the generator again, your pinned steps with it");
      A.undo();
      A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Grid); auto& t = E.rings[0]; for (int j = 0; j < 16; j++){ t.cells[(size_t)j].on = j % 3 == 0; t.cells[(size_t)j].vel = 60 + j; t.cells[(size_t)j].prob = 0.5; } E.ringChanged(0); }); pump(0.05);
      const auto steps = ring(0); hold(); for (int k : { 0, 3, 5, 7 }){ km(tile(k)); pump(0.03); } km(key()); ku(key()); pump(0.05);
      check(same(ring(0), steps), "from Steps over the generators and back: every step as you drew it");
      A.undo(); euclid4();
    }
    {   // another pattern lands under the finger; an undo; another ring
      std::vector<euclid::Ring> live; for (int i = 0; i < R.state().nRings; i++) live.push_back(ring(i));
      hold(); km(tile(3)); pump(0.03);
      A.loadPreset("Footwork"); const String foot = A.currentJson(); pump(0.05); ku(tile(3)); pump(0.05);
      check(A.currentJson() == foot && !K.isOpen() && !A.previewing(), "another pattern loaded meanwhile: the preview ends, and nothing of the old one goes into it");
      A.undo(); pump(0.05); bool all = R.state().nRings == (int)live.size(); for (int i = 0; all && i < (int)live.size(); i++) { auto x = ring(i); x.rp = live[(size_t)i].rp; all = same(x, live[(size_t)i]); }   // (a ring that isn't an answer doesn't save whom it would answer)
      check(all, "undo: the old one, as it was before the preview");
      A.saveSlot(6, "Key"); A.edit([](Engine& E, Sound&){ E.rings[0].k = 7; E.rings[1].k = 3; E.ringChanged(0); }); pump(0.05);
      A.queueSlot(6); hold(); km(tile(2)); const bool on = A.previewing(); pump(2.4); const bool ended = !A.previewing() && !K.isOpen(); ku(tile(2)); pump(0.05);
      check(on && ended && ring(0).mode == euclid::Mode::Euclid && ring(0).k == 4, "a queued pattern lands on its bar under the finger: the same");
      A.clearSlot(6); A.select(0); pump(0.05);
      const auto r0 = ring(0); const auto r1 = ring(1); hold(); km(tile(2)); pump(0.02); A.select(1); pump(0.05); ku(tile(2)); pump(0.05);
      check(same(ring(0), r0) && same(ring(1), r1) && !K.isOpen(), "another ring chosen under the finger: both as they were"); A.select(0); pump(0.05);
    }
    {   // no autosave while it's only being heard
      const File cur = A.dataDir().getChildFile("current.json"); const String keep = cur.loadFileAsString();
      A.edit([](Engine& E, Sound&){ E.rings[0].k = 6; E.ringChanged(0); }); A.autosave(); const String s0 = cur.loadFileAsString();
      A.edit([](Engine& E, Sound&){ E.rings[1].ac = 0.31; }, false); hold(); km(tile(2)); Thread::sleep(2600); pump(0.05); const String s1 = cur.loadFileAsString();
      km(key()); ku(key()); pump(0.05); const String s2 = cur.loadFileAsString();
      check(s0 == s1 && s2 != s1 && s2.contains("euclid"), "nothing is autosaved while a tile is heard; what waited is, once it's over");
      A.edit([](Engine& E, Sound&){ E.rings[1].ac = 0; }, false); A.undo(); if (keep.isNotEmpty()) cur.replaceWithText(keep); pump(0.05); euclid4();
    }
    {   // CAPTURE
      HwKey* kp = nullptr; for (auto* ch : sc.panel.getChildren()) if (auto* k = dynamic_cast<HwKey*>(ch)) if (k->isVisible() && k->text.startsWith("CAPTURE WHAT")) kp = k;
      A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Stoch); E.ringChanged(0); }); pump(2.4); const int u = A.undoDepth();
      if (kp) tap(*kp, { 10, 10 }); pump(0.05);
      check(kp && ring(0).mode == euclid::Mode::Grid && A.undoDepth() == u + 1, "CAPTURE WHAT IT PLAYED: its steps now, one undo step");
      A.undo(); A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Reply); }); pump(0.05); const int u2 = A.undoDepth(); if (kp) tap(*kp, { 10, 10 }); pump(0.05);
      check(kp && ring(0).mode == euclid::Mode::Reply && A.undoDepth() == u2 && !kp->text.startsWith("CAPTURE"), "on an answer there's nothing to keep: it says so, no undo step"); A.undo(); A.undo(); euclid4();
    }
    {   // two fingers at once, through the window as they come (a desktop has no touch: its mouse and its pen, as separate as two
        // fingers): one slides over the tiles, the other works the rest of the screen
      v.addToDesktop(0); v.setVisible(true); auto* peer = v.getPeer(); auto at = [&](Component& c, Point<float> p){ return v.getLocalPoint(&c, p); };
      using IT = MouseInputSource::InputSourceType; const int64 t0 = Time::currentTimeMillis(); int64 t = t0;
      auto mv = [&](int f, Point<float> p, bool dn){ peer->handleMouseEvent(f ? IT::pen : IT::mouse, p, dn ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, t += 8); };
        mv(1, { 1, 1 }, false);   // (the first one only makes the source)
      auto put = [&](int f, Point<float> p){ mv(f, p, false); mv(f, p, true); };
      const int u = A.undoDepth(); const bool pl = A.playing(); const auto n0 = ring(0).n;
      put(0, at(K, key())); Thread::sleep(200); pump(0.02); const bool open = K.isOpen(); mv(0, at(K, tile(3)), true); pump(0.03);
      const auto stop = at(sc.top.play, sc.top.play.getLocalBounds().toFloat().getCentre());
      put(1, stop); mv(1, stop, false); pump(0.03); const bool stopped = A.playing() != pl, holds = K.inHand() && F.lit() == 3 && ring(0).mode == euclid::Mode::Turing;
      put(1, at(K, key())); mv(1, at(K, key().translated(40, 0)), true); mv(1, at(K, key().translated(40, 0)), false); pump(0.03);   // on the key itself: it has its finger
      put(1, at(F, F.tileRect(0).getCentre())); mv(1, at(F, F.tileRect(0).getCentre()), false); pump(0.03);                            // and on another tile
      const bool deaf = K.inHand() && F.lit() == 3 && ring(0).mode == euclid::Mode::Turing;
      put(1, stop); mv(1, stop, false); pump(0.03);
      const auto step = at(R, R.keyCentre(2)); const bool hub = R.getLocalBounds().toFloat().contains(R.keyCentre(2)); (void)step;
      mv(0, at(K, tile(3)), false); pump(0.05);
      if (!(open && stopped && holds && deaf)) std::printf("     (open %d stopped %d holds %d deaf %d)\n", open, stopped, holds, deaf);
      check(open && stopped && holds && deaf && hub && A.playing() == pl && ring(0).mode == euclid::Mode::Turing && ring(0).n == n0 && !K.isOpen() && A.undoDepth() == u + 1,
            "two fingers at once: one on a tile, the other stops and starts the music, and can't take the key from it");
      A.undo(); pump(0.05);
      const int k0 = ring(0).k, t2 = ring(2).n;   // a second finger's edit elsewhere outlives the first one's cancel
      put(0, at(K, key())); Thread::sleep(200); pump(0.02); mv(0, at(K, tile(6)), true); pump(0.02);
      A.edit([](Engine& E, Sound&){ E.rings[2].n = 12; E.ringChanged(2); }); pump(0.02);
      mv(0, at(K, key()), true); mv(0, at(K, key()), false); pump(0.05);
      const bool kept = ring(2).n == 12 && ring(0).mode == euclid::Mode::Euclid && ring(0).k == k0; A.undo(); pump(0.05);
      check(kept && ring(2).n == t2 && ring(0).mode == euclid::Mode::Euclid, "an edit made to another ring meanwhile stays, and undoes on its own");
      v.removeFromDesktop();
    }
    {   // the sound while a finger slides over the tiles: as smooth as with nobody touching it; how long the audio could wait
      auto rough = [&](bool sliding, int only){   // that ring alone, so nothing hides a click
        A.loadPreset("Live"); if (A.playing()) A.toggle(); A.edit([only](Engine& E, Sound&){ E.keepSeed = 7; E.rings[(size_t)only].solo = true; }, false); A.toggle(); pump(0.3); A.select(only); pump(0.02);
        std::vector<float> L; if (sliding) hold(); int k = 0; for (double q = 0; q < 6; q += 0.06){ if (sliding) km(tile(k++ % 8)); A.renderOffline(0.06, &L); A.timerTick(); sc.frame(); } if (sliding){ km(key()); ku(key()); }
        float worst = 0; bool fin = true; for (size_t j = 2; j < L.size(); j++){ fin = fin && std::isfinite(L[j]); worst = jmax(worst, std::abs(L[j] - 2 * L[j - 1] + L[j - 2])); } return fin ? worst : 99.f; };
      for (int only : { 0, 3, 4 }){   // a drum, a bass line, chords
        float still = 0; for (int q = 0; q < 3; q++) still = jmax(still, rough(false, only));   // untouched, it differs from run to run (0.07 to 0.25): the sharpest of three
        const float slid = rough(true, only);
        check(slid < still * 1.5f + 0.02f, "ring " + String(only + 1) + " alone: the sound while sliding is as smooth as untouched (sharpest corner " + String(slid, 3) + " against " + String(still, 3) + ")");
      }
      A.loadPreset("Live"); A.select(0); if (!A.playing()) A.toggle(); pump(0.1);
      A.edit([](Engine& E, Sound&){ E.keepSeed = -1; }, false);
      double open = 0, swap = 0; for (int q = 0; q < 10; q++){ const double a = Time::getMillisecondCounterHiRes(); K.open(); open = jmax(open, Time::getMillisecondCounterHiRes() - a); K.cancel(); }
      hold(); for (int q = 0; q < 40; q++){ const double a = Time::getMillisecondCounterHiRes(); km(tile(q % 8)); swap = jmax(swap, Time::getMillisecondCounterHiRes() - a); } km(key()); ku(key());
      std::printf("     the tiles worked out and opened in %.2f ms at worst; a new tile heard and shown in %.2f\n", open, swap);
    }
    {   // the open row, and both on their sides: the same key, never over the ring, big enough for a thumb
      for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 891, 411 } }) for (int z : { 3, 1 }){
        v.setSize(sz.first, sz.second); v.resized(); A.select(0); if (z == 3) R.setZoom(3); else R.toRow(); pump(0.3); euclid4(); const auto was = ring(0); const int u = A.undoDepth();
        hold(); const bool clear = K.isOpen() && !F.getBounds().intersects(R.getBounds()) && !K.getBounds().intersects(R.getBounds()); bool big = K.getHeight() >= 44 && K.getWidth() >= 44;
        for (int k = 0; k < 8; k++) big = big && F.tileRect(k).getWidth() >= 44 && F.tileRect(k).getHeight() >= 44 && F.getLocalBounds().toFloat().contains(F.tileRect(k));
        km(tile(7)); pump(0.03); const bool reply = ring(0).mode == euclid::Mode::Reply; km(key()); ku(key()); pump(0.05); const bool back = same(ring(0), was);
        hold(); km(tile(1)); ku(tile(1)); pump(0.05); const bool steps = ring(0).mode == euclid::Mode::Grid && A.undoDepth() == u + 1; A.undo(); pump(0.05);
        for (auto* ch : sc.panel.getChildren()) if (ch->isVisible()) big = big && ch->getHeight() >= 44 && ch->getWidth() >= 44 && sc.panel.getLocalBounds().contains(ch->getBounds());
        if (!(clear && big && reply && back && steps)){ std::printf("     (clear %d big %d reply %d back %d steps %d)", clear, big, reply, back, steps); for (auto* ch : sc.panel.getChildren()) if (ch->isVisible()) std::printf(" %dx%d", ch->getWidth(), ch->getHeight()); std::printf("\n"); }
        check(clear && big && reply && back && steps, String(z == 3 ? "the big ring" : "the open row") + (sz.first < sz.second ? " upright" : " on its side") + ": the same key; nothing over the ring, nothing under 44 px");
      }
      sc.foot = 32; v.setSize(411, 891); v.resized(); const int gap = sc.getHeight() - K.getBottom(); R.setZoom(3); pump(0.2); const auto nb = sc.notBack();
      check(gap >= 32 && nb.contains(K.getScreenBounds()) && nb.getX() == sc.getScreenX() && nb.getRight() == sc.getScreenBounds().getRight() && !nb.intersects(R.getScreenBounds()), "the keys end " + String(gap) + " px up, clear of the home swipe; Back is kept off their row, edge to edge");
      sc.foot = 0; v.resized();
    }
    {   // hold the centre, the first time: the Harmony page has a size to slide in to
      sc.back(); sc.back(); pump(0.2); MainView fresh; fresh.useNew = true; fresh.setSize(411, 891); fresh.resized(); fresh.screen.rings.onHoldHub();
      HarmonyPage* hp = nullptr; std::function<void(Component&)> find = [&](Component& cc){ for (auto* ch : cc.getChildren()){ if (auto* x = dynamic_cast<HarmonyPage*>(ch)) hp = x; find(*ch); } }; find(fresh.screen.ctx);
      const auto to = hp ? Desktop::getInstance().getAnimator().getComponentDestination(hp) : Rectangle<int>();
      check(hp && hp->isVisible() && to.getWidth() > 300 && to.getHeight() > 400, "hold the middle: the Harmony page fills its card (" + String(to.getWidth()) + "x" + String(to.getHeight()) + ")");
    }
    v.setSize(412, 915); v.resized(); pump(0.05); if (R.zoom() != 0){ R.setZoom(0); pump(0.3); }
    if (!A.playing()) tap(R, R.hubCentre()); A.loadPreset("Live"); pump(0.2);
    }
    if (part.isEmpty() || part == "fix"){
    // ----- an empty pattern, hits by hand, scenes with their mutes -----
    using RV = eui::RingsView; auto& K = sc.faceR;
    auto shut = [&]{ for (int k = 0; k < 8 && (R.zoom() != 0 || sc.page || sc.sheet); k++){ if (R.zoom() == 1 && !R.rowOpen() && !sc.page) tap(sc.top.zRings, { 10, 10 }); else sc.back(); pump(0.1); R.settle(); } };
    auto toRow = [&](int i){ shut(); tap(sc.top.zMatrix, { 10, 10 }); pump(0.25); tap(R, { 200.f, R.rowArea(i).getCentreY() }); pump(0.1); R.settle(); };
    auto hits = [&](int i){ int n = 0; for (int k = 0; k < ring(i).n; k++) n += bit(i, k) ? 1 : 0; return n; };
    auto deck = [&](const String& t){ HwKey* out = nullptr; for (auto* c : sc.deck.getChildren()) if (auto* k = dynamic_cast<HwKey*>(c)) if (k->isVisible() && k->text == t) out = k; return out; };
    auto press = [&](const String& t, bool hold = false){ if (auto* k = deck(t)){ const Point<float> c(10, 10); if (hold){ if (k->onHold) k->onHold(); } else tap(*k, c); }   // (a key's own hold timer needs the message loop, which isn't running here)
      pump(0.04); };
    v.setSize(411, 891); v.resized(); pump(0.1); if (A.playing()) A.toggle(); pump(0.05); shut();
    {   // the opening: over everything until it's done, touches go through it, it lands on the rings
      A.loadPreset("Live"); pump(0.1); R.settle(); v.open(); v.resized(); auto* o = v.opening.get(); const auto S = R.still();
      const bool shown = o && o->isVisible() && o->getBounds() == v.getLocalBounds() && v.getChildComponent(v.getNumChildComponents() - 1) == o;
      const bool through = v.getComponentAt(sc.top.zMatrix.getBounds().getCentre() + v.getLocalPoint(&sc.top, Point<int>())) != o;
      int inked = 0; { const auto im = o->createComponentSnapshot(o->getLocalBounds()); const auto c = o->getLocalBounds().getCentre(); inked = im.getPixelAt(c.x, c.y - (int)eui::Mark::RADIUS) == eui::Mark::ink() ? 1 : 0; }   // (the mark's first hit, where Android's own picture has it)
      int frames = 0; while (!o->over() && frames < 200){ o->go(1 / 60.0); frames++; }
      int hitsNow = 0, hitsSeen = 0; for (int i = 0; i < (int)A.view.rings.size(); i++) for (int k = 0; k < jmin(64, ring(i).n); k++) hitsNow += bit(i, k) ? 1 : 0; for (auto& r : S.rings) hitsSeen += (int)r.hits.size();
      check(shown && through && inked && frames > 55 && frames < 70 && S.rings.size() == A.view.rings.size() && hitsSeen == hitsNow && hitsNow > 0, "the opening: the mark first, over it all, touches go through it, " + String(frames) + " frames at 60 a second, " + String(hitsSeen) + " hits of " + String(hitsNow));
      v.opening.reset();
      // Android's own picture still in front, and the window not yet the whole display: the mark holds, in the display's middle, then it goes
      v.open(); v.resized(); o = v.opening.get(); bool gone = false; Point<float> mid = o->getLocalBounds().toFloat().getCentre().translated(0, 40); o->ready = [&]{ return gone; }; o->middle = [&]{ return mid; };
      auto hitAt = [&](Point<float> c){ const auto im = o->createComponentSnapshot(o->getLocalBounds()); return im.getPixelAt(roundToInt(c.x), roundToInt(c.y - eui::Mark::RADIUS)) == eui::Mark::ink(); };
      for (int k = 0; k < 30; k++) o->go(1 / 60.0);
      const bool held = hitAt(mid); mid = o->getLocalBounds().toFloat().getCentre(); o->go(1 / 60.0); const bool moved = hitAt(mid);
      gone = true; int then = 0; while (!o->over() && then < 200){ o->go(1 / 60.0); then++; }
      v.opening.reset(); v.open(); o = v.opening.get(); o->ready = []{ return false; }; int never = 0; while (!o->over() && never < 400){ o->go(1 / 60.0); never++; }
      check(held && moved && then > 55 && then < 70 && never > 120 && never < 140, "the opening waits for Android's picture to go, its mark where that one is; if it's never told, it goes after " + String((never - then) / 60.0, 1) + " s");
      v.opening.reset(); }
    {   // a camera in the screen: the keys stay where they are when it's between them (the Pixels), and make room when it's on one
      const bool up = sc.clearAt({ 206, 25 }) && !sc.clearAt({ 30, 25 }) && !sc.clearAt({ 380, 25 }) && 206 > sc.top.getX() + sc.top.zRing.getRight() + 12 && 206 + 12 < sc.top.getX() + sc.top.menu.getX() && !sc.top.menu.getBounds().contains(206 - sc.top.getX(), 22);
      v.setSize(891, 411); v.resized(); const bool side = sc.clearAt({ 25, 206 }) && !sc.clearAt({ 866, 206 }) && !sc.clearAt({ 25, 25 }); v.setSize(411, 891); v.resized();
      check(up && side, "a camera between the keys moves nothing; one on a key gets its room"); }
    {   // our own demos, from files: every ring with its sound, saved and opened the same
      for (const char* n : { "Drum and bass", "Breakcore", "Junglist drill", "Breaking dark", "Machine code", "Soft drill" }){ const bool mine = String(n) == "Junglist drill" || String(n) == "Breaking dark", listed = App::demos().contains(n) == mine && A.presets().contains(n) == mine; A.loadPreset(n); pump(0.1); int rings = 0, syn = 0; A.read([&](const Engine& E, const Sound& S){ rings = (int)E.rings.size(); for (auto& r : S.rings) syn += r.hasSyn; });
        const String a = A.currentJson(); A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"x\",\"pattern\":" + a + "}", "x.json"); pump(0.05); const String b = A.currentJson();
        check(listed && rings == 8 && syn == (String(n) == "Soft drill" ? 6 : String(n) == "Machine code" ? 8 : 4) && a == b, String(n) + (mine ? ": a demo, " : ": ours, not in the app, ") + String(rings) + " rings, " + String(syn) + " synths, saved and opened the same"); }
      { String want; for (auto& n : App::demos()) want << n << ", "; check(want == "Midnight dubbie full, London culling full, Broken techno, Junglist drill, Breaking dark, Patch garden, ", "the demos: " + want); }
      // a whole song from the menu: on SONG, from its first section, going on to the next by itself; also over a pattern that plays; and a pattern after it is no song
      for (const char* n : { "Midnight dubbie full", "London culling full" }) for (const bool over : { false, true }){
        if (A.playing()) A.toggle(); A.loadPreset("Broken techno"); if (sc.songUp()) sc.openSong(false); if (over) A.toggle(); pump(0.05);
        A.loadPreset(n); pump(0.05); const bool lit = A.view.pieceOn; sc.top.onSong(); if (!A.playing()) A.play(); pump(0.05);
        const bool page = sc.songUp() && !sc.liveUp(), first = A.view.pieceRow == 0; int most = 0; double t = 0; for (; t < 30 && most < 1; t += 0.25){ A.renderOffline(0.25); A.timerTick(); most = jmax(most, A.view.pieceRow); }
        A.toggle(); const String a = A.currentJson(); A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"x\",\"pattern\":" + a + "}", "x.json"); pump(0.05); const bool same = A.currentJson() == a;
        A.loadPreset("Junglist drill"); sc.openSong(false); if (!A.playing()) A.toggle(); pump(0.05); const bool after = !A.view.pieceOn && A.view.part == 0; A.toggle();
        check(lit && page && first && most == 1 && same && after, String(n) + (over ? ", over a pattern that plays" : "") + ": plays as a song on SONG, from the first section to the second (" + String(t, 1) + " s), saved and opened the same" + (lit && page && first && same && after ? String() : " [" + String((int)lit) + String((int)page) + String((int)first) + String((int)same) + String((int)after) + "]")); }
      { A.loadPreset("Midnight dubbie full"); bool all = true, own = true; A.read([&](const Engine&, const Sound& S){ all = S.kit == "yard" && !S.ownKitSound(4); for (int i = 0; i < 8; i++) all = all && S.kitSample(i) != nullptr; for (int i = 5; i < 8; i++) own = own && S.ownKitSound(i) && S.kitSample(i) != S.kitSample(i % 4); }); check(all && own, "Midnight dubbie full: its own kit, Scrapyard, is in the app, rings 6 to 8 with sounds of their own"); }
      { if (A.playing()) A.toggle(); A.loadPreset("Junglist drill"); A.edit([](Engine& E, Sound&){ E.bpm = 151; }); const String was = A.currentJson(); A.toggle(); pump(0.2); String no;   // Undo after a whole song: the pattern as it was, and no song
        for (const char* n : { "Midnight dubbie full", "London culling full" }){ A.loadPreset(n); pump(0.3); A.undo(); pump(0.1); A.refresh(); if (!A.playing()) no << " stopped"; if (A.view.pieceOn) no << " still a song"; if (A.view.pattern != "Junglist drill") no << " " << A.view.pattern; }
        A.toggle(); if (A.currentJson() != was) no << " changed"; check(no.isEmpty(), "Undo after a whole song: the pattern from before, playing on, and no song" + no); }
      sc.openSong(false); A.loadPreset("Jungle"); check(A.view.pattern == "Junglist drill", "by its old name: the same demo"); A.loadPreset("Dark breaks"); check(A.view.pattern == "Breaking dark", "and the other");
      while (A.canUndo()) A.undo(); }
    {   // Empty: Start's rings and sounds, nothing in them, whatever was there before
      const auto names = A.presets(); SongPage page; page.setSize(383, 640); page.resized(); Btn* first = nullptr;
      std::function<void(Component&)> find = [&](Component& c){ for (auto* ch : c.getChildren()){ if (!first) if (auto* b = dynamic_cast<Btn*>(ch)) first = b; find(*ch); } }; find(page);
      auto rings = [&]{ StringArray o; A.read([&](const Engine& E, const Sound& S){ for (size_t i = 0; i < E.rings.size(); i++){ const auto& t = E.rings[i]; const auto& x = S.rings[i]; o.add(String(t.n) + "/" + String(t.r) + "/" + String(t.ch) + "/" + String(t.note) + "/" + String(t.role) + "/" + (x.hasSyn ? String(x.syn.k) + String(x.syn.m) : String("kit")) + "/" + String(x.vol, 2)); } }); return o; };
      A.loadPreset("Start"); const auto was = rings(); const int startHits = hits(0) + hits(1);
      A.loadPreset("Drone"); if (first) first->onClick(); pump(0.1); int h = 0; bool euclid = true; for (int i = 0; i < 4; i++){ pump(0.01); h += hits(i); euclid = euclid && ring(i).mode == euclid::Mode::Euclid && !ring(i).mute; }
      check(names[0] == "Empty" && first && first->text == "EMPTY" && A.patternName() == "Empty" && startHits > 0 && h == 0 && euclid && rings() == was && was.size() == 4, "Patterns: Empty comes first: Start's four rings and sounds, no hits (" + String(startHits) + " in Start's first two)");
      const String j = A.currentJson(); A.loadPreset("Live"); check(A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"e\",\"pattern\":" + j + "}", "e.json") && rings() == was && hits(0) == 0, "saved and opened again: still empty"); A.loadPreset("Empty"); pump(0.1);
    }
    {   // hits put in by hand
      bool each = true; String got;
      for (int where = 0; where < 3; where++){
        A.loadPreset("Empty"); A.select(0); pump(0.05); if (where < 2) toRow(0); else { shut(); tap(R, R.stepCentre(0, 1)); pump(0.2); R.settle(); }
        const int u = A.undoDepth(); auto at = [&](int p){ return where == 2 ? R.keyCentre(p) : R.openCell(p).getCentre(); };
        if (where == 1){ dragPath(R, { at(0), at(1), at(2), at(3) }, 0); pump(0.05); } else { tap(R, at(0)); pump(0.04); }
        const bool one = A.undoDepth() == u + 1 && ring(0).mode == euclid::Mode::Grid && hits(0) == (where == 1 ? 4 : 1); if (where != 1) for (int p : { 4, 8, 12 }){ tap(R, at(p)); pump(0.03); }
        const String say = K.value(); const bool four = hits(0) == 4 && say == "By hand" && A.undoDepth() == u + (where == 1 ? 1 : 4); while (A.undoDepth() > u) A.undo(); pump(0.05);
        const bool back = ring(0).mode == euclid::Mode::Euclid && ring(0).k == 0 && hits(0) == 0 && K.value() == "Euclid 0/16"; got << " " << say; if (!(one && four && back)){ each = false; got << " (" << (int)one << (int)four << (int)back << ")"; }
      }
      check(each, "hits tapped or painted into an empty ring, in the row and round the big one: By hand from the first, and each touch still one undo step (" + got.trim() + ")");
      toRow(1); A.edit([](Engine& E, Sound&){ E.rings[1].so.d = 0; E.setMode(1, euclid::Mode::Stoch); E.ringChanged(1); E.rings[1].sq.assign(16, {}); }); pump(0.05); const int none = hits(1); tap(R, R.openCell(3).getCentre()); pump(0.04); const bool st = ring(1).mode == euclid::Mode::Grid && hits(1) == 1; A.undo(); A.undo(); pump(0.05);
      check(none == 0 && st, "any generator that gives none, not only Euclid's");
      R.onHoldStep(1, 5); pump(0.05); tap(sc.panel.onOff, { 10, 10 }); pump(0.04); const bool ed = ring(1).mode == euclid::Mode::Grid && hits(1) == 1; A.undo(); sc.panel.onDone(); pump(0.05); check(ed && ring(1).mode == euclid::Mode::Euclid, "ON, in the step's own controls: the same");
      A.edit([](Engine& E, Sound&){ E.rings[1].k = 3; E.ringChanged(1); }); pump(0.05); int p = 0; while (p < 16 && bit(1, p)) p++; tap(R, R.openCell(p).getCentre()); pump(0.04); check(ring(1).mode == euclid::Mode::Euclid && hits(1) == 4 && ring(1).cells[(size_t)p].pin == 1, "a generator with hits of its own keeps them: yours over it, still Euclid"); A.undo(); A.undo();
      A.edit([](Engine& E, Sound&){ auto& t = E.rings[1]; t.k = 0; for (int k : { 0, 4, 8, 12 }){ t.cells[(size_t)k].pin = 1; } E.ringChanged(1); }); A.select(1); pump(0.05); const String old = K.value(); A.undo(); pump(0.03);
      check(!old.startsWith("Euclid 0"), "an old pattern with four of yours over an empty generator says so (" + old + ")");
      const auto c = K.getLocalBounds().toFloat().getCentre(); K.mouseDown(ev(K, c, c)); for (int k = 1; k <= 8; k++) K.mouseDrag(ev(K, c.translated((float)k * 8, 0), c)); K.mouseUp(ev(K, c.translated(64, 0), c)); pump(0.05);
      check(ring(1).mode == euclid::Mode::Euclid && ring(1).k > 0 && hits(1) == ring(1).k, "and RHYTHM slid sideways still fills an empty ring evenly (" + K.value() + ")");
    }
    v.setSize(412, 915); v.resized(); A.loadPreset("Live"); pump(0.1);
    {   // the ring keys' names on one line, clear of their lamps, on every width a phone has
      String bad; for (const char* names : { "Pendulum", "Jungle" }){ A.loadPreset(names); pump(0.1);
      for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 412, 915 }, { 393, 852 }, { 384, 832 }, { 360, 740 }, { 891, 411 }, { 740, 360 } }){ v.setSize(w, h); v.resized(); pump(0.05); auto& L = sc.legend; const Font f = eui::theme().ui(12, 800);
        for (int i = 0; i < (int)A.view.rings.size(); i++){ const auto n = L.nameArea(i), l = L.lampArea(i), k = L.rowArea(i).withTrimmedBottom(3); const float need = GlyphArrangement::getStringWidth(f, A.view.rings[(size_t)i].name.toUpperCase()) * HwKey::TIGHT;
          if (need > n.getWidth() + 0.5f || !k.contains(n.withSizeKeepingCentre(n.getWidth(), 12)) || !k.contains(l) || l.withLeft(l.getX() - 4).intersects(n.withSizeKeepingCentre(n.getWidth(), 10))) bad << " " << w << ": " << A.view.rings[(size_t)i].name; } } }
      v.setSize(320, 711); v.resized(); pump(0.05); { auto& L = sc.legend; const Font f = eui::theme().ui(12, 800); for (int i = 0; i < (int)A.view.rings.size(); i++){ const String nm = A.view.rings[(size_t)i].name.toUpperCase(); if (nm.startsWith("SYNTH") && GlyphArrangement::getStringWidth(f, nm) * HwKey::TIGHT > L.nameArea(i).getWidth() + 0.5f) bad << " 320: " << nm << " (" << GlyphArrangement::getStringWidth(f, nm) * HwKey::TIGHT << " of " << L.nameArea(i).getWidth() << ")"; } }   // (Android's biggest display size)
      check(bad.isEmpty(), "every ring's name is on one line of its key, clear of its lamp, from 360 to 915 wide, and SYNTH 2 at 320" + bad); }
    {   // Android's Back: one thing at a time, the topmost first, and out only from the main screen; the music goes on
      v.setSize(411, 891); v.resized(); v.addToDesktop(0); v.setVisible(true); shut(); if (!A.playing()) A.toggle(); pump(0.1); auto* mm = ModalComponentManager::getInstance(); auto open = [&]{ return mm->getNumModalComponents(); };
      check(R.zoom() == 0 && !goBack(v), "Back on the main screen: it leaves Euclid");
      tap(sc.top.zMatrix, { 10, 10 }); pump(0.3); const bool g1 = R.zoom() == 1 && goBack(v); pump(0.3); check(g1 && R.zoom() == 0 && !goBack(v), "Back on the grid: the rings; again: out");
      toRow(1); int n = 0; while (n < 9 && goBack(v)){ n++; pump(0.3); } check(n == 2 && R.zoom() == 0, "Back in an open row: the grid, the rings, out (" + String(n) + ")");
      const int m0 = open(); PopupMenu m, in; in.addItem(1, "One"); in.addItem(2, "Two"); m.addSubMenu("Inside", in); m.addItem(3, "Three"); List::show(m, &sc.top.menu); const int m1 = open(); const String t0 = List::top() ? List::top()->title() : String("none");
      if (auto* l = List::top()) l->pick(0); const String t1 = List::top() ? List::top()->title() : String("none"); const bool b1 = goBack(v); const String t2 = List::top() ? List::top()->title() : String("none"); const int m3 = open(); const bool b2 = goBack(v); const int m4 = open();
      check(m0 == 0 && m1 == 1 && t0.isEmpty() && t1 == "Inside" && b1 && t2.isEmpty() && m3 == 1 && b2 && m4 == 0 && R.zoom() == 0, "Back in a list inside MENU: MENU again; again: closed (" + String(m1) + " '" + t1 + "' " + String(m3) + " " + String(m4) + ")");
      sc.showPatterns(); const int p1 = open(); PopupMenu q; q.addItem(1, "x"); List::show(q, &sc.top.menu); const int p2 = open(); goBack(v); const int p3 = open(); goBack(v); const int p4 = open();
      check(p1 == 1 && p2 == 2 && p3 == 1 && p4 == 0, "Back in a list over Patterns: Patterns; again: closed (" + String(p1) + " " + String(p2) + " " + String(p3) + " " + String(p4) + ")");
      int all = 0; for (int k = 0; k < 3; k++){ if (k == 2) showAudioPage(&v); else if (k) showAbout(&v); else showMidi(&v); all += open() == 1; { AlertWindow box("Sure?", {}, MessageBoxIconType::NoIcon); box.addButton("OK", 1); box.enterModalState(true); all += open() == 2; goBack(v); all += open() == 1; } goBack(v); all += open() == 0; }
      check(all == 12 && !goBack(v) && A.playing(), "Back on a question over MIDI, About or Audio: the question goes, then the page; the music never stopped (" + String(all) + " of 12)");
      v.removeFromDesktop(); }
    {   // MIDI's page with a lot plugged in: as high as it needs to be, scrolling, and no key squeezed
      {   // what JUCE makes of our fonts, bolder or slanted, is still ours: Android has no other to put in its place, and a list with a heading of two words ended Euclid
        auto& L = LookAndFeel::getDefaultLookAndFeel(); auto* aw = dynamic_cast<LookAndFeel_V4*>(&L); String bad; int seen = 0;
        for (const Font& f : { L.getPopupMenuFont(), aw->getAlertWindowTitleFont(), aw->getAlertWindowMessageFont(), eui::theme().ui(12, 500), eui::theme().ui(12, 700), eui::theme().mono(12, 400), eui::theme().mono(12, 600) })
          for (const Font& g : { f.boldened(), f.italicised(), f.boldened().italicised() }){ seen++; const auto t = g.getTypefacePtr(); const bool mono = f.getTypefaceName().startsWith("IBM");
            bool ours = false; for (int w : { 400, 500, 600, 700, 800 }) ours = ours || t == (mono ? eui::theme().mono(12, w) : eui::theme().ui(12, w)).getTypefacePtr(); if (!ours) bad << " " << g.getTypefaceName() << " " << g.getTypefaceStyle(); }
        check(bad.isEmpty() && seen == 21, "a bolder or slanted version of our fonts is one of ours too (a list's heading on a phone)" + bad); }
    { // the OSC box: its keys under its last field, never over it, upright and on its side
      String over; for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 914, 411 }, { 891, 411 }, { 740, 360 } }){ Component on; on.setSize(w, h); std::unique_ptr<AlertWindow> aw(makeOscDialog(h < 500)); on.addChildComponent(*aw); aw->sendLookAndFeelChange();
        int foot = 0, top = 10000; for (auto* k : { "host", "port", "lead" }) if (auto* t = aw->getTextEditor(k)) foot = jmax(foot, t->getBottom()); for (int b = 0; b < aw->getNumButtons(); b++) top = jmin(top, aw->getButton(b)->getY());
        if (top < foot || foot == 0 || aw->getWidth() > w || aw->getHeight() > h) over << " " << w << "x" << h << ": field to " << foot << ", keys from " << top << ", box " << aw->getWidth() << "x" << aw->getHeight(); on.removeAllChildren(); }
      check(over.isEmpty(), "OSC: the box's keys lie under its fields, on its side too" + over); }
      { String wide; for (bool bt : { false, true }) if (const float w = GlyphArrangement::getStringWidth(LookAndFeel::getDefaultLookAndFeel().getPopupMenuFont(), phone::blocked(bt)); w > 411 - 32) wide << " " << w; check(wide.isEmpty(), "a permission that's refused: its line fits the phone" + wide); }
      MidiPage mp; auto keys = [&]{ int low = 9999, foot = 0; for (auto* c : mp.getChildren()) if (c->isVisible()){ low = jmin(low, c->getHeight()); foot = jmax(foot, c->getBottom()); } return std::pair<int, int>{ low, foot }; };
      mp.fit(391, 700); const auto a = keys(); const int h0 = mp.getHeight(); const auto need = a.second; mp.fit(391, need / 2); const auto b = keys();
      check(a.first >= 38 && b.first == a.first && b.second == need && h0 == 700 && mp.getHeight() >= need && mp.getHeight() > need / 2, "MIDI: every key as high in half the room, and the page is higher than it, so it scrolls (" + String(b.first) + " px, page " + String(mp.getHeight()) + " in " + String(need / 2) + ")");
      Viewport vp; Component body; Tabs t({ "a", "b" }); int turned = 0; t.onChange = [&](int){ turned++; }; body.setSize(200, 900); vp.setSize(200, 300); vp.setViewedComponent(&body, false); body.addAndMakeVisible(t); t.setBounds(0, 100, 200, 44);
      t.mouseDown(ev(t, { 150, 20 }, { 150, 20 })); vp.setViewPosition(0, 90); t.mouseUp(ev(t, { 150, 20 }, { 150, 20 })); const int after = turned; tap(t, { 150, 20 }); check(after == 0 && turned == 1, "a page scrolled by a finger on tabs doesn't turn them; a tap does"); }
    }
    if (part.isEmpty() || part == "glass"){
    // ----- the window as Android keeps it: painted only where something changed, it's what painting all of it gives, frame by frame -----
    struct Glass : Component { void paint(Graphics&) override {} } win; const float px = 2.625f; const int gw = 411, gh = 914;
    v.setSize(gw, gh); v.resized(); win.setSize(gw, gh); win.setVisible(true); win.addAndMakeVisible(v); v.setTopLeftPosition(0, 0); v.setCachedComponentImage(new Kept(v));
    Image kept(Image::ARGB, (int)(gw * px), (int)(gh * px), true), all(Image::ARGB, kept.getWidth(), kept.getHeight(), true);
    auto put = [&](Component& c, Image& to, bool whole){ Graphics g(to); g.addTransform(AffineTransform::scale(px)); const double t0 = Time::getMillisecondCounterHiRes(); if (whole) v.paintEntireComponent(g, true); else c.paintEntireComponent(g, true); return Time::getMillisecondCounterHiRes() - t0; };
    // (a colour a step or two of 255 off is how the edges are rounded; what neither paints, a hair at an edge, stays clear)
    auto differs = [&](Rectangle<int>& where){ where = {}; const Image::BitmapData a(kept, Image::BitmapData::readOnly), b(all, Image::BitmapData::readOnly);
      for (int y = 0; y < a.height; y++) if (std::memcmp(a.getLinePointer(y), b.getLinePointer(y), (size_t)a.width * 4) != 0) for (int x = 0; x < a.width; x++) if (const uint8 *p = a.getPixelPointer(x, y), *q = b.getPixelPointer(x, y); *(const uint32*)q != 0 && jmax(std::abs(p[0] - q[0]), std::abs(p[1] - q[1]), std::abs(p[2] - q[2])) > 3) where = where.isEmpty() ? Rectangle<int>(x, y, 1, 1) : where.getUnion({ x, y, 1, 1 });
      return !where.isEmpty(); };
    auto watch = [&](const String& what, int frames, std::function<void(int)> each = {}){ int bad = 0; Rectangle<int> first, w; std::vector<double> t, f;
      for (int k = 0; k < frames; k++){ if (each) each(k); A.renderOffline(0.012); if (k % 3 == 0) A.timerTick(); sc.frame(); t.push_back(put(win, kept, false)); all.clear(all.getBounds()); f.push_back(put(v, all, true)); if (differs(w)){ if (!bad++) first = w; if (bad < 3 && getenv("SHOW")){ for (auto* im : { &kept, &all }){ File f(String(getenv("SHOW")) + "/" + what.retainCharacters("abcdefghijklmnopqrstuvwxyz") + String(k) + (im == &kept ? "a" : "b") + ".png"); f.deleteFile(); FileOutputStream os(f); PNGImageFormat().writeImageToStream(*im, os); } } } }
      std::sort(t.begin(), t.end()); std::sort(f.begin(), f.end());
      check(bad == 0, "the glass: " + what + ": " + (bad ? String(bad) + " of " + String(frames) + " frames other than painting it all, first at " + (first.toFloat() / px).toString() : "the same as painting it all") + " (" + String(t[t.size() / 2], 1) + " ms a frame, all of it " + String(f[f.size() / 2], 1) + ")"); };
    auto evp = [&](Component& c, Point<float> p, Point<float> d){ return ev(c, p, d); };
    A.loadPreset("Pendulum"); if (!A.playing()) A.toggle(); pump(0.4); R.settle();
    watch("the rings", 90);
    {   // stopped, in RINGS: only the light round the triangle is painted, and whatever changes is all of it again
      auto quietNow = [&](int most){ int k = 0; for (; k < most && !R.resting(); k++){ A.renderOffline(0.05); A.timerTick(); sc.frame(); put(win, kept, false); Thread::sleep(1); } return R.resting(); };
      A.toggle(); watch("stopped, the last sounds going", 60); const bool q1 = quietNow(900); watch("stopped, at rest", 40); { double part = 0, whole = 0; for (int k = 0; k < 20; k++){ sc.frame(); part += put(win, kept, false); all.clear(all.getBounds()); whole += put(v, all, true); } check(q1 && R.resting() && part < whole / 4, "stopped, at rest: a frame costs " + String(100 * part / whole, 0) + "% of painting it all"); }
      A.audition(1); watch("stopped, a ring's sound tried out", 60); quietNow(900); A.edit([](Engine& E, Sound&){ E.rings[1].mute = true; }); watch("stopped, one muted", 20); A.undo(); watch("and back", 20); quietNow(900);
      A.select(2); watch("stopped, another ring in hand", 20); quietNow(900); R.touchMacro(0, true); watch("stopped, a macro touched", 20); R.touchMacro(0, false); watch("and let go", 160); quietNow(900);
      A.edit([](Engine& E, Sound&){ E.rings[0].r = 3; E.ringChanged(0); }); watch("stopped, one turned", 60); A.undo(); if (A.addRing()) watch("stopped, one more ring", 60); A.undo(); watch("and gone", 60); A.toggle(); watch("and playing again", 60);
      if (A.playing()) A.toggle(); StringArray never; for (const auto& n : App::demos()){ A.loadPreset(n); if (A.playing()) A.toggle(); R.settle(); if (!quietNow(900)) never.add(n); } check(never.isEmpty(), "every demo stopped comes to rest on the rings" + (never.isEmpty() ? String() : ": not " + never.joinIntoString(", ")));
      A.loadPreset("Pendulum"); if (!A.playing()) A.toggle(); pump(0.4); R.settle(); }
    {   // in a window of the desktop's, where a new place is glided to, as on a phone: it gets there, and only what moves is painted again
      win.addToDesktop(0); auto still = [&](double most){ const double t0 = Time::getMillisecondCounterHiRes(); while (!R.resting() && Time::getMillisecondCounterHiRes() - t0 < most * 1000){ A.renderOffline(0.05); A.timerTick(); sc.frame(); put(win, kept, false); Thread::sleep(12); } return R.resting(); };
      const bool shown = R.isShowing(); if (A.playing()) A.toggle(); R.settle(); String not_; auto on = [&](const char* what){ if (!still(25)) not_ << " " << what; }; on("at first");
      auto go = [&](int n){ for (int k = 0; k < n; k++){ sc.frame(); Thread::sleep(12); } }; R.onHoldRing(1); go(60); const bool big = R.zoom() == 3; sc.top.onBack(); go(60); const bool small = R.zoom() == 0; on("a ring opened and closed");
      v.setSize(gh, gw); v.resized(); for (int k = 0; k < 10; k++) sc.frame(); v.setSize(gw, gh); v.resized(); win.setSize(gw, gh); for (int k = 0; k < 10; k++){ sc.frame(); Thread::sleep(12); } on("the screen turned");
      if (A.removeRing()){ for (int k = 0; k < 10; k++){ sc.frame(); Thread::sleep(12); } on("one ring less"); A.undo(); for (int k = 0; k < 10; k++){ sc.frame(); Thread::sleep(12); } on("and back"); }
      check(shown && big && small && not_.isEmpty(), "stopped, it comes to rest by itself after a ring opened and closed, the screen turned, a ring less and back" + (not_.isEmpty() ? String() : ": NOT after" + not_) + (shown && big && small ? String() : " (the check itself went wrong: " + String((int)shown) + String((int)big) + String((int)small) + ")")); win.removeFromDesktop(); win.setVisible(true); R.settle(); if (!A.playing()) A.toggle(); pump(0.4); R.settle(); }
    tap(sc.top.zMatrix, { 10, 10 }); watch("on its way to the grid", 50); R.settle(); watch("the grid", 120);
    A.toggle(); watch("stopped there", 30); A.toggle();
    A.edit([](Engine& E, Sound&){ E.rings[2].mute = true; E.rings[4].solo = true; }); watch("a ring muted, one solo", 40); A.undo();
    tap(R, { 200.f, R.rowArea(4).getCentreY() }); watch("a row opening", 50); R.settle(); watch("the open row", 120);
    { const auto c = R.openCell(2).getCentre(); int k = 0; watch("a finger on its steps", 60, [&](int q){ k = q; if (q == 0) R.mouseDown(evp(R, c, c)); else if (q < 50) R.mouseDrag(evp(R, c.translated((float)q * 2.5f, 0), c)); else if (q == 50) R.mouseUp(evp(R, c.translated(125, 0), c)); }); }
    { const auto c = R.openCell(0).getCentre(); watch("a value dragged up", 60, [&](int q){ if (q == 0) R.mouseDown(evp(R, c, c)); else if (q < 50) R.mouseDrag(evp(R, c.translated(0, -(float)q), c)); else if (q == 50) R.mouseUp(evp(R, c.translated(0, -50), c)); }); }
    tap(sc.faceS, { 10, 10 }); watch("SOUND's controls", 60);
    tap(sc.panel.look, { 10, 10 }); watch("the Wave view", 90);
    { auto& S = sc.wave->scope; const Point<float> c(S.getWidth() * 0.4f, S.getHeight() * 0.35f); watch("the wave pulled", 60, [&](int q){ if (q == 0) S.mouseDown(evp(S, c, c)); else if (q < 50) S.mouseDrag(evp(S, c.translated((float)q, (float)q * 0.6f), c)); else if (q == 50) S.mouseUp(evp(S, c.translated(50, 30), c)); }); }
    tap(sc.panel.look, { 10, 10 }); watch("and back", 40);
    tap(sc.top.zRings, { 10, 10 }); watch("one ring, big", 90); { const auto c = R.keyCentre(0); watch("a finger on it", 30, [&](int q){ if (q == 0) R.mouseDown(evp(R, c, c)); else if (q == 25) R.mouseUp(evp(R, c, c)); }); }
    A.loadPreset("Drone"); watch("another pattern", 60); while (A.canUndo()) A.undo(); if (A.playing()) A.toggle(); pump(0.05);
    v.setCachedComponentImage(nullptr); win.removeChildComponent(&v);
    }
    if (part.isEmpty() || part == "notes" || part == "sound" || part == "wave" || part == "line" || part == "lanes"){
    // ----- the NOTES and SOUND keys: made like RHYTHM's -----
    auto& F = sc.surface; using rows::midiName;
    auto shut = [&]{ for (int k = 0; k < 8 && (R.zoom() != 0 || sc.page || sc.sheet || !playUp()); k++){ if (R.zoom() == 1 && !R.rowOpen() && !sc.page) tap(sc.top.zRings, { 10, 10 }); else sc.back(); pump(0.1); R.settle(); } };
    auto toRow = [&](int i){ shut(); tap(sc.top.zMatrix, { 10, 10 }); pump(0.25); tap(R, { 200.f, R.rowArea(i).getCentreY() }); pump(0.1); R.settle(); };
    auto mid = [](Component& c){ return c.getLocalBounds().toFloat().getCentre(); };
    auto tile = [&](eui::LivingKey& K, int k){ return K.getLocalPoint(&F, F.tileRect(k).getCentre()); };
    auto kd = [&](eui::LivingKey& K){ K.mouseDown(ev(K, mid(K), mid(K))); };
    auto km = [&](eui::LivingKey& K, Point<float> p){ K.mouseDrag(ev(K, p, mid(K))); };
    auto ku = [&](eui::LivingKey& K, Point<float> p){ K.mouseUp(ev(K, p, mid(K))); };
    auto hold = [&](eui::LivingKey& K){ kd(K); Thread::sleep(200); pump(0.02); };
    auto choose = [&](eui::LivingKey& K, int k){ hold(K); km(K, tile(K, k)); pump(0.02); ku(K, tile(K, k)); pump(0.04); };
    auto side = [&](eui::LivingKey& K, float px, bool up = true){ const auto c = mid(K); kd(K); for (int k = 1; k <= 10; k++) km(K, c.translated(px * (float)k / 10, 0)); pump(0.02); if (up){ ku(K, c.translated(px, 0)); pump(0.04); } };
    auto snd = [&](int i){ euclid::RingSound s; A.read([&](const Engine&, const Sound& S){ s = S.rings[(size_t)i]; }); return s; };
    auto rowNames = [&]{ StringArray o; for (auto* c : sc.panel.getChildren()) if (c->isVisible() && c->getName().isNotEmpty() && !dynamic_cast<HwKey*>(c)) o.add(c->getName()); return o.joinIntoString(" "); };
    auto names = [&]{ StringArray o; for (auto& t : F.tiles()) o.add(t.name); return o.joinIntoString(" "); };
    auto start = [&](int sel, bool playing){ if (A.previewing()) A.cancelPreview(); while (A.canUndo()) A.undo(); A.loadPreset("Start"); if (A.playing() != playing) A.toggle(); A.select(sel); pump(0.05); };
    auto json = [&]{ return A.currentJson(); };         // (what's saved: while a tile is only heard, the ring as it was)
    auto now3 = [&]{ const auto t = ring(3); const auto s = snd(3); const auto& y = s.syn; String o; o << t.role << t.line.n << t.style << t.scale << t.root << "." << t.oct << "." << t.note << "." << t.rp.tr << (s.hasSyn ? String(y.k) : String("kit")) << "." << (int)y.m << (s.choke ? "c" : "-") << (y.hd ? "h" : "-") << s.pitch << "." << (int)y.oc;
      for (double d : { y.ha, y.ti, y.mo, y.pd, y.co, y.sh, y.tm, y.sz, y.sp, y.dn, y.dw, y.rv, s.vol, s.pan }) o << "," << d; return o; };   // (what's heard)
    v.setSize(411, 891); v.resized(); pump(0.1);
    // what both keys have in common with RHYTHM
    auto common = [&](eui::LivingKey& K, const String& name, int count, int keepTile, int face){
      start(3, true); toRow(3);
      { const int u = A.undoDepth(), tk = phone::ticks(); const String j = json(), was = now3(); kd(K); Thread::sleep(80); pump(0.02); const bool early = K.isOpen(); Thread::sleep(120); pump(0.02);
        check(!early && K.isOpen() && (int)F.tiles().size() == count && phone::ticks() == tk + 1 && json() == j, name + " held: its tiles (" + names() + "), a tick; nothing changed");
        std::set<String> heard; int most = 0; bool lit = true; for (int q = 0; q < count * 2; q++){ const int k = q < count ? q : 2 * count - 1 - q; km(K, tile(K, k)); pump(0.02); heard.insert(now3()); lit = lit && F.lit() == k; most = jmax(most, A.undoDepth()); }
        check((int)heard.size() == count && lit && most == u, name + ": each tile slid over is heard, all " + String(count) + " different, no undo steps");
        km(K, tile(K, keepTile)); pump(0.02); const String h = now3(); ku(K, tile(K, keepTile)); pump(0.04);
        check(now3() == h && json() != j && !K.isOpen() && A.undoDepth() == u + 1 && playUp(), name + ": let go: kept as heard (" + K.value() + "), one undo step, the play keys back");
        A.undo(); pump(0.04); if (json() != j){ const String q = json(); int d = 0; while (d < q.length() && q[d] == j[d]) d++; std::printf("     (%s\n      %s)\n", j.substring(d - 60, d + 100).toRawUTF8(), q.substring(d - 60, d + 100).toRawUTF8()); }
        check(json() == j && now3() == was && A.undoDepth() == u, name + ": undone in one, every setting as it was"); }
      { const int u = A.undoDepth(); const String j = json(), was = now3(); hold(K); km(K, tile(K, 2)); pump(0.05); km(K, tile(K, 4)); pump(0.05); km(K, mid(K)); const bool back = now3() == was && K.isOpen(); ku(K, mid(K)); pump(0.04); const bool c1 = back && json() == j && !K.isOpen() && A.undoDepth() == u && playUp();
        hold(K); km(K, tile(K, 1)); pump(0.03); eui::LivingKey::cancelTouch(); pump(0.03); ku(K, tile(K, 1)); pump(0.03); const bool c2 = json() == j && !K.isOpen() && A.undoDepth() == u;
        kd(K); km(K, mid(K).translated(1, -9)); const bool no = K.isOpen(); km(K, mid(K).translated(2, -16)); const bool up = K.isOpen(); km(K, tile(K, 0)); ku(K, tile(K, 0)); pump(0.04); const bool c3 = !no && up && json() == j && now3() == was && A.undoDepth() == u;
        if (!(c1 && c2 && c3)) std::printf("     (back %d, taken away %d, the one it has %d: no %d up %d)\n", c1, c2, c3, no, up);
        check(c1 && c2 && c3, name + ": back on the key, a touch the system takes away, or slid up to the one it has: every setting as it was, no undo step"); }
      { const int u = A.undoDepth(); kd(K); ku(K, mid(K)); pump(0.05); const bool shows = sc.panel.isVisible() && sc.panel.face == face && !K.isOpen(); kd(K); ku(K, mid(K)); pump(0.05); check(shows && playUp() && A.undoDepth() == u, name + " tapped: its controls (again: the play keys), no undo step"); }
      { // another pattern, another ring, an undo, under the finger
        hold(K); km(K, tile(K, 2)); pump(0.03); A.loadPreset("Footwork"); const String foot = json(); pump(0.05); ku(K, tile(K, 2)); pump(0.05); const bool p1 = json() == foot && !K.isOpen() && !A.previewing();
        start(3, true); toRow(3); const String j = json(); hold(K); km(K, tile(K, 1)); pump(0.03); A.select(0); pump(0.05); ku(K, tile(K, 1)); pump(0.05); const bool p2 = json() == j && !K.isOpen(); A.select(3); pump(0.03);
        A.edit([](Engine& E, Sound&){ E.rings[3].ac = 0.4; }); hold(K); km(K, tile(K, 1)); pump(0.03); A.undo(); pump(0.05); ku(K, tile(K, 1)); pump(0.05); const bool p3 = json() == j && !K.isOpen() && !A.previewing();
        if (!(p1 && p2 && p3)) std::printf("     (pattern %d ring %d undo %d)\n", p1, p2, p3);
        check(p1 && p2 && p3, name + ": another pattern, another ring or an undo while a tile is held: the preview ends, nothing of it stays"); }
      { // where it is, how big, upright and on its side, in the row and round the big ring
        bool ok = true; for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 360, 740 }, std::pair<int, int>{ 891, 411 }, std::pair<int, int>{ 914, 411 } }) for (int z : { 0, 3, 1 }){
          v.setSize(sz.first, sz.second); v.resized(); start(3, true); if (z == 1) toRow(3); else { shut(); if (z == 3) R.setZoom(3); } pump(0.1); R.settle(); if (!K.isVisible()) continue;
          const String j = json(), was = now3(); hold(K); bool big = K.isOpen() && !F.getBounds().intersects(R.getBounds()) && !K.getBounds().intersects(R.getBounds()) && K.getHeight() >= 44 && K.getWidth() >= 44;
          for (int k = 0; k < count; k++) big = big && F.tileRect(k).getWidth() >= 44 && F.tileRect(k).getHeight() >= 44 && F.getLocalBounds().toFloat().contains(F.tileRect(k));
          km(K, tile(K, count - 1)); pump(0.03); const bool heard = now3() != was; km(K, mid(K)); ku(K, mid(K)); pump(0.04);
          if (!(big && heard && json() == j)){ ok = false; std::printf("     (%dx%d zoom %d: big %d heard %d back %d)\n", sz.first, sz.second, z, big, heard, json() == j); } }
        check(ok, name + ": upright and on its side, big ring or row: nothing over the ring, no tile under 44 px"); v.setSize(411, 891); v.resized(); }
    };
    if (part.isEmpty() || part == "notes"){
      auto& K = sc.faceN; common(K, "NOTES", 6, 3, 1);
      { start(3, true); toRow(3); hold(K); const auto free = F.tileRect(5); const auto t4 = F.tileRect(4), t2 = F.tileRect(2); check(names() == "Its note Chords Arp Bass Melody Line" && F.columns == 3 && std::abs(free.getY() - t4.getY()) < 1 && std::abs(free.getX() - t2.getX()) < 1 && F.getLocalBounds().toFloat().contains(free),
          "NOTES' tiles: six, three by two"); km(K, mid(K)); ku(K, mid(K)); pump(0.03); }
      { // what's drawn is what plays: the music goes on, and each step's note is one the tile had
        bool all = true; String got; for (int k = 0; k < 6; k++){ start(3, true); toRow(3); pump(0.6); hold(K); km(K, tile(K, k)); pump(0.02); euclid::Ring t = ring(3); auto pic = A.ahead(3, { t }); ku(K, tile(K, k)); pump(0.02);
          int now = 0, tried = 0, right = 0; auto at = [&]{ A.read([&](const Engine& E, const Sound&){ now = E.stepCount(); }); return now; };
          std::map<int, std::set<int>> want; for (auto& e : pic[0].notes) want[e.gs].insert(e.note); const int f = pic[0].from;
          while (at() < f + 10) pump(0.02); const auto later = A.ahead(3, { ring(3) }); std::map<int, std::set<int>> then; for (auto& e : later[0].notes) then[e.gs].insert(e.note);   // (the real engine has played ten steps of it since)
          for (auto& [g, n] : want) if (g > now + 1 && g < f + App::Ahead::STEPS - 1){ tried++; right += then.count(g) && then[g] == n ? 1 : 0; }
          while (at() < f + 24) pump(0.02); pump(0.1); int heard = 0, ok = 0; const int n = ring(3).n; for (auto& [g, ns] : want) if (g > now - n + 3 && g < now - 3){ const String s = R.noteText(3, ((g % n) + n) % n); heard++; bool in = false; for (int x : ns) in = in || s.upToFirstOccurrenceOf("+", false, false) == midiName(x); ok += in ? 1 : 0; }
          got << " " << rows::roleNames()[k] << " " << right << "/" << tried << " " << ok << "/" << heard; if (tried < 3 || right != tried || heard < 1 || (k > 0 && ok != heard)) all = false; }
        check(all, "what each tile draws is what the ring then plays (steps ahead, then steps heard:" + got + ")"); }
      { // in the key: the key and scale of the harmony
        start(3, false); toRow(3); bool in = true; const auto pic = [&](int k){ euclid::Ring t; A.read([&](const Engine& E, const Sound& S){ t = rows::asRole(E, E.rings[3], &S.rings[3], k); }); return A.ahead(3, { t })[0]; };
        int root = 0; A.edit([](Engine& E, Sound&){ E.harm.root = 2; E.harmTouched(false, false); }); A.read([&](const Engine& E, const Sound&){ root = E.harm.root; }); const auto b1 = pic(3); A.edit([](Engine& E, Sound&){ E.harm.root = 7; E.harmTouched(false, false); }); const auto b2 = pic(3);
        in = !b1.notes.empty() && !b2.notes.empty() && b1.notes[0].note % 12 == 2 && b2.notes[0].note % 12 == 7; check(in && root == 2, "Bass follows the key: its first note D in D, G in G");
        A.edit([](Engine& E, Sound&){ auto& t = E.rings[3]; t.k = 0; E.ringChanged(3); }); bool five = true; for (int k = 0; k < 6; k++){ const auto a = pic(k); five = five && a.beats && !a.notes.empty(); } check(five, "a ring with no hits: its tiles still show their notes, on the beats"); }
      { // sideways: octaves
        start(3, true); toRow(3); const int u = A.undoDepth(); const String j = json(); const int n0 = ring(3).note; side(K, 56, false); const int n1 = ring(3).note, u1 = A.undoDepth(); km(K, mid(K).translated(-56, 0)); const int n2 = ring(3).note; ku(K, mid(K).translated(-56, 0)); pump(0.04);
        check(n1 == n0 + 12 && u1 == u && n2 < n0 && (n0 - n2) % 12 == 0 && ring(3).note == n2 && A.undoDepth() == u + 1, "NOTES sideways: an octave up (" + midiName(n1) + "), then down (" + midiName(n2) + "); one undo step"); A.undo(); pump(0.03);
        side(K, 56, false); km(K, mid(K)); ku(K, mid(K)); pump(0.04); check(json() == j && A.undoDepth() == u, "out and back to where it was: no undo step");
        choose(K, 3); const int o0 = ring(3).oct; side(K, 56); check(ring(3).oct == o0 + 1 && K.value() == "Bass oct " + String(o0 + 1), "on Bass: its octave (" + K.value() + ")"); A.undo(); A.undo(); pump(0.03);
        A.edit([](Engine& E, Sound&){ E.setMode(3, euclid::Mode::Reply); E.ringChanged(3); }); pump(0.05); hold(K); const bool shutR = !K.isOpen(); ku(K, mid(K)); kd(K); km(K, mid(K).translated(0, -30)); const bool shutU = !K.isOpen(); ku(K, mid(K).translated(0, -30)); pump(0.03); if (!playUp()) sc.back(); side(K, 56); const int tr = ring(3).rp.tr;
        check(shutR && shutU && tr == 12, "an answering ring plays another's notes: no tiles, sideways still an octave (" + K.value() + ")"); }
      { // tap: the controls
        auto shows = [&](std::function<void(euclid::Ring&)> f){ start(3, true); toRow(3); A.edit([f](Engine& E, Sound&){ f(E.rings[3]); E.ringChanged(3); }); pump(0.04); tap(K, mid(K)); pump(0.06); const String n = rowNames(); tap(K, mid(K)); pump(0.03); return n; };
        const String a = shows([](euclid::Ring& t){ t.role = "note"; t.scale = "off"; }), b = shows([](euclid::Ring& t){ t.role = "note"; t.scale = "min"; }), c = shows([](euclid::Ring& t){ t.role = "arp"; t.style = "up"; });
        check(a == "Scale Note" && b == "Octave Scale Root" && c == "Style Octave", "NOTES tapped: " + a + " / " + b + " / " + c); }
      { // stopped: a tile is heard once
        start(3, false); toRow(3); pump(1.5); std::vector<float> L; hold(K); km(K, tile(K, 1)); A.renderOffline(0.4, &L); float top = 0; for (float x : L) top = jmax(top, std::abs(x)); km(K, mid(K)); ku(K, mid(K)); pump(0.03); check(top > 0.01f && !A.playing(), "stopped, a tile slid over is heard once (" + String(top, 2) + ")"); }
    }
    if (part.isEmpty() || part == "line"){
      // ----- Line: the rhythm says when, a ring of notes inside it which note -----
      auto& K = sc.faceN; using RV = eui::RingsView; const auto LN = [&]{ return ring(3).line; };
      auto big = [&](int face){ shut(); R.setZoom(3); pump(0.1); R.settle(); if (face >= 0) sc.setFace(face); pump(0.05); R.settle(); };
      auto lineOn = [&](bool playing, int face = -1){ start(3, playing); big(-1); choose(K, 5); if (face >= 0) sc.setFace(face); pump(0.05); R.settle(); };
      auto pull = [&](int k, float out){ const auto c = R.innerCentre(k), u = (c - R.hubCentre()) / jmax(1.f, c.getDistanceFrom(R.hubCentre())); std::vector<Point<float>> p; for (int q = 0; q <= 12; q++) p.push_back(c + u * (out * (float)q / 12)); dragPath(R, p, 0); pump(0.04); };
      auto heardNow = [&](double secs){ std::vector<float> L; A.renderOffline(secs, &L); float top = 0; for (float x : L) top = jmax(top, std::abs(x)); return top; };
      auto played = [&](int i, int bars){ const auto a = A.ahead(i, { ring(i) }); std::vector<int> o; if (!a.empty()) for (auto& e : a[0].notes) if (e.gs < a[0].from + bars * 16) o.push_back(e.note); return o; };
      { // on every kind of ring, by its tile, and back by an undo and by Its note
        bool all = true; String said; for (int m = 0; m < 8; m++){ if ((euclid::Mode)m == euclid::Mode::Reply) continue;
          start(3, false); A.edit([m](Engine& E, Sound&){ E.setMode(3, (euclid::Mode)m); if ((euclid::Mode)m == euclid::Mode::Grid) for (int s : { 0, 3, 6, 10, 12 }) E.rings[3].cells[(size_t)s].on = true; E.ringChanged(3); }); big(-1); const String j = json(); const auto was = played(3, 2); const int u = A.undoDepth();
          choose(K, 5); R.settle(); const bool on = LN().n == 5 && R.inner() == RV::Pitch && A.undoDepth() == u + 1 && K.value().startsWith("Line 5 oct "); choose(K, 0); const bool off = LN().n == 0 && R.inner() < 0 && played(3, 2) == was; A.undo(); A.undo(); pump(0.03);
          int right = 0, tried = 0; choose(K, 5); if (A.playing()) A.toggle(); A.toggle(); std::set<int> lit; int prev = -2; bool order = true; for (int q = 0; q < 260; q++){ pump(0.02); const int l = R.state().rings[3].lastLine; if (l != prev && l >= 0){ if (prev >= 0){ tried++; right += l == (prev + 1) % 5 ? 1 : 0; } prev = l; lit.insert(l); } } order = tried >= 5 && right == tried && lit.size() == 5; A.toggle(); A.undo(); pump(0.03);
          if (!(on && off && order && json() == j)){ all = false; said << " mode " << m << ": on " << (int)on << " off " << (int)off << " in order " << right << "/" << tried << " back " << (int)(json() == j); } }
        check(all, "Line on every kind of ring but an answering one: five notes inside, one after another as it plays; Its note, or an undo, and the ring is as it was" + said); }
      { // a note pulled out or in; the lengths; what's heard
        lineOn(false); const int u = A.undoDepth(); const String j = json(); pull(1, 40); const int a = LN().a[1]; const bool one = A.undoDepth() == u + 1; pull(1, -200); const int b = LN().a[1]; const int m3 = LN().a[0]; A.undo(); A.undo(); pump(0.03);
        check(a == 6 && one && b == 0 && m3 == 0 && json() == j, "a note of the line pulled out: two of the scale higher (" + String(a) + "), one undo step; pulled in, down to its lowest and no further");
        pump(1.2); const auto c = R.innerCentre(3); R.mouseDown(ev(R, c, c)); R.mouseUp(ev(R, c, c)); const float top = heardNow(0.4); check(top > 0.01f && json() == j && A.undoDepth() == u && !A.playing(), "tapped: that note is heard (" + String(top, 2) + "), nothing changed");
        int same = 0; const auto st = R.keyCentre(2); const bool was = bit(3, 2); tap(R, st); pump(0.05); same += bit(3, 2) != was; tap(R, st); pump(0.05); same += bit(3, 2) == was; check(same == 2 && LN().n == 5 && LN().a == ring(3).line.a, "the steps outside are still tapped on and off"); while (A.undoDepth() > u) A.undo(); pump(0.03); }
      { // its length: the middle, and the rows
        lineOn(false, 1); const int u = A.undoDepth(); const auto h = R.hubCentre(); dragPath(R, { h, h.translated(0, -10), h.translated(0, -34) }, 0); pump(0.04); const auto l7 = LN(); const int u1 = A.undoDepth(); dragPath(R, { h, h.translated(0, 10), h.translated(0, 50) }, 0); pump(0.04); const int l4 = LN().n; dragPath(R, { h, h.translated(0, -10), h.translated(0, -17) }, 0); pump(0.04);
        check(l7.n == 7 && l7.a[5] == l7.a[0] && l7.a[6] == l7.a[1] && u1 == u + 1 && l4 == 4 && LN().n == 5 && LN().a[4] == 3, "the middle dragged up: two notes more, the line again from its start, one undo step; down three, and up one: the fifth as it was");
        tap(R, h); pump(0.03); const bool plays = A.playing(); tap(R, h); pump(0.03); check(plays && !A.playing(), "the middle tapped: it plays, and stops");
        auto row = [&](const String& n) -> Component* { for (int p = 0; p < 4; p++){ for (auto* q : sc.panel.getChildren()) if (q->isVisible() && q->getName() == n) return q; sc.panel.nextPage(); } return nullptr; };
        auto* n = dynamic_cast<rows::NumRow*>(row("Line")); if (n){ tap(n->key(true), { 10, 10 }); pump(0.04); tap(n->key(true), { 10, 10 }); pump(0.04); tap(n->key(false), { 10, 10 }); pump(0.04); } const bool six = n && LN().n == 6 && LN().a[5] == LN().a[0];
        auto* s = dynamic_cast<rows::SegRow*>(row("On a rest")); if (s) tap(*s, s->chip(1).getCentre()); pump(0.04); const bool goes = s && !LN().waits; auto* o = dynamic_cast<rows::NumRow*>(row("Octave")); const int o0 = ring(3).oct; if (o) tap(o->key(true), { 10, 10 }); pump(0.04);
        check(six && goes && o && ring(3).oct == o0 + 1 && K.value() == "Line 6 oct " + String(o0 + 1), "NOTES' rows for a line: so many notes, waits or goes on, its octave (" + rowNames() + "; " + K.value() + ")");
        A.edit([](Engine& E, Sound&){ E.rings[3].line.n = 1; }); pump(0.05); const auto c1 = R.innerCentre(0); pull(0, 52); const bool one = LN().a[0] == 3 && c1.y < h.y; for (int q = 0; q < 40; q++) if (n) tap(n->key(true), { 10, 10 }); pump(0.04); bool same = LN().n == 32; for (int k = 0; k < 32; k++) same = same && LN().a[(size_t)k] >= 0; check(one && same, "a line of one note, and one of thirty-two: no more"); }
      { // every note under a finger, in the glass, clear of the steps: three sizes
        bool ok = true; String said; for (auto sz : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 640, 360 } }){ v.setSize(sz.first, sz.second); v.resized(); lineOn(false, 1); for (int n : { 1, 5, 8, 16, 32 }){
            A.edit([n](Engine& E, Sound&){ auto& L = E.rings[3].line; L = euclid::NoteLine(); L.n = n; for (int k = 0; k < n; k++) L.a[(size_t)k] = (k * 5) % 15; }); pump(0.05); R.settle(); int got = 0; bool in = tidy(); const auto o = R.hubCentre();
            float rim = 1e6f; for (int s = 0; s < 16; s++) rim = jmin(rim, R.keyCentre(s).getDistanceFrom(o)); for (int k = 0; k < n; k++){ const auto c = R.innerCentre(k); in = in && R.getLocalBounds().toFloat().reduced(4).contains(c) && c.getDistanceFrom(o) < rim - 20 && c.getDistanceFrom(o) > R.innerHub() + 4;
              const int d0 = LN().a[(size_t)k]; const auto all = LN().a; const auto u1 = (c - o) / c.getDistanceFrom(o); dragPath(R, { c, c + u1 * 10.f, c + u1 * 25.f }, 0); pump(0.02); auto now = LN().a; const bool his = now[(size_t)k] == d0 + 1; now[(size_t)k] = d0; got += his && now == all; }
            if (!in || got != n){ ok = false; said << " " << sz.first << "x" << sz.second << " " << n << ": " << got << (in ? "" : " out"); } } }
        v.setSize(411, 891); v.resized(); check(ok, "one to thirty-two notes, four sizes: each inside the steps, and pulled by itself" + said); }
      { // where it shows
        lineOn(false); const bool keys = R.inner() == RV::Pitch; sc.setFace(0); const bool rhythm = R.inner() < 0; sc.setFace(1); const bool notes = R.inner() == RV::Pitch && !R.melodic; sc.setFace(2); const bool sound = R.inner() < 0; sc.setFace(-1); sc.setLock(3, 4); pump(0.04); const bool step = R.inner() < 0; const String r1 = rowNames(); sc.setLock(-1, -1);
        A.edit([](Engine& E, Sound&){ E.setMode(3, euclid::Mode::Grid); E.ringChanged(3); }); pump(0.04); sc.setLock(3, 4); pump(0.04); String r2; for (int p = 0; p < 6; p++){ r2 << rowNames() << " "; sc.panel.nextPage(); } sc.setLock(-1, -1);
        toRow(3); sc.setFace(1); pump(0.05); const bool row = R.inner() < 0 && R.zoom() == 1; if (!(keys && rhythm && notes && sound && step && row)) std::printf("     (keys %d rhythm %d notes %d sound %d step %d row %d)\n", keys, rhythm, notes, sound, step, row); if (r1.contains("Note") || r2.contains("Note") || !r2.contains("Chord")) std::printf("     (%s | %s)\n", r1.toRawUTF8(), r2.toRawUTF8()); check(keys && rhythm && notes && sound && step && row && !r1.contains("Note") && !r2.contains("Note") && r2.contains("Chord") && r2.contains("Accumulate"), "it shows with the play keys and with NOTES; with RHYTHM, SOUND, a step open or in GRID it doesn't. A step has no note of its own then, its chord it has"); }
      { // RANDOM, CAPTURE, EVOLVE; saved and opened; in a part of its own
        lineOn(true, 1); pump(0.5); const auto l0 = LN(); A.randomize(); pump(0.3); const bool shaken = LN().n == 5 && LN().a == l0.a; A.randomBack(); pump(4.4); const auto heard = [&]{ String s; for (int p = 0; p < 16; p++) if (bit(3, p)) s << R.noteText(3, p) << " "; return s; }; const String before = heard(); const int u = A.undoDepth(); const bool did = A.keepRing(3); pump(0.05); const auto t = ring(3);
        String cells; for (int p = 0; p < 16; p++) if (t.cells[(size_t)p].on) A.read([&](const Engine& E, const Sound&){ cells << midiName(E.stepNote(t, t.cells[(size_t)p].deg)) << " "; });
        check(shaken && did && t.mode == euclid::Mode::Grid && t.line.n == 0 && cells == before && before.isNotEmpty() && A.undoDepth() == u + 1 && R.melodic, "RANDOM leaves the line; CAPTURE writes what it played into the steps (" + cells.trim() + ") and the line is gone, one undo step"); A.undo(); pump(0.05); check(LN().n == 5 && LN().a == l0.a && ring(3).mode != euclid::Mode::Grid, "undone: the line again");
        A.edit([](Engine& E, Sound&){ E.rings[3].line.waits = false; E.rings[3].line.a[2] = 11; }); pump(0.03); const String j = json(); const int part0 = A.newPart(); pump(0.05); A.edit([](Engine& E, Sound&){ euclid::lengthTo(E.rings[3].line, 9); }); pump(0.05); const String two = json(); A.loadPattern(two, "x"); pump(0.05); const int n9 = LN().n; const bool w9 = LN().waits, s9 = json() == two, nine = n9 == 9 && LN().a[7] == 11 && !w9 && s9; if (A.playing()) A.toggle(); pump(0.05); A.goPart(0); pump(0.1); const bool five = LN().n == 5 && LN().a[2] == 11;
        if (!nine || !five || part0 != 1) std::printf("     (part %d, %d notes, %d same %d; then %d)\n", part0, n9, (int)w9, (int)s9, LN().n); check(part0 == 1 && nine && five, "saved and opened: nine notes in part B, five in A, as they were"); juce::ignoreUnused(j); }
    }
    if (part.isEmpty() || part == "lanes"){
      // ----- a value with a length of its own: the lit tab tapped again, and a ring inside -----
      using RV = eui::RingsView; auto OW = [&](int l){ return ring(3).own[(size_t)l]; };
      auto big = [&](int face){ shut(); R.setZoom(3); pump(0.1); R.settle(); if (face >= 0) sc.setFace(face); pump(0.05); R.settle(); };
      auto tab = [&](int lane){ for (int go = 0; go < 2; go++){ const auto ch = R.rowChips(); for (int k = 0; k < (int)ch.size(); k++) if (ch[(size_t)k] == lane){ tap(R, R.rowChip(k).getCentre()); pump(0.04); R.settle(); return true; } tap(R, R.rowChip((int)ch.size() - 1).getCentre()); pump(0.04); } return false; };
      auto row = [&](const String& n) -> Component* { for (auto* q : sc.panel.getChildren()) if (q->isVisible() && q->getName() == n && !dynamic_cast<HwKey*>(q)) return q; return nullptr; };
      auto seg = [&](int k){ if (auto* s = dynamic_cast<rows::SegRow*>(row(""))) { tap(*s, s->chip(k).getCentre()); pump(0.05); R.settle(); return true; } return false; };
      auto plus = [&](bool up){ if (auto* n = dynamic_cast<rows::NumRow*>(row("Length"))){ tap(n->key(up), { 10, 10 }); pump(0.04); } };
      auto open = [&](int lane){ sc.setLane(-1); if (R.rowLane != lane) tab(lane); tab(lane); return sc.panel.lane == lane; };
      auto pull = [&](int k, float out){ const auto c = R.innerCentre(k), u = (c - R.hubCentre()) / jmax(1.f, c.getDistanceFrom(R.hubCentre())); std::vector<Point<float>> p; for (int q = 0; q <= 12; q++) p.push_back(c + u * (out * (float)q / 12)); dragPath(R, p, 0); pump(0.04); };
      auto hand = [&](bool playing){ start(3, playing); A.edit([](Engine& E, Sound&){ E.setMode(3, euclid::Mode::Grid); auto& t = E.rings[3]; t.n = 16; t.spd = 1; t.ac = 0; for (int s = 0; s < 16; s++){ auto& c = t.cells[(size_t)s]; c.on = s % 2 == 0; c.vel = 40 + 5 * s; c.prob = 1; c.rat = 1; c.gt = 0; } E.ringChanged(3); }); big(-1); };
      const char* const NAME[4] = { "VELOCITY", "CHANCE", "REPEATS", "GATE" };
      { // tapped again: its page; own length takes the first steps' values; back, the steps' own
        bool all = true; String said; for (int l = 0; l < 4; l++){ hand(false); A.edit([](Engine& E, Sound&){ auto& c = E.rings[3].cells; c[0].vel = 111; c[1].vel = 33; c[2].vel = 77; c[0].prob = 0.5; c[1].prob = 0.25; c[2].prob = 1; c[0].rat = 2; c[1].rat = 4; c[2].rat = 1; c[0].gt = 2; c[1].gt = 0.5; c[2].gt = 0; }); pump(0.03); const String j = json(); const int u = A.undoDepth();
          const bool up = open(l) && sc.panel.isVisible() && !playUp() && sc.panel.done.isVisible() && A.undoDepth() == u && json() == j; const double w[4][3] = { { 111, 33, 77 }, { .5, .25, 1 }, { 2, 4, 1 }, { 2, .5, 0 } }; const bool set = seg(1); const auto L = OW(l); bool took = set && L.n == 3; for (int k = 0; k < 3; k++) took = took && std::abs(L.a[(size_t)k] - w[l][k]) < 1e-9;
          const bool shows = R.inner() == l && A.undoDepth() == u + 1 && row("Length"); plus(true); plus(true); plus(false); const bool four = OW(l).n == 4 && std::abs(OW(l).a[3] - w[l][0]) < 1e-9 && A.undoDepth() == u + 4; tap(sc.panel.done, { 10, 10 }); pump(0.05); const bool shutIt = playUp() && sc.panel.lane < 0 && R.inner() == l;
          open(l); seg(0); const bool back = OW(l).n == 0 && json() == j && R.inner() < 0; tab(l); const bool again = playUp() && sc.panel.lane < 0; for (int k = 0; k < 5; k++) A.undo(); pump(0.03);
          if (!(up && took && shows && four && shutIt && back && again && json() == j)){ all = false; said << " " << NAME[l] << ": " << (int)up << (int)took << (int)shows << (int)four << (int)shutIt << (int)back << (int)again << (int)(json() == j); } }
        check(all, "a tab tapped again, all four: its page; OWN LENGTH has the first three steps' values, + one more from its start, each one undo step; WITH THE STEPS, or tapped once more: as it was" + said); }
      { // pulled; its length in the middle; a step pulled says where it is
        bool all = true; String said; for (int l = 0; l < 4; l++){ hand(false); open(l); seg(1); tap(sc.panel.done, { 10, 10 }); pump(0.04); const int u = A.undoDepth(); const auto w = OW(l); const auto cells = ring(3).cells; pull(1, l < 2 ? -60.f : 60.f); const auto a = OW(l); const bool moved = (l < 2 ? a.a[1] < w.a[1] : a.a[1] > w.a[1]) && a.a[0] == w.a[0] && a.a[2] == w.a[2] && A.undoDepth() == u + 1;
          pull(1, 300); const double top = OW(l).a[1]; pull(1, -500); const double low = OW(l).a[1]; const double hi[4] = { 127, 1, 8, 16 }, lo[4] = { 1, 0, 1, 0 }; const auto h = R.hubCentre(); dragPath(R, { h, h.translated(0, -10), h.translated(0, -34) }, 0); pump(0.03); const bool five = OW(l).n == 5;
          sc.hint.gone(); const auto c = R.keyCentre(4); const auto out = (c - h) / c.getDistanceFrom(h); const int u2 = A.undoDepth(); dragPath(R, { c, c + out * 12.f, c + out * 40.f }, 0); pump(0.02); bool same = true; for (int s = 0; s < 16; s++) same = same && ring(3).cells[(size_t)s].vel == cells[(size_t)s].vel && ring(3).cells[(size_t)s].rat == cells[(size_t)s].rat; const bool told = sc.hint.isVisible() && sc.hint.text.startsWith(NAME[l]) && A.undoDepth() == u2 && same;
          if (!(moved && std::abs(top - hi[l]) < 1e-9 && std::abs(low - lo[l]) < 1e-9 && five && told)){ all = false; said << " " << NAME[l] << ": " << (int)moved << " " << top << " " << low << " " << (int)five << (int)told; } }
        check(all, "its values pulled out and in, to their most and their least, one undo step each; the middle: its length; a step pulled: its own ring is the place" + said); }
      { // what plays is what it says, and the one that plays is the one lit
        hand(true); A.edit([](Engine& E, Sound&){ auto& L = E.rings[3].own[0]; L.n = 3; L.a[0] = 120; L.a[1] = 75; L.a[2] = 30; for (auto& c : E.rings[3].cells) c.on = true; E.ringChanged(3); }); if (A.playing()) A.toggle(); A.toggle(); int right = 0, tried = 0, last = -1; std::set<int> v;
        for (int q = 0; q < 300; q++){ pump(0.02); const auto& L = R.state().rings[3]; if (L.lastStep != last && L.lastStep == L.pos && L.turn >= 0){ last = L.lastStep; tried++; const int at = (int)(L.turn % 3); right += L.lastVel == (at == 0 ? 120 : at == 1 ? 75 : 30) ? 1 : 0; v.insert(L.lastVel); } } A.toggle();
        check(tried > 20 && right == tried && v.size() == 3, "velocity in threes over sixteen steps: the one lit is the one heard (" + String(right) + " of " + String(tried) + ")"); }
      { // every kind of ring; an answering one has none
        bool all = true; String said; for (int m = 0; m < 8; m++){ const bool reply = (euclid::Mode)m == euclid::Mode::Reply; start(3, true); A.edit([m](Engine& E, Sound&){ E.setMode(3, (euclid::Mode)m); if ((euclid::Mode)m == euclid::Mode::Grid) for (int s : { 0, 3, 6, 10, 12 }) E.rings[3].cells[(size_t)s].on = true; E.rings[3].ac = 0; E.ringChanged(3); }); big(-1); const String j = json(); const int u = A.undoDepth();
          open(0); if (reply){ if (sc.panel.lane >= 0 || !playUp() || json() != j){ all = false; said << " answering"; } continue; }
          seg(1); A.edit([](Engine& E, Sound&){ auto& L = E.rings[3].own[0]; L.a[0] = 101; L.a[1] = 55; L.a[2] = 23; }); std::set<int> v; for (int q = 0; q < 330; q++){ pump(0.02); if (R.state().rings[3].lastAt > 0) v.insert(R.state().rings[3].lastVel); } int own = 0; for (int x : { 101, 55, 23 }) own += v.count(x); const bool on = own >= 2 && R.inner() == 0; while (A.undoDepth() > u) A.undo(); if (!on){ all = false; said << " mode " << m << ": " << own; } }
        check(all, "on every kind of ring but an answering one" + said); }
      { // its tab says how long; every value under a finger; nothing over anything; GRID's row
        bool ok = true; String said; for (auto sz : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 640, 360 } }){ v.setSize(sz.first, sz.second); v.resized(); hand(false); for (int l = 0; l < 4; l++) for (int n : { 1, 3, 32 }){ open(l); A.edit([l, n](Engine& E, Sound&){ auto& L = E.rings[3].own[(size_t)l]; L = euclid::InnerLane(); L.n = n; const double V[4][3] = { { 90, 64, 30 }, { .7, .5, .3 }, { 4, 3, 2 }, { 2, 1, .5 } }; for (int k = 0; k < n; k++) L.a[(size_t)k] = V[l][k % 3]; }); pump(0.05); R.settle();
            bool in = tidy() && sc.panel.lane == l && sc.panel.isVisible() && sc.panel.pages() == 1 && sc.panel.done.getHeight() >= 44 && sc.panel.getLocalBounds().contains(sc.panel.done.getBounds()); if (sc.layout() == Screen::Phone || sc.panel.getHeight() >= 180) for (auto* q : sc.panel.getChildren()) if (q->isVisible() && !dynamic_cast<rows::SayRow*>(q)) in = in && q->getHeight() >= 40; int got = 0;
            for (int k = 0; k < n; k++){ const auto c = R.innerCentre(k); const auto o = R.hubCentre(); const auto u1 = (c - o) / c.getDistanceFrom(o); const auto was = OW(l).a; dragPath(R, { c, c - u1 * 10.f, c - u1 * 40.f }, 0); pump(0.02); auto now = OW(l).a; const bool his = now[(size_t)k] < was[(size_t)k]; now[(size_t)k] = was[(size_t)k]; got += his && now == was; }
            if (!in || got != n){ ok = false; said << " " << sz.first << "x" << sz.second << " " << NAME[l] << " " << n << ": " << got << (in ? "" : " out") << " " << sc.panel.pages(); } A.edit([l](Engine& E, Sound&){ E.rings[3].own[(size_t)l].n = 0; }); pump(0.03); } }
        v.setSize(411, 891); v.resized(); check(ok, "four sizes, one to thirty-two values: the page on one page, everything in its place, each value pulled by itself" + said);
        hand(false); toRow(3); open(1); const bool page = sc.panel.lane == 1 && sc.panel.isVisible(); seg(1); const bool set = OW(1).n == 3 && R.inner() < 0; tap(sc.panel.done, { 10, 10 }); pump(0.04); sc.hint.gone(); const auto c = R.openCell(4).getCentre(); dragPath(R, { c, c.translated(0, 12), c.translated(0, 40) }, 0); pump(0.02); const bool told = sc.hint.text.startsWith("CHANCE has its own length") && ring(3).cells[4].prob == 1.0;
        R.setZoom(3); pump(0.1); R.settle(); check(page && set && told && R.inner() == 1, "in GRID's open row the same page; its ring shows in the big one"); }
      { // where it goes: another tab, a step, a key, ... , back
        hand(false); open(0); seg(1); const int u = A.undoDepth(); tab(1); const bool t1 = sc.panel.lane < 0 && playUp() && R.inner() < 0; open(0); sc.setLock(3, 2); pump(0.04); const bool t2 = sc.panel.lane < 0 && sc.panel.editing() && R.inner() < 0; String r; r << rowNames(); int says = 0; for (auto* q : sc.panel.getChildren()) if (auto* s = dynamic_cast<rows::SayRow*>(q)) says += q->isVisible() && s->words() == "Velocity has its own length: 3"; const bool t3 = says == 1 && !r.contains("Velocity"); sc.setLock(-1, -1); pump(0.03);
        open(0); tap(sc.faceN, mid(sc.faceN)); pump(0.05); const bool t4 = sc.panel.lane < 0 && sc.shown == 1; open(0); const bool t5 = sc.panel.lane == 0; sc.back(); pump(0.04); const bool t6 = sc.panel.lane < 0 && sc.shown == 1 && sc.panel.isVisible(); sc.setFace(-1); open(0); sc.top.onRing(1); pump(0.05); const bool t7 = sc.panel.lane < 0; A.select(3); pump(0.05); open(0); R.setZoom(0); pump(0.1); const bool t8 = sc.panel.lane < 0 && playUp() && !R.lanePage; R.setZoom(3); pump(0.1); R.settle(); open(0); sc.openSong(true); pump(0.05); const bool t9 = sc.panel.lane < 0; sc.openSong(false); big(-1);
        if (!(t1 && t2 && t3 && t4 && t5 && t6 && t7 && t8 && t9)) std::printf("     (%d%d%d%d%d%d%d%d%d)\n", t1, t2, t3, t4, t5, t6, t7, t8, t9); check(t1 && t2 && t3 && t4 && t5 && t6 && t7 && t8 && t9 && A.undoDepth() == u, "its page goes with another tab, a step, a key, another ring, the rings, SONG, and Back; a step says its value isn't its own"); }
      { // a line and lanes on one ring, in parts, in a song: saved, opened, undone a touch at a time, CAPTURE, RANDOM
        hand(true); const String j0 = json(); const int u = A.undoDepth(); std::vector<String> was{ j0 }; auto did = [&]{ pump(0.03); was.push_back(json()); }; choose(sc.faceN, 5); did(); pull(2, 40); did(); open(0); seg(1); did(); plus(true); did(); pull(1, -40); did(); tap(sc.panel.done, { 10, 10 }); pump(0.03); open(2); seg(1); did(); pull(0, 40); did(); tap(sc.panel.done, { 10, 10 }); pump(0.03);
        const bool touches = A.undoDepth() == u + (int)was.size() - 1; const String full = json(); const auto t0 = ring(3); bool undo = touches; for (int k = (int)was.size() - 1; k > 0; k--){ undo = undo && json() == was[(size_t)k]; A.undo(); pump(0.02); } undo = undo && json() == j0;
        check(undo, "a line and two lanes on one ring, seven touches: undone one at a time, each as it was" + String(touches ? "" : " (steps " + String(A.undoDepth() - u) + ")"));
        A.loadPattern(full, "x"); A.randomize(); pump(0.2); const auto tr = ring(3); const bool kept = tr.line.n == t0.line.n && tr.own[0].n == 4 && tr.own[2].n == 3 && tr.own[2].a == t0.own[2].a; A.randomBack(); pump(0.05);
        A.loadPattern(full, "x"); if (!A.playing()) A.toggle(); pump(4.5); const auto h0 = ring(3); A.keepRing(3); pump(0.03); const auto g = ring(3); std::set<int> vel; for (int s = 0; s < 16; s++) if (g.cells[(size_t)s].on) vel.insert(g.cells[(size_t)s].vel); const bool wrote = g.line.n == 0 && g.own[0].n == 0 && g.own[2].n == 0 && vel.size() >= 2 && h0.line.n == 5; A.undo(); pump(0.03);
        check(kept && wrote && ring(3).line.n == 5 && ring(3).own[0].n == 4, "RANDOM leaves them, CAPTURE writes them into the steps, undone they're back"); if (A.playing()) A.toggle(); pump(0.05);
        A.loadPattern(full, "x"); pump(0.03); const auto bare = [](euclid::Ring t){ String s; s << t.line.n << (t.line.waits ? "w" : "g"); for (int k = 0; k < t.line.n; k++) s << "," << t.line.a[(size_t)k]; for (auto& L : t.own){ s << "|" << L.n; for (int k = 0; k < L.n; k++) s << "," << L.a[(size_t)k]; } return s; }; const String a0 = bare(ring(3)); A.newPart(); pump(0.03); A.edit([](Engine& E, Sound&){ euclid::lengthTo(E.rings[3].own[0], 7); euclid::lengthTo(E.rings[3].line, 3); }); pump(0.03); const String b0 = bare(ring(3)); A.addSection(1, { 1, 2, 0, 0 }); pump(0.03); const String two = json(); const size_t rows = A.piece().rows.size();
        A.loadPreset("Start"); A.loadPattern(two, "x"); pump(0.05); const bool same = json() == two && bare(ring(3)) == b0; A.goPart(0); pump(0.05); check(same && bare(ring(3)) == a0 && a0 != b0 && rows > 1 && A.piece().rows.size() == rows, "in two parts of a song, each its own, saved and opened: the same (" + a0 + " / " + b0 + ")"); }
      { // a line and a value with its own length on one ring, in two parts, in a song: saved, opened, exported, and all of it undone a touch at a time
        hand(false); if (R.rowLane != 0) tab(0); std::vector<String> was; std::vector<String> what; auto touch = [&](const char* n, std::function<void()> f){ const String b = json(); const int u = A.undoDepth(); f(); pump(0.04); R.settle(); if (A.undoDepth() != u + 1 || json() == b) what.push_back(String(n) + " " + String(A.undoDepth() - u)); was.push_back(b); }; const int u0 = A.undoDepth();
        touch("Line", [&]{ sc.setFace(-1); choose(sc.faceN, 5); }); touch("its note", [&]{ pull(1, 52); }); touch("own length", [&]{ open(0); seg(1); }); touch("its value", [&]{ pull(1, -60); }); tap(sc.panel.done, { 10, 10 }); pump(0.04); touch("its key", [&]{ open(0); plus(true); }); tap(sc.panel.done, { 10, 10 }); pump(0.04);
        const auto LA = ring(3).line; const auto VA = OW(0); touch("+", [&]{ tap(sc.letters, sc.letters.plus().getCentre().toFloat()); }); if (A.view.parts != 2) what.push_back("no part B"); touch("B's line", [&]{ R.setZoom(3); R.settle(); pull(2, 52); }); const auto LB = ring(3).line;
        touch("B's length", [&]{ open(0); plus(false); }); tap(sc.panel.done, { 10, 10 }); pump(0.04); const auto VB = OW(0); touch("a section", [&]{ sc.openSong(true); sc.setSide(false); sc.song.pick(1); tap(*sc.songKeys.copy, { 10, 10 }); }); touch("its silence", [&]{ tap(sc.song, sc.song.block(0, 1).getCentre().toFloat()); });
        for (int k = 0; k < 3; k++) touch("shorter", [&]{ auto w = A.piece().rows[(size_t)k]; w.b = 1; A.setSection(k, w); }); sc.openSong(false);
        A.goPart(0); A.goPart(1); pump(0.03); const String full = json(); const File f = A.exportFile(); const String said = f.loadFileAsString(); check(what.empty() && was.size() == 13 && LA.n == 5 && VA.n == 4 && LB.a != LA.a && VB.n == 3, "a line and a length of its own on one ring, in A and in B, and a song of them: thirteen touches, an undo step each" + [&]{ String o; for (auto& w : what) o << " (" << w << ")"; return o; }());
        { const File to = File::getSpecialLocation(File::tempDirectory).getChildFile("euclid-both-" + String(Random::getSystemRandom().nextInt(1 << 30))); ExportSpec sp; sp.song = true; sp.loop = false; sp.mix = true; sp.midi = true; auto* x = A.startExport(sp, to); while (!x->done) Thread::sleep(4); std::vector<int> v, n; const String name = A.view.rings[3].name;
          for (auto& q : x->files) if (q.hasFileExtension("mid")){ MidiFile m; FileInputStream in(q); if (m.readFrom(in)) for (int t = 0; t < m.getNumTracks(); t++){ String tn; for (auto* e : *m.getTrack(t)) if (e->message.isTrackNameEvent()) tn = e->message.getTextFromTextMetaEvent(); if (tn.containsIgnoreCase(name)) for (auto* e : *m.getTrack(t)) if (e->message.isNoteOn()){ v.push_back(e->message.getVelocity()); n.push_back(e->message.getNoteNumber()); } } }
          bool right = x->error.isEmpty() && v.size() == 24; for (int k = 0; right && k < 8; k++) right = v[(size_t)k] == (int)VA.a[(size_t)((k * 2) % 4)]; for (int k = 0; right && k + 5 < 8; k++) right = n[(size_t)k] == n[(size_t)k + 5]; std::set<int> d(v.begin(), v.begin() + jmin<int>(8, (int)v.size())), e(v.begin() + jmin<int>(8, (int)v.size()), v.end()); String o; for (int q : v) o << q << " "; o << "/ "; for (int q : n) o << q << " ";
          check(right && d.size() == 2 && e.size() == 3, "exported, the song's MIDI has them: the line in fives, the velocity in fours, then B's in threes (" + o.trim() + ")"); A.exporter.reset(); to.deleteRecursively(); }
        A.toggle(); A.playPiece(true, 0); pump(1.0); A.toggle(); A.playPiece(false); pump(0.05); int back = 0; A.goPart(1); pump(0.03); const bool kept = json() == full; for (int k = (int)was.size(); --k >= 0; ){ A.undo(); pump(0.03); back += json() == was[(size_t)k]; } check(kept && back == (int)was.size() && A.undoDepth() == u0, "played, stopped (nothing changed by it), and undone one touch at a time: " + String(back) + " of " + String((int)was.size()) + " as they were");
        A.loadPreset("Live"); const bool in = A.importText(said, "x"); pump(0.05); const auto a = A.view.part; A.goPart(0); pump(0.03); const auto l1 = ring(3).line; const auto v1 = OW(0); A.goPart(1); pump(0.03); const auto l2 = ring(3).line; const auto v2 = OW(0); check(in && l1.n == LA.n && l1.a == LA.a && v1.n == VA.n && l2.a == LB.a && v2.n == VB.n && A.piece().rows.size() == 3 && A.piece().rows[0].m >= 0 && a == 1, "SHARE FILE, opened again: both parts, their lines and lengths, and the song"); f.deleteFile();
        const String link = A.shareLink(); A.loadPreset("Start"); const bool got = A.openLink(link); pump(0.05); check(got && A.view.parts == 1 && ring(3).line.a == LB.a && OW(0).n == VB.n, "a link: the part that plays, its line and its length with it"); A.setSong({}); A.loadPreset("Start"); while (A.canUndo()) A.undo(); }
    }
    if (part.isEmpty() || part == "sound"){
      auto& K = sc.faceS; common(K, "SOUND", 8, 1, 2);
      auto bad = [](const String& s){ return s.containsIgnoreCase("plaits") || s.containsIgnoreCase("braids") || s.containsIgnoreCase("beads"); };
      { start(3, true); toRow(3); hold(K); check(names() == "Kit Bass Pluck Bell String Pad Noise Grains" && F.columns == 4 && F.lit() < 0, "SOUND's tiles: " + names()); km(K, mid(K)); ku(K, mid(K)); pump(0.03); }
      { // everything about the sound that isn't the sound itself stays; a cancel has all of it
        start(3, true); A.edit([](Engine& E, Sound& S){ auto& r = S.rings[3]; r.vol = 0.7; r.pan = -0.3; r.rev = 0.4; r.dly = 0.2; r.bds = 0.1; r.pitch = 5; r.choke = false; r.ins[0] = euclid::insNew("filter"); r.insOn[0] = true; euclid::ModRoute m; m.s = "lfo1"; m.d = "s.pan"; m.a = 0.5; E.rings[3].mod.routes.push_back(m); }); toRow(3); pump(0.1);
        const String j = json(); const auto was = snd(3); hold(K); bool kept = true; for (int k : { 1, 4, 7, 6, 2, 0, 5 }){ km(K, tile(K, k)); pump(0.04); const auto s = snd(3); kept = kept && s.vol == was.vol && s.pan == was.pan && s.rev == was.rev && s.dly == was.dly && s.bds == was.bds && s.insOn == was.insOn && ring(3).mod.routes.size() == 1; } km(K, mid(K)); ku(K, mid(K)); pump(0.04);
        check(kept && json() == j, "a sound chosen: its level, pan, sends, inserts and routes stay; cancelled: the pattern letter for letter"); }
      { // from every engine to every tile, and undone
        bool ok = true; String said; for (int from = 1; from < sounds::N; from++) for (int k = 0; k < sounds::N; k += (from == 1 ? 1 : 3)){ start(3, true); toRow(3); choose(K, from); const String j = json(); const int u = A.undoDepth(); choose(K, k); const auto s = snd(3); const bool one = k == from ? A.undoDepth() == u : A.undoDepth() == u + 1 && sounds::which(s) == k; if (k != from) A.undo(); pump(0.03); if (!one || json() != j){ if (ok && json() != j){ const String q = json(); int d = 0; while (d < q.length() && q[d] == j[d]) d++; std::printf("     (%s\n      %s)\n", j.substring(d - 60, d + 100).toRawUTF8(), q.substring(d - 60, d + 100).toRawUTF8()); } ok = false; said << " " << sounds::name(from) << ">" << sounds::name(k); } }
        check(ok, "from each of the seven to the others and back by an undo: one step each, the same as before" + said); }
      { // how they sound: heard, not too loud, about as loud as each other; and near where they should be
        String got; float lo = 1e9f, hi = 0, peak = 0; for (int k = 0; k < sounds::N; k++){ start(3, false); A.edit([](Engine& E, Sound&){ E.keepSeed = 5; E.rings[3].solo = true; }); toRow(3); if (k) choose(K, k); A.toggle(); std::vector<float> L; A.renderOffline(4, &L); double e = 0; for (float x : L){ e += x * x; peak = jmax(peak, std::abs(x)); } const float r = (float)std::sqrt(e / (double)L.size()); lo = jmin(lo, r); hi = jmax(hi, r); got << " " << sounds::name(k) << " " << String(Decibels::gainToDecibels(r), 0) << " " << midiName(ring(3).note + 12 * (int)snd(3).syn.oc * (snd(3).hasSyn ? 1 : 0)); }
        check(lo > 0.003f && peak < 1.f && hi / lo < 12, "each is heard, none overloads (dB:" + got + ")"); }
      { // sideways
        start(3, true); toRow(3); int u = A.undoDepth(); side(K, 40); const int p = snd(3).pitch; const bool kit = p > 0 && A.undoDepth() == u + 1 && K.value() == "Kit +" + String(p); A.undo(); pump(0.03); bool syn = true; String vals = K.value();
        for (int k = 1; k < sounds::N; k++){ start(3, true); toRow(3); choose(K, k); u = A.undoDepth(); const String j = json(), v0 = K.value(); const double m = sounds::mainOf(snd(3)); side(K, 40); const double m1 = sounds::mainOf(snd(3)); const String v1 = K.value(); const bool one = A.undoDepth() == u + 1 && m1 > m; A.undo(); pump(0.03); side(K, 40, false); km(K, mid(K)); ku(K, mid(K)); pump(0.03); if (!one || json() != j || A.undoDepth() != u) std::printf("     (%s: one %d (%d of %d, %g > %g) same %d)\n", sounds::name(k), one, A.undoDepth(), u, m, m1, json() == j); syn = syn && one && json() == j && A.undoDepth() == u && v0 != v1 && v0.startsWith(sounds::name(k)); vals << ", " << v0 << " > " << v1; }
        if (!kit) std::printf("     (kit: pitch %d)\n", p); check(kit && syn, "SOUND sideways: a kit's pitch, a synth's timbre, a grain's size; one undo step, out and back none (" + vals + ")"); }
      { // tap: its first page; and no engine's name
        String got; auto shows = [&](int k){ start(3, true); toRow(3); if (k) choose(K, k); tap(K, mid(K)); pump(0.06); String n = rowNames(); for (int q = 1; q < sc.panel.pages(); q++){ sc.panel.nextPage(); pump(0.05); n << " | " << rowNames(); } got << (got.isEmpty() ? "" : " / ") << n; return n; };
        const bool ok = shows(0) == "Pitch Choke Pan | Level Sidechain Source Release" && shows(1) == "Tone Shape Body Decay | Level Sidechain Source Release | Model Pan" && shows(4) == "Tone Shape Octave Decay | Level Sidechain Source Release | Model Pan" && shows(7) == "Time Size Density Grains | Level Sidechain Source Release | Bank Pan"; check(ok, "SOUND tapped: " + got);
        bool clean = true; for (const char* e : { "plaits", "braids", "beads" }){ clean = clean && !bad(sounds::engine(e)); for (auto& m : sounds::models(e)) clean = clean && !bad(m); }
        for (const char* d : { "s.bds", "p.bds", "b.sz", "syn.ti" }) clean = clean && !bad(App::destName(d)); std::function<void(Component&)> walk = [&](Component& c){ if (bad(c.getName())){ clean = false; std::printf("     (%s)\n", c.getName().toRawUTF8()); } if (auto* l = dynamic_cast<Label*>(&c)) clean = clean && !bad(l->getText()); if (auto* k = dynamic_cast<HwKey*>(&c)) clean = clean && !bad(k->text); if (auto* b = dynamic_cast<Button*>(&c)) clean = clean && !bad(b->getButtonText()); if (auto* q = dynamic_cast<ComboBox*>(&c)) for (int z = 0; z < q->getNumItems(); z++) clean = clean && !bad(q->getItemText(z)); for (auto* ch : c.getChildren()) walk(*ch); };
        for (int k : { 1, 4, 7 }){ start(3, true); toRow(3); choose(K, k); tap(sc.more, { 10, 10 }); pump(0.05); for (int t = 0; t < 6; t++){ sc.ctx.setTab(t); pump(0.02); walk(sc); } sc.back(); pump(0.05); } check(clean, "no engine is called by its maker's name, in any page of a ring");
        int n = 0; const char* d = BinaryData::getNamedResource("credits_txt", n); const String c = d ? String::fromUTF8(d, n) : String(); auto about = makeAbout(); about->setSize(391, 851); const auto img = about->createComponentSnapshot(about->getLocalBounds()); int lit = 0; for (int y = 60; y < 851; y += 3) for (int x = 0; x < 391; x += 3) lit += img.getPixelAt(x, y).getBrightness() > 0.5f ? 1 : 0;
        check(c.contains("Emilie Gillet") && c.contains("Permission is hereby granted") && c.contains("SIL OPEN FONT LICENSE") && c.contains("Ableton") == (EUCLID_LINK != 0) && c.contains("Asio") == (EUCLID_LINK != 0) && c.contains("JUCE") && c.contains("AFFERO GENERAL PUBLIC LICENSE") && c.contains("github.com/c-ustudio/euclid-app") && c.contains("Apache License") && lit > 300, "About: the credits and the licences, on the page (" + String(c.length()) + " letters)");
        String no; for (const int w : { 300, 340, 391, 460 }) for (const int h : { 320, 851 }) for (const auto& [says, page] : { std::pair<const char*, const char*>{ "COLLECTIVE UNCONSCIOUS", "https://c-u.studio" }, { "PRIVACY", "https://c-u.studio/tools/euclid/privacy" }, { "SOURCE CODE", "https://github.com/c-ustudio/euclid-app" } }){ about->setSize(w, h); Component* l = nullptr; for (auto* q : about->getChildren()) if (q->getName() == says) l = q;
          if (!l || l->getHeight() < 44 || !about->getLocalBounds().contains(l->getBounds())){ no << " " << says << " " << w << "x" << h; continue; } for (auto* q : about->getChildren()) if (q != l && q->getBounds().intersects(l->getBounds())) no << " " << says << " under something";
          phone::pageAsked() = "-"; tap(*l, l->getLocalBounds().getCentre().toFloat()); if (phone::pageAsked() != page) no << " " << phone::pageAsked(); phone::pageAsked() = {}; }
        check(no.isEmpty(), "About: the studio's line, PRIVACY and SOURCE CODE open their pages in the browser, on every size" + no); }
      { // its picture: there before it's been heard, whichever model it is
        auto inked = [&]{ Image im(Image::ARGB, 96, 40, true); Graphics g(im); K.picture(g, { 0, 0, 96, 40 }, Colours::white); int n = 0; for (int y = 0; y < 40; y++) for (int x = 0; x < 96; x++) n += im.getPixelAt(x, y).getAlpha() > 40; return n; };
        String none, slow; int seen = 0; double worst = 0; bool wrong = false; for (const char* e : { "plaits", "braids", "beads" }) for (int m = 0; m < jmax(1, String(e) == "beads" ? 1 : sounds::models(e).size()); m++){
          start(3, true); toRow(3); A.edit([e, m](Engine&, Sound& S){ auto& r = S.rings[3]; r.hasSyn = true; r.syn = {}; r.syn.k = e; r.syn.m = m; }); const double t0 = Time::getMillisecondCounterHiRes(); sc.frame(); while (inked() == 0 && Time::getMillisecondCounterHiRes() - t0 < 4000){ Thread::sleep(5); sc.frame(); }
          const double t = Time::getMillisecondCounterHiRes() - t0; worst = jmax(worst, t); if (inked() < 20) none << " " << sounds::engine(e) << ":" << String(m); else seen++; }
        start(3, true); toRow(3); wrong = inked() == 0;
        check(none.isEmpty() && !wrong && seen == 72, "SOUND always has its picture, before it's heard too: " + String(seen) + " models, the slowest there in " + String(worst, 0) + " ms" + (none.isEmpty() ? String() : ", none for" + none)); }
      { // the FM banks, on the three 6-OP models: its own, the seven that come with Euclid, six made up, then yours. Each picks what it says
        const auto cart = App::cartridges(); const auto syx = A.dataDir().getChildFile("mine.syx"); syx.replaceWithData(cart.data() + 2 * 4096, 4096);
        String wrong; int picked = 0; bool pages = cart.size() == euclid::DX7_PACK.size() * 4096, listed = true; std::function<Choice*(Component&)> find = [&](Component& c) -> Choice* { for (auto* ch : c.getChildren()){ if (auto* x = dynamic_cast<Choice*>(ch); x && x->label == "FM bank") return x; if (auto* x = find(*ch)) return x; } return nullptr; };
        for (int m = 2; m <= 4; m++){
          start(3, true); toRow(3); A.edit([m](Engine&, Sound& S){ auto& r = S.rings[3]; r.hasSyn = true; r.syn = {}; r.syn.k = "plaits"; r.syn.m = m; }); if (A.loadUserFile(3, m - 2, URL(syx)).isNotEmpty()) wrong << " (the file)";
          tap(sc.more, { 10, 10 }); sc.ctx.setTab(2); pump(0.1); auto* c = find(sc.ctx); if (!c){ wrong << " (no list on " << m << ")"; continue; }
          StringArray want{ "Its own" }; for (auto& [id, nm] : euclid::DX7_PACK) want.add(nm); static const char* FEEL[6] = { "bass", "keys", "bell", "pad", "perc", "wild" }; for (auto* f : FEEL) want.add(String("Generated ") + f); want.add("Yours: mine"); listed = listed && c->options == want && c->value() == want.size() - 1;
          for (int k = 0; k < c->options.size(); k++){
            c->pick(k); pump(0.02); const String id(snd(3).syn.dx[(size_t)m - 2]); std::array<uint8_t, 4096> page{}; const auto ud = A.userData(); const bool have = euclid::plaitsUserData(id.toStdString(), cart, ud.get(), page); c = find(sc.ctx); picked++;
            const bool ok = k == 0 ? id.isEmpty() : k <= 7 ? id == String("r:") + euclid::DX7_PACK[(size_t)k - 1].first && have && std::equal(page.begin(), page.end(), cart.begin() + (k - 1) * 4096) : k <= 13 ? id.startsWith("g:") && id.endsWith(String(":") + FEEL[k - 8]) && have : id.startsWith("u:") && have && std::equal(page.begin(), page.end(), cart.begin() + 2 * 4096);
            if (!ok || !c || c->value() != k) wrong << " " << m << ":" << k << " " << id; if (!c) break; }
          sc.back(); pump(0.05); }
        syx.deleteFile(); check(pages && listed && wrong.isEmpty() && picked == 45, "the FM banks: its own, seven, six made up and yours, on the three models; each picks what it says (" + String(picked) + (wrong.isEmpty() ? String() : ", wrong:" + wrong) + ")");
        // a pattern from before, with a bank that's gone: it opens, plays the model's own to the sample, and keeps its words
        auto played = [&](const char* id){ start(3, false); A.edit([id](Engine& E, Sound& S){ E.keepSeed = 7; auto& t = E.rings[3]; E.setMode(3, euclid::Mode::Euclid); t.n = 16; t.k = 5; E.ringChanged(3); auto& r = S.rings[3]; r.hasSyn = true; r.syn = {}; r.syn.k = "plaits"; r.syn.m = 2; r.syn.ha = 0.3; r.syn.dx[0] = id; });
          const String j = json(); A.loadPreset("Live"); pump(0.05); const bool opened = A.importText(j, "before"); A.quiet([](std::vector<euclid::Ring>& r){ r[3].solo = true; }); std::vector<float> L; A.toggle();   // (the solo from here on: opening a pattern lets one go)
          for (int k = 0; k < 40; k++){ A.renderOffline(0.05, &L); A.timerTick(); } A.toggle(); return std::make_tuple(opened, L, String(snd(3).syn.dx[0])); };
        const auto [o1, was, id1] = played("r:ROM1A"); const auto [o2, own, id2] = played(""); float top = 0; for (float x : was) top = jmax(top, std::abs(x));
        check(o1 && o2 && id1 == "r:ROM1A" && top > 0.02f && was == own, "a pattern that names one of the old banks opens, is heard (" + String(top, 2) + ") and plays the model's own"); }
      { const auto& w = sounds::models("braids"); check(w.contains("Mist") && w.contains("Trail") && !w.contains("Cloud") && !w.contains("Line") && w.indexOf("Trail") == 39 && w.indexOf("Mist") == 44 && w.size() == 47, "Wave's models: Mist and Trail, and no Cloud or Line"); }
      { // no click, no gap: a ring alone, slid over everything, against the sharpest corner any of the sounds has by itself
        auto rough = [&](int k, bool sliding, std::vector<int> over){
          start(3, false); A.edit([](Engine& E, Sound&){ E.keepSeed = 7; auto& t = E.rings[3]; t.solo = true; t.k = 9; E.ringChanged(3); }, false); toRow(3); if (k) choose(K, k); A.toggle(); pump(0.3); std::vector<float> L; if (sliding) hold(K); size_t q = 0;
          for (double s = 0; s < 6; s += 0.06){ if (sliding) km(K, tile(K, over[q++ % over.size()])); A.renderOffline(0.06, &L); A.timerTick(); sc.frame(); } if (sliding){ km(K, mid(K)); ku(K, mid(K)); }
          float w = 0; for (size_t j = 2; j < L.size(); j++) w = std::isfinite(L[j]) ? jmax(w, std::abs(L[j] - 2 * L[j - 1] + L[j - 2])) : 99.f; return w; };
        String got; std::array<float, 8> alone{}; for (int k = 0; k < 8; k++) got << " " << sounds::name(k) << " " << String(alone[(size_t)k] = jmax(rough(k, false, {}), rough(k, false, {})), 3);
        auto most = [&](std::vector<int> o){ float m = 0; for (int k : o) m = jmax(m, alone[(size_t)k]); return m; };
        const std::vector<int> smooth{ 1, 2, 5, 3, 4, 5, 1, 4, 2, 3 }, all{ 0, 1, 2, 3, 4, 5, 6, 7, 5, 3, 0, 7 }; const float a = rough(5, true, smooth), b = rough(0, true, all);
        check(a < most(smooth) * 1.3f + 0.01f && b < most(all) * 1.3f + 0.01f, "one ring slid over the tiles, 16 a second: no corner sharper than the sounds' own (" + String(a, 3) + " against " + String(most(smooth), 3) + "; with the kit, Noise and Grains " + String(b, 3) + " against " + String(most(all), 3) + "; alone:" + got + ")"); }
      { // eight rings, all playing
        start(3, false); while ((int)A.view.rings.size() < 8 && A.addRing()) pump(0.02); A.edit([](Engine& E, Sound& S){ for (int i = 0; i < 8; i++){ auto& t = E.rings[(size_t)i]; t.mute = false; E.setMode(i, euclid::Mode::Euclid); t.n = 16; t.k = 7; t.r = i; if (i > 3) sounds::give(E, t, S.rings[(size_t)i], i - 2, 60); E.ringChanged(i); } }); toRow(3); A.toggle(); pump(1.0);
        const double sr = A.sampleRate(), room = 256 / sr * 1000; auto run = [&](bool sliding, double& wait){ std::vector<double> t; if (sliding) hold(K); wait = 0; int k = 0; for (int q = 0; q < 1500; q++){ if (q % 10 == 0){ if (sliding){ const double a = Time::getMillisecondCounterHiRes(); km(K, tile(K, k++ % 8)); wait = jmax(wait, Time::getMillisecondCounterHiRes() - a); } A.timerTick(); sc.frame(); }
            const double a = Time::getMillisecondCounterHiRes(); A.renderOffline(200 / sr); t.push_back(Time::getMillisecondCounterHiRes() - a); } if (sliding){ km(K, mid(K)); ku(K, mid(K)); pump(0.02); } std::sort(t.begin(), t.end()); return t; };
        double w0, w1; const String j = json(); const auto still = run(false, w0), slid = run(true, w1); const bool same = json() == j; const auto p = [](const std::vector<double>& t, double q){ return t[(size_t)(q * (double)(t.size() - 1))]; };
        check((int)A.view.rings.size() == 8 && same && p(slid, 0.99) < room * 0.5, "eight rings playing, slid over all the tiles: a block of " + String(room, 1) + " ms takes " + String(p(slid, 0.5), 2) + " ms, " + String(p(slid, 0.99), 2) + " at the 99th of 100, " + String(slid.back(), 2) + " at worst (untouched " + String(p(still, 0.5), 2) + ", " + String(p(still, 0.99), 2) + ", " + String(still.back(), 2) + "); a new tile " + String(w1, 2) + " ms at worst"); }
    }
    if (part.isEmpty() || part == "wave"){
      // ----- the Wave view: the sound on the glass, pulled, and kept -----
      auto& W = *sc.wave; auto& G = W.scope; auto& L = sc.panel.look; using SS = euclid::SynthSettings; using IT = MouseInputSource::InputSourceType; const auto folder = A.dataDir().getChildFile("sounds-test");   // (never yours)
      auto wipe = [&]{ folder.deleteRecursively(); sounds::readMine(folder, A.background()); }; wipe();
      auto come = [&](double secs = 5){ const double t0 = Time::getMillisecondCounterHiRes(); pump(0.02); while (!W.ready() && Time::getMillisecondCounterHiRes() - t0 < secs * 1000){ Thread::sleep(3); sc.frame(); } pump(0.02); G.settle(); };
      auto set = [&](const char* k, int m, double ti = .45, double sh = .45, double bo = .5, double len = .55){ A.edit([=](Engine& E, Sound& S){ auto& r = S.rings[3]; r.hasSyn = true; r.syn = {}; r.syn.k = k; r.syn.m = m; r.syn.ti = ti; r.syn.mo = r.syn.co = sh; r.syn.ha = bo; r.syn.pd = r.syn.sh = len; r.pitch = 0; E.rings[3].note = 48; E.rings[3].role = "note"; E.rings[3].scale = "off"; E.ringChanged(3); }); };
      auto open = [&]{ if (!sc.panel.isVisible() || sc.panel.face != 2) tap(sc.faceS, mid(sc.faceS)); pump(0.05); if (!sc.waveOn()) tap(L, mid(L)); come(); };
      auto to = [&](Component& c, Point<float> p){ const auto q = p; return ev(c, q, q); };
      auto at = [&](float u, float y){ const auto a = G.waveArea(); return Point<float>(a.getX() + a.getWidth() * u, a.getCentreY() - y * a.getHeight() * 0.42f); };
      auto value = [&](float u){ const float q = u * (float)(eui::ScopeView::TURN - 1); const int i = jmin(eui::ScopeView::TURN - 2, (int)q); const auto& w = G.opened.wave; return w[(size_t)i] + (w[(size_t)i + 1] - w[(size_t)i]) * (q - (float)i); };
      auto moves = [&](int n){ const int m0 = W.lab().moves; const double t0 = Time::getMillisecondCounterHiRes(); while (W.lab().moves < m0 + n && Time::getMillisecondCounterHiRes() - t0 < 1500){ Thread::sleep(2); W.scope.frame(); } sc.frame(); };
      auto pull = [&](float u, float y, bool up = true){ const auto q = at(u, y), p = q.translated(-14, y > 0 ? 24.f : -24.f); G.mouseDown(to(G, p)); G.mouseDrag(to(G, p.translated(4, -8))); G.mouseDrag(to(G, q)); moves(4); if (up){ G.mouseUp(to(G, q)); come(); } };
      auto faderOf = [&](const String& n){ for (auto* c : sc.panel.getChildren()) if (auto* f = dynamic_cast<HwFader*>(c)) if (c->isVisible() && c->getName() == n) return f->value(); return -1.0; };
      { // the way in and out; the keys stay where they are
        bool ok = true; String said; for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 360, 740 }, std::pair<int, int>{ 891, 411 }, std::pair<int, int>{ 914, 411 } }) for (int k : { 1, 0 }){
          v.setSize(sz.first, sz.second); v.resized(); start(3, true); if (k) set("plaits", 0); toRow(3); tap(sc.faceS, mid(sc.faceS)); pump(0.1);
          auto keys = [&]{ String s; for (auto* c : { (Component*)&sc.panel, (Component*)&sc.faceR, (Component*)&sc.faceN, (Component*)&sc.faceS, (Component*)&sc.more, (Component*)&sc.top }) s << c->getBounds().toString() << (c->isVisible() ? "+" : "-"); for (auto* c : sc.panel.getChildren()) if (c->isVisible()) s << c->getName() << c->getBounds().toString(); return s; };
          const String b = keys(), j = json(); const auto glass = R.getBounds(); const bool there = L.isVisible() && L.getWidth() >= 44 && L.getHeight() >= 44 && (sc.panel.pages() < 2 || (sc.panel.more.isVisible() && L.getBottom() <= sc.panel.more.getY() && L.getX() == sc.panel.more.getX()));
          tap(L, mid(L)); come(); const bool in = W.isVisible() && !R.isVisible() && W.getBounds() == glass && keys() == b && tidy() && L.active && (k ? G.opened.has : !G.sample.peaks.empty()) && W.save.isVisible() == (k == 1);
          tap(L, mid(L)); pump(0.04); const bool out = !W.isVisible() && R.isVisible() && keys() == b && tidy(); tap(L, mid(L)); pump(0.04); sc.back(); pump(0.04); const bool back = !W.isVisible() && R.isVisible() && sc.panel.isVisible() && sc.panel.face == 2; sc.back(); pump(0.04);
          if (!(there && in && out && back && playUp() && json() == j)){ ok = false; said << " (" << sz.first << "x" << sz.second << (k ? " synth" : " kit") << ": there " << (int)there << " in " << (int)in << " out " << (int)out << " back " << (int)back << ")"; } }
        check(ok, "the small picture over MORE: tapped, the glass is the sound; again, or Back, the ring; no key moves, nothing changes, upright and on its side" + said); v.setSize(411, 891); v.resized(); }
      { // it goes with what it belongs to
        start(3, true); set("plaits", 0); toRow(3); open(); tap(sc.faceN, mid(sc.faceN)); pump(0.05); const bool a = !sc.waveOn() && R.isVisible(); open(); const bool b = sc.waveOn(); sc.openPage(1); pump(0.03); const bool c = !W.isVisible(); sc.openPage(0); pump(0.03); open(); A.loadPreset("Footwork"); pump(0.1); come(); const bool d = json().isNotEmpty();
        check(a && b && c && d, "another key's controls, a full page: the ring again"); }
      { // what's drawn is what the ring plays
        String got; bool ok = true; for (auto [k, m] : { std::pair<const char*, int>{ "plaits", 0 }, { "plaits", 9 }, { "plaits", 13 }, { "braids", 1 }, { "braids", 3 }, { "braids", 37 } }){
          start(3, false); set(k, m); A.edit([](Engine& E, Sound& S){ E.rings[3].solo = true; S.rings[3].rev = S.rings[3].dly = S.rings[3].bds = 0; S.master.fx.dlv = S.master.fx.rlv = 0; }); toRow(3); open();
          std::vector<float> x; A.renderOffline(0.8); A.audition(3); std::vector<float> all; for (int q = 0; q < 14; q++){ std::vector<float> o; A.renderOffline(0.02, &o); all.insert(all.end(), o.begin(), o.end()); }
          const double P = 2 * A.sampleRate() / 130.8128; double best = 0; const int hop = (int)all.size() / (int)(0.28 * A.sampleRate()) ; std::vector<float> mono; for (size_t q = 0; q + 1 < all.size(); q += (size_t)jmax(1, hop)) mono.push_back(all[q]);
          for (int from = (int)(0.05 * A.sampleRate()); from < (int)(0.09 * A.sampleRate()); from++){ double xy = 0, xx = 1e-9, yy = 1e-9; for (int z = 0; z < 128; z++){ const double pp = from + P * z / 127; const size_t i = (size_t)pp; if (i + 1 >= mono.size()) break; const double f = pp - (double)i, s = mono[i] + (mono[i + 1] - mono[i]) * f, w = value((float)z / 127); xy += s * w; xx += s * s; yy += w * w; } best = jmax(best, xy / std::sqrt(xx * yy)); }
          got << " " << sounds::models(k)[m] << " " << String(best, 3); ok = ok && best > 0.97; }
        check(ok, "the wave on the glass is the one the ring plays (likeness:" + got + ")"); }
      { // a moment, and the end
        start(3, true); set("plaits", 10, .5, .5, .5, .5); toRow(3); open(); const int u = A.undoDepth(); const String j = json(); const auto n = G.noteArea(); const auto w0 = G.opened.wave; const double a0 = G.opened.at;
        tap(G, { G.xOf(0.3), n.getCentreY() }); pump(0.02); const double a1 = G.opened.at; const bool m = std::abs(a1 - 0.3) < 0.02 && G.opened.wave != w0 && json() == j && A.undoDepth() == u;
        const float half = std::abs(G.xOf(0.6) - n.getX() - n.getWidth() * 0.5f); String ends; bool e = half < 1; for (double t : { 0.45, 1.4 }){ const Point<float> p(G.xOf(G.opened.end), n.getCentreY()), q(G.xOf(t), n.getCentreY()); const double v0 = snd(3).syn.pd; const String jj = json(); const int uu = A.undoDepth();
          G.mouseDown(to(G, p)); G.mouseDrag(to(G, p + (q - p) * 0.5f)); G.mouseDrag(to(G, q)); for (int k = 0; k < 40; k++){ Thread::sleep(8); sc.frame(); } G.mouseUp(to(G, q)); come(); const double end = G.opened.end; ends << " " << String(t, 2) << " > " << String(end, 2) << " s (Decay " << roundToInt(snd(3).syn.pd * 100) << "%)";
          e = e && snd(3).syn.pd != v0 && std::abs(G.xOf(end) - q.x) < 16 && A.undoDepth() == uu + 1 && std::abs(faderOf("Decay") - snd(3).syn.pd) < 0.006; A.undo(); pump(0.03); e = e && json() == jj; come(); }
        { const Point<float> p(G.xOf(G.opened.end), n.getCentreY()); G.mouseDown(to(G, p)); G.mouseDrag(to(G, p.translated(60, 0))); for (int k = 0; k < 20; k++){ Thread::sleep(6); sc.frame(); } const bool ch = snd(3).syn.pd != 0.5; eui::ScopeView::cancelTouch(); pump(0.03); e = e && ch && json() == j && !A.previewing(); }
        check(m, "a moment of the note tapped: that moment above (" + String(a0, 3) + " > " + String(a1, 3) + " s), nothing changed"); check(e, "the note's end dragged: Decay, one undo step, taken away none; time is a square root (" + ends + " )"); }
      { // pulled, on the glass: ten models, three places each
        std::vector<double> gain; bool steps = true, faders = true; String worst; for (auto [k, m] : { std::pair<const char*, int>{ "plaits", 0 }, { "plaits", 1 }, { "plaits", 8 }, { "plaits", 9 }, { "plaits", 11 }, { "plaits", 13 }, { "braids", 1 }, { "braids", 3 }, { "braids", 12 }, { "braids", 37 } }) for (auto [u, y] : { std::pair<float, float>{ .3f, .6f }, { .62f, -.5f }, { .45f, .1f } }){
          start(3, true); set(k, m); toRow(3); open(); const String j = json(); const int d = A.undoDepth(); const float b = std::abs(value(u) - y); pull(u, y, false); const float c = std::abs(value(u) - y); const auto s = snd(3).syn; const bool dur = A.previewing() && A.undoDepth() == d; faders = faders && std::abs(faderOf("Tone") - s.ti) < 0.006 && std::abs(faderOf("Shape") - (s.k == "plaits" ? s.mo : s.co)) < 0.006;
          G.mouseUp(to(G, at(u, y))); come(); const float after = std::abs(value(u) - y); if (b > 0.12f) gain.push_back(1 - after / b); const bool moved = json() != j; steps = steps && dur && !A.previewing() && A.undoDepth() == d + (moved ? 1 : 0); if (moved){ A.undo(); pump(0.02); } steps = steps && json() == j; ignoreUnused(c); }
        std::sort(gain.begin(), gain.end()); const double med = gain.empty() ? 0 : gain[gain.size() / 2]; int closer = 0; for (double g : gain) closer += g > 0 ? 1 : 0;
        check(med > 0.7 && closer >= (int)gain.size() * 9 / 10, "pulled on the glass, the wave comes to the finger: the median of " + String((int)gain.size()) + " pulls goes " + String(roundToInt(med * 100)) + "% of the way (" + String(closer) + " closer than before)");
        check(steps, "each pull: only heard while the finger's down, one undo step when it's gone, and undone it's letter for letter as before"); check(faders, "the faders move with it"); }
      { // every model that says it can be held, worked out as the glass does
        sounds::Voice V; std::vector<double> g; for (const char* k : { "plaits", "braids" }) for (int m = 0; m < sounds::models(k).size(); m++){ SS s; s.k = k; s.m = m; s.ti = s.mo = s.co = .45; if (!sounds::pulls(s)) continue; std::vector<float> x; std::array<float, sounds::TURN> w; V.play(s, 48, 0.12, x); eui::scope::turns(x.data(), x.size(), 48000, 130.8128, .054, w.data(), sounds::TURN); std::vector<double> one; for (int q = 0; q < 3; q++){ const std::vector<sounds::Finger> f{ { .2f + .27f * (float)q, q == 1 ? -.5f : .55f } }; sounds::Pull P; P.begin(s, 48, .054); const double b = std::sqrt(sounds::Pull::miss(w, f)); for (int z = 0; z < 4; z++) P.step(V, f); one.push_back(1 - std::sqrt(sounds::Pull::miss(P.wave(), f)) / jmax(0.05, b)); } std::sort(one.begin(), one.end()); g.push_back(one[1]); }
        std::sort(g.begin(), g.end()); check(g.size() > 40 && g[g.size() / 2] > 0.85, "the " + String((int)g.size()) + " models a finger can hold: the median pull goes " + String(roundToInt(g[g.size() / 2] * 100)) + "% of the way (the least " + String(roundToInt(g[0] * 100)) + "%)"); }
      { // taken away
        start(3, true); set("plaits", 9); toRow(3); open(); const String j = json(), was = now3(); const int u = A.undoDepth(); pull(.3f, .8f, false); const bool h = now3() != was; eui::ScopeView::cancelTouch(0); pump(0.04); const bool a = h && json() == j && now3() == was && A.undoDepth() == u && !A.previewing(); G.mouseUp(to(G, at(.3f, .8f))); pump(0.02);
        pull(.3f, .8f, false); A.select(0); pump(0.05); const bool b = A.undoDepth() == u; A.select(3); pump(0.04); const bool same = json() == j && !A.previewing(); G.mouseUp(to(G, at(.3f, .8f)));
        start(3, true); set("plaits", 9); toRow(3); open(); pull(.3f, .8f, false); A.loadPreset("Footwork"); const String foot = json(); pump(0.05); G.mouseUp(to(G, at(.3f, .8f))); pump(0.05); const bool c = json() == foot && !A.previewing();
        start(3, true); set("plaits", 9); toRow(3); open(); const String k1 = json(); pull(.3f, .8f, false); side(sc.faceS, 40, false); pump(0.03); G.mouseUp(to(G, at(.3f, .8f))); km(sc.faceS, mid(sc.faceS)); ku(sc.faceS, mid(sc.faceS)); pump(0.04); const bool d = json() == k1 && !A.previewing();
        if (!(a && b && same && c && d)) std::printf("     (taken %d, ring %d %d, pattern %d, a key %d)\n", a, b, same, c, d);
        check(a && b && same && c && d, "a pull taken away, or another ring, another pattern, another key under it: the sound as it was, no undo step"); }
      { // two fingers, and a third on a fader
        start(3, true); set("plaits", 11); toRow(3); open(); v.addToDesktop(0); v.setVisible(true); auto* peer = v.getPeer(); int64 t = Time::currentTimeMillis(); const int u = A.undoDepth();
        auto mv = [&](int f, Point<float> p, bool dn){ peer->handleMouseEvent(f ? IT::pen : IT::mouse, p, dn ? ModifierKeys(ModifierKeys::leftButtonModifier) : ModifierKeys(), 0.5f, 0, t += 8); }; auto on = [&](Component& c, Point<float> p){ return v.getLocalPoint(&c, p); }; mv(1, { 1, 1 }, false);
        const float y1 = jlimit(-.9f, .9f, value(.25f) + .35f), y2 = jlimit(-.9f, .9f, value(.7f) - .3f); const float b = std::hypot(value(.25f) - y1, value(.7f) - y2); const auto p1 = on(G, at(.25f, y1)), p2 = on(G, at(.7f, y2));
        mv(0, p1.translated(0, 30), false); mv(0, p1.translated(0, 30), true); mv(0, p1.translated(0, 15), true); mv(1, p2.translated(0, -30), false); mv(1, p2.translated(0, -30), true); mv(1, p2.translated(0, -12), true); mv(0, p1, true); mv(1, p2, true); moves(6); const float c = std::hypot(value(.25f) - y1, value(.7f) - y2); const int during = A.undoDepth();
        mv(1, p2, false); pump(0.03); const bool still = G.busy() && A.previewing(); moves(3); const float one = std::abs(value(.25f) - y1); mv(0, p1, false); come(); check(c < b * 0.75f && during == u && still && one < 0.15f && A.undoDepth() == u + 1, "two fingers hold two points (" + String(b, 2) + " > " + String(c, 2) + " away), one lifts and the other holds on, one undo step for both");
        A.undo(); pump(0.03); come(); auto* fd = [&]() -> HwFader* { for (auto* q : sc.panel.getChildren()) if (auto* f = dynamic_cast<HwFader*>(q)) if (q->isVisible() && q->getName() == "Decay") return f; return nullptr; }(); const double len = snd(3).syn.pd;
        mv(0, p1.translated(0, 30), false); mv(0, p1.translated(0, 30), true); mv(0, p1, true); moves(2); if (fd){ const auto a = on(*fd, { fd->getWidth() * .5f, 20 }); mv(1, a, false); mv(1, a, true); mv(1, a.translated(20, 0), true); mv(1, a.translated(40, 0), true); } moves(3); const double l2 = snd(3).syn.pd; mv(1, { 1, 1 }, false); mv(0, p1, false); come();
        check(fd && l2 > len + 0.03 && std::abs(snd(3).syn.pd - l2) < 1e-9, "Decay turned while the wave is pulled: both stay (" + String(len, 2) + " > " + String(l2, 2) + ")"); v.removeFromDesktop(); pump(0.05); }
      { // nothing to hold: two controls
        bool ok = true; String said; for (auto [k, m] : { std::pair<const char*, int>{ "plaits", 17 }, { "braids", 41 }, { "beads", 0 } }){ start(3, true); set(k, m); A.edit([](Engine&, Sound& S){ auto& y = S.rings[3].syn; if (y.k == "beads"){ y.sz = .4; y.dn = .5; y.dw = 1; } }); toRow(3); open(); const String j = json(); const int u = A.undoDepth(); const auto a = snd(3).syn;
          const auto c = at(.5f, 0); G.mouseDown(to(G, c)); G.mouseDrag(to(G, c.translated(26, -26))); G.mouseDrag(to(G, c.translated(52, -26))); pump(0.03); const auto b = snd(3).syn; const bool gr = a.k == "beads"; const double x = gr ? b.sz - a.sz : a.k == "plaits" ? b.mo - a.mo : b.co - a.co, y = gr ? b.dn - a.dn : b.ti - a.ti; const bool h = std::abs(x - .2) < .002 && std::abs(y - .1) < .002 && A.undoDepth() == u && (gr || b.ha == a.ha);
          G.mouseUp(to(G, c.translated(52, -26))); pump(0.03); const bool one = A.undoDepth() == u + 1; A.undo(); pump(0.03); const bool back = json() == j; G.mouseDown(to(G, c)); G.mouseDrag(to(G, c.translated(40, -40))); eui::ScopeView::cancelTouch(); pump(0.03); const bool can = json() == j && A.undoDepth() == u; if (!(h && one && back && can)){ ok = false; said << " (" << k << m << ": " << x << " " << y << " " << (int)one << (int)back << (int)can << ")"; } }
        check(ok, "noise: a drag is Shape across and Tone up; Grains: Size and Density. One undo step, taken away none" + said); }
      { // a kit's sample, and your own
        start(3, true); toRow(3); open(); const bool kit = G.opened.on && G.sample.peaks.size() == 160 && G.sample.dur > 0.02 && !G.opened.trims && !W.save.isVisible(); const String j0 = json(); const auto n = G.noteArea(); G.mouseDown(to(G, { n.getX(), n.getCentreY() })); G.mouseDrag(to(G, { n.getX() + 80, n.getCentreY() })); G.mouseUp(to(G, { n.getX() + 80, n.getCentreY() })); pump(0.03); const bool still = json() == j0;
        const auto w = A.dataDir().getChildFile("wave-test.wav"); { AudioBuffer<float> b(1, 44100); for (int k = 0; k < 44100; k++) b.setSample(0, k, 0.6f * std::sin((float)k * 0.05f) * std::exp(-(float)k / 9000.f)); w.deleteFile(); std::unique_ptr<OutputStream> os(w.createOutputStream()); WavAudioFormat f; std::unique_ptr<AudioFormatWriter> wr(f.createWriterFor(os.get(), 44100, 1, 16, {}, 0)); if (wr){ os.release(); wr->writeFromAudioSampleBuffer(b, 0, 44100); } }
        const bool loaded = A.loadSample(3, URL(w)).isEmpty(); pump(0.06); open(); const String j = json(); const int u = A.undoDepth(); const bool mine = G.opened.trims && std::abs(G.sample.dur - 1) < 0.01 && !W.save.isVisible();
        auto drag = [&](double from, double to_, bool up){ const Point<float> p(G.xOf(from), n.getCentreY()), q(G.xOf(to_), n.getCentreY()); G.mouseDown(to(G, p)); G.mouseDrag(to(G, p + (q - p) * .5f)); G.mouseDrag(to(G, q)); pump(0.03); if (up){ G.mouseUp(to(G, q)); pump(0.03); } };
        drag(0, .2, true); const double s1 = snd(3).start; drag(G.sample.end > 0 ? G.sample.end : 1.0, .45, true); const double e1 = snd(3).end; const bool two = A.undoDepth() == u + 2; A.undo(); A.undo(); pump(0.03); const bool back = json() == j; drag(0, .3, false); const bool h = std::abs(snd(3).start - .3) < .01; eui::ScopeView::cancelTouch(); pump(0.03);
        check(kit && still, "a kit's sound: its whole sample, nothing to drag, no SAVE"); check(loaded && mine && std::abs(s1 - .2) < .01 && std::abs(e1 - .45) < .01 && two && back && h && json() == j, "your own sample: its start and its end dragged (" + String(s1, 2) + " to " + String(e1, 2) + " s), an undo step each, taken away none"); A.clearSample(3); w.deleteFile(); }
      { // SAVE, MINE, another name, a full shelf
        wipe(); auto dress = [&](int m, double ti, bool fx){ set("plaits", m, ti); A.edit([=](Engine&, Sound& S){ auto& r = S.rings[3]; r.vol = .7; r.pan = -.3; r.rev = .4; r.dly = .2; r.bds = .1; r.choke = true; r.ins = {}; r.insOn = {}; if (fx){ r.ins[0] = euclid::insNew("filter"); r.insOn[0] = true; r.ins[1] = euclid::insNew("delay"); r.insOn[1] = true; } }); };
        start(3, true); dress(19, .7, true); toRow(3); open(); const String j = json(), nm = W.name.text; const int u = A.undoDepth(); const auto saved = snd(3); tap(W.save, mid(W.save)); pump(0.04); const bool s1 = sounds::mine(0).used && sounds::mine(0).name == nm && nm.endsWith("wire") && folder.getChildFile("sound-1.json").existsAsFile() && json() == j && A.undoDepth() == u && W.save.text == "SAVED"; tap(W.save, mid(W.save)); pump(0.03); const bool once = !sounds::mine(1).used;
        const String text = folder.getChildFile("sound-1.json").loadFileAsString(); const bool clean = !text.contains("\"vol\"") && !text.contains("\"pan\"") && !text.contains("\"rv\":40"); check(s1 && once && clean, "SAVE keeps it as \"" + nm + "\": a file of its own, the pattern untouched; saved already, once is enough");
        const bool rn = sounds::renameMine(0, "Rain on tin"); pump(0.04); const bool named = rn && W.name.text == "Rain on tin"; sounds::readMine(folder, A.background()); check(named && sounds::mine(0).used && sounds::mine(0).name == "Rain on tin" && sounds::mineOf(saved) == 0, "another name: on the glass, in the file, and there after a restart");
        // slid onto: on a ring with its own level, pan and sends
        start(3, true); A.edit([](Engine& E, Sound& S){ auto& r = S.rings[3]; r.vol = .55; r.pan = .2; r.rev = .15; r.dly = .05; r.bds = .3; euclid::ModRoute m; m.s = "lfo1"; m.d = "a.pan"; m.a = .5; E.rings[3].mod.routes.push_back(m); }); toRow(3); const String j2 = json(), w2 = now3(); const int u2 = A.undoDepth(); auto place = [&]{ return sc.faceS.getLocalPoint(&F, F.sideRect().getCentre()); };
        hold(sc.faceS); const String first = names(); km(sc.faceS, place()); pump(0.02); const String second = names(); const bool swap = first.startsWith("Kit Bass") && second.startsWith("Rain on tin") && F.tiles().size() == 8 && now3() == w2 && F.sideRect().getWidth() >= 44; km(sc.faceS, tile(sc.faceS, 3)); pump(0.02); const bool none = now3() == w2 && F.lit() < 0; km(sc.faceS, tile(sc.faceS, 0)); pump(0.04); const auto h = snd(3); const bool heard = h.hasSyn && h.syn.m == 19 && std::abs(h.syn.ti - .7) < 1e-9 && h.insOn[0] && h.ins[0].k == "filter" && h.ins[1].k == "delay" && h.choke && h.vol == .55 && h.pan == .2 && h.rev == .15 && h.dly == .05 && h.bds == .3 && ring(3).mod.routes.size() == 1;
        km(sc.faceS, place()); pump(0.02); const bool again = names() == first && now3() == w2 && !snd(3).insOn[0]; km(sc.faceS, mid(sc.faceS)); ku(sc.faceS, mid(sc.faceS)); pump(0.03); const bool back = json() == j2 && A.undoDepth() == u2; if (!(swap && none && heard && again && back)) std::printf("     (swap %d, an empty place %d, heard %d, the other way %d, back %d)\n", swap, none, heard, again, back);
        check(swap && none && heard && again && back, "MINE: slid onto, your eight instead of the starting eight; one is heard with its effects, the ring's level, pan, sends and routes stay; back on the key, as it was");
        hold(sc.faceS); km(sc.faceS, place()); km(sc.faceS, tile(sc.faceS, 0)); pump(0.02); ku(sc.faceS, tile(sc.faceS, 0)); pump(0.04); const String kept = json(); const bool k1 = A.undoDepth() == u2 + 1 && sounds::mineOf(snd(3)) == 0; hold(sc.faceS); const bool at0 = names().startsWith("Rain on tin"); km(sc.faceS, mid(sc.faceS)); ku(sc.faceS, mid(sc.faceS)); pump(0.03); const bool same = json() == kept; A.undo(); pump(0.03);
        check(k1 && at0 && same && json() == j2, "let go there: kept, one undo step; the tiles open where the sound is; undone, as before");
        // rested on, then REMOVE
        { start(3, true); toRow(3); euclid::RingSound two = saved; two.syn.m = 9; sounds::keepMine(1, "Second", two, 50); pump(0.02); const String j3 = json(), text1 = folder.getChildFile("sound-2.json").loadFileAsString(); const int u3 = A.undoDepth();
          auto rest = [&](int ms){ Thread::sleep(ms); pump(0.02); }; auto outOf = [&]{ return sc.faceS.getLocalPoint(&F, F.outRect().getCentre()); }; auto gone = [&](int k){ return !sounds::mine(k).used && !folder.getChildFile("sound-" + String(k + 1) + ".json").exists(); };
          hold(sc.faceS); if (names().startsWith("Kit")){ km(sc.faceS, place()); pump(0.02); } km(sc.faceS, tile(sc.faceS, 1)); rest(250); const bool early = F.held() < 0 && F.outRect().isEmpty(); rest(420);
          const bool shown = F.held() == 1 && F.outRect().getWidth() >= 44 && F.outRect().getHeight() >= 44 && F.sideRect().getHeight() >= 44 && !F.outRect().intersects(F.sideRect());
          km(sc.faceS, place()); pump(0.02); const bool passing = F.held() == 1 && names().contains("Second"); km(sc.faceS, outOf()); pump(0.02); const bool as = json() == j3 && F.lit() < 0; ku(sc.faceS, outOf()); pump(0.04);
          const bool went = gone(1) && sounds::mine(0).used && F.isOpen() && F.tiles()[1].empty && A.undoDepth() == u3 + 1 && json() == j3; A.undo(); pump(0.04);
          const bool back1 = sounds::mine(1).used && sounds::mine(1).name == "Second" && folder.getChildFile("sound-2.json").loadFileAsString() == text1 && !F.tiles()[1].empty && A.undoDepth() == u3 && json() == j3;
          if (!(early && shown && passing && as && went && back1)) std::printf("     (early %d, shown %d, passing %d, as it was %d, went %d, back %d)\n", early, shown, passing, as, went, back1);
          check(early && shown && passing && as && went && back1, "MINE: a finger resting on one brings REMOVE; let go there, it's gone, the ring as it was, the tiles open to see it; one Undo puts it back, letter for letter");
          // left open: held, lifted, REMOVE tapped; a short tap still keeps it
          auto fd = [&](Point<float> p){ F.mouseDown(to(F, p)); }; auto fu = [&](Point<float> p){ F.mouseUp(to(F, p)); }; const auto t0 = F.tileRect(0).getCentre();
          fd(t0); rest(650); fu(t0); pump(0.03); const bool waits = F.isOpen() && F.held() == 0 && F.lit() < 0 && json() == j3 && A.undoDepth() == u3; const auto o = F.outRect().getCentre(); fd(o); fu(o); pump(0.04); const bool went0 = gone(0) && A.undoDepth() == u3 + 1; A.undo(); pump(0.04); const bool back0 = sounds::mine(0).used;
          fd(t0); rest(650); fu(t0); const auto sd = F.sideRect().getCentre(); fd(sd); pump(0.02); const bool other = names().startsWith("Kit Bass") && F.held() < 0; fu(sd); pump(0.02); fd(F.tileRect(0).getCentre()); rest(650); const bool none2 = F.held() < 0; F.mouseDrag(to(F, F.sideRect().getCentre())); pump(0.02); F.mouseUp(to(F, F.sideRect().getCentre())); pump(0.02); sc.back(); pump(0.03);
          hold(sc.faceS); if (names().startsWith("Kit")){ km(sc.faceS, place()); pump(0.02); } km(sc.faceS, tile(sc.faceS, 1)); rest(650); ku(sc.faceS, tile(sc.faceS, 1)); pump(0.04); const bool keeps = !F.isOpen() && sounds::mineOf(snd(3)) == 1 && A.undoDepth() == u3 + 1; A.undo(); pump(0.03);
          // the one the ring has: resting there brings it too, and removed, the ring still sounds the same
          bool own = false; { hold(sc.faceS); if (names().startsWith("Kit")){ km(sc.faceS, place()); pump(0.02); } km(sc.faceS, tile(sc.faceS, 1)); ku(sc.faceS, tile(sc.faceS, 1)); pump(0.04); const String jk = json(); const int uk = A.undoDepth();
            hold(sc.faceS); km(sc.faceS, tile(sc.faceS, 1)); rest(650); const bool h = F.held() == 1; km(sc.faceS, outOf()); pump(0.02); ku(sc.faceS, outOf()); pump(0.04); own = h && gone(1) && json() == jk && A.undoDepth() == uk + 1 && sounds::mineOf(snd(3)) < 0;
            if (!own) std::printf("     (its own: held %d, gone %d, the ring as it was %d)\n", h, gone(1), json() == jk); A.undo(); A.undo(); pump(0.04); sc.back(); pump(0.03); own = own && sounds::mine(1).used && json() == j3; }
          if (!(waits && went0 && back0 && other && none2 && keeps)) std::printf("     (waits %d, went %d, back %d, the others %d, not there %d, keeps %d)\n", waits, went0, back0, other, none2, keeps);
          check(waits && went0 && back0 && other && none2 && keeps && own && json() == j3, "left open, held and then REMOVE tapped does it too; the starting eight can't go; let go on the tile, however long, still keeps it"); }
        // the pattern has it all: opened with the saved sounds gone
        const String p = kept; wipe(); start(3, true); check(A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"x\",\"pattern\":" + p + "}", "x.json") && json() == p && sounds::mineFree() == 0, "a pattern keeps the whole sound: opened with no saved sounds, it's letter for letter the same");
        // eight, and one more
        start(3, true); toRow(3); std::vector<int> M{ 0, 1, 5, 8, 9, 11, 12, 13 }; StringArray all; for (int m : M){ dress(m, .3 + .03 * m, m == 5); open(); tap(W.save, mid(W.save)); pump(0.03); } for (int k = 0; k < 8; k++) all.addIfNotAlreadyThere(sounds::mine(k).name); dress(20, .6, false); open(); const String nn = W.name.text; tap(W.save, mid(W.save)); pump(0.05);
        const bool asks = F.isOpen() && F.owner() == &sc.pick && F.tiles().size() == 8 && sounds::mineFree() < 0 && sounds::mine(4).s.syn.m == 9; const String j8 = json(); F.mouseDown(to(F, F.tileRect(4).getCentre())); F.mouseUp(to(F, F.tileRect(4).getCentre())); pump(0.05); const bool put = sounds::mine(4).s.syn.m == 20 && sounds::mine(4).name == nn && sounds::mine(3).s.syn.m == 8 && sounds::mine(5).s.syn.m == 11 && json() == j8;
        dress(14, .5, false); open(); tap(W.save, mid(W.save)); pump(0.04); sc.back(); pump(0.04); bool no = !F.isOpen(); for (int k = 0; k < 8; k++) no = no && sounds::mine(k).s.syn.m != 14; check(all.size() == 8 && asks && put && no, "eight saved, each a name of its own; the ninth asks which one goes, and takes its place; Back, and none does");
        folder.getChildFile("sound-3.json").replaceWithText("{\"v\":1,\"name\":\"bro"); folder.getChildFile("sound-4.json").replaceWithText("{\"name\":\"odd\",\"at\":\"x\",\"bz\":{\"k\":\"plaits\",\"m\":999,\"ti\":-7},\"in\":[{\"k\":\"nothing\"}]}"); sounds::readMine(folder, A.background()); check(!sounds::mine(2).used && sounds::mine(1).used && (!sounds::mine(3).used || (sounds::mine(3).s.syn.m <= 23 && sounds::mine(3).s.syn.ti >= 0)), "a broken file is an empty place, an odd one is put in range"); }
      { // your sounds slid over: no click, nothing slow for the audio to wait for
        wipe(); for (int k = 0; k < 4; k++){ static const char* FX[4] = { "delay", "beads", "rings", "drive" }; euclid::RingSound r; r.hasSyn = true; r.syn.k = "plaits"; r.syn.m = 6; r.syn.hd = true; r.syn.ti = .3 + .1 * k; r.syn.pd = .8; if (k){ r.ins[0] = euclid::insNew(FX[k]); r.insOn[0] = true; } sounds::keepMine(k, "Pad " + String(k), r, 57); }
        start(3, false); A.edit([](Engine& E, Sound& S){ auto& t = E.rings[3]; t.solo = true; E.setMode(3, euclid::Mode::Euclid); t.n = 16; t.k = 16; t.role = "chord"; E.ringChanged(3); S.master.fx.dlv = S.master.fx.rlv = 0; }); toRow(3); pump(0.05); A.toggle();
        auto rough = [&](bool slide, int stay){ std::vector<float> x; hold(sc.faceS); km(sc.faceS, sc.faceS.getLocalPoint(&F, F.sideRect().getCentre())); km(sc.faceS, tile(sc.faceS, stay)); A.renderOffline(1); int q = 0; double w = 0; for (double s = 0; s < 4; s += .08){ if (slide){ km(sc.faceS, tile(sc.faceS, (q++ * 3 + 1) % 4)); } const double a = Time::getMillisecondCounterHiRes(); A.renderOffline(.08, &x); w = jmax(w, Time::getMillisecondCounterHiRes() - a); A.timerTick(); sc.frame(); } km(sc.faceS, mid(sc.faceS)); ku(sc.faceS, mid(sc.faceS)); pump(0.02); float m = 0; for (size_t z = 2; z < x.size(); z++) m = std::isfinite(x[z]) ? jmax(m, std::abs(x[z] - 2 * x[z - 1] + x[z - 2])) : 99.f; return m; };
        float alone = 0; for (int k = 0; k < 4; k++) alone = jmax(alone, rough(false, k)); const float s = rough(true, 0); check(s < alone * 1.4f + .01f, "four of your pads with other effects each, slid over, 12 a second: no corner sharper than the sounds' own (" + String(s, 3) + " against " + String(alone, 3) + ")"); wipe(); }
      { // eight rings playing, a finger on the wave
        start(3, false); while ((int)A.view.rings.size() < 8 && A.addRing()) pump(0.02); A.edit([](Engine& E, Sound& S){ for (int i = 0; i < 8; i++){ auto& t = E.rings[(size_t)i]; t.mute = false; E.setMode(i, euclid::Mode::Euclid); t.n = 16; t.k = 7; t.r = i; if (i > 3) sounds::give(E, t, S.rings[(size_t)i], 1 + i % 7, 60); E.ringChanged(i); } }); set("plaits", 9); toRow(3); open(); A.toggle();
        const double sr = A.sampleRate(), room = 256 / sr * 1000; std::vector<double> t, f; const int m0 = W.lab().moves; G.mouseDown(to(G, at(.4f, 0))); const double t0 = Time::getMillisecondCounterHiRes(); int q = 0; while (Time::getMillisecondCounterHiRes() - t0 < 4000){ const float a = (float)q++ * .07f; G.mouseDrag(to(G, at(.4f + .25f * std::sin(a * .7f), .8f * std::sin(a)))); const double b = Time::getMillisecondCounterHiRes(); A.renderOffline(200 / sr); const double c = Time::getMillisecondCounterHiRes(); t.push_back(c - b); if (q % 3 == 0){ A.timerTick(); sc.frame(); f.push_back(Time::getMillisecondCounterHiRes() - c); } Thread::sleep(3); }
        G.mouseUp(to(G, at(.4f, 0))); come(); std::sort(t.begin(), t.end()); std::sort(f.begin(), f.end()); const int n = W.lab().moves - m0; const auto p = [](const std::vector<double>& z, double w){ return z[(size_t)(w * (double)(z.size() - 1))]; };
        check(p(t, .99) < room * .6 && n > 60, "eight rings playing, a finger pulling for 4 s: a block of " + String(room, 1) + " ms takes " + String(p(t, .5), 2) + " ms, " + String(p(t, .99), 2) + " at the 99th of 100; " + String(n / 4) + " answers a second, a frame's work " + String(p(f, .5), 1) + " ms"); }
      { // how long a frame takes
        for (auto sz : { std::pair<int, int>{ 411, 891 }, std::pair<int, int>{ 891, 411 } }){ v.setSize(sz.first, sz.second); v.resized(); start(3, true); set("plaits", 9); toRow(3); open(); Image img(Image::ARGB, W.getWidth() * 2, W.getHeight() * 2, true); double sum = 0; for (int k = 0; k < 30; k++){ Graphics g(img); g.addTransform(AffineTransform::scale(2.f)); const double t0 = Time::getMillisecondCounterHiRes(); W.paintEntireComponent(g, false); sum += Time::getMillisecondCounterHiRes() - t0; } std::printf("     the Wave view at %dx%d (x2 pixels): %.2f ms a frame\n", W.getWidth(), W.getHeight(), sum / 30); } v.setSize(411, 891); v.resized(); }
      wipe();
    }
    v.setSize(412, 915); v.resized(); A.loadPreset("Live"); pump(0.1);
    }
    if (part.isEmpty() || part == "moves"){
    // ----- what moves what: SIDECHAIN, and seeing it -----
    auto mid = [](Component& c){ return c.getLocalBounds().toFloat().getCentre(); };
    auto json = [&]{ return A.currentJson(); };
    auto snd = [&](int i){ euclid::RingSound s; A.read([&](const Engine&, const Sound& S){ s = S.rings[(size_t)i]; }); return s; };
    auto live = [&]{ euclid::LiveState s; A.live.read(s); return s; };
    // eight rings: a kick on every beat, the others busier; ring 4 a held synth. Nothing moves anything
    auto start = [&](int sel, bool playing){ if (A.previewing()) A.cancelPreview(); if (A.playing()) A.toggle(); while (A.canUndo()) A.undo(); A.loadPreset("Start"); while ((int)A.view.rings.size() < 8 && A.addRing()) pump(0.02);
      A.edit([](Engine& E, Sound& S){ E.keepSeed = 5; for (int i = 0; i < 8; i++){ auto& t = E.rings[(size_t)i]; t.mute = t.solo = false; t.mod.routes.clear(); E.setMode(i, euclid::Mode::Euclid); t.n = 16; t.k = i == 0 ? 4 : 8; t.r = 0; auto& r = S.rings[(size_t)i]; r.dk = 0; r.dkBy = 0; r.dkBack = 0.35;
          if (i == 4){ r.hasSyn = true; r.syn = {}; r.syn.k = "plaits"; r.syn.m = 6; r.syn.hd = true; r.syn.ti = .4; r.syn.mo = .5; r.syn.ha = .5; r.vol = 0.8; r.pan = 0; } E.ringChanged(i); } }, false);
      A.select(sel); if (playing) A.toggle(); pump(0.05); };
    auto big = [&](int f){ if (sc.page || sc.sheet) sc.back(); R.setZoom(3); pump(0.1); R.settle(); sc.setFace(f); sc.panel.firstPage(); sc.panel.resized(); pump(0.05); };
    auto row = [&](const String& name) -> Component* {   // the row of that name, on whichever page it is
      for (int q = 0; q < jmax(1, sc.panel.pages()); q++){ for (auto* c : sc.panel.getChildren()) if (c->isVisible() && c->getName() == name) return c; sc.panel.nextPage(); } return nullptr; };
    auto slide = [&](Component& c, float px){ const auto a = mid(c); std::vector<Point<float>> p; for (int k = 0; k <= 10; k++) p.push_back(a.translated(px * (float)k / 10, 0)); dragPath(c, p, 0); pump(0.04); };
    auto kids = [&](Component& c, const String& label) -> Component* { std::function<Component*(Component&)> f = [&](Component& o) -> Component* { for (auto* ch : o.getChildren()){ if (!ch->isVisible()) continue; if (auto* b = dynamic_cast<ValueBar*>(ch); b && b->p.label == label) return ch; if (auto* b = dynamic_cast<Choice*>(ch); b && b->label == label) return ch; if (auto* b = f(*ch)) return b; } return nullptr; }; return f(c); };
    // ring i by itself, the same run without its SIDECHAIN and with it: how much softer it is right after the kick's hits, and right before them (dB)
    auto dip = [&](int i, bool alone = true){ std::array<std::vector<float>, 2> L; double t0 = 0; const double sr = A.sampleRate(), beat = 60 / A.view.bpm; const double dk = snd(i).dk;
      for (int w = 0; w < 2; w++){ if (A.playing()) A.toggle(); A.renderOffline(1.5); A.toggle();   // (a kept run starts with the rings as they were: solo comes after)
        A.edit([&](Engine& E, Sound& S){ for (int k = 0; k < 8; k++){ auto& t = E.rings[(size_t)k]; t.solo = alone && k == i; t.mute = !alone && k != i; } S.rings[(size_t)i].dk = w ? dk : 0; }, false);
        A.read([&](const Engine& E, const Sound& S){ t0 = E.nextTime() - S.now(); }); A.renderOffline(3, &L[(size_t)w]); }
      A.edit([](Engine& E, Sound&){ for (auto& t : E.rings) t.solo = t.mute = false; }, false); std::array<double, 2> after{ 1e-12, 1e-12 }, before{ 1e-12, 1e-12 };
      for (int w = 0; w < 2; w++) for (int b = 1; b < 5; b++) for (int k = 0; k < (int)(0.04 * sr); k++){ const size_t a = (size_t)((t0 + b * beat + 0.004) * sr) + (size_t)k, z = (size_t)((t0 + b * beat - 0.05) * sr) + (size_t)k; const auto& X = L[(size_t)w]; if (a < X.size()) after[(size_t)w] += X[a] * X[a]; if (z < X.size()) before[(size_t)w] += X[z] * X[z]; }
      return std::pair<double, double>(10 * std::log10(after[1] / after[0]), 10 * std::log10(before[1] / before[0])); };
    v.setSize(411, 891); v.resized(); pump(0.1);
    if (true){
      { // SIDECHAIN's rows: they change the sound, one undo step each, and they're saved
        start(4, true); big(2); const String j0 = json();
        auto* D = dynamic_cast<ValueBar*>(row("Sidechain")); const int u = A.undoDepth(); if (D) slide(*D, 200); const auto s1 = snd(4); const double shown = D ? D->value() : -1; const auto d1 = dip(4);
        check(D && s1.dk > 0.5 && s1.dkBy == 0 && std::abs(shown - s1.dk) < 1e-9 && A.undoDepth() == u + 1 && std::abs(d1.first - 20 * std::log10(1 - s1.dk)) < 1.5 && d1.second > -1.5, "SIDECHAIN dragged up: one undo step, and the ring goes down by it at the kick's hits (" + pct(s1.dk) + ": " + String(d1.first, 1) + " dB right after them, " + String(d1.second, 1) + " right before)");
        auto* C = dynamic_cast<ValueBar*>(row("Release")); if (C) slide(*C, 60); const auto s2 = snd(4); check(C && s2.dkBack > s1.dkBack && C->p.fmt(C->value()) == String(euclid::RingSound::duckMs(s2.dkBack)) + " ms", "RELEASE: slower, in ms (" + (C ? C->p.fmt(C->value()) : String()) + ")");
        const String j = json(); A.loadPreset("Live"); pump(0.03); const bool in = A.importText(j, "x.json"); const auto s3 = snd(4); check(in && json() == j && std::abs(s3.dk - s2.dk) < 0.006 && s3.dkBy == 0 && std::abs(s3.dkBack - s2.dkBack) < 0.006, "saved and opened again: the same SIDECHAIN");
        start(4, true); big(2); check(json() == j0 && !j0.contains("\"dk\""), "off, it isn't in the file"); }
      { // SOURCE: a dot for each other ring; a tap chooses, and turns SIDECHAIN on; the ring itself isn't there; it can be slid over
        start(4, true); big(2); auto* B = dynamic_cast<rows::ByRow*>(row("Source")); const int u = A.undoDepth(); bool all = B && B->size() == 7; String who; if (B) for (int k = 0; k < 7; k++){ tap(*B, B->dot(k).getCentre()); pump(0.03); const auto s = snd(4); who << " " << s.dkBy; all = all && s.dkBy == (k < 4 ? k : k + 1) && std::abs(s.dk - 0.6) < 1e-9 && B->dot(k).getWidth() >= 24; }
        check(all && A.undoDepth() == u + 7, "SOURCE: a tap on each dot, that ring ducks it, 60% at first (" + who.trim() + ")");
        A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0.3; }); pump(0.02); if (B) dragPath(*B, { B->dot(6).getCentre(), B->dot(3).getCentre(), B->dot(1).getCentre() }, 0); pump(0.03); check(snd(4).dkBy == 1 && std::abs(snd(4).dk - 0.3) < 1e-9, "slid along and let go: the one under the finger, and SIDECHAIN as it was");
        A.select(0); pump(0.05); auto* D0 = dynamic_cast<ValueBar*>(row("Sidechain")); if (D0) slide(*D0, 100); check(D0 && snd(0).dk > 0.2 && snd(0).dkBy == 1, "the first ring's SIDECHAIN: by the second, never by itself"); }
      { // the source muted, or quiet because this one's solo: it still ducks
        start(4, true); A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0.8; S.rings[4].dkBy = 0; }); const double alone = dip(4).first, muted = dip(4, false).first; check(alone < -10 && std::abs(alone - muted) < 1.5, "the kick muted, or the ring alone: it ducks all the same (" + String(alone, 1) + " and " + String(muted, 1) + " dB)"); }
      { // the same three in the ring's own pages
        start(4, true); big(2); sc.openPage(1); sc.ctx.setTab(2); pump(0.1); auto* D = dynamic_cast<ValueBar*>(kids(sc.ctx, "Sidechain")); auto* B = dynamic_cast<Choice*>(kids(sc.ctx, "Source")); auto* C = dynamic_cast<ValueBar*>(kids(sc.ctx, "Release")); bool ok = D && B && C && B->options.size() == 7 && B->value() == -1;
        if (ok){ B->pick(2); pump(0.05); D = dynamic_cast<ValueBar*>(kids(sc.ctx, "Sidechain")); B = dynamic_cast<Choice*>(kids(sc.ctx, "Source")); ok = snd(4).dkBy == 2 && std::abs(snd(4).dk - 0.6) < 1e-9 && D && B && std::abs(D->value() - 0.6) < 1e-9 && B->options[B->value()] == A.view.rings[2].name; }
        check(ok, "the same three in the ring's pages, SOUND"); sc.back(); pump(0.05); }
    }
    // the mark and the name on the controls, and the tap that turns one into the move's amount
    auto route = [&](int i, const char* s, const char* d, double a, const char* by = ""){ A.edit([=](Engine& E, Sound&){ euclid::ModRoute r; r.s = s; r.d = d; r.a = a; r.v = by; E.rings[(size_t)i].mod.routes.push_back(r); }, false); pump(0.03); };
    auto amountOf = [&](int i, int k){ double a = 99; A.read([&](const Engine& E, const Sound&){ const auto& R = E.rings[(size_t)i].mod.routes; if (k < (int)R.size()) a = R[(size_t)k].a; }); return a; };
    auto fader = [&](const String& n){ return dynamic_cast<ValueBar*>(row(n)); };
    // ring 4 alone, everything new (its voices too: the same settings give the same samples), set up like that and played: what's heard in those seconds
    auto hear = [&](double secs, std::function<void(Engine&, Sound&)> set){ std::vector<float> L; start(4, false); A.edit([&](Engine& E, Sound& S){ for (int k = 0; k < 8; k++) E.rings[(size_t)k].solo = k == 4; set(E, S); }, false); big(2); A.toggle(); A.renderOffline(secs, &L); A.refresh(); sc.frame(); return L; };
    auto by = [](Engine& E, const char* s, const char* d, double a){ euclid::ModRoute r; r.s = s; r.d = d; r.a = a; E.rings[4].mod.routes.push_back(r); };
    auto apart = [](const std::vector<float>& a, const std::vector<float>& b){ double d = 0, n = 1e-12; for (size_t k = 0; k < jmin(a.size(), b.size()); k++){ d += (a[k] - b[k]) * (a[k] - b[k]); n += a[k] * a[k]; } return std::sqrt(d / n); };
    {
      { // whose names, where: the strongest's, its colour, +1 for another; nothing where nothing moves it; SOURCE changed: the new one's
        start(4, true); A.edit([](Engine& E, Sound& S){ S.rings[4].dk = 0.6; S.rings[4].dkBy = 0; E.rings[4].mod.lfo[0].r = 0.37; }, false); route(4, "lfo1", "s.ti", 0.3); route(4, "hit:2", "s.ti", -0.5); route(4, "m2", "s.co", 0.4); route(4, "fol:1", "a.pan", 0.4); route(4, "lfo2", "s.ha", 0.5, "m1"); big(2);
        auto name = [&](const char* n){ auto* f = fader(n); return f ? f->moved.name() : String("?"); }; auto colour = [&](const char* n){ auto* f = fader(n); return f && f->moved.any() ? f->moved.first().colour() : Colour(); };
        const String said = name("Tone") + ", " + name("Shape") + ", " + name("Body") + ", " + name("Decay") + ", " + name("Level") + ", " + name("Pan"); const auto ring = [&](int i){ return A.view.rings[(size_t)i].name.toUpperCase(); };
        check(name("Tone") == ring(2) + " +1" && name("Shape") == "MACRO 2" && name("Body") == "LFO 2" && name("Decay").isEmpty() && name("Level") == ring(0) && name("Pan") == ring(1) && colour("Tone") == eui::theme().ring(2) && colour("Shape") == eui::theme().knob(1) && colour("Body") == Colour(0xffC9F23A) && colour("Level") == eui::theme().ring(0), "under each fader's name, who moves it, in its colour (" + said + ")");
        A.edit([](Engine&, Sound& S){ S.rings[4].dkBy = 6; }); pump(0.04); check(name("Level") == ring(6) && colour("Level") == eui::theme().ring(6), "SOURCE changed: LEVEL names that one (" + name("Level") + ")");
        A.edit([](Engine& E, Sound& S){ E.rings[4].mod.routes[1].x = true; E.rings[4].mod.routes[2].a = 0; S.rings[4].dk = 0; }); pump(0.04); check(name("Tone") == "LFO 1" && name("Shape").isEmpty() && name("Level").isEmpty(), "one switched off, one at 0, SIDECHAIN off: their names go");
        A.edit([](Engine& E, Sound& S){ E.rings[4].mod.routes[3].s = "hit:9"; S.rings[4].syn.k = "braids"; S.rings[4].syn.m = 0; }); pump(0.04); int left = (int)A.view.rings[4].moves.size(); check(left == 1 && name("Pan").isEmpty(), "a ring that isn't there, and Body on a sound without one: nothing (" + String(left) + " left: " + (left ? A.view.rings[4].moves[0].words() : String()) + ")"); }
      { // the mark is where the sound is. A held move: the sound with it, and without it but the control at the mark, 2% either side of it further off. Tone, Shape, Pan, Level
        String said; bool all = true; struct T3 { const char* label; const char* dst; double a; void (*put)(euclid::RingSound&, double); };
        for (const T3& t : { T3{ "Tone", "s.ti", 0.5, [](euclid::RingSound& r, double x){ r.syn.ti = x; } }, T3{ "Shape", "s.co", -0.6, [](euclid::RingSound& r, double x){ r.syn.mo = x; } }, T3{ "Pan", "a.pan", 0.35, [](euclid::RingSound& r, double x){ r.pan = x; } }, T3{ "Level", "a.lv", -0.2, [](euclid::RingSound& r, double x){ r.vol = x; } } }){
          auto as = [&](Engine& E, Sound& S){ E.globals["m1"] = 0.7; S.rings[4].vol = 0.5; };
          const auto with = hear(0.7, [&](Engine& E, Sound& S){ as(E, S); by(E, "m1", t.dst, t.a); }); auto* f = fader(t.label); A.refresh(); const double m = f ? f->moved.mark() : -9, v0 = f ? f->value() : -9, span = f ? f->p.hi - f->p.lo : 1;
          std::array<double, 3> d{}; for (int k = 0; k < 3; k++) d[(size_t)k] = apart(with, hear(0.7, [&](Engine& E, Sound& S){ as(E, S); t.put(S.rings[4], m + (k - 1) * 0.02 * span); }));
          const bool ok = f && std::abs(m - v0) > 0.1 * span && d[1] < 0.25 * d[0] && d[1] < 0.25 * d[2] && d[1] < 0.01; all = all && ok; said << (said.isEmpty() ? "" : "; ") << t.label << " at " << String(v0, 2) << ", the mark at " << String(m, 3) << ": " << String(d[1] * 100, 2) << "% off there, " << String(d[0] * 100, 1) << " and " << String(d[2] * 100, 1) << " beside it"; }
        check(all, "the mark is where the sound is (" + said + ")"); }
      { // moving: an LFO on Level, and SIDECHAIN with it. As loud as the mark says, ten times over (the same run without them beside it)
        auto as = [](Engine& E, Sound& S){ S.rings[4].vol = 0.25; E.rings[4].mod.lfo[0].r = 8; }; const auto dry = hear(2.4, as);
        std::vector<float> wet, bit; std::vector<std::pair<size_t, double>> marks; hear(0.0, [&](Engine& E, Sound& S){ as(E, S); by(E, "lfo1", "a.lv", 0.12); S.rings[4].dk = 0.7; S.rings[4].dkBy = 0; }); auto* f = fader("Level"); for (int k = 0; k < 40; k++){ bit.clear(); A.renderOffline(0.06, &bit); wet.insert(wet.end(), bit.begin(), bit.end()); A.refresh(); if (f) marks.push_back({ wet.size(), f->moved.mark() }); }
        double worst = 0, lo = 9, hi = 0; int n = 0; const size_t late = (size_t)euclid::Compressor(A.sampleRate()).latency();   // (the mark is for the start of the last block, and the mix comes out this much later)
        for (auto& [end, m] : marks){ double off = 9; for (int o = -384; o <= 384; o += 64){ const size_t at = (size_t)((int)(end - 256 + late) + o); double w = 0, d = 0; for (size_t k = at - 120; k < at + 120 && k < dry.size() && k < wet.size(); k++){ w += wet[k] * wet[k]; d += dry[k] * dry[k]; }   // within 8 ms: a picture is 16
            if (d < 1e-7) continue; const double is = 0.25 * std::sqrt(w / d); off = jmin(off, std::abs(is - m)); if (o == 0){ n++; lo = jmin(lo, is); hi = jmax(hi, is); } }
          if (off < 9) worst = jmax(worst, off); }
        check(n > 25 && hi - lo > 0.2 && worst < 0.02 * 1.5, "moving too: an LFO on Level, and SIDECHAIN (heard from " + pct(lo) + " to " + pct(hi) + ", the mark never more than " + String(worst / 1.5 * 100, 1) + "% of the fader away within half a picture, " + String(n) + " looks)");
        if (A.playing()) A.toggle(); pump(0.06); check(f && f->moved.mark() == f->value(), "stopped: the mark's on the knob"); }
      { // a tap on the name: the fader is that move's amount, one undo step a drag, the control itself untouched; again: back
        start(4, true); A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0.6; S.rings[4].dkBy = 0; }, false); route(4, "lfo1", "s.ti", 0.3); route(4, "lfo2", "a.lv", 0.9); big(2); auto* f = fader("Tone"); if (f) tap(*f, { 20, mid(*f).y }); pump(0.03); const bool on = f && f->moved.turned() && f->moved.of().words() == "LFO 1 " + String(CharPointer_UTF8("\xe2\x86\x92")) + " TONE" && f->moved.value() == "+30%"; const int u = A.undoDepth();
        if (f) slide(*f, -90); const double a = amountOf(4, 0), ti = snd(4).syn.ti; const String shown = f ? f->moved.value() : String(); check(on && a < -0.1 && a >= -1 && ti == 0.4 && A.undoDepth() == u + 1 && shown == String(roundToInt(a * 100)) + "%", "LFO 1 under TONE tapped: the fader is how much, " + shown + " after a drag, one undo step, Tone untouched");
        A.undo(); pump(0.03); const double back = f ? f->moved.amount() : 9; if (f) slide(*f, 1000); const double most = amountOf(4, 0); if (f) tap(*f, { 20, mid(*f).y }); pump(0.03); check(back == 0.3 && most == 1 && f && !f->moved.turned(), "undone, it's +30% again; it stops at 100%; and another tap brings Tone back");
        if (f) slide(*f, 60); check(snd(4).syn.ti > 0.45 && amountOf(4, 0) == 1, "then it's Tone again under the finger"); if (f){ f->mouseDoubleClick(ev(*f, { 200, 20 }, { 200, 20 })); } pump(0.03);
        const int u2 = A.undoDepth(); if (f){ tap(*f, { 20, 20 }); tap(*f, { 20, 20 }); f->mouseDoubleClick(ev(*f, { 20, 20 }, { 20, 20 })); } pump(0.03); check(f && !f->moved.turned() && A.undoDepth() == u2, "two quick taps on the name: there and back, and nothing set");
        // down to nothing: it stays in the list, off, and its name goes
        if (f){ A.edit([](Engine& E, Sound&){ E.rings[4].mod.routes[0].a = 0.1; }); pump(0.03); tap(*f, { 20, 20 }); slide(*f, -float(f->getWidth()) * 0.05f); } const double none = amountOf(4, 0); if (f) tap(*f, { 20, 20 }); pump(0.03); check(none == 0 && f && !f->moved.shows() && A.view.rings[4].moves.size() == 2, "taken to 0%: off, still among the routes, and its name gone");
        // LEVEL, ducked: the tap goes to DUCK, whatever else moves it
        f = fader("Level"); const String nm = f ? f->moved.name() : String(); if (f){ tap(*f, { 20, 20 }); pump(0.03); slide(*f, 40); } const double dk = snd(4).dk; check(f && nm == "KICK +1" && f->moved.of().route == -1 && dk > 0.65 && dk < 0.95 && std::abs(amountOf(4, 1) - 0.9) < 1e-9 && snd(4).vol == 0.8, "on LEVEL, ducked by the kick: the tap is SIDECHAIN (" + pct(dk) + "), the LFO as it was");
        // left alone it goes back by itself
        const uint32 t0 = Time::getMillisecondCounter(); while (Time::getMillisecondCounter() - t0 < 3700){ Thread::sleep(100); A.timerTick(); } const bool still = f && f->moved.turned(); Thread::sleep(500); A.timerTick(); check(still && !f->moved.turned(), "four seconds without a touch: LEVEL again");
        A.select(5); pump(0.05); big(2); }
      { // a number's row: NOTES' Octave
        start(5, true); A.edit([](Engine& E, Sound& S){ auto& r = S.rings[5]; r.hasSyn = true; r.syn = {}; r.syn.k = "plaits"; r.syn.m = 6; E.rings[5].role = "melody"; E.rings[5].style = "up"; E.globals["m3"] = 1; }, false); route(5, "m3", "q.oc", 0.5); big(1); auto* n = dynamic_cast<rows::NumRow*>(row("Octave")); pump(0.6); const auto s = n ? n->screen() : Rectangle<float>(); const double was = n ? n->moved.mark() : 0; const String nm = n ? n->moved.name() : String();
        if (n) tap(*n, { s.getX() + 30, s.getCentreY() }); pump(0.03); const bool on = n && n->moved.turned(); const int u = A.undoDepth(); if (n) dragPath(*n, { s.getCentre(), s.getCentre().translated(-60, 0) }, 0); pump(0.03); const double a = amountOf(5, 0); if (n) n->key(true).onClick(); const double b = amountOf(5, 0); double oct = 0; A.read([&](const Engine& E, const Sound&){ oct = E.rings[5].oct; });
        check(n && nm == "MACRO 3" && was == 4 && on && std::abs(a - 0.1) < 0.011 && std::abs(b - a - 0.05) < 1e-9 && A.undoDepth() == u + 2 && oct == 3, "OCTAVE, by MACRO 3: 3, heard at " + String(was, 0) + "; its name tapped: how much, by a drag (" + pct(a) + ") and by + (" + pct(b) + ")"); }
      { // and in the ring's own pages
        start(4, true); route(4, "lfo1", "s.ti", 0.3); sc.openPage(1); sc.ctx.setTab(2); pump(0.1); auto* f = dynamic_cast<ValueBar*>(kids(sc.ctx, "Tone")); const bool named = f && f->moved.name() == "LFO 1"; if (f){ tap(*f, { 10, 20 }); slide(*f, 50); } check(named && f->moved.turned() && amountOf(4, 0) > 0.4 && snd(4).syn.ti == 0.4, "the same on the ring's SOUND page (" + (f ? f->moved.name() + ", " + f->moved.value() + ", Tone " + String(snd(4).syn.ti) : String("no Tone")) + ")"); sc.back(); pump(0.05); }
    }
    // the open ring's cables
    {
      const String to = String(CharPointer_UTF8(" \xe2\x86\x92 ")); auto said = [&]{ StringArray s; for (auto& c : R.cables()) s.add(c.move->words()); return s; };
      { // one for each route that's on, none for one that's off; the words name who does it, after a change of SOURCE too; the strongest three, and how many more
        start(4, true); big(-1); const bool none = R.cables().empty() && R.moreMoves() == 0 && !sc.moreMoves.isVisible();
        A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0.6; S.rings[4].dkBy = 0; }); route(4, "lfo1", "s.ti", 0.3); pump(0.05); const auto two = said(); A.edit([](Engine&, Sound& S){ S.rings[4].dkBy = 6; }); pump(0.05); const auto by = said();
        A.edit([](Engine& E, Sound& S){ E.rings[4].mod.routes[0].x = true; S.rings[4].dk = 0; }); pump(0.05); const auto off = said();
        check(none && two == StringArray{ "KICK" + to + "LEVEL", "LFO 1" + to + "TONE" } && by == StringArray{ "HAT 2" + to + "LEVEL", "LFO 1" + to + "TONE" } && off.isEmpty(), "a cable for each that's on: " + two.joinIntoString(", ") + "; SOURCE changed: " + by[0] + "; both off: none");
        A.edit([](Engine& E, Sound& S){ E.rings[4].mod.routes[0].x = false; S.rings[4].dk = 0.25; S.rings[4].dkBy = 0; }); route(4, "m2", "s.co", 0.5); route(4, "hit:2", "s.ha", -0.4); route(4, "lfo2", "g.dj", 0.9); pump(0.05); auto four = said(); four.sort(false);
        check(four == StringArray{ "HAT" + to + "BODY", "KICK" + to + "LEVEL", "MACRO 2" + to + "SHAPE" } && R.moreMoves() == 2 && sc.moreMoves.isVisible() && sc.moreMoves.n == 2 && sc.moreMoves.getWidth() >= 44 && sc.moreMoves.getHeight() >= 44, "five: SIDECHAIN and the strongest two others that end on this ring (" + four.joinIntoString(", ") + "), and +" + String(sc.moreMoves.n));
        tap(sc.moreMoves, mid(sc.moreMoves)); pump(0.05); const bool mod = sc.page == 1 && sc.ctx.tab() == 3; sc.back(); pump(0.05); check(mod && !sc.page, "+2 tapped: the ring's MOD page"); 
        A.setShowMoves(false); pump(0.04); const bool gone = R.cables().empty() && !sc.moreMoves.isVisible(); A.setShowMoves(true); pump(0.04); check(gone && R.cables().size() == 3, "not wanted: no cables and no +2"); }
      { // the rings behind the open one, kept as a picture: the same but for the rounding at their edges (half a pixel off would be 59), made every third frame, and at once when one of them goes quiet
        start(4, true); auto look = [&](float k){ return v.createComponentSnapshot(v.getLocalBounds(), true, k); };   // (the whole window, as the phone paints it)
        auto far = [](const Image& a, const Image& b){ int m = 0; const Image::BitmapData A(a, Image::BitmapData::readOnly), B(b, Image::BitmapData::readOnly); for (int y = 0; y < a.getHeight(); y++) for (int x = 0; x < a.getWidth(); x++){ const auto p = A.getPixelColour(x, y), q = B.getPixelColour(x, y); m = jmax(m, std::abs(p.getRed() - q.getRed()), jmax(std::abs(p.getGreen() - q.getGreen()), std::abs(p.getBlue() - q.getBlue()))); } return m; };
        String off; for (int f : { -1, 2 }) for (float k : { 1.f, 2.f, 2.625f, 2.75f }){ big(f); R.settle(); R.keeps = true; const int b0 = R.behinds; const auto kept = look(k); const bool made = R.behinds == b0 + 1; R.keeps = false; const auto drawn = look(k); R.keeps = true; const int d = far(kept, drawn); if (d > 12 || !made) off << " " << f << "/" << k << ": " << d << (made ? "" : " not kept"); }
        big(-1); R.settle(); const auto one = look(2.f); const int b1 = R.behinds; for (int k = 0; k < 30; k++){ R.frame(); look(2.f); } const int b2 = R.behinds - b1; const auto before = look(2.f); A.quiet([](std::vector<euclid::Ring>& r){ r[0].mute = true; }); A.renderOffline(0.05); R.frame(); const int b3 = R.behinds; const auto after = look(2.f); const bool atOnce = R.behinds == b3 + 1;
        A.quiet([](std::vector<euclid::Ring>& r){ r[0].mute = false; }); pump(0.05); R.setZoom(0); R.settle(); const int b4 = R.behinds; look(2.f); const bool only = R.behinds == b4;
        check(off.isEmpty() && b2 == 10 && atOnce && only, "behind the open ring, the others as one picture: the same to look at (" + (off.isEmpty() ? String("within 12 of 255, on four sizes of pixel") : off) + "), made " + String(b2) + " times in 30 frames, at once when one goes quiet" + (atOnce ? "" : ": NO") + ", never with none open" + (only ? "" : ": NO")); }
      { // any three moves, at any size, on any face: nothing on anything else
        int sets = 0, shown = 0, wanted = 0, told = 0, lands = 0; String bad, per, odd; Random rnd(7); static const char* S0[] = { "lfo1", "lfo2", "env", "m1", "m4", "rnd", "xy.x", "t2", "mx1", "hit:0", "hit:1", "hit:2", "hit:6", "hit:7", "fol:3", "fol:5" }; static const char* D0[] = { "s.ti", "s.co", "s.ha", "a.pan", "a.sr", "a.sb", "s.pc", "q.vel", "q.gl", "s.ta" };
        for (auto [w, h] : std::initializer_list<std::pair<int, int>>{ { 411, 891 }, { 360, 740 }, { 891, 411 }, { 320, 640 }, { 740, 360 } }){ v.setSize(w, h); v.resized(); start(4, false); const int sh0 = shown, wa0 = wanted, to0 = told;
          for (int n : { 16, 32, 7 }) for (int f : { -1, 1 }){ A.edit([n](Engine& E, Sound&){ E.rings[4].n = n; E.rings[4].role = "melody"; E.ringChanged(4); }, false); big(f);
            for (int q = 0; q < 12; q++){ const int k = 1 + q % 5; A.edit([&](Engine& E, Sound& S){ auto& r = E.rings[4].mod.routes; r.clear(); for (int j = 0; j < k; j++){ euclid::ModRoute m; m.s = S0[rnd.nextInt(16)]; m.d = D0[rnd.nextInt(10)]; if (rnd.nextInt(6) == 0) m.v = "lfo2"; m.a = 0.2 + 0.1 * rnd.nextInt(8); r.push_back(m); } S.rings[4].dk = q % 3 ? 0.5 : 0; S.rings[4].dkBy = rnd.nextInt(4); }, false);
              A.refresh(); sc.frame(); const auto C = R.cables(); sets++; shown += (int)C.size(); for (auto& x : C){ const auto& mv = *x.move; auto wd = [](const String& s){ return GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), s); }; if (x.text.contains(to.trim())) told++; if (x.text == mv.lands()) lands++; if (x.text != mv.words() && x.text != mv.brief() && x.text != mv.lands() && wd(x.text) >= wd(mv.lands())) odd << " " << x.text; } wanted += jmin(3, (int)A.view.rings[4].moves.size());
              if (std::getenv("CABLES")){ String t; for (auto& m : A.view.rings[4].moves) t << m.words() << " " << pct(m.amount) << ", "; String c; for (auto& x : C) c << x.text << " @" << x.words.toNearestInt().toString() << "; "; std::printf("     %dx%d n%d f%d: %s=> %s ring %.0f at %s\n", w, h, n, f, t.toRawUTF8(), c.toRawUTF8(), R.bigRing().getWidth() / 2, R.hubCentre().toString().toRawUTF8()); }
              std::vector<std::pair<String, Rectangle<float>>> no; for (int t = 0; t < (int)R.rowChips().size(); t++) no.push_back({ "a tab", R.rowChip(t) }); no.push_back({ "M", R.quietKey(false) }); no.push_back({ "S", R.quietKey(true) }); no.push_back({ "the words between", R.quietWhy() }); if (R.moreMoves() > 0) no.push_back({ "+N", R.moreKey().reduced(6, 10) });
              auto say = [&](const String& t){ if (bad.length() < 600) bad << "; " << w << "x" << h << " n" << n << " f" << f << ": " << t; }; const auto o = R.hubCentre(); float reach = 0; for (int p = 0; p < n; p++) reach = jmax(reach, R.keyCentre(p).getDistanceFrom(o));
              for (size_t a = 0; a < C.size(); a++){ const auto wa = C[a].words.withSizeKeepingCentre(C[a].words.getWidth(), 13), na = C[a].node ? Rectangle<float>(16, 16).withCentre(C[a].at) : Rectangle<float>(); const float r = C[a].words.getWidth() / (GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), C[a].text) + 1);
                if (!R.getLocalBounds().toFloat().contains(wa)) say(C[a].text + " out of the glass"); if (r < 0.74f) say(C[a].text + " at " + pct(r));
                for (auto& [nm, x] : no){ if (wa.intersects(x) || na.intersects(x)) say(C[a].text + " on " + nm); if (nm == "M" || nm == "S" || nm == "the words between") for (float u = 0; u <= 1; u += 0.05f) if (x.contains(C[a].wire.getPointAlongPath(C[a].wire.getLength() * u))){ say("the cable of " + C[a].text + " over " + nm); break; } }
                for (auto c : { wa.getTopLeft(), wa.getTopRight(), wa.getBottomLeft(), wa.getBottomRight(), Point<float>(jlimit(wa.getX(), wa.getRight(), o.x), wa.getBottom()) }) if (c.getDistanceFrom(o) < reach + 3){ say(C[a].text + " on the ring"); break; }
                for (size_t b = 0; b < C.size(); b++) if (a != b){ if (b > a && (wa.intersects(C[b].words.withSizeKeepingCentre(C[b].words.getWidth(), 13)) || na.intersects(C[b].words))) say(C[a].text + " on " + C[b].text);
                  Path flat; const float len = C[b].wire.getLength(); for (float u = 0; u <= 1; u += 0.01f){ const auto p = C[b].wire.getPointAlongPath(len * u); if (p.y > R.rowChip(0).getBottom() && (wa.contains(p) || na.contains(p))){ say("the cable of " + C[b].text + " over " + C[a].text); break; } }
                  if (b > a){ const float la = C[a].wire.getLength(); bool hit = false; auto p0 = C[a].wire.getPointAlongPath(la * 0.12f); for (float u = 0.14f; u <= 1 && !hit; u += 0.02f){ const auto p1 = C[a].wire.getPointAlongPath(la * u); auto q0 = C[b].wire.getPointAlongPath(len * 0.12f); for (float t = 0.14f; t <= 1 && !hit; t += 0.02f){ const auto q1 = C[b].wire.getPointAlongPath(len * t); Point<float> x; hit = Line<float>(p0, p1).intersects(Line<float>(q0, q1), x) && x.y > (R.tabsUp() && w < h ? R.rowChip(0).getBottom() + 2 : 0.f); q0 = q1; } p0 = p1; } if (hit) say("the cables of " + C[a].text + " and " + C[b].text + " cross"); } } }
            } } per << "  " << w << "x" << h << " " << shown - sh0 << "/" << wanted - wa0 << " (" << told - to0 << " with what)"; }
        check(sets == 5 * 3 * 2 * 12 && bad.isEmpty() && shown > wanted * 2 / 3, "any moves at five sizes, 7 to 32 steps: no words or cable on a tab, the ring, M, S, the words between them, +N or each other (" + String(sets) + " sets, " + String(shown) + " cables of " + String(wanted) + ":" + per + ")" + bad);
        check(lands > 0 && odd.isEmpty(), "too little room for all of a cable's words: where it lands (" + String(lands) + " times), and only who where that's too long as well" + odd);
        for (auto [w, h] : std::initializer_list<std::pair<int, int>>{ { 360, 740 }, { 891, 411 } }){ v.setSize(w, h); v.resized(); start(4, false); A.edit([](Engine& E, Sound& S){ E.rings[4].n = 32; E.ringChanged(4); S.rings[4].syn.hd = false; S.rings[4].dk = 0.6; S.rings[4].dkBy = 0; for (const char* d : { "s.ti", "s.dc" }) if (const int l = E.motionLane(4, d, true); l >= 0){ euclid::MotionLine q; q.bars = 2; E.setMotion(4, l, q.drawn(0, -0.3, 1, 0.4)); } }, false); big(2); pump(0.05); sc.frame();
          String said3; for (auto& c : R.cables()) said3 << (said3.isEmpty() ? "" : ", ") << c.text; const String arrow = to.trim(); check(said3.contains("AUTOMATION" + to + "TONE") && said3.endsWith(", " + arrow + " DECAY") , "two sliders by hand, the second cable: " + said3 + " (" + String(w) + "x" + String(h) + ")"); }
        v.setSize(411, 891); v.resized(); pump(0.05); }
      { // it moves as the sound does: the kick's muted, and the white dot still sets off with each of its beats; the ring is smaller by as much as it's down
        start(4, true); A.edit([](Engine& E, Sound& S){ S.rings[4].dk = 1; S.rings[4].dkBy = 0; E.rings[0].mute = true; }, false); big(-1); int off = 0, looks = 0; bool was = false, small = true; double t0 = -1, t1 = 0; std::vector<double> gaps; float full = 0;
        for (int k = 0; k < 260; k++){ A.renderOffline(0.01); if (k % 3 == 0) A.timerTick(); sc.frame(); const auto C = R.cables(); if (C.size() != 1) continue; looks++; const auto& st = R.state(); const float u = R.sinceOff(4, *C[0].move, st.timeAt(euclid::LiveBus::wallNow())); const bool on = u < 1; if (on && !was){ off++; if (t0 >= 0) gaps.push_back(st.time - t1); t0 = 0; t1 = st.time; } was = on;
          const float r = C[0].end.getDistanceFrom(R.hubCentre()); full = jmax(full, r); if (full > 0 && looks > 60) small = small && std::abs(r / full - (1 - eui::RingsView::DIP * st.rings[4].duck)) < 0.02f; }
        const double beat = 60 / A.view.bpm; bool even = gaps.size() >= 3; for (double x : gaps) even = even && std::abs(x - beat) < 0.03; check(even && small && looks > 250, "the kick muted: a white dot sets off at each of its beats (" + String(off) + "), and the ring is as much smaller as it's down");
        R.dots = false; bool any = false; for (int k = 0; k < 60; k++){ A.renderOffline(0.01); sc.frame(); for (auto& c : R.cables()) any = any || R.sinceOff(4, *c.move, R.state().timeAt(euclid::LiveBus::wallNow())) < 1; } R.dots = true; check(!any, "with Android's animations off: no white dots");
        A.toggle(); pump(0.1); const auto C = R.cables(); check(C.size() == 1 && std::abs(C[0].end.getDistanceFrom(R.hubCentre()) - full) < 0.5f && R.sinceOff(4, *C[0].move, 1e9) >= 1, "stopped: the cable's there, and still"); }
    }
    // all the rings, and the rows
    {
      const String to = String(CharPointer_UTF8(" \xe2\x86\x92 ")); auto far = [&](int z){ if (sc.page || sc.sheet) sc.back(); R.setZoom(z); pump(0.1); R.settle(); pump(0.05); };
      auto said = [&]{ String s; for (auto& l : R.links()) s << (s.isEmpty() ? "" : ", ") << l.move->who << ">" << l.to; return s; };
      { // a link for each ring that moves another, a bead for each modulator's: on, and off again
        start(4, true); far(0); bool none = R.links().empty(); for (int i = 0; i < 8; i++) none = none && !R.beadOf(i);
        A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0.6; S.rings[4].dkBy = 0; }, false); route(4, "hit:0", "s.ti", 0.2); route(4, "m1", "s.co", 0.9); route(4, "lfo1", "s.ti", 0.3); route(6, "hit:2", "a.pan", 0.5); route(2, "m2", "a.pan", 0.5); route(6, "lfo2", "s.ti", 0.9); pump(0.05);
        const String on = said(); const bool beads = R.beadOf(4) && R.beadOf(4)->who == "LFO 1" && !R.beadOf(6) && !R.beadOf(2);
        A.edit([](Engine& E, Sound& S){ S.rings[4].dkBy = 6; for (int i : { 2, 4, 6 }) for (auto& r : E.rings[(size_t)i].mod.routes) r.x = true; }, false); pump(0.05); const String by = said(); const bool off = !R.beadOf(4);
        A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0; }, false); pump(0.05); check(none && on == "KICK>4, HAT>6" && beads && by == "HAT 2>4" && off && R.links().empty(), "all the rings: a link for each ring that moves another (" + on + "; SOURCE changed, the routes off: " + by + "), a bead where an LFO does, though a macro moves more, and nothing for a route that reaches nothing in that sound"); }
      { // any rings by any others: no link crosses another, or leaves the rings; each ends on the ring it moves
        int n = 0, sets = 0; String bad; Random rnd(11);
        for (auto [w, h] : std::initializer_list<std::pair<int, int>>{ { 411, 891 }, { 360, 740 }, { 891, 411 } }){ v.setSize(w, h); v.resized(); start(4, false); far(0);
          for (int q = 0; q < 40; q++){ A.edit([&](Engine& E, Sound& S){ for (int i = 0; i < 8; i++){ auto& r = E.rings[(size_t)i].mod.routes; r.clear(); for (int j = rnd.nextInt(4); j > 0; j--){ const int b = rnd.nextInt(8); if (b == i) continue; euclid::ModRoute m; m.s = "hit:" + std::to_string(b); m.d = "s.ti"; m.a = 0.2 + 0.1 * rnd.nextInt(8); r.push_back(m); } const int b = rnd.nextInt(8); S.rings[(size_t)i].dkBy = b; S.rings[(size_t)i].dk = b != i && rnd.nextBool() ? 0.5 : 0; } }, false);
            A.refresh(); sc.frame(); const auto L = R.links(); sets++; n += (int)L.size(); std::vector<std::vector<Point<float>>> P;
            for (auto& l : L){ const float len = l.wire.getLength(); P.emplace_back(); for (int k = 0; k <= 24; k++) P.back().push_back(l.wire.getPointAlongPath(len * (float)k / 24)); 
              if (std::abs(P.back()[0].getDistanceFrom(R.hubCentre()) - R.ringRadius(l.move->from)) > 3 || std::abs(l.end.getDistanceFrom(R.hubCentre()) - R.ringRadius(l.to)) > 3) bad << "; a link not from ring to ring"; }
            for (size_t a = 0; a < P.size(); a++) for (size_t b = a + 1; b < P.size(); b++) for (int j = 0; j < 24; j++) for (int k = 0; k < 24; k++) if (Point<float> x; Line<float>(P[a][(size_t)j], P[a][(size_t)j + 1]).intersects(Line<float>(P[b][(size_t)k], P[b][(size_t)k + 1]), x) && bad.length() < 300) bad << "; " << L[a].move->who << ">" << L[a].to << " over " << L[b].move->who << ">" << L[b].to; } }
        check(sets == 120 && n > 500 && bad.isEmpty(), "any rings by any others, at three sizes: no link crosses another, each goes from its ring to the one it moves (" + String(sets) + " sets, " + String(n) + " links)" + bad); v.setSize(411, 891); v.resized(); pump(0.05); }
      { // a bead goes in and out with its LFO; a link's white dot sets off with the kick
        start(4, true); far(0); A.edit([](Engine&, Sound& S){ S.rings[5].dk = 0.8; S.rings[5].dkBy = 0; }, false); route(4, "lfo1", "s.ti", 0.5); pump(0.05); float lo = 1e9f, hi = 0, worst = 0; int off = 0; bool was = false;
        for (int k = 0; k < 420; k++){ A.renderOffline(0.01); if (k % 3 == 0) A.timerTick(); sc.frame(); const auto* m = R.beadOf(4); const auto L = R.links(); if (!m || L.size() != 1) continue; const float r = R.bead(4).getDistanceFrom(R.hubCentre()); lo = jmin(lo, r); hi = jmax(hi, r);
          const float want = (R.swing(4, *m) * 2 - 1); worst = jmax(worst, std::abs(want) > 0.3f && std::abs(r - R.ringRadius(4)) > 3 && (r > R.ringRadius(4)) != (want > 0) ? 1.f : 0.f); const bool on = R.sinceOff(5, *L[0].move, R.state().timeAt(euclid::LiveBus::wallNow())) < 1; if (on && !was) off++; was = on; }
        check(hi - lo > 5 && worst == 0 && off >= 5, "playing: the bead goes in and out with LFO 1 (" + String(hi - lo, 1) + " px), and a white dot sets off at each kick (" + String(off) + ")"); }
      { // the rows: the dots in the colours of who, the open one's words, and MUTED or a solo before them
        start(4, false); far(1); auto has = [&](int ring, Colour c, bool open){ const auto r = R.rowArea(ring); const auto im = R.createComponentSnapshot(R.getLocalBounds()); int n0 = 0; for (int y = (int)r.getY() + 1; y < (int)(open ? r.getY() + 46 : r.getBottom()) - 1; y++) for (int x = 1; x < 11; x++){ const auto p = im.getPixelAt(x, y); if (std::abs(p.getRed() - c.getRed()) + std::abs(p.getGreen() - c.getGreen()) + std::abs(p.getBlue() - c.getBlue()) < 60) n0++; } return n0; };
        A.edit([](Engine&, Sound& S){ S.rings[4].dk = 0.6; S.rings[4].dkBy = 0; S.rings[6].dk = 0.4; S.rings[6].dkBy = 1; }, false); route(4, "lfo1", "s.ti", 0.3); route(4, "hit:2", "s.co", 0.2); pump(0.05);
        const Colour kick = R.mover(4, true)->colour(), lfo = R.mover(4, false)->colour(), clap = R.mover(6, true)->colour(); const int k4 = has(4, kick, false), l4 = has(4, lfo, false), c6 = has(6, clap, false), k6 = has(6, kick, false), l2 = has(2, lfo, false);
        check(k4 >= 4 && l4 >= 4 && c6 >= 4 && k6 == 0 && l2 == 0 && kick != clap, "the rows' dots, in the colours of who moves them: " + String(k4) + " and " + String(l4) + " px on one, " + String(c6) + " on another, none where nothing does");
        String bad; for (auto [w, h] : std::initializer_list<std::pair<int, int>>{ { 411, 891 }, { 360, 740 }, { 891, 411 }, { 320, 640 } }){ v.setSize(w, h); v.resized(); R.openRow(true); pump(0.1); R.settle(); pump(0.05); const auto W = R.rowWords(); const auto why = R.quietWhy();
            if (W.size() != 2 || !W[0].startsWith("KICK") || !W[1].startsWith("LFO 1") || !W[1].endsWith(" +1") || (w > 400 && (W[0] != "KICK" + to + "LEVEL" || W[1] != "LFO 1" + to + "TONE +1"))) bad << "; " << w << ": " << W.joinIntoString(", "); for (auto& t : W) if (0.7f * GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), t) > why.getWidth()) bad << "; " << w << ": " << t << " too long"; if (why.intersects(R.quietKey(false)) || why.intersects(R.quietKey(true))) bad << "; " << w << ": on M or S"; }
        v.setSize(411, 891); v.resized(); R.openRow(true); pump(0.1); R.settle(); pump(0.05); check(bad.isEmpty(), "the open row: " + R.rowWords().joinIntoString(", ") + ", between its name and M at four widths" + bad);
        A.edit([](Engine& E, Sound&){ E.rings[4].mute = true; }, false); pump(0.05); const int m = R.rowWords().size(); A.edit([](Engine& E, Sound&){ E.rings[4].mute = false; E.rings[0].solo = true; }, false); pump(0.05); const int s = R.rowWords().size(); A.edit([](Engine& E, Sound&){ E.rings[0].solo = false; }, false); pump(0.05);
        check(m == 0 && s == 0 && R.rowWords().size() == 2, "muted, or another one solo: that's what it says there instead"); 
        A.setShowMoves(false); pump(0.05); const int k = has(4, kick, true); const bool gone = R.rowWords().isEmpty(); far(0); const bool l = R.links().empty(); A.setShowMoves(true); pump(0.05); check(gone && k == 0 && l && R.links().size() == 3, "not wanted: no words, dots or links"); }
    }
    // the ring's MOD page, and MENU's tick
    {
      start(4, true); big(-1); route(4, "lfo1", "s.ti", 0.5); route(4, "m2", "s.co", -0.6); route(4, "hit:0", "s.ha", 0.8); route(4, "lfo2", "s.co", 0.7); A.edit([](Engine& E, Sound&){ E.globals["m2"] = 0.5; E.rings[4].mod.routes[3].x = true; }, false); sc.openPage(1); sc.ctx.setTab(3); pump(0.1);
      RouteList* L = nullptr; std::function<void(Component&)> look = [&](Component& c){ if (auto* r = dynamic_cast<RouteList*>(&c)) L = r; for (auto* k : c.getChildren()) if (k->isVisible()) look(*k); }; look(sc);
      float worst = 0, lo = 0, hi = 0, kick = 0; bool off = true, m2 = true; int looks = 0;
      if (L) for (int k = 0; k < 300; k++){ A.renderOffline(0.01); A.timerTick(); const float mid0 = L->getWidth() / 2.f, half = (L->getWidth() - 2) / 2.f; auto at = [&](int r){ const auto b = L->liveBar(r); return b.isEmpty() ? 0.f : b.getCentreX() > mid0 ? b.getWidth() / half : -b.getWidth() / half; };
          for (int r = 0; r < 3; r++) worst = jmax(worst, std::abs(at(r) - A.heard.rings[4].route[r])); const float a = at(0); lo = jmin(lo, a); hi = jmax(hi, a); kick = jmax(kick, at(2)); off = off && at(3) == 0; if (k > 20) m2 = m2 && std::abs(at(1) + 0.3f) < 0.02f; looks++; }
      check(L && looks == 300 && worst < 0.01f && lo < -0.4f && hi > 0.4f && kick > 0.7f && off && m2, "the MOD page: each route's bar is where it is now, within " + pct(worst) + " (LFO 1 " + pct(lo) + " to " + pct(hi) + ", the kick up to " + pct(kick) + "), none for one that's off");
      A.toggle(); pump(0.1); check(L && L->liveBar(0).isEmpty() && L->liveBar(1).isEmpty(), "stopped: the bars are still");
      { String bad; for (auto [w, h] : std::initializer_list<std::pair<int, int>>{ { 891, 411 }, { 740, 360 }, { 360, 740 } }){ v.setSize(w, h); v.resized(); pump(0.1); L = nullptr; look(sc); const int room = L && L->getParentComponent() ? L->getParentComponent()->getHeight() : 0; if (room < 40) bad << " " << w << "x" << h << ": " << room; } v.setSize(411, 891); v.resized(); pump(0.1); check(bad.isEmpty(), "on its side too there's room for the routes" + bad); }
      sc.back(); pump(0.05);
      auto item = [&]{ PopupMenu::Item it; const auto m = sc.top.menuItems(); for (PopupMenu::MenuItemIterator i(m); i.next();) if (i.getItem().text == "Show what moves") it = i.getItem(); return it; };
      const auto a = item(); big(2); const int before = (int)R.cables().size(); if (a.action) a.action(); pump(0.05); const auto b = item(); const bool kept = A.props && !A.props->getBoolValue("showMoves", true); auto* tone = fader("Tone"); const bool name = tone && tone->moved.name() == "LFO 1"; const int after = (int)R.cables().size(); if (b.action) b.action(); pump(0.05);
      check(a.isTicked && before == 3 && a.action && !b.isTicked && after == 0 && kept && name && item().isTicked && R.cables().size() == 3, "MENU, Show what moves: on at first (" + String(before) + " cables); off: none (" + String(after) + "), the fader keeps its name, and it's kept for the next time");
    }
    v.setSize(412, 915); v.resized(); A.loadPreset("Live"); pump(0.1);
    }
    std::printf("== %d failed\n", fails);
    MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }

  // your patterns: saved, opened, in a slot and back, rings added and removed, all without changing a thing
  // the pattern and the song as files: the length to the sample, everything lined up, the rings together are the mix, a loop has no seam
  void exportTest(){
    auto& A = *app; int fails = 0; auto check = [&](bool ok, const String& what){ std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (!ok) fails++; };
    const File top = std::getenv("EXPORTS") ? File(String(std::getenv("EXPORTS"))) : File::getSpecialLocation(File::tempDirectory).getNonexistentChildFile("euclid-export", ""); top.createDirectory();
    AudioFormatManager fm; fm.registerBasicFormats(); using Buf = AudioBuffer<float>;
    auto load = [&](const File& f){ Buf b; if (auto r = std::unique_ptr<AudioFormatReader>(fm.createReaderFor(f))){ b.setSize(2, (int)r->lengthInSamples); r->read(&b, 0, (int)r->lengthInSamples, 0, true, true); } return b; };
    auto go = [&](const ExportSpec& s, const String& where){ auto* e = A.startExport(s, top.getChildFile(where)); const double t = Time::getMillisecondCounterHiRes(); while (!e->done) Thread::sleep(5); std::printf("     %s: %.1f s of music in %.1f s, %d files%s\n", where.toRawUTF8(), e->seconds, (Time::getMillisecondCounterHiRes() - t) / 1000, e->files.size(), e->error.isEmpty() ? "" : (" (" + e->error + ")").toRawUTF8()); return e; };
    auto peak = [](const Buf& b){ return b.getNumSamples() ? b.getMagnitude(0, b.getNumSamples()) : 0.f; };
    auto notesOf = [&](const File& f){ MidiFile m; FileInputStream in(f); int n = 0; double last = 0; if (m.readFrom(in)) for (int t = 0; t < m.getNumTracks(); t++) for (auto* e : *m.getTrack(t)) if (e->message.isNoteOn()){ n++; last = jmax(last, e->message.getTimeStamp()); } return std::make_pair(n, last / jmax(1, (int)m.getTimeFormat())); };
    if (const char* d = std::getenv("SMALLDISK")){   // (by hand, on a disk with hardly any room, TMPDIR on it too: it runs out half way)
      Exporter::roomForTests = 1000000000000; A.loadPreset("Soft drill"); ExportSpec s; s.bars = 32; s.rings = true; const File f = File(String(d)).getChildFile("out"); auto* e = A.startExport(s, f); while (!e->done) Thread::sleep(5); e->waitForThreadToExit(5000);
      check(e->error == "The phone is out of room" && e->files.isEmpty() && !f.exists() && File(String(d)).getNumberOfChildFiles(File::findFilesAndDirectories, "euclid-export*") == (top.isAChildOf(File(String(d))) ? 1 : 0), "the disk full half way: " + e->error + ", nothing left behind"); top.deleteRecursively(); std::printf("%d failed\n", fails); setApplicationReturnValue(fails ? 1 : 0); MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); }); return; }
    for (const char* p : { "Start", "Soft drill", "Machine code" }){
      A.loadPreset(p); const double bpm = A.exportSource()->E.bpm, sr = A.exportSource()->sr; ExportSpec s; s.bars = 4; s.rings = true; auto* e = go(s, String(p) + " loop"); const auto files = e->files; const int N = (int)std::llround(4 * 240 / bpm * sr);
      bool len = files.size() > 3, clean = true; for (auto& f : files) if (f.hasFileExtension("wav")){ const auto b = load(f); len = len && std::abs(b.getNumSamples() - N) <= 1; clean = clean && peak(b) <= 0.985f; }
      check(e->error.isEmpty() && len && clean, String(p) + ": four bars at " + String(bpm, 2) + ", every file " + String(N) + " samples long, none over full scale (" + String(files.size()) + " files)");
      // the rings and the effects together, through the same compressor: the mix (to a gain, and but for the loop's first moments, where the compressor hasn't settled)
      const auto mix = load(files[0]); Buf sum(2, 2 * mix.getNumSamples()); sum.clear(); for (auto& f : files) if (f != files[0] && f.hasFileExtension("wav")){ const auto b = load(f); for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) sum.addFrom(c, k * mix.getNumSamples(), b, c, 0, jmin(b.getNumSamples(), mix.getNumSamples())); }
      double ab = 0, aa = 0, bb = 0; { euclid::Compressor C(sr); const int L = C.latency(); C.threshold = 0; Buf d(sum); for (int i = 0; i + L < mix.getNumSamples(); i++) for (int c = 0; c < 2; c++){ const double x = mix.getSample(c, i), y = d.getSample(c, i); ab += x * y; aa += x * x; bb += y * y; } }
      check(ab / std::sqrt(aa * bb + 1e-12) > 0.9, String(p) + ": the rings and the effects together are the mix, before its compressor (" + String(ab / std::sqrt(aa * bb + 1e-12), 3) + " alike)");
      // the seam: no bigger a step from the last sample to the first than there is all along
      double seam = 0, most = 0; for (int c = 0; c < 2; c++){ seam = jmax(seam, (double)std::abs(mix.getSample(c, 0) - mix.getSample(c, mix.getNumSamples() - 1))); for (int i = 1; i < mix.getNumSamples(); i++) most = jmax(most, (double)std::abs(mix.getSample(c, i) - mix.getSample(c, i - 1))); }
      check(seam <= most, String(p) + ": it goes round without a click (" + String(seam, 4) + ", the most there is inside: " + String(most, 4) + ")");
      const auto m = notesOf(files.getLast()); check(m.first > 10 && m.second < 16.01, String(p) + ": the MIDI has " + String(m.first) + " notes in 16 beats, the last at " + String(m.second, 2));
      if (String(p) == "Start"){ const File k = files[1]; const auto b = load(k); int first = -1; for (int i = 0; i < b.getNumSamples() && first < 0; i++) if (std::abs(b.getSample(0, i)) > 0.02f) first = i; int inMix = -1; for (int i = 0; i < mix.getNumSamples() && inMix < 0; i++) if (std::abs(mix.getSample(0, i)) > 0.02f) inMix = i;
        check(first >= 0 && first < (int)(0.004 * sr) && std::abs(first - inMix) < (int)(0.002 * sr), k.getFileName() + ": its first hit is at the start (" + String(1000.0 * first / sr, 2) + " ms), in the mix too (" + String(1000.0 * inMix / sr, 2) + " ms)"); }
    }
    { A.loadPreset("Soft drill"); ExportSpec s; s.bars = 2; s.loop = false; auto* e = go(s, "rings out"); const auto b = load(e->files[0]); const double bar2 = 2 * 240 / A.exportSource()->E.bpm; check(b.getNumSamples() / 48000.0 > bar2 + 0.3 && b.getNumSamples() / 48000.0 < bar2 + 12.5 && b.getMagnitude(b.getNumSamples() - 200, 200) < 0.002f, "ringing out: " + String(b.getNumSamples() / 48000.0, 2) + " s for " + String(bar2, 2) + " s of bars, silent at its end"); }
    { A.loadPreset("Turing drift"); ExportSpec s; s.bars = 8; auto* a = go(s, "once"); const auto f1 = a->files; A.play(); std::vector<float> l; A.renderOffline(0.05, &l); A.stop(); const uint32_t run = A.exportSource()->seed; auto* b = go(s, "again"); const auto f2 = b->files; auto* c = go(s, "and again"); const auto f3 = c->files;
      check(run == A.runSeed() && f2.size() == 2 && f2[0].hasIdenticalContentTo(f3[0]) && f2[1].hasIdenticalContentTo(f3[1]), "a generative pattern: the run you played last, the same however often it's exported"); juce::ignoreUnused(f1);
      s.rings = true; const auto f4 = go(s, "with its rings")->files; check(f4.size() > 6 && f4[0].hasIdenticalContentTo(f3[0]), "the mix is the same, sample for sample, with a file per ring or without"); }
    { // a song: two parts of other tempos and sounds, straight through
      A.loadPreset("Machine code"); const double one = A.exportSource()->E.bpm; A.saveSlot(0, "One"); A.loadPreset("Footwork"); const double two = A.exportSource()->E.bpm; A.saveSlot(1, "Two"); A.edit([](Engine& E, Sound&){ E.song.on = true; E.song.loop = true; E.song.rows = { { 0, 2, 0 }, { 1, 2, 0 }, { 0, 1, 0 } }; }, false);
      ExportSpec s; s.song = true; s.loop = false; s.rings = true; auto* e = go(s, "song"); const double want = (3 * 240 / one) + 2 * 240 / two; const auto b = e->files.isEmpty() ? Buf() : load(e->files[0]); const auto m = notesOf(e->files.getLast());
      check(A.canExportSong() && e->error.isEmpty() && std::abs(e->seconds - want) < 0.01 && b.getNumSamples() / 48000.0 >= want && std::abs(m.second - 20) < 4.01 && e->files[0].getFileName().contains("song 140bpm"), "a song, once through: " + String(e->seconds, 3) + " s for its five bars (" + String(want, 3) + "), over two tempos (" + e->files[0].getFileName() + "); " + String(m.first) + " notes, the last on beat " + String(m.second, 1)); }
    { ExportSpec s; s.bars = 64; auto* e = A.startExport(s, top.getChildFile("stopped")); Thread::sleep(120); e->signalThreadShouldExit(); while (!e->done) Thread::sleep(2); check(e->error == "Stopped" && e->files.isEmpty() && !top.getChildFile("stopped").exists(), "stopped half way: nothing left behind"); }
    // ----- the page -----
    {
      look::setGraphite(true); A.exporter.reset(); for (auto* k : { "exSong", "exBars", "exLoop", "exFiles" }) A.props->removeValue(k);
      auto ev = [&](Component& c, Point<float> p){ return MouseEvent(Desktop::getInstance().getMainMouseSource(), p, ModifierKeys(), MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation, MouseInputSource::defaultRotation, MouseInputSource::defaultTiltX, MouseInputSource::defaultTiltY, &c, &c, Time::getCurrentTime(), p, Time::getCurrentTime(), 1, false); };
      auto tapAt = [&](Component& c, float u){ const Point<float> p(u * (float)c.getWidth(), (float)c.getHeight() / 2); c.mouseDown(ev(c, p)); c.mouseUp(ev(c, p)); };
      auto tap = [&](Component& c){ tapAt(c, 0.5f); }; auto wait = [&](ExportPage& p){ while (!A.exporter->done) Thread::sleep(4); p.tick(); };
      const File made = top.getChildFile("page"); auto clear = [&]{ if (A.exporter && A.exporter->done && !A.exporter->files.isEmpty()) A.exporter->files[0].getParentDirectory().deleteRecursively(); };   // (they go where the app puts them)
      A.setSong({}); A.clearSlot(0); A.clearSlot(1); A.loadPreset("Soft drill"); const String dot = String(CharPointer_UTF8("  \xc2\xb7  "));
      { ExportPage p; p.fit(391, 640); const auto s = p.spec(); check(!s.song && s.bars == 8 && s.mix && s.midi && !s.rings && s.loop && p.line == "8 bars" + dot + "0:14" + dot + "2 files" + dot + "about 4 MB", "the page starts at PATTERN, 8 bars, MIX and MIDI, LOOP: " + p.line);
        tapAt(p.what, 0.75f); check(p.what.off == 1 && !p.spec().song && p.what.current == 0, "without a song SONG is dim, and a tap on it does nothing");
        bool low = true; for (auto* c : p.getChildren()) if (c->isVisible()) low = low && c->getHeight() >= 44 && p.getLocalBounds().contains(c->getBounds()); check(low && p.getHeight() == 640, "everything on it is high enough for a finger, and fits without scrolling");
        tap(p.midi); tap(p.mix); const auto one = p.spec(); check(one.mix && !one.midi && !one.rings, "the last of FILES stays on"); tap(p.midi); tap(p.mix); const auto mid = p.spec(); check(!mid.mix && mid.midi && !p.end.isVisible(), "only MIDI: there's no END");
        tap(p.go); wait(p); const auto fs = A.exporter->files; check(fs.size() == 1 && fs[0].hasFileExtension("mid") && notesOf(fs[0]).first > 10 && p.line.contains("1 file") && p.share.isVisible(), "MIDI alone: one file, and SHARE (" + p.line + ")"); clear(); }
      // the line against the files it makes: every pattern that's built in
      { int same = 0, all = 0; String off; auto names = A.presets(); names.addArray(App::demos()); names.removeDuplicates(false);
        for (auto& n : names){ A.loadPreset(n); ExportSpec s; s.bars = 2; s.rings = true; const auto P = A.exportPlan(s); auto* e = A.startExport(s, made.getChildFile(n)); while (!e->done) Thread::sleep(4); double b = 0; for (auto& f : e->files) b += (double)f.getSize();
          const int got = e->files.size(); all++; same += got == P.files; const double per = P.bytes / jmax(1, P.files - 1), real = b / jmax(1, got - 1);
          if (e->error.isNotEmpty() || got > P.files || std::abs(e->seconds - P.seconds) > 0.02 || std::abs(real / per - 1) > 0.02) off << " " << n << " (" << got << " of " << P.files << ", " << e->error << ")"; e->files.clear(); made.getChildFile(n).deleteRecursively(); }
        check(off.isEmpty() && all > 10, "the line's length, its size and the most files there can be, for " + String(all) + " built-in patterns (" + String(same) + " made just as many)" + off); }
      { A.loadPreset("Machine code"); A.saveSlot(0, "One"); A.loadPreset("Footwork"); A.saveSlot(1, "Two"); euclid::Song sg; sg.rows = { { 0, 2, 0 }, { 1, 2, 0 }, { 0, 1, 0 } }; A.setSong(sg);
        ExportPage p; p.fit(391, 640); tapAt(p.what, 0.75f); tap(p.rings); const String said = p.line; const auto P = A.exportPlan(p.spec()); check(p.spec().song && !p.bars.isVisible() && said.startsWith("5 bars") && said.contains("up to "), "a song: no BARS (" + said + ")");
        tap(p.go); const bool w1 = p.go.working(); wait(p); auto* e = A.exporter.get(); check(w1 && e->error.isEmpty() && std::abs(e->seconds - P.seconds) < 0.02 && e->files.size() <= P.files && e->files.size() > 5 && p.line.contains(String(e->files.size()) + " files") && !p.go.working(), "the song's files, as the line said (" + p.line + ")");
        // more than two: one zip of them all, that opens
        const bool making = A.shareExport(); while (A.zip && !A.zip->done) Thread::sleep(4); bool good = making && A.zip->error.isEmpty() && A.zip->out().getFileName() == e->files[0].getParentDirectory().getFileName() + ".zip"; ZipFile z(A.zip->out()); good = good && z.getNumEntries() == e->files.size();
        for (int i = 0; good && i < z.getNumEntries(); i++){ MemoryBlock a, b; e->files[i].loadFileAsData(a); if (auto in = std::unique_ptr<InputStream>(z.createStreamForEntry(i))) in->readIntoMemoryBlock(b); good = z.getEntry(i)->filename == e->files[i].getFileName() && a == b; }
        check(good, "more than two files: one zip, every file in it the same (" + String(z.getNumEntries()) + " in " + A.zip->out().getFileName() + ")"); if (std::getenv("EXPORTS")) A.zip->out().copyFileTo(top.getChildFile("test.zip"));
        clear(); }
      // the choices as they were left, from the disk; and closing the page doesn't stop it
      { { ExportPage p; p.fit(391, 640); tapAt(p.what, 0.25f); tapAt(p.bars, 0.92f); tapAt(p.end, 0.75f); } A.props->setValue("exBars", 1); A.props->reload();
        auto p = std::make_unique<ExportPage>(); p->fit(391, 640); const auto s = p->spec(); check(!s.song && s.bars == 32 && !s.loop && !s.mix && s.rings && s.midi, "after a restart, what was chosen last (" + String(s.song ? "song " : "") + String(s.bars) + (s.loop ? " loop" : " rings out") + (s.mix ? " mix" : "") + (s.rings ? " rings" : "") + (s.midi ? " midi" : "") + ")");
        const File same = A.takesDir().getChildFile(A.patternName()); same.createDirectory(); tap(p->go); p.reset(); const bool on = !A.exporter->done; ExportPage q; q.fit(391, 640); const bool shows = q.go.working(), quiet = !q.share.isVisible(); wait(q);
        check(on && shows && quiet && A.exporter->error.isEmpty() && q.share.isVisible(), "the page closed: it goes on, and it's there when the page opens again"); const File dir = A.exporter->files[0].getParentDirectory(); check(dir.getFileName() == A.patternName() + " (2)", "a folder of its own beside the one that's there: " + dir.getFileName()); same.deleteFile(); clear();
        tap(q.go); Thread::sleep(60); q.tick(); const File d2 = dir; tap(q.go); wait(q); check(A.exporter->error == "Stopped" && !q.share.isVisible() && !q.bad && !d2.exists(), "a tap while it works stops it: nothing left behind"); }
      { // a song with a chance in it: one line says so, and once it's made, how long it came to be
        A.setSong({}); A.clearSlot(0); A.clearSlot(1); A.loadPreset("Soft drill"); A.refresh(); A.newPart(); { euclid::Section w; w.b = 1; w.p = 0; A.setSection(0, w); w.p = 1; w.b = 2; A.setSection(1, w); w.b = 1; w.then = euclid::Section::GO_TO; w.to = 0; w.chance = 50; A.addSection(2, w); } String no;
        ExportPage p; p.fit(391, 640); tapAt(p.what, 0.25f); const bool none = p.way.isEmpty(); const int h0 = p.go.getY(); tapAt(p.what, 0.75f); const bool says = p.spec().song && p.way == "This song goes its own way each time. This is one take, up to 4 bars."; for (int w : { 360, 391, 720, 1000 }) for (int h : { 300, 640 }){ p.fit(w, h); if (p.go.getBottom() > p.getHeight() || p.go.getY() < 80) no << " " << w << "x" << h; }
        p.fit(391, 640); tap(p.go); wait(p); const int n = A.exporter->bars; check(none && says && h0 != p.go.getY() && no.isEmpty() && A.exporter->error.isEmpty() && n >= 1 && n <= 4 && p.way == "This song goes its own way each time. This is one take, " + String(n) + " bars.", "a song that goes its own way: a line says so (" + p.way + ")" + no); clear(); A.deletePart(1); A.loadPreset("Soft drill"); tapAt(p.what, 0.25f); }
      // hardly any room left
      { ExportPage p; p.fit(391, 640); Exporter::roomForTests = 60000000; tap(p.go); wait(p); check(p.bad && A.exporter->error.startsWith("Not enough room") && A.exporter->files.isEmpty() && !p.share.isVisible(), "hardly any room: " + A.exporter->error); Exporter::roomForTests = -1; }
      { A.edit([](Engine& E, Sound&){ for (auto& t : E.rings) t.mute = true; }, false); ExportSpec s; s.bars = 1; s.mix = s.midi = false; s.rings = true; auto* e = go(s, "muted"); check(e->error.isNotEmpty() && e->files.isEmpty() && !top.getChildFile("muted").exists(), "every ring muted, only EACH RING: " + e->error); }
      // REC on a phone: its time on STOP while it runs; then SAVED \xc2\xb7 SHARE for five seconds, in the bar and clear of the rings
      { A.loadPreset("Live"); MainView v; v.useNew = true; bool good = true; String at; auto& T = v.screen.top;
        for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 1133, 744 } }){ v.setSize(w, h); v.resized(); A.takeSaved = 0; A.toggleRec(); { std::vector<float> l(256), r(256); float* o[2] = { l.data(), r.data() }; for (int k = 0; k < 235; k++) A.audioDeviceIOCallbackWithContext(nullptr, 0, o, 2, 256, {}); } A.timerTick(); T.tick(); const bool phone = T.compact; const String sign = T.play.sub; const bool before = T.saved.isVisible();
          A.toggleRec(); A.timerTick(); T.tick(); const auto b = T.saved.getBounds(); const bool now = T.saved.isVisible(), clear2 = T.getLocalBounds().contains(b) && !b.intersects(T.play.getBounds()) && !b.intersects(T.middle()) && (phone || b.contains(T.rec.getBounds())); A.takeSaved = Time::getMillisecondCounter() - TopBar::SAVED_MS; T.tick(); const bool gone = !T.saved.isVisible();
          const File t = A.lastRecording; const bool two = t.existsAsFile() && t.withFileExtension("mid").existsAsFile(); t.withFileExtension("mid").deleteFile(); t.deleteFile(); const bool ok = !before && now && clear2 && gone && two && sign == (phone ? "0:01" : ""); good = good && ok; at << " " << w << "x" << h << (ok ? "" : " NOT") ; }
        A.stop(); check(good, "REC: its time on STOP, then SAVED and SHARE where that was, for five seconds:" + at); }
      // its last half minute counted down, and one line when it ends by itself. (Here: at four seconds, said for two)
      { check(App::REC_MAX == 600 && App::REC_SAY == 30, "REC: ten minutes, the last thirty seconds counted down"); App::REC_MAX = 4; App::REC_SAY = 2; MainView v; v.useNew = true; String at; auto& T = v.screen.top; auto run = [&](double secs){ std::vector<float> l(256), r(256); float* o[2] = { l.data(), r.data() }; for (double t = 0; t < secs; t += 256 / A.sampleRate()) A.audioDeviceIOCallbackWithContext(nullptr, 0, o, 2, 256, {}); A.timerTick(); T.tick(); };
        for (auto [w, h] : { std::pair<int, int>{ 411, 891 }, { 360, 740 }, { 891, 411 }, { 1133, 744 } }){ v.setSize(w, h); v.resized(); A.takeSaved = 0; A.toggleRec(); run(1); const bool phone = T.compact; auto said = [&]{ return phone ? T.play.sub : T.rec.text; }; const String s1 = said(); run(1.5); const String s2 = said(); run(1); const String s3 = said(); const bool running = A.recording() && !A.takeFull; run(1); const bool ended = !A.recording() && A.takeFull && A.playing();
          const bool line = T.saved.isVisible() && T.saved.sub == String(CharPointer_UTF8("ENDED \xc2\xb7 10:00")) && T.getLocalBounds().contains(T.saved.getBounds()); const float room = (float)T.saved.getWidth() - 12, needs = GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), T.saved.sub), room2 = (float)T.play.getWidth() - 12 - 11, needs2 = GlyphArrangement::getStringWidth(eui::theme().mono(12, 600), "-0:30"); const File t = A.lastRecording; const bool whole = t.getSize() > 3 * 48000 * 6 && t.withFileExtension("mid").existsAsFile(); t.withFileExtension("mid").deleteFile(); t.deleteFile();
          A.toggleRec(); run(0.5); T.tick(); const bool clean = !A.takeFull && said() == (phone ? "0:00" : "REC"); A.toggleRec(); T.tick(); const bool plain = T.saved.sub.isEmpty(); { const File t2 = A.lastRecording; t2.withFileExtension("mid").deleteFile(); t2.deleteFile(); }
          if (!(s1 == (phone ? "0:01" : "REC") && s2 == "-0:02" && s3 == "-0:01" && running && ended && line && needs <= room && (!phone || needs2 <= room2) && whole && clean && plain)) at << " " << w << "x" << h << " (" << s1 << ", " << s2 << ", " << s3 << (running ? "" : ", ended early") << (ended ? "" : ", not ended") << (line ? "" : ", no line") << ", " << needs << " in " << room << ", " << needs2 << " in " << room2 << (whole ? "" : ", not whole") << (clean ? "" : ", not clean") << (plain ? "" : ", not plain") << ")"; }
        App::REC_MAX = 600; App::REC_SAY = 30; A.stop(); A.takeSaved = 0; A.takeFull = false; check(at.isEmpty(), "REC: counted down where its time is, then it says that it ended, and the music goes on" + at); }
      A.setSong({}); A.clearSlot(0); A.clearSlot(1); for (auto* k : { "exSong", "exBars", "exLoop", "exFiles" }) A.props->removeValue(k); A.zip.reset();
    }
    A.exporter.reset(); if (!std::getenv("EXPORTS")) top.deleteRecursively();
    std::printf("%d failed\n", fails); setApplicationReturnValue(fails ? 1 : 0); MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }
  // what leaves the app: never over full scale, and nothing else changed by what keeps it there; the dropouts counted
  void levelTest(){
    auto& A = *app; int fails = 0; const int B = 192;
    auto check = [&](bool ok, const String& what){ std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (!ok) fails++; };
    struct Dev : AudioIODevice {   // a phone that counts what it's told to
      double sr; int xr = 0; explicit Dev(double r) : AudioIODevice("test", "test"), sr(r) {}
      StringArray getOutputChannelNames() override { return { "L", "R" }; } StringArray getInputChannelNames() override { return {}; }
      Array<double> getAvailableSampleRates() override { return { sr }; } Array<int> getAvailableBufferSizes() override { return { 192 }; } int getDefaultBufferSize() override { return 192; }
      String open(const BigInteger&, const BigInteger&, double, int) override { return {}; } void close() override {} bool isOpen() override { return true; }
      void start(AudioIODeviceCallback*) override {} void stop() override {} bool isPlaying() override { return true; } String getLastError() override { return {}; }
      int getCurrentBufferSizeSamples() override { return 192; } double getCurrentSampleRate() override { return sr; } int getCurrentBitDepth() override { return 16; }
      BigInteger getActiveOutputChannels() const override { return 3; } BigInteger getActiveInputChannels() const override { return 0; }
      int getOutputLatencyInSamples() override { return 480; } int getInputLatencyInSamples() override { return 0; } int getXRunCount() const noexcept override { return xr; }
    } d44(44100), d48(48000);
    auto fresh = [&](const String& p){ A.stop(); A.audioDeviceAboutToStart(&d44); A.audioDeviceAboutToStart(&d48); A.loadPreset(p); };   // (the sound made anew: no tails)
    std::vector<float> L, R, was;
    auto out = [&](double secs, std::vector<float>& L, std::vector<float>& R){ was.clear(); A.intoLimiter = &was; L.assign((size_t)(std::ceil(secs * 48000 / B) * B), 0.f); R = L;
      for (size_t k = 0; k < L.size(); k += (size_t)B){ float* o[2] = { L.data() + k, R.data() + k }; A.audioDeviceIOCallbackWithContext(nullptr, 0, o, 2, B, {}); } A.intoLimiter = nullptr; };
    auto top = [](const std::vector<float>& x){ float m = 0; for (float v : x) m = jmax(m, std::abs(v)); return m; };
    // Empty, four busy rings, each of the seven sounds on ring 4; then all of them at once
    auto busy = [&](int from){ fresh("Empty"); A.edit([&](Engine& E, Sound& S){ static const int K[4] = { 8, 6, 12, 9 };
      for (int i = 0; i < (int)E.rings.size(); i++){ const bool on = i < 4 || from < 0; E.setMode(i, euclid::Mode::Euclid); auto& t = E.rings[(size_t)i]; t.n = 16; t.k = on ? K[i % 4] : 0; E.ringChanged(i);
        if (from > 0 ? i == 3 : i > 0) sounds::give(E, t, S.rings[(size_t)i], from > 0 ? from : 1 + (i - 1) % 7, 60); } S.sync(E); }); A.play(); };
    float most = 0, raw = 0;
    for (int k = -1; k <= 7; k++){ if (k == 0) continue;
      busy(k); out(6, L, R); const float a = jmax(top(L), top(R)), b = top(was); most = jmax(most, a); raw = jmax(raw, b);
      check(a <= 0.98f && a > 0.3f, "Empty, " + String(k < 0 ? "every ring busy, all seven sounds" : (String("four busy rings, ") + sounds::name(k) + " on ring 4")) + ": " + String(a, 3) + " at the most (" + String(b, 2) + " without the limiter)"); }
    check(raw > 1.0f, "it was too hot before: " + String(raw, 2));
    { fresh("Start"); A.play(); out(12, L, R); check(jmax(top(L), top(R)) <= 0.98f, "Start: " + String(jmax(top(L), top(R)), 3)); }
    // under the ceiling: the same samples, 72 later
    for (const char* p : { "Drone", "Live" }){ fresh(p); A.edit([](Engine&, Sound& S){ for (auto& r : S.rings) r.vol *= 0.5; }, false); A.play(); out(6, L, R);
      size_t n = 0, off = 0; for (size_t i = 0; i + SafetyLimiter::AHEAD < L.size(); i++){ n++; if (L[i + SafetyLimiter::AHEAD] != was[2 * i] || R[i + SafetyLimiter::AHEAD] != was[2 * i + 1]) off++; }
      check(n > 280000 && off == 0 && top(was) > 0.02f && top(was) < 0.97f, String(p) + ", quiet (" + String(top(was), 2) + "): the same samples, 72 later (" + String((int64)off) + " of " + String((int64)n) + " other)"); }
    // the dropouts: added up over the device's restarts, and set back to 0 by a tap
    auto run = [&](int xr){ d48.xr = xr; std::vector<float> a, b; out(200.0 * B / 48000, a, b); };
    fresh("Live"); A.stop(); { std::vector<float> a, b; out(8, a, b); } A.audioDeviceAboutToStart(&d48); A.clearDropouts(); run(300); run(576); const int start = A.dropouts(); A.play(); run(576); d48.xr = 0; run(0); const int n0 = A.dropouts(); run(3); const int n3 = A.dropouts(); run(3); const int n3b = A.dropouts();
    run(1); const int n4 = A.dropouts();                                                        // (the stream restarted by itself: it counts from 0)
    d48.xr = 0; A.audioDeviceAboutToStart(&d48); run(0); run(5); const int n9 = A.dropouts(); A.clearDropouts(); run(5); const int z = A.dropouts(); run(7);
    check(start == 0 && n0 == 0 && n3 == 3 && n3b == 3 && n4 == 4 && n9 == 9 && z == 0 && A.dropouts() == 2, "DROPOUTS: the 576 Android misses in silence aren't counted, those in the music are, over restarts; back to 0, and on from there (" + String(n3) + " " + String(n4) + " " + String(n9) + " " + String(z) + " " + String(A.dropouts()) + ")");
    {   // the sound runs dry: more room, by itself, step by step, and no more than is needed
      auto play = [](SoundRoom& R, double secs, double dryEvery, bool room, int& more, int& reopen){ const int n = 256; double t = 0, d = 0; for (; t < secs; t += n / 48000.0){ int dry = 0; if (dryEvery > 0 && (d += n / 48000.0) >= dryEvery){ d = 0; dry = 1; } const auto a = R.ran(dry, n, 48000, room); more += a == SoundRoom::More; reopen += a == SoundRoom::Reopen; } };
      SoundRoom R; int m = 0, o = 0; play(R, 60, 0, true, m, o); const bool still = m == 0 && o == 0;                       // nothing wrong: nothing asked
      play(R, 60, 1.5, true, m, o); const bool rare = m == 0 && o == 0;                                                     // once in a while: left alone
      play(R, 2, 0.03, true, m, o); const int quick = m; play(R, 60, 0, true, m, o); const bool helped = m == quick && o == 0;   // as over Bluetooth: more within the second, and an end to it when it helped
      m = 0; play(R, 60, 0.03, false, m, o); const bool twice = m == 0 && o == SoundRoom::REOPENS;                          // no room left: opened again, twice at the most
      R.anotherWayOut(); play(R, 60, 0.03, false, m, o); const bool anew = o == 2 * SoundRoom::REOPENS;
      check(still && rare && quick >= 2 && quick <= 4 && helped && twice && anew,
            "out of sound: nothing for one now and then, more room within a second when it goes on (" + String(quick) + " times in two seconds), opened again twice at the most, anew on another way out"); }
    {   // one way out and a block bigger than there's room for: silence, and nothing written where it doesn't belong
      std::vector<float> big(20001, 1.f); float* o[1] = { big.data() }; A.audioDeviceIOCallbackWithContext(nullptr, 0, o, 1, 20000, {}); float most1 = 0; for (size_t k = 0; k < 20000; k++) most1 = jmax(most1, std::abs(big[k]));
      check(most1 == 0 && big[20000] == 1.f, "a block that's too big for one ear: silent, and it stays inside"); }
    {   // a pattern opened over one that sounds: the old sound's cut is eased over 256 samples, in blocks shorter than that too (0.18.11 and before: a click at each block of the speaker's quick stream)
      String bad; for (int n : { 96, 192, 240, 256, 960 }){ fresh("Drone"); A.play(); std::vector<float> x, both; auto go = [&](double secs){   // (what goes into the limiter: that one looks ahead, and lets the old sound out a little longer)
          for (double t = 0; t < secs; t += n / 48000.0){ std::vector<float> l((size_t)n), r((size_t)n); float* o[2] = { l.data(), r.data() }; both.clear(); A.intoLimiter = &both; A.audioDeviceIOCallbackWithContext(nullptr, 0, o, 2, n, {}); A.intoLimiter = nullptr; for (size_t i = 0; i < both.size(); i += 2) x.push_back(both[i]); } };
        go(3.0); for (int k = 0; k < 4000 && std::abs(x.back()) < 0.06f; k++) go(0.0001); A.stop(); A.loadPreset("Empty"); const size_t at = x.size(); go(0.05); float st = 0, own = 0; for (size_t i = at - 4800; i < at; i++) own = jmax(own, std::abs(x[i] - x[i - 1])); for (size_t i = at; i < x.size(); i++) st = jmax(st, std::abs(x[i] - x[i - 1]));
        const float from = std::abs(x[at - 1]); if (st > from / 256.f * 2.5f + 0.0003f || from < 0.05f) bad << n << ": " << String(st, 4) << " (its own " << String(own, 4) << ", from " << String(from, 3) << ") "; }
      check(bad.isEmpty(), "a pattern opened over a sounding one: no click, in short blocks either " + bad); }
    A.audioDeviceStopped();
    {   // what JUCE's page kept (0.18.9: a buffer of 5760, 44100, earbuds for good) isn't read any more: everybody begins on Automatic
      A.props->setValue("audio", "<DEVICESETUP deviceType=\"x\" audioOutputDeviceName=\"earbuds\" audioDeviceRate=\"44100\" audioDeviceBufferSize=\"5760\"/>"); A.stop(); A.startAudio(); const auto s = A.devices.getAudioDeviceSetup(); auto* d = A.devices.getCurrentAudioDevice(); const double sr = d ? d->getCurrentSampleRate() : 48000;
      A.devices.removeAudioCallback(&A); A.devices.closeAudioDevice(); A.saveSettings();
      check(!A.props->containsKey("audio") && A.wayOut().isEmpty() && A.room() == Room::Auto && s.outputDeviceName != "earbuds" && s.bufferSize != 5760 && sr == 48000, "the audio settings of before are let go: Automatic, 48000 (" + String(d ? "with" : "without") + " a sound card here)"); }
    std::printf("%d failed\n", fails); setApplicationReturnValue(fails ? 1 : 0);
    MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }
  // SAVE EVERYTHING and OPEN EVERYTHING (Everything.cpp): out, all of it wiped, in again: letter for letter the same
  void everythingTest(std::function<void(bool, const String&)> check){
    auto& A = *app; const File dir = A.dataDir();
    auto wipe = [&]{ for (auto* n : { "slots", "sounds", "samples", "userdata", "song.json" }) dir.getChildFile(n).deleteRecursively(); A.readAgain(); A.loadPreset("Empty"); A.curSlot = -1; A.edit([](Engine& E, Sound& S){ E.evolving = false; S.master.dj = 0; }, false); A.autosave(); };
    auto rowsOf = [&]{ String s; const auto g = A.song(); s << (int)g.on << (int)g.loop << (int)g.shuffle; for (auto& r : g.rows) s << " " << r.p << "," << r.b << "," << r.k; return s; };
    auto files = [&]{ return A.hereNow().files; };
    auto wavAt = [&](const char* name, int n, float hz){ const File f = File::getSpecialLocation(File::tempDirectory).getChildFile(name); f.deleteFile(); std::unique_ptr<OutputStream> os = f.createOutputStream(); std::unique_ptr<AudioFormatWriter> W(WavAudioFormat().createWriterFor(os.release(), 44100, 1, 16, {}, 0));
      AudioBuffer<float> b(1, n); for (int k = 0; k < n; k++) b.setSample(0, k, 0.5f * std::sin((float)k * hz)); W->writeFromAudioSampleBuffer(b, 0, n); return f; };
    wipe(); check(A.hereNow().empty(), "everything: wiped, there's nothing here");
    const String odd = String(CharPointer_UTF8("C\xc3\xb3 \"n\" \\ \xf0\x9f\xa5\x81")), e4 = String(CharPointer_UTF8("\xe2\x82\xac"));
    const File w1 = wavAt("euclid-every-1.wav", 8820, 0.05f), w2 = wavAt("euclid-every-2.wav", 256 * 64, 0.0245f);
    A.loadPreset("Live"); A.saveSlot(0, "Dub"); A.loadPreset("Machine code"); A.saveSlot(2, odd); A.loadPreset("Soft drill"); A.saveSlot(7, "Drill " + e4);
    { const auto err = A.loadUserFile(3, 3, URL(w2)); check(err.isEmpty() && A.userFileCount() == 1, "everything: a wavetable of yours" + (err.isEmpty() ? String() : " (" + err + ")")); }
    { const auto err = A.loadSample(1, URL(w1)); check(err.isEmpty(), "everything: a recording on ring 2" + (err.isEmpty() ? String() : " (" + err + ")")); }
    A.read([&](const Engine&, const Sound& S){ int k = 0; for (auto& r : S.rings) if (r.hasSyn && k < 2){ sounds::keepMine(k == 0 ? 0 : 4, k == 0 ? "Bass " + e4 : String("Bell"), r, 50 + k); k++; } });
    { euclid::Song g; g.on = false; g.loop = true; g.rows = { { 0, 4, 0 }, { 7, 8, -3 }, { 2, 1, 5 } }; A.setSong(g); }
    A.edit([](Engine& E, Sound& S){ E.toggleStep(0, 3); E.evolving = true; E.rollRate = 2; S.master.dj = 0.25; });
    const String out = A.everything(), cur = A.currentJson(), song = rowsOf(), nm = A.patternName(); const auto was = files(); const int slot = A.curSlot;
    if (const auto keep = SystemStats::getEnvironmentVariable("EUCLID_EVERYTHING", {}); keep.isNotEmpty()) File(keep).replaceWithText(out);   // (to open on a phone)
    const auto e = A.readEverything(out);
    check(e.ok && e.patterns == 3 && e.sounds == 2 && e.recordings == 1 && e.song && e.files == was && e.what() == "3 patterns, a set, 2 sounds in MINE and 1 sound on the rings", "everything: read back whole: " + (e.ok ? e.what() : e.why) + ", " + String(out.length() / 1024) + " KB");
    wipe(); check(A.hereNow().empty() && A.userFileCount() == 0 && !sounds::mine(0).used, "everything: wiped again");
    { const String said = A.openEverything(e, true); bool ev = false; double dj = 0; int rr = 0; A.read([&](const Engine& E, const Sound& S){ ev = E.evolving; dj = S.master.dj; rr = E.rollRate; });
      check(files() == was && A.currentJson() == cur && rowsOf() == song && A.patternName() == nm && A.curSlot == slot && ev && dj == 0.25 && rr == 2 && A.everything() == out, "everything: saved, wiped, opened again: letter for letter the same (" + said + ")");
      check(A.slotName(2) == odd && sounds::mine(4).used && sounds::mine(4).name == "Bell" && A.sampleName(1) == "euclid-every-1" && A.userFileCount() == 1 && A.canUndo(), "everything: and Euclid shows it, one Undo from what was open"); }
    { // broken files: every one refused, and nothing here changes
      const auto here = files(); const String now = A.currentJson(); int bad = 0, tried = 0; auto refused = [&](const String& t){ tried++; const auto x = A.readEverything(t); if (!x.ok && x.why.isNotEmpty() && A.openEverything(x, true) == x.why && A.openEverything(x, false) == x.why && files() == here && A.currentJson() == now) bad++; else std::printf("     (taken: %s)\n", t.substring(0, 60).toRawUTF8()); };
      for (int k = 1; k < 8; k++) refused(out.substring(0, out.length() * k / 8));                       // cut short
      for (int k = 1; k < 8; k++){ const int at = out.indexOf(out.length() * k / 8, "1"); if (at > 0) refused(out.substring(0, at) + "2" + out.substring(at + 1)); }   // one digit another
      refused({}); refused("hello"); refused("{}"); refused("[1,2]"); refused(out.replace("slots/slot-1.json", "slots/../../x.json")); refused(out.replace("\"everything\": 1", "\"everything\": 2")); refused("{\"app\":\"euclid\",\"v\":2,\"name\":\"x\",\"pattern\":" + now + "}");
      check(bad == tried && tried > 18, "everything: " + String(bad) + " of " + String(tried) + " broken or other files refused, nothing changed"); }
    { const String said = A.openEverything(e, false); check(files() == was && said == "It's all here already.", "everything: opened beside itself, nothing comes twice (" + said + ")"); }
    { // beside other things: a name that's taken gets a number, the song finds its patterns where they landed, yours stay
      wipe(); A.loadPreset("Drone"); for (int i : { 0, 1, 3 }) A.saveSlot(i, i == 0 ? String("Dub") : i == 1 ? String("Dub 2") : String("Mine")); const auto here = files(); const String now = A.currentJson();
      const String said = A.openEverything(e, false); const auto g = A.song(); const auto f = files(); bool kept = true; for (auto& [p, d] : here) kept = kept && f.count(p) && f.at(p) == d;
      check(kept && A.currentJson() == now && A.slotName(2) == "Dub 3" && A.slotName(4) == odd && A.slotName(5) == "Drill " + e4 && sounds::mine(0).used && sounds::mine(1).name == "Bell" && g.rows.size() == 3 && g.rows[0].p == 2 && g.rows[1].p == 5 && g.rows[2].p == 4 && g.rows[1].k == -3 && A.sampleName(1).isEmpty(), "everything: beside yours: " + said + " Slots: " + A.slotName(2) + ", " + A.slotName(4) + ", " + A.slotName(5));
      for (int i : { 6, 7 }) if (!A.slotUsed(i)) A.saveSlot(i, "Full " + String(i)); A.clearSlot(5); A.clearSlot(4); A.clearSlot(2); A.saveSlot(4, "x"); A.saveSlot(5, "y"); const auto s0 = rowsOf(); const String said2 = A.openEverything(e, false);
      check(A.slotName(2) == "Dub 3" && A.slotName(4) == "x" && said2.contains("No room for") && rowsOf() == s0, "everything: and when they're full: " + said2); }
    { SongPage page; page.setSize(383, 640); page.resized(); page.tick(); int seen = 0; std::function<void(Component&)> find = [&](Component& c){ for (auto* ch : c.getChildren()){ if (auto* b = dynamic_cast<Btn*>(ch)) if ((b->text == "SAVE EVERYTHING" || b->text == "OPEN EVERYTHING") && b->isVisible() && b->getHeight() >= 44 && b->getWidth() >= 120) seen++; find(*ch); } }; find(page); check(seen == 2, "everything: both keys are in Patterns"); }
    { // the mic: Euclid starts with no input, and recording has to open one, and close it again
      struct Dev : AudioIODevice { BigInteger in, out; bool on = false; Dev() : AudioIODevice("d", "Fake"){}
        StringArray getOutputChannelNames() override { return { "l", "r" }; } StringArray getInputChannelNames() override { return { "l", "r" }; }
        Array<double> getAvailableSampleRates() override { return { 48000.0 }; } Array<int> getAvailableBufferSizes() override { return { 256 }; } int getDefaultBufferSize() override { return 256; }
        String open(const BigInteger& i, const BigInteger& o, double, int) override { in = i; out = o; on = true; return {}; } void close() override { on = false; } bool isOpen() override { return on; }
        void start(AudioIODeviceCallback*) override {} void stop() override {} bool isPlaying() override { return on; } String getLastError() override { return {}; }
        int getCurrentBufferSizeSamples() override { return 256; } double getCurrentSampleRate() override { return 48000.0; } int getCurrentBitDepth() override { return 16; }
        BigInteger getActiveOutputChannels() const override { return out; } BigInteger getActiveInputChannels() const override { return in; } int getOutputLatencyInSamples() override { return 0; } int getInputLatencyInSamples() override { return 0; } };
      struct Type : AudioIODeviceType { Type() : AudioIODeviceType("Fake"){} void scanForDevices() override {} StringArray getDeviceNames(bool in) const override { return { in ? "mic" : "speaker" }; }
        int getDefaultDeviceIndex(bool) const override { return 0; } int getIndexOfDevice(AudioIODevice*, bool) const override { return 0; } bool hasSeparateInputsAndOutputs() const override { return true; }
        AudioIODevice* createDevice(const String&, const String&) override { return new Dev(); } };
      AudioDeviceManager m; m.addAudioDeviceType(std::make_unique<Type>()); m.initialise(0, 2, nullptr, true);
      auto ins = [&]{ auto* d = m.getCurrentAudioDevice(); return d ? d->getActiveInputChannels().countNumberOfSetBits() : -1; };
      const auto before = m.getAudioDeviceSetup(); const int none = ins(); const String err = m.setAudioDeviceSetup(App::micSetup(m), false); const int open = ins(); m.setAudioDeviceSetup(before, true);
      check(none == 0 && err.isEmpty() && open == 2 && ins() == 0, "recording opens the microphone, and closes it again (" + String(none) + ", " + String(open) + ", " + String(ins()) + ")"); }
    { // a long page (Patterns) scrolled by a finger that landed on a key: the key goes with it, and isn't pressed
      Viewport vp; Component body; Btn b("KEY"); int clicks = 0, holds = 0; b.onClick = [&]{ clicks++; }; b.onHold = [&]{ holds++; }; body.setSize(200, 900); vp.setSize(200, 300); vp.setViewedComponent(&body, false); body.addAndMakeVisible(b); b.setBounds(0, 100, 200, 44);
      auto ev = [&](Point<float> at){ return MouseEvent(Desktop::getInstance().getMainMouseSource(), at, ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, &b, &b, Time::getCurrentTime(), at, Time::getCurrentTime(), 1, false); };
      b.mouseDown(ev({ 20, 20 })); b.mouseUp(ev({ 20, 20 })); const int tapped = clicks; b.mouseDown(ev({ 20, 20 })); vp.setViewPosition(0, 90); b.mouseUp(ev({ 20, 20 })); const int after = clicks; b.mouseDown(ev({ 20, 20 })); b.mouseUp(ev({ 20, 20 }));
      check(tapped == 1 && after == 1 && clicks == 2 && holds == 0, "a page scrolled by a finger on a key doesn't press it; a tap still does"); }
    wipe(); w1.deleteFile(); w2.deleteFile(); A.loadPreset("Live");
  }
  void saveTest(){
    auto& A = *app; int fails = 0;
    auto check = [&](bool ok, const String& what){ std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (!ok) fails++; };
    {   // "Live" is a side of the screen now: the pattern is called Jam. What was saved under the old name keeps it
      const auto all = A.presets(); A.loadPreset("Live"); const String now = A.patternName(), j = A.currentJson(); A.loadPreset("Jam"); const String too = A.patternName();
      const bool in = A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"Live\",\"pattern\":" + j + "}", "x.json");
      check(all.contains("Jam") && !all.contains("Live") && now == "Jam" && too == "Jam" && in && A.patternName() == "Live" && A.currentJson() == j, "the pattern Live is called Jam, by its old name too; a file of yours called Live stays as it is (" + now + ", " + too + ", " + A.patternName() + ")"); }
    for (auto name : { "Live", "Drone", "Start" }){
      A.loadPreset(name);
      const String a = A.currentJson();
      check(A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"x\",\"pattern\":" + a + "}", "x.json"), "a web export opens");
      check(A.currentJson() == a, (String(name) + ": opened from a file, it saves the same").toRawUTF8());
      A.saveSlot(7, "Test"); A.loadPreset("Start"); check(A.loadSlot(7), "slot 8 opens");
      check(A.currentJson() == a, (String(name) + ": from a slot, it saves the same").toRawUTF8());
      check(A.slotName(7) == "Test" && A.curSlot == 7, "the slot keeps its name");
    }
    A.clearSlot(7); check(!A.slotUsed(7), "a slot clears");
    {   // what's undone is stored too: closed right after it, Euclid opens with the pattern as it was (until 0.18.12 the change came back)
      A.loadPreset("Live"); A.keepNow(); const File cur = A.dataDir().getChildFile("current.json"); const String was = cur.loadFileAsString();
      A.edit([](Engine& E, Sound&){ E.bpm = E.bpm > 100 ? 61 : 161; }); A.keepNow(); const String changed = cur.loadFileAsString(); A.undo(); A.keepNow(); const String back = cur.loadFileAsString();
      check(was.length() > 100 && changed != was && back == was, "Undo, and Euclid closed: what was undone stays undone");
    }
   #if JUCE_LINUX
    {   // a full phone: what was kept stays whole, and what couldn't be kept isn't shown as kept (here files may grow to 100 bytes only: no words to the console meanwhile, that's a file too)
      struct Full { rlimit was; Full(){ ::signal(SIGXFSZ, SIG_IGN); getrlimit(RLIMIT_FSIZE, &was); rlimit r = was; r.rlim_cur = 100; setrlimit(RLIMIT_FSIZE, &r); } ~Full(){ setrlimit(RLIMIT_FSIZE, &was); } };
      euclid::RingSound mine; A.loadPreset("Live"); A.read([&](const Engine&, const Sound& S){ for (auto& r : S.rings) if (r.hasSyn) mine = r; }); const int mk = sounds::mineFree(); sounds::keepMine(mk, "Good", mine, 60);
      A.saveSlot(6, "Good"); { euclid::Song sg; sg.rows.push_back({ 6, 4, 0 }); A.setSong(sg); } A.keepNow(); A.autosave();
      const StringArray files{ "slots/slot-7.json", "current.json", "song.json", "sounds/sound-" + String(mk + 1) + ".json" }; StringArray before; for (auto& f : files) before.add(A.dataDir().getChildFile(f).loadFileAsString());
      std::fflush(stdout); A.loadPreset("Jungle");
      bool said = true, kept = true; { Full full; said = A.saveSlot(6, "Bad"); A.autosave(); A.renameSlot(6, "Worse"); euclid::Song sg; for (int i = 0; i < 20; i++) sg.rows.push_back({ 6, 8, 1 }); A.setSong(sg); kept = sounds::keepMine(mk, "Bad", mine, 61); }
      String lost; for (int i = 0; i < files.size(); i++){ const auto now = A.dataDir().getChildFile(files[i]).loadFileAsString(); if (now != before[i] || now.isEmpty()) lost << " " << files[i] << " " << before[i].length() << " > " << now.length(); }
      check(lost.isEmpty(), ("no room left on the phone: everything kept before is still whole" + lost).toRawUTF8());
      check(A.slotName(6) == "Good" && !said && !kept, ("and it says so; the slot shows what's in it: " + A.slotName(6)).toRawUTF8());
      A.timerTick(); Thread::sleep(2600); A.timerTick(); check(A.dataDir().getChildFile("current.json").loadFileAsString().contains("Junglist drill"), "room again: the open pattern is kept by itself");
      { A.loadPreset("Live"); const File old = A.exportFile(); const String was = old.loadFileAsString(); A.edit([](Engine&, Sound& S){ S.rings[0].vol = 0.123; }, false); File none; { Full full; none = A.exportFile(); } const bool nothing = none == File() && old.loadFileAsString() == was; const File now = A.exportFile();
        check(old != File() && was.length() > 100 && nothing && now == old && now.loadFileAsString() != was && !JSON::parse(now.loadFileAsString()).hasProperty("aside"), "SHARE FILE with no room left: nothing to share, not the older file of the same name; with room again, the pattern as it is now"); }
      sounds::takeMine(mk); A.clearSlot(6); A.setSong({});
    }
   #endif
    {   // steps pinned over a generator, and the ring's pan: both kept (pin and pn are different keys)
      A.loadPreset("Live");
      A.edit([](Engine& E, Sound& S){ E.setMode(0, euclid::Mode::Euclid); E.rings[0].k = 4; E.rings[0].n = 16; E.ringChanged(0); E.toggleStep(0, 2); E.toggleStep(0, 4); S.rings[0].pan = -0.4; });
      const String a = A.currentJson();
      check(A.importText("{\"app\":\"euclid\",\"v\":2,\"name\":\"x\",\"pattern\":" + a + "}", "x.json"), "a pattern with pinned steps opens");
      int p2 = 0, p4 = 0; double pan = 0; A.read([&](const Engine& E, const Sound& S){ p2 = E.rings[0].cells[2].pin; p4 = E.rings[0].cells[4].pin; pan = S.rings[0].pan; });
      check(p2 == 1 && p4 == -1 && std::abs(pan + 0.4) < 0.005 && A.currentJson() == a, "its pinned steps and its pan both come back, and it saves the same");
    }
    A.loadPreset("Live"); const int n0 = (int)A.view.rings.size();
    check(A.addRing() && (int)A.view.rings.size() == n0 + 1, "a ring is added");
    check(A.addRing() && A.addRing() == false && (int)A.view.rings.size() == 8, "eight at most");
    check(A.removeRing() && (int)A.view.rings.size() == 7, "the last ring goes");
    A.undo(); check((int)A.view.rings.size() == 8, "undo brings it back");
    const File f = A.exportFile(); check(f.existsAsFile() && JSON::parse(f.loadFileAsString())["app"].toString() == "euclid", "export writes the web app's file");
    A.autosave(); check(A.dataDir().getChildFile("current.json").existsAsFile(), "autosave writes the session");
    A.loadGenerative(); check(A.view.rings.size() == 5 && A.view.evolve && A.view.pattern == "Generative" && A.view.bpm >= 88 && A.view.bpm <= 104, "Generative builds");
    A.loadPreset("Start"); A.applyRhythm(10); check(A.view.rings[0].n == 16 && A.view.rings[0].hits == 3 && A.view.rings[2].hits == 11 && A.view.pattern == "DnB", "a rhythm preset");
    // a keyboard: stopped, each key goes in the next step of the selected ring, in its scale; Transpose follows the last key
    A.loadPreset("Start"); A.select(3); A.keyMode = 1;
    A.edit([](Engine& E, Sound&){ auto& t = E.rings[3]; t.mode = euclid::Mode::Grid; for (auto& c : t.cells) c.on = false; E.ringChanged(3); }, false);   // an empty ring: its octave follows the first key
    A.setRecKeys(true);
    for (int nt : { 60, 64, 67 }){ A.midi.onNote(1, nt, 100, Time::getMillisecondCounterHiRes()); A.keysUi(); A.midi.onNote(1, nt, 0, Time::getMillisecondCounterHiRes()); A.keysUi(); }
    std::vector<int> got; A.read([&](const Engine& E, const Sound&){ const auto& t = E.rings[3]; for (int j = 0; j < 3; j++) got.push_back(t.cells[(size_t)j].on ? E.stepNote(t, t.cells[(size_t)j].deg) : -1); });
    check(got.size() == 3 && std::abs(got[0] - 60) <= 1 && std::abs(got[1] - 64) <= 1 && std::abs(got[2] - 67) <= 1, ("keys recorded into steps 1-3 (" + String(got[0]) + " " + String(got[1]) + " " + String(got[2]) + ")").toRawUTF8());
    A.setRecKeys(false); A.keyMode = 2; A.midi.onNote(1, 65, 100, Time::getMillisecondCounterHiRes()); A.keysUi();
    int tr = 0; A.read([&](const Engine& E, const Sound&){ tr = E.transpose; }); check(tr == 5, "a key transposes (+5)");
    A.keyMode = 0; A.edit([](Engine& E, Sound&){ E.transpose = 0; }, false);
    // your own sound: a WAV with silence in front, onto ring 2; kept over a pattern change and a restart; the kit back
    {
      const File w = File::getSpecialLocation(File::tempDirectory).getChildFile("euclid-test-clap.wav"); w.deleteFile();
      { std::unique_ptr<OutputStream> os = w.createOutputStream(); WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> W(wav.createWriterFor(os.release(), 44100, 2, 16, {}, 0));
        AudioBuffer<float> b(2, 44100); b.clear(); for (int k = 4410; k < 13230; k++){ const float v = 0.5f * std::sin(k * 0.05f) * std::exp(-(k - 4410) / 3000.f); b.setSample(0, k, v); b.setSample(1, k, v); }
        W->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
      A.loadPreset("Live");
      check(A.loadSample(1, URL(w)).isEmpty() && A.sampleName(1) == "euclid-test-clap", "a sound loads onto ring 2");
      bool on = false; double st = 0, len = 0; A.read([&](const Engine&, const Sound& S){ on = S.rings[1].custom; st = S.rings[1].start; len = S.rings[1].buffer ? S.rings[1].buffer->duration() : 0; });
      check(on && std::abs(st - 0.096) < 0.002 && std::abs(len - 1.0) < 0.001, ("it plays from just before it starts, as the web app trims (" + String(st, 3) + " s)").toRawUTF8());
      A.edit([](Engine&, Sound& S){ S.rings[1].end = 0.25; });
      // a demo or a built-in pattern comes with its own sound (from 0.17.2: before, yours stayed on it there too). Yours is kept, and comes back with the patterns of your own
      auto mine = [&]{ bool m = false; A.read([&](const Engine&, const Sound& S){ m = S.rings.size() > 1 && S.rings[1].custom && std::abs(S.rings[1].end - 0.25) < 1e-9; }); return m; }; auto kit = [&]{ bool k = false; A.read([&](const Engine&, const Sound& S){ k = S.rings.size() > 1 && !S.rings[1].custom; }); return k; };
      A.saveSlot(3, "With my clap"); String wrong; for (const char* n : { "Drone", "Jungle", "Start", "Empty", "Pendulum" }){ A.loadPreset(n); if (!kit() || A.sampleName(1).isNotEmpty() || !A.sampleAside(1)) wrong << " " << n; } A.loadGenerative(); if (!kit()) wrong << " Generative"; check(wrong.isEmpty(), "a demo or a built-in pattern plays its own sound on that ring" + wrong);
      check(A.dataDir().getChildFile("samples/ring-2.wav").existsAsFile() && A.sampleKept(1) == "euclid-test-clap", "yours is still kept");
      A.undo(); A.undo(); check(kit(), "undo to another built-in pattern: its own too"); while (A.canUndo() && !mine()) A.undo(); check(mine(), "undone to where it was on the ring: it's back, trimmed");
      A.loadPreset("Jungle"); A.saveSlot(4, "Jungle as it is"); A.autosave(); const auto cur = JSON::parse(A.dataDir().getChildFile("current.json").loadFileAsString()); check((int)cur["aside"] == App::ALL_ASIDE && !cur["pattern"].hasProperty("aside"), "kept beside the pattern, not in it");
      check(A.loadSlot(3) && mine(), "a pattern of your own has it, trimmed"); A.autosave(); check((int)JSON::parse(A.dataDir().getChildFile("current.json").loadFileAsString())["aside"] == (App::ALL_ASIDE & ~2), "on that ring, and on no other"); check(A.loadSlot(4) && kit(), "a demo you saved sounds as you saved it");
      A.readAgain(); check(A.loadSlot(4) && kit() && A.loadSlot(3) && mine(), "after a restart too");
      A.play(); A.renderOffline(0.1); A.queueSlot(4); for (int k = 0; k < 400 && A.curSlot != 4; k++){ A.renderOffline(0.02); A.timerTick(); } const bool q1 = A.curSlot == 4 && kit() && A.sampleAside(1); A.queueSlot(3); for (int k = 0; k < 400 && A.curSlot != 3; k++){ A.renderOffline(0.02); A.timerTick(); } check(q1 && mine() && A.curSlot == 3, "changed on the bar while it plays: each with its own"); A.stop();
      A.loadPreset("Jungle"); A.takeSample(1); check(mine() && A.sampleName(1) == "euclid-test-clap", "USE YOURS: on the demo after all"); A.undo(); check(kit() && A.sampleAside(1), "undone: the demo's own again"); A.clearSlot(3); A.clearSlot(4); A.takeSample(1);
      // a solo is let go when another pattern opens
      auto solos = [&]{ int n = 0; A.read([&](const Engine& E, const Sound&){ for (auto& t : E.rings) n += t.solo; }); return n; }; auto solo = [&]{ A.quiet([](std::vector<euclid::Ring>& r){ r[2].solo = true; }); return solos() == 1; }; const String keep = A.currentJson(); bool had = true, gone = true;
      A.saveSlot(3, "One"); had = solo() && had; A.loadPreset("Jungle"); gone = solos() == 0 && gone; had = solo() && had; A.loadSlot(3); gone = solos() == 0 && gone; had = solo() && had; A.importText(keep, "x"); gone = solos() == 0 && gone; had = solo() && had; A.loadGenerative(); gone = solos() == 0 && gone; check(had && gone, "a solo is let go when another pattern opens: a demo, a slot, a file, Generative");
      A.loadPreset("Jungle"); A.edit([](Engine& E, Sound&){ E.bpm = 240; }, false); A.saveSlot(4, "Two"); A.loadPreset("Jungle"); A.play(); A.renderOffline(0.1); solo(); A.queueSlot(4); const int held = solos(); for (int k = 0; k < 400 && A.curSlot != 4; k++){ A.renderOffline(0.02); A.timerTick(); } check(held == 1 && A.curSlot == 4 && solos() == 0, "asked for while playing: it goes on the bar, with the pattern");
      { euclid::Song sg; sg.on = true; sg.loop = true; sg.rows = { { 4, 1, 0 }, { 3, 1, 0 } }; A.setSong(sg); A.renderOffline(2.2); A.timerTick(); solo(); int parts = 0, was = A.curSlot; bool stays = true; for (int k = 0; k < 600 && parts < 2; k++){ A.renderOffline(0.02); A.timerTick(); if (A.curSlot != was){ was = A.curSlot; parts++; stays = stays && solos() == 1; } } check(parts == 2 && stays, "a Song's next part leaves a solo as it is"); A.stop(); A.setSong({}); A.clearSlot(3); A.clearSlot(4); }
      A.importText(keep, "x"); A.autosave(); check(mine() && !JSON::parse(A.dataDir().getChildFile("current.json").loadFileAsString()).hasProperty("aside"), "a pattern from before, or a file: your sound's on its ring as ever, and what's kept is what it always was");
      check(A.dataDir().getChildFile("samples/ring-2.wav").existsAsFile(), "it's kept with the app");
      A.autosave(); check(JSON::parse(A.dataDir().getChildFile("samples/ring-2.json").loadFileAsString())["end"].toString() == "0.25", "the trim is kept");
      A.renderOffline(0.5);
      A.clearSample(1); A.read([&](const Engine&, const Sound& S){ on = S.rings[1].custom; });
      check(!on && !A.dataDir().getChildFile("samples/ring-2.wav").existsAsFile(), "the kit's sound comes back");
      check(A.loadSample(1, URL(File("/nonexistent.wav"))).isNotEmpty(), "a missing file says so");
      w.deleteFile();
    }
    everythingTest([&](bool ok, const String& what){ check(ok, what.toRawUTF8()); });
    // a Song: two saved patterns, a bar each, once through. Each lands on its bar line with its own kit and reverb;
    // the end stops it. Then a pattern tapped while playing changes on the next bar
    {
      auto kitNow = [&]{ std::string k; A.read([&](const Engine&, const Sound& S){ k = S.kit; }); return k; };
      auto rowNow = [&]{ int r = -9; A.read([&](const Engine& E, const Sound&){ r = E.songRow(); }); return r; };
      auto until = [&](std::function<bool()> f, double secs){ for (double t = 0; t < secs; t += 0.02){ A.renderOffline(0.02); A.timerTick(); if (f()) return true; } return false; };
      A.loadPreset("Live"); A.edit([](Engine& E, Sound& S){ S.setKit("606"); E.bpm = 240; }); A.setReverbSize(10); A.saveSlot(5, "Song A");
      A.loadPreset("Drone"); A.edit([](Engine& E, Sound& S){ S.setKit("808"); E.bpm = 240; }); A.setReverbSize(40); A.saveSlot(6, "Song B");
      A.loadPreset("Start");
      euclid::Song sg; sg.on = true; sg.loop = false; sg.rows = { { 5, 1, 0 }, { 6, 1, 2 } }; A.setSong(sg);
      A.play(); A.renderOffline(0.1); A.timerTick();
      check(kitNow() == "606" && rowNow() == 0 && A.view.pattern == "Song A", ("part 1 starts with its own kit (" + String(kitNow()) + ")").toRawUTF8());
      check(until([&]{ return rowNow() == 1; }, 3) && kitNow() == "808", "part 2 lands on the bar line with its kit");
      double rv = 0; A.read([&](const Engine&, const Sound& S){ rv = S.master.fx.size; });
      check(A.view.pattern == "Song B" && A.view.curSlot == 6 && rv == 40, "it's named, and its reverb comes with it");
      check(until([&]{ return !A.playing(); }, 3), "played once through, it stops");
      sg.on = false; A.setSong(sg);
      A.play(); A.renderOffline(0.1); A.queueSlot(5); A.refresh();
      check(A.view.pendingSlot == 5 && kitNow() == "808", "a pattern tapped while playing waits for the bar");
      check(until([&]{ return kitNow() == "606"; }, 2) && A.view.pendingSlot == -1, "and lands on it");
      A.stop();
      A.setSong({}); A.clearSlot(5); A.clearSlot(6);
      check(!A.dataDir().getChildFile("slots/slot-6.json").existsAsFile() && A.song().rows.empty(), "the song and slots clear");
    }
    // a take writes its notes beside the WAV, lined up with it
    {
      A.loadPreset("Live");
      A.toggleRec(); A.play();
      std::vector<float> l(256), r(256); float* outs[2] = { l.data(), r.data() };
      for (int k = 0; k < (int)(4.0 * 48000 / 256); k++) A.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, 256, {});
      A.stop(); A.toggleRec();
      const File w = A.lastRecording, tm = w.withFileExtension("mid");
      MemoryBlock tb; tm.loadFileAsData(tb); int ons = 0; const auto* b = (const uint8_t*)tb.getData();
      for (size_t k = 0; k + 2 < tb.getSize(); k++) if ((b[k] & 0xF0) == 0x90 && b[k + 2] > 0 && b[k + 1] < 128) ons++;
      check(w.existsAsFile() && tm.existsAsFile() && ons > 8, ("a take: the WAV and its .mid (" + String(ons) + " notes)").toRawUTF8());
      w.deleteFile(); tm.deleteFile();
    }
    // your own Plaits data: a .syx bank on a 6-OP model, a wavetable on WTABLE; kept with the app
    {
      const File tmp = File::getSpecialLocation(File::tempDirectory);
      MemoryBlock syx; const uint8 head[6] = { 0xF0, 0x43, 0x00, 0x09, 0x20, 0x00 }; syx.append(head, 6);
      for (int i = 0; i < 4096; i++){ const uint8 b = (uint8)((i * 13 + 5) & 127); syx.append(&b, 1); } const uint8 tail[2] = { 0x11, 0xF7 }; syx.append(tail, 2);
      const File fs = tmp.getChildFile("My Bank.syx"); fs.replaceWithData(syx.getData(), syx.getSize());
      A.loadPreset("Live");
      A.edit([](Engine&, Sound& S){ auto& r = S.rings[0]; r.hasSyn = true; r.syn = euclid::SynthSettings(); r.syn.k = "plaits"; r.syn.m = 2; });
      check(A.loadUserFile(0, 0, URL(fs)).isEmpty(), "a .syx loads");
      std::string id; A.read([&](const Engine&, const Sound& S){ id = S.rings[0].syn.dx[0]; });
      check(id.rfind("u:", 0) == 0 && A.userFiles("dx").size() == 1 && A.userFiles("dx")[0].name == "My Bank", ("the 6-OP model plays it (" + String(id) + ")").toRawUTF8());
      const File fw = tmp.getChildFile("serum.wav"); fw.deleteFile();
      { std::unique_ptr<OutputStream> os = fw.createOutputStream(); WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> W(wav.createWriterFor(os.release(), 44100, 1, 24, {}, 0));
        AudioBuffer<float> b(1, 2048 * 8); for (int i = 0; i < b.getNumSamples(); i++) b.setSample(0, i, std::sin(i * 6.2831853f / 2048 * (1 + i / 2048)) * 0.7f);
        W->writeFromAudioSampleBuffer(b, 0, b.getNumSamples()); }
      A.edit([](Engine&, Sound& S){ S.rings[0].syn.m = euclid::UD_WT; });
      check(A.loadUserFile(0, 3, URL(fw)).isEmpty(), "a wavetable loads");
      std::string wt; A.read([&](const Engine&, const Sound& S){ wt = S.rings[0].syn.wavetable; });
      check(wt.rfind("u:", 0) == 0 && A.dataDir().getChildFile("userdata/" + String(wt.substr(2)) + ".bin").getSize() == 4096, "WTABLE plays it, and it's kept");
      check(A.loadUserFile(0, 0, URL(fw)).isNotEmpty(), "a .wav isn't taken as a .syx");
      {   // damaged files, and files that lie about themselves: a line in words, never the end of Euclid and never minutes of waiting (JUCE believes them)
        const File fx = tmp.getChildFile("damaged.wav"); MemoryBlock good; fw.loadFileAsData(good); const uint32 t0 = Time::getMillisecondCounter(); String bad;
        struct Lie { int at, bytes; uint32 v; const char* what; bool no; };   // (no: it has to be refused. The others JUCE works out, or tries as an MP3)
        for (const Lie& l : { Lie{ 22, 2, 4097, "4097 channels", true }, Lie{ 22, 2, 0, "no channels", false }, Lie{ 24, 4, 0, "a rate of 0", false }, Lie{ 24, 4, 3, "a rate of 3", true }, Lie{ 34, 2, 4160, "4160 bits", false }, Lie{ 34, 2, 0, "0 bits", false } }){
          MemoryBlock m(good); auto* d = (uint8*)m.getData(); const int fmt = [&]{ for (int i = 12; i < 4000; i++) if (memcmp(d + i, "fmt ", 4) == 0) return i; return 12; }();   // (its writer puts a chunk before "fmt ")
          for (int k = 0; k < l.bytes; k++) d[fmt + l.at - 12 + k] = (uint8)(l.v >> (8 * k));
          fx.replaceWithData(m.getData(), m.getSize()); const bool in = A.loadSample(1, URL(fx)).isEmpty(), in2 = A.loadUserFile(0, 3, URL(fx)).isEmpty(); if (l.no && (in || in2)) bad << " " << l.what; A.clearSample(1); }
        MemoryOutputStream jo; Image pic(Image::RGB, 80, 60, true); { Graphics g(pic); g.setGradientFill(ColourGradient(Colours::white, 0, 0, Colours::black, 80, 60, false)); g.fillAll(); } JPEGImageFormat().writeImageToStream(pic, jo);
        const File fj = tmp.getChildFile("pic.jpg"); fj.replaceWithData(jo.getData(), jo.getDataSize()); if (A.loadUserFile(0, 4, URL(fj)).isNotEmpty()) bad << " a good JPEG didn't load";
        for (int mark : { 0xDB, 0xC4 }){ MemoryBlock m(jo.getData(), jo.getDataSize()); auto* d = (uint8*)m.getData(); int hit = 0; for (size_t i = 2; i + 1 < m.getSize() && i < 700; i++) if (d[i] == 0xFF && d[i + 1] == mark){ d[i + 1] = 0xE5; hit++; }   // (its tables hidden)
          fj.replaceWithData(m.getData(), m.getSize()); if (!hit || A.loadUserFile(0, 4, URL(fj)).isEmpty()) bad << " a JPEG without its tables " << hit; }
        fj.replaceWithData("GIF89a and nothing", 18); if (A.loadUserFile(0, 4, URL(fj)) != "Use a PNG or a JPEG") bad << " a GIF";
        const int ms = (int)(Time::getMillisecondCounter() - t0); fx.deleteFile(); fj.deleteFile();
        check(bad.isEmpty() && ms < 3000, ("damaged sounds and pictures: never the end of Euclid, nor a long wait: " + String(ms) + " ms" + bad).toRawUTF8()); }
      fs.deleteFile(); fw.deleteFile(); A.dataDir().getChildFile("userdata").deleteRecursively();
    }
    // the MIDI timing test's maths (latFind): clicks heard 30 ms after they're played, the device 45 ms later still
    {
      const double sr = 48000, t0 = 10.0; std::vector<float> d((size_t)(sr * 9.5)); Random rnd(3);
      for (auto& x : d) x = (rnd.nextFloat() * 2 - 1) * 0.001f;
      std::vector<std::pair<double, double>> marks;
      auto burst = [&](double t, float a){ const long i0 = (long)std::lround((t - t0) * sr); for (long i = 0; i < 600 && i0 + i < (long)d.size(); i++) d[(size_t)(i0 + i)] += (rnd.nextFloat() * 2 - 1) * a * (float)std::exp(-i / 96.0); };
      for (int k = 0; k < 8; k++){ const double tp = t0 + 0.5 + k, ts = tp + 0.45; marks.push_back({ tp, ts }); burst(tp + 0.030, 0.5f); burst(ts + 0.075, 0.3f); }
      const auto r = lat::find(d, sr, t0, marks);
      check(!r.failPhone && !r.failDevice && std::abs(r.ms - 45) <= 1 && r.n >= 6, ("the device's delay is found (" + String(r.ms) + " ms, +/-" + String(r.jitter) + ")").toRawUTF8());
      std::vector<float> quiet((size_t)(sr * 9.5), 0.0005f); std::vector<std::pair<double, double>> m2 = marks;
      for (int k = 0; k < 8; k++){ const long i0 = (long)std::lround((m2[(size_t)k].first + 0.03 - t0) * sr); for (long i = 0; i < 600; i++) quiet[(size_t)(i0 + i)] += 0.4f * (float)std::exp(-i / 96.0) * ((i & 1) ? 1 : -1); }
      check(lat::find(quiet, sr, t0, m2).failDevice, "no device heard: it says so");
    }
    // following a clock: Start on the next tick, the tempo from the ticks (with jitter), Stop, Continue from the song
    // position, and stopping when the clock goes quiet. Run in real time, as a device would send it
    {
      A.loadPreset("Live"); A.midi.followClock = true;
      std::vector<float> l(256), r(256); float* outs[2] = { l.data(), r.data() }; Random rnd(11);
      auto run = [&](double secs, double bpm, bool ticks, std::function<void(int)> each = nullptr){
        const double t0 = Time::getMillisecondCounterHiRes(), tick = 60000.0 / (bpm * 24); double next = t0; int k = 0; int64_t blocks = 0;
        while (Time::getMillisecondCounterHiRes() - t0 < secs * 1000){
          const double now = Time::getMillisecondCounterHiRes();
          while (ticks && next <= now){ if (each) each(k); A.midi.injectClock({ 0xF8, 0, next + (rnd.nextFloat() * 2 - 1) * 3 }); next += tick; k++; }
          A.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, 256, {});
          blocks++; const double due = t0 + blocks * 256 * 1000.0 / A.sampleRate();   // paced like a sound card: the sound's clock keeps the wall's time
          while (Time::getMillisecondCounterHiRes() < due) Thread::sleep(1);
        }
      };
      A.midi.injectClock({ 0xFA, 0, Time::getMillisecondCounterHiRes() });
      run(2.5, 132, true);
      double bpm = 0; A.read([&](const Engine& E, const Sound&){ bpm = E.bpm; });
      check(A.playing() && std::abs(bpm - 132) < 0.6, ("Start on the clock's tick, its tempo through 3 ms of jitter (" + String(bpm, 2) + " BPM)").toRawUTF8());
      A.midi.injectClock({ 0xFC, 0, Time::getMillisecondCounterHiRes() }); run(0.1, 132, false);
      check(!A.playing(), "the clock's Stop stops it");
      A.midi.injectClock({ 0xF2, 0, 0 }); { MidiOut::ClockEv e; e.type = 0xF2; e.value = 32; A.midi.injectClock(e); }
      A.midi.injectClock({ 0xFB, 0, Time::getMillisecondCounterHiRes() });
      int sc = -1; run(0.3, 120, true); A.read([&](const Engine& E, const Sound&){ sc = E.stepCount(); });
      check(A.playing() && sc >= 32, ("Continue starts from the song position (step " + String(sc) + ")").toRawUTF8());
      run(0.9, 120, false);
      check(!A.playing(), "when the clock goes quiet, it stops");
      {   // a whole song opened while the clock leads: the clock goes on, nothing is played after the fact, and the song leads from the next bar
        A.loadPreset("Junglist drill"); A.midi.injectClock({ 0xFA, 0, Time::getMillisecondCounterHiRes() }); run(2.0, 150, true);
        int was = 0, now = 0, end = 0, row = -1, runs = 0, runs2 = 0; A.read([&](const Engine& E, const Sound&){ was = E.stepCount(); runs = E.runs(); });
        A.loadPreset("London culling full"); A.read([&](const Engine& E, const Sound&){ now = E.stepCount(); });
        run(1.9, 150, true); A.read([&](const Engine& E, const Sound&){ end = E.stepCount(); runs2 = E.runs(); row = E.pieceRow(); });
        check(A.playing() && now == was && runs2 == runs && row == 0 && std::abs(end - was - 19) <= 3, ("a whole song opened while a clock leads: in its time, from the next bar (step " + String(was) + ", " + String(now) + ", " + String(end) + ", section " + String(row) + ", runs " + String(runs2 - runs) + ")").toRawUTF8());
        A.midi.injectClock({ 0xFC, 0, Time::getMillisecondCounterHiRes() }); run(0.1, 150, false); }
      A.midi.followClock = false;
      {   // and with Link on: nobody else in the session is stopped for it (the switch only, no network)
        A.loadPreset("Junglist drill"); A.linkOn = true; A.play(); run(0.4, 120, false); int was = 0, now = 0; A.read([&](const Engine& E, const Sound&){ was = E.runs(); });
        A.loadPreset("London culling full"); A.read([&](const Engine& E, const Sound&){ now = E.runs(); }); check(A.playing() && A.view.pieceOn && now == was, "a whole song opened with Link on: Euclid plays on, and the others with it"); A.stop(); A.linkOn = false; }
    }
    // share links: the web app's #s= format, round trip (scenes aren't sent, as the web app's)
    {
      A.loadPreset("Live"); const String before = A.currentJson(), url = A.shareLink();
      File::getSpecialLocation(File::tempDirectory).getChildFile("euclid-share-link.txt").replaceWithText(url);
      A.loadPreset("Drone");
      auto strip = [](const String& j){ auto v = JSON::parse(j); if (auto* o = v.getDynamicObject()) o->removeProperty("scenes"); return JSON::toString(v, true); };
      check(url.startsWith("https://c-u.studio/playground/euclid/#s=") && A.openLink(url) && strip(A.currentJson()) == strip(before),
            ("a share link opens to the same pattern (" + String(url.length()) + " characters)").toRawUTF8());
      check(!A.openLink("https://example.com/nothing"), "something else isn't taken for a link");
    }
    // the web app's edits through the app: a scene while stopped, a ring to Grid keeps what it played, Drone fresh
    {
      A.loadPreset("Start");
      std::vector<bool> before; A.read([&](const Engine& E, const Sound&){ for (int j = 0; j < E.rings[0].n; j++) before.push_back(E.rings[0].pat[(size_t)j]); });
      A.edit([](Engine& E, Sound&){ E.setMode(0, euclid::Mode::Grid); });
      bool same = true; A.read([&](const Engine& E, const Sound&){ for (int j = 0; j < (int)before.size(); j++) same &= E.rings[0].cells[(size_t)j].on == before[(size_t)j]; });
      check(same, "a ring switched to Grid keeps what it played");
      A.newPart(); A.edit([](Engine& E, Sound&){ E.rings[0].cells[0].on = !E.rings[0].cells[0].on; E.ringChanged(0); });
      A.goPart(0); bool back = false; A.read([&](const Engine& E, const Sound&){ back = E.rings[0].cells[0].on == before[0]; });
      check(!A.playing() && back, "a part tapped while stopped comes back at once");
      A.loadPreset("Drone"); String k1 = A.view.key; int s1 = 0; A.read([&](const Engine& E, const Sound&){ s1 = E.harm.seed; });
      A.loadPreset("Drone"); int s2 = 0; A.read([&](const Engine& E, const Sound&){ s2 = E.harm.seed; });
      check(s1 != s2 && A.view.rings.size() >= 4, ("Drone is built fresh each time (" + k1 + ", then " + A.view.key + ")").toRawUTF8());
      A.edit([](Engine& E, Sound&){ E.harm.loop = 4; E.harmTouched(true, false); });
      const auto n0 = A.chordNames(4); A.rerollChord(1); A.rerollChord(1); A.rerollChord(1); const auto n1 = A.chordNames(4);
      check(n0.size() == 4 && n0[0] == n1[0] && n0[2] == n1[2], ("re-rolling chord 2 keeps the others (" + n0[0] + " " + n0[1] + " " + n0[2] + " -> " + n1[0] + " " + n1[1] + " " + n1[2] + ")").toRawUTF8());
    }
    std::printf("== %d failed\n", fails);
    MessageManager::callAsync([]{ JUCEApplication::getInstance()->quit(); });
  }

#if defined(__GNUC__) && !defined(__clang__)
 #pragma GCC pop_options
#endif

  std::unique_ptr<App> app;
  std::unique_ptr<SetPlayer> set;                    // --playset: a set of touches, on this PC
  std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION(EuclidApplication)
