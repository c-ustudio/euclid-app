#include "Export.h"
#include "SafetyLimiter.h"
#include "Whole.h"
#include <cmath>
using namespace euclid;

namespace {
constexpr int Q = 128;
// a stereo track on its way to a file: kept as plain floats on disk until it's all there (a song's rings don't fit in a phone's memory)
struct Spool {
  juce::File f; std::unique_ptr<juce::FileOutputStream> out; std::unique_ptr<juce::FileInputStream> in; int64_t frames = 0; float peak = 0; std::vector<float> tmp;
  explicit Spool(const juce::File& file) : f(file) { f.deleteFile(); out = f.createOutputStream(1 << 16); tmp.resize(2 * Q); }
  ~Spool(){ out.reset(); in.reset(); f.deleteFile(); }
  bool write(const float* L, const float* R, int n){
    if (!out) return false;
    for (int i = 0; i < n; i++){ tmp[(size_t)(2 * i)] = L[i]; tmp[(size_t)(2 * i + 1)] = R[i]; peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i]))); }
    frames += n; return out->write(tmp.data(), sizeof(float) * 2 * (size_t)n);
  }
  bool ready(){ if (out){ out->flush(); if (out->getStatus().failed()) return false; out.reset(); } in = f.createInputStream(); return in != nullptr; }
  // frames from..from+n added into L and R; outside it's silence
  void add(int64_t from, float* L, float* R, int n){
    int skip = 0; if (from < 0){ skip = (int)std::min<int64_t>(n, -from); } const int64_t a = from + skip; const int k = (int)std::min<int64_t>(n - skip, frames - a); if (k <= 0) return;
    if (tmp.size() < 2 * (size_t)k) tmp.resize(2 * (size_t)k);
    in->setPosition(a * 8); const int got = in->read(tmp.data(), k * 8) / 8;
    for (int i = 0; i < got; i++){ L[skip + i] += tmp[(size_t)(2 * i)]; R[skip + i] += tmp[(size_t)(2 * i + 1)]; }
  }
};
juce::String tidy(const juce::String& s){ const auto t = juce::File::createLegalFileName(s).trim(); return t.isEmpty() ? juce::String("Euclid") : t; }
juce::String bpmText(double b){ return std::fabs(b - std::round(b)) < 0.005 ? juce::String((int)std::round(b)) : juce::String(b, 2).trimCharactersAtEnd("0"); }
}  // namespace

int Exporter::songBars(const Engine& E, const std::array<std::string, 8>& slots){
  int n = 0; for (auto& r : E.song.rows) if (r.p >= 0 && r.p < 8 && !slots[(size_t)r.p].empty()) n += std::max(1, r.b); return n;
}

Exporter::Exporter(std::unique_ptr<ExportSource> s, ExportSpec spec, juce::File folder) : Thread("Euclid export"), s_(std::move(s)), spec_(spec), folder_(std::move(folder)) {}

void Exporter::run(){
  auto fail = [&](const juce::String& why){ error = why; for (auto& f : files) f.deleteFile(); files.clear(); if (folder_.isDirectory() && folder_.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) folder_.deleteFile(); done = true; };
  ExportSource& X = *s_; Engine& E = X.E; const double sr = X.sr;
  const bool piece = spec_.song && X.piece; E.playPiece(false, false);
  if (spec_.song && !piece && songBars(E, X.slots) == 0) return fail("There's no song yet: add a part with + first");
  if (!folder_.createDirectory()) return fail("Couldn't write there");
  {   // room for it all: what's being worked on (floats, a track per ring) and the first files made of it; each one that's made frees more than it takes
    const double need = (X.seconds + (spec_.loop ? 4 : 8)) * sr * (8.0 * (1 + (spec_.rings ? X.tracks : 0)) + 6.0 * ((spec_.mix ? 1 : 0) + (spec_.rings ? 1 : 0))) + 30e6;
    const auto room = roomForTests >= 0 ? roomForTests : folder_.getBytesFreeOnVolume();
    if (room > 0 && (double)room < need) return fail("Not enough room: it needs about " + (need < 1e9 ? juce::String((int)std::ceil(need / 1e7) * 10) + " MB" : juce::String(need / 1e9, 1) + " GB") + " free");
  }
  const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("euclid-export", "", false); if (!tmp.createDirectory()) return fail("Couldn't write there");   // (the app's own cache)
  struct Clean { juce::File d; ~Clean(){ d.deleteRecursively(); } } clean{ tmp };

  // the sound, as App::makeSound makes it
  Sound S(sr, X.loader); S.setDx7Pack(X.dx7); S.setUserData(X.ud); if (!X.json.empty()) S.loadPattern(X.json, E);
  S.rings = X.rings; S.setKit(X.kit); S.master.fx = X.fx; S.master.dj = X.dj; S.master.rebuildReverb(); S.master.apply(0); S.sync(E);
  E.midiOut = false; E.stepClock = nullptr; E.pendingSlot = -1; E.pendingScene = -1; E.landedSlot = -1;
  E.song.on = spec_.song && !piece; E.song.loop = E.song.shuffle = false; const bool ownWay = piece && E.pieceLength() < 0;   // (roads and chances: one take of it, until it ends, or as many bars as its sections have)
  if (piece){ E.playPiece(true, false); E.piece.loop = false; }
  const int bars = piece ? ownWay ? E.pieceBars() : E.pieceLength() : spec_.song ? songBars(E, X.slots) : juce::jlimit(1, 256, spec_.bars); const int64_t steps = 16 * (int64_t)bars;
  { float a[Q], b[Q]; for (int i = 0; i < (int)(sr * 1.5 / Q); i++) S.process(a, b, Q, E); }   // the delay's time and the levels ease to their settings, as they have long before you press play
  const double t0 = S.now(); const int lat = S.master.latency();
  E.start(X.seed, X.keep, t0, 0); bpm = E.bpm;

  // the tracks
  struct Track { int ring; juce::String name; std::unique_ptr<Spool> s; }; std::vector<Track> tracks;
  Spool mix(tmp.getChildFile("mix"));
  auto track = [&](int ring) -> Spool* { for (auto& t : tracks) if (t.ring == ring) return t.s.get(); return nullptr; };
  auto addTrack = [&](int ring){ const juce::String nm = ring == -1 ? juce::String("Delay") : ring == -2 ? juce::String("Reverb") : ring == -3 ? juce::String("Cloud") : juce::String(ring + 1) + " " + (ring < (int)X.ringNames.size() ? juce::String::fromUTF8(X.ringNames[(size_t)ring].c_str()) : juce::String("Ring"));
    tracks.push_back({ ring, nm, std::make_unique<Spool>(tmp.getChildFile("t" + juce::String(ring + 3))) }); return tracks.back().s.get(); };
  struct Tap : Sound::Taps { std::function<void(int, const float*, const float*, int)> f; void out(int r, const float* L, const float* R, int n) override { f(r, L, R, n); } } tap;
  bool wrote = true; int64_t at = 0; std::vector<float> zero(Q, 0.f);
  if (spec_.rings){
    tap.f = [&](int r, const float* L, const float* R, int n){ Spool* s = track(r); if (!s){ s = addTrack(r); for (int64_t k = 0; k < at; k += Q) wrote = s->write(zero.data(), zero.data(), Q) && wrote; } wrote = s->write(L, R, n) && wrote; };   // (a ring a later part of the song adds: silent until then)
    S.taps = &tap;
  }

  // the run
  struct Note { int ring, ch, note, vel; double at, dur; }; std::vector<Note> notes; std::vector<std::pair<double, double>> tempos{ { t0, E.bpm } };
  std::vector<NoteEvent> ev; std::vector<CcEvent> cc; double end = -1; float L[Q], R[Q]; double quiet = 0;
  const double most = spec_.loop ? 8 : 12;   // s: how long it may ring
  auto play = [&](NoteEvent e){
    if (end >= 0 && e.at >= end - 1e-6) return;
    if (end >= 0 && !spec_.loop && e.at + e.dur > end) e.dur = std::max(0.02, end - e.at);   // what's held lets go at the end
    S.play(e, E); notes.push_back({ e.ring, e.ch, e.note, e.vel, e.at, e.hasLen ? e.dur - 0.004 : e.dur * 0.5 });
  };
  while (true){
    if (threadShouldExit()) return fail("Stopped");
    const double now = S.now();
    while (end < 0 && E.nextTime() < now + Q / sr + 0.03){
      const bool over = E.stepCount() >= steps || (ownWay && E.stepCount() > 0 && E.stepCount() % 16 == 0 && E.pieceComes() == Engine::THE_END); if (over){ end = E.nextTime(); this->bars = E.stepCount() / 16; }              // (one step more is worked out: what's still to come from the last one)
      ev.clear(); cc.clear(); E.run(E.nextTime() + 1e-9, ev, cc);
      const int landed = over ? -1 : E.landedSlot; const size_t from = landed >= 0 ? std::min(E.landedAt, ev.size()) : ev.size(); E.landedSlot = -1;
      for (size_t k = 0; k < from; k++) play(ev[k]);
      if (landed >= 0){                                                                   // the song's next part: its sound from its first note on
        Engine scratch; const std::string& js = X.slots[(size_t)juce::jlimit(0, 7, landed)];
        if (scratch.loadPattern(js)){ auto P = Sound::preparePart(js, scratch, sr, X.loader);
          for (size_t r = 0; r < P.rings.size() && r < X.own.size(); r++) if (X.own[r].buf && !((X.aside[(size_t)juce::jlimit(0, 7, landed)] >> r) & 1)){ auto& o = P.rings[r]; o.custom = true; o.buffer = X.own[r].buf; o.start = X.own[r].start; o.end = X.own[r].end; }
          const double was = S.master.fx.size; S.adopt(P, E); if (S.master.fx.size != was) S.master.rebuildReverb(); } else S.sync(E);
      }
      for (size_t k = from; k < ev.size(); k++) play(ev[k]);
      if (std::fabs(E.bpm - tempos.back().second) > 1e-6){ const double t = E.nextTime() - E.stepDur(); if (t < tempos.back().first + 1e-6) tempos.back().second = E.bpm; else tempos.push_back({ t, E.bpm }); }
    }
    S.process(L, R, Q, E); wrote = mix.write(L, R, Q) && wrote; at += Q;
    if (!wrote) return fail("The phone is out of room");
    const double t = S.now(); progress = juce::jlimit(0.f, 0.9f, (float)(0.9 * (end >= 0 ? 1.0 : (double)E.stepCount() / steps)));
    if (end >= 0 && t > end){ float p = 0; for (int i = 0; i < Q; i++) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i]))); quiet = p < 1e-4f ? quiet + Q / sr : 0; if (quiet > 0.3 || t > end + most) break; }
  }
  S.taps = nullptr;

  // the files
  bpm = tempos.front().second;
  const int64_t N = std::llround((end - t0) * sr), total = mix.frames; seconds = N / sr;
  juce::StringPairArray meta;
  if (spec_.loop && !spec_.song){ using W = juce::WavAudioFormat;   // the tempo, for whatever opens it
    meta.set(W::acidOneShot, "0"); meta.set(W::acidRootSet, "0"); meta.set(W::acidStretch, "1"); meta.set(W::acidDiskBased, "1"); meta.set(W::acidizerFlag, "1");
    meta.set(W::acidBeats, juce::String(bars * 4)); meta.set(W::acidNumerator, "4"); meta.set(W::acidDenominator, "4"); meta.set(W::acidTempo, juce::String(bpm)); }
  const juce::String base = tidy(X.name) + (spec_.song ? " song " : " ") + bpmText(bpm) + "bpm";
  // frame f of a track, latency off, a loop's tail wrapped round (as many times as it goes round)
  auto read = [&](Spool& s, int late, int64_t f, float* l, float* r, int n){ std::fill(l, l + n, 0.f); std::fill(r, r + n, 0.f); if (!spec_.loop){ s.add(late + f, l, r, n); return; } for (int64_t k = 0; late + f + k * N < s.frames; k++) s.add(late + f + k * N, l, r, n); };
  const int64_t out = spec_.loop ? N : total - lat; const int fade = spec_.loop ? 0 : (int)(0.05 * sr);
  auto save = [&](const juce::String& nm, std::function<void(int64_t, float*, float*, int)> get) -> bool {
    const auto f = folder_.getNonexistentChildFile(nm, ".wav", false); auto os = f.createOutputStream(); if (!os) return false;
    juce::WavAudioFormat wav; std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, 2, 24, meta, 0)); if (!w) return false; os.release(); files.add(f);
    std::vector<float> l(4096), r(4096); const float* ch[2] = { l.data(), r.data() };
    for (int64_t k = 0; k < out; k += 4096){ if (threadShouldExit()) return false; const int n = (int)std::min<int64_t>(4096, out - k); get(k, l.data(), r.data(), n);
      if (fade) for (int i = 0; i < n; i++) if (k + i >= out - fade){ const float g = (float)(out - k - i) / fade; l[(size_t)i] *= g; r[(size_t)i] *= g; }
      if (!w->writeFromFloatArrays(ch, 2, n)) return false; }
    return w->flush();
  };
  const float each = 0.1f / (1 + (float)tracks.size());
  if (spec_.mix){
    if (!mix.ready()) return fail("Couldn't write there");
    SafetyLimiter lim; lim.prepare(sr); const int A = SafetyLimiter::AHEAD; int64_t p = spec_.loop ? -std::min<int64_t>(N, 8192) : 0;   // where it's fed from: a loop's limiter starts as its end leaves it
    std::vector<float> l(4096), r(4096);
    auto feed = [&](int64_t f, float* a, float* b, int n){ if (spec_.loop){ for (int i = 0; i < n;){ const int64_t q = ((f + i) % N + N) % N; const int k = (int)std::min<int64_t>(n - i, N - q); read(mix, lat, q, a + i, b + i, k); i += k; } } else read(mix, lat, f, a, b, n); lim.process(a, b, n); };
    while (p < 0){ const int n = (int)std::min<int64_t>(4096, -p); feed(p, l.data(), r.data(), n); p += n; }
    { const int n = A; feed(p, l.data(), r.data(), n); p += n; }                         // its look-ahead
    if (!save(base, [&](int64_t, float* a, float* b, int n){ feed(p, a, b, n); p += n; })) return fail(threadShouldExit() ? "Stopped" : "The phone is out of room");
  }
  progress = 0.9f + each;
  if (spec_.rings){
    float top = 0; for (auto& t : tracks) top = std::max(top, t.s->peak); const float g = Sound::MIX * std::min(1.f, 0.98f / std::max(1e-6f, top * Sound::MIX * (spec_.loop ? 1.2f : 1.f)));   // one gain for them all: together they're still the mix
    std::sort(tracks.begin(), tracks.end(), [](const Track& a, const Track& b){ return (a.ring < 0 ? 100 - a.ring : a.ring) < (b.ring < 0 ? 100 - b.ring : b.ring); });
    for (auto& t : tracks){
      progress = progress + each; if (t.s->peak < 1e-4f){ t.s.reset(); continue; }        // silent: no file
      if (!t.s->ready() || !save(base + " - " + tidy(t.name), [&](int64_t f, float* a, float* b, int n){ read(*t.s, 0, f, a, b, n); for (int i = 0; i < n; i++){ a[i] *= g; b[i] *= g; } })) return fail(threadShouldExit() ? "Stopped" : "The phone is out of room");
      t.s.reset();                                                                       // (its room on the disk back at once)
    }
  }
  if (spec_.midi){
    const double P = SMF_PPQ; struct Seg { double t, bpm; int64_t tick; }; std::vector<Seg> segs;
    for (auto& [t, b] : tempos){ if (segs.empty()){ segs.push_back({ t0, b, 0 }); continue; } const Seg& o = segs.back(); segs.push_back({ t, b, (int64_t)std::llround(o.tick + (t - o.t) * o.bpm / 60 * P) }); }
    auto seg = [&](double t) -> const Seg& { size_t k = 0; while (k + 1 < segs.size() && segs[k + 1].t <= t + 1e-9) k++; return segs[k]; };
    auto tick = [&](double t){ const Seg& g = seg(t); return std::max<int64_t>(0, (int64_t)std::llround(g.tick + (t - g.t) * g.bpm / 60 * P)); };
    int nr = (int)X.ringNames.size(); for (auto& n : notes) nr = std::max(nr, n.ring + 1); const int64_t last = tick(end);
    std::vector<MidiTrack> trk((size_t)nr); for (int i = 0; i < nr; i++) trk[(size_t)i].name = i < (int)X.ringNames.size() ? X.ringNames[(size_t)i] : "Ring " + std::to_string(i + 1);
    for (auto& n : notes){ const int64_t a = tick(n.at), b = std::min(std::max(last, a + 4), std::max(a + 4, tick(n.at + n.dur))); const uint8_t c = (uint8_t)((n.ch - 1) & 15), k = (uint8_t)juce::jlimit(0, 127, n.note);
      trk[(size_t)n.ring].ev.push_back({ a, { (uint8_t)(0x90 | c), k, (uint8_t)juce::jlimit(1, 127, n.vel) } }); trk[(size_t)n.ring].ev.push_back({ b, { (uint8_t)(0x80 | c), k, 0 } }); }
    std::vector<std::pair<int64_t, double>> tp; for (auto& g : segs) tp.push_back({ g.tick, g.bpm });
    const auto bytes = smfFile(trk, tp, last); const auto f = folder_.getNonexistentChildFile(base, ".mid", false); if (!whole::write(f, bytes.data(), bytes.size())) return fail("The phone is out of room"); files.add(f);
  }
  if (files.isEmpty()) return fail("Nothing sounds in it: no files");
  progress = 1; done = true;
}

// ----- the zip -----
void ZipMaker::run(){
  static const auto table = []{ std::array<uint32_t, 256> t{}; for (uint32_t i = 0; i < 256; i++){ uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; } return t; }();
  auto fail = [&](const juce::String& why){ error = why; out_.deleteFile(); done = true; };
  juce::int64 all = 0; for (auto& f : in_) all += f.getSize();
  if (all > 4000000000LL) return fail("Too big for one zip: share them from the folder");
  if (const auto room = Exporter::roomForTests >= 0 ? Exporter::roomForTests : out_.getParentDirectory().getBytesFreeOnVolume(); room > 0 && room < all + 20000000) return fail("Not enough room for a zip: share them from the folder");
  out_.deleteFile(); auto os = out_.createOutputStream(1 << 16); if (!os) return fail("Couldn't make the zip");
  struct Entry { juce::String name; uint32_t crc = 0, size = 0, at = 0; }; std::vector<Entry> es;
  const auto now = juce::Time::getCurrentTime();
  const short tm = (short)((now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() / 2)), dt = (short)(((now.getYear() - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDayOfMonth());
  auto facts = [&](const Entry& e){ os->writeShort(20); os->writeShort(0x0800); os->writeShort(0); os->writeShort(tm); os->writeShort(dt); os->writeInt((int)e.crc); os->writeInt((int)e.size); os->writeInt((int)e.size); os->writeShort((short)e.name.getNumBytesAsUTF8()); os->writeShort(0); };   // (UTF-8 names, stored)
  auto name = [&](const Entry& e){ return os->write(e.name.toRawUTF8(), e.name.getNumBytesAsUTF8()); };
  juce::HeapBlock<uint8_t> buf(1 << 16); juce::int64 gone = 0; bool ok = true;
  for (auto& f : in_){
    if (threadShouldExit()){ os.reset(); return fail("Stopped"); }
    Entry e; e.name = f.getFileName(); e.at = (uint32_t)os->getPosition(); auto in = f.createInputStream(); if (!in){ os.reset(); return fail("The files aren't there any more"); }
    os->writeInt(0x04034b50); facts(e); name(e);
    uint32_t crc = 0xFFFFFFFFu;
    while (true){ const int n = in->read(buf, 1 << 16); if (n <= 0) break; for (int i = 0; i < n; i++) crc = table[(crc ^ buf[i]) & 255] ^ (crc >> 8); ok = os->write(buf, (size_t)n) && ok; e.size += (uint32_t)n; gone += n;
      progress = (float)((double)gone / (double)juce::jmax<juce::int64>(1, all)); if (!ok || threadShouldExit()) break; }
    if (!ok){ os.reset(); return fail("The phone is out of room"); }
    e.crc = crc ^ 0xFFFFFFFFu; const auto end = os->getPosition(); ok = os->setPosition((juce::int64)e.at + 14) && ok; os->writeInt((int)e.crc); os->writeInt((int)e.size); os->writeInt((int)e.size); ok = os->setPosition(end) && ok; es.push_back(e);   // (its sum and size are known now)
  }
  const auto dir = os->getPosition();
  for (auto& e : es){ os->writeInt(0x02014b50); os->writeShort(20); facts(e); os->writeShort(0); os->writeShort(0); os->writeShort(0); os->writeInt(0); os->writeInt((int)e.at); name(e); }
  const auto end = os->getPosition();
  os->writeInt(0x06054b50); os->writeShort(0); os->writeShort(0); os->writeShort((short)es.size()); os->writeShort((short)es.size()); os->writeInt((int)(end - dir)); os->writeInt((int)dir); os->writeShort(0);
  os->flush(); ok = ok && os->getStatus().wasOk(); os.reset();
  if (threadShouldExit()) return fail("Stopped");
  if (!ok) return fail("The phone is out of room");
  progress = 1; done = true;
}
