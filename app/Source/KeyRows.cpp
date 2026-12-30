#include "KeyRows.h"
#include "Screen.h"
#include "Crash.h"
#include "Phone.h"

using namespace juce;

namespace rows {
static const eui::Theme& T(){ return eui::theme(); }
static void hearIt(){ if (!App::get().playing()) App::get().audition(App::get().sel); }

void label(Graphics& g, const String& s, Rectangle<float> r, Colour c){
  const String t = s.toUpperCase(); const Font f = T().mono(12, 600);
  g.setColour(c); g.setFont(f);
  if (GlyphArrangement::getStringWidth(f, t) + 1.6f * (float)t.length() <= r.getWidth()) eui::spaced(g, t, r, Justification::centredLeft, 1.6f);
  else g.drawFittedText(t, r.toNearestInt(), Justification::centredLeft, 1, 0.6f);
}
void readout(Graphics& g, Rectangle<float> r, const String& lab, const String& val, float right){
  const auto& t = T();
  g.setColour(t.screen); g.fillRoundedRectangle(r, 9); g.setColour(t.bezelLine); g.drawRoundedRectangle(r.reduced(0.5f), 9, 1);
  if (lab.isNotEmpty() && r.getWidth() < 128 && r.getHeight() >= 40){   // narrow: its name over its value
    auto q = r.reduced(6, 4); label(g, lab, q.removeFromTop(14).withSizeKeepingCentre(jmin(q.getWidth(), GlyphArrangement::getStringWidth(t.mono(12, 600), lab.toUpperCase()) + 1.6f * (float)lab.length() + 1), 14), t.sQuiet);
    g.setColour(t.sText); g.setFont(t.mono(18, 600)); g.drawFittedText(val, q.toNearestInt(), Justification::centred, 1, 0.6f); return;
  }
  auto in = r.withTrimmedLeft(12).withTrimmedRight(right); const float lw = lab.isEmpty() ? 0.f : GlyphArrangement::getStringWidth(t.mono(12, 600), lab.toUpperCase()) + 1.6f * (float)lab.length() + 8;
  if (lab.isNotEmpty()) label(g, lab, in.removeFromLeft(jmin(lw, in.getWidth() * 0.5f)), t.sQuiet);
  g.setColour(t.sText); g.setFont(t.mono(val.length() > 8 ? 14.f : 18.f, 600)); g.drawFittedText(val, in.toNearestInt(), Justification::centredRight, 1, 0.6f);
}
void SayRow::paint(Graphics& g){
  g.setColour(T().quiet); g.setFont(T().mono(12, 600)); g.drawFittedText(words_, getLocalBounds(), Justification::centred, 2, 0.9f);
}
std::unique_ptr<Component> fader(Param p){ const String l = p.label; auto f = std::make_unique<HwFader>(std::move(p)); f->setName(l); f->upright = false; f->labelSize = 12; f->labelW = LABEL; return f; }

// ----- SegRow -----
SegRow::SegRow(String l, StringArray o, Get g, Set s, bool h) : label_(std::move(l)), options_(std::move(o)), get_(std::move(g)), set_(std::move(s)), hear_(h){
  setName(label_); App::get().watch(this); App::get().read([this](const Engine& E, const Sound& S){ v_ = get_(E, S); }); setRepaintsOnMouseActivity(false);
}
Rectangle<float> SegRow::chip(int k) const {
  auto r = getLocalBounds().toFloat(); if (label_.isNotEmpty()) r.removeFromLeft((float)words);
  const float w = r.getWidth() / (float)jmax(1, options_.size()); return { r.getX() + (float)k * w, r.getY(), w, r.getHeight() };
}
int SegRow::under(Point<float> p) const { for (int k = 0; k < options_.size(); k++) if (chip(k).expanded(0, 14).contains(p)) return k; return -1; }
void SegRow::paint(Graphics& g){
  const auto& t = T();
  if (label_.isNotEmpty()) label(g, label_, getLocalBounds().toFloat().withWidth((float)words - 6), ink_.isTransparent() ? t.quiet : ink_);
  const auto a = chip(0).getUnion(chip(options_.size() - 1));
  g.setColour(Colour(0xff0E0F11)); g.fillRoundedRectangle(a, 9);
  for (int k = 0; k < options_.size(); k++){
    const auto c = chip(k).reduced(3); const bool on = k == (at_ >= 0 ? at_ : v_);
    if (on){ g.setColour(at_ >= 0 && at_ != v_ ? t.keyHi : t.text); g.fillRoundedRectangle(c, 7); }
    g.setColour(on && !(at_ >= 0 && at_ != v_) ? t.body : on ? Colours::white : t.print); g.setFont(t.mono(13, 600)); g.drawFittedText(options_[k], c.toNearestInt(), Justification::centred, 1, 0.65f);
  }
}
void SegRow::mouseDown(const MouseEvent& e){ at_ = under(e.position); repaint(); }
void SegRow::mouseDrag(const MouseEvent& e){ const int k = under(e.position); if (k != at_){ at_ = k; if (k >= 0) phone::tick(); repaint(); } }
void SegRow::mouseUp(const MouseEvent& e){
  const int k = under(e.position); at_ = -1; repaint();
  if (k < 0 || k == v_) return;
  crash::crumb(label_ + " = " + options_[k]); v_ = k;
  auto s = set_; const bool h = hear_; App::get().edit([s, k](Engine& E, Sound& S){ s(E, S, k); }); if (h) hearIt();   // (it may have changed the page: nothing of this row after it)
}

// ----- NumRow -----
NumRow::NumRow(Param p) : p_(std::move(p)), minus_(std::make_unique<HwKey>("-")), plus_(std::make_unique<HwKey>("+")){
  setName(p_.label); App::get().watch(this); App::get().read([this](const Engine& E, const Sound& S){ v_ = p_.get(E, S); });
  for (auto* k : { minus_.get(), plus_.get() }){ k->fontSize = 20; addAndMakeVisible(k); }
  minus_->onClick = [this]{ step(-1); }; plus_->onClick = [this]{ step(1); };
}
NumRow::~NumRow(){ App::get().unwatch(this); }
void NumRow::set(double v, bool undoable){
  v = jlimit(p_.lo, p_.hi, v); if (v == v_) return;
  v_ = v; repaint(); auto s = p_.set; App::get().edit([s, v](Engine& E, Sound& S){ s(E, S, v); }, undoable);
}
void NumRow::resized(){ auto r = getLocalBounds(); const int k = small ? 44 : 56, g = small ? 4 : 6; minus_->setBounds(r.removeFromLeft(k)); r.removeFromLeft(g); plus_->setBounds(r.removeFromRight(k)); r.removeFromRight(g); read_ = r; }
void NumRow::step(int d){ if (moved.turned()){ App::get().gesture(); moved.set(moved.amount() + 0.05 * d); repaint(); } else set(by ? by(v_, d) : v_ + p_.step * d, true); }
void NumRow::paint(Graphics& g){
  const double shown = writes.on() ? writes.at() : v_; const String v = p_.fmt ? p_.fmt(shown) : String((int)std::lround(shown));
  if (small){   // its name over its value
    readout(g, read_.toFloat(), {}, {}); auto in = read_.toFloat().withSizeKeepingCentre(read_.toFloat().getWidth(), 34); const auto& t = T(); g.setColour(t.sQuiet); g.setFont(t.mono(12, 600)); g.drawText(p_.label.toUpperCase(), in.removeFromTop(15), Justification::centred, false); g.setColour(t.sText); g.setFont(t.mono(16, 600)); g.drawText(v, in, Justification::centred, false); return;
  }
  if (!moved.shows()){ readout(g, read_.toFloat(), p_.label, v); return; }
  auto r = read_.toFloat(); readout(g, r, {}, {}); const bool on = moved.turned();
  auto in = r.reduced(12, 0).withTrimmedBottom(6); nameOf(g, in.removeFromLeft(in.getWidth() * (on ? 0.62f : 0.5f)), p_.label, moved, T().sQuiet);
  g.setColour(T().sText); g.setFont(T().mono(on || v.length() > 5 ? 14.f : 18.f, 600)); g.drawFittedText(on ? moved.value() : v, in.toNearestInt(), Justification::centredRight, 1, 0.6f);
  const auto t = Rectangle<float>(r.getX() + 12, r.getBottom() - 7, r.getWidth() - 24, 2); g.setColour(T().sTrack); g.fillRect(t);
  auto at = [&](double u){ return t.getX() + t.getWidth() * (float)jlimit(0.0, 1.0, u); }; const Colour c = on ? moved.of().colour() : moved.first().colour();
  const float a = on ? at(-moved.lo() / (1 - moved.lo())) : at((v_ - p_.lo) / (p_.hi - p_.lo)), b = on ? at((moved.amount() - moved.lo()) / (1 - moved.lo())) : at((moved.mark() - p_.lo) / (p_.hi - p_.lo));
  g.setColour(c.withAlpha(0.6f)); g.fillRect(Rectangle<float>(jmin(a, b), t.getY(), std::abs(a - b), 2)); g.setColour(T().sText); g.fillEllipse(Rectangle<float>(5, 5).withCentre({ a, t.getCentreY() })); g.setColour(c); g.fillRoundedRectangle(Rectangle<float>(3, 9).withCentre({ b, t.getCentreY() }), 1.5f);
}
void NumRow::mouseDown(const MouseEvent&){ v0_ = moved.turned() ? moved.amount() : v_; moved_ = false; if (moved.turned()) moved.touch(); }
void NumRow::mouseUp(const MouseEvent& e){ if (writes.on()){ writes.end(); repaint(); return; } if (!moved_ && moved.shows() && read_.contains(e.getPosition()) && e.position.x < read_.toFloat().getCentreX()){ if (moved.opens(*this, p_)) return; moved.tap(); crash::crumb(moved.turned() ? "how much " + moved.of().words() : String("the control again")); repaint(); } }
void NumRow::mouseDrag(const MouseEvent& e){
  if (!moved_){ if (std::abs(e.getDistanceFromDragStartX()) < 8) return; moved_ = true; if (!moved.turned() && writes.begin(p_, *this)) v0_ = writes.from(); else App::get().gesture(); }
  if (writes.on()){ writes.to(p_, v0_ + p_.step * std::round((double)e.getDistanceFromDragStartX() / 12)); repaint(); return; }
  if (moved.turned()){ moved.set(v0_ + e.getDistanceFromDragStartX() / 150.0); repaint(); return; }
  set(v0_ + p_.step * std::round((double)e.getDistanceFromDragStartX() / 12), false);
}

// ----- PickRow -----
static std::function<void(Graphics&, Rectangle<float>, Colour)> arrow(bool on){
  return [on](Graphics& g, Rectangle<float> r, Colour c){ const auto o = r.getCentre(); const float d = on ? 1.f : -1.f; Path p; p.startNewSubPath(o.x - 3 * d, o.y - 6); p.lineTo(o.x + 3 * d, o.y); p.lineTo(o.x - 3 * d, o.y + 6);
    g.setColour(c); g.strokePath(p, PathStrokeType(2.2f, PathStrokeType::curved, PathStrokeType::rounded)); };
}
PickRow::PickRow(String l, StringArray o, Get g, Set s, Open op, bool h, int cols)
  : label_(std::move(l)), options_(std::move(o)), get_(std::move(g)), set_(std::move(s)), open_(std::move(op)), hear_(h), columns_(cols), prev_(std::make_unique<HwKey>()), next_(std::make_unique<HwKey>()){
  setName(label_); App::get().watch(this); App::get().read([this](const Engine& E, const Sound& S){ v_ = get_(E, S); });
  prev_->icon = arrow(false); next_->icon = arrow(true); for (auto* k : { prev_.get(), next_.get() }) addAndMakeVisible(k);
  prev_->onClick = [this]{ step(-1); }; next_->onClick = [this]{ step(1); };
}
PickRow::~PickRow(){ App::get().unwatch(this); }
void PickRow::resized(){ auto r = getLocalBounds(); prev_->setBounds(r.removeFromLeft(48)); r.removeFromLeft(6); next_->setBounds(r.removeFromRight(48)); r.removeFromRight(6); read_ = r; }
void PickRow::paint(Graphics& g){
  auto r = read_.toFloat(); const bool pic = picture && drawn && isPositiveAndBelow(v_, options_.size()) && drawn(v_);
  readout(g, r, label_, pic ? String() : isPositiveAndBelow(v_, options_.size()) ? options_[v_] : String("-"), 28);
  if (pic) picture(v_, g, r.withTrimmedRight(28).removeFromRight(r.getWidth() * 0.5f).reduced(0, 8), T().sText);
  Path p; const Point<float> c(r.getRight() - 15, r.getCentreY()); p.startNewSubPath(c.x - 5, c.y + 2.5f); p.lineTo(c.x, c.y - 2.5f); p.lineTo(c.x + 5, c.y + 2.5f);   // opens upwards, as the keys do
  g.setColour(T().sQuiet); g.strokePath(p, PathStrokeType(1.8f, PathStrokeType::curved, PathStrokeType::rounded));
}
void PickRow::step(int d){
  const int n = options_.size(); if (n <= 0) return;
  const int k = ((v_ + d) % n + n) % n; if (k == v_) return;
  v_ = k; repaint(); auto s = set_; const bool h = hear_; App::get().edit([s, k](Engine& E, Sound& S){ s(E, S, k); }); if (h) hearIt();
}
void PickRow::mouseUp(const MouseEvent& e){ if (read_.contains(e.getPosition()) && e.getDistanceFromDragStart() < 12) showAll(); }
void PickRow::showAll(){
  if (!open_) return;
  Tiles t; t.name = label_; t.columns = columns_; t.current = v_;
  for (int k = 0; k < options_.size(); k++){
    eui::KeySurface::Tile q; const bool pic = picture && (!drawn || drawn(k)); if (!pic || !drawn) q.name = options_[k];
    if (pic){ auto pic = picture; q.picture = [pic, k](Graphics& g, Rectangle<float> a, Colour ink){ pic(k, g, a, ink); }; }
    t.tiles.push_back(std::move(q));
  }
  auto s = set_; const bool h = hear_, one = alone; const int was = v_, ring = App::get().sel; auto gen = App::get().patternGen();
  auto mine = [ring, gen]{ return App::get().sel == ring && App::get().patternGen() == gen; };
  t.hear = [s, h, one, was, ring, mine](int k){
    auto& A = App::get(); if (!one) return;
    if (k < 0 || k == was || !mine()){ A.cancelPreview(); if (k >= 0 && h) hearIt(); return; }
    if (A.previewing() || A.beginPreview(ring)) A.hearEdit([s, k](Engine& E, Sound& S){ s(E, S, k); });
    if (h) hearIt();
  };
  t.keep = [s, h, one, was, mine](int k){
    auto& A = App::get();
    if (one){ if (k != was && A.previewing()) A.keepPreview(); else A.cancelPreview(); return; }
    if (k != was && mine()){ A.edit([s, k](Engine& E, Sound& S){ s(E, S, k); }); if (h) hearIt(); }
  };
  open_(std::move(t));
}

// ----- ByRow -----
ByRow::ByRow(){ setName("Source"); App::get().watch(this); App::get().read([this](const Engine& E, const Sound& S){ pull(E, S); }); }
void ByRow::pull(const Engine& E, const Sound& S){
  const int me = App::get().sel, by = duckBy(E, S, me); const bool on = ducked(E, S, me);
  bool same = by == by_ && on == on_ && names_.size() == jmax(0, (int)E.rings.size() - 1);
  for (int k = 0; same && k < names_.size(); k++) same = names_[k] == App::ringName(ringAt(k), E.rings[(size_t)ringAt(k)], S);
  if (same) return;
  names_.clear(); for (int i = 0; i < (int)E.rings.size(); i++) if (i != me) names_.add(App::ringName(i, E.rings[(size_t)i], S));
  by_ = by; on_ = on; dirty_ = true;
}
Rectangle<float> ByRow::dot(int k) const {
  auto r = getLocalBounds().toFloat().withTrimmedLeft((float)LABEL); const float w = jmin(44.f, r.getWidth() / (float)jmax(1, size()));
  return { r.getX() + (float)k * w, r.getY(), w, r.getHeight() };
}
int ByRow::under(Point<float> p) const { for (int k = 0; k < size(); k++) if (dot(k).expanded(0, 14).contains(p)) return k; return -1; }
void ByRow::paint(Graphics& g){
  const auto& t = T(); const int shown = at_ >= 0 ? ringAt(at_) : by_; const bool lit = at_ >= 0 || on_;
  auto l = getLocalBounds().toFloat().withWidth((float)LABEL - 4); l = l.withSizeKeepingCentre(l.getWidth(), 34);
  label(g, "Source", l.removeFromTop(17), t.quiet);
  if (shown >= 0) label(g, names_[shown < App::get().sel ? shown : shown - 1], l, lit ? t.ring(shown) : t.quiet.withMultipliedAlpha(0.7f));
  for (int k = 0; k < size(); k++){
    const int i = ringAt(k); const auto c = dot(k).getCentre(); const bool one = i == shown && lit; const float d = one ? 8.f : 6.5f;
    g.setColour(t.ring(i).withAlpha(one ? 1.f : 0.6f)); g.fillEllipse(c.x - d, c.y - d, 2 * d, 2 * d);
    if (one){ g.setColour(t.text); g.drawEllipse(Rectangle<float>(23, 23).withCentre(c), 2); }
  }
}
void ByRow::mouseDown(const MouseEvent& e){ at_ = under(e.position); repaint(); }
void ByRow::mouseDrag(const MouseEvent& e){ const int k = under(e.position); if (k != at_){ at_ = k; if (k >= 0) phone::tick(); repaint(); } }
void ByRow::mouseUp(const MouseEvent& e){
  const int k = under(e.position); at_ = -1; repaint(); if (k < 0) return;
  const int me = App::get().sel, by = ringAt(k); if (on_ && by == by_) return;
  crash::crumb("duck by " + names_[k]); App::get().edit([me, by](Engine& E, Sound& S){ duckFrom(E, S, me, by); });
}

// ----- KeysRow -----
KeysRow::KeysRow(std::vector<K> ks){ for (auto& k : ks){ auto b = std::make_unique<HwKey>(k.text); b->fontSize = 12; b->onClick = k.click; addAndMakeVisible(*b); keys_.push_back(std::move(b)); } }
KeysRow::~KeysRow() = default;
void KeysRow::resized(){ const int n = (int)keys_.size(); if (!n) return; const int w = (getWidth() - (n - 1) * 6) / n; for (int k = 0; k < n; k++) keys_[(size_t)k]->setBounds(k * (w + 6), 0, k == n - 1 ? getWidth() - k * (w + 6) : w, getHeight()); }

}  // namespace rows
