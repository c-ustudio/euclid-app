#include "Widgets.h"
#include "Theme.h"
#include "Crash.h"
#include "WhatMoves.h"

using namespace juce;

// ----- a ring's name -----
NameFit fitName(const Font& f, const String& s, Rectangle<float> r, float corner){
  auto w = [&](const String& t){ return jmax(1.f, GlyphArrangement::getStringWidth(f, t)); };
  NameFit o; o.lines = { s }; float best = r.getWidth() / w(s);
  if (r.getHeight() >= 2 * NameFit::LINE) for (int p = s.indexOfChar(' '); p > 0; p = s.indexOfChar(p + 1, ' ')){   // (at every space: SNARE, ROLL 2 and not SNARE ROLL, 2)
    const String a = s.substring(0, p), b = s.substring(p + 1); const float k = jmin((r.getWidth() - corner) / w(a), r.getWidth() / w(b)); if (k > best){ best = k; o.lines = { a, b }; } }
  o.scale = jlimit(NameFit::NARROW, 1.f, best);
  for (int i = 0; i < o.lines.size(); i++){ String t = o.lines[i]; const float room = (r.getWidth() - (i == 0 && o.lines.size() > 1 ? corner : 0.f)) / o.scale + 0.5f; if (w(t) <= room) continue;
    o.cut = true; while (t.length() > 1 && w(t + ".") > room) t = t.dropLastCharacters(1).trimEnd(); o.lines.set(i, t + "."); }
  return o;
}
void drawName(Graphics& g, const String& s, Rectangle<float> r, float corner){
  const Font f = g.getCurrentFont(); const auto N = fitName(f, s, r, corner); g.setFont(f.withHorizontalScale(f.getHorizontalScale() * N.scale));
  auto a = r.withSizeKeepingCentre(r.getWidth() + 4, NameFit::LINE * (float)N.lines.size()).withX(r.getX()); for (auto& l : N.lines) g.drawText(l, a.removeFromTop(NameFit::LINE), Justification::centredLeft, false);
}

// ----- Moved -----
bool Moved::pull(const Param& p, const Engine& E, const Sound& S){
  auto& A = App::get(); const int r = A.sel; bool other = false;
  span_ = p.spanOf ? p.spanOf(E, S) : p.span;
  static const std::vector<eui::Move> none; const auto& all = r >= 0 && r < (int)A.view.rings.size() ? A.view.rings[(size_t)r].moves : none;
  size_t n = 0; auto is = [&](const eui::Move& m){ if (m.dst != p.dst) return; if (n >= moves_.size()){ moves_.push_back(m); other = true; } else if (moves_[n] != m){ moves_[n] = m; other = true; } n++; };
  for (const auto& m : all) if (m.route < 0) is(m);   // (SIDECHAIN has the name, and the tap)
  for (const bool hand : { true, false }) for (const auto& m : all) if (m.route >= 0 && (m.sign == eui::Move::Hand) == hand) is(m);   // (then what a hand did)
  if (n != moves_.size()){ moves_.resize(n); other = true; }
  {   // the line, when a hand's moves are one of them
    int l = -1; for (const auto& m : moves_) if (l < 0) l = moves::lane(m.src); const euclid::MotionLine* q = l >= 0 ? E.motionOf(r, l) : nullptr; std::vector<float> now;
    if (q) for (int k = 0; k <= 32; k++) now.push_back((float)q->at(k / 32.0));
    if (now != line_){ line_ = std::move(now); other = true; }
    const float at = q && A.heard.playing ? (float)E.motionAt(r, l, A.heardNow()) : -1; if (std::abs(at - along_) > 0.01f){ along_ = at; other = true; }
    if (const bool w = l >= 0 && E.motionHeld(r, l); w != writing_){ writing_ = w; other = true; }
  }
  if (on_){   // the one in hand: still there, and how much (an undo may have changed it)
    double a = 0; bool there = ring_ == r && gen_ == A.patternGen() && r < (int)E.rings.size() && r < (int)S.rings.size();
    if (there && of_.route < 0){ there = S.rings[(size_t)r].dkBy == of_.from; a = S.rings[(size_t)r].dk; }
    else if (there){ const auto& R = E.rings[(size_t)r].mod.routes; there = of_.route < (int)R.size() && R[(size_t)of_.route].d == of_.dst && R[(size_t)of_.route].s == of_.src; if (there) a = R[(size_t)of_.route].a; }
    if (!there){ on_ = false; other = true; } else if (a != amount_){ amount_ = a; other = true; }
  }
  return other;
}
bool Writes::begin(const Param& p, Component& c){
  auto& A = App::get(); on_ = false; if (!A.recMoves || !A.playing() || (p.macro < 0 && p.dst.empty())) return false;
  const int r = p.macro >= 0 ? -1 : A.sel; bool can = r < 0, room = true;
  if (!can) A.read([&](const Engine& E, const Sound& S){ euclid::ModRoute q; q.s = "mo0"; q.d = p.dst; can = moves::reaches(E, S, r, q); room = E.motionRoom(r, p.dst); });
  if (can && !room) if (auto* h = c.findParentComponentOfClass<LineHost>()) h->noRoom(c);
  if (!can || !room) return false;
  A.gesture(); lane_ = -1;
  A.edit([&](Engine& E, Sound& S){
    lane_ = r < 0 ? p.macro : E.motionLane(r, p.dst, true); if (lane_ < 0) return;
    knob_ = p.get(E, S); span_ = r < 0 ? 1 : p.spanOf ? p.spanOf(E, S) : p.span; double a = 1;
    if (r >= 0) for (const auto& q : E.rings[(size_t)r].mod.routes) if (moves::lane(q.s) == lane_ && q.d == p.dst) a = q.a;
    from_ = at_ = jlimit(p.lo, p.hi, knob_ + E.motionNow(r, lane_, S.now()) * a * span_); }, false);
  if (lane_ < 0 || span_ == 0) return false;
  ring_ = r; of_ = A.loads(); on_ = true; crash::crumb("moves: writes " + p.label); to(p, from_); return true;
}
void Writes::to(const Param& p, double v){
  if (!on_) return; auto& A = App::get(); if (A.loads() != of_) return;   // (another pattern: nothing under this finger is it. Another part of this one: it writes on, there)
  v = jlimit(p.lo, p.hi, v); if (p.step > 0) v = p.lo + std::round((v - p.lo) / p.step) * p.step; at_ = v;
  const int r = ring_, l = lane_, bars = A.moveBars; const bool same = r < 0 || r == A.sel;
  A.edit([&, r, l, bars](Engine& E, Sound& S){ if (same) knob_ = p.get(E, S); double u = (v - knob_) / span_; if (p.up) u = jlimit(0.0, 0.95, u); E.motionHand(r, l, u, bars); }, false);   // (a part has an octave of its own: from where it stands there)
}
void Writes::end(){
  if (!on_) return; on_ = false; auto& A = App::get(); if (A.loads() != of_) return;
  const int r = ring_, l = lane_; A.edit([=](Engine& E, Sound&){ E.motionLet(r, l); }, false);
}
bool Moved::opens(Component& c, const Param& p) const {
  if (on_ || !any() || first().sign != eui::Move::Hand) return false; auto* h = c.findParentComponentOfClass<LineHost>(); if (!h) return false; const Param q = p; h->openLine(q, App::get().sel); return true;
}
void Moved::drawLine(Graphics& g, Rectangle<float> r) const {
  if (line_.size() < 2) return; const Colour c = writing_ ? Writes::red() : Colours::white; float top = 0.12f; for (float v : line_) top = jmax(top, std::abs(v));
  auto y = [&](float v){ return r.getCentreY() - v / top * (r.getHeight() / 2 - 1); }; auto x = [&](float u){ return r.getX() + u * r.getWidth(); };
  g.setColour(c.withAlpha(0.2f)); g.fillRect(r.getX(), r.getCentreY() - 0.5f, r.getWidth(), 1.f);
  Path w; for (size_t k = 0; k < line_.size(); k++){ const float a = x((float)k / (float)(line_.size() - 1)); if (k == 0) w.startNewSubPath(a, y(line_[k])); else w.lineTo(a, y(line_[k])); }
  g.setColour(c.withAlpha(0.75f)); g.strokePath(w, PathStrokeType(1.4f, PathStrokeType::curved, PathStrokeType::rounded));
  if (along_ >= 0){ const float f = along_ * (float)(line_.size() - 1); const size_t k = jmin((size_t)f, line_.size() - 2); g.setColour(c); g.fillEllipse(Rectangle<float>(5, 5).withCentre({ x(along_), y(line_[k] + (f - (float)k) * (line_[k + 1] - line_[k])) })); }
}
bool Moved::tick(const Param& p, double v){
  bool other = false; if (on_ && Time::getMillisecondCounter() - at_ > BACK){ on_ = false; other = true; }
  const auto& A = App::get(); const auto& st = A.heard; double m = v;
  if (any() && st.playing && A.sel >= 0 && A.sel < st.nRings){   // (stopped: on the knob)
    const auto& L = st.rings[A.sel]; double sum = 0, duck = 0, from = v;
    for (const auto& x : moves_) if (x.route < 0) duck = L.duck; else if (x.route < euclid::LIVE_ROUTES) sum += L.route[x.route];
    // the last note's step may have a value of its own: the routes add to that one
    static const std::pair<const char*, int> LOCKS[] = { { "s.ti", 0 }, { "s.co", 1 }, { "s.ha", 2 }, { "s.dc", 3 }, { "s.sh", 3 }, { "s.m", 4 }, { "s.sz", 0 }, { "s.sp", 1 }, { "s.tm", 2 }, { "s.dn", 3 } };
    for (auto& [d, k] : LOCKS) if (p.dst == d && L.lock[k] >= 0) from = k == 4 ? jmin(p.hi, std::floor(L.lock[k] * (p.hi + 1))) : (double)L.lock[k];
    double by = p.up ? jlimit(0.0, 0.95, sum) * span_ : sum * span_; if (p.whole) by = std::floor(by + 0.5);
    m = from + by; if (p.dst == "a.lv") m = jlimit(0.0, 1.5 / 0.8, m) * (1 - duck);   // (RingProc::vals, and SIDECHAIN on what comes out of it)
    m = jlimit(p.lo, p.hi, m);
  }
  mark_ = m; if (std::abs(m - shown_) > (p.hi - p.lo) * 0.0015){ shown_ = m; other = true; }
  return other;
}
String Moved::name() const { return moves_.empty() ? String() : first().who + (moves_.size() > 1 ? " +" + String((int)moves_.size() - 1) : String()); }
String Moved::value() const { const int a = roundToInt(amount_ * 100); return of_.route < 0 ? (a ? String(a) + "%" : String("OFF")) : (a > 0 ? "+" : "") + String(a) + "%"; }
void Moved::set(double a){
  touch(); a = jlimit(lo(), 1.0, std::round(a * 100) / 100); if (a == amount_) return;
  amount_ = a; const int r = ring_, k = of_.route, by = of_.from; const std::string d = of_.dst;
  App::get().edit([=](Engine& E, Sound& S){
    if (k < 0){ if (r < (int)S.rings.size() && S.rings[(size_t)r].dkBy == by) S.rings[(size_t)r].dk = a; }
    else if (r < (int)E.rings.size()){ auto& R = E.rings[(size_t)r].mod.routes; if (k < (int)R.size() && R[(size_t)k].d == d) R[(size_t)k].a = a; } }, false);
}
void nameOf(Graphics& g, Rectangle<float> r, const String& label, const Moved& m, Colour ink, bool page){
  const Font f = eui::theme().mono(12, 600); r = r.withSizeKeepingCentre(r.getWidth(), jmin(34.f, r.getHeight()));
  auto line = [&](Rectangle<float> a, const String& s, Colour c, bool under){
    g.setColour(c); g.setFont(f); const float w = GlyphArrangement::getStringWidth(f, s), full = w + 1.6f * (float)s.length(), sp = full <= a.getWidth() ? 1.6f : w + 0.4f * (float)s.length() <= a.getWidth() ? 0.4f : 0.f;
    if (sp > 0) eui::spaced(g, s, a, Justification::centredLeft, sp); else g.drawFittedText(s, a.toNearestInt(), Justification::centredLeft, 1, 0.6f);
    if (under) g.fillRect(Rectangle<float>(a.getX(), a.getCentreY() + 7.f, jmin(a.getWidth(), w + sp * (float)jmax(0, s.length() - 1)), 1.f)); };
  auto top = r.removeFromTop(r.getHeight() / 2);
  if (m.turned()){ line(top, m.of().all() + String(CharPointer_UTF8(" \xe2\x86\x92")), m.of().colour(), false); line(r, m.of().what, m.of().colour(), true); }
  else { if (page){ g.setColour(ink); g.setFont(eui::theme().ui(13, 500)); g.drawFittedText(label, top.toNearestInt(), Justification::centredLeft, 1, 0.75f); } else line(top, label.toUpperCase(), ink, false);
    auto wide = [&](const Font& w, const String& s, float sp){ return GlyphArrangement::getStringWidth(w, s) + sp * (float)s.length(); }; String n = m.name(); if (wide(f, n, 0) > r.getWidth()) n = n.replace(" +", "+");
    if (m.line()){   // the line itself, small: beside the label, so that AUTOMATION under it has all the room; a long label, and it's beside that
      const float up = top.getWidth() - (page ? wide(eui::theme().ui(13, 500), label, 0) : wide(f, label.toUpperCase(), 1.6f)) - 6, down = r.getWidth() - wide(f, n, 0.4f) - 6; auto a = up >= 14 || up >= down ? top : r; if (const float w = jmin(34.f, jmax(up, down)); w >= 14) m.drawLine(g, a.removeFromRight(w).reduced(0, 1)); }
    line(r, n, m.first().colour(), true); }
}

// ----- Btn -----
// a whole sentence on a key: on two lines where one is too narrow for it
static String inTwo(const Font& f, const String& s, Rectangle<int> r){
  if (s.length() < 24 || s.containsChar('\n') || r.getHeight() < 30 || GlyphArrangement::getStringWidth(f, s) <= (float)r.getWidth()) return s;
  int at = -1; for (int p = s.indexOfChar(' '); p > 0; p = s.indexOfChar(p + 1, ' ')) if (at < 0 || std::abs(2 * p - s.length()) < std::abs(2 * at - s.length())) at = p;
  return at < 0 ? s : s.substring(0, at) + "\n" + s.substring(at + 1);
}
// Graphite: rounded keys on the screen; on is white with dark ink (or the button's own colour), Tab a chip in a row
void Btn::paintGraphite(Graphics& g){
  const auto& t = eui::theme();
  auto r = getLocalBounds().toFloat().reduced(1);
  const bool own = !look::isDefault(tint);   // a button with its own colour (REC, a ring)
  Colour fill = look::card, edge = look::line, ink = dimmed ? look::dim : look::text;
  if (style == Filled){ fill = own ? tint : look::text; edge = fill; ink = look::bg; }
  else if (style == Tab){ fill = active ? look::text : Colours::transparentBlack; edge = Colours::transparentBlack; ink = active ? look::bg : look::dim; }
  else if (active){ fill = own ? tint : look::text; edge = fill; ink = own ? Colours::white : look::bg; }
  if (down_ && style != Tab && !active) fill = look::sel;
  const float rad = style == Tab ? 6.f : 8.f;
  g.setColour(fill); g.fillRoundedRectangle(r, rad);
  if (style == Dashed){
    Path p; p.addRoundedRectangle(r, rad); PathStrokeType st(1.f); float d[2] = { 4, 3 };
    Path dp; st.createDashedStroke(dp, p, d, 2); g.setColour(look::line2); g.fillPath(dp); ink = look::dim;
  } else if (edge.getAlpha()){ g.setColour(edge); g.drawRoundedRectangle(r, rad, 1.f); }
  auto tr = getLocalBounds().reduced(5, 2);
  if (icon){
    const float s = jmin(18.f, (float)getHeight() * 0.45f);
    Rectangle<float> ir;
    if (text.isEmpty()) ir = Rectangle<float>(s, s).withCentre(r.getCentre());
    else if (getHeight() >= 60){ ir = Rectangle<float>(s, s).withCentre({ r.getCentreX(), r.getCentreY() - 9 }); tr = tr.withTrimmedTop(getHeight() / 2 + 2); }
    else { const float tw = GlyphArrangement::getStringWidth(look::mono(fontSize, true), text) + s + 8; ir = Rectangle<float>(s, s).withPosition(r.getCentreX() - tw / 2, r.getCentreY() - s / 2); tr = tr.withTrimmedLeft((int)(s + 8)); }
    icon(g, ir, ink);
  }
  if (text.isNotEmpty()){
    g.setColour(ink);
    g.setFont(style == Big ? t.ui(fontSize * 0.75f, 800) : look::mono(fontSize * 0.95f, true));
    if (sub.isNotEmpty()){
      auto top = tr.removeFromTop(tr.getHeight() / 2 + 4);
      g.drawFittedText(text, top, Justification::centredBottom, 1, 0.6f);
      g.setColour(active ? ink.withAlpha(0.7f) : look::dim); g.setFont(t.mono(9.5f, 500)); g.drawFittedText(sub, tr, Justification::centredTop, 1, 0.75f);
    } else { const String s = inTwo(g.getCurrentFont(), text, tr); g.drawFittedText(s, tr, Justification::centred, s.containsChar('\n') ? 2 : 1, 0.6f); }
  }
}
void Btn::paint(Graphics& g){
  if (look::graphite){ paintGraphite(g); return; }
  auto r = getLocalBounds().toFloat().reduced(0.5f);
  const bool on = active || (down_ && style != Tab);
  Colour fill = look::card, edge = look::line, ink = dimmed ? look::dim : look::text;
  if (style == Filled){ fill = tint; edge = tint; ink = look::bg; }
  else if (style == Tab){ fill = active ? look::sel : Colours::transparentBlack; edge = Colours::transparentBlack; ink = active ? tint : look::dim; }
  else if (on){ fill = tint.withAlpha(0.12f); edge = tint; ink = tint; }
  if (down_ && style == Filled) fill = tint.brighter(0.2f);
  g.setColour(fill); g.fillRect(r);
  if (style == Dashed){
    g.setColour(look::line2); Path p; p.addRectangle(r); PathStrokeType st(1.f); float d[2] = { 4, 3 };
    Path dp; st.createDashedStroke(dp, p, d, 2); g.fillPath(dp); ink = look::dim;
  } else if (edge.getAlpha()){ g.setColour(edge); g.drawRect(r, 1.f); }
  auto tr = getLocalBounds().reduced(6, 2);
  if (icon){
    const float s = jmin(18.f, (float)getHeight() * 0.45f);
    Rectangle<float> ir;
    if (text.isEmpty()) ir = Rectangle<float>(s, s).withCentre(r.getCentre());
    else if (getHeight() >= 60){ ir = Rectangle<float>(s, s).withCentre({ r.getCentreX(), r.getCentreY() - 9 }); tr = tr.withTrimmedTop(getHeight() / 2 + 2); }
    else { const float tw = look::mono(fontSize).getStringWidthFloat(text) + s + 8; ir = Rectangle<float>(s, s).withPosition(r.getCentreX() - tw / 2, r.getCentreY() - s / 2); tr = tr.withTrimmedLeft((int)(s + 8)); }
    icon(g, ir, ink);
  }
  if (text.isNotEmpty()){
    g.setColour(ink);
    g.setFont(style == Big ? look::display(fontSize) : look::mono(fontSize, style == Tab ? active : style == Filled));
    if (sub.isNotEmpty()){
      auto top = tr.removeFromTop(tr.getHeight() / 2 + 4);
      g.drawText(text, top, Justification::centredBottom, true);
      g.setColour(look::dim); g.setFont(look::mono(10)); g.drawText(sub, tr, Justification::centredTop, true);
    } else if (const String s = inTwo(g.getCurrentFont(), text, tr); s.containsChar('\n')) g.drawFittedText(s, tr, Justification::centred, 2, 0.6f);
    else g.drawText(text, tr, Justification::centred, true);
  }
}
void Btn::mouseDown(const MouseEvent&){
  down_ = true; held_ = false; repaint();
  page_ = findParentComponentOfClass<Viewport>(); pageAt_ = page_ ? page_->getViewPosition() : Point<int>();
  if (onDown) onDown();
  if (onHold) startTimer(450);
}
void Btn::mouseUp(const MouseEvent& e){
  stopTimer();
  const bool inside = getLocalBounds().contains(e.getPosition()) && !scrolled();
  if (inside) crash::crumb("button " + text);
  down_ = false; repaint();
  if (onUp) onUp();
  if (!held_ && inside && onClick) onClick();
  held_ = false;
}

// ----- ValueBar -----
ValueBar::ValueBar(Param q) : p(std::move(q)){ App::get().watch(this); }
ValueBar::~ValueBar(){ App::get().unwatch(this); }
void ValueBar::setValue(double v){
  v = jlimit(p.lo, p.hi, v);
  if (p.step > 0) v = p.lo + std::round((v - p.lo) / p.step) * p.step;
  if (v == v_) return;
  v_ = v; repaint();
  auto set = p.set; App::get().edit([set, v](Engine& E, Sound& S){ set(E, S, v); }, false);
}
static String fmtValue(const Param& p, double v){
  if (p.fmt) return p.fmt(v);
  if (p.step >= 1) return String((int)std::round(v));
  return String(v, 2);
}
// Graphite: the name, a thin track with its value along it, the value
void ValueBar::paintGraphite(Graphics& g){
  const auto& t = eui::theme();
  auto r = getLocalBounds().toFloat();
  const auto tr = track(); const float lw = tr.getX() - r.getX(), vw = r.getRight() - tr.getRight() - 10; const bool turned = named() && moved.turned();
  if (named() && moved.shows()) nameOf(g, r.withWidth(lw - 8), p.label, moved, look::dim, true);
  else { g.setColour(look::dim); g.setFont(t.ui(13, 500)); g.drawFittedText(p.label, r.withWidth(lw - 8).toNearestInt(), Justification::centredLeft, 1, 0.75f); }
  g.setColour(look::text); g.setFont(t.mono(12.5f, 500)); g.drawFittedText(turned ? moved.value() : fmtValue(p, writes.on() ? writes.at() : v_), r.withTrimmedLeft(r.getWidth() - vw).toNearestInt(), Justification::centredRight, 1, 0.75f);
  g.setColour(look::line); g.fillRoundedRectangle(tr, 2);
  const double lo = turned ? moved.lo() : p.lo, hi = turned ? 1 : p.hi, a = jlimit(0.0, 1.0, ((turned ? moved.amount() : v_) - lo) / jmax(1e-9, hi - lo));
  const bool bip = lo < 0 && hi > 0;
  const float x = tr.getX() + tr.getWidth() * (float)a, z = bip ? tr.getX() + tr.getWidth() * (float)(-lo / (hi - lo)) : tr.getX();
  const Colour c = turned ? moved.of().colour() : look::isDefault(tint) ? look::text : tint;
  g.setColour(c); g.fillRoundedRectangle(Rectangle<float>(jmin(x, z), tr.getY(), std::abs(x - z), tr.getHeight()), 2);
  if (bip){ g.setColour(look::dim2); g.fillRect(z - 0.5f, tr.getY() - 3, 1.f, tr.getHeight() + 6); }
  g.setColour(look::bg); g.fillEllipse(x - 7, tr.getCentreY() - 7, 14, 14);
  g.setColour(c); g.fillEllipse(x - 5, tr.getCentreY() - 5, 10, 10);
  if (named() && !turned) paintMark(g, x);
}
float ValueBar::nameWidth() const { return look::graphite ? track().getX() : 0.f; }
Rectangle<float> ValueBar::track() const {
  const auto r = getLocalBounds().toFloat(); const float lw = jmin(100.f, r.getWidth() * 0.32f), vw = jmin(70.f, r.getWidth() * 0.21f);
  return { r.getX() + lw, r.getCentreY() - 2, r.getWidth() - lw - vw - 10, 4 };
}
void ValueBar::paintMark(Graphics& g, float knob){
  const bool mac = macLine_ && macMark_ >= 0, w = writes.on(); if (!moved.any() && !mac && !w) return;
  const Colour c = w ? Writes::red() : mac ? Colours::white : moved.first().colour(); const auto t = track(); const float x = at(w ? writes.at() : mac ? (double)macMark_ : moved.mark()), y = t.getCentreY();
  if (std::abs(x - knob) > 1){ g.setColour(c.withAlpha(0.45f)); g.fillRect(Rectangle<float>(jmin(x, knob), y - 1.5f, std::abs(x - knob), 3)); }
  const auto m = Rectangle<float>(3, 24).withCentre({ x, y }); g.setColour(Colour(0xe0050506)); g.fillRoundedRectangle(m.expanded(1.5f), 2.5f); g.setColour(c); g.fillRoundedRectangle(m, 1.5f);
}
void ValueBar::paint(Graphics& g){
  if (look::graphite){ paintGraphite(g); return; }
  auto r = getLocalBounds().toFloat().reduced(0.5f);
  g.setColour(look::card); g.fillRect(r);
  const double a = (v_ - p.lo) / (p.hi - p.lo);
  const bool bip = p.lo < 0 && p.hi > 0;
  auto in = r.reduced(1);
  if (bip){
    const float z = in.getX() + in.getWidth() * (float)(-p.lo / (p.hi - p.lo)), x = in.getX() + in.getWidth() * (float)a;
    g.setColour(tint.withAlpha(0.28f)); g.fillRect(Rectangle<float>(jmin(z, x), in.getY(), std::abs(x - z), in.getHeight()));
    g.setColour(look::line2); g.fillRect(z, in.getY(), 1.f, in.getHeight());
  } else { g.setColour(tint.withAlpha(0.22f)); g.fillRect(in.withWidth(in.getWidth() * (float)jlimit(0.0, 1.0, a))); }
  g.setColour(tint); g.fillRect(in.getX() + in.getWidth() * (float)jlimit(0.0, 1.0, a) - 1, in.getY(), 2.f, in.getHeight());
  g.setColour(look::line); g.drawRect(r, 1.f);
  auto t = getLocalBounds().reduced(10, 0);
  g.setFont(look::mono(11)); g.setColour(look::text2); g.drawText(p.label, t, Justification::centredLeft, true);
  g.setColour(look::text); g.drawText(fmtValue(p, v_), t, Justification::centredRight, true);
}
void ValueBar::mouseDown(const MouseEvent& e){ const bool t = named() && moved.turned(); if (t) moved.touch(); onName_ = named() && moved.shows() && e.position.x < nameWidth(); v0_ = t ? moved.amount() : v_; axis_ = 0; crash::crumb("fader " + (p.label.isEmpty() ? String("(bank)") : p.label)); }
void ValueBar::mouseDrag(const MouseEvent& e){
  if (axis_ == 0){
    const int dx = std::abs(e.getDistanceFromDragStartX()), dy = std::abs(e.getDistanceFromDragStartY());
    if (dx < 6 && dy < 6) return;
    axis_ = dx >= dy ? 1 : 2;
    if (axis_ == 1 && !(!(named() && moved.turned()) && takes())) App::get().gesture();
  }
  if (axis_ != 1) return;
  const double fine = e.mods.isShiftDown() ? 0.2 : 1.0;
  const double by = e.getDistanceFromDragStartX() / (double)jmax(60, getWidth()) * fine;
  if (writes.on()){ writes.to(p, v0_ + by * (p.hi - p.lo)); repaint(); return; }
  if (named() && moved.turned()){ const double was = moved.amount(); moved.set(v0_ + by * (1 - moved.lo())); if (moved.amount() != was) repaint(); return; }
  setValue(v0_ + by * (p.hi - p.lo));
}
bool ValueBar::takes(){ if (!writes.begin(p, *this)) return false; v0_ = writes.from(); return true; }
bool ValueBar::macTick(){
  const auto& st = App::get().heard; const uint8_t bit = (uint8_t)(1u << p.macro); const bool line = (st.macroMo | st.macroRec) & bit; const float m = line && st.playing ? st.macroNow[p.macro] : -1;
  if (line == macLine_ && std::abs(m - macMark_) < 0.002f) return false; macLine_ = line; macMark_ = m; return true;
}
void ValueBar::mouseUp(const MouseEvent& e){
  if (writes.on()){ writes.end(); repaint(); return; }
  if (onName_ && axis_ == 0 && getLocalBounds().contains(e.getPosition())){ if (moved.opens(*this, p)) return; moved.tap(); crash::crumb(moved.turned() ? "how much " + moved.of().words() : String("the control again")); repaint(); }
  else if (named() && moved.turned()) moved.touch();
  else if (p.hear && axis_ == 1) App::get().audition(App::get().sel);
}
void ValueBar::mouseDoubleClick(const MouseEvent&){ if (onName_ || (named() && moved.turned())) return; App::get().gesture(); setValue(p.def); }   // (two taps on a name: its amount, and back)

// ----- Fader -----
// Graphite: an upright track, filled to the value, a cap on it; the name and what it does below
void Fader::paintUpright(Graphics& g){
  const auto& t = eui::theme();
  auto all = getLocalBounds().toFloat();
  auto cap = caption.isNotEmpty() ? all.removeFromBottom(30) : all.removeFromBottom(16);
  const float a = (float)jlimit(0.0, 1.0, (v_ - p.lo) / jmax(1e-9, p.hi - p.lo));
  auto tr = Rectangle<float>(8, all.getHeight() - 22).withCentre({ all.getCentreX(), all.getCentreY() });
  g.setColour(look::line); g.fillRoundedRectangle(tr, 4);
  const Colour c = look::isDefault(tint) ? look::text : tint;
  g.setColour(c.withAlpha(0.85f)); g.fillRoundedRectangle(tr.withTrimmedTop(tr.getHeight() * (1 - a)), 4);
  auto knob = Rectangle<float>(jmin(34.f, all.getWidth() - 6), 14).withCentre({ tr.getCentreX(), tr.getBottom() - a * tr.getHeight() });
  g.setColour(Colour(0xff050506)); g.fillRoundedRectangle(knob.translated(0, 2), 4);
  g.setColour(t.keyHi); g.fillRoundedRectangle(knob, 4);
  g.setColour(c); g.fillRect(knob.withSizeKeepingCentre(knob.getWidth() - 10, 2));
  g.setColour(look::text); g.setFont(t.mono(10, 600)); g.drawFittedText(p.label.toUpperCase(), cap.removeFromTop(15).toNearestInt(), Justification::centred, 1, 0.7f);
  if (caption.isNotEmpty()){ g.setColour(look::dim); g.setFont(t.mono(9, 500)); g.drawFittedText(caption, cap.toNearestInt(), Justification::centredTop, 1, 0.7f); }
}
void Fader::paint(Graphics& g){
  if (look::graphite){ paintUpright(g); return; }
  auto all = getLocalBounds();
  auto cap = caption.isNotEmpty() ? all.removeFromBottom(30) : Rectangle<int>();
  auto r = all.toFloat().reduced(0.5f);
  g.setColour(look::card); g.fillRect(r);
  const float a = (float)jlimit(0.0, 1.0, (v_ - p.lo) / (p.hi - p.lo));
  auto in = r.reduced(1);
  g.setColour(tint.withAlpha(0.8f)); g.fillRect(in.withTrimmedTop(in.getHeight() * (1 - a)));
  g.setColour(look::line); g.drawRect(r, 1.f);
  if (cap.getHeight()){
    g.setColour(look::text); g.setFont(look::mono(12, true)); g.drawText(p.label, cap.removeFromTop(16), Justification::centred, true);
    g.setColour(look::dim); g.setFont(look::mono(9.5f)); g.drawFittedText(caption, cap, Justification::centredTop, 1, 0.8f);
  } else {
    g.setColour(a > 0.85f ? look::bg : look::dim); g.setFont(look::mono(10)); g.drawText(p.label, r.toNearestInt().reduced(2, 4), Justification::centredTop, true);
  }
}
void Fader::mouseDrag(const MouseEvent& e){
  if (axis_ == 0){ axis_ = 1; if (!takes()) App::get().gesture(); }
  const int h = jmax(40, getHeight() - (caption.isNotEmpty() ? 30 : 0));
  if (writes.on()){ writes.to(p, v0_ - e.getDistanceFromDragStartY() / (double)h * (p.hi - p.lo)); repaint(); return; }
  setValue(v0_ - e.getDistanceFromDragStartY() / (double)h * (p.hi - p.lo));
}

// ----- Choice -----
Choice::Choice(String l, StringArray o, std::function<int(const Engine&, const Sound&)> g, std::function<void(Engine&, Sound&, int)> s)
  : label(std::move(l)), options(std::move(o)), get_(std::move(g)), set_(std::move(s)){ App::get().watch(this); }
Choice::~Choice(){ App::get().unwatch(this); }
bool Choice::segments() const {
  const int w = getWidth() - (label.isEmpty() ? 0 : labelWidth);
  int need = 0; for (auto& o : options) need += (int)look::mono(11).getStringWidthFloat(o) + 14;
  return need <= w;
}
// Graphite: the name, then chips in a row (the one chosen white), or a box that opens a menu
void Choice::paintGraphite(Graphics& g){
  const auto& t = eui::theme();
  auto r = getLocalBounds();
  if (label.isNotEmpty()){ g.setColour(look::dim); g.setFont(t.ui(13, 500)); g.drawFittedText(label, r.removeFromLeft(labelWidth), Justification::centredLeft, 1, 0.75f); }
  auto box = r.toFloat().reduced(0, 2);
  g.setColour(look::card); g.fillRoundedRectangle(box, 9);
  if (segments()){
    int need = 0; for (auto& o : options) need += (int)look::mono(11).getStringWidthFloat(o) + 14;
    float x = (float)r.getX(); const float extra = (float)(r.getWidth() - need) / jmax(1, options.size());
    for (int i = 0; i < options.size(); i++){
      const float w = look::mono(11).getStringWidthFloat(options[i]) + 14 + extra;
      Rectangle<float> c(x, box.getY(), w, box.getHeight());
      if (i == v_){ g.setColour(look::text); g.fillRoundedRectangle(c.reduced(3), 7); }
      g.setColour(i == v_ ? look::bg : look::dim); g.setFont(t.mono(11, i == v_ ? 600 : 500));
      g.drawFittedText(options[i], c.toNearestInt().reduced(2, 0), Justification::centred, 1, 0.7f);
      x += w;
    }
  } else {
    g.setColour(look::line); g.drawRoundedRectangle(box.reduced(0.5f), 9, 1);
    g.setColour(look::text); g.setFont(t.mono(12, 500));
    g.drawText(isPositiveAndBelow(v_, options.size()) ? options[v_] : String("-"), box.toNearestInt().reduced(12, 0), Justification::centredLeft, true);
    Path p; auto c = box.removeFromRight(30).getCentre(); p.startNewSubPath(c.x - 5, c.y - 2.5f); p.lineTo(c.x, c.y + 2.5f); p.lineTo(c.x + 5, c.y - 2.5f);
    g.setColour(look::dim); g.strokePath(p, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
  }
}
void Choice::paint(Graphics& g){
  if (look::graphite){ paintGraphite(g); return; }
  auto r = getLocalBounds();
  if (label.isNotEmpty()){ g.setColour(look::text2); g.setFont(look::mono(11)); g.drawText(label, r.removeFromLeft(labelWidth), Justification::centredLeft, true); }
  g.setColour(look::line); g.drawRect(r);
  if (segments()){
    int need = 0; for (auto& o : options) need += (int)look::mono(11).getStringWidthFloat(o) + 14;
    float x = (float)r.getX(); const float extra = (float)(r.getWidth() - need) / jmax(1, options.size());
    for (int i = 0; i < options.size(); i++){
      const float w = look::mono(11).getStringWidthFloat(options[i]) + 14 + extra;
      Rectangle<float> c(x, (float)r.getY(), w, (float)r.getHeight());
      if (i == v_){ g.setColour(look::sel); g.fillRect(c.reduced(1)); }
      g.setColour(i == v_ ? look::accent : look::dim); g.setFont(look::mono(11, i == v_));
      g.drawText(options[i], c, Justification::centred, true);
      x += w;
    }
  } else {
    g.setColour(look::card); g.fillRect(r.reduced(1));
    g.setColour(look::text); g.setFont(look::mono(11));
    g.drawText(isPositiveAndBelow(v_, options.size()) ? options[v_] : String("-"), r.reduced(10, 0), Justification::centredLeft, true);
    Path p; auto c = r.removeFromRight(28).toFloat().getCentre(); p.addTriangle(c.x - 4, c.y - 2, c.x + 4, c.y - 2, c.x, c.y + 3);
    g.setColour(look::dim); g.fillPath(p);
  }
}
void Choice::pick(int i){
  if (i < 0 || i >= options.size()) return;
  v_ = i; repaint(); crash::crumb(label + " = " + options[i]);
  auto set = set_; App::get().edit([set, i](Engine& E, Sound& S){ set(E, S, i); });
}
void Choice::mouseUp(const MouseEvent& e){
  auto r = getLocalBounds(); if (label.isNotEmpty()) r.removeFromLeft(labelWidth);
  if (!r.contains(e.getPosition())) return;
  if (segments()){
    int need = 0; for (auto& o : options) need += (int)look::mono(11).getStringWidthFloat(o) + 14;
    float x = (float)r.getX(); const float extra = (float)(r.getWidth() - need) / jmax(1, options.size());
    for (int i = 0; i < options.size(); i++){ const float w = look::mono(11).getStringWidthFloat(options[i]) + 14 + extra; if (e.x < x + w){ pick(i); return; } x += w; }
  } else {
    PopupMenu m;
    for (int i = 0; i < options.size(); i++) m.addItem(i + 1, options[i], true, i == v_);
    SafePointer<Choice> self(this);
    List::show(m, this, [self](int res){ if (self && res > 0) self->pick(res - 1); }, r);
  }
}

// ----- Tabs -----
void Tabs::paint(Graphics& g){
  if (look::graphite){   // a row of chips, the current one white
    const auto& t = eui::theme(); auto r = getLocalBounds().toFloat();
    g.setColour(look::card); g.fillRoundedRectangle(r, 8);
    const float w = r.getWidth() / jmax(1, names.size());
    for (int i = 0; i < names.size(); i++){
      auto c = Rectangle<float>(r.getX() + i * w, r.getY(), w, r.getHeight()).reduced(3);
      if (i == current){ g.setColour(look::text); g.fillRoundedRectangle(c, 6); }
      g.setColour(i == current ? look::bg : i == off ? look::dim.withAlpha(0.4f) : look::dim); g.setFont(t.mono(fontSize * 0.92f, 600));
      eui::spaced(g, names[i].toUpperCase(), c.reduced(4, 0), Justification::centred, 1.2f);
    }
    return;
  }
  auto r = getLocalBounds();
  g.setColour(look::line); g.drawRect(r);
  const float w = (float)r.getWidth() / jmax(1, names.size());
  for (int i = 0; i < names.size(); i++){
    Rectangle<float> c(r.getX() + i * w, (float)r.getY(), w, (float)r.getHeight());
    if (i == current){ g.setColour(look::sel); g.fillRect(c.reduced(1)); }
    g.setColour(i == current ? look::accent : look::dim); g.setFont(look::mono(fontSize, bold && i == current));
    g.drawText(names[i], c, Justification::centred, true);
  }
}
void Tabs::mouseDown(const MouseEvent&){ page_ = findParentComponentOfClass<Viewport>(); pageAt_ = page_ ? page_->getViewPosition() : Point<int>(); }
void Tabs::mouseUp(const MouseEvent& e){
  if (page_ != nullptr && page_->getViewPosition() != pageAt_) return;
  if (!getLocalBounds().contains(e.getPosition())) return;
  const int i = jlimit(0, names.size() - 1, (int)(e.x / ((float)getWidth() / jmax(1, names.size()))));
  if (i != current && i != off){ current = i; repaint(); if (onChange) onChange(i); }
}

// ----- Column -----
int Column::contentHeight() const { int y = 0; for (auto& r : rows_) y += r.h + gap; return y; }
void Column::resized(){
  vp_.setBounds(getLocalBounds());
  const int w = getWidth() - (contentHeight() > getHeight() ? 8 : 0);
  inner_.owner = this; inner_.setSize(w, contentHeight());
  int y = 0;
  for (auto& r : rows_){ if (r.c) r.c->setBounds(0, y, w, r.h); y += r.h + gap; }
}
void Column::Inner::paint(Graphics& g){
  int y = 0;
  for (auto& r : owner->rows_){ if (!r.c) look::caption(g, r.caption, { 0, y, getWidth(), r.h }); y += r.h + owner->gap; }
}
