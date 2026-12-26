// The Wave view: the glass shows the selected ring's sound instead of the rings (SOUND's controls showing, the small picture
// over MORE is the way in and out). eui::ScopeView draws it and knows the fingers; the sounds are worked out on sounds::Lab's
// thread; what's here is what a finger does to the ring (App's preview: heard at once, one undo step when it's let go, none
// if it's taken away) and SAVE, which keeps the sound among your eight.
#pragma once
#include "Sounds.h"
#include "ScopeView.h"
#include "KeyRows.h"
#include "Screen.h"

class WaveView : public juce::Component {
public:
  WaveView();
  std::function<void()> onHear;                      // stopped: the ring once, as it is now
  std::function<void(rows::Tiles)> onList;           // which of your eight to replace
  std::function<void()> onBegin;                     // a drag begins: whatever the keys have in hand goes back first
  void watch(bool door, bool open);                  // each frame: is its small picture in sight, is the view
  void small(juce::Graphics& g, juce::Rectangle<float> a, juce::Colour ink) const;   // the sound, small
  std::function<void()> onSmall;                     // ... and it's changed
  void renamed(){ words(); }                         // your own sounds changed: is this one of them, and called what?
  void cancel(){ scope.cancel(); }                   // a finger's drag: as it was
  void saveAs(const juce::String& name, int k = -1); // keep it (k: in place of that one; none: the first free place, or it asks)
  juce::String called() const;                       // its name: the saved one's, or one made from what it is
  void leave(int foot, int left){ auto& o = scope.opened; if (o.foot != foot || o.left != left){ o.foot = foot; o.left = left; scope.show(); } }   // room for the Screen's M and S: this much at the foot, or (left > 0) only the foot's left end
  bool ready() const { return lab_.idle() && !waiting_; }   // (tests, snapshots)
  void paint(juce::Graphics&) override;
  void resized() override;
  eui::ScopeView scope;
  HwKey save{ "SAVE" };
  struct Name : public juce::Component {             // what it's called; tapped, another name
    juce::String text; bool kept = false; std::function<void()> onClick;
    void paint(juce::Graphics&) override; void mouseUp(const juce::MouseEvent& e) override { if (onClick && e.getDistanceFromDragStart() < 12 && getLocalBounds().contains(e.getPosition())) onClick(); }
  } name;
  sounds::Lab& lab(){ return lab_; }
private:
  sounds::Lab lab_;
  euclid::RingSound now_; int ring_ = -1; juce::uint32 of_ = 0; bool synth_ = false, open_ = false, waiting_ = false;
  int note_ = 48; double heardAt_ = 48; juce::String noteOf_; double at_ = 0.054; std::shared_ptr<const sounds::Note> seen_; std::shared_ptr<const euclid::UserDataStore> files_;
  euclid::SynthSettings asked_; int askedNote_ = -1; euclid::SynthSettings nearOf_; double nearAt_ = -1; int nearNote_ = -1; euclid::SynthSettings lenOf_; int lenNote_ = -1;
  std::array<float, eui::ScopeView::TURN> door_{}; const void* sampleOf_ = nullptr;
  juce::uint32 try_ = 0; bool trying_ = false, changed_ = false, pulling_ = false; euclid::RingSound from_; double endTo_ = -1; juce::uint32 heard_ = 0, moved_ = 0;
  bool begin();                                      // the ring, to try things on
  bool still() const;                                // ... and it's still ours
  void put(std::function<void(euclid::RingSound&)> f);
  void ask(); void take(); void moment(double t); void hear(bool now); void nearBy(); void howLong();
  void doSave(); void words();
};
