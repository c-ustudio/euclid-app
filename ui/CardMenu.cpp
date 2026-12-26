#include "CardMenu.h"
#include "Theme.h"

namespace eui {
using namespace juce;

CardMenu::CardMenu(){ setWantsKeyboardFocus(true); setRepaintsOnMouseActivity(false); }
CardMenu::~CardMenu(){ stopTimer(); }

std::vector<float> CardMenu::targets() const {
  const int n = (int)cards.size();
  std::vector<float> t((size_t)n, (float)rowHeight);
  if (open_ < 0 || open_ >= n) return t;
  float fixed = 0;
  for (int k = 0; k < n; k++) if (k != open_) fixed += (float)rowHeight;
  for (int k = 1; k < n; k++) fixed += (float)gap + (cards[(size_t)k].group != cards[(size_t)k - 1].group ? 8.f : 0.f);
  t[(size_t)open_] = jmax((float)rowHeight, (float)getHeight() - fixed);
  return t;
}

void CardMenu::setOpen(int k, bool animate){
  open_ = (k >= 0 && k < (int)cards.size()) ? k : -1;
  if (tiles){   // tiles: one is always open; the light glides over to it and its page slides in
    if (open_ < 0 && !cards.empty()) open_ = 0;
    const bool changed = open_ != tileWas_;
    tileWas_ = open_;
    place();
    if (!animate || !isVisible()){ if (open_ >= 0) lit_ = rowArea(open_).toFloat(); litSet_ = open_ >= 0; }
    else { if (changed) bump(); glide(); }
    repaint();
    return;
  }
  if (h_.size() != cards.size()){ h_ = targets(); v_.assign(cards.size(), 0.f); animate = false; }
  if (!animate || !isShowing()){ h_ = targets(); std::fill(v_.begin(), v_.end(), 0.f); stopTimer(); }
  else { last_ = Time::getMillisecondCounterHiRes(); startTimerHz(60); }
  place(); repaint();
}

void CardMenu::settle(){
  h_ = targets(); v_.assign(cards.size(), 0.f); stopTimer();
  if (tiles){
    if (open_ >= 0 && open_ < (int)cards.size()){ lit_ = rowArea(open_).toFloat(); litSet_ = true; }
    std::fill(rolled_.begin(), rolled_.end(), -1.0);
    meter_ = meterTo_;
    if (open_ >= 0 && open_ < (int)cards.size()) if (auto* p = cards[(size_t)open_].page){
      Desktop::getInstance().getAnimator().cancelAnimation(p, false);
      p->setAlpha(1.f); p->setBounds(pageArea());
    }
  }
  place(); repaint();
}

Rectangle<int> CardMenu::pageArea() const { return getLocalBounds().withTrimmedTop(tilesArea().getHeight() + 10); }

void CardMenu::bump(){
  if (!tiles || open_ < 0 || open_ >= (int)cards.size() || !isVisible()) return;
  auto* p = cards[(size_t)open_].page;
  if (p == nullptr || !p->isVisible()) return;
  auto& anim = Desktop::getInstance().getAnimator();
  anim.cancelAnimation(p, false);
  const auto fin = pageArea();
  if (fin.isEmpty()) return;   // no room yet (resized() places it)
  p->setBounds(fin.translated(0, 18));
  p->setAlpha(0.f);
  anim.animateComponent(p, fin, 1.f, 260, false, 2.2, 0.0);   // fast out of the gate, easing to rest
}

bool CardMenu::tilesMoving() const {
  if (open_ >= 0 && open_ < (int)cards.size()){
    const auto t = rowArea(open_).toFloat();
    if (!litSet_ || std::abs(lit_.getX() - t.getX()) > 0.25f || std::abs(lit_.getY() - t.getY()) > 0.25f
        || std::abs(lit_.getWidth() - t.getWidth()) > 0.25f) return true;
  }
  for (auto r : rolled_) if (r >= 0) return true;
  for (size_t k = 0; k < meter_.size() && k < meterTo_.size(); k++) if (std::abs(meter_[k] - meterTo_[k]) > 0.002f) return true;
  return false;
}

void CardMenu::glide(){ if (!isTimerRunning() && isVisible()){ last_ = Time::getMillisecondCounterHiRes(); startTimerHz(60); } }

/* where each card sits now: its row, and (if it has room) its page under the row */
Rectangle<int> CardMenu::tilesArea() const {
  int rows = cards.empty() ? 0 : 1;
  for (size_t k = 1; k < cards.size(); k++) if (cards[k].group != cards[k - 1].group) rows++;
  return { 0, 0, getWidth(), rows * tileHeight + jmax(0, rows - 1) * gap };
}

void CardMenu::place(){
  if (tiles){   // (cards may share a page: hide the others first, then show the open one's)
    Component* shown = open_ >= 0 && open_ < (int)cards.size() ? cards[(size_t)open_].page : nullptr;
    for (auto& c : cards) if (c.page != nullptr && c.page != shown) c.page->setVisible(false);
    if (shown != nullptr){
      if (shown->getParentComponent() != this) addChildComponent(shown);
      if (!Desktop::getInstance().getAnimator().isAnimating(shown)){ shown->setBounds(pageArea()); shown->setAlpha(1.f); }
      shown->setVisible(true);
    }
    return;
  }
  if (h_.size() != cards.size()){ h_ = targets(); v_.assign(cards.size(), 0.f); }
  float y = 0;
  for (size_t k = 0; k < cards.size(); k++){
    if (k > 0) y += (float)gap + (cards[k].group != cards[k - 1].group ? 8.f : 0.f);
    const float h = h_[k];
    if (auto* p = cards[k].page){
      const int room = (int)std::floor(h) - rowHeight;
      const bool show = (int)k == open_ ? room > 24 : room > 24 && std::abs(v_[k]) > 0.01f;
      if (show){
        if (p->getParentComponent() != this) addChildComponent(p);
        p->setBounds(0, (int)std::round(y) + rowHeight, getWidth(), room);
        p->setVisible(true);
      } else p->setVisible(false);
    }
    y += h;
  }
}

Rectangle<int> CardMenu::rowArea(int k) const {
  if (tiles){
    /* a row per group; the group's cards share it */
    int row = 0, first = 0;
    for (int i = 1; i <= k && i < (int)cards.size(); i++) if (cards[(size_t)i].group != cards[(size_t)i - 1].group){ row++; first = i; }
    int n = 0; for (int i = first; i < (int)cards.size() && cards[(size_t)i].group == cards[(size_t)first].group; i++) n++;
    const float w = ((float)getWidth() - (float)gap * (float)(n - 1)) / (float)jmax(1, n);
    const int x0 = (int)std::round((float)(k - first) * (w + (float)gap));
    return { x0, row * (tileHeight + gap), (int)std::round(w), tileHeight };
  }
  float y = 0;
  for (int i = 0; i < (int)cards.size(); i++){
    if (i > 0) y += (float)gap + (cards[(size_t)i].group != cards[(size_t)i - 1].group ? 8.f : 0.f);
    if (i == k) return { 0, (int)std::round(y), getWidth(), rowHeight };
    y += i < (int)h_.size() ? h_[(size_t)i] : (float)rowHeight;
  }
  return {};
}

int CardMenu::at(Point<int> p) const {
  for (int k = 0; k < (int)cards.size(); k++) if (rowArea(k).contains(p)) return k;
  return -1;
}

void CardMenu::resized(){
  h_ = targets(); v_.assign(cards.size(), 0.f);
  if (tiles && open_ >= 0 && open_ < (int)cards.size()){ lit_ = rowArea(open_).toFloat(); litSet_ = true; }   // (a new size: no glide)
  // a page still sliding in was going to where the old size had it (a phone opens a card before it lays the menu out:
  // that was nowhere, and the page stayed blank): it slides to where it goes now
  auto& anim = Desktop::getInstance().getAnimator();
  auto* p = tiles && open_ >= 0 && open_ < (int)cards.size() ? cards[(size_t)open_].page : nullptr;
  const bool sliding = p != nullptr && anim.isAnimating(p);
  if (sliding) anim.cancelAnimation(p, false);
  place(); repaint();
  if (sliding) bump();
}

/* the glide: each card's height follows its target as a critically damped spring (no overshoot) */
void CardMenu::timerCallback(){
  const double now = Time::getMillisecondCounterHiRes();
  const float dt = (float)jlimit(0.001, 0.05, (now - last_) / 1000.0); last_ = now;
  if (tiles){
    const float k = 1.f - std::exp(-16.f * dt), km = 1.f - std::exp(-10.f * dt);
    if (open_ >= 0 && open_ < (int)cards.size()){
      const auto t = rowArea(open_).toFloat();
      if (!litSet_){ lit_ = t; litSet_ = true; }
      lit_ = { lit_.getX() + (t.getX() - lit_.getX()) * k, lit_.getY() + (t.getY() - lit_.getY()) * k,
               lit_.getWidth() + (t.getWidth() - lit_.getWidth()) * k, lit_.getHeight() + (t.getHeight() - lit_.getHeight()) * k };
    }
    for (auto& r : rolled_) if (r >= 0 && now - r > 240.0) r = -1;
    for (size_t i = 0; i < meter_.size() && i < meterTo_.size(); i++){
      meter_[i] += (meterTo_[i] - meter_[i]) * km;
      if (std::abs(meter_[i] - meterTo_[i]) <= 0.002f) meter_[i] = meterTo_[i];
    }
    if (!tilesMoving()){ if (open_ >= 0) lit_ = rowArea(open_).toFloat(); stopTimer(); }
    repaint();
    return;
  }
  const float W = 16.f, ew = std::exp(-W * dt);
  const auto T = targets();
  bool moving = false;
  for (size_t k = 0; k < h_.size(); k++){
    const float e0 = h_[k] - T[k], v0 = v_[k];
    if (std::abs(e0) < 0.3f && std::abs(v0) < 1.f){ h_[k] = T[k]; v_[k] = 0; continue; }
    moving = true;
    const float c = v0 + W * e0;
    h_[k] = T[k] + (e0 + c * dt) * ew;
    v_[k] = (v0 - W * c * dt) * ew;
  }
  if (!moving) stopTimer();
  place(); repaint();
}

void CardMenu::refresh(){
  const size_t n = cards.size();
  const bool first = shown_.size() != n;
  if (first){ shown_.assign(n, {}); was_.assign(n, {}); rolled_.assign(n, -1.0); meter_.assign(n, -1.f); meterTo_.assign(n, -1.f); }
  bool changed = false, move = false;
  const double now = Time::getMillisecondCounterHiRes();
  for (size_t k = 0; k < n; k++){
    const String v = cards[k].value ? cards[k].value() : String();
    if (v != shown_[k]){
      if (tiles && !first && isVisible()){ was_[k] = shown_[k]; rolled_[k] = now; move = true; }   // roll it over
      shown_[k] = v; changed = true;
    }
    const float m = cards[k].meter ? cards[k].meter() : -1.f;
    if (m != meterTo_[k]){
      const bool jump = first || !tiles || m < 0 || meterTo_[k] < 0 || !isVisible();
      meterTo_[k] = m; if (jump) meter_[k] = m; else move = true;
      changed = true;
    }
  }
  if (move) glide();
  if (changed) repaint();
}

void CardMenu::paint(Graphics& g){
  const Theme& t = theme();
  if (shown_.size() != cards.size()) refresh();
  if (tiles){
    /* the tiles, then the light (the open card's paper) over them where it is now, then each tile's words: dark where
       the light covers them, so a tile changes colour as the light slides across it */
    const double now = Time::getMillisecondCounterHiRes();
    if (!litSet_ && open_ >= 0 && open_ < (int)cards.size()){ lit_ = rowArea(open_).toFloat(); litSet_ = true; }
    for (int k = 0; k < (int)cards.size(); k++){
      const auto r = rowArea(k).toFloat();
      g.setColour(k == hover_ && k != open_ ? t.sRaised.brighter(0.25f) : t.sRaised);
      g.fillRoundedRectangle(r, 7);
      g.setColour(t.sLine); g.drawRoundedRectangle(r.reduced(0.5f), 7, 1);
    }
    if (litSet_){ g.setColour(t.sText); g.fillRoundedRectangle(lit_, 7); }
    const Colour ink0 = t.sText, ink1(0xff0C0D0E), dim0 = t.sQuiet, dim1(0xff3A3D43);
    for (int k = 0; k < (int)cards.size(); k++){
      const auto& c = cards[(size_t)k];
      const auto r = rowArea(k).toFloat();
      const auto both = r.getIntersection(lit_);
      const float on = litSet_ && !both.isEmpty() ? jlimit(0.f, 1.f, both.getWidth() * both.getHeight() / jmax(1.f, r.getWidth() * r.getHeight())) : 0.f;
      const Colour mark = c.colour ? c.colour() : t.sText;
      auto in = r.reduced(8, 5);
      g.setColour(ink0.interpolatedWith(ink1, on)); g.setFont(t.ui(10.5f, 900));
      g.drawFittedText(c.name.toUpperCase(), in.removeFromTop(14).toNearestInt(), Justification::centredLeft, 1, 0.75f);
      /* the value, rolling over when it changed: the old one up and out, the new one up from below */
      auto vr = in.removeFromTop(13);
      const Colour dim = dim0.interpolatedWith(dim1, on);
      g.setFont(t.mono(9.5f, 500));
      const String v = k < (int)shown_.size() ? shown_[(size_t)k] : String();
      const double t0 = k < (int)rolled_.size() ? rolled_[(size_t)k] : -1.0;
      if (t0 >= 0){
        const float p = (float)jlimit(0.0, 1.0, (now - t0) / 240.0), e = 1.f - (1.f - p) * (1.f - p) * (1.f - p);
        Graphics::ScopedSaveState keep(g);
        g.reduceClipRegion(vr.expanded(0, 2).toNearestInt());
        g.setColour(dim.withMultipliedAlpha(1.f - e));
        g.drawFittedText(was_[(size_t)k], vr.translated(0, -9.f * e).toNearestInt(), Justification::centredLeft, 1, 0.8f);
        g.setColour(dim.withMultipliedAlpha(e));
        g.drawFittedText(v, vr.translated(0, 9.f * (1.f - e)).toNearestInt(), Justification::centredLeft, 1, 0.8f);
      } else { g.setColour(dim); g.drawFittedText(v, vr.toNearestInt(), Justification::centredLeft, 1, 0.8f); }
      const float m = k < (int)meter_.size() ? meter_[(size_t)k] : (c.meter ? c.meter() : -1.f);
      auto foot = Rectangle<float>(r.getX() + 8, r.getBottom() - 5, r.getWidth() - 16, 2);
      if (m >= 0){ g.setColour(t.sTrack.interpolatedWith(Colour(0x33000000), on)); g.fillRoundedRectangle(foot, 1); }
      g.setColour(mark); g.fillRoundedRectangle(m >= 0 ? foot.withWidth(foot.getWidth() * jlimit(0.f, 1.f, m)) : foot.withWidth(10), 1);
    }
    return;
  }
  for (int k = 0; k < (int)cards.size(); k++){
    const auto& c = cards[(size_t)k];
    const auto r = rowArea(k).toFloat();
    const Colour mark = c.colour ? c.colour() : t.sText;
    const String val = k < (int)shown_.size() ? shown_[(size_t)k] : String();
    if (k == open_){
      /* the open card's header: its name large, its value, a rule under it in its colour */
      auto d = Rectangle<float>(8, 8).withCentre({ r.getX() + 8, r.getCentreY() });
      g.setColour(mark); g.fillEllipse(d);
      g.setColour(t.sText); g.setFont(t.ui(17, 900));
      g.drawText(c.name.toUpperCase(), r.withTrimmedLeft(20), Justification::centredLeft);
      g.setColour(t.sQuiet); g.setFont(t.mono(11.5f, 500));
      g.drawText(val, r.withTrimmedRight(4), Justification::centredRight);
      g.setColour(mark.withAlpha(0.8f)); g.fillRect(r.getX(), r.getBottom() - 2, r.getWidth(), 2.f);
      continue;
    }
    /* a folded card: raised, its colour down its left edge, name, value, a meter along its foot */
    g.setColour(k == hover_ ? t.sRaised.brighter(0.25f) : t.sRaised);
    g.fillRoundedRectangle(r, 8);
    g.setColour(t.sLine); g.drawRoundedRectangle(r.reduced(0.5f), 8, 1);
    g.setColour(mark); g.fillRoundedRectangle(r.withWidth(3).reduced(0, 7), 1.5f);
    auto tr = r.withTrimmedLeft(14).withTrimmedRight(10);
    g.setColour(t.sText); g.setFont(t.ui(12.5f, 900));
    const String nm = c.name.toUpperCase();
    const float nw = GlyphArrangement::getStringWidth(t.ui(12.5f, 900), nm);
    g.drawText(nm, tr, Justification::centredLeft);
    g.setColour(t.sQuiet); g.setFont(t.mono(11, 500));
    g.drawFittedText(val, tr.withTrimmedLeft(nw + 10).toNearestInt(), Justification::centredRight, 1, 0.8f);
    const float m = c.meter ? c.meter() : -1.f;
    if (m >= 0){
      auto foot = Rectangle<float>(tr.getX(), r.getBottom() - 6, tr.getWidth(), 2);
      g.setColour(t.sTrack); g.fillRoundedRectangle(foot, 1);
      g.setColour(mark); g.fillRoundedRectangle(foot.withWidth(foot.getWidth() * jlimit(0.f, 1.f, m)), 1);
    }
  }
}

void CardMenu::mouseMove(const MouseEvent& e){ const int k = at(e.getPosition()); if (k != hover_){ hover_ = k; repaint(); } }
void CardMenu::mouseExit(const MouseEvent&){ if (hover_ >= 0){ hover_ = -1; repaint(); } }

void CardMenu::mouseUp(const MouseEvent& e){
  if (e.mouseWasDraggedSinceMouseDown()) return;
  const int k = at(e.getPosition());
  if (k < 0) return;
  setOpen(k == open_ && !tiles ? -1 : k);
  if (onOpen) onOpen(open_);
}

void CardMenu::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w){
  const int k = at(e.getPosition());
  if (k < 0 || k == open_ || !cards[(size_t)k].nudge){ Component::mouseWheelMove(e, w); return; }
  wheel_ += w.deltaY;
  while (std::abs(wheel_) >= 0.12f){ const int d = wheel_ > 0 ? 1 : -1; wheel_ -= 0.12f * (float)d; cards[(size_t)k].nudge(d); }
  refresh();
}

bool CardMenu::keyPressed(const KeyPress& kp){
  const int n = (int)cards.size();
  if (kp == KeyPress::downKey || kp == KeyPress::upKey || (tiles && (kp == KeyPress::rightKey || kp == KeyPress::leftKey))){
    const bool fwd = kp == KeyPress::downKey || kp == KeyPress::rightKey;
    const int k = open_ < 0 ? 0 : (open_ + (fwd ? 1 : n - 1)) % n;
    setOpen(k); if (onOpen) onOpen(open_); return true;
  }
  if (kp == KeyPress::escapeKey && open_ >= 0 && !tiles){ setOpen(-1); if (onOpen) onOpen(-1); return true; }
  return false;
}

}  // namespace eui
