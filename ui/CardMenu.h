// The card menu, shared by the app, the plugin and (in its own code) the web: every editor is a card. A folded card
// shows its name, its main value and a meter; tap it and it opens where it sits while the others fold, so the way
// in to anything is one tap and the way out is one more. The wheel over a folded card nudges its main value.
//
// Laid out as a column (an accordion: the open card takes what the folded rows leave; the sizes glide, a critically
// damped spring, so nothing jumps) or as tiles over the page (a narrow dock: the iPad's and Bitwig's right-hand side,
// the phone's sheet).
#pragma once
#include <JuceHeader.h>
#include <functional>
#include <vector>

namespace eui {

class CardMenu : public juce::Component, private juce::Timer {
public:
  struct Card {
    juce::String name;                                  // RHYTHM, NOTES, ... (drawn in capitals)
    juce::String group;                                 // RING or MASTER: a thin rule goes between the groups
    juce::Component* page = nullptr;                    // what the card holds when open (the menu shows and places it)
    std::function<juce::String()> value;                // the folded card's main value
    std::function<float()> meter;                       // 0..1 along its foot, or < 0 for none
    std::function<juce::Colour()> colour;               // its mark: the ring's colour, or white for the master
    std::function<void(int)> nudge;                     // the wheel over the folded card: +1 / -1 (optional)
  };

  CardMenu();
  ~CardMenu() override;

  std::vector<Card> cards;
  int rowHeight = 40, gap = 4;
  // Tiles: for a narrow dock. The folded cards sit as tiles above the open card's page, one row per group (the
  // ring's four, then the master's four), each with its value and meter; the open card's tile is lit. A column
  // (the default) is the accordion: the open card opens where it sits.
  bool tiles = false;
  int tileHeight = 42;
  std::function<void(int)> onOpen;                      // a card opened by a tap (its index), or -1 all folded

  void setOpen(int k, bool animate = true);             // -1 folds them all
  int openIndex() const { return open_; }
  void refresh();                                       // the values may have changed: repaint the folded rows
  void settle();                                        // jump to the end of any glide (snapshots)
  void bump();                                          // tiles: the open page slides in again (its contents changed: another ring)

  juce::Rectangle<int> rowArea(int k) const;            // a card's row (folded, or the open card's header), or its tile
  juce::Rectangle<int> tilesArea() const;               // tiles: all of them

  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  bool keyPressed(const juce::KeyPress&) override;

private:
  int open_ = 0, hover_ = -1, tileWas_ = -1;
  std::vector<float> h_, v_;                            // each card's height now, and how fast it is changing
  std::vector<juce::String> shown_;                     // the values last painted
  // tiles' motion: the lit tile glides to the open one; a value that changes rolls over (the old one up and out, the
  // new one in from below); the meters ease to their values
  juce::Rectangle<float> lit_;
  bool litSet_ = false;
  std::vector<juce::String> was_;                       // the value rolling out
  std::vector<double> rolled_;                          // when it started rolling (ms), < 0 when still
  std::vector<float> meter_, meterTo_;                  // each meter as drawn, and where it's going
  juce::Rectangle<int> pageArea() const;
  bool tilesMoving() const;
  void glide();                                         // start the timer if something has to move
  double last_ = 0;
  float wheel_ = 0;
  std::vector<float> targets() const;
  void place();
  int at(juce::Point<int>) const;
  void timerCallback() override;
};

}  // namespace eui
