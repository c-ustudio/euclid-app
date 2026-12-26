#include "ScopeView.h"
#include "Theme.h"
#include <cmath>

using namespace juce;

namespace eui {

namespace scope {
void fft(std::vector<std::complex<float>>& a){
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; i++){ size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
  for (size_t len = 2; len <= n; len <<= 1){
    const float ang = -2 * MathConstants<float>::pi / (float)len; const std::complex<float> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len){ std::complex<float> w(1, 0);
      for (size_t k = 0; k < len / 2; k++){ const auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; } }
  }
}
String noteOfHz(float hz){
  static const char* N[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
  const int m = jlimit(0, 127, (int)std::lround(69 + 12 * std::log2(hz / 440.f))); return String(N[m % 12]) + String(m / 12 - 1);
}
bool hold(const float* b, int n, double rate, float hz, double minLen, double& t0, double& win){
  const double P = hz > 0 ? rate / hz : 0;
  if (P > 4 && P * 2 + minLen < n){
    const int K = jlimit(1, 32, (int)std::ceil(minLen / P)); win = K * P;
    const int s0 = jmax(1, (int)(n - win - P - 4)); int m = s0; float mv = -2;
    for (int k = s0; k < s0 + (int)P && k < n - 1; k++) if (b[k] > mv){ mv = b[k]; m = k; }   // the cycle's peak: one a cycle, so it stands still
    t0 = m; return true;
  }
  win = jmin((double)n - 600, jmax(256.0, minLen)); t0 = n - win - 2;
  for (int k = (int)t0; k > n - win - 600 && k > 1; k--) if (b[k - 1] <= 0 && b[k] > 0){ t0 = k; break; }
  return false;
}
std::vector<float> peaks(const float* data, size_t n, int bins){
  std::vector<float> P((size_t)bins, 0.f); float top = 1e-6f;
  for (int k = 0; k < bins; k++){
    const size_t a = n * (size_t)k / (size_t)bins, z = jmax(a + 1, n * (size_t)(k + 1) / (size_t)bins); float m = 0;
    for (size_t q = a; q < z && q < n; q++) m = jmax(m, std::abs(data[q]));
    P[(size_t)k] = m; top = jmax(top, m);
  }
  for (auto& v : P) v = jlimit(0.f, 1.f, 1 + 20 * std::log10(jmax(1e-6f, v / top)) / 48);
  return P;
}
double turns(const float* x, size_t len, double rate, double hz, double t, float* w, int n){
  const double P = rate / jmax(1.0, hz); double k = std::round(jmax(0.0, t) / (P / rate));
  while (k > 0 && k * P + 2 * P + 2 >= (double)len) k--;
  const double a = std::round(k * P); if (a + 2 * P + 2 >= (double)len) return -1;
  float sum = 0, top = 1e-6f;
  for (int j = 0; j < n; j++){ const double q = a + 2 * P * j / (n - 1); const size_t i = (size_t)q; const float f = (float)(q - (double)i); w[j] = x[i] + (x[i + 1] - x[i]) * f; sum += w[j] * w[j]; top = jmax(top, std::abs(w[j])); }
  const float g = 1 / jmax(1e-6f, std::sqrt(sum / (float)n) * 1.8f, top / 1.1f); for (int j = 0; j < n; j++) w[j] *= g;
  return a / rate;
}
}  // namespace scope

static std::vector<ScopeView*>& all(){ static std::vector<ScopeView*> v; return v; }   // (the message thread's)
ScopeView::ScopeView() : vb_(this, [this]{ if (!asleep) frame(); }) { setOpaque(false); all().push_back(this); }
ScopeView::~ScopeView(){ auto& v = all(); v.erase(std::remove(v.begin(), v.end(), this), v.end()); }

void ScopeView::frame(){
  if (!isVisible() || getWidth() <= 0) return;
  if (opened.on){
    if (onFrame) onFrame();
    float far = 0; if (!drew_ && opened.has){ drawn_ = opened.wave; drew_ = true; }
    for (size_t k = 0; k < drawn_.size(); k++) far = jmax(far, std::abs(opened.wave[k] - drawn_[k]));
    if (far > 0.003f) for (size_t k = 0; k < drawn_.size(); k++) drawn_[k] += (opened.wave[k] - drawn_[k]) * 0.45f; else drawn_ = opened.wave;   // (it's there in a few frames, and doesn't jump)
    const bool lo = low(), all = stale_ || lo || wasLow_, wave = far > 0 || stirred_; stale_ = stirred_ = false; wasLow_ = lo;
    if (all) repaint(); else if (wave) repaint(getLocalBounds().withBottom((int)noteArea().getY() - 22));   // (only the wave moved, and the fingers' marks on it)
    return;
  }
  const double t = Time::getMillisecondCounterHiRes() / 1000;
  if (readWave){
    buf_.resize(4096); float hz = 0; const int got = readWave(ring, buf_.data(), 4096, hz); if (got < 4096) buf_.clear();
    hz_ = hz; float pk = 0; for (size_t k = buf_.size() > 2048 ? buf_.size() - 2048 : 0; k < buf_.size(); k++) pk = jmax(pk, std::abs(buf_[k]));
    if (!buf_.empty() && pk > 0.01f){ held_ = buf_; heldHz_ = hz; heldAt_ = t; }
  }
  if (down_ && t - downAt_ > 0.22 && !(isPlaying && isPlaying()) && onHear && t - heardAt_ > 0.45){ heardAt_ = t; onHear(); }   // held while stopped: hear it
  repaint();
}

void ScopeView::paint(Graphics& g){
  if (opened.on){ paintOpened(g); return; }
  const auto& T = theme(); auto r = getLocalBounds().toFloat();
  g.setColour(Colour(0xff050606)); g.fillRoundedRectangle(r, 10);
  g.setColour(T.sLine); g.drawRoundedRectangle(r.reduced(0.5f), 10, 1);
  auto area = r.reduced(10, 8).withTrimmedBottom(16); const float W = area.getWidth(), H = area.getHeight(), x0 = area.getX(), y0 = area.getY();
  const double t = Time::getMillisecondCounterHiRes() / 1000;
  const float* b = buf_.data(); int N = (int)buf_.size(); float hz = hz_, alpha = 1;
  float pk = 0; for (int k = jmax(0, N - 2048); k < N; k++) pk = jmax(pk, std::abs(b[k]));
  if ((N < 4096 || pk < 0.01f) && held_.size() == 4096 && t - heldAt_ < 3){   // just stopped: the last sound heard, fading
    b = held_.data(); N = 4096; hz = heldHz_; alpha = (float)jlimit(0.0, 1.0, 1 - (t - heldAt_ - 0.5) / 2.5); pk = 0; for (int k = 2048; k < N; k++) pk = jmax(pk, std::abs(b[k]));
  }
  const bool live = N >= 4096 && pk > 0.0015f;
  const bool rec = mode == 0 && !sample.peaks.empty() && sample.dur > 0;
  g.setColour(T.sLine); g.drawHorizontalLine((int)(y0 + H / 2), x0, x0 + W);
  if (rec){   // the sample: its peaks, the part that plays lit, and the live sound over it
    const int P = (int)sample.peaks.size(); const double s0 = sample.start / sample.dur, s1 = sample.end > 0 ? sample.end / sample.dur : 1.0;
    const float bw = W / P;
    for (int k = 0; k < P; k++){
      const double u = (k + 0.5) / P; const float v = jmax(0.02f, sample.peaks[(size_t)k]) * H * 0.46f;
      g.setColour(colour.withAlpha(u >= s0 && u <= s1 ? 0.8f : 0.2f)); g.fillRect(x0 + k * bw, y0 + H / 2 - v, jmax(1.f, bw * 0.7f), 2 * v);
    }
    g.setColour(T.sText.withAlpha(0.7f)); for (double u : { s0, s1 }) if (u > 0.0005 && u < 0.9995) g.drawVerticalLine((int)(x0 + u * W), y0, y0 + H);
  } else if (mode == 0 && live){   // the wave, held still on its note
    double t0, win; scope::hold(b, N, rate, hz, 420, t0, win);
    const float amp = H * 0.44f / jmax(pk, 0.05f); Path w;
    for (int x = 0; x <= (int)W; x++){
      const double p = t0 + win * x / W; const int q = jlimit(0, N - 2, (int)p); const float fr = (float)(p - q), v = b[q] + (b[q + 1] - b[q]) * fr;
      const Point<float> pt(x0 + x, jlimit(y0 + 1, y0 + H - 1, y0 + H / 2 - v * amp)); if (x == 0) w.startNewSubPath(pt); else w.lineTo(pt);
    }
    g.setColour(colour.withAlpha(0.25f * alpha)); g.strokePath(w, PathStrokeType(4.f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(colour.withAlpha(alpha)); g.strokePath(w, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
  } else if (mode == 1){   // the spectrum, low to high; where the note's harmonics fall
    const float lo = 30, hi = (float)jmin(16000.0, rate / 2), lx = std::log(lo), span = std::log(hi) - lx;
    auto xOf = [&](float f){ return x0 + (std::log(f) - lx) / span * W; };
    g.setColour(T.sLine); for (float f : { 100.f, 1000.f, 10000.f }) g.drawVerticalLine((int)xOf(f), y0, y0 + H);
    if (hz > 0) for (int h = 1; h <= 48 && h * hz < hi; h++){ g.setColour(T.sText.withAlpha(h == 1 ? 0.32f : 0.1f)); g.drawVerticalLine((int)xOf(h * hz), h == 1 ? y0 : y0 + H * 0.55f, y0 + H); }
    if (live){
      std::vector<std::complex<float>> a(4096);
      for (int k = 0; k < 4096; k++){ const float wn = 0.5f - 0.5f * std::cos(2 * MathConstants<float>::pi * k / 4095); a[(size_t)k] = { b[k] * wn, 0 }; }
      scope::fft(a); const double bin = rate / 4096;
      Path sp; sp.startNewSubPath(x0, y0 + H);
      for (int x = 0; x <= (int)W; x += 2){
        const double f0 = std::exp(lx + span * x / W), f1 = std::exp(lx + span * (x + 2) / W);
        const int i0 = jlimit(1, 2047, (int)(f0 / bin)), i1 = jlimit(i0 + 1, 2048, (int)std::ceil(f1 / bin));
        float m = 0; for (int q = i0; q < i1; q++) m = jmax(m, std::abs(a[(size_t)q]));
        const float db = 20 * std::log10(jmax(1e-7f, m / 1024)), v = jlimit(0.f, 1.f, (db + 90) / 80);
        sp.lineTo(x0 + x, y0 + H - v * (H - 2));
      }
      Path fill = sp; fill.lineTo(x0 + W, y0 + H); fill.closeSubPath();
      g.setColour(colour.withAlpha(0.18f * alpha)); g.fillPath(fill);
      g.setColour(colour.withAlpha(alpha)); g.strokePath(sp, PathStrokeType(1.4f));
    }
  } else if (mode == 2 && live){   // XY
    const double P = hz > 0 ? rate / hz : 48; const int d = jmax(1, (int)std::lround(P / 4)), n = jmin(N - d - 1, jmax(1024, (int)(P * 3)));
    const int s0 = N - d - n; float m = 0.05f; for (int k = s0; k < N; k++) m = jmax(m, std::abs(b[k]));
    const float R = jmin(W, H) * 0.46f / m, cx = x0 + W / 2, cy = y0 + H / 2; Path xy;
    for (int k = 0; k < n; k++){ const Point<float> pt(cx + jlimit(-1.1f, 1.1f, b[s0 + k]) * R, cy - jlimit(-1.1f, 1.1f, b[s0 + k + d]) * R); if (k == 0) xy.startNewSubPath(pt); else xy.lineTo(pt); }
    g.setColour(colour.withAlpha(0.85f * alpha)); g.strokePath(xy, PathStrokeType(1.2f));
  }
  if (!live && !rec){ g.setColour(T.sQuiet); g.setFont(T.mono(10, 600)); g.drawText((isPlaying && isPlaying()) ? "" : "HOLD TO HEAR IT", area, Justification::centred, false); }
  // the readout: the note, and the view
  const String view = mode == 1 ? "SPECTRUM" : mode == 2 ? "XY" : rec ? "SAMPLE" : "WAVE";
  g.setColour(T.sQuiet); g.setFont(T.mono(9.5f, 600));
  auto row = r.reduced(12, 6).removeFromBottom(14);
  spaced(g, hz > 0 && live ? scope::noteOfHz(hz) + "  " + (hz < 1000 ? String(hz, 1) : String((int)hz)) + " HZ" : String(), row, Justification::centredLeft, 1.2f);
  spaced(g, view + juce::String(juce::CharPointer_UTF8("  \xe2\x96\xbe")), row, Justification::centredRight, 1.2f);
}

void ScopeView::mouseDown(const MouseEvent& e){ if (opened.on){ openedDown(e); return; } down_ = true; downAt_ = Time::getMillisecondCounterHiRes() / 1000; heardAt_ = -10; }
void ScopeView::mouseUp(const MouseEvent& e){
  if (opened.on || hand(e.source)){ openedUp(e); return; }
  const double t = Time::getMillisecondCounterHiRes() / 1000; down_ = false;
  if (t - downAt_ < 0.22){ mode = (mode + 1) % 3; if (onMode) onMode(mode); repaint(); }   // a tap: the next view
}

// =================================================================================================================
// opened up
void ScopeView::show(){ stale_ = true; }
void ScopeView::settle(){ drawn_ = opened.wave; drew_ = opened.has; repaint(); }
Rectangle<float> ScopeView::noteArea() const {
  const bool all = !sample.peaks.empty(), beside = opened.left > 0 && !all;
  auto r = getLocalBounds().toFloat().reduced(16, 0).withTrimmedTop((float)opened.head); r.removeFromBottom(18.f + (beside ? 0.f : (float)opened.foot));
  if (all) return r.withTrimmedTop(10).withTrimmedBottom(10);   // a sample is all there is to see
  const auto n = r.removeFromBottom(jlimit(52.f, 104.f, (float)getHeight() * 0.2f)); return beside ? n.withLeft((float)opened.left) : n;
}
Rectangle<float> ScopeView::waveArea() const {
  auto r = getLocalBounds().toFloat().reduced(16, 0).withTrimmedTop((float)opened.head); if (!sample.peaks.empty()) return {};
  return r.withBottom(noteArea().getY() - 24);
}
float ScopeView::xOf(double s) const { const auto a = noteArea(); const double u = !sample.peaks.empty() ? s / jmax(1e-6, sample.dur) : std::sqrt(jmax(0.0, s) / opened.span); return a.getX() + a.getWidth() * (float)jlimit(0.0, 1.0, u); }
double ScopeView::secsAt(float x) const { const auto a = noteArea(); const double u = jlimit(0.0, 1.0, (double)(x - a.getX()) / jmax(1.f, a.getWidth())); return !sample.peaks.empty() ? u * sample.dur : u * u * opened.span; }

void ScopeView::openedDown(const MouseEvent& e){
  if (hand(e.source)) cancel();                // (the same finger again: its lift got lost)
  const auto p = e.position; Grip g = Grip::None; bool wave = false, other = false;
  for (auto& h : hands_){ wave = wave || h.grip == Grip::Wave; other = other || (h.grip != Grip::None && h.grip != Grip::Wave); }
  if (other) return;                                                        // one thing at a time: only the wave takes more fingers
  if (!sample.peaks.empty()){
    if (!opened.trims) return;
    const float a = xOf(sample.start), z = xOf(sample.end > 0 ? sample.end : sample.dur), da = std::abs(p.x - a), dz = std::abs(p.x - z);
    if (jmin(da, dz) > 28) return;
    g = da < dz || (da == dz && p.x < a) ? Grip::From : Grip::To;
  } else if (p.y >= noteArea().getY() - 12){
    if (wave) return;
    g = opened.ends && opened.end > 0 && std::abs(p.x - xOf(opened.end)) < 28 ? Grip::End : Grip::Moment;
  } else if (p.y >= waveArea().getY() - 8){
    if (!opened.has || (wave && !opened.holds)) return;
    g = Grip::Wave;
  } else return;
  for (auto& h : hands_) if (h.grip == Grip::None){ h = { e.source, g, p, p, false }; break; }
  if (g == Grip::Wave && !wave && onHold) onHold();
  if (g == Grip::Moment && onMoment) onMoment(secsAt(p.x));
  show();
}
bool ScopeView::low() const {
  const auto a = waveArea(); const float lim = noteArea().getY() - 56, foot = a.getCentreY() + 1.1f * a.getHeight() * 0.42f;
  for (auto& h : hands_) if (h.grip == Grip::Wave && (opened.holds ? jmin(foot, h.at.y) : h.at.y) > lim) return true;
  return false;
}
void ScopeView::pulled(){
  const auto a = waveArea(); const float amp = a.getHeight() * 0.42f; std::vector<Point<float>> at;
  for (auto& h : hands_) if (h.grip == Grip::Wave && h.moved) at.push_back({ jlimit(0.f, 1.f, (h.at.x - a.getX()) / a.getWidth()), jlimit(-1.1f, 1.1f, (a.getCentreY() - h.at.y) / amp) });
  if (!at.empty() && onPull) onPull(at);
}
void ScopeView::mouseDrag(const MouseEvent& e){
  auto* h = hand(e.source); if (!h) return;
  h->at = e.position;
  if (!h->moved){ if (h->grip != Grip::Moment && h->at.getDistanceFrom(h->from) < 6) return; h->moved = true; }
  if (h->grip != Grip::Moment) moved_ = true;
  switch (h->grip){
    case Grip::Wave: if (opened.holds) pulled(); else if (onDrag) onDrag(h->at.x - h->from.x, h->from.y - h->at.y); break;
    case Grip::Moment: if (onMoment) onMoment(secsAt(h->at.x)); break;
    case Grip::End: if (onEnd) onEnd(secsAt(h->at.x)); break;
    case Grip::From: if (onTrim) onTrim(0, secsAt(h->at.x)); break;
    case Grip::To: if (onTrim) onTrim(1, secsAt(h->at.x)); break;
    default: break;
  }
  if (h->grip == Grip::Wave) stirred_ = true; else show();
}
void ScopeView::openedUp(const MouseEvent& e){
  auto* h = hand(e.source); if (!h) return;
  const Hand was = *h; *h = {}; bool left = false; for (auto& q : hands_) left = left || q.grip != Grip::None;
  show();
  if (left){ if (was.moved) pulled(); return; }                             // (the other finger holds on)
  if (moved_){ moved_ = false; if (onDone) onDone(true); }
  else if (was.grip == Grip::Wave && onTap) onTap();
}
void ScopeView::cancel(){
  bool any = false; for (auto& h : hands_){ any = any || h.grip != Grip::None; h = {}; }
  const bool m = moved_; moved_ = false; if (any) show(); if (m && onDone) onDone(false);
}
void ScopeView::cancelTouch(int index){ const auto v = all(); for (auto* s : v){ bool its = index < 0; for (auto& h : s->hands_) its = its || (h.grip != Grip::None && h.source->getIndex() == index); if (its) s->cancel(); } }

void ScopeView::paintOpened(Graphics& g){
  const auto& T = theme(); const auto all = getLocalBounds().toFloat();
  g.setColour(T.screen); g.fillRoundedRectangle(all, 10);
  const auto n = noteArea();
  auto word = [&](const String& s, Rectangle<float> r, Justification j, Colour c){ g.setColour(c); g.setFont(T.mono(12, 600)); spaced(g, s.toUpperCase(), r, j, 1.1f); };
  auto grip = [&](float x, bool held){   // a thing to drag: a bar with a hold
    g.setColour(T.sText.withAlpha(0.9f)); g.fillRect(x - 0.75f, n.getY() - 4, 1.5f, n.getHeight() + 8);
    const auto k = Rectangle<float>(held ? 18.f : 14.f, 30).withCentre({ x, n.getCentreY() }); g.setColour(T.screen); g.fillRoundedRectangle(k.expanded(2), 7); g.setColour(held ? Colours::white : T.sText); g.fillRoundedRectangle(k, 5);
    g.setColour(T.screen); for (float d : { -2.f, 2.f }) g.fillRect(x + d - 0.6f, k.getCentreY() - 6, 1.2f, 12.f);
  };
  auto holding = [&](Grip q){ for (auto& h : hands_) if (h.grip == q) return true; return false; };
  if (!sample.peaks.empty()){   // the whole sample, the part that plays lit
    const int P = (int)sample.peaks.size(); const float bw = n.getWidth() / (float)P, m = n.getCentreY(); const double end = sample.end > 0 ? sample.end : sample.dur;
    for (int k = 0; k < P; k++){
      const double u = (k + 0.5) / P * sample.dur; const float v = jmax(0.012f, sample.peaks[(size_t)k]) * n.getHeight() * 0.48f; const bool in = u >= sample.start && u <= end;
      g.setColour(in ? colour : T.sQuiet.withAlpha(0.45f)); g.fillRect(n.getX() + (float)k * bw, m - v, jmax(1.f, bw * 0.66f), 2 * v);
    }
    if (opened.trims){ grip(xOf(sample.start), holding(Grip::From)); grip(xOf(end), holding(Grip::To)); }
    word(opened.words, { n.getX(), n.getBottom() + 10, n.getWidth(), 14 }, Justification::centredLeft, T.sQuiet);
    word(String(end - sample.start, 2) + " s", { n.getX(), n.getBottom() + 10, n.getWidth(), 14 }, Justification::centredRight, T.sText);
    return;
  }
  const auto a = waveArea(); const float m = a.getCentreY(), amp = a.getHeight() * 0.42f;
  g.setColour(T.sLine); g.fillRect(a.getX(), m - 0.5f, a.getWidth(), 1.f); g.fillRect(a.getCentreX() - 0.5f, a.getY() + 4, 1.f, a.getHeight() - 8);   // (one turn, and another)
  if (!opened.has){ word("Listening", a, Justification::centred, T.sQuiet); return; }
  auto yOf = [&](float u){ const float q = jlimit(0.f, 1.f, u) * (float)(TURN - 1); const int i = jmin(TURN - 2, (int)q); return m - (drawn_[(size_t)i] + (drawn_[(size_t)i + 1] - drawn_[(size_t)i]) * (q - (float)i)) * amp; };
  // ----- the moment -----
  Path w; for (int k = 0; k < TURN; k++){ const Point<float> p(a.getX() + a.getWidth() * (float)k / (float)(TURN - 1), m - drawn_[(size_t)k] * amp); if (k == 0) w.startNewSubPath(p); else w.lineTo(p); }
  { Path f = w; f.lineTo(a.getRight(), m); f.lineTo(a.getX(), m); f.closeSubPath(); g.setColour(colour.withAlpha(0.13f)); g.fillPath(f); }
  const bool pulling = moved_ && holding(Grip::Wave);
  g.setColour(colour.withAlpha(pulling ? 0.3f : 0.2f)); g.strokePath(w, PathStrokeType(9.f, PathStrokeType::curved, PathStrokeType::rounded));
  g.setColour(colour); g.strokePath(w, PathStrokeType(3.4f, PathStrokeType::curved, PathStrokeType::rounded));
  g.setColour(Colours::white.withAlpha(0.9f)); g.strokePath(w, PathStrokeType(1.1f, PathStrokeType::curved, PathStrokeType::rounded));
  for (auto& h : hands_) if (h.grip == Grip::Wave && (h.moved || !opened.holds)){
    if (opened.holds){   // where the finger is, and the wave there
      const float x = jlimit(a.getX(), a.getRight(), h.at.x), y = yOf((x - a.getX()) / a.getWidth()), fy = jlimit(m - 1.1f * amp, m + 1.1f * amp, h.at.y);
      Path d; d.startNewSubPath(x, y); d.lineTo(x, fy); const float dash[2] = { 3, 4 }; Path q; PathStrokeType(1.4f).createDashedStroke(q, d, dash, 2); g.setColour(T.sText.withAlpha(0.7f)); g.fillPath(q);
      g.drawEllipse(Rectangle<float>(60, 60).withCentre({ x, fy }), 1.6f); g.setColour(Colours::white); g.fillEllipse(Rectangle<float>(9, 9).withCentre({ x, y }));
    } else {             // two controls: which is which
      g.setColour(T.sText.withAlpha(0.35f)); g.fillRect(a.getX(), h.from.y - 0.5f, a.getWidth(), 1.f); g.fillRect(h.from.x - 0.5f, a.getY(), 1.f, a.getHeight());
      g.setColour(Colours::white); g.drawEllipse(Rectangle<float>(60, 60).withCentre(h.at), 1.6f);
      auto plate = [&](const String& s, Rectangle<float> r, Justification j){   // (readable over any wave)
        const float w = GlyphArrangement::getStringWidth(T.mono(12, 600), s.toUpperCase()) + 1.1f * (float)s.length() + 12; auto b = r.withSizeKeepingCentre(r.getWidth(), 20); b = j.testFlags(Justification::right) ? b.removeFromRight(w) : b.removeFromLeft(w);
        g.setColour(T.screen.withAlpha(0.85f)); g.fillRoundedRectangle(b, 5); word(s, b, Justification::centred, T.sText); };
      const bool low = h.from.y > m; plate(opened.across, { a.getX(), h.from.y + (low ? -20.f : 6.f), a.getWidth(), 14 }, h.from.x > a.getCentreX() ? Justification::centredLeft : Justification::centredRight);
      const bool rt = h.from.x > a.getCentreX(); plate(opened.up, { rt ? h.from.x - 108 : h.from.x + 8, a.getY() + 2, 100, 14 }, rt ? Justification::centredRight : Justification::centredLeft);
    }
  }
  // ----- the note -----
  if (g.getClipBounds().toFloat().getBottom() <= n.getY() - 22) return;
  word(opened.at < 1 ? String(roundToInt(opened.at * 1000)) + " ms" : String(opened.at, 2) + " s", { n.getX(), n.getY() - 20, n.getWidth(), 14 }, Justification::centredLeft, T.sText);
  word(opened.words, { n.getX() + 70, n.getY() - 20, n.getWidth() - 70, 14 }, Justification::centredRight, T.sQuiet);
  const float cw = n.getWidth() / COLS, foot = n.getBottom(), ex = xOf(opened.end);
  for (int k = 0; k < COLS; k++){
    const float x = n.getX() + (float)k * cw, v = std::pow(jlimit(0.f, 1.f, opened.loud[(size_t)k]), 0.7f) * (n.getHeight() - 4); if (v < 0.6f) continue;
    const Colour c = colour.interpolatedWith(Colours::white, jlimit(0.f, 0.85f, opened.bright[(size_t)k] / 6.5f * 0.85f));
    g.setColour(x + cw * 0.5f > ex ? c.withAlpha(0.3f) : c); g.fillRect(x, foot - v, jmax(1.f, cw * 0.72f), v);
  }
  g.setColour(T.sLine); g.fillRect(n.getX(), foot, n.getWidth(), 1.f);
  { const float x = xOf(opened.at); g.setColour(Colours::white); g.fillRect(x - 1, n.getY() - 2, 2.f, n.getHeight() + 4); Path t; t.addTriangle(x - 5, foot + 9, x + 5, foot + 9, x, foot + 2); g.fillPath(t); }
  if (opened.ends && opened.end > 0) grip(ex, holding(Grip::End));
}

}  // namespace eui
