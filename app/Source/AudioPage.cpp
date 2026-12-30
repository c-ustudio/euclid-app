// MENU, Audio settings: where the sound goes, how long its buffer is there, and how often it ran dry. Plain words, and what's chosen is heard at once.
// JUCE's own page was here: lists of samples and hertz, and ways out that are for phone calls
#include "Panels.h"
#include "Phone.h"

using namespace juce;

AudioPage::AudioPage(){
  for (auto* c : std::initializer_list<Component*>{ &room, &zero }) addAndMakeVisible(c);
  room.fontSize = 13.5f; zero.fontSize = 13;
  room.current = (int)App::get().room();
  room.onChange = [this](int i){ App::get().setRoom((Room)i); tick(); };
  zero.onClick = [this]{ App::get().clearDropouts(); tick(); };
  startTimerHz(4); tick();
}
void AudioPage::rebuild(){
  ways.clear(); keys.clear();
  auto add = [this](const String& key, const String& name){
    auto b = std::make_unique<Btn>(name); b->fontSize = 13.5f; b->onClick = [this, key]{ App::get().setWayOut(key); tick(); };
    addAndMakeVisible(*b); ways.push_back(std::move(b)); keys.add(key); };
  add({}, "Automatic");
  const auto all = phone::ways(); for (const auto& w : all) add(w.key, w.name);
  if (const String k = App::get().wayOut(); k.isNotEmpty() && !keys.contains(k)) add(k, (k.contains(":") ? k.fromFirstOccurrenceOf(":", false, false) : k == "cable" ? String("Headphones, by cable") : k == "hdmi" ? String("TV or screen") : String("By cable")) + ", not here now");
}
void AudioPage::tick(){
  auto& A = App::get();
  String sig = A.wayOut() + "|"; for (const auto& w : phone::ways()) sig << w.key << ";";
  const bool other = sig != sig_; if (other){ sig_ = sig; rebuild(); }
  for (int i = 0; i < (int)ways.size(); i++) ways[(size_t)i]->setActive(keys[i] == A.wayOut());
  if (room.current != (int)A.room()){ room.current = (int)A.room(); room.repaint(); }
  const auto n = A.soundNow(); const String ms = String(n.ms) + " ms";
  const String to = n.where.isEmpty() ? String("Now: " + ms + " buffer") : "Now: " + n.where + ", " + ms + " buffer";
  const String what = A.room() == Room::Short ? "Quick under the finger. It may crackle when the phone has much to do."
                    : A.room() == Room::Long  ? "The safest. A touch is heard a little later."
                    : n.grown ? "The sound ran dry here, so it made the buffer longer by itself."
                    : "As long as this way out needs, and longer by itself if the sound runs dry.";
  const String more = n.quick ? String() : String("Bluetooth adds a delay of its own.");
  const String d = "DROPOUTS " + String(A.dropouts());
  if (other || to != now || what != about || more != extra || d != drops){ now = to; about = what; extra = more; drops = d; repaint(); if (other) again(); }
}
void AudioPage::fit(int w, int r){ room_ = r; setSize(w, jmax(r, lay(w))); }
void AudioPage::again(){ if (room_ > 0) fit(getWidth(), room_); lay(getWidth()); repaint(); }
int AudioPage::lay(int width){
  const int m = 14, gap = 16; const bool two = width >= 600; int x = m, w = two ? (width - 3 * m) / 2 : width - 2 * m, y = 10;   // (a phone on its side: two columns)
  capWay_ = { x, y, w, 16 }; y += 22;
  for (auto& b : ways){ b->setBounds(x, y, w, 46); y += 46 + 6; }
  now_ = { x, y, w, 36 }; y += 36 + (two ? 0 : gap - 6);
  const int left = y; if (two){ x += w + m; y = 10; }
  capRoom_ = { x, y, w, 16 }; y += 22;
  room.setBounds(x, y, w, 46); y += 46 + 8;
  about_ = { x, y, w, 40 }; y += 40; extra_ = { x, y, w, 20 }; y += 20 + gap;
  auto r = Rectangle<int>(x, y, w, 46); zero.setBounds(r.removeFromRight(130)); drops_ = r; y += 46 + 6;
  dry_ = { x, y, w, 38 }; y += 38 + 10;
  return jmax(left, y);
}
void AudioPage::paint(Graphics& g){
  const auto& t = eui::theme(); g.fillAll(look::panel);
  auto cap = [&](const char* s, Rectangle<int> r){ g.setColour(look::text2); g.setFont(t.mono(12, 600)); eui::spaced(g, s, r.toFloat(), Justification::centredLeft, 1.4f); };
  cap("WHERE THE SOUND GOES", capWay_); cap("BUFFER", capRoom_);
  g.setColour(look::text2); g.setFont(t.ui(13.5f, 500));
  g.drawFittedText(now, now_, Justification::topLeft, 2, 0.9f); g.drawFittedText(about, about_, Justification::topLeft, 2, 0.9f); g.drawFittedText(extra, extra_, Justification::topLeft, 1, 0.9f);
  g.drawFittedText("How often the sound ran dry since Euclid opened.", dry_, Justification::topLeft, 2, 0.9f);
  g.setColour(look::text); g.setFont(t.ui(15, 700)); g.drawFittedText(drops, drops_, Justification::centredLeft, 1, 0.8f);
}

namespace {
struct AudioScroll : public Component {
  AudioScroll(){ addAndMakeVisible(view_); view_.setViewedComponent(&page_, false); view_.setScrollBarsShown(true, false); view_.setScrollBarThickness(6); }
  void resized() override { view_.setBounds(getLocalBounds()); page_.fit(getWidth(), getHeight()); }
  void paint(Graphics& g) override { g.fillAll(look::panel); }
  AudioPage page_; Viewport view_;
};
}  // namespace
std::unique_ptr<Component> makeAudioPage(){ return std::make_unique<AudioScroll>(); }
void showAudioPage(Component* over){
  auto* p = makeAudioPage().release(); const int W = over ? over->getWidth() : 420, H = over ? over->getHeight() : 700;
  p->setSize(jmin(W > H && H < 600 ? 720 : 420, W - 20), jmin(560, H - 40));
  DialogWindow::LaunchOptions o; o.content.setOwned(p); o.dialogTitle = "Audio"; o.dialogBackgroundColour = look::panel;
  o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = false; o.resizable = false; o.componentToCentreAround = over;
  o.launchAsync();
}
