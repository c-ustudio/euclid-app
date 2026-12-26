// Euclid's look: the web app's colours and type (Space Mono, Bebas Neue), and the flat controls they use.
// With the new screen on (setGraphite), the same names take Graphite's colours and type (ui/Theme.h), and the
// controls (Widgets.cpp) draw themselves as the new screen's: every page follows without being rewritten.
#pragma once
#include <JuceHeader.h>

namespace look {
using juce::Colour;
inline Colour bg{ 0xff0A0B0A }, panel{ 0xff0D0E0D }, card{ 0xff101110 }, card2{ 0xff121412 }, raised{ 0xff161816 },
  sel{ 0xff1E211E }, line{ 0xff252725 }, line2{ 0xff3A3D3A }, text{ 0xffE4E7E4 }, text2{ 0xffC4C8C4 }, dim{ 0xff8A8F8A },
  dim2{ 0xff555955 }, accent{ 0xff86EB98 }, red{ 0xffEF6B6B }, orange{ 0xffF29A5B }, blue{ 0xff7FA6F5 }, cyan{ 0xff67D4E8 };
inline bool graphite = false;
void setGraphite(bool on);
// a control left in the default colour (either look's accent, or white), rather than given its own
inline bool isDefault(Colour c){ return c == accent || c == Colour(0xff86EB98) || c == Colour(0xffE9EAEC) || c == text; }                       // the new screen's look everywhere (pages, menus, dialogs), or the classic
// the rings' colours (--t0..--t7; Graphite's own with it on)
Colour ring(int i);
juce::Font mono(float h, bool bold = false);
juce::Font display(float h);
juce::Font words(float h, bool bold = false);    // labels in sentence case: Space Mono, or Inter with Graphite
// the faint 44 px grid behind everything
void backdrop(juce::Graphics& g, juce::Rectangle<int> r);
// a small label in capitals, as the panels' headings
void caption(juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, Colour c = dim);
}  // namespace look
