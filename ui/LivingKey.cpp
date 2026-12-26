#include "LivingKey.h"
#include "Theme.h"
#include <cmath>

namespace eui {
using namespace juce;

namespace {
constexpr double OPEN_MS = 170, CLOSE_MS = 110, ROLL_MS = 180;
const Colour DARK(0xff0B0C0E);                        // words and pictures on a lit key or tile
double nowMs(){ return Time::getMillisecondCounterHiRes(); }
float easeOut(float p){ const float q = 1 - jlimit(0.f, 1.f, p); return 1 - q * q * q; }
std::vector<LivingKey*>& all(){ static std::vector<LivingKey*> v; return v; }   // (the message thread's)
}  // namespace

// =================================================================================================================
// KeySurface
KeySurface::KeySurface() : vblank_(this, [this]{ if (!asleep) frame(); }){ setInterceptsMouseClicks(false, false); setRepaintsOnMouseActivity(false); }

Rectangle<float> KeySurface::tileRect(int k) const {
  const int n = (int)tiles_.size(), cols = jmax(1, columns), rows = jmax(1, (n + cols - 1) / cols);
  const float pad = 6, gap = 6, W = (float)getWidth() - 2 * pad - (side.isEmpty() ? 0.f : SIDE_W + gap), H = (float)getHeight() - 2 * pad;
  const float w = (W - gap * (float)(cols - 1)) / (float)cols, h = (H - gap * (float)(rows - 1)) / (float)rows;
  return { pad + (float)(k % cols) * (w + gap), pad + (float)(k / cols) * (h + gap), w, h };
}
Rectangle<float> KeySurface::sideRect() const { const float h = (float)getHeight() - 12; return side.isEmpty() ? Rectangle<float>() : Rectangle<float>((float)getWidth() - 6 - SIDE_W, 6, SIDE_W, held_ >= 0 ? (h - 6) / 2 : h); }
Rectangle<float> KeySurface::outRect() const { const auto s = sideRect(); return held_ < 0 ? Rectangle<float>() : s.withY(s.getBottom() + 6); }
int KeySurface::tileAt(Point<float> p) const {
  // the gaps between tiles belong to the nearest, so sliding across them never drops back to what was there before; a
  // finger that overshoots the top or the sides is still on the tile it went over
  if (tiles_.empty()) return -1;
  const auto first = tileRect(0), last = tileRect((int)tiles_.size() - 1);
  const float over = 40, wide = 20, gap = 3;
  if (p.x < first.getX() - wide || p.x > (float)getWidth() + wide || p.y < first.getY() - over || p.y > last.getBottom() + gap) return -1;
  if (side.isNotEmpty() && p.x > sideRect().getX() - gap) return held_ >= 0 && p.y > outRect().getY() - gap ? OUT : SIDE;
  int best = -1; float d = 1e9f;
  for (int k = 0; k < (int)tiles_.size(); k++){ const auto r = tileRect(k); const float q = r.getConstrainedPoint(p).getDistanceFrom(p); if (q < d){ d = q; best = k; } }
  return best;
}
void KeySurface::open(LivingKey& k, std::vector<Tile> t, int current){
  key_ = &k; columns = k.columns; side = k.side; hint = k.hint; side_ = out_ = false; held_ = -1; tiles_ = std::move(t); current_ = current; lit_ = -1; glow_ = 0; open_ = true;
  colour_ = k.colour; from_ = (float)getLocalPoint(&k, Point<int>(k.getWidth() / 2, 0)).x;
  last_ = nowMs();
  setInterceptsMouseClicks(true, false);
  toFront(false); repaint();
}
void KeySurface::close(){
  if (!open_) return;
  open_ = false; lit_ = held_ = -1; side_ = out_ = false; last_ = nowMs();
  setInterceptsMouseClicks(false, false);             // what's under it takes touches again at once
  repaint();
}
void KeySurface::light(int k){
  if (k == lit_) return;
  if (k >= 0 && (lit_ < 0 || glow_ < 0.05f)){ glide_ = tileRect(k); }   // from nowhere: there; from another tile: it glides
  lit_ = k; last_ = nowMs(); repaint();
}
void KeySurface::setTiles(std::vector<Tile> t, int current){ if (key_){ side = key_->side; hint = key_->hint; } tiles_ = std::move(t); current_ = current; repaint(); }
bool KeySurface::moving() const {
  if (p_ != (open_ ? 1.f : 0.f)) return true;
  if (glow_ != (lit_ >= 0 ? 1.f : 0.f)) return true;
  if (lit_ >= 0){ const auto t = tileRect(lit_); return std::abs(glide_.getX() - t.getX()) > 0.25f || std::abs(glide_.getY() - t.getY()) > 0.25f; }
  return false;
}
void KeySurface::frame(){
  if (open_ && owner()) owner()->poll();              // (a finger that rests sends nothing: this is what counts how long)
  if (!moving()) return;
  const double now = nowMs(), dt = jlimit(0.0, 50.0, now - last_); last_ = now;
  p_ = open_ ? jmin(1.f, p_ + (float)(dt / OPEN_MS)) : jmax(0.f, p_ - (float)(dt / CLOSE_MS));
  glow_ = lit_ >= 0 ? jmin(1.f, glow_ + (float)(dt / 70)) : jmax(0.f, glow_ - (float)(dt / 110));
  if (lit_ >= 0){   // the light glides to the tile, as CardMenu's does
    const auto t = tileRect(lit_); const float k = 1 - std::exp(-0.028f * (float)dt);
    glide_ = { glide_.getX() + (t.getX() - glide_.getX()) * k, glide_.getY() + (t.getY() - glide_.getY()) * k, t.getWidth(), t.getHeight() };
    if (std::abs(glide_.getX() - t.getX()) <= 0.25f && std::abs(glide_.getY() - t.getY()) <= 0.25f) glide_ = t;
  }
  if (!open_ && p_ <= 0) glow_ = 0;
  repaint();
}
void KeySurface::settle(){ p_ = open_ ? 1.f : 0.f; glow_ = lit_ >= 0 ? 1.f : 0.f; if (lit_ >= 0) glide_ = tileRect(lit_); repaint(); }

void KeySurface::paint(Graphics& g){
  if (p_ <= 0) return;
  const Theme& t = theme();
  const float e = easeOut(p_), W = (float)getWidth(), H = (float)getHeight();
  /* a black screen over the controls, growing out of the key with its tiles */
  Graphics::ScopedSaveState keep(g);
  g.setColour(t.body.withAlpha(jmin(1.f, p_ * 3))); g.fillAll();
  const float sx = jmap(e, 0.3f, 1.f), sy = jmap(e, 0.12f, 1.f);
  g.addTransform(AffineTransform::scale(sx, sy, jlimit(0.f, W, from_), H));
  const float a = jmin(1.f, p_ * 2.5f);
  if (a < 1) g.beginTransparencyLayer(a);
  const auto scr = Rectangle<float>(W, H);
  g.setColour(t.screen); g.fillRoundedRectangle(scr, 12);
  g.setColour(t.bezelLine); g.drawRoundedRectangle(scr.reduced(0.5f), 12, 1);
  for (int k = 0; k < (int)tiles_.size(); k++){
    const auto r = tileRect(k);
    if (tiles_[(size_t)k].empty){ if (hint.isEmpty()){ g.setColour(t.sLine); g.drawRoundedRectangle(r.reduced(0.5f), 9, 1.f); } continue; }
    g.setColour(t.sRaised); g.fillRoundedRectangle(r, 9);
    g.setColour(k == current_ ? t.sQuiet : t.sLine); g.drawRoundedRectangle(r.reduced(k == current_ ? 0.75f : 0.5f), 9, k == current_ ? 1.5f : 1.f);
  }
  if (side.isNotEmpty()){   // the way to the others
    const auto r = sideRect(); g.setColour(side_ ? t.keyHi : t.key); g.fillRoundedRectangle(r, 9); g.setColour(side_ ? t.text : t.keyLine); g.drawRoundedRectangle(r.reduced(0.5f), 9, 1);
    g.setColour(t.text); g.setFont(t.ui(12, 800)); g.drawFittedText(side.toUpperCase(), r.reduced(4).toNearestInt(), Justification::centred, 2, 1.f);
    Path p; const float x = r.getCentreX(), y = r.getCentreY() - 24; for (float d : { -1.f, 1.f }){ p.startNewSubPath(x - 7 * d, y + 3 * d); p.lineTo(x + 7 * d, y + 3 * d); p.lineTo(x + 3 * d, y + (3 + 3.5f) * d); }
    g.setColour(t.quiet); g.strokePath(p, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
  }
  if (held_ >= 0){   // the one rested on, and the way out for it
    const Colour red(0xffFF5D7D); const auto r = outRect(); g.setColour(out_ ? red : t.key); g.fillRoundedRectangle(r, 9); g.setColour(red); g.drawRoundedRectangle(r.reduced(0.75f), 9, 1.5f);
    g.setColour(out_ ? DARK : red); g.setFont(t.ui(12, 800)); g.drawFittedText("REMOVE", r.reduced(2, 4).toNearestInt(), Justification::centred, 1, 0.9f);
  }
  if (hint.isNotEmpty()){ g.setColour(t.sText); g.setFont(t.ui(15, 600)); const float w = side.isEmpty() ? W : W - SIDE_W - 6; g.drawFittedText(hint, Rectangle<float>(w, H).reduced(24, 8).toNearestInt(), Justification::centred, 3, 0.9f); }
  if (glow_ > 0){ g.setColour(colour_.withMultipliedAlpha(glow_)); g.fillRoundedRectangle(glide_, 9); }
  for (int k = 0; k < (int)tiles_.size(); k++){
    if (tiles_[(size_t)k].empty) continue;
    const auto r = tileRect(k); const auto both = r.getIntersection(glide_);
    const float on = both.isEmpty() ? 0.f : glow_ * jlimit(0.f, 1.f, both.getWidth() * both.getHeight() / jmax(1.f, r.getWidth() * r.getHeight()));
    if (!tiles_[(size_t)k].picture){   // a word is all there is to it
      g.setColour(t.sText.interpolatedWith(DARK, on)); g.setFont(t.ui(r.getWidth() > 80 ? 15.f : 13.f, 700));
      g.drawFittedText(tiles_[(size_t)k].name, r.reduced(4, 3).toNearestInt(), Justification::centred, 3, 0.8f);
      continue;
    }
    auto in = r.reduced(6, 5); const bool two = r.getHeight() > 66 && GlyphArrangement::getStringWidth(t.ui(12, 600), tiles_[(size_t)k].name) > in.getWidth(); const float nh = tiles_[(size_t)k].name.isEmpty() ? 0.f : two ? 30.f : 16.f;   // (a long name of your own: two lines)
    auto nr = in.removeFromBottom(nh);
    tiles_[(size_t)k].picture(g, in.withTrimmedBottom(3), colour_.interpolatedWith(DARK, on));
    g.setColour(t.sText.interpolatedWith(DARK, on)); g.setFont(t.ui(12, 600));
    g.drawFittedText(tiles_[(size_t)k].name, nr.toNearestInt(), Justification::centred, two ? 2 : 1, two ? 0.9f : 0.75f);
  }
  if (held_ >= 0 && held_ < (int)tiles_.size()){ g.setColour(Colour(0xffFF5D7D)); g.drawRoundedRectangle(tileRect(held_).reduced(1), 9, 2.f); }
  if (a < 1) g.endTransparencyLayer();
}
void KeySurface::mouseDown(const MouseEvent& e){ if (open_ && key_) key_->tileDown(e); }
void KeySurface::mouseDrag(const MouseEvent& e){ if (key_) key_->tileDrag(e); }
void KeySurface::mouseUp(const MouseEvent& e){ if (key_) key_->tileUp(e); }

// =================================================================================================================
// LivingKey
LivingKey::LivingKey(KeySurface& s) : surface_(s){ all().push_back(this); setRepaintsOnMouseActivity(false); }
LivingKey::~LivingKey(){
  auto& v = all(); v.erase(std::remove(v.begin(), v.end(), this), v.end());
  if (surface_.key_ == this){ surface_.close(); surface_.key_ = nullptr; }
}

void LivingKey::setValue(const String& v){
  if (v == value_) return;
  if (value_.isNotEmpty() && isShowing()){ was_ = value_; rolled_ = nowMs(); if (hand_ != Hand::Down) startTimerHz(60); }
  value_ = v; repaint();
}
void LivingKey::hear(int k){
  const bool was = surface_.side_, out = surface_.out_; surface_.side_ = k == KeySurface::SIDE; surface_.out_ = k == KeySurface::OUT; if (was != surface_.side_ || out != surface_.out_) surface_.repaint();
  if (k == KeySurface::SIDE || k == KeySurface::OUT){
    if (k == KeySurface::SIDE ? was : out) return;    // (once for each time it comes there)
    if (surface_.lit() >= 0){ surface_.light(-1); if (onHear) onHear(-1); }
    if (k == KeySurface::OUT){ if (onTick) onTick(); return; }
    if (surface_.held_ >= 0){ sideAt_ = nowMs(); return; }   // (it may only be passing, on its way to REMOVE)
    turn(); return;
  }
  if (k >= 0 && k < (int)surface_.tiles_.size() && surface_.tiles_[(size_t)k].empty) k = -1;
  if (k == surface_.lit()) return;
  surface_.light(k); litAt_ = nowMs();
  if (k >= 0 && onTick) onTick();
  if (onHear) onHear(k);
}
void LivingKey::turn(){ sideAt_ = 0; surface_.held_ = -1; if (onTick) onTick(); if (onSide) onSide(); redraw(); }
void LivingKey::takeOut(){ const int k = surface_.held_; surface_.held_ = -1; surface_.out_ = false; letGo(); if (k >= 0 && onRemove) onRemove(k); redraw(); surface_.repaint(); }
void LivingKey::keep(int k){ letGo(); surface_.close(); if (onKeep) onKeep(k); repaint(); }
void LivingKey::letGo(){ hand_ = Hand::None; finger_.reset(); stopTimer(); if (rolled_ >= 0) startTimerHz(60); repaint(); }

void LivingKey::grow(bool slide){
  if (!isOpen()){
    if (surface_.isOpen() && surface_.owner()) surface_.owner()->cancel();   // another key's tiles
    surface_.open(*this, tiles ? tiles() : std::vector<KeySurface::Tile>(), current ? current() : -1);
    if (onTick) onTick();
  }
  if (slide) hand_ = Hand::Slide;
  stopTimer(); if (rolled_ >= 0) startTimerHz(60);
  repaint();
}
void LivingKey::open(){ if (!inHand()) grow(false); }
void LivingKey::redraw(){ if (isOpen()) surface_.setTiles(tiles ? tiles() : std::vector<KeySurface::Tile>(), current ? current() : -1); }
void LivingKey::cancel(){
  const Hand h = hand_; const bool lit = isOpen() && surface_.lit() >= 0;
  letGo();
  if (isOpen()) surface_.close();
  if (h == Hand::Nudge){ if (onNudgeEnd) onNudgeEnd(false); }
  else if (lit && onHear) onHear(-1);
}
void LivingKey::drop(){ letGo(); if (isOpen()) surface_.close(); }
void LivingKey::cancelTouch(int index){
  const auto keys = all();
  for (auto* k : keys) if (k->inHand() && k->finger_ && (index < 0 || k->finger_->getIndex() == index)) k->cancel();
}
void LivingKey::poll(){
  if (hand_ == Hand::Down && !wasOpen_ && opens && nowMs() - downAt_ >= HOLD_MS) grow(true);
  if (!sliding() || !isOpen()) return;
  if (surface_.side_ && sideAt_ > 0 && nowMs() - sideAt_ >= PASS_MS) turn();
  if (removes && surface_.lit() >= 0 && surface_.held_ != surface_.lit() && nowMs() - litAt_ >= REST_MS){ surface_.held_ = surface_.lit(); if (onTick) onTick(); surface_.repaint(); }
}
void LivingKey::timerCallback(){
  if (hand_ == Hand::Down && !wasOpen_ && opens){ poll(); if (hand_ == Hand::Down) startTimer(4); return; }   // (a hair early: again in a moment)
  if (rolled_ >= 0){ if (nowMs() - rolled_ > ROLL_MS) rolled_ = -1; repaint(); }
  if (rolled_ < 0) stopTimer();
}

void LivingKey::mouseDown(const MouseEvent& e){
  if (inHand()){ if (!mine(e)) return; cancel(); }    // another finger: this key already has one (the same one again: its lift got lost)
  hand_ = Hand::Down; finger_ = e.source; wasOpen_ = isOpen();
  at0_ = e.position; steps_ = 0; downAt_ = nowMs();
  if (!wasOpen_ && opens) startTimer(HOLD_MS);
  repaint();
}
void LivingKey::mouseDrag(const MouseEvent& e){
  if (!mine(e)) return;
  if (hand_ == Hand::Down){
    poll();                                           // (a busy moment may have held its timer up)
    if (hand_ == Hand::Down){
      const auto d = e.position - at0_; const float ax = std::abs(d.x);
      // up and sideways share the angles between them, so a quick slide to the far tile opens and a thumb's arc doesn't
      if (d.y < -UP_PX && -d.y > ax * 0.5f){ if (opens) grow(true); }
      else if (!wasOpen_ && slides && ax > SIDE_PX && -d.y <= ax * 0.5f){
        hand_ = Hand::Nudge; stopTimer(); x0_ = e.position.x; repaint();
        if (onNudgeStart) onNudgeStart();
      }
    }
  }
  if (hand_ == Hand::Nudge){
    const float d = e.position.x - at0_.x, slack = std::abs(x0_ - at0_.x);   // a place is a value: back where the finger began, it's what it was
    const int n = (int)((d > slack ? d - slack : d < -slack ? d + slack : 0.f) / stepPx) - steps_;
    if (n != 0){ steps_ += n; if (onNudge) onNudge(n); }
  } else if (hand_ == Hand::Slide) hear(surface_.tileAt(surface_.getLocalPoint(this, e.position)));
}
void LivingKey::mouseUp(const MouseEvent& e){
  if (!mine(e)) return;
  poll();
  const Hand h = hand_;
  if (h == Hand::Slide){
    if (surface_.out_) takeOut();
    else if (surface_.lit() >= 0) keep(surface_.lit());
    else cancel();                                    // on the key, or off to nowhere: as it was
    return;
  }
  const bool again = wasOpen_, inside = getLocalBounds().expanded(8).contains(e.getPosition());
  letGo();
  if (h == Hand::Nudge){ if (onNudgeEnd) onNudgeEnd(true); }
  else if (again) cancel();                           // tapped again: closed
  else if (inside && onTap) onTap();
}

// a finger on the tiles themselves (left open): it hears what it's on, and keeps it when it lifts
void LivingKey::tileDown(const MouseEvent& e){
  if (inHand()) return;
  hand_ = Hand::Tile; finger_ = e.source;
  const int k = surface_.tileAt(e.position); if (k != KeySurface::OUT && surface_.held_ >= 0){ surface_.held_ = -1; surface_.repaint(); }
  hear(k); repaint();
}
void LivingKey::tileDrag(const MouseEvent& e){ if (mine(e) && hand_ == Hand::Tile) hear(surface_.tileAt(e.position)); }
void LivingKey::tileUp(const MouseEvent& e){
  if (!mine(e) || hand_ != Hand::Tile) return;
  if (surface_.out_){ takeOut(); return; }
  if (surface_.side_ && sideAt_ > 0) turn();
  surface_.side_ = false; surface_.repaint();
  if (surface_.lit() >= 0 && surface_.lit() == surface_.held_){ surface_.light(-1); if (onHear) onHear(-1); letGo(); return; }   // held: REMOVE is there to tap
  if (surface_.lit() >= 0) keep(surface_.lit()); else letGo();   // slid off them: as it was, still open
}

void LivingKey::paint(Graphics& g){
  const Theme& t = theme();
  const bool grab = isOpen() || hand_ == Hand::Nudge, down = inHand() && hand_ != Hand::Tile;
  const float edge = 3; auto r = getLocalBounds().toFloat();
  auto face = r.withHeight(r.getHeight() - edge).translated(0, down ? 2.f : 0.f);
  g.setColour(t.keyEdge); g.fillRoundedRectangle(r.withTrimmedTop(edge), 9);
  g.setColour(grab ? colour : active_ ? t.keyHi : t.key); g.fillRoundedRectangle(face, 9);
  g.setColour(grab ? colour : active_ ? t.text : t.keyLine); g.drawRoundedRectangle(face.reduced(0.5f), 9, active_ && !grab ? 2.f : 1.f);
  const Colour ink = grab ? DARK : active_ ? Colours::white : t.text, dim = grab ? DARK : t.print;
  auto in = face.reduced(8, face.getHeight() < 66 ? 4.f : 6.f);
  auto tip = [&](float x, float y, float dx, float dy){ Path p; p.startNewSubPath(x - (dx != 0 ? dx : 4.f), y - (dy != 0 ? dy : 4.f)); p.lineTo(x, y); p.lineTo(x - (dx != 0 ? dx : -4.f), y - (dy != 0 ? dy : -4.f)); g.strokePath(p, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded)); };
  g.setColour(dim.withMultipliedAlpha(grab ? 1.f : 0.75f));
  if (opens){ tip(face.getCentreX(), face.getY() + 3.5f, 0, -2.6f); in.removeFromTop(face.getHeight() < 66 ? 3.f : 2.f); }   // it opens upwards
  g.setColour(ink); g.setFont(t.ui(12, 800)); spaced(g, name.toUpperCase(), in.removeFromTop(14), Justification::centred, 1.2f);
  /* the value along its foot; a new one comes up from below as the old one goes, as CardMenu's do */
  auto vr = in.removeFromBottom(15);
  g.setFont(t.mono(12, 500));
  const float q = rolled_ >= 0 ? (float)jlimit(0.0, 1.0, (nowMs() - rolled_) / ROLL_MS) : 1.f;
  if (q < 1){
    const float e = easeOut(q); Graphics::ScopedSaveState clip(g); g.reduceClipRegion(vr.expanded(0, 1).toNearestInt());
    g.setColour(dim.withMultipliedAlpha(1 - e)); g.drawFittedText(was_, vr.translated(0, -10 * e).toNearestInt(), Justification::centred, 1, 0.75f);
    g.setColour(dim.withMultipliedAlpha(e)); g.drawFittedText(value_, vr.translated(0, 10 * (1 - e)).toNearestInt(), Justification::centred, 1, 0.75f);
  } else { g.setColour(dim); g.drawFittedText(value_, vr.toNearestInt(), Justification::centred, 1, 0.75f); }
  if (slides){   // ... and slides sideways
    const float y = in.getCentreY(); g.setColour(dim.withMultipliedAlpha(grab ? 1.f : 0.75f));
    tip(in.getX() - 3, y, -3, 0); tip(in.getRight() + 3, y, 3, 0); in = in.reduced(6, 0);
  }
  if (picture) picture(g, in.reduced(0, 1), grab ? DARK : colour);
}

}  // namespace eui
