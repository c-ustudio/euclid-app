// The key is the menu. A LivingKey shows its name, a small live picture of what it does and its value, and it is also
// the way in to everything about it, without leaving the screen or the music:
//   tap               its controls take the surface (the area above the keys); again: what was there comes back
//   drag sideways     its main value changes, nothing opens
//   hold, or slide up it opens into picture tiles on the surface; slide over one to hear it, let go to keep it
//   back to the key   let go there, or without ever leaving it, and everything is as it was
//   open()            the same tiles from somewhere else on the screen: they stay, to tap (the key, or back, closes them)
// A cancelled touch (Android took it for a system gesture) is a cancel. One finger works a key; the others stay free.
//
// The key knows the gestures, the surface the tiles; what they mean is the host's (the callbacks). Nothing here waits
// for an animation: a touch lands on the tiles where they're going to be.
#pragma once
#include <JuceHeader.h>
#include <functional>
#include <optional>
#include <vector>

namespace eui {

class LivingKey;

// the area above the keys. It lies over the controls a tapped key leaves there, unseen and untouchable until a key opens
class KeySurface : public juce::Component {
public:
  KeySurface();
  struct Tile {
    juce::String name;                                // (none: the picture says it all)
    std::function<void(juce::Graphics&, juce::Rectangle<float> area, juce::Colour ink)> picture;   // real values, drawn in ink
    bool empty = false;                               // a place with nothing in it: a finger there is on nothing
  };
  static constexpr int SIDE = -2, OUT = -3; static constexpr float SIDE_W = 58;
  juce::String side, hint;                            // a place beside the tiles, to slide onto: it brings others (none: there isn't one); what's said over empty ones
  juce::Rectangle<float> sideRect() const;
  juce::Rectangle<float> outRect() const;             // REMOVE, under that place once a finger has rested on a tile that can go (none: there isn't one)
  int held() const { return held_; }                  // ... that tile, or -1
  int columns = 4;
  const std::vector<Tile>& tiles() const { return tiles_; }
  bool isOpen() const { return open_; }
  LivingKey* owner() const { return key_; }
  int lit() const { return lit_; }                    // the tile under the finger, or -1
  juce::Rectangle<float> tileRect(int k) const;       // where a tile is (going to be), in the surface's own space
  int tileAt(juce::Point<float> p) const;             // the tile a sliding finger is on: the gaps belong to the nearest. SIDE: the place beside them; OUT: REMOVE
  void settle();                                      // at the end of any motion (snapshots, tests)
  void frame();                                       // one step of the motion (its vblank; tests)

  void paint(juce::Graphics&) override;
  void resized() override { if (lit_ >= 0) glide_ = tileRect(lit_); }
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;

private:
  friend class LivingKey;
  void open(LivingKey& k, std::vector<Tile> t, int current);
  void close();
  void light(int k);
  void setTiles(std::vector<Tile> t, int current);    // while open: the same tiles, drawn again from new values
  LivingKey* key_ = nullptr;
  std::vector<Tile> tiles_;
  int current_ = -1, lit_ = -1, held_ = -1; bool side_ = false, out_ = false;
  bool open_ = false;
  float p_ = 0, glow_ = 0; juce::Rectangle<float> glide_;   // how far open; the light: how bright, and where it is now
  juce::Colour colour_; float from_ = 0;              // the key's colour, and its centre (the tiles grow out of it)
  double last_ = 0;
  bool moving() const;
  juce::VBlankAttachment vblank_;
};

class LivingKey : public juce::Component, private juce::Timer {
public:
  explicit LivingKey(KeySurface& s);
  ~LivingKey() override;

  static constexpr int HOLD_MS = 190;                 // held this long, it opens
  static constexpr int REST_MS = 600, PASS_MS = 150;  // a finger this long on a tile that can go: REMOVE is there; and this long on the place over it, on its way there, means that place
  static constexpr float UP_PX = 14, SIDE_PX = 10, STEP_PX = 12;   // slid up this far, it opens; sideways, it changes, a step each STEP_PX

  // ----- what it shows -----
  juce::String name;
  juce::Colour colour;                                // its ring's
  std::function<void(juce::Graphics&, juce::Rectangle<float> area, juce::Colour ink)> picture;
  void setValue(const juce::String& v);               // a new value rolls over the old one (CardMenu's motion)
  const juce::String& value() const { return value_; }
  void setActive(bool a){ if (a != active_){ active_ = a; repaint(); } }   // its controls are the ones on the surface
  bool isActive() const { return active_; }
  int columns = 4;                                    // its tiles, side by side
  float stepPx = STEP_PX;                             // sideways: how far a step is (few steps, each a big one: further)
  bool opens = true, slides = true;                   // it opens into tiles, it drags sideways; and it says so: a mark over its name (hold it, or slide up), and at its picture's sides

  // ----- what its gestures do -----
  std::function<void()> onTap;
  std::function<void()> onNudgeStart;                 // a sideways drag begins ...
  std::function<void(int steps)> onNudge;             // ... each step of it, + to the right ...
  std::function<void(bool keep)> onNudgeEnd;          // ... and it's let go (keep), or cancelled
  std::function<std::vector<KeySurface::Tile>()> tiles;   // what it opens into, asked as it opens
  std::function<int()> current;                       // which of them is on now (-1: none)
  std::function<void(int k)> onHear;                  // the finger is on tile k: hear it. -1: off the tiles, as it was
  std::function<void(int k)> onKeep;                  // let go on tile k
  juce::String side, hint;                            // a place beside its tiles (KeySurface), and ...
  std::function<void()> onSide;                       // ... the finger slid onto it: other tiles (asked for again after this)
  bool removes = false;                               // its tiles are your own things: rested on, one can be slid to REMOVE (or, left open: held, then REMOVE tapped)
  std::function<void(int k)> onRemove;                // ... and let go there. The tiles stay, to see it gone
  std::function<void()> onTick;                       // a light tick for the finger: the key opened, a new tile

  // ----- the menu, from outside -----
  bool isOpen() const { return surface_.isOpen() && surface_.owner() == this; }
  bool inHand() const { return hand_ != Hand::None; }   // a finger is on it, or on one of its tiles
  bool sliding() const { return hand_ == Hand::Slide || hand_ == Hand::Tile; }   // ... over the tiles
  bool nudging() const { return hand_ == Hand::Nudge; }                          // ... sideways
  void open();                                        // its tiles, to tap
  void cancel();                                      // let go of everything: as it was, the tiles closed
  void drop();                                        // the same, but what's heard is no longer ours to put back
  void redraw();                                      // the tiles again, from new values
  void poll();                                        // held long enough? (its timer asks; once its tiles are open, their frames do)
  static void cancelTouch(int index = -1);            // the system took this finger away (-1: all of them)

  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;

private:
  friend class KeySurface;
  enum class Hand { None, Down, Nudge, Slide, Tile };   // Tile: a finger on the open tiles themselves
  KeySurface& surface_;
  Hand hand_ = Hand::None;
  std::optional<juce::MouseInputSource> finger_;      // the one finger it follows
  bool wasOpen_ = false, active_ = false;
  juce::Point<float> at0_; float x0_ = 0; int steps_ = 0; double downAt_ = 0, litAt_ = 0, sideAt_ = 0;   // sideways: from where, and how many steps so far
  juce::String value_, was_; double rolled_ = -1;
  bool mine(const juce::MouseEvent& e) const { return hand_ != Hand::None && finger_ && e.source == *finger_; }
  void grow(bool slide);                              // open the tiles
  void hear(int k);
  void keep(int k);
  void turn();                                        // the other tiles
  void takeOut();                                     // let go on REMOVE
  void letGo();                                       // no finger any more
  void timerCallback() override;
  void tileDown(const juce::MouseEvent&);
  void tileDrag(const juce::MouseEvent&);
  void tileUp(const juce::MouseEvent&);
};

}  // namespace eui
