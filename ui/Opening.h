// Euclid opens: the mark (one ring, three hits: E(3,8)) opens out into the rings of the pattern that's there. The website
// does it the other way round: there the rings fold into the mark.
//
// It's a layer over the whole window. The first picture is the one Android shows while the app starts (res/drawable/
// splash_mark, the same mark in the same place at the same size), so nothing jumps. From there: the ring splits into all the
// rings, each hit slides from the nearest of the three to its own step and takes its ring's shape and colour, the middle dot
// grows into the play button, and the real screen comes up behind. About a second, and touches go through it from the start.
#pragma once
#include "RingsView.h"

namespace eui {
// the mark, as the website draws it: all its sizes are parts of the ring's radius
struct Mark {
  static constexpr float LINE = 0.1667f, HIT = 0.2125f, DOT = 0.125f;
  static constexpr float RADIUS = 62;                                                       // dp, while the app starts (splash_mark.xml has the same)
  static juce::Colour ground(){ return juce::Colour(0xff151513); }
  static juce::Colour ink(){ return juce::Colour(0xfff1efe9); }
  static float angle(int k){ return juce::MathConstants<float>::twoPi * (float)k * 3 / 8; }   // clockwise from the top: steps 0, 3 and 6 of 8
  static void draw(juce::Graphics& g, juce::Point<float> c, float R, juce::Colour col){
    g.setColour(col); g.drawEllipse(c.x - R, c.y - R, 2 * R, 2 * R, R * LINE);
    for (int k = 0; k < 3; k++) dot(g, c.getPointOnCircumference(R, angle(k)), R * HIT);
    dot(g, c, R * DOT);
  }
  static void dot(juce::Graphics& g, juce::Point<float> p, float r){ if (r > 0) g.fillEllipse(p.x - r, p.y - r, 2 * r, 2 * r); }
};

class Opening : public juce::Component {
public:
  static constexpr double LENGTH = 1.0, WAIT = 1.2, STEP = 1 / 30.0;   // s: how long it takes, the longest it waits before it goes, and the most one frame moves it on
  std::function<bool()> ready;                        // may it go? (Android: its own picture has gone and the window is the whole display)
  std::function<juce::Point<float>()> middle;         // where the start screen has the mark, in here (without it: the middle of this)
  std::function<void()> onDone;                       // it's over: the host can delete it from here

  explicit Opening(RingsView& r) : rings_(r), vblank_(this, [this](double s){ frame(s); }){ setInterceptsMouseClicks(false, false); }

  void at(double t){ t_ = t; repaint(); }              // a still of it (tests)
  void go(double dt){                                  // one frame on
    if (done_) return;
    if (const auto m = mark(); m != mid_){ mid_ = m; repaint(); }                                  // (the window moved under it: the mark stays where it is on the glass)
    if (!going_){ held_ += dt; going_ = (rings_.still().ready && (!ready || ready())) || held_ >= WAIT; return; }   // the mark holds until there are rings to open into, and nothing in front of it
    t_ += dt; repaint();
    if (t_ >= LENGTH){ done_ = true; juce::MessageManager::callAsync([w = SafePointer<Opening>(this)]{ if (w){ auto f = w->onDone; if (f) f(); } }); }
  }
  bool over() const { return done_; }

  void paint(juce::Graphics& g) override {
    const auto mid = mark();
    const float u = (float)t_;
    const auto S = rings_.still(); const auto glass = getLocalArea(&rings_, rings_.getLocalBounds()).toFloat();
    if (u <= 0 || S.rings.empty() || !rings_.isVisible()){
      g.fillAll(Mark::ground().withAlpha(1 - ramp(u, 0, 0.3f))); Mark::draw(g, mid, Mark::RADIUS, Mark::ink().withAlpha(1 - ramp(u, 0, 0.3f))); return;   // (another screen than the rings: it fades)
    }
    // the ground lets go: first round the glass (the keys come up), then the glass itself, once everything is in its place
    const auto ground = Mark::ground().interpolatedWith(theme().screen, ramp(u, 0, 0.4f));
    { juce::Graphics::ScopedSaveState s(g); g.excludeClipRegion(glass.toNearestInt()); g.fillAll(ground.withAlpha(1 - ramp(u, 0.34f, 0.4f))); }
    const float veil = 1 - ramp(u, 0.68f, 0.24f); g.setColour(ground.withAlpha(veil)); g.fillRect(glass.toNearestInt());
    const float seen = 1 - ramp(u, 0.86f, 0.14f); if (seen <= 0) return;

    const auto to = getLocalPoint(&rings_, S.centre); const auto c = mid + (to - mid) * ramp(u, 0, 0.6f); const float tint = ramp(u, 0.12f, 0.4f);
    const auto white = Mark::ink(); const float R0 = Mark::RADIUS;
    for (int i = (int)S.rings.size(); --i >= 0;){
      const auto& r = S.rings[(size_t)i]; const float m = out4(u, 0.03f + 0.02f * i, 0.66f), R = R0 + (r.radius - R0) * m;
      const float a = i == 0 ? lerp(1, r.line, tint) : lerp(0.9f, r.line, tint) * juce::jmin(1.f, m * 4);
      g.setColour(white.interpolatedWith(r.colour, tint).withMultipliedAlpha(a * seen));
      g.drawEllipse(c.x - R, c.y - R, 2 * R, 2 * R, lerp(R0 * Mark::LINE, r.width, out4(u, 0, 0.42f)));
    }
    for (int i = (int)S.rings.size(); --i >= 0;){
      const auto& r = S.rings[(size_t)i]; const float m = out4(u, 0.03f + 0.02f * i, 0.66f), R = R0 + (r.radius - R0) * m;
      const float e = 1 - at01(u, 0.02f + 0.02f * i, 0.6f), slide = 1 - e * e * e, size = lerp(R0 * Mark::HIT, r.size, out4(u, 0.02f * i, 0.5f)), k = ramp(u, 0.16f + 0.03f * i, 0.42f);
      g.setColour(white.interpolatedWith(r.colour, tint).withMultipliedAlpha(lerp(1, r.alpha, tint) * seen));
      for (float to1 : r.hits){
        int n = 0; for (int j = 1; j < 3; j++) if (std::abs(turn(Mark::angle(j), to1)) < std::abs(turn(Mark::angle(n), to1))) n = j;
        const float an = Mark::angle(n) + turn(Mark::angle(n), to1) * slide; const auto p = c.getPointOnCircumference(R, an);
        if (k < 1) Mark::dot(g, p, size * (1 - k * k));                                       // the dot goes ...
        if (k > 0){ juce::Path q; RingsView::markPath(q, r.shape, p.x, p.y, size * std::sqrt(k), an - juce::MathConstants<float>::halfPi); g.fillPath(q); }   // ... as its ring's own shape comes
      }
    }
    { // the middle dot grows into the play button
      const float d = out4(u, 0.06f, 0.62f), h = lerp(R0 * Mark::DOT, S.hub, d), full = 1 - ramp(u, 0.12f, 0.34f);
      g.setColour(theme().screen.withMultipliedAlpha(d * veil)); Mark::dot(g, c, h);
      g.setColour(white.withMultipliedAlpha(full)); Mark::dot(g, c, h);
      g.setColour(theme().sTrack.withMultipliedAlpha((1 - full) * seen)); g.drawEllipse(c.x - h, c.y - h, 2 * h, 2 * h, 1.2f);
    }
  }

private:
  juce::Point<float> mark() const { return middle ? middle() : getLocalBounds().toFloat().getCentre(); }
  static float lerp(float a, float b, float t){ return a + (b - a) * t; }
  static float at01(float u, float from, float len){ return juce::jlimit(0.f, 1.f, (u - from) / len); }
  static float ramp(float u, float from, float len){ const float t = at01(u, from, len); return t * t * (3 - 2 * t); }
  static float out4(float u, float from, float len){ const float t = 1 - at01(u, from, len); return 1 - t * t * t * t; }
  static float turn(float a, float b){ return std::remainder(b - a, juce::MathConstants<float>::twoPi); }   // the short way round
  void frame(double s){
    if (done_ || !isShowing()) return;
    const double dt = last_ < 0 ? 0 : juce::jlimit(0.0, STEP, s - last_); last_ = s;                // (an app that's starting is busy: a late frame moves it on by one frame's worth, it never jumps)
    go(dt);
  }
  RingsView& rings_; juce::Point<float> mid_; double t_ = 0, last_ = -1, held_ = 0; bool going_ = false, done_ = false; juce::VBlankAttachment vblank_;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Opening)
};
}  // namespace eui
