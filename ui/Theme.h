// The new screen's look (Graphite): Orbit's rings on black screens, Object's knobs, keys and pads on a dark body.
// Shared by the app and the plugin: each embeds ui/fonts/*.ttf in its BinaryData.
#pragma once
#include <JuceHeader.h>

namespace eui {
using juce::Colour;

// nobody sees the screens and nothing moves on them: what's drawn frame by frame waits (the app sets it while its sound rests; message thread)
inline bool asleep = false;
// nobody touches it, and it's silent: what goes on by itself on a screen (the light round the triangle) comes to a stand first
inline bool calm = false;

struct Theme {
  Colour body{ 0xff1A1B1E }, screen{ 0xff07080A }, bezel{ 0xff0D0E10 }, bezelLine{ 0xff2C2E33 };
  Colour key{ 0xff2C2E33 }, keyHi{ 0xff3B3E44 }, keyEdge{ 0xff0B0C0E }, keyLine{ 0xff3A3D43 };
  Colour pad{ 0xff0F1012 }, padEdge{ 0xff040405 };
  Colour text{ 0xffE6E8EB }, quiet{ 0xff9298A1 }, print{ 0xffC9CCD1 };
  Colour sText{ 0xffE9EAEC }, sQuiet{ 0xff8B9097 }, sLine{ 0xff24262B }, sRaised{ 0xff15161A }, sTrack{ 0xff2A2F39 };
  Colour accent{ 0xffFF5A36 };
  // the rings' colours, and the knobs' caps (with the pointer's colour on each)
  Colour ring(int i) const {
    static const juce::uint32 c[8] = { 0xff78DCFF, 0xffB79CFF, 0xffFF5D7D, 0xffFF9F2E, 0xff43E09B, 0xffFFE15A, 0xff5C8DFF, 0xffE8E2D0 };
    return Colour(c[((i % 8) + 8) % 8]);
  }
  Colour knob(int i) const { static const juce::uint32 c[4] = { 0xffFF5A36, 0xff2F6BFF, 0xffF5C400, 0xffECEDEF }; return Colour(c[((i % 4) + 4) % 4]); }
  Colour knobInk(int i) const { return (i % 4) >= 2 ? Colour(0xff1C1D20) : Colour(0xffFFFFFF); }
  // type, as on the studio's site: Inter Tight Black for names and big numbers (weight 800 and up), Inter for words
  // (500, 600, 700), IBM Plex Mono for chords and readouts on the screens (400, 500, 600)
  juce::Font ui(float h, int weight = 600) const;
  juce::Font mono(float h, int weight = 500) const;
};
const Theme& theme();

// letter-spaced capitals, as printed on hardware
void spaced(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, juce::Justification j, float tracking);

}  // namespace eui
