#include "LiveView.h"
#include "Screen.h"
#include "../../ui/Theme.h"
#include "Crash.h"
#include "Phone.h"

using namespace juce;
static const eui::Theme& T(){ return eui::theme(); }
static constexpr int NOTHING = Engine::NOTHING, SILENCE = Engine::SILENCE;

LiveView::LiveView(){
  addAndMakeVisible(blocks_); addAndMakeVisible(over_); for (auto& f : frames_) over_.addChildComponent(f); for (auto& l : lines_) over_.addChildComponent(l); addChildComponent(letter_);
  now_.to.fill(NOTHING); setRepaintsOnMouseActivity(false); App::get().watch(this);
}
LiveView::~LiveView(){ App::get().unwatch(this); }
void LiveView::resized(){ blocks_.setBounds(getLocalBounds()); over_.setBounds(rows().withLeft(LEFT)); slide_ = to_ = jlimit(0.f, over(), to_); down_ = jlimit(0.f, under(), down_); if (parts() && getWidth() != wide_) reveal(now_.home); wide_ = getWidth(); slide_ = to_; redraw(); }   // (BY ITSELF opened or closed: the columns stay)
void LiveView::opened(){ setWho(NOBODY); App::get().refresh(); reveal(now_.home); slide_ = to_; redraw(); }

// ----- where everything is -----
int LiveView::width() const { return jlimit(WIDE, MOST, (getWidth() - LEFT - PLUS - 4) / jmax(1, parts())); }
int LiveView::left(int p) const { return LEFT + p * width() - roundToInt(slide_); }
float LiveView::over() const { const int all = parts() * width(); return LEFT + all + PLUS + 4 <= getWidth() ? 0.f : (float)jmax(0, LEFT + all + PLUS - getWidth()); }   // (the last one can be clear of the +)
int LiveView::rowH() const { return jlimit(LOW, HIGH, (getHeight() - TOP - 6) / jmax(1, rings())); }
Rectangle<int> LiveView::rows() const { return getLocalBounds().withTrimmedTop(TOP).withTrimmedBottom(4); }
float LiveView::under() const { return (float)jmax(0, rowH() * rings() - rows().getHeight()); }
Rectangle<int> LiveView::head(int p) const { return { left(p), 0, width(), TOP }; }
Rectangle<int> LiveView::block(int p, int r) const { const int h = rowH(), y = TOP - roundToInt(down_); return { left(p), y + r * h, width(), h }; }
Rectangle<int> LiveView::name(int r) const { return block(0, r).withX(0).withWidth(LEFT); }
Rectangle<int> LiveView::all() const { return { 0, 0, LEFT, TOP }; }
Rectangle<int> LiveView::plus() const { return { over() > 0 ? getWidth() - PLUS : left(parts()), 0, PLUS, TOP }; }   // after the last one; with more than fit, at the edge, where it stays
int LiveView::column(float x) const { if (x < LEFT) return -1; for (int p = 0; p < parts(); p++) if (const auto h = head(p); x >= (float)h.getX() && x < (float)h.getRight()) return p; return -1; }
int LiveView::row(float y) const { if (y < TOP) return -1; for (int r = 0; r < rings(); r++) if (const auto b = block(0, r); y >= (float)b.getY() && y < (float)b.getBottom()) return r; return -1; }
void LiveView::reveal(int p){
  if (p < 0 || p >= parts()) return; const float x = (float)(p * width()), room = (float)(getWidth() - LEFT - PLUS);
  if (x < to_) to_ = x - 20; else if (x + (float)width() > to_ + room) to_ = x + (float)width() + 20 - room;
  to_ = jlimit(0.f, over(), to_);
}
void LiveView::revealRing(int r){ if (r < 0 || r >= rings()) return; const float y = (float)(r * rowH()), room = (float)rows().getHeight(); if (y < down_) down_ = y; else if (y + (float)rowH() > down_ + room) down_ = y + (float)rowH() - room; down_ = jlimit(0.f, under(), down_); }
void LiveView::setWho(int w){ if (w >= rings()) w = NOBODY; if (w == who_) return; who_ = w; crash::crumb(w == NOBODY ? String("live: by itself, closed") : "live: by itself, " + (w == ALL ? String("all") : String(w + 1))); if (onWho) onWho(); revealRing(who_); redraw(); }
String LiveView::goes(const euclid::ByItself& s){ if (s.how == euclid::ByItself::HAND) return {}; return (s.how == euclid::ByItself::RANDOM ? "? " : "  ") + String(s.every) + (s.chance < 100 ? " " + String(s.chance) + "%" : String()); }
LiveView::Is LiveView::is(int p, int r) const {
  const auto i = (size_t)r; const bool plays = now_.on[i] == p && !now_.mute[i]; const int to = now_.to[i];
  return plays ? to == NOTHING || to == p ? Plays : Leaves : to == p ? Comes : Rests;
}

// ----- the fingers -----
// first: where it came down. After that it's launched, or silenced, whatever it comes to, and nothing's taken back
void LiveView::touch(Finger& f, Point<float> p, bool first){
  const int c = column(p.x), r = row(p.y); if (c < 0 || r < 0 || r >= euclid::MAX_RINGS || (!first && c == f.part && r == f.ring)) return;
  f.part = c; f.ring = r; const Is s = is(c, r); auto& A = App::get(); int what = c;
  if (first){
    crash::crumb("live: ring " + String(r + 1) + ", block " + blocks::letter(c)); f.what = s == Plays ? Finger::Hush : Finger::Launch;
    if (s == Plays) what = SILENCE; else if (s == Leaves && A.view.wants[(size_t)r] == SILENCE) what = SILENCE;   // (it was to go silent: never mind. As a block that's waited for, asked for again)
  } else if (f.what == Finger::Hush){ if (s != Plays) return; what = SILENCE; } else if (s == Plays || s == Comes) return;
  A.launch(r, what); phone::tick();
}
void LiveView::down(int i, Point<float> p){
  if (!isPositiveAndBelow(i, (int)fingers_.size())) return;
  auto& f = fingers_[(size_t)i]; f = {}; f.from = f.last = p; const bool sliding = [&]{ for (auto& o : fingers_) if (o.what == Finger::Slide) return true; return false; }();
  if (p.y < TOP){
    if (plus().toFloat().contains(p)) f.what = Finger::Add; else if (p.x < LEFT) f.what = Finger::All; else { f.part = column(p.x); f.what = f.part >= 0 ? Finger::Letter : sliding ? Finger::None : Finger::Slide; f.at0 = slide_; to_ = slide_; }
    blocks_.repaint(0, 0, getWidth(), TOP); return;
  }
  if (p.x < LEFT){ f.what = Finger::Names; f.ring = row(p.y); f.at0 = down_; return; }
  touch(f, p, true); if (f.what == Finger::None){ f.what = Finger::Slide; f.at0 = slide_; }
}
void LiveView::drag(int i, Point<float> p){
  if (!isPositiveAndBelow(i, (int)fingers_.size())) return; auto& f = fingers_[(size_t)i]; const float dx = p.x - f.from.x, dy = p.y - f.from.y;
  if (f.what == Finger::Launch || f.what == Finger::Hush){ const int n = jmax(1, (int)std::ceil(p.getDistanceFrom(f.last) / 8)); const auto a = f.last; for (int k = 1; k <= n; k++) touch(f, a + (p - a) * ((float)k / (float)n), false); f.last = p; return; }   // (a quick finger skips none)
  if (f.what == Finger::Names){ if (std::abs(dy) > 8) f.ring = -1; const float to = jlimit(0.f, under(), f.at0 - dy); if (f.ring < 0 && to != down_){ down_ = to; redraw(); } return; }
  if (f.what == Finger::Letter && std::abs(dx) > 8){ f.what = Finger::Slide; f.part = -1; }
  if (f.what == Finger::Slide){ const float to = jlimit(0.f, over(), f.at0 - dx); if (to != slide_){ slide_ = to_ = to; redraw(); } }
}
void LiveView::up(int i, Point<float> p){
  if (!isPositiveAndBelow(i, (int)fingers_.size())) return; const Finger f = fingers_[(size_t)i]; fingers_[(size_t)i] = {};
  if (p.y < TOP || f.what == Finger::Letter || f.what == Finger::Add) blocks_.repaint(0, 0, getWidth(), TOP);
  if (f.what == Finger::Letter && column(p.x) == f.part && p.y < TOP + 12){ crash::crumb("live: part " + blocks::letter(f.part)); App::get().goPart(f.part); phone::tick(); }
  if (f.what == Finger::All && all().toFloat().contains(p)){ phone::tick(); setWho(who_ == ALL ? NOBODY : ALL); }
  if (f.what == Finger::Names && f.ring >= 0 && row(p.y) == f.ring && p.x < LEFT + 12){ phone::tick(); setWho(who_ == f.ring ? NOBODY : f.ring); }
  if (f.what == Finger::Add && plus().toFloat().expanded(6).contains(p)){ crash::crumb("live: + part"); const String s = plusPart(); if (onSay) onSay(s); App::get().refresh(); reveal(now_.home); phone::tick(); }
}
void LiveView::touchesLost(){ for (auto& f : fingers_) f = {}; blocks_.repaint(); }

// ----- what's shown -----
void LiveView::pull(const Engine& E, const Sound& S){
  if (!isVisible()) return;
  const int np = jmax(1, E.parts()), nr = jmin((int)E.rings.size(), (int)euclid::MAX_RINGS); auto& N = now_; N.home = E.part(); N.next = E.pendingPart;
  N.parts.resize((size_t)np); N.mutes.resize((size_t)np); N.names.resize((size_t)nr);
  read_.resize((size_t)np); for (int p = 0; p < np; p++){ N.parts[(size_t)p] = blocks::of(E, p, read_[(size_t)p]); N.mutes[(size_t)p] = E.partMutes(p); }
  for (int r = 0; r < nr; r++){
    const auto i = (size_t)r; const auto& t = E.rings[i]; N.names[i] = App::ringName(r, t, S); N.on[i] = E.ringPart(r); N.self[i] = E.self[i]; N.mute[i] = t.mute; N.hushed[i] = !t.mute && E.hushed(t);
    int to = E.waitsFor(r); if (to == NOTHING && N.next >= 0){ to = (N.mutes[(size_t)jlimit(0, np - 1, N.next)] >> r) & 1u ? SILENCE : N.next; if (t.mute ? to == SILENCE : to == N.on[i]) to = NOTHING; }   // (the whole part comes: each ring to its block there)
    N.to[i] = to;
  }
}
void LiveView::tick(){
  auto& A = App::get(); if (const uint32 of = A.loads(); of != of_){ of_ = of; slide_ = to_ = down_ = 0; if (isVisible()) redraw(); }
  if (who_ >= rings() && isVisible()) setWho(NOBODY);   // (that ring's gone)
  if (!isVisible()) return;
  const uint32 clock = Time::getMillisecondCounter(); for (int r = 0; r < rings(); r++) if (now_.to[(size_t)r] != shown_.to[(size_t)r]) since_[(size_t)r] = clock; if (now_.next != shown_.next) since_[euclid::MAX_RINGS] = clock;
  const auto &a = now_, &b = shown_; const bool move = to_ != slide_ && !touched();
  if (move){ to_ = jlimit(0.f, over(), to_); slide_ += (to_ - slide_) * 0.5f; if (std::abs(to_ - slide_) < 1) slide_ = to_; }
  if (move || a.parts.size() != b.parts.size() || a.names != b.names){ if (a.parts.size() != b.parts.size() || a.names.size() != b.names.size()){ slide_ = jlimit(0.f, over(), slide_); down_ = jlimit(0.f, under(), down_); } redraw(); }
  else {   // only what changed is drawn again
    bool head = a.home != b.home || a.next != b.next;
    for (int r = 0; r < rings(); r++){ const auto i = (size_t)r; const bool other = a.on[i] != b.on[i] || a.to[i] != b.to[i] || a.mute[i] != b.mute[i] || a.hushed[i] != b.hushed[i]; head = head || other; if (!(a.self[i] == b.self[i])){ blocks_.repaint(name(r).getIntersection(rows())); blocks_.repaint(all()); }
      for (int p = 0; p < parts(); p++) if (other || !(a.parts[(size_t)p][i] == b.parts[(size_t)p][i])){ drawn++; blocks_.repaint(block(p, r).getIntersection(rows())); } }
    if (head) blocks_.repaint(0, 0, getWidth(), TOP);
  }
  shown_ = now_;
  // over the picture: where each ring is, and what waits (a white line round it that comes and goes, slowly)
  euclid::LiveState st; const bool plays = A.view.playing && A.live.read(st); const double now = plays ? euclid::LiveBus::wallNow() - st.wall : 0; const auto o = over_.getPosition(); auto lit = [&](int k){ return ((clock - since_[(size_t)k]) / 450) % 2 == 0; };
  for (int r = 0; r < euclid::MAX_RINGS; r++){
    const auto i = (size_t)r; const bool here = r < rings(); float x = -1; const int p = here ? jlimit(0, parts() - 1, now_.on[i]) : 0;
    if (here && plays && !now_.mute[i]){ const auto& q = now_.parts[(size_t)p][i]; const auto& L = st.rings[jlimit(0, euclid::MAX_RINGS - 1, q.by)]; float f; const int at = L.stepAt(now, f); if (at >= 0 && L.n > 0){ double u = ((double)at + (L.dir == (int)euclid::Dir::Rev ? 1 - f : f)) / L.n; if (q.back) u = 1 - u; x = blocks::along(block(p, r).toFloat().reduced(2), u) - (float)o.x; } }
    lines_[i].put(x, here ? block(p, r).reduced(2) - o : Rectangle<int>());
    const int to = here ? now_.to[i] : NOTHING; const bool waits = to != NOTHING; if (waits) if (const auto k = block(to == SILENCE ? p : to, r) - o; frames_[i].getBounds() != k) frames_[i].setBounds(k); frames_[i].setVisible(waits && lit(r));
  }
  if (now_.next >= 0) letter_.setBounds(head(now_.next).withTrimmedTop(3).withTrimmedBottom(3)); letter_.setVisible(now_.next >= 0 && lit(euclid::MAX_RINGS) && head(now_.next).getX() >= LEFT - 4 && head(now_.next).getRight() <= (over() > 0 ? getWidth() - PLUS + 4 : getWidth()));
}
void LiveView::Line::put(float x, Rectangle<int> b){ if (x >= 0) x = std::round(x * 2) / 2; if (x == at && (x < 0 || (getY() == b.getY() + 3))) return; at = x; setVisible(x >= 0); if (x >= 0) setBounds((int)std::floor(x) - 2, b.getY() + 3, 5, b.getHeight() - 6); repaint(); }
void LiveView::Line::paint(Graphics& g){ g.setColour(Colours::white); g.fillRect(Rectangle<float>(at - 1.f - (float)getX(), 0, 2, (float)getHeight())); }
void LiveView::Frame::paint(Graphics& g){ g.setColour(Colours::white); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(2.f), 7, 2.5f); }

void LiveView::draw(Graphics& g){
  const auto& t = T(); const int W = getWidth(), np = parts(), nr = rings(); if (!np || !nr) return;
  g.setColour(t.screen); g.fillRoundedRectangle(getLocalBounds().toFloat(), 10); const auto clip = g.getClipBounds(); const bool more = over() > 0;
  if (clip.getY() < TOP){
    Graphics::ScopedSaveState s(g); g.reduceClipRegion(getLocalBounds().withLeft(LEFT - 2).withRight(more ? W - PLUS : W));
    for (int p = 0; p < np; p++){
      const auto h = head(p); if (h.getX() > W || h.getRight() < LEFT) continue; const bool home = p == now_.home; bool down = false; for (auto& f : fingers_) down = down || (f.what == Finger::Letter && f.part == p);
      const auto f = h.toFloat().withTrimmedTop(6).withTrimmedBottom(6).reduced(3, 0).translated(0, down ? 1.5f : 0.f); g.setColour(home ? t.text : t.key); g.fillRoundedRectangle(f, 8);
      g.setColour(home ? t.body : t.text); g.setFont(t.ui(16, 800)); g.drawText(blocks::letter(p), f.withTrimmedBottom(11), Justification::centred, false);
      std::vector<int> on; for (int r = 0; r < nr; r++) if (now_.on[(size_t)r] == p && !now_.mute[(size_t)r]) on.push_back(r);   // a dot for each ring that plays it
      const float z = jmin(5.f, (f.getWidth() - 8) / (float)jmax(1, (int)on.size()) - 1.5f), step = z + jmin(3.f, 1.5f + (f.getWidth() - 8 - (z + 1.5f) * (float)on.size()) / 8.f); float x = f.getCentreX() - step * (float)on.size() / 2 + (step - z) / 2;
      for (int r : on){ g.setColour(home ? t.ring(r).darker(0.25f) : t.ring(r)); g.fillEllipse(x, f.getBottom() - 11, z, z); x += step; }
    }
  }
  // how it goes by itself: an arrow for NEXT, ? for RANDOM, every so many bars, and how often it does
  auto itself = [&](const euclid::ByItself& s, Rectangle<float> at, Colour ink){ const Font f = t.mono(12, 600); g.setFont(f); g.setColour(ink); g.drawText(goes(s), at, Justification::centredLeft, false); if (s.how == euclid::ByItself::NEXT){ const float x = at.getX(), y = at.getCentreY(); Path a; a.startNewSubPath(x, y); a.lineTo(x + 8, y); a.startNewSubPath(x + 5, y - 3.2f); a.lineTo(x + 8.4f, y); a.lineTo(x + 5, y + 3.2f); g.strokePath(a, PathStrokeType(1.6f)); } };
  if (clip.getY() < TOP && clip.getX() < LEFT){   // ALL
    bool down = false; for (auto& f : fingers_) down = down || f.what == Finger::All; const auto k = all().toFloat().withTrimmedTop(6).withTrimmedBottom(6).withTrimmedRight(4); if (who_ == ALL || down){ g.setColour(who_ == ALL ? t.keyHi : t.key); g.fillRoundedRectangle(k, 8); }
    bool same = true; for (int r = 1; r < nr; r++) same = same && now_.self[(size_t)r] == now_.self[0]; const bool goes = same && now_.self[0].how != euclid::ByItself::HAND; auto in = k.withTrimmedLeft(10); g.setColour(who_ == ALL ? Colours::white : t.text); g.setFont(t.ui(12, 800)); g.drawText("ALL", goes ? in.removeFromTop(in.getHeight() / 2 + 2).withTrimmedTop(4) : in, Justification::centredLeft, false); if (goes) itself(now_.self[0], in.withTrimmedBottom(5), t.quiet);
  }
  if (clip.getY() < TOP){   // +
    const bool can = np < euclid::PARTS_MAX; bool down = false; for (auto& f : fingers_) down = down || f.what == Finger::Add; const auto f = plus().toFloat().withTrimmedTop(6).withTrimmedBottom(6).reduced(3, 0); Path o, d; o.addRoundedRectangle(f, 8); const float dash[2] = { 5, 4 }; PathStrokeType(1.5f).createDashedStroke(d, o, dash, 2);
    if (down){ g.setColour(t.key); g.fillPath(o); } g.setColour(t.quiet.withMultipliedAlpha(can ? 1.f : 0.4f)); g.fillPath(d); g.setColour(t.text.withMultipliedAlpha(can ? 1.f : 0.4f)); g.fillRect(Rectangle<float>(13, 2.2f).withCentre(f.getCentre())); g.fillRect(Rectangle<float>(2.2f, 13).withCentre(f.getCentre()));
    if (more) for (const bool lt : { true, false }) if (lt ? slide_ > 1 : slide_ < over() - 1){ const auto e = (lt ? Rectangle<int>(LEFT, 0, 12, TOP) : Rectangle<int>(W - PLUS - 12, 0, 12, TOP)).toFloat(); g.setGradientFill(ColourGradient(t.screen, lt ? e.getX() : e.getRight(), 0, t.screen.withAlpha(0.f), lt ? e.getRight() : e.getX(), 0, false)); g.fillRect(e); }   // more that way
  }
  if (clip.getBottom() <= TOP) return;
  g.reduceClipRegion(rows());
  {
    Graphics::ScopedSaveState s(g); g.reduceClipRegion(getLocalBounds().withLeft(LEFT - 2)); const auto in = g.getClipBounds();
    for (int p = 0; p < np; p++) for (int r = 0; r < nr; r++){
      const auto k = block(p, r); if (!k.intersects(in)) continue; const auto b = k.toFloat().reduced(2); const auto& q = now_.parts[(size_t)p][(size_t)r]; const Colour c = t.ring(r); const Is s1 = is(p, r); const bool on = s1 == Plays || s1 == Leaves;
      if (on){ const float half = s1 == Leaves || now_.hushed[(size_t)r] ? 0.5f : 1.f; g.setColour(Colour(0xff101114)); g.fillRoundedRectangle(b, 7); g.setColour(c.withAlpha((q.plays ? 0.92f : 0.18f) * half)); g.fillRoundedRectangle(b, 7); g.setColour(Colours::black.withAlpha(0.42f)); }
      else { g.setColour(Colour(0xff101114)); g.fillRoundedRectangle(b, 7); g.setColour(c.withAlpha(0.35f)); g.drawRoundedRectangle(b.reduced(0.5f), 7, 1); g.setColour(c.withAlpha(0.6f)); }
      if (q.hits) g.fillRectList(blocks::list(blocks::marks(q, b)));
      blocks::drawMoves(g, q, b, on ? Colours::black.withAlpha(0.8f) : c.withAlpha(0.8f));
    }
  }
  if (clip.getX() < LEFT) for (int r = 0; r < nr; r++){   // the names: one line, a little narrower; longer: two
    const auto b = name(r); const String s = now_.names[(size_t)r].toUpperCase(); const auto& by = now_.self[(size_t)r]; const bool goes = by.how != euclid::ByItself::HAND; if (who_ == r){ g.setColour(t.keyHi); g.fillRoundedRectangle(b.toFloat().withTrimmedRight(4).reduced(0, 2), 8); } const Font f = t.ui(12, 800); const float k = (float)(LEFT - 14) / jmax(1.f, GlyphArrangement::getStringWidth(f, s)); g.setColour(t.ring(r)); g.setFont(f); const bool two = k < 0.85f; auto at = b.toFloat().withTrimmedLeft(10); if (goes){ at = at.withSizeKeepingCentre(at.getWidth(), two ? 42.f : 28.f); itself(by, at.removeFromBottom(14), t.text); g.setColour(t.ring(r)); g.setFont(f); }
    if (two){ drawName(g, s, at.withWidth(LEFT - 14)); continue; } if (k < 1) g.setFont(f.withHorizontalScale(k)); g.drawText(s, at, Justification::centredLeft, false); }
  if (under() > 0) for (const bool up : { true, false }) if (up ? down_ > 1 : down_ < under() - 1){   // more rings that way
    const auto e = (up ? rows().withHeight(12) : rows().withTop(rows().getBottom() - 12)).toFloat(); g.setGradientFill(ColourGradient(t.screen, 0, up ? e.getY() : e.getBottom(), t.screen.withAlpha(0.f), 0, up ? e.getBottom() : e.getY(), false)); g.fillRect(e); }
}

// ----- what it does -----
String plusPart(){
  auto& A = App::get(); const auto v = A.view; if (v.parts >= euclid::PARTS_MAX) return "Sixteen parts is the most";
  uint32_t on = 0; for (size_t r = 0; r < v.rings.size() && r < v.on.size(); r++) if (!v.rings[r].mute) on |= 1u << v.on[r];
  const String was = blocks::letter(v.part); const int n = A.newPart(); if (n < 0) return {}; const String now = blocks::letter(n);
  if (!v.mixed) return "You're in " + now + " now, a copy of " + was + ". " + was + " stays as it was";
  return on & (on - 1) ? "This mix of " + blocks::letters(on) + " is part " + now + " now" : "What plays is part " + now + " now. " + was + " stays as it was";
}
void keepWhatIPlayed(SongView& song, std::function<void()> then){
  auto& A = App::get(); crash::crumb("song: keep what was played"); const int n = A.view.playedBars; const bool playing = A.playing();
  if (n < 2 || !A.keepPlayed()){ song.say("Play a few bars first: tap blocks, change parts, hold FILL"); return; }
  if (playing) A.playPiece(true, 0);                 // heard at once, from the start
  if (then) then(); song.pick(0); song.opened(); song.follow = true; phone::tick(); const int kept = A.view.pieceBars;
  song.say(kept < n ? "The last " + String(kept) + " bars: a song has room for sixty-four sections. Undo takes it back" : String(kept) + " bars, just as you played them. Undo takes it back");
}

// ----- the panel -----
LiveKeys::LiveKeys(LiveView& v) : view_(v){
  auto one = [&v](const Engine& E, auto of){ const int w = v.who(), n = jmin((int)E.rings.size(), (int)euclid::MAX_RINGS); if (w >= n || w < LiveView::ALL) return -1; const int x = of(E.self[(size_t)jmax(0, w)]); if (w == LiveView::ALL) for (int r = 1; r < n; r++) if (of(E.self[(size_t)r]) != x) return -1; return x; };   // (of all of them, and they differ: -1)
  auto each = [&v](Engine& E, auto set){ const int w = v.who(), n = jmin((int)E.rings.size(), (int)euclid::MAX_RINGS); for (int r = 0; r < n; r++) if (w == r || w == LiveView::ALL){ auto s = E.self[(size_t)r]; set(s); E.setSelf(r, s); } };
  how = std::make_unique<rows::SegRow>("All", StringArray{ "BY HAND", "NEXT", "RANDOM" }, [one](const Engine& E, const Sound&){ return one(E, [](const euclid::ByItself& s){ return s.how; }); }, [each](Engine& E, Sound&, int k){ each(E, [k](euclid::ByItself& s){ s.how = k; }); });
  every = std::make_unique<rows::SegRow>("Every", StringArray{ "1 BAR", "2", "4", "8" }, [one](const Engine& E, const Sound&){ return one(E, [](const euclid::ByItself& s){ return s.every >= 8 ? 3 : s.every >= 4 ? 2 : s.every >= 2 ? 1 : 0; }); }, [each](Engine& E, Sound&, int k){ each(E, [k](euclid::ByItself& s){ s.every = 1 << k; }); });
  Param c; c.label = "Chance"; c.lo = 10; c.hi = 100; c.step = 10; c.fmt = [](double x){ return x < 0 ? String("-") : String((int)std::lround(x)) + "%"; }; c.get = [one](const Engine& E, const Sound&){ return (double)one(E, [](const euclid::ByItself& s){ return s.chance; }); }; c.set = [each](Engine& E, Sound&, double x){ each(E, [x](euclid::ByItself& s){ s.chance = (int)std::lround(x); }); };
  chance = std::make_unique<rows::NumRow>(c); chance->by = [](double x, int d){ return x < 0 ? d < 0 ? 50.0 : 100.0 : x + 10 * d; };   // (they differ: from here)
  for (auto* q : std::initializer_list<Component*>{ how.get(), every.get(), chance.get() }) addChildComponent(q);
  auto make = [this](std::unique_ptr<HwKey>& q, const char* s, HwKey::Kind k){ q = std::make_unique<HwKey>(s, k); q->fontSize = 13; q->centred = true; addAndMakeVisible(*q); };
  make(fill, "FILL", HwKey::Pad); make(dice, "SCATTER", HwKey::Key); make(home, "TOGETHER A", HwKey::Key); make(keep, "CAPTURE WHAT I PLAYED", HwKey::Key);
  dice->onClick = [this]{ auto& A = App::get(); if (A.view.parts < 2){ if (view_.onSay) view_.onSay("There's only part A so far. + adds one"); return; } crash::crumb("live: dice"); A.dice(); };
  home->onClick = []{ crash::crumb("live: together"); App::get().together(); };
  fill->onDown = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = true; }, false, false); }; fill->onUp = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = false; }, false, false); };
  when.label = "ON THE"; when.labelW = 56; when.onPick = [this](int k){ App::get().setLaunchOn(k); when.setLit(k); }; when.setLit(App::get().launchOn());
  App::get().watch(this);
}
LiveKeys::~LiveKeys(){ App::get().unwatch(this); }
void LiveKeys::resized(){
  auto r = getLocalBounds(); const int n = rows(), g = jlimit(4, 8, (r.getHeight() - n * 44) / (n - 1)), h = jmin(n > 2 ? 60 : 96, (r.getHeight() - (n - 1) * g) / n), w = r.getWidth(); auto line = [&]{ auto q = r.removeFromBottom(h); r.removeFromBottom(g); return q; };
  keep->setBounds(line()); auto q = line(); fill->setBounds(q.removeFromLeft((w - 12) * 3 / 10)); q.removeFromLeft(6); dice->setBounds(q.removeFromLeft((w - 12) * 3 / 10)); q.removeFromLeft(6); home->setBounds(q);
  for (auto* c : std::initializer_list<Component*>{ chance.get(), every.get(), how.get() }){ c->setVisible(n > 2); if (n > 2) c->setBounds(line()); }
}
void LiveKeys::tick(){
  if (!isVisible()) return; const auto& v = App::get().view;
  fill->setActive(v.fill); dice->setAlpha(v.parts > 1 ? 1.f : 0.45f); if (const String s = "TOGETHER " + blocks::letter(v.part); s != home->text){ home->text = s; home->repaint(); }
  if (const int w = view_.who(); w != LiveView::NOBODY){ how->rename(w < 0 ? String("All") : isPositiveAndBelow(w, (int)v.rings.size()) ? v.rings[(size_t)w].name : String(), w < 0 ? T().text : T().ring(w)); const float on = how->value() == 0 ? 0.45f : 1.f; every->setAlpha(on); chance->setAlpha(on); }   // (by hand: they say nothing)
  keep->setAlpha(v.playedBars >= 2 ? 1.f : 0.45f);
}
