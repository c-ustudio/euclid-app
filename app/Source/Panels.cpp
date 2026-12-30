#include "Panels.h"
#include "Phone.h"
#include "Crash.h"
#include "Params.h"
#include "Sounds.h"
#include "euclid/plaits_data.h"
#include <cmath>
#include <set>

using namespace juce;
using namespace euclid;

// ---------------------------------------------------------------------------------------------------------------
// helpers
static Ring* selRing(Engine& E){ const int i = App::get().sel; return i >= 0 && i < (int)E.rings.size() ? &E.rings[(size_t)i] : nullptr; }
static const Ring* selRing(const Engine& E){ const int i = App::get().sel; return i >= 0 && i < (int)E.rings.size() ? &E.rings[(size_t)i] : nullptr; }
static RingSound* selSound(Sound& S){ const int i = App::get().sel; return i >= 0 && i < (int)S.rings.size() ? &S.rings[(size_t)i] : nullptr; }
static const RingSound* selSound(const Sound& S){ const int i = App::get().sel; return i >= 0 && i < (int)S.rings.size() ? &S.rings[(size_t)i] : nullptr; }

Param ringP(String label, double lo, double hi, double def, double step, std::function<double(const Ring&)> g,
                   std::function<void(Ring&, double)> s, std::function<String(double)> fmt, bool changed){
  Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = step; p.fmt = std::move(fmt);
  p.get = [g](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t ? g(*t) : 0.0; };
  p.set = [s, changed](Engine& E, Sound&, double v){ const int i = App::get().sel; if (i < 0 || i >= (int)E.rings.size()) return; s(E.rings[(size_t)i], v); if (changed) E.ringChanged(i); };
  return p;
}
Param soundP(String label, double lo, double hi, double def, double step, std::function<double(const RingSound&)> g,
                    std::function<void(RingSound&, double)> s, std::function<String(double)> fmt){
  Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = step; p.fmt = std::move(fmt);
  p.get = [g](const Engine&, const Sound& S){ const RingSound* r = selSound(S); return r ? g(*r) : 0.0; };
  p.set = [s](Engine&, Sound& S, double v){ if (RingSound* r = selSound(S)) s(*r, v); };
  p.hear = true;
  return p;
}
Param synP(String label, double lo, double hi, double def, double step, double SynthSettings::* m, std::function<String(double)> fmt){
  using S = SynthSettings;   // where a route finds each (SynthProc::setParams, the beads' tick): Env -> ... goes from -1 to 1, twice as far
  static const std::vector<std::tuple<double S::*, const char*, double>> TO = { { &S::ti, "s.ti", 1 }, { &S::mo, "s.co", 1 }, { &S::co, "s.co", 1 }, { &S::ha, "s.ha", 1 }, { &S::pd, "s.dc", 1 }, { &S::sh, "s.sh", 1 }, { &S::pc, "s.pc", 1 },
    { &S::ta, "s.ta", 2 }, { &S::fa, "s.fa", 2 }, { &S::ma, "s.ma", 2 }, { &S::tm, "s.tm", 1 }, { &S::sz, "s.sz", 1 }, { &S::sp, "s.sp", 1 }, { &S::dn, "s.dn", 1 }, { &S::dw, "s.dw", 1 }, { &S::rv, "s.rv", 1 } };
  Param p = soundP(std::move(label), lo, hi, def, step, [m](const RingSound& r){ return r.syn.*m; }, [m](RingSound& r, double v){ r.syn.*m = v; }, std::move(fmt));
  for (auto& [k, d, by] : TO) if (k == m) return p.to(d, by);
  return p;
}
Param startP(double len){
  Param p = soundP("Start", 0, len, 0, 0.001, [](const RingSound& r){ return r.start; }, [](RingSound& r, double v){ r.start = std::min(v, std::max(0.0, r.end - 0.01)); }, [](double v){ return String(v, v < 10 ? 2 : 1) + " s"; }).to("k.st");
  p.up = true; p.spanOf = [len](const Engine&, const Sound& S){ const RingSound* r = selSound(S); return r ? std::max(0.0, (r->end > 0 ? r->end : len) - r->start) : 0.0; };   // (Sound::play: up to 95% of what's left)
  return p;
}
static void hearSoon(){ MessageManager::callAsync([]{ App::get().audition(App::get().sel); }); }
Param masterP(String label, double lo, double hi, double def, double step, std::function<double(const Sound&)> g, std::function<void(Sound&, double)> s,
                     std::function<String(double)> fmt){
  Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = step; p.fmt = std::move(fmt);
  p.get = [g](const Engine&, const Sound& S){ return g(S); };
  p.set = [s](Engine&, Sound& S, double v){ s(S, v); S.master.apply(S.now()); };
  return p;
}
Param globalP(String label, std::string key){
  Param p; p.label = std::move(label); p.lo = 0; p.hi = 1; p.def = 0; if (key.size() == 2 && key[0] == 'm' && key[1] >= '1' && key[1] <= '4') p.macro = key[1] - '1';
  p.get = [key](const Engine& E, const Sound&){ auto it = E.globals.find(key); return it == E.globals.end() ? 0.0 : it->second; };
  p.set = [key](Engine& E, Sound&, double v){ E.globals[key] = v; };
  p.fmt = [](double v){ return String((int)std::round(v * 100)) + "%"; };
  return p;
}
String pct(double v){ return String((int)std::round(v * 100)) + "%"; }
// SIDECHAIN: another ring's hits push this one down
int duckBy(const Engine& E, const Sound& S, int ring){
  const int n = (int)E.rings.size(); if (ring < 0 || ring >= (int)S.rings.size() || n < 2) return -1;
  const int by = S.rings[(size_t)ring].dkBy; return by >= 0 && by < n && by != ring ? by : ring == 0 ? 1 : 0;
}
bool ducked(const Engine& E, const Sound& S, int ring){ return duckBy(E, S, ring) >= 0 && S.rings[(size_t)ring].dkBy == duckBy(E, S, ring) && S.rings[(size_t)ring].dk > 0; }   // (as Sound::live has it)
void duckFrom(Engine& E, Sound& S, int ring, int by){
  if (ring < 0 || ring >= (int)S.rings.size() || by < 0 || by >= (int)E.rings.size() || by == ring) return;
  const bool on = ducked(E, S, ring); auto& r = S.rings[(size_t)ring]; r.dkBy = by; if (!on) r.dk = 0.6;
}
Param duckP(String label){
  Param p; p.label = std::move(label); p.lo = 0; p.hi = 1; p.def = 0; p.step = 0.01; p.fmt = [](double v){ return v < 0.005 ? String("OFF") : pct(v); };
  p.get = [](const Engine& E, const Sound& S){ const int i = App::get().sel; return ducked(E, S, i) ? S.rings[(size_t)i].dk : 0.0; };
  p.set = [](Engine& E, Sound& S, double v){ const int i = App::get().sel, by = duckBy(E, S, i); if (by >= 0){ S.rings[(size_t)i].dkBy = by; S.rings[(size_t)i].dk = v; } };
  return p;
}
Param duckBackP(String label){
  return [&]{ auto p = soundP(std::move(label), 0, 1, 0.35, 0.01, [](const RingSound& r){ return r.dkBack; }, [](RingSound& r, double v){ r.dkBack = v; }, [](double v){ return String(RingSound::duckMs(v)) + " ms"; }); p.hear = false; return p; }();
}
static String noteName(int n){ static const char* N[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }; return String(N[((n % 12) + 12) % 12]) + String(n / 12 - 1); }

static void iconPlay(Graphics& g, Rectangle<float> r, Colour c){ Path p; p.addTriangle(r.getX() + r.getWidth() * 0.18f, r.getY(), r.getRight(), r.getCentreY(), r.getX() + r.getWidth() * 0.18f, r.getBottom()); g.setColour(c); g.fillPath(p); }
static void iconStop(Graphics& g, Rectangle<float> r, Colour c){ g.setColour(c); g.fillRect(r.reduced(r.getWidth() * 0.12f)); }
static void iconGear(Graphics& g, Rectangle<float> r, Colour c){
  g.setColour(c); const auto o = r.getCentre(); const float R = r.getWidth() / 2;
  g.drawEllipse(Rectangle<float>(R * 0.56f, R * 0.56f).withCentre(o), 1.8f);
  for (int i = 0; i < 8; i++){ const float a = i * MathConstants<float>::pi / 4; g.drawLine(o.x + std::cos(a) * R * 0.55f, o.y + std::sin(a) * R * 0.55f, o.x + std::cos(a) * R * 0.95f, o.y + std::sin(a) * R * 0.95f, 1.8f); }
}
static void iconGrid4(Graphics& g, Rectangle<float> r, Colour c){
  g.setColour(c); const float s = r.getWidth() * 0.4f;
  for (int i = 0; i < 4; i++) g.drawRect(Rectangle<float>(r.getX() + (i % 2) * (r.getWidth() - s), r.getY() + (i / 2) * (r.getHeight() - s), s, s), 1.6f);
}
static void iconBack(Graphics& g, Rectangle<float> r, Colour c){ Path p; p.startNewSubPath(r.getRight() - r.getWidth() * 0.3f, r.getY()); p.lineTo(r.getX() + r.getWidth() * 0.3f, r.getCentreY()); p.lineTo(r.getRight() - r.getWidth() * 0.3f, r.getBottom()); g.setColour(c); g.strokePath(p, PathStrokeType(2.f)); }

// ---------------------------------------------------------------------------------------------------------------
// Wheel
float Wheel::radius(int i, int N, float R) const { const float st = jmin(0.13f, 0.62f / (float)jmax(1, N - 1)); return R * (1 - i * st); }
void Wheel::paint(Graphics& g){
  const View& v = App::get().view; const int N = (int)v.rings.size();
  const float R = jmin(getWidth(), getHeight()) / 2.f - 8; const auto c = getLocalBounds().toFloat().getCentre();
  for (int i = 0; i < N; i++){
    const RingView& r = v.rings[(size_t)i]; const float rad = radius(i, N, R); const Colour rc = look::ring(i);
    const float alpha = r.hushed ? 0.35f : 1.f;
    g.setColour((i == App::get().sel ? rc : look::line).withMultipliedAlpha(alpha));
    g.drawEllipse(Rectangle<float>(rad * 2, rad * 2).withCentre(c), 1.f);
    for (int j = 0; j < r.n; j++){
      const float a = -MathConstants<float>::halfPi + MathConstants<float>::twoPi * j / r.n;
      const Point<float> p(c.x + rad * std::cos(a), c.y + rad * std::sin(a));
      const bool on = r.hit[(size_t)j], now = j == r.pos;
      const float s = on ? R * 0.082f : R * 0.037f;
      if (now && on){ g.setColour(rc.withAlpha(0.3f * alpha)); g.fillEllipse(Rectangle<float>(s * 2.2f, s * 2.2f).withCentre(p)); }
      g.setColour((on ? (now ? rc.brighter(0.25f) : rc) : look::line2).withMultipliedAlpha(alpha));
      g.fillEllipse(Rectangle<float>(s, s).withCentre(p));
      if (now && !on){ g.setColour(look::text.withAlpha(0.7f * alpha)); g.drawEllipse(Rectangle<float>(R * 0.06f, R * 0.06f).withCentre(p), 1.2f); }
    }
  }
  const float b = jmax(40.f, R * 0.36f);
  auto pb = Rectangle<float>(b, b).withCentre(c);
  g.setColour(look::card2); g.fillEllipse(pb); g.setColour(look::line2); g.drawEllipse(pb, 1.f);
  auto ir = Rectangle<float>(b * 0.28f, b * 0.28f).withCentre(c);
  if (v.playing) iconStop(g, ir, look::accent); else iconPlay(g, ir.translated(b * 0.03f, 0), look::accent);
}
void Wheel::tick(){
  const View& v = App::get().view;
  uint64 s = (uint64)v.rings.size() * 7919 + (uint64)App::get().sel * 31 + (v.playing ? 1 : 0);   // (unsigned: it wraps)
  for (auto& r : v.rings){ s = s * 131 + (uint64)r.n + (r.mute ? 3 : 0) + (r.solo ? 5 : 0) + (uint64)(r.pos + 1) * 17; for (int j = 0; j < r.n; j++) if (r.hit[(size_t)j]) s = s * 3 + (uint64)j; }
  if ((int64)s != sig_){ sig_ = (int64)s; repaint(); }
}
void Wheel::mouseUp(const MouseEvent& e){
  const View& v = App::get().view; const int N = (int)v.rings.size();
  const float R = jmin(getWidth(), getHeight()) / 2.f - 8; const auto c = getLocalBounds().toFloat().getCentre();
  const float d = e.position.getDistanceFrom(c);
  if (d < jmax(24.f, R * 0.2f)){ App::get().toggle(); App::get().refresh(); return; }
  int best = -1; float bd = 1e9f;
  for (int i = 0; i < N; i++){ const float x = std::abs(d - radius(i, N, R)); if (x < bd){ bd = x; best = i; } }
  if (best >= 0 && bd < R * 0.1f) App::get().select(best);
}

// ---------------------------------------------------------------------------------------------------------------
// RingList
void RingList::paint(Graphics& g){
  const View& v = App::get().view; const int rowH = rh();
  for (int i = 0; i < (int)v.rings.size(); i++){
    const RingView& r = v.rings[(size_t)i]; const bool s = i == App::get().sel;
    Rectangle<int> row(0, i * (rowH + 6), getWidth(), rowH);
    g.setColour(s ? look::sel : look::card); g.fillRect(row);
    g.setColour(s ? look::line2 : look::line); g.drawRect(row);
    g.setColour(look::ring(i).withMultipliedAlpha(r.hushed ? 0.4f : 1.f)); g.fillRect(row.getX(), row.getY(), 4, row.getHeight());
    const int bs = rowH - 12;
    auto m = Rectangle<int>(row.getRight() - 6 - bs, row.getY() + 6, bs, bs), so = m.translated(-bs - 6, 0);
    auto box = [&](Rectangle<int> b, const char* t, bool on, Colour c){
      g.setColour(on ? c.withAlpha(0.18f) : look::card2); g.fillRect(b); g.setColour(on ? c : look::line); g.drawRect(b);
      g.setColour(on ? c : look::text2); g.setFont(look::mono(11, on)); g.drawText(t, b, Justification::centred);
    };
    box(so, "S", r.solo, look::accent); box(m, "M", r.mute, look::red);
    auto t = row.withTrimmedLeft(14).withRight(so.getX() - 6);
    g.setColour(r.hushed ? look::dim : look::text); g.setFont(look::mono(13, true));
    g.drawText(r.name, t.withTrimmedBottom(rowH / 2 - 4), Justification::bottomLeft, true);
    g.setColour(look::dim); g.setFont(look::mono(11)); g.drawText(r.info, t.withTrimmedTop(rowH / 2), Justification::topLeft, true);
    if (r.level > 0.001f){ g.setColour(look::ring(i).withAlpha(0.7f)); g.fillRect((float)row.getX() + 4, (float)row.getBottom() - 2, (row.getWidth() - 4) * jmin(1.f, r.level), 2.f); }
  }
  if ((int)v.rings.size() < euclid::MAX_RINGS){
    Rectangle<float> add(0.5f, (float)((int)v.rings.size() * (rowH + 6)) + 0.5f, (float)getWidth() - 1, (float)rowH - 1);
    Path p; p.addRectangle(add); float d[2] = { 4, 3 }; Path dp; PathStrokeType(1.f).createDashedStroke(dp, p, d, 2);
    g.setColour(look::line2); g.fillPath(dp);
    g.setColour(look::dim); g.setFont(look::mono(12)); g.drawText("+ Add a ring", add, Justification::centred);
  }
}
void RingList::tick(){
  const View& v = App::get().view; uint64 s = (uint64)App::get().sel + (uint64)v.rings.size() * 977;   // (unsigned: it wraps)
  for (auto& r : v.rings){ s = s * 131 + (uint64)(r.hits + r.n * 7 + (r.mute ? 3 : 0) + (r.solo ? 5 : 0) + (r.hushed ? 11 : 0) + (int)(r.level * 40) + (int)r.m * 13) + (uint64)r.name.hashCode64() + (uint64)r.info.hashCode64(); }
  if ((int64)s != sig_){ sig_ = (int64)s; repaint(); }
}
void RingList::mouseUp(const MouseEvent& e){
  const int rowH = rh(); const int i = e.y / (rowH + 6); const View& v = App::get().view;
  if (!getLocalBounds().contains(e.getPosition()) || e.y - i * (rowH + 6) > rowH) return;
  if (i == (int)v.rings.size() && i < euclid::MAX_RINGS){ App::get().addRing(); return; }
  if (i < 0 || i >= (int)v.rings.size()) return;
  if (Time::getMillisecondCounter() - downAt_ > 500){   // held: what you can do with this ring
    PopupMenu m; m.addSectionHeader(v.rings[(size_t)i].name);
    const bool last = i == (int)v.rings.size() - 1 && i >= 4;
    m.addItem(2, "Name it...");
    m.addItem(1, last ? String("Remove this ring") : String("Remove (only the last of rings 5-8)"), last);
    List::show(m, this, [self = SafePointer<RingList>(this), i](int r){ if (r == 1) App::get().removeRing(); if (r == 2 && self) nameRing(self.getComponent(), i); }, { 0, i * (rowH + 6), getWidth(), rowH });
    return;
  }
  const int bs = rowH - 12, mX = getWidth() - 6 - bs, sX = mX - bs - 6;
  if (e.x >= mX){ App::get().quiet([i](std::vector<Ring>& R){ R[(size_t)i].mute = !R[(size_t)i].mute; }); }
  else if (e.x >= sX){ App::get().quiet([i](std::vector<Ring>& R){ R[(size_t)i].solo = !R[(size_t)i].solo; }); }
  else App::get().select(i);
}

// ---------------------------------------------------------------------------------------------------------------
// Header
void BpmBox::paint(Graphics& g){
  auto r = getLocalBounds();
  g.setColour(look::card); g.fillRect(r); g.setColour(look::line); g.drawRect(r);
  const String n((int)std::round(shown_));
  g.setFont(look::display(28)); const float w = look::display(28).getStringWidthFloat(n);
  g.setFont(look::mono(11)); const float w2 = look::mono(11).getStringWidthFloat("BPM");
  const float x = r.getCentreX() - (w + 4 + w2) / 2;
  g.setColour(look::accent); g.setFont(look::display(28)); g.drawText(n, Rectangle<float>(x, 0, w + 2, (float)r.getHeight()), Justification::centredLeft);
  g.setColour(look::dim); g.setFont(look::mono(11)); g.drawText("BPM", Rectangle<float>(x + w + 4, 3, w2 + 2, (float)r.getHeight()), Justification::centredLeft);
}
void BpmBox::mouseDown(const MouseEvent&){ b0_ = shown_; dragged_ = false; }
void BpmBox::mouseDrag(const MouseEvent& e){   // drag up and down: 60 to 180, as the web app takes it
  if (!dragged_ && std::abs(e.getDistanceFromDragStartY()) < 4) return;
  if (!dragged_){ dragged_ = true; App::get().gesture(); }
  const double b = jlimit(60.0, 180.0, std::round(b0_ - e.getDistanceFromDragStartY() / 4.0));
  if (b != shown_){ shown_ = b; repaint(); App::get().edit([b](Engine& E, Sound&){ E.bpm = b; }, false); }
}
void BpmBox::mouseUp(const MouseEvent&){   // tap it in time: tap tempo (the web app's)
  if (dragged_) return;
  const double now = Time::getMillisecondCounterHiRes();
  if (!taps_.empty() && now - taps_.back() > 2000) taps_.clear();
  taps_.push_back(now); if (taps_.size() > 5) taps_.erase(taps_.begin());
  if (taps_.size() < 2) return;
  const double b = jlimit(60.0, 180.0, (double)std::lround(60000.0 / ((taps_.back() - taps_.front()) / (taps_.size() - 1))));
  shown_ = b; repaint(); App::get().edit([b](Engine& E, Sound&){ E.bpm = b; });
}

Header::Header(){
  App::get().watch(this);
  for (auto* b : { &undo, &rec, &play, &performBtn, &settings, &back }) addAndMakeVisible(b);
  addAndMakeVisible(bpm);
  undo.onClick = []{ App::get().undo(); };
  rec.icon = [](Graphics& g, Rectangle<float> r, Colour){ g.setColour(look::red); g.fillEllipse(r.withSizeKeepingCentre(9, 9)); };
  rec.onClick = []{ App::get().toggleRec(); App::get().refresh(); };
  rec.tint = look::red;
  play.style = Btn::Filled;
  play.icon = [](Graphics& g, Rectangle<float> r, Colour c){ if (App::get().view.playing) iconStop(g, r.withSizeKeepingCentre(13, 13), c); else iconPlay(g, r.withSizeKeepingCentre(13, 14), c); };
  play.onClick = []{ App::get().toggle(); App::get().refresh(); };
  performBtn.icon = iconGrid4; performBtn.fontSize = 12;
  performBtn.onClick = [this]{ if (onPerform) onPerform(); };
  settings.icon = iconGear; settings.onClick = [this]{ showSettings(); };
  back.icon = iconBack; back.onClick = [this]{ if (onPerform) onPerform(); };
}
void Header::resized(){
  auto r = getLocalBounds().reduced(compact ? 12 : 20, compact ? 6 : 10);
  const int h = r.getHeight();
  back.setVisible(perform);
  if (perform){ back.setBounds(r.removeFromLeft(h)); r.removeFromLeft(10); }
  settings.setVisible(!perform);
  if (!perform){ settings.setBounds(r.removeFromRight(h)); r.removeFromRight(10); }
  performBtn.setVisible(extras && !compact && !perform);
  if (extras && !compact && !perform){ performBtn.setBounds(r.removeFromRight(128)); r.removeFromRight(10); }
  play.setBounds(r.removeFromRight(h)); r.removeFromRight(10);
  bpm.setBounds(r.removeFromRight(compact ? 84 : 96)); r.removeFromRight(10);
  const bool more = extras && !compact && !perform;
  rec.setVisible(more); undo.setVisible(more);
  if (more){ rec.setBounds(r.removeFromRight(84)); r.removeFromRight(10); undo.setBounds(r.removeFromRight(78)); r.removeFromRight(10); }
  name_ = r;
}
void Header::paint(Graphics& g){
  g.setColour(look::line); if (!compact) g.fillRect(0, getHeight() - 1, getWidth(), 1);
  const View& v = App::get().view;
  auto r = name_;
  const float fs = compact ? 30.f : 34.f; const String nm = v.pattern.toUpperCase();
  const float w = look::display(fs).getStringWidthFloat(nm);
  g.setColour(look::text); g.setFont(look::display(fs)); g.drawText(nm, r.removeFromLeft((int)w + 2), Justification::centredLeft);
  if (!perform){ Path p; const float cx = (float)r.getX() + 12, cy = (float)r.getCentreY(); p.startNewSubPath(cx - 5, cy - 2); p.lineTo(cx, cy + 3); p.lineTo(cx + 5, cy - 2); g.setColour(look::text); g.strokePath(p, PathStrokeType(1.8f)); r.removeFromLeft(24); }
  r.removeFromLeft(compact ? 4 : 14);
  g.setColour(look::dim); g.setFont(look::mono(compact ? 11 : 12)); g.drawFittedText(readout_, r, Justification::centredLeft, compact ? 2 : 1, 0.9f);
  if (v.rec){ g.setColour(look::red); g.setFont(look::mono(10)); g.drawText(App::recTime(v), rec.getBounds().translated(0, rec.getHeight() / 2 + 6).withHeight(12), Justification::centred); }
}
void Header::tick(){
  const View& v = App::get().view;
  String s = "Bar " + String(v.bar + 1);
  if (v.chord.isNotEmpty()) s << "  " << v.chord << (v.nextChord.isNotEmpty() && !compact ? juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + v.nextChord : String());
  if (v.cpu > 0.6f) s << "  CPU " << (int)std::round(v.cpu * 100) << "%";
  if (v.arcOn && !compact) s << "  Arc " << (v.arc >= 0.5 ? juce::String(juce::CharPointer_UTF8("\xe2\x96\xb2 ")) : juce::String(juce::CharPointer_UTF8("\xe2\x96\xbc "))) << (int)std::round(v.arc * 100) << "%";
  if (s != readout_){ readout_ = s; repaint(); }
  rec.setActive(v.rec); undo.dimmed = !App::get().canUndo(); play.repaint();
  if (v.rec) repaint(rec.getBounds().translated(0, rec.getHeight() / 2 + 6).withHeight(12));
}
void Header::mouseUp(const MouseEvent& e){
  if (!name_.contains(e.getPosition()) || perform) return;
  PopupMenu m; auto names = App::get().presets(); auto& A = App::get();
  m.addSectionHeader("BUILT IN");
  for (int i = 0; i < names.size(); i++) m.addItem(i + 1, names[i], true, A.curSlot < 0 && names[i] == A.view.pattern);
  m.addItem(50, "Generative (new each time)");
  { PopupMenu r; auto rs = App::rhythms(); for (int i = 0; i < rs.size(); i++) r.addItem(200 + i, rs[i]); m.addSubMenu("Rhythms (rings 1-4)", r); }
  bool any = false; for (int i = 0; i < App::SLOTS; i++) any |= A.slotUsed(i);
  if (any){ m.addSectionHeader("YOURS"); for (int i = 0; i < App::SLOTS; i++) if (A.slotUsed(i)) m.addItem(100 + i, String(i + 1) + "  " + A.slotName(i), true, A.curSlot == i); }
  m.addSeparator(); m.addItem(60, "New random pattern (every ring)");
  List::show(m, this, [names](int r){
    if (r >= 200) App::get().applyRhythm(r - 200); else if (r >= 100) App::get().queueSlot(r - 100); else if (r == 50) App::get().loadGenerative(); else if (r == 60) App::get().randomAll(); else if (r > 0) App::get().loadPreset(names[r - 1]); }, name_);
}
void Header::showSettings(){
  PopupMenu m;
  m.addItem(1, "Audio settings...");
  m.addItem(4, "MIDI...");
  m.addItem(2, "Evolve", true, App::get().view.evolve);
  m.addSeparator();
  m.addItem(6, "New screen");
  m.addItem(3, "CPU " + String((int)std::round(App::get().view.cpu * 100)) + juce::String(juce::CharPointer_UTF8("%  \xc2\xb7  ")) + String((int)App::get().sampleRate()) + " Hz", false);
  SafePointer<Header> self(this);
  List::show(m, &settings, [self](int r){
    if (r == 2) App::get().setEvolve(App::get().view.evolve ? 0 : 4);
    if (r == 6 && self && self->onNewScreen) self->onNewScreen();
    if (r == 4 && self) showMidi(self->getTopLevelComponent());
    if (r == 1 && self) showAudioPage(self->getTopLevelComponent());
  });
}

// ---------------------------------------------------------------------------------------------------------------
// Grid
static const char* LANE_NAMES[] = { "Hits", "Velocity", "Chance", "Repeat", "Gate", "Tone", "Lane A", "Lane B" };
StepGrid::StepGrid(){
  App::get().watch(this);
  for (int i = 0; i < 8; i++){
    auto b = std::make_unique<Btn>(LANE_NAMES[i]); b->fontSize = 11;
    b->onClick = [this, i]{ App::get().lane = (Lane)i; for (int k = 0; k < (int)lanes_.size(); k++) lanes_[(size_t)k]->setActive(k == i); App::get().refresh(); resized(); repaint(); };
    b->setActive(i == (int)App::get().lane);
    addAndMakeVisible(*b); lanes_.push_back(std::move(b));
  }
  addChildComponent(recKeys_); recKeys_.fontSize = 11; recKeys_.tint = look::red;
  recKeys_.icon = [](Graphics& g, Rectangle<float> r, Colour){ g.setColour(look::red); g.fillEllipse(r.withSizeKeepingCentre(8, 8)); };
  recKeys_.onClick = []{ App::get().setRecKeys(!App::get().recKeys); };
}
void StepGrid::resized(){
  auto r = getLocalBounds();
  // the lane pills: one or two lines
  int x = 0, y = 0; const int ph = 32;
  for (auto& b : lanes_){
    const int w = (int)look::mono(11).getStringWidthFloat(b->text) + 22;
    if (x + w > r.getWidth()){ x = 0; y += ph + 6; }
    b->setBounds(x, y, w, ph); x += w + 6;
  }
  recKeys_.setVisible(App::get().keyMode == 1);
  if (recKeys_.isVisible()){ const int w = 112; if (x + w > r.getWidth()){ x = 0; y += ph + 6; } recKeys_.setBounds(x, y, w, ph); }
  r.removeFromTop(y + ph + 12);
  labelW_ = showLabels ? (r.getWidth() > 600 ? 108 : 64) : 0;
  nums_ = r.removeFromTop(14); r.removeFromTop(4);
  if (App::get().lane != Lane::Hits){ strip_ = r.removeFromBottom(jmin(110, r.getHeight() / 3)); r.removeFromBottom(8); } else strip_ = {};
  rows_ = r;
}
int StepGrid::rowH() const { const int N = jmax(1, (int)App::get().view.rings.size()); return jlimit(20, 46, (rows_.getHeight() - (N - 1) * 4) / N); }
Rectangle<float> StepGrid::cell(int ring, int step) const {
  const float gap = getWidth() > 600 ? 4.f : 3.f;
  const float x0 = (float)rows_.getX() + labelW_ + (labelW_ ? gap : 0), w = ((float)rows_.getRight() - x0 + gap) / cols_;
  return { x0 + step * w, (float)rows_.getY() + ring * (rowH() + 4), w - gap, (float)rowH() };
}
void StepGrid::paint(Graphics& g){
  if (recKeys_.isVisible() != (App::get().keyMode == 1)) resized();
  recKeys_.setActive(App::get().recKeys);
  const View& v = App::get().view; const int sel = App::get().sel;
  cols_ = jlimit(1, 32, v.maxN);
  g.setFont(look::mono(10));
  for (int j = 0; j < cols_; j++){
    auto c = cell(0, j); if (cols_ > 16 && j % 4) continue;
    g.setColour(j % 4 == 0 ? look::text2 : look::dim2); g.drawText(String(j + 1), Rectangle<float>(c.getX(), (float)nums_.getY(), c.getWidth(), 14.f), Justification::centred);
  }
  for (int i = 0; i < (int)v.rings.size(); i++){
    const RingView& r = v.rings[(size_t)i]; const Colour rc = look::ring(i);
    const float al = r.hushed ? 0.4f : 1.f;
    if (labelW_){
      Rectangle<float> L((float)rows_.getX(), (float)rows_.getY() + i * (rowH() + 4), (float)labelW_, (float)rowH());
      g.setColour(i == sel ? look::sel : look::card); g.fillRect(L);
      g.setColour(rc.withMultipliedAlpha(al)); g.fillRect(L.withWidth(3));
      auto t = L.withTrimmedLeft(9).toNearestInt();
      g.setColour(r.hushed ? look::dim : look::text); g.setFont(look::mono(labelW_ > 80 ? 12.f : 11.f, true));
      if (labelW_ > 80 && rowH() >= 34){ g.drawText(r.name, t.withTrimmedBottom(rowH() / 2 - 2), Justification::bottomLeft, true); g.setColour(look::dim); g.setFont(look::mono(10)); g.drawText(r.mode, t.withTrimmedTop(rowH() / 2), Justification::topLeft, true); }
      else g.drawText(r.name, t, Justification::centredLeft, true);
    }
    for (int j = 0; j < jmin(r.n, cols_); j++){
      auto c = cell(i, j); const bool on = r.hit[(size_t)j];
      g.setColour((on ? rc.withAlpha(0.85f) : (j % 4 == 0 ? look::raised : look::card)).withMultipliedAlpha(al)); g.fillRect(c);
      if (on && App::get().lane == Lane::Velocity && i == sel){ g.setColour(look::bg.withAlpha(0.35f)); g.fillRect(c.withHeight(c.getHeight() * (1 - r.lane[(size_t)j]))); }
      g.setColour(j == r.pos ? look::accent : look::line); g.drawRect(c, j == r.pos ? 1.5f : 1.f);
    }
    if (r.m == Mode::Reply){ g.setColour(look::dim); g.setFont(look::mono(10)); g.drawText("answers another ring", cell(i, 0).withWidth(cell(i, cols_ - 1).getRight() - cell(i, 0).getX()).toNearestInt(), Justification::centred); }
  }
  if (!strip_.isEmpty() && sel < (int)v.rings.size()){
    const RingView& r = v.rings[(size_t)sel]; const Colour rc = look::ring(sel);
    look::caption(g, r.name + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + LANE_NAMES[(int)App::get().lane], strip_.withHeight(16));
    auto area = strip_.withTrimmedTop(20);
    g.setColour(look::dim); g.setFont(look::mono(10));
    if (labelW_) g.drawText("drag", area.withWidth(labelW_), Justification::centredLeft);
    for (int j = 0; j < jmin(r.n, cols_); j++){
      auto c = cell(0, j); Rectangle<float> col(c.getX(), (float)area.getY(), c.getWidth(), (float)area.getHeight());
      g.setColour(look::card); g.fillRect(col);
      const float val = r.lane[(size_t)j];
      if (val < 0){ g.setColour(look::line2); g.fillRect(col.withTop(col.getBottom() - 4)); }
      else { g.setColour(r.hit[(size_t)j] ? rc : look::line2); g.fillRect(col.withTop(col.getBottom() - jmax(3.f, col.getHeight() * val))); }
    }
  }
}
void StepGrid::mouseDown(const MouseEvent& e){
  if (!strip_.isEmpty() && strip_.contains(e.getPosition())){ App::get().gesture(); dragLane_ = true; laneAt(e.getPosition()); return; }
  if (labelW_ && e.x < rows_.getX() + labelW_){ const int i = (e.y - rows_.getY()) / (rowH() + 4); if (i >= 0 && i < (int)App::get().view.rings.size()) App::get().select(i); return; }
  // a step: tap toggles it, a drag paints along the row, holding opens everything about it
  downAt_ = e.getPosition(); onCell_ = true; moved_ = held_ = false; startTimer(450);
}
void StepGrid::mouseDrag(const MouseEvent& e){
  if (dragLane_){ laneAt(e.getPosition()); return; }
  if (!onCell_ || held_) return;
  if (!moved_ && e.getPosition().getDistanceFrom(downAt_) > 6){ moved_ = true; stopTimer(); hitAt(downAt_, true); }
  if (moved_ && dragRing_ >= 0) hitAt(e.getPosition(), false);
}
void StepGrid::mouseUp(const MouseEvent&){
  stopTimer();
  if (onCell_ && !moved_ && !held_) hitAt(downAt_, true);
  onCell_ = false; dragRing_ = -1; dragLane_ = false;
}
void StepGrid::timerCallback(){
  stopTimer(); if (!onCell_ || moved_) return;
  const View& v = App::get().view; const int i = (downAt_.y - rows_.getY()) / (rowH() + 4);
  if (i < 0 || i >= (int)v.rings.size() || v.rings[(size_t)i].m == Mode::Reply) return;
  int j = -1; for (int k = 0; k < cols_; k++) if (downAt_.x >= cell(i, k).getX() && downAt_.x < cell(i, k).getRight() + 4){ j = k; break; }
  if (j < 0 || j >= v.rings[(size_t)i].n) return;
  held_ = true; App::get().sel = i;
  StepEditor::open(i, j, this);
}
void StepGrid::hitAt(Point<int> p, bool first){
  const View& v = App::get().view;
  const int i = first ? (p.y - rows_.getY()) / (rowH() + 4) : dragRing_;
  if (i < 0 || i >= (int)v.rings.size() || v.rings[(size_t)i].m == Mode::Reply) return;
  int j = -1; for (int k = 0; k < cols_; k++) if (p.x >= cell(i, k).getX() && p.x < cell(i, k).getRight() + 4){ j = k; break; }
  if (j < 0 || j >= v.rings[(size_t)i].n) return;
  if (first){ dragRing_ = i; paintOn_ = !v.rings[(size_t)i].hit[(size_t)j]; App::get().gesture(); if (i != App::get().sel) App::get().sel = i; }
  else if (v.rings[(size_t)i].hit[(size_t)j] == paintOn_) return;
  const bool on = paintOn_;
  App::get().edit([i, j, on](Engine& E, Sound&){
    Ring& t = E.rings[(size_t)i];
    if (t.mode != Mode::Grid) E.freezeToGrid(i);   // the pattern becomes steps you can set one by one
    t.cells[(size_t)j].on = on; E.ringChanged(i);
  }, false);
}
void StepGrid::laneAt(Point<int> p){
  const int sel = App::get().sel; const View& v = App::get().view;
  if (sel >= (int)v.rings.size()) return;
  auto area = strip_.withTrimmedTop(20);
  int j = -1; for (int k = 0; k < jmin(cols_, v.rings[(size_t)sel].n); k++) if (p.x >= cell(0, k).getX() && p.x < cell(0, k).getRight() + 4){ j = k; break; }
  if (j < 0) return;
  const double val = jlimit(0.0, 1.0, 1.0 - (p.y - area.getY()) / (double)jmax(1, area.getHeight()));
  const Lane L = App::get().lane;
  App::get().edit([sel, j, val, L](Engine& E, Sound&){
    Cell& c = E.rings[(size_t)sel].cells[(size_t)j];
    switch (L){
      case Lane::Velocity: c.vel = jlimit(1, 127, (int)std::round(val * 127)); break;
      case Lane::Chance: c.prob = std::round(val * 20) / 20; break;
      case Lane::Repeat: c.rat = 1 + (int)std::round(val * 7); break;
      case Lane::Gate: { static const double G[] = { 0, 0.25, 0.5, 1, 2, 3, 4 }; c.gt = G[jlimit(0, 6, (int)std::round(val * 6))]; break; }
      case Lane::Timbre: c.pl[0] = val; break;
      case Lane::LaneA: c.ma = val; break;
      case Lane::LaneB: c.mb = val; break;
      default: break;
    }
  }, false);
}

// ---------------------------------------------------------------------------------------------------------------
// ring pages
String RingPage::keyOf(const Engine& E, const Sound&) const { const Ring* t = selRing(E); return String(App::get().sel) + (t ? String((int)t->mode) : String()); }

static const char* MODE_NAMES[] = { "Euclid", "By hand", "Stochastic", "Turing", "Drum map", "Life", "Reply", "Order to chaos" };
String RhythmPage::keyOf(const Engine& E, const Sound& S) const { const Ring* t = selRing(E); return RingPage::keyOf(E, S) + (t ? String(E.rings.size()) + "|" + String((int)t->mode) : String()); }
void RhythmPage::build(){
  auto modes = StringArray(MODE_NAMES, 8);
  col.add(std::make_unique<Choice>("Pattern", modes, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t ? (int)t->mode : 0; },
    [](Engine& E, Sound&, int m){ const int i = App::get().sel; if (i < (int)E.rings.size()) E.setMode(i, (Mode)m); }), 40);   // to By hand: what it plays becomes its steps
  {   // the ring's step tools and its own random (the web app's Rhythm tab)
    struct Tools : Component { std::array<std::unique_ptr<Btn>, 5> b;
      Tools(){ const char* T[5] = { "< SHIFT", "SHIFT >", "RANDOM", "CLEAR", "NEW" };
        for (int k = 0; k < 5; k++){ b[(size_t)k] = std::make_unique<Btn>(T[k]); b[(size_t)k]->fontSize = 11; addAndMakeVisible(*b[(size_t)k]); }
        b[0]->onClick = []{ const int i = App::get().sel; App::get().edit([i](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.shiftSteps(i, -1); }); };
        b[1]->onClick = []{ const int i = App::get().sel; App::get().edit([i](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.shiftSteps(i, 1); }); };
        b[2]->onClick = []{ const int i = App::get().sel; const auto rnd = euclid::seededRand((uint32_t)Random::getSystemRandom().nextInt());
          App::get().edit([i, rnd](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.randomSteps(i, rnd); }); };
        b[3]->onClick = []{ const int i = App::get().sel; App::get().edit([i](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.clearSteps(i); }); };
        b[4]->onClick = []{ App::get().randomRing(App::get().sel); };
      }
      void resized() override { auto r = getLocalBounds(); const int w = (r.getWidth() - 4 * 6) / 5; for (int k = 0; k < 5; k++){ b[(size_t)k]->setBounds(r.removeFromLeft(w)); r.removeFromLeft(6); } } };
    col.add(std::make_unique<Tools>(), 40);
    int mode = 0; App::get().read([&](const Engine& E, const Sound&){ if (const Ring* t = selRing(E)) mode = (int)t->mode; });
    if (mode == (int)Mode::Stoch || mode == (int)Mode::Turing || mode == (int)Mode::Map || mode == (int)Mode::Life || mode == (int)Mode::Chaos){
      auto k = std::make_unique<Btn>("TURN INTO STEPS (WHAT IT PLAYS NOW)"); k->fontSize = 11;
      k->onClick = []{ const int i = App::get().sel; App::get().edit([i](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.keepAsGrid(i); }); };
      col.add(std::move(k), 40);
    }
    if (mode != (int)Mode::Reply){   // what it just played, chance and Improvise and humanise and all
      auto k = std::make_unique<Btn>("CAPTURE (WHAT IT JUST PLAYED BECOMES ITS STEPS)"); k->fontSize = 11;
      k->onClick = []{ const int i = App::get().sel; const double h = App::get().heardNow(); App::get().edit([i, h](Engine& E, Sound&){ E.keepThat(i, h); }); };
      col.add(std::move(k), 40);
    }
  }
  auto bar = [&](Param p){ col.add(std::make_unique<ValueBar>(std::move(p)), 44); };
  bar(ringP("Steps", 2, 64, 16, 1, [](const Ring& t){ return t.n; }, [](Ring& t, double v){ t.n = (int)v; t.k = jmin(t.k, t.n); t.r = jmin(t.r, t.n - 1); }));
  int mode = 0;
  App::get().read([&](const Engine& E, const Sound&){ if (const Ring* t = selRing(E)) mode = (int)t->mode; });
  const Mode m = (Mode)mode;
  if (m == Mode::Euclid){
    bar(ringP("Hits", 0, 64, 4, 1, [](const Ring& t){ return t.k; }, [](Ring& t, double v){ t.k = jmin((int)v, t.n); }));
    bar(ringP("Rotate", 0, 63, 0, 1, [](const Ring& t){ return t.r; }, [](Ring& t, double v){ t.r = jmin((int)v, t.n - 1); }));
  } else if (m == Mode::Stoch){
    bar(ringP("Density", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.so.d; }, [](Ring& t, double v){ t.so.d = v; t.sq.clear(); }, pct));
    bar(ringP("Change", 0, 1, 0.25, 0.01, [](const Ring& t){ return t.so.c; }, [](Ring& t, double v){ t.so.c = v; }, pct, false));
    bar(ringP("Octaves", 1, 3, 1, 1, [](const Ring& t){ return t.so.o; }, [](Ring& t, double v){ t.so.o = (int)v; t.sq.clear(); }));
    col.add(std::make_unique<Choice>("Hold", StringArray{ "Off", "Hold the loop" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t && t->so.f ? 1 : 0; },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->so.f = v == 1; }), 40);
  } else if (m == Mode::Turing){
    bar(ringP("Lock", 0, 1, 0.85, 0.01, [](const Ring& t){ return t.tu.lk; }, [](Ring& t, double v){ t.tu.lk = v; }, pct, false));
    bar(ringP("Density", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.tu.d; }, [](Ring& t, double v){ t.tu.d = v; t.tu.b.clear(); }, pct));
    bar(ringP("Octaves", 1, 3, 1, 1, [](const Ring& t){ return t.tu.o; }, [](Ring& t, double v){ t.tu.o = (int)v; }));
  } else if (m == Mode::Map){
    col.add(std::make_unique<Choice>("Drum", StringArray{ "Kick", "Snare", "Hat" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return !t ? 0 : t->mp.v == "sd" ? 1 : t->mp.v == "hh" ? 2 : 0; },
      [](Engine& E, Sound&, int v){ const int i = App::get().sel; if (i < (int)E.rings.size()){ E.rings[(size_t)i].mp.v = v == 1 ? "sd" : v == 2 ? "hh" : "bd"; E.ringChanged(i); } }), 40);
    bar(ringP("Across", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.mp.x; }, [](Ring& t, double v){ t.mp.x = v; }, pct));
    bar(ringP("Up", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.mp.y; }, [](Ring& t, double v){ t.mp.y = v; }, pct));
    bar(ringP("Density", 0, 1, 0.6, 0.01, [](const Ring& t){ return t.mp.d; }, [](Ring& t, double v){ t.mp.d = v; }, pct));
    bar(ringP("Chaos", 0, 1, 0, 0.01, [](const Ring& t){ return t.mp.cx; }, [](Ring& t, double v){ t.mp.cx = v; }, pct));
    col.add(std::make_unique<Choice>("Follow XY", StringArray{ "Off", "On" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t && t->mp.f ? 1 : 0; },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->mp.f = v == 1; }), 40);
  } else if (m == Mode::Life){
    bar(ringP("Rule", 0, 255, 90, 1, [](const Ring& t){ return t.ca.ru; }, [](Ring& t, double v){ t.ca.ru = (int)v; t.ca.row.clear(); }));
    bar(ringP("Seed density", 0, 1, 0.3, 0.01, [](const Ring& t){ return t.ca.d; }, [](Ring& t, double v){ t.ca.d = v; t.ca.sd.clear(); t.ca.row.clear(); }, pct));
    col.add(std::make_unique<Choice>("Reseed", StringArray{ "Never", "1", "2", "4", "8", "16" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); const int v = t ? t->ca.rs : 0; return v == 0 ? 0 : 1 + (int)std::round(std::log2(v)); },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->ca.rs = v == 0 ? 0 : 1 << (v - 1); }), 40);
  } else if (m == Mode::Reply){
    StringArray names; const View& vw = App::get().view; for (auto& r : vw.rings) names.add(r.name);
    col.add(std::make_unique<Choice>("Answers", names, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t ? t->rp.src : 0; },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) if (v != App::get().sel) t->rp.src = v; }), 40);
    col.add(std::make_unique<Choice>("After", StringArray{ "1 bar", "2 bars" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t && t->rp.lag == 2 ? 1 : 0; },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->rp.lag = v + 1; }), 40);
    static const char* FX[] = { "echo", "oct", "mirror", "rev", "thin" };
    col.add(std::make_unique<Choice>("How", StringArray{ "Echo", "Octave", "Mirror", "Reverse", "Thin" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 5; k++) if (t && t->rp.fx == FX[k]) return k; return 0; },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->rp.fx = FX[v]; }), 40);
    bar(ringP("Transpose", -12, 12, 0, 1, [](const Ring& t){ return t.rp.tr; }, [](Ring& t, double v){ t.rp.tr = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v); }, false));
  } else if (m == Mode::Grid){
    bar(ringP("Improvise", 0, 1, 0, 0.01, [](const Ring& t){ return t.im; }, [](Ring& t, double v){ t.im = v; }, pct, false));
  } else if (m == Mode::Chaos){
    bar(ringP("Order > chaos", 0, 1, 0.35, 0.005, [](const Ring& t){ return t.lg.c; }, [](Ring& t, double v){ t.lg.c = v; }, [](double v){ return String(Engine::logisticName(v)); }));
    bar(ringP("Density", 0, 1, 0.5, 0.01, [](const Ring& t){ return t.lg.d; }, [](Ring& t, double v){ t.lg.d = v; }, pct));
    bar(ringP("Octaves", 1, 3, 1, 1, [](const Ring& t){ return t.lg.o; }, [](Ring& t, double v){ t.lg.o = (int)v; }));
  }
  bar(ringP("Accent", 0, 1, 0, 0.01, [](const Ring& t){ return t.ac; }, [](Ring& t, double v){ t.ac = v; }, pct, false));
  static const double SPD[] = { 0.25, 0.5, 0.75, 1, 1.5, 2 };
  col.add(std::make_unique<Choice>("Speed", StringArray{ juce::String(juce::CharPointer_UTF8("\xc2\xbc")), juce::String(juce::CharPointer_UTF8("\xc2\xbd")), juce::String(juce::CharPointer_UTF8("\xc2\xbe")), "1", juce::String(juce::CharPointer_UTF8("1\xc2\xbd")), "2" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 6; k++) if (t && t->spd == SPD[k]) return k; return 3; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->spd = SPD[v]; }), 40);
  col.add(std::make_unique<Choice>("Direction", StringArray{ juce::String(juce::CharPointer_UTF8("\xe2\x86\x92")), juce::String(juce::CharPointer_UTF8("\xe2\x86\x90")), juce::String(juce::CharPointer_UTF8("\xe2\x86\x94")), "?" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t ? (int)t->dir : 0; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->dir = (Dir)v; }), 40);
  static const int SW[] = { 0, 50, 54, 58, 62, 66, 70, 75 };
  col.add(std::make_unique<Choice>("Swing", StringArray{ "Main", "50", "54", "58", "62", "66", "70", "75" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 8; k++) if (t && t->sw == SW[k]) return k; return 0; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->sw = SW[v]; }), 40);
  col.add(std::make_unique<Choice>("Groove", StringArray{ "Follows it", "Straight" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t && !t->gr ? 1 : 0; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->gr = v == 0; }), 40);
}

static const char* SCALE_IDS[] = { "off", "maj", "min", "dor", "phr", "lyd", "mix", "hmin", "pmaj", "pmin", "chr" };
static const char* SCALE_NAMES[] = { "Off", "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harmonic minor", "Major pentatonic", "Minor pentatonic", "Chromatic" };
static const char* ROLES[] = { "note", "chord", "arp", "bass", "melody" };
static std::vector<const char*> roleStyles(const std::string& role){
  if (role == "chord") return { "smooth", "open", "root" };
  if (role == "arp") return { "up", "down", "updown", "random" };
  if (role == "bass") return { "root", "fifth", "walk" };
  if (role == "melody") return { "calm", "wander", "leap" };
  return { "-" };
}
String NotesPage::keyOf(const Engine& E, const Sound& S) const { const Ring* t = selRing(E); return RingPage::keyOf(E, S) + (t ? String(t->role) : String()); }
void NotesPage::build(){
  std::string role = "note";
  App::get().read([&](const Engine& E, const Sound&){ if (const Ring* t = selRing(E)) role = t->role; });
  col.add(std::make_unique<Choice>("Plays", StringArray{ "Its note", "Chords", "Arp", "Bass", "Melody" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 5; k++) if (t && t->role == ROLES[k]) return k; return 0; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)){ t->role = ROLES[v]; t->style = roleStyles(t->role)[0]; } }), 40);
  if (role != "note"){
    StringArray st; for (auto* s : roleStyles(role)) st.add(String(s).substring(0, 1).toUpperCase() + String(s).substring(1));
    col.add(std::make_unique<Choice>("Style", st, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); if (!t) return 0; auto L = roleStyles(t->role); for (int k = 0; k < (int)L.size(); k++) if (t->style == L[(size_t)k]) return k; return 0; },
      [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)){ auto L = roleStyles(t->role); if (v < (int)L.size()) t->style = L[(size_t)v]; } }), 40);
    col.add(std::make_unique<ValueBar>(ringP("Octave", 0, 6, 3, 1, [](const Ring& t){ return t.oct; }, [](Ring& t, double v){ t.oct = (int)v; }, {}, false).to("q.oc", 2, true)), 44);
  } else {
    col.add(std::make_unique<Choice>("Scale", StringArray(SCALE_NAMES, 11), [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 11; k++) if (t && t->scale == SCALE_IDS[k]) return k; return 0; },
      [](Engine& E, Sound&, int v){ const int i = App::get().sel; if (i < (int)E.rings.size()){ E.rings[(size_t)i].scale = SCALE_IDS[v]; E.ringChanged(i); } }), 40);
    col.add(std::make_unique<Choice>("Root", StringArray{ "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); return t ? ((t->root % 12) + 12) % 12 : 0; },
      [](Engine& E, Sound&, int v){ const int i = App::get().sel; if (i < (int)E.rings.size()){ E.rings[(size_t)i].root = v; E.ringChanged(i); } }), 40);
    col.add(std::make_unique<ValueBar>(ringP("Note", 0, 127, 60, 1, [](const Ring& t){ return t.note; }, [](Ring& t, double v){ t.note = (int)v; }, [](double v){ return noteName((int)v) + "  " + String((int)v); }, false).to("q.nt", 24, true)), 44);
    col.add(std::make_unique<ValueBar>(ringP("Octave", 0, 6, 3, 1, [](const Ring& t){ return t.oct; }, [](Ring& t, double v){ t.oct = (int)v; }, {}, false).to("q.oc", 2, true)), 44);
  }
  col.add(std::make_unique<ValueBar>(ringP("MIDI channel", 1, 16, 1, 1, [](const Ring& t){ return t.ch; }, [](Ring& t, double v){ t.ch = (int)v; }, {}, false)), 44);
  // the ring's CC: Grid steps' CC locks go to it, and an LFO can move it (the web app's ring MIDI pane)
  static const std::map<int, const char*> CCN = { {7,"Volume"}, {10,"Pan"}, {73,"Attack"}, {75,"Decay"}, {74,"Cutoff"}, {71,"Reso"}, {91,"Reverb"}, {94,"Delay"},
    {20,"EQ Hi"}, {21,"EQ Lo"}, {25,"Pitch"}, {5,"Porta"}, {65,"PortaSw"}, {1,"Mod"}, {27,"Arp"}, {28,"ArpGate"}, {29,"ArpSpd"}, {116,"FM Alg"}, {117,"FM Amt"}, {118,"FM Freq"}, {119,"FM Fbk"} };
  col.add(std::make_unique<ValueBar>(ringP("MIDI CC", 0, 119, 74, 1, [](const Ring& t){ return t.cc; }, [](Ring& t, double v){ t.cc = (int)v; },
    [](double v){ auto it = CCN.find((int)v); return "CC " + String((int)v) + (it != CCN.end() ? "  " + String(it->second) : String()); }, false)), 44);
  static const char* LW[6] = { "off", "sin", "tri", "saw", "sqr", "rnd" }; static const double LR[7] = { 32, 16, 8, 4, 2, 1, 0.5 }, LD[4] = { 0.25, 0.5, 0.75, 1 };
  col.add(std::make_unique<Choice>("CC LFO", StringArray{ "Off", "Sine", "Tri", "Saw", "Square", "Random" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); if (t) for (int k = 0; k < 6; k++) if (t->lfo.w == LW[k]) return k; return 0; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->lfo.w = LW[v]; }), 40);
  col.add(std::make_unique<Choice>("LFO rate", StringArray{ "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); if (t) for (int k = 0; k < 7; k++) if (t->lfo.r == LR[k]) return k; return 3; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->lfo.r = LR[v]; }), 40);
  col.add(std::make_unique<Choice>("LFO depth", StringArray{ "25%", "50%", "75%", "100%" }, [](const Engine& E, const Sound&){ const Ring* t = selRing(E); if (t) for (int k = 0; k < 4; k++) if (t->lfo.d == LD[k]) return k; return 2; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->lfo.d = LD[v]; }), 40);
}

static const char* KIT_IDS[] = { "default", "808", "909", "606", "cr78", "707", "minipops", "simmons", "linn", "dmx", "acid", "acoustic", "dub", "yard" };
static const char* KIT_LABELS[] = { "Default", "Boom", "Club", "Tin", "Lounge", "Bright", "Bossa", "Hex", "Eighties", "Street", "Acid", "Acoustic", "Dub", "Scrapyard" };   // (names of our own: the ids, in every saved pattern, stay)
// the inserts, as the web app's INS_DEFS: knobs (0..1, Pitch -24..24) and choices
struct InsDef { const char* k; const char* l; std::vector<std::pair<const char*, double>> p; std::vector<std::pair<const char*, const char*>> knobs;
                std::vector<std::tuple<const char*, const char*, std::vector<const char*>, std::vector<double>>> segs; };
static const std::vector<InsDef>& insDefs(){
  static const std::vector<InsDef> D = {
    { "filter", "Filter", { {"cut", .6}, {"res", .2}, {"drv", 0}, {"kt", 0}, {"mode", 0} }, { {"cut", "Cutoff"}, {"res", "Resonance"}, {"drv", "Drive"}, {"kt", "Key track"} },
      { { "mode", "Type", { "Low", "Band", "High", "Notch" }, {} } } },
    { "drive", "Drive", { {"drv", .3}, {"fold", 0}, {"tone", .6}, {"mix", 1} }, { {"drv", "Drive"}, {"fold", "Fold"}, {"tone", "Tone"}, {"mix", "Mix"} }, {} },
    { "crush", "Crush", { {"bits", .5}, {"rate", .3}, {"mix", 1} }, { {"bits", "Bits"}, {"rate", "Downsample"}, {"mix", "Mix"} }, {} },
    { "delay", "Tape delay", { {"time", 2}, {"fb", .4}, {"tone", .5}, {"wob", .2}, {"mix", .35} }, { {"fb", "Feedback"}, {"tone", "Tone"}, {"wob", "Wobble"}, {"mix", "Mix"} },
      { { "time", "Time", { "1/16", "1/8", "3/16", "1/4", "3/8", "1/2" }, {} } } },
    { "beads", "Cloud", { {"tm", .5}, {"sz", .5}, {"sp", .5}, {"dn", .75}, {"pt", 0}, {"fb", .3}, {"dw", .6}, {"rv", .3}, {"gm", 0}, {"fz", 0} },
      { {"tm", "Time"}, {"sz", "Size"}, {"sp", "Shape"}, {"dn", "Density"}, {"pt", "Pitch"}, {"fb", "Feedback"}, {"dw", "Dry/wet"}, {"rv", "Reverb"} },
      { { "gm", "Grains", { "Each hit", "Free" }, { 0, 2 } }, { "fz", "Freeze", { "Off", "On" }, {} } } },
    { "rings", "Resonator", { {"st", .4}, {"br", .6}, {"dm", .6}, {"ps", .4}, {"pt", 0}, {"mix", 1}, {"md", 0}, {"po", 1}, {"ex", 0} },
      { {"st", "Structure"}, {"br", "Brightness"}, {"dm", "Damping"}, {"ps", "Position"}, {"pt", "Pitch"}, {"mix", "Mix"} },
      { { "md", "Kind", { "Modal", "Sympathetic", "String", "FM", "Chords", "String + verb" }, {} }, { "po", "Voices", { "1", "2", "4" }, { 1, 2, 4 } },
        { "ex", "Struck by", { "Ring's sound", "Its own strike" }, {} } } },
    { "warps", "Merge", { {"al", .25}, {"ti", .5}, {"lc", .8}, {"lm", .8}, {"pt", 0}, {"mix", 1}, {"sh", 1} },
      { {"al", "Algorithm"}, {"ti", "Timbre"}, {"lc", "Oscillator level"}, {"lm", "Ring level"}, {"pt", "Pitch"}, {"mix", "Mix"} },
      { { "sh", "Oscillator", { "Sine", "Triangle", "Saw" }, { 1, 2, 3 } } } } };
  return D;
}
static const InsDef* insDef(const std::string& k){ for (auto& d : insDefs()) if (k == d.k) return &d; return nullptr; }
String SoundPage::keyOf(const Engine& E, const Sound& S) const {
  const RingSound* r = selSound(S); String k = RingPage::keyOf(E, S) + (r ? (r->hasSyn ? String(r->syn.k) : String("kit")) : String());
  if (r) for (int i = 0; i < 3; i++) k << "|" << (r->insOn[(size_t)i] ? String(r->ins[(size_t)i].k) : String("-"));
  if (r && r->hasSyn && r->syn.k == "plaits") k << "|m" << (int)r->syn.m << "|u" << App::get().userFileCount();
  if (r && r->custom) k << "|c" << (juce::pointer_sized_int)r->buffer.get();
  k << "|k" << App::get().sampleKept(App::get().sel);
  for (int i = 0; i < (int)E.rings.size(); i++) k << "|" << App::ringName(i, E.rings[(size_t)i], S);   // (SIDECHAIN's SOURCE names them)
  return k;
}
SoundPage::SoundPage(){
  addAndMakeVisible(scope_);
  scope_.readWave = [](int i, float* out, int n, float& hz){ const auto& S = App::get().scope(); hz = S.pitch(i); return S.read(i, out, n); };
  scope_.isPlaying = []{ return App::get().playing(); };
  scope_.onHear = []{ App::get().audition(App::get().sel); };
}
void SoundPage::resized(){
  auto r = getLocalBounds();
  scope_.setBounds(r.removeFromTop(jlimit(84, 130, getHeight() / 5)).reduced(2, 2)); r.removeFromTop(6);
  col.setBounds(r);
}
void SoundPage::tick(){
  RingPage::tick();
  const int i = App::get().sel; scope_.ring = i; scope_.rate = App::get().sampleRate(); scope_.colour = look::ring(i);
  std::shared_ptr<const euclid::wa::Buffer> b; double st = 0, en = 0;
  App::get().read([&](const Engine&, const Sound& S){ b = S.sampleOf(i, &st, &en); });
  if (b.get() != sampleBuf_){ sampleBuf_ = b.get(); scope_.sample.peaks = b && !b->data.empty() ? eui::scope::peaks(b->data.data(), b->data.size(), 300) : std::vector<float>(); scope_.sample.dur = b ? b->duration() : 0; }
  scope_.sample.start = st; scope_.sample.end = en;
}
void SoundPage::build(){
  String kind = "kit";
  { auto n = std::make_unique<Btn>("NAME:  " + (juce::isPositiveAndBelow(App::get().sel, (int)App::get().view.rings.size()) ? App::get().view.rings[(size_t)App::get().sel].name.toUpperCase() : String())); auto* b = n.get(); b->onClick = [b]{ nameRing(b, App::get().sel); }; col.add(std::move(n), 44); }
  App::get().read([&](const Engine&, const Sound& S){ if (const RingSound* r = selSound(S)) kind = r->hasSyn ? String(r->syn.k) : "kit"; });
  auto bar = [&](Param p){ col.add(std::make_unique<ValueBar>(std::move(p)), 44); };
  col.add(std::make_unique<Choice>("Sound", StringArray{ "Kit", sounds::engine("plaits"), sounds::engine("braids"), sounds::engine("beads") }, [](const Engine&, const Sound& S){ const RingSound* r = selSound(S); if (!r || !r->hasSyn) return 0; return r->syn.k == "plaits" ? 1 : r->syn.k == "braids" ? 2 : 3; },
    [](Engine&, Sound& S, int v){ RingSound* r = selSound(S); if (!r) return; r->hasSyn = v > 0; if (v > 0){ const std::string k = v == 1 ? "plaits" : v == 2 ? "braids" : "beads"; if (r->syn.k != k){ r->syn = SynthSettings(); r->syn.k = k; r->syn.m = k == "plaits" ? 8 : 0; } } hearSoon(); }), 40);
  if (kind == "kit"){
    // your own sound on this ring, instead of the kit's
    const int ring = App::get().sel; const String own = App::get().sampleName(ring), kept = App::get().sampleKept(ring);   // (kept: yours is still there, but this pattern came with its own)
    col.heading(own.isNotEmpty() ? "Your sound: " + own : kept.isNotEmpty() ? "The kit's sound (yours is kept: " + kept + ")" : String("The kit's sound"));
    {
      auto* load = new Btn(own.isNotEmpty() ? "LOAD ANOTHER" : "LOAD A SOUND");
      auto* mic = new Btn("HOLD TO RECORD"); mic->tint = look::red;
      auto* kit = new Btn(kept.isNotEmpty() ? "USE YOURS" : "USE THE KIT"); kit->dimmed = own.isEmpty() && kept.isEmpty();
      struct Row : juce::Component { std::unique_ptr<Btn> a, m, b;
        void resized() override { auto r = getLocalBounds(); const int w = (r.getWidth() - 16) / 3;
          a->setBounds(r.removeFromLeft(w)); r.removeFromLeft(8); m->setBounds(r.removeFromLeft(w)); r.removeFromLeft(8); b->setBounds(r); } };
      auto rr = std::make_unique<Row>(); rr->a.reset(load); rr->m.reset(mic); rr->b.reset(kit); rr->addAndMakeVisible(load); rr->addAndMakeVisible(mic); rr->addAndMakeVisible(kit);
      {
        SafePointer<SoundPage> self(this);
        auto tell = [self](const String& msg){ if (msg.isNotEmpty() && self) List::say(msg, self.getComponent()); };
        mic->onDown = [ring, mic, tell]{ mic->setActive(true); mic->text = "RECORDING..."; mic->repaint(); App::get().startMicRec(ring, tell); };
        mic->onUp = [mic, tell]{ mic->setActive(false); mic->text = "HOLD TO RECORD"; mic->repaint(); tell(App::get().stopMicRec()); };
      }
      SafePointer<SoundPage> self(this);
      load->onClick = [self, ring]{
        if (!self) return;
        self->chooser_ = std::make_unique<FileChooser>("A sound for this ring", File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        self->chooser_->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [self, ring](const FileChooser& fc){
          const URL u = fc.getURLResult(); if (u.isEmpty()) return;
          const String err = App::get().loadSample(ring, u);
          if (err.isNotEmpty() && self) List::say(err, self.getComponent());
        });
      };
      kit->onClick = [ring, own, kept]{ if (own.isNotEmpty()) App::get().clearSample(ring); else if (kept.isNotEmpty()) App::get().takeSample(ring); };
      col.add(std::move(rr), 44);
    }
    if (own.isNotEmpty()){
      const double len = std::max(0.02, App::get().sampleLength(ring));
      auto secs = [](double v){ return String(v, v < 10 ? 2 : 1) + " s"; };
      bar(startP(len));
      bar(soundP("End", 0, len, len, 0.001, [len](const RingSound& r){ return r.end > 0 ? r.end : len; }, [](RingSound& r, double v){ r.end = std::max(v, r.start + 0.01); }, secs));
    }
    col.add(std::make_unique<Choice>("Kit", StringArray(KIT_LABELS, numElementsInArray(KIT_LABELS)), [](const Engine&, const Sound& S){ for (int k = 0; k < numElementsInArray(KIT_IDS); k++) if (S.kit == KIT_IDS[k]) return k; return 0; },
      [](Engine&, Sound&, int v){ const std::string k = KIT_IDS[v]; MessageManager::callAsync([k]{ App::get().setKitNamed(k); App::get().audition(App::get().sel); }); }), 40);
    bar(soundP("Pitch", -24, 24, 0, 1, [](const RingSound& r){ return r.pitch; }, [](RingSound& r, double v){ r.pitch = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v) + " st"; }).to("k.pt", 24));
    col.add(std::make_unique<Choice>("Choke", StringArray{ "Off", "On" }, [](const Engine&, const Sound& S){ const RingSound* r = selSound(S); return r && r->choke ? 1 : 0; },
      [](Engine&, Sound& S, int v){ if (RingSound* r = selSound(S)) r->choke = v == 1; }), 40);
  } else if (kind == "plaits"){
    col.add(std::make_unique<Choice>("Model", sounds::models("plaits"), [](const Engine&, const Sound& S){ const RingSound* r = selSound(S); return r ? (int)r->syn.m : 0; },
      [](Engine&, Sound& S, int v){ if (RingSound* r = selSound(S)) r->syn.m = v; hearSoon(); }), 40);
    int model = 0; App::get().read([&](const Engine&, const Sound& S){ if (const RingSound* r = selSound(S)) model = (int)r->syn.m; });
    // Plaits' own data: a bank of FM sounds on the 6-OP models, your wavetable on WTABLE, your terrain on TERRAIN
    auto loadRow = [this](const String& text, int slot, const String& patterns){
      auto b = std::make_unique<Btn>(text); Btn* bp = b.get(); SafePointer<SoundPage> self(this);
      b->onClick = [self, bp, slot, patterns]{
        if (!self) return;
        self->chooser_ = std::make_unique<FileChooser>("Your file", File(), patterns);
        self->chooser_->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [self, bp, slot](const FileChooser& fc){
          const URL u = fc.getURLResult(); if (u.isEmpty()) return;
          const String err = App::get().loadUserFile(App::get().sel, slot, u);
          if (err.isNotEmpty() && self) List::say(err, bp);
        });
      };
      col.add(std::move(b), 44);
    };
    if (model >= 2 && model <= 4){   // the 6-OP models: which bank
      const int k = model - 2; static constexpr int NB = (int)std::tuple_size<decltype(euclid::DX7_PACK)>::value;   // the pack's, then six made up, then yours
      static const char* FEEL[6] = { "bass", "keys", "bell", "pad", "perc", "wild" };
      StringArray o{ "Its own" }; for (auto& [id, nm] : euclid::DX7_PACK) o.add(nm);
      for (auto* f : FEEL) o.add(String("Generated ") + f);
      const auto mine = App::get().userFiles("dx"); StringArray keys;
      for (auto& u : mine){ o.add("Yours: " + u.name); keys.add("u:" + u.key); }
      col.add(std::make_unique<Choice>("FM bank", o, [k, keys](const Engine&, const Sound& S){
          const RingSound* r = selSound(S); if (!r) return 0; const std::string& id = r->syn.dx[(size_t)k];
          if (id.rfind("r:", 0) == 0) for (int i = 0; i < (int)euclid::DX7_PACK.size(); i++) if (id.substr(2) == euclid::DX7_PACK[(size_t)i].first) return i + 1;
          if (id.rfind("g:", 0) == 0) for (int f = 0; f < 6; f++) if (id.size() > 2 && id.substr(id.rfind(':') + 1) == FEEL[f]) return NB + 1 + f;
          if (id.rfind("u:", 0) == 0){ const int i = keys.indexOf(String(id)); if (i >= 0) return NB + 7 + i; }
          return 0; },
        [k, keys](Engine&, Sound& S, int v){ RingSound* r = selSound(S); if (!r) return;
          r->syn.dx[(size_t)k] = v == 0 ? std::string() : v <= NB ? std::string("r:") + euclid::DX7_PACK[(size_t)v - 1].first
            : v <= NB + 6 ? "g:" + std::to_string(Random::getSystemRandom().nextInt(100000)) + ":" + FEEL[v - NB - 1] : keys[v - NB - 7].toStdString(); }), 40);
      loadRow("LOAD AN FM BANK (.SYX)", k, "*.syx;*.SYX");
    } else if (model == euclid::UD_WT || model == euclid::UD_TR){   // your wavetable (WTABLE's 4th bank) or terrain (TERRAIN's 9th)
      const bool wt = model == euclid::UD_WT;
      const auto mine = App::get().userFiles(wt ? "wt" : "tr"); StringArray o{ "None" }, keys;
      for (auto& u : mine){ o.add(u.name); keys.add("u:" + u.key); }
      col.add(std::make_unique<Choice>(wt ? "Your table" : "Your terrain", o, [wt, keys](const Engine&, const Sound& S){
          const RingSound* r = selSound(S); if (!r) return 0; const String id(wt ? r->syn.wavetable : r->syn.terrain);
          const int i = keys.indexOf(id); return i >= 0 ? i + 1 : 0; },
        [wt, keys](Engine&, Sound& S, int v){ RingSound* r = selSound(S); if (!r) return;
          (wt ? r->syn.wavetable : r->syn.terrain) = v == 0 ? std::string() : keys[v - 1].toStdString(); if (v > 0) r->syn.ha = 1; }), 40);
      loadRow(wt ? "LOAD A WAVETABLE (.WAV: SERUM, VITAL, WAVEEDIT, ONE CYCLE)" : "TURN A PICTURE INTO A TERRAIN", wt ? 3 : 4, wt ? "*.wav;*.aif;*.aiff;*.flac" : "*.png;*.jpg;*.jpeg");
    }
    bar(synP("Tone", 0, 1, 0.4, 0.01, &SynthSettings::ti, pct)); bar(synP("Shape", 0, 1, 0.5, 0.01, &SynthSettings::mo, pct));
    bar(synP("Body", 0, 1, 0.5, 0.01, &SynthSettings::ha, pct)); bar(synP("Decay", 0, 1, 0.5, 0.01, &SynthSettings::pd, pct));
    bar(synP("Gate colour", 0, 1, 0.5, 0.01, &SynthSettings::pc, pct));
    bar(synP(juce::String(juce::CharPointer_UTF8("Env \xe2\x86\x92 Tone")), -1, 1, 0, 0.01, &SynthSettings::ta, pct)); bar(synP(juce::String(juce::CharPointer_UTF8("Env \xe2\x86\x92 FM")), -1, 1, 0, 0.01, &SynthSettings::fa, pct)); bar(synP(juce::String(juce::CharPointer_UTF8("Env \xe2\x86\x92 Shape")), -1, 1, 0, 0.01, &SynthSettings::ma, pct));
    bar(soundP("Octave", -2, 2, 0, 1, [](const RingSound& r){ return r.syn.oc; }, [](RingSound& r, double v){ r.syn.oc = (int)v; }));
  } else if (kind == "braids"){
    col.add(std::make_unique<Choice>("Model", sounds::models("braids"), [](const Engine&, const Sound& S){ const RingSound* r = selSound(S); return r ? (int)r->syn.m : 0; },
      [](Engine&, Sound& S, int v){ if (RingSound* r = selSound(S)) r->syn.m = v; hearSoon(); }), 40);
    bar(synP("Tone", 0, 1, 0.4, 0.01, &SynthSettings::ti, pct)); bar(synP("Shape", 0, 1, 0.4, 0.01, &SynthSettings::co, pct));
    bar(synP("Decay", 0, 1, 0.3, 0.01, &SynthSettings::sh, pct));
    bar(soundP("Env decay", 0, 15, 7, 1, [](const RingSound& r){ return r.syn.ad; }, [](RingSound& r, double v){ r.syn.ad = (int)v; }).to("s.ad", 15, true));
    bar(soundP("Octave", -2, 2, 0, 1, [](const RingSound& r){ return r.syn.oc; }, [](RingSound& r, double v){ r.syn.oc = (int)v; }));
  } else {
    col.add(std::make_unique<Choice>("Bank", sounds::models("beads"), [](const Engine&, const Sound& S){ const RingSound* r = selSound(S); return r ? (int)r->syn.m : 0; },
      [](Engine&, Sound& S, int v){ if (RingSound* r = selSound(S)) r->syn.m = v; hearSoon(); }), 40);
    bar(synP("Time", 0, 1, 0.5, 0.01, &SynthSettings::tm, pct)); bar(synP("Size", 0, 1, 0.45, 0.01, &SynthSettings::sz, pct));
    bar(synP("Shape", 0, 1, 0.5, 0.01, &SynthSettings::sp, pct)); bar(synP("Density", 0, 1, 0.5, 0.01, &SynthSettings::dn, pct));
    bar(synP("Grains", 0, 1, 1, 0.01, &SynthSettings::dw, pct)); bar(synP("Reverb", 0, 1, 0.25, 0.01, &SynthSettings::rv, pct));
  }
  // the three inserts: an effect each, after the sound, before level, pan and sends
  std::array<std::string, 3> ins; App::get().read([&](const Engine&, const Sound& S){ if (const RingSound* r = selSound(S)) for (int i = 0; i < 3; i++) ins[(size_t)i] = r->insOn[(size_t)i] ? r->ins[(size_t)i].k : ""; });
  StringArray kinds{ "Off" }; for (auto& d : insDefs()) kinds.add(d.l);
  for (int i = 0; i < 3; i++){
    col.heading("Insert " + String(i + 1));
    col.add(std::make_unique<Choice>("Effect", kinds, [i](const Engine&, const Sound& S){ const RingSound* r = selSound(S); if (!r || !r->insOn[(size_t)i]) return 0;
        for (int k = 0; k < (int)insDefs().size(); k++) if (r->ins[(size_t)i].k == insDefs()[(size_t)k].k) return k + 1; return 0; },
      [i](Engine& E, Sound& S, int v){ RingSound* r = selSound(S); if (!r) return;
        const std::string pre = "x" + std::to_string(i + 1) + ".";
        if (Ring* t = selRing(E)){ auto& R = t->mod.routes; R.erase(std::remove_if(R.begin(), R.end(), [&](const euclid::ModRoute& x){ return x.d.rfind(pre, 0) == 0; }), R.end()); }
        if (v == 0){ r->insOn[(size_t)i] = false; return; }
        const InsDef& d = insDefs()[(size_t)v - 1];
        if (r->insOn[(size_t)i] && r->ins[(size_t)i].k == d.k) return;
        r->ins[(size_t)i].k = d.k; r->ins[(size_t)i].p = euclid::Knobs(); for (auto& [k, x] : d.p) r->ins[(size_t)i].p.set(k, x); r->insOn[(size_t)i] = true; }), 40);
    const InsDef* d = insDef(ins[(size_t)i]); if (!d) continue;
    for (auto& [key, label] : d->knobs){
      const std::string k = key; const bool pitch = k == "pt"; double def = 0; for (auto& [pk, pv] : d->p) if (k == pk) def = pv;
      bar(soundP(label, pitch ? -24 : 0, pitch ? 24 : 1, def, pitch ? 1 : 0.01, [i, k, def](const RingSound& r){ return r.ins[(size_t)i].p.get(k.c_str(), def); },
        [i, k](RingSound& r, double v){ r.ins[(size_t)i].p.set(k.c_str(), v); }, pitch ? std::function<String(double)>([](double v){ return (v > 0 ? "+" : "") + String((int)v) + " st"; }) : std::function<String(double)>(pct)).to(("x" + std::to_string(i + 1) + "." + k).c_str(), pitch ? 24 : 1));
    }
    for (auto& [key, label, opts, vals] : d->segs){
      const std::string k = key; std::vector<double> vs = vals; if (vs.empty()) for (size_t j = 0; j < opts.size(); j++) vs.push_back((double)j);
      StringArray o; for (auto* x : opts) o.add(x);
      col.add(std::make_unique<Choice>(label, o, [i, k, vs](const Engine&, const Sound& S){ const RingSound* r = selSound(S); if (!r) return 0; const double v = r->ins[(size_t)i].p.get(k.c_str(), vs[0]);
          for (int j = 0; j < (int)vs.size(); j++) if (vs[(size_t)j] == v) return j; return 0; },
        [i, k, vs](Engine&, Sound& S, int v){ if (RingSound* r = selSound(S)) r->ins[(size_t)i].p.set(k.c_str(), vs[(size_t)v]); }), 40);
    }
  }
  col.heading("Level and sends");
  bar(soundP("Level", 0, 1.5, 1, 0.01, [](const RingSound& r){ return r.vol; }, [](RingSound& r, double v){ r.vol = v; }, pct).to("a.lv", 1.5 / 0.8));
  {   // SIDECHAIN: down at each hit of another ring
    const int me = App::get().sel; StringArray names; std::vector<int> ids;
    for (int i = 0; i < (int)App::get().view.rings.size(); i++) if (i != me){ names.add(App::get().view.rings[(size_t)i].name); ids.push_back(i); }
    if (!ids.empty()){
      bar(duckP("Sidechain"));
      col.add(std::make_unique<Choice>("Source", names, [me, ids](const Engine& E, const Sound& S){ if (!ducked(E, S, me)) return -1; const int by = duckBy(E, S, me); for (int k = 0; k < (int)ids.size(); k++) if (ids[(size_t)k] == by) return k; return -1; },
        [me, ids](Engine& E, Sound& S, int v){ if (v >= 0 && v < (int)ids.size()) duckFrom(E, S, me, ids[(size_t)v]); }), 40);
      bar(duckBackP("Release"));
    }
  }
  bar(soundP("Pan", -1, 1, 0, 0.01, [](const RingSound& r){ return r.pan; }, [](RingSound& r, double v){ r.pan = v; }, [](double v){ return std::abs(v) < 0.005 ? String("C") : (v < 0 ? "L" : "R") + String((int)std::round(std::abs(v) * 100)); }).to("a.pan", 2));
  bar(soundP("Delay", 0, 1, 0, 0.01, [](const RingSound& r){ return r.dly; }, [](RingSound& r, double v){ r.dly = v; }, pct).to("a.sd"));
  bar(soundP("Reverb", 0, 1, 0, 0.01, [](const RingSound& r){ return r.rev; }, [](RingSound& r, double v){ r.rev = v; }, pct).to("a.sr"));
  bar(soundP("Cloud", 0, 1, 0, 0.01, [](const RingSound& r){ return r.bds; }, [](RingSound& r, double v){ r.bds = v; }, pct).to("a.sb"));
}

// ---------------------------------------------------------------------------------------------------------------
// Harmony
void HarmonyPage::paint(Graphics& g){
  const View& v = App::get().view;
  auto r = getLocalBounds().withHeight(62);
  g.setColour(look::card); g.fillRect(r); g.setColour(look::line); g.drawRect(r);
  auto in = r.reduced(12, 6);
  look::caption(g, "Key " + v.key + juce::String(juce::CharPointer_UTF8("  \xc2\xb7  bar ")) + String(v.bar + 1), in.removeFromTop(14));
  const Font cf = look::mono(22, true); g.setFont(cf); g.setColour(look::text);
  const String c = v.chord.isEmpty() ? String("No chords") : v.chord;
  g.drawText(c, in, Justification::centredLeft);
  if (v.nextChord.isNotEmpty()){
    const float w = cf.getStringWidthFloat(c);
    g.setColour(look::dim); g.drawText(juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")), in.withTrimmedLeft((int)w), Justification::centredLeft);
    g.setColour(look::text2); g.drawText(v.nextChord, in.withTrimmedLeft((int)w + (int)cf.getStringWidthFloat(juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")))), Justification::centredLeft);
  }
}
String HarmonyPage::keyOf(const Engine& E, const Sound&) const {
  String k = "h" + String(E.harm.md) + "|" + String(E.harm.loop) + "|" + String(E.harm.seed) + "|";
  for (auto& c : E.harm.fixed) k << c.id << ":" << c.deg << ":" << c.q << ":" << (int)c.sev << (int)c.nine << (int)c.sus << ",";
  return k;
}
void HarmonyPage::build(){
  auto hp = [](String label, double lo, double hi, double def, double step, std::function<double(const Harmony&)> g, std::function<void(Harmony&, double)> s, std::function<String(double)> fmt = {}, bool structural = false){
    Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = step; p.fmt = std::move(fmt);
    p.get = [g](const Engine& E, const Sound&){ return g(E.harm); };
    p.set = [s, structural](Engine& E, Sound&, double v){ s(E.harm, v); E.harmTouched(structural, App::get().playing()); };
    return std::make_unique<ValueBar>(std::move(p));
  };
  auto hc = [](String label, StringArray o, std::function<int(const Harmony&)> g, std::function<void(Harmony&, int)> s, bool structural = false){
    return std::make_unique<Choice>(std::move(label), std::move(o), [g](const Engine& E, const Sound&){ return g(E.harm); },
      [s, structural](Engine& E, Sound&, int v){ s(E.harm, v); E.harmTouched(structural, App::get().playing()); });
  };
  col.add(hc("Key", StringArray{ "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, [](const Harmony& h){ return h.root; }, [](Harmony& h, int v){ h.root = v; }), 40);
  static const char* HS[] = { "maj", "min", "dor", "phr", "lyd", "mix", "hmin" };
  col.add(hc("Scale", StringArray{ "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harmonic minor" }, [](const Harmony& h){ for (int k = 0; k < 7; k++) if (h.scale == HS[k]) return k; return 1; },
    [](Harmony& h, int v){ h.scale = HS[v]; }, true), 40);
  static const char* MD[] = { "fn", "nr", "pd" };
  col.add(hc("Moves", StringArray{ "Functional", "Tonnetz", "Pedal" }, [](const Harmony& h){ for (int k = 0; k < 3; k++) if (h.md == MD[k]) return k; return 0; }, [](Harmony& h, int v){ h.md = MD[v]; }, true), 40);
  {   // Pedal on the root or the fifth (when the chords move over a pedal)
    bool pedal = false; App::get().read([&](const Engine& E, const Sound&){ pedal = E.harm.md == "pd"; });
    if (pedal) col.add(hc("Pedal on", StringArray{ "Root", "Fifth" }, [](const Harmony& h){ return h.pd == 7 ? 1 : 0; }, [](Harmony& h, int v){ h.pd = v ? 7 : 0; h.fixed.clear(); }, true), 40);
  }
  col.add(hp("Changes", 1, 16, 4, 1, [](const Harmony& h){ return h.k; }, [](Harmony& h, double v){ h.k = jmin((int)v, h.n); }, [](double v){ return String((int)v) + " chords"; }, true), 44);
  {   // the values the web app takes: Over 1, 2, 3, 4, 6, 8, 12 or 16 bars; Loop endless or 2, 3, 4, 6, 8 chords
    static const int OVER[8] = { 1, 2, 3, 4, 6, 8, 12, 16 }, LOOP[6] = { 0, 2, 3, 4, 6, 8 };
    col.add(std::make_unique<Choice>("Over", StringArray{ "1", "2", "3", "4", "6", "8", "12", "16 bars" }, [](const Engine& E, const Sound&){ for (int i = 0; i < 8; i++) if (E.harm.n == OVER[i]) return i; return 3; },
      [](Engine& E, Sound&, int v){ E.harm.n = OVER[v]; E.harm.k = jmin(E.harm.k, E.harm.n); E.harmTouched(true, App::get().playing()); }), 40);
    col.add(std::make_unique<Choice>("Loop", StringArray{ "Endless", "2", "3", "4", "6", "8 chords" }, [](const Engine& E, const Sound&){ for (int i = 0; i < 6; i++) if (E.harm.loop == LOOP[i]) return i; return 0; },
      [](Engine& E, Sound&, int v){ E.harm.loop = LOOP[v]; E.harmTouched(true, App::get().playing()); }), 40);
  }
  col.add(hp("Tension", 0, 1, 0.3, 0.01, [](const Harmony& h){ return h.tension; }, [](Harmony& h, double v){ h.tension = v; }, pct), 44);
  col.add(hp("Colour", 0, 1, 0.35, 0.01, [](const Harmony& h){ return h.colour; }, [](Harmony& h, double v){ h.colour = v; }, pct), 44);
  static const int ST[] = { 0, 12, 25, 50, 90 };
  col.add(hc("Strum", StringArray{ "Off", "12", "25", "50", "90 ms" }, [](const Harmony& h){ for (int k = 0; k < 5; k++) if (h.strum == ST[k]) return k; return 0; }, [](Harmony& h, int v){ h.strum = ST[v]; }), 40);
  {   // how many notes a MIDI channel holds at once (the web app's MIDI voices)
    static const int CAP[7] = { 2, 3, 4, 6, 8, 12, 16 };
    col.add(hc("MIDI voices", StringArray{ "2", "3", "4", "6", "8", "12", "16" }, [](const Harmony& h){ for (int k = 0; k < 7; k++) if (h.cap == CAP[k]) return k; return 4; }, [](Harmony& h, int v){ h.cap = CAP[v]; }), 40);
  }
  {   // the progression: tap a chord to draw it again (a looped progression), as the web app's
    int loop = 0; std::vector<String> names; App::get().read([&](const Engine& E, const Sound&){ loop = E.harm.loop; });
    if (loop > 0){
      for (auto& n : App::get().chordNames(loop)) names.push_back(n);
      struct Prog : Component { std::vector<std::unique_ptr<Btn>> b;
        void resized() override { auto r = getLocalBounds(); const int n = (int)b.size(); if (!n) return; const int w = (r.getWidth() - (n - 1) * 6) / n;
          for (auto& x : b){ x->setBounds(r.removeFromLeft(w)); r.removeFromLeft(6); } } };
      auto p = std::make_unique<Prog>();
      for (int c = 0; c < (int)names.size(); c++){ auto x = std::make_unique<Btn>(names[(size_t)c]); x->fontSize = 13; x->sub = "tap: again"; x->onClick = [c]{ App::get().rerollChord(c); }; p->addAndMakeVisible(*x); p->b.push_back(std::move(x)); }
      col.add(std::move(p), 52);
    }
  }
  col.add(std::make_unique<Btn>("NEW CHORDS"), 44)->onClick = []{ App::get().newProgression(); };
  col.heading("Arc");
  col.add(hc("Arc", StringArray{ "Off", "On" }, [](const Harmony& h){ return h.arc.on ? 1 : 0; }, [](Harmony& h, int v){ h.arc.on = v == 1; }), 40);
  static const int AL[] = { 8, 16, 32, 64 };
  col.add(hc("Length", StringArray{ "8", "16", "32", "64 bars" }, [](const Harmony& h){ for (int k = 0; k < 4; k++) if (h.arc.len == AL[k]) return k; return 2; }, [](Harmony& h, int v){ h.arc.len = AL[v]; }), 40);
  static const char* SH[] = { "arch", "build", "fall" };
  col.add(hc("Shape", StringArray{ "Arch", "Build", "Fall" }, [](const Harmony& h){ for (int k = 0; k < 3; k++) if (h.arc.sh == SH[k]) return k; return 0; }, [](Harmony& h, int v){ h.arc.sh = SH[v]; }), 40);
  col.add(hp("Tension push", 0, 1, 0, 0.01, [](const Harmony& h){ return h.arc.ten; }, [](Harmony& h, double v){ h.arc.ten = v; }, pct), 44);
  col.add(hp("Colour push", 0, 1, 0, 0.01, [](const Harmony& h){ return h.arc.col; }, [](Harmony& h, double v){ h.arc.col = v; }, pct), 44);
  col.add(hp("Density push", 0, 1, 0, 0.01, [](const Harmony& h){ return h.arc.den; }, [](Harmony& h, double v){ h.arc.den = v; }, pct), 44);
}

// ---------------------------------------------------------------------------------------------------------------
// Mod
void RouteList::pull(const Engine& E, const Sound& S){
  std::vector<R> n; if (const Ring* t = selRing(E)) for (auto& r : t->mod.routes) n.push_back({ App::srcName(r.s, E, &S) + (r.v.empty() ? String() : juce::String(juce::CharPointer_UTF8(" \xc3\x97 ")) + App::srcName(r.v, E, &S)), App::destName(r.d), r.a, r.x });
  bool same = n.size() == rows_.size();
  for (size_t i = 0; same && i < n.size(); i++) same = n[i].s == rows_[i].s && n[i].d == rows_[i].d && n[i].a == rows_[i].a && n[i].x == rows_[i].x;
  if (!same){ const bool resize = n.size() != rows_.size(); rows_ = std::move(n); dirty_ = true; if (resize && onSize){ SafePointer<RouteList> self(this); MessageManager::callAsync([self]{ if (self && self->onSize) self->onSize(); }); } }   // (the page may be gone by then)
}
void RouteList::tick(){
  std::vector<Rectangle<float>> now; for (int k = 0; k < (int)rows_.size(); k++) now.push_back(liveBar(k));
  if (dirty_ || now.size() != was_.size()){ dirty_ = false; repaint(); }
  else for (size_t k = 0; k < now.size(); k++) if (now[k] != was_[k]) repaint(0, (int)k * 46 + 32, getWidth(), 8);
  was_ = std::move(now);
}
Rectangle<float> RouteList::liveBar(int k) const {
  const auto& A = App::get(); const int i = A.sel; if (!A.heard.playing || k < 0 || k >= euclid::LIVE_ROUTES || i < 0 || i >= (int)A.view.rings.size()) return {};
  for (const auto& m : A.view.rings[(size_t)i].moves) if (m.route == k){
    const auto bar = Rectangle<int>(0, k * 46, getWidth(), 40).reduced(1).toFloat(); const float z = bar.getCentreX(), x = z + jlimit(-1.f, 1.f, A.heard.rings[i].route[k]) * bar.getWidth() / 2;
    return std::abs(x - z) < 0.5f ? Rectangle<float>() : Rectangle<float>::leftTopRightBottom(jmin(x, z), bar.getBottom() - 4, jmax(x, z), bar.getBottom()); }
  return {};
}
void RouteList::paint(Graphics& g){
  for (int i = 0; i < (int)rows_.size(); i++){
    const R& r = rows_[(size_t)i]; Rectangle<int> row(0, i * 46, getWidth(), 40);
    g.setColour(look::card); g.fillRect(row); g.setColour(look::line); g.drawRect(row);
    const float a = (float)jlimit(-1.0, 1.0, r.a);
    auto bar = row.reduced(1).toFloat(); const float z = bar.getCentreX();
    g.setColour((a >= 0 ? look::accent : look::orange).withAlpha(r.x ? 0.05f : 0.14f));
    g.fillRect(Rectangle<float>(a >= 0 ? z : z + a * bar.getWidth() / 2, bar.getY(), std::abs(a) * bar.getWidth() / 2, bar.getHeight()));
    if (const auto live = liveBar(i); !live.isEmpty()) for (const auto& m : App::get().view.rings[(size_t)App::get().sel].moves) if (m.route == i){ g.setColour(m.colour()); g.fillRect(live); break; }   // (in the colour of who it is)
    auto t = row.reduced(10, 0); const int aw = 56;
    g.setFont(look::mono(11)); g.setColour(r.x ? look::dim : (a >= 0 ? look::accent : look::orange));
    g.drawText((a >= 0 ? "+" : juce::String(juce::CharPointer_UTF8("\xe2\x88\x92"))) + String(std::abs(a), 2), t.removeFromRight(aw), Justification::centredRight);
    const int half = t.getWidth() / 2;
    g.setColour(r.x ? look::dim : look::text); g.drawText(r.s, t.removeFromLeft(half - 10), Justification::centredLeft, true);
    g.setColour(look::dim2); g.drawText(juce::String(juce::CharPointer_UTF8("\xe2\x86\x92")), t.removeFromLeft(18), Justification::centred);
    g.setColour(r.x ? look::dim : look::text); g.drawText(r.d, t, Justification::centredLeft, true);
  }
  Rectangle<int> add(0, (int)rows_.size() * 46, getWidth(), 40);
  g.setColour(look::line2); Path p; p.addRectangle(add.toFloat().reduced(0.5f)); float d[2] = { 4, 3 }; Path dp; PathStrokeType(1.f).createDashedStroke(dp, p, d, 2); g.fillPath(dp);
  g.setColour(look::dim); g.setFont(look::mono(12)); g.drawText(rows_.size() >= 16 ? "16 routes (the most)" : "+ Route", add, Justification::centred);
}
void RouteList::mouseDown(const MouseEvent& e){
  drag_ = e.y / 46; moved_ = false; downAt_ = Time::getMillisecondCounter();
  if (drag_ >= (int)rows_.size() || e.y % 46 > 40){ drag_ = -1; return; }
  a0_ = rows_[(size_t)drag_].a;
}
void RouteList::mouseDrag(const MouseEvent& e){
  if (drag_ < 0 || std::abs(e.getDistanceFromDragStartX()) < 6 || (!moved_ && std::abs(e.getDistanceFromDragStartY()) > std::abs(e.getDistanceFromDragStartX()))){ return; }
  if (!moved_) App::get().gesture();
  moved_ = true;
  const double a = jlimit(-1.0, 1.0, std::round((a0_ + e.getDistanceFromDragStartX() / (double)jmax(80, getWidth() / 2)) * 100) / 100);
  const int k = drag_;
  App::get().edit([k, a](Engine& E, Sound&){ if (Ring* t = selRing(E)) if (k < (int)t->mod.routes.size()) t->mod.routes[(size_t)k].a = a; }, false);
}
void RouteList::mouseUp(const MouseEvent& e){
  if (drag_ < 0){ if (e.y >= (int)rows_.size() * 46 && rows_.size() < 16 && getLocalBounds().contains(e.getPosition())) addRoute(); return; }
  const int k = drag_; drag_ = -1;
  if (moved_) return;
  if (Time::getMillisecondCounter() - downAt_ > 500){   // held: remove it
    App::get().edit([k](Engine& E, Sound&){ if (Ring* t = selRing(E)) if (k < (int)t->mod.routes.size()) t->mod.routes.erase(t->mod.routes.begin() + k); });
  } else App::get().edit([k](Engine& E, Sound&){ if (Ring* t = selRing(E)) if (k < (int)t->mod.routes.size()) t->mod.routes[(size_t)k].x = !t->mod.routes[(size_t)k].x; });
}
void RouteList::addRoute(){
  static const std::vector<std::pair<const char*, std::vector<const char*>>> SRC = {
    { "Ring", { "lfo1", "lfo2", "env" } }, { "Slopes", { "t1", "t2", "t3", "t4" } }, { "Dice", { "mx1", "mx2", "mx3", "mt" } },
    { "Note", { "vel", "key", "rnd" } }, { "Step", { "la", "lb" } }, { "Hands", { "m1", "m2", "m3", "m4", "xy.x", "xy.y", "flow" } }, { "Song", { "arc" } } };
  int kind = 0; int nr = 0;
  App::get().read([&](const Engine& E, const Sound& S){ nr = (int)E.rings.size(); if (const RingSound* r = selSound(S)) kind = !r->hasSyn ? 0 : r->syn.k == "plaits" ? 1 : r->syn.k == "braids" ? 2 : 3; });
  PopupMenu src; int id = 1; std::vector<std::string> srcIds;
  static Engine dummy;
  for (auto& [grp, list] : SRC){ PopupMenu sub; for (auto* s : list){ srcIds.push_back(s); sub.addItem(id++, App::srcName(s, dummy)); } src.addSubMenu(grp, sub); }
  { PopupMenu sub; for (int i = 0; i < nr; i++){ srcIds.push_back("hit:" + std::to_string(i)); sub.addItem(id++, App::get().view.rings[(size_t)i].name + " hits"); } src.addSubMenu("Rings", sub); }
  { PopupMenu sub; for (int i = 0; i < nr; i++){ srcIds.push_back("fol:" + std::to_string(i)); sub.addItem(id++, App::get().view.rings[(size_t)i].name + " level"); } src.addSubMenu("Levels", sub); }
  {   // MIDI in: the CCs a controller has sent (move a knob, it shows up here), as the web app's
    std::vector<int> seen; App::get().read([&](const Engine& E, const Sound&){ for (auto& [k, v] : E.globals) if (k.rfind("cc:", 0) == 0) seen.push_back(std::atoi(k.c_str() + 3)); });
    std::sort(seen.begin(), seen.end());
    PopupMenu sub; for (int c : seen){ srcIds.push_back("cc:" + std::to_string(c)); sub.addItem(id++, "CC " + String(c)); }
    if (seen.empty()) sub.addItem(-1, "Move a knob on your controller first", false);
    src.addSubMenu("MIDI in", sub);
  }
  std::vector<std::pair<const char*, std::vector<const char*>>> DST = {
    { "Sequencer", { "q.ch", "q.vel", "q.nt", "q.oc", "q.rp", "q.tm", "q.gl", "q.k", "q.r", "q.mx", "q.my", "q.md" } },
    { "Amp and sends", { "a.lv", "a.pan", "a.sd", "a.sr", "a.sb" } },
    { "Master", { "g.dj", "g.dfb", "g.dtn", "g.dwb", "g.dlv", "g.rlv" } } };
  if (kind == 0) DST.insert(DST.begin(), { "Sample", { "k.pt", "k.dc", "k.st" } });
  else if (kind == 1) DST.insert(DST.begin(), { "Tone", { "s.ti", "s.co", "s.ha", "s.dc", "s.pt", "s.m", "s.pc", "s.fa", "s.ta", "s.ma", "s.ax", "s.acc" } });
  else if (kind == 2) DST.insert(DST.begin(), { "Wave", { "s.ti", "s.co", "s.sh", "s.pt", "s.m" } });
  else DST.insert(DST.begin(), { "Grains", { "s.tm", "s.sz", "s.sp", "s.dn", "s.pt", "s.m", "s.dw", "s.rv" } });
  SafePointer<RouteList> self(this);
  const Rectangle<int> row(0, (int)rows_.size() * 46, getWidth(), 40);   // (+, where the finger is)
  List::show(src, this, [self, srcIds, DST, row](int r){
    if (!self || r <= 0) return;
    const std::string s = srcIds[(size_t)r - 1];
    PopupMenu dst; int k = 1; std::vector<std::string> dIds;
    for (auto& [grp, list] : DST){ PopupMenu sub; for (auto* d : list){ dIds.push_back(d); sub.addItem(k++, App::destName(d)); } dst.addSubMenu(grp, sub); }
    List::show(dst, self.getComponent(), [s, dIds](int q){
      if (q <= 0) return; const std::string d = dIds[(size_t)q - 1];
      crash::crumb("route " + String(s) + " > " + String(d));
      App::get().edit([s, d](Engine& E, Sound&){ if (Ring* t = selRing(E)) if (t->mod.routes.size() < 16){ ModRoute rt; rt.s = s; rt.d = d; rt.a = 0.5; t->mod.routes.push_back(rt); } });
    }, row);
  }, row);
}

static const char* WAVES[] = { "sin", "tri", "saw", "up", "sqr", "sh", "drift" };
static const double RATES[] = { 128, 64, 32, 16, 8, 4, 2, 1, 0.5, 0.25 };
ModPage::ModPage(){
  App::get().watch(this);
  addAndMakeVisible(vp); vp.setViewedComponent(&routes, false); vp.setScrollBarsShown(true, false); vp.setScrollBarThickness(4);
  routes.onSize = [this]{ resized(); };
  w1 = std::make_unique<Choice>("", StringArray{ "Sine", "Tri", juce::String(juce::CharPointer_UTF8("Ramp\xe2\x86\x93")), juce::String(juce::CharPointer_UTF8("Ramp\xe2\x86\x91")), "Square", "S&H", "Drift" },
    [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 7; k++) if (t && t->mod.lfo[0].w == WAVES[k]) return k; return 0; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->mod.lfo[0].w = WAVES[v]; });
  r1 = std::make_unique<Choice>("", StringArray{ "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" },
    [](const Engine& E, const Sound&){ const Ring* t = selRing(E); for (int k = 0; k < 10; k++) if (t && t->mod.lfo[0].r == RATES[k]) return k; return 5; },
    [](Engine& E, Sound&, int v){ if (Ring* t = selRing(E)) t->mod.lfo[0].r = RATES[v]; });
  addAndMakeVisible(*w1); addAndMakeVisible(*r1);
  for (int k = 0; k < 4; k++){ m[(size_t)k] = std::make_unique<Fader>(globalP("M" + String(k + 1), "m" + std::to_string(k + 1))); addAndMakeVisible(*m[(size_t)k]); }
}
void ModPage::pull(const Engine& E, const Sound& S){
  const Ring* t = selRing(E); if (!t) return;
  auto rate = [](double r){ for (int k = 0; k < 10; k++) if (r == RATES[k]){ static const char* N[] = { "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" }; return String(N[k]); } return String(r / 4, 2) + " bars"; };
  const String nr = App::ringName(App::get().sel, *t, S), l1 = rate(t->mod.lfo[0].r), td = String(t->mod.td.m) + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + rate(t->mod.td.r);
  if (nr != ring_ || l1 != lfo1_ || td != tides_ || l1w_ != String(t->mod.lfo[0].w)){ ring_ = nr; lfo1_ = l1; tides_ = td; l1w_ = t->mod.lfo[0].w; tdm_ = t->mod.td.m; col_ = look::ring(App::get().sel); dirty_ = true; }
}
void ModPage::resized(){
  auto r = getLocalBounds();
  low_ = !macros && r.getHeight() < 280;   // (a phone on its side: one row for the LFO, its card without the picture and its two choices, so that the routes have room. The name is on top of the page already, and the card opens the slopes too)
  if (low_){
    cards_ = r.removeFromTop(44); r.removeFromTop(22);
    auto two = cards_.removeFromRight(cards_.getWidth() / 2 - 4); cards_.removeFromRight(8); two = two.withSizeKeepingCentre(two.getWidth(), 36);
    w1->setBounds(two.removeFromLeft(two.getWidth() / 2 - 2)); r1->setBounds(two.withTrimmedLeft(4));
  } else {
    r.removeFromTop(30);
    cards_ = r.removeFromTop(92);
    auto c1 = cards_.withWidth(cards_.getWidth() / 2 - 4);
    w1->setBounds(c1.getX() + 1, c1.getBottom() + 6, c1.getWidth() / 2 - 2, 32);
    r1->setBounds(c1.getX() + c1.getWidth() / 2 + 2, c1.getBottom() + 6, c1.getWidth() / 2 - 2, 32);
    r.removeFromTop(46);
    r.removeFromTop(20);
  }
  if (macros){ auto mr = r.removeFromBottom(jmin(110, r.getHeight() / 3)); r.removeFromBottom(10); const int w = (mr.getWidth() - 18) / 4;
    for (int k = 0; k < 4; k++) m[(size_t)k]->setBounds(mr.getX() + k * (w + 6), mr.getY(), w, mr.getHeight()); }
  for (auto& f : m) f->setVisible(macros);
  vp.setBounds(r);
  routes.setSize(r.getWidth() - (routes.wanted() > r.getHeight() ? 8 : 0), routes.wanted());
}
void ModPage::paint(Graphics& g){
  auto top = getLocalBounds().removeFromTop(24);
  if (!low_){
    g.setColour(col_); g.fillRect(top.removeFromLeft(4).reduced(0, 1)); top.removeFromLeft(8);
    g.setColour(look::text); g.setFont(look::mono(14, true)); g.drawText(ring_, top.removeFromLeft((int)look::mono(14, true).getStringWidthFloat(ring_) + 10), Justification::centredLeft);
    g.setColour(look::dim); g.setFont(look::mono(11)); g.drawText("modulation", top, Justification::centredLeft); }
  auto card = [&](Rectangle<int> r, const String& name, const String& info, int shape){
    g.setColour(look::card); g.fillRect(r); g.setColour(look::line); g.drawRect(r);
    auto in = r.reduced(10, low_ ? 5 : 8);
    look::caption(g, name, in.removeFromTop(14));
    if (low_){ g.setColour(look::text); g.setFont(look::mono(11)); g.drawText(info, in, Justification::centredLeft, true); return; }
    auto w = in.removeFromTop(38).toFloat().reduced(0, 3); Path p;
    for (int i = 0; i <= 60; i++){
      const float x = i / 60.f; float y = 0;
      switch (shape){
        case 0: y = std::sin(x * MathConstants<float>::twoPi * 1.5f); break;
        case 1: { const float ph = std::fmod(x * 2, 1.f); y = ph < 0.5f ? ph * 4 - 1 : 3 - ph * 4; break; }
        case 2: y = 1 - std::fmod(x * 2, 1.f) * 2; break;
        case 3: y = std::fmod(x * 2, 1.f) * 2 - 1; break;
        case 4: y = std::fmod(x * 2, 1.f) < 0.5f ? 1 : -1; break;
        case 5: { static const float H[] = { 0.3f, -0.6f, 0.8f, -0.2f, 0.5f, -0.9f }; y = H[(int)(x * 5.99f)]; break; }
        default: y = std::sin(x * 9.f) * 0.5f + std::sin(x * 3.7f) * 0.5f;
      }
      const float px = w.getX() + x * w.getWidth(), py = w.getCentreY() - y * w.getHeight() / 2;
      if (i == 0) p.startNewSubPath(px, py); else p.lineTo(px, py);
    }
    g.setColour(col_); g.strokePath(p, PathStrokeType(2.f));
    g.setColour(look::text); g.setFont(look::mono(11)); g.drawText(info, in, Justification::centredLeft, true);
  };
  int shape = 0; for (int k = 0; k < 7; k++) if (l1w_ == WAVES[k]) shape = k;
  card(low_ ? cards_ : cards_.withWidth(cards_.getWidth() / 2 - 4), juce::String(juce::CharPointer_UTF8("LFO 1  \xc2\xb7  tap for all")), lfo1_, shape);
  if (!low_) card(cards_.withTrimmedLeft(cards_.getWidth() / 2 + 4), "Slopes", tides_, tdm_ == "ad" ? 3 : 1);
  look::caption(g, juce::String(juce::CharPointer_UTF8("Routes  \xc2\xb7  drag to set, tap to mute, hold to remove")), vp.getBounds().translated(0, -20).withHeight(16));
}

// ---------------------------------------------------------------------------------------------------------------
// Mix
MixPage::MixPage(){
  App::get().watch(this); addAndMakeVisible(master_);
  auto bar = [&](Param p){ master_.add(std::make_unique<ValueBar>(std::move(p)), 44); };
  master_.heading("Master");
  master_.add(std::make_unique<Choice>("Kit", StringArray(KIT_LABELS, numElementsInArray(KIT_LABELS)), [](const Engine&, const Sound& S){ for (int k = 0; k < numElementsInArray(KIT_IDS); k++) if (S.kit == KIT_IDS[k]) return k; return 0; },
    [](Engine&, Sound&, int v){ const std::string k = KIT_IDS[v]; MessageManager::callAsync([k]{ App::get().setKitNamed(k); App::get().audition(App::get().sel); }); }), 40);
  { Param p; p.label = "Swing"; p.lo = 50; p.hi = 75; p.def = 50; p.step = 1; p.get = [](const Engine& E, const Sound&){ return (double)E.swing; }; p.set = [](Engine& E, Sound&, double v){ E.swing = (int)v; }; p.fmt = [](double v){ return String((int)v) + "%"; }; bar(p); }
  bar(masterP("DJ filter", -100, 100, 0, 1, [](const Sound& S){ return S.master.dj; }, [](Sound& S, double v){ S.master.dj = v; }, [](double v){ return v < -1 ? "LP " + String((int)-v) : v > 1 ? "HP " + String((int)v) : String("Off"); }));
  // the groove: a feel template over every ring that follows it (the web app's Mix)
  {
    static const char* GV[7] = { "off", "back", "push", "dilla", "samba", "two", "human" };
    master_.add(std::make_unique<Choice>("Groove", StringArray{ "Off", "Laid back", "Push", "Dilla", "Samba", "2-step", "Human" },
      [](const Engine& E, const Sound&){ for (int k = 0; k < 7; k++) if (E.grooveTpl == GV[k]) return k; return 0; },
      [](Engine& E, Sound&, int v){ E.grooveTpl = GV[v]; }), 40);
    Param p; p.label = "Groove amount"; p.lo = 0; p.hi = 1; p.def = 0.7; p.step = 0.01;
    p.get = [](const Engine& E, const Sound&){ return E.grooveAmt; }; p.set = [](Engine& E, Sound&, double v){ E.grooveAmt = v; };
    p.fmt = [](double v){ return String((int)std::round(v * 100)) + "%"; }; bar(p);
  }
  master_.heading("Delay");
  bar(masterP("Time", 1, 4, 3, 1, [](const Sound& S){ return S.master.fx.steps; }, [](Sound& S, double v){ S.master.fx.steps = (int)v; }, [](double v){ return String((int)v) + " steps"; }));
  bar(masterP("Feedback", 0, 85, 45, 1, [](const Sound& S){ return S.master.fx.fb; }, [](Sound& S, double v){ S.master.fx.fb = v; }, [](double v){ return String((int)v) + "%"; }));
  bar(masterP("Tone", 0, 100, 55, 1, [](const Sound& S){ return S.master.fx.tone; }, [](Sound& S, double v){ S.master.fx.tone = v; }, [](double v){ return String((int)v); }));
  bar(masterP("Tape wobble", 0, 1, 0, 0.01, [](const Sound& S){ return S.chordWobble; }, [](Sound& S, double v){ S.chordWobble = v; S.master.wobble = v; },
    [](double v){ return v < 0.005 ? String("Off") : String((int)std::round(v * 100)) + "%"; }));
  bar(masterP("Chord bend (Dub kit)", 0, 1, 0, 0.01, [](const Sound& S){ return S.chordBend; }, [](Sound& S, double v){ S.chordBend = v; },
    [](double v){ return v < 0.005 ? String("Clean") : String((int)std::round(v * 100)) + "%"; }));
  master_.add(std::make_unique<Choice>("Ping-pong", StringArray{ "Off", "On" }, [](const Engine&, const Sound& S){ return S.master.fx.pp ? 1 : 0; },
    [](Engine&, Sound& S, int v){ S.master.fx.pp = v == 1; S.master.apply(S.now()); }), 40);
  bar(masterP("Delay out", 0, 100, 100, 1, [](const Sound& S){ return S.master.fx.dlv; }, [](Sound& S, double v){ S.master.fx.dlv = v; }, [](double v){ return String((int)v) + "%"; }));
  master_.heading("Reverb");
  static const int SZ[] = { 8, 12, 16, 22, 30, 40, 50 };
  master_.add(std::make_unique<Choice>("Size", StringArray{ "8", "12", "16", "22", "30", "40", "50" }, [](const Engine&, const Sound& S){ for (int k = 0; k < 7; k++) if ((int)S.master.fx.size == SZ[k]) return k; return 3; },
    [](Engine&, Sound&, int v){ const double z = SZ[v]; MessageManager::callAsync([z]{ App::get().setReverbSize(z); }); }), 40);
  bar(masterP("Reverb out", 0, 100, 100, 1, [](const Sound& S){ return S.master.fx.rlv; }, [](Sound& S, double v){ S.master.fx.rlv = v; }, [](double v){ return String((int)v) + "%"; }));
}
void MixPage::tick(){
  if (n_ == built_) return;
  built_ = n_; faders_.clear();
  for (int i = 0; i < n_; i++){
    Param p; p.label = App::get().view.rings.size() > (size_t)i ? App::get().view.rings[(size_t)i].name : String(i + 1); p.lo = 0; p.hi = 1.5; p.def = 1;
    p.get = [i](const Engine&, const Sound& S){ return i < (int)S.rings.size() ? S.rings[(size_t)i].vol : 0.0; };
    p.set = [i](Engine&, Sound& S, double v){ if (i < (int)S.rings.size()) S.rings[(size_t)i].vol = v; };
    auto f = std::make_unique<Fader>(p); f->tint = look::ring(i); f->caption = " "; addAndMakeVisible(*f); faders_.push_back(std::move(f));
  }
  resized();
}
void MixPage::resized(){
  auto r = getLocalBounds();
  auto fr = r.removeFromTop(jmin(220, r.getHeight() / 2)); r.removeFromTop(14);
  const int n = jmax(1, (int)faders_.size()), w = jmin(56, (fr.getWidth() - (n - 1) * 6) / n);
  for (int i = 0; i < (int)faders_.size(); i++) faders_[(size_t)i]->setBounds(fr.getX() + i * (w + 6), fr.getY() + 18, w, fr.getHeight() - 18);
  master_.setBounds(r);
}
void MixPage::paint(Graphics& g){ look::caption(g, "Levels", getLocalBounds().withHeight(14)); }

// ---------------------------------------------------------------------------------------------------------------
// what a ring is called: the names that fit most rings with one tap, its own sound's, or any other, written
static const StringArray& ringNames(){ static const StringArray N{ "Kick", "Snare", "Clap", "Hat", "Ride", "Perc", "Tom", "Bass", "Lead", "Chords", "Pad", "Keys", "Arp", "Loop", "Break", "Vox", "Noise", "FX" }; return N; }
static String nameOfSound(int ring){ const String s = String::fromUTF8(euclid::Engine::cleanName(App::get().soundName(ring).toStdString()).c_str()); return ringNames().contains(s, true) ? String() : s; }
PopupMenu ringNameMenu(int ring){
  auto& A = App::get(); const auto& N = ringNames(); PopupMenu m; if (!isPositiveAndBelow(ring, (int)A.view.rings.size())) return m;
  const String now = A.view.rings[(size_t)ring].name, snd = nameOfSound(ring); String own; bool mine = false;
  A.read([&](const Engine& E, const Sound& S){ own = App::ownName(ring, E.rings[(size_t)ring], S); mine = !E.rings[(size_t)ring].name.empty(); });
  m.addSectionHeader(now.toUpperCase()); m.addItem(1, "Write a name...");
  if (snd.isNotEmpty()) m.addItem(2, snd, true, snd == now);
  if (mine) m.addItem(3, own + ", as it was");
  m.addSeparator(); for (int k = 0; k < N.size(); k++) m.addItem(10 + k, N[k], true, N[k] == now);
  return m;
}
void ringNamed(int ring, int r){
  auto& A = App::get(); if (r < 1 || !isPositiveAndBelow(ring, (int)A.view.rings.size())) return;
  if (r == 1) askName("The ring's name", A.view.rings[(size_t)ring].name, [ring](const String& n){ App::get().renameRing(ring, n); }, euclid::Engine::NAME_LETTERS);
  else A.renameRing(ring, r == 2 ? nameOfSound(ring) : r == 3 ? String() : ringNames()[r - 10]);
}
void nameRing(Component* at, int ring){ List::show(ringNameMenu(ring), at, [ring](int r){ ringNamed(ring, r); }); }
// Song
// a name for a pattern, then f(name)
void clearOfKeyboard(AlertWindow& box){ if (const auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) box.setTopLeftPosition(box.getX(), jmin(box.getY(), roundToInt(d->safeAreaInsets.getTop()) + 8)); }
void askName(const String& title, const String& def, std::function<void(const String&)> f, int most){
  auto* aw = new AlertWindow(title, {}, MessageBoxIconType::NoIcon);   // (the title says what it's for: on its side a phone has no height for more)
  aw->addTextEditor("name", def); if (most > 0) aw->getTextEditor("name")->setInputRestrictions(most);
  aw->addButton("SAVE", 1, KeyPress(KeyPress::returnKey)); aw->addButton("CANCEL", 0, KeyPress(KeyPress::escapeKey));
  aw->enterModalState(true, ModalCallbackFunction::create([aw, f](int r){ if (r == 1) f(aw->getTextEditorContents("name")); }), true);
  clearOfKeyboard(*aw);
}
SongPage::SongPage(){
  App::get().watch(this);
  addAndMakeVisible(vp_); vp_.setViewedComponent(&body_, false); vp_.setScrollBarsShown(true, false); vp_.setScrollBarThickness(4);
  body_.owner = this;
  for (auto& n : App::get().presets()){ auto b = std::make_unique<Btn>(n.toUpperCase(), Btn::Big); b->fontSize = 26; b->onClick = [n]{ App::get().loadPreset(n); }; body_.addAndMakeVisible(*b); presets_.push_back(std::move(b)); }
  { auto b = std::make_unique<Btn>("GENERATIVE", Btn::Big); b->fontSize = 26; b->onClick = []{ App::get().loadGenerative(); }; body_.addAndMakeVisible(*b); presets_.push_back(std::move(b)); }
  body_.addAndMakeVisible(rhythms_);
  rhythms_.onClick = [this]{ PopupMenu r; auto rs = App::rhythms(); for (int i = 0; i < rs.size(); i++) r.addItem(i + 1, rs[i]);
    List::show(r, &rhythms_, [](int x){ if (x > 0) App::get().applyRhythm(x - 1); }); };
  for (int i = 0; i < App::SLOTS; i++){
    auto b = std::make_unique<Btn>(); b->fontSize = 11;
    b->onClick = [this, i]{ slotTapped(i); }; b->onHold = [this, i]{ slotHeld(i); };
    body_.addAndMakeVisible(*b); slots_.push_back(std::move(b));
  }
  for (auto* b : { &save_, &open_, &export_, &files_, &link_, &paste_, &allOut_, &allIn_, &recBtn, &songOn_, &songLoop_, &songAdd_ }) body_.addAndMakeVisible(b);
  body_.addAndMakeVisible(letters);
  songOn_.onClick = []{ auto& A = App::get(); auto sg = A.song(); sg.on = !sg.on; A.setSong(sg); };
  songLoop_.onClick = []{ auto& A = App::get(); auto sg = A.song();   // Loop -> Shuffle (random parts, for ever) -> Once
    if (sg.loop && !sg.shuffle) sg.shuffle = true; else if (sg.shuffle){ sg.shuffle = false; sg.loop = false; } else sg.loop = true;
    A.setSong(sg); };
  songAdd_.onClick = []{ auto& A = App::get(); auto sg = A.song(); if (sg.rows.size() >= 32) return;
    int p = 0; if (!sg.rows.empty()) p = sg.rows.back().p; else for (int i = 0; i < App::SLOTS; i++) if (A.slotUsed(i)){ p = i; break; }
    sg.rows.push_back({ p, sg.rows.empty() ? 4 : sg.rows.back().b, 0 }); A.setSong(sg); };
  body_.addChildComponent(share);
  save_.onClick = [this]{
    auto& A = App::get();
    if (A.curSlot >= 0){ keepIn(A.curSlot, A.patternName()); return; }
    for (int i = 0; i < App::SLOTS; i++) if (!A.slotUsed(i)){ saveAs(i); return; }
    List::say("All eight slots are used: hold one to save over it", &save_);
  };
  open_.onClick = [this]{ choose("Open a Euclid pattern", [this](const String& text, const String& name){
    if (App::get().importText(text, name)) return;
    if (JSON::parse(text).hasProperty("everything")){ openAll(text); return; }
    List::say("That file isn't a Euclid pattern", &open_); }); };
  allOut_.onClick = [this]{ const File f = App::get().everythingFile(); if (f.existsAsFile()) phone::share({ URL(f) });
    else shareBox_ = AlertWindow::showScopedAsync(MessageBoxOptions().withIconType(MessageBoxIconType::NoIcon).withTitle("Save everything").withMessage("There's no room on the phone for the file.").withButton("OK"), nullptr); };
  allIn_.onClick = [this]{ choose("Open everything", [this](const String& text, const String&){ openAll(text); }); };
  export_.onClick = []{ const File f = App::get().exportFile(); if (f != File()) phone::share({ URL(f) }); else App::get().sayNoRoom("Share file", "Nothing was shared."); };
  link_.onClick = [this]{ const String url = App::get().shareLink(); SystemClipboard::copyTextToClipboard(url);
    phone::shareText(url); };
  paste_.onClick = [this]{ const String t = SystemClipboard::getTextFromClipboard();
    if (!App::get().openLink(t)) List::say("Copy a Euclid link first (it has #s= in it)", &paste_); };
  files_.onClick = []{ showExport(nullptr); };
  share.onClick = []{ App::get().shareTake(); };
  recBtn.tint = look::red; recBtn.onClick = []{ App::get().toggleRec(); App::get().refresh(); };
}
void SongPage::choose(const String& title, std::function<void(const String&, const String&)> then){
  chooser_ = std::make_unique<FileChooser>(title, File(), "*.json");
  SafePointer<SongPage> self(this);
  chooser_->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [self, then](const FileChooser& fc){
    const URL u = fc.getURLResult(); if (u.isEmpty()) return;
    std::unique_ptr<InputStream> in(phone::open(u));
    const String text = in ? in->readEntireStreamAsString() : String();
    if (self) then(text, u.getFileName());
  });
}
void SongPage::openAll(const String& text){
  auto& A = App::get(); const auto e = A.readEverything(text); const MessageBoxOptions box = MessageBoxOptions().withIconType(MessageBoxIconType::NoIcon).withTitle("Open everything");
  auto say = [box](const String& s){ return AlertWindow::showScopedAsync(box.withMessage(s).withButton("OK"), nullptr); };
  if (!e.ok){ shareBox_ = say(e.why); return; }
  const auto here = A.hereNow();
  if (here.empty()){ shareBox_ = say(A.openEverything(e, true)); return; }   // (nothing of yours here to lose)
  const auto add = A.besides(e, here.files); String full;
  if (add.noRoom || add.noRoomSounds) full << " (No room for " << (add.noRoom ? String(add.noRoom) + (add.noRoom == 1 ? " pattern" : " patterns") : String()) << (add.noRoom && add.noRoomSounds ? " and " : "") << (add.noRoomSounds ? String(add.noRoomSounds) + (add.noRoomSounds == 1 ? " sound" : " sounds") : String()) << ".)";
  SafePointer<SongPage> self(this);
  shareBox_ = AlertWindow::showScopedAsync(box.withMessage("In the file: " + e.what() + ".\nHere: " + here.what() + ".\n\nADD puts them beside yours." + full + "\nREPLACE puts them in place of yours, and yours are gone.")
      .withButton("ADD").withButton("REPLACE").withButton("CANCEL"),
    [self, e, say](int r){ if (r != 1 && r != 2) return; const String done = App::get().openEverything(e, r == 2); if (self) Timer::callAfterDelay(50, [self, say, done]{ if (self) self->shareBox_ = say(done); }); });   // (after this box has gone)
}
void SongPage::rebuildSong(){
  auto& A = App::get(); const auto sg = A.song();
  songOn_.text = sg.on ? "SET ON" : "SET OFF"; songOn_.setActive(sg.on);
  songLoop_.text = sg.shuffle ? "SHUFFLE" : sg.loop ? "LOOP" : "ONCE"; songLoop_.repaint();
  songAdd_.setVisible(sg.rows.size() < 32);
  parts_.clear();
  for (int i = 0; i < (int)sg.rows.size(); i++){
    const auto r = sg.rows[(size_t)i]; PartRow row;
    const bool used = A.slotUsed(r.p);
    row.pat = std::make_unique<Btn>(String(i + 1) + "   " + (used ? A.slotName(r.p) : "slot " + String(r.p + 1) + " (empty)"));
    row.pat->dimmed = !used; row.pat->fontSize = 11;
    row.bars = std::make_unique<Btn>(String(r.b) + (r.b == 1 ? " BAR" : " BARS")); row.bars->fontSize = 11;
    row.key = std::make_unique<Btn>(r.k ? (r.k > 0 ? "+" : "") + String(r.k) : String("KEY")); row.key->fontSize = 11; row.key->dimmed = r.k == 0;
    row.del = std::make_unique<Btn>(juce::String(juce::CharPointer_UTF8("\xc3\x97"))); row.del->fontSize = 16;
    auto change = [i](std::function<void(euclid::SongRow&)> f){ auto& B = App::get(); auto s2 = B.song(); if (i < (int)s2.rows.size()){ f(s2.rows[(size_t)i]); B.setSong(s2); } };
    Btn* pb = row.pat.get(); Btn* bb = row.bars.get(); Btn* kb = row.key.get();
    row.pat->onClick = [pb, change]{ PopupMenu m; auto& B = App::get(); for (int k = 0; k < App::SLOTS; k++) if (B.slotUsed(k)) m.addItem(k + 1, String(k + 1) + "  " + B.slotName(k));
      if (m.getNumItems() == 0) m.addItem(-1, "Save some patterns first, then line them up here", false);
      List::show(m, pb, [change](int x){ if (x > 0) change([x](euclid::SongRow& rr){ rr.p = x - 1; }); }); };
    row.bars->onClick = [bb, change, r]{ PopupMenu m; for (int b : { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 }) m.addItem(b, String(b) + (b == 1 ? " bar" : " bars"), true, b == r.b);
      List::show(m, bb, [change](int x){ if (x > 0) change([x](euclid::SongRow& rr){ rr.b = x; }); }); };
    row.key->onClick = [kb, change, r]{ PopupMenu m; for (int k = 12; k >= -12; k--) m.addItem(k + 100, k == 0 ? String("In its own key") : (k > 0 ? "+" : "") + String(k) + " semitones", true, k == r.k);
      List::show(m, kb, [change](int x){ if (x > 0) change([x](euclid::SongRow& rr){ rr.k = x - 100; }); }); };
    row.del->onClick = [i]{ auto& B = App::get(); auto s2 = B.song(); if (i < (int)s2.rows.size()){ s2.rows.erase(s2.rows.begin() + i); B.setSong(s2); } };
    row.pat->onHold = [pb, i]{ PopupMenu m; auto& B = App::get(); const int n = (int)B.song().rows.size();
      m.addItem(1, "Move up", i > 0); m.addItem(2, "Move down", i < n - 1); m.addItem(3, "Copy it below", n < 32);
      List::show(m, pb, [i](int x){ auto& C = App::get(); auto s2 = C.song(); if (i >= (int)s2.rows.size()) return;
        if (x == 1 && i > 0) std::swap(s2.rows[(size_t)i], s2.rows[(size_t)i - 1]);
        else if (x == 2 && i + 1 < (int)s2.rows.size()) std::swap(s2.rows[(size_t)i], s2.rows[(size_t)i + 1]);
        else if (x == 3) s2.rows.insert(s2.rows.begin() + i + 1, s2.rows[(size_t)i]);
        else return;
        C.setSong(s2); }); };
    for (auto* b : { row.pat.get(), row.bars.get(), row.key.get(), row.del.get() }) body_.addAndMakeVisible(b);
    parts_.push_back(std::move(row));
  }
  int bars = 0; for (auto& r : sg.rows) bars += r.b;
  bool saved = false; for (int i = 0; i < App::SLOTS; i++) saved |= A.slotUsed(i);
  const double secs = bars * 4 * 60 / std::max(20.0, A.view.bpm); const int sc = (int)std::round(secs);
  const String dur = sc >= 60 ? String(sc / 60) + ":" + String(sc % 60).paddedLeft('0', 2) : String(sc) + " s";
  songText_ = !saved ? String("Save some patterns first, then line them up here.")
    : sg.rows.empty() ? String() : String((int)sg.rows.size()) + ((int)sg.rows.size() > 1 ? " patterns, " : " pattern, ") + String(bars) + (bars > 1 ? " bars" : " bar") + ", about " + dur
      + (sg.shuffle ? ", in a random order, for ever." : sg.loop ? ", then again." : ".");
  resized(); body_.repaint();
}
void SongPage::saveAs(int i){
  askName("Save the pattern", App::get().patternName(), [i](const String& name){ keepIn(i, name); });
}
void SongPage::keepIn(int i, const String& name){
  if (App::get().saveSlot(i, name)) return;
  const bool had = App::get().slotUsed(i); Timer::callAfterDelay(50, [had]{ App::get().sayNoRoom("Save the pattern", had ? "It isn't saved: the slot is as it was." : "It isn't saved."); });   // (after the box with the name has gone)
}
void SongPage::slotTapped(int i){
  if (App::get().slotUsed(i)) App::get().queueSlot(i); else saveAs(i);
}
void SongPage::slotHeld(int i){
  if (!App::get().slotUsed(i)){ saveAs(i); return; }
  PopupMenu m;
  m.addSectionHeader(App::get().slotName(i));
  m.addItem(1, "Save this pattern here (replaces it)");
  m.addItem(2, "Rename");
  m.addItem(3, "Clear");
  SafePointer<SongPage> self(this);
  List::show(m, slots_[(size_t)i].get(), [self, i](int r){
    auto& A = App::get();
    if (r == 1) keepIn(i, A.patternName());
    if (r == 2) askName("Rename", A.slotName(i), [i](const String& nm){ App::get().renameSlot(i, nm); });
    if (r == 3) A.clearSlot(i);
  });
}
int SongPage::layout(int w){
  int y = 0;
  capPre_ = { 0, y, w, 16 }; y += 22;
  const int n = (int)presets_.size(), cols2 = 2, pw = (w - 8) / cols2;
  for (int i = 0; i < n; i++) presets_[(size_t)i]->setBounds((i % cols2) * (pw + 8), y + (i / cols2) * 62, pw, 54);
  y += ((n + 1) / 2) * 62;
  rhythms_.setBounds(0, y, w, 44); y += 44 + 18;
  capSlots_ = { 0, y, w, 16 }; y += 22;
  const int cols = 4, sw = (w - (cols - 1) * 8) / cols;
  for (int i = 0; i < App::SLOTS; i++) slots_[(size_t)i]->setBounds((i % cols) * (sw + 8), y + (i / cols) * 58, sw, 50);
  y += 2 * 58 + 4;
  const int bw = (w - 16) / 3;
  save_.setBounds(0, y, bw, 44); open_.setBounds(bw + 8, y, bw, 44); export_.setBounds(2 * (bw + 8), y, w - 2 * (bw + 8), 44);
  y += 44 + 8;
  { const int w3 = (w - 16) / 3; files_.setBounds(0, y, w3, 44); link_.setBounds(w3 + 8, y, w3, 44); paste_.setBounds(2 * (w3 + 8), y, w - 2 * (w3 + 8), 44); }
  y += 44; linkInfo_ = {}; if (many_){ linkInfo_ = { 0, y + 4, w, 32 }; y += 36; } y += 22;
  capAll_ = { 0, y, w, 16 }; y += 22;
  allOut_.setBounds(0, y, w / 2 - 4, 44); allIn_.setBounds(w / 2 + 4, y, w - w / 2 - 4, 44);
  y += 44 + 22;
  capSong_ = { 0, y, w, 16 }; y += 22;
  songOn_.setBounds(0, y, w / 2 - 4, 44); songLoop_.setBounds(w / 2 + 4, y, w - w / 2 - 4, 44); y += 44 + 8;
  for (auto& r : parts_){
    const int dw = 44, kw = 64, bw2 = 84, pw2 = w - dw - kw - bw2 - 24;
    r.pat->setBounds(0, y, pw2, 44); r.bars->setBounds(pw2 + 8, y, bw2, 44); r.key->setBounds(pw2 + bw2 + 16, y, kw, 44); r.del->setBounds(w - dw, y, dw, 44);
    y += 44 + 6;
  }
  songAdd_.setBounds(0, y, w, 44); y += 44 + 4;
  songInfo_ = { 0, y, w, 34 }; y += 34 + 14;
  capScenes_ = { 0, y, w, 16 }; y += 22;
  letters.setBounds(0, y, w, PartStrip::H); y += PartStrip::H + 22;
  capRec_ = { 0, y, w, 16 }; y += 22;
  recBtn.setBounds(0, y, w, 48); y += 48 + 6;
  info_ = { 0, y, w, 34 }; y += 40;
  share.setBounds(0, y, w, 44); y += 44 + 8;
  return y;
}
void SongPage::resized(){
  vp_.setBounds(getLocalBounds());
  const int h = layout(getWidth()), w = getWidth() - (h > getHeight() ? 8 : 0);
  body_.setSize(w, layout(w));
}
void SongPage::Body::paint(Graphics& g){
  auto& o = *owner;
  look::caption(g, "Built in", o.capPre_);
  look::caption(g, juce::String(juce::CharPointer_UTF8("Your patterns  \xc2\xb7  tap to open, hold for more")), o.capSlots_);
  look::caption(g, juce::String(juce::CharPointer_UTF8("Parts  \xc2\xb7  + goes on with a copy, a letter plays on the next bar")), o.capScenes_);
  look::caption(g, juce::String(juce::CharPointer_UTF8("Everything  \xc2\xb7  patterns, set and sounds in one file")), o.capAll_);
  look::caption(g, "Record what you hear", o.capRec_);
  look::caption(g, juce::String(juce::CharPointer_UTF8("Set  \xc2\xb7  your patterns in turn, each for its bars, each in its key")), o.capSong_);
  g.setColour(look::dim); g.setFont(look::mono(11));
  g.drawFittedText(o.songText_, o.songInfo_, Justification::topLeft, 2);
  if (!o.linkInfo_.isEmpty()){ g.setColour(look::dim); g.setFont(look::mono(12)); g.drawFittedText("A link has the part that plays now. SHARE FILE has them all, and the song.", o.linkInfo_, Justification::topLeft, 2); }
  g.setColour(look::dim); g.setFont(look::mono(11));
  g.drawFittedText(o.recInfo_, o.info_, Justification::topLeft, 2);
}
void SongPage::tick(){
  const View& v = App::get().view; auto& A = App::get();
  if (many_ != (v.parts > 1)){ many_ = v.parts > 1; resized(); body_.repaint(); }
  for (auto& b : presets_) b->setActive(A.curSlot < 0 && b->text == v.pattern.toUpperCase());
  String sig; for (int i = 0; i < App::SLOTS; i++) sig << A.slotName(i) << "|"; sig << A.curSlot << "|" << v.pendingSlot;
  if (sig != sig_){
    sig_ = sig;
    for (int i = 0; i < App::SLOTS; i++){ auto& b = *slots_[(size_t)i]; const bool used = A.slotUsed(i);
      b.text = used ? A.slotName(i) : String("+ SAVE HERE"); b.dimmed = !used; b.style = used ? Btn::Plain : Btn::Dashed;
      b.setActive(i == A.curSlot || i == v.pendingSlot); b.sub = i == v.pendingSlot ? String("NEXT BAR") : String(); b.repaint(); }
    save_.text = A.curSlot >= 0 ? "SAVE " + String(A.curSlot + 1) : String("SAVE AS NEW"); save_.repaint();
  }
  {
    const auto sg = A.song(); String ss; ss << (int)sg.on << (int)sg.loop << (int)sg.shuffle << "|";
    for (auto& r : sg.rows) ss << r.p << "," << r.b << "," << r.k << ";";
    for (int i = 0; i < App::SLOTS; i++) ss << A.slotName(i) << "|";
    if (ss != songSig_){ songSig_ = ss; rebuildSong(); }
    for (int i = 0; i < (int)parts_.size(); i++) parts_[(size_t)i].pat->setActive(v.songOn && v.playing && v.songRow == i);
  }
  recBtn.setActive(v.rec); recBtn.text = v.rec ? "STOP RECORDING" : "RECORD";
  share.setVisible(!v.rec && A.lastRecording.existsAsFile());
  const int left = App::recLeft(v); const String info = v.rec ? "Recording " + String((int)v.recSecs) + " s" + (left >= 0 ? ", ends in " + String(left) + " s" : String()) : A.lastRecording.existsAsFile() ? (A.takeFull ? "Ended at ten minutes: " : "Last take: ") + A.lastRecording.getFileName() : String();
  if (info != recInfo_){ recInfo_ = info; body_.repaint(); }
  recBtn.repaint();
}

// ---------------------------------------------------------------------------------------------------------------
// Perform
static String routeNames(const Engine& E, const std::string& src){
  StringArray out;
  for (auto& t : E.rings) for (auto& r : t.mod.routes) if ((r.s == src || r.v == src) && r.a && !r.x){ auto n = App::destName(r.d); if (!out.contains(n)) out.add(n); }
  return out.isEmpty() ? String("nothing yet") : out.joinIntoString(" & ");
}
void XYPad::pull(const Engine& E, const Sound&){
  auto& A = App::get();
  auto label = [&](int axis, const char* src){
    String w = axis == App::XY_MAP ? String() : A.xyAxisName(axis);
    const String rt = routeNames(E, src); if (rt != "nothing yet") w = w.isEmpty() ? rt : w + " & " + rt;
    bool map = false; for (auto& t : E.rings) if (t.mode == Mode::Map && t.mp.f) map = true;
    if (map) w = w.isEmpty() ? String(src[3] == 'x' ? "Drum map across" : "Drum map up") : w + (src[3] == 'x' ? " & drum map across" : " & drum map up");
    return w.isEmpty() ? String("nothing") : w;
  };
  const String x = label(A.xyX, "xy.x"), y = label(A.xyY, "xy.y");
  auto gx = E.globals.find("xy.x"), gy = E.globals.find("xy.y");
  const float nx = gx == E.globals.end() ? 0.5f : (float)gx->second, ny = gy == E.globals.end() ? 0.5f : (float)gy->second;
  if (x != xl_ || y != yl_ || nx != x_ || ny != y_){ xl_ = x; yl_ = y; x_ = nx; y_ = ny; dirty_ = true; }
}
void XYPad::mouseDown(const MouseEvent& e){
  onTag_ = tagX_.contains(e.position) || tagY_.contains(e.position);
  if (onTag_){ pickAxis(tagY_.contains(e.position)); return; }
  App::get().gesture(); set(e.position);
}
void XYPad::pickAxis(bool isY){
  auto& A = App::get(); const int cur = isY ? A.xyY : A.xyX;
  static const std::pair<int, const char*> LOCAL[] = { { App::XY_FILTER, "Filter" }, { App::XY_TENSION, "Tension" }, { App::XY_COLOUR, "Colour" }, { App::XY_ECHO, "Echo feedback" },
    { App::XY_GROOVE, "Groove amount" }, { App::XY_SWING, "Swing" }, { App::XY_TIMBRE, "A ring's Tone" }, { App::XY_COLOR, "A ring's Shape" }, { App::XY_MAP, "Only the map and routes" } };
  PopupMenu m; m.addSectionHeader(isY ? "Y moves" : "X moves");
  for (auto& [v, l] : LOCAL) m.addItem(1000 + v, l, true, cur == v);
  PopupMenu cc; static const std::pair<int, const char*> CCS[] = { { 74, "Cutoff" }, { 71, "Reso" }, { 73, "Attack" }, { 75, "Decay" }, { 1, "Mod" }, { 7, "Volume" }, { 10, "Pan" },
    { 91, "Reverb" }, { 94, "Delay" }, { 20, "EQ Hi" }, { 21, "EQ Lo" }, { 25, "Pitch" }, { 117, "FM Amt" }, { 119, "FM Fbk" } };
  for (auto& [n, l] : CCS) cc.addItem(2000 + n, "CC " + String(n) + "  " + l, true, cur == n);
  m.addSubMenu("A MIDI CC to a ring", cc);
  PopupMenu rings; for (int i = 0; i < (int)A.view.rings.size(); i++) rings.addItem(3000 + i, A.view.rings[(size_t)i].name, true, A.xyRing == i);
  m.addSubMenu("Which ring (Tone, Shape, CC)", rings);
  SafePointer<XYPad> self(this);
  List::show(m, this, [self, isY](int r){
    if (!r || !self) return; auto& B = App::get(); int x = B.xyX, y = B.xyY, ring = B.xyRing;
    if (r >= 3000) ring = r - 3000; else { const int v = r >= 2000 ? r - 2000 : r - 1000; (isY ? y : x) = v; }
    B.setXyAxes(x, y, ring);
  }, (isY ? tagY_ : tagX_).toNearestInt());
}
void XYPad::set(Point<float> p){
  const double x = jlimit(0.0, 1.0, (double)p.x / getWidth()), y = jlimit(0.0, 1.0, 1.0 - (double)p.y / getHeight());
  x_ = (float)x; y_ = (float)y; repaint();
  App::get().xyMove(x, y);
}
void XYPad::paint(Graphics& g){
  auto r = getLocalBounds().toFloat();
  g.setColour(look::panel); g.fillRect(r);
  g.setColour(look::accent.withAlpha(0.06f));
  for (int k = 1; k < 4; k++){ g.fillRect(r.getX() + r.getWidth() * k / 4, r.getY(), 1.f, r.getHeight()); g.fillRect(r.getX(), r.getY() + r.getHeight() * k / 4, r.getWidth(), 1.f); }
  g.setColour(look::line); g.drawRect(r, 1.f);
  const float px = r.getX() + x_ * r.getWidth(), py = r.getY() + (1 - y_) * r.getHeight();
  g.setColour(look::accent.withAlpha(0.45f)); g.fillRect(r.getX(), py, r.getWidth(), 1.f); g.fillRect(px, r.getY(), 1.f, r.getHeight());
  g.setColour(look::accent.withAlpha(0.18f)); g.fillEllipse(Rectangle<float>(60, 60).withCentre({ px, py }));
  g.setColour(look::accent); g.fillEllipse(Rectangle<float>(36, 36).withCentre({ px, py }));
  auto tag = [&](const String& s, Rectangle<float> at, Justification j){
    g.setFont(look::mono(11)); const float w = jmin(at.getWidth(), look::mono(11).getStringWidthFloat(s) + 34);
    Rectangle<float> b = j == Justification::topLeft ? at.withSize(w, 36) : Rectangle<float>(at.getRight() - w, at.getBottom() - 36, w, 36);
    (j == Justification::topLeft ? tagY_ : tagX_) = b.expanded(4);
    g.setColour(look::bg); g.fillRect(b); g.setColour(look::line2); g.drawRect(b, 1.f);
    g.setColour(look::text); g.drawText(s, b.reduced(10, 0).withTrimmedRight(14), Justification::centredLeft, true);
    g.setColour(look::dim); g.drawText(juce::String(juce::CharPointer_UTF8("\xe2\x96\xbe")), b.reduced(8, 0), Justification::centredRight, false);
  };
  tag(juce::String(juce::CharPointer_UTF8("Y \xc2\xb7 ")) + yl_, r.reduced(12), Justification::topLeft);
  tag(juce::String(juce::CharPointer_UTF8("X \xc2\xb7 ")) + xl_, r.reduced(12), Justification::bottomRight);
  g.setColour(look::dim); g.setFont(look::mono(11));
  g.drawText("x " + String(x_, 2) + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 y ")) + String(y_, 2), r.reduced(12).withTrimmedTop(r.getHeight() - 40), Justification::bottomLeft);
}

int Pads::padAt(Point<int> p) const {
  const int n = (int)App::get().view.rings.size(); const int rows = (n + cols - 1) / jmax(1, cols);
  if (rows == 0) return -1;
  const int ph = jmin(84, (getHeight() - (rows - 1) * 8) / rows), pw = (getWidth() - (cols - 1) * 8) / cols;
  const int c = p.x / (pw + 8), r = p.y / (ph + 8), i = r * cols + c;
  return c < cols && i < n && p.x % (pw + 8) < pw && p.y % (ph + 8) < ph ? i : -1;
}
Rectangle<int> Pads::box(int i) const {
  const int n = (int)App::get().view.rings.size(), rows = jmax(1, (n + cols - 1) / jmax(1, cols)), ph = jmin(84, (getHeight() - (rows - 1) * 8) / rows), pw = (getWidth() - (cols - 1) * 8) / cols;
  return { (i % cols) * (pw + 8), (i / cols) * (ph + 8), pw, ph };
}
Font Pads::font(int h) const { return look::mono(h < 70 ? 13.f : 15.f, true); }
int Pads::margin() const {   // (nearer the edge, all of them, before a name needs two lines)
  const auto b = box(0); const Font f = font(b.getHeight()); for (auto& r : App::get().view.rings) if (GlyphArrangement::getStringWidth(f, r.name) > (float)(b.getWidth() - 24)) return 8; return 12;
}
static Rectangle<float> padName(Rectangle<int> b, int in){ return b.withTrimmedTop(5).withTrimmedBottom(24).reduced(in, 0).toFloat(); }   // (two lines of it: from the level's bar down to the word under it)
String Pads::line(int i) const {
  const auto& R = App::get().view.rings; const RingView& r = R[(size_t)i]; if (r.roll) return "roll"; if (r.mute) return "muted"; if (r.solo) return "solo";
  const Font f = look::mono(11); const float room = (float)(box(0).getWidth() - 2 * margin()); auto fits = [&](const String& s){ return GlyphArrangement::getStringWidth(f, s) <= room; };
  if (fits(String::repeatedString("0", 22)) && (r.m != Mode::Reply || fits(r.info))) return r.info;   // (room for the longest of them, "Order to chaos" with its hits: there it's the whole of it)
  if (r.m == Mode::Reply) return "reply";
  bool wide = true; for (auto& o : R) wide = wide && fits(String(o.hits) + " / " + String(o.n)); return String(r.hits) + (wide ? " / " : "/") + String(r.n);   // (all of them alike)
}
bool Pads::whole(int i) const {
  const auto b = box(i); const int in = margin(); const Font f = font(b.getHeight()); const String& s = App::get().view.rings[(size_t)i].name; const auto a = padName(b, in);
  if (GlyphArrangement::getStringWidth(look::mono(11), line(i)) > a.getWidth()) return false;
  if (GlyphArrangement::getStringWidth(f, s) <= a.getWidth()) return true;
  const auto N = fitName(f, s, a); return !N.cut && NameFit::LINE * (float)N.lines.size() <= a.getHeight() + 0.5f;
}
void Pads::paint(Graphics& g){
  const View& v = App::get().view; const int n = (int)v.rings.size(); const int rows = (n + cols - 1) / jmax(1, cols);
  if (!rows) return;
  const int ph = box(0).getHeight(), in = margin();
  for (int i = 0; i < n; i++){
    const RingView& r = v.rings[(size_t)i]; const Colour rc = look::ring(i); const auto b = box(i);
    g.setColour(r.hushed ? look::panel : look::card); g.fillRect(b);
    if (r.solo){ g.setColour(rc.withAlpha(0.16f)); g.fillRect(b); }
    g.setColour(r.hushed ? look::line : rc); g.drawRect(b, r.solo ? 2 : 1);
    if (!r.hushed){ g.setColour(rc); g.fillRect((float)b.getX(), (float)b.getY(), b.getWidth() * jmin(1.f, r.level * 1.4f), 4.f); }
    auto t = b.reduced(in, 8); const Font f = font(ph);
    g.setColour(r.hushed ? look::dim : look::text); g.setFont(f);
    if (GlyphArrangement::getStringWidth(f, r.name) <= (float)t.getWidth()) g.drawText(r.name, t.withTrimmedBottom(ph < 70 ? 16 : 18), Justification::bottomLeft, true); else drawName(g, r.name, padName(b, in));
    g.setColour(look::dim); g.setFont(look::mono(11));
    g.drawText(line(i), t.withTrimmedTop(t.getHeight() - 16), Justification::bottomLeft, true);
  }
}
void Pads::mouseDown(const MouseEvent& e){ down_ = padAt(e.getPosition()); held_ = false; if (down_ >= 0) startTimer(380); }
void Pads::timerCallback(){   // held: that ring rolls (the web app's pads)
  stopTimer(); if (down_ < 0) return; held_ = true; const int i = down_;
  App::get().edit([i](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.rings[(size_t)i].roll = true; }, false);
}
void Pads::mouseUp(const MouseEvent&){
  stopTimer(); const int i = down_; down_ = -1; if (i < 0) return;
  if (held_){ App::get().edit([i](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.rings[(size_t)i].roll = false; }, false); return; }
  const bool solo = soloMode;
  App::get().quiet([i, solo](std::vector<Ring>& R){ if (i >= (int)R.size()) return; auto& t = R[(size_t)i]; if (solo) t.solo = !t.solo; else t.mute = !t.mute; });
}

void ArcView::paint(Graphics& g){
  const View& v = App::get().view; auto r = getLocalBounds().toFloat().reduced(2, 4);
  auto at = [&](double p){ const double y = sh_ == "build" ? p : sh_ == "fall" ? 1 - p : std::sin(MathConstants<double>::pi * p); return Point<float>(r.getX() + (float)p * r.getWidth(), r.getBottom() - (float)y * r.getHeight()); };
  Path all; for (int i = 0; i <= 50; i++){ auto p = at(i / 50.0); if (!i) all.startNewSubPath(p); else all.lineTo(p); }
  g.setColour(look::line2); g.strokePath(all, PathStrokeType(2.f));
  if (!v.arcOn){ g.setColour(look::dim); g.setFont(look::mono(11)); g.drawText(juce::String(juce::CharPointer_UTF8("Arc off \xc2\xb7 tap to start")), getLocalBounds(), Justification::centred); return; }
  const double pos = std::fmod(v.bar / (double)jmax(1, v.arcLen), 1.0);
  Path done; for (int i = 0; i <= 50; i++){ const double p = pos * i / 50; auto q = at(p); if (!i) done.startNewSubPath(q); else done.lineTo(q); }
  g.setColour(look::accent); g.strokePath(done, PathStrokeType(2.f)); g.fillEllipse(Rectangle<float>(10, 10).withCentre(at(pos)));
}
void ArcView::mouseUp(const MouseEvent&){ App::get().edit([](Engine& E, Sound&){ E.harm.arc.on = !E.harm.arc.on; }); }

Perform::Perform(){
  App::get().watch(this);
  for (auto* c : std::initializer_list<Component*>{ &pads, &xy, &arc, &letters, &flow, &fill, &freeze, &roll, &rnd, &back }) addAndMakeVisible(c);
  // FLOW: on while held; a quick tap latches it (and a tap again lets go), as the web app's
  auto setFlow = [](bool on){ App::get().edit([on](Engine& E, Sound&){ E.flowOn = on; E.globals["flow"] = on ? 1 : 0; for (int i = 0; i < (int)E.rings.size(); i++) E.ringChanged(i); }, false); };
  flow.tint = look::blue;
  flow.onDown = [this, setFlow]{ flowT0_ = Time::getMillisecondCounterHiRes(); flowWas_ = flowLatch_; flowLatch_ = false; setFlow(true); };
  flow.onUp = [this, setFlow]{ const bool quick = Time::getMillisecondCounterHiRes() - flowT0_ < 300; flowLatch_ = quick && !flowWas_; setFlow(flowLatch_); };
  for (auto* c : std::initializer_list<Component*>{ &trBtn, &keep, &padMode }) addChildComponent(c);
  addAndMakeVisible(keep); addAndMakeVisible(padMode); addAndMakeVisible(acc);
  acc.onClick = []{ App::get().edit([](Engine& E, Sound&){ E.resetAccumulators(); }, false); };   // every accumulating step from its own note again
  trBtn.tint = look::cyan; trBtn.onClick = []{ App::get().resetTranspose(); };
  keep.onClick = []{ auto& A = App::get(); A.keepRun(!A.view.runKept); };
  padMode.onClick = [this]{ pads.soloMode = !pads.soloMode; padMode.text = pads.soloMode ? "PADS SOLO" : "PADS MUTE"; padMode.setActive(pads.soloMode);
    if (!pads.soloMode) App::get().quiet([](std::vector<Ring>& R){ for (auto& t : R) t.solo = false; }); };
  for (int i = 0; i < 8; i++){
    slot[(size_t)i] = std::make_unique<Btn>(String(i + 1)); slot[(size_t)i]->fontSize = 13;
    slot[(size_t)i]->onClick = [i]{ App::get().queueSlot(i); };
    addAndMakeVisible(*slot[(size_t)i]);
  }
  fill.onDown = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = true; }, false); };
  fill.onUp = []{ App::get().edit([](Engine& E, Sound&){ E.fillAll = false; }, false); };
  freeze.tint = look::cyan; freeze.onClick = []{ App::get().edit([](Engine& E, Sound&){ E.frozen = !E.frozen; }, false); };
  // ROLL: hold and every ring rolls; a quick tap changes the rate (1/8, 1/16, 1/16T, 1/32)
  roll.onDown = [this]{ rollT0_ = Time::getMillisecondCounter(); App::get().edit([](Engine& E, Sound&){ for (auto& t : E.rings) t.roll = true; }, false); };
  roll.onUp = [this]{ App::get().edit([](Engine& E, Sound&){ for (auto& t : E.rings) t.roll = false; }, false);
    if (Time::getMillisecondCounter() - rollT0_ < 250){ auto& A = App::get(); A.setRollRate((A.view.rollRate + 1) % 4); } };
  roll.onHold = []{};
  rnd.onClick = []{ App::get().randomize(); };
  back.onClick = []{ App::get().randomBack(); };
  for (int k = 0; k < 4; k++){ m[(size_t)k] = std::make_unique<Fader>(globalP("M" + String(k + 1), "m" + std::to_string(k + 1))); m[(size_t)k]->caption = " "; addAndMakeVisible(*m[(size_t)k]); }
  dj = std::make_unique<ValueBar>(masterP("DJ", -100, 100, 0, 1, [](const Sound& S){ return S.master.dj; }, [](Sound& S, double v){ S.master.dj = v; },
    [](double v){ if (v < -1) return "LP " + String(20000 * std::pow(200.0 / 20000, -v / 100) / 1000, 1) + "k"; if (v > 1) return "HP " + String((int)(20 * std::pow(4000.0 / 20, v / 100))); return String("Open"); }));
  dj->tint = look::cyan; addAndMakeVisible(*dj);
}
void Perform::pull(const Engine& E, const Sound&){
  for (int k = 0; k < 4; k++){ const String w = routeNames(E, "m" + std::to_string(k + 1)); if (w != mWhat_[(size_t)k]){ mWhat_[(size_t)k] = w; m[(size_t)k]->caption = w; m[(size_t)k]->repaint(); } }
}
void Perform::tick(){
  const View& v = App::get().view;
  flow.setActive(v.flow); fill.setActive(v.fill); freeze.setActive(v.frozen);
  static const char* RR[] = { "1/8", "1/16", "1/16T", "1/32" };
  roll.text = "ROLL " + String(RR[jlimit(0, 3, v.rollRate)]); roll.sub = phone ? String() : String("tap: rate");
  back.dimmed = v.randomDepth == 0; back.text = v.randomDepth ? "BACK " + String(v.randomDepth) : String("BACK");
  trBtn.setVisible(v.transpose != 0);
  if (v.transpose) trBtn.text = "TRANSPOSE " + String(v.transpose > 0 ? "+" : "") + String(v.transpose) + "  x";
  keep.setActive(v.runKept); keep.text = v.runKept ? "RUN LOCKED" : "LOCK RUN"; keep.dimmed = !v.runKept && v.runSeed == 0;
  String sig; auto& A = App::get(); for (int i = 0; i < 8; i++) sig << (A.slotUsed(i) ? "1" : "0"); sig << v.curSlot << "|" << v.pendingSlot;
  if (sig != slotSig_){ slotSig_ = sig;
    for (int i = 0; i < 8; i++){ auto& b = *slot[(size_t)i]; b.dimmed = !A.slotUsed(i); b.setActive(i == v.curSlot || i == v.pendingSlot); b.sub = i == v.pendingSlot ? String("next") : String(); b.repaint(); } }
}
static int keyWidth(const char* word){ return 14 + roundToInt(GlyphArrangement::getStringWidth(look::mono(12, true), word)); }
bool Perform::twoRows(int width){ return width - 24 < keyWidth("ACCUMULATE") + 3 * (8 + keyWidth("RUN LOCKED")); }
void Perform::resized(){
  auto r = getLocalBounds();
  if (!phone){
    r.reduce(20, 16);
    auto left = r.removeFromLeft(250); r.removeFromLeft(16);
    auto right = r.removeFromRight(250); r.removeFromRight(16);
    { auto top = left.removeFromTop(36); padMode.setBounds(top); left.removeFromTop(8);
      auto sr = left.removeFromBottom(40); left.removeFromBottom(8); const int sw = (sr.getWidth() - 3 * 6) / 4;
      auto sr2 = left.removeFromBottom(40); left.removeFromBottom(8);
      for (int i = 0; i < 8; i++){ auto row2 = i < 4 ? sr2 : sr; slot[(size_t)i]->setBounds(row2.getX() + (i % 4) * (sw + 6), row2.getY(), sw, 40); } }
    pads.cols = 2; pads.setBounds(left);
    auto row = r.removeFromBottom(56); r.removeFromBottom(8); letters.setBounds(r.removeFromBottom(PartStrip::H)); r.removeFromBottom(10);
    xy.setBounds(r);
    const int w = (row.getWidth() - 24) / 4; int x = row.getX();
    for (auto* b : { &flow, &fill, &freeze, &roll }){ b->setBounds(x, row.getY(), w, 56); x += w + 8; }
    capM_ = right.removeFromTop(16); right.removeFromTop(8);
    auto mr = right.removeFromTop(230); const int mw = (right.getWidth() - 24) / 4;
    for (int k = 0; k < 4; k++) m[(size_t)k]->setBounds(mr.getX() + k * (mw + 8), mr.getY(), mw, mr.getHeight());
    right.removeFromTop(14); capDj_ = right.removeFromTop(16); right.removeFromTop(6); dj->setBounds(right.removeFromTop(44));
    right.removeFromTop(14); capArc_ = right.removeFromTop(16); right.removeFromTop(6); arc.setBounds(right.removeFromTop(54)); arc.setVisible(true);
    auto br = right.removeFromBottom(48); rnd.setBounds(br.removeFromLeft(br.getWidth() / 2 - 4)); back.setBounds(br.withTrimmedLeft(8));
    right.removeFromBottom(8); { auto kr = right.removeFromBottom(40); keep.setBounds(kr.removeFromLeft(kr.getWidth() / 2 - 4)); acc.setBounds(kr.withTrimmedLeft(8)); }
    rnd.setVisible(true); back.setVisible(true);
    trBtn.setBounds(xy.getBounds().removeFromTop(36).removeFromRight(200).translated(-12, 52)); acc.text = "RESET ACCUMULATE";
  } else {
    r.reduce(12, 10);
    const int n = jmax(1, (int)App::get().view.rings.size()); pads.cols = jmin(4, n);
    const int rows = (n + pads.cols - 1) / pads.cols;
    pads.setBounds(r.removeFromTop(rows * 58 + (rows - 1) * 8)); r.removeFromTop(8);
    { auto sr = r.removeFromTop(36); const int sw = (sr.getWidth() - 7 * 6) / 8;
      for (int i = 0; i < 8; i++) slot[(size_t)i]->setBounds(sr.getX() + i * (sw + 6), sr.getY(), sw, 36); }
    r.removeFromTop(8); padMode.setVisible(false);
    capDj_ = {}; capArc_ = {};
    dj->setBounds(r.removeFromBottom(44)); r.removeFromBottom(10);
    auto mr = r.removeFromBottom(150); r.removeFromBottom(10); capM_ = {};
    const int mw = (mr.getWidth() - 24) / 4;
    for (int k = 0; k < 4; k++) m[(size_t)k]->setBounds(mr.getX() + k * (mw + 8), mr.getY(), mw, mr.getHeight());
    auto b2 = r.removeFromBottom(48); r.removeFromBottom(8); letters.setBounds(r.removeFromBottom(PartStrip::H)); r.removeFromBottom(10);
    const int w = (b2.getWidth() - 24) / 4;
    { int x = b2.getX(); for (auto* b : { &flow, &fill, &freeze, &roll }){ b->setBounds(x, b2.getY(), w, 48); x += w + 8; } }
    auto place = [](Rectangle<int> q, std::initializer_list<Btn*> k){ const int n = (int)k.size(), w = (q.getWidth() - 8 * (n - 1)) / n; int x = q.getX(); for (auto* b : k){ b->setBounds(x, q.getY(), w, q.getHeight()); x += w + 8; } };
    auto b3 = r.removeFromBottom(44); r.removeFromBottom(8); acc.text = "RESET\nACCUMULATE";
    if (twoRows(getWidth())){ place(b3, { &keep, &acc }); if (acc.getWidth() >= keyWidth("RESET ACCUMULATE")) acc.text = "RESET ACCUMULATE"; place(r.removeFromBottom(44), { &rnd, &back }); r.removeFromBottom(8); }
    else { acc.setBounds(b3.removeFromRight(jmax((b3.getWidth() - 24) / 4, keyWidth("ACCUMULATE")))); b3.removeFromRight(8); place(b3, { &rnd, &back, &keep }); }   // (the longest word of the four, whole)
    rnd.setVisible(true); back.setVisible(true);
    xy.setBounds(r);
    trBtn.setBounds(r.getRight() - 190, r.getY() + 52, 178, 36);
    arc.setVisible(false);
  }
}
void Perform::paint(Graphics& g){
  if (!capM_.isEmpty()) look::caption(g, "Macros", capM_);
  if (!capDj_.isEmpty()) look::caption(g, "DJ filter", capDj_);
  if (!capArc_.isEmpty()) look::caption(g, juce::String(juce::CharPointer_UTF8("Arc \xc2\xb7 ")) + String(App::get().view.arcLen) + " bars", capArc_);
}

// ---------------------------------------------------------------------------------------------------------------
// MIDI settings
MidiPage::MidiPage(){
  for (auto* c : std::initializer_list<Component*>{ &mode_, &sound_, &follow_, &pair_, &refresh_ }) addAndMakeVisible(c);
 #if EUCLID_LINK
  addAndMakeVisible(link_); link_.current = App::get().linkOn ? 1 : 0;
  link_.onChange = [](int i){ App::get().setLink(i == 1); App::get().saveSettings(); };
 #endif
  for (auto* c : std::initializer_list<Component*>{ &keys_, &keyCh_, &recKeys_ }) addAndMakeVisible(c);
  keys_.current = App::get().keyMode; keys_.onChange = [](int i){ App::get().keyMode = i; if (i != 1) App::get().setRecKeys(false); App::get().saveSettings(); };
  keyCh_.text = App::get().midi.keyChannel ? "CHANNEL " + String(App::get().midi.keyChannel) : String("ANY CHANNEL");
  keyCh_.onClick = [this]{ PopupMenu m; m.addItem(100, "Any channel", true, App::get().midi.keyChannel == 0); for (int c = 1; c <= 16; c++) m.addItem(c, "Channel " + String(c), true, App::get().midi.keyChannel == c);
    SafePointer<MidiPage> self(this);
    List::show(m, &keyCh_, [self](int r){ if (r <= 0 || !self) return; App::get().midi.keyChannel = r == 100 ? 0 : r; App::get().saveSettings();
      self->keyCh_.text = r == 100 ? String("ANY CHANNEL") : "CHANNEL " + String(r); self->keyCh_.repaint(); }); };
  recKeys_.tint = look::red; recKeys_.setActive(App::get().recKeys);
  recKeys_.onClick = [this]{ App::get().setRecKeys(!App::get().recKeys); recKeys_.setActive(App::get().recKeys); keys_.current = App::get().keyMode; keys_.repaint(); };
  auto& M = App::get().midi;
  mode_.current = M.mode; sound_.current = M.phoneSound ? 0 : 1; follow_.current = M.followClock ? 1 : 0;
  mode_.onChange = [](int i){ App::get().midi.mode = i; App::get().saveSettings(); };
  sound_.onChange = [](int i){ App::get().midi.phoneSound = i == 0; App::get().saveSettings(); };
  follow_.onChange = [this](int i){ auto& M2 = App::get().midi; M2.followClock = i == 1;
    if (i == 1 && M2.mode == MidiOut::NotesClock){ M2.mode = MidiOut::Notes; mode_.current = 1; mode_.repaint(); }   // two clocks would fight
    App::get().saveSettings(); again(); };
  addAndMakeVisible(latTest_);
  latTest_.onClick = [this]{
    SafePointer<MidiPage> self(this);
    latTest_.text = "LISTENING..."; latTest_.setActive(true); latTest_.repaint(); latInfo_ = "Put the phone right next to the device; it plays the first ring's channel."; repaint();
    App::get().latencyTest([self](const String& msg){ if (!self) return; self->latInfo_ = msg; self->latTest_.text = "TEST AGAIN WITH THE MIC"; self->latTest_.setActive(false); self->repaint(); });
  };
  pair_.onClick = [this]{
    SafePointer<MidiPage> self(this);
    RuntimePermissions::request(RuntimePermissions::bluetoothMidi, [self](bool ok){
      if (ok && BluetoothMidiDevicePairingDialogue::isAvailable()) BluetoothMidiDevicePairingDialogue::open({}, nullptr);
      if (!self) return;
      if (!ok) List::say(phone::blocked(true), &self->pair_);   // (said no before: Android doesn't ask again, and the key would seem dead)
      self->rebuild();
    });
  };
  refresh_.onClick = [this]{ App::get().midi.reconnect(); rebuild(); };
  rebuild(); startTimer(1500);
}
void MidiPage::timerCallback(){
 #if EUCLID_LINK
  const int p = App::get().linkOn ? App::get().link.peers() : -1; if (p != peers_){ peers_ = p; repaint(capLink_); }
 #endif
  String s; for (auto& d : MidiOutput::getAvailableDevices()) s << d.identifier << ";"; for (auto& d : MidiInput::getAvailableDevices()) s << d.identifier << ";";
  if (s != sig_) rebuild();
}
void MidiPage::rebuild(){
  outs_.clear(); ins_.clear(); sig_ = {};
  outInfo_ = MidiOutput::getAvailableDevices(); inInfo_ = MidiInput::getAvailableDevices();
  for (auto& d : outInfo_) sig_ << d.identifier << ";"; for (auto& d : inInfo_) sig_ << d.identifier << ";";
  auto& M = App::get().midi;
  for (auto& d : outInfo_){
    auto b = std::make_unique<Btn>(d.name); b->setActive(M.isOutputOn(d.identifier));
    b->onClick = [this, d, raw = b.get()]{ auto& M2 = App::get().midi; const bool on = !M2.isOutputOn(d.identifier); M2.setOutput(d, on); raw->setActive(M2.isOutputOn(d.identifier));
      if (on && M2.mode == MidiOut::Off){ M2.mode = MidiOut::Notes; mode_.current = 1; mode_.repaint(); } App::get().saveSettings(); };
    addAndMakeVisible(*b); outs_.push_back(std::move(b));
  }
  for (auto& d : inInfo_){
    auto b = std::make_unique<Btn>(d.name); b->setActive(M.isInputOn(d.identifier));
    b->onClick = [d, raw = b.get()]{ auto& M2 = App::get().midi; M2.setInput(d, !M2.isInputOn(d.identifier)); raw->setActive(M2.isInputOn(d.identifier)); App::get().saveSettings(); };
    addAndMakeVisible(*b); ins_.push_back(std::move(b));
  }
  again();
}
void MidiPage::resized(){ lay(getWidth()); }
void MidiPage::fit(int w, int room){ room_ = room; setSize(w, jmax(room, lay(w))); }
void MidiPage::again(){ if (room_ > 0) fit(getWidth(), room_); resized(); repaint(); }
int MidiPage::lay(int w){
  auto r = Rectangle<int>(0, 0, w, 100000).reduced(16);
  capOut_ = r.removeFromTop(18); r.removeFromTop(4);
  for (auto& b : outs_){ b->setBounds(r.removeFromTop(40)); r.removeFromTop(6); }
  if (outs_.empty()) r.removeFromTop(30);
  capIn_ = r.removeFromTop(18); r.removeFromTop(4);
  for (auto& b : ins_){ b->setBounds(r.removeFromTop(40)); r.removeFromTop(6); }
  if (ins_.empty()) r.removeFromTop(30);
  auto br = r.removeFromTop(40); pair_.setBounds(br.removeFromLeft(br.getWidth() / 2 - 4)); refresh_.setBounds(br.withTrimmedLeft(8)); r.removeFromTop(14);
  capOpt_ = r.removeFromTop(18); r.removeFromTop(4);
  mode_.setBounds(r.removeFromTop(38)); r.removeFromTop(8);
  sound_.setBounds(r.removeFromTop(38)); r.removeFromTop(8);
  follow_.setBounds(r.removeFromTop(38)); r.removeFromTop(8);
  clockOff_ = App::get().midi.followClock ? r.removeFromTop(40) : Rectangle<int>(); if (!clockOff_.isEmpty()) r.removeFromTop(8);
  offset_ = r.removeFromTop(40); r.removeFromTop(8);
  latTest_.setBounds(r.removeFromTop(40)); r.removeFromTop(4);
  latInfoR_ = r.removeFromTop(34); r.removeFromTop(10);
 #if EUCLID_LINK
  capLink_ = r.removeFromTop(18); r.removeFromTop(4);
  link_.setBounds(r.removeFromTop(38)); r.removeFromTop(14);
 #endif
  capKeys_ = r.removeFromTop(18); r.removeFromTop(4);
  keys_.setBounds(r.removeFromTop(38)); r.removeFromTop(8);
  auto kr = r.removeFromTop(40); keyCh_.setBounds(kr.removeFromLeft(kr.getWidth() / 2 - 4)); recKeys_.setBounds(kr.withTrimmedLeft(8));
  return r.getY() + 16;
}
void MidiPage::paint(Graphics& g){
  g.fillAll(look::panel);
  look::caption(g, juce::String(juce::CharPointer_UTF8("A keyboard  \xc2\xb7  plays and records the selected ring, or transposes")), capKeys_);
  look::caption(g, "Send to", capOut_); look::caption(g, "Listen to", capIn_); look::caption(g, "MIDI", capOpt_);
 #if EUCLID_LINK
  look::caption(g, peers_ < 0 ? String("Sync over Wi-Fi") : juce::String(juce::CharPointer_UTF8("Ableton Link  \xc2\xb7  ")) + String(peers_) + (peers_ == 1 ? " app" : " apps") + " linked", capLink_);
 #endif
  g.setColour(look::dim); g.setFont(look::mono(11));
  if (outs_.empty()) g.drawText("No MIDI outputs. Plug one in, or pair it here.", capOut_.translated(0, 22).withHeight(24), Justification::centredLeft, true);
  if (ins_.empty()) g.drawText("No MIDI inputs.", capIn_.translated(0, 22).withHeight(24), Justification::centredLeft, true);
  // MIDI timing: how much earlier MIDI goes out than the phone plays (the device's own delay), -100..250 ms
  const double lat = App::get().midi.latencyMs;
  auto r = offset_.toFloat();
  g.setColour(look::card); g.fillRect(r); g.setColour(look::line); g.drawRect(r, 1.f);
  const float z = r.getX() + r.getWidth() * (100.f / 350.f), x = r.getX() + (float)((lat + 100) / 350.0) * r.getWidth();
  g.setColour(look::accent.withAlpha(0.25f)); g.fillRect(Rectangle<float>(jmin(z, x), r.getY() + 1, std::abs(x - z), r.getHeight() - 2));
  g.setColour(look::text2); g.drawText("MIDI timing (drag)", offset_.reduced(10, 0), Justification::centredLeft);
  g.setColour(look::text); g.drawText(std::abs(lat) < 0.5 ? String("in time") : String((int)std::round(std::abs(lat))) + (lat > 0 ? " ms early" : " ms late"), offset_.reduced(10, 0), Justification::centredRight);
  g.setColour(look::dim); g.setFont(look::mono(11));
  g.drawFittedText(latInfo_, latInfoR_, Justification::topLeft, 2);
  if (App::get().midi.followClock){
    const double co = App::get().midi.clockOffsetMs; auto c = clockOff_.toFloat();
    g.setColour(look::card); g.fillRect(c); g.setColour(look::line); g.drawRect(c, 1.f);
    const float cz = c.getCentreX(), cx = c.getCentreX() + (float)(co / 200.0) * c.getWidth();
    g.setColour(look::accent.withAlpha(0.25f)); g.fillRect(Rectangle<float>(jmin(cz, cx), c.getY() + 1, std::abs(cx - cz), c.getHeight() - 2));
    g.setColour(look::text2); g.setFont(look::mono(13)); g.drawText("Clock offset (drag)", clockOff_.reduced(10, 0), Justification::centredLeft);
    g.setColour(look::text); g.drawText((co > 0 ? "+" : "") + String((int)std::round(co)) + " ms", clockOff_.reduced(10, 0), Justification::centredRight);
  }
}
void MidiPage::mouseDown(const MouseEvent& e){
  drag_ = offset_.contains(e.getPosition()) ? 1 : clockOff_.contains(e.getPosition()) && App::get().midi.followClock ? 2 : 0;
  off0_ = drag_ == 1 ? App::get().midi.latencyMs.load() : App::get().midi.clockOffsetMs.load(); ours_ = false;
}
void MidiPage::mouseDrag(const MouseEvent& e){
  if (drag_ && !ours_){   // sideways: the value. Up or down: the page scrolls
    const int dx = std::abs(e.getDistanceFromDragStartX()), dy = std::abs(e.getDistanceFromDragStartY()); if (jmax(dx, dy) < 6) return;
    if (dy > dx){ drag_ = 0; return; } ours_ = true;
  }
  if (drag_ == 1){ App::get().midi.latencyMs = jlimit(-100.0, 250.0, std::round(off0_ + e.getDistanceFromDragStartX() / (double)offset_.getWidth() * 350)); repaint(offset_); }
  else if (drag_ == 2){ App::get().midi.clockOffsetMs = jlimit(-100.0, 100.0, 2 * std::round((off0_ + e.getDistanceFromDragStartX() / (double)clockOff_.getWidth() * 200) / 2)); repaint(clockOff_); }
  else return;
  App::get().saveSettings();
}
namespace {
struct MidiScroll : public Component {
  MidiScroll(){ addAndMakeVisible(view_); view_.setViewedComponent(&page_, false); view_.setScrollBarsShown(true, false); view_.setScrollBarThickness(6); }
  void resized() override { view_.setBounds(getLocalBounds()); page_.fit(getWidth(), getHeight()); }
  void paint(Graphics& g) override { g.fillAll(look::panel); }
  MidiPage page_; Viewport view_;
};
}  // namespace
std::unique_ptr<Component> makeMidi(){ return std::make_unique<MidiScroll>(); }
void showMidi(Component* over){
  auto* p = makeMidi().release(); p->setSize(jmin(420, over->getWidth() - 20), jmin(860, over->getHeight() - 40));
  DialogWindow::LaunchOptions o; o.content.setOwned(p); o.dialogTitle = "MIDI"; o.dialogBackgroundColour = look::panel;
  o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = false; o.resizable = false; o.componentToCentreAround = over;
  o.launchAsync();
}

// ---------------------------------------------------------------------------------------------------------------
// Step editor
static void toGrid(Engine& E, int i){ if (E.rings[(size_t)i].mode != Mode::Grid) E.freezeToGrid(i); }   // the web app's freezeToGrid
void StepEditor::open(int ring, int step, Component* near){
  auto* ed = new StepEditor(ring, step);
  auto* top = near ? near->getTopLevelComponent() : nullptr;
  ed->setSize(jmin(440, top ? top->getWidth() - 16 : 440), jmin(760, top ? top->getHeight() - 60 : 760));
  DialogWindow::LaunchOptions o; o.content.setOwned(ed); o.dialogTitle = "Step"; o.dialogBackgroundColour = look::panel;
  o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = false; o.resizable = false; o.componentToCentreAround = top;
  o.launchAsync();
}
StepEditor::StepEditor(int ring, int step) : i_(ring), j_(step){
  App::get().watch(this); addAndMakeVisible(col);
  const int i = ring, j = step;
  auto cellP = [i, j](String label, double lo, double hi, double def, double st, std::function<double(const Cell&)> g, std::function<void(Cell&, double)> s2, std::function<String(double)> fmt = {}, bool turnOn = true){
    Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = st; p.fmt = std::move(fmt);
    p.get = [i, j, g](const Engine& E, const Sound&){ return i < (int)E.rings.size() ? g(E.rings[(size_t)i].cells[(size_t)j]) : 0.0; };
    p.set = [i, j, s2, turnOn](Engine& E, Sound&, double v){ if (i >= (int)E.rings.size()) return; if (turnOn) toGrid(E, i); Cell& c = E.rings[(size_t)i].cells[(size_t)j]; s2(c, v); if (turnOn) c.on = true; E.ringChanged(i); };
    return std::make_unique<ValueBar>(p);
  };
  auto cellC = [i, j](String label, StringArray o, std::function<int(const Cell&)> g, std::function<void(Cell&, int)> s2, bool turnOn = true){
    return std::make_unique<Choice>(std::move(label), std::move(o), [i, j, g](const Engine& E, const Sound&){ return i < (int)E.rings.size() ? g(E.rings[(size_t)i].cells[(size_t)j]) : 0; },
      [i, j, s2, turnOn](Engine& E, Sound&, int v){ if (i >= (int)E.rings.size()) return; if (turnOn) toGrid(E, i); Cell& c = E.rings[(size_t)i].cells[(size_t)j]; s2(c, v); if (turnOn) c.on = true; E.ringChanged(i); });
  };
  auto offPct = [](double v){ return v < 0 ? String("Off") : String((int)v) + "%"; };
  col.add(std::make_unique<Choice>("Step", StringArray{ "Off", "On" }, [i, j](const Engine& E, const Sound&){   // what plays, whatever kind of ring
      if (i >= (int)E.rings.size()) return 0; const Ring& t = E.rings[(size_t)i];
      if (t.mode == Mode::Euclid) return j < (int)t.pat.size() && t.pat[(size_t)j] ? 1 : 0;
      if (t.mode == Mode::Grid) return t.cells[(size_t)j].on ? 1 : 0;
      return j < (int)t.sq.size() && t.sq[(size_t)j].on ? 1 : 0; },
    [i, j](Engine& E, Sound&, int v){ if (i >= (int)E.rings.size()) return; toGrid(E, i); E.rings[(size_t)i].cells[(size_t)j].on = v == 1; E.ringChanged(i); }), 40);
  col.add(cellP("Velocity", 1, 127, 100, 1, [](const Cell& c){ return c.vel; }, [](Cell& c, double v){ c.vel = (int)v; }), 44);
  col.add(cellP("Chance", 0, 1, 1, 0.05, [](const Cell& c){ return c.prob; }, [](Cell& c, double v){ c.prob = v; }, pct), 44);
  static const char* CD[] = { "", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1:8", "8:8", "fst", "!fst", "pre", "!pre", "nei", "!nei" };
  col.add(cellC("Condition", StringArray{ "Always", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1:8", "8:8", "First", "Not first", "Pre", "Not pre", "Nei", "Not nei" },
    [](const Cell& c){ for (int k = 0; k < 18; k++) if (c.cd == CD[k]) return k; return 0; }, [](Cell& c, int v){ c.cd = CD[v]; }), 40);
  col.add(cellC("Flow", StringArray{ "Always", "In Flow", "Not Flow" }, [](const Cell& c){ return c.fl; }, [](Cell& c, int v){ c.fl = v; }), 40);
  static const double GT[] = { 0, 0.25, 0.5, 1, 2, 4, 8, 16, -1 };
  col.add(cellC("Gate", StringArray{ "Auto", "1/4", "1/2", "1", "2", "4", "8", "16", "Tie" }, [](const Cell& c){ for (int k = 0; k < 9; k++) if (c.gt == GT[k]) return k; return 0; },
    [](Cell& c, int v){ c.gt = GT[v]; }), 40);
  col.heading("Repeat");
  static const int RAT[] = { 1, 2, 3, 4, 6, 8 };
  col.add(cellC("Repeats", StringArray{ "1", "2", "3", "4", "6", "8" }, [](const Cell& c){ for (int k = 0; k < 6; k++) if (c.rat == RAT[k]) return k; return 0; },
    [](Cell& c, int v){ c.rat = RAT[v]; if (c.rat < 2){ c.rw = 1; c.rv = 0; c.ra = 0; } }), 40);
  col.add(cellC("Over steps", StringArray{ "1", "2", "3", "4" }, [](const Cell& c){ return c.rw - 1; }, [](Cell& c, int v){ c.rw = v + 1; }, false), 40);
  col.add(cellC("Timing", StringArray{ "Even", "Faster", "Slower" }, [](const Cell& c){ return c.ra == 1 ? 1 : c.ra == -1 ? 2 : 0; }, [](Cell& c, int v){ c.ra = v == 1 ? 1 : v == 2 ? -1 : 0; }, false), 40);
  col.add(cellC("Ramp", StringArray{ "Flat", "Fade in", "Fade out" }, [](const Cell& c){ return c.rv == 1 ? 1 : c.rv == -1 ? 2 : 0; }, [](Cell& c, int v){ c.rv = v == 1 ? 1 : v == 2 ? -1 : 0; }, false), 40);
  col.heading("Pitch");
  col.add(cellP("Note (scale step)", 0, euclid::DEG_MAX, 0, 1, [](const Cell& c){ return c.deg; }, [](Cell& c, double v){ c.deg = (int)v; c.xs.erase(std::remove(c.xs.begin(), c.xs.end(), c.deg), c.xs.end()); }), 44);
  col.add(cellC("Chord", StringArray{ "Off", "Triad", "7th", "Sus" }, [](const Cell& c){ return c.chd; }, [](Cell& c, int v){ c.chd = v; }), 40);
  col.add(cellP("Accumulate", -7, 7, 0, 1, [](const Cell& c){ return c.acc; }, [](Cell& c, double v){ c.acc = (int)v; }, [](double v){ return (v > 0 ? "+" : "") + String((int)v); }), 44);
  col.heading("Locks");
  col.add(cellP("CC lock", -1, 127, -1, 1, [](const Cell& c){ return c.lock; }, [](Cell& c, double v){ c.lock = (int)v; }, [](double v){ return v < 0 ? String("Off") : String((int)v); }, false), 44);
  col.add(cellP("Lane A", -1, 100, -1, 1, [](const Cell& c){ return c.ma < 0 ? -1.0 : jlimit(0.0, 100.0, std::round(c.ma * 100)); }, [](Cell& c, double v){ c.ma = v < 0 ? -1 : v / 100; }, offPct, false), 44);
  col.add(cellP("Lane B", -1, 100, -1, 1, [](const Cell& c){ return c.mb < 0 ? -1.0 : jlimit(0.0, 100.0, std::round(c.mb * 100)); }, [](Cell& c, double v){ c.mb = v < 0 ? -1 : v / 100; }, offPct, false), 44);
  bool syn = false; App::get().read([&](const Engine&, const Sound& S){ syn = i < (int)S.rings.size() && S.rings[(size_t)i].hasSyn; });
  if (syn){
    static const char* PL[5] = { "Tone", "Shape", "Body", "Decay", "Model" };
    for (int k = 0; k < 5; k++)
      col.add(cellP(PL[k], -1, 100, -1, 1, [k](const Cell& c){ return c.pl[(size_t)k] < 0 ? -1.0 : jlimit(0.0, 100.0, std::round(c.pl[(size_t)k] * 100)); },
        [k](Cell& c, double v){ c.pl[(size_t)k] = v < 0 ? -1 : v / 100; }, offPct, false), 44);
  }
}
void StepEditor::paint(Graphics& g){
  g.fillAll(look::panel);
  const View& v = App::get().view;
  if (i_ >= (int)v.rings.size()) return;
  auto r = getLocalBounds().reduced(14, 8).withHeight(32);
  g.setColour(look::ring(i_)); g.fillRect(r.removeFromLeft(4)); r.removeFromLeft(10);
  g.setColour(look::text); g.setFont(look::words(14, true)); g.drawText(v.rings[(size_t)i_].name + juce::String(juce::CharPointer_UTF8("  \xc2\xb7  step ")) + String(j_ + 1), r.removeFromTop(18), Justification::centredLeft);
  g.setColour(look::dim); g.setFont(look::mono(9.5f)); g.drawText("double-tap a value: back to default", r, Justification::centredLeft, true);
}

// ---------------------------------------------------------------------------------------------------------------
// Mod sources
void ModSources::open(int ring, Component* near){
  auto* m = new ModSources(ring); auto* top = near ? near->getTopLevelComponent() : nullptr;
  m->setSize(jmin(440, top ? top->getWidth() - 16 : 440), jmin(760, top ? top->getHeight() - 60 : 760));
  DialogWindow::LaunchOptions o; o.content.setOwned(m); o.dialogTitle = App::get().view.rings.size() > (size_t)ring ? App::get().view.rings[(size_t)ring].name + " modulation" : String("Modulation");
  o.dialogBackgroundColour = look::panel; o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = false; o.resizable = false; o.componentToCentreAround = top;
  o.launchAsync();
}
ModSources::ModSources(int i){
  addAndMakeVisible(col);
  auto mp = [i](String label, double lo, double hi, double def, double st, std::function<double(const euclid::ModState&)> g, std::function<void(euclid::ModState&, double)> s2, std::function<String(double)> fmt = {}){
    Param p; p.label = std::move(label); p.lo = lo; p.hi = hi; p.def = def; p.step = st; p.fmt = std::move(fmt);
    p.get = [i, g](const Engine& E, const Sound&){ return i < (int)E.rings.size() ? g(E.rings[(size_t)i].mod) : 0.0; };
    p.set = [i, s2](Engine& E, Sound&, double v){ if (i < (int)E.rings.size()) s2(E.rings[(size_t)i].mod, v); };
    return std::make_unique<ValueBar>(p);
  };
  auto mc = [i](String label, StringArray o, std::function<int(const euclid::ModState&)> g, std::function<void(euclid::ModState&, int)> s2){
    return std::make_unique<Choice>(std::move(label), std::move(o), [i, g](const Engine& E, const Sound&){ return i < (int)E.rings.size() ? g(E.rings[(size_t)i].mod) : 0; },
      [i, s2](Engine& E, Sound&, int v){ if (i < (int)E.rings.size()) s2(E.rings[(size_t)i].mod, v); });
  };
  static const char* W[] = { "sin", "tri", "saw", "up", "sqr", "sh", "drift" };
  static const double R[] = { 128, 64, 32, 16, 8, 4, 2, 1, 0.5, 0.25 };
  const StringArray RN{ "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" };
  for (int l = 0; l < 2; l++){
    col.heading("LFO " + String(l + 1));
    col.add(mc("Wave", StringArray{ "Sine", "Tri", "Ramp down", "Ramp up", "Square", "S&H", "Drift" }, [l](const euclid::ModState& m){ for (int k = 0; k < 7; k++) if (m.lfo[(size_t)l].w == W[k]) return k; return 0; },
      [l](euclid::ModState& m, int v){ m.lfo[(size_t)l].w = W[v]; }), 40);
    col.add(mc("Rate", RN, [l](const euclid::ModState& m){ for (int k = 0; k < 10; k++) if (m.lfo[(size_t)l].r == R[k]) return k; return 5; }, [l](euclid::ModState& m, int v){ m.lfo[(size_t)l].r = R[v]; }), 40);
    col.add(mp("Phase", 0, 1, 0, 0.01, [l](const euclid::ModState& m){ return m.lfo[(size_t)l].ph; }, [l](euclid::ModState& m, double v){ m.lfo[(size_t)l].ph = v; }, pct), 44);
    col.add(mc("Restart", StringArray{ "Free", "On each hit" }, [l](const euclid::ModState& m){ return m.lfo[(size_t)l].rt ? 1 : 0; }, [l](euclid::ModState& m, int v){ m.lfo[(size_t)l].rt = v == 1; }), 40);
  }
  auto secs = [](double v){ return v < 1 ? String((int)std::round(v * 1000)) + " ms" : String(v, 2) + " s"; };
  col.heading("Envelope (each hit)");
  col.add(mp("Attack", 0.001, 4, 0.005, 0.001, [](const euclid::ModState& m){ return m.env.a; }, [](euclid::ModState& m, double v){ m.env.a = v; }, secs), 44);
  col.add(mp("Decay", 0.005, 8, 0.3, 0.005, [](const euclid::ModState& m){ return m.env.d; }, [](euclid::ModState& m, double v){ m.env.d = v; }, secs), 44);
  col.add(mp("Sustain", 0, 1, 0, 0.01, [](const euclid::ModState& m){ return m.env.s; }, [](euclid::ModState& m, double v){ m.env.s = v; }, pct), 44);
  col.add(mp("Release", 0.005, 8, 0.2, 0.005, [](const euclid::ModState& m){ return m.env.r; }, [](euclid::ModState& m, double v){ m.env.r = v; }, secs), 44);
  col.add(mp("Other rings' hits ring for", 0.02, 4, 0.25, 0.01, [](const euclid::ModState& m){ return m.hd; }, [](euclid::ModState& m, double v){ m.hd = v; }, secs), 44);
  static const char* TM[] = { "loop", "ad", "ar" };
  static const double TR[] = { 256, 128, 64, 32, 16, 8, 4, 2, 1, 0.5, 0.25 };
  col.heading("Slopes");
  col.add(mc("Mode", StringArray{ "Loop", "AD", "AR" }, [](const euclid::ModState& m){ for (int k = 0; k < 3; k++) if (m.td.m == TM[k]) return k; return 0; }, [](euclid::ModState& m, int v){ m.td.m = TM[v]; }), 40);
  col.add(mc("Rate", StringArray{ "64 bars", "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" },
    [](const euclid::ModState& m){ for (int k = 0; k < 11; k++) if (m.td.r == TR[k]) return k; return 6; }, [](euclid::ModState& m, int v){ m.td.r = TR[v]; }), 40);
  col.add(mp("Slope", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.td.sl; }, [](euclid::ModState& m, double v){ m.td.sl = v; }, [](double v){ return v < 0.45 ? String("falls longer") : v > 0.55 ? String("rises longer") : String("even"); }), 44);
  col.add(mp("Shape", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.td.sh; }, [](euclid::ModState& m, double v){ m.td.sh = v; }, [](double v){ return v < 0.45 ? String("exp") : v > 0.55 ? String("log") : String("linear"); }), 44);
  col.add(mp("Smoothness", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.td.sm; }, [](euclid::ModState& m, double v){ m.td.sm = v; }, [](double v){ return v < 0.45 ? String("rounded") : v > 0.55 ? String("folded") : String("plain"); }), 44);
  col.add(mp("Shift", 0, 1, 0, 0.01, [](const euclid::ModState& m){ return m.td.sf; }, [](euclid::ModState& m, double v){ m.td.sf = v; }, pct), 44);
  static const double MR[] = { 0, 16, 8, 4, 2, 1, 0.5, 0.25 };
  static const int ML[] = { 1, 2, 3, 4, 5, 6, 8, 12, 16 };
  col.heading("Dice");
  col.add(mc("Rate", StringArray{ "Hits", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" }, [](const euclid::ModState& m){ for (int k = 0; k < 8; k++) if (m.mb.r == MR[k]) return k; return 5; },
    [](euclid::ModState& m, int v){ m.mb.r = MR[v]; }), 40);
  col.add(mp("Spread", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.mb.sp; }, [](euclid::ModState& m, double v){ m.mb.sp = v; }, pct), 44);
  col.add(mp("Bias", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.mb.bi; }, [](euclid::ModState& m, double v){ m.mb.bi = v; }, [](double v){ return v < 0.45 ? String("low") : v > 0.55 ? String("high") : String("middle"); }), 44);
  col.add(mp("Steps", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.mb.st; }, [](euclid::ModState& m, double v){ m.mb.st = v; }, [](double v){ return v < 0.45 ? String("smooth") : v > 0.55 ? String(jmax(2, (int)std::round(17 - (v - 0.5) * 30))) + " levels" : String("stepped"); }), 44);
  col.add(mp(juce::String(juce::CharPointer_UTF8("D\xc3\xa9j\xc3\xa0 vu")), 0, 1, 0, 0.01, [](const euclid::ModState& m){ return m.mb.dj; }, [](euclid::ModState& m, double v){ m.mb.dj = v; }, [](double v){ return v < 0.02 ? String("always new") : v > 0.98 ? String("locked loop") : String((int)std::round(v * 100)) + "% loop"; }), 44);
  col.add(mc("Loop length", StringArray{ "1", "2", "3", "4", "5", "6", "8", "12", "16" }, [](const euclid::ModState& m){ for (int k = 0; k < 9; k++) if (m.mb.ln == ML[k]) return k; return 6; }, [](euclid::ModState& m, int v){ m.mb.ln = ML[v]; }), 40);
  col.add(mp("T chance", 0, 1, 0.5, 0.01, [](const euclid::ModState& m){ return m.mb.tp; }, [](euclid::ModState& m, double v){ m.mb.tp = v; }, pct), 44);
  col.add(mp("Seed", 0, 9999, 0, 1, [](const euclid::ModState& m){ return m.mb.sd; }, [](euclid::ModState& m, double v){ m.mb.sd = (int)v; }), 44);
}
