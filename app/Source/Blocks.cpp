#include "Blocks.h"
#include "KeyRows.h"
#include "../../ui/Theme.h"
#include "Crash.h"
#include "Phone.h"

using namespace juce;

namespace blocks {
PartBlocks of(const Engine& E, int p, Kept& before){
  PartBlocks to{}; const size_t n = jmin(E.rings.size(), to.size()); auto R = [&E, p](size_t r) -> const euclid::Ring& { return E.partRing(p, (int)r); };
  for (size_t r = 0; r < n; r++){ const auto& kept = E.keptRing(p, (int)r); auto& q = to[r]; if (kept && kept == before.of[r]){ q = before.b[r]; continue; }
    const auto& t = R(r); q.by = (int)r; q.n = jlimit(1, euclid::STEPS_MAX, t.n); if (t.mode != euclid::Mode::Reply) for (int j = 0; j < q.n; j++) if (E.stepHit(t, j)) q.hits |= (uint64_t)1 << j; q.plays = q.hits != 0;
    q.moves = false; if (t.mo){ double most = 0; const euclid::MotionLine* w = nullptr; for (int l = 0; l < euclid::MOTION_LANES; l++) if (const auto* m = Engine::motionOf(t.mo, l)){ int lo = 0, hi = 0; for (auto& x : m->p){ lo = jmin(lo, (int)x.v); hi = jmax(hi, (int)x.v); } if (hi - lo > most){ most = hi - lo; w = m; } }
      if (w){ q.moves = true; double top = 0.12; for (auto& x : w->p) top = jmax(top, std::abs(x.v) / 1000.0); for (size_t k = 0; k < q.line.size(); k++) q.line[k] = (int8_t)std::lround(100 * w->at((double)k / (double)(q.line.size() - 1)) / top); } }
    if (before.of[r] != kept) before.of[r] = kept; before.b[r] = q; }
  for (size_t r = 0; r < n; r++) if (R(r).mode == euclid::Mode::Reply){   // an answer: what it answers, turned round where the answer is
    size_t from = r; bool back = false; for (size_t k = 0; k < n && from < n && R(from).mode == euclid::Mode::Reply; k++){ back = back != (R(from).rp.fx == "rev"); from = (size_t)jmax(0, R(from).rp.src); }
    if (from >= n || R(from).mode == euclid::Mode::Reply) continue;   // (they only answer each other: nothing plays)
    auto& q = to[r]; const auto& src = to[from]; q.by = (int)from; q.back = back; q.n = src.n; q.plays = src.plays; if (!back) q.hits = src.hits; else for (int j = 0; j < src.n; j++) if ((src.hits >> j) & 1u) q.hits |= (uint64_t)1 << (src.n - 1 - j); }
  return to;
}
std::vector<Rectangle<float>> marks(const Block& q, Rectangle<float> b){
  std::vector<Rectangle<float>> o; if (!q.hits || q.n < 1) return o;
  const float all = b.getWidth() - 10; int by = 1; while (by < q.n && all * (float)by / (float)q.n < 3.4f) by *= 2;   // (a mark and the gap after it: enough to tell two apart)
  const float z = all * (float)by / (float)q.n;
  for (int j = 0; j < q.n; j += by){ const uint64_t these = (by >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << by) - 1) << j; if (q.hits & these) o.push_back({ b.getX() + 5 + (float)(j / by) * z, b.getY() + b.getHeight() * 0.28f, z * 0.45f, b.getHeight() * 0.44f }); }
  return o;
}
void drawMoves(Graphics& g, const Block& q, Rectangle<float> b, Colour ink){
  if (!q.moves) return; const auto r = b.withTrimmedLeft(5).withTrimmedRight(5).withTop(b.getY() + b.getHeight() * 0.77f).withTrimmedBottom(jmax(2.f, b.getHeight() * 0.07f)); Path w;
  for (size_t k = 0; k < q.line.size(); k++){ const Point<float> p(r.getX() + r.getWidth() * (float)k / (float)(q.line.size() - 1), r.getCentreY() - (float)q.line[k] / 100.f * r.getHeight() / 2); if (k == 0) w.startNewSubPath(p); else w.lineTo(p); }
  g.setColour(ink); g.strokePath(w, PathStrokeType(1.7f, PathStrokeType::curved, PathStrokeType::rounded));
}
RectangleList<float> list(const std::vector<Rectangle<float>>& m){ RectangleList<float> l; l.ensureStorageAllocated((int)m.size()); for (auto& k : m) l.addWithoutMerging(k); return l; }
String letter(int part){ return String::charToString((juce_wchar)('A' + part)); }
String letters(uint32_t parts){
  StringArray l; for (int p = 0; p < euclid::PARTS_MAX; p++) if ((parts >> p) & 1u) l.add(letter(p));
  if (l.size() < 2) return l.joinIntoString({}); const String last = l[l.size() - 1]; l.remove(l.size() - 1); return l.joinIntoString(", ") + " and " + last;
}
}

// ----- Chips -----
Rectangle<int> Chips::chip(int k) const {   // a finger's width each, and what's left goes by the words
  const int n = jmax(1, words_.size()), w = getWidth() - labelW, least = jmin(44, w / n), more = w - n * least; int all = 0, before = 0; for (int i = 0; i < words_.size(); i++){ const int l = words_[i].length(); if (i < k) before += l; all += l; }
  all = jmax(1, all); const int a = k * least + before * more / all, b = (k + 1) * least + (before + words_[k].length()) * more / all; return { labelW + a, 0, b - a, getHeight() };
}
int Chips::under(Point<float> p) const { for (int k = 0; k < words_.size(); k++) if (chip(k).toFloat().expanded(0, 12).contains(p)) return k; return -1; }
void Chips::mouseDrag(const MouseEvent& e){ const int k = under(e.position); if (k != at_){ at_ = k; if (k >= 0) phone::tick(); repaint(); } }
void Chips::mouseUp(const MouseEvent& e){ const int k = under(e.position); at_ = -1; repaint(); if (k >= 0 && (again || k != lit_)){ crash::crumb(getName() + " = " + words_[k]); if (onPick) onPick(k); } }
void Chips::paint(Graphics& g){
  const auto& t = eui::theme(); if (label.isNotEmpty()) rows::label(g, label, Rectangle<int>(0, 0, labelW - 6, getHeight()).toFloat(), t.quiet);
  g.setColour(Colour(0xff0E0F11)); g.fillRoundedRectangle(getLocalBounds().withTrimmedLeft(labelW).toFloat(), 9);
  for (int k = 0; k < words_.size(); k++){
    const auto c = chip(k).toFloat().reduced(3); const bool on = k == (at_ >= 0 ? at_ : lit_), new_ = at_ >= 0 && at_ != lit_;
    if (on){ g.setColour(new_ ? t.keyHi : t.text); g.fillRoundedRectangle(c, 7); }
    g.setColour(on ? new_ ? Colours::white : t.body : t.print); Font f = t.mono(13, 600); const float room = c.getWidth() - 4; if (GlyphArrangement::getStringWidth(f, words_[k]) > room){ f = t.mono(12, 600); const float w = GlyphArrangement::getStringWidth(f, words_[k]); if (w > room) f = f.withHorizontalScale(jmax(0.85f, room / w)); } g.setFont(f); g.drawText(words_[k], c, Justification::centred, false);
  }
}
