#include "Theme.h"
#include "BinaryData.h"

namespace eui {

static juce::Typeface::Ptr face(const void* d, int n){ return juce::Typeface::createSystemTypefaceFor(d, (size_t)n); }

juce::Font Theme::ui(float h, int weight) const {
  static juce::Typeface::Ptr m = face(BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize);
  static juce::Typeface::Ptr s = face(BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
  static juce::Typeface::Ptr x = face(BinaryData::InterExtraBold_ttf, BinaryData::InterExtraBold_ttfSize);
  static juce::Typeface::Ptr b = face(BinaryData::InterTightBlack_ttf, BinaryData::InterTightBlack_ttfSize);
  return juce::Font(juce::FontOptions(weight >= 800 ? b : weight >= 700 ? x : weight >= 600 ? s : m).withHeight(h * 1.16f));
}
juce::Font Theme::mono(float h, int weight) const {
  static juce::Typeface::Ptr r = face(BinaryData::IBMPlexMonoRegular_ttf, BinaryData::IBMPlexMonoRegular_ttfSize);
  static juce::Typeface::Ptr m = face(BinaryData::IBMPlexMonoMedium_ttf, BinaryData::IBMPlexMonoMedium_ttfSize);
  static juce::Typeface::Ptr s = face(BinaryData::IBMPlexMonoSemiBold_ttf, BinaryData::IBMPlexMonoSemiBold_ttfSize);
  return juce::Font(juce::FontOptions(weight >= 600 ? s : weight >= 500 ? m : r).withHeight(h * 1.3f));
}
const Theme& theme(){ static Theme t; return t; }

void spaced(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, juce::Justification j, float tracking){
  juce::Font f = g.getCurrentFont();
  float w = 0; std::vector<float> adv;
  auto measure = [&]{ w = 0; adv.clear(); for (auto ch : s){ const float a = juce::GlyphArrangement::getStringWidth(f, juce::String::charToString(ch)); adv.push_back(a); w += a + tracking; } if (!adv.empty()) w -= tracking; };
  measure();
  if (w > r.getWidth() && s.length() > 1){   // too wide: closer, then smaller
    tracking = juce::jmax(0.f, tracking - (w - r.getWidth()) / (float)(s.length() - 1)); measure();
    if (w > r.getWidth()){ f = f.withHeight(f.getHeight() * juce::jmax(0.6f, r.getWidth() / w)); g.setFont(f); measure(); }
  }
  float x = j.testFlags(juce::Justification::horizontallyCentred) ? r.getCentreX() - w / 2 : j.testFlags(juce::Justification::right) ? r.getRight() - w : r.getX();
  const float y = r.getCentreY();
  int k = 0;
  for (auto ch : s){
    g.drawText(juce::String::charToString(ch), juce::Rectangle<float>(x, y - r.getHeight() / 2, adv[(size_t)k] + 2, r.getHeight()), juce::Justification::centredLeft, false);
    x += adv[(size_t)k++] + tracking;
  }
}

}  // namespace eui
