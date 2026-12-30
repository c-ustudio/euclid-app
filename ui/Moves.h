// What moves what: one thing that moves a ring (another ring's hits, an LFO, a macro ...), as the screens show it.
// Colour is who: a ring that moves another keeps its own colour, a macro its own; everything else is one green, with a small sign.
#pragma once
#include <JuceHeader.h>
#include <string>
#include "Theme.h"

namespace eui {

struct Move {
  enum Sign { Wave, Envelope, Slope, Dice, Strength, Pitch, Random, Lane, Arc, Pad, Flow, Knob, Hand };   // (Hand: what a hand did, written down: MOVES)
  int from = -1, macro = -1;             // who: a ring, or a macro (0..3); neither: a modulator
  int route = -1;                        // its place among the ring's routes (LiveRing::route); -1: DUCK (LiveRing::duck)
  Sign sign = Wave;
  juce::String who, by, what;            // "KICK", what it's times ("" for none), "LEVEL"
  std::string src, dst;                  // the same as the engine names them ("hit:0", "a.lv"; DUCK: "", "a.lv")
  float amount = 0;                      // -1..1
  bool hits = false;                     // it comes with each hit of that ring (else: it moves all the time)
  bool both = false;                     // it goes both ways from nothing, as an LFO does (else: from nothing up)
  bool mix = false;                      // it moves the mix, not the ring it's on
  juce::Colour colour() const { return from >= 0 ? theme().ring(from) : macro >= 0 ? theme().knob(macro) : sign == Hand ? juce::Colours::white : juce::Colour(0xffC9F23A); }
  juce::String all() const { return by.isEmpty() ? who : who + juce::String(juce::CharPointer_UTF8(" \xc3\x97 ")) + by; }
  juce::String words() const { return all() + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + what; }   // KICK -> LEVEL
  juce::String brief() const { return (macro >= 0 ? "M" + juce::String(macro + 1) : who) + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + what; }   // the same where there's little room (M1, as its key says)
  juce::String lands() const { return juce::String(juce::CharPointer_UTF8("\xe2\x86\x92 ")) + what; }   // -> LEVEL (on a cable: its colour and its sign say who)
  bool operator==(const Move& m) const { return from == m.from && macro == m.macro && route == m.route && sign == m.sign && who == m.who && by == m.by && what == m.what && dst == m.dst && amount == m.amount && hits == m.hits && mix == m.mix; }
  bool operator!=(const Move& m) const { return !(*this == m); }
};

}  // namespace eui
