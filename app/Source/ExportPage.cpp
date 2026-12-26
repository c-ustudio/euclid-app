// EXPORT: what to make, how long it'll be, the button, and SHARE. The work itself is Export.cpp's and the app's: this page can
// be closed while it goes on, and shows how far it is when it's opened again
#include "Panels.h"
#include "Screen.h"
#include "Opening.h"
#include "Crash.h"

using namespace juce;

static const int BARS[6] = { 1, 2, 4, 8, 16, 32 };
static const String DOT = String(CharPointer_UTF8("  \xc2\xb7  "));
static String clock(double s){ const int t = jmax(1, (int)std::round(s)); return String(t / 60) + ":" + String(t % 60).paddedLeft('0', 2); }
static String size(double b){ return b < 1e6 ? String("under 1 MB") : b < 1e9 ? "about " + String((int)std::round(b / 1e6)) + " MB" : "about " + String(b / 1e9, 1) + " GB"; }
static String count(int n, const char* one){ return String(n) + " " + one + (n == 1 ? "" : "s"); }

// ----- the button -----
void ExportKey::paint(Graphics& g){
  const auto& t = eui::theme(); auto r = getLocalBounds().toFloat().reduced(1);
  const bool full = filled_ && !working_; const Colour ink = full ? look::bg : look::text;
  g.setColour(full ? look::text : down_ ? look::sel : look::card); g.fillRoundedRectangle(r, 12);
  if (!full){ g.setColour(look::line2); g.drawRoundedRectangle(r.reduced(0.5f), 12, 1); }
  const String s = working_ ? "TAP TO STOP" : "EXPORT"; const Font f = t.ui(working_ ? 14.f : 20.f, 800); const float space = working_ ? 1.4f : 2.f, R = working_ ? r.getHeight() * 0.33f : 15.f;
  const float tw = GlyphArrangement::getStringWidth(f, s) + (float)s.length() * space, gap = working_ ? 22.f : 16.f, x = r.getCentreX() - (2 * R + gap + tw) / 2;
  const Point<float> c(x + R, r.getCentreY());
  if (working_){
    eui::Mark::draw(g, c, R, ink.withAlpha(0.2f));
    Graphics::ScopedSaveState keep(g); Path pie; pie.addPieSegment(Rectangle<float>(R * 3, R * 3).withCentre(c), 0, MathConstants<float>::twoPi * jlimit(0.f, 1.f, at_), 0); g.reduceClipRegion(pie);
    eui::Mark::draw(g, c, R, ink);
  } else eui::Mark::draw(g, c, R, ink);
  g.setColour(ink); g.setFont(f); eui::spaced(g, s, Rectangle<float>(x + 2 * R + gap, r.getY(), tw + 6, r.getHeight()), Justification::centredLeft, space);
}
void ExportKey::mouseDown(const MouseEvent&){ page_ = findParentComponentOfClass<Viewport>(); pageAt_ = page_ ? page_->getViewPosition() : Point<int>(); down_ = true; repaint(); }
void ExportKey::mouseUp(const MouseEvent& e){ down_ = false; repaint(); if (page_ != nullptr && page_->getViewPosition() != pageAt_) return; if (getLocalBounds().contains(e.getPosition()) && onClick) onClick(); }

// ----- the page -----
ExportPage::ExportPage(){
  for (auto* c : std::initializer_list<Component*>{ &what, &bars, &mix, &rings, &midi, &end, &go }) addAndMakeVisible(c);
  addChildComponent(share);
  for (auto* t : { &what, &bars, &end }) t->fontSize = 13.5f;
  for (auto* b : { &mix, &rings, &midi }) b->fontSize = 13; share.fontSize = 15;
  pick_ = App::get().exportChoice();
  what.onChange = [this](int i){ pick_.song = i == 1; chosen(); };
  bars.onChange = [this](int i){ pick_.bars = BARS[i]; chosen(); };
  end.onChange = [this](int i){ pick_.loop = i == 0; chosen(); };
  auto toggle = [this](bool ExportSpec::* f){ ExportSpec s = pick_; s.*f = !(s.*f); if (s.mix || s.rings || s.midi){ pick_ = s; chosen(); } };   // (never none of them)
  mix.onClick = [toggle]{ toggle(&ExportSpec::mix); }; rings.onClick = [toggle]{ toggle(&ExportSpec::rings); }; midi.onClick = [toggle]{ toggle(&ExportSpec::midi); };
  go.onClick = [this]{ auto& A = App::get();
    if (A.exporter && !A.exporter->done){ A.exporter->signalThreadShouldExit(); return; }
    sharing_ = false; A.setExportChoice(pick_); if (A.props) A.props->saveIfNeeded();
    crash::crumb("export"); A.startExport(spec()); tick(); };
  share.onClick = [this]{ sharing_ = App::get().shareExport(); tick(); };
  if (auto* e = App::get().exporter.get()) made_ = e->done && e->error.isEmpty() && !e->seen;   // made while this was closed: there to share
  startTimerHz(20); plan(); tick();
}
ExportPage::~ExportPage(){ if (App::get().props) App::get().props->saveIfNeeded(); }
ExportSpec ExportPage::spec() const { ExportSpec s = pick_; s.song = s.song && App::get().canExportSong(); return s; }
void ExportPage::chosen(){ App::get().setExportChoice(pick_); note = {}; bad = false; made_ = false; plan(); tick(); }
void ExportPage::plan(){
  planned_ = Time::getMillisecondCounter(); auto& A = App::get(); const auto s = spec(); const auto P = A.exportPlan(s);
  what.names.set(1, A.hasPiece() || !A.canExportSong() ? "Song" : "Set"); what.off = A.canExportSong() ? -1 : 1; what.current = s.song ? 1 : 0; what.repaint();
  for (int i = 0; i < 6; i++) if (BARS[i] == s.bars) bars.current = i; bars.repaint(); end.current = s.loop ? 0 : 1; end.repaint();
  mix.setActive(s.mix); rings.setActive(s.rings); midi.setActive(s.midi);
  const bool b = !s.song, e = s.mix || s.rings, moved = b != bars.isVisible() || e != end.isVisible(); bars.setVisible(b); end.setVisible(e);
  if (!made_){ const String l = count(P.bars, "bar") + DOT + clock(P.seconds) + DOT + (P.most ? "up to " : "") + count(P.files, "file") + DOT + size(P.bytes); if (l != line){ line = l; repaint(); } }
  const auto* made = made_ ? A.exporter.get() : nullptr; const String w = s.song ? A.songsWay(made ? made->bars : P.bars, made != nullptr) : String(); const bool more = w.isEmpty() != way.isEmpty(); if (w != way){ way = w; repaint(); }
  if (moved || more) again();
}
void ExportPage::tick(){
  auto& A = App::get(); auto* e = A.exporter.get(); const bool working = e && !e->done, ok = e && e->done && e->error.isEmpty();
  if (was_ && !working && e){                                                      // it's over: what came of it
    made_ = ok; bad = !ok && e->error != "Stopped"; note = ok ? String() : e->error; if (ok) plan();
  }
  was_ = working;
  if (made_ && e && ok){ double b = 0; for (auto& f : e->files) b += (double)f.getSize(); const String l = clock(e->seconds) + DOT + count(e->files.size(), "file") + DOT + size(b); if (l != line){ line = l; repaint(); } }   // (what it is, not what it'd be)
  else if (!working && Time::getMillisecondCounter() - planned_ > (pick_.song ? 3000u : 500u)) plan();       // (the tempo, a mute: they can change under it)
  String n = working ? String() : note;
  if (ok && !bad && note.isEmpty()) n = App::placeOf(e->files[0].getParentDirectory());
  const bool zipping = sharing_ && A.zip && !A.zip->done;
  if (sharing_ && A.zip && A.zip->done){ sharing_ = false; if (A.zip->error.isNotEmpty()){ note = A.zip->error; bad = true; n = note; } else A.shareExport(); }
  const String st = zipping ? "MAKING A ZIP  " + String((int)(A.zip->progress * 100)) + "%" : String("SHARE");
  if (st != share.text){ share.text = st; share.repaint(); }
  go.set(working, !made_, working ? (float)e->progress : 0.f);                     // (one bright button: EXPORT, or once that's done SHARE)
  if (made_ && e) e->seen = true;
  if (const auto want = made_ ? Btn::Filled : Btn::Plain; share.style != want){ share.style = want; share.repaint(); }
  if (n != shown_){ shown_ = n; repaint(); }
  if (ok != share.isVisible()){ share.setVisible(ok); again(); }
}
void ExportPage::fit(int w, int room){ room_ = room; setSize(w, jmax(room, lay(w))); }
void ExportPage::again(){ if (room_ > 0) fit(getWidth(), room_); lay(getWidth()); repaint(); }
int ExportPage::lay(int width){
  const int m = 14, gap = 14; const bool two = width >= 600; int x = m, w = two ? (width - 3 * m) / 2 : width - 2 * m, y = 10;   // (a phone on its side: the button beside the choices)
  auto row = [&](Rectangle<int>& cap){ cap = { x, y, w, 16 }; y += 21; const Rectangle<int> r(x, y, w, 44); y += 44 + gap; return r; };
  what.setBounds(row(capWhat_));
  if (bars.isVisible()) bars.setBounds(row(capBars_)); else capBars_ = {};
  { auto r = row(capFiles_); const int bw = (w - 16) / 3; mix.setBounds(r.removeFromLeft(bw)); r.removeFromLeft(8); rings.setBounds(r.removeFromLeft(bw)); r.removeFromLeft(8); midi.setBounds(r); }
  if (end.isVisible()) end.setBounds(row(capEnd_)); else capEnd_ = {};
  const int left = y; if (two){ x += w + m; y = 10; }
  line_ = { x, y, w, 22 }; y += 22 + (way.isEmpty() ? 12 : 2); if (way.isNotEmpty()){ way_ = { x, y, w, 38 }; y += 38 + 8; }
  go.setBounds(x, y, w, 96); y += 96 + 12;
  if (share.isVisible()){ share.setBounds(x, y, w, 52); y += 52 + 6; }
  note_ = { x, y, w, 40 }; y += 40 + 6;
  return jmax(left, y);
}
void ExportPage::paint(Graphics& g){
  const auto& t = eui::theme(); g.fillAll(look::panel);
  auto cap = [&](const char* s, Rectangle<int> r){ if (r.isEmpty()) return; g.setColour(look::text2); g.setFont(t.mono(12, 600)); eui::spaced(g, s, r.toFloat(), Justification::centredLeft, 1.4f); };
  cap("WHAT", capWhat_); cap("BARS", capBars_); cap("FILES", capFiles_); cap("END", capEnd_);
  g.setColour(look::text2); g.setFont(t.ui(14, 600)); g.drawFittedText(line, line_, Justification::centred, 1, 0.8f);
  if (way.isNotEmpty()){ g.setFont(t.ui(13.5f, 500)); g.drawFittedText(way, way_, Justification::centredTop, 2, 0.9f); }
  g.setColour(bad ? look::red : look::text2); g.setFont(t.ui(13.5f, 500)); g.drawFittedText(shown_, note_, Justification::centredTop, 2, 0.9f);
}

namespace {
struct ExportScroll : public Component {
  ExportScroll(){ addAndMakeVisible(view_); view_.setViewedComponent(&page_, false); view_.setScrollBarsShown(true, false); view_.setScrollBarThickness(6); }
  void resized() override { view_.setBounds(getLocalBounds()); page_.fit(getWidth(), getHeight()); }
  void paint(Graphics& g) override { g.fillAll(look::panel); }
  ExportPage page_; Viewport view_;
};
}  // namespace
std::unique_ptr<Component> makeExport(){ return std::make_unique<ExportScroll>(); }
void showExport(Component* over){
  if (!over) for (int i = 0; i < TopLevelWindow::getNumTopLevelWindows(); i++) if (auto* w = dynamic_cast<DocumentWindow*>(TopLevelWindow::getTopLevelWindow(i)); w && !dynamic_cast<DialogWindow*>(w)) over = w;   // (Patterns is in a box of its own)
  auto* p = makeExport().release(); const int W = over ? over->getWidth() : 420, H = over ? over->getHeight() : 700;
  p->setSize(jmin(W > H && H < 600 ? 720 : 420, W - 20), jmin(600, H - 40));
  DialogWindow::LaunchOptions o; o.content.setOwned(p); o.dialogTitle = "Export"; o.dialogBackgroundColour = look::panel;
  o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = false; o.resizable = false; o.componentToCentreAround = over;
  o.launchAsync();
}
