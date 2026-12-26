#include "Look.h"
#include "Theme.h"
#include "BinaryData.h"

namespace look {
static juce::Typeface::Ptr face(const void* data, size_t n){ return juce::Typeface::createSystemTypefaceFor(data, n); }

// JUCE's own page of audio settings has lists of its own (all the others are Lists.h's): lines as high as a key there too, in as many columns as it takes
struct KeyHigh : juce::LookAndFeel_V4 {
  static constexpr int ROW = 44;
  using juce::LookAndFeel_V4::LookAndFeel_V4;
  juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label&) override {
    const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect(box.getScreenBounds()); const int high = d ? d->userArea.getIntersection(d->safeAreaInsets.subtractedFrom(d->totalArea)).getHeight() : 640, rows = juce::jmax(3, (high - 32) / ROW);
    return juce::PopupMenu::Options().withTargetComponent(&box).withMinimumWidth(box.getWidth()).withStandardItemHeight(ROW).withMinimumNumColumns(juce::jlimit(1, 5, (box.getNumItems() + rows - 1) / rows));   // (JUCE keeps 24 free, and its frame is 4)
  }
  // only as wide as its words and the tick, or two columns don't fit on a phone
  void getIdealPopupMenuItemSize(const juce::String& text, bool line, int high, int& w, int& h) override {
    juce::LookAndFeel_V4::getIdealPopupMenuItemSize(text, line, high, w, h); if (!line && high > 0) w = juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + juce::roundToInt((float)high / 1.3f) + 18;
  }
};

// popups, call-outs, dialogs and scrollbars in Graphite
struct GraphiteLnF : KeyHigh {
  GraphiteLnF() : KeyHigh(juce::LookAndFeel_V4::ColourScheme(
      0xff0B0C0E, 0xff15161A, 0xff15161A, 0xff2C2E33, 0xffE9EAEC, 0xff3B3E44, 0xffFFFFFF, 0xff3B3E44, 0xffE9EAEC)){
    setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xff3A3D43));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff3B3E44));
    setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff15161A));
    setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff2C2E33));
  }
  // A version of our fonts that we don't have: JUCE makes a list's heading bolder. Android has nothing to put in its place, and a heading of two words
  // (a hold on a slot called "Dark breaks") ended Euclid. The nearest we have, always
  juce::Typeface::Ptr getTypefaceForFont(const juce::Font& f) override {
    const auto n = f.getTypefaceName();
    if (n.startsWith("IBM Plex")) return eui::theme().mono(15, f.isBold() ? 600 : 500).getTypefacePtr();
    if (!n.startsWith("Inter")) if (auto t = juce::LookAndFeel_V4::getTypefaceForFont(f)) return t;
    return eui::theme().ui(15, f.isBold() ? 800 : 500).getTypefacePtr();
  }
  juce::Font getPopupMenuFont() override { return eui::theme().ui(15, 600); }
  juce::Font getTextButtonFont(juce::TextButton&, int h) override { return eui::theme().mono(juce::jmin(14.f, h * 0.45f), 600); }
  juce::Font getLabelFont(juce::Label& l) override { return eui::theme().ui(juce::jmin(15.f, l.getFont().getHeight()), 500); }
  juce::Font getAlertWindowTitleFont() override { return eui::theme().ui(17, 800); }
  juce::Font getAlertWindowMessageFont() override { return eui::theme().ui(14, 500); }
  juce::Font getAlertWindowFont() override { return eui::theme().ui(14, 500); }
  void drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&) override {
    g.setColour(juce::Colour(0xff0B0C0E)); g.fillPath(path);
    g.setColour(juce::Colour(0xff2C2E33)); g.strokePath(path, juce::PathStrokeType(1.5f));
  }
};

void setGraphite(bool on){
  static bool set = false;
  if (on == graphite && (on || bg == Colour(0xff0A0B0A)) && set) return;
  set = true;
  graphite = on;
  if (on){
    bg = Colour(0xff07080A); panel = Colour(0xff07080A); card = Colour(0xff15161A); card2 = Colour(0xff191A1E); raised = Colour(0xff1C1E22);
    sel = Colour(0xff26282D); line = Colour(0xff24262B); line2 = Colour(0xff3A3D43); text = Colour(0xffE9EAEC); text2 = Colour(0xffC9CCD1);
    dim = Colour(0xff8B9097); dim2 = Colour(0xff555A61); accent = Colour(0xffE9EAEC); red = Colour(0xffFF5D7D); orange = Colour(0xffFF9F2E);
    blue = Colour(0xff5C8DFF); cyan = Colour(0xff78DCFF);
  } else {
    bg = Colour(0xff0A0B0A); panel = Colour(0xff0D0E0D); card = Colour(0xff101110); card2 = Colour(0xff121412); raised = Colour(0xff161816);
    sel = Colour(0xff1E211E); line = Colour(0xff252725); line2 = Colour(0xff3A3D3A); text = Colour(0xffE4E7E4); text2 = Colour(0xffC4C8C4);
    dim = Colour(0xff8A8F8A); dim2 = Colour(0xff555955); accent = Colour(0xff86EB98); red = Colour(0xffEF6B6B); orange = Colour(0xffF29A5B);
    blue = Colour(0xff7FA6F5); cyan = Colour(0xff67D4E8);
  }
  static GraphiteLnF lnf; static KeyHigh classic;
  juce::LookAndFeel::setDefaultLookAndFeel(on ? &lnf : &classic);
}
Colour ring(int i){
  if (graphite) return eui::theme().ring(i);
  static const juce::uint32 c[8] = { 0xff86EB98, 0xffF2C14E, 0xffB49CF2, 0xffF48FB1, 0xff67D4E8, 0xffF29A5B, 0xffEF6B6B, 0xffD9D2C3 };
  return Colour(c[((i % 8) + 8) % 8]);
}
juce::Font mono(float h, bool bold){
  if (graphite) return eui::theme().mono(h, bold ? 600 : 500);
  static juce::Typeface::Ptr reg = face(BinaryData::SpaceMonoRegular_ttf, BinaryData::SpaceMonoRegular_ttfSize);
  static juce::Typeface::Ptr bld = face(BinaryData::SpaceMonoBold_ttf, BinaryData::SpaceMonoBold_ttfSize);
  return juce::Font(juce::FontOptions(bold ? bld : reg).withHeight(h * 1.32f));   // Space Mono's em is small for its line
}
juce::Font display(float h){
  if (graphite) return eui::theme().ui(h * 0.72f, 800);
  static juce::Typeface::Ptr t = face(BinaryData::BebasNeueRegular_ttf, BinaryData::BebasNeueRegular_ttfSize);
  return juce::Font(juce::FontOptions(t).withHeight(h * 1.2f));
}
juce::Font words(float h, bool bold){ return graphite ? eui::theme().ui(h * 1.05f, bold ? 800 : 500) : mono(h, bold); }
void backdrop(juce::Graphics& g, juce::Rectangle<int> r){
  g.setColour(bg); g.fillRect(r);
  if (graphite) return;
  g.setColour(juce::Colours::white.withAlpha(0.028f));
  for (int x = r.getX(); x < r.getRight(); x += 44) g.fillRect(x, r.getY(), 1, r.getHeight());
  for (int y = r.getY(); y < r.getBottom(); y += 44) g.fillRect(r.getX(), y, r.getWidth(), 1);
}
void caption(juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, Colour c){
  if (graphite){ g.setColour(c); g.setFont(eui::theme().mono(9.5f, 600)); eui::spaced(g, s.toUpperCase(), r.toFloat(), juce::Justification::centredLeft, 1.5f); return; }
  g.setColour(c); g.setFont(mono(10)); g.drawText(s.toUpperCase(), r, juce::Justification::centredLeft, true);
}
}  // namespace look
