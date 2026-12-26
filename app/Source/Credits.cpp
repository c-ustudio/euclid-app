// About: which Euclid this is, and whose work is in it, with their licences (Resources/credits.txt: "# " starts a part).
// The only place the engines' own names are written
#include "Panels.h"
#include "Phone.h"
#include "Screen.h"
#include <BinaryData.h>

using namespace juce;

namespace {
class AboutText : public Component {
public:
  AboutText(){
    int n = 0; const char* d = BinaryData::getNamedResource("credits_txt", n); const auto lines = StringArray::fromLines(d ? String::fromUTF8(d, n) : String());
    for (auto& l : lines) if (l.trim().isNotEmpty()) text_.push_back({ l.startsWith("# ") ? l.substring(2) : l, l.startsWith("# ") });
  }
  int lay(int width){                                 // how high it all is, that wide
    const auto& t = eui::theme(); laid_.clear(); float y = 4; const float w = (float)width - 8;
    for (auto& [s, head] : text_){
      AttributedString a; a.setJustification(Justification::topLeft); a.setWordWrap(AttributedString::byWord); a.setLineSpacing(2);
      a.append(s, head ? t.ui(15, 800) : t.ui(12.5f, 500), head ? t.text : t.sText.withAlpha(0.85f));
      TextLayout l; l.createLayout(a, w); if (head) y += 14;
      const float h = l.getHeight(); laid_.push_back({ y, h, std::move(l) }); y += h + (head ? 5.f : 7.f);
    }
    return (int)y + 12;
  }
  void paint(Graphics& g) override {                  // (only what's in sight: it's long)
    const auto c = g.getClipBounds().toFloat();
    for (auto& p : laid_) if (p.y < c.getBottom() && p.y + p.h > c.getY()) p.l.draw(g, Rectangle<float>(4, p.y, (float)getWidth() - 8, p.h + 2));
  }
private:
  struct Laid { float y, h; TextLayout l; };
  std::vector<std::pair<String, bool>> text_; std::vector<Laid> laid_;
};
// a line that opens a page of ours in the browser. The address stands there, for a phone without one too
class WebLine : public Component {
public:
  WebLine(const String& says, const String& address) : page_(address) { setName(says); }
  void paint(Graphics& g) override {
    const auto& t = eui::theme(); auto r = getLocalBounds(); if (down_){ g.setColour(t.text.withAlpha(0.08f)); g.fillRoundedRectangle(r.toFloat(), 6); }
    g.setColour(t.print.withAlpha(0.35f)); g.fillRect(r.removeFromTop(1)); r.reduce(4, 0);   // (a line over each; the page draws the last one)
    { const auto a = r.removeFromRight(12).withSizeKeepingCentre(9, 9).toFloat(); Path p; p.startNewSubPath(a.getBottomLeft()); p.lineTo(a.getTopRight()); p.startNewSubPath(a.getX() + 2, a.getY()); p.lineTo(a.getTopRight()); p.lineTo(a.getRight(), a.getBottom() - 2); g.setColour(t.text); g.strokePath(p, PathStrokeType(1.5f)); }   // (out of Euclid)
    { const auto f = t.ui(13, 700); g.setFont(f); g.drawText(getName(), r.removeFromLeft((int)std::ceil(GlyphArrangement::getStringWidth(f, getName())) + 8), Justification::centredLeft); } r.removeFromRight(8);
    g.setColour(t.print); g.setFont(t.ui(12.5f, 500)); g.drawText(page_.fromFirstOccurrenceOf("://", false, false), r, Justification::centredRight);
  }
  void mouseDown(const MouseEvent&) override { down_ = true; repaint(); }
  void mouseUp(const MouseEvent& e) override { down_ = false; repaint(); if (getLocalBounds().contains(e.getPosition())) phone::openPage(page_); }
private:
  String page_; bool down_ = false;
};
class AboutPage : public Component {
public:
  AboutPage(){ addAndMakeVisible(studio_); addAndMakeVisible(privacy_); addAndMakeVisible(source_); addAndMakeVisible(view_); view_.setViewedComponent(&text_, false); view_.setScrollBarsShown(true, false); view_.setScrollBarThickness(6); }
  void resized() override { auto r = getLocalBounds().reduced(12, 0); r.removeFromTop(58); studio_.setBounds(r.removeFromTop(44)); privacy_.setBounds(r.removeFromTop(44)); source_.setBounds(r.removeFromTop(44)); r.removeFromTop(4); r.removeFromBottom(8); view_.setBounds(r); const int w = r.getWidth() - 8; text_.setSize(w, text_.lay(w)); }
  void paint(Graphics& g) override {
    const auto& t = eui::theme(); auto r = getLocalBounds().reduced(16, 10).removeFromTop(44);
    g.setColour(t.text); g.setFont(t.ui(20, 800)); g.drawText("Euclid " + JUCEApplication::getInstance()->getApplicationVersion(), r.removeFromTop(24), Justification::centredLeft);
    g.setColour(t.print); g.setFont(t.ui(12.5f, 500)); g.drawText("Credits and licences", r, Justification::centredLeft);
    g.setColour(t.print.withAlpha(0.35f)); g.fillRect(source_.getX(), source_.getBottom(), source_.getWidth(), 1);
  }
private:
  WebLine studio_{ "COLLECTIVE UNCONSCIOUS", "https://c-u.studio" }, privacy_{ "PRIVACY", "https://c-u.studio/tools/euclid/privacy" }, source_{ "SOURCE CODE", "https://github.com/c-ustudio/euclid-app" }; AboutText text_; Viewport view_;
};
}  // namespace

std::unique_ptr<Component> makeAbout(){ return std::make_unique<AboutPage>(); }
void showAbout(Component* over){
  auto* p = makeAbout().release(); p->setSize(jmin(460, over->getWidth() - 20), jmin(860, over->getHeight() - 40));
  DialogWindow::LaunchOptions o; o.content.setOwned(p); o.dialogTitle = "About"; o.dialogBackgroundColour = look::panel;
  o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = false; o.resizable = false; o.componentToCentreAround = over;
  o.launchAsync();
}
