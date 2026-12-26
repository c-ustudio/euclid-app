#include "PartStrip.h"
#include "LiveView.h"
#include "Widgets.h"
#include "../../ui/Theme.h"
#include "Crash.h"
#include "Phone.h"

using namespace juce;
static const eui::Theme& T(){ return eui::theme(); }
static String name(int part){ return String::charToString((juce_wchar)('A' + part)); }
static const char* const TOOL[PartStrip::TOOLS] = { "AS IT WAS", "COPY", "DELETE", "DONE" };

PartStrip::PartStrip(){ App::get().watch(this); setRepaintsOnMouseActivity(false); setViewportIgnoreDragFlag(true); }   // (on a page that scrolls, a finger on it is its own)
PartStrip::~PartStrip(){ App::get().unwatch(this); }

// ----- where everything is -----
Rectangle<int> PartStrip::lamp() const { return { 0, 0, picks_ ? 0 : 74, getHeight() }; }
Rectangle<int> PartStrip::row() const { auto r = getLocalBounds().withWidth(w()).withTrimmedLeft(x0()); return over() > 0 ? r.withTrimmedRight(H + GAP) : r; }
float PartStrip::over() const { const int w = this->w() - x0(), need = parts_ * (LETTER + GAP); return need + H <= w ? 0.f : (float)jmax(0, need - GAP - (w - H - GAP)); }
Rectangle<int> PartStrip::letter(int k) const { return { x0() + k * (LETTER + GAP) - roundToInt(slide_), 0, LETTER, getHeight() }; }
Rectangle<int> PartStrip::plus() const { return over() > 0 ? getLocalBounds().withWidth(w()).removeFromRight(H) : letter(parts_).withWidth(H); }   // after the last one; with more than fit, at the edge, where it stays
Rectangle<int> PartStrip::tool(int k) const { const int x0 = 26, w = getWidth() - x0; const int a = x0 + k * (w + GAP) / TOOLS; return { a, 0, x0 + (k + 1) * (w + GAP) / TOOLS - GAP - a, getHeight() }; }
PartStrip::Hit PartStrip::at(Point<int> p) const {
  if (held_ >= 0){ for (int k = 0; k < TOOLS; k++) if (tool(k).expanded(GAP / 2, 6).contains(p)) return { Hit::Key, k }; return {}; }
  if (whose() && done().expanded(GAP / 2, 6).contains(p)) return { Hit::Done, 0 };
  if (!picks_ && lamp().expanded(GAP / 2, 6).contains(p)) return { Hit::Lamp, 0 };
  if (plus().expanded(GAP / 2, 6).contains(p)) return { Hit::Plus, 0 };
  if (row().expanded(GAP / 2, 6).contains(p)) for (int k = 0; k < parts_; k++) if (letter(k).expanded(GAP / 2, 6).contains(p)) return { Hit::Letter, k };
  return {};
}
void PartStrip::follow(){
  const int k = jmax(0, next_ >= 0 && !picks_ ? next_ : lit_); const float w = (float)row().getWidth(), x = (float)(k * (LETTER + GAP)), room = LETTER * 0.6f;   // (and a bit of the one beside it, so you see there's more)
  if (over() <= 0){ to_ = 0; return; }
  if (x - room < to_) to_ = x - room; else if (x + LETTER + room > to_ + w) to_ = x + LETTER + room - w;
  to_ = jlimit(0.f, over(), to_);
}

// ----- a finger -----
void PartStrip::mouseDown(const MouseEvent& e){
  if (finger_ >= 0 && finger_ != e.source.getIndex()) return;   // one at a time
  finger_ = e.source.getIndex(); down_ = at(e.getPosition()); sliding_ = false; slide0_ = slide_; to_ = slide_; repaint();
  if (down_.what == Hit::Letter && !whose()) startTimer(HOLD_MS);
}
void PartStrip::mouseDrag(const MouseEvent& e){
  if (finger_ != e.source.getIndex() || held_ >= 0 || over() <= 0 || down_.what == Hit::Lamp) return;
  if (!sliding_ && std::abs(e.getDistanceFromDragStartX()) > 8 && row().contains(e.getMouseDownPosition())){ sliding_ = true; down_ = {}; stopTimer(); }
  if (sliding_){ slide_ = to_ = jlimit(0.f, over(), slide0_ - (float)e.getDistanceFromDragStartX()); repaint(); }
}
void PartStrip::mouseUp(const MouseEvent& e){
  if (finger_ != e.source.getIndex()) return;
  const Hit h = down_; const bool slid = sliding_; touchesLost();
  if (!slid && h.what != Hit::None && at(e.getPosition()) == h) act(h);
}
void PartStrip::timerCallback(){ stopTimer(); if (down_.what == Hit::Letter && !sliding_){ const int k = down_.k; down_ = {}; phone::tick(); hold(k); } }
void PartStrip::hold(int k){ if (k < 0 || k >= parts_) return; crash::crumb("part " + name(k) + " held"); held_ = k; App::get().read([this](const Engine& E, const Sound& S){ pull(E, S); }); tick(); repaint(); }
void PartStrip::act(Hit h){
  auto& A = App::get(); auto say = [this](const String& s){ if (onSay) onSay(s); };
  if (h.what == Hit::Lamp){
    crash::crumb("the song's lamp"); const bool on = !A.view.pieceOn; A.playPiece(on, section ? section() : 0);
    if (on && A.view.sections < 2) say("The song is only " + name(lit_) + " so far. + adds a part");
  }
  if (h.what == Hit::Letter){ crash::crumb("part " + name(h.k)); if (picks_){ if (onPick) onPick(h.k); } else A.goPart(h.k); }
  if (h.what == Hit::Done){ crash::crumb("a block's letters: done"); if (onDone) onDone(); return; }
  if (h.what == Hit::Plus && whose()){ crash::crumb("a block: ?"); if (onPick) onPick(ANY); A.refresh(); return; }
  if (h.what == Hit::Plus){
    crash::crumb("+ part"); if (parts_ >= euclid::PARTS_MAX){ say("Sixteen parts is the most"); return; }
    if (picks_){ if (onPick) onPick(-1); }
    else say(plusPart());
  }
  if (h.what == Hit::Key){
    const int p = held_; crash::crumb(String(TOOL[h.k]) + " " + name(p));
    if (h.k == Back){ if (!changed_) return; A.partBack(p); say(name(p) + " is as it was"); }
    if (h.k == Copy){ if (parts_ >= euclid::PARTS_MAX){ say("Sixteen parts is the most"); return; } if (const int n = A.copyPart(p); n >= 0) say(name(n) + " is a copy of " + name(p)); }
    if (h.k == Delete){ if (parts_ < 2) return; if (A.deletePart(p)) say(name(p) + " is gone. Undo brings it back"); }
    shut();
  }
  A.refresh();                                       // (seen at once, not at the next tick)
}

// ----- what's shown -----
void PartStrip::pull(const Engine& E, const Sound&){
  if (picks_){ const int s = section ? section() : 0; plays_ = isPositiveAndBelow(s, (int)E.piece.rows.size()) ? E.piece.rows[(size_t)s].p : 0; }
  if (held_ >= 0) differs_ = E.partChanged(held_);
}
void PartStrip::tick(){
  const View& v = App::get().view; if (whose() && ownNow) own_ = ownNow();
  const int n = jmax(1, v.parts), lit = whose() ? own_ : picks_ ? plays_ : v.part, next = picks_ ? -1 : v.pendingPart; const bool lead = v.pieceOn;
  const bool blink = next >= 0 && (Time::getMillisecondCounter() / 250) % 2 != 0; bool changed = held_ >= 0 && differs_, other = n != parts_ || lit != lit_ || next != next_ || lead != lead_;
  parts_ = n; lit_ = lit; next_ = next; lead_ = lead; if (held_ >= n) held_ = -1;
  if (other && finger_ < 0) follow();
  if (std::abs(to_ - slide_) > 0.5f){ slide_ += (to_ - slide_) * 0.45f; if (std::abs(to_ - slide_) <= 0.5f) slide_ = to_; other = true; }
  if (other || blink != phase_ || changed != changed_){ phase_ = blink; changed_ = changed; repaint(); }
}
void PartStrip::paint(Graphics& g){
  const auto& t = T();
  auto key = [&](Rectangle<int> b, const String& s, float size, bool lit, bool under, float alpha = 1.f){   // a key as the others: lit, it's white (as what's chosen in a row of choices)
    auto r = b.toFloat(), face = r.withTrimmedBottom(3).translated(0, under ? 2.f : 0.f);
    g.setColour(t.keyEdge); g.fillRoundedRectangle(r.withTrimmedTop(3), 9); g.setColour(lit ? t.text : t.key); g.fillRoundedRectangle(face, 9); if (!lit){ g.setColour(t.keyLine); g.drawRoundedRectangle(face.reduced(0.5f), 9, 1); }
    g.setColour((lit ? t.body : t.text).withMultipliedAlpha(alpha)); Font f = t.ui(size, 800); const float w = GlyphArrangement::getStringWidth(f, s); g.setFont(w > face.getWidth() - 8 ? f.withHorizontalScale(jmax(0.8f, (face.getWidth() - 8) / w)) : f);
    if (w * 0.8f > face.getWidth() - 8 && s.containsChar(' ')) g.drawFittedText(s, face.toNearestInt().reduced(4, 4), Justification::centred, 2, 1.f); else g.drawText(s, face, Justification::centred, false);
    return face; };
  if (held_ >= 0){
    g.setColour(t.text); g.setFont(t.ui(18, 800)); g.drawText(name(held_), Rectangle<int>(0, 0, 22, getHeight() - 3), Justification::centred, false);
    for (int k = 0; k < TOOLS; k++) key(tool(k), TOOL[k], 12, k == Done, down_ == Hit{ Hit::Key, k }, (k == Back && !changed_) || (k == Delete && parts_ < 2) || (k == Copy && parts_ >= euclid::PARTS_MAX) ? 0.35f : 1.f);
    return;
  }
  if (whose()){ g.setColour(ink_); g.setFont(t.ui(12, 800)); drawName(g, whose_, getLocalBounds().withWidth(NAME_W - 6).withTrimmedBottom(3).toFloat()); key(done(), "DONE", 12, false, down_.what == Hit::Done); }
  if (!picks_){
    const auto f = key(lamp(), {}, 12, false, down_.what == Hit::Lamp); if (lead_){ g.setColour(t.accent); g.drawRoundedRectangle(f.reduced(1), 8.5f, 2); }
    const auto d = Rectangle<float>(8, 8).withCentre({ f.getX() + 14, f.getCentreY() }); if (lead_){ g.setColour(t.accent.withAlpha(0.35f)); g.fillEllipse(d.expanded(3)); } g.setColour(lead_ ? t.accent : Colour(0xff4A4D55)); g.fillEllipse(d);
    g.setColour(lead_ ? Colours::white : t.print); g.setFont(t.mono(12, 600)); g.drawText("SONG", f.withTrimmedLeft(24), Justification::centredLeft, false);
  }
  {
    Graphics::ScopedSaveState s(g); const auto r = row(); g.reduceClipRegion(r.expanded(1, 0));
    for (int k = 0; k < parts_; k++) if (const auto b = letter(k); b.intersects(r)){ const bool next = k == next_; const auto f = key(b, name(k), 16, k == lit_ || (next && phase_), down_ == Hit{ Hit::Letter, k }); if (next){ g.setColour(t.accent); g.drawRoundedRectangle(f.reduced(1), 8.5f, 2); } }
    if (over() > 0) for (const bool left : { true, false }) if (left ? slide_ > 1 : slide_ < over() - 1){   // more that way: they go under the edge
      const auto e = left ? r.withWidth(14) : r.withLeft(r.getRight() - 14); g.setGradientFill(ColourGradient(t.body, (float)(left ? e.getX() : e.getRight()), 0, t.body.withAlpha(0.f), (float)(left ? e.getRight() : e.getX()), 0, false)); g.fillRect(e); }
  }
  if (whose()) key(plus(), "?", 16, own_ == ANY, down_.what == Hit::Plus);
  else {
    const bool can = parts_ < euclid::PARTS_MAX; const auto f = plus().toFloat().withTrimmedBottom(3).reduced(1).translated(0, down_.what == Hit::Plus ? 2.f : 0.f); Path p, d; p.addRoundedRectangle(f, 9); const float dash[2] = { 5, 4 }; PathStrokeType(1.5f).createDashedStroke(d, p, dash, 2);
    if (down_.what == Hit::Plus){ g.setColour(t.key); g.fillPath(p); } g.setColour(t.quiet.withMultipliedAlpha(can ? 1.f : 0.4f)); g.fillPath(d);
    g.setColour(t.text.withMultipliedAlpha(can ? 1.f : 0.4f)); g.fillRect(Rectangle<float>(13, 2.2f).withCentre(f.getCentre())); g.fillRect(Rectangle<float>(2.2f, 13).withCentre(f.getCentre()));
  }
}
