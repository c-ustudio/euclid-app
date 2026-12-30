// A block: what one ring plays in one part, as SONG and LIVE draw it: a mark for each hit, its whole turn along the block
#pragma once
#include "App.h"

// (by: the ring whose turn goes along it, itself or the one it answers; back: from the end)
// (line: what a hand's moves do there, the widest of them, -100..100 along the whole of it: core.h, motion)
struct Block { uint64_t hits = 0; int n = 0, by = 0; bool plays = false, back = false, moves = false; std::array<int8_t, 25> line{};
  bool operator==(const Block& o) const { return hits == o.hits && n == o.n && by == o.by && plays == o.plays && back == o.back && moves == o.moves && line == o.line; } };
using PartBlocks = std::array<Block, euclid::MAX_RINGS>;

namespace blocks {
struct Kept { std::array<std::shared_ptr<const euclid::Ring>, euclid::MAX_RINGS> of; PartBlocks b{}; };   // what was read before, and of which kept rings
PartBlocks of(const Engine& E, int part, Kept& before);   // (read while the engine is locked: short, nothing copied, and a kept ring only when it's another one than before)
std::vector<juce::Rectangle<float>> marks(const Block& q, juce::Rectangle<float> b);   // where its hits are on b: two steps or more to a mark where they don't fit
void drawMoves(juce::Graphics& g, const Block& q, juce::Rectangle<float> b, juce::Colour ink);   // that line, small, along its foot
juce::RectangleList<float> list(const std::vector<juce::Rectangle<float>>& m);
inline float along(juce::Rectangle<float> b, double turn){ return b.getX() + 5 + (b.getWidth() - 10) * (float)turn; }   // how far round it is, on b
juce::String letter(int part);
juce::String letters(uint32_t parts);                 // "A and C", "A, B and D"
}

// a few words side by side, one lit: tap one, or slide along them and let go. label: before them, without a frame
class Chips : public juce::Component {
public:
  Chips(juce::String name, juce::StringArray words) : words_(std::move(words)){ setName(name); setRepaintsOnMouseActivity(false); }
  juce::String label; int labelW = 0; bool again = false;   // again: a tap on the lit one counts too
  std::function<void(int)> onPick;
  int lit() const { return lit_; }
  void setLit(int k){ if (k != lit_){ lit_ = k; repaint(); } }
  int size() const { return words_.size(); }
  juce::String word(int k) const { return words_[k]; }
  void setWord(int k, const juce::String& s){ if (words_[k] != s){ words_.set(k, s); repaint(); } }
  juce::Rectangle<int> chip(int k) const;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent& e) override { at_ = under(e.position); repaint(); }
  void mouseDrag(const juce::MouseEvent& e) override;
  void mouseUp(const juce::MouseEvent& e) override;
private:
  juce::StringArray words_; int lit_ = -1, at_ = -1;
  int under(juce::Point<float> p) const;
};
