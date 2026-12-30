#include "SongView.h"
#include "LiveView.h"
#include "Screen.h"
#include "../../ui/Theme.h"
#include "Crash.h"
#include "Phone.h"

using namespace juce;
using euclid::Section;
static const eui::Theme& T(){ return eui::theme(); }
static String name(int part){ return blocks::letter(part); }
static bool same(const Section& a, const Section& b){ return a == b; }

bool SongView::Look::same(const Look& o) const {
  if (rows.size() != o.rows.size() || parts != o.parts || mutes != o.mutes || names != o.names || bpm != o.bpm || bars != o.bars || row != o.row || time != o.time || at != o.at || any != o.any) return false;
  for (size_t i = 0; i < rows.size(); i++) if (!::same(rows[i], o.rows[i])) return false;
  return true;
}
SongView::SongView(){ addAndMakeVisible(blocks_); addChildComponent(tops_); addChildComponent(head_); setRepaintsOnMouseActivity(false); App::get().watch(this); }
SongView::~SongView(){ App::get().unwatch(this); }
void SongView::resized(){ layRoads(); blocks_.setBounds(getLocalBounds()); tops_.setBounds(getLocalBounds().withHeight(TOP).withLeft(LEFT - 2)); head_.at = -1; head_.setVisible(false); slide_ = to_ = jlimit(0.f, over(), to_); down_ = jlimit(0.f, under(), down_); if (sections()) reveal(picked); slide_ = to_; redraw(); }
void SongView::opened(){
  auto& A = App::get(); aim_ = -1; own(-1, -1); follow = true; if (A.view.pieceRow >= 0) picked = A.view.pieceRow;
  A.refresh(); reveal(picked); slide_ = to_; redraw();
}
void SongView::pick(int s){ follow = false; const int n = jlimit(0, jmax(0, sections() - 1), s); if (n != picked){ picked = n; redraw(); } if (ownS_ >= 0 && ownS_ != picked) own(-1, -1); reveal(picked); }

// ----- where everything is -----
float SongView::px() const {
  if (held_ > 0) return held_;                       // (an edge in hand: it stays under the finger)
  int all = 0; for (auto& w : now_.rows) all += w.b; return jlimit(4.5f, 22.f, (float)(getWidth() - LEFT - 58) / (float)jmax(1, all));
}
int SongView::width(int s) const { return jmax(WIDE, roundToInt((float)now_.rows[(size_t)s].b * px())); }
int SongView::left(int s) const { int x = LEFT - roundToInt(slide_); for (int k = 0; k < s; k++) x += width(k); return x; }
float SongView::over() const { int w = 0; for (int s = 0; s < sections(); s++) w += width(s); return (float)jmax(0, LEFT + w + 54 - getWidth()); }
int SongView::rowH() const { const int n = jmax(1, (int)now_.names.size()); return jlimit(LOW, HIGH, (getHeight() - top() - 6) / n); }
Rectangle<int> SongView::rows() const { return getLocalBounds().withTrimmedTop(top()).withTrimmedBottom(4); }
float SongView::under() const { return (float)jmax(0, rowH() * (int)now_.names.size() - rows().getHeight()); }
Rectangle<int> SongView::head(int s) const { return { left(s), 0, width(s), TOP }; }
Rectangle<int> SongView::block(int s, int r) const {
  const int h = rowH(), n = (int)now_.names.size(), y = top() + jmax(0, (rows().getHeight() - h * n) / 2) - roundToInt(down_); return { left(s), y + r * h, width(s), h };
}
Rectangle<int> SongView::plus() const { const int n = sections(); return { n ? left(n - 1) + width(n - 1) : LEFT, 0, 50, TOP }; }
std::vector<Rectangle<float>> SongView::marks(int s, int r) const {
  if (s < 0 || s >= sections() || r < 0 || r >= euclid::MAX_RINGS) return {};
  return blocks::marks(what(s, r), block(s, r).toFloat().reduced(2));
}
int SongView::column(float x) const { if (x >= LEFT) for (int s = 0; s < sections(); s++) if (const auto h = head(s); x >= (float)h.getX() && x < (float)h.getRight()) return s; return -1; }
int SongView::row(float y) const { if (y < (float)top()) return -1; for (int r = 0; r < (int)now_.names.size(); r++) if (const auto b = block(0, r); y >= (float)b.getY() && y < (float)b.getBottom()) return r; return -1; }
void SongView::reveal(int s){
  if (s < 0 || s >= sections()) return;
  const float x = (float)(left(s) - LEFT) + slide_, w = (float)jmin(width(s), getWidth() - LEFT - 60), room = (float)(getWidth() - LEFT);
  if (x < to_) to_ = x - 20; else if (x + w > to_ + room - 24) to_ = x + w + 24 - room;
  to_ = jlimit(0.f, over(), to_);
}

// ----- where a section goes -----
// In lanes under the headers: the short lines nearest to them, two never in one lane over the same section, and more than four deep a mark says where it goes.
// A mark is under the lines that end or begin at its section
void SongView::layRoads(){
  if (laid_ == now_.rows) return; laid_ = now_.rows; roads_.clear(); lanes_ = 0; const int n = sections();
  for (int s = 0; s < n; s++) if (const auto& w = now_.rows[(size_t)s]; w.road()){ Road q; q.from = s; q.then = w.then; q.chance = w.chance; q.to = w.then == Section::GO_TO && w.to < n ? w.to : -1; if (w.then == Section::GO_TO && q.to < 0) continue; if (q.to == s){ q.then = Section::STAY; q.to = -1; } q.line = q.to >= 0; roads_.push_back(q); }
  std::vector<Road*> by; for (auto& q : roads_) if (q.line) by.push_back(&q); auto far = [](const Road* q){ return std::abs(q->to - q->from); }; std::stable_sort(by.begin(), by.end(), [&](auto* a, auto* b){ return far(a) < far(b); });
  auto covers = [](const Road& q, int s){ return s >= jmin(q.from, q.to) && s <= jmax(q.from, q.to); }; std::vector<const Road*> lines;
  for (auto* q : by){ int lane = -1; for (int l = 0; l < LANES && lane < 0; l++){ bool free = true; for (auto* o : lines) free = free && (o->lane != l || jmax(o->from, o->to) < jmin(q->from, q->to) || jmin(o->from, o->to) > jmax(q->from, q->to)); if (free) lane = l; }
    if (lane < 0){ q->line = false; continue; } q->lane = lane; for (auto* o : lines) if (o->to == q->to) q->in++; lines.push_back(q); }
  for (auto& q : roads_) if (!q.line) for (q.lane = 0; q.lane < LANES; q.lane++){ bool free = true; for (auto* o : lines) free = free && !(o->lane == q.lane && covers(*o, q.from)) && !(o->lane > q.lane && (o->from == q.from || o->to == q.from)); if (free) break; }
  for (auto& q : roads_) lanes_ = jmax(lanes_, q.lane + 1);
}
Point<float> SongView::ends(const Road& q) const { const auto a = head(q.from).toFloat(), b = head(q.to).toFloat(); return { a.getRight() - 10, b.getX() + jmin(b.getWidth() - 16, 9.f + 7 * (float)q.in) }; }
static float laneY(int lane){ return (float)(SongView::TOP + 2 + lane * SongView::LANE) + SongView::LANE * 0.5f; }
Rectangle<float> SongView::beside(const Road& q) const {
  const float w = q.chance < 100 ? 24.f : 0.f, y = laneY(q.lane); if (!q.line){ const float all = (q.to >= 0 ? 22.f : 13.f) + (w > 0 ? w + 3 : 0.f); return Rectangle<float>(all, 14).withCentre({ (float)head(q.from).getCentreX(), y }); }
  const auto e = ends(q); const float d = e.y < e.x ? -1.f : 1.f, room = std::abs(e.y - e.x); if (w <= 0) return {};
  for (float x = 7; x + w + 7 <= room; x += 4){ const auto at = Rectangle<float>(w, 14).withCentre({ e.x + d * (x + w / 2), y }); bool clear = true; for (auto& o : roads_) if (o.line && o.lane > q.lane){ const auto p = ends(o); for (float z : { p.x, p.y }) clear = clear && (z < at.getX() - 4 || z > at.getRight() + 4); } if (clear) return at; }   // (on the line, near where it leaves, where no other goes through)
  return Rectangle<float>(w, 14).withCentre({ e.x - d * (5 + w / 2), y });
}
void SongView::drawRoads(Graphics& g) const {
  const auto& t = T(); const float up = TOP - 6; const Font f = t.mono(12, 600);
  auto stroke = [&](const Path& p, Colour c, bool sometimes){ g.setColour(t.screen); g.strokePath(p, PathStrokeType(5)); g.setColour(c); if (!sometimes){ g.strokePath(p, PathStrokeType(1.8f)); return; } Path d; const float dash[2] = { 4, 3 }; PathStrokeType(1.8f).createDashedStroke(d, p, dash, 2); g.fillPath(d); };
  for (const bool mine : { false, true }) for (int l = lanes_; --l >= 0;) for (auto& q : roads_) if (q.lane == l && (q.from == picked) == mine && q.from < sections() && q.to < sections()){   // (the picked one's last, in the colour that's in hand)
    const Colour c = mine ? t.accent : t.print; const bool may = q.chance < 100; const String pc = String(q.chance) + "%"; const auto b = beside(q); const float y = laneY(l);
    if (q.line){
      const auto e = ends(q); Path p; p.startNewSubPath(e.x, up); p.lineTo(e.x, y); p.lineTo(e.y, y); p.lineTo(e.y, up + 4); stroke(p, c, may); Path a; a.addTriangle(e.y - 4.5f, up + 6, e.y + 4.5f, up + 6, e.y, up - 1); g.setColour(c); g.fillPath(a);
      if (may){ g.setColour(t.screen); g.fillRect(b.expanded(2, 0)); g.setColour(c); g.setFont(f); g.drawText(pc, b.expanded(4, 0), Justification::centred, false); }
      continue; }
    auto in = b; const auto k = in.removeFromLeft(q.to >= 0 ? 22.f : 13.f); const auto o = k.getCentre(); g.setColour(c);
    if (q.then == Section::END) g.fillRoundedRectangle(Rectangle<float>(10, 10).withCentre(o), 2);
    if (q.then == Section::RANDOM){ g.drawRoundedRectangle(Rectangle<float>(12, 12).withCentre(o), 3, 1.5f); for (float d : { -2.8f, 0.f, 2.8f }) g.fillEllipse(Rectangle<float>(2.4f, 2.4f).withCentre(o.translated(d, d))); }
    if (q.then == Section::STAY){ Path p; p.addCentredArc(o.x, o.y, 4.8f, 4.8f, 0, 0.9f, 6.0f, true); g.strokePath(p, PathStrokeType(1.7f)); Path a; const float r = 6.0f; const Point<float> z(o.x + 4.8f * std::sin(r), o.y - 4.8f * std::cos(r)); a.addTriangle(z.x - 0.5f, z.y - 3.6f, z.x - 0.5f, z.y + 3.6f, z.x + 4.6f, z.y); g.fillPath(a); }
    if (q.then == Section::GO_TO){ Path p; p.startNewSubPath(k.getX(), y); p.lineTo(k.getX() + 8, y); p.startNewSubPath(k.getX() + 5, y - 3.2f); p.lineTo(k.getX() + 8.4f, y); p.lineTo(k.getX() + 5, y + 3.2f); g.strokePath(p, PathStrokeType(1.6f)); g.setFont(t.ui(12, 800)); g.drawText(name(now_.rows[(size_t)q.to].p), k.withTrimmedLeft(11).expanded(1, 0), Justification::centred, false); }
    if (may){ g.setFont(f); g.drawText(pc, in.withTrimmedLeft(3).expanded(2, 0), Justification::centred, false); }
  }
}
String SongView::top(int s) const {
  const auto& w = now_.rows[(size_t)s]; const String key = w.k ? (w.k > 0 ? " +" : " ") + String(w.k) : String(); if (w.times < 2) return String(w.b) + key;
  return (s == now_.row ? String(now_.time + 1) + "/" + String(w.times) : String(w.b) + String::charToString((juce_wchar)0xd7) + String(w.times)) + key;
}
void SongView::aim(bool on){
  if (on == aiming()) return; aim_ = on ? picked : -1; follow = false; since_ = Time::getMillisecondCounter(); if (on){ crash::crumb("song: go to..."); say("Tap the top of the part it goes to"); } else if (onHush) onHush();
}
void SongView::Tops::paint(Graphics& g){
  const int n = of.sections(); g.setColour(Colours::white); for (int s = of.aiming() ? 0 : jmax(0, of.comes_); s < (of.aiming() ? n : jmin(n, of.comes_ + 1)); s++){ const auto h = of.head(s) - getPosition(); if (h.getX() < getWidth() && h.getRight() > 0) g.drawRoundedRectangle(h.toFloat().withTrimmedTop(6).withTrimmedBottom(6).reduced(1.5f, 0.5f), 8, 2.5f); }
}

// ----- a finger -----
void SongView::change(int s, const Section& w){ if (s < 0 || s >= sections() || ::same(now_.rows[(size_t)s], w)) return; auto& A = App::get(); if (!kept_){ kept_ = true; A.gesture(); } A.setSection(s, w, false); }
void SongView::paintAt(Point<float> p){ const int s = column(p.x), r = row(p.y); if (s >= 0 && r >= 0) paint(s, r); }
void SongView::paint(int s, int r){
  if (s < 0 || s >= sections() || r < 0 || r >= (int)now_.names.size()) return;
  auto w = now_.rows[(size_t)s]; const uint32_t m = mutes(w), to = set_ ? m | (1u << r) : m & ~(1u << r); if (to == m) return;
  w.m = to == partly(w) ? -1 : (int)to; change(s, w);   // (as the part has it anyway: it goes along with the part again)
}
void SongView::mouseDown(const MouseEvent& e){
  if (finger_ >= 0 && finger_ != e.source.getIndex()) return;   // one at a time
  finger_ = e.source.getIndex(); fingerN_ = sections(); const auto p = last_ = e.position; what_ = None; kept_ = false; slide0_ = slide_; to_ = slide_; on_ = -1;
  if (p.x < LEFT){ if (p.y >= (float)top()){ what_ = Names; slide0_ = down_; } return; }
  follow = false; wasPicked_ = picked; if (aiming() && p.y >= TOP){ aim(false); what_ = Slide; return; }   // (anywhere else: never mind)
  if (p.y < TOP){
    if (picked < sections() && !aiming()) if (const int x = head(picked).getRight(); p.x > (float)(x - EDGE) && p.x < (float)(x + 8)){ what_ = Size; on_ = picked; bars0_ = now_.rows[(size_t)picked].b; held_ = px(); slide0_ = jmax(6.f, (float)width(picked) / (float)bars0_); redraw(); return; }
    on_ = column(p.x); if (on_ >= 0){ what_ = Tap; if (!aiming()) startTimer(HOLD_MS); } else what_ = plus().toFloat().contains(p) ? Add : Slide;
    redraw(); return;
  }
  const int s = column(p.x), r = row(p.y); if (s < 0 || r < 0){ what_ = Slide; return; }
  crash::crumb("song: section " + String(s + 1) + ", ring " + String(r + 1)); what_ = Press; on_ = s; ring_ = r; set_ = !((mutes(now_.rows[(size_t)s]) >> r) & 1u); startTimer(HOLD_MS);   // (a tap when it leaves, a slide when it comes to another one, held: its letters)
}
void SongView::mouseDrag(const MouseEvent& e){
  if (finger_ != e.source.getIndex()) return; if (lost()){ touchesLost(); return; }
  const auto p = e.position; const float dx = p.x - e.mouseDownPosition.x, dy = p.y - e.mouseDownPosition.y;
  if (what_ == Press){ const int s = column(p.x), r = row(p.y); if (s < 0 || r < 0 || (s == on_ && r == ring_)) return; stopTimer(); what_ = Paint; paint(on_, ring_); phone::tick(); }
  if (what_ == Paint){ const int n = jmax(1, (int)std::ceil(p.getDistanceFrom(last_) / 8)); const auto a = last_; for (int k = 1; k <= n; k++) paintAt(a + (p - a) * ((float)k / (float)n)); last_ = p; return; }   // (a quick finger skips none)
  if (what_ == Size){ auto w = now_.rows[(size_t)on_]; const int b = jlimit(1, 64, bars0_ + roundToInt(dx / slide0_)); if (b != w.b){ w.b = b; change(on_, w); phone::tick(); } return; }
  if (what_ == Names){ const float to = jlimit(0.f, under(), slide0_ - dy); if (to != down_){ down_ = to; redraw(); } return; }
  if (what_ == Carry){
    last_ = p; const int s = column(p.x); if (s < 0 || s == picked) return; const auto h = head(s); if (p.x < (float)h.getX() + (float)h.getWidth() * 0.3f || p.x > (float)h.getX() + (float)h.getWidth() * 0.7f) return;
    auto& A = App::get(); if (!kept_){ kept_ = true; A.gesture(); } const int from = picked; picked = s; A.moveSection(from, s, false); phone::tick(); redraw(); return; }
  if ((what_ == Tap || what_ == Add) && std::abs(dx) > 8){ stopTimer(); what_ = Slide; on_ = -1; }
  if (what_ == Slide){ slide_ = to_ = jlimit(0.f, over(), slide0_ - dx); redraw(); }
}
void SongView::mouseUp(const MouseEvent& e){
  if (finger_ != e.source.getIndex()) return; if (lost()){ touchesLost(); return; }
  const What w = what_; const int s = on_, ring = ring_; const bool here = getLocalBounds().toFloat().contains(e.position); touchesLost(); auto& A = App::get();
  if (!here) return;
  if (w == Press && s >= 0 && s < sections() && ring < (int)now_.names.size()){ paint(s, ring); kept_ = false; phone::tick(); return; }
  if (w == Tap && s >= 0 && s < sections() && aiming()){   // where it goes
    const int f = aim_; aim(false); if (f < sections()){ crash::crumb("song: section " + String(f + 1) + " goes to " + String(s + 1)); auto q = now_.rows[(size_t)f]; q.then = Section::GO_TO; q.to = s; A.setSection(f, q); phone::tick(); } A.refresh(); return;
  }
  if (w == Tap && s >= 0 && s < sections()){
    crash::crumb("song: section " + String(s + 1) + " picked");
    if (s == wasPicked_ && A.playing() && A.view.pieceRow >= 0) A.playPiece(true, s);   // the picked one again, while the song plays: there on the next bar
    pick(s); A.refresh();
  }
  if (w == Add && plus().toFloat().contains(e.position) && aiming()){ aim(false); return; }
  if (w == Add && plus().toFloat().contains(e.position)){
    crash::crumb("song: + section"); if (sections() >= euclid::SECTIONS_MAX){ say("Sixty-four sections is the most"); return; }
    auto l = now_.rows.empty() ? Section{} : now_.rows.back(); l.m = -1; l.f = 0; l.times = 1; l.then = Section::NEXT; l.to = -1; l.chance = 100; A.addSection(sections(), l); pick(sections() - 1); to_ = over(); phone::tick();
  }
}
void SongView::touchesLost(){ stopTimer(); const bool was = finger_ >= 0; finger_ = -1; what_ = None; on_ = -1; held_ = 0; kept_ = false; to_ = slide_ = jlimit(0.f, over(), slide_); if (was) redraw(); }
void SongView::timerCallback(){ stopTimer(); inHand(); }
void SongView::own(int s, int r){ if (s == ownS_ && r == ownR_) return; ownS_ = s; ownR_ = r; if (s >= 0){ crash::crumb("song: section " + String(s + 1) + ", ring " + String(r + 1) + ": its letters"); follow = false; picked = s; } redraw(); if (onOwn) onOwn(); }
int SongView::ownLit() const { if (ownS_ < 0 || ownS_ >= sections()) return -1; const auto& w = now_.rows[(size_t)ownS_]; const int o = w.on[(size_t)ownR_]; return o == Section::OWN ? w.p : o; }
void SongView::setOwn(int o){
  if (ownS_ < 0 || ownS_ >= sections()) return; auto w = now_.rows[(size_t)ownS_]; w.on[(size_t)ownR_] = (int8_t)(o == w.p ? (int)Section::OWN : o); if (w.m >= 0){ w.m &= ~(1 << ownR_); if ((uint32_t)w.m == partly(w)) w.m = -1; }   // (a silent one is heard again: that's why it's asked for)
  if (!::same(w, now_.rows[(size_t)ownS_])){ crash::crumb("song: its block is " + String(o)); App::get().setSection(ownS_, w); phone::tick(); }
}
void SongView::inHand(){ if (what_ == Press && on_ >= 0){ what_ = Slide; to_ = slide0_ = slide_; phone::tick(); own(on_, ring_); return; } if (what_ == Tap && on_ >= 0){ crash::crumb("song: section " + String(on_ + 1) + " in hand"); what_ = Carry; picked = on_; own(-1, -1); phone::tick(); redraw(); } }

// ----- what's shown -----
void SongView::pull(const Engine& E, const Sound& S){
  if (!isVisible()) return;
  const int np = jmax(1, E.parts()); now_.rows = E.piece.rows; now_.bpm = E.bpm; now_.bars = E.pieceLength(); now_.row = -1; now_.time = 0; if (const int s = E.pieceRow(); s >= 0 && s < (int)now_.rows.size() && now_.rows[(size_t)s].times > 1){ now_.row = s; now_.time = E.pieceTime(); }
  now_.at = -1; now_.any.fill(-1); if (const int s = E.pieceRow(); s >= 0 && s < (int)now_.rows.size()) for (int r = 0; r < (int)E.rings.size(); r++) if (now_.rows[(size_t)s].on[(size_t)r] == Section::ANY){ now_.at = s; now_.any[(size_t)r] = E.ringPart(r); }   // (?: what's there now)
  now_.parts.resize((size_t)np); now_.mutes.resize((size_t)np); now_.names.clear(); for (auto& t : E.rings) now_.names.push_back(App::ringName((int)now_.names.size(), t, S));
  if (now_.rows.empty()) for (int k = 0; k < np; k++) now_.rows.push_back(Section{ k });
  read_.resize((size_t)np); for (int p = 0; p < np; p++){ now_.mutes[(size_t)p] = E.partMutes(p); now_.parts[(size_t)p] = blocks::of(E, p, read_[(size_t)p]); }
}
void SongView::tick(){
  if (const uint32 of = App::get().loads(); of != of_){ of_ = of; picked = 0; follow = true; slide_ = to_ = down_ = 0; if (aiming()) aim(false); own(-1, -1); if (isVisible()) redraw(); }   // another pattern: its song from the start
  if (!isVisible()) return; layRoads(); if (aiming() && (aim_ >= sections() || now_.rows != shown_.rows)) aim(false);   // (the song's changed: never mind)
  if (ownS_ >= 0){   // its section may be another one now (deleted, carried, undone, kept): never mind
    bool other = ownS_ >= sections() || ownR_ >= (int)now_.names.size() || now_.rows.size() != shown_.rows.size(); for (int s = 0; !other && s < sections(); s++) other = s != ownS_ && !::same(now_.rows[(size_t)s], shown_.rows[(size_t)s]); if (other) own(-1, -1); }
  if (lost()) touchesLost();
  const View& v = App::get().view; const int n = sections(), was = picked;
  if (follow && finger_ < 0 && v.pieceRow >= 0 && v.playing) picked = v.pieceRow; picked = jlimit(0, jmax(0, n - 1), picked);
  bool again = picked != was || !now_.same(shown_);
  if (picked != was) reveal(picked);
  if (what_ == Carry && over() > 0) if (const float in = last_.x < LEFT + 24 ? -10.f : last_.x > (float)getWidth() - 24 ? 10.f : 0.f; in != 0){ slide_ = to_ = jlimit(0.f, over(), slide_ + in); again = true; }   // (at the edge: on along the song)
  if (finger_ < 0){ to_ = jlimit(0.f, over(), to_); if (slide_ != to_){ slide_ += (to_ - slide_) * 0.5f; if (std::abs(to_ - slide_) < 1) slide_ = to_; again = true; } down_ = jlimit(0.f, under(), down_); }
  if (again){ shown_ = now_; redraw(); }
  float at = -1; if (v.playing && v.pieceRow >= 0 && v.pieceRow < n){ const auto h = head(v.pieceRow); at = (float)h.getX() + 2 + (float)(h.getWidth() - 4) * jlimit(0.f, 1.f, (float)(jmax(0.0, v.pieceAt) / 16 / jmax(1, now_.rows[(size_t)v.pieceRow].b))); if (at < LEFT - 1) at = -1; }
  head_.put(at < 0 ? -1.f : std::round(at * 2) / 2, getHeight());
  const int c = v.playing && v.pieceRow >= 0 && v.pieceComes >= 0 && v.pieceComes < n ? v.pieceComes : -1; const uint32 clock = Time::getMillisecondCounter(); if (c != comes_){ comes_ = c; since_ = clock; if (!aiming()) tops_.repaint(); }
  const bool lit = (aiming() || comes_ >= 0) && ((clock - since_) / 450) % 2 == 0; if (lit != tops_.isVisible()) tops_.setVisible(lit); else if (lit && again) tops_.repaint();
}
void SongView::Head::put(float x, int h){ if (x == at) return; at = x; setVisible(x >= 0); if (x >= 0){ setBounds((int)std::floor(x) - 2, 4, 6, h - 8); repaint(); } }
void SongView::Head::paint(Graphics& g){ g.setColour(Colours::white); g.fillRect(Rectangle<float>(at - 1.25f - (float)getX(), 0, 2.5f, (float)getHeight())); }
void SongView::drawBlocks(Graphics& g){
  const auto& t = T(); const int W = getWidth(), n = sections(), rings = (int)now_.names.size(); if (!n || !rings) return;
  auto all = getLocalBounds().toFloat(); g.setColour(t.screen); g.fillRoundedRectangle(all, 10);
  {
    Graphics::ScopedSaveState s0(g); g.reduceClipRegion(getLocalBounds().withLeft(LEFT - 2));
    for (int s = 0; s < n; s++){
      const auto& w = now_.rows[(size_t)s]; const auto h = head(s); if (h.getX() > W || h.getRight() < LEFT) continue;
      const bool sel = s == picked, narrow = h.getWidth() < 64; auto f = h.toFloat().withTrimmedTop(7).withTrimmedBottom(7).reduced(2, 0);
      if (sel && what_ == Carry) f = f.translated(0, -3);
      g.setColour(sel ? t.text : t.key); g.fillRoundedRectangle(f, 8); if (sel && what_ == Carry){ g.setColour(t.accent); g.drawRoundedRectangle(f.reduced(1), 7.5f, 2); }
      const Colour ink = sel ? t.body : t.text; const String bars = top(s); auto in = f.withTrimmedRight(sel && !narrow ? 12.f : 0.f);
      g.setColour(ink); g.setFont(t.ui(16, 800)); if (narrow) g.drawText(name(w.p), in.removeFromTop(19), Justification::centred, false); else g.drawText(name(w.p), in.removeFromLeft(26), Justification::centred, false);
      g.setColour(ink.withAlpha(0.75f)); g.setFont(t.mono(12, 600)); g.drawFittedText(bars, (narrow ? in.reduced(2, 0).translated(0, -2) : in).toNearestInt(), narrow ? Justification::centred : Justification::centred, 1, 0.75f);
      if (sel){ g.setColour(t.body.withAlpha(0.45f)); g.fillRect(Rectangle<float>(2, 14).withCentre({ f.getRight() - 6, f.getCentreY() })); }   // its edge, to pull
    }
    Graphics::ScopedSaveState s1(g); g.reduceClipRegion(rows());
    for (int s = 0; s < n; s++){
      const auto& w = now_.rows[(size_t)s]; const auto h = head(s); if (h.getX() > W || h.getRight() < LEFT) continue;
      const uint32_t m = mutes(w);
      for (int r = 0; r < rings; r++){
        const auto b = block(s, r).toFloat().reduced(2); const auto& q = what(s, r); const Colour c = t.ring(r); if (b.getY() > (float)getHeight() || b.getBottom() < TOP) continue;
        struct Tag { Graphics& g; Rectangle<float> b; Colour c; String s; bool held; ~Tag(){   // its own block: whose, in its corner; and the one that's held
          if (s.isNotEmpty()){ const auto k = Rectangle<float>(15, 15).withPosition(b.getX() + 1, b.getY() + 1); g.setColour(Colour(0xff101114)); g.fillRoundedRectangle(k, 5); g.setColour(c); g.setFont(T().ui(12, 800)); g.drawText(s, k, Justification::centred, false); }
          if (held){ g.setColour(Colours::white); g.drawRoundedRectangle(b.reduced(0.5f), 7, 2.5f); } } } tag{ g, b, c, w.on[(size_t)r] == Section::OWN ? String() : w.on[(size_t)r] == Section::ANY ? String("?") : name(w.on[(size_t)r]), s == ownS_ && r == ownR_ };
        if ((m >> r) & 1u){ g.setColour(Colour(0xff101114)); g.fillRoundedRectangle(b, 7); g.setColour(c.withAlpha(0.35f)); g.drawRoundedRectangle(b.reduced(0.5f), 7, 1); continue; }
        g.setColour(c.withAlpha(q.plays ? 0.92f : 0.18f)); g.fillRoundedRectangle(b, 7);
        if (q.hits){ g.setColour(Colours::black.withAlpha(0.42f)); g.fillRectList(blocks::list(marks(s, r))); }
        blocks::drawMoves(g, q, b, Colours::black.withAlpha(0.8f));
        if (w.f){ const float fw = jmax(5.f, b.getWidth() * (float)w.f / 16.f / (float)w.b); g.setColour(Colours::white.withAlpha(0.55f)); const auto q2 = b.withLeft(b.getRight() - jmin(b.getWidth(), fw)); Path end; end.addRoundedRectangle(q2.getX(), q2.getY(), q2.getWidth(), q2.getHeight(), 7, 7, fw >= b.getWidth(), true, fw >= b.getWidth(), true); g.fillPath(end); }
      }
    }
  }
  if (const auto p = plus(); p.getX() < W){   // one more
    const bool can = n < euclid::SECTIONS_MAX; const auto f = p.toFloat().withTrimmedTop(7).withTrimmedBottom(7).reduced(4, 0); Path o, d; o.addRoundedRectangle(f, 8); const float dash[2] = { 5, 4 }; PathStrokeType(1.5f).createDashedStroke(d, o, dash, 2);
    if (what_ == Add){ g.setColour(t.key); g.fillPath(o); } g.setColour(t.quiet.withMultipliedAlpha(can ? 1.f : 0.4f)); g.fillPath(d); g.setColour(t.text.withMultipliedAlpha(can ? 1.f : 0.4f)); g.fillRect(Rectangle<float>(13, 2.2f).withCentre(f.getCentre())); g.fillRect(Rectangle<float>(2.2f, 13).withCentre(f.getCentre()));
  }
  if (lanes_){ Graphics::ScopedSaveState s0(g); g.reduceClipRegion(getLocalBounds().withLeft(LEFT - 2)); drawRoads(g); }
  const int secs = roundToInt(now_.bars * 240 / jmax(1.0, now_.bpm)); g.setColour(t.quiet); g.setFont(t.mono(12, 600));
  if (now_.bars < 0){ Path p; for (float d : { 0.f, 9.f }) p.addEllipse(10 + d, TOP * 0.5f - 4.5f, 9, 9); g.strokePath(p, PathStrokeType(1.8f)); }   // it goes its own way: no length
  else g.drawText(String(secs / 60) + ":" + String(secs % 60).paddedLeft('0', 2), Rectangle<int>(10, 0, LEFT - 12, TOP), Justification::centredLeft, false);   // how long it is
  Graphics::ScopedSaveState s2(g); g.reduceClipRegion(rows());
  for (int r = 0; r < rings; r++){ const auto b = block(0, r); const String s = now_.names[(size_t)r].toUpperCase(); const Font f = t.ui(12, 800); const float k = (float)(LEFT - 14) / jmax(1.f, GlyphArrangement::getStringWidth(f, s)); g.setColour(t.ring(r)); g.setFont(f);
    const auto at = Rectangle<int>(10, b.getY(), LEFT - 10, b.getHeight()).toFloat(); if (k < ONE_LINE){ drawName(g, s, at.withWidth(LEFT - 14)); continue; } if (k < 1) g.setFont(f.withHorizontalScale(k)); g.drawText(s, at, Justification::centredLeft, false); }   // (one line, a little narrower; longer: two)
  if (under() > 0) for (const bool up : { true, false }) if (up ? down_ > 1 : down_ < under() - 1){   // more rings that way
    const auto e = (up ? rows().withHeight(12) : rows().withTop(rows().getBottom() - 12)).toFloat(); g.setGradientFill(ColourGradient(t.screen, 0, up ? e.getY() : e.getBottom(), t.screen.withAlpha(0.f), 0, up ? e.getBottom() : e.getY(), false)); g.fillRect(e); }
}

// ----- the panel -----
SongPanel::SongPanel(SongView& v) : view_(v){
  auto at = [&v](const Engine& E) -> const Section* { return isPositiveAndBelow(v.picked, (int)E.piece.rows.size()) ? &E.piece.rows[(size_t)v.picked] : nullptr; };
  Param b; b.label = "Bars"; b.lo = 1; b.hi = 64; b.step = 1; b.fmt = [](double x){ return String((int)std::lround(x)); };
  b.get = [at](const Engine& E, const Sound&){ auto* w = at(E); return w ? (double)w->b : 8.0; };
  b.set = [at, &v](Engine& E, Sound&, double x){ if (auto* w = at(E)){ auto s = *w; s.b = (int)std::lround(x); E.setSection(v.picked, s); } };
  Param k = b; k.label = "Key"; k.lo = -12; k.hi = 12; k.fmt = [](double x){ const int n = (int)std::lround(x); return (n > 0 ? "+" : "") + String(n); };
  k.get = [at](const Engine& E, const Sound&){ auto* w = at(E); return w ? (double)w->k : 0.0; };
  k.set = [at, &v](Engine& E, Sound&, double x){ if (auto* w = at(E)){ auto s = *w; s.k = (int)std::lround(x); E.setSection(v.picked, s); } };
  bars = std::make_unique<rows::NumRow>(b); key = std::make_unique<rows::NumRow>(k);
  bars->by = [](double x, int d){ return x + d * (x > 8 || (x == 8 && d > 0) ? 4 : 1); };   // (from eight bars on, four at a time)
  fill = std::make_unique<rows::SegRow>("Fill", StringArray{ "OFF", "BEAT", "HALF", "BAR" }, [at](const Engine& E, const Sound&){ auto* w = at(E); return !w || !w->f ? 0 : w->f <= 4 ? 1 : w->f <= 8 ? 2 : 3; },
    [at, &v](Engine& E, Sound&, int x){ static const int F[4] = { 0, 4, 8, 16 }; if (auto* w = at(E)){ auto s = *w; s.f = F[x & 3]; E.setSection(v.picked, s); } });
  Param t = b; t.label = "Times"; t.hi = euclid::TIMES_MAX; t.get = [at](const Engine& E, const Sound&){ auto* w = at(E); return w ? (double)w->times : 1.0; };
  t.set = [at, &v](Engine& E, Sound&, double x){ if (auto* w = at(E)){ auto s = *w; s.times = (int)std::lround(x); E.setSection(v.picked, s); } };
  Param c = b; c.label = "Chance"; c.lo = 10; c.hi = 100; c.step = 10; c.fmt = [](double x){ return String((int)std::lround(x)) + "%"; }; c.get = [at](const Engine& E, const Sound&){ auto* w = at(E); return w ? (double)w->chance : 100.0; };
  c.set = [at, &v](Engine& E, Sound&, double x){ if (auto* w = at(E)){ auto s = *w; s.chance = (int)std::lround(x); E.setSection(v.picked, s); } };
  times = std::make_unique<rows::NumRow>(t); chance = std::make_unique<rows::NumRow>(c); for (auto* q : { bars.get(), key.get(), times.get(), chance.get() }) q->small = true;
  then.label = "THEN"; then.labelW = 56; then.again = true; then.onPick = [this, &v](int k){   // what comes after its last time
    auto& A = App::get(); const auto rows = A.piece().rows; const int s = v.picked; if (!isPositiveAndBelow(s, (int)rows.size())) return;
    if (k == Section::GO_TO){ if (v.aiming()) v.aim(false); else if (rows.size() < 2) v.say("There's only one section. + adds one"); else v.aim(true); tick(); return; }
    v.aim(false); if (rows[(size_t)s].then != k){ auto w = rows[(size_t)s]; w.then = k; w.to = -1; A.setSection(s, w); } tick(); };
  auto arrow = [](float d){ return [d](Graphics& g, Rectangle<float> r, Colour c){ const auto o = r.getCentre(); Path p; p.addTriangle(o.x - 5 * d, o.y - 6, o.x + 6 * d, o.y, o.x - 5 * d, o.y + 6); g.setColour(c); g.fillPath(p); }; };
  auto make = [this](std::unique_ptr<HwKey>& q, const char* s, float size){ q = std::make_unique<HwKey>(s); q->fontSize = size; q->centred = true; };
  make(earlier, "", 13); make(later, "", 13); make(copy, "COPY", 13); make(del, "DELETE", 13); make(keep, "CAPTURE WHAT I PLAYED", 13); make(loop, "LOOP", 13); earlier->icon = arrow(-1); later->icon = arrow(1);
  auto carry = [&v](int d){ return [&v, d]{ const int from = v.picked, to = from + d; if (to < 0 || to >= v.sections()) return; crash::crumb("song: carried"); v.pick(to); App::get().moveSection(from, to); v.pick(to); }; };
  earlier->onClick = carry(-1); later->onClick = carry(1);
  copy->onClick = [&v]{ auto& A = App::get(); const auto rows = A.piece().rows; const int s = v.picked; if (!isPositiveAndBelow(s, (int)rows.size())) return; if ((int)rows.size() >= euclid::SECTIONS_MAX){ v.say("Sixty-four sections is the most"); return; } crash::crumb("song: copy"); A.addSection(s + 1, rows[(size_t)s]); v.pick(s + 1); };
  del->onClick = [&v]{ if (v.sections() < 2) return; crash::crumb("song: delete"); const int s = v.picked; App::get().deleteSection(s); v.pick(s); };
  loop->onClick = []{ auto& A = App::get(); A.setPieceLoop(!A.piece().loop); };
  keep->onClick = [&v]{ keepWhatIPlayed(v); };
  fill->words = 56;
  for (auto* c : all()) addAndMakeVisible(c); for (auto* c : all()) if (c != keep.get() && c != loop.get()) c->addMouseListener(this, true); addChildComponent(cover_);
  App::get().watch(this);
}
std::vector<Component*> SongPanel::all() const { return { bars.get(), key.get(), fill.get(), const_cast<Chips*>(&then), times.get(), chance.get(), earlier.get(), later.get(), copy.get(), del.get(), keep.get(), loop.get() }; }
SongPanel::~SongPanel(){ App::get().unwatch(this); for (auto* c : all()) c->removeMouseListener(this); }
void SongPanel::touched(Component* c){ view_.follow = false; if (view_.aiming() && !(c == &then || then.isParentOf(c))) view_.aim(false); }   // (GO TO waits for a header: another key, and never mind)
void SongPanel::resized(){ slid_ = jlimit(0, over(), slid_); cover_.setBounds(getLocalBounds()); cover_.setVisible(over() > 0); cover_.toFront(false); lay(); }
int SongPanel::rowH() const { const int H = getHeight(); if (H >= LEAST) return 0; for (int h = 44; h < 60; h++) if (const float f = (float)(H % (h + 4)) / (float)h; f > 0.35f && f < 0.7f) return h; return 44; }
void SongPanel::lay(){
  auto r = getLocalBounds(); if (over() > 0) r = r.withHeight(getHeight() + over()).translated(0, -slid_); const int w = r.getWidth(), g = over() > 0 ? 4 : jlimit(4, 8, (r.getHeight() - ROWS * 44) / (ROWS - 1)), h = (r.getHeight() - (ROWS - 1) * g) / ROWS;
  auto line = [&]{ auto q = r.removeFromTop(h); r.removeFromTop(g); return q; }; auto two = [&](Component& a, Component& b){ auto q = line(); a.setBounds(q.removeFromLeft((w - 10) / 2)); q.removeFromLeft(10); b.setBounds(q); };
  two(*bars, *key); fill->setBounds(line()); then.setBounds(line()); two(*times, *chance);
  auto q = line(); const int a = (w - 3 * 6) * 2 / 10; earlier->setBounds(q.removeFromLeft(a)); q.removeFromLeft(6); later->setBounds(q.removeFromLeft(a)); q.removeFromLeft(6); copy->setBounds(q.removeFromLeft((q.getWidth() - 6) / 2)); q.removeFromLeft(6); del->setBounds(q);
  auto f = r.withHeight(h); keep->setBounds(f.removeFromLeft((w - 6) * 3 / 4)); f.removeFromLeft(6); loop->setBounds(f); cover_.repaint();
}
// ----- a low room: it slides -----
void SongPanel::Cover::mouseDown(const MouseEvent& e){
  if (finger >= 0) return; finger = e.source.getIndex(); from = of.slid_; slides = false; on = nullptr; Component* c = nullptr; for (auto* k : of.all()) if (k->isVisible() && k->getBounds().contains(e.getPosition())) c = k;
  if (c){ on = c; for (auto* k : c->getChildren()) if (k->isVisible() && k->getBounds().contains(e.getPosition() - c->getPosition())) on = k; if (c != of.keep.get() && c != of.loop.get()) of.touched(c); }   // (a number's own - and +)
  if (on) on->mouseDown(e.getEventRelativeTo(on));
}
void SongPanel::Cover::mouseDrag(const MouseEvent& e){
  if (finger != e.source.getIndex()) return; const auto d = e.getOffsetFromDragStart();
  if (!slides && std::abs(d.y) > 8 && std::abs(d.y) > std::abs(d.x)){ slides = true; from = of.slid_ + d.y; if (on) on->mouseUp(e.getEventRelativeTo(on).withNewPosition(Point<float>(-9999, -9999))); on = nullptr; }   // (what was under it lets go, as if the finger had left it)
  if (slides){ if (const int to = jlimit(0, of.over(), from - d.y); to != of.slid_){ of.slid_ = to; of.lay(); } } else if (on) on->mouseDrag(e.getEventRelativeTo(on));
}
void SongPanel::Cover::mouseUp(const MouseEvent& e){ if (finger != e.source.getIndex()) return; finger = -1; if (on) on->mouseUp(e.getEventRelativeTo(on)); on = nullptr; slides = false; }
void SongPanel::Cover::paint(Graphics& g){   // more that way
  const auto c = T().body; const int W = getWidth(), H = getHeight(); for (const bool up : { true, false }) if (up ? of.slid_ > 0 : of.slid_ < of.over()){ const auto e = Rectangle<int>(0, up ? 0 : H - 16, W, 16).toFloat(); g.setGradientFill(ColourGradient(c, 0, up ? 0.f : (float)H, c.withAlpha(0.f), 0, up ? 16.f : (float)H - 16, false)); g.fillRect(e); }
}
void SongPanel::tick(){
  if (!isVisible()) return;
  const int s = view_.picked, n = view_.sections(); auto dim = [](HwKey& k, bool on){ k.setAlpha(on ? 1.f : 0.45f); };
  dim(*earlier, s > 0); dim(*later, s < n - 1); dim(*del, n > 1); dim(*copy, n < euclid::SECTIONS_MAX); dim(*keep, App::get().view.playedBars >= 2);
  const auto P = App::get().piece(); if (isPositiveAndBelow(s, (int)P.rows.size())){ const auto& w = P.rows[(size_t)s]; then.setLit(view_.aiming() ? (int)Section::GO_TO : w.then); then.setWord(Section::GO_TO, w.then == Section::GO_TO && isPositiveAndBelow(w.to, (int)P.rows.size()) && !view_.aiming() ? "TO " + name(P.rows[(size_t)w.to].p) : String("GO TO")); chance->setAlpha(w.road() ? 1.f : 0.45f); }
  if (const String l = P.loop ? "LOOP" : "ONCE"; loop->text != l){ loop->text = l; loop->repaint(); }
}
