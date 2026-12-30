#include "LineView.h"
#include "WhatMoves.h"
#include "Blocks.h"
#include "KeyRows.h"
#include "Crash.h"
#include "Phone.h"

using namespace juce;

LineView::LineView(){
  setName("Line");
  for (auto* k : { &done, &less, &more, &weaker, &stronger, &clear }){ addAndMakeVisible(k); k->fontSize = 12; }
  for (auto* k : { &less, &more, &weaker, &stronger }) k->fontSize = 18;
  done.onClick = [this]{ if (onDone) onDone(); };
  less.onClick = [this]{ setBars(-1); }; more.onClick = [this]{ setBars(1); };
  weaker.onClick = [this]{ setStrength(-0.1); }; stronger.onClick = [this]{ setStrength(0.1); };
  clear.onClick = [this]{ crash::crumb("line: clear"); const int r = ring_; App::get().edit([this, r](Engine& E, Sound&){ if (const int l = lane(E); l >= 0) E.setMotion(r, l, {}); }); watch(); };   // (this block's; the others keep theirs)
}
void LineView::open(const Param& p, int ring){ p_ = p; ring_ = ring; of_ = App::get().loads(); drawing_ = false; here_ = true; bars_ = App::get().moveBars; crash::crumb("line of " + p.label); watch(); repaint(); }
void LineView::resized(){
  auto r = page().reduced(10, 8); done.setBounds(r.removeFromTop(36).removeFromRight(64));
  auto k = r.removeFromBottom(42); const int g = 5, w = jmin(42, (k.getWidth() - 5 * g) / 8); clear.setBounds(k.removeFromRight(jmax(58, w * 3 / 2))); k.removeFromRight(g + 3); const int room = (k.getWidth() - g) / 2;
  auto a = k.removeFromLeft(room); less.setBounds(a.removeFromLeft(w)); more.setBounds(a.removeFromRight(w)); barsAt_ = a.reduced(3, 2);
  k.removeFromLeft(g); weaker.setBounds(k.removeFromLeft(w)); stronger.setBounds(k.removeFromRight(w)); strengthAt_ = k.reduced(3, 2);
}
void LineView::put(Rectangle<int> p, int left, int right){ const bool same = left == left_ && right == right_; left_ = left; right_ = right; const auto b = p.withLeft(p.getX() - left).withRight(p.getRight() + right); if (b == getBounds()){ if (!same) resized(); } else setBounds(b); }
Rectangle<float> LineView::area() const { return page().reduced(14, 8).withTrimmedTop(46).withTrimmedBottom(54).toFloat(); }
void LineView::watch(){
  auto& A = App::get(); if (!here_) return; if (A.loads() != of_){ here_ = false; return; }   // (another pattern. Another part of this one: its own line)
  euclid::MotionLine now; int bars = bars_, part = -1; double knob = 0, span = 1, amount = 1, along = -1; bool writing = false; String who;
  A.read([&](const Engine& E, const Sound& S){
    if (ring_ >= (int)E.rings.size()){ here_ = false; return; } const int l = lane(E); part = ring_ < 0 ? E.part() : E.ringPart(ring_); if (part < 0) part = E.part();
    knob = p_.get(E, S); span = ring_ < 0 ? 1 : p_.spanOf ? p_.spanOf(E, S) : p_.span; who = ring_ < 0 ? "M" + String(p_.macro + 1) : p_.label.toUpperCase();
    if (l < 0) return; if (const auto* q = E.motionOf(ring_, l)){ now = *q; bars = q->bars; } writing = E.motionHeld(ring_, l); if (App::get().playing()) along = E.motionAt(ring_, l, App::get().heardNow());
    if (ring_ >= 0) for (const auto& r : E.rings[(size_t)ring_].mod.routes) if (moves::lane(r.s) == l && r.d == p_.dst) amount = r.x ? 0 : r.a; });
  if (!here_) return;
  if (now == line_ && bars == bars_ && part == part_ && knob == knob_ && span == span_ && amount == amount_ && std::abs(along - along_) < 0.002 && writing == writing_ && who == who_) return;
  line_ = std::move(now); bars_ = bars; part_ = part; knob_ = knob; span_ = span; amount_ = amount; along_ = along; writing_ = writing; who_ = who;
  less.setAlpha(bars_ > 1 ? 1.f : 0.4f); more.setAlpha(bars_ < euclid::MOTION_BARS ? 1.f : 0.4f); const bool any = !line_.p.empty(); clear.setAlpha(any ? 1.f : 0.4f);
  for (auto* k : { &weaker, &stronger }){ k->setAlpha(any ? 1.f : 0.4f); k->setVisible(ring_ >= 0); }   // (a macro's has no route of its own: how much is each ring's)
  repaint();
}
void LineView::paint(Graphics& g){
  const auto& t = eui::theme(); const auto a = area(); const auto b = page().reduced(14, 8).removeFromTop(36).toFloat(); const Colour ink = ring_ < 0 ? t.knob(p_.macro) : t.ring(ring_), c = writing_ ? Writes::red() : Colours::white;
  g.setColour(t.screen); g.fillRect(page());
  g.setColour(ink); g.fillEllipse(Rectangle<float>(9, 9).withCentre({ b.getX() + 5, b.getCentreY() })); g.setColour(t.sText); g.setFont(t.ui(17, 800)); const String s = App::get().view.parts > 1 ? who_ + String(CharPointer_UTF8("  \xc2\xb7  ")) + "BLOCK " + blocks::letter(jmax(0, part_)) : who_;
  g.drawFittedText(s, b.withTrimmedLeft(18).withTrimmedRight(72).toNearestInt(), Justification::centredLeft, 1, 0.7f);
  g.setColour(Colour(0xff0E0F11)); g.fillRoundedRectangle(a.expanded(4), 8);
  auto y = [&](double v){ return a.getBottom() - (float)((v - p_.lo) / jmax(1e-9, p_.hi - p_.lo)) * a.getHeight(); }; auto x = [&](double f){ return a.getX() + (float)f * a.getWidth(); };
  const int beats = bars_ <= 4 ? bars_ * 4 : bars_; for (int k = 0; k <= beats; k++){ const bool bar = bars_ > 4 || k % 4 == 0; g.setColour(Colours::white.withAlpha(bar ? 0.16f : 0.06f)); g.fillRect(x((double)k / beats) - 0.5f, a.getY(), 1.f, a.getHeight()); }
  g.setColour(t.sQuiet.withAlpha(0.8f)); g.setFont(t.mono(12, 500)); if (bars_ <= 8) for (int k = 0; k < bars_; k++) g.drawText(String(k + 1), Rectangle<float>(x((double)k / bars_) + 4, a.getY() + 2, 20, 14), Justification::centredLeft, false);
  { Path l, d; l.startNewSubPath(a.getX(), y(knob_)); l.lineTo(a.getRight(), y(knob_)); const float dash[2] = { 4, 4 }; PathStrokeType(1.2f).createDashedStroke(d, l, dash, 2); g.setColour(t.accent.withAlpha(0.8f)); g.fillPath(d); }
  if (!line_.p.empty()){
    Path w; const int n = jmax(2, (int)a.getWidth() / 2); for (int k = 0; k <= n; k++){ const double f = (double)k / n; const float q = y(value(line_.at(f))); if (k == 0) w.startNewSubPath(x(f), q); else w.lineTo(x(f), q); }
    Path under(w); under.lineTo(a.getRight(), y(knob_)); under.lineTo(a.getX(), y(knob_)); under.closeSubPath(); g.setColour(c.withAlpha(0.12f)); g.fillPath(under);
    g.setColour(c); g.strokePath(w, PathStrokeType(2.4f, PathStrokeType::curved, PathStrokeType::rounded));
  } else { g.setColour(t.sQuiet); g.setFont(t.ui(14, 500)); g.drawFittedText("Nothing here in this block yet.\nDraw a line with your finger.", a.reduced(20).toNearestInt(), Justification::centred, 3, 1.f); }
  if (along_ >= 0){ g.setColour(c.withAlpha(0.35f)); g.fillRect(x(along_) - 0.75f, a.getY(), 1.5f, a.getHeight()); if (!line_.p.empty()){ g.setColour(c); g.fillEllipse(Rectangle<float>(10, 10).withCentre({ x(along_), y(value(line_.at(along_))) })); } }
  if (drawing_){   // what the finger says
    const double v = value(v_); const String w = p_.fmt ? p_.fmt(v) : p_.step >= 1 ? String((int)std::lround(v)) : String(v, 2); const auto q = Rectangle<float>(64, 24).withCentre({ jlimit(a.getX() + 32, a.getRight() - 32, x(f_)), jmax(a.getY() + 14, y(v) - 40) });
    g.setColour(Colour(0xf0050506)); g.fillRoundedRectangle(q, 7); g.setColour(Colours::white); g.setFont(t.mono(14, 600)); g.drawText(w, q, Justification::centred, false); }
  auto read = [&](Rectangle<int> r, const String& n, const String& w){ g.setFont(t.mono(12, 500)); g.setColour(t.sQuiet); g.drawFittedText(n, r.removeFromTop(r.getHeight() / 2), Justification::centred, 1, 0.7f); g.setColour(t.sText); g.setFont(t.mono(13, 600)); g.drawFittedText(w, r, Justification::centred, 1, 0.7f); };
  read(barsAt_, "LENGTH", String(bars_) + (bars_ == 1 ? " BAR" : " BARS")); if (ring_ >= 0) read(strengthAt_, "AMOUNT", String(roundToInt(amount_ * 100)) + "%");
}
void LineView::at(Point<float> q, double& f, double& v) const {
  const auto a = area(); f = jlimit(0.0, 1.0, (double)((q.x - a.getX()) / a.getWidth())); double u = p_.lo + jlimit(0.0, 1.0, (double)((a.getBottom() - q.y) / a.getHeight())) * (p_.hi - p_.lo);
  if (p_.step > 0) u = p_.lo + std::round((u - p_.lo) / p_.step) * p_.step; if (std::abs(q.y - (a.getBottom() - (float)((knob_ - p_.lo) / jmax(1e-9, p_.hi - p_.lo)) * a.getHeight())) < 6) u = knob_;   // (it finds the knob's own line)
  const double k = span_ * (std::abs(amount_) < 0.05 ? 1 : amount_); v = k == 0 ? 0 : jlimit(p_.up ? 0.0 : -1.0, 1.0, (u - knob_) / k);
}
void LineView::stroke(double f0, double v0, double f1, double v1){
  const int r = ring_, in = in_; bool other = false;
  App::get().edit([&](Engine& E, Sound&){
    if ((r < 0 ? E.part() : E.ringPart(r)) != in){ other = true; return; }   // (it went on to another block: the finger was drawing the one before)
    const int l = r < 0 ? p_.macro : E.motionLane(r, p_.dst, true); if (l < 0) return; euclid::MotionLine q; if (const auto* was = E.motionOf(r, l)) q = *was; else q.bars = bars_;
    E.setMotion(r, l, q.drawn(f0, v0, f1, v1)); }, false);
  if (other) drawing_ = false;
}
void LineView::mouseDown(const MouseEvent& e){
  if (!here_ || !area().expanded(100, 10).contains(e.position)) return; auto& A = App::get(); in_ = -1;
  bool room = ring_ < 0; A.read([&](const Engine& E, const Sound&){ in_ = ring_ < 0 ? E.part() : E.ringPart(ring_); room = room || E.motionRoom(ring_, p_.dst); }); if (!room){ if (auto* h = findParentComponentOfClass<LineHost>()) h->noRoom(*this); return; }
  A.gesture(); drawing_ = true; at(e.position, f_, v_); stroke(f_, v_, f_, v_); watch(); repaint();
}
void LineView::mouseDrag(const MouseEvent& e){ if (!drawing_) return; double f, v; at(e.position, f, v); stroke(f_, v_, f, v); f_ = f; v_ = v; watch(); repaint(); }
void LineView::mouseUp(const MouseEvent&){ if (drawing_){ drawing_ = false; repaint(); if (!App::get().playing() && ring_ >= 0) App::get().audition(ring_); } }
void LineView::setBars(int by){   // the same line, faster or slower
  const int b = by < 0 ? bars_ / 2 : bars_ * 2; if (b < 1 || b > euclid::MOTION_BARS) return; const int r = ring_; App::get().moveBars = b; phone::tick(); crash::crumb("line: bars " + String(b));
  if (line_.p.empty()){ bars_ = b; repaint(); return; }
  App::get().edit([this, r, b](Engine& E, Sound&){ if (const int l = lane(E); l >= 0) if (const auto* q = E.motionOf(r, l)){ euclid::MotionLine n = *q; n.bars = b; E.setMotion(r, l, n); } }); watch();
}
void LineView::setStrength(double by){
  if (ring_ < 0 || line_.p.empty()) return; const double a = jlimit(-1.0, 1.0, std::round((amount_ + by) * 10) / 10); if (a == amount_) return; const int r = ring_; phone::tick();
  App::get().edit([this, r, a](Engine& E, Sound&){ const int l = lane(E); for (auto& q : E.rings[(size_t)r].mod.routes) if (l >= 0 && moves::lane(q.s) == l && q.d == p_.dst){ q.a = a; q.x = false; } }); watch();
}
