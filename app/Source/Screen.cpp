#include "Screen.h"
#include "WaveView.h"
#include "LineView.h"
#include "WhatMoves.h"
#include "KeyRows.h"
#include "Crash.h"
#include "Phone.h"
#include <cmath>

using namespace juce;
using namespace euclid;

static const eui::Theme& T(){ return eui::theme(); }
static void printed(Graphics& g, const String& s, Rectangle<float> r, Colour c, float size = 10, Justification j = Justification::centredLeft){
  g.setColour(c); g.setFont(T().mono(size, 600)); eui::spaced(g, s.toUpperCase(), r, j, size * 0.16f);
}
static String fmtOf(const Param& p, double v){
  if (p.fmt) return p.fmt(v);
  if (p.step >= 1) return String((int)std::lround(v));
  return String(v, 2);
}

// =================================================================================================================
// HwKey
void HwKey::paint(Graphics& g){
  const auto& t = T();
  auto r = getLocalBounds().toFloat();
  if (kind == Seg){
    if (active){ g.setColour(t.keyHi); g.fillRoundedRectangle(r.reduced(1), 7); }
    if (dot.getAlpha()){ g.setColour(dot.withAlpha(active ? 1.f : 0.6f)); g.fillRoundedRectangle(r.reduced(6, 0).removeFromBottom(3).translated(0, -3), 1.5f); }   // its colour (a macro's, as on the rings)
    g.setColour(active ? Colours::white : t.quiet); g.setFont(t.mono(fontSize - 1, 600));
    eui::spaced(g, text, r, Justification::centred, 1.f);
    if (moved){ Path w; const float x = r.getCentreX() - 8, y = r.getY() + 6; w.startNewSubPath(x, y + 1); w.cubicTo(x + 5, y - 4, x + 9, y + 5, x + 16, y - 1); g.setColour(Colours::white); g.strokePath(w, PathStrokeType(1.4f, PathStrokeType::curved, PathStrokeType::rounded)); }
    return;
  }
  const float edge = 3, drop = down_ ? 2.f : 0.f;
  auto face = r.withHeight(r.getHeight() - edge).translated(0, drop);
  g.setColour(kind == Pad ? t.padEdge : t.keyEdge); g.fillRoundedRectangle(r.withTrimmedTop(edge), kind == Pad ? 10.f : 9.f);
  Colour ink;
  if (kind == Pad){
    if (active){
      g.setColour(t.accent); g.fillRoundedRectangle(face, 10);
      g.setColour(Colours::white.withAlpha(0.18f)); g.fillRoundedRectangle(face.withHeight(face.getHeight() * 0.45f).reduced(2, 1), 8);
      ink = Colours::white;
    } else {
      g.setColour(t.pad); g.fillRoundedRectangle(face, 10);
      g.setColour(Colour(0xff26282C)); g.drawHorizontalLine((int)face.getY() + 1, face.getX() + 8, face.getRight() - 8);
      ink = t.print;
    }
    auto tr = face.reduced(centred ? 1.f : 12.f, 0);
    if (level >= 0){   // its value, along its foot
      auto b = face.reduced(8, 0).removeFromBottom(9).withTrimmedBottom(5);
      g.setColour((active ? Colours::black : Colours::white).withAlpha(0.18f)); g.fillRoundedRectangle(b, 2);
      g.setColour((active ? Colours::white : t.accent).withAlpha(waits ? 0.35f : 1.f)); g.fillRoundedRectangle(b.withWidth(b.getWidth() * jlimit(0.f, 1.f, level)), 2);
    }
    g.setColour(ink); g.setFont(t.ui(fontSize, 800));
    if (centred){ const auto L = StringArray::fromLines(text); const float lh = fontSize * 1.25f, more = sub.isNotEmpty() ? 14.f : 0.f; auto lr = tr.withSizeKeepingCentre(tr.getWidth(), lh * (float)L.size() + more).translated(0, more > 0 && level >= 0 ? -3.f : 0.f); const Font f = g.getCurrentFont();
      auto line = [&](const Font& w, const String& l, float h){ g.setFont(w.withHorizontalScale(jlimit(TIGHT, 1.f, tr.getWidth() / jmax(1.f, GlyphArrangement::getStringWidth(w, l))))); g.drawText(l, lr.removeFromTop(h).expanded(3, 0), Justification::centred, false); };
      for (auto& l : L) line(f, l, lh);
      if (more > 0){ g.setColour(ink.withAlpha(active ? 0.85f : 0.65f)); line(t.mono(12, 500), sub, more); } return; }   // a small word under it
    else eui::spaced(g, text, tr, Justification::centredLeft, fontSize * 0.1f);
    if (sub.isNotEmpty()){ g.setColour(active ? Colours::white.withAlpha(0.8f) : Colour(0xff7D828A)); g.setFont(t.mono(8.5f, 500)); eui::spaced(g, sub, tr, Justification::centredRight, 0.9f); }
    else if (led){ const float d = 8; auto lr = Rectangle<float>(d, d).withCentre({ tr.getRight() - d / 2, tr.getCentreY() }); g.setColour(active ? Colours::white : t.key); g.fillEllipse(lr); }
    return;
  }
  g.setColour(active ? t.keyHi : t.key); g.fillRoundedRectangle(face, 9);
  g.setColour(active && kind != Scene ? t.text : t.keyLine); g.drawRoundedRectangle(face.reduced(0.5f), 9, active && kind != Scene ? 2.f : 1.f);
  if (level >= 0){ auto b = face.reduced(9, 0).removeFromBottom(7).withTrimmedBottom(4); g.setColour(Colours::white.withAlpha(0.18f)); g.fillRoundedRectangle(b, 1.5f); g.setColour(t.accent.withAlpha(waits ? 0.35f : 1.f)); g.fillRoundedRectangle(b.withWidth(b.getWidth() * jlimit(0.f, 1.f, level)), 1.5f); }
  if (kind == Scene && active){ g.setColour(t.accent); g.drawRoundedRectangle(face.reduced(2), 7.5f, 2); }
  else if (queued){ g.setColour(t.accent.withAlpha(0.55f)); g.drawRoundedRectangle(face.reduced(2), 7.5f, 2); }
  if (armed){ const auto d = Rectangle<float>(6, 6).withCentre({ face.getRight() - 9, face.getY() + 9 }); g.setColour(Writes::red().withAlpha(0.35f)); g.fillEllipse(d.expanded(2)); g.setColour(Writes::red()); g.fillEllipse(d); }   // (MOVES is lit)
  ink = active ? Colours::white : (kind == Scene ? t.print : t.text);
  auto tr = face.reduced(10, 0);
  if (icon){
    if (text.isEmpty()){ icon(g, Rectangle<float>(16, 16).withCentre(face.getCentre()), ink); return; }
    g.setFont(t.ui(fontSize, 800));
    const float tw = GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + text.length() * fontSize * 0.12f, x0 = face.getCentreX() - (tw + 20) / 2;
    icon(g, Rectangle<float>(12, 12).withCentre({ x0 + 6, face.getCentreY() }), ink);
    g.setColour(ink); eui::spaced(g, text, Rectangle<float>(x0 + 20, face.getY(), tw + 4, face.getHeight()), Justification::centredLeft, fontSize * 0.12f);
    return;
  }
  if (dot.getAlpha()){
    auto d = Rectangle<float>(8, 8).withCentre({ tr.getX() + 4, tr.getCentreY() });
    g.setColour(dot.withAlpha(0.35f)); g.fillEllipse(d.expanded(3)); g.setColour(dot); g.fillEllipse(d);
    tr.removeFromLeft(16);
    g.setColour(ink); g.setFont(t.ui(fontSize, 800)); eui::spaced(g, text, tr, Justification::centredLeft, fontSize * 0.12f);
  } else {
    g.setColour(ink); g.setFont(t.ui(fontSize, 800));
    if (sub.isNotEmpty()){   // a take's time under the word, with its red light
      auto two = tr.expanded(8, 0).withSizeKeepingCentre(tr.getWidth() + 16, 29); eui::spaced(g, text, two.removeFromTop(15), Justification::centred, fontSize * 0.12f);
      const Colour red(0xffFF5D7D); g.setColour(subLight ? red : t.text); g.setFont(t.mono(12, 600)); const float w = GlyphArrangement::getStringWidth(g.getCurrentFont(), sub), lamp = subLight ? 11.f : 0.f, x = two.getCentreX() - (w + lamp) / 2;
      if (subLight) g.fillEllipse(Rectangle<float>(7, 7).withCentre({ x + 3.5f, two.getCentreY() })); g.drawText(sub, Rectangle<float>(x + lamp, two.getY(), w + 4, two.getHeight()), Justification::centredLeft, false); return;
    }
    const auto L = StringArray::fromLines(text); const float lh = fontSize * 1.25f; auto lr = tr.withSizeKeepingCentre(tr.getWidth(), L.size() > 1 ? lh * (float)L.size() : tr.getHeight());
    for (auto& l : L) eui::spaced(g, l, L.size() > 1 ? lr.removeFromTop(lh) : lr, Justification::centred, fontSize * 0.12f);
  }
}
void HwKey::mouseDown(const MouseEvent&){ down_ = true; held_ = false; dragging_ = false; repaint(); if (onDown) onDown(); if (onHold) startTimer(450); }
void HwKey::mouseDrag(const MouseEvent& e){
  if (!onDrag || held_) return;
  if (!dragging_ && e.getDistanceFromDragStart() > 8){ dragging_ = true; stopTimer(); }
  if (dragging_) onDrag(e.getOffsetFromDragStart().toFloat());
}
void HwKey::mouseUp(const MouseEvent& e){
  crash::crumb("key " + text);
  stopTimer(); const bool inside = getLocalBounds().contains(e.getPosition());
  down_ = false; repaint();
  if (onUp) onUp();
  if (!held_ && !dragging_ && inside && onClick) onClick();
  held_ = false; dragging_ = false;
}

// =================================================================================================================
// LedKnob
LedKnob::LedKnob(int index) : idx_(index){ App::get().watch(this); setRepaintsOnMouseActivity(false); }
LedKnob::~LedKnob(){ App::get().unwatch(this); }
void LedKnob::setParam(std::optional<Param> p){
  p_ = std::move(p); dirty_ = true;
  if (p_) App::get().read([this](const Engine& E, const Sound& S){ v_ = p_->get(E, S); });
  repaint();
}
void LedKnob::paint(Graphics& g){
  const auto& t = T();
  auto r = getLocalBounds().toFloat();
  const float D = jmax(30.f, jmin(r.getWidth() - 4, r.getHeight() - 46.f, 76.f)), s = D / 88.f;
  const Point<float> c(r.getCentreX(), r.getY() + D / 2 + 1);
  const float alpha = p_ ? 1.f : 0.25f;
  const double u = p_ ? jlimit(0.0, 1.0, (v_ - p_->lo) / jmax(1e-9, p_->hi - p_->lo)) : 0.0;
  const bool bip = p_ && p_->lo < 0 && p_->hi > 0;
  auto disc = [&](float rad, Colour col, Point<float> at){ g.setColour(col.withMultipliedAlpha(alpha)); g.fillEllipse(at.x - rad, at.y - rad, 2 * rad, 2 * rad); };
  disc(43 * s, Colour(0xff232528), c);
  const Colour c0 = t.knob(idx_);
  const int lit = (int)std::lround(u * 15), at14 = (int)std::lround(u * 14);
  for (int j = 0; j < 15; j++){
    const double a = (-135 + j * (270.0 / 14) - 90) * MathConstants<double>::pi / 180;
    const bool on = p_ && (bip ? (u >= 0.5 ? (j >= 7 && j <= at14) : (j <= 7 && j >= at14)) : j < lit);
    disc(2.6f * s, on ? c0 : Colour(0xff3A3D42), { c.x + 37 * s * (float)std::cos(a), c.y + 37 * s * (float)std::sin(a) });
  }
  disc(28 * s, Colour(0xff111214), c.translated(0, 2 * s));
  disc(27 * s, Colour(0xff2E3034), c);
  disc(23 * s, c0, c);
  const double a = (-135 + 270 * u - 90) * MathConstants<double>::pi / 180;
  g.setColour(t.knobInk(idx_).withMultipliedAlpha(alpha));
  g.drawLine(c.x + 7 * s * (float)std::cos(a), c.y + 7 * s * (float)std::sin(a), c.x + 19 * s * (float)std::cos(a), c.y + 19 * s * (float)std::sin(a), 3.2f * s);
  auto below = r.withTrimmedTop(D + 6);
  const String label = p_ ? p_->label.toUpperCase() : String("-");
  g.setColour((touching_ ? c0 : t.print).withMultipliedAlpha(alpha)); g.setFont(t.ui(10, 800));
  eui::spaced(g, label, below.removeFromTop(14), Justification::centred, 1.6f);
  below.removeFromTop(5);
  if (p_){
    auto chip = Rectangle<float>(jmax(50.f, jmin(r.getWidth() - 6, 64.f)), 20.f).withCentre({ r.getCentreX(), below.getY() + 10 });
    g.setColour(t.screen); g.fillRoundedRectangle(chip, 4); g.setColour(t.bezelLine); g.drawRoundedRectangle(chip, 4, 1);
    g.setColour(t.sText); g.setFont(t.mono(12, 500)); g.drawText(fmtOf(*p_, v_), chip, Justification::centred, false);
  }
}
void LedKnob::setValue(double v){
  if (!p_) return;
  v = jlimit(p_->lo, p_->hi, v);
  if (p_->step > 0) v = p_->lo + std::round((v - p_->lo) / p_->step) * p_->step;
  if (v == v_) return;
  v_ = v; repaint();
  auto set = p_->set; App::get().edit([set, v](Engine& E, Sound& S){ set(E, S, v); }, false);
}
void LedKnob::mouseDown(const MouseEvent& e){
  if (!p_) return;
  App::get().gesture(); v0_ = v_; d0_ = e.position; touching_ = true; repaint();
  if (onTouch) onTouch(idx_, true);
}
void LedKnob::mouseDrag(const MouseEvent& e){
  if (!p_ || !touching_) return;
  const double dv = (-(e.position.y - d0_.y) + (e.position.x - d0_.x) * 0.35) / 180.0 * (p_->hi - p_->lo);
  setValue(v0_ + dv * (e.mods.isShiftDown() ? 0.2 : 1.0));
}
void LedKnob::mouseUp(const MouseEvent&){
  if (!touching_) return;
  touching_ = false; repaint();
  if (onTouch) onTouch(idx_, false);
  if (p_ && p_->hear && !App::get().playing()) App::get().audition(App::get().sel);
}
void LedKnob::mouseDoubleClick(const MouseEvent&){ if (p_){ App::get().gesture(); setValue(p_->def); } }

// =================================================================================================================
// HwFader
Rectangle<float> HwFader::track() const {   // (lying down)
  auto r = getLocalBounds().toFloat(); r.removeFromLeft(p.label.isEmpty() ? 0.f : (float)labelW); r.removeFromRight(p.label.isEmpty() ? 46.f : 58.f);
  return Rectangle<float>(r.getWidth() - 20, 8).withCentre(r.getCentre());
}
void HwFader::paint(Graphics& g){
  const auto& t = T();
  auto r = getLocalBounds().toFloat();
  const float a = (float)jlimit(0.0, 1.0, (v_ - p.lo) / jmax(1e-9, p.hi - p.lo));
  if (upright){
    auto cap = r.removeFromBottom(18);
    const float x = r.getCentreX();
    auto track = Rectangle<float>(8, r.getHeight() - 20).withCentre({ x, r.getCentreY() });
    g.setColour(Colour(0xff0E0F11)); g.fillRoundedRectangle(track, 4);
    const float y = track.getBottom() - a * track.getHeight();
    auto knob = Rectangle<float>(34, 18).withCentre({ x, y });
    g.setColour(Colour(0xff050506)); g.fillRoundedRectangle(knob.translated(0, 2), 4);
    g.setColour(t.keyHi); g.fillRoundedRectangle(knob, 4);
    g.setColour(t.accent); g.fillRect(knob.withSizeKeepingCentre(knob.getWidth() - 8, 2));
    printed(g, p.label, cap, t.quiet, 8.5f, Justification::centred);
  } else {
    auto lab = r.removeFromLeft(p.label.isEmpty() ? 0.f : (float)labelW); const bool turned = named() && moved.turned();
    if (named() && moved.shows()) nameOf(g, lab.withTrimmedRight(4), p.label, moved, t.quiet);
    else if (labelSize >= 12) rows::label(g, p.label, lab.withTrimmedRight(4), t.quiet); else printed(g, p.label, lab, t.quiet, labelSize, Justification::centredLeft);
    auto val = r.removeFromRight(p.label.isEmpty() ? 46.f : 58.f);   // the value, as it is now
    g.setColour(t.text); g.setFont(t.mono(12, 600)); if (writes.on()) g.setColour(Writes::red()); g.drawText(turned ? moved.value() : fmtOf(p, writes.on() ? writes.at() : v_), val, Justification::centredRight, false);
    const auto track = this->track(); const float u = turned ? (float)jlimit(0.0, 1.0, (moved.amount() - moved.lo()) / (1 - moved.lo())) : a;
    g.setColour(Colour(0xff0E0F11)); g.fillRoundedRectangle(track, 4);
    const float x = track.getX() + u * track.getWidth();
    if (turned){ const float z = track.getX() - (float)moved.lo() / (float)(1 - moved.lo()) * track.getWidth(); g.setColour(moved.of().colour().withAlpha(0.6f)); g.fillRect(Rectangle<float>(jmin(x, z), track.getCentreY() - 1.5f, std::abs(x - z), 3)); if (moved.lo() < 0) g.fillRect(z - 0.5f, track.getY() - 4, 1.f, track.getHeight() + 8); }
    auto knob = Rectangle<float>(18, 28).withCentre({ x, track.getCentreY() });
    g.setColour(Colour(0xff050506)); g.fillRoundedRectangle(knob.translated(0, 2), 4);
    g.setColour(t.keyHi); g.fillRoundedRectangle(knob, 4);
    g.setColour(turned ? moved.of().colour() : t.accent); g.fillRect(knob.withSizeKeepingCentre(2, knob.getHeight() - 8));
    if ((named() || p.macro >= 0) && !turned) paintMark(g, x);
  }
}

// =================================================================================================================
// TopBar
TopBar::TopBar(){
  App::get().watch(this);
  for (auto* k : { &classic, &menu, &play }) addAndMakeVisible(k);
  classic.onClick = [this]{ if (onClassic) onClassic(); };
  menu.onClick = [this]{ showMenu(); };
  play.onClick = [this]{ if (onPlay) onPlay(); App::get().toggle(); };
  addAndMakeVisible(undo); addAndMakeVisible(rec);
  undo.onClick = []{ App::get().undo(); };
  rec.onClick = []{ App::get().toggleRec(); App::get().refresh(); };
  rec.icon = [](Graphics& g, Rectangle<float> r, Colour){ g.setColour(Colour(0xffFF5D7D)); g.fillEllipse(r.withSizeKeepingCentre(9, 9)); };
  int z = 0;
  for (auto* k : { &zRings, &zMatrix, &zRing }){ addAndMakeVisible(k); k->fontSize = 10.5f; k->onClick = [this, z]{ if (lens2){ if (onLens) onLens(z); } else { setZoom(z); if (onZoom) onZoom(z); } }; z++; }
  addChildComponent(zSong); zSong.fontSize = 10.5f; zSong.onClick = [this]{ if (onLens) onLens(2); };
  setZoom(0);
  addChildComponent(back); addChildComponent(dots); addChildComponent(saved);
  saved.fontSize = 12; saved.setActive(true); saved.subLight = false;
  saved.onClick = [this]{ auto& A = App::get(); if (Time::getMillisecondCounter() - A.takeSaved < 400) return; A.takeSaved = 0; saved.setVisible(false); A.shareTake(); };   // (not a tap that was meant for the key under it)
  back.icon = [](Graphics& g, Rectangle<float> r, Colour c){   // all the rings
    g.setColour(c); const auto o = r.getCentre();
    g.drawEllipse(Rectangle<float>(18, 18).withCentre(o), 1.6f); g.drawEllipse(Rectangle<float>(10, 10).withCentre(o), 1.6f); g.fillEllipse(Rectangle<float>(3, 3).withCentre(o)); };
  back.onClick = [this]{ if (onBack) onBack(); };
  dots.onPick = [this](int i){ if (onRing) onRing(i); };
  dots.onName = [this]{ nameRing(&dots, App::get().sel); };
}
void TopBar::Dots::paint(Graphics& g){
  if (n <= 0) return;
  for (int i = 0; i < n; i++){
    const auto c = centre(i); const Colour col = T().ring(i);
    if (i == sel){ g.setColour(col); g.fillEllipse(Rectangle<float>(16, 16).withCentre(c)); g.setColour(T().body); g.drawEllipse(Rectangle<float>(20, 20).withCentre(c), 2); g.setColour(col); g.drawEllipse(Rectangle<float>(24, 24).withCentre(c), 1.6f); }
    else { g.setColour(col.withAlpha(0.6f)); g.fillEllipse(Rectangle<float>(11, 11).withCentre(c)); }
  }
  g.setColour(T().text); g.setFont(T().ui(12, 800)); eui::spaced(g, name, getLocalBounds().toFloat().removeFromBottom(15), Justification::centred, 1.2f);
}
void TopBar::Dots::mouseDown(const MouseEvent& e){ held_ = false; pick(e); startTimer(HOLD_MS); }   // held where it landed: the ring's name
void TopBar::Dots::mouseDrag(const MouseEvent& e){ if (held_) return; if (e.getDistanceFromDragStart() > 8) stopTimer(); pick(e); }   // (its menu is open: the finger that goes there leaves the ring alone)
void TopBar::Dots::timerCallback(){ stopTimer(); if (onName){ held_ = true; phone::tick(); onName(); } }
void TopBar::Dots::pick(const MouseEvent& e){ const int i = at(e.getPosition()); if (i >= 0 && i != sel && onPick){ phone::tick(); onPick(i); } }
Point<float> TopBar::Dots::centre(int i) const { const float w = (float)getWidth() / (float)jmax(1, n); return Rectangle<float>(w, name.isEmpty() ? (float)getHeight() : 29.f).withX((float)i * w).getCentre(); }
int TopBar::Dots::at(Point<int> p) const { return n > 0 ? jlimit(0, n - 1, (int)(p.x / ((float)getWidth() / n))) : -1; }
void TopBar::paint(Graphics& g){
  const auto& t = T();
  if (lens2 && inRing) return;
  auto seg = zRings.getBounds().getUnion((zSong.isVisible() ? zSong : zRing).getBounds()).toFloat().expanded(3);
  g.setColour(Colour(0xff0E0F11)); g.fillRoundedRectangle(seg, 10);
  if (compact) return;
  auto r = getLocalBounds().toFloat();
  g.setColour(t.text); g.setFont(t.ui(12, 800)); eui::spaced(g, "EUCLID", r.withWidth(110), Justification::centredLeft, 4.2f);
  g.setColour(t.quiet); g.setFont(t.ui(13, 500));
  const auto na = nameArea_.toFloat(); const float nw = jmin(na.getWidth() - 18, GlyphArrangement::getStringWidth(g.getCurrentFont(), name_));
  g.drawText(name_, na.withWidth(nw + 2), Justification::centredLeft, true);
  Path c; const float cx = na.getX() + nw + 10, cy = na.getCentreY(); c.startNewSubPath(cx - 4, cy - 2); c.lineTo(cx, cy + 2); c.lineTo(cx + 4, cy - 2);   // tap: the patterns
  g.strokePath(c, PathStrokeType(1.5f, PathStrokeType::curved, PathStrokeType::rounded));
}
void TopBar::mouseUp(const MouseEvent& e){ if (!compact && nameArea_.contains(e.getPosition()) && onPatterns) onPatterns(); }
void TopBar::resized(){
  auto r = getLocalBounds();
  back.setVisible(lens2 && inRing); dots.setVisible(lens2 && inRing); saved.setVisible(false);
  zSong.setVisible(!lens2 && !compact);
  if (lens2){   // a phone upright: RINGS | GRID, or inside a ring: back, a dot per ring
    const bool tight = getWidth() < 500; const int gap = tight ? 6 : 8;   // (upright, the camera of a Pixel sits between SONG and MENU: clearAt)
    play.setBounds(r.removeFromRight(tight ? 62 : 66)); r.removeFromRight(gap);
    classic.setVisible(false); rec.setVisible(false);
    undo.text = String(); undo.icon = [](Graphics& g, Rectangle<float> b, Colour c){
      Path p; p.addCentredArc(b.getCentreX() + 1, b.getCentreY() + 1, 6, 6, 0, -2.4f, 1.6f, true); g.setColour(c); g.strokePath(p, PathStrokeType(1.8f, PathStrokeType::curved, PathStrokeType::rounded));
      Path a; const float x = b.getCentreX() - 6.2f, y = b.getCentreY() - 3.6f; a.addTriangle(x - 3.5f, y - 1, x + 3, y - 3.5f, x + 1, y + 3.5f); g.fillPath(a); };
    undo.setBounds(r.removeFromRight(tight ? 44 : 46)); r.removeFromRight(gap);
    menu.setVisible(!inRing); zRings.setVisible(!inRing); zMatrix.setVisible(!inRing); zRing.setVisible(!inRing);
    if (inRing){ back.setBounds(r.removeFromLeft(48)); r.removeFromLeft(6); dots.setBounds(r); }
    else {
      menu.setBounds(r.removeFromRight(tight ? 54 : 60)); r.removeFromRight(gap);
      zRings.text = "RINGS"; zMatrix.text = "GRID"; zRing.text = "SONG"; const int w = jlimit(44, 56, (r.getWidth() - 6) / 3);
      auto seg = r.removeFromLeft(3 * w).reduced(0, 5).translated(3, 0); for (auto* k : { &zRings, &zMatrix, &zRing }){ k->fontSize = 12.f; k->setBounds(seg.removeFromLeft(w)); }
    }
    nameArea_ = {}; mid_ = inRing ? Rectangle<int>() : Rectangle<int>::leftTopRightBottom(zRing.getRight() + 15, 0, menu.getX() - 10, getHeight());
    return;
  }
  menu.setVisible(true); zRings.setVisible(true); zMatrix.setVisible(true); zRing.setVisible(true);
  play.setBounds(r.removeFromRight(compact ? 66 : 92)); r.removeFromRight(8);
  menu.setBounds(r.removeFromRight(compact ? 58 : 74)); r.removeFromRight(8);
  classic.setVisible(!compact); rec.setVisible(!compact);   // a phone: Menu has them
  undo.text = compact ? String() : String("UNDO");
  undo.icon = compact ? std::function<void(Graphics&, Rectangle<float>, Colour)>([](Graphics& g, Rectangle<float> b, Colour c){
    Path p; p.addCentredArc(b.getCentreX() + 1, b.getCentreY() + 1, 6, 6, 0, -2.4f, 1.6f, true); g.setColour(c); g.strokePath(p, PathStrokeType(1.8f, PathStrokeType::curved, PathStrokeType::rounded));
    Path a; const float x = b.getCentreX() - 6.2f, y = b.getCentreY() - 3.6f; a.addTriangle(x - 3.5f, y - 1, x + 3, y - 3.5f, x + 1, y + 3.5f); g.fillPath(a); }) : nullptr;
  undo.setBounds(r.removeFromRight(compact ? 44 : 84)); r.removeFromRight(8);
  if (!compact){ rec.setBounds(r.removeFromRight(76)); r.removeFromRight(8); classic.setBounds(r.removeFromRight(96)); r.removeFromRight(12); r.removeFromLeft(118); }
  const int w = compact ? jmin(56, (r.getWidth() - 12) / 3) : jlimit(56, 70, (r.getWidth() - 110) / 4);
  auto seg = r.removeFromLeft(w * (compact ? 3 : 4)).reduced(0, compact ? 5 : 4).translated(3, 0);
  zRings.fontSize = zMatrix.fontSize = zRing.fontSize = compact ? 9.5f : 10.5f;
  zMatrix.text = compact ? "GRID" : "MATRIX"; zRing.text = "RING";
  for (auto* k : { &zRings, &zMatrix, &zRing }) k->setBounds(seg.removeFromLeft(w));
  if (!compact) zSong.setBounds(seg.removeFromLeft(w));
  nameArea_ = compact ? Rectangle<int>() : r.withLeft(zSong.getRight() + 19);
  mid_ = compact ? Rectangle<int>::leftTopRightBottom(zRing.getRight() + 15, 0, undo.getX() - 10, getHeight()) : Rectangle<int>();
}
void TopBar::tick(){
  const View& v = App::get().view;
  const String n = (v.pattern.isNotEmpty() ? v.pattern : String("Untitled")) + juce::String(juce::CharPointer_UTF8("  \xc2\xb7  ")) + v.key;
  if (n != name_){ name_ = n; repaint(); }
  const String p = App::get().playing() ? "STOP" : "PLAY";
  play.armed = App::get().recMoves; if (play.wasArmed != play.armed){ play.wasArmed = play.armed; play.repaint(); }
  if (play.text != p){ play.text = p; play.setActive(App::get().playing()); play.repaint(); }
  undo.setAlpha(App::get().canUndo() ? 1.f : 0.45f);
  rec.setActive(App::get().recording());
  const String rt = compact && v.rec ? App::recTime(v) : String();
  if (const String t = App::recLeft(v) >= 0 ? App::recTime(v) : String("REC"); rec.text != t){ rec.text = t; rec.repaint(); }
  if (play.sub != rt){ play.sub = rt; play.repaint(); }
  auto& A = App::get(); const bool sv = A.takeSaved && !A.recording() && Time::getMillisecondCounter() - A.takeSaved < SAVED_MS;
  if (const String s = A.takeFull ? String(CharPointer_UTF8("ENDED \xc2\xb7 10:00")) : String(); saved.sub != s){ saved.sub = s; saved.repaint(); }
  if (sv != saved.isVisible()){ saved.setVisible(sv); if (sv){ const int right = compact ? play.getX() - 8 : rec.getRight(), w = compact && !inRing ? right - jmin(menu.getX(), undo.getX()) + 6 : 134; saved.setBounds(right - w, 0, w, getHeight()); saved.toFront(false); }   // (MENU and UNDO together: on its side the chords come right up to them)
    dots.setVisible(lens2 && inRing && !sv); }
  const int dn = (int)v.rings.size(), ds = App::get().sel;
  String rn = ds >= 0 && ds < dn ? v.rings[(size_t)ds].name.toUpperCase() : String();
  if (const auto& on = App::get().view.on; rn.isNotEmpty() && isPositiveAndBelow(ds, (int)on.size()) && on[(size_t)ds] >= 0 && on[(size_t)ds] != App::get().view.part) rn << String(CharPointer_UTF8(" \xc2\xb7 ")) << blocks::letter(on[(size_t)ds]);   // (on another part's block: whose)
  if (dn != dots.n || ds != dots.sel || rn != dots.name){ dots.n = dn; dots.sel = ds; dots.name = rn; dots.repaint(); }
}
// OSC out: where to send what's playing (TouchDesigner, Resolume, Max... on the same network)
AlertWindow* makeOscDialog(bool low){   // low: a phone on its side, where the fields and the keys need the height
  auto& A = App::get();
  const String now = A.oscOn() ? "Sending to " + A.oscHost() + ":" + String(A.oscPort()) + " (" + String(A.oscSent()) + " messages so far)." : String("Off.");
  auto* aw = new AlertWindow("OSC out",
    low ? "Sends what plays to a computer on this Wi-Fi. " + now
    : "Sends every hit, the beat, each ring's level and LFOs, the macros and the chord to a computer on this Wi-Fi. "
    "In TouchDesigner, the Euclid starter (td/ in the project) listens on 9000.\n\n"
    "The address: on Windows, ipconfig shows it (IPv4 Address). One ending in .255 reaches every computer on the network.\n\n" + now,
    MessageBoxIconType::NoIcon);
  aw->addTextEditor("host", A.oscHost().isNotEmpty() ? A.oscHost() : String("192.168.1."), "Computer's address");
  aw->addTextEditor("port", String(A.oscPort()), "Port");
  aw->addTextEditor("lead", String(A.oscLead()), "Sent early, ms (for the visuals' delay)");
  if (auto* t = aw->getTextEditor("host")) t->setKeyboardType(TextInputTarget::decimalKeyboard);
  for (auto* k : { "port", "lead" }) if (auto* t = aw->getTextEditor(k)){ t->setInputRestrictions(5, "0123456789"); t->setKeyboardType(TextInputTarget::numericKeyboard); }
  aw->addButton("SEND", 1, KeyPress(KeyPress::returnKey));
  if (A.oscOn()) aw->addButton("STOP", 2);
  aw->addButton("CANCEL", 0, KeyPress(KeyPress::escapeKey));
  return aw;
}
static void oscDialog(){
  auto* on = Desktop::getInstance().getDisplays().getPrimaryDisplay(); auto* aw = makeOscDialog(on && on->totalArea.getHeight() < 500);
  aw->enterModalState(true, ModalCallbackFunction::create([aw](int r){
    if (r == 2) App::get().setOsc(false);
    if (r != 1) return;
    const String host = aw->getTextEditorContents("host").trim();
    const int port = aw->getTextEditorContents("port").getIntValue(), lead = aw->getTextEditorContents("lead").getIntValue();
    if (!App::get().setOsc(true, host, port, lead)){
      static ScopedMessageBox box;
      box = AlertWindow::showScopedAsync(MessageBoxOptions().withIconType(MessageBoxIconType::NoIcon).withTitle("OSC out").withMessage("Couldn't send to " + host + ":" + String(port)
              + ". The address is the computer's on this Wi-Fi (like 192.168.1.20); the port 1 to 65534.").withButton("OK"), nullptr);
    }
  }), true);
  clearOfKeyboard(*aw);
}

// MENU's last line: how busy the phone is, and beside it the times it ran out of sound; a tap there sets them back to 0 (the menu stays)
struct SoundLine : public PopupMenu::CustomComponent, private Timer {
  SoundLine() : PopupMenu::CustomComponent(false) { startTimerHz(4); }
  static String cpu(){ return "CPU " + String((int)std::round(App::get().view.cpu * 100)) + String(CharPointer_UTF8("%  \xc2\xb7  ")) + String((int)App::get().sampleRate()) + " Hz"; }
  static String drops(){ return "DROPOUTS " + String(App::get().dropouts()); }
  static Font font(){ return LookAndFeel::getDefaultLookAndFeel().getPopupMenuFont(); }
  static float wide(const String& s){ return GlyphArrangement::getStringWidth(font(), s); }
  Rectangle<float> right() const { return getLocalBounds().toFloat().withTrimmedLeft(jmax(0.f, getWidth() - wide(drops()) - 28)); }   // the part that takes a tap
  void getIdealSize(int& w, int& h) override { w = roundToInt(14 + wide(cpu()) + 26 + wide(drops()) + 20); h = 44; }
  void paint(Graphics& g) override {
    auto r = getLocalBounds().toFloat(); const Colour c = findColour(PopupMenu::textColourId);
    g.setFont(font()); g.setColour(c.withMultipliedAlpha(0.5f)); g.drawText(cpu(), r.withTrimmedLeft(14), Justification::centredLeft, false);
    g.setColour(c.withMultipliedAlpha(down_ ? 0.5f : 1.f)); g.drawText(drops(), r.withTrimmedRight(14), Justification::centredRight, false);
  }
  void mouseDown(const MouseEvent& e) override { down_ = right().contains(e.position); repaint(); }
  void mouseUp(const MouseEvent& e) override { if (down_ && right().contains(e.position)) App::get().clearDropouts(); down_ = false; repaint(); }
private:
  void timerCallback() override { if (const String s = cpu() + drops(); s != said_){ said_ = s; repaint(); } }
  bool down_ = false; String said_;
};
// what you play with, what's set once, what's there to read: a column each, or read on into more of them on a screen on its side
PopupMenu TopBar::menuItems() const {
  PopupMenu m; auto& A = App::get();
  auto line = [](PopupMenu& to, int id, const String& s, const String& small = {}, std::unique_ptr<PopupMenu> inside = {}){ PopupMenu::Item i(s); i.itemID = id; i.shortcutKeyDescription = small; i.subMenu = std::move(inside); to.addItem(std::move(i)); };
  line(m, 6, "Patterns...");
  { auto d = std::make_unique<PopupMenu>(); const auto names = App::demos(); for (int i = 0; i < names.size(); i++) line(*d, 400 + i, names[i]); line(m, 0, "Demos", {}, std::move(d)); }   // two songs, and a genre each
  { auto e = std::make_unique<PopupMenu>(); const auto names = euclid::patchNames(); for (int i = 0; i < (int)names.size(); i++) line(*e, 600 + i, juce::String(names[(size_t)i])); line(m, 0, "Evolving", {}, std::move(e)); }   // a generator each, changing as they play
  { auto r = std::make_unique<PopupMenu>(); const auto rs = App::rhythms(); const String dot(CharPointer_UTF8("  \xc2\xb7  ")); for (int i = 0; i < rs.size(); i++) line(*r, 500 + i, rs[i].upToFirstOccurrenceOf(dot, false, false), rs[i].fromFirstOccurrenceOf(dot, false, false)); line(m, 0, "Rhythms", "for rings 1 to 4", std::move(r)); }   // Euclid's own: cinquillo, dub, break, DnB...
  line(m, 9, "Generative", "new each time");
  if (compact) line(m, 7, A.recording() ? "Stop recording" : "Record");
  if (!lens2) m.addItem(2, "Evolve", true, A.view.evolve);   // (a phone: on RANDOM)
  line(m, 13, "Export...");
  m.addColumnBreak();
  { PopupMenu::Item i("Show what moves"); i.itemID = 14; i.isTicked = A.showMoves; i.action = []{ App::get().setShowMoves(!App::get().showMoves); }; m.addItem(std::move(i)); }
  line(m, 4, "MIDI...");
  if (A.oscOn()) line(m, 11, "OSC out", A.oscHost()); else line(m, 11, "OSC out...");
  line(m, 1, "Audio settings...");
  line(m, 5, "Classic screen");
  m.addSeparator();
  line(m, 8, "How it works");
  line(m, 12, "About");
  line(m, 10, "Crash reports...");
  m.addCustomItem(3, std::make_unique<SoundLine>(), nullptr, SoundLine::cpu() + ", " + SoundLine::drops());
  return m;
}
void TopBar::showMenu(){
  auto m = menuItems(); SafePointer<TopBar> self(this);
  List::show(m, &menu, [self](int r){
    if (r == 2) App::get().setEvolve(App::get().view.evolve ? 0 : 4);
    if (r >= 500 && r < 500 + App::rhythms().size()) App::get().applyRhythm(r - 500);
    if (r == 9) App::get().loadGenerative();
    if (r >= 400 && r < 400 + App::demos().size()){ auto& A = App::get(); A.loadPreset(A.demos()[r - 400]); if (A.view.pieceOn && self && self->onSong) self->onSong(); if (!A.playing()) A.play(); }   // (a whole song: on its own page, so you see it go by)
    if (r >= 600 && r < 600 + (int)euclid::patchNames().size()){ App::get().loadPreset(juce::String(euclid::patchNames()[(size_t)(r - 600)])); if (!App::get().playing()) App::get().play(); }
    if (r == 5 && self && self->onClassic) self->onClassic();
    if (r == 6 && self && self->onPatterns) self->onPatterns();
    if (r > 0) crash::crumb("menu " + String(r));
    if (r == 8 && self && self->onGuide) self->onGuide();
    if (r == 10) shareCrashes(crash::reports());
    if (r == 11) oscDialog();
    if (r == 12 && self) showAbout(self->getTopLevelComponent());
    if (r == 7){ App::get().toggleRec(); App::get().refresh(); }
    if (r == 4 && self) showMidi(self->getTopLevelComponent());
    if (r == 13 && self) showExport(self->getTopLevelComponent());
    if (r == 1 && self) showAudioPage(self->getTopLevelComponent());
  });
}

// =================================================================================================================
// Deck
static Param tensionParam(){
  Param p; p.label = "Tension"; p.lo = 0; p.hi = 1; p.def = 0.3; p.step = 0.01; p.fmt = pct;
  p.get = [](const Engine& E, const Sound&){ return E.harm.tension; };
  p.set = [](Engine& E, Sound&, double v){ E.harm.tension = v; E.harmTouched(false, App::get().playing()); };
  return p;
}
static Param colourParam(){
  Param p; p.label = "Colour"; p.lo = 0; p.hi = 1; p.def = 0.35; p.step = 0.01; p.fmt = pct;
  p.get = [](const Engine& E, const Sound&){ return E.harm.colour; };
  p.set = [](Engine& E, Sound&, double v){ E.harm.colour = v; E.harmTouched(false, App::get().playing()); };
  return p;
}
// ----- Guide -----
Guide::Guide() : vb_(this, [this]{ if (!isVisible() || steps_.empty()) return;
  if (const auto w = steps_[(size_t)at_].where().toFloat(); w != to_){ to_ = w; repaint(); }   // (what it points at may still be on its way)
  if (euclid::LiveBus::wallNow() - t0_ < 0.4) repaint(); }) { setAlwaysOnTop(true); }
void Guide::start(std::vector<Step> s){
  steps_ = std::move(s); at_ = 0; if (steps_.empty()) return;
  to_ = from_ = steps_[0].where().toFloat(); t0_ = euclid::LiveBus::wallNow(); setVisible(true); toFront(false); repaint();
}
Rectangle<float> Guide::hole() const {   // the light moves from one thing to the next
  const float u = (float)jlimit(0.0, 1.0, (euclid::LiveBus::wallNow() - t0_) / 0.32), e = u * u * (3 - 2 * u);
  return Rectangle<float>(from_.getX() + (to_.getX() - from_.getX()) * e, from_.getY() + (to_.getY() - from_.getY()) * e,
                          from_.getWidth() + (to_.getWidth() - from_.getWidth()) * e, from_.getHeight() + (to_.getHeight() - from_.getHeight()) * e);
}
void Guide::next(){
  if (at_ + 1 >= (int)steps_.size()){ finish(); return; }
  from_ = hole(); at_++; to_ = steps_[(size_t)at_].where().toFloat(); t0_ = euclid::LiveBus::wallNow(); repaint();
}
void Guide::finish(){ setVisible(false); if (onDone) onDone(); }
void Guide::paint(Graphics& g){
  if (steps_.empty()) return;
  const auto& t = T(); const auto h = hole().expanded(8);
  Path dim; dim.addRectangle(getLocalBounds().toFloat()); dim.addRoundedRectangle(h, 16); dim.setUsingNonZeroWinding(false);
  g.setColour(Colour(0xe6050607)); g.fillPath(dim);
  g.setColour(t.accent); g.drawRoundedRectangle(h, 16, 2.f);
  const Step& S = steps_[(size_t)at_];
  const float W = (float)getWidth(), cw = jmin(W - 32, 420.f), chh = 168;
  const bool below = h.getCentreY() < getHeight() * 0.5f;
  float cy = below ? h.getBottom() + 14 : h.getY() - 14 - chh; cy = jlimit(12.f, (float)getHeight() - chh - 12, cy);
  auto card = Rectangle<float>((W - cw) / 2, cy, cw, chh);
  g.setColour(t.key); g.fillRoundedRectangle(card, 16); g.setColour(t.keyLine); g.drawRoundedRectangle(card.reduced(0.5f), 16, 1);
  auto in = card.reduced(18, 14);
  g.setColour(t.quiet); g.setFont(t.mono(10, 600)); eui::spaced(g, String(at_ + 1) + " / " + String((int)steps_.size()), in.removeFromTop(14), Justification::centredLeft, 1.2f);
  g.setColour(t.text); g.setFont(t.ui(19, 800)); g.drawText(S.title, in.removeFromTop(28), Justification::centredLeft, true);
  auto row = in.removeFromBottom(36); in.removeFromBottom(6);
  g.setColour(t.text.withAlpha(0.85f)); g.setFont(t.ui(13.5f, 500)); g.drawFittedText(S.body, in.toNearestInt(), Justification::topLeft, 4, 0.9f);
  next_ = row.removeFromRight(110); skip_ = row.removeFromLeft(80);
  g.setColour(t.accent); g.fillRoundedRectangle(next_, 10);
  g.setColour(Colours::white); g.setFont(t.ui(12, 800)); eui::spaced(g, at_ + 1 >= (int)steps_.size() ? "LET'S PLAY" : "NEXT", next_, Justification::centred, 1.4f);
  if (at_ + 1 < (int)steps_.size()){ g.setColour(t.quiet); g.setFont(t.ui(12, 700)); eui::spaced(g, "SKIP", skip_, Justification::centredLeft, 1.4f); }
}
void Guide::mouseUp(const MouseEvent& e){
  const auto p = e.position;
  if (skip_.expanded(8).contains(p) && at_ + 1 < (int)steps_.size()) finish();
  else next();   // anywhere else: on to the next
}

// ----- FaderBank -----
FaderBank::FaderBank(){
  { Param p = tensionParam(); p.label = {}; f_[0] = std::make_unique<HwFader>(p); }   // (the keys say which)
  for (int k = 0; k < 4; k++){ Param p = globalP({}, "m" + std::to_string(k + 1)); f_[(size_t)k + 1] = std::make_unique<HwFader>(p); }
  for (int k = 0; k < 5; k++){
    f_[(size_t)k]->upright = false; addChildComponent(*f_[(size_t)k]); f_[(size_t)k]->addMouseListener(this, false);
    HwKey& K = k_[(size_t)k]; K.kind = HwKey::Seg; K.text = k == 0 ? "TENSION" : "M" + String(k); K.fontSize = 13; addAndMakeVisible(K);   // (12 px)
    if (k > 0) K.dot = T().knob(k - 1);
    K.onClick = [this, k]{ if (k > 0 && k == active && onAgain) onAgain(k - 1); else setActive(k); };
  }
  setActive(0);
}
void FaderBank::setActive(int k){
  crash::crumb("bank " + String(k));
  active = jlimit(0, 4, k);
  for (int j = 0; j < 5; j++){ f_[(size_t)j]->setVisible(j == active); k_[(size_t)j].setActive(j == active); }
  if (active > 0 && onTouch){ onTouch(active - 1, true); onTouch(active - 1, false); }   // chosen: the rings it moves show for a moment
}
void FaderBank::resized(){
  auto r = getLocalBounds(); const int kw = jlimit(24, 32, (getWidth() - 220) / 4);
  for (int k = 0; k < 5; k++){ k_[(size_t)k].setBounds(r.removeFromLeft(k == 0 ? jmax(62, kw * 2 + 6) : kw).reduced(0, 3)); r.removeFromLeft(4); }
  r.removeFromLeft(4);
  for (auto& f : f_) f->setBounds(r);
}
void FaderBank::mouseDown(const MouseEvent& e){ if (active > 0 && e.eventComponent == f_[(size_t)active].get() && onTouch) onTouch(active - 1, true); }
void FaderBank::mouseUp(const MouseEvent& e){ if (active > 0 && e.eventComponent == f_[(size_t)active].get() && onTouch) onTouch(active - 1, false); }

static Param djParam(){
  return masterP("DJ", -100, 100, 0, 1, [](const Sound& S){ return S.master.dj; }, [](Sound& S, double v){ S.master.dj = v; },
                 [](double v){ return v < -1 ? "LP " + String((int)-v) : v > 1 ? "HP " + String((int)v) : String("OFF"); });
}
Deck::Deck(){
  App::get().watch(this);
  for (auto* k : { &back, &evolve, &fill, &flow, &freeze, &deja, &keep, &rnd }) addAndMakeVisible(k);
  // Keep that: what every ring sounding just played becomes its steps (one undo puts them back)
  keep.onClick = [this]{ int k = 0; const double h = App::get().heardNow(); App::get().edit([&k, h](Engine& E, Sound&){ k = E.keepThatAll(h); }); if (k > 0 && onKeep) onKeep(k); };
  // Deja vu: tap locks the last bars into a loop (0.5), tap again lets go; the master's knobs set how much and how long
  deja.led = true;
  deja.onClick = []{ App::get().edit([](Engine& E, Sound&){ E.dejaVu = E.dejaVu > 0 ? 0.0 : 0.5; }, false); };
  addChildComponent(rec); addChildComponent(more);
  rec.fontSize = more.fontSize = 10;
  rec.onClick = []{ App::get().toggleRec(); App::get().refresh(); };
  rec.icon = [](Graphics& g, Rectangle<float> r, Colour){ g.setColour(Colour(0xffFF5D7D)); g.fillEllipse(r.withSizeKeepingCentre(8, 8)); };
  more.onClick = [this]{ if (onMore) onMore(); };
  back.fontSize = evolve.fontSize = 9.5f;
  back.onClick = []{ App::get().randomBack(); };
  evolve.onClick = []{ App::get().setEvolve(App::get().view.evolve ? 0 : 4); }; evolveKey(evolve);
  fill.sub = "HOLD";
  fill.onDown = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = true; }, false); };
  fill.onUp = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = false; }, false); };
  flow.led = freeze.led = true;
  flow.onClick = []{ App::get().edit([](Engine& E, Sound&){ E.flowOn = !E.flowOn; }, false); };
  freeze.onClick = []{ App::get().edit([](Engine& E, Sound&){ E.frozen = !E.frozen; }, false); };
  rnd.onClick = []{ App::get().randomize(); };
  rnd.onHold = []{ App::get().randomBack(); }; evolveKey(rnd);
  // deja vu: tap to loop (and again to let go), drag up and down for how much, hold for how many bars
  deja.onDown = [this]{ deja0_ = App::get().view.dejaVu; };
  deja.onDrag = [this](Point<float> m){
    double v = jlimit(0.0, 1.0, deja0_ - m.y / 160.0 + m.x / 400.0);
    if (std::abs(v - 0.5) < 0.04) v = 0.5;   // the middle catches: the exact loop
    App::get().edit([v](Engine& E, Sound&){ E.dejaVu = v; }, false);
  };
  deja.onHold = [this]{ dejaLoop(); };
  tension = std::make_unique<HwFader>(tensionParam()); dj = std::make_unique<HwFader>(djParam());
  addAndMakeVisible(*tension); addAndMakeVisible(*dj);
}
int Deck::everyNow(){ const View& v = App::get().view; if (v.evolve) for (int k = 1; k < 5; k++) if (EVERY[k] == v.evolveBars) return k; return 0; }
void Deck::evolveKey(HwKey& k){
  k.onDown = [this]{ ev0_ = everyNow(); };
  k.onDrag = [this, &k](Point<float> m){ if (&k == &evolve || phone) evolveDrag(k, m); };
  k.onUp = [this]{ if (evAt_ < 0) return; evAt_ = -1; tick(); if (onSay) onSay({}, {}); };
}
// To the right is more often, to the left less; from off either way turns it on, because RANDOM is by the screen's edge (what's left of the
// screen there shares the steps). Up and down too, as Deja vu's
void Deck::evolveDrag(HwKey& k, Point<float> m){
  auto* top = getTopLevelComponent(); const float room = (float)(top->getWidth() - top->getLocalPoint(this, k.getBounds().getCentre()).x) - 6, st = 24, right = ev0_ < 4 ? jlimit(9.f, st, room / (float)(4 - ev0_)) : st;
  const float d = std::abs(m.x) < std::abs(m.y) ? -m.y / st : m.x > 0 ? m.x / right : (ev0_ == 0 ? -m.x : m.x) / st;
  const int to = jlimit(0, 4, ev0_ + roundToInt(d)); if (to == evAt_) return;
  if (evAt_ >= 0 || to != ev0_){ App::get().setEvolve(EVERY[to]); phone::tick(); }
  evAt_ = to; tick();
  const View& v = App::get().view; const String deja = String(CharPointer_UTF8("D\xc3\x89J\xc3\x80 VU"));
  if (onSay) onSay(v.evolveWaits == Engine::WaitsDeja ? "Waits while " + deja + " loops" : v.evolveWaits == Engine::WaitsFreeze ? String("Waits while FREEZE is on") : v.evolveWaits == Engine::WaitsRings ? String("Waits for steps it can change") : String(), k.getBounds());
}
void Deck::dejaLoop(){
  PopupMenu m; const int cur = App::get().view.dejaLen;
  for (int b : { 1, 2, 4, 8, 16 }) m.addItem(b, String(b) + (b > 1 ? " bars" : " bar"), true, b == cur);
  List::show(m, &deja, [](int b){ if (b > 0) App::get().edit([b](Engine& E, Sound&){ E.dejaLen = b; }, false); });
}
void Deck::paint(Graphics& g){
  if (phone) return;
  printed(g, "Perform", capPerform_.toFloat(), T().quiet, 9.5f);
}
void Deck::resized(){
  auto r = getLocalBounds();
  tension->upright = dj->upright = !phone;
  rec.setVisible(phone && !keys); more.setVisible(phone && !keys); back.setVisible(!phone); evolve.setVisible(!phone);
  flow.led = freeze.led = !phone;   // a phone's five narrow pads: lit is enough
  flow.setVisible(!keys); freeze.setVisible(!keys); tension->setVisible(!keys); dj->setVisible(!keys);
  for (auto* k : { &fill, &deja, &keep, &rnd }) k->centred = keys;
  deja.text = juce::String(juce::CharPointer_UTF8("D\xc3\x89J\xc3\x80")) + (keys ? "\n" : " ") + "VU";
  if (keys){   // a phone: four keys, all as wide
    capPerform_ = {};
    const int g = 6, w = (r.getWidth() - 3 * g) / 4; int x = r.getX() + (r.getWidth() - 4 * w - 3 * g) / 2;
    for (auto* k : { &fill, &deja, &keep, &rnd }){ k->setBounds(x, r.getY(), w, r.getHeight()); k->fontSize = 13; k->sub = {}; x += w + g; }
    return;
  }
  if (!phone){
    capPerform_ = r.removeFromTop(14); r.removeFromTop(8);
    auto row = r.removeFromTop(44); const int w = (row.getWidth() - 8) / 2;
    back.setBounds(row.removeFromLeft(w)); evolve.setBounds(row.removeFromRight(w)); r.removeFromTop(8);
    const int ph = jlimit(34, 54, (r.getHeight() - 110) / 6 - 8);
    for (auto* p : { &fill, &flow, &freeze, &deja, &keep, &rnd }){ p->setBounds(r.removeFromTop(ph)); r.removeFromTop(8); }
    r.removeFromTop(6);
    const int fw = (r.getWidth() - 8) / 2;
    tension->setBounds(r.removeFromLeft(fw)); dj->setBounds(r.removeFromRight(fw));
  } else {
    capPerform_ = {};
    const int g = 8, w = (r.getWidth() - 3 * g) / 4;
    const int ex = jlimit(0, 160, r.getHeight() - 176);   // more room (a phone on its side): bigger keys and pads
    auto row = r.removeFromTop(42 + ex / 5); int x = row.getX();
    for (auto* k : { &rec, &more }){ k->setBounds(x, row.getY(), 2 * w + g, row.getHeight()); x += 2 * (w + g); }
    r.removeFromTop(g);
    row = r.removeFromTop(50 + ex * 2 / 5); x = row.getX(); const int w5 = (row.getWidth() - 5 * 6) / 6;
    for (auto* k : { &fill, &flow, &freeze, &deja, &keep, &rnd }){ k->setBounds(x, row.getY(), w5, row.getHeight()); k->fontSize = 9.5f; x += w5 + 6; }
    rnd.sub = {}; fill.sub = {};
    r.removeFromTop(g);
    tension->setBounds(r.removeFromTop(32 + ex / 10)); r.removeFromTop(4); dj->setBounds(r.removeFromTop(32 + ex / 10));
  }
}
void Deck::tick(){
  const View& v = App::get().view;
  {   // Evolve, on its key: lit, how often along its foot, and in words while it's dragged
    const bool on = v.evolve; const int e = everyNow(); const String word = evAt_ < 0 ? String() : evAt_ == 0 ? String("OFF") : String(EVERY[evAt_]) + (EVERY[evAt_] > 1 ? " BARS" : " BAR");
    auto say = [&](HwKey& k, const String& own, const String& small){ const String tx = word.isNotEmpty() ? word : own; const float lv = on ? (float)e / 4 : -1.f; const bool w = v.evolveWaits != 0;
      k.setActive(on); if (k.text != tx || k.sub != small || k.level != lv || k.waits != w){ k.text = tx; k.sub = small; k.level = lv; k.waits = w; k.repaint(); } };
    if (phone) say(rnd, "RANDOM", keys && (on || evAt_ >= 0) ? "EVOLVE" : ""); else { say(evolve, "EVOLVE", {}); rnd.setActive(false); if (rnd.level >= 0){ rnd.level = -1; rnd.text = "RANDOM"; rnd.sub = {}; } }
  }
  fill.setActive(v.fill); flow.setActive(v.flow); freeze.setActive(v.frozen); rec.setActive(App::get().recording());
  deja.setActive(v.dejaVu > 0);
  { const float lv = keys && v.dejaVu > 0 ? (float)v.dejaVu : -1.f; if (lv != deja.level){ deja.level = lv; deja.repaint(); } }
  const String ds = v.dejaVu > 0 && !phone ? String(v.dejaLen) + (v.dejaLen > 1 ? " BARS" : " BAR") : String();
  if (deja.sub != ds || deja.led != (ds.isEmpty() && !phone)){ deja.sub = ds; deja.led = ds.isEmpty() && !phone; deja.repaint(); }
  back.setAlpha(v.randomDepth > 0 ? 1.f : 0.45f);
}

// =================================================================================================================
// Ribbon
Rectangle<float> Ribbon::cell(int k) const {
  auto r = getLocalBounds().toFloat().reduced(4);
  if (showXY) r.removeFromRight(56);
  const float gap = 5, w = (r.getWidth() - gap * 3) / 4;
  return { r.getX() + k * (w + gap), r.getY(), w, r.getHeight() };
}
void Ribbon::hold(int k){
  if (k < 0 || k >= (int)chords_.size() || chords_[(size_t)k].idx < 0) return;
  App::get().rerollChord(chords_[(size_t)k].idx);
  chords_ = App::get().chordsAhead(forBar_, 4); repaint();
}
void Ribbon::timerCallback(){
  if (down_ < 0){ stopTimer(); return; }
  if (!rolled_ && Time::getMillisecondCounterHiRes() / 1000 - holdT0_ > 0.6){ rolled_ = true; hold(down_); }
  repaint();
}
void Ribbon::mouseUp(const MouseEvent&){
  if (xyDrag_){ xyDrag_ = false; return; }
  const int k = down_; down_ = -1; stopTimer();
  if (k >= 0 && !rolled_ && k < (int)chords_.size()) App::get().hearChord(chords_[(size_t)k].bar);
  rolled_ = false; repaint();
}
Rectangle<float> Ribbon::xyArea() const { return showXY ? getLocalBounds().toFloat().removeFromRight(56).reduced(4) : Rectangle<float>(); }
void Ribbon::tick(){
  const View& v = App::get().view;
  const juce::uint32 now = Time::getMillisecondCounter();
  const juce::uint32 gen = App::get().patternGen();   // (another pattern may well be at the same bar: a stopped one always is)
  if (v.bar != forBar_ || gen != forGen_ || now - lastAsk_ > 2000){ const bool bar = v.bar != forBar_; forBar_ = v.bar; forGen_ = gen; lastAsk_ = now; auto next = App::get().chordsAhead(v.bar, 4);
    const bool same = !bar && next.size() == chords_.size() && std::equal(next.begin(), next.end(), chords_.begin(), [](const App::ChordAt& a, const App::ChordAt& b){ return a.name == b.name && a.bar == b.bar && a.bars == b.bars && a.idx == b.idx; }); chords_ = std::move(next); if (!same) repaint(); }
}
void Ribbon::frame(const LiveState& s){
  const double st = s.stepAt(LiveBus::wallNow());
  if (std::abs(st - step_) > 0.05 || (s.x != x_ && !xyDrag_) || (s.y != y_ && !xyDrag_)){
    const bool xy = showXY && !xyDrag_ && (s.x != x_ || s.y != y_); step_ = st; if (!xyDrag_){ x_ = s.x; y_ = s.y; }
    if (xy || down_ >= 0) repaint(); else repaint(cell(0).withTop(cell(0).getBottom() - 14).getSmallestIntegerContainer()); }   // (only its bar moves)
}
void Ribbon::paint(Graphics& g){
  const auto& t = T();
  g.fillAll(t.screen);
  auto r = getLocalBounds().toFloat().reduced(4);
  if (showXY) r.removeFromRight(56);
  const int n = 4; const float gap = 5, w = (r.getWidth() - gap * (n - 1)) / n;
  static const char* tag[4] = { "", "NEXT", "+2", "+3" };
  for (int k = 0; k < n; k++){
    auto c = Rectangle<float>(r.getX() + k * (w + gap), r.getY(), w, r.getHeight());
    const bool has = k < (int)chords_.size();
    const bool slim = c.getHeight() < 34;   // in the top bar (a phone on its side)
    if (k == 0 && has){
      g.setColour(t.sText); g.fillRoundedRectangle(c, 6);
      g.setColour(Colour(0xff0C0D0E)); g.setFont(t.mono(c.getHeight() >= 42 ? 16.f : slim ? 13.f : 14.f, 500));
      g.drawText(chords_[0].name, c.reduced(slim ? 10 : 12, 0).withTrimmedBottom(slim ? 5 : 10), Justification::centredLeft, true);
      const double from = chords_[0].bar * 16.0, len = jmax(1, chords_[0].bars) * 16.0;
      const float u = step_ >= 0 ? (float)jlimit(0.0, 1.0, (step_ - from) / len) : 0.f;
      auto pr = slim ? Rectangle<float>(c.getX() + 10, c.getBottom() - 5, c.getWidth() - 20, 2) : Rectangle<float>(c.getX() + 12, c.getBottom() - 12, c.getWidth() - 24, 3);
      g.setColour(Colour(0xffB9BCC1)); g.fillRoundedRectangle(pr, 1.5f); g.setColour(Colour(0xff0C0D0E)); g.fillRoundedRectangle(pr.withWidth(pr.getWidth() * u), 1.5f);
    } else {
      g.setColour(t.sLine); g.drawRoundedRectangle(c.reduced(0.5f), 6, 1);
      if (has){
        const bool tall = c.getHeight() >= 42;
        g.setColour(t.sText.withAlpha(k == 1 ? 0.9f : k == 2 ? 0.65f : 0.45f)); g.setFont(t.mono(tall ? 16.f : slim ? 13.f : 14.f, 500));
        g.drawText(chords_[(size_t)k].name, c.reduced(slim ? 10.f : 12.f, 0).withTrimmedBottom(tall ? 14.f : slim ? 1.f : 0.f), Justification::centredLeft, true);
        if (tall) printed(g, tag[k], c.reduced(12, 0).withTop(c.getBottom() - 15).withHeight(10), t.sQuiet, 8);
      } else if (k == 0){ printed(g, "No chords", c.reduced(12, 0), t.sQuiet, 9); }
    }
  }
  if (down_ >= 0 && down_ < (int)chords_.size() && chords_[(size_t)down_].idx >= 0){   // held: drawing it again
    const float u = (float)jlimit(0.0, 1.0, (Time::getMillisecondCounterHiRes() / 1000 - holdT0_) / 0.6);
    auto c = cell(down_); g.setColour(t.knob(2)); g.fillRoundedRectangle(c.getX() + 2, c.getBottom() - 4, (c.getWidth() - 4) * u, 3, 1.5f);
  }
  if (showXY){
    auto a = xyArea();
    g.setColour(t.sLine); g.drawRoundedRectangle(a, 6, 1);
    g.drawLine(a.getCentreX(), a.getY() + 5, a.getCentreX(), a.getBottom() - 5, 1); g.drawLine(a.getX() + 5, a.getCentreY(), a.getRight() - 5, a.getCentreY(), 1);
    const Point<float> p(a.getX() + 6 + x_ * (a.getWidth() - 12), a.getBottom() - 6 - y_ * (a.getHeight() - 12));
    g.setColour(Colours::white.withAlpha(0.25f)); g.fillEllipse(p.x - 8, p.y - 8, 16, 16);
    g.setColour(Colours::white); g.fillEllipse(p.x - 4, p.y - 4, 8, 8);
  }
}
void Ribbon::xyAt(Point<float> p){
  auto a = xyArea();
  x_ = jlimit(0.f, 1.f, (p.x - a.getX() - 6) / jmax(1.f, a.getWidth() - 12));
  y_ = jlimit(0.f, 1.f, (a.getBottom() - 6 - p.y) / jmax(1.f, a.getHeight() - 12));
  App::get().xyMove(x_, y_); repaint();
}
void Ribbon::mouseDown(const MouseEvent& e){
  xyDrag_ = showXY && xyArea().expanded(6).contains(e.position);
  if (xyDrag_){ App::get().gesture(); xyAt(e.position); return; }
  down_ = -1; rolled_ = false;
  for (int k = 0; k < 4; k++) if (cell(k).contains(e.position) && k < (int)chords_.size()){ down_ = k; holdT0_ = Time::getMillisecondCounterHiRes() / 1000; startTimerHz(30); }
}
void Ribbon::mouseDrag(const MouseEvent& e){ if (xyDrag_) xyAt(e.position); }

// =================================================================================================================
// Legend
Rectangle<float> Legend::rowArea(int i) const {
  const int n = (int)App::get().view.rings.size();
  if (mutes){   // two rows
    const int cols = jmax(1, (n + 1) / 2); const float gap = 6, w = (getWidth() - gap * (cols - 1)) / (float)cols, h = (getHeight() - gap) / 2;
    return { (i % cols) * (w + gap), (i / cols) * (h + gap), w, h };
  }
  if (row){
    const float gap = 6, w = (getWidth() - gap * (n - 1)) / (float)jmax(1, n);
    return { i * (w + gap), 0.f, w, (float)getHeight() };
  }
  const float h = jmin(46.f, (getHeight() - 4.f * (n - 1)) / jmax(1, n)), total = n * h + (n - 1) * 4.f, y0 = (getHeight() - total) / 2;
  return { 0.f, y0 + i * (h + 4), (float)getWidth(), h };
}
Rectangle<float> Legend::muteArea(int i) const { if (row) return {}; auto r = rowArea(i).withTrimmedBottom(3); return r.removeFromRight(36).withSizeKeepingCentre(26, 24); }
void Legend::tick(){
  const View& v = App::get().view; juce::int64 s = (juce::int64)v.rings.size() * 131 + App::get().sel;
  for (auto& r : v.rings) s = s * 31 + (r.mute ? 1 : 0) + (r.solo ? 2 : 0) + (r.hushed ? 4 : 0) + r.hits * 8 + r.n * 1024 + r.name.hashCode();
  if (s != sig_){ sig_ = s; repaint(); }
}
// a ring's name on its key, on one line and never lower than its font: letters closer, then a little narrower (never less than
// HwKey::TIGHT), then on two (Widgets' drawName)
static void ringName(Graphics& g, const String& s, Rectangle<float> r, float corner = 0){   // (corner: what the lamp up there takes of the first of two lines)
  Font f = g.getCurrentFont(); const float need = GlyphArrangement::getStringWidth(f, s), k = r.getWidth() / jmax(1.f, need);
  if (k < HwKey::TIGHT - 0.005f){ drawName(g, s, r, corner); return; }
  if (k < 1) g.setFont(f.withHorizontalScale(k));
  eui::spaced(g, s, r.withWidth(r.getWidth() + 0.5f), Justification::centredLeft, 1.f);
}
// two rows: is a name too long to stand beside its lamp? Then every lamp goes up into its key's corner, and the names have the whole key
static constexpr float NAME_X = 19, LAMP = 14;   // (from the key's edges: where the name starts, the lamp's near side)
bool Legend::tight() const {
  if (!mutes) return false;
  const Font f = T().ui(12, 800); float need = 0; for (auto& r : App::get().view.rings) need = jmax(need, GlyphArrangement::getStringWidth(f, r.name.toUpperCase()));
  return need * HwKey::TIGHT > rowArea(0).getWidth() - NAME_X - LAMP - 6;
}
Rectangle<float> Legend::nameArea(int i) const { return rowArea(i).withTrimmedBottom(3).withTrimmedLeft(NAME_X).withTrimmedRight(tight() ? 3 : LAMP + 6); }
Rectangle<float> Legend::lampArea(int i) const { const auto f = rowArea(i).withTrimmedBottom(3); return Rectangle<float>(10, 10).withCentre(tight() ? Point<float>(f.getRight() - 10, f.getY() + 9) : Point<float>(f.getRight() - 9, f.getCentreY())); }
void Legend::paint(Graphics& g){
  const auto& t = T(); const View& v = App::get().view;
  for (int i = 0; i < (int)v.rings.size(); i++){
    const auto& rv = v.rings[(size_t)i];
    auto r = rowArea(i); const bool sel = i == App::get().sel;
    g.setColour(t.keyEdge); g.fillRoundedRectangle(r.withTrimmedTop(3), 9);
    auto face = r.withTrimmedBottom(3);
    g.setColour(sel ? t.keyHi : t.key); g.fillRoundedRectangle(face, 9);
    g.setColour(sel ? t.text : t.keyLine); g.drawRoundedRectangle(face.reduced(sel ? 1.f : 0.5f), 9, sel ? 2.f : 1.f);
    const float al = rv.hushed ? 0.45f : 1.f;
    auto in = face.reduced(mutes ? 6 : row ? 8 : 10, 0);
    const Colour c = t.ring(i);
    auto d = Rectangle<float>(8, 8).withCentre({ in.getX() + 4, in.getCentreY() });
    g.setColour(c.withAlpha(0.35f * al)); g.fillEllipse(d.expanded(3)); g.setColour(c.withMultipliedAlpha(al)); g.fillEllipse(d);
    in.removeFromLeft(14);
    if (mutes) in = nameArea(i);
    if (!row){
      auto m = muteArea(i);
      g.setColour(rv.mute ? t.accent : Colours::transparentBlack); g.fillRoundedRectangle(m, 6);
      g.setColour(rv.mute ? t.accent : Colour(0xff4A4D54)); g.drawRoundedRectangle(m, 6, 1);
      g.setColour(rv.mute ? Colours::white : t.quiet); g.setFont(t.mono(10, 600)); g.drawText("M", m, Justification::centred);
      in.setRight(m.getX() - 6);
      g.setColour(t.quiet.withMultipliedAlpha(al)); g.setFont(t.mono(10.5f, 400));
      g.drawText(String(rv.hits) + "/" + String(rv.n), in, Justification::centredRight, false);
      in.removeFromRight(40);
    }
    g.setColour((sel ? Colours::white : t.text).withMultipliedAlpha(al)); g.setFont(t.ui(12, 800));
    ringName(g, rv.name.toUpperCase(), in, mutes && tight() ? LAMP + 2 : 0.f);
    if (std::any_of(rv.moves.begin(), rv.moves.end(), [](const eui::Move& m){ return m.sign == eui::Move::Hand; })){   // a hand's moves in the block it's on
      Path w; const float x = face.getCentreX() - 11, y = face.getBottom() - 5.5f; w.startNewSubPath(x, y + 1); w.cubicTo(x + 7, y - 5, x + 11, y + 6, x + 22, y - 1.5f); g.setColour(Colours::white.withAlpha(0.9f * al)); g.strokePath(w, PathStrokeType(1.5f, PathStrokeType::curved, PathStrokeType::rounded)); }
    if (mutes){   // its lamp: muted (orange), solo (white)
      auto lr = lampArea(i).expanded(3);
      g.setColour(rv.mute ? t.accent : rv.solo ? Colours::white : Colour(0xff17181B)); g.fillEllipse(lr.reduced(3));
      if (rv.solo){ g.setColour(T().screen); g.setFont(t.mono(12, 700)); g.drawText("S", lr.expanded(2), Justification::centred, false); }
    } else if (rv.solo){ g.setColour(t.accent); g.fillEllipse(face.getRight() - (row ? 10.f : 46.f), face.getY() + 6, 5, 5); }
  }
}
void Legend::poll(){
  const auto now = Time::getMillisecondCounter();
  for (size_t k = 0; k < hands_.size(); k++) if (now - hands_[k].at >= HOLD_MS){
    const int i = hands_[k].key; hands_.erase(hands_.begin() + (int)k); k--;
    App::get().quiet([i](std::vector<Ring>& R){ if (i < (int)R.size()) R[(size_t)i].solo = !R[(size_t)i].solo; }); phone::tick(); }
}
static int fingerOf(const MouseEvent& e){ return e.source.getIndex() + 64 * (int)e.source.getType(); }
void Legend::mouseDrag(const MouseEvent& e){ if (mutes) hands_.erase(std::remove_if(hands_.begin(), hands_.end(), [&](const Hand& h){ return h.finger == fingerOf(e) && !rowArea(h.key).contains(e.position); }), hands_.end()); }   // (slid off its key: nothing)
void Legend::mouseDown(const MouseEvent& e){
  if (mutes){
    const int f = fingerOf(e); hands_.erase(std::remove_if(hands_.begin(), hands_.end(), [f](const Hand& h){ return h.finger == f; }), hands_.end());
    for (int i = 0; i < (int)App::get().view.rings.size(); i++) if (rowArea(i).contains(e.position)){ hands_.push_back({ f, i, Time::getMillisecondCounter() }); startTimer(15); }
    return;
  }
  down_ = -1; onM_ = false; downAt_ = Time::getMillisecondCounter();
  for (int i = 0; i < (int)App::get().view.rings.size(); i++) if (rowArea(i).contains(e.position)){ down_ = i; onM_ = muteArea(i).expanded(4).contains(e.position); }
}
void Legend::mouseUp(const MouseEvent& e){
  if (mutes){   // a tap mutes; on a key that's solo it ends the solo, and that's all. (Held: poll has done it, now at the latest)
    poll(); const int f = fingerOf(e); const auto h = std::find_if(hands_.begin(), hands_.end(), [f](const Hand& x){ return x.finger == f; }); if (h == hands_.end()) return;
    const int i = h->key; hands_.erase(h); if (!rowArea(i).contains(e.position)) return;
    App::get().quiet([i](std::vector<Ring>& R){ if (i >= (int)R.size()) return; Ring& t = R[(size_t)i]; if (t.solo) t.solo = false; else t.mute = !t.mute; });
    return;
  }
  const int i = down_; down_ = -1;
  if (i < 0 || !rowArea(i).contains(e.position)) return;
  if (onM_){ App::get().quiet([i](std::vector<Ring>& R){ if (i < (int)R.size()) R[(size_t)i].mute = !R[(size_t)i].mute; }); return; }
  App::get().select(i);
  if (Time::getMillisecondCounter() - downAt_ > 450 && onHold) onHold(i);
}

// =================================================================================================================
// Hint, QuietKey, QuietWhy
void Hint::say(const String& s, Rectangle<int> over, Rectangle<int> within){
  if (s.isEmpty()){ if (isVisible()) startTimer(1200); return; }
  text = s; const int need = (int)std::ceil(GlyphArrangement::getStringWidth(T().ui(13, 600), s)) + 28; const bool two = need > within.getWidth(); const int w = two ? within.getWidth() : need, h = two ? 48 : 32;
  setBounds(Rectangle<int>(w, h).withPosition(jlimit(within.getX(), jmax(within.getX(), within.getRight() - w), over.getCentreX() - w / 2), over.getY() - 8 - h));
  stopTimer(); setVisible(true); toFront(false); repaint();
}
void Hint::paint(Graphics& g){
  auto r = getLocalBounds().toFloat(); g.setColour(Colour(0xffE9EAEC)); g.fillRoundedRectangle(r, 10); g.setColour(Colour(0xff0C0D0E)); g.setFont(T().ui(13, 600));
  if (getHeight() > 40) g.drawFittedText(text, getLocalBounds().reduced(12, 4), Justification::centred, 2, 1.f); else g.drawText(text, r, Justification::centred, false);
}
static std::vector<QuietKey*>& quietKeys(){ static std::vector<QuietKey*> v; return v; }
QuietKey::QuietKey(bool s) : solo(s) { quietKeys().push_back(this); }
QuietKey::~QuietKey(){ auto& v = quietKeys(); v.erase(std::remove(v.begin(), v.end(), this), v.end()); }
void QuietKey::cancelTouch(int index){ const auto v = quietKeys(); for (auto* k : v) if (k->finger_ && (index < 0 || k->finger_->getIndex() == index)) k->gone(true); }
void QuietKey::put(Rectangle<int> touch, Rectangle<float> face, Look look, bool on){
  setBounds(touch); face = face.translated((float)-touch.getX(), (float)-touch.getY());
  if (face != face_ || look != look_ || on != on_){ face_ = face; look_ = look; on_ = on; repaint(); }
  setVisible(true);
}
void QuietKey::gone(bool taken){ finger_.reset(); repaint(); if (onGone) onGone(taken); }
void QuietKey::mouseDown(const MouseEvent& e){
  if (finger_){ if (!(*finger_ == e.source)) return; gone(true); }   // another finger: this key already has one (the same one again: its lift got lost)
  finger_ = e.source; repaint(); if (onLand) onLand();
}
void QuietKey::mouseUp(const MouseEvent& e){ if (finger_ && *finger_ == e.source) gone(false); }
void QuietKey::paint(Graphics& g){
  const auto& t = T(); const float round = look_ == Glass ? 12.f : look_ == Page ? 9.f : 7.f;
  if (held()){ g.setColour(Colours::white.withAlpha(0.25f)); g.fillRoundedRectangle(face_.expanded(look_ == Glass ? 4.f : 3.f), round + 3); }   // under a finger
  if (look_ == Head){ if (!held()) return; }          // (the view draws it; under a finger it's drawn over its light)
  g.setColour(on_ ? (solo ? t.sText : t.accent) : Colour(0xff17181C)); g.fillRoundedRectangle(face_, round);
  g.setColour(on_ ? (solo ? t.sText : t.accent) : Colour(0xff4A4D55)); g.drawRoundedRectangle(face_.reduced(0.75f), round, 1.5f);
  g.setColour(on_ ? (solo ? Colour(0xff0B0C0E) : Colours::white) : Colour(0xffD5D4D0)); g.setFont(t.mono(look_ == Glass ? 17.f : look_ == Page ? 14.f : 12.f, 600)); g.drawText(solo ? "S" : "M", face_, Justification::centred, false);
}
void QuietWhy::put(Rectangle<int> touch, Rectangle<float> text, StringArray says, bool can, Justification j){
  setBounds(touch); text = text.translated((float)-touch.getX(), (float)-touch.getY()); setInterceptsMouseClicks(can, false);
  if (text != area_ || says != says_ || can != can_ || j != just_){ area_ = text; says_ = says; can_ = can; just_ = j; repaint(); }
  setVisible(says_.size() > 0);
}
StringArray QuietWhy::lines() const {
  const Font f = T().mono(12, 600); auto w = [&](const String& s){ return GlyphArrangement::getStringWidth(f, s); }; const int most = jmax(1, (int)(area_.getHeight() / 14));
  for (auto& s : says_){
    StringArray out; for (auto& word : StringArray::fromTokens(s, " ", "")){ const String on = out.isEmpty() ? word : out[out.size() - 1] + " " + word; if (!out.isEmpty() && w(on) <= area_.getWidth()) out.set(out.size() - 1, on); else out.add(word); }
    bool fits = out.size() <= most; for (auto& l : out) fits = fits && w(l) <= area_.getWidth(); if (fits) return out;
  }
  return {};
}
void RingCount::put(Rectangle<int> face, int rings){
  if (rings != n_){ n_ = rings; repaint(); }
  if (const auto b = face.expanded(6); getBounds() != b) setBounds(b);
  setVisible(true);
}
void RingCount::mouseDown(const MouseEvent& e){ down_ = at(e.getPosition()); repaint(); }
void RingCount::mouseUp(const MouseEvent& e){ const int d = down_; down_ = 0; repaint(); if (d && at(e.getPosition()) == d && onTap) onTap(d); }   // (slid off: nothing)
void RingCount::paint(Graphics& g){
  const auto& t = T(); const auto r = face().toFloat(); const float w = 29;
  g.setColour(Colour(0xff17181C)); g.fillRoundedRectangle(r, 10);
  if (down_){ g.saveState(); Path p; p.addRoundedRectangle(r, 10); g.reduceClipRegion(p); g.setColour(Colours::white.withAlpha(0.22f)); g.fillRect(down_ < 0 ? r.withWidth(w) : r.withLeft(r.getRight() - w)); g.restoreState(); }
  g.setColour(Colour(0xff4A4D55)); g.drawRoundedRectangle(r.reduced(0.75f), 10, 1.5f);
  g.setColour(t.sText); g.setFont(t.mono(14, 600)); g.drawText(String(n_), r, Justification::centred, false);
  auto sign = [&](bool plus, bool can){ const auto c = Point<float>(plus ? r.getRight() - w / 2 : r.getX() + w / 2, r.getCentreY()); g.setColour(can ? t.sText : Colour(0xff4A4D55)); g.fillRect(Rectangle<float>(12, 2).withCentre(c)); if (plus) g.fillRect(Rectangle<float>(2, 12).withCentre(c)); };
  sign(false, n_ > 4); sign(true, n_ < euclid::MAX_RINGS);
}
void MovesKey::put(Rectangle<int> f, bool on, bool playing, bool writing){
  const auto b = f.expanded(6); if (b != getBounds()) setBounds(b); setVisible(true);
  if (on != on_ || playing != playing_ || writing != writing_){ on_ = on; playing_ = playing; writing_ = writing; repaint(); }
}
void MovesKey::paint(Graphics& g){
  const auto& t = T(); const auto r = face().toFloat(); const Colour red = Writes::red(); const bool small = r.getWidth() < 60;
  g.setColour(down_ ? t.keyHi : writing_ ? red.withAlpha(0.35f).overlaidWith(Colour(0x6017181C)) : Colour(0xff17181C)); g.fillRoundedRectangle(r, 10);
  g.setColour(on_ ? red : Colour(0xff4A4D55)); g.drawRoundedRectangle(r.reduced(on_ ? 1.f : 0.75f), 10, on_ ? 2.f : 1.5f);
  const auto d = Rectangle<float>(9, 9).withCentre({ small ? r.getCentreX() : r.getX() + 16, r.getCentreY() });
  if (on_){ g.setColour(red.withAlpha(0.3f)); g.fillEllipse(d.expanded(3.5f)); g.setColour(red); g.fillEllipse(d); } else { g.setColour(t.sQuiet); g.drawEllipse(d.reduced(0.5f), 1.6f); }
  if (!small){ g.setColour(on_ ? Colours::white : t.sText); g.setFont(t.mono(12, 600)); g.drawText("AUTOMATE", r.withTrimmedLeft(28), Justification::centredLeft, false); }
}
void MoreMoves::paint(Graphics& g){
  const auto r = Rectangle<float>(32, 24).withCentre(getLocalBounds().toFloat().getCentre()); g.setColour(down_ ? T().keyHi : T().sRaised); g.fillRoundedRectangle(r, 7); g.setColour(T().sTrack); g.drawRoundedRectangle(r.reduced(0.5f), 7, 1);
  g.setColour(T().sText); g.setFont(T().mono(12, 600)); g.drawText("+" + String(n), r, Justification::centred, false);
}
void QuietWhy::paint(Graphics& g){
  const auto L = lines(); if (L.isEmpty()) return;
  const Font f = T().mono(12, 600); g.setFont(f); g.setColour(can_ ? T().sText : T().sQuiet); auto r = area_.withSizeKeepingCentre(area_.getWidth(), 14.f * (float)L.size());
  for (auto& l : L){ const auto row = r.removeFromTop(14); g.drawText(l, just_.testFlags(Justification::right) ? row.withLeft(row.getX() - 2) : just_.testFlags(Justification::left) ? row.withRight(row.getRight() + 2) : row.expanded(2, 0), just_, false);
    if (can_){ const float w = GlyphArrangement::getStringWidth(f, l), x = just_.testFlags(Justification::right) ? row.getRight() - w : just_.testFlags(Justification::left) ? row.getX() : row.getCentreX() - w / 2; g.fillRect(x, row.getBottom() - 0.5f, w, 1.f); } }   // (underlined: it can be tapped)
}

// =================================================================================================================
// Context
Context::Context(){
  App::get().watch(this);
  mod.macros = false;
  for (auto* p : std::initializer_list<Component*>{ &rhythm, &notes, &sound, &mod, &harmony, &mix, &song, &performVp_ }) addChildComponent(p);
  // all of Perform, scrolling; its pads, XY and faders keep their own drags
  perform_.phone = true; performVp_.setViewedComponent(&perform_, false); performVp_.setScrollBarsShown(true, false); performVp_.setScrollBarThickness(4);
  std::function<void(Component&)> keep = [&](Component& c){ for (auto* ch : c.getChildren()){
    if (dynamic_cast<XYPad*>(ch) || dynamic_cast<ValueBar*>(ch) || dynamic_cast<Pads*>(ch) || dynamic_cast<ArcView*>(ch)) ch->setViewportIgnoreDragFlag(true);
    keep(*ch); } };
  keep(perform_);
  addChildComponent(done_); done_.fontSize = 10;
  done_.onClick = [this]{ if (onDone) onDone(); };
  for (auto* s : { &song.letters, &perform_.letters }) s->onSay = [this, s](const String& w){ if (onSay) onSay(w, *s); };
  // the cards: the selected ring's Rhythm, Notes, Sound and Mod, then the master's Harmony, Mix, Set and Perform
  auto ring = []() -> const RingView* { const View& v = App::get().view; const int s = App::get().sel; return s >= 0 && s < (int)v.rings.size() ? &v.rings[(size_t)s] : nullptr; };
  auto ringCol = []{ return eui::theme().ring(App::get().sel); };
  auto white = []{ return eui::theme().sText; };
  using Card = eui::CardMenu::Card;
  Card c;
  c = {}; c.name = "Rhythm"; c.group = "RING"; c.page = &rhythm; c.colour = ringCol;
  c.value = [ring]{ auto* r = ring(); if (!r) return String(); return r->m == euclid::Mode::Euclid ? String(r->hits) + " / " + String(r->n) : r->mode + " " + String(r->n); };
  c.meter = [ring]{ auto* r = ring(); return r && r->n > 0 ? (float)r->hits / (float)r->n : -1.f; };
  cards_.cards.push_back(c);
  c = {}; c.name = "Notes"; c.group = "RING"; c.page = &notes; c.colour = ringCol;
  c.value = [ring]{ auto* r = ring(); return r ? r->info : String(); };
  cards_.cards.push_back(c);
  c = {}; c.name = "Sound"; c.group = "RING"; c.page = &sound; c.colour = ringCol;
  c.value = [ring]{ auto* r = ring(); return r ? String(r->syn ? "Synth" : "Kit") : String(); };
  c.meter = [ring]{ auto* r = ring(); return r ? jlimit(0.f, 1.f, r->level) : -1.f; };
  cards_.cards.push_back(c);
  c = {}; c.name = "Mod"; c.group = "RING"; c.page = &mod; c.colour = ringCol;
  c.value = []{ return String("Routes"); };
  cards_.cards.push_back(c);
  c = {}; c.name = "Harmony"; c.group = "MASTER"; c.page = &harmony; c.colour = white;
  c.value = []{ const View& v = App::get().view; return v.chord.isEmpty() ? v.key : v.chord + (v.nextChord.isEmpty() ? String() : String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + v.nextChord); };
  c.meter = []{ const View& v = App::get().view; return v.arcOn ? (float)v.arc : -1.f; };
  cards_.cards.push_back(c);
  c = {}; c.name = "Mix"; c.group = "MASTER"; c.page = &mix; c.colour = white;
  c.value = []{ const double d = App::get().view.dj; return std::abs(d) < 0.01 ? String("Filter off") : d < 0 ? String("Low-pass") : String("High-pass"); };
  cards_.cards.push_back(c);
  c = {}; c.name = "Set"; c.group = "MASTER"; c.page = &song; c.colour = white;
  c.value = []{ const View& v = App::get().view; return v.songOn ? String(v.songRow + 1) + " of " + String(v.songParts) : String("Off"); };
  c.meter = []{ const View& v = App::get().view; return v.songOn && v.songParts > 0 ? (float)(v.songRow + 1) / (float)v.songParts : -1.f; };
  cards_.cards.push_back(c);
  c = {}; c.name = "Perform"; c.group = "MASTER"; c.page = &performVp_; c.colour = white;
  c.value = []{ const View& v = App::get().view; return "Part " + String::charToString((juce_wchar)('A' + v.part)); };
  c.meter = []{ return App::get().view.macro[0]; };
  cards_.cards.push_back(c);
  cards_.onOpen = [this](int k){
    if (k >= 4){ master = true; mtab_ = k - 4; } else if (k >= 0){ master = false; tab_ = k; }
    sizePerform(); repaint(0, 0, getWidth(), 44);
  };
  cards_.tiles = true;   // the dock is narrow: the cards as tiles over the open one's page, the ring's row over the master's
  addAndMakeVisible(cards_);
  cards_.setOpen(0, false);
}
void Context::sizePerform(){
  if (performVp_.isVisible() && performVp_.getWidth() > 0 && perform_.getWidth() != performVp_.getWidth() - 6){
    perform_.setSize(performVp_.getWidth() - 6, jmax(performVp_.getHeight(), 760 + (Perform::twoRows(performVp_.getWidth() - 6) ? 52 : 0))); perform_.resized(); }
}
Component* Context::page(int i){
  if (master){ Component* P[4] = { &harmony, &mix, &song, &performVp_ }; return P[jlimit(0, 3, i)]; }
  Component* P[4] = { &rhythm, &notes, &sound, &mod }; return P[jlimit(0, 3, i)];
}
void Context::setStep(int ring, int step){
  stepEd_.reset();
  if (ring >= 0){ stepEd_ = std::make_unique<StepEditor>(ring, step); addAndMakeVisible(*stepEd_); }
  resized(); repaint();
}
void Context::setMaster(bool m){ if (m != master){ master = m; cards_.setOpen(master ? 4 + mtab_ : tab_); resized(); repaint(); } }
void Context::paint(Graphics& g){
  const auto& t = T(); const View& v = App::get().view;
  g.fillAll(t.screen);
  if (stepEd_) return;   // the step's own page, over all of it
  auto r = getLocalBounds().reduced(14, 0).withHeight(40).toFloat();
  if (master){
    g.setColour(t.sText); g.setFont(t.ui(18, 800)); g.drawText("Master", r, Justification::centredLeft);
    g.setColour(t.sQuiet); g.setFont(t.mono(12, 400)); g.drawText(String((int)std::lround(v.bpm)) + " BPM", r, Justification::centredRight);
  } else if (App::get().sel < (int)v.rings.size()){
    const auto& rv = v.rings[(size_t)App::get().sel]; const Colour c = t.ring(App::get().sel); if (headRight_ >= 0 && headQuiet_) r = r.withTrimmedBottom(14);   // (why it's quiet goes under its name)
    auto d = Rectangle<float>(10, 10).withCentre({ r.getX() + 5, r.getCentreY() });
    g.setColour(c.withAlpha(0.35f)); g.fillEllipse(d.expanded(3)); g.setColour(c); g.fillEllipse(d);
    auto tr = r.withTrimmedLeft(20);
    g.setColour(t.sText); g.setFont(t.ui(18, 800)); g.drawFittedText(rv.name, tr.withRight(headRight_ >= 0 ? (float)headRight_ - 8 : r.getRight() - 56).toNearestInt(), Justification::centredLeft, 1, 0.8f);   // (clear of DONE, or of its hits)
    const float nw = GlyphArrangement::getStringWidth(t.ui(18, 800), rv.name);
    auto chip = Rectangle<float>(GlyphArrangement::getStringWidth(t.mono(9.5f, 600), rv.mode.toUpperCase()) + 16, 20).withPosition(tr.getX() + nw + 10, tr.getCentreY() - 10);
    if (headRight_ < 0 ? chip.getRight() <= r.getRight() - 56 : !headQuiet_ && chip.getRight() <= (float)headRight_){ g.setColour(c); g.drawRoundedRectangle(chip, 5, 1); printed(g, rv.mode, chip, c, 9.5f, Justification::centred); }   // (no room: the RHYTHM card says it too)
    if (headRight_ >= 0) return;
    g.setColour(t.sQuiet); g.setFont(t.mono(12, 400)); g.drawText(String(rv.hits) + " / " + String(rv.n), r, Justification::centredRight);
  }
}
void Context::resized(){
  for (auto* c : getChildren()) c->setVisible(false);
  if (stepEd_){
    stepEd_->setBounds(getLocalBounds()); stepEd_->setVisible(true);
    done_.setBounds(getWidth() - 12 - 70, 10, 70, 30); done_.setVisible(true); done_.toFront(false);
    return;
  }
  auto r = getLocalBounds().reduced(12, 0);
  r.removeFromTop(44); r.removeFromBottom(10);
  cards_.setBounds(r); cards_.setVisible(true);
  sizePerform();
}
Rectangle<int> Context::title() const {   // the ring's name on top of its pages: a tap names it
  const auto& v = App::get().view; const int i = App::get().sel; if (master || stepEd_ || !isPositiveAndBelow(i, (int)v.rings.size())) return {};
  const int w = 14 + 20 + roundToInt(GlyphArrangement::getStringWidth(T().ui(18, 800), v.rings[(size_t)i].name)) + 8, most = headRight_ >= 0 ? headRight_ : getWidth() - 70; return { 0, 0, jmin(jmax(w, 60), most), 44 };
}
void Context::mouseUp(const MouseEvent& e){ if (e.mouseWasClicked() && title().contains(e.getPosition())){ phone::tick(); nameRing(this, App::get().sel); } }
void Context::tick(){
  const View& v = App::get().view;
  String s = String(App::get().sel) + (master ? "m" : "r") + String(v.bpm, 0);
  if (App::get().sel < (int)v.rings.size()){ const auto& rv = v.rings[(size_t)App::get().sel]; s << rv.name << rv.mode << rv.hits << "/" << rv.n; }
  if (s != sig_){ sig_ = s; repaint(0, 0, getWidth(), 46); }
  cards_.refresh(); sizePerform();
}

// =================================================================================================================
// Strip
static const double SPD[] = { 0.25, 0.5, 0.75, 1, 1.5, 2 };
static String spdName(double v){ static const char* N[] = { "1/4", "1/2", "3/4", "1", "1 1/2", "2" }; return N[jlimit(0, 5, (int)std::lround(v))]; }
static std::array<std::optional<Param>, 8> stripParams(bool master){
  std::array<std::optional<Param>, 8> P;
  if (master){
    { Param p; p.label = "Tempo"; p.lo = 40; p.hi = 250; p.def = 120; p.step = 1;
      p.get = [](const Engine& E, const Sound&){ return std::round(E.bpm); }; p.set = [](Engine& E, Sound&, double v){ E.bpm = v; }; P[0] = p; }
    { Param p; p.label = "Swing"; p.lo = 50; p.hi = 75; p.def = 50; p.step = 1; p.fmt = [](double v){ return String((int)v) + "%"; };
      p.get = [](const Engine& E, const Sound&){ return (double)E.swing; }; p.set = [](Engine& E, Sound&, double v){ E.swing = (int)v; }; P[1] = p; }
    P[2] = tensionParam(); P[3] = colourParam();
    P[4] = djParam();
    { Param p; p.label = juce::String(juce::CharPointer_UTF8("D\xc3\x89J\xc3\x80 VU")); p.lo = 0; p.hi = 1; p.def = 0; p.step = 0.01;
      p.fmt = [](double v){ return v < 0.005 ? String("OFF") : std::abs(v - 0.5) < 0.005 ? String("LOOP") : v < 0.5 ? String((int)std::lround(v * 200)) + "%" : "MIX " + String((int)std::lround((v - 0.5) * 200)) + "%"; };
      p.get = [](const Engine& E, const Sound&){ return E.dejaVu; }; p.set = [](Engine& E, Sound&, double v){ E.dejaVu = std::abs(v - 0.5) < 0.02 ? 0.5 : v; }; P[5] = p; }   // the middle catches
    { static const int L[5] = { 1, 2, 4, 8, 16 };
      Param p; p.label = "Loop"; p.lo = 0; p.hi = 4; p.def = 2; p.step = 1;
      p.fmt = [](double v){ const int n = L[jlimit(0, 4, (int)std::lround(v))]; return String(n) + (n > 1 ? " BARS" : " BAR"); };
      p.get = [](const Engine& E, const Sound&){ for (int k = 0; k < 5; k++) if (E.dejaLen == L[k]) return (double)k; return 2.0; };
      p.set = [](Engine& E, Sound&, double v){ E.dejaLen = L[jlimit(0, 4, (int)std::lround(v))]; }; P[6] = p; }
    P[7] = globalP("M1", "m1");
    return P;
  }
  int mode = -1, n = 16;
  App::get().read([&](const Engine& E, const Sound&){ const int i = App::get().sel; if (i >= 0 && i < (int)E.rings.size()){ mode = (int)E.rings[(size_t)i].mode; n = E.rings[(size_t)i].n; } });
  if (mode < 0) return P;
  auto steps = ringP("Steps", 2, 64, 16, 1, [](const Ring& t){ return t.n; }, [](Ring& t, double v){ t.n = (int)v; t.k = jmin(t.k, t.n); t.r = jmin(t.r, t.n - 1); });
  auto speed = ringP("Speed", 0, 5, 3, 1, [](const Ring& t){ for (int k = 0; k < 6; k++) if (t.spd == SPD[k]) return (double)k; return 3.0; },
                     [](Ring& t, double v){ t.spd = SPD[jlimit(0, 5, (int)std::lround(v))]; }, spdName, false);
  switch ((Mode)mode){
    case Mode::Euclid:
      P[0] = ringP("Hits", 0, n, 4, 1, [](const Ring& t){ return t.k; }, [](Ring& t, double v){ t.k = jmin((int)v, t.n); });
      P[1] = steps;
      P[2] = ringP("Rotate", 0, jmax(1, n - 1), 0, 1, [](const Ring& t){ return t.r; }, [](Ring& t, double v){ t.r = jmin((int)v, t.n - 1); });
      P[3] = speed; break;
    case Mode::Grid: {
      static const int SW[] = { 0, 50, 54, 58, 62, 66, 70, 75 };
      P[0] = steps; P[1] = speed;
      P[2] = ringP("Improv", 0, 1, 0, 0.01, [](const Ring& t){ return t.im; }, [](Ring& t, double v){ t.im = v; }, pct, false);
      P[3] = ringP("Swing", 0, 7, 0, 1, [](const Ring& t){ for (int k = 0; k < 8; k++) if (t.sw == SW[k]) return (double)k; return 0.0; },
                   [](Ring& t, double v){ t.sw = SW[jlimit(0, 7, (int)std::lround(v))]; }, [](double v){ const int k = jlimit(0, 7, (int)std::lround(v)); return k == 0 ? String("MAIN") : String(SW[k]) + "%"; }, false);
      break; }
    case Mode::Stoch:
      P[0] = ringP("Density", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.so.d; }, [](Ring& t, double v){ t.so.d = v; t.sq.clear(); }, pct);
      P[1] = ringP("Change", 0, 1, 0.25, 0.01, [](const Ring& t){ return t.so.c; }, [](Ring& t, double v){ t.so.c = v; }, pct, false);
      P[2] = ringP("Octaves", 1, 3, 1, 1, [](const Ring& t){ return t.so.o; }, [](Ring& t, double v){ t.so.o = (int)v; t.sq.clear(); });
      P[3] = steps; break;
    case Mode::Turing:
      P[0] = ringP("Lock", 0, 1, 0.85, 0.01, [](const Ring& t){ return t.tu.lk; }, [](Ring& t, double v){ t.tu.lk = v; }, pct, false);
      P[1] = ringP("Density", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.tu.d; }, [](Ring& t, double v){ t.tu.d = v; t.tu.b.clear(); }, pct);
      P[2] = ringP("Octaves", 1, 3, 1, 1, [](const Ring& t){ return t.tu.o; }, [](Ring& t, double v){ t.tu.o = (int)v; });
      P[3] = steps; break;
    case Mode::Map:
      P[0] = ringP("Across", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.mp.x; }, [](Ring& t, double v){ t.mp.x = v; }, pct);
      P[1] = ringP("Up", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.mp.y; }, [](Ring& t, double v){ t.mp.y = v; }, pct);
      P[2] = ringP("Density", 0, 1, 0.6, 0.01, [](const Ring& t){ return t.mp.d; }, [](Ring& t, double v){ t.mp.d = v; }, pct);
      P[3] = ringP("Chaos", 0, 1, 0, 0.01, [](const Ring& t){ return t.mp.cx; }, [](Ring& t, double v){ t.mp.cx = v; }, pct); break;
    case Mode::Life:
      P[0] = ringP("Rule", 0, 255, 90, 1, [](const Ring& t){ return t.ca.ru; }, [](Ring& t, double v){ t.ca.ru = (int)v; t.ca.row.clear(); });
      P[1] = ringP("Seed", 0, 1, 0.3, 0.01, [](const Ring& t){ return t.ca.d; }, [](Ring& t, double v){ t.ca.d = v; t.ca.sd.clear(); t.ca.row.clear(); }, pct);
      P[2] = steps; P[3] = speed; break;
    case Mode::Reply:
      P[0] = ringP("Transpose", -12, 12, 0, 1, [](const Ring& t){ return t.rp.tr; }, [](Ring& t, double v){ t.rp.tr = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v); }, false);
      P[1] = ringP("After", 1, 2, 1, 1, [](const Ring& t){ return t.rp.lag; }, [](Ring& t, double v){ t.rp.lag = (int)v; }, [](double v){ return String((int)v) + (v > 1 ? " BARS" : " BAR"); }, false);
      P[2] = steps; P[3] = speed; break;
  }
  P[4] = soundP("Level", 0, 1.5, 1, 0.01, [](const RingSound& r){ return r.vol; }, [](RingSound& r, double v){ r.vol = v; }, pct);
  P[5] = soundP("Pan", -1, 1, 0, 0.01, [](const RingSound& r){ return r.pan; }, [](RingSound& r, double v){ r.pan = v; },
                [](double v){ return std::abs(v) < 0.005 ? String("C") : (v < 0 ? "L" : "R") + String((int)std::round(std::abs(v) * 100)); });
  P[6] = soundP("Delay", 0, 1, 0, 0.01, [](const RingSound& r){ return r.dly; }, [](RingSound& r, double v){ r.dly = v; }, pct);
  P[7] = soundP("Reverb", 0, 1, 0, 0.01, [](const RingSound& r){ return r.rev; }, [](RingSound& r, double v){ r.rev = v; }, pct);
  return P;
}
Strip::Strip(){
  App::get().watch(this);
  for (int i = 0; i < 8; i++){
    knobs_[(size_t)i] = std::make_unique<LedKnob>(i);
    knobs_[(size_t)i]->onTouch = [this](int k, bool on){ if (onTouch) onTouch(k, on); };
    addAndMakeVisible(*knobs_[(size_t)i]);
  }
}
// a held step on the knobs: velocity, chance, repeats, pitch | gate, timbre, lanes A and B. Turning one makes the
// ring steps first (as tapping a step does), so what you set is what plays
using rows::cellP; using rows::shownCell;
static std::array<std::optional<Param>, 8> stepParams(int r, int s){
  std::array<std::optional<Param>, 8> P;
  bool grains = false; App::get().read([&](const Engine&, const Sound& S){ grains = r >= 0 && r < (int)S.rings.size() && S.rings[(size_t)r].hasSyn && S.rings[(size_t)r].syn.k == "beads"; });
  static const double GT[] = { 0, 0.25, 0.5, 1, 2, 3, 4, -1 };
  auto opt = [](double v){ return v < 0 ? String("OFF") : String((int)std::round(v * 100)) + "%"; };
  P[0] = cellP(r, s, "Velocity", 1, 127, 100, 1, [](const Cell& c){ return (double)c.vel; }, [](Cell& c, double v){ c.vel = (int)v; });
  P[1] = cellP(r, s, "Chance", 0, 1, 1, 0.05, [](const Cell& c){ return c.prob; }, [](Cell& c, double v){ c.prob = v; }, pct);
  P[2] = cellP(r, s, "Repeats", 1, 8, 1, 1, [](const Cell& c){ return (double)c.rat; }, [](Cell& c, double v){ c.rat = (int)v; }, [](double v){ return String((int)v) + "x"; });
  P[3] = cellP(r, s, "Pitch", -24, 24, 0, 1, [](const Cell& c){ return (double)c.deg; }, [](Cell& c, double v){ c.deg = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v); });
  P[4] = cellP(r, s, "Gate", 0, 7, 0, 1, [](const Cell& c){ for (int k = 0; k < 8; k++) if (c.gt == GT[k] || (GT[k] < 0 && c.gt < 0)) return (double)k; return 0.0; },
               [](Cell& c, double v){ c.gt = GT[jlimit(0, 7, (int)std::lround(v))]; },
               [](double v){ static const char* N[] = { "AUTO", "1/4", "1/2", "1", "2", "3", "4", "TIE" }; return String(N[jlimit(0, 7, (int)std::lround(v))]); });
  P[5] = cellP(r, s, grains ? "Size" : "Tone", -0.05, 1, -0.05, 0.01, [](const Cell& c){ return c.pl[0] < 0 ? -0.05 : c.pl[0]; }, [](Cell& c, double v){ c.pl[0] = v < 0 ? -1 : v; }, opt);
  P[6] = cellP(r, s, "Lane A", -0.05, 1, -0.05, 0.01, [](const Cell& c){ return c.ma < 0 ? -0.05 : c.ma; }, [](Cell& c, double v){ c.ma = v < 0 ? -1 : v; }, opt);
  P[7] = cellP(r, s, "Lane B", -0.05, 1, -0.05, 0.01, [](const Cell& c){ return c.mb < 0 ? -0.05 : c.mb; }, [](Cell& c, double v){ c.mb = v < 0 ? -1 : v; }, opt);
  return P;
}
void Strip::pull(const Engine& E, const Sound&){
  const int i = App::get().sel;
  if (lockRing >= 0){ key_ = "s" + String(lockRing) + "." + String(lockStep); return; }
  key_ = String(master ? "m" : "r") + String(i);
  if (!master && i >= 0 && i < (int)E.rings.size()) key_ << "|" << (int)E.rings[(size_t)i].mode << "|" << E.rings[(size_t)i].n;
}
void Strip::tick(){
  if (key_ != built_){ built_ = key_; build(); }
  const View& v = App::get().view;
  const String n = lockRing >= 0 ? (lockRing < (int)v.rings.size() ? v.rings[(size_t)lockRing].name.toUpperCase() : String()) + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + String(lockStep + 1)
                 : master ? String("MASTER") : (App::get().sel < (int)v.rings.size() ? v.rings[(size_t)App::get().sel].name.toUpperCase() : String());
  if (n != name_){ name_ = n; sub_ = lockRing >= 0 ? "Step lock" : master ? "Master focus" : "Ring focus"; repaint(); }
}
void Strip::build(){
  auto P = lockRing >= 0 ? stepParams(lockRing, lockStep) : stripParams(master);
  for (int i = 0; i < 8; i++) knobs_[(size_t)i]->setParam(P[(size_t)i]);
}
void Strip::paint(Graphics& g){
  const auto& t = T();
  if (grid) return;   // on its side the tab under the knobs says what they're on (the ring, MASTER, or the step)
  auto r = info_.toFloat();
  if (!phone){
    printed(g, "Strip", r.removeFromTop(16), t.quiet, 9.5f); r.removeFromTop(8);
    auto chip = r.removeFromTop(30); g.setColour(t.screen); g.fillRoundedRectangle(chip, 6); g.setColour(t.bezelLine); g.drawRoundedRectangle(chip, 6, 1);
    g.setColour(t.sText); g.setFont(t.mono(13, 600)); g.drawText(name_, chip.reduced(10, 0), Justification::centredLeft, true);
    r.removeFromTop(8); g.setColour(t.quiet); g.setFont(t.ui(12, 500)); g.drawText(sub_, r.removeFromTop(16), Justification::centredLeft);
    const int x = knobs_[4]->getX() - (knobs_[4]->getX() - knobs_[3]->getRight()) / 2;
    g.setColour(t.keyLine); g.fillRect(x, getHeight() / 2 - 36, 1, 72);
  } else {
    const float cw = jmin(160.f, r.getWidth() * 0.45f); auto chip = r.removeFromLeft(cw).withSizeKeepingCentre(cw, 28);
    g.setColour(t.screen); g.fillRoundedRectangle(chip, 6); g.setColour(t.bezelLine); g.drawRoundedRectangle(chip, 6, 1);
    g.setColour(t.sText); g.setFont(t.mono(12.5f, 600)); g.drawText(name_, chip.reduced(10, 0), Justification::centredLeft, true);
    for (int b = 0; b < 2; b++){
      auto br = banks_[b].toFloat();
      g.setColour(bank == b ? t.text : Colours::transparentBlack); g.fillRoundedRectangle(br, 13);
      g.setColour(bank == b ? t.text : t.keyLine); g.drawRoundedRectangle(br.reduced(0.5f), 13, 1);
      g.setColour(bank == b ? t.body : t.quiet); g.setFont(t.mono(10, 600)); g.drawText(b == 0 ? "1-4" : "5-8", br, Justification::centred);
    }
  }
}
void Strip::resized(){
  auto r = getLocalBounds();
  if (!phone){
    info_ = r.removeFromLeft(118).withSizeKeepingCentre(118, 84); r.removeFromLeft(10);
    const int kw = jmin(92, (r.getWidth() - 24) / 8), gapMid = 24, slack = r.getWidth() - kw * 8 - gapMid;
    const int gap = jmax(0, slack / 7);
    int x = r.getX();
    for (int i = 0; i < 8; i++){
      if (i == 4) x += gapMid - gap;
      knobs_[(size_t)i]->setVisible(true); knobs_[(size_t)i]->setBounds(x, r.getY() + (r.getHeight() - 122) / 2, kw, 122);
      x += kw + gap;
    }
  } else if (grid){
    info_ = {}; banks_[0] = banks_[1] = {};
    const int kw = r.getWidth() / 4, kh = r.getHeight() / 2, gap = jmin(10, kh / 10);
    for (int i = 0; i < 8; i++){
      knobs_[(size_t)i]->setVisible(true);
      knobs_[(size_t)i]->setBounds(r.getX() + (i % 4) * kw, r.getY() + (i / 4) * kh + (i / 4) * gap / 2, kw, kh - gap);
    }
  } else {
    auto top = r.removeFromTop(30); info_ = top;
    banks_[1] = top.removeFromRight(52).withSizeKeepingCentre(52, 26); top.removeFromRight(6);
    banks_[0] = top.removeFromRight(52).withSizeKeepingCentre(52, 26);
    r.removeFromTop(8);
    const int kw = r.getWidth() / 4;
    for (int i = 0; i < 8; i++){
      const bool vis = (i / 4) == bank; knobs_[(size_t)i]->setVisible(vis);
      if (vis) knobs_[(size_t)i]->setBounds(r.getX() + (i % 4) * kw, r.getY(), kw, r.getHeight());
    }
  }
}
void Strip::mouseUp(const MouseEvent& e){
  if (lockRing >= 0 && info_.contains(e.getPosition()) && !(phone && (banks_[0].contains(e.getPosition()) || banks_[1].contains(e.getPosition())))){ if (onUnlock) onUnlock(); return; }
  if (!phone) return;
  for (int b = 0; b < 2; b++) if (banks_[b].contains(e.getPosition()) && bank != b){ bank = b; resized(); repaint(); }
}

// =================================================================================================================
// RingPanel: a phone, inside a ring
static const char* GEN_NAMES[8] = { "Euclid", "By hand", "Stochastic", "Turing", "Drum map", "Life", "Reply", "Chaos" };
using rows::midiName;
// ----- the generators, as the Rhythm key has them -----
static const std::array<Mode, App::GENS> GEN_M{ { Mode::Euclid, Mode::Grid, Mode::Stoch, Mode::Turing, Mode::Map, Mode::Life, Mode::Chaos, Mode::Reply } };
static const char* GEN_T[App::GENS] = { "Euclid", "By hand", "Stochastic", "Turing", "Drum map", "Life", "Order to chaos", "Reply" };
static int genIndex(Mode m){ for (int k = 0; k < App::GENS; k++) if (GEN_M[(size_t)k] == m) return k; return -1; }
// a generator's main value (what the middle of the ring and a sideways drag on the key change), and as the key says it
static double mainOf(const Ring& t){
  switch (t.mode){
    case Mode::Euclid: return t.k; case Mode::Grid: return t.im; case Mode::Stoch: return t.so.d; case Mode::Turing: return t.tu.lk;
    case Mode::Map: return t.mp.x; case Mode::Life: return t.ca.d; case Mode::Chaos: return t.lg.c; case Mode::Reply: return t.rp.tr;
  }
  return 0;
}
static String keyValue(const Ring& t){
  auto pc = [](double v){ return String(roundToInt(v * 100)) + "%"; };
  switch (t.mode){
    case Mode::Euclid: { int mine = 0; if (t.k == 0) for (int j = 0; j < t.n && j < STEPS_MAX; j++) mine += t.cells[(size_t)j].pin > 0 ? 1 : 0;   // (none of its own, over yours: yours are said)
      return mine > 0 ? "Yours " + String(mine) + "/" + String(t.n) : "Euclid " + String(t.k) + "/" + String(t.n); }
    case Mode::Grid: return t.im > 0 ? "Hand +" + pc(t.im) : String("By hand");   // (what Improvise adds)
    case Mode::Stoch: return "Stoch " + pc(t.so.d);
    case Mode::Turing: return "Turing " + pc(t.tu.lk);
    case Mode::Map: return "Map " + pc(t.mp.x);
    case Mode::Life: return "Life " + pc(t.ca.d);
    case Mode::Chaos: return "Chaos " + pc(t.lg.c);
    case Mode::Reply: return "Reply " + String(t.rp.tr > 0 ? "+" : "") + String(t.rp.tr);
  }
  return {};
}
// a ring's steps, small: round, as the rings are, or in a row where there's only room for that. A hit as big as it's loud
static void drawSteps(Graphics& g, Rectangle<float> a, Colour ink, const App::Picture& P, int pos){
  const int n = P.n; if (n <= 0 || a.getWidth() < 8 || a.getHeight() < 6) return;
  if (a.getWidth() > a.getHeight() * 3){
    const float h = jmin(a.getHeight(), 18.f), gap = n > 24 ? 1.f : 2.f, w = (a.getWidth() - gap * (float)(n - 1)) / (float)n; a = a.withSizeKeepingCentre(a.getWidth(), h);
    for (int j = 0; j < n; j++){
      const float v = P.v[(size_t)j], bh = v > 0 ? h * (0.35f + 0.65f * v) : 2.f;
      g.setColour(ink.withMultipliedAlpha(j == pos ? 1.f : v > 0 ? 0.85f : 0.35f));
      g.fillRoundedRectangle(a.getX() + (float)j * (w + gap), a.getBottom() - (j == pos ? jmax(bh, 5.f) : bh), jmax(0.8f, w), j == pos ? jmax(bh, 5.f) : bh, jmin(1.5f, w / 2));
    }
    return;
  }
  const float R0 = jmin(a.getWidth(), a.getHeight()) / 2, big = jlimit(1.3f, 4.f, MathConstants<float>::pi * R0 / (float)n * 0.72f), R = R0 - big; const auto c = a.getCentre();
  for (int j = 0; j < n; j++){
    const float v = P.v[(size_t)j], th = MathConstants<float>::twoPi * (float)j / (float)n;
    const Point<float> q(c.x + R * std::sin(th), c.y - R * std::cos(th));
    const float d = v > 0 ? big * (0.6f + 0.4f * v) : jmax(0.8f, big * 0.38f);
    if (j == pos){ g.setColour(ink.withMultipliedAlpha(0.35f)); const float e = big + 1.6f; g.fillEllipse(q.x - e, q.y - e, 2 * e, 2 * e); }
    g.setColour(ink.withMultipliedAlpha(v > 0 ? 1.f : 0.35f)); g.fillEllipse(q.x - d, q.y - d, 2 * d, 2 * d);
  }
}

RingPanel::RingPanel(){
  App::get().watch(this);
  int k = 0; for (auto* b : head()){ addChildComponent(b); b->fontSize = k == 1 || k == 2 ? 20.f : 12.f; k++; }
  onOff.onClick = [this]{ const int r = lockRing, st = lockStep; App::get().edit([r, st](Engine& E, Sound&){ if (r >= 0 && r < (int)E.rings.size() && st < E.rings[(size_t)r].n){ App::tapStep(E, r, st); E.ringChanged(r); } }); };
  prev.onClick = [this]{ if (onStep) onStep(-1); }; next.onClick = [this]{ if (onStep) onStep(1); };
  more.onClick = [this]{ nextPage(); };
  more.icon = [this](Graphics& g, Rectangle<float> r, Colour c){   // MORE, and a dash for each page, this one lit; beside a key's rows there's only room for the dashes
    const int n = pages(), at = page(); const auto o = r.getCentre(); const bool tall = more.getHeight() > more.getWidth();
    if (!tall){ g.setColour(c); g.setFont(T().ui(12, 800)); eui::spaced(g, "MORE", Rectangle<float>((float)more.getWidth(), 16).withCentre(o.translated(0, -7)), Justification::centred, 1.4f); }
    const float gap = 4, len = jlimit(5.f, 16.f, ((float)(tall ? more.getHeight() : more.getWidth()) - 20 - gap * (float)(n - 1)) / (float)jmax(1, n)), all = len * (float)n + gap * (float)(n - 1);
    for (int k = 0; k < n; k++){
      const float u = (float)k * (len + gap) - all / 2; g.setColour(k == at ? c : c.withMultipliedAlpha(0.3f));
      g.fillRoundedRectangle(tall ? Rectangle<float>(o.x - 2, o.y + u, 4, len) : Rectangle<float>(o.x + u, o.y + 7, len, 4), 1.5f);
    }
  };
  done.onClick = [this]{ if (onDone) onDone(); };
  addChildComponent(look); look.setName("Look");
  look.icon = [this](Graphics& g, Rectangle<float> r, Colour c){ if (onLook) onLook(g, Rectangle<float>((float)look.getWidth() - 12, jmin(44.f, (float)look.getHeight() - 14)).withCentre(r.getCentre()), look.active ? c : T().ring(App::get().sel)); };
}
void RingPanel::keepText(){   // the key, or for a moment why it can't
  if (!keep_) return;
  const bool say = saidAt_ != 0 && Time::getMillisecondCounter() - saidAt_ < 1600; if (!say) saidAt_ = 0;
  const bool two = keep_->getWidth() < 260;
  const String s = say ? (reply_ ? "ITS NOTES ARE\nANOTHER RING'S" : "NOTHING PLAYED\nYET") : String("CAPTURE WHAT\nIT PLAYED"), w = two ? s : s.replace("\n", " ");
  if (keep_->text != w){ keep_->text = w; keep_->repaint(); }
  keep_->setAlpha(reply_ && !say ? 0.45f : 1.f);
}
void RingPanel::setStep(int ring, int step){ lockRing = ring; lockStep = step; built_ = false; tick(); }
void RingPanel::nextPage(){ if (pages_.size() < 2) return; at_[slot()] = (page() + 1) % (int)pages_.size(); resized(); repaint(); }
void RingPanel::build(){
  if (!rows_.empty()){   // one of them may be what's asking (a choice that changes what there is to choose): freed once it's done
    for (auto& r : rows_) removeChildComponent(r.c.get());
    auto old = std::make_shared<rows::Rows>(std::move(rows_)); rows_.clear(); keep_ = nullptr; MessageManager::callAsync([old]{});
  }
  auto open = [this](rows::Tiles t){ if (onOpen) onOpen(std::move(t)); };
  if (editing()) rows_ = rows::stepRows(lockRing, lockStep, open);
  else if (lane >= 0) rows_ = rows::laneRows(lane, inside);
  else if (face == 0){
    auto k = std::make_unique<HwKey>(); k->fontSize = 12; keep_ = k.get();
    k->onClick = [this]{ if (reply_ || !onKeep || !onKeep()){ saidAt_ = Time::getMillisecondCounter(); keepText(); } };
    rows_ = rows::rhythmRows(std::move(k));
  }
  else if (face == 1) rows_ = rows::notesRows(open);
  else rows_ = rows::soundRows();
  for (auto& r : rows_) addChildComponent(*r.c);
  resized(); repaint();
}
// which rows are on which page, in the height there is: as many as a thumb can tell apart; what's over goes on
void RingPanel::paginate(int height){
  pages_.clear();
  const int cap = jmax(1, (height + GAP) / (ROW + GAP)); int last = 0; for (auto& r : rows_) last = jmax(last, r.page);
  for (int p = 0; p <= last; p++){
    std::vector<std::vector<int>> lines; int units = 0;
    for (int k = 0; k < (int)rows_.size(); k++) if (rows_[(size_t)k].page == p){ lines.push_back({ k }); units += rows_[(size_t)k].units; }
    if (units > cap) for (int k = 0; k < (int)rows_.size() && units > cap; k++){   // some can share a line
      const int w = rows_[(size_t)k].with; if (rows_[(size_t)k].page != p || w < 0) continue;
      int from = -1, to = -1; for (int l = 0; l < (int)lines.size(); l++){ if (lines[(size_t)l].size() == 1 && lines[(size_t)l][0] == k) from = l; if (lines[(size_t)l].size() == 1 && lines[(size_t)l][0] == w) to = l; }
      if (from < 0 || to < 0) continue;
      units -= rows_[(size_t)k].units; lines[(size_t)to].push_back(k); lines.erase(lines.begin() + from);
    }
    int used = 0; std::vector<std::vector<int>> pg;
    for (auto& l : lines){ const int u = rows_[(size_t)l[0]].units; if (used > 0 && used + u > cap){ pages_.push_back(std::move(pg)); pg.clear(); used = 0; } pg.push_back(l); used += u; }
    if (!pg.empty()) pages_.push_back(std::move(pg));
  }
  auto high = [&](const std::vector<std::vector<int>>& pg){ int u = 0; for (auto& l : pg) u += rows_[(size_t)l[0]].units; return u; };
  for (size_t p = 0; p + 1 < pages_.size();) if (high(pages_[p]) + high(pages_[p + 1]) <= cap){ for (auto& l : pages_[p + 1]) pages_[p].push_back(l); pages_.erase(pages_.begin() + (long)p + 1); } else p++;   // two that fit on one are one
}
void RingPanel::resized(){
  auto r = getLocalBounds();
  for (auto* b : head()) b->setVisible(editing()); title_ = {};
  if (editing()){   // the step: on or off, the one before, the one after, more about it, done
    const int hh = jlimit(ROW, 52, (r.getHeight() - 3 * GAP) / 4); auto h = r.removeFromTop(hh); r.removeFromTop(GAP);
    onOff.setBounds(h.removeFromLeft(86)); h.removeFromLeft(6); prev.setBounds(h.removeFromLeft(48)); h.removeFromLeft(6); next.setBounds(h.removeFromLeft(48)); h.removeFromLeft(6);
    done.setBounds(h.removeFromRight(68)); h.removeFromRight(6); more.setBounds(h);
  } else if (lane >= 0){   // a value's page: what it is, and done
    auto h = r.removeFromTop(jlimit(ROW, 52, (r.getHeight() - 3 * GAP) / 4)); r.removeFromTop(GAP); done.setBounds(h.removeFromRight(68)); done.setVisible(true); title_ = h;
  }
  paginate(r.getHeight()); if (lane >= 0 && !editing() && pages_.size() > 1) pages_.resize(1);   // (what goes over is only its words)
  const bool sound = !paged() && face == 2 && onLook, over = !editing() && pages() > 1; look.setVisible(sound);
  if (sound || over){   // beside the rows: the sound, small, and under it the next page
    auto c = r.removeFromRight(sound ? 54 : 46); r.removeFromRight(8);
    if (sound){ look.setBounds(over ? c.removeFromTop(jlimit(ROW, 72, (c.getHeight() - GAP) / 2)) : c); if (over) c.removeFromTop(GAP); }
    if (over){ more.setBounds(c); more.setVisible(true); }
  }
  more.repaint();
  for (auto& x : rows_) x.c->setVisible(false);
  if (!pages_.empty()){
    const auto& pg = pages_[(size_t)page()]; int units = 0; for (auto& l : pg) units += rows_[(size_t)l[0]].units;
    // the rows share the height there is, no taller than a thumb needs, in the middle of it (a step's: from the top)
    const int rh = jlimit(30, 58, (r.getHeight() - (units - 1) * GAP) / jmax(1, units));
    if (!paged()) r.removeFromTop(jmax(0, (r.getHeight() - units * rh - (units - 1) * GAP) / 2));
    for (auto& l : pg){
      const int u = rows_[(size_t)l[0]].units; auto line = r.removeFromTop(u * rh + (u - 1) * GAP); r.removeFromTop(GAP);
      if (l.size() > 1){ rows_[(size_t)l[1]].c->setBounds(line.removeFromRight(line.getWidth() * 42 / 100)); line.removeFromRight(8); rows_[(size_t)l[1]].c->setVisible(true); }
      rows_[(size_t)l[0]].c->setBounds(line); rows_[(size_t)l[0]].c->setVisible(true);
    }
  }
  if (editing()) headText();
  keepText();
}
void RingPanel::paint(Graphics& g){
  if (!title_.isEmpty()){ g.setColour(T().text); g.setFont(T().ui(15, 800)); eui::spaced(g, eui::RingsView::laneName(lane), title_.toFloat().withTrimmedLeft(4), Justification::centredLeft, 1.4f); }
}
void RingPanel::headText(){
  bool on = false; App::get().read([&](const Engine& E, const Sound&){ if (lockRing >= 0 && lockRing < (int)E.rings.size()) on = E.stepHit(E.rings[(size_t)lockRing], lockStep); });
  const String a = "STEP " + String(lockStep + 1) + (on ? "\nON" : "\nOFF");
  if (onOff.text != a){ onOff.text = a; onOff.repaint(); } onOff.setActive(on);
  more.setVisible(pages() > 1);
}
void RingPanel::tick(){
  const int i = App::get().sel;
  String sig = String(face) + "|" + String(lane) + (inside ? "i" : "") + "|" + String(lockRing) + "." + String(lockStep) + "|" + String(i) + "|" + String((int64)App::get().loads());
  const String part((int64)App::get().patternGen()); bool reply = false;
  App::get().read([&](const Engine& E, const Sound& S){
    if (i < 0 || i >= (int)E.rings.size()) return;
    const Ring& t = E.rings[(size_t)(editing() && lockRing < (int)E.rings.size() ? lockRing : i)];
    reply = E.rings[(size_t)i].mode == Mode::Reply;
    if (paged()) for (int l = 0; l < 4; l++) sig << "|" << (editing() ? rows::ownOf(t, l) : rows::ownOf(t, l) > 0 ? 1 : 0);   // (a step says how long; the page itself changes only with its choice)
    if (editing() || (lane < 0 && face == 1)){ sig << "|" << t.role << "|" << t.scale << "|" << t.root << "|" << (rows::ownNotes(t) ? 1 : rows::hasLine(t) ? 2 : 0); if (editing()) sig << "|" << t.oct << "|" << (int)t.mode; }   // (a generator tried changes nothing on the Rhythm key's page)
    if (!paged() && face == 2 && i < (int)S.rings.size()){ const auto& r = S.rings[(size_t)i]; sig << "|" << (r.hasSyn ? String(r.syn.k) : String(r.custom ? "own" : "kit")); }
    if (editing() && lockRing < (int)S.rings.size()) sig << (S.rings[(size_t)lockRing].hasSyn ? S.rings[(size_t)lockRing].syn.k : std::string("k"));
  });
  reply_ = reply;
  if (built_ && part != part_ && loads_ == App::get().loads()){   // a song went on to another part: a control that's in hand stays there till the finger lets go
    const bool writes = std::any_of(getChildren().begin(), getChildren().end(), [](Component* c){ auto* v = dynamic_cast<ValueBar*>(c); auto* n = dynamic_cast<rows::NumRow*>(c); return (v && v->writes.on()) || (n && n->writes.on()); });
    if (writes || (sig == sig_ && isMouseButtonDown(true))) return; }
  if (!built_ || ((sig != sig_ || part != part_) && !App::get().previewing())){ sig_ = sig; part_ = part; loads_ = App::get().loads(); built_ = true; build(); }   // (something tried on the ring: only once it's kept)
  if (editing()) headText(); else if (face == 0) keepText();
}

// =================================================================================================================
// Screen
static std::vector<Screen*>& screens();
Screen::Screen() : rings(App::get().live){
  App::get().watch(this); screens().push_back(this);
  bank = std::make_unique<FaderBank>();
  line = std::make_unique<LineView>(); addChildComponent(*line); line->onDone = [this]{ closeLine(); };
  bank->onAgain = [this](int k){ if (line_ && line->ring() < 0) closeLine(); else openLine(globalP("M" + String(k + 1), "m" + std::to_string(k + 1)), -1); };
  bank->onTouch = [this](int k, bool down){ rings.touchMacro(k, down); };
  for (auto* c : std::initializer_list<Component*>{ &rings, &top, &deck, &ribbon, &letters, &song, &songKeys, &mix, &mixKeys, &mixKeys.when, &side, &legend, &ctx, &strip, &tabDeck, &tabCtx, &panel, &surface, bank.get(), &faceR, &pick, &faceN, &faceS, &more, &pageDone }) addChildComponent(c);
  bindWave();
  for (auto* c : std::initializer_list<Component*>{ &moreMoves, &count, &movesKey, &quietWhy, &quietM, &quietS }) addChildComponent(c);
  moreMoves.onTap = [this]{ openPage(1); ctx.setTab(3); };   // (••• > MOD)
  for (auto* k : { &quietM, &quietS }){ const bool s = k->solo; k->onLand = [this, s]{ quietLand(s); }; k->onGone = [this, s](bool taken){ quietGone(s, taken); }; }
  addChildComponent(hint);
  quietWhy.onTap = []{ App::get().quiet([](std::vector<Ring>& R){ for (auto& t : R) t.solo = false; }); };
  // a phone upright: the faces, the full pages, the step
  bindRhythm(); bindNotes(); bindSound();
  more.icon = [](Graphics& g, Rectangle<float> r, Colour c){ g.setColour(c); for (int k = -1; k <= 1; k++) g.fillEllipse(Rectangle<float>(5, 5).withCentre(r.getCentre().translated(k * 8.f, 0))); };
  more.onClick = [this]{ openPage(1); };
  pageDone.fontSize = 11; pageDone.onClick = [this]{ openPage(0); };
  panel.onDone = [this]{ if (panel.lane >= 0) setLane(-1); else setLock(-1, -1); };
  panel.onStep = [this](int d){ const int r = strip.lockRing, n = r >= 0 && r < rings.state().nRings ? rings.state().rings[r].n : 0; if (n > 0) setLock(r, ((strip.lockStep + d) % n + n) % n); };
  panel.onOpen = [this](rows::Tiles t){ showList(std::move(t)); };
  pick.onTick = []{ phone::tick(); };
  rings.onFeel = []{ phone::tick(); };
  rings.onRow = [this](bool open){ if (!open) setLock(-1, -1); setFace(-1); };   // a row opened starts on the play keys
  panel.onKeep = [this]{ if (!App::get().keepRing(App::get().sel)) return false; rings.flash(); return true; };
  addChildComponent(guide);
  guide.onDone = []{ if (auto* p = App::get().props.get()){ p->setValue("guided", true); p->saveIfNeeded(); } };
  top.onGuide = [this]{ showGuide(); };
  top.onSong = [this]{ if (song_ && live_) openSong(false); openSong(true); song.follow = true; };
  top.onPlay = [this]{ auto& A = App::get(); if (!song_ || A.playing()) return; if (live_){ if (A.view.pieceOn) A.takeOver(); } else { A.playPiece(true, song.picked); song.follow = true; } };   // (PLAY under SONG: the song, from the picked section; under LIVE what each ring is on)
  top.onLens = [this](int l){ if (l == 2){ openSong(true); return; } if (song_){ openSong(false); rings.setZoom(l); return; } const int z = rings.zoom(); const bool inRing = z == 2 || z == 3; if (l && inRing){ rings.toRow(); return; } if (l && z == 1) rings.openRow(false); rings.setZoom(l ? 1 : inRing ? 3 : 0); };   // (a ring in hand stays in hand: its row, or big)
  top.onBack = [this]{ line_ = false; setLock(-1, -1); rings.setZoom(rings.zoom() == 2 ? 1 : 0); };
  top.onRing = [this](int i){ if (strip.lockRing >= 0 && i != strip.lockRing) setLock(-1, -1); if (i != App::get().sel && shown >= 0) setFace(-1); toRing(i); };
  rings.onGen = [](int i, int d){
    App::get().edit([i, d](Engine& E, Sound&){
      if (i < 0 || i >= (int)E.rings.size()) return; Ring& t = E.rings[(size_t)i];
      switch (t.mode){
        case Mode::Euclid: t.k = jlimit(0, t.n, t.k + d); break;
        case Mode::Grid: t.im = jlimit(0.0, 1.0, t.im + d * 0.05); break;
        case Mode::Stoch: t.so.d = jlimit(0.0, 1.0, t.so.d + d * 0.05); t.sq.clear(); break;
        case Mode::Turing: t.tu.lk = jlimit(0.0, 1.0, t.tu.lk + d * 0.05); break;
        case Mode::Life: t.ca.d = jlimit(0.0, 1.0, t.ca.d + d * 0.05); t.ca.sd.clear(); t.ca.row.clear(); break;
        case Mode::Reply: t.rp.tr = jlimit(-12, 12, t.rp.tr + d); break;
        case Mode::Map: t.mp.x = jlimit(0.0, 1.0, std::round((t.mp.x + d * 0.05) * 20) / 20); break;      // (across; the ring's middle is a pad for both)
        case Mode::Chaos: t.lg.c = jlimit(0.0, 1.0, std::round((t.lg.c + d * 0.02) * 200) / 200); break;
      }
      E.ringChanged(i);
    }, false);
  };
  rings.onGenXY = [](float x, float y){ App::get().edit([x, y](Engine& E, Sound&){ const int i = App::get().sel; if (i < 0 || i >= (int)E.rings.size()) return; Ring& t = E.rings[(size_t)i];
    if (t.mode == Mode::Map){ t.mp.x = std::round(x * 20) / 20; t.mp.y = std::round(y * 20) / 20; E.ringChanged(i); }
    else if (t.mode == Mode::Chaos){ t.lg.c = std::round(x * 200) / 200; t.lg.d = std::round(y * 20) / 20; E.ringChanged(i); } }, false); };
  rings.onGenPick = [this]{ if (page) openPage(0); if (faceR.isOpen()) faceR.cancel(); else faceR.open(); };   // the generator's name in the middle: the Rhythm key's tiles, and nothing else
  rings.readWave = [](int i, float* out, int n, float& hz){ const auto& S = App::get().scope(); hz = S.pitch(i); return S.read(i, out, n); };   // what each ring sounds like
  rings.onAudition = []{ App::get().audition(App::get().sel); };
  rings.onNote = [](int i, int p, int deg){ App::get().edit([i, p, deg](Engine& E, Sound&){
    if (i < 0 || i >= (int)E.rings.size()) return; Ring& t = E.rings[(size_t)i]; if (t.mode == Mode::Reply) return;
    if (t.mode != Mode::Grid) E.pinStep(i, p);
    t.cells[(size_t)p].deg = jlimit(0, 48, deg); E.ringChanged(i); }, false); };
  rings.onPlace = [](int i, int p, int deg){ App::get().edit([i, p, deg](Engine& E, Sound&){   // the piano roll: a note on that step, at that degree
    if (i < 0 || i >= (int)E.rings.size()) return; Ring& t = E.rings[(size_t)i]; if (t.mode == Mode::Reply || p < 0 || p >= t.n) return;
    if (!E.stepHit(t, p)) App::tapStep(E, i, p);
    if (t.mode != Mode::Grid) E.pinStep(i, p);
    t.cells[(size_t)p].deg = jlimit(0, 48, deg); E.ringChanged(i); }, false); };
  rings.onInner = [this](int i, int lane, int k, float v){
    App::get().edit([i, lane, k, v](Engine& E, Sound&){ if (i < 0 || i >= (int)E.rings.size()) return; Ring& t = E.rings[(size_t)i];
      if (lane == eui::RingsView::Pitch){ if (k >= 0 && k < t.line.n) t.line.a[(size_t)k] = (int)std::lround(v); E.ringChanged(i); }
      else if (k >= 0 && k < rows::ownOf(t, lane)){ t.own[(size_t)lane].a[(size_t)k] = rows::ownValue(lane, v); E.ringChanged(i); } }, false);
    if (lane == eui::RingsView::Pitch) hearLine(k, false); };
  rings.onLength = [](int i, int lane, int d){ App::get().edit([i, lane, d](Engine& E, Sound&){ if (i < 0 || i >= (int)E.rings.size()) return; Ring& t = E.rings[(size_t)i];
      if (lane == eui::RingsView::Pitch && rows::hasLine(t)){ euclid::lengthTo(t.line, t.line.n + d); E.ringChanged(i); }
      else if (rows::ownOf(t, lane) > 0){ euclid::lengthTo(t.own[(size_t)lane], t.own[(size_t)lane].n + d); E.ringChanged(i); } }, false); };
  rings.onLanePage = [this](int lane){ setLane(panel.lane >= 0 ? -1 : lane); };
  rings.onApart = [this](int lane, bool here){ const String n = eui::RingsView::laneName(lane); hint.brief(here ? n + " has its own ring now: pull it there." : n + " has its own length: tap its name again.", rings.getBounds().withTop(rings.getBottom()), rings.getBounds().reduced(8)); };
  rings.onHearNote = [this](int, int k){ hearLine(k, true); };
  rings.onOctave = [](int d){ App::get().edit([d](Engine& E, Sound&){ const int i = App::get().sel; if (i >= 0 && i < (int)E.rings.size()) E.rings[(size_t)i].oct = jlimit(0, 6, E.rings[(size_t)i].oct + d); }, false); };
  rings.onVoice = [](float x, float y){ App::get().edit([x, y](Engine&, Sound& S){   // (as on the glass: Tone is up, Shape across)
    const int i = App::get().sel; if (i < 0 || i >= (int)S.rings.size()) return; RingSound& r = S.rings[(size_t)i];
    if (!r.hasSyn){ r.dly = x; r.rev = y; return; }
    if (r.syn.k == "plaits"){ r.syn.mo = x; r.syn.ti = y; }
    else if (r.syn.k == "beads"){ r.syn.sz = x; r.syn.dn = y; }
    else { r.syn.co = x; r.syn.ti = y; } }, false); };
  top.onClassic = [this]{ if (onClassic) onClassic(); };
  rings.onSelect = [this](int i){ if (strip.lockRing >= 0 && i != strip.lockRing) setLock(-1, -1); if (i != App::get().sel && shown >= 0) setFace(-1); toRing(i); };   // (another row: it opens on the play keys too)
  rings.onToggle = [this](int i, int p){
    if (strip.lockRing >= 0 && !(i == strip.lockRing && p == strip.lockStep)){
      if (!zoomUi() || i != strip.lockRing) setLock(-1, -1);
      else if (!rings.dragging()){ setLock(i, p); return; }   // a phone, a step open: another step tapped opens that one (a slide paints, as ever)
    }
    if (!rings.dragging()) App::get().gesture();   // a stroke of hits painted is one undo step (it began with one)
    App::get().edit([i, p](Engine& E, Sound&){   // a Grid ring's step on or off; a generator's pinned (the generator keeps the rest; if it gives none, the ring is by hand now)
      if (i < 0 || i >= (int)E.rings.size() || p < 0 || p >= E.rings[(size_t)i].n) return;
      App::tapStep(E, i, p); E.ringChanged(i);
    }, false);
  };
  rings.onGestureStart = []{ App::get().gesture(); };
  rings.onRotate = [](int i, int d){ App::get().edit([i, d](Engine& E, Sound&){ E.rotateRing(i, d); }, false); };
  rings.onMute = [](int i){ App::get().quiet([i](std::vector<Ring>& R){ if (i < (int)R.size()) R[(size_t)i].mute = !R[(size_t)i].mute; }); };
  rings.onSolo = [](int i){ App::get().quiet([i](std::vector<Ring>& R){ if (i < (int)R.size()) R[(size_t)i].solo = !R[(size_t)i].solo; }); };
  rings.onPlay = []{ App::get().toggle(); };
  rings.onTempo = [](double bpm){
    App::get().edit([bpm](Engine& E, Sound&){ E.bpm = bpm; }, false);
  };
  rings.onHits = [](int i, int d){
    App::get().edit([i, d](Engine& E, Sound&){
      if (i < 0 || i >= (int)E.rings.size()) return;
      Ring& t = E.rings[(size_t)i];
      if (t.mode == Mode::Euclid){ t.k = jlimit(0, t.n, t.k + d); E.ringChanged(i); }
    }, false);
  };
  rings.onLane = [](int i, int p, int lane, float v){
    App::get().edit([i, p, lane, v](Engine& E, Sound&){
      if (i < 0 || i >= (int)E.rings.size()) return;
      Ring& t = E.rings[(size_t)i];
      if (t.mode == Mode::Reply || p < 0 || p >= t.n) return;
      Cell& c = t.cells[(size_t)p]; using R = eui::RingsView;
      if (lane == R::LaneA || lane == R::LaneB){ (lane == R::LaneA ? c.ma : c.mb) = v < 0 ? -1.0 : jlimit(0.0, 1.0, std::round((double)v * 100) / 100); E.ringChanged(i); return; }   // (these play whoever draws the step)
      if (t.mode != Mode::Grid) E.pinStep(i, p);   // a generator's step painted becomes yours
      const double lk = v < 0 ? -1.0 : jlimit(0.0, 1.0, std::round((double)v * 100) / 100);
      switch (lane){
        case R::Velocity: c.vel = jlimit(1, 127, (int)std::lround(v * 127)); break;
        case R::Chance: c.prob = std::round(v * 20) / 20; break;
        case R::Repeats: c.rat = jlimit(1, 8, (int)std::lround(v)); if (c.rat < 2){ c.rw = 1; c.rv = 0; c.ra = 0; } break;
        case R::Gate: c.gt = R::GATE[jlimit(0, R::GATES - 1, (int)std::lround(v))]; break;
        case R::Timbre: c.pl[0] = lk; break;
        default: break;
      }
      E.ringChanged(i);
    }, false);
  };
  rings.onZoom = [this](int z){ crash::crumb("zoom " + String(z)); top.setZoom(z); if (zoomUi()){ if (surface.isOpen() && surface.owner()) surface.owner()->cancel(); if (z == 0 || z == 1) setLock(-1, -1);
    if (!wasUp_ || !keysUp() || z == 3) setFace(-1); else resized(); } };   // a ring opened starts on the play keys (its row, its piano roll and back: what was there stays)
  top.onZoom = [this](int z){ if (song_) openSong(false); rings.setZoom(z); };
  rings.onHoldHub = [this]{ setLock(-1, -1); if (zoomUi()) openPage(2); else setMaster(!master_); };
  rings.onHoldStep = [this](int i, int p){ App::get().select(i); if (zoomUi() && rings.zoom() == 0) rings.setZoom(3); else if (zoomUi() && rings.zoom() == 1) rings.openRow(true); phone::tick(); setLock(i, p); };
  ctx.onDone = [this]{ setLock(-1, -1); };
  strip.onUnlock = [this]{ setLock(-1, -1); };
  top.onPatterns = [this]{ showPatterns(); };
  deck.onMore = [this]{ setLock(-1, -1); setMaster(true); ctx.setTab(3); sheet = 2; resized(); };
  deck.onKeep = [this](int){ rings.flash(); }; rings.keptWord = "CAPTURED AS STEPS"; rings.keptY = 60;   // (under how many rings, and AUTOMATE)
  movesKey.onTap = [this]{ auto& A = App::get(); A.recMoves = !A.recMoves; phone::tick(); crash::crumb(A.recMoves ? "moves on" : "moves off"); placeQuiet();
    hint.brief(A.recMoves ? A.playing() ? "Now move any slider: this block records it" : "Press PLAY and move any slider: the block records it" : "Off: sliders are just sliders again", movesKey.getBounds().translated(0, movesKey.getHeight() + 40), getLocalBounds().reduced(8)); };   // (under it: PLAY is over it)
  count.onTap = [this](int by){ ringsBy(by); }; rings.corner = Rectangle<float>(3, 3, (float)RingCount::W, (float)RingCount::H);
  auto say = [this](const String& s, Component& over){   // over what it's about; on its side the parts lie under the top bar's keys, and it's said at the foot of the glass
    if (song_ && (&over == &letters || &over == &side)){ const auto g = (live_ ? (Component&)mix : (Component&)song).getBounds(); hint.brief(s, g.withTop(g.getBottom()), g.reduced(8)); return; }   // (SONG and LIVE: at the foot of the glass, however it lies)
    if (&over == &letters && layout() == Side) hint.brief(s, rings.getBounds().withTop(rings.getBottom()), rings.getBounds().reduced(8)); else hint.brief(s, getLocalArea(&over, over.getLocalBounds()), getLocalBounds().reduced(8)); };
  letters.onSay = song.onSay = mix.onSay = [this, say](const String& s){ say(s, letters.isVisible() ? (Component&)letters : (Component&)side); };
  song.onHush = [this]{ hint.gone(); };
  mix.onWho = [this]{ App::get().refresh(); resized(); };
  side.onPick = [this](int k){ setSide(k == 0); }; mixKeys.keep->onClick = [this]{ keepWhatIPlayed(song, [this]{ setSide(false); }); };
  letters.section = [this]{ return song.picked; };
  letters.onDone = [this]{ song.own(-1, -1); }; letters.ownNow = [this]{ return song.ownLit(); }; song.onOwn = [this]{ App::get().refresh(); resized(); };
  letters.onPick = [this](int p){ if (letters.whose()){ song.setOwn(p); App::get().refresh(); ownWho(); return; } auto& A = App::get(); const int s = song.picked; song.follow = false;   // SONG: what the picked section plays
    if (p < 0){ const auto was = A.piece().rows; if (const int n = A.newPartAt(s); n >= 0 && s < (int)was.size()) letters.onSay("This section plays " + String::charToString((juce_wchar)('A' + n)) + " now, a copy of " + String::charToString((juce_wchar)('A' + was[(size_t)s].p))); return; }
    const auto rows = A.piece().rows; if (s >= (int)rows.size() || rows[(size_t)s].p == p) return; auto w = rows[(size_t)s]; w.p = p; w.m = -1; A.setSection(s, w); };
  ctx.onSay = say;
  top.undo.onClick = [this]{ hint.gone(); App::get().undo(); };
  deck.onSay = [this](const String& s, Rectangle<int> k){ hint.say(s, k + deck.getPosition(), getLocalBounds().reduced(8)); };
  rings.onHoldRing = [this](int i){ App::get().select(i); if (zoomUi()){ if (rings.zoom() == 1) rings.openRow(true); else rings.setZoom(3); return; } if (layout() != Wide){ sheet = 2; resized(); } };
  legend.onHold = [this](int i){ nameRing(&legend, i); };   // (a tablet's list: on a phone its keys are held for a solo)
  strip.onTouch = [this](int k, bool on){ rings.knob = on && !master_ ? k : -1; rings.knobColour = T().knob(k); };
  tabDeck.onClick = [this]{ sheet = sheet == 1 ? 0 : 1; resized(); };
  tabCtx.onClick = [this]{ sheet = sheet == 2 ? 0 : 2; resized(); };
}
static std::vector<Screen*>& screens(){ static std::vector<Screen*> v; return v; }
Screen::~Screen(){ App::get().unwatch(this); auto& v = screens(); v.erase(std::remove(v.begin(), v.end(), this), v.end()); }

// ----- M and S of the ring in hand -----
void Screen::quietLand(bool solo){
  Held& h = held_[solo ? 1 : 0]; h = { App::get().sel, true, false, Time::getMillisecondCounter(), App::get().patternGen() };
  App::get().quiet([&](std::vector<Ring>& R){ if (h.ring < 0 || h.ring >= (int)R.size()) return; bool& q = solo ? R[(size_t)h.ring].solo : R[(size_t)h.ring].mute; h.was = q; q = !q; });
}
void Screen::quietGone(bool solo, bool taken){
  Held& h = held_[solo ? 1 : 0]; if (!h.down) return; h.down = false;
  if (h.of != App::get().patternGen() || (!taken && Time::getMillisecondCounter() - h.at <= HOLD_MS)) return;   // (another pattern by now; or a tap: it stays)
  const int i = h.ring; const bool was = h.was;
  App::get().quiet([=](std::vector<Ring>& R){ if (i >= 0 && i < (int)R.size()) (solo ? R[(size_t)i].solo : R[(size_t)i].mute) = was; });
}
void Screen::touchesLost(int index){
  QuietKey::cancelTouch(index);
  if (index < 0) for (auto* s : screens()){ s->legend.touchesLost(); s->count.touchesLost(); s->letters.touchesLost(); s->song.touchesLost(); s->mix.touchesLost(); }
}
void Screen::toRing(int i){
  auto& A = App::get(); const int from = A.sel;
  if (i != from && zoomUi() && keysUp()){
    int others = 0; bool mine = false; A.read([&](const Engine& E, const Sound&){ for (int k = 0; k < (int)E.rings.size(); k++) if (E.rings[(size_t)k].solo){ if (k == from) mine = true; else others++; } });
    Held& h = held_[1]; if (!others && h.down && h.ring == from) h.ring = i;   // (S still under a finger: what it gives back is the ring in hand's now)
    if (!others && mine) A.quiet([=](std::vector<Ring>& R){ if (i >= 0 && i < (int)R.size() && from >= 0 && from < (int)R.size()){ R[(size_t)from].solo = false; R[(size_t)i].solo = true; } });
  }
  A.select(i);
}
void Screen::ringsBy(int by){
  auto& A = App::get(); const int n = (int)A.view.rings.size(); const String last = n ? A.view.rings.back().name : String();
  const bool did = by > 0 ? A.addRing() : A.removeRing();
  if (did && by > 0) rings.evolved(n);                // (it lights up, as a ring Evolve changed)
  hint.say(did ? by > 0 ? A.view.rings.back().name + " added" : last + " is gone. Undo brings it back" : by > 0 ? "Eight rings is the most" : "Four rings is the least",
           count.getBounds().translated(0, count.getHeight() + 40), getLocalBounds().reduced(8)); hint.say({}, {}, {});   // (under it, for a moment)
  placeQuiet(); if (did) phone::tick();
}
void Screen::openLine(const Param& p, int ring){ line->open(p, ring); line_ = true; resized(); phone::tick(); }
void Screen::noRoom(Component& c){   // under the control the finger's on (over it, at the foot of the screen): it only turned its knob
  bool lanes = false; const int r = App::get().sel; App::get().read([&](const Engine& E, const Sound&){ int n = 0; if (r >= 0 && r < (int)E.rings.size()) for (int l = 0; l < euclid::MOTION_LANES; l++) n += std::any_of(E.rings[(size_t)r].mod.routes.begin(), E.rings[(size_t)r].mod.routes.end(), [l](const euclid::ModRoute& q){ return moves::lane(q.s) == l || moves::lane(q.v) == l; }); lanes = n >= euclid::MOTION_LANES; });
  const auto b = getLocalArea(&c, c.getLocalBounds()); const bool below = b.getBottom() + 60 < getHeight();
  hint.brief(lanes ? "Eight sliders a ring is the most" : "Sixteen things that move a ring is the most", below ? b.translated(0, b.getHeight() + 48) : b, getLocalBounds().reduced(8));
}
void Screen::closeLine(){ if (!line_) return; line_ = false; resized(); }
void Screen::placeQuiet(){
  if (rings.isVisible() && rings.zoom() <= 1 && !keysUp() && !page) count.put(Rectangle<int>(RingCount::W, RingCount::H).withPosition(rings.getX() + 3, rings.getY() + 3), (int)App::get().view.rings.size());
  else count.setVisible(false);
  { auto& A = App::get(); auto put = [&](Rectangle<int> f){ bool w = A.heard.macroRec != 0; for (int k = 0; k < A.heard.nRings; k++) w = w || A.heard.rings[k].moRec; movesKey.put(f, A.recMoves, A.playing(), w); };
    const auto m = rings.quietKey(false, glass_); const auto at = rings.getPosition();
    if (page || song_ || line_) movesKey.setVisible(false);
    else if (count.isVisible()){ const int w = rings.zoom() == 1 || !zoomUi() ? (int)MovesKey::SMALL : (int)MovesKey::W; put(Rectangle<int>(w, MovesKey::H).withPosition(zoomUi() ? rings.getRight() - 3 - w : count.getRight() + 8, rings.getY() + 3)); }   // (GRID: its steps' numbers are there. A tablet: a ring's LFO is, and the circle is right beside)
    else if (rings.zoom() == 1) movesKey.setVisible(false);   // (a row open: no room; PLAY says it's lit)
    else if (zoomUi() && keysUp() && !m.isEmpty() && !glass_ && rings.zoom() != 3){   // the piano roll: beside the M, and why it's quiet beside that. No room for both: PLAY says it's lit
      const auto f = m.toNearestInt().withWidth(MovesKey::SMALL).withX((int)m.getX() - 11 - MovesKey::SMALL); const auto& R = A.view.rings; const int i = A.sel; const bool mute = i >= 0 && i < (int)R.size() && R[(size_t)i].mute;
      const bool other = !mute && i >= 0 && i < (int)R.size() && !R[(size_t)i].solo && std::any_of(R.begin(), R.end(), [](const auto& x){ return x.solo; });
      const auto why = rings.quietWhy(false); const float word = GlyphArrangement::getStringWidth(T().mono(12, 600), mute ? "MUTED" : "SOLO");
      if ((mute || other) && word <= why.getWidth() - 3 && (float)f.getX() - 9 - why.getX() < word) movesKey.setVisible(false); else put(f + at); }
    else if (const auto c = rings.quietKey(false, true), d = rings.quietKey(true, true); zoomUi() && keysUp() && !c.isEmpty() && (rings.isVisible() || glass_))   // the big ring, or its wave: beside the M in the corner
      put(Rectangle<int>(MovesKey::SMALL, MovesKey::H).withCentre({ (int)(d.getX() - c.getRight() < 20 ? d.getRight() : c.getRight()) + 12 + MovesKey::SMALL / 2, (int)c.getCentreY() }) + at);
    else movesKey.setVisible(false); }
  {   // (and "+2", beside the open ring's cables)
    const auto k = rings.moreKey(); moreMoves.put(k.toNearestInt() + rings.getPosition(), rings.isVisible() && !guide.isVisible() && !(page && layout() == Phone) ? k.isEmpty() || line_ ? 0 : rings.moreMoves() : 0); }
  const View& v = App::get().view; const int i = App::get().sel, n = (int)v.rings.size(); const bool full = page != 0 && layout() == Phone;   // (on its side the ring stays beside its page, and its keys on it)
  const bool here = !line_ && zoomUi() && keysUp() && i >= 0 && i < n && !guide.isVisible() && (!full || page == 1);
  auto away = [this]{ for (auto* c : std::initializer_list<Component*>{ &quietM, &quietS, &quietWhy }) c->setVisible(false); };
  if (!full || !here) ctx.setHead(-1, false);
  if (!here){ away(); return; }
  const auto& r = v.rings[(size_t)i]; StringArray says, who; for (int k = 0; k < n; k++) if (k != i && v.rings[(size_t)k].solo) who.add(v.rings[(size_t)k].name.toUpperCase());
  const bool can = !r.mute && !r.solo && who.size() > 0;
  if (r.mute) says = { "MUTED" };
  else if (can){ const String c(who.size()); if (who.size() == 1) says = { who[0] + " IS SOLO", who[0] + " SOLO" }; else { if (who.size() == 2) says.add(who[0] + " + " + who[1] + " ARE SOLO"); says.addArray({ c + " RINGS ARE SOLO", c + " ARE SOLO" }); } says.add("SOLO"); }
  if (full){
    const auto d = pageDone.getBounds().toFloat(); const Rectangle<float> s(d.getX() - 6 - 44, d.getY(), 44, d.getHeight()), m = s.translated(-50, 0); const int top = ctx.getY() + 2;
    auto touch = [&](Rectangle<float> f){ return Rectangle<int>((int)f.getX() - 3, top, 50, 46); };
    quietM.put(touch(m), m, QuietKey::Page, r.mute); quietS.put(touch(s), s, QuietKey::Page, r.solo);
    const int right = (int)m.getX() - 6 - ctx.getX(); ctx.setHead(right, says.size() > 0);
    const Rectangle<int> a(ctx.getX() + 14, top - 2, right - 14, 46); quietWhy.put(a, a.toFloat().withTrimmedLeft(20).withTrimmedTop(24).withHeight(16), says, can, Justification::centredLeft); return;   // (under its name)
  }
  const bool wv = glass_; const auto m = rings.quietKey(false, wv), s = rings.quietKey(true, wv), w = rings.quietWhy(wv); if (m.isEmpty()){ away(); return; }
  const auto o = rings.getPosition(); const bool corner = wv || rings.zoom() == 3; const float dx = jlimit(2.f, 4.f, (s.getX() - m.getRight()) / 2);
  auto put = [&](QuietKey& k, Rectangle<float> f, bool on){ f += o.toFloat(); k.put(f.expanded(dx, 4).toNearestInt(), f, corner ? QuietKey::Glass : QuietKey::Head, on); };
  put(quietM, m, r.mute); put(quietS, s, r.solo);
  auto a = w.toNearestInt() + o; if (corner && movesKey.isVisible() && movesKey.getBounds().reduced(6, 0).intersects(a.withHeight(jmax(20, a.getHeight())))){ const int cut = movesKey.getRight() - 4 - a.getX(); if (cut > 0 && cut * 2 < a.getWidth() - 40) a = a.reduced(cut, 0); }   // (AUTOMATE is beside the M)
  if (!corner && movesKey.isVisible()) a.setRight(jlimit(a.getX(), a.getRight(), movesKey.getX()));
  auto big = a; if (corner && a.getBottom() > s.getY() + o.y) big.setBottom(jlimit(a.getBottom(), rings.getBottom() + 12, a.getY() + 44));   // (low between them: a finger may land on the glass's edge too)
  else if (corner && a.getHeight() < 44) big.setTop(a.getBottom() - 44);   // (on its side, over them)
  quietWhy.put(big, a.toFloat().withTrimmedRight(corner ? 0.f : 3.f), says, can, corner ? Justification::centred : Justification::centredRight);
}
void Screen::setMaster(bool m){ master_ = m; rings.hubFocus = m; strip.master = m; ctx.setMaster(m); strip.repaint(); }
void Screen::setLock(int ring, int step){
  if (ring == strip.lockRing && step == strip.lockStep) return;
  if (ring >= 0 && master_) setMaster(false);
  if (ring >= 0) setLane(-1);
  strip.lockRing = rings.lockRing = ring; strip.lockStep = rings.lockStep = step;
  if (zoomUi()){ panel.setStep(ring, step); resized(); return; }   // a phone: the step under (or beside) the ring
  ctx.setStep(ring, step);
  if (ring >= 0 && layout() == Side && sheet != 0){ sheet = 0; resized(); }   // on its side the sheets cover the knobs: the step goes on the knobs
}
// (on an answering ring they're another ring's steps: nothing to set)
void Screen::setLane(int l){
  if (l >= 0){ bool reply = true; App::get().read([&](const Engine& E, const Sound&){ const int i = App::get().sel; reply = i < 0 || i >= (int)E.rings.size() || E.rings[(size_t)i].mode == Mode::Reply; }); if (reply || !zoomUi() || !keysUp() || page) l = -1; }
  if (l == panel.lane) return;
  if (l >= 0){ crash::crumb(String("lane ") + eui::RingsView::laneName(l)); if (surface.isOpen() && surface.owner()) surface.owner()->cancel(); setLock(-1, -1); }
  panel.setLane(l, rings.zoom() == 3); rings.lanePage = l >= 0; resized();
}
void Screen::openSong(bool on){
  if (on == song_) return; song.own(-1, -1);
  crash::crumb(on ? "SONG" : "out of SONG"); letGo(); letters.shut(); song.touchesLost(); mix.touchesLost();
  if (on){ setLock(-1, -1); if (rings.zoom() == 1) rings.openRow(false); rings.setZoom(0); }
  if (auto& A = App::get(); on) live_ = A.view.pieceOn ? false : A.playing() ? true : live_;   // (opened, nothing changes in what's heard: the side that leads)
  song_ = on; resized(); if (on){ song.opened(); mix.opened(); }
}
void Screen::ownWho(){ const auto& R = App::get().view.rings; const int r = song.ownR(); const bool on = song_ && !live_ && song.ownS() >= 0 && r >= 0 && r < (int)R.size(); letters.setWhose(on ? R[(size_t)r].name.toUpperCase() : String(), on ? T().ring(r) : Colour(), on ? song.ownLit() : -1); }
void Screen::setSide(bool live){
  if (live == live_) return; song.own(-1, -1); crash::crumb(live ? "LIVE" : "LIVE to SONG"); letGo(); letters.shut(); song.touchesLost(); mix.touchesLost(); live_ = live; auto& A = App::get();
  if (live && A.view.pieceOn) A.takeOver(); if (!live && A.playing() && !A.view.pieceOn) A.playPiece(true, song.picked);
  resized(); if (live) mix.opened(); else song.opened();
}
void Screen::openPage(int p){
  setLane(-1);
  crash::crumb("page " + String(p));
  page = p;
  if (p == 1){ setMaster(false); ctx.setStep(-1, -1); ctx.setTab(jmax(0, shown)); }
  if (p == 2){ setMaster(true); ctx.setStep(-1, -1); }
  if (p == 0 && master_) setMaster(false);
  resized();
}
void Screen::tapFace(int f){
  setFace(f == shown && !panel.paged() ? -1 : f);
}
void Screen::showList(rows::Tiles t){
  if (surface.isOpen() && surface.owner()) surface.owner()->cancel();
  pick.name = t.name; pick.columns = t.columns; pick.colour = T().ring(App::get().sel);
  pick.setBounds(panel.getX(), panel.getBottom(), panel.getWidth(), 1);
  pick.tiles = [k = t.tiles]{ return k; }; pick.current = [c = t.current]{ return c; };
  pick.onHear = t.hear; pick.onKeep = [this, keep = t.keep](int k){ if (keep) keep(k); panel.tick(); };
  pickRing_ = App::get().sel; pickOf_ = App::get().patternGen();
  pick.open();
}
void Screen::setFace(int f){
  if (surface.isOpen() && surface.owner()) surface.owner()->cancel();   // a list left open: closed, all as it was
  setLock(-1, -1); setLane(-1);
  const bool fresh = f != shown; shown = jlimit(-1, 2, f); panel.setFace(jmax(0, shown)); if (fresh) panel.firstPage(); rings.face = jmax(0, shown);   // (the play keys: the ring shows its rhythm)
  resized();
}
void Screen::dock(Rectangle<int> b, int gap){
  const int w = (b.getWidth() - 3 * gap - 64) / 3; int x = b.getX(); const int f = panel.paged() ? -1 : shown;
  for (auto* k : std::initializer_list<Component*>{ &faceR, &faceN, &faceS }){ k->setBounds(x, b.getY(), w, b.getHeight()); k->setVisible(true); x += w + gap; }
  more.setBounds(x, b.getY(), b.getRight() - x, b.getHeight()); more.setVisible(true);
  faceR.setActive(f == 0); faceN.setActive(f == 1); faceS.setActive(f == 2);   // (the play keys, or a step held: none of them, one tap from all)
}
void Screen::playKeys(Rectangle<int> b){
  auto show = [](Component& c, Rectangle<int> r){ c.setBounds(r); c.setVisible(true); };
  legend.row = true; show(legend, b.removeFromTop(94)); b.removeFromTop(8);
  show(*bank, b.removeFromTop(42)); bank->resized(); b.removeFromTop(8);
  deck.phone = true; show(deck, b); deck.resized();
}
// the tour: what to play first, over the real screen
// crash reports: shared from the phone (Gmail, Drive, a chat...) for the symbols to read
void shareCrashes(const juce::Array<juce::File>& files){
  static juce::ScopedMessageBox box;
  if (files.isEmpty()){ box = juce::AlertWindow::showScopedAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::NoIcon).withTitle("Crash reports").withMessage("No crashes recorded. Good.").withButton("OK"), nullptr); return; }
  juce::Array<juce::URL> urls; for (auto& f : files) urls.add(juce::URL(f));
  phone::share(urls);
}
void Screen::showGuide(){
  if (!zoomUi()) return;
  openPage(0); setLock(-1, -1); rings.setZoom(0); resized();
  auto in = [this](Component& c){ return getLocalArea(&c, c.getLocalBounds()); };
  std::vector<Guide::Step> s;
  s.push_back({ "Play", "Tap the middle to start and stop. Drag it up or down for the tempo; hold it for the master's pages.",
                [this]{ const auto c = rings.getPosition() + rings.hubCentre().toInt(); const int r = (int)(rings.hubRadius() * 1.35f); return Rectangle<int>(2 * r, 2 * r).withCentre(c); } });
  s.push_back({ "Every ring is an instrument", "Its steps go round as it plays. Tap a ring to go inside it: its rhythm, its notes and its sound. In the corner, + adds a ring and - takes the last one away.",
                [this, in]{ return in(rings); } });
  s.push_back({ "Rings or grid", "The same rings as circles, or as rows. In GRID, tap a row to open it: tap its steps on and off, slide to paint, drag one up or down.",
                [this, in]{ return in(top.zRings).getUnion(in(top.zMatrix)); } });
  s.push_back({ "Ring keys", "Tap a ring's key to mute it, hold it to solo. The lit one is the ring you're shaping. Inside a ring, M and S do it: tap to keep it, or hold for just a moment.", [this, in]{ return in(legend); } });
  s.push_back({ "Tension and macros", "One fader, five jobs: TENSION pushes the harmony; M1 to M4 are your macros. Move one and the rings it moves light up and say what it turns.",
                [this, in]{ return in(*bank); } });
  s.push_back({ "Automation", "Records what your hand does to a slider. Light AUTOMATE, play, and move one: the block plays it again. Tap the word AUTOMATION on that slider to see the line, and draw it with a finger.",
                [this, in]{ return movesKey.isVisible() ? getLocalArea(&movesKey, movesKey.face()) : in(rings); } });
  s.push_back({ "What moves what", "Colour says who: a ring's own, a macro's own, green for the rest. Tap a name under a fader for how much. SIDECHAIN, in SOUND, makes a ring step back at each hit of another.",
                [this, in]{ return in(rings); } });
  s.push_back({ "Parts", "+ keeps what you have and goes on with a copy: A, B, C. Tap a letter to go there on the next bar.",
                [this, in]{ return in(letters); } });
  s.push_back({ "Live and song", "SONG, on top, has two sides. LIVE: take each ring to any part's block, with as many fingers as you like. SONG: the parts in a row. CAPTURE WHAT I PLAYED makes a song of it.",
                [this, in]{ return in(top.zSong.isVisible() ? top.zSong : top.zRing); } });   // (a phone's third key on top, a tablet's fourth)
  s.push_back({ "Perform", "FILL while held. DEJA VU loops what you just heard; CAPTURE turns it into steps. RANDOM shakes it up: hold it to go back, drag it sideways to keep it changing.",
                [this, in]{ return in(deck); } });
  s.push_back({ "Make it yours", "Try a demo from the menu: a genre each, its macros ready. EXPORT, in there too, makes audio and MIDI files of what you play. Anything you do comes back with the arrow.",
                [this, in]{ return in(top.menu).getUnion(in(top.undo)); } });
  guide.setBounds(getLocalBounds()); guide.start(std::move(s));
}
bool Screen::back(){
  if (guide.isVisible()){ guide.finish(); return true; }
  if (line_){ closeLine(); return true; }              // the line, large: the glass again
  for (auto* k : faces()) if (k->inHand()){ k->cancel(); return true; }
  if (surface.isOpen() && surface.owner()){ surface.owner()->cancel(); return true; }   // a key's tiles, or a list: closed, all as it was
  if (letters.isVisible() && letters.held() >= 0){ letters.shut(); return true; }   // a letter's own keys: the letters again
  if (page){ openPage(0); return true; }
  if (song_ && !live_ && song.ownS() >= 0){ song.own(-1, -1); return true; }   // a block's letters: the section's again
  if (song_ && !live_ && song.aiming()){ song.aim(false); return true; }   // GO TO: never mind
  if (liveUp() && mix.who() != LiveView::NOBODY){ mix.setWho(LiveView::NOBODY); return true; }   // BY ITSELF: closed
  if (song_){ openSong(false); return true; }        // SONG: the rings
  if (strip.lockRing >= 0){ setLock(-1, -1); return true; }
  if (panel.lane >= 0){ setLane(-1); return true; }  // a value's page: what was there before it
  if (glass_){ setWave(false); return true; }        // the sound on the glass: the ring again
  if (zoomUi() && keysUp() && shown >= 0){ setFace(-1); return true; }   // a key's controls: the play keys again
  if (sheet){ sheet = 0; resized(); return true; }
  const int z = rings.zoom();
  if (zoomUi() && (z == 2 || z == 3)){ rings.setZoom(z == 2 ? 1 : 0); return true; }
  if (zoomUi() && z == 1 && rings.rowOpen()){ rings.openRow(false); return true; }
  if (zoomUi() && z == 1){ rings.setZoom(0); return true; }   // the grid: the rings, the main screen
  return false;
}
void Screen::showPatterns(){
  auto page = std::make_unique<SongPage>();
  page->setSize(jmin(400, getWidth() - 24), jmin(640, getHeight() - 90));
  const auto at = layout() == Wide ? Rectangle<int>(top.getX() + 330, top.getY(), 120, top.getHeight()) : top.getBounds().withSizeKeepingCentre(60, top.getHeight());
  CallOutBox::launchAsynchronously(std::move(page), at, this);
}
void Screen::paint(Graphics& g){
  const auto& t = T();
  if (glass_ && wave->isVisible()) g.excludeClipRegion(wave->getBounds().reduced(10));   // (it covers this, but for its round corners)
  g.fillAll(t.body);
  for (auto& s : screens_){
    auto b = s.toFloat().expanded(6);
    g.setColour(t.bezelLine); g.fillRoundedRectangle(b.expanded(1), 17);
    g.setColour(t.bezel); g.fillRoundedRectangle(b, 16);
  }
}
void Screen::resized(){
  const bool touring = guide.isVisible();
  for (auto* c : getChildren()) c->setVisible(false);
  if (touring){ guide.setVisible(true); guide.setBounds(getLocalBounds()); }
  if (!guideChecked_ && zoomUi() && getWidth() > 0 && !guideOff){   // the first time a phone opens it: the tour
    guideChecked_ = true;
    if (auto* p = App::get().props.get()) if (!p->getBoolValue("guided", false)){ SafePointer<Screen> self(this); Timer::callAfterDelay(700, [self]{ if (self) self->showGuide(); }); }
  }
  screens_.clear();
  rings.home = shown < 0 && !panel.paged();
  const bool inSong = song_ && !page; letters.setPicks(inSong); ownWho(); top.song = song_; const bool lives = inSong && live_; side.setLit(live_ ? 0 : 1);
  auto r = insets.subtractedFrom(getLocalBounds());
  auto show = [](Component& c, Rectangle<int> b){ c.setBounds(b); c.setVisible(true); };
  auto screen = [&](Component& c, Rectangle<int> b){ b = b.reduced(6); screens_.push_back(b); show(c, b); };
  rings.opens = zoomUi();
  auto sideRow = [&](Rectangle<int> q, int most){   // LIVE | SONG, and beside it when a block lands, or what the picked section plays
    if (lives){ q = q.withWidth(jmin(q.getWidth(), most)); show(side, q.removeFromLeft(jlimit(104, 132, q.getWidth() * 36 / 100))); q.removeFromLeft(8); show(mixKeys.when, q); }
    else { if (!letters.whose()){ show(side, q.removeFromLeft(jlimit(104, 132, q.getWidth() * 36 / 100))); q.removeFromLeft(8); } show(letters, q.withWidth(jmin(q.getWidth(), jmax(most, 480)))); } };   // (a block that's held: all of it for its letters)
  if (!zoomUi()){ rings.phone = false; legend.mutes = false; deck.keys = false; top.lens2 = false; top.inRing = false; page = 0; }
  if (layout() == Wide){
    r = r.reduced(16, 12);
    top.compact = false; show(top, r.removeFromTop(36)); r.removeFromTop(12); top.resized();
    strip.phone = false; strip.grid = false; show(strip, r.removeFromBottom(124)); r.removeFromBottom(12); strip.resized();
    deck.phone = false; show(deck, r.removeFromLeft(128)); r.removeFromLeft(12); deck.resized();
    const auto beside = r.removeFromRight(296); r.removeFromRight(12); if (!inSong) screen(ctx, beside); top.setZoom(rings.zoom());
    ribbon.showXY = true; screen(ribbon, r.removeFromTop(56)); r.removeFromTop(12);
    auto strip2 = r.removeFromBottom(PartStrip::H); r.removeFromBottom(10); if (inSong) sideRow(strip2, 400); else show(letters, strip2);
    if (inSong){   // SONG: its blocks where the rings and their keys are, its keys where the ring's pages are
      if (lives){ screen(mix, r); show(mixKeys, beside.withHeight(jmin(beside.getHeight(), 5 * 56 + 4 * 8))); mixKeys.resized(); }
      else { screen(song, r); show(songKeys, beside.withHeight(jmin(beside.getHeight(), SongPanel::ROWS * 56 + (SongPanel::ROWS - 1) * 8))); songKeys.resized(); }
      wasUp_ = false; glass_ = false; wave->cancel(); letGo(); pick.cancel(); placeQuiet(); repaint(); return;
    }
    legend.row = false; show(legend, r.removeFromLeft(150)); r.removeFromLeft(12);
    screen(rings, r);
  } else if (layout() == Side){
    // a phone on its side: the zoom design turned: the rings (or the ring) on the left; on the right the ring keys (or
    // the ring's face and the faces, or the step), with Tension and the perform keys always under them; the chords in
    // the top bar; the full pages over the right side, the ring still there to play
    rings.phone = true; legend.mutes = true; deck.keys = true; top.lens2 = true;
    const int z = rings.zoom(); const bool inRing = z == 2 || z == 3;
    r = r.reduced(12, 8);
    auto row = r.removeFromTop(44); r.removeFromTop(8);
    top.compact = true; top.inRing = inRing && !page; show(top, row); top.resized(); top.setZoom(z);
    auto right = r.removeFromRight(jlimit(330, 400, r.getWidth() * 42 / 100)); r.removeFromRight(10);
    if ((!inRing || inSong) && !page){ const auto mid = top.middle(); if (mid.getWidth() > 160){ ribbon.showXY = false; screen(ribbon, Rectangle<int>(top.getX() + mid.getX(), row.getY(), mid.getWidth(), row.getHeight())); } }
    if (inSong){   // SONG: its blocks for the glass, the parts and its keys beside it
      sideRow(right.removeFromTop(PartStrip::H), right.getWidth()); right.removeFromTop(8);
      if (lives){ screen(mix, r); show(mixKeys, right); mixKeys.resized(); } else { screen(song, r); show(songKeys, right); songKeys.resized(); }
      wasUp_ = false; glass_ = false; wave->cancel(); letGo(); pick.cancel(); placeQuiet(); repaint(); return;
    }
    screen(rings, r);
    if (page){
      screen(ctx, right);
      pageDone.setBounds(ctx.getRight() - 12 - 84, ctx.getY() + 8, 84, 34); pageDone.setVisible(true); pageDone.toFront(false);
      glass_ = false; wave->cancel(); letGo(); placeQuiet(); repaint(); return;
    }
    auto keys = right.removeFromBottom(60); right.removeFromBottom(8);
    if (!panel.paged()){ show(*bank, right.removeFromBottom(42)); bank->resized(); right.removeFromBottom(8); }   // (a step held needs the room)
    deck.phone = true; show(deck, keys); deck.resized();
    if (!keysUp()){ show(letters, right.removeFromTop(PartStrip::H)); right.removeFromTop(8); legend.row = true; show(legend, right); }
    else {
      dock(right.removeFromBottom(jlimit(48, 62, right.getHeight() - 158)), 8); right.removeFromBottom(8);
      if (panel.paged() || shown >= 0){ show(panel, right); panel.resized(); } else { legend.row = true; show(legend, right); }
      show(surface, right);
    }
  } else if (layout() == Phone){
    // a phone upright: the rings, the grid or one ring; under it the parts (not under one ring); then the play keys (the ring keys to mute, Tension and the
    // macros, the perform keys), always in the same place; along the foot the chords, or, a ring or a row open, its keys,
    // whose controls (or the step held) take the play keys' place while they're wanted. The full pages go over it all
    rings.phone = true; legend.mutes = true; deck.keys = true; top.lens2 = true;
    const int z = rings.zoom(); const bool inRing = z == 2 || z == 3;
    r = r.reduced(14, 10);
    top.compact = true; top.inRing = inRing && !page; show(top, r.removeFromTop(44)); top.resized(); top.setZoom(z); r.removeFromTop(8);
    if (page){
      screen(ctx, r);
      pageDone.setBounds(ctx.getRight() - 12 - 84, ctx.getY() + 8, 84, 34); pageDone.setVisible(true); pageDone.toFront(false);
      glass_ = false; wave->cancel(); letGo(); placeQuiet(); repaint(); return;
    }
    r.removeFromBottom(jmax(0, foot - insets.getBottom() - 10));   // the keys stay clear of the home swipe
    const int tray = jlimit(52, 66, r.getHeight() - PLAY_H - 18 - PartStrip::H - 8 - r.getWidth() - 50);
    const int songs = jmax((int)SongPanel::LEAST, PLAY_H + 8 + tray);   // how high SONG's keys are. LIVE's own are as high once a ring is chosen, where the rings leave room: so LIVE | SONG stays under the thumb
    if (lives){   // LIVE: all the rings in sight, each 44 high at least, and what's left under them
      const int n = jmax(4, (int)App::get().view.rings.size()), least = 12 + LiveView::TOP + 6 + n * LiveView::LOW; auto under = r.removeFromBottom(jlimit(PartStrip::H + 8 + mixKeys.least(), PartStrip::H + 8 + (mixKeys.tall() ? jmax(songs, mixKeys.least()) : mixKeys.most()), r.getHeight() - 10 - least)); r.removeFromBottom(10);
      sideRow(under.removeFromTop(PartStrip::H), under.getWidth()); under.removeFromTop(8); screen(mix, r); show(mixKeys, under); mixKeys.resized();
      wasUp_ = false; glass_ = false; wave->cancel(); letGo(); pick.cancel(); placeQuiet(); repaint(); return;
    }
    if (inSong){   // SONG: its blocks for the glass, its keys where the play keys and the chords are
      show(songKeys, r.removeFromBottom(songs)); songKeys.resized(); r.removeFromBottom(8); sideRow(r.removeFromBottom(PartStrip::H), r.getWidth()); r.removeFromBottom(10); screen(song, r);
      wasUp_ = false; glass_ = false; wave->cancel(); letGo(); pick.cancel(); placeQuiet(); repaint(); return;
    }
    const bool up = keysUp();
    const auto along = r.removeFromBottom(tray); r.removeFromBottom(8);
    const auto keys = r.removeFromBottom(PLAY_H);
    if (!inRing){ r.removeFromBottom(8); show(letters, r.removeFromBottom(PartStrip::H)); }   // (one ring open: the glass has its room)
    r.removeFromBottom(10);
    screen(rings, r);
    if (up) dock(along, 8); else { ribbon.showXY = false; screen(ribbon, along); }
    if (up && (panel.paged() || shown >= 0)){ show(panel, keys); panel.resized(); } else playKeys(keys);
    if (up) show(surface, keys);
  }
  wasUp_ = keysUp(); if (!wasUp_ && panel.lane >= 0){ rings.lanePage = false; panel.setLane(-1, false); }   // (no ring in hand: nor its value's page)
  if (!letters.isVisible()) letters.shut();
  glass_ = glass_ && doorOn(); panel.look.setActive(glass_);
  if (glass_){ const auto b = rings.getBounds(), m = rings.quietKey(false, true).toNearestInt(), s = rings.quietKey(true, true).toNearestInt(); rings.setVisible(false); wave->leave(b.getHeight() - m.getY() + 4, s.getX() - m.getRight() < 20 ? s.getRight() + 12 : 0); show(*wave, b); } else wave->cancel();
  if (line_ && !(line->here() && rings.isVisible() && !page && !song_ && (line->ring() < 0 || (keysUp() && line->ring() == App::get().sel)))) line_ = false;   // (another ring, another page: it's gone)
  if (line_){ const auto b = rings.getBounds(); rings.setVisible(false); line->put(b, b.getX(), layout() == Phone ? getWidth() - b.getRight() : 6); line->setVisible(true); line->toFront(false); }
  placeQuiet();
  if (!surface.isVisible()){ letGo(); pick.cancel(); }   // gone from the screen: whatever they had open or in hand goes with it
  repaint();
}
void Screen::tick(){
  const View& v = App::get().view;
  if (v.evolves != evolves_){ evolves_ = v.evolves; if (v.playing) rings.evolved(v.evolvedRing); }   // Evolve changed a ring: it flashes
  rings.selected = App::get().sel;
  for (size_t i = 0; i < rings.moves.size(); i++){   // what moves what, and where each ring's dot is over the glass
    const uint64_t of = i < v.rings.size() ? v.rings[i].movesOf : 0; if (of != movesOf_[i]){ movesOf_[i] = of; rings.moves[i] = i < v.rings.size() ? v.rings[i].moves : std::vector<eui::Move>(); }
    if (top.dots.isVisible() && (int)i < top.dots.n) rings.dotX[i] = getLocalPoint(&top.dots, top.dots.centre((int)i)).x - (float)rings.getX(); }
  rings.showMoves = App::get().showMoves;
  for (int k = 0; k < 4; k++) if (const bool m = (App::get().heard.macroMo >> k) & 1u; bank->key(k + 1).moved != m){ bank->key(k + 1).moved = m; bank->key(k + 1).repaint(); }
  if (ticks_++ % 60 == 0) if (const bool a = phone::animations(); a != animated_) rings.dots = animated_ = a;
  // what the rings view can't read from the live view: names, the LFOs in use, the selected ring's lanes
  std::vector<eui::RingsView::RingInfo> info; eui::RingsView::Lanes ln;
  const int sel = App::get().sel;
  App::get().read([&](const Engine& E, const Sound& S){
    for (int i = 0; i < (int)E.rings.size(); i++){
      const Ring& t = E.rings[(size_t)i]; eui::RingsView::RingInfo I; I.name = App::ringName(i, t, S); I.kind = App::ownName(i, t, S); if (const int p = E.ringPart(i); p != E.part() && p >= 0) I.block = blocks::letter(p);
      for (const auto& r : t.mod.routes){
        if (r.x) continue;
        const bool a = r.s == "lfo1" || r.v == "lfo1", b = r.s == "lfo2" || r.v == "lfo2";
        I.lfo1 = I.lfo1 || a; I.lfo2 = I.lfo2 || b;
        if (a || b) I.depth = jmax(I.depth, (float)jmin(1.0, std::abs(r.a)));
        for (int k = 0; k < 4; k++){   // the macros: how much, and what they turn
          const std::string m = "m" + std::to_string(k + 1); if (r.s != m && r.v != m) continue;
          I.mac[(size_t)k] = jmin(1.f, I.mac[(size_t)k] + (float)std::abs(r.a));
          const String d = App::destName(r.d); if (!I.macTo[(size_t)k].contains(d)) I.macTo[(size_t)k] << (I.macTo[(size_t)k].isEmpty() ? "" : ", ") << d;
        }
      }
      info.push_back(I);
    }
    if (sel >= 0 && sel < (int)E.rings.size()){
      const Ring& t = E.rings[(size_t)sel];
      for (int p = 0; p < 64; p++){
        const Cell& c = t.cells[(size_t)p]; ln.la[(size_t)p] = (float)c.ma; ln.lb[(size_t)p] = (float)c.mb; ln.gate[(size_t)p] = 0; ln.tim[(size_t)p] = -1;
        if (t.mode == Mode::Grid || c.pin > 0){ ln.vel[(size_t)p] = c.vel / 127.f; ln.prob[(size_t)p] = (float)c.prob; ln.rat[(size_t)p] = jlimit(1, 8, c.rat); ln.tim[(size_t)p] = (float)c.pl[0]; ln.gate[(size_t)p] = eui::RingsView::gateIndex(c.gt); }
        else if (Engine::sqMode(t) && p < (int)t.sq.size()){ ln.vel[(size_t)p] = t.sq[(size_t)p].vel / 127.f; ln.prob[(size_t)p] = 1; ln.rat[(size_t)p] = 1; }
        else { ln.vel[(size_t)p] = 100 / 127.f; ln.prob[(size_t)p] = 1; ln.rat[(size_t)p] = 1; }
      }
    }
  });
  rings.info = std::move(info);
  { auto& G = rings.song; App::get().read([&](const Engine& E, const Sound&){ const auto& w = E.piece.rows; G.n = w.size() > 1 ? jmin((int)w.size(), (int)G.bars.size()) : 0; for (int k = 0; k < G.n; k++) G.bars[(size_t)k] = jmax(1, w[(size_t)k].b); });   // the song, round the rings
    G.at = G.n > 1 && v.playing && v.pieceRow < G.n ? v.pieceRow : -1; G.u = G.at >= 0 ? (float)jlimit(0.0, 1.0, v.pieceAt / 16 / jmax(1, G.bars[(size_t)G.at])) : 0.f; }
  App::get().read([&](const Engine& E, const Sound&){ for (int k = 0; k < 4; k++){ auto it = E.globals.find("m" + std::to_string(k + 1)); rings.macro[(size_t)k] = it == E.globals.end() ? 0.f : (float)it->second; } });
  {   // the notes heard on each step: only while the ring plays what it played then
    std::array<size_t, euclid::MAX_RINGS> sg{}; const auto gen = App::get().patternGen();
    App::get().read([&](const Engine& E, const Sound&){ for (int i = 0; i < (int)E.rings.size() && i < euclid::MAX_RINGS; i++){ const Ring& t = E.rings[(size_t)i];
      size_t h = std::hash<std::string>()(t.role); for (size_t x : { std::hash<std::string>()(t.style), std::hash<std::string>()(t.scale), (size_t)t.oct, (size_t)t.root, (size_t)t.note, (size_t)t.mode, (size_t)t.n }) h = h * 31 + x; sg[(size_t)i] = h; } });
    if (gen != heardOf_){ heardOf_ = gen; rings.forget(); } else for (size_t i = 0; i < sg.size(); i++) if (sg[i] != heardSig_[i]) rings.forget((int)i);
    heardSig_ = sg;
  }
  {   // the selected ring's notes, and what its middle shows (a phone's big ring)
    eui::RingsView::Inner inLine; std::array<eui::RingsView::Inner, 4> own; bool syn = false, one = false; String gen, label, value, lx, ly, vname, vlx, vly, ninfo; bool xy = false, chaos = false, mel = false; float gx = 0.5f, gy = 0.5f, vx = 0.5f, vy = 0.5f; int oct = 3;
    App::get().read([&](const Engine& E, const Sound& S){
      if (sel < 0 || sel >= (int)E.rings.size()) return;
      const Ring& t = E.rings[(size_t)sel];
      const bool line = rows::hasLine(t); mel = rows::ownNotes(t); oct = t.oct; one = !mel && !line && t.role == "note";
      if (line){ inLine.n = jmin(t.line.n, euclid::LANE_MAX); for (int k = 0; k < inLine.n; k++){ const int d = t.line.a[(size_t)k]; inLine.v[(size_t)k] = (float)d; inLine.note[(size_t)k] = E.stepNote(t, d); } }
      for (int l = 0; l < 4; l++){ auto& I = own[(size_t)l]; I.n = rows::ownOf(t, l); for (int k = 0; k < I.n; k++){ const double x = t.own[(size_t)l].a[(size_t)k]; I.v[(size_t)k] = l == 0 ? (float)x / 127.f : l == 3 ? (float)eui::RingsView::gateIndex(x) : (float)x; } }
      for (int d = 0; d <= 48; d++) ln.scale[(size_t)d] = E.stepNote(t, d);
      for (int p = 0; p < 64; p++){ const Cell c = shownCell(t, p); ln.deg[(size_t)p] = c.deg; ln.note[(size_t)p] = E.stepNote(t, c.deg);
        if (t.mode != Mode::Grid && c.pin <= 0 && Engine::sqMode(t) == false){ ln.vel[(size_t)p] = 100 / 127.f; } }
      gen = GEN_NAMES[jlimit(0, 7, (int)t.mode)];
      switch (t.mode){
        case Mode::Euclid: label = "HITS"; value = String(t.k) + "/" + String(t.n); break;
        case Mode::Grid: label = "IMPROVISE"; value = String(roundToInt(t.im * 100)) + "%"; break;
        case Mode::Stoch: label = "DENSITY"; value = String(roundToInt(t.so.d * 100)) + "%"; break;
        case Mode::Turing: label = "LOCK"; value = String(roundToInt(t.tu.lk * 100)) + "%"; break;
        case Mode::Life: label = "SEED"; value = String(roundToInt(t.ca.d * 100)) + "%"; break;
        case Mode::Reply: label = "TRANSPOSE"; value = (t.rp.tr > 0 ? "+" : "") + String(t.rp.tr); break;
        case Mode::Map: xy = true; gx = (float)t.mp.x; gy = (float)t.mp.y; lx = "ACROSS"; ly = "UP"; break;
        case Mode::Chaos: xy = true; chaos = true; gx = (float)t.lg.c; gy = (float)t.lg.d; lx = "CHAOS"; ly = "DENSITY"; label = "ORDER"; value = Engine::logisticName(t.lg.c); break;
      }
      if (t.role == "chord") ninfo = "Chords from the harmony";
      else if (t.role == "arp") ninfo = "An arpeggio of the harmony";
      else if (t.role == "bass") ninfo = "The harmony's bass";
      else if (t.role == "melody") ninfo = "A melody over the harmony";
      else ninfo = "One note: " + midiName(t.note) + (t.mode == Mode::Euclid ? "\n(a note per step: By hand, or a generator with a scale)" : "\n(choose a scale for a note per step)");
      if (sel < (int)S.rings.size()){
        const RingSound& r = S.rings[(size_t)sel]; syn = r.hasSyn;
        if (r.hasSyn) vname = sounds::model(r.syn);
        if (!r.hasSyn){ vname = r.custom ? "Your sound" : "Sample"; vlx = "DELAY"; vly = "REVERB"; vx = (float)r.dly; vy = (float)r.rev; }
        else if (r.syn.k == "plaits"){ vlx = "SHAPE"; vly = "TONE"; vx = (float)r.syn.mo; vy = (float)r.syn.ti; }
        else if (r.syn.k == "beads"){ vlx = "SIZE"; vly = "DENSITY"; vx = (float)r.syn.sz; vy = (float)r.syn.dn; }
        else { vlx = "SHAPE"; vly = "TONE"; vx = (float)r.syn.co; vy = (float)r.syn.ti; }
      }
    });
    rings.lanes = ln; rings.line = inLine; rings.own = own; if (panel.lane >= 0 && panel.lane != rings.rowLane) setLane(-1);   // (another tab, or none: its page goes)
    rings.melodic = mel; if (zoomUi() && rings.zoom() == 2 && !mel && !App::get().previewing()) rings.toRow();   // (no notes of its own any more: its row)
    rings.octave = oct; rings.notesInfo = ninfo; rings.oneNote = one; rings.synth = syn;
    rings.centre.gen = gen; rings.centre.label = label; rings.centre.value = value; rings.centre.xy = xy; rings.centre.chaos = chaos; rings.centre.lx = lx; rings.centre.ly = ly;
    if (!rings.dragging()){ rings.centre.x = gx; rings.centre.y = gy; rings.voice.x = vx; rings.voice.y = vy; }
    rings.voice.name = vname; rings.voice.lx = vlx; rings.voice.ly = vly;
    rings.waveRate = App::get().sampleRate();
    {   // the selected ring's sample (a sample ring), for the sound face's record: its peaks, worked out when it changes
      std::shared_ptr<const euclid::wa::Buffer> b; double st = 0, en = 0, rate = 1;
      App::get().read([&](const Engine&, const Sound& S){ b = S.sampleOf(sel, &st, &en); if (sel >= 0 && sel < (int)S.rings.size()) rate = std::pow(2.0, S.rings[(size_t)sel].pitch / 12.0); });
      if (b.get() != sampleBuf_){
        sampleBuf_ = b.get(); auto& P = rings.sample.peaks; P.clear();
        if (b && !b->data.empty()){
          const int bins = 220; const size_t n = b->data.size(); P.assign(bins, 0.f); float top = 1e-6f;
          for (int k = 0; k < bins; k++){ const size_t a = n * (size_t)k / bins, z = std::max(a + 1, n * (size_t)(k + 1) / bins); float m = 0; for (size_t q = a; q < z && q < n; q++) m = std::max(m, std::abs(b->data[q])); P[(size_t)k] = m; top = std::max(top, m); }
          for (auto& v : P) v = jlimit(0.f, 1.f, 1 + 20 * std::log10(std::max(1e-6f, v / top)) / 48);   // in dB: a tail shows as well as the hit
        }
        rings.sample.dur = b ? b->duration() : 0;
      }
      rings.sample.start = st; rings.sample.end = en; rings.sample.rate = rate;   // (seconds of the sample a second)
    }
    if (rings.selected != lastSel_){ setLane(-1); if (lastSel_ >= 0) rings.refocus(); lastSel_ = rings.selected; }
  }
  {   // the phone's second tab says what its sheet holds: the ring, the master, or the step on the knobs
    String n = master_ ? String("MASTER") : App::get().sel < (int)v.rings.size() ? v.rings[(size_t)App::get().sel].name.toUpperCase() : String();
    if (strip.lockRing >= 0 && strip.lockRing < (int)v.rings.size()) n = v.rings[(size_t)strip.lockRing].name.toUpperCase() + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + String(strip.lockStep + 1);
    if (tabCtx.text != n){ tabCtx.text = n; tabCtx.repaint(); }
  }
  ribbon.frame(rings.state());
  rhythmTick(); notesTick(); soundTick(); wave->watch(doorOn(), glass_); if (line_){ line->watch(); if (!line->here() || (line->ring() >= 0 && line->ring() != App::get().sel)) closeLine(); } placeQuiet();
}
void Screen::frame(){
  for (auto* k : faces()) if (!k->isOpen()) k->poll();   // (their own timers' part, which don't run in the checks. An open one is asked by its tiles' frames, as in the app)
  if (!pick.isOpen()) pick.poll();
  legend.poll();
  rings.frame(); surface.frame(); wave->scope.frame(); tick();
}

// =================================================================================================================
// the Rhythm key: the generators. Slid over, a tile is heard in the ring's place (App's preview: no undo step, no
// autosave, one ring touched); kept, it's one undo step; anything else, and the ring is as it was
void Screen::bindRhythm(){
  faceR.name = "Rhythm";
  faceR.onTick = []{ phone::tick(); };
  faceR.onTap = [this]{ tapFace(0); };
  faceR.picture = [this](Graphics& g, Rectangle<float> a, Colour ink){ drawSteps(g, a, ink, now_, nowPos_); };
  // sideways: the generator's main value, as the middle of the ring has it; one undo step when it's let go
  auto main = []{ double v = 0; App::get().read([&](const Engine& E, const Sound&){ const int i = App::get().sel; if (i >= 0 && i < (int)E.rings.size()) v = mainOf(E.rings[(size_t)i]); }); return v; };
  faceR.onNudgeStart = [this, main]{ nudge0_ = main(); App::get().beginPreview(App::get().sel); };
  faceR.onNudge = [this](int d){ if (App::get().previewing()) rings.onGen(App::get().sel, d); };
  faceR.onNudgeEnd = [this, main](bool keep){ auto& A = App::get(); if (keep && A.previewing() && main() != nudge0_) A.keepPreview(); else A.cancelPreview(); };
  // held, or slid up: the tiles
  faceR.tiles = [this]{ return rhythmTiles(); };
  faceR.current = []{ int k = -1; App::get().read([&](const Engine& E, const Sound&){ const int i = App::get().sel; if (i >= 0 && i < (int)E.rings.size()) k = genIndex(E.rings[(size_t)i].mode); }); return k; };
  faceR.onHear = [this](int k){
    auto& A = App::get();
    if (k < 0){ A.cancelPreview(); return; }
    if (A.patternGen() != gensOf_ || A.sel != gensRing_) return;   // another pattern, or another ring: rhythmTick closes the tiles
    if (k == gensOn_) A.cancelPreview();              // the one it has: as it was
    else if (A.previewing() || A.beginPreview(gensRing_)) A.hear(gens_[(size_t)k]);
    if (!A.playing()) A.audition(A.sel);              // stopped: its sound, so there's something to hear
  };
  faceR.onKeep = [this](int k){
    auto& A = App::get();
    if (k != gensOn_ && A.previewing()) A.keepPreview(); else A.cancelPreview();   // (and what was over the keys is there again)
  };
}
std::vector<eui::KeySurface::Tile> Screen::rhythmTiles(){
  auto& A = App::get(); A.cancelPreview();
  gensRing_ = A.sel; gensOf_ = A.patternGen(); gensAt_ = Time::getMillisecondCounter(); gensOn_ = faceR.current();
  gens_ = A.withGenerators(gensRing_, GEN_M);
  std::vector<eui::KeySurface::Tile> out;
  A.read([&](const Engine& E, const Sound&){ for (size_t k = 0; k < gens_.size(); k++) pics_[k] = App::picture(E, gens_[k], A.view.bar); });
  for (size_t k = 0; k < gens_.size(); k++) out.push_back({ GEN_T[k], [this, k](Graphics& g, Rectangle<float> a, Colour ink){ drawSteps(g, a, ink, pics_[k], -1); } });
  return out;
}
void Screen::rhythmTick(){
  auto& A = App::get(); const int sel = A.sel;
  if (faceR.nudging() && !A.previewing()) faceR.drop();   // another pattern landed, or it was undone, under the finger
  if (faceR.sliding() && (A.patternGen() != gensOf_ || sel != gensRing_ || (surface.lit() >= 0 && surface.lit() != gensOn_ && !A.previewing()))){ faceR.drop(); A.cancelPreview(); }
  if (pick.isOpen() && (A.patternGen() != pickOf_ || sel != pickRing_)){ pick.drop(); A.cancelPreview(); }   // another ring, or another pattern: not this list's any more
  if (!faceR.isVisible()) return;
  App::Picture P; App::Picture answer; String val, sig;
  A.read([&](const Engine& E, const Sound&){
    if (sel < 0 || sel >= (int)E.rings.size()) return;
    const Ring& t = E.rings[(size_t)sel];
    P = App::picture(E, t, A.view.bar); val = keyValue(t);
    sig << (int)t.id << "." << (int)t.mode << "." << t.n << "." << t.k << "." << t.r << "." << (juce::int64)A.patternGen();
    if (faceR.isOpen()) answer = App::picture(E, gens_[App::GENS - 1], A.view.bar);
  });
  const auto& st = rings.state(); int pos = sel >= 0 && sel < st.nRings && st.playing ? st.rings[sel].pos : -1; if (pos >= P.n) pos = -1;
  const Colour col = T().ring(sel);
  const bool changed = P.n != now_.n || P.v != now_.v;
  if (changed || pos != nowPos_ || col != faceR.colour){ now_ = P; nowPos_ = pos; faceR.colour = col; faceR.repaint(); }
  faceR.setValue(val);
  // left open, to tap: the tiles follow the ring (it plays on, and the rest of the screen still works)
  if (faceR.isOpen() && !faceR.inHand()){
    const bool stale = sig != gensSig_ || gensRing_ != sel || (gensOn_ >= 0 && pics_[(size_t)gensOn_].v != P.v) || answer.v != pics_[App::GENS - 1].v;
    if (gensSig_.isEmpty()) gensSig_ = sig;
    if (stale && Time::getMillisecondCounter() - gensAt_ > 200){ faceR.redraw(); gensSig_ = sig; }
  }
  if (!faceR.isOpen()) gensSig_.clear();
}
bool Screen::clearAt(Point<int> p) const {
  if (!zoomUi()) return false;
  if (getWidth() < getHeight()) return p.x > top.getX() + top.zRing.getRight() + 14 && p.x < top.getX() + top.menu.getX() - 14;   // between SONG and MENU, with its rim
  return p.x < getWidth() / 2 && p.y > 60;                                               // on its side: over the rings' glass
}
Rectangle<int> Screen::notBack() const {
  if (song_ && (song.isVisible() || mix.isVisible())){ auto b = (live_ ? (Component&)mix : (Component&)song).getScreenBounds().withHeight(SongView::TOP); const auto all = getScreenBounds(); b.setLeft(all.getX()); if (layout() == Phone) b.setRight(all.getRight()); return b; }   // SONG: its headers slide sideways
  if (line_ && line->isVisible()){ auto b = line->localAreaToGlobal(line->area().toNearestInt().expanded(0, 10)); const auto all = getScreenBounds(); b.setLeft(all.getX()); if (layout() == Phone) b.setRight(all.getRight()); return b; }   // a line, large: it's drawn from its first beat on, and that's by the edge
  if (!faceR.isVisible()) return {};
  auto b = faceR.getScreenBounds().getUnion(more.getScreenBounds()); const auto all = getScreenBounds();
  if (surface.isOpen()) b = b.getUnion(surface.getScreenBounds());
  if (layout() == Phone) b.setLeft(all.getX());       // out to the edges: that's where Back starts
  b.setRight(all.getRight());
  return b;
}
