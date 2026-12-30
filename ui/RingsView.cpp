#include <cstring>
#include "RingsView.h"
#include "ScopeView.h"
#include <complex>
#include <cmath>
#include <map>

namespace eui {
using namespace juce;
static constexpr double TAU = MathConstants<double>::twoPi, PI = MathConstants<double>::pi;
static float lerpf(float a, float b, float t){ return a + (b - a) * t; }
static double lerpAng(double a, double b, double t){ double d = std::fmod(b - a + PI, TAU); if (d < 0) d += TAU; return a + (d - PI) * t; }
static float easef(float t){ return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2; }
static int modi(int a, int n){ return n > 0 ? ((a % n) + n) % n : 0; }
static int sourceId(const MouseEvent& e){ return e.source.getIndex() + 64 * (int)e.source.getType(); }   // which finger (or mouse, or pen)

RingsView::RingsView(euclid::LiveBus& bus) : bus_(bus), vblank_(this, [this]{ if (!asleep) frame(); }){
  sub_ = bus_.subscribe();
  setOpaque(true);
}
RingsView::~RingsView(){ if (sub_ >= 0) bus_.unsubscribe(sub_); }

int RingsView::shapeFor(const String& name, int index, const String& kind){
  const String n = name.toLowerCase();
  if (n.contains("kick") || n.contains("bd")) return 3;
  if (n.contains("snare") || n.contains("clap") || n.contains("sd")) return 2;
  if (n.contains("hat") || n.contains("cym") || n.contains("ride")) return 0;
  if (n.contains("perc") || n.contains("tom") || n.contains("rim") || n.contains("sampler")) return 1;
  if (n.contains("bass") || n.contains("blip") || n.contains("synth")) return 4;
  if (n.contains("chord") || n.contains("pad") || n.contains("dx") || n.contains("keys")) return 5;
  if (kind.isNotEmpty() && kind != name) return shapeFor(kind, index);   // ("Loop" on the kick's ring: still a square)
  static const int cyc[6] = { 0, 1, 2, 3, 4, 5 };
  return cyc[((index % 6) + 6) % 6];
}

// ----- geometry -----
void RingsView::resized(){
  place();
  if (getWidth() != rowsW_){ rowsW_ = getWidth(); rowsSet_ = false; }                    // (turned round: the rows start where they belong)
}
// all the rings in the middle; the big one under its tabs, or beside them where there's more room that way
void RingsView::place(){
  const float W = (float)getWidth(), H = (float)getHeight(); float s0 = jmin(W, H);
  gcx_ = W / 2; gcy_ = H / 2;
  if (zoom_ == 3){ const Big& B = big(); s0 = B.s; gcx_ = B.cx; gcy_ = B.cy; }
  else { const float out = songUp() ? SONG_R : 0; if (out > 0) s0 = (s0 / 2 - out - 5) / 0.465f;   // (the song goes round them)
    if (!corner.isEmpty()) s0 = jmin(s0, (corner.getBottomRight().getDistanceFrom({ gcx_, gcy_ }) - 10 - out) / 0.465f); }   // (something of the app's lies in that corner: never on a ring)
  grOut_ = s0 * 0.465f; ghubR_ = s0 * 0.105f;
  gsp_ = (grOut_ - ghubR_ - s0 * 0.045f) / jmax(0.5f, (float)nRings() - 0.5f);
  if (!geoSet_ || !isShowing()){ cx_ = gcx_; cy_ = gcy_; rOut_ = grOut_; hubR_ = ghubR_; sp_ = gsp_; geoSet_ = true; }   // on screen, it eases there
}
// the tabs go where they leave the ring more room: over it, or beside it
float RingsView::tabsAt() const { const float W = (float)getWidth(), H = (float)getHeight(); return rowsUi() && jmin(H, W - TABS_W - 12) < jmin(W, H - TABS_H) ? TABS_H : 0.f; }
// Where the big ring goes, clear of M and S. Upright they're in the foot's corners: the ring moves up while there's room over it, so
// that what's between them has the whole of their height; only where that isn't enough does it get smaller, never the keys
const RingsView::Big& RingsView::big() const {
  const float W = (float)getWidth(), H = (float)getHeight(); if (big_.w == W && big_.h == H && big_.rows == rowsUi()) return big_;
  Big b; b.w = W; b.h = H; b.rows = rowsUi(); const float t = tabsAt(); b.s = jmin(W, H - t); b.cx = W / 2; b.cy = t + (H - t) / 2;
  if (b.rows && t <= 0){
    if (H < 300){ b.keyH = 48; b.in = 6; }
    b.keyW = (TABS_W - 5) / 2; b.s = jmin(H, W - TABS_W - 12); b.cx = W - b.s / 2 - (W - b.s - TABS_W - 12) / 2;
  } else if (b.rows){
    if (H < 420){ b.keyH = 48; b.in = 6; }
    const float mid = b.cy, x = b.cx - b.in - b.keyW - 4, y = H - b.in - b.keyH - 4;   // (how far a key's inner corner is from the middle, across; how low it is)
    for (;; b.s -= 1){
      const float r = b.s * 0.485f + 1; b.cy = jmax(t + b.s / 2, jmin(mid, y - r));
      if (b.s < 120 || (b.cy + r <= H - 30 && (y <= b.cy ? x : std::hypot(x, y - b.cy)) >= r)) break;
    }
  }
  return big_ = b;
}
Rectangle<float> RingsView::quietKey(bool solo, bool sound) const {
  if (!rowsUi() || !have_) return {};
  if (!sound){
    if (zoom_ == 1) return open_ ? rowHead(solo ? Solo : Mute) : Rectangle<float>();
    if (zoom_ == 2) return rollHead(solo ? Solo : Mute);
    if (zoom_ != 3) return {};
  }
  const Big& B = big(); const Rectangle<float> r(0, B.h - B.in - B.keyH, B.keyW, B.keyH);
  return tabsAt() <= 0 ? r.withX(solo ? 6 + TABS_W - B.keyW : 6) : r.withX(solo ? B.w - B.in - B.keyW : B.in);
}
static String blockWord(const String& block){ return block.isEmpty() ? String() : juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + block; }   // whose block a ring plays, after its name: HAT · C
Rectangle<float> RingsView::quietWhy(bool sound) const {
  const auto m = quietKey(false, sound), s = quietKey(true, sound); if (m.isEmpty()) return {};
  if (sound) return tabsAt() > 0 ? Rectangle<float>::leftTopRightBottom(m.getRight() + 6, m.getY(), s.getX() - 6, m.getBottom()) : Rectangle<float>(m.getX(), m.getY() - 24, TABS_W, 20);
  const int i = jlimit(0, euclid::MAX_RINGS - 1, selected);
  if (zoom_ != 3){   // in a head: from the name on to the keys
    const auto nm = zoom_ == 2 ? rollHead(Name) : rowHead(Name); const String n = i < (int)info.size() ? info[(size_t)i].name + blockWord(info[(size_t)i].block) : String();
    const float x = jmin(nm.getRight(), 38 + GlyphArrangement::getStringWidth(theme().ui(16, 800), n) + (zoom_ == 2 ? 10 : 25));
    return Rectangle<float>::leftTopRightBottom(x, m.getY() - 4, nm.getRight(), m.getBottom() + 4);
  }
  const Big& B = big(); const float r = B.s * 0.485f + 2;
  if (tabsAt() > 0) return Rectangle<float>::leftTopRightBottom(m.getRight() + 6, jmax(m.getY(), B.cy + r), s.getX() - 6, m.getBottom());
  const float y = 7 + chipStep() * (float)rowChips().size(); if (m.getY() - y >= 22) return { m.getX(), y - 2, TABS_W, m.getY() - y };
  const float top = m.getBottom() - 34, dy = top - B.cy, x = s.getRight() + 6;   // no room under the tabs: in the ring's own corner
  return { x, top, jmax(0.f, B.cx - (dy < r ? std::sqrt(r * r - dy * dy) : 0.f) - 2 - x), 34 };
}
bool RingsView::tabsUp() const { return rowsUi() && have_ && (zoom_ == 3 || (zoom_ == 1 && open_)); }
RingsView::Focus RingsView::focus() const {
  const float rf = big().s * 0.485f, bt = jlimit(28.f, 58.f, rf * 0.28f);
  return { rf - bt / 2 - 1, bt, rf - bt - 12, rf };
}
float RingsView::miniR(int i) const {
  const Focus F = focus(); const int nr = nRings(), others = jmax(1, nr - 1);
  int m = 0; for (int k = 0; k < i; k++) if (k != selected) m++;
  const float hi = F.ri * 0.9f, lo = F.ri * 0.4f;
  return others <= 1 ? hi : hi - (hi - lo) * (float)m / (float)(others - 1);
}
float RingsView::ringR(int i) const {
  const float base = ringRadius(i), f = (float)jlimit(0.0, 1.25, fz_);
  if (f <= 0) return base;
  return i == selected ? lerpf(base, focus().rb, f) : lerpf(base, miniR(i), jmin(1.f, f));
}
float RingsView::noteR(int deg) const {
  const Focus F = focus(); const int i = jlimit(0, euclid::MAX_RINGS - 1, selected);
  int hi = 14; for (int p = 0; p < nOf(i) && p < 64; p++) if (st_.rings[i].hit(p)) hi = jmax(hi, lanes.deg[(size_t)p]);
  return lerpf(F.ri * 0.74f, F.rf - 15, jlimit(0.f, 1.f, (float)deg / (float)hi));
}
Point<float> RingsView::keyCentre(int step) const {
  const Focus F = focus(); const int i = jlimit(0, euclid::MAX_RINGS - 1, selected), n = nOf(i);
  const double th = -TAU / 4 + TAU * (step + rot_[(size_t)i] - done_[(size_t)i]) / n;
  const float r = pulled() && st_.rings[i].hit(step) ? noteR(lanes.deg[(size_t)jlimit(0, 63, step)]) : F.rb;
  return { cx_ + r * (float)std::cos(th), cy_ + r * (float)std::sin(th) };
}
// each section's share of the way round: as long as it is, and never too short to be seen
std::array<float, 65> RingsView::songArcs() const {
  std::array<float, 65> a{}; const int n = jlimit(0, 64, song.n); double all = 0; for (int k = 0; k < n; k++) all += jmax(1, song.bars[(size_t)k]);
  const double least = all * 6.0 / (TAU * jmax(20.f, rOut_ + SONG_R)); double sum = 0; for (int k = 0; k < n; k++){ sum += jmax(least, (double)jmax(1, song.bars[(size_t)k])); a[(size_t)k + 1] = (float)sum; }
  for (int k = 1; k <= n; k++) a[(size_t)k] = (float)(a[(size_t)k] / jmax(1e-9, sum)); return a;
}
Point<float> RingsView::songAt() const {
  const auto a = songArcs(); const size_t k = (size_t)jlimit(0, 63, song.at); const double th = -TAU / 4 + TAU * lerpf(a[k], a[k + 1], jlimit(0.f, 1.f, song.u)); const float r = rOut_ + SONG_R;
  return { cx_ + r * (float)std::cos(th), cy_ + r * (float)std::sin(th) };
}
void RingsView::drawSong(Graphics& g, float alpha){
  if (alpha < 0.02f || song.n < 2) return;
  const Theme& T = theme(); const auto a = songArcs(); const float r = rOut_ + SONG_R; const double gap = 1.5 / r;
  for (int k = 0; k < jmin(64, song.n); k++){
    const double f = TAU * a[(size_t)k] + gap, t = jmax(f + 1.0 / r, TAU * a[(size_t)k + 1] - gap); const bool on = k == song.at;
    Path p; p.addCentredArc(cx_, cy_, r, r, 0, (float)f, (float)t, true); g.setColour(on ? Colours::white.withAlpha(alpha) : T.sQuiet.withAlpha(0.6f * alpha)); g.strokePath(p, PathStrokeType(on ? 5.f : 3.f));
  }
  if (song.at >= 0){ const auto c = songAt(); g.setColour(T.screen.withAlpha(alpha)); g.fillEllipse(Rectangle<float>(12, 12).withCentre(c)); g.setColour(T.accent.withAlpha(alpha)); g.fillEllipse(Rectangle<float>(9, 9).withCentre(c)); }
}
// a ring inside the open one: its line's notes, or the lit tab's values. A line shows with NOTES and with the play keys; RHYTHM keeps its
// own middle and SOUND its pad
int RingsView::inner() const {
  if (!rowsUi() || zoom_ != 3 || face == 2 || lockRing >= 0) return -1;   // (nor while a step is open: that's what's in hand)
  if (lanePage && apart(rowLane)) return rowLane;
  if (line.n > 0 && (face == 1 || home)) return Pitch;
  return apart(rowLane) ? rowLane : -1;
}
float RingsView::innerU(int lane, float v) const {
  if (lane == Repeats) return (float)repeatIndex((int)std::lround(v)) / (float)(REPEATS - 1);
  if (lane == Gate) return jlimit(0.f, 1.f, v / GATE_OWN);
  if (lane == Pitch){ float hi = 14; for (int k = 0; k < line.n; k++) hi = jmax(hi, line.v[(size_t)k]); return jlimit(0.f, 1.f, v / hi); }
  return jlimit(0.f, 1.f, v);
}
float RingsView::innerR(int lane, float v) const { const float ri = focus().ri; return lerpf(ri * 0.63f, ri - 14, innerU(lane, v)); }
float RingsView::innerDot(int n) const { return jlimit(5.f, 15.f, (float)TAU * focus().ri * 0.7f / (float)jmax(1, n) * 0.44f); }
float RingsView::innerHub() const { return focus().ri * 0.63f - 17; }
Point<float> RingsView::innerCentre(int k) const {
  const int lane = inner() >= 0 ? inner() : jmax(0, innerWas_); const auto& I = innerOf(lane); const double th = -TAU / 4 + TAU * k / jmax(1, I.n);
  return Point<float>(cx_, cy_) + Point<float>((float)std::cos(th), (float)std::sin(th)) * innerR(lane, I.v[(size_t)jlimit(0, 31, k)]);
}
// a phone's piano roll: its head, as the open row's, and under it its pages when there's more than one
Rectangle<float> RingsView::rollPageKey(int k, int count) const {
  const float W = (float)getWidth(), gap = 5, w = (W - 12 - gap * (count - 1)) / jmax(1, count);
  return { 6 + k * (w + gap), rowsUi() ? ROW_HEAD + 5 : 7, w, 36 };
}
RingsView::Roll RingsView::roll() const {
  const int i = jlimit(0, euclid::MAX_RINGS - 1, selected), n = nOf(i);
  int lo = 1000, hi = -1000;
  for (int p = 0; p < n && p < 64; p++) if (st_.rings[i].hit(p)){ lo = jmin(lo, lanes.deg[(size_t)p]); hi = jmax(hi, lanes.deg[(size_t)p]); }
  if (hi < lo){ lo = 0; hi = 14; }
  const float W = (float)getWidth(), H = (float)getHeight(), y0 = (n > rollSpan() ? 51.f : 12.f) + (rowsUi() ? (n > rollSpan() ? ROW_HEAD - 2 : ROW_HEAD - 6) : 0.f);
  const int span = jlimit(7, 14, (int)((H - y0 - 12) / 26));   // two octaves at least (upright; on its side, as many rows as fit a finger)
  { const int mid = (lo + hi) / 2; lo = jmax(0, jmin(lo - 2, mid - span / 2)); hi = jmax(hi + 2, lo + span); }   // the notes in the middle
  hi = jmin(hi, lo + 24);
  const float rh = jmax(16.f, (H - y0 - 12) / (hi - lo + 1)), x0 = 46;
  return { x0, y0, (W - x0 - 12) / rollSpan(), rh, lo, hi };
}
int RingsView::rollSpan() const { return getWidth() >= 470 ? 16 : 8; }   // steps a page: 8 upright, all 16 on its side
Rectangle<float> RingsView::rollCell(int step, int deg) const {
  const Roll R = roll(); const int c = step - page_ * rollSpan();
  return { R.x0 + c * R.cw, R.y0 + (R.hi - deg) * R.rh, R.cw, R.rh };
}
Rectangle<float> RingsView::genChip() const {
  const Focus F = focus();
  const float w = jmin(F.ri * 1.5f, GlyphArrangement::getStringWidth(theme().mono(11, 600), centre.gen) * 1.25f + 40);
  return Rectangle<float>(w, 34).withCentre({ cx_, cy_ + F.ri * 0.52f });
}
RingsView::Grid RingsView::grid() const {
  const float W = (float)getWidth(), H = (float)getHeight(); const int nr = nRings();
  int maxN = 16; for (int i = 0; i < nr; i++) maxN = jmax(maxN, st_.rings[i].n);
  Grid g; g.maxN = jmin(64, maxN);
  g.gx0 = jmin(124.f, W * 0.26f); g.gx1 = W - jmin(54.f, W * 0.12f);
  g.rowH = jmin(54.f, (H - 46) / nr);
  if (rowsUi()){ g.rowH = jmin(62.f, (H - 46) / nr); if (W < 470) g.gx0 = 106; }   // room for the name
  g.gy0 = jmax(30.f, (H - g.rowH * nr) / 2 + 8);
  g.cellW = (g.gx1 - g.gx0) / g.maxN;
  return g;
}
RingsView::Detail RingsView::detail(int n) const {
  const float W = (float)getWidth(), H = (float)getHeight();
  Detail d; d.x0 = jmin(110.f, W * 0.2f); d.x1 = W - 18; d.cw = (d.x1 - d.x0) / jmax(1, n);
  d.cy0 = jmax(36.f, H * 0.12f); d.ch = jmin(70.f, H * 0.15f); d.vy = d.cy0 + d.ch + jmax(18.f, H * 0.08f);
  d.ry = H - jmax(12.f, H * 0.06f); d.phh = jmax(18.f, H * 0.12f); d.py = d.ry - 18 - d.phh; d.vh = jmax(30.f, d.py - 24 - d.vy);
  return d;
}
float RingsView::ringRadius(int i) const { return rOut_ - (float)i * sp_ + (i >= 0 && i < euclid::MAX_RINGS ? pull_[(size_t)i] : 0.f); }
float RingsView::wobble(int i, double th) const {
  if (i < 0 || i >= (int)info.size() || i >= euclid::MAX_RINGS) return 0;
  const auto& I = info[(size_t)i]; if (!I.lfo1 && !I.lfo2) return 0;
  const float v = I.lfo1 ? st_.rings[i].lfo1 : st_.rings[i].lfo2;   // -1..1, as heard
  const float amp = sp_ * 0.17f * jlimit(0.4f, 1.f, I.depth);
  return amp * (0.5f * v + 0.5f * (0.35f + 0.65f * (v + 1) * 0.5f) * (float)std::sin(6 * th + wobAt_ * 2.4 + i));   // (it goes round while it plays)
}
Point<float> RingsView::stepPos(int i, int p, float tA, float tB, float& angle) const {
  const int n = nOf(i); const double vis = rot_[(size_t)i] - done_[(size_t)i];
  const double th = -TAU / 4 + TAU * (p + vis) / n;
  const float R = ringR(i) + wobble(i, th) * (1 - tA);
  const float px = cx_ + R * (float)std::cos(th), py = cy_ + R * (float)std::sin(th);
  const Grid G = grid(); const int col = modi(p + (int)std::lround(vis), n);
  Point<float> at(G.gx0 + (col + 0.5f) * G.cellW, G.gy0 + (i + 0.5f) * G.rowH);
  if (tA > 0 && rowsUi()){ float seen; at = cellNow(i, col, seen).getCentre(); }
  float x = lerpf(px, at.x, tA), y = lerpf(py, at.y, tA);
  angle = (float)lerpAng(th, -TAU / 4, tA);
  if (tB > 0 && i == selected){
    if (phone){ const auto c = rollCell(p, lanes.deg[(size_t)jlimit(0, 63, p)]).getCentre(); x = lerpf(x, c.x, tB); y = lerpf(y, c.y, tB); }
    else { const Detail D = detail(n); x = lerpf(x, D.x0 + (col + 0.5f) * D.cw, tB); y = lerpf(y, D.cy0 + D.ch / 2, tB); }
  }
  return { x, y };
}
Point<float> RingsView::stepCentre(int i, int p) const {
  if (i < 0 || i >= euclid::MAX_RINGS) return { cx_, cy_ };
  if (zoom_ == 3 && i == selected) return keyCentre(p);
  float a; return stepPos(i, p, zoom_ == 1 || zoom_ == 2 ? 1.f : 0.f, zoom_ == 2 ? 1.f : 0.f, a);
}
Rectangle<float> RingsView::laneArea(int lane) const {
  const int n = nOf(selected); const Detail D = detail(n); const float w = n * D.cw;
  if (lane == 0) return { D.x0, D.vy, w, D.vh };
  if (lane == 1) return { D.x0, D.py, w, D.phh };
  return { D.x0, D.ry - 10, w, 20 };
}
// ----- the rows that open -----
RingsView::Open RingsView::openGeo(int i) const {
  const float W = (float)getWidth(), H = (float)getHeight(); const int n = jmin(64, nOf(i)), nr = nRings();
  Open o; o.cols = W >= 470 && n > 16 ? 16 : 8; o.cw = (W - 2 * o.x0) / (float)o.cols;
  o.pages = (n + 31) / 32; o.from = 32 * jlimit(0, o.pages - 1, i == selected ? rowPage_ : 0);
  o.lines = (jmin(32, n) + o.cols - 1) / o.cols;
  // the other rows keep a finger's height while they can, then the lines give, then the rows
  const float room = H - ROW_TOP - 8 - ROW_HEAD - ROW_FOOT, rest = (float)(nr - 1);
  o.lh = jlimit(38.f, 54.f, (room - 44 * rest) / (float)o.lines);
  if ((float)o.lines * o.lh + 22 * rest > room) o.lh = jmax(24.f, (room - 22 * rest) / (float)o.lines);
  o.h = ROW_HEAD + (float)o.lines * o.lh + ROW_FOOT;
  return o;
}
void RingsView::rowsTo(std::array<float, euclid::MAX_RINGS>& y, std::array<float, euclid::MAX_RINGS>& h) const {
  const int nr = nRings(), sel = jlimit(0, nr - 1, selected);
  if (!open_ || !rowsUi()){ const Grid G = grid(); for (int i = 0; i < euclid::MAX_RINGS; i++){ y[(size_t)i] = G.gy0 + (float)i * G.rowH; h[(size_t)i] = G.rowH; } return; }
  const Open o = openGeo(sel); const float H = (float)getHeight(), room = H - ROW_TOP - 8;
  const float ch = nr > 1 ? jlimit(18.f, 50.f, (room - o.h) / (float)(nr - 1)) : 0.f;
  float at = ROW_TOP + jmax(0.f, (room - o.h - ch * (float)(nr - 1)) * 0.25f);
  for (int i = 0; i < euclid::MAX_RINGS; i++){ y[(size_t)i] = at; h[(size_t)i] = i == sel ? o.h : ch; at += h[(size_t)i]; }
}
void RingsView::rowsSettle(){
  rowsTo(ry_, rh_); for (int i = 0; i < euclid::MAX_RINGS; i++) ro_[(size_t)i] = open_ && rowsUi() && i == selected ? 1.f : 0.f;
  rowsSet_ = true; lastY_ = getY();
}
void RingsView::moved(){   // the screen above or below it changed: the rows stay where they are on the glass, and glide from there
  const int dy = getY() - lastY_; lastY_ = getY(); for (auto& y : ry_) y -= (float)dy;
}
void RingsView::openRow(bool on){
  if (on == open_ || (on && !rowsUi())) return;
  open_ = on; rowPage_ = 0; drag_ = Drag::None; down_ = false;
  if (onRow) onRow(on);
  repaint();
}
Rectangle<float> RingsView::cellNow(int i, int col, float& seen) const {
  const Grid G = grid(); const size_t q = (size_t)jlimit(0, euclid::MAX_RINGS - 1, i); const float o = ro_[q];
  Rectangle<float> c(G.gx0 + (float)col * G.cellW, ry_[q], G.cellW, jmin(rh_[q], G.rowH));
  seen = 1;
  if (o <= 0.001f) return c;
  const Open n = openGeo(i); const int k = col - n.from; if (k < 0 || k >= 32) seen = 1 - o;
  const int kk = modi(k, 32);
  const Rectangle<float> d(n.x0 + (float)(kk % n.cols) * n.cw, ry_[q] + ROW_HEAD + (float)(kk / n.cols) * n.lh, n.cw, n.lh);
  return { lerpf(c.getX(), d.getX(), o), lerpf(c.getY(), d.getY(), o), lerpf(c.getWidth(), d.getWidth(), o), lerpf(c.getHeight(), d.getHeight(), o) };
}
Rectangle<float> RingsView::rowArea(int i) const {
  std::array<float, euclid::MAX_RINGS> y, h; rowsTo(y, h); const size_t q = (size_t)jlimit(0, euclid::MAX_RINGS - 1, i);
  return { 0, y[q], (float)getWidth(), h[q] };
}
Rectangle<float> RingsView::openCell(int step) const {
  const int i = jlimit(0, nRings() - 1, selected); const Open o = openGeo(i); const auto a = rowArea(i);
  const int k = modi(step + (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]), nOf(i)) - o.from; if (k < 0 || k >= 32) return {};
  return { o.x0 + (float)(k % o.cols) * o.cw, a.getY() + ROW_HEAD + (float)(k / o.cols) * o.lh, o.cw, o.lh };
}
Rectangle<float> RingsView::rowHead(int part) const {   // from the right: its piano roll (if it plays notes), S, M, its other page; the rest is its name
  return headPart(rowArea(jlimit(0, nRings() - 1, selected)).withHeight(ROW_HEAD), part, openGeo(selected).pages > 1);
}
Rectangle<float> RingsView::rollHead(int part) const { return headPart({ 0, 2, (float)getWidth(), ROW_HEAD }, part, false); }
Rectangle<float> RingsView::headPart(Rectangle<float> r, int part, bool pages) const {
  r = r.reduced(8, 4);
  Rectangle<float> nt; if (melodic){ nt = r.removeFromRight(46); r.removeFromRight(6); }
  const auto so = r.removeFromRight(40); r.removeFromRight(6);
  const auto mu = r.removeFromRight(40); r.removeFromRight(6);
  Rectangle<float> pg; if (pages){ pg = r.removeFromRight(62); r.removeFromRight(6); }
  return part == Notes ? nt : part == Solo ? so : part == Mute ? mu : part == Pages ? pg : r;
}
std::vector<int> RingsView::rowChips() const {
  std::vector<int> c;
  if (!more_){ if (face == 1 && melodic) c.push_back(Pitch); c.insert(c.end(), { Velocity, Chance, Repeats }); }
  else { const bool hand = st_.rings[jlimit(0, euclid::MAX_RINGS - 1, selected)].mode == (int32_t)euclid::Mode::Grid; if (hand || apart(Gate)) c.push_back(Gate); if (hand && synth) c.push_back(Timbre); c.insert(c.end(), { LaneA, LaneB }); }   // (a generator's steps have no length or timbre of their own)
  c.push_back(-1);
  return c;
}
Rectangle<float> RingsView::rowChip(int k) const {
  const int n = (int)rowChips().size(); const float gap = 5, w = ((float)getWidth() - 12 - gap * (float)(n - 1)) / (float)n;
  if (zoom_ == 3 && tabsAt() <= 0) return { 6, 7 + (float)k * chipStep(), TABS_W, chipStep() - gap };   // on its side: down the side of the big ring, over M and S
  return { 6 + (float)k * (w + gap), 7, w, 36 };
}
float RingsView::chipStep() const { const Big& B = big(); const float n = (float)rowChips().size(), y = B.h - B.in - B.keyH - 7; return jmin(jlimit(44.f, 49.f, (y - 44) / n), y / n); }
float RingsView::laneU(int lane, int s) const {
  if (apart(lane)) return 1;   // (what the step has isn't what plays)
  const size_t p = (size_t)jlimit(0, 63, s);
  switch (lane){
    case Velocity: return jlimit(0.f, 1.f, lanes.vel[p]); case Chance: return jlimit(0.f, 1.f, lanes.prob[p]);
    case Repeats: return (float)(repeatIndex(lanes.rat[p]) + 1) / (float)REPEATS; case Gate: return lanes.gate[p] <= 0 ? -1.f : (float)lanes.gate[p] / (float)(GATES - 1);
    case Timbre: return lanes.tim[p]; case LaneA: return lanes.la[p]; case LaneB: return lanes.lb[p];
    default: return jlimit(0.f, 1.f, (float)lanes.deg[p] / 21.f);   // (three octaves of a scale)
  }
}
static String noteName(int m);
static const char* const GN[RingsView::GATES] = { "AUTO", "1/4", "1/2", "1", "2", "4", "8", "16", "TIE" };
String RingsView::innerText(int lane, int k) const {
  const auto& I = innerOf(lane); const size_t q = (size_t)jlimit(0, 31, k); const float v = I.v[q];
  return lane == Pitch ? noteName(I.note[q]) : lane == Velocity ? String(roundToInt(v * 127)) : lane == Chance ? String(roundToInt(v * 100)) : lane == Repeats ? "x" + String(jmax(1, roundToInt(v))) : String(GN[jlimit(0, GATES - 1, roundToInt(v))]);
}
String RingsView::laneText(int lane, int s) const {
  const size_t p = (size_t)jlimit(0, 63, s); auto pc = [](float v){ return v < 0 ? String("-") : String(roundToInt(v * 100)) + "%"; };
  switch (lane){
    case Velocity: return String(roundToInt(lanes.vel[p] * 127)); case Chance: return pc(lanes.prob[p]);
    case Repeats: return "x" + String(jmax(1, lanes.rat[p])); case Gate: return GN[jlimit(0, GATES - 1, lanes.gate[p])];
    case Timbre: return pc(lanes.tim[p]); case LaneA: return pc(lanes.la[p]); case LaneB: return pc(lanes.lb[p]);
    default: return noteName(lanes.note[p]);
  }
}
void RingsView::forget(int ring){
  for (int i = 0; i < euclid::MAX_RINGS; i++) if (ring < 0 || i == ring){ hn_[(size_t)i].fill(0); hc_[(size_t)i].fill(0); hg_[(size_t)i].fill(-1); }
}
String RingsView::noteText(int i, int p) const {
  if (i < 0 || i >= euclid::MAX_RINGS || p < 0 || p >= 64) return {};
  if (i == selected && (melodic || oneNote)) return noteName(lanes.note[(size_t)p]);
  const int n = hn_[(size_t)i][(size_t)p];
  return n ? noteName(n) + (hc_[(size_t)i][(size_t)p] > 1 ? "+" : "") : String();
}
// a hit's tab says what's written on it; where that's only a height, what isn't usual about it is
String RingsView::stepLabel(int i, int p) const {
  const size_t q = (size_t)jlimit(0, 63, p);
  if (rowLane != Velocity && rowLane != Pitch) return apart(rowLane) ? String() : laneText(rowLane, p);
  if (face == 1) if (const String n = noteText(i, p); n.isNotEmpty()) return n;
  return lanes.prob[q] < 0.995f && !apart(Chance) ? laneText(Chance, p) : lanes.rat[q] > 1 && !apart(Repeats) ? laneText(Repeats, p) : String();
}
int RingsView::stepUnder(Point<float> p) const {
  if (zoom_ == 1){ const Hit h = hitTest(p); return h.part == Part::Cell ? h.step : -1; }
  if (zoom_ == 3){   // round the ring, wherever between its middle and the glass's edge the finger wanders
    if (p.getDistanceFrom({ cx_, cy_ }) < focus().ri * 0.6f) return -1;
    const size_t i = (size_t)jlimit(0, euclid::MAX_RINGS - 1, selected); return modi((int)std::lround(angleSteps(p, (int)i) - (rot_[i] - done_[i])), nOf((int)i));
  }
  if (rollUp()){ const Roll R = roll(); const int s = page_ * rollSpan() + (int)std::floor((p.x - R.x0) / R.cw); return p.x >= R.x0 && s < jmin(nOf(selected), (page_ + 1) * rollSpan()) ? s : -1; }
  return -1;
}

Rectangle<float> RingsView::muteChip(int i, bool solo) const {
  if (rowsUi()){
    return open_ && i == selected ? rowHead(solo ? Solo : Mute) : Rectangle<float>();   // (a closed row opens: the ring keys mute and solo)
  }
  const Grid G = grid(); const float y = G.gy0 + (i + 0.5f) * G.rowH;
  return { G.gx0 - 46 + (solo ? 22.f : 0.f), y - 10, 19, 20 };
}
void RingsView::setZoom(int z){
  z = jlimit(0, 3, z);
  if (z == 2 && rowsUi() && !melodic){ toRow(); return; }   // no notes to draw: its row
  if (z == zoom_) return;
  zoom_ = z; drag_ = Drag::None; down_ = false;
  if (z == 2 && rowsUi()) open_ = true;             // the piano roll, then its row, then all of them: a step back each
  if (z == 0 || z == 3) open_ = false;
  place();
  if (onZoom) onZoom(z);
}
void RingsView::toRow(){
  if (!rowsUi()) return;
  if (zoom_ == 1){ openRow(true); return; }
  zoom_ = 1; open_ = true; rowPage_ = 0; drag_ = Drag::None; down_ = false; place();
  if (onZoom) onZoom(1);
}

// ----- each frame -----
void RingsView::flash(){ keptAt_ = euclid::LiveBus::wallNow(); repaint(); }
void RingsView::touchMacro(int k, bool down){ macK_ = k; macDown_ = down; macAt_ = euclid::LiveBus::wallNow(); repaint(); }
float RingsView::macroLit(int i) const {
  if (macK_ < 0 || macK_ > 3) return 0;
  const float a = macDown_ ? 1.f : (float)jlimit(0.0, 1.0, 1 - (now_ - macAt_) / 1.2);
  if (a <= 0) return 0;
  const bool moved = i < (int)info.size() && info[(size_t)i].mac[(size_t)macK_] > 0;
  return moved ? a : -a;
}
// a macro in hand: each ring it moves glows in its colour (as much as it's turned up), with what it turns on its top;
// the rest step back
void RingsView::drawMacro(Graphics& g, float tA){
  if (macK_ < 0 || tA > 0.5f) return;
  const Theme& T = theme(); const Colour mc = T.knob(macK_); const float v = macro[(size_t)macK_];
  bool any = false;
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++){
    const float lit = macroLit(i); if (lit <= 0) continue; any = true;
    const float R = ringR(i), a = lit * (1 - tA * 2), d = info[(size_t)i].mac[(size_t)macK_];
    g.setColour(mc.withAlpha(0.16f * a)); g.drawEllipse(cx_ - R, cy_ - R, 2 * R, 2 * R, jmax(6.f, sp_ * 0.55f));
    g.setColour(mc.withAlpha((0.35f + 0.6f * v * d) * a)); g.drawEllipse(cx_ - R, cy_ - R, 2 * R, 2 * R, 1.5f + 2.5f * v * d);
    const String t = "M" + String(macK_ + 1) + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + info[(size_t)i].macTo[(size_t)macK_].toUpperCase();
    g.setFont(T.mono(9, 700)); const float w = jmin((float)getWidth() * 0.8f, GlyphArrangement::getStringWidth(g.getCurrentFont(), t) + 16);
    auto pill = Rectangle<float>(w, 16).withCentre({ cx_, cy_ - R });
    g.setColour(Colour(0xff0A0B0E).withAlpha(0.9f * a)); g.fillRoundedRectangle(pill, 8);
    g.setColour(mc.withAlpha(a)); g.drawRoundedRectangle(pill.reduced(0.5f), 8, 1); g.drawText(t, pill, Justification::centred, true);
  }
  if (!any && macroLit(0) != 0){   // nothing to move yet: say so
    const float a = std::abs(macroLit(0)); g.setFont(T.mono(10, 700)); const String t = "M" + String(macK_ + 1) + " MOVES NOTHING YET: ROUTE IT IN A RING'S MOD PAGE";
    auto pill = Rectangle<float>(jmin((float)getWidth() - 20, GlyphArrangement::getStringWidth(g.getCurrentFont(), t) + 24), 24).withCentre({ getWidth() / 2.f, 30 });
    g.setColour(Colour(0xff0A0B0E).withAlpha(0.92f * a)); g.fillRoundedRectangle(pill, 12); g.setColour(mc.withAlpha(a)); g.drawRoundedRectangle(pill.reduced(0.5f), 12, 1);
    g.drawFittedText(t, pill.toNearestInt(), Justification::centred, 1, 0.7f);
  }
}
// the sound face's scope, round, behind the pad's dot: the wave held still on its note (a sample ring: the sample laid
// round like a record, the part that plays bright, a playhead on each hit), its spectrum round the circle (low at the
// top, going clockwise; the note's harmonics marked), or XY (the wave against itself a quarter cycle on). Its readout
// says the note and the view: tap it for the next
void RingsView::drawScope(Graphics& g, float cx, float cy, float pr, float alpha, Colour col, double heard){
  const Theme& T = theme(); const int sel = jlimit(0, euclid::MAX_RINGS - 1, selected);
  float hz = wHz_[(size_t)sel]; int N = wbufN_; const float* b = wbuf_.data();
  const float whole = pr; pr *= 1 - 2 * DIP * dip();   // (ducked: smaller, more than the ring round it)
  float pk = 0; for (int k = jmax(0, N - 1024); k < N; k++) pk = jmax(pk, std::abs(b[k]));
  if ((N < 2048 || pk < 0.01f) && whold_.size() == 2048 && now_ - wheldAt_ < 2.5){   // just stopped: the last wave heard, fading
    b = whold_.data(); N = 2048; hz = wheldHz_; alpha *= (float)jlimit(0.0, 1.0, 1 - (now_ - wheldAt_ - 0.4) / 2.1); pk = 0; for (int k = 1024; k < N; k++) pk = jmax(pk, std::abs(b[k]));
  }
  const bool live = N >= 2048 && pk > 0.0015f;
  const bool rec = scopeMode == 0 && !sample.peaks.empty() && sample.dur > 0;
  String view = scopeMode == 1 ? "SPECTRUM" : scopeMode == 2 ? "XY" : rec ? "SAMPLE" : "WAVE";
  if (rec){   // the sample, round: its peaks as bars out from a circle, the part that plays bright
    const int P = (int)sample.peaks.size(); const float r0 = pr * 0.5f, len = pr * 0.36f;
    const double s0 = sample.start / sample.dur, s1 = sample.end > 0 ? sample.end / sample.dur : 1.0;
    for (int k = 0; k < P; k++){
      const double u = (k + 0.5) / P, th = -TAU / 4 + TAU * u; const float v = jmax(0.015f, sample.peaks[(size_t)k]);
      const bool in = u >= s0 && u <= s1; const float c = (float)std::cos(th), s = (float)std::sin(th);
      g.setColour(col.withAlpha((in ? 0.85f : 0.22f) * alpha));
      g.drawLine(cx + c * (r0 - v * len * 0.35f), cy + s * (r0 - v * len * 0.35f), cx + c * (r0 + v * len), cy + s * (r0 + v * len), jmax(1.2f, (float)(TAU * r0 / P) * 0.62f));
    }
    for (double u : { s0, s1 }) if (u > 0.0005 && u < 0.9995){   // where it starts and stops
      const double th = -TAU / 4 + TAU * u; g.setColour(T.sText.withAlpha(0.7f * alpha));
      g.drawLine(cx + (float)std::cos(th) * (r0 - 10), cy + (float)std::sin(th) * (r0 - 10), cx + (float)std::cos(th) * (r0 + len + 6), cy + (float)std::sin(th) * (r0 + len + 6), 1.5f);
    }
    double at = -1; for (const auto& F : flash_[(size_t)sel]) if (F.at <= heard && F.at > at) at = F.at;   // the last hit: where it's got to
    if (at >= 0){
      const double pos = sample.start + (heard - at) * sample.rate, stop = sample.end > 0 ? sample.end : sample.dur;
      if (pos < stop){ const double th = -TAU / 4 + TAU * pos / sample.dur; g.setColour(Colours::white.withAlpha(0.85f * alpha));
        g.drawLine(cx + (float)std::cos(th) * (r0 - 14), cy + (float)std::sin(th) * (r0 - 14), cx + (float)std::cos(th) * (r0 + len + 10), cy + (float)std::sin(th) * (r0 + len + 10), 2.f); }
    }
  } else if (scopeMode == 0 && live){   // the wave, held still on its note, round a circle
    const double Pd = hz > 0 ? waveRate / hz : 0; double t0, win; bool closed = false;
    if (Pd > 4 && Pd < 700){
      const int K = jlimit(1, 6, (int)std::ceil(260 / Pd)); win = K * Pd; closed = true;
      const int s0 = jmax(1, (int)(N - win - Pd - 4)); int m = s0; float mv = -2;
      for (int k = s0; k < s0 + (int)Pd && k < N - 1; k++) if (b[k] > mv){ mv = b[k]; m = k; }
      t0 = m;
    } else { win = 900; t0 = N - win - 2; for (int k = (int)t0; k > N - win - 500 && k > 1; k--) if (b[k - 1] <= 0 && b[k] > 0){ t0 = k; break; } }
    const float r0 = pr * 0.56f, amp = pr * 0.32f / jmax(pk, 0.05f); Path w; const int M = 240;
    for (int k = 0; k <= M; k++){
      const double p = t0 + win * k / M; const int q = jlimit(0, N - 2, (int)p); const float fr = (float)(p - q);
      float v = b[q] + (b[q + 1] - b[q]) * fr; if (!closed){ const float u = (float)k / M; v *= jmin(1.f, u / 0.06f, (1 - u) / 0.06f); }
      const double th = -TAU / 4 + TAU * k / M; const float rr = r0 + jlimit(-pr * 0.45f, pr * 0.4f, v * amp);
      const Point<float> pt(cx + rr * (float)std::cos(th), cy + rr * (float)std::sin(th)); if (k == 0) w.startNewSubPath(pt); else w.lineTo(pt);
    }
    w.closeSubPath();
    g.setColour(col.withAlpha(0.12f * alpha)); g.fillPath(w);
    g.setColour(col.withAlpha(0.22f * alpha)); g.strokePath(w, PathStrokeType(5.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(col.withAlpha(0.95f * alpha)); g.strokePath(w, PathStrokeType(1.8f, PathStrokeType::curved, PathStrokeType::rounded));
  } else if (scopeMode == 1){   // the spectrum, round: low at the top, clockwise to high
    const float lo = 30, hi = (float)jmin(16000.0, waveRate / 2), lx = std::log(lo), span = std::log(hi) - lx, r0 = pr * 0.42f, len = pr * 0.46f;
    if (hz > 0) for (int h = 1; h <= 32 && h * hz < hi; h++){   // where this note's harmonics are
      const double th = -TAU / 4 + TAU * (std::log(h * hz) - lx) / span; g.setColour(T.sText.withAlpha((h == 1 ? 0.35f : 0.12f) * alpha));
      g.drawLine(cx + (float)std::cos(th) * (r0 - 8), cy + (float)std::sin(th) * (r0 - 8), cx + (float)std::cos(th) * (r0 + len), cy + (float)std::sin(th) * (r0 + len), 1.f);
    }
    g.setColour(T.sLine.withAlpha(alpha)); g.drawEllipse(cx - r0, cy - r0, 2 * r0, 2 * r0, 1);
    if (live){
      std::vector<std::complex<float>> a(2048); for (int k = 0; k < 2048; k++){ const float wn = 0.5f - 0.5f * std::cos(2 * MathConstants<float>::pi * k / 2047); a[(size_t)k] = { b[k] * wn, 0 }; }
      scope::fft(a);
      const int B = 120; const double bin = waveRate / 2048; Path sp; float first = 0;
      for (int k = 0; k <= B; k++){
        const double f0 = std::exp(lx + span * k / B), f1 = std::exp(lx + span * (k + 1) / B);
        const int i0 = jlimit(1, 1023, (int)(f0 / bin)), i1 = jlimit(i0 + 1, 1024, (int)std::ceil(f1 / bin));
        float m = 0; for (int q = i0; q < i1; q++) m = jmax(m, std::abs(a[(size_t)q]));
        const float db = 20 * std::log10(jmax(1e-7f, m / 512)), v = jlimit(0.f, 1.f, (db + 84) / 78);
        const double th = -TAU / 4 + TAU * k / B; const float rr = r0 + v * len;
        const Point<float> pt(cx + rr * (float)std::cos(th), cy + rr * (float)std::sin(th)); if (k == 0){ sp.startNewSubPath(pt); first = rr; } else sp.lineTo(pt);
      }
      (void)first; Path fill = sp; fill.lineTo(cx + r0 * (float)std::cos(-TAU / 4 + TAU), cy + r0 * (float)std::sin(-TAU / 4 + TAU));
      g.setColour(col.withAlpha(0.18f * alpha)); g.fillPath(fill);
      g.setColour(col.withAlpha(0.95f * alpha)); g.strokePath(sp, PathStrokeType(1.6f));
    }
  } else if (scopeMode == 2 && live){   // XY: the wave against itself a quarter cycle on
    const double Pd = hz > 0 ? waveRate / hz : 48; const int d = jmax(1, (int)std::lround(Pd / 4)), n = jmin(N - d - 1, jmax(1024, (int)(Pd * 3)));
    const int s0 = N - d - n; float m = 0.05f; for (int k = s0; k < N; k++) m = jmax(m, std::abs(b[k]));
    const float R = pr * 0.62f / m; Path xy;
    for (int k = 0; k < n; k++){ const Point<float> pt(cx + jlimit(-1.1f, 1.1f, b[s0 + k]) * R, cy - jlimit(-1.1f, 1.1f, b[s0 + k + d]) * R); if (k == 0) xy.startNewSubPath(pt); else xy.lineTo(pt); }
    g.setColour(col.withAlpha(0.85f * alpha)); g.strokePath(xy, PathStrokeType(1.3f));
  }
  // the readout: the note and the view (tap: the next)
  const String txt = (hz > 0 && live ? scope::noteOfHz(hz) + "  " + (hz < 1000 ? String(hz, 1) : String((int)hz)) + " HZ  " : String()) + view;
  const String said = txt + juce::String(juce::CharPointer_UTF8("  \xe2\x96\xbe")); const auto pill = scopeFrame(said, cx, cy, whole); g.setFont(T.mono(10, 700));
  g.setColour(Colour(0xff0E0F12).withAlpha(0.92f * alpha)); g.fillRoundedRectangle(pill, 12);
  g.setColour(col.withAlpha(0.6f * alpha)); g.drawRoundedRectangle(pill.reduced(0.5f), 12, 1);
  g.setColour(T.sText.withAlpha(alpha)); spaced(g, said, pill.reduced(9, 0), Justification::centred, 1.1f);
}
// its frame: the words as they're drawn, with the room between the letters, and 9 at each end
juce::Rectangle<float> RingsView::scopeFrame(const String& said, float cx, float cy, float pr) const {
  const auto most = scopePill(cx, cy, pr);
  return most.withSizeKeepingCentre(jmin(most.getWidth(), GlyphArrangement::getStringWidth(theme().mono(10, 700), said) + 1.1f * (float)said.length() + 18), most.getHeight());
}
// the logistic map's bifurcation diagram: across, order to chaos as the dial goes (one steady value, then 2, 4, 8, then
// the cloud); up, where x goes. Drawn into an image once for a size and colour
void RingsView::drawChaos(Graphics& g, float pr, float alpha, Colour col){
  const float h = pr * 1.4f; const int key = (int)h * 64 + (int)(col.getARGB() % 61);
  const float sc = 2;
  if (key != chaosKey_ || !chaosImg_.isValid()){
    chaosKey_ = key; const int W = jmax(8, (int)(h * sc)), H = W;
    chaosImg_ = Image(Image::ARGB, W, H, true);
    Image::BitmapData px(chaosImg_, Image::BitmapData::writeOnly);
    const int cols = jmin(W, 240);
    for (int k = 0; k < cols; k++){
      const double c = (k + 0.5) / cols, r = euclid::Engine::logisticR(c); double x = 0.5;
      for (int it = 0; it < 300; it++) x = r * x * (1 - x);
      for (int it = 0; it < 90; it++){
        x = r * x * (1 - x);
        const int X = jlimit(0, W - 2, (int)(c * (W - 1))), Y = jlimit(0, H - 2, (int)((1 - x) * (H - 2)));
        for (int dx = 0; dx < 2; dx++) for (int dy = 0; dy < 2; dy++){
          const Colour was = px.getPixelColour(X + dx, Y + dy);
          px.setPixelColour(X + dx, Y + dy, col.withAlpha(jmin(1.f, was.getFloatAlpha() + 0.5f)));
        }
      }
    }
  }
  g.setOpacity(alpha * 0.85f);
  g.drawImage(chaosImg_, Rectangle<float>(cx_ - h / 2, cy_ - h / 2, h, h), RectanglePlacement::stretchToFit);
  g.setOpacity(1);
  const float px = cx_ + (centre.x * 2 - 1) * pr * 0.7f;   // where the dial is: a line through it
  g.setColour(col.withAlpha(0.45f * alpha)); g.fillRect(px - 0.75f, cy_ - h / 2, 1.5f, h);
  const String v = centre.value == "STEADY" || centre.value == "CHAOS" ? centre.value : "PERIOD " + centre.value;
  g.setFont(theme().mono(10.5f, 700)); const float w = GlyphArrangement::getStringWidth(g.getCurrentFont(), v) + 22;
  auto pill = Rectangle<float>(w, 22).withCentre({ cx_ - jmax(w / 2 + 8, pr * 0.42f), cy_ - pr * 0.66f });   // top left, clear of the axis words
  g.setColour(Colour(0xff0E0F12).withAlpha(alpha)); g.fillRoundedRectangle(pill, 11);
  g.setColour(col.withAlpha(alpha)); g.drawRoundedRectangle(pill.reduced(0.5f), 11, 1);
  g.setColour(theme().sText.withAlpha(alpha)); spaced(g, v, pill, Justification::centred, 1.2f);
}
// each ring's sound now, as a wave round its circle: a few cycles of its note held still (from a peak, so it doesn't
// drift), or the latest 20 ms from a rising zero for a drum; scaled by how loud the ring has been lately
void RingsView::readWaves(){
  if (!readWave){ for (auto& w : wave_) w.fill(0); return; }
  const int nr = jmin(st_.nRings, euclid::MAX_RINGS); float b[2048];
  for (int i = 0; i < nr; i++){
    float hz = 0; const int got = readWave(i, b, 2048, hz); auto& W = wave_[(size_t)i];
    if (got < 2048){ W.fill(0); continue; }
    float pk = 0; for (int k = 1024; k < 2048; k++) pk = jmax(pk, std::abs(b[k]));
    wPeak_[(size_t)i] = pk > wPeak_[(size_t)i] ? pk : wPeak_[(size_t)i] * 0.94f + pk * 0.06f; wHz_[(size_t)i] = hz;
    if (pk < 0.0015f){ W.fill(0); continue; }
    const double P = hz > 0 ? waveRate / hz : 0; double t0, win;
    if (P > 4 && P < 900){
      const int K = jlimit(1, 24, (int)std::ceil(900 / P)); win = K * P;
      const int s0 = jmax(1, (int)(2048 - win - P - 4)); int m = s0; float mv = -2;
      for (int k = s0; k < s0 + (int)P && k < 2047; k++) if (b[k] > mv){ mv = b[k]; m = k; }
      t0 = m;
    } else {
      win = 960; t0 = 2048 - win - 2;
      for (int k = (int)t0; k > 2048 - win - 600 && k > 1; k--) if (b[k - 1] <= 0 && b[k] > 0){ t0 = k; break; }
    }
    const float gain = 1.f / jmax(wPeak_[(size_t)i], 0.22f);
    for (int k = 0; k <= WV; k++){
      const double p = t0 + win * k / WV; const int q = jlimit(0, 2046, (int)p); const float fr = (float)(p - q);
      const float v = b[q] + (b[q + 1] - b[q]) * fr, u = (float)k / WV, taper = jmin(1.f, u / 0.05f, (1 - u) / 0.05f);
      W[(size_t)k] = jlimit(-1.f, 1.f, v * gain) * taper * taper * (3 - 2 * taper);
    }
  }
  for (int i = nr; i < euclid::MAX_RINGS; i++) wave_[(size_t)i].fill(0);
  // the selected ring's scope: its last 2048 samples
  const int sel = jlimit(0, euclid::MAX_RINGS - 1, selected); float hz = 0;
  if (zoom_ == 3 && face == 2){
    wbuf_.resize(2048); wbufN_ = readWave(sel, wbuf_.data(), 2048, hz);
    float pk = 0; for (int k = 1024; k < wbufN_; k++) pk = jmax(pk, std::abs(wbuf_[(size_t)k]));
    if (wbufN_ >= 2048 && pk > 0.01f){ whold_ = wbuf_; wheldAt_ = now_; wheldHz_ = hz; }   // a sound: kept, to fade after it stops
  }
}
void RingsView::frame(){
  dropLost();
  now_ = euclid::LiveBus::wallNow();
  const double dt = lastFrame_ > 0 ? jlimit(0.0, 0.05, now_ - lastFrame_) : 0.0; lastFrame_ = now_; if (st_.playing || !rowsUi()) wobAt_ += dt;
  euclid::LiveState s;
  if (bus_.read(s)){
    if (rowsUi() && have_ && zoom_ == 0 && !s.playing && !st_.playing && s.nRings == st_.nRings){   // stopped and silent, what the LFOs go on doing isn't drawn: the rings stand still (the plugin's go on, as ever)
      bool any = false; for (int i = 0; i < euclid::MAX_RINGS; i++) any = any || sounding(i);
      if (!any) for (int i = 0; i < euclid::MAX_RINGS; i++){ auto& a = s.rings[i]; const auto& b = st_.rings[i]; a.lfo1 = b.lfo1; a.lfo2 = b.lfo2; a.duck = b.duck; std::copy(std::begin(b.route), std::end(b.route), std::begin(a.route)); } }
    const int before = st_.nRings; st_ = s; have_ = true;
    if (s.nRings != before) resized();
  }
  if (sub_ < 0) sub_ = bus_.subscribe();
  readWaves();
  euclid::LiveEvent e;
  while (sub_ >= 0 && bus_.pop(sub_, e))
    if (e.type == euclid::LiveType::Hit && e.ring < euclid::MAX_RINGS){
      auto& n = flashN_[e.ring]; flash_[e.ring][(size_t)(n++ % 16)] = Flash{ e.at, e.step, e.vel };
      if (e.step >= 0 && e.step < 64){   // the note on that step (a chord: its lowest, and that there are more)
        auto& hn = hn_[e.ring][(size_t)e.step]; auto& hc = hc_[e.ring][(size_t)e.step]; auto& hg = hg_[e.ring][(size_t)e.step];
        if (e.gs != hg || hn == 0){ hn = e.note; hc = 1; hg = e.gs; } else if (e.note != hn){ hc = 2; hn = jmin(hn, e.note); }
      }
    }
  if (rowsUi()) followMoves();
  const double zt = zoom_ == 3 ? 0.0 : (double)zoom_;
  zf_ += (zt - zf_) * jmin(1.0, dt * 7.5); if (std::abs(zt - zf_) < 0.002) zf_ = zt;
  {   // the big ring comes with a spring; its faces cross-fade
    const double ft = zoom_ == 3 ? 1.0 : 0.0;
    fzv_ += ((ft - fz_) * 190 - fzv_ * 21) * dt; fz_ += fzv_ * dt;
    if (std::abs(ft - fz_) < 5e-4 && std::abs(fzv_) < 1e-3){ fz_ = ft; fzv_ = 0; }
    const float k = (float)jmin(1.0, dt * 9);
    pf_ += ((pulled() ? 1.f : 0.f) - pf_) * k;
    nf_ += ((face == 1 ? 1.f : 0.f) - nf_) * k; sf_ += ((face == 2 ? 1.f : 0.f) - sf_) * k;
    { const int in = inner(); if (in >= 0){ if (in != innerWas_ && if_ > 0.4f) if_ = 0.4f; innerWas_ = in; } if_ += ((in >= 0 ? 1.f : 0.f) - if_) * k; if (std::abs((in >= 0 ? 1.f : 0.f) - if_) < 0.01f) if_ = in >= 0 ? 1.f : 0.f; }
    const float g = (float)jmin(1.0, dt * 11);
    auto to = [g](float& v, float there){ v += (there - v) * g; if (std::abs(there - v) < 0.01f) v = there; };   // (all the way: in floats the last hair is never crossed, and nothing would count as still again)
    to(cx_, gcx_); to(cy_, gcy_); to(rOut_, grOut_); to(hubR_, ghubR_); to(sp_, gsp_);
  }
  if (rowsUi()){   // the rows glide to where they're going
    if (face != lastFace_ || melodic != lastMel_){ lastFace_ = face; lastMel_ = melodic; if (face == 1 && melodic){ rowLane = Pitch; more_ = false; } else if (rowLane == Pitch) rowLane = Velocity; }
    const bool steps = st_.rings[jlimit(0, euclid::MAX_RINGS - 1, selected)].mode == (int32_t)euclid::Mode::Grid;
    if ((rowLane == Timbre && (!synth || !steps)) || (rowLane == Gate && !steps && !apart(Gate))) rowLane = Velocity;
    if (open_){   // more than 32 steps: the page the playhead is on, unless one was chosen lately
      const auto& L = st_.rings[jlimit(0, euclid::MAX_RINGS - 1, selected)]; const int pages = (jmin(64, nOf(selected)) + 31) / 32;
      if (pages > 1 && st_.playing && L.pos >= 0 && !down_ && now_ - rowPageAt_ > 4) rowPage_ = L.pos / 32;
      rowPage_ = jlimit(0, pages - 1, rowPage_);
    }
    if (!rowsSet_ || zoom_ == 0 || zoom_ == 3) rowsSettle();
    else {
      std::array<float, euclid::MAX_RINGS> y, h; rowsTo(y, h); const float k = 1 - (float)std::exp(-dt * 24);
      for (size_t i = 0; i < y.size(); i++){
        const float o = open_ && (int)i == selected ? 1.f : 0.f;
        ry_[i] += (y[i] - ry_[i]) * k; rh_[i] += (h[i] - rh_[i]) * k; ro_[i] += (o - ro_[i]) * k;
        if (std::abs(y[i] - ry_[i]) < 0.2f) ry_[i] = y[i]; if (std::abs(h[i] - rh_[i]) < 0.2f) rh_[i] = h[i]; if (std::abs(o - ro_[i]) < 0.004f) ro_[i] = o;
      }
    }
  }
  for (int i = 0; i < euclid::MAX_RINGS; i++){
    const bool held = (drag_ == Drag::Rotate || drag_ == Drag::Pull || drag_ == Drag::RowRotate) && ring_ == i;
    if (spin_[(size_t)i] != 0 && !held){
      rot_[(size_t)i] += spin_[(size_t)i] * dt; spin_[(size_t)i] *= std::exp(-dt * 1.6);
      commitRotation(i);
      if (std::abs(spin_[(size_t)i]) < 0.7) spin_[(size_t)i] = 0;
    } else if (!held){
      const double d = done_[(size_t)i] - rot_[(size_t)i];
      rot_[(size_t)i] += d * jmin(1.0, dt * 14);
      if (std::abs(d) < 1e-3){ rot_[(size_t)i] = 0; done_[(size_t)i] = 0; }
    }
    if (!(drag_ == Drag::Pull && ring_ == i)) pull_[(size_t)i] *= (float)std::exp(-dt * 14);
  }
  if (down_ && drag_ == Drag::Undecided && !held_ && now_ - t0_ > 0.45 && !(zoom_ == 3 && onHub_) && hit_.in < 0){
    held_ = true;
    if (onHub_){ if (onHoldHub) onHoldHub(); }
    else if (ring_ >= 0 && onStep_){ if (onHoldStep) onHoldStep(ring_, step_); }
    else if (ring_ >= 0 && zoom_ < 2 && hit_.lane < 0 && !hit_.mute && !hit_.solo){ if (onHoldRing) onHoldRing(ring_); }
  }
  if (have_ && st_.playing) for (int k = 0; k < 72; k++){              // the levels round the middle ease to where they're going
    const int nr = jmax(1, st_.nRings), ri = jmin(nr - 1, (int)((float)k / 72 * nr));
    const float env = jlimit(0.f, 1.f, st_.rings[ri].env * 1.6f), wob = 0.6f + 0.4f * (float)std::sin(k * 12.9898 + now_ * 5.3 + ri * 1.7);
    auto& c = crown_[(size_t)k]; c += (env * wob - c) * 0.35f;
  }
  calmWas_ = calm_; calm_ = calm && have_ && !st_.playing ? jmin(1.f, calm_ + (float)dt * 1.1f) : jmax(0.f, calm_ - (float)dt * 4);
  frames_++; repaintMoved();
}

// Stopped, the rings stand still: no sound shivers in one, nothing lit fades, and every ring and macro is as it was a frame ago. (What a
// ring hears of its own level isn't drawn while it's stopped.) Then there's only the light round the middle's triangle to paint
bool RingsView::atRest(){
  const auto of = [&]{ std::array<euclid::LiveRing, euclid::MAX_RINGS> r{}; for (size_t i = 0; i < r.size(); i++){ r[i] = st_.rings[i]; r[i].env = 0; } return r; }();
  bool same = have_ && !st_.playing && lockRing < 0 && std::memcmp(&of, &restOf_, sizeof(of)) == 0 && macro == restMac_; restOf_ = of; restMac_ = macro;
  const double heard = st_.timeAt(now_);
  for (int i = 0; same && i < euclid::MAX_RINGS; i++){ if (sounding(i) || evolvedNow(i) > 0) same = false; for (const auto& F : flash_[(size_t)i]) if (F.at > heard - 1) same = false; if (rot_[(size_t)i] != done_[(size_t)i] || std::abs(pull_[(size_t)i]) > 0.01f) same = false; }
  return same;
}
// The rings: the disc they turn in; at rest, its middle. The rows: they stand still, but for the playheads, the hits lighting up and what's been changed.
// Anything else in hand or on its way: all of it. (A host that isn't a phone: all of it, always)
void RingsView::repaintMoved(){
  uint64_t h = 1469598103934665603ull; auto mix = [&](const auto& v){ static_assert(std::is_trivially_copyable<std::decay_t<decltype(v)>>::value, "by its bytes"); const auto* b = reinterpret_cast<const unsigned char*>(&v); for (size_t k = 0; k < sizeof(v); k++) h = (h ^ b[k]) * 1099511628211ull; };
  const int nr = jmin(nRings(), st_.nRings), sel = jlimit(0, euclid::MAX_RINGS - 1, selected);
  const bool here = zoom_ == 1 ? zf_ == 1.0 : zoom_ == 0 && zf_ == 0.0, inHand = down_ && (drag_ == Drag::Undecided || drag_ == Drag::Pull);
  const bool still = rowsUi() && have_ && here && fz_ == 0 && !inHand && now_ - keptAt_ > 1 && macroLit(0) == 0 && cx_ == gcx_ && cy_ == gcy_ && rOut_ == grOut_ && sp_ == gsp_ && hubR_ == ghubR_;
  const bool rows = zoom_ == 1;
  // what everything looks like: any of it other, and it's all painted
  mix(zoom_); mix(nr); mix(sel); mix(face); mix(rowLane); mix(more_); mix(open_); mix(rowPage_); mix(melodic); mix(synth); mix(oneNote); mix(hubFocus); mix(knob); mix(knobColour.getARGB()); mix(lockRing); mix(lockStep); mix(drag_); mix(drag_ == Drag::Value ? step_ : -1);
  if (!rows){ mix(song.n); for (int k = 0; k < jmin(64, song.n); k++) mix(song.bars[(size_t)k]); mix(song.at); if (!st_.playing) mix(song.u); }   // (playing, its dot is in what's painted every frame)
  mix(showMoves); if (rows){ mix(ry_); mix(rh_); mix(ro_); }
  else for (auto& I : info){ mix(I.lfo1); mix(I.lfo2); mix(I.depth); mix(I.mac); }
  std::array<uint64_t, euclid::MAX_RINGS + 1> is{}; is[euclid::MAX_RINGS] = h;
  for (int i = 0; i < nr; i++){ const auto& L = st_.rings[i]; const size_t q = (size_t)i; h = 1;
    mix(L.n); mix(L.pat); mix(L.mine); mix(L.flags); mix(L.mode); mix(rot_[q]); mix(done_[q]); for (const Move& m : moves[q]){ mix(m.from); mix(m.macro); mix(m.route); mix(m.amount); mix(m.who.hashCode64()); mix(m.what.hashCode64()); } if (i < (int)info.size()){ mix(info[q].name.hashCode64()); mix(info[q].block.hashCode64()); }
    if (rows && i == sel){ mix(lanes); for (auto& I : own) mix(I.n); if (open_ && face == 1){ mix(hn_[q]); mix(hc_[q]); } } is[q] = h; }
  std::vector<Rectangle<int>> lit; std::array<Rectangle<int>, euclid::MAX_RINGS> head{};
  if (still && rows){
    const double heard = st_.timeAt(now_);
    for (int i = 0; i < nr; i++){ const auto& L = st_.rings[i]; const int n = nOf(i), turned = (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]); float seen = 1, f = 0; const float ro = ro_[(size_t)i];
      if (st_.playing && L.pos >= 0) if (const int pos = L.stepAt(now_ - st_.wall, f); pos >= 0){ const auto c = cellNow(i, modi(pos + turned, n), seen); if (seen > 0.5f) head[(size_t)i] = c.expanded(2).getSmallestIntegerContainer(); }
      for (const auto& F : flash_[(size_t)i]){ const double age = heard - F.at; if (F.at > heard || age > 0.45 || F.step < 0 || F.step >= n) continue;
        const auto c = cellNow(i, modi(F.step + turned, n), seen); const Grid G = grid(); const float s = lerpf(jmin(G.cellW, rh_[(size_t)i], G.rowH) * 0.24f, 7.5f, ro);
        lit.push_back((ro > 0.5f ? c.expanded(2) : c.withSizeKeepingCentre(0, 0).expanded(s * 4.f * 1.6f + 2)).getSmallestIntegerContainer()); }
      if (st_.playing && !moves[(size_t)i].empty()) lit.push_back(Rectangle<float>(0, lerpf(ry_[(size_t)i] + jmin(rh_[(size_t)i], grid().rowH) / 2, ry_[(size_t)i] + ROW_HEAD / 2, ro) - 14, 32, 28).getSmallestIntegerContainer());   // (its dots)
      if (evolvedNow(i) > 0) lit.push_back(Rectangle<float>(0, ry_[(size_t)i], (float)getWidth(), rh_[(size_t)i]).getSmallestIntegerContainer());
      if (i == lockRing && lockStep >= 0 && lockStep < n) lit.push_back(cellNow(i, modi(lockStep + turned, n), seen).expanded(8).getSmallestIntegerContainer()); }   // (it breathes)
    if (drag_ == Drag::Value && step_ >= 0) lit.push_back(Rectangle<float>(0, jmax(20.f, openCell(step_).getY() - 26) - 19, (float)getWidth(), 38).getSmallestIntegerContainer());   // (the value in hand, over its step)
  }
  if (!still || !wasStill_ || is[euclid::MAX_RINGS] != was_[euclid::MAX_RINGS]) repaint();
  else if (rows){
    for (int i = 0; i < nr; i++){ const size_t q = (size_t)i;
      if (is[q] != was_[q]) repaint(Rectangle<float>(0, ry_[q], (float)getWidth(), rh_[q]).expanded(0, 1).getSmallestIntegerContainer());
      if (head[q] != headWas_[q]){ repaint(headWas_[q]); repaint(head[q]); } }
    for (auto* v : { &litWas_, &lit }) for (auto& r : *v) repaint(r);
  } else {
    const bool rest = atRest(), was = rest_; rest_ = rest;   // (the first frame of it: all of it once more, as it stays)
    const float r = rest && was ? hubR_ + 6 + 8 + 3 : rOut_ + sp_ * 1.8f + 4; if (!(rest && was && calm_ == 1 && calmWas_ == 1)) repaint(Rectangle<float>(cx_ - r, cy_ - r, 2 * r, 2 * r).getSmallestIntegerContainer());   // (the light stands still too: nothing)
  }
  if (!still || rows) rest_ = false;
  wasStill_ = still; was_ = is; headWas_ = head; litWas_ = std::move(lit);
}

void RingsView::commitRotation(int i){
  const int r = (int)std::lround(rot_[(size_t)i]);
  if (r != done_[(size_t)i]){ if (onRotate) onRotate(i, r - done_[(size_t)i]); done_[(size_t)i] = r; }
}

// ----- drawing -----
void RingsView::markPath(Path& p, int kind, float x, float y, float s, float a){
  if (kind == 0){ p.addEllipse(x - s, y - s, 2 * s, 2 * s); return; }
  if (kind == 5){ p.addEllipse(x - s, y - s, 2 * s, 2 * s); p.addEllipse(x - s * 0.5f, y - s * 0.5f, s, s); p.setUsingNonZeroWinding(false); return; }
  const float co = std::cos(a), si = std::sin(a);
  auto q = [&](float u, float v){ return Point<float>(x + u * co - v * si, y + u * si + v * co); };
  std::vector<Point<float>> pts;
  if (kind == 1) pts = { q(s * 1.15f, 0), q(0, s * 0.85f), q(-s * 1.15f, 0), q(0, -s * 0.85f) };
  else if (kind == 2) pts = { q(s * 1.5f, -s * 0.42f), q(s * 1.5f, s * 0.42f), q(-s * 1.5f, s * 0.42f), q(-s * 1.5f, -s * 0.42f) };
  else if (kind == 3) pts = { q(s * 0.8f, -s * 0.8f), q(s * 0.8f, s * 0.8f), q(-s * 0.8f, s * 0.8f), q(-s * 0.8f, -s * 0.8f) };
  else pts = { q(s * 1.1f, 0), q(-s * 0.8f, s * 0.95f), q(-s * 0.8f, -s * 0.95f) };
  p.startNewSubPath(pts[0]); for (size_t k = 1; k < pts.size(); k++) p.lineTo(pts[k]); p.closeSubPath();
}

// that mark from its picture (kind -1: the dot of a step that rests); false: drawn the usual way this time. The picture is made
// where the mark sits between the pixels, so it's the same to look at
bool RingsView::stamped(Graphics& g, int slot, int kind, float x, float y, float s, float a, Colour c){
  if (stamps_.empty()) stamps_.resize((size_t)euclid::MAX_RINGS * 64);
  auto* top = getTopLevelComponent(); if (!top || slot < 0 || slot >= (int)stamps_.size()) return false;
  const float k = g.getInternalContext().getPhysicalPixelScaleFactor(); const auto o = top->getLocalPoint(this, Point<float>()) * k;
  auto& S = stamps_[(size_t)slot]; const std::array<float, 7> of{ x, y, s, a, k, o.x, o.y };
  if (S.of != of || S.colour != c.getARGB() || S.kind != kind){ S.of = of; S.colour = c.getARGB(); S.kind = kind; S.since = frames_; S.im = {}; return false; }
  if (S.since == frames_) return false;
  if (S.im.isNull()){
    const float r = s * 1.6f; const auto box = Rectangle<float>(x - r, y - r, 2 * r, 2 * r).transformedBy(AffineTransform::scale(k).translated(o)).getSmallestIntegerContainer().expanded(1);
    S.at = box.getPosition(); S.im = Image(Image::ARGB, box.getWidth(), box.getHeight(), true, SoftwareImageType()); Graphics q(S.im); q.addTransform(AffineTransform::scale(k).translated(o - S.at.toFloat())); q.setColour(c);
    if (kind < 0) q.fillEllipse(x - s, y - s, 2 * s, 2 * s); else { Path m; markPath(m, kind, x, y, s, a); q.fillPath(m); }
  }
  Graphics::ScopedSaveState one(g); g.setOpacity(1); g.setImageResamplingQuality(Graphics::lowResamplingQuality);
  g.drawImageTransformed(S.im, AffineTransform::translation(S.at.toFloat() - o).scaled(1 / k)); return true;
}

// Behind the open ring the others are faint, and yet a third of the time it all takes to draw: with the screen under them they're one picture
// that lasts three frames, 50 ms. False: they're drawn the usual way (on their way in or out, a macro in hand)
bool RingsView::keptBehind(Graphics& g, int sel, double heard){
  constexpr int FRAMES = 3; auto* top = getTopLevelComponent();
  if (!keeps || !phone || !top || !have_ || !rowsUi() || zoom_ != 3 || fz_ != 1 || zf_ != 0 || macroLit(0) != 0){ behind_.im = {}; return false; }
  const float k = g.getInternalContext().getPhysicalPixelScaleFactor(); const auto o = top->getLocalPoint(this, Point<float>()) * k; auto& B = behind_; const int nr = jmin(nRings(), st_.nRings);
  uint32_t hushed = 0; for (int i = 0; i < nr; i++) if (st_.rings[i].flags & euclid::LIVE_HUSHED) hushed |= 1u << i;
  const std::array<float, 15> of{ (float)getWidth(), (float)getHeight(), k, o.x, o.y, cx_, cy_, rOut_, sp_, hubR_, (float)sel, (float)face, (float)nr, (float)hushed, if_ };
  if (B.im.isNull() || B.of != of || frames_ - B.at >= FRAMES || frames_ < B.at){
    const auto box = getLocalBounds().toFloat().transformedBy(AffineTransform::scale(k).translated(o)).getSmallestIntegerContainer();
    if (B.im.isNull() || B.im.getBounds() != box.withZeroOrigin()) B.im = Image(Image::RGB, jmax(1, box.getWidth()), jmax(1, box.getHeight()), false, SoftwareImageType());
    behinds++; B.of = of; B.at = frames_; B.pos = box.getPosition(); Graphics q(B.im); q.fillAll(theme().screen); q.addTransform(AffineTransform::scale(k).translated(o - B.pos.toFloat()));
    if (if_ < 1) for (int i = nr - 1; i >= 0; i--) if (i != sel) drawRing(q, i, heard, 0, 0);
  }
  Graphics::ScopedSaveState one(g); g.setOpacity(1); g.setImageResamplingQuality(Graphics::lowResamplingQuality);
  g.drawImageTransformed(B.im, AffineTransform::translation(B.pos.toFloat() - o).scaled(1 / k)); return true;
}

RingsView::Still RingsView::still() const {
  Still S; S.ready = have_; if (!have_ || zoom_ != 0) return S;
  S.centre = { cx_, cy_ }; S.hub = hubR_;
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++){
    const auto& L = st_.rings[i]; const bool sel = i == selected; Still::Ring r;   // (as drawRing draws them)
    r.colour = theme().ring(i); r.radius = ringR(i); r.size = jmax(2.5f, sp_ * 0.2f); r.alpha = (L.flags & euclid::LIVE_HUSHED) ? 0.32f : 1.f;
    r.width = sel ? 1.6f : 1.f; r.line = (sel ? 0.6f : 0.26f) * r.alpha; r.shape = shapeFor(i < (int)info.size() ? info[(size_t)i].name : String(), i, i < (int)info.size() ? info[(size_t)i].kind : String());
    for (int p = 0; p < jmin(64, nOf(i)); p++) if (L.hit(p)){ float a; stepPos(i, p, 0, 0, a); r.hits.push_back(a + (float)TAU / 4); }
    S.rings.push_back(std::move(r));
  }
  return S;
}

void RingsView::paint(Graphics& g){
  const Theme& T = theme();
  const float tA = easef((float)jlimit(0.0, 1.0, zf_)), tB = easef((float)jlimit(0.0, 1.0, zf_ - 1));
  const double heard = have_ ? st_.timeAt(now_ > 0 ? now_ : euclid::LiveBus::wallNow()) : 0;
  const float fz = (float)jlimit(0.0, 1.25, fz_), fzc = jmin(1.f, fz);
  const int sel = jlimit(0, euclid::MAX_RINGS - 1, selected); const bool kept = keptBehind(g, sel, heard); if (!kept) g.fillAll(T.screen);
  if (have_ && rowsUi() && tA * (1 - tB) > 0.02f) drawRowsBack(g, tA * (1 - tB));
  if (have_ && !kept) for (int i = jmin(nRings(), st_.nRings) - 1; i >= 0; i--){
    if (i == sel && fz > 0.002f){ if (fz < 0.3f) drawRing(g, i, heard, tA, tB, 1 - fz / 0.3f); }
    else drawRing(g, i, heard, tA, tB);
  }
  const float wires = rowsUi() && zoom_ == 3 ? jlimit(0.f, 1.f, (fz - 0.5f) * 2) : 0.f;
  const auto C = have_ && wires > 0.01f && sel < st_.nRings ? cables() : std::vector<Cable>();
  drawCables(g, C, sel, heard, wires);
  if (have_ && fz > 0.002f && sel < st_.nRings) drawBig(g, sel, heard, fz);
  if (have_) drawEvolved(g, tA, tB, fzc);
  drawMacro(g, tA);
  if (have_) drawSong(g, (1 - tA) * jmax(0.f, 1 - fzc * 2));
  drawHub(g, (1 - tA) * (1 - fzc));
  if (rowsUi()) drawLinks(g, heard, jmax(0.f, 1 - tA * 2) * jmax(0.f, 1 - fzc * 2)); else drawLfo(g, (1 - tA) * (1 - fzc));
  if (have_ && fz > 0.01f) drawMiddle(g, fz, heard);
  if (have_ && if_ > 0.01f && sel < st_.nRings) drawInner(g, if_ * fzc);
  if (have_ && tA * (1 - tB) > 0.02f){ if (rowsUi()) drawRows(g, tA * (1 - tB), heard); else drawMatrix(g, tA * (1 - tB)); }
  if (have_ && tB > 0.02f){ if (phone) drawRoll(g, tB); else drawDetail(g, tB); }
  if (have_ && rowsUi()){
    float oa = 0; for (float o : ro_) oa = jmax(oa, o);
    drawTabs(g, jmax(tA * oa * (1 - tB), zoom_ == 3 ? fzc : 0.f));
    drawStarts(g, C, sel, wires);
    if (drag_ == Drag::Value || (drag_ == Drag::Inner && inner() >= 0)) drawValue(g);
  }
  if (drag_ == Drag::Pull && ring_ >= 0){   // where a pulled ring will go
    const float d = ringRadius(ring_);
    const bool mute = d < hubR_ * 1.25f, solo = d > rOut_ + sp_ * 0.8f;
    if (mute || solo){
      const bool on = mute ? (st_.rings[ring_].flags & euclid::LIVE_MUTE) : (st_.rings[ring_].flags & euclid::LIVE_SOLO);
      const String t = mute ? (on ? "UNMUTE" : "MUTE") : (on ? "UNSOLO" : "SOLO");
      g.setFont(T.mono(11, 600));
      const float w = GlyphArrangement::getStringWidth(g.getCurrentFont(), t) + 30;
      auto pill = Rectangle<float>(w, 26).withCentre(at_.translated(0, -44));
      g.setColour(mute ? Colour(0xffFF5D7D) : Colour(0xffC8F53A)); g.fillRoundedRectangle(pill, 13);
      g.setColour(Colour(0xff0A0B0E)); spaced(g, t, pill, Justification::centred, 1.5f);
    }
  }
  if (const double ka = euclid::LiveBus::wallNow() - keptAt_; ka >= 0 && ka < 0.9){   // Keep that: a flash, and a word on what it did
    const float a = (float)(1 - ka / 0.9);
    g.setColour(Colours::white.withAlpha(0.2f * a * a * a)); g.fillAll();
    g.setFont(T.mono(11, 700)); const String& t = keptWord;
    const float w = GlyphArrangement::getStringWidth(g.getCurrentFont(), t) + 34;
    auto pill = Rectangle<float>(w, 28).withCentre({ getWidth() / 2.f, keptY + 6 * (1 - a) });
    g.setColour(Colours::white.withAlpha(jmin(1.f, a * 2))); g.fillRoundedRectangle(pill, 14);
    g.setColour(Colour(0xff0A0B0E).withAlpha(jmin(1.f, a * 2))); spaced(g, t, pill, Justification::centred, 1.5f);
  }
  if (down_ && drag_ == Drag::Undecided && !held_ && (onHub_ || onStep_) && !(zoom_ == 3 && onHub_)){   // holding: how long to go
    const float pr = (float)jlimit(0.0, 1.0, (now_ - t0_) / 0.45);
    if (pr > 0.15f){ Path a; a.addCentredArc(at0_.x, at0_.y, 26, 26, 0, 0, (float)(TAU * pr), true);
      g.setColour(T.knob(2)); g.strokePath(a, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded)); }
  }
}

// Evolve just changed this ring: once, in its own colour, round the ring, on its row, round the big one's keys, on the piano roll's head
void RingsView::drawEvolved(Graphics& g, float tA, float tB, float fz){
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++){
    const float a = evolvedNow(i); if (a <= 0) continue; const Colour c = theme().ring(i); const bool sel = i == jlimit(0, euclid::MAX_RINGS - 1, selected);
    if (tA < 0.5f){
      if (sel && fz > 0.5f){ const Focus F = focus(); g.setColour(c.withAlpha(0.5f * a)); g.drawEllipse(Rectangle<float>(2 * F.rb, 2 * F.rb).withCentre({ cx_, cy_ }), F.bt * 0.9f); }
      else { const float r = ringR(i); g.setColour(c.withAlpha(0.6f * a)); g.drawEllipse(cx_ - r, cy_ - r, 2 * r, 2 * r, jmax(4.f, sp_ * 0.55f)); }
    } else if (tB > 0.5f){ if (sel){ g.setColour(c.withAlpha(0.45f * a)); g.fillRoundedRectangle(Rectangle<float>(0, 2, (float)getWidth(), ROW_HEAD).reduced(5, 2), 10); } }
    else if (rowsUi()){ const auto r = Rectangle<float>(0, ry_[(size_t)i], (float)getWidth(), rh_[(size_t)i]).reduced(5, 2); g.setColour(c.withAlpha(0.32f * a)); g.fillRoundedRectangle(r, 10); g.setColour(c.withAlpha(0.8f * a)); g.drawRoundedRectangle(r.reduced(1), 10, 2); }
    else { const Grid G = grid(); g.setColour(c.withAlpha(0.32f * a)); g.fillRoundedRectangle(Rectangle<float>(4, G.gy0 + (float)i * G.rowH, (float)getWidth() - 8, G.rowH).reduced(0, 2), 8); }
  }
}
void RingsView::drawRing(Graphics& g, int i, double heard, float tA, float tB, float fade){
  const Theme& T = theme();
  const auto& L = st_.rings[i];
  const int n = nOf(i);
  const Colour col = T.ring(i);
  const bool sel = i == selected;
  const float fzc = (float)jlimit(0.0, 1.0, fz_);
  const float lit = macroLit(i);
  const float alpha = ((L.flags & euclid::LIVE_HUSHED) ? 0.32f : 1.f) * (sel ? fade * (phone ? 1 - tB : 1.f) : (1 - tB) * lerpf(1.f, (face == 2 ? 0.14f : 0.3f) * (1 - if_), fzc)) * (lit < 0 ? 1 + lit * 0.65f : 1.f);
  if (alpha < 0.01f) return;
  if (tA <= 0 && tB <= 0 && fz_ == 0){   // only the middle is being painted, and this ring is all outside it
    const auto c = g.getClipBounds().toFloat(); const float far = std::hypot(jmax(std::abs(c.getX() - cx_), std::abs(c.getRight() - cx_)), jmax(std::abs(c.getY() - cy_), std::abs(c.getBottom() - cy_)));
    if (far < ringR(i) - sp_ - 12) return; }
  const Grid G = grid(); const Detail D = detail(n);
  const float tb = sel ? tB : 0.f;
  const bool rows = rowsUi(); const float ro = rows ? ro_[(size_t)i] : 0.f, rowMid = rows ? ry_[(size_t)i] + jmin(rh_[(size_t)i], G.rowH) / 2 : G.gy0 + (i + 0.5f) * G.rowH;
  const float s = lerpf(lerpf(jmax(2.5f, sp_ * 0.2f), lerpf(jmin(G.cellW, rows ? jmin(rh_[(size_t)i], G.rowH) : G.rowH) * 0.24f, 7.5f, ro), tA), jmin(D.cw, D.ch) * 0.26f, tb) * (sel ? 1.f : lerpf(1.f, 0.55f, fzc));
  const double vis = rot_[(size_t)i] - done_[(size_t)i];
  const int shape = shapeFor(i < (int)info.size() ? info[(size_t)i].name : String(), i, i < (int)info.size() ? info[(size_t)i].kind : String());
  // the track: a circle that unrolls into the row
  Colour tc = col.withAlpha(sel ? 0.6f : 0.26f); float tw = sel ? 1.6f : 1.f;
  if (sel && !hubFocus && (knob == 1 || knob >= 3)){ tc = knobColour; tw = 2.5f; }
  tc = tc.withMultipliedAlpha(alpha * (1 - tA * 0.6f) * (1 - ro));
  if (tB >= 0.99f || tc.getAlpha() < 2){}   // (what can't be seen isn't drawn)
  else if (rows && tA > 0.99f){             // behind a row's cells, a hair between two of them: straight is enough
    g.setColour(tc); g.fillRect(Rectangle<float>(G.gx0, rowMid - tw / 2, (float)n * G.cellW, tw)); }
  else {
    Path tr; tr.preallocateSpace(3 * (WV + 1)); const auto& W = wave_[(size_t)jlimit(0, euclid::MAX_RINGS - 1, i)];
    const float wa = (sel ? sp_ * 0.5f : sp_ * 0.27f) * (1 - fzc * 0.85f), wr = G.rowH * (sel ? 0.3f : 0.18f);   // the sound's swing: round the ring, across its row
    for (int k = 0; k <= WV; k++){
      const float u = (float)k / WV; const double th = -TAU / 4 + TAU * u;
      const float R = ringR(i) + wobble(i, th) * (1 - tA) + W[(size_t)k] * wa;
      float x = lerpf(cx_ + R * (float)std::cos(th), G.gx0 + u * n * G.cellW, tA), y = lerpf(cy_ + R * (float)std::sin(th), rowMid - W[(size_t)k] * wr, tA);
      if (tb > 0){ x = lerpf(x, D.x0 + u * n * D.cw, tb); y = lerpf(y, D.cy0 + D.ch / 2, tb); }
      if (k == 0) tr.startNewSubPath(x, y); else tr.lineTo(x, y);
    }
    g.setColour(tc); g.strokePath(tr, PathStrokeType(tw));
  }
  if (tA < 0.5f && i < (int)info.size()) for (int k = 0; k < 4; k++){   // a satellite for each macro that moves this ring, lit as it's turned up
    const float d = info[(size_t)i].mac[(size_t)k]; if (d <= 0) continue;
    const double th = -TAU / 4 + TAU * (0.03 + 0.028 * k); const float R = ringR(i) + sp_ * 0.36f, v = macro[(size_t)k] * d, rr = 2.f + 2.2f * v;
    const float x = cx_ + R * (float)std::cos(th), y = cy_ + R * (float)std::sin(th);
    g.setColour(theme().knob(k).withAlpha((0.35f + 0.65f * v) * alpha * (1 - tA * 2))); g.fillEllipse(x - rr, y - rr, 2 * rr, 2 * rr);
  }
  if (sel && !hubFocus && knob == 2 && tA < 0.5f){   // the rotation knob in hand
    Path a; const float R = ringRadius(i) + sp_ * 0.42f; a.addCentredArc(cx_, cy_, R, R, 0, 0, (float)(TAU * 0.04), true);
    g.setColour(knobColour.withMultipliedAlpha(1 - tA * 2)); g.strokePath(a, PathStrokeType(3.f, PathStrokeType::curved, PathStrokeType::rounded));
  }
  // the steps (and, in the matrix and the one ring, their cells)
  const auto clip = g.getClipBounds().toFloat();
  for (int p = 0; p < n && p < 64; p++){
    if (tA > 0.99f && rows){ float seen; if (!clip.intersects(cellNow(i, modi(p + (int)std::lround(vis), n), seen).expanded(2))) continue; }   // (not where it's being painted)
    float a, mk = s; auto P = stepPos(i, p, tA, tb, a);
    if (tA > 0.01f && rows){   // a cell, on its way from its place in the row to one a finger can play
      const int c = modi(p + (int)std::lround(vis), n); float seen; const auto cell = cellNow(i, c, seen);
      const float al = alpha * seen; if (al < 0.02f) continue;
      const auto f = cell.withSizeKeepingCentre(lerpf(cell.getWidth() * 0.86f, cell.getWidth() - 4, ro), lerpf(cell.getHeight() * 0.74f, cell.getHeight() - 4, ro)); const float cr = lerpf(4.f, 8.f, ro);
      g.setColour((ro > 0.5f && (c / 4) % 2 == 0 ? Colour(0xff1D1F24) : T.sRaised).withMultipliedAlpha(tA * al)); g.fillRoundedRectangle(f, cr);
      const bool on = L.hit(p);
      if (ro > 0.02f && sel){   // what it's set to: a height, and in words where that isn't enough
        const float oa = ro * tA * al, v = laneU(rowLane, p); const bool grid = L.mode == (int32_t)euclid::Mode::Grid, mine = grid || ((L.mine >> p) & 1u) != 0;
        if (on){
          g.setColour(col.withAlpha(0.15f * oa)); g.fillRoundedRectangle(f, cr);
          if (v > 0){ Graphics::ScopedSaveState clip(g); g.reduceClipRegion(f.withTrimmedTop(f.getHeight() * (1 - v)).toNearestInt()); g.setColour(col.withAlpha((mine ? 0.42f : 0.3f) * oa)); g.fillRoundedRectangle(f, cr); }
          if (mine && !grid){ g.setColour(Colours::white.withAlpha(0.9f * oa)); g.fillEllipse(f.getRight() - 9, f.getY() + 5, 4, 4); }   // yours, over the generator
        }
        if (c % 4 == 0){ g.setColour((on ? T.sText : T.sQuiet).withMultipliedAlpha(oa)); g.setFont(T.mono(12, 500)); g.drawText(String(c + 1), f.reduced(5, 3), Justification::topLeft, false); }
        String lab; const float aside = on && c % 4 == 0 ? (c > 8 ? 5.f : 3.f) * ro : 0.f;   // (clear of its number)
        const float half = on ? s : 1.6f, narrow = c % 4 == 0 && f.getHeight() < 26 ? ro * jlimit(0.f, jmax(0.f, f.getWidth() / 2 - half - 2), 5 + (c > 8 ? 14.5f : 7.5f) + 1.5f + half - f.getWidth() / 2) : 0.f;   // (and on a low, narrow one, at Android's biggest display size, as far as that takes)
        if (on) lab = stepLabel(i, p);
        if (lab.isNotEmpty()){
          g.setColour(T.sText.withMultipliedAlpha(oa)); g.setFont(T.mono(12, 600)); g.drawFittedText(lab, f.withTrimmedTop(f.getHeight() - 17).reduced(1, 0).toNearestInt(), Justification::centred, 1, 0.7f);
          const float over = f.getHeight() - 16; P.y = lerpf(P.y, f.getY() + over * 0.5f + 1, ro); mk = lerpf(s, jmin(s, over * 0.3f), ro);   // the mark over the words
        }
        P.x += jmax(narrow, lab.isNotEmpty() ? 1.6f * aside : aside);
      }
      if (seen < 0.5f) continue;
    } else if (tA > 0.01f){
      const float w = lerpf(G.cellW, D.cw, tb) * 0.86f, h = lerpf(G.rowH, D.ch, tb) * 0.74f;
      g.setColour(T.sRaised.withMultipliedAlpha(tA * alpha)); g.fillRoundedRectangle(P.x - w / 2, P.y - h / 2, w, h, 4);
    }
    if (rows && tA == 0.f && tb == 0.f && !(sel && !hubFocus && knob == 0)){
      const bool on = L.hit(p); if (stamped(g, i * 64 + p, on ? shape : -1, P.x, P.y, on ? mk : jmax(1.6f, s * 0.28f), a, on ? col.withMultipliedAlpha(alpha) : col.withAlpha(0.42f * alpha))) continue;
    }
    if (L.hit(p)){
      Path m; markPath(m, shape, P.x, P.y, mk, a);
      g.setColour(col.withMultipliedAlpha(alpha)); g.fillPath(m);
      if (sel && !hubFocus && knob == 0){ g.setColour(knobColour); g.strokePath(m, PathStrokeType(2.f)); }
    } else {
      const float r = jmax(1.6f, s * 0.28f);
      g.setColour(col.withAlpha(0.42f * alpha)); g.fillEllipse(P.x - r, P.y - r, 2 * r, 2 * r);
    }
  }
  if (i == lockRing && lockStep >= 0 && lockStep < n){   // the step on the knobs
    float a, seen = 1; const auto P = stepPos(i, lockStep, tA, tb, a); const float pu = 0.5f + 0.5f * (float)std::sin(now_ * 6), rr = s * 2.4f + pu * 3;
    g.setColour(theme().accent);
    if (ro > 0.3f){ const auto c = cellNow(i, modi(lockStep + (int)std::lround(vis), n), seen).reduced(1.5f - pu); if (seen > 0.5f) g.drawRoundedRectangle(c, 9, 2.4f); }
    else g.drawEllipse(P.x - rr, P.y - rr, 2 * rr, 2 * rr, 2.f);
  }
  // the playhead: a comet behind the step being heard; a frame round it in the matrix
  if (st_.playing && L.pos >= 0){
    float f = 0; const int pos = L.stepAt(now_ - st_.wall, f);
    if (pos >= 0 && tA < 0.99f){
      const double a = TAU * (pos + f + vis) / n, len = TAU * 1.4 / n;
      const float w = jmax(1.5f, sp_ * 0.13f), R = ringR(i) + wobble(i, a - TAU / 4) * (1 - tA);
      const float A[3] = { 0.5f, 0.24f, 0.09f }, U0[3] = { 0.f, 0.34f, 0.7f }, U1[3] = { 0.34f, 0.7f, 1.f };
      for (int k = 0; k < 3; k++){
        Path arc; arc.addCentredArc(cx_, cy_, R, R, 0, (float)(a - len * U1[k]), (float)(a - len * U0[k]), true);
        g.setColour(col.withAlpha(A[k] * alpha * (1 - tA))); g.strokePath(arc, PathStrokeType(w, PathStrokeType::curved, PathStrokeType::rounded));
      }
    }
    if (pos >= 0 && tA > 0.01f && rows){
      float seen; const auto c = cellNow(i, modi(pos + (int)std::lround(vis), n), seen).reduced(1, lerpf(2, 1, ro));
      if (seen > 0.5f){ g.setColour((ro > 0.5f ? Colours::white : T.sText).withAlpha((0.6f + 0.35f * ro) * tA * alpha)); g.drawRoundedRectangle(c, lerpf(5, 9, ro), 1.2f + 0.8f * ro); }
    } else if (pos >= 0 && tA > 0.01f){
      const int c = modi(pos + (int)std::lround(vis), n);
      const float x0 = lerpf(G.gx0 + c * G.cellW, D.x0 + c * D.cw, tb), cw = lerpf(G.cellW, D.cw, tb);
      const float y0 = lerpf(G.gy0 + i * G.rowH, D.cy0 - 6, tb), h = lerpf(G.rowH, D.ch + 12, tb);
      g.setColour(T.sText.withAlpha(0.6f * tA * alpha)); g.drawRoundedRectangle(x0 + 1, y0 + 2, cw - 2, h - 4, 5, 1.2f);
    }
  }
  // the hits as they're heard
  for (const auto& F : flash_[(size_t)i]){
    const double age = heard - F.at;
    if (F.at > heard || age > 0.45 || F.step < 0 || F.step >= n) continue;
    const float f = (float)std::exp(-age * 9);
    float a; const auto P = stepPos(i, F.step, tA, tb, a);
    if (ro > 0.5f && tA > 0.5f){   // an open row: its cell lights up
      float seen; const auto c = cellNow(i, modi(F.step + (int)std::lround(vis), n), seen).reduced(2); if (seen < 0.5f) continue;
      g.setColour(col.withAlpha(0.45f * f * alpha)); g.fillRoundedRectangle(c, 8);
      continue;
    }
    const float rr = s * (2.6f + F.vel / 127.f * 1.4f) * (1 + (1 - f) * 0.6f);
    g.setColour(col.withAlpha(0.28f * f * alpha)); g.fillEllipse(P.x - rr, P.y - rr, 2 * rr, 2 * rr);
    Path m; markPath(m, shape, P.x, P.y, s * (1 + 0.35f * f), a);
    g.setColour(Colours::white.withAlpha(f * alpha)); g.fillPath(m);
  }
}

void RingsView::drawHub(Graphics& g, float alpha){
  if (alpha < 0.02f) return;
  const Theme& T = theme();
  const float hr = hubR_;
  const bool playing = have_ && st_.playing;
  if (playing){   // the rings' levels as a crown
    const int N = 72, nr = jmax(1, st_.nRings);
    for (int k = 0; k < N; k++){
      const float u = (float)k / N, c = crown_[(size_t)k]; const int ri = jmin(nr - 1, (int)(u * nr));
      const double th = -TAU / 4 + TAU * u;
      const float r0 = hr * 1.14f, r1 = r0 + hr * 0.04f + c * c * hr * 0.5f;
      g.setColour(T.ring(ri).withAlpha((0.35f + 0.55f * c) * alpha));
      g.drawLine((float)(cx_ + r0 * std::cos(th)), (float)(cy_ + r0 * std::sin(th)), (float)(cx_ + r1 * std::cos(th)), (float)(cy_ + r1 * std::sin(th)), jmax(1.5f, hr * 0.035f));
    }
  }
  g.setColour(T.screen.withMultipliedAlpha(alpha)); g.fillEllipse(cx_ - hr, cy_ - hr, 2 * hr, 2 * hr);
  g.setColour((hubFocus ? T.accent : T.sTrack).withMultipliedAlpha(alpha)); g.drawEllipse(cx_ - hr, cy_ - hr, 2 * hr, 2 * hr, hubFocus ? 2.f : 1.2f);
  if (playing){
    g.setColour(T.sText.withMultipliedAlpha(alpha)); g.setFont(T.mono(hr * 0.36f, 600));
    g.drawText(String((int)std::lround(st_.bpm)), Rectangle<float>(cx_ - hr, cy_ - hr * 0.42f, 2 * hr, hr * 0.56f), Justification::centred, false);
    const int stp = jmax(0, (int)std::floor(st_.stepAt(now_)));
    g.setColour(T.sQuiet.withMultipliedAlpha(alpha)); g.setFont(T.mono(jmax(9.f, hr * 0.15f), 500));
    g.drawText(String(stp / 16 + 1) + "." + String((stp % 16) / 4 + 1), Rectangle<float>(cx_ - hr, cy_ + hr * 0.18f, 2 * hr, hr * 0.3f), Justification::centred, false);
    if (st_.dejaVu > 0 && st_.dejaLen > 0){   // deja vu: the loop's bars, the one playing lit (orange locked, white with variations, yellow shuffled)
      const int N = juce::jlimit(1, 16, st_.dejaLen); const float d = juce::jmin(hr * 0.09f, hr * 1.2f / N), gap = d * 0.7f, w = N * d + (N - 1) * gap;
      const Colour on = std::abs(st_.dejaVu - 0.5f) < 0.01f ? T.accent : st_.dejaVu > 0.5f ? T.knob(2) : T.sText;
      for (int k = 0; k < N; k++){
        const float x = cx_ - w / 2 + k * (d + gap), y = cy_ + hr * 0.58f;
        g.setColour((k == st_.dejaBar ? on : T.sLine).withMultipliedAlpha(alpha)); g.fillEllipse(x, y, d, d);
      }
    }
  } else {
    const float pu = 0.5f + (calm_ > 0 ? 1 - calm_ * calm_ * (3 - 2 * calm_) : 1.f) * 0.5f * (float)std::sin(now_ * 3.2);   // (nobody touches it: to a still ring, as bright as its middle)
    const float pr = hr + 6 + pu * 8;
    g.setColour(T.sText.withAlpha((0.25f * (1 - pu) + 0.05f) * alpha)); g.drawEllipse(cx_ - pr, cy_ - pr, 2 * pr, 2 * pr, 1.5f);
    const float a = hr * 0.3f; Path tri; tri.addTriangle(cx_ - a * 0.6f, cy_ - a * 0.75f - hr * 0.08f, cx_ + a * 0.85f, cy_ - hr * 0.08f, cx_ - a * 0.6f, cy_ + a * 0.75f - hr * 0.08f);
    g.setColour(T.sText.withMultipliedAlpha(alpha)); g.fillPath(tri);
    g.setColour(T.sQuiet.withMultipliedAlpha(alpha)); g.setFont(T.mono(jmax(8.f, hr * 0.12f), 600));
    spaced(g, idleHint, Rectangle<float>(cx_ - hr, cy_ + hr * 0.42f, 2 * hr, hr * 0.25f), Justification::centred, 0.8f);
  }
}

// a ring's LFO in use: a node in the corner, its cable to the ring, a dot riding it; the ring breathes with it
void RingsView::drawLfo(Graphics& g, float alpha){
  if (alpha < 0.02f || !have_) return;
  int i = -1;
  if (selected >= 0 && selected < (int)info.size() && (info[(size_t)selected].lfo1 || info[(size_t)selected].lfo2)) i = selected;
  else for (int k = 0; k < (int)info.size() && k < st_.nRings; k++) if (info[(size_t)k].lfo1 || info[(size_t)k].lfo2){ i = k; break; }
  if (i < 0 || i >= st_.nRings) return;
  const Theme& T = theme();
  const Colour col = T.ring(i);
  const bool one = info[(size_t)i].lfo1;
  const float v = one ? st_.rings[i].lfo1 : st_.rings[i].lfo2;
  const float nx = (float)getWidth() - 30, ny = 30;
  const double th = -TAU / 8;
  const float R = ringRadius(i) + wobble(i, th), tx = cx_ + R * (float)std::cos(th), ty = cy_ + R * (float)std::sin(th);
  Path cable; cable.startNewSubPath(nx, ny); cable.cubicTo(nx - 10, ny + 70, tx + 70, ty - 30, tx, ty);
  const float W[3] = { 9.f, 3.f, 1.1f }, A[3] = { 0.12f, 0.4f, 0.9f };
  for (int k = 0; k < 3; k++){ g.setColour((k == 2 ? Colours::white : col).withAlpha(A[k] * alpha)); g.strokePath(cable, PathStrokeType(W[k], PathStrokeType::curved, PathStrokeType::rounded)); }
  const float u = (float)std::fmod(now_ * 0.5, 1.0);
  const auto b = cable.getPointAlongPath(cable.getLength() * u);
  g.setColour(Colours::white.withAlpha(alpha)); g.fillEllipse(b.x - 3.2f, b.y - 3.2f, 6.4f, 6.4f); g.fillEllipse(tx - 4, ty - 4, 8, 8);
  g.setColour(T.screen.withMultipliedAlpha(alpha)); g.fillEllipse(nx - 15, ny - 15, 30, 30);
  g.setColour(col.withMultipliedAlpha(alpha)); g.drawEllipse(nx - 15, ny - 15, 30, 30, 1.5f);
  Path w; for (int k = 0; k <= 20; k++){ const float x = nx - 8 + k * 0.8f, y = ny - 5 * (float)std::sin(k / 20.0 * TAU + now_ * 3); if (k == 0) w.startNewSubPath(x, y); else w.lineTo(x, y); }
  g.setColour(T.sText.withMultipliedAlpha(alpha)); g.strokePath(w, PathStrokeType(1.4f));
  g.setColour(col.withMultipliedAlpha(alpha)); g.fillEllipse(nx + 8 - 2.5f, ny - 5 * v - 2.5f, 5, 5);   // where the LFO is now
  g.setColour(T.sQuiet.withMultipliedAlpha(alpha)); g.setFont(T.mono(9, 600));
  g.drawText(one ? "LFO 1" : "LFO 2", Rectangle<float>(nx - 80, ny - 7, 58, 14), Justification::centredRight, false);
}

// ----- what moves what -----
float RingsView::swing(int i, const Move& m) const {
  if (i < 0 || i >= euclid::MAX_RINGS || m.amount == 0 || m.route >= euclid::LIVE_ROUTES) return 0;
  const auto& L = st_.rings[i]; const float v = (m.route < 0 ? L.duck : L.route[m.route]) / m.amount;
  return jlimit(0.f, 1.f, m.both ? (v + 1) / 2 : v);
}
void RingsView::followMoves(){
  const double heard = st_.timeAt(now_);
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++) for (const Move& m : moves[(size_t)i]) if (m.hits && m.route < euclid::LIVE_ROUTES){
    auto& P = pulse_[(size_t)i][(size_t)(m.route + 1)]; const float v = swing(i, m); if (st_.playing && v > P.was + 0.15f) P.at = heard; P.was = v; }   // (it goes up at once, and comes back slowly)
}
float RingsView::sinceOff(int i, const Move& m, double heard) const {
  if (!m.hits || !dots || !st_.playing || m.route >= euclid::LIVE_ROUTES) return 1;
  double at = pulse_[(size_t)i][(size_t)(m.route + 1)].at;
  if (m.from >= 0 && m.from < euclid::MAX_RINGS) for (const auto& F : flash_[(size_t)m.from]) if (F.at <= heard) at = jmax(at, F.at);
  return (float)jlimit(0.0, 1.0, (heard - at) / 0.13);
}
static float wordsW(const String& t){ return std::ceil(GlyphArrangement::getStringWidth(theme().mono(12, 600), t)) + 1; }
// Two lines each side of the ring, over its shoulders: rings from the left or the right as their dot is, the rest from the right. Of two on
// one side the first starts beside the ring and the second at the edge, so that no cable crosses another or its words. Where there's little
// room the words are brief, then a little narrower, then only where it lands (its colour and its sign say who), at last only who; and one
// that still finds none isn't there: it's one of the others
std::vector<RingsView::Cable> RingsView::cables() const {
  std::vector<Cable> C; const int i = jlimit(0, euclid::MAX_RINGS - 1, selected); if (!showMoves || !rowsUi() || !have_ || zoom_ != 3 || i >= st_.nRings) return C;
  constexpr float LINE = 18, NODE = 8.5f, GAP = 5, THIN = 0.78f; const Big& B = big(); const bool over = tabsAt() > 0; const auto& all = moves[(size_t)i];
  const float T0 = over ? rowChip(0).getBottom() + 2 : 1, X0 = over ? 9.f : 6 + TABS_W + 10, X1 = (float)getWidth() - 9;
  const Focus F = focus(); const float key = jmax(8.f, jmin(F.bt * 0.82f, ((float)TAU / (float)nOf(i) * F.rb - 7) * 0.7f)), R = pulled() ? F.rf + 5 : F.rb + key / 2 + 4;   // out to where its keys reach, with the light round them (drawBig)
  auto half = [&](int line){ const float dy = B.cy - (T0 + LINE * (float)line + LINE / 2 + 7); return dy < R ? std::sqrt(jmax(0.f, R * R - dy * dy)) + 3 : 0.f; };   // how far out the ring is, on that line
  struct Item { const Move* m; String t; float w, full, extra; int less = 0;
    bool shorter(int upto){ while (less < upto){ less++; const String b = less == 1 ? m->brief() : less == 2 ? m->lands() : m->macro >= 0 ? "M" + String(m->macro + 1) : m->who; const float x = wordsW(b); if (x < full - 1){ t = b; w = full = x; return true; } } return false; } };
  std::array<std::vector<Item>, 2> col; int n = 0;
  for (const Move& m : all){ if (n == 3) break; if (m.mix) continue;   // (one that moves the mix doesn't end on this ring)
    int c = m.from >= 0 && dotX[(size_t)jmin(m.from, euclid::MAX_RINGS - 1)] <= B.cx ? 0 : 1; if (col[(size_t)c].size() == 2) c = 1 - c;
    const float w = wordsW(m.words()); col[(size_t)c].push_back({ &m, m.words(), w, w, m.from >= 0 ? 10.f : 2 * NODE + GAP }); n++; }
  auto side = [&](size_t c){ return c == 0 ? B.cx - X0 : X1 - B.cx; };
  for (size_t c = 0; c < 2; c++) if (col[c].size() == 2){   // the lower line: beside the ring
    auto& q = col[c][1]; const float room = side(c) - half(1) - q.extra; while (THIN * q.full > room && q.shorter(3)){} if (THIN * q.full > room) col[c].pop_back(); else q.w = jmin(q.full, room); }
  // the upper ones share the width over it, or each has its side of it
  auto plus = [&](size_t c){ const size_t a = col[0].size(), b = col[1].size(); return c == (a <= b ? 0u : 1u) && col[c].size() < 2 && all.size() > a + b ? 40.f : 0.f; };   // (what's on that side leaves the edge to "+2")
  auto need = [&](size_t c){ const auto& L = col[c]; if (L.empty()) return plus(c); const float one = L[0].w + L[0].extra; return L.size() < 2 ? one + plus(c) : jmax(one + (L[1].m->from >= 0 ? 9.f : 0.f), L[1].w + L[1].extra + L[0].extra); };   // (the first one's cable goes down past the second's words)
  auto much = [&](size_t c){ return half(0) > 0 ? need(c) + half(0) - side(c) : need(0) + need(1) + 12 - (X1 - X0); };
  for (size_t c = 0; c < 2; c++){
    std::vector<Item*> Q; auto list = [&]{ Q.clear(); for (size_t d = 0; d < 2; d++) if (d == c || half(0) <= 0) for (auto& q : col[d]) Q.push_back(&q); std::sort(Q.begin(), Q.end(), [](const Item* a, const Item* b){ return a->w > b->w; }); }; list();
    for (auto* q : Q) if (much(c) > 0) q->shorter(1);
    for (auto* q : Q) if (much(c) > 0) q->w = jmax(THIN * q->full, q->w - much(c));
    std::sort(Q.begin(), Q.end(), [](const Item* a, const Item* b){ return a->m > b->m; });   // the weakest first
    for (int upto : { 2, 3 }) for (auto* q : Q) if (much(c) > 0) q->shorter(upto);
    while (much(c) > 0 && !Q.empty()){ const Move* m = Q[0]->m; for (auto& L : col) L.erase(std::remove_if(L.begin(), L.end(), [&](const Item& q){ return q.m == m; }), L.end()); list(); std::sort(Q.begin(), Q.end(), [](const Item* a, const Item* b){ return a->m > b->m; }); }
    for (auto k = Q.size(); k-- > 0;) if (Q[k]->w < Q[k]->full && much(c) < 0 && !(col[0].size() == 2 && Q[k] == &col[0][1]) && !(col[1].size() == 2 && Q[k] == &col[1][1])) Q[k]->w = jmin(Q[k]->full, Q[k]->w - much(c));   // (and what's left over is theirs)
  }
  float taken = X0 + (col[0].empty() ? plus(0) : 0.f);   // as far as the left side's upper line goes
  const float r1 = (F.ri + F.rb - F.bt / 2) / 2 * (1 - DIP * dip());
  for (size_t c = 0; c < 2; c++) for (size_t k = 0; k < col[c].size(); k++){
    const Item& q = col[c][k]; const float s = c == 0 ? -1.f : 1.f, edge = (c == 0 ? X0 : X1) - s * plus(c), y = T0 + LINE * (float)k + LINE / 2; const bool two = col[c].size() == 2;   // s: which way is out
    Cable W; W.move = q.m; W.text = q.t; W.node = q.m->from < 0; W.left = c == 0; float px, a;   // px: where it comes down; a: where on the ring it ends, from the top
    const bool inner = two && k == 0; const float wide = q.extra - (W.node ? NODE : 4.f), half1 = W.node ? NODE : 4.f;
    if (inner){ const float e = edge - s * (col[c][1].m->from >= 0 ? 9.f : 0.f); px = e - s * jmax(q.w + wide, col[c][1].w + col[c][1].extra - std::abs(e - edge) + (W.node ? NODE + GAP : 6.f)); W.words = Rectangle<float>(q.w, LINE).withCentre({ px + s * (wide + q.w / 2), y }); a = 0.32f; }
    else {
      px = edge - s * half1; if (!two && !W.node){   // by itself: straight down from its dot, as far as its words leave it
        const float in = half(0) > 0 ? B.cx + s * half(0) : c == 0 ? X1 - need(1) - 12 : taken + 12, far = in + s * (q.w + wide), dot = jlimit(X0 + 4, X1 - 4, dotX[(size_t)jmin(q.m->from, euclid::MAX_RINGS - 1)]); px = c == 0 ? jlimit(px, jmax(px, far), dot) : jlimit(jmin(px, far), px, dot); }
      W.words = Rectangle<float>(q.w, LINE).withCentre({ px - s * (wide + q.w / 2), y }); a = two ? 0.98f : W.node ? 0.8f : std::asin(jlimit(0.1f, 0.85f, std::abs(px - cx_) * 0.4f / jmax(1.f, r1))); }
    if (c == 0 && k == 0) taken = inner ? px + (W.node ? NODE : 4.f) : W.words.getRight();
    const float y0 = T0 + LINE * (float)(k + 1) - 1; const Point<float> out(s * std::sin(a), -std::cos(a)); W.end = Point<float>(cx_, cy_) + out * r1;
    if (W.node){ W.at = { px, y }; W.wire.startNewSubPath(px, y + NODE); }
    else { const float d = jlimit(4.f, (float)getWidth() - 4, dotX[(size_t)jmin(q.m->from, euclid::MAX_RINGS - 1)]); if (over){ W.wire.startNewSubPath(d, 0); W.wire.cubicTo(d, T0 * 0.6f, px, T0 * 0.4f, px, T0); } else W.wire.startNewSubPath(px, 0); }
    if (y0 > W.wire.getCurrentPosition().y) W.wire.lineTo(px, y0);
    const auto from = W.wire.getCurrentPosition(); const float reach = jlimit(14.f, 40.f, W.end.getDistanceFrom(from) * 0.35f); W.wire.cubicTo(from.x, from.y + reach, W.end.x + out.x * reach, W.end.y + out.y * reach, W.end.x, W.end.y);
    C.push_back(std::move(W)); }
  return C;
}
const Move* RingsView::mover(int i, bool byRing) const {
  if (i >= 0 && i < euclid::MAX_RINGS) for (const Move& m : moves[(size_t)i]) if (!m.mix && (m.from >= 0) == byRing) return &m; return nullptr;
}
const Move* RingsView::beadOf(int i) const {
  if (i >= 0 && i < euclid::MAX_RINGS) for (const Move& m : moves[(size_t)i]) if (!m.mix && m.from < 0 && m.macro < 0) return &m; return nullptr;
}
// The slices: each ring has one, for two links; the first stands clear of the macros' satellites (just past the top), and after the fifth there's
// room for the beads. A link's curve keeps within the angles of its points, so within its own slice
std::vector<RingsView::Link> RingsView::links() const {
  std::vector<Link> L; if (!showMoves || !rowsUi() || !have_) return L; constexpr float SLICE = 0.658f, HALF = SLICE / 2;
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++){ int k = 0; std::array<bool, euclid::MAX_RINGS> had{};
    for (const Move& m : moves[(size_t)i]){ if (m.from < 0 || m.from >= st_.nRings || m.from == i || m.mix || had[(size_t)m.from]) continue; if (k == 2) break; had[(size_t)m.from] = true;
      const float a = -0.8f + SLICE * (float)i + (i > 4 ? 0.4f : 0.f) + HALF * (float)k++ + 0.03f; auto at = [&](int ring, float th){ const float r = ringR(ring) + wobble(ring, th); return Point<float>(cx_ + r * std::cos(th), cy_ + r * std::sin(th)); };
      Link W; W.to = i; W.move = &m; W.end = at(i, a + 0.1f); W.wire.startNewSubPath(at(m.from, a)); W.wire.cubicTo(at(m.from, a + 0.16f), at(i, a + 0.26f), W.end); L.push_back(std::move(W)); } }
  return L;
}
Point<float> RingsView::bead(int i) const {
  const float a = -0.8f + 0.658f * 5 + 0.2f; const Move* m = beadOf(i); const float r = ringR(i) + wobble(i, a) + (m && st_.playing ? (swing(i, *m) * 2 - (m->both ? 1.f : 0.f)) * jmin(6.f, sp_ * 0.36f) * (m->both ? 1.f : 0.5f) : 0.f);
  return { cx_ + r * std::cos(a), cy_ + r * std::sin(a) };
}
void RingsView::drawLinks(Graphics& g, double heard, float alpha){
  if (alpha < 0.02f || !have_ || !showMoves) return; const bool on = st_.playing;
  for (const auto& w : links()){
    const bool sel = w.to == selected; const float a = alpha * (sel ? 1.f : 0.5f) * ((st_.rings[w.to].flags & euclid::LIVE_HUSHED) ? 0.4f : 1.f); const Colour c = w.move->colour();
    if (on && sel){ g.setColour(c.withAlpha(0.13f * a)); g.strokePath(w.wire, PathStrokeType(6.f, PathStrokeType::curved, PathStrokeType::rounded)); }
    g.setColour(c.withAlpha((on ? 0.85f : 0.6f) * a)); g.strokePath(w.wire, PathStrokeType(on ? 1.6f : 1.2f, PathStrokeType::curved, PathStrokeType::rounded));
    const float r = on ? 2.4f + 2.6f * swing(w.to, *w.move) : 2.4f; g.setColour(c.withAlpha(a)); g.fillEllipse(w.end.x - r, w.end.y - r, 2 * r, 2 * r);
    if (const float u = sinceOff(w.to, *w.move, heard); u < 1){ const auto p = w.wire.getPointAlongPath(w.wire.getLength() * u); g.setColour(Colours::white.withAlpha(a)); g.fillEllipse(p.x - 3, p.y - 3, 6, 6); }
  }
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++) if (const Move* m = beadOf(i)){
    const auto p = bead(i); const float a = alpha * ((st_.rings[i].flags & euclid::LIVE_HUSHED) ? 0.35f : 1.f); g.setColour(theme().screen.withAlpha(a)); g.fillEllipse(p.x - 4.6f, p.y - 4.6f, 9.2f, 9.2f); g.setColour(m->colour().withAlpha(a)); g.fillEllipse(p.x - 3.4f, p.y - 3.4f, 6.8f, 6.8f); }
}
StringArray RingsView::rowWords() const {
  StringArray s; const int i = jlimit(0, euclid::MAX_RINGS - 1, selected); if (!showMoves || !rowsUi() || !have_ || zoom_ != 1 || !open_ || (st_.rings[i].flags & (euclid::LIVE_MUTE | euclid::LIVE_HUSHED))) return s;   // (MUTED, KICK IS SOLO: those come first)
  const float room = quietWhy().getWidth() - 3; if (room < 40) return s; const auto& L = moves[(size_t)i];
  for (size_t k = 0; k < L.size() && k < 2; k++){ const String more = k == 1 && L.size() > 2 ? " +" + String((int)L.size() - 2) : String(); String t = L[k].words() + more;
    if (0.8f * wordsW(t) > room) t = L[k].brief() + more; if (0.75f * wordsW(t) > room) t = (L[k].macro >= 0 ? "M" + String(L[k].macro + 1) : L[k].who) + more; s.add(t); }
  return s;
}
int RingsView::moreMoves() const { return !showMoves || !rowsUi() || !have_ || zoom_ != 3 ? 0 : (int)moves[(size_t)jlimit(0, euclid::MAX_RINGS - 1, selected)].size() - (int)cables().size(); }
Rectangle<float> RingsView::moreKey() const {
  if (moreMoves() <= 0) return {};
  int l = 0, r = 0; for (const auto& c : cables()) (c.left ? l : r)++; const bool over = tabsAt() > 0; const float T0 = over ? rowChip(0).getBottom() + 2 : 1;   // under the side with fewer
  const float y = jmax(T0 - 1, T0 + 18 * (float)jmin(l, r) - 7); return { l <= r ? (over ? 1.f : 6 + TABS_W + 4) : (float)getWidth() - 45, y, 44, 44 };
}
// (no light round the lines: with everything at once the open ring takes a Pixel 8 longer than a frame of its screen as it is)
void RingsView::drawCables(Graphics& g, const std::vector<Cable>& C, int i, double heard, float alpha){
  const auto& L = st_.rings[i]; alpha *= (L.flags & euclid::LIVE_HUSHED) ? 0.4f : 1.f; const bool on = st_.playing;
  for (const auto& c : C){
    const Colour col = c.move->colour();
    g.setColour(col.withAlpha((on ? 0.8f : 0.45f) * alpha)); g.strokePath(c.wire, PathStrokeType(on ? 1.7f : 1.2f, PathStrokeType::curved, PathStrokeType::rounded));
    const float r = on ? 3.5f + 4.5f * swing(i, *c.move) : 3.5f; g.setColour(col.withAlpha(alpha)); g.fillEllipse(c.end.x - r, c.end.y - r, 2 * r, 2 * r);
    if (const float u = sinceOff(i, *c.move, heard); u < 1){ const auto p = c.wire.getPointAlongPath(c.wire.getLength() * u); g.setColour(Colours::white.withAlpha(alpha)); g.fillEllipse(p.x - 4, p.y - 4, 8, 8); }
  }
}
void RingsView::drawStarts(Graphics& g, const std::vector<Cable>& C, int i, float alpha){
  static std::map<String, GlyphArrangement> shaped; if (shaped.size() > 64) shaped.clear();   // the words as they were laid out: that's slow on a phone, and they're the same from frame to frame
  alpha *= (st_.rings[i].flags & euclid::LIVE_HUSHED) ? 0.5f : 1.f;
  for (const auto& c : C){
    const auto r = c.words.toNearestInt(); auto& A = shaped[c.text + "/" + String(r.getWidth()) + (c.left ? "l" : "r")];
    if (A.getNumGlyphs() == 0) A.addFittedText(theme().mono(12, 600), c.text, 0, 0, (float)r.getWidth(), (float)r.getHeight(), c.left ? Justification::centredLeft : Justification::centredRight, 1, 0.7f);
    const Colour col = c.move->colour().withMultipliedAlpha(alpha); g.setColour(col); A.draw(g, AffineTransform::translation((float)r.getX(), (float)r.getY()));
    if (c.node){ g.setColour(theme().screen.withMultipliedAlpha(alpha)); g.fillEllipse(Rectangle<float>(17, 17).withCentre(c.at)); g.setColour(col); g.drawEllipse(Rectangle<float>(16, 16).withCentre(c.at), 1.3f); drawSign(g, *c.move, c.at, 4.8f, st_.playing ? swing(i, *c.move) : 0.5f, col); }
  }
}
// a modulator's sign, in its node: a small picture of what it is, and a dot as high as it is now. A macro's: its knob, turned as far as it is
void RingsView::drawSign(Graphics& g, const Move& m, Point<float> c, float r, float u, Colour ink) const {
  if (m.macro >= 0 || m.sign == Move::Knob){ const float v = m.macro >= 0 ? macro[(size_t)jlimit(0, 3, m.macro)] : u, a = (v - 0.5f) * 4.7f; g.setColour(ink); g.drawLine({ c, c + Point<float>(std::sin(a), -std::cos(a)) * (r + 1) }, 2.f); return; }
  static const std::array<std::array<float, 7>, 13> SHAPES{ { { 0, 0.8f, 0.8f, 0, -0.8f, -0.8f, 0 }, { -1, 1, 0.3f, -0.2f, -0.6f, -0.85f, -1 }, { -1, -0.3f, 0.4f, 1, 0.3f, -0.4f, -1 }, { -0.7f, -0.7f, 0.6f, 0.6f, -0.1f, -0.1f, -0.1f }, { -1, -0.7f, -0.35f, 0, 0.35f, 0.7f, 1 },
    { -0.6f, -0.6f, 0.1f, 0.1f, 0.8f, 0.8f, 0.8f }, { -0.3f, 0.8f, -0.9f, 0.3f, -0.5f, 0.9f, 0 }, { -0.8f, 0.5f, 0.5f, -0.2f, -0.2f, 0.9f, 0.9f }, { -1, -0.2f, 0.5f, 0.8f, 0.5f, -0.2f, -1 }, { 0, 0, 0, 0, 0, 0, 0 }, { -0.4f, 0.3f, -0.4f, 0.3f, -0.4f, 0.3f, -0.4f }, { 0, 0, 0, 0, 0, 0, 0 }, { -0.8f, -0.3f, 0.7f, 0.8f, 0.1f, -0.2f, 0.4f } } };
  Path w; const auto& S = SHAPES[(size_t)m.sign]; for (int k = 0; k < 7; k++){ const Point<float> p(c.x - r + r * (float)k / 3, c.y - S[(size_t)k] * r * 0.7f); if (k == 0) w.startNewSubPath(p); else w.lineTo(p); }
  if (m.sign == Move::Pad){ w.startNewSubPath(c.x, c.y - r); w.lineTo(c.x, c.y + r); }
  g.setColour(ink.withMultipliedAlpha(0.55f)); g.strokePath(w, PathStrokeType(1.2f, PathStrokeType::curved, PathStrokeType::rounded));
  const float y = c.y - (u * 2 - 1) * r; g.setColour(ink); g.fillEllipse(c.x - 2.6f, y - 2.6f, 5.2f, 5.2f);
}

// a ring's name, and whose block it plays if that isn't the part's own: HAT · C (o: how open it is, 0..1)
static void nameAndBlock(Graphics& g, const String& name, const String& block, Rectangle<float> r, float o){
  const String b = o < 0.5f ? String() : blockWord(block); const Font f = g.getCurrentFont();
  const float bw = b.isEmpty() ? 0.f : std::ceil(GlyphArrangement::getStringWidth(f, b)) + 1, room = r.getWidth() - bw, w = jmin(room, std::ceil(GlyphArrangement::getStringWidth(f, name)) + 1);
  g.drawFittedText(name, r.withWidth(room).toNearestInt(), Justification::centredLeft, 1, 0.7f); if (bw > 0) g.drawText(b, r.withTrimmedLeft(w).withWidth(bw + 2), Justification::centredLeft, false);
}
void RingsView::drawMatrix(Graphics& g, float alpha){
  const Theme& T = theme(); const Grid G = grid();
  g.setFont(T.mono(9, 500));
  for (int k = 0; k < G.maxN; k++) if (k % 4 == 0 || G.cellW > 22){
    g.setColour((k % 4 == 0 ? T.sText : T.sQuiet).withMultipliedAlpha(alpha));
    g.drawText(String(k + 1), Rectangle<float>(G.gx0 + k * G.cellW, G.gy0 - 22, G.cellW, 14), Justification::centred, false);
  }
  for (int i = 0; i < st_.nRings; i++){
    const auto& L = st_.rings[i]; const float y = G.gy0 + (i + 0.5f) * G.rowH; const Colour col = T.ring(i);
    const float a = alpha * ((L.flags & euclid::LIVE_MUTE) ? 0.45f : 1.f);
    Path m; markPath(m, shapeFor(i < (int)info.size() ? info[(size_t)i].name : String(), i, i < (int)info.size() ? info[(size_t)i].kind : String()), 14, y, 5, (float)(-TAU / 4));
    g.setColour(col.withMultipliedAlpha(a)); g.fillPath(m);
    if (G.gx0 - 46 - 30 >= 40){   // room for the name (a phone: the mark, and the ring keys below have the names)
      g.setColour(T.sText.withMultipliedAlpha(a)); g.setFont(T.ui(13, i == selected ? 800 : 600));
      g.drawFittedText(i < (int)info.size() ? info[(size_t)i].name : String(), Rectangle<int>(26, (int)(y - 9), (int)(G.gx0 - 46 - 30), 18), Justification::centredLeft, 1, 0.7f);
    }
    for (int k = 0; k < 2; k++){
      const bool on = k == 0 ? (L.flags & euclid::LIVE_MUTE) : (L.flags & euclid::LIVE_SOLO);
      auto c = muteChip(i, k == 1);
      g.setColour((on ? (k == 0 ? T.accent : T.sText) : Colours::transparentBlack).withMultipliedAlpha(alpha)); g.fillRoundedRectangle(c, 5);
      g.setColour(T.sLine.withMultipliedAlpha(alpha)); g.drawRoundedRectangle(c, 5, 1);
      g.setColour((on ? (k == 0 ? Colours::white : Colour(0xff0C0D0E)) : T.sQuiet).withMultipliedAlpha(alpha)); g.setFont(T.mono(10, 600));
      g.drawText(k == 0 ? "M" : "S", c, Justification::centred, false);
    }
    for (int k = L.n; k < G.maxN; k++){
      g.setColour(T.sLine.withMultipliedAlpha(alpha * 0.8f));
      g.drawRoundedRectangle(G.gx0 + k * G.cellW + G.cellW * 0.07f, y - G.rowH * 0.37f, G.cellW * 0.86f, G.rowH * 0.74f, 4, 1);
    }
    auto hc = Rectangle<float>(G.gx0 + L.n * G.cellW + 4, y - 11, 34, 22);
    if (hc.getRight() < getWidth() - 2){
      g.setColour((i == selected ? T.sText : T.sRaised).withMultipliedAlpha(alpha)); g.fillRoundedRectangle(hc, 11);
      g.setColour(T.sLine.withMultipliedAlpha(alpha)); g.drawRoundedRectangle(hc, 11, 1);
      g.setColour((i == selected ? Colour(0xff0C0D0E) : T.sText).withMultipliedAlpha(alpha)); g.setFont(T.mono(10, 600)); g.drawText(String(L.n), hc, Justification::centred, false);
    }
  }
}

// a chip, or a key on a screen: lit white when it's the one
void RingsView::chipKey(Graphics& g, Rectangle<float> r, const String& t, bool on, float alpha, float size) const {
  const Theme& T = theme();
  g.setColour((on ? T.sText : T.sRaised).withMultipliedAlpha(alpha)); g.fillRoundedRectangle(r, 9);
  g.setColour(T.sLine.withMultipliedAlpha(alpha)); g.drawRoundedRectangle(r.reduced(0.5f), 9, 1);
  g.setColour((on ? Colour(0xff0C0D0E) : T.print).withMultipliedAlpha(alpha)); g.setFont(T.mono(size, 600)); g.drawFittedText(t, r.reduced(3, 0).toNearestInt(), Justification::centred, 1, 0.75f);
}
// M or S on a row, lit or not
static void quietMark(Graphics& g, Rectangle<float> c, bool solo, bool on, float al){
  const Theme& T = theme();
  g.setColour((on ? (solo ? T.sText : T.accent) : T.sRaised).withMultipliedAlpha(al)); g.fillRoundedRectangle(c, 7);
  g.setColour(T.sLine.withMultipliedAlpha(al)); g.drawRoundedRectangle(c.reduced(0.5f), 7, 1);
  g.setColour((on ? (solo ? Colour(0xff0C0D0E) : Colours::white) : T.sQuiet).withMultipliedAlpha(al)); g.setFont(T.mono(12, 600)); g.drawText(solo ? "S" : "M", c, Justification::centred, false);
}
void RingsView::drawHead(Graphics& g, int i, std::function<Rectangle<float>(int)> part, float alpha, bool roll) const {
  const auto& L = st_.rings[i];
  quietMark(g, part(Mute), false, (L.flags & euclid::LIVE_MUTE) != 0, alpha); quietMark(g, part(Solo), true, (L.flags & euclid::LIVE_SOLO) != 0, alpha);
  if (!melodic) return;
  const auto c = part(Notes); chipKey(g, c, {}, roll, alpha, 12);   // its piano roll: notes, low and high (lit there: its row again)
  g.setColour((roll ? Colour(0xff0C0D0E) : theme().print).withMultipliedAlpha(alpha)); for (int k = 0; k < 4; k++) g.fillRoundedRectangle(c.getCentreX() - 12 + (float)k * 6, c.getCentreY() - 2.f + std::array<float, 4>{ 5, 0, -6, 2 }[(size_t)k], 6.5f, 4, 1.2f);
}
// the matrix's rows on a phone: under the steps, the open one's own piece of screen ...
void RingsView::drawRowsBack(Graphics& g, float alpha){
  const Theme& T = theme();
  for (int i = 0; i < jmin(nRings(), st_.nRings); i++){
    const float o = ro_[(size_t)i]; if (o < 0.02f) continue;
    const auto r = Rectangle<float>(2, ry_[(size_t)i], (float)getWidth() - 4, rh_[(size_t)i]).reduced(0, 1);
    g.setColour(Colour(0xff0E0F12).withAlpha(alpha * o)); g.fillRoundedRectangle(r, 12);
    g.setColour(T.ring(i).withAlpha(0.45f * alpha * o)); g.drawRoundedRectangle(r.reduced(0.5f), 12, 1.2f);
  }
}
// ... and over them the names (muted or solo: a mark beside it), and the open one's head with its M and S
void RingsView::drawRows(Graphics& g, float alpha, double heard){
  ignoreUnused(heard);
  const Theme& T = theme(); const Grid G = grid(); const int nr = jmin(nRings(), st_.nRings);
  const auto clip = g.getClipBounds().toFloat();                      // (what isn't being painted isn't worked out)
  float oa = 0; for (int i = 0; i < nr; i++) oa = jmax(oa, ro_[(size_t)i]);
  const float ca = alpha * (1 - jmin(1.f, oa * 1.6f));                // what only the closed matrix shows
  if (ca > 0.02f && clip.getY() < G.gy0){
    g.setFont(T.mono(9, 500));
    for (int k = 0; k < G.maxN; k++) if (k % 4 == 0 || G.cellW > 22){
      g.setColour((k % 4 == 0 ? T.sText : T.sQuiet).withMultipliedAlpha(ca));
      g.drawText(String(k + 1), Rectangle<float>(G.gx0 + (float)k * G.cellW - (G.cellW < 16 ? 4.f : 0.f), G.gy0 - 20, G.cellW + (G.cellW < 16 ? 8.f : 0.f), 14), Justification::centred, false);
    }
  }
  for (int i = 0; i < nr; i++){
    const auto& L = st_.rings[i]; const Colour col = T.ring(i); const float o = ro_[(size_t)i], y0 = ry_[(size_t)i], hh = rh_[(size_t)i];
    if (!clip.intersects(Rectangle<float>(0, y0 - 1, (float)getWidth(), hh + 2))) continue;
    const bool muted = (L.flags & euclid::LIVE_MUTE) != 0, solo = (L.flags & euclid::LIVE_SOLO) != 0; const float a = alpha * (muted ? 0.45f : 1.f);
    const String name = i < (int)info.size() ? info[(size_t)i].name : String();
    // its mark and its name: in the middle of a closed row, in the head of an open one
    const float my = lerpf(y0 + jmin(hh, G.rowH) / 2, y0 + ROW_HEAD / 2, o), mx = lerpf(17, 22, o);
    Path m; markPath(m, shapeFor(name, i, i < (int)info.size() ? info[(size_t)i].kind : String()), mx, my, lerpf(5, 6.5f, o) * (st_.playing ? 1 - 0.5f * jlimit(0.f, 1.f, L.duck) : 1.f), (float)(-TAU / 4));   // (smaller by as much as DUCK has it down)
    g.setColour(col.withMultipliedAlpha(a)); g.fillPath(m);
    if (showMoves){ const Move* by[2] = { mover(i, true), mover(i, false) }; const float dx = lerpf(5, 8, o);   // who moves it: a ring over, a modulator under
      for (int k = 0; k < 2; k++) if (by[k]){ const float r = 1.8f + (st_.playing ? 1.7f * swing(i, *by[k]) : 0.6f); g.setColour(by[k]->colour().withMultipliedAlpha(a)); g.fillEllipse(Rectangle<float>(2 * r, 2 * r).withCentre({ dx, my + (by[0] && by[1] ? k ? 5.f : -5.f : 0.f) })); } }
    const float nx = lerpf(28, 38, o), nw = lerpf(G.gx0 - (muted || solo ? 54.f : 34.f), jmax(60.f, rowHead(Name).getRight() - 38 - 22), o);   // (open: clear of the arrow after it)
    g.setColour((i == selected || o > 0.5f ? Colours::white : T.sText).withMultipliedAlpha(a)); g.setFont(T.ui(lerpf(12.5f, 16, o), i == selected ? 800 : 600));
    nameAndBlock(g, name, i < (int)info.size() ? info[(size_t)i].block : String(), Rectangle<float>(nx, my - 10, nw, 20), o);
    if (o < 0.5f && (muted || solo)){   // a closed row says what's on; the ring keys turn it on and off
      quietMark(g, Rectangle<float>(18, 16).withCentre({ G.gx0 - 14, y0 + hh / 2 }), solo && !muted, true, alpha * (1 - o)); }
    if (o < 0.99f){   // where the longer rings go on, and how many steps it has
      const float ra = alpha * (1 - o);
      for (int k = L.n; k < G.maxN; k++){ g.setColour(T.sLine.withMultipliedAlpha(ra * 0.8f));
        const float ch = jmin(hh, G.rowH); g.drawRoundedRectangle(G.gx0 + (float)k * G.cellW + G.cellW * 0.07f, y0 + ch * 0.13f, G.cellW * 0.86f, ch * 0.74f, 4, 1); }
      const auto hc = Rectangle<float>(G.gx1 + 4, y0 + jmin(hh, G.rowH) / 2 - 10, (float)getWidth() - G.gx1 - 8, 20);
      g.setColour((i == selected ? T.sText : T.sQuiet).withMultipliedAlpha(ra)); g.setFont(T.mono(12, 600)); g.drawText(String(L.n), hc, Justification::centred, false);
    }
    if (o > 0.02f && i == selected){   // the open one's head
      const float ha = alpha * o; const float dy = y0 - rowArea(i).getY();
      drawHead(g, i, [&](int part){ return rowHead(part).translated(0, dy); }, ha, false);
      const Open q = openGeo(i);
      if (q.pages > 1) chipKey(g, rowHead(Pages).translated(0, dy), String(q.from + 1) + "-" + String(jmin((int)L.n, q.from + 32)), true, ha, 12);
      const float tw = GlyphArrangement::getStringWidth(T.ui(16, 800), name + blockWord(i < (int)info.size() ? info[(size_t)i].block : String())); Path c; const float cx = jmin(rowHead(Name).getRight() - 8, 38 + tw + 12), cy = my;   // tap: closed again
      c.startNewSubPath(cx - 5, cy + 2.5f); c.lineTo(cx, cy - 2.5f); c.lineTo(cx + 5, cy + 2.5f);
      g.setColour(T.sQuiet.withMultipliedAlpha(ha)); g.strokePath(c, PathStrokeType(1.8f, PathStrokeType::curved, PathStrokeType::rounded));
      if (const auto say = rowWords(); say.size() > 0){   // who moves it and what
        const auto r = quietWhy().translated(0, dy).withTrimmedLeft(3); const float y = my - 7.5f * (float)say.size(); g.setFont(T.mono(12, 600)); int k = 0;
        for (const Move& m : moves[(size_t)i]){ if (k == say.size()) break; g.setColour(m.colour().withMultipliedAlpha(ha)); g.drawFittedText(say[k], Rectangle<float>(r.getX(), y + 15 * (float)k, r.getWidth(), 15).toNearestInt(), Justification::centredLeft, 1, 0.7f); k++; } }
    }
  }
}
// what a drag up or down changes: the same tabs, in the same order, over the open row and the big ring
static const char* const LANES[8] = { "VELOCITY", "CHANCE", "REPEATS", "GATE", "TONE", "LANE A", "LANE B", "NOTE" };
const char* RingsView::laneName(int lane){ return LANES[jlimit(0, 7, lane)]; }
void RingsView::drawTabs(Graphics& g, float alpha){
  if (alpha < 0.02f) return;
  const auto ch = rowChips(); bool here = false; for (int c : ch) here = here || c == rowLane;
  if (!g.getClipBounds().toFloat().intersects(rowChip(0).getUnion(rowChip(jmax(0, (int)ch.size() - 1))))) return;
  for (int k = 0; k < (int)ch.size(); k++){
    const int c = ch[(size_t)k]; const auto r = rowChip(k); if (!apart(c)){ chipKey(g, r, c < 0 ? String(more_ ? "BACK" : "MORE") : String(LANES[c]), c == rowLane, alpha, 12); continue; }
    const String n(own[(size_t)c].n), t = String(LANES[c]) + " " + n; const Font f = theme().mono(12, 600);   // a length of its own: it says how long, under it where there's no room beside it
    if (GlyphArrangement::getStringWidth(f, t) <= r.getWidth() - 8){ chipKey(g, r, t, c == rowLane, alpha, 12); continue; }
    chipKey(g, r, {}, c == rowLane, alpha, 12); g.setColour((c == rowLane ? Colour(0xff0C0D0E) : theme().print).withMultipliedAlpha(alpha)); g.setFont(f);
    auto in = r.reduced(3, 0).withSizeKeepingCentre(r.getWidth() - 6, 28); g.drawFittedText(LANES[c], in.removeFromTop(14).toNearestInt(), Justification::centred, 1, 0.75f); g.drawText(n, in, Justification::centred, false);
  }
  if (!here){ g.setColour(theme().sText.withMultipliedAlpha(alpha)); g.drawRoundedRectangle(rowChip((int)ch.size() - 1).reduced(1), 8, 1.6f); }   // (it's among the others)
}
void RingsView::drawValue(Graphics& g){
  const bool in = drag_ == Drag::Inner; if (!in && step_ < 0) return; const int lane = in ? inner() : rowLane;
  const auto c = in ? Rectangle<float>(36, 36).withCentre(innerCentre(hit_.in)) : zoom_ == 3 ? Rectangle<float>(focus().bt, focus().bt).withCentre(keyCentre(step_)) : openCell(step_);
  const String t = String(LANES[jlimit(0, 7, lane)]) + "  " + (in ? innerText(lane, hit_.in) + (lane == Chance ? "%" : "") : laneText(rowLane, step_)); g.setFont(theme().mono(15, 600));
  const float w = GlyphArrangement::getStringWidth(g.getCurrentFont(), t) + 26;
  const auto pill = Rectangle<float>(w, 34).withCentre({ jlimit(w / 2 + 4, jmax(w / 2 + 5, (float)getWidth() - w / 2 - 4), c.getCentreX()), jmax(20.f, c.getY() - 26) });
  g.setColour(theme().ring(selected)); g.fillRoundedRectangle(pill, 10); g.setColour(Colour(0xff0C0D0E)); g.drawText(t, pill, Justification::centred, false);
}

void RingsView::drawDetail(Graphics& g, float alpha){
  const Theme& T = theme();
  const int i = jlimit(0, euclid::MAX_RINGS - 1, selected);
  const auto& L = st_.rings[i]; const int n = nOf(i); const Detail D = detail(n); const Colour col = T.ring(i);
  const int rotI = (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]);
  g.setColour(T.sText.withMultipliedAlpha(alpha)); g.setFont(T.ui(15, 800));
  g.drawText((i < (int)info.size() ? info[(size_t)i].name : String("Ring")) + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + String(L.hits) + " of " + String(n),
             Rectangle<float>(D.x0, D.cy0 - 30, D.x1 - D.x0, 20), Justification::centredLeft, false);
  const char* names[2] = { "VELOCITY", "CHANCE" };
  for (int lane = 0; lane < 2; lane++){
    const float y0 = lane == 0 ? D.vy : D.py, h = lane == 0 ? D.vh : D.phh;
    g.setColour(T.sQuiet.withMultipliedAlpha(alpha)); g.setFont(T.mono(10, 600)); g.drawText(names[lane], Rectangle<float>(8, y0, D.x0 - 12, 14), Justification::centredLeft, false);
    for (int c = 0; c < n && c < 64; c++){
      const int p = modi(c - rotI, n); const float v = jlimit(0.f, 1.f, lane == 0 ? lanes.vel[(size_t)p] : lanes.prob[(size_t)p]);
      const float x = D.x0 + c * D.cw + D.cw * 0.12f, w = D.cw * 0.76f;
      g.setColour(T.sRaised.withMultipliedAlpha(alpha)); g.fillRoundedRectangle(x, y0, w, h, 4);
      g.setColour((L.hit(p) ? col.withAlpha(0.75f) : Colours::white.withAlpha(0.18f)).withMultipliedAlpha(alpha));
      g.fillRoundedRectangle(x, y0 + h * (1 - v), w, h * v, 4);
    }
  }
  g.setColour(T.sQuiet.withMultipliedAlpha(alpha)); g.setFont(T.mono(10, 600)); g.drawText("REPEATS", Rectangle<float>(8, D.ry - 7, D.x0 - 12, 14), Justification::centredLeft, false);
  for (int c = 0; c < n && c < 64; c++){
    const int p = modi(c - rotI, n), rt = jlimit(1, 4, lanes.rat[(size_t)p]); const float x0 = D.x0 + (c + 0.5f) * D.cw;
    const float gap = jmin(6.f, D.cw / 4.5f);
    for (int k = 0; k < 4; k++){ g.setColour((k < rt ? col : Colours::white.withAlpha(0.18f)).withMultipliedAlpha(alpha)); g.fillEllipse(x0 - gap * 1.5f + k * gap - 2.2f, D.ry - 2.2f, 4.4f, 4.4f); }
  }
}

// ----- the big ring (a phone, zoom 3) -----
static String noteName(int m){   // (declared above)
  static const char* N[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; m = jlimit(0, 127, m); return String(N[m % 12]) + String(m / 12 - 1); }
void RingsView::bigKey(Graphics& g, float r, double th, float span, float w, Colour c) const {
  g.setColour(c);
  if (span < 0.004f){ g.fillEllipse(cx_ + r * (float)std::cos(th) - w / 2, cy_ + r * (float)std::sin(th) - w / 2, w, w); return; }
  Path p; p.addCentredArc(cx_, cy_, r, r, 0, (float)(th + TAU / 4 - span / 2), (float)(th + TAU / 4 + span / 2), true);
  g.strokePath(p, PathStrokeType(w, PathStrokeType::curved, PathStrokeType::rounded));
}
// the selected ring, its steps grown into keys round the edge: lit by velocity from the inside, yours bright and the
// generator's a little dimmer, the one heard framed in white, the one on the editor in orange
void RingsView::drawBig(Graphics& g, int i, double heard, float fz){
  const Theme& T = theme();
  const auto& L = st_.rings[i]; const int n = nOf(i); const Colour col = T.ring(i);
  const Focus F = focus(); const float f = jmin(1.f, fz), fa = jmin(1.f, fz / 0.3f);
  const float hush = (L.flags & euclid::LIVE_HUSHED) ? 0.4f : 1.f;
  const float r = ringR(i); const double vis = rot_[(size_t)i] - done_[(size_t)i];
  const float arc = (float)(TAU / n) * r, full = jmax(8.f, jmin(F.bt * 0.82f, (arc - 7) * 0.7f));   // keys longer than they're thick
  const float dot = jmax(2.5f, sp_ * 0.2f) * 2;
  const float nf = melodic ? pf_ : 0.f;
  const bool grid = L.mode == (int32_t)euclid::Mode::Grid;
  g.setColour(col.withAlpha(0.3f * fa * hush * (1 - f))); g.drawEllipse(cx_ - r, cy_ - r, 2 * r, 2 * r, 1.4f);
  {   // its sound, under the keys
    const auto& W = wave_[(size_t)i]; bool any = false; for (float v : W) if (v != 0){ any = true; break; }
    if (any && f > 0.05f){
      const float r1 = lerpf(r, (F.ri + F.rb - F.bt / 2) / 2, f) * (1 - DIP * dip()), amp = lerpf(F.bt * 0.75f, jmax(4.f, (F.rb - F.bt / 2 - F.ri) * 0.42f), f);   // in the gap between the middle and the keys
      Path w; for (int k = 0; k <= WV; k++){ const double th = -TAU / 4 + TAU * k / WV; const float rr = r1 + W[(size_t)k] * amp;
        const Point<float> q(cx_ + rr * (float)std::cos(th), cy_ + rr * (float)std::sin(th)); if (k == 0) w.startNewSubPath(q); else w.lineTo(q); }
      g.setColour(col.withAlpha(0.42f * f * hush)); g.strokePath(w, PathStrokeType(1.5f));
    }
  }
  auto keyAt = [&](int p, float& rr, float& w, float& span){
    const bool on = L.hit(p);
    rr = r; w = lerpf(on ? dot * 1.4f : dot * 0.6f, full, f);
    if (nf > 0){ if (on){ rr = lerpf(r, noteR(lanes.deg[(size_t)p]), nf * f); w = lerpf(w, jmin(full, 34.f), nf); } else w = lerpf(w, 10.f, nf); }
    span = f * jmax(0.f, arc - 7 - w) / jmax(1.f, rr) * (1 - nf);
  };
  if (nf > 0.02f){   // the melody's line
    Path m; bool first = true;
    for (int p = 0; p < n && p < 64; p++){ if (!L.hit(p)) continue; float rr, w, sp; keyAt(p, rr, w, sp); const double th = -TAU / 4 + TAU * (p + vis) / n;
      const Point<float> q(cx_ + rr * (float)std::cos(th), cy_ + rr * (float)std::sin(th)); if (first){ m.startNewSubPath(q); first = false; } else m.lineTo(q); }
    if (!first){ m.closeSubPath(); g.setColour(col.withAlpha(0.5f * nf * fa * hush)); g.strokePath(m, PathStrokeType(1.6f)); }
  }
  int pos = -1; float pf = 0; if (st_.playing && L.pos >= 0) pos = L.stepAt(now_ - st_.wall, pf);
  const float pu = 0.5f + 0.5f * (float)std::sin(now_ * 6);
  for (int p = 0; p < n && p < 64; p++){
    const bool on = L.hit(p), mine = grid ? on : ((L.mine >> p) & 1u) != 0, quiet = ((L.quiet >> p) & 1u) != 0;
    const double th = -TAU / 4 + TAU * (p + vis) / n;
    float rr, w, span; keyAt(p, rr, w, span);
    float fl = 0;
    for (const auto& F2 : flash_[(size_t)i]) if (F2.step == p && F2.at <= heard && heard - F2.at < 0.45) fl = jmax(fl, (float)std::exp(-(heard - F2.at) * 9));
    if (fl > 0.02f) bigKey(g, rr, th, span, w + 16 * fl, col.withAlpha(0.32f * fl * fa * hush));
    if (p == pos) bigKey(g, rr, th, span, w + 6, Colours::white.withAlpha(0.9f * fa * hush));
    if (i == lockRing && p == lockStep) bigKey(g, rr, th, span, w + 7 + 4 * pu, T.accent.withAlpha(fa));
    if (on){
      const float a = (mine ? 1.f : 0.6f) * fa * hush, u = laneU(rowsUi() ? rowLane : (int)Velocity, p), v = u < 0 ? 0.f : jlimit(0.12f, 1.f, u);
      if (v > 0.97f || nf > 0.5f || f < 0.5f) bigKey(g, rr, th, span, w, col.withAlpha(a));
      else {   // the key, and its tab's value filling it from the inside
        bigKey(g, rr, th, span, w, col.withAlpha(0.3f * a));
        const float wv = w * v, rv = rr - (w - wv) / 2;
        if (v > 0) bigKey(g, rv, th, span + (w - wv) / jmax(1.f, rv), wv, col.withAlpha(a));
      }
      if (mine && !grid && f > 0.5f){   // yours, over the generator: a white dot at the outer end
        const float rd = rr + w / 2 - 6; g.setColour(Colours::white.withAlpha(0.9f * fa));
        g.fillEllipse(cx_ + rd * (float)std::cos(th) - 2.5f, cy_ + rd * (float)std::sin(th) - 2.5f, 5, 5);
      }
    } else {
      bigKey(g, rr, th, span, w, col.withAlpha(0.42f).interpolatedWith(Colour(0xff1A1B1F), f).withMultipliedAlpha(fa));
      if (quiet && f > 0.5f){ bigKey(g, rr, th, span, w, col.withAlpha(0.6f * fa)); bigKey(g, rr, th, span, w - 4, Colour(0xff121316).withAlpha(fa)); }   // silenced: an outline
    }
    if (f > 0.6f && on && w > 20){   // what the key says
      const String lab = nf > 0.5f ? noteName(lanes.note[(size_t)p]) : stepLabel(i, p);
      if (lab.isNotEmpty()){
        const float x = cx_ + rr * (float)std::cos(th), y = cy_ + rr * (float)std::sin(th); const float u = laneU(rowLane, p);
        g.setColour((nf > 0.5f || u > 0.5f ? Colour(0xff0C0D0E) : Colours::white).withAlpha((f - 0.6f) / 0.4f)); g.setFont(T.mono(12, 600));
        g.drawText(lab, Rectangle<float>(x - 26, y - 8, 52, 16), Justification::centred, false);
      }
    }
  }
}
// the big ring's middle: the generator (rhythm), the octave (notes), a pad (sound)
void RingsView::drawMiddle(Graphics& g, float fz, double heard){
  const Theme& T = theme(); const Focus F = focus(); const float f = jmin(1.f, fz);
  const int i = jlimit(0, euclid::MAX_RINGS - 1, selected); const auto& L = st_.rings[i]; const int n = nOf(i); const Colour col = T.ring(i);
  const float a0 = f * (1 - nf_) * (1 - sf_) * (1 - if_), a1 = f * nf_ * (1 - if_), a2 = f * sf_;   // (a ring inside: its length instead)
  const double vis = rot_[(size_t)i] - done_[(size_t)i];
  auto pad = [&](float alpha, float x, float y, const String& lx, const String& ly, float pr){
    const float dr = pr * (1 - DIP * dip()); g.setColour(Colour(0xff0E0F12).withAlpha(alpha)); g.fillEllipse(cx_ - dr, cy_ - dr, 2 * dr, 2 * dr);   // (ducked: the disc and what's on it, never where the finger is)
    g.setColour(T.sLine.withAlpha(alpha)); for (float q : { 0.35f, 0.7f }) g.drawEllipse(cx_ - pr * q, cy_ - pr * q, 2 * pr * q, 2 * pr * q, 1);
    g.drawLine(cx_ - pr, cy_, cx_ + pr, cy_, 1); g.drawLine(cx_, cy_ - pr, cx_, cy_ + pr, 1);
    if (centre.chaos && &lx == &centre.lx) drawChaos(g, pr, alpha, col);
    if (&lx == &voice.lx) drawScope(g, cx_, cy_, pr, alpha, col, heard);
    const float px = cx_ + (x * 2 - 1) * pr * 0.7f, py = cy_ - (y * 2 - 1) * pr * 0.7f;
    float rip = 0; double age = 9;
    for (const auto& F2 : flash_[(size_t)i]) if (F2.at <= heard) age = jmin(age, heard - F2.at);
    if (age < 1.5){ rip = (float)(age / 1.5); g.setColour(col.withAlpha((1 - rip) * 0.8f * alpha)); const float rr = 14 + rip * pr * 0.7f; g.drawEllipse(px - rr, py - rr, 2 * rr, 2 * rr, 2); }
    g.setColour(col.withAlpha(alpha)); g.fillEllipse(px - 14, py - 14, 28, 28);
    g.setColour(T.screen.withAlpha(alpha)); g.fillEllipse(px - 4, py - 4, 8, 8);
    g.setColour(T.sQuiet.withAlpha(alpha)); g.setFont(T.mono(10, 600));
    g.drawText(lx + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92")), Rectangle<float>(cx_ + 6, cy_ + 4, pr - 10, 14), Justification::centredRight, false);
    g.drawText(ly + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x91")), Rectangle<float>(cx_ + 6, cy_ - pr + 8, pr, 14), Justification::centredLeft, false);
  };
  if (a0 > 0.01f){   // rhythm: the shape of the hits, the generator's value and its name
    if (centre.xy) pad(a0, centre.x, centre.y, centre.lx, centre.ly, F.ri * 0.86f);
    else {
      Path poly; int cnt = 0;
      for (int p = 0; p < n && p < 64; p++){ if (!L.hit(p)) continue; const double th = -TAU / 4 + TAU * (p + vis) / n; const float rr = F.ri * 0.88f * (1 - 2 * DIP * dip());
        const Point<float> q(cx_ + rr * (float)std::cos(th), cy_ + rr * (float)std::sin(th)); if (cnt++ == 0) poly.startNewSubPath(q); else poly.lineTo(q); }
      if (cnt >= 2){ poly.closeSubPath(); g.setColour(col.withAlpha(0.07f * a0)); g.fillPath(poly); g.setColour(col.withAlpha(0.38f * a0)); g.strokePath(poly, PathStrokeType(1.4f)); }
      g.setColour(T.sText.withAlpha(a0)); g.setFont(T.ui(jlimit(26.f, 52.f, F.ri * 0.32f), 800));
      g.drawText(centre.value, Rectangle<float>(cx_ - F.ri, cy_ - F.ri * 0.22f, 2 * F.ri, F.ri * 0.36f), Justification::centred, false);
      g.setColour(T.sQuiet.withAlpha(a0)); g.setFont(T.mono(10, 600));
      spaced(g, centre.label, Rectangle<float>(cx_ - F.ri, cy_ - F.ri * 0.44f, 2 * F.ri, 14), Justification::centred, 1.6f);
      Path ch; const float cy0 = cy_ - F.ri * 0.52f, cy1 = cy_ + F.ri * 0.2f;   // grips: drag it up and down
      ch.addTriangle(cx_ - 6, cy0, cx_ + 6, cy0, cx_, cy0 - 6); ch.addTriangle(cx_ - 6, cy1, cx_ + 6, cy1, cx_, cy1 + 6);
      g.setColour(T.sQuiet.withAlpha(0.7f * a0)); g.fillPath(ch);
    }
    const auto c = genChip();
    g.setColour(T.sRaised.withAlpha(a0)); g.fillRoundedRectangle(c, 17);
    g.setColour(col.withAlpha(a0)); g.drawRoundedRectangle(c.reduced(0.5f), 17, 1.4f);
    g.setColour(T.sText.withAlpha(a0)); g.setFont(T.mono(11, 600));
    g.drawText(centre.gen.toUpperCase() + juce::String(juce::CharPointer_UTF8("  \xe2\x96\xbe")), c, Justification::centred, false);
  }
  if (a1 > 0.01f){   // notes: the octave in the middle (drag it), or what this ring plays
    g.setColour(T.sText.withAlpha(a1));
    if (melodic){
      g.setFont(T.ui(jlimit(22.f, 40.f, F.ri * 0.24f), 800)); g.drawText(String(octave), Rectangle<float>(cx_ - F.ri, cy_ - F.ri * 0.18f, 2 * F.ri, F.ri * 0.3f), Justification::centred, false);
      g.setColour(T.sQuiet.withAlpha(a1)); g.setFont(T.mono(10, 600)); spaced(g, "OCTAVE", Rectangle<float>(cx_ - F.ri, cy_ - F.ri * 0.4f, 2 * F.ri, 14), Justification::centred, 1.6f);
      g.setFont(T.ui(11.5f, 500)); g.drawText("drag here for the octave", Rectangle<float>(cx_ - F.ri, cy_ + F.ri * 0.16f, 2 * F.ri, 16), Justification::centred, false);
    } else {
      g.setFont(T.ui(13, 600)); g.drawFittedText(notesInfo, Rectangle<float>(cx_ - F.ri * 0.8f, cy_ - 24, F.ri * 1.6f, 48).toNearestInt(), Justification::centred, 3, 0.8f);
    }
  }
  if (a2 > 0.01f){   // sound: the middle is a pad
    pad(a2, voice.x, voice.y, voice.lx, voice.ly, F.ri * 0.94f);
    g.setColour(T.sQuiet.withAlpha(a2)); g.setFont(T.mono(10, 600));
    if (sample.peaks.empty() || scopeMode != 0) g.drawText(voice.name.toUpperCase(), Rectangle<float>(cx_ - F.ri, cy_ - F.ri * 0.66f, 2 * F.ri, 14), Justification::centred, false);   // (the scope's readout sits below; a sample's record starts up here)
  }
}

// a ring inside the open one: each of its notes, or values, as far out as it's high, the one that plays now lit; how many in the middle
void RingsView::drawInner(Graphics& g, float alpha){
  const int lane = inner() >= 0 ? inner() : innerWas_; if (lane < 0) return; const auto& I = innerOf(lane); if (I.n < 1) return;
  const Theme& T = theme(); const int i = jlimit(0, euclid::MAX_RINGS - 1, selected); const auto& L = st_.rings[i]; const Colour col = T.ring(i); const float hush = (L.flags & euclid::LIVE_HUSHED) ? 0.4f : 1.f;
  const float ri = focus().ri, mid = lerpf(ri * 0.63f, ri - 14, 0.5f), d = innerDot(I.n), hub = innerHub();
  int at = -1; if (st_.playing){ if (lane == Pitch) at = L.lastLine; else if (const auto k = L.turnAt(now_ - st_.wall); k >= 0) at = (int)(k % I.n); }
  g.setColour(col.withAlpha(0.35f * alpha * hush)); g.drawEllipse(cx_ - mid, cy_ - mid, 2 * mid, 2 * mid, 1.2f);
  for (int k = 0; k < I.n; k++){
    const double th = -TAU / 4 + TAU * k / I.n; const float r = innerR(lane, I.v[(size_t)k]); const Point<float> c(cx_ + r * (float)std::cos(th), cy_ + r * (float)std::sin(th)); const bool held = drag_ == Drag::Inner && hit_.in == k;
    g.setColour((k == at ? Colours::white : col).withAlpha((k == at ? 1.f : hush) * alpha)); g.fillEllipse(Rectangle<float>(2 * d, 2 * d).withCentre(c));
    if (held){ g.setColour(Colours::white.withAlpha(alpha)); g.drawEllipse(Rectangle<float>(2 * d + 6, 2 * d + 6).withCentre(c), 2); }
    if (d >= 12){ g.setColour(Colour(0xff0C0D0E).withAlpha(alpha)); g.setFont(T.mono(12, 600)); g.drawFittedText(innerText(lane, k), Rectangle<float>(2 * d - 1, 16).withCentre(c).toNearestInt(), Justification::centred, 1, 0.8f); }
  }
  g.setColour(T.sQuiet.withAlpha(alpha)); g.setFont(T.mono(12, 600)); g.drawFittedText(lane == Pitch ? "LINE" : LANES[lane], Rectangle<float>(2 * hub - 8, 16).withCentre({ cx_, cy_ - hub * 0.42f }).toNearestInt(), Justification::centred, 1, 0.8f);
  g.setColour(T.sText.withAlpha(alpha)); g.setFont(T.ui(jlimit(22.f, 34.f, hub * 0.6f), 800)); g.drawText(String(I.n), Rectangle<float>(2 * hub, 36).withCentre({ cx_, cy_ + hub * 0.16f }), Justification::centred, false);
  Path ch; const float y = hub * 0.78f; for (const float s : { -1.f, 1.f }) ch.addTriangle(cx_ - 5, cy_ + s * y, cx_ + 5, cy_ + s * y, cx_, cy_ + s * (y + 5));   // (dragged up and down, as the generator's)
  g.setColour(T.sQuiet.withAlpha(0.7f * alpha)); g.fillPath(ch);
}

// a phone's piano roll: a page of steps against the scale (a ring that plays notes)
void RingsView::drawRoll(Graphics& g, float a){
  const Theme& T = theme();
  const int i = jlimit(0, euclid::MAX_RINGS - 1, selected); const auto& L = st_.rings[i]; const int n = nOf(i); const Colour col = T.ring(i);
  int pos = -1; float pf = 0; if (st_.playing && L.pos >= 0) pos = L.stepAt(now_ - st_.wall, pf);
  const bool grid = L.mode == (int32_t)euclid::Mode::Grid;
  const float pu = 0.5f + 0.5f * (float)std::sin(now_ * 6);
  const int sp = rollSpan(), pages = jmax(1, (n + sp - 1) / sp);
  if (pos >= 0 && euclid::LiveBus::wallNow() - pageAt_ > 4 && !down_) page_ = jlimit(0, pages - 1, pos / sp);   // it follows the playhead
  page_ = jlimit(0, pages - 1, page_);
  if (rowsUi()){
    const String name = i < (int)info.size() ? info[(size_t)i].name : String(); const auto nm = rollHead(Name); const float dim = a * ((L.flags & euclid::LIVE_MUTE) ? 0.45f : 1.f);
    Path m; markPath(m, shapeFor(name, i, i < (int)info.size() ? info[(size_t)i].kind : String()), 22, nm.getCentreY(), 6.5f, (float)(-TAU / 4)); g.setColour(col.withMultipliedAlpha(dim)); g.fillPath(m);
    g.setColour(Colours::white.withMultipliedAlpha(dim)); g.setFont(T.ui(16, 800)); nameAndBlock(g, name, i < (int)info.size() ? info[(size_t)i].block : String(), Rectangle<float>(38, nm.getY(), jmax(60.f, nm.getRight() - 38), nm.getHeight()), 1);
    drawHead(g, i, [this](int part){ return rollHead(part); }, a, true);
  }
  for (int k = 0; k < pages && pages > 1; k++) chipKey(g, rollPageKey(k, pages), String(k * sp + 1) + "-" + String(jmin(n, k * sp + sp)), k == page_, a, 12);
  const Roll R = roll();
  for (int d = R.lo; d <= R.hi; d++){   // the rows: the scale's notes, the root's rows marked
    const auto row = Rectangle<float>(R.x0, R.y0 + (R.hi - d) * R.rh, R.cw * sp, R.rh); const int note = lanes.scale[(size_t)jlimit(0, 48, d)];
    const bool root = (note - lanes.scale[0]) % 12 == 0;
    g.setColour((root ? Colour(0xff1D1F24) : Colour(0xff111215)).withMultipliedAlpha(a)); g.fillRect(row.reduced(0, 0.5f));
    g.setColour(T.sQuiet.withMultipliedAlpha(a * (root ? 1.f : 0.7f))); g.setFont(T.mono(12, root ? 700 : 400));
    g.drawText(noteName(note), Rectangle<float>(4, row.getY(), R.x0 - 8, R.rh), Justification::centredRight, false);
  }
  for (int c = 0; c <= sp; c++){ g.setColour((c % 4 == 0 ? T.sLine : T.sLine.withAlpha(0.5f)).withMultipliedAlpha(a)); g.fillRect(R.x0 + c * R.cw, R.y0, 1.f, (R.hi - R.lo + 1) * R.rh); }
  for (int c = 0; c < sp; c++){
    const int p = page_ * sp + c; if (p >= n) break;
    if (p == pos){ g.setColour(Colours::white.withAlpha(0.07f * a)); g.fillRect(R.x0 + c * R.cw, R.y0, R.cw, (R.hi - R.lo + 1) * R.rh); }
    if (!L.hit(p)) continue;
    const int d = jlimit(R.lo, R.hi, lanes.deg[(size_t)p]); const auto cell = rollCell(p, d).reduced(2, 1.5f);
    const bool mine = grid || ((L.mine >> p) & 1u);
    g.setColour(col.withAlpha((mine ? 1.f : 0.62f) * (0.45f + 0.55f * jlimit(0.f, 1.f, lanes.vel[(size_t)p])) * a)); g.fillRoundedRectangle(cell, 5);
    if (p == pos){ g.setColour(Colours::white.withMultipliedAlpha(a)); g.drawRoundedRectangle(cell, 5, 2); }
    if (i == lockRing && p == lockStep){ g.setColour(T.accent.withMultipliedAlpha(a)); g.drawRoundedRectangle(cell.expanded(2 + pu * 2), 6, 2); }
    if (cell.getHeight() >= 14 && cell.getWidth() >= 22){ g.setColour(Colour(0xff0C0D0E).withMultipliedAlpha(a)); g.setFont(T.mono(12, 600)); g.drawText(noteName(lanes.note[(size_t)p]), cell, Justification::centred, false); }
  }
}

// ----- gestures -----
RingsView::Hit RingsView::hitTest(Point<float> p) const {
  Hit h;
  if (!have_ || st_.nRings <= 0) return h;
  if (tabsUp()){ const auto ch = rowChips(); const bool side = zoom_ == 3 && tabsAt() <= 0; for (int k = 0; k < (int)ch.size(); k++) if (rowChip(k).expanded(side ? 6.f : 2.5f, side ? 2.5f : 7.f).contains(p)){ h.part = Part::Lane; h.chipK = k; return h; } }
  if (zoom_ == 3){
    const Focus F = focus(); const int i = jlimit(0, st_.nRings - 1, selected), n = nOf(i);
    h.ring = i; const float d = p.getDistanceFrom({ cx_, cy_ });
    if (const int in = inner(); in >= 0 && d < F.ri + 2){   // the ring inside, and its middle
      if (d < innerHub()){ h.hub = true; return h; }
      const int m = innerOf(in).n; const double a = (std::atan2(p.y - cy_, p.x - cx_) + TAU / 4) / TAU * m, k = std::round(a);
      if (std::abs(a - k) / m * TAU * d < 36) h.in = modi((int)k, m);
      return h;
    }
    if (pulled()){   // the notes sit where they sound
      int best = -1; float bd = 1e9f;
      for (int s = 0; s < n && s < 64; s++){ if (!st_.rings[i].hit(s)) continue; const float e = p.getDistanceFrom(keyCentre(s)); if (e < bd){ bd = e; best = s; } }
      if (best >= 0 && bd < 28){ h.step = best; h.onStep = true; return h; }
    }
    if (std::abs(d - F.rb) < F.bt / 2 + 10){
      double a = std::atan2(p.y - cy_, p.x - cx_) + TAU / 4; if (a < 0) a += TAU;
      h.step = modi((int)std::lround(a / TAU * n - (rot_[(size_t)i] - done_[(size_t)i])), n); h.onStep = true; return h;
    }
    if (d < F.ri + 6){ h.hub = true; h.chip = (face == 0 && genChip().expanded(6).contains(p)) || (face == 2 && scopePill(cx_, cy_, F.ri * 0.94f).expanded(4).contains(p)); }
    else if (d > F.rf) h.part = Part::Rim;
    return h;
  }
  if (zoom_ == 0){
    const float d = p.getDistanceFrom({ cx_, cy_ });
    if (d < hubR_ * 1.15f){ h.hub = true; return h; }
    if (sp_ <= 0) return h;
    const int i = jlimit(0, st_.nRings - 1, (int)std::lround((rOut_ - d) / sp_));
    if (std::abs(d - (rOut_ - (float)i * sp_)) > sp_ * 0.62f) return h;   // where the ring rests (a pull still easing back is only drawn)
    h.ring = i;
    const int n = nOf(i);
    double a = std::atan2(p.y - cy_, p.x - cx_) + TAU / 4; if (a < 0) a += TAU;
    h.step = modi((int)std::lround(a / TAU * n - (rot_[(size_t)i] - done_[(size_t)i])), n);
    const double th = -TAU / 4 + TAU * (h.step + rot_[(size_t)i] - done_[(size_t)i]) / n; const float R = rOut_ - (float)i * sp_;
    const float s = jmax(2.5f, sp_ * 0.2f);
    h.onStep = p.getDistanceFrom({ cx_ + R * (float)std::cos(th), cy_ + R * (float)std::sin(th) }) < jmax(s * 2.6f, 16.f);
    return h;
  }
  if (zoom_ == 1 && rowsUi()){
    std::array<float, euclid::MAX_RINGS> y, hh; rowsTo(y, hh);
    int i = -1; for (int k = 0; k < st_.nRings; k++) if (p.y >= y[(size_t)k] && p.y < y[(size_t)k] + hh[(size_t)k]) i = k;
    if (i < 0) return h;
    h.ring = i;
    if (!open_ || i != jlimit(0, st_.nRings - 1, selected)){ h.part = Part::Row; return h; }
    if (p.y < y[(size_t)i] + ROW_HEAD){ h.part = melodic && rowHead(Notes).expanded(3, 5).contains(p) ? Part::Notes : openGeo(i).pages > 1 && rowHead(Pages).expanded(3, 5).contains(p) ? Part::Page : Part::Head; return h; }
    const Open o = openGeo(i); const int n = jmin(64, nOf(i)), c = jlimit(0, o.cols - 1, (int)std::floor((p.x - o.x0) / o.cw)), l = jlimit(0, o.lines - 1, (int)std::floor((p.y - y[(size_t)i] - ROW_HEAD) / o.lh));
    const int col = o.from + l * o.cols + c; if (col >= n) return h;
    h.part = Part::Cell; h.step = modi(col - (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]), n); h.onStep = true;
    return h;
  }
  if (zoom_ == 1){
    const Grid G = grid();
    const int i = (int)std::floor((p.y - G.gy0) / G.rowH);
    if (i < 0 || i >= st_.nRings) return h;
    h.ring = i;
    if (muteChip(i, false).expanded(3).contains(p)){ h.mute = true; return h; }
    if (muteChip(i, true).expanded(3).contains(p)){ h.solo = true; return h; }
    if (phone && p.x < G.gx0 - 48){ h.chip = true; return h; }   // a phone: the row's name opens the ring
    const int n = nOf(i), c = (int)std::floor((p.x - G.gx0) / G.cellW);
    if (c >= 0 && c < n){ h.step = modi(c - (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]), n); h.onStep = true; }
    return h;
  }
  if (phone && zoom_ == 2){
    const int i = jlimit(0, st_.nRings - 1, selected), n = nOf(i); h.ring = i;
    if (rowsUi() && p.y < ROW_HEAD + 2){ h.part = melodic && rollHead(Notes).expanded(3, 5).contains(p) ? Part::Notes : Part::Head; return h; }
    {
      const int sp = rollSpan(), pages = jmax(1, (n + sp - 1) / sp);
      for (int k = 0; k < pages && pages > 1; k++) if (rollPageKey(k, pages).expanded(2.5f, 4).contains(p)){ h.chip = true; h.chipK = k; return h; }
      const Roll R = roll(); const int c = (int)std::floor((p.x - R.x0) / R.cw), d = R.hi - (int)std::floor((p.y - R.y0) / R.rh);
      if (c < 0 || c >= sp || d < R.lo || d > R.hi) return h;
      const int s = page_ * sp + c; if (s >= n) return h;
      h.step = s; h.deg = d; h.onStep = st_.rings[i].hit(s) && jlimit(R.lo, R.hi, lanes.deg[(size_t)s]) == d;   // on the note itself
      return h;
    }
  }
  const int i = jlimit(0, st_.nRings - 1, selected), n = nOf(i); const Detail D = detail(n);
  h.ring = i;
  const int c = (int)std::floor((p.x - D.x0) / D.cw);
  if (c < 0 || c >= n) return h;
  const int step = modi(c - (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]), n);
  if (p.y >= D.cy0 - 8 && p.y <= D.cy0 + D.ch + 8){ h.step = step; h.onStep = true; return h; }
  for (int lane = 0; lane < 3; lane++) if (laneArea(lane).expanded(0, 6).contains(p)){ h.lane = lane; h.step = step; break; }
  return h;
}
double RingsView::angleSteps(Point<float> p, int ring) const {
  const int n = nOf(ring);
  double a = std::atan2(p.y - cy_, p.x - cx_) + TAU / 4; if (a < 0) a += TAU;
  return a / TAU * n;
}
void RingsView::laneAt(Point<float> p){
  if (hit_.lane < 0 || hit_.lane > 1) return;
  const int i = selected, n = nOf(i); const Detail D = detail(n);
  const int c = (int)std::floor((p.x - D.x0) / D.cw); if (c < 0 || c >= n) return;
  const int step = modi(c - (int)std::lround(rot_[(size_t)i] - done_[(size_t)i]), n);
  const auto a = laneArea(hit_.lane);
  const float v = jlimit(0.f, 1.f, 1 - (p.y - a.getY()) / jmax(1.f, a.getHeight()));
  if (step == laneStep_ && std::abs(v - laneLast_) < 0.01f) return;
  laneStep_ = step; laneLast_ = v;
  (hit_.lane == 0 ? lanes.vel : lanes.prob)[(size_t)step] = v;
  if (onLane) onLane(i, step, hit_.lane, v);
}

void RingsView::dropLost(){
  if (lostSeen_ == lost_) return;
  lostSeen_ = lost_; finger_ = { -1, -1 }; touchDown_ = { false, false }; pinching_ = swallow_ = down_ = false; drag_ = Drag::None;
}
void RingsView::mouseDown(const MouseEvent& e){
  dropLost();
  const int id = sourceId(e); int si = slotOf(id);
  if (si > 1){ si = finger_[0] < 0 ? 0 : finger_[1] < 0 ? 1 : 2; if (si > 1) return; finger_[(size_t)si] = id; }
  touch_[(size_t)si] = e.position; touchDown_[(size_t)si] = true;
  if (touchDown_[0] && touchDown_[1]){   // a second finger: pinch or twist, and the first finger's gesture is off
    pinching_ = true; swallow_ = true; drag_ = Drag::None; down_ = false;
    pinchD0_ = touch_[0].getDistanceFrom(touch_[1]); twist0_ = std::atan2(touch_[1].y - touch_[0].y, touch_[1].x - touch_[0].x);
    return;
  }
  swallow_ = false; down_ = true; held_ = false; drag_ = Drag::Undecided; at0_ = at_ = e.position; t0_ = euclid::LiveBus::wallNow();
  hit_ = hitTest(e.position);
  ring_ = hit_.ring; step_ = hit_.step; lane_ = hit_.lane; onHub_ = hit_.hub; onStep_ = hit_.onStep;
  bpm0_ = st_.bpm; laneStep_ = -1; laneLast_ = -1;
  if (ring_ >= 0){ spin_[(size_t)ring_] = 0; lastA_ = angleSteps(e.position, ring_); lastT_ = t0_; vel_ = 0; rowBase_ = rot_[(size_t)ring_]; }
  if (zoom_ == 2 && (lane_ == 0 || lane_ == 1)){ drag_ = Drag::Lane; if (onGestureStart) onGestureStart(); laneAt(e.position); }
  if (zoom_ == 3 && onHub_ && !hit_.chip){   // the middle as a pad: it follows the finger from the first touch
    if (face == 2){ drag_ = Drag::Voice; if (onGestureStart) onGestureStart(); padAt(e.position); }
    else if (face == 0 && centre.xy && inner() < 0){ drag_ = Drag::GenXY; if (onGestureStart) onGestureStart(); padAt(e.position); }
  }
}
void RingsView::padAt(Point<float> p){
  const Focus F = focus(); const float pr = F.ri * (drag_ == Drag::Voice ? 0.94f : 0.86f) * 0.7f, ox = cx_, oy = cy_;
  const float x = jlimit(0.f, 1.f, ((p.x - ox) / pr + 1) / 2), y = jlimit(0.f, 1.f, (-(p.y - oy) / pr + 1) / 2);
  if (drag_ == Drag::Voice){ voice.x = x; voice.y = y; if (onVoice) onVoice(x, y);
    const double t = euclid::LiveBus::wallNow(); if (!st_.playing && onAudition && t - audAt_ > 0.42){ audAt_ = t; onAudition(); } }   // stopped: hear it as you shape it
  else { centre.x = x; centre.y = y; if (onGenXY) onGenXY(x, y); }
}
// a finger moved on a step, in the open row or on the big ring (a row bent round: up is outwards). A hit
// dragged up or down changes the value its tab says; any other way, steps are painted: on from an empty one, off from a hit
void RingsView::startStep(Point<float> p){
  const bool on = st_.rings[ring_].hit(step_); const auto m = p - at0_; const size_t q = (size_t)jlimit(0, 63, step_);
  up_ = { 0, -1 };
  if (zoom_ == 3){ const double th = -TAU / 4 + TAU * (step_ + rot_[(size_t)ring_] - done_[(size_t)ring_]) / nOf(ring_); up_ = { (float)std::cos(th), (float)std::sin(th) }; }
  if (on && std::abs(m.x * up_.x + m.y * up_.y) > std::abs(m.x * up_.y - m.y * up_.x)){
    if (apart(rowLane)){ drag_ = Drag::None; if (onApart) onApart(rowLane, inner() == rowLane); return; }   // (nothing to change here: it goes round by itself)
    drag_ = Drag::Value; valAt_ = p;
    const float v = rowLane == Repeats ? (float)repeatIndex(lanes.rat[q]) : rowLane == Gate ? (float)lanes.gate[q] : rowLane == Pitch ? (float)lanes.deg[q] : laneU(rowLane, step_);
    val0_ = v < 0 ? -0.04f : v;
  } else { drag_ = Drag::Paint; paintOn_ = !on; paintLast_ = -1; painted_ = 0; }
}
// the value follows the finger: the smooth ones by the distance, the ones with notches a notch at a time. Where the glass
// ends too soon (the sides of the big ring), the way there is as short as it has to be
float RingsView::upBy(Point<float> p, float need) const {
  const auto m = p - valAt_; float up = m.x * up_.x + m.y * up_.y;
  if (up > 0){
    if (auto* top = getTopLevelComponent()){
      const auto a = top->getLocalPoint(this, valAt_); const float W = (float)top->getWidth(), H = (float)top->getHeight(); float room = 1e6f;
      if (std::abs(up_.x) > 0.01f) room = jmin(room, (up_.x > 0 ? W - a.x : a.x) / std::abs(up_.x));
      if (std::abs(up_.y) > 0.01f) room = jmin(room, (up_.y > 0 ? H - a.y : a.y) / std::abs(up_.y));
      if (room - 6 < need) up *= need / jmax(12.f, room - 6);
    }
  }
  return up;
}
// one of the ring inside's: the same, but that there's always room
void RingsView::innerDrag(Point<float> p){
  const int lane = inner(), k = hit_.in; if (lane < 0 || k < 0 || k >= innerOf(lane).n) return;
  float& now = (lane == Pitch ? line : own[(size_t)lane]).v[(size_t)k]; float v = now; const float up = upBy(p, lane == Pitch ? 14 * 7.f : lane == Repeats ? 24 * ((float)(REPEATS - 1) - val0_) : lane == Gate ? 18 * (GATE_OWN - val0_) : 130 * (1 - val0_));
  if (lane == Pitch) v = jlimit(jmin(0.f, val0_), 48.f, val0_ + std::round(up / 14)); else if (lane == Repeats) v = (float)REPEAT[jlimit(0, REPEATS - 1, (int)val0_ + (int)std::lround(up / 24))]; else if (lane == Gate) v = jlimit(0.f, GATE_OWN, val0_ + std::round(up / 18));
  else if (lane == Chance) v = std::round(jlimit(0.f, 1.f, val0_ + up / 130) * 20) / 20; else v = jlimit(1 / 127.f, 1.f, val0_ + up / 130);
  if (std::abs(v - now) < 0.004f) return;
  now = v; if (lane != Velocity && onFeel) onFeel(); if (onInner) onInner(selected, lane, k, v);
}
void RingsView::laneDrag(Point<float> p){
  const int i = selected, s = step_; const size_t q = (size_t)jlimit(0, 63, s);
  const float up = upBy(p, rowLane == Repeats ? 24 * ((float)(REPEATS - 1) - val0_) : rowLane == Gate ? 18 * ((float)(GATES - 1) - val0_) : rowLane == Pitch ? 14 * 7.f : 130 * (1 - val0_));
  auto notch = [&](int& now, int v, int lane, float send){ if (v == now) return; now = v; if (onFeel) onFeel(); if (lane == Pitch){ if (onNote) onNote(i, s, v); } else if (onLane) onLane(i, s, lane, send); };
  auto smooth = [&](float& now, float v, int lane){ if (std::abs(v - now) < 0.004f) return; now = v; if (onLane) onLane(i, s, lane, v); };
  auto lock = [&](float& now, int lane){ const float v = val0_ + up / 130; smooth(now, v < 0 ? -1.f : jmin(1.f, v), lane); };   // (below nothing: not set)
  switch (rowLane){
    case Velocity: smooth(lanes.vel[q], jlimit(1 / 127.f, 1.f, val0_ + up / 130), Velocity); break;
    case Chance: smooth(lanes.prob[q], std::round(jlimit(0.f, 1.f, val0_ + up / 130) * 20) / 20, Chance); break;
    case Repeats: { const int v = REPEAT[jlimit(0, REPEATS - 1, (int)val0_ + (int)std::lround(up / 24))]; notch(lanes.rat[q], v, Repeats, (float)v); break; }
    case Gate: { const int v = jlimit(0, GATES - 1, (int)val0_ + (int)std::lround(up / 18)); notch(lanes.gate[q], v, Gate, (float)v); break; }
    case Timbre: lock(lanes.tim[q], Timbre); break;
    case LaneA: lock(lanes.la[q], LaneA); break;
    case LaneB: lock(lanes.lb[q], LaneB); break;
    case Pitch: { const int v = jlimit(0, 48, (int)val0_ + (int)std::lround(up / 14)); notch(lanes.deg[q], v, Pitch, (float)v); break; }
    default: break;
  }
}
// paint, a step at a time: what it was doesn't matter, only that it ends up on (or off). On the piano roll a note goes
// where the finger is
void RingsView::paintStep(int s, Point<float> p){
  if (s < 0 || s >= 64 || ((painted_ >> s) & 1u)) return;
  painted_ |= (uint64_t)1 << s;                       // (once each: what it was shows a frame later)
  const bool hit = st_.rings[selected].hit(s);
  if (rollUp() && paintOn_){ const Roll R = roll(); const int d = jlimit(R.lo, R.hi, R.hi - (int)std::floor((p.y - R.y0) / R.rh)); lanes.deg[(size_t)s] = d; if (onPlace) onPlace(selected, s, d); }
  else if (hit != paintOn_){ if (onToggle) onToggle(selected, s); }
  else return;
  if (onFeel) onFeel();
}
void RingsView::mouseDrag(const MouseEvent& e){
  const int si = slotOf(sourceId(e)); if (si > 1) return;
  touch_[(size_t)si] = e.position;
  if (pinching_){
    if (!touchDown_[0] || !touchDown_[1]) return;
    const float d = touch_[0].getDistanceFrom(touch_[1]);
    if (pinchD0_ > 10 && d / pinchD0_ > 1.3f){ zoomBy(1); pinchD0_ = d; }
    else if (pinchD0_ > 10 && d / pinchD0_ < 0.77f){ zoomBy(-1); pinchD0_ = d; }
    const double a = std::atan2(touch_[1].y - touch_[0].y, touch_[1].x - touch_[0].x);
    double da = a - twist0_; while (da > PI) da -= TAU; while (da < -PI) da += TAU;
    if (std::abs(da) > 0.3){ if (onHits) onHits(selected, da > 0 ? 1 : -1); twist0_ = a; }
    return;
  }
  if (si > 0 || !down_) return;
  const Point<float> p = e.position; at_ = p;
  if (drag_ == Drag::Lane){ laneAt(p); return; }
  if (drag_ == Drag::Undecided){
    if (p.getDistanceFrom(at0_) < 9 || held_) return;
    if (hit_.part == Part::Lane){ drag_ = Drag::None; return; }
    if (hit_.in >= 0){
      const int lane = inner(); if (lane < 0 || hit_.in >= innerOf(lane).n){ drag_ = Drag::None; return; }
      const double th = -TAU / 4 + TAU * hit_.in / innerOf(lane).n; const float v = innerOf(lane).v[(size_t)hit_.in]; up_ = { (float)std::cos(th), (float)std::sin(th) }; valAt_ = p; val0_ = lane == Repeats ? (float)repeatIndex((int)std::lround(v)) : v; drag_ = Drag::Inner;
    }
    else if (stepsHere() && onStep_){ startStep(p); if (drag_ == Drag::None) return; }
    else if (phone && zoom_ == 2){
      const auto m = p - at0_;
      if (step_ < 0){ drag_ = Drag::None; return; }
      if (onStep_ && std::abs(m.y) > std::abs(m.x)){ drag_ = Drag::RollNote; deg0_ = lanes.deg[(size_t)step_]; }
      else { drag_ = Drag::Paint; paintOn_ = !onStep_; paintLast_ = -1; painted_ = 0; }
    } else if (zoom_ == 3){
      if (onHub_ && !hit_.chip){ drag_ = inner() >= 0 ? Drag::Length : face == 1 ? Drag::Octave : Drag::Gen; lastGen_ = 0; }
      else if (hit_.part == Part::Rim) drag_ = Drag::Rotate;
      else { drag_ = Drag::None; return; }
    } else if (zoom_ == 0){
      if (onHub_) drag_ = Drag::Tempo;
      else if (ring_ >= 0){
        const Point<float> u = (at0_ - Point<float>(cx_, cy_)) / jmax(1.f, at0_.getDistanceFrom({ cx_, cy_ }));
        const Point<float> m = p - at0_;
        const float rad = m.x * u.x + m.y * u.y, tan = std::abs(m.x * u.y - m.y * u.x);
        drag_ = std::abs(rad) > tan * 1.2f && !phone ? Drag::Pull : Drag::Rotate;   // a phone mutes on its ring keys
        if (onSelect && ring_ != selected) onSelect(ring_);
      } else return;
    } else if (hit_.part == Part::Notes || hit_.part == Part::Page){ drag_ = Drag::None; return;
    } else if (ring_ >= 0 && lane_ < 0 && !hit_.mute && !hit_.solo && std::abs(p.x - at0_.x) > std::abs(p.y - at0_.y)){
      drag_ = Drag::RowRotate;
      if (onSelect && ring_ != selected && zoom_ == 1) onSelect(ring_);
    } else { drag_ = Drag::None; return; }
    if (drag_ != Drag::Pull && onGestureStart) onGestureStart();
    if (drag_ == Drag::Paint && step_ >= 0){ paintLast_ = step_; paintAt_ = at0_; paintStep(step_, at0_); }   // the first one too
  }
  if (drag_ == Drag::Tempo){
    const double bpm = jlimit(40.0, 250.0, std::round((bpm0_ - (p.y - at0_.y) * 0.25) * 2) / 2);
    if (onTempo) onTempo(bpm);
  } else if (drag_ == Drag::Rotate){
    const int n = nOf(ring_);
    const double a = angleSteps(p, ring_);
    double d = a - lastA_; if (d > n / 2.0) d -= n; if (d < -n / 2.0) d += n;
    lastA_ = a; rot_[(size_t)ring_] += d;
    const double t = euclid::LiveBus::wallNow(), dt = t - lastT_;
    if (dt > 0.001){ vel_ = vel_ * 0.6 + 0.4 * (d / dt); lastT_ = t; }
    commitRotation(ring_);
  } else if (drag_ == Drag::RowRotate){
    const float cw = zoom_ == 1 ? (hit_.part == Part::Head ? openGeo(ring_).cw * 0.6f : grid().cellW) : detail(nOf(ring_)).cw;
    rot_[(size_t)ring_] = rowBase_ + (p.x - at0_.x) / jmax(1.f, cw);
    commitRotation(ring_);
  } else if (drag_ == Drag::Pull){
    pull_[(size_t)ring_] = p.getDistanceFrom({ cx_, cy_ }) - (rOut_ - (float)ring_ * sp_);
  } else if (drag_ == Drag::Gen || drag_ == Drag::Octave){
    const int st = (int)std::lround(-(p.y - at0_.y) / (drag_ == Drag::Gen ? 16.0 : 44.0));
    if (st != lastGen_){ if (drag_ == Drag::Gen){ if (onGen) onGen(selected, st - lastGen_); } else if (onOctave) onOctave(st - lastGen_); lastGen_ = st; }
  } else if (drag_ == Drag::Length){
    const int st = (int)std::lround(-(p.y - at0_.y) / 16.0); if (st != lastGen_){ if (onLength && inner() >= 0) onLength(selected, inner(), st - lastGen_); lastGen_ = st; if (onFeel) onFeel(); }
  } else if (drag_ == Drag::Inner) innerDrag(p);
  else if (drag_ == Drag::Voice || drag_ == Drag::GenXY) padAt(p);
  else if (drag_ == Drag::Value) laneDrag(p);
  else if (drag_ == Drag::Paint){
    // every step on the way there, however fast the finger went
    const auto from = paintLast_ < 0 ? at0_ : paintAt_; const int n = jlimit(1, 40, (int)(from.getDistanceFrom(p) / 12) + 1); paintAt_ = p;
    for (int k = 0; k <= n; k++){
      const auto at = from + (p - from) * ((float)k / (float)n); const int s = stepUnder(at);
      if (s < 0 || s == paintLast_) continue;
      paintLast_ = s; paintStep(s, at);
    }
  } else if (drag_ == Drag::RollNote && step_ >= 0){
    const Roll Rl = roll(); const int deg = jlimit(0, 48, deg0_ - (int)std::lround((p.y - at0_.y) / Rl.rh));
    if (deg != lanes.deg[(size_t)step_]){ lanes.deg[(size_t)step_] = deg; if (onNote) onNote(selected, step_, deg); }
  }
}
void RingsView::mouseUp(const MouseEvent& e){
  const int si = slotOf(sourceId(e)); if (si > 1) return;
  touchDown_[(size_t)si] = false; finger_[(size_t)si] = -1;
  if (pinching_){ if (!touchDown_[0] && !touchDown_[1]) pinching_ = false; return; }
  if (si > 0 || !down_) return;
  down_ = false;
  if (swallow_){ drag_ = Drag::None; return; }
  if (drag_ == Drag::Undecided && !held_){
    if (hit_.part == Part::Lane){ const int c = rowChips()[(size_t)hit_.chipK]; if (c < 0) more_ = !more_; else if (c == rowLane && c < 4 && onLanePage) onLanePage(c); else rowLane = c; }
    else if (hit_.in >= 0){ if (inner() == Pitch && hit_.in < line.n && onHearNote) onHearNote(ring_, hit_.in); }
    else if (stepsHere() && onStep_){ if (onToggle) onToggle(ring_, step_); }
    else if (phone && zoom_ == 2){
      if (hit_.part == Part::Notes) toRow();
      else if (hit_.chip){ page_ = hit_.chipK; pageAt_ = euclid::LiveBus::wallNow(); }
      else if (step_ >= 0){
        if (onStep_){ if (onToggle) onToggle(ring_, step_); }
        else if (hit_.deg >= 0){ if (onGestureStart) onGestureStart(); lanes.deg[(size_t)step_] = hit_.deg; if (onPlace) onPlace(ring_, step_, hit_.deg); }
      }
    } else if (zoom_ == 3){
      if (hit_.chip){ if (face == 2) scopeMode = (scopeMode + 1) % 3; else if (onGenPick) onGenPick(); }
      else if (onHub_ && face != 2 && (inner() >= 0 || !(face == 0 && centre.xy))){ if (onPlay) onPlay(); }
    } else if (zoom_ == 0){
      if (onHub_){ if (onPlay) onPlay(); }
      else if (ring_ >= 0){
        if (onSelect && ring_ != selected) onSelect(ring_);
        if (phone) setZoom(3);   // a phone: tap a ring to go into it
        else if (onStep_ && onToggle) onToggle(ring_, step_);
      }
    } else if (zoom_ == 1){
      if (hit_.mute){ if (onMute) onMute(ring_); }
      else if (hit_.solo){ if (onSolo) onSolo(ring_); }
      else if (hit_.part == Part::Head) openRow(false);
      else if (hit_.part == Part::Notes) setZoom(2);
      else if (hit_.part == Part::Page){ rowPage_ = (rowPage_ + 1) % jmax(1, openGeo(ring_).pages); rowPageAt_ = euclid::LiveBus::wallNow(); }
      else if (hit_.part == Part::Row){ if (ring_ != selected){ selected = ring_; rowPage_ = 0; if (onSelect) onSelect(ring_); } openRow(true); }
      else if (hit_.chip && ring_ >= 0){ if (onSelect && ring_ != selected) onSelect(ring_); setZoom(2); }
      else if (ring_ >= 0){
        if (onSelect && ring_ != selected) onSelect(ring_);
        if (onStep_ && onToggle) onToggle(ring_, step_);
      }
    } else {
      if (onStep_ && onToggle) onToggle(ring_, step_);
      else if (lane_ == 2 && step_ >= 0){
        const int v = lanes.rat[(size_t)step_] % 4 + 1; lanes.rat[(size_t)step_] = v;
        if (onGestureStart) onGestureStart();
        if (onLane) onLane(ring_, step_, 2, (float)v);
      }
    }
  } else if (drag_ == Drag::Rotate){
    const double since = euclid::LiveBus::wallNow() - lastT_;
    if (std::abs(vel_) > 5 && since < 0.08) spin_[(size_t)ring_] = jlimit(-40.0, 40.0, vel_);
  } else if (drag_ == Drag::Pull){
    const float d = ringRadius(ring_);
    if (d < hubR_ * 1.25f){ if (onMute) onMute(ring_); }
    else if (d > rOut_ + sp_ * 0.8f){ if (onSolo) onSolo(ring_); }
  }
  drag_ = Drag::None;
}
void RingsView::mouseMagnify(const MouseEvent&, float scale){
  magAcc_ *= scale;
  if (magAcc_ > 1.25f){ zoomBy(1); magAcc_ = 1; }
  else if (magAcc_ < 0.8f){ zoomBy(-1); magAcc_ = 1; }
}
void RingsView::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w){
  if (!(e.mods.isCtrlDown() || e.mods.isCommandDown()) || std::abs(w.deltaY) < 0.01f) return;
  const double t = euclid::LiveBus::wallNow();
  if (t - wheelAt_ < 0.25) return;
  wheelAt_ = t; zoomBy(w.deltaY > 0 ? 1 : -1);
}
// in (+1) or out: a phone within its lens (the rings and the big ring; the matrix and the row), elsewhere 0, 1, 2
void RingsView::zoomBy(int d){
  if (rowsUi() && zoom_ == 1 && (d > 0) != open_){ openRow(d > 0); return; }   // a row opens, or closes, on the way
  if (phone) setZoom(d > 0 ? (zoom_ == 0 ? 3 : zoom_ == 1 ? 2 : zoom_) : (zoom_ == 3 ? 0 : zoom_ == 2 ? 1 : zoom_));
  else setZoom(jlimit(0, 2, (zoom_ == 3 ? 0 : zoom_) + d));
}

}  // namespace eui
