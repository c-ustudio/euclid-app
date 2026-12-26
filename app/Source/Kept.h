// The window, painted only where something changed. Android asks JUCE for the whole window every frame, into a picture that still
// holds the last one: so what hasn't changed since is left as it is. (JUCE 8.0.4: AndroidComponentPeer keeps its buffer, and
// clears it only for a window that isn't opaque.) On a component that covers the window and is opaque itself.
#pragma once
#include <JuceHeader.h>

class Kept : public juce::CachedComponentImage {
public:
  explicit Kept(juce::Component& c) : owner_(c) { all(); }
  void paint(juce::Graphics& g) override {
    const auto clip = g.getClipBounds(), b = owner_.getLocalBounds(); auto* p = owner_.getPeer(); const juce::uint32 peer = p ? p->getUniqueID() : 0; const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (!owner_.isOpaque() || b != size_ || clip != clip_ || peer != peer_ || s != scale_) all();   // another picture, or not all of it: nothing to keep
    size_ = b; clip_ = clip; peer_ = peer; scale_ = s;
    auto now = std::move(dirty_); dirty_.clear();
    if (all_){ all_ = false; now.assign(1, b); }
    for (auto& r : now){ juce::Graphics::ScopedSaveState one(g); if (g.reduceClipRegion(r)) owner_.paintEntireComponent(g, true); }
    if (!clip.contains(b)) all();
  }
  bool invalidateAll() override { all(); return true; }
  bool invalidate(const juce::Rectangle<int>& a) override {
    auto r = a.expanded(1); if (all_ || a.isEmpty()) return true;      // (a point more: its edges fall between pixels)
    for (size_t k = 0; k < dirty_.size();) if (dirty_[k].intersects(r)){ r = r.getUnion(dirty_[k]); dirty_.erase(dirty_.begin() + (long)k); k = 0; } else k++;
    dirty_.push_back(r); return true;
  }
  void releaseResources() override { all(); }
private:
  void all(){ all_ = true; dirty_.clear(); }
  juce::Component& owner_; std::vector<juce::Rectangle<int>> dirty_; bool all_ = true;
  juce::Rectangle<int> size_, clip_; juce::uint32 peer_ = 0; float scale_ = 0;
};
