// The NOTES and SOUND keys, made like the Rhythm key (Screen.cpp): tap for the controls, sideways for the main value, hold
// or slide up for the tiles. A tile slid over is heard in the ring's place (App's preview), let go it's kept as one undo
// step, and back on the key the ring is as it was, its notes and its sound.
#include "Screen.h"
#include "WaveView.h"
#include "Phone.h"
#include "Crash.h"

using namespace juce;
using euclid::Mode; using euclid::Ring; using euclid::RingSound;
static const eui::Theme& TH(){ return eui::theme(); }

static const Ring* selOf(const Engine& E){ const int i = App::get().sel; return i >= 0 && i < (int)E.rings.size() ? &E.rings[(size_t)i] : nullptr; }
static const RingSound* sndOf(const Sound& S){ const int i = App::get().sel; return i >= 0 && i < (int)S.rings.size() ? &S.rings[(size_t)i] : nullptr; }

Screen::Opened Screen::opened(){ Opened o; o.ring = App::get().sel; o.of = App::get().patternGen(); o.at = Time::getMillisecondCounter(); return o; }
void Screen::letGo(){ for (auto* k : faces()) k->cancel(); }
void Screen::setWave(bool on){ if (on == glass_ || (on && !doorOn())) return; crash::crumb(on ? "the wave" : "the ring"); glass_ = on; resized(); wave->watch(doorOn(), glass_); }
void Screen::bindWave(){
  wave = std::make_unique<WaveView>(); addChildComponent(*wave);
  wave->onBegin = [this]{ letGo(); if (pick.isOpen()) pick.cancel(); };
  wave->onHear = [this]{ heardAt_ = 0; hearOnce(); };
  wave->onList = [this](rows::Tiles t){ showList(std::move(t)); };
  wave->onSmall = [this]{ if (panel.look.isVisible()) panel.look.repaint(); };
  panel.onLook = [this](Graphics& g, Rectangle<float> a, Colour ink){ wave->small(g, a, ink); };
  panel.look.onClick = [this]{ setWave(!glass_); };
}
bool Screen::hearing(const Opened& o, int k){
  auto& A = App::get();
  if (k < 0){ A.cancelPreview(); return false; }
  if (A.patternGen() != o.of || A.sel != o.ring) return false;   // another pattern, or another ring: follow() closes the tiles
  if (k == o.on){ A.cancelPreview(); return false; }   // the one it has: as it was
  return A.previewing() || A.beginPreview(o.ring);
}
bool Screen::follow(eui::LivingKey& k, Opened& o, const String& sig){
  auto& A = App::get();
  if (k.nudging() && !A.previewing()) k.drop();       // another pattern landed, or it was undone, under the finger
  if (k.sliding() && (A.patternGen() != o.of || A.sel != o.ring || (surface.lit() >= 0 && surface.lit() != o.on && !A.previewing()))){ k.drop(); A.cancelPreview(); }
  if (!k.isVisible()) return false;
  const Colour col = TH().ring(A.sel); if (col != k.colour){ k.colour = col; k.repaint(); }
  if (k.isOpen() && !k.inHand()){                     // left open, to tap: the tiles follow the ring
    if (o.sig.isEmpty()) o.sig = sig;
    if (sig != o.sig && Time::getMillisecondCounter() - o.at > 200){ o.sig = sig; k.redraw(); o.sig = sig; }
  } else if (!k.isOpen()) o.sig.clear();
  return true;
}

// =================================================================================================================
// Notes: what the ring plays. Each tile draws what it would play next, two bars of it (App::ahead)
static void drawNotes(Graphics& g, Rectangle<float> a, Colour ink, const App::Ahead& A, int steps, int past){
  if (a.getWidth() < 10 || a.getHeight() < 4) return;
  a = a.withSizeKeepingCentre(a.getWidth(), jmin(a.getHeight(), 52.f));
  int lo = 128, hi = -1; for (auto& n : A.notes) if (n.gs - A.from < steps){ lo = jmin(lo, n.note); hi = jmax(hi, n.note); }
  const float w = a.getWidth() / (float)steps;
  g.setColour(ink.withMultipliedAlpha(0.22f)); for (int k = 0; k <= steps; k += steps / 4) g.fillRect(a.getX() + jmin(a.getWidth() - 1, (float)k * w), a.getY(), 1.f, a.getHeight());   // where the beats are
  if (hi < 0) return;
  const int mid = (lo + hi) / 2; lo = jmin(lo, mid - 7); hi = jmax(hi, mid + 7);   // at least an octave high, so a semitone doesn't look like a leap
  const float nh = jlimit(2.f, 5.f, a.getHeight() / (float)(hi - lo + 1)), span = a.getHeight() - nh;
  for (auto& n : A.notes){
    const double at = n.atStep - A.from; if (at >= steps || n.gs - A.from >= steps) continue;
    const float x = a.getX() + jmax(0.f, (float)at * w), len = jmin((float)jmax(0.0, n.durStep) * w, a.getRight() - x);
    const float v = 0.5f + 0.5f * jlimit(0.f, 1.f, (float)n.vel / 110.f);
    g.setColour(ink.withMultipliedAlpha((n.gs - A.from < past ? 0.35f : v) * (A.beats ? 0.5f : 1.f)));   // (no hits of its own: what it would be, fainter)
    g.fillRoundedRectangle(x, a.getY() + span * (float)(hi - n.note) / (float)(hi - lo), jmax(2.f, len - 0.8f), nh, 1.f);
  }
}
static String lineSig(const Ring& t){ String s; if (rows::hasLine(t)){ s << t.line.n << (t.line.waits ? "w" : "g"); for (int k = 0; k < t.line.n && k < euclid::LANE_MAX; k++) s << "," << t.line.a[(size_t)k]; } return s; }
void Screen::bindNotes(){
  faceN.name = "Notes"; faceN.columns = 3; faceN.stepPx = 34;   // (an octave is a big step)
  faceN.onTick = []{ phone::tick(); };
  faceN.onTap = [this]{ tapFace(1); };
  faceN.picture = [this](Graphics& g, Rectangle<float> a, Colour ink){ drawNotes(g, a, ink, next_, 16, nextPos_); };
  auto now = []{ Ring t; App::get().read([&](const Engine& E, const Sound&){ if (auto* r = selOf(E)) t = *r; }); return t; };
  faceN.onNudgeStart = [this, now]{ wasN_ = now(); App::get().beginPreview(App::get().sel); };
  faceN.onNudge = [this, now](int d){ if (!App::get().previewing()) return; Ring t = now(); rows::octaveBy(t, d); App::get().hear(t); hearOnce(); };
  faceN.onNudgeEnd = [this, now](bool keep){ auto& A = App::get(); const Ring t = now();
    if (keep && A.previewing() && (t.oct != wasN_.oct || t.note != wasN_.note || t.rp.tr != wasN_.rp.tr)) A.keepPreview(); else A.cancelPreview(); };
  faceN.tiles = [this]{ return notesTiles(); };
  faceN.current = []{ int k = -1; App::get().read([&](const Engine& E, const Sound&){ if (auto* t = selOf(E)) k = rows::roleIndex(*t); }); return k; };
  faceN.onHear = [this](int k){
    auto& A = App::get();
    if (hearing(parts_, k)) A.hear(part_[(size_t)k]);
    if (k >= 0 && !A.playing() && A.patternGen() == parts_.of && k < (int)partA_.size()) A.audition(A.sel, partA_[(size_t)k]);   // stopped: its first note, or chord
  };
  faceN.onKeep = [this](int k){ auto& A = App::get(); if (k != parts_.on && A.previewing()) A.keepPreview(); else A.cancelPreview(); };
}
std::vector<eui::KeySurface::Tile> Screen::notesTiles(){   // (three by two)
  auto& A = App::get(); A.cancelPreview();
  const auto sig = parts_.sig; parts_ = opened(); parts_.sig = sig; parts_.on = faceN.current();
  A.read([&](const Engine& E, const Sound& S){ if (auto* t = selOf(E)) for (int k = 0; k < (int)part_.size(); k++) part_[(size_t)k] = rows::asRole(E, *t, sndOf(S), k); });
  partA_ = A.ahead(parts_.ring, std::vector<Ring>(part_.begin(), part_.end()));
  std::vector<eui::KeySurface::Tile> out; const auto names = rows::roleNames();
  for (int k = 0; k < (int)part_.size(); k++) out.push_back({ names[k], [this, k](Graphics& g, Rectangle<float> a, Colour ink){ if (k < (int)partA_.size()) drawNotes(g, a, ink, partA_[(size_t)k], App::Ahead::STEPS, 0); } });
  return out;
}
void Screen::notesTick(){
  auto& A = App::get(); String val, sig; bool reply = false; int at = 0; Ring t;
  if (faceN.isVisible() || faceN.inHand()) A.read([&](const Engine& E, const Sound& S){
    auto* r = selOf(E); if (!r) return;
    t = *r; reply = t.mode == Mode::Reply; val = rows::notesValue(t); at = E.stepCount();
    sig << t.id << "." << (int)t.mode << "." << t.n << "." << t.k << "." << t.r << "." << (t.role + t.style + t.scale) << "." << t.root << "." << t.oct << "." << t.note << "." << t.rp.tr << "." << lineSig(t) << "."
        << rows::soundShift(sndOf(S)) << "." << E.harm.root << E.harm.scale << roundToInt(E.harm.tension * 50) << "." << A.undoDepth() << "." << (int64)A.patternGen() << (A.playing() ? "p" : "s");
  });
  if (!follow(faceN, parts_, sig)) return;
  faceN.opens = !reply; faceN.setValue(val);          // (an answering ring's notes are another ring's: only how far up or down is its own)
  // its picture: the bar ahead; worked out again when half of it has been played, or something changed
  const auto ms = Time::getMillisecondCounter(); int pos = A.playing() ? at - next_.from : 0;
  if ((sig != nextSig_ && ms - nextAt_ > 60) || pos < 0 || pos >= 16){
    nextSig_ = sig; nextAt_ = ms; auto a = A.ahead(A.sel, { t }); if (!a.empty()) next_ = std::move(a[0]); pos = 0; faceN.repaint();
  }
  if (pos != nextPos_){ nextPos_ = pos; faceN.repaint(); }
}

// =================================================================================================================
// Sound: the ring's kit, or one of seven to start from (Sounds.cpp), chosen by how it sounds
void Screen::hearLine(int k, bool now){
  auto& A = App::get(); const auto ms = Time::getMillisecondCounter(); if (A.playing() || (!now && ms - heardAt_ < 90)) return;
  heardAt_ = ms; Ring t; A.read([&](const Engine& E, const Sound&){ if (auto* r = selOf(E)) t = *r; }); if (!rows::hasLine(t) || k < 0 || k >= t.line.n) return;
  t.line.a[0] = t.line.a[(size_t)k]; t.line.n = 1; const auto a = A.ahead(A.sel, { t }); if (!a.empty()) A.audition(A.sel, a[0]);   // (that note, as the ring's next hit plays it)
}
void Screen::hearOnce(){
  auto& A = App::get(); const auto ms = Time::getMillisecondCounter(); if (A.playing() || ms - heardAt_ < 90) return;
  heardAt_ = ms; Ring t; A.read([&](const Engine& E, const Sound&){ if (auto* r = selOf(E)) t = *r; });
  const auto a = A.ahead(A.sel, { t }); if (!a.empty()) A.audition(A.sel, a[0]);
}
void Screen::bindSound(){
  faceS.name = "Sound"; faceS.columns = 4;
  faceS.onTick = []{ phone::tick(); };
  faceS.onTap = [this]{ tapFace(2); };
  faceS.picture = [this](Graphics& g, Rectangle<float> a, Colour ink){
    if (!waveOn_){   // nothing heard of it yet: how it goes
      int k = -1; App::get().read([&](const Engine&, const Sound& S){ if (auto* r = sndOf(S)) k = sounds::which(*r); });
      sounds::draw(g, a, ink.withMultipliedAlpha(0.7f), k == 0 ? kitShape_ : k > 0 ? sounds::ready(k) : madeNow_ ? madeNow_->shape : sounds::Shape()); return;
    }
    a = a.withSizeKeepingCentre(a.getWidth(), jmin(a.getHeight(), 40.f)).reduced(0, 2); Path p;
    for (size_t j = 0; j < wave_.size(); j++){ const Point<float> q(a.getX() + a.getWidth() * (float)j / (float)(wave_.size() - 1), a.getCentreY() - wave_[j] * a.getHeight() / 2); if (j == 0) p.startNewSubPath(q); else p.lineTo(q); }
    g.setColour(ink.withMultipliedAlpha(0.45f + 0.55f * waveLit_)); g.strokePath(p, PathStrokeType(1.6f, PathStrokeType::curved));
  };
  auto now = []{ RingSound s; App::get().read([&](const Engine&, const Sound& S){ if (auto* r = sndOf(S)){ s.hasSyn = r->hasSyn; s.syn = r->syn; s.pitch = r->pitch; } }); return s; };
  faceS.onNudgeStart = [this, now]{ wasS_ = sounds::mainOf(now()); App::get().beginPreview(App::get().sel); };
  faceS.onNudge = [this, now](int d){
    auto& A = App::get(); if (!A.previewing()) return;
    auto s = now(); sounds::nudge(s, d); const int i = A.sel;
    A.hearEdit([&s, i](Engine&, Sound& S){ auto& r = S.rings[(size_t)i]; r.pitch = s.pitch; r.syn.ti = s.syn.ti; r.syn.sz = s.syn.sz; }); hearOnce();
  };
  faceS.onNudgeEnd = [this, now](bool keep){ auto& A = App::get(); if (keep && A.previewing() && sounds::mainOf(now()) != wasS_) A.keepPreview(); else A.cancelPreview(); };
  faceS.tiles = [this]{ return soundTiles(); };
  faceS.current = [this]{ int k = -1; App::get().read([&](const Engine&, const Sound& S){ if (auto* r = sndOf(S)) k = mineOn_ ? sounds::mineOf(*r) : sounds::which(*r); }); return k; };
  faceS.onSide = [this]{ mineOn_ = !mineOn_; };       // your eight instead of the starting eight, or the other way
  faceS.onRemove = [](int k){ App::get().removeMine(k); };   // (only yours: soundTiles says when)
  faceS.onHear = [this](int k){
    auto& A = App::get();
    if (hearing(snd_, k)){
      const int i = snd_.ring; const double mid = sndMid_;
      if (mineOn_) A.hearEdit([i, k, mid](Engine& E, Sound& S){ sounds::giveMine(E, E.rings[(size_t)i], S.rings[(size_t)i], k, mid); }, &sounds::mine(k).s); else
      A.hearEdit([i, k, mid](Engine& E, Sound& S){ sounds::give(E, E.rings[(size_t)i], S.rings[(size_t)i], k, mid); });
    }
    if (k >= 0){ heardAt_ = 0; hearOnce(); }
  };
  faceS.onKeep = [this](int k){ auto& A = App::get(); if (k != snd_.on && A.previewing()) A.keepPreview(); else A.cancelPreview(); };
}
std::vector<eui::KeySurface::Tile> Screen::soundTiles(){
  auto& A = App::get(); A.cancelPreview();
  if (!faceS.isOpen()){ mineOn_ = false; A.read([&](const Engine&, const Sound& S){ if (auto* r = sndOf(S)) mineOn_ = sounds::mineOf(*r) >= 0; }); }   // (opened: where the sound it has is)
  faceS.side = mineOn_ ? "Built in" : "Mine"; faceS.removes = mineOn_;
  const auto sig = snd_.sig; snd_ = opened(); snd_.sig = sig; snd_.on = faceS.current();
  A.readySound(snd_.ring);                            // any engine it may want, before it's wanted
  Ring t; A.read([&](const Engine& E, const Sound&){ if (auto* r = selOf(E)) t = *r; });
  const auto a = A.ahead(snd_.ring, { t }); sndMid_ = a.empty() ? 60 : sounds::middle(a[0].notes, 60);
  std::vector<eui::KeySurface::Tile> out; bool none = true; faceS.hint.clear();
  if (mineOn_){
    for (int k = 0; k < sounds::N; k++){ const auto& M = sounds::mine(k); eui::KeySurface::Tile q; q.empty = !M.used; none = none && !M.used; q.name = M.name; q.picture = [k](Graphics& g, Rectangle<float> r, Colour ink){ sounds::draw(g, r, ink, sounds::mine(k).picture()); }; out.push_back(std::move(q)); }
    if (none) faceS.hint = "None yet. SAVE one while the glass shows its wave.";
    return out;
  }
  for (int k = 0; k < sounds::N; k++) out.push_back({ sounds::name(k), [this, k](Graphics& g, Rectangle<float> r, Colour ink){ sounds::draw(g, r, ink, k == 0 ? kitShape_ : sounds::ready(k)); } });
  return out;
}
void Screen::soundTick(){
  auto& A = App::get(); String val, sig; std::shared_ptr<const euclid::wa::Buffer> kit; double st = 0, en = 0;
  if (faceS.isVisible() || faceS.inHand()) A.read([&](const Engine&, const Sound& S){
    auto* r = sndOf(S); if (!r) return;
    val = sounds::value(*r); kit = r->custom ? r->buffer : S.kitSample(A.sel); if (r->custom){ st = r->start; en = r->end; }
    sig << A.sel << "." << (r->hasSyn ? String(r->syn.k) + String((int)r->syn.m) + (r->syn.hd ? "h" : "") : String("kit")) << "." << (int64)A.patternGen() << "." << String::toHexString((pointer_sized_int)kit.get());
  });
  if (kit.get() != kitOf_ && kit){                     // the kit's own sound, drawn as it is
    kitOf_ = kit.get(); const size_t n = kit->data.size(), a = jmin(n, (size_t)jmax(0.0, st * kit->sampleRate)), z = en > 0 ? jlimit(a, n, (size_t)(en * kit->sampleRate)) : n;
    kitShape_ = sounds::shape(kit->data.data() + a, z - a); faceS.repaint(); if (surface.owner() == &faceS) surface.repaint();
  }
  if (mineWas_ != sounds::mineChanged()){ mineWas_ = sounds::mineChanged(); wave->renamed(); if (faceS.isOpen() && !faceS.inHand()) faceS.redraw(); }   // (one removed, or Undo brought it back)
  if (!follow(faceS, snd_, sig)) return;
  faceS.setValue(val);
  if (!waveOn_){                                      // nothing heard of it yet, and not one of the eight: worked out, so there's always a picture
    RingSound s; int note = 48; A.read([&](const Engine& E, const Sound& S){ if (auto* r = sndOf(S)){ s.hasSyn = r->hasSyn; s.syn = r->syn; s.ins = r->ins; s.insOn = r->insOn; } if (auto* t = selOf(E)) if (t->role == "note" && t->scale == "off") note = t->note; });
    if (sounds::which(s) < 0){
      const auto ms = Time::getMillisecondCounter(); const std::string of = euclid::soundJson(s) + std::to_string(note); const bool busy = made_ && !made_->done.load();
      if (of != madeOf_){ if (!busy && ms - madeAt_ > 150){
        madeOf_ = of; madeAt_ = ms; made_ = std::make_shared<sounds::Saved::Pic>();
        A.background().addJob([p = made_, s, n = jlimit(0, 127, note + 12 * s.syn.oc), dx7 = App::cartridges(), yours = A.userData()]{ p->shape = sounds::play(s, n, 24000, dx7, yours); p->done = true; });
      } } else if (!busy && made_ != madeNow_){ madeNow_ = made_; faceS.repaint(); }
    }
  }
  // its picture: a few turns of the wave it last made, held still, brighter while it sounds
  static thread_local std::vector<float> buf(2048); const int i = A.sel; const auto& Sc = A.scope(); const int got = Sc.read(i, buf.data(), 2048);
  float top = 0; for (int j = jmax(0, got - 1024); j < got; j++) top = jmax(top, std::abs(buf[(size_t)j]));
  if (waveRing_ != i || waveGen_ != A.patternGen()){ waveRing_ = i; waveGen_ = A.patternGen(); waveOn_ = false; waveLit_ = 0; madeNow_ = nullptr; faceS.repaint(); }
  if (got == 2048 && top > 0.004f && (A.playing() || A.previewing() || faceS.isOpen())){
    const float hz = Sc.pitch(i); const double rate = A.sampleRate(); const int span = jlimit(96, 1400, (int)(hz > 20 ? 3 * rate / hz : rate * 0.012));
    int from = 2048 - span - 1; for (int j = from; j > jmax(1, from - 600); j--) if (buf[(size_t)j - 1] <= 0 && buf[(size_t)j] > 0){ from = j; break; }
    float m = 1e-6f; for (int j = from; j < from + span; j++) m = jmax(m, std::abs(buf[(size_t)j]));
    for (size_t k = 0; k < wave_.size(); k++){ const double p = from + (double)span * (double)k / (double)(wave_.size() - 1); const int j = jmin(2046, (int)p); wave_[k] = (buf[(size_t)j] + (buf[(size_t)j + 1] - buf[(size_t)j]) * (float)(p - j)) / m; }
    waveOn_ = true; waveLit_ = 1; faceS.repaint();
  } else if (waveLit_ > 0){ waveLit_ = waveLit_ > 0.05f ? waveLit_ * 0.85f : 0.f; faceS.repaint(); }
}
