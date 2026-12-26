#include "WaveView.h"
#include "Phone.h"
#include "Panels.h"

using namespace juce;
using euclid::Ring; using euclid::RingSound; using euclid::SynthSettings;
static const eui::Theme& TH(){ return eui::theme(); }

// how far a finger goes for the whole of a control, where there's no wave to hold
static constexpr float FULL = 260;

WaveView::WaveView(){
  addAndMakeVisible(scope); addAndMakeVisible(name); addAndMakeVisible(save); save.fontSize = 12;
  scope.opened.on = true; scope.onFrame = [this]{ take(); };
  scope.onHold = [this]{ if (synth_) nearBy(); };
  scope.onPull = [this](const std::vector<Point<float>>& p){
    if (!begin()) return;
    if (!pulling_){ pulling_ = true; nearBy(); }
    std::vector<sounds::Finger> at; for (auto& q : p) at.push_back({ q.x, q.y }); lab_.pull(at);
  };
  scope.onDrag = [this](float dx, float dy){   // Shape across and Tone up; on Grains, Size and Density
    if (!begin()) return;
    const auto& s = from_.syn; const bool grains = s.k == "beads"; auto X = grains ? &SynthSettings::sz : s.k == "plaits" ? &SynthSettings::mo : &SynthSettings::co, Y = grains ? &SynthSettings::dn : &SynthSettings::ti;
    auto to = [](double v, float d){ return std::round(jlimit(0.0, 1.0, v + d / FULL) * 1000) / 1000; };
    const double x = to(s.*X, dx), y = to(s.*Y, dy); put([=](RingSound& r){ r.syn.*X = x; r.syn.*Y = y; });
  };
  scope.onMoment = [this](double t){ moment(t); };
  scope.onEnd = [this](double t){ if (begin()){ endTo_ = t; howLong(); } };
  scope.onTrim = [this](int which, double t){
    if (!begin()) return; const double len = scope.sample.dur;
    put([=](RingSound& r){ const double e = r.end > 0 ? r.end : len; if (which == 0) r.start = jlimit(0.0, jmax(0.0, e - 0.01), t); else r.end = jlimit(jmin(len, r.start + 0.01), len, t); });
  };
  scope.onDone = [this](bool keep){
    auto& A = App::get(); const bool ours = still(); if (keep) take();      // (the last answer, if it's come)
    lab_.pull({}); pulling_ = false; endTo_ = -1; trying_ = false; nearNote_ = -1;
    if (ours){ if (keep && changed_) A.keepPreview(); else A.cancelPreview(); if (changed_) hear(true); }
    changed_ = false; ask();
  };
  scope.onTap = [this]{ hear(true); };
  save.onClick = [this]{ doSave(); };
  name.onClick = [this]{   // another name: a saved sound's, or this one saved under it
    if (!synth_) return; const int k = sounds::mineOf(now_); Component::SafePointer<WaveView> self(this);
    askName(k >= 0 ? "Its name" : "Save it as", called(), [self, k](const String& n){ if (!self || n.trim().isEmpty()) return; if (k >= 0){ sounds::renameMine(k, n); self->words(); } else self->saveAs(n); });
  };
}
bool WaveView::still() const { auto& A = App::get(); return trying_ && A.previewing() && A.previewId() == try_ && A.sel == ring_; }
bool WaveView::begin(){
  auto& A = App::get(); if (trying_) return still();
  if (ring_ < 0 || A.sel != ring_) return false;
  if (onBegin) onBegin();
  if (!A.beginPreview(ring_)) return false;
  trying_ = true; changed_ = false; try_ = A.previewId(); from_ = now_; return true;
}
void WaveView::put(std::function<void(RingSound&)> f){
  if (!still()) return; const int i = ring_; changed_ = true;
  App::get().edit([&f, i](Engine&, Sound& S){ if (i < (int)S.rings.size()) f(S.rings[(size_t)i]); }, false);   // (what's live, so another finger's fader stays where it is)
  hear(false);
}
void WaveView::hear(bool must){
  auto& A = App::get(); if (A.playing() || !onHear) return; const auto t = Time::getMillisecondCounter();
  if (must || t - heard_ > 320){ heard_ = t; onHear(); }
}
void WaveView::nearBy(){
  const auto& s = now_.syn; if (!synth_ || !sounds::pulls(s) || (nearNote_ == note_ && nearAt_ == at_ && sounds::same(nearOf_, s))) return;
  nearOf_ = s; nearAt_ = at_; nearNote_ = note_; lab_.near(s, note_, at_);
}
void WaveView::howLong(){
  auto m = sounds::lengthOf(now_.syn); if (!synth_ || !m) return; SynthSettings a = now_.syn; a.*m = 0;
  if (lenNote_ != note_ || !sounds::same(a, lenOf_)){ lenOf_ = a; lenNote_ = note_; lab_.lengths(a, note_); }
}
void WaveView::moment(double t){
  if (!seen_) return; auto& o = scope.opened;
  const double at = eui::scope::turns(seen_->x.data(), seen_->x.size(), sounds::Voice::RATE, seen_->hz, t, o.wave.data(), eui::ScopeView::TURN);
  o.has = at >= 0; if (o.has){ o.at = at; at_ = at; } scope.show();
}
// what the ring's sound is now, and what's to be worked out for it
void WaveView::ask(){
  auto& A = App::get(); const int i = A.sel; Ring t; bool have = false; std::shared_ptr<const euclid::wa::Buffer> buf; double st = 0, en = 0; RingSound s; String sig;
  A.read([&](const Engine& E, const Sound& S){
    if (i < 0 || i >= (int)E.rings.size() || i >= (int)S.rings.size()) return;
    have = true; const auto& r = S.rings[(size_t)i]; s.hasSyn = r.hasSyn; s.syn = r.syn; s.ins = r.ins; s.insOn = r.insOn; s.choke = r.choke; s.pitch = r.pitch; s.custom = r.custom; s.start = r.start; s.end = r.end;
    if (!r.hasSyn){ buf = S.sampleOf(i, &st, &en); if (!buf) buf = S.kitSample(i); }
    const auto& q = E.rings[(size_t)i]; sig << i << "." << (int64)A.patternGen() << "." << q.role << "." << q.scale << "." << q.oct << "." << q.note << "." << q.root << "." << r.pitch << "." << r.syn.oc << "." << (r.hasSyn ? 1 : 0);
    if (sig != noteOf_) t = q;
  });
  if (!have) return;
  const bool other = i != ring_ || of_ != A.patternGen(); if (other){ if (scope.busy()) scope.cancel(); at_ = 0.054; }
  now_ = s; ring_ = i; of_ = A.patternGen(); synth_ = s.hasSyn; auto& o = scope.opened; const Colour col = TH().ring(i); if (scope.colour != col){ scope.colour = col; scope.show(); if (onSmall) onSmall(); }
  if (!synth_){
    if (buf.get() != sampleOf_ || other){
      sampleOf_ = buf.get(); auto& q = scope.sample; q = {}; if (buf && !buf->data.empty()){ q.peaks = eui::scope::peaks(buf->data.data(), buf->data.size(), 160); q.dur = buf->duration(); }
      scope.show(); if (onSmall) onSmall();
    }
    const double end = s.custom && s.end > 0 ? s.end : 0, from = s.custom ? s.start : 0; auto& q = scope.sample; if (q.start != from || q.end != end){ q.start = from; q.end = end; scope.show(); if (onSmall) onSmall(); }
    o.trims = s.custom; o.has = false; seen_.reset(); askedNote_ = -1; noteOf_ = sig; waiting_ = false; words(); return;
  }
  if (sampleOf_ || !scope.sample.peaks.empty()){ sampleOf_ = nullptr; scope.sample = {}; scope.show(); }
  if (sig != noteOf_){   // about where its notes are: one picture for all of them, so it stands still while the harmony moves
    noteOf_ = sig; const auto a = A.ahead(i, { t }); int n = roundToInt(a.empty() ? 60.0 : sounds::middle(a[0].notes, 60)) + s.pitch + 12 * s.syn.oc; heardAt_ = n;
    while (n > 96) n -= 12; while (n < 24) n += 12; note_ = n;
  }
  if (files_ != A.userData()){ files_ = A.userData(); lab_.files(App::cartridges(), files_); askedNote_ = -1; }
  if (askedNote_ != note_ || !sounds::same(asked_, s.syn)){ asked_ = s.syn; askedNote_ = note_; moved_ = Time::getMillisecondCounter(); waiting_ = true; lab_.look(s.syn, note_); }
  words();
}
// what's come
void WaveView::take(){
  if (!synth_) return;
  sounds::Lab::Got g; auto& o = scope.opened;
  if (pulling_ && still() && lab_.got(g)){
    const SynthSettings s = g.s, was = now_.syn; o.wave = g.w;
    if (!sounds::same(s, was)){ put([s](RingSound& r){ r.syn.ti = s.ti; if (s.k == "plaits"){ r.syn.mo = s.mo; r.syn.ha = s.ha; } else r.syn.co = s.co; }); now_.syn.ti = s.ti; now_.syn.mo = s.mo; now_.syn.co = s.co; now_.syn.ha = s.ha; }
  }
  if (endTo_ >= 0) if (auto e = lab_.ends(); e && still()){   // the Length whose note is over there
    auto m = sounds::lengthOf(now_.syn); SynthSettings a = e->of, b = now_.syn; if (m){ a.*m = b.*m = 0; }
    if (m && e->note == note_ && sounds::same(a, b)){
      const auto& L = e->at; const int n = sounds::Lab::LENGTHS; double v = 1; const double T = endTo_; endTo_ = -1;
      if (T <= L[0]) v = 0; else for (int k = 1; k < n; k++) if (T <= L[(size_t)k]){ const double x = std::log(jmax(1e-3, L[(size_t)k - 1])), y = std::log(jmax(1e-3, L[(size_t)k])); v = (k - 1 + (y > x ? (std::log(jmax(1e-3, T)) - x) / (y - x) : 0)) / (n - 1); break; }
      v = std::round(jlimit(0.0, 1.0, v) * 100) / 100; if (now_.syn.*m != v){ now_.syn.*m = v; put([m, v](RingSound& r){ r.syn.*m = v; }); }
    }
  }
  auto n = lab_.seen(); if (!n || n == seen_ || n->note != askedNote_ || n->of.k != asked_.k || n->of.m != asked_.m) return;
  const bool first = !seen_ || seen_->of.k != n->of.k || seen_->of.m != n->of.m; seen_ = n; waiting_ = !sounds::same(n->of, asked_);
  o.loud = n->loud; o.bright = n->bright; o.span = sounds::SPAN; o.end = n->end;
  if (first && at_ == 0.054){   // the moment to begin with: a little into it, or where it's loudest if it's over by then
    int top = 0; for (int k = 0; k < sounds::COLS; k++) if (n->loud[(size_t)k] > n->loud[(size_t)top]) top = k;
    const int c = jmin(sounds::COLS - 1, (int)(std::sqrt(at_ / sounds::SPAN) * sounds::COLS)); if (n->loud[(size_t)c] < 0.02f) at_ = std::pow((double)top / sounds::COLS, 2.0) * sounds::SPAN;
  }
  if (!pulling_) moment(at_);
  { std::array<float, eui::ScopeView::TURN> w{}; if (eui::scope::turns(n->x.data(), n->x.size(), sounds::Voice::RATE, n->hz, at_, w.data(), (int)w.size()) >= 0) door_ = w; if (onSmall) onSmall(); }
  scope.show(); words();
}
void WaveView::words(){
  auto& o = scope.opened; const auto& s = now_.syn; const bool grains = s.k == "beads", holds = synth_ && sounds::pulls(s);
  const String w = !synth_ ? String(o.trims ? "Drag its start and its end" : "") : holds ? "Pull the wave" : grains ? "Drag for size and density" : "Drag for shape and tone";
  if (o.words != w || o.holds != holds){ o.words = w; o.holds = holds; scope.show(); } o.ends = synth_ && !grains; o.across = grains ? "Size" : "Shape"; o.up = grains ? "Density" : "Tone";
  const int k = synth_ ? sounds::mineOf(now_) : -1; const String n = synth_ ? called() : String(now_.custom ? "Your sound" : "Kit");
  if (name.text != n || name.kept != (k >= 0)){ name.text = n; name.kept = k >= 0; name.repaint(); }
  save.setVisible(synth_); const String t = k >= 0 ? "SAVED" : "SAVE"; if (save.text != t){ save.text = t; save.repaint(); } save.setAlpha(k >= 0 ? 0.5f : 1.f);
}
String WaveView::called() const {
  const int k = sounds::mineOf(now_); if (k >= 0) return sounds::mine(k).name;
  if (!seen_) return sounds::engine(now_.syn.k); return sounds::called(*seen_);
}
void WaveView::watch(bool door, bool open){
  if (open != open_){ open_ = open; if (!open) scope.cancel(); }
  if (trying_ && !still()) scope.cancel();            // another pattern landed, another key tried something: it's not ours any more
  if (!door && !open) return;
  ask(); if (!open){ take(); return; }
  // nobody's touching it: what may be asked next, ready before it is
  if (synth_ && !scope.busy() && !waiting_ && Time::getMillisecondCounter() - moved_ > 120){
    nearBy();
    howLong();
  }
}
void WaveView::small(Graphics& g, Rectangle<float> a, Colour ink) const {
  g.setColour(ink);
  if (!synth_){
    const auto& P = scope.sample.peaks; if (P.empty()) return; const int n = jmax(6, (int)(a.getWidth() / 3)); const float w = a.getWidth() / (float)n;
    for (int k = 0; k < n; k++){ float v = 0; for (size_t j = P.size() * (size_t)k / (size_t)n; j < P.size() * (size_t)(k + 1) / (size_t)n; j++) v = jmax(v, P[j]); const float h = jmax(1.f, v * a.getHeight() / 2); g.fillRect(a.getX() + (float)k * w, a.getCentreY() - h, jmax(1.f, w * 0.6f), 2 * h); }
    return;
  }
  if (!seen_) return;
  Path p; const int n = (int)door_.size(); for (int k = 0; k < n; k += 2){ const Point<float> q(a.getX() + a.getWidth() * (float)k / (float)(n - 2), a.getCentreY() - door_[(size_t)k] * a.getHeight() * 0.45f); if (k == 0) p.startNewSubPath(q); else p.lineTo(q); }
  g.strokePath(p, PathStrokeType(2.f, PathStrokeType::curved, PathStrokeType::rounded));
}

// ----- SAVE -----
void WaveView::doSave(){ if (synth_ && sounds::mineOf(now_) < 0) saveAs(called()); }
void WaveView::saveAs(const String& wanted, int k){
  if (!synth_ || scope.busy()) return; ask();
  String n = wanted.trim(); auto taken = [&](const String& x){ for (int j = 0; j < sounds::N; j++) if (j != k && sounds::mine(j).used && sounds::mine(j).name.equalsIgnoreCase(x)) return true; return false; };
  if (taken(n)){ int z = 2; while (taken(n + " " + String(z))) z++; n << " " << z; }
  if (k < 0) k = sounds::mineFree();
  if (k < 0){   // all eight are taken: which of them goes?
    rows::Tiles t; t.name = "Replace"; t.columns = 4; Component::SafePointer<WaveView> self(this);
    for (int j = 0; j < sounds::N; j++) t.tiles.push_back({ sounds::mine(j).name, [j](Graphics& g, Rectangle<float> a, Colour ink){ sounds::draw(g, a, ink, sounds::mine(j).picture()); } });
    t.keep = [self, wanted](int j){ if (self && j >= 0) self->saveAs(wanted, j); }; if (onList) onList(std::move(t));
    name.text = "Which one makes room?"; name.repaint(); return;
  }
  if (sounds::keepMine(k, n, now_, heardAt_)) phone::tick(); else { name.text = "Couldn't save it"; name.repaint(); return; }
  words();
}

// ----- the glass -----
void WaveView::Name::paint(Graphics& g){
  auto r = getLocalBounds().toFloat(); const auto& t = TH(); g.setColour(t.sText); const Font f = t.ui(17, 700); g.setFont(f);
  g.drawFittedText(text, r.toNearestInt(), Justification::centredLeft, 1, 0.7f);
}
void WaveView::paint(Graphics& g){ if (scope.isVisible()) g.excludeClipRegion(scope.getBounds().reduced(10)); g.setColour(TH().screen); g.fillRoundedRectangle(getLocalBounds().toFloat(), 10); }
void WaveView::resized(){
  auto r = getLocalBounds(); auto h = r.removeFromTop(60).reduced(12, 8); save.setBounds(h.removeFromRight(76)); h.removeFromRight(8); name.setBounds(h.withTrimmedLeft(4)); scope.opened.head = 4; scope.setBounds(r); scope.show();
}
