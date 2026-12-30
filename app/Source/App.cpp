#include "App.h"
#include "WhatMoves.h"
#include <set>
#include "Sounds.h"
#include "Crash.h"
#include "OscOut.h"
#include "Phone.h"
#include "BinaryData.h"
#include "Latency.h"
#include <chrono>
#include <cmath>
#include <map>
#include <thread>

using namespace euclid;

static App* instance = nullptr;
App& App::get(){ return *instance; }
bool App::alive(){ return instance != nullptr; }

// ----- the bundled data: kits (k<rate>_<kit>-<slot>.wav) and presets (<name>.json) -----
static const char* findResource(const juce::String& file, int& size){
  for (int i = 0; i < BinaryData::namedResourceListSize; i++){
    const char* nm = BinaryData::namedResourceList[i];
    if (file == BinaryData::getNamedResourceOriginalFilename(nm)) return BinaryData::getNamedResource(nm, size);
  }
  size = 0; return nullptr;
}
static std::vector<uint8_t> dx7Pack(){   // the banks of FM sounds that come with Euclid
  int size = 0; const char* d = findResource("dx7.bin", size);
  return d ? std::vector<uint8_t>((const uint8_t*)d, (const uint8_t*)d + size) : std::vector<uint8_t>();
}
std::vector<uint8_t> App::cartridges(){ return dx7Pack(); }
static bool loadKit(const std::string& name, int slot, int rate, wa::Buffer& out){
  int size = 0;
  const char* d = findResource("k" + juce::String(rate) + "_" + juce::String(name) + "-" + juce::String(slot) + ".wav", size);
  return d && wa::parseWav((const uint8_t*)d, (size_t)size, out);
}

App::App(){
  instance = this;
  notes_.reserve(2048); ccs_.reserve(4096); scratch_.resize(8192); blockNotes_.reserve(4096); takeNotes_.reserve(1 << 17); takeTempos_.reserve(1024);
  E_ = std::make_unique<Engine>(); E_->evolveKeeps = E_->queueLetsGo = E_->usesParts = true;
  E_->midiOut = false;
  E_->stepClock = [this](int64_t k){ return clockStepTime(k); };
  for (auto& c : ccIn_) c = -1;
  juce::PropertiesFile::Options po; po.applicationName = "Euclid"; po.filenameSuffix = "settings"; po.folderName = "Euclid"; po.osxLibrarySubFolder = "Application Support";
  props = std::make_unique<juce::PropertiesFile>(po);
  midi.onAny = [this]{ touched(); }; touched(); juce::Desktop::getInstance().addGlobalMouseListener(&fingers_);
  midi.onCc = [this](int cc, int v){ if (cc >= 0 && cc < 128) ccIn_[(size_t)cc] = v; };
  for (auto& c : thruCh_) c = -1;
  midi.onNote = [this](int, int note, int vel, double ms){   // the input thread: to the audio thread (to hear it) and the message thread (to record it)
    if (keyMode.load() == 0) return;
    int a, b, c, d;
    keyFifoA_.prepareToWrite(1, a, b, c, d); if (b > 0){ keyA_[(size_t)a] = { note, vel, ms }; keyFifoA_.finishedWrite(1); }
    keyFifoU_.prepareToWrite(1, a, b, c, d); if (b > 0){ keyU_[(size_t)a] = { note, vel, ms }; keyFifoU_.finishedWrite(1); }
  };
  keyMode = props->getIntValue("keyMode", 0); midi.keyChannel = props->getIntValue("keyCh", 0);
  xyX = props->getIntValue("xyX", XY_FILTER); xyY = props->getIntValue("xyY", XY_TENSION); xyRing = props->getIntValue("xyRing", 0);
  midi.load(*props); showMoves = props->getBoolValue("showMoves", true);
  E_->launchOn = juce::jlimit(0, 2, props->getIntValue("launchOn", Engine::ON_BAR));
  seenStart_ = midi.inStart; seenStop_ = midi.inStop;
  setLink(props->getBoolValue("link", false));
  restoreUserFiles();
  makeSound(sr_);
  readSlots();
  for (auto& f : dataDir().getChildFile("exports").findChildFiles(juce::File::findFiles, false, "*.zip")) f.deleteFile();   // (an export that was shared last time: as big as its files)
 #if JUCE_ANDROID
  for (auto& f : juce::File::getSpecialLocation(juce::File::tempDirectory).findChildFiles(juce::File::findDirectories, false, "euclid-export*")) f.deleteRecursively();   // (one that was cut short: Android closed Euclid)
 #endif
  restoreSamples();
  prepareSlots();
  readSong();
  if (!restoreSession()){ loadPreset(props->getValue("pattern", "Live")); if (json_.empty()) loadPreset("Live"); }   // (a demo that isn't in the app any more)
  { const bool ev = props->getBoolValue("evolve", false); const double dj = props->getDoubleValue("dj", 0); const int rr = props->getIntValue("rollRate", 1);
    edit([ev, dj, rr](Engine& E, Sound& S){ E.evolving = ev; E.rollRate = juce::jlimit(0, 3, rr); S.master.dj = dj; S.master.apply(S.now()); }, false); dirty_ = false;
    undo_.clear(); }
  recThread_.startThread();
  sounds::readMine(dataDir().getChildFile("sounds"), work_); sounds::prepare(work_, sr_); spares();
  if (props->getBoolValue("oscOn", false)) setOsc(true, props->getValue("oscHost"), props->getIntValue("oscPort", 9000), props->getIntValue("oscLead", 30));
  startTimerHz(30);
}
App::~App(){
  stopTimer(); juce::Desktop::getInstance().removeGlobalMouseListener(&fingers_); eui::asleep = eui::calm = false;
  work_.removeAllJobs(true, 4000);
  osc_.reset();
  keepNow(); saveSettings();
  devices.removeAudioCallback(this);
  { bool recording = false; { const juce::SpinLock::ScopedLockType l(recLock_); recording = rec_ != nullptr; } if (recording) toggleRec(); }   // a take in progress: finished, its .mid too
  recThread_.stopThread(2000);
  instance = nullptr;
}

void App::makeSound(double sr){
  auto S = std::make_unique<Sound>(sr, Sound::KitLoader(loadKit));
  S->setDx7Pack(dx7Pack()); S->setUserData(ud_); S->scope = &scope_;
  if (!json_.empty()) S->loadPattern(json_, *E_);
  if (S_){   // a new rate: keep what was changed since the pattern was loaded
    S->rings = S_->rings; S->setKit(S_->kit); S->master.fx = S_->master.fx; S->master.bfx = S_->master.bfx; S->master.dj = S_->master.dj; S->chordBend = S_->chordBend; S->chordWobble = S->master.wobble = S_->chordWobble;
    S->master.rebuildReverb(); S->master.apply(S->now());
  }
  S->sync(*E_);
  reverbSize_ = S->master.fx.size;
  S_ = std::move(S); sr_ = sr;
}

// Where the sound goes and with how much room is Euclid's own business now (0.18.10), not JUCE's page of samples and hertz: what that kept isn't read any more,
// so everybody begins on Automatic. Always 48000: with earbuds in at the first start JUCE took their rate, 96000, and all of the sound was made twice as finely for nothing
void App::startAudio(){
  way_ = props->getValue("wayOut"); roomIs_ = (Room)juce::jlimit(0, 2, props->getIntValue("room", 0));
  props->removeValue("audio");
  startStream();
  devices.addAudioCallback(this);
}
void App::startStream(){
  askStream();
  juce::AudioDeviceManager::AudioDeviceSetup setup; setup.sampleRate = 48000; setup.bufferSize = 1024;   // (on a phone the room is the stream's own: askStream)
  const auto err = devices.initialise(0, 2, nullptr, true, {}, &setup);
  if (err.isNotEmpty()) DBG("audio: " << err);
}
void App::askStream(){   // what the next stream is to be
#if JUCE_ANDROID
  using S = juce::EuclidStream; int id = 0;
  if (way_.isNotEmpty()) for (const auto& w : phone::ways()) if (w.key == way_) id = w.id;   // (gone just now: as Android likes, and there again when it's back)
  S::wanted = id; S::roomy = more_ > 0 && roomIs_ == Room::Auto ? 1 : 0;
  S::nearMs = NEAR_MS[(int)roomIs_]; S::farMs = FAR_MS[(int)roomIs_] << (roomIs_ == Room::Auto ? juce::jlimit(0, 2, more_) : 0);
#endif
}
void App::openSound(){   // opened again, with what's wanted now. The run goes on where it was, and so does a take
  if (micOn_.load() || !devices.getCurrentAudioDevice()) return;
  askStream(); stoodFor_ = 0;
  devices.closeAudioDevice(); devices.restartLastAudioDevice();   // (JUCE's second one alone does nothing while a device is open)
}
void App::setWayOut(const juce::String& key){ if (key == way_) return; way_ = key; more_ = 0; roomAnew_ = true; props->setValue("wayOut", way_); props->saveIfNeeded(); crash::crumb("way out " + key.upToFirstOccurrenceOf(":", false, false)); openSound(); }
void App::setRoom(Room r){ if (r == roomIs_) return; roomIs_ = r; more_ = 0; roomAnew_ = true; props->setValue("room", (int)r); props->saveIfNeeded(); crash::crumb("room " + juce::String((int)r)); openSound(); }
App::SoundNow App::soundNow() const {
  SoundNow n;
#if JUCE_ANDROID
  using S = juce::EuclidStream; const int id = S::device; n.quick = S::quick != 0; n.ms = juce::roundToInt(1000.0 * S::size / std::max(1.0, sr_));
  for (const auto& w : phone::ways()) if (w.id == id) n.where = w.name;
  n.grown = roomIs_ == Room::Auto && (more_ > 0 || n.ms > (n.quick ? NEAR_MS[0] : FAR_MS[0]) + 8);
#else
  n.ms = NEAR_MS[(int)roomIs_]; for (const auto& w : phone::ways()) if (w.key == way_ || n.where.isEmpty()){ n.where = w.name; n.quick = w.quick; if (!w.quick) n.ms = FAR_MS[(int)roomIs_]; if (w.key == way_) break; }
#endif
  return n;
}
void App::watchSound(){   // (the timer's, 30 times a second)
#if JUCE_ANDROID
  // it ran dry: why, in the crash report's crumbs and in Android's log
  if (const int d = dropouts_.load(); d != driesSeen_ || ticks_ % 60 == 0){
    const float b = longBlock_.exchange(0), w = longWait_.exchange(0), g = longGap_.exchange(0);
    if (d > driesSeen_){ const juce::String s = "ran dry (" + juce::String(d) + "): block " + juce::String(b, 1) + " ms, lock " + juce::String(w, 1) + ", gap " + juce::String(g, 1) + ", room " + juce::String(juce::EuclidStream::size.load()); crash::crumb(s); juce::Logger::outputDebugString("Euclid " + s); }
    driesSeen_ = d; }
  if (const int d = juce::EuclidStream::device.load(); d != deviceSeen_){ if (deviceSeen_ >= 0){ more_ = 0; roomier_ = false; } deviceSeen_ = d; }   // (another way out: it begins there as Automatic does)
  if (!devices.getCurrentAudioDevice()){ if (ticks_ % 150 == 0) startStream(); return; }   // (Android gave none at all: again in five seconds)
  if (roomier_.exchange(false) && roomIs_ == Room::Auto){ more_++; crash::crumb("more room for the sound: " + juce::String(more_)); openSound(); }
  if (waysAt_ && juce::Time::getMillisecondCounter() - waysAt_ > 1200){   // something came or went, and Android has had a moment to send the sound there. The one that's wanted is back: to it
    waysAt_ = 0; if (way_.isNotEmpty()) for (const auto& w : phone::ways()) if (w.key == way_ && w.id != juce::EuclidStream::device.load()){ more_ = 0; openSound(); break; } }
  if (const auto b = blocks_.load(); b != blocksSeen_ || hush_ || micOn_.load()){ blocksSeen_ = b; stoodFor_ = 0; }
  else if (++stoodFor_ == 90 || stoodFor_ == 450){ const int s = stoodFor_; crash::crumb("the sound stood still"); openSound(); stoodFor_ = s; }   // (three seconds without a block, and once more after fifteen)
#endif
}

void App::audioDeviceAboutToStart(juce::AudioIODevice* d){
  const double sr = d->getCurrentSampleRate();
  device_ = d; outLat_ = -1;
  scratch_.resize((size_t)std::max(16384, d->getCurrentBufferSizeSamples() * 2));
  outLatUs_ = (int64_t)(1e6 * measureLatency());
  limit_.prepare(sr); xruns_ = 0; sounding_ = 0;
  if (std::fabs(sr - sr_) > 0.5){   // the sound is made anew, and its clock starts again: a run can't go on in time (it stood still, playing nothing), so it stops
    const juce::SpinLock::ScopedLockType l(lock_); if (playing_){ stopUnlocked(); cut_ = true; } makeSound(sr); rePrepare_ = true; }
}
// How long until the block that's being made is heard, in seconds. On a phone the stream measures it, from the next sample it's given to the speaker (so what waits
// in the buffer is in it already); before it knows, as long as its room is
double App::measureLatency(){
  if (!device_) return 0;
  const double sr = std::max(1.0, device_->getCurrentSampleRate()), own = device_->getOutputLatencyInSamples() / sr, ahead = SafetyLimiter::AHEAD / sr;
#if JUCE_ANDROID
  return (own > 0.001 ? own : juce::EuclidStream::size / sr) + ahead;
#else
  return own + device_->getCurrentBufferSizeSamples() / sr + ahead;
#endif
}

// a key, heard straight away on the selected ring's sound and passed through to its MIDI channel
void App::keysAudio(){
  int a, b, c, d; keyFifoA_.prepareToRead(keyFifoA_.getNumReady(), a, b, c, d);
  auto one = [&](const Key& k){
    if (keyMode.load() != 1) return;
    const int i = selA_.load(); if (i < 0 || i >= (int)E_->rings.size()) return;
    const euclid::Ring& t = E_->rings[(size_t)i];
    if (k.vel > 0){
      euclid::NoteEvent e; e.ring = i; e.ch = t.ch; e.note = k.note; e.vel = k.vel; e.at = S_->now() + 0.003; e.dur = 0.3; e.pitched = true; e.grp = e.at; e.rd = E_->stepDur();
      S_->play(e, *E_); live.extra(e);
      const int ch = (t.ch - 1) & 15; midi.now((juce::uint8)(0x90 | ch), (juce::uint8)k.note, (juce::uint8)k.vel); thruCh_[(size_t)k.note] = ch;
    } else if (thruCh_[(size_t)k.note] >= 0){ midi.now((juce::uint8)(0x80 | thruCh_[(size_t)k.note]), (juce::uint8)k.note, 0); thruCh_[(size_t)k.note] = -1; }
  };
  for (int k = 0; k < b; k++) one(keyA_[(size_t)(a + k)]);
  for (int k = 0; k < d; k++) one(keyA_[(size_t)(c + k)]);
  keyFifoA_.finishedRead(b + d);
}
void App::process(float* L, float* R, int n){
  blockNotes_.clear(); blockAt_ = S_->now();
  const double wall = euclid::LiveBus::wallNow();
  if (midi.followClock.load()) followClock();
  if (keyFifoA_.getNumReady()) keysAudio();
  if (linkOn.load()){
    // Link: when this block is heard on Link's clock; the tempo both ways; and, playing, a gentle pull onto Link's beat
    const int64_t host = link.micros() + outLatUs_;
    hostAtBlock_ = host; soundAtBlock_ = S_->now();
    const LinkSync::State st = link.at(host);
    double base = st.tempo;
    if (lastBpm_ > 0 && std::fabs(E_->bpm - lastBpm_) > 1e-6){ link.setTempo(E_->bpm, host); base = E_->bpm; }   // changed here
    double bpm = base;
    if (playing_){
      const double gs = E_->stepCount() - (E_->nextTime() - S_->now()) / E_->stepDur();
      double err = std::fmod(st.beat - gs / 4.0, 4.0); if (err > 2) err -= 4; if (err < -2) err += 4;
      if (std::fabs(err) > 0.008) bpm = base * (1 + juce::jlimit(-0.02, 0.02, err * 0.15));   // within ~4 ms: leave the tempo steady (MIDI clock out follows it)
    }
    E_->bpm = bpm; lastBpm_ = bpm; curBpm_ = base;
  } else { lastBpm_ = 0; curBpm_ = E_->bpm; }
  if (playing_){
    const bool m = midi.mode.load() != MidiOut::Off, local = !m || midi.phoneSound.load();
    E_->midiOut = m;
    const int part = E_->part(), tried = E_->tryingRing();
    E_->handAt = std::max(0.0, blockAt_ - outLatUs_ / 1e6);   // (AUTOMATE: a hand goes with what the ear has by now)
    E_->run(S_->now() + n / sr_ + 0.03 + (m ? std::max(0.0, midi.latencyMs.load()) / 1000 : 0.0), notes_, ccs_);   // early MIDI is never already late
    if (E_->landedSlot >= 0) loads_++; if (E_->landedSlot >= 0 || E_->part() != part) patternGen_++;   // another pattern took over
    if (tried >= 0 && E_->tryingRing() < 0) tryGone_ = true;
    live.scheduled(*E_, notes_);
    const double now = S_->now();
    const int landed = E_->landedSlot;
    const size_t at = landed >= 0 ? std::min(E_->landedAt, notes_.size()) : notes_.size();
    const bool rec = recOn_.load();
    auto send = [&](const euclid::NoteEvent& e){
      if (rec && blockNotes_.size() < blockNotes_.capacity()) blockNotes_.push_back({ e.ring, e.ch, e.note, e.vel, e.at, e.dur });
      if (local) S_->play(e, *E_);
      if (m) midi.note(e.ch, e.note, e.vel, e.at - now, e.hasLen ? e.dur - 0.004 : e.dur * 0.5);
    };
    for (size_t k = 0; k < at; k++) send(notes_[k]);
    if (landed >= 0){   // a Song part or a queued pattern: its sound takes over from its first note on
      E_->landedSlot = -1;
      auto& P = parts_[(size_t)landed];
      if (P.ok){ S_->adopt(P, *E_); P.ok = false; } else S_->sync(*E_);
      landed_ = landed;
    }
    for (size_t k = at; k < notes_.size(); k++) send(notes_[k]);
    if (m){ for (const auto& c : ccs_) midi.cc(c.ch, c.cc, (int)std::round(c.value), c.at - now, c.force); midi.tempo(E_->bpm); midi.voiceCap = E_->harm.cap; }
    notes_.clear(); ccs_.clear();
  }
  const bool may = !playing_ && !recOn_.load() && !micOn_.load() && !latOn_.load() && S_->plays == playsSeen_;
  playsSeen_ = S_->plays; if (!may) silent_ = 0;
  if (silent_ >= REST_AFTER && (away_.load() || still_.load())){ std::fill(L, L + n, 0.f); std::fill(R, R + n, 0.f); resting_ = true; return; }
  resting_ = false; S_->process(L, R, n, *E_);
  if (may){ float top = 0; for (int i = 0; i < n; i++) top = std::max(top, std::max(std::fabs(L[i]), std::fabs(R[i]))); silent_ = top < REST_UNDER ? silent_ + n / sr_ : 0; }
  // the live view: this block's start is heard after the output's delay
  euclid::LiveState& st = live.begin(*E_, blockAt_ - outLatUs_ / 1e6, wall, playing_.load());
  S_->live(st); live.commit();
}

// The audio thread's way into the lock. JUCE's own waits by yielding, and a real-time thread that only yields never lets the
// screen's thread run on the same core: if that one holds the lock, neither gets on (85 to 550 ms of silence, on the Pixel 8).
// So it sleeps a moment between tries, and whoever has the lock can finish.
struct AudioLock {
  const juce::SpinLock& l;
  explicit AudioLock(const juce::SpinLock& k) : l(k) { for (int i = 0; i < 40; i++) if (l.tryEnter()) return; while (!l.tryEnter()) std::this_thread::sleep_for(std::chrono::microseconds(50)); }
  ~AudioLock(){ l.exit(); }
};
void App::audioDeviceIOCallbackWithContext(const float* const* in, int nIn, float* const* out, int nOut, int n,
                                           const juce::AudioIODeviceCallbackContext&){
  const double came = juce::Time::getMillisecondCounterHiRes(); auto most = [](std::atomic<float>& a, double ms){ if ((float)ms > a.load(std::memory_order_relaxed)) a.store((float)ms, std::memory_order_relaxed); };
  if (const double was = wallAtBlock_; was > 0) most(longGap_, came - was);
  wallAtBlock_ = came; blocks_++;
  struct Took { double from; std::atomic<float>& a; decltype(most)& m; ~Took(){ m(a, juce::Time::getMillisecondCounterHiRes() - from); } } took{ came, longBlock_, most };
  if (nOut < 2 && (size_t)n * 2 > scratch_.size()){ for (int c = 0; c < nOut; c++) if (out[c]) juce::FloatVectorOperations::clear(out[c], n); return; }   // (no phone does: never past the end of what's there)
  if (micOn_.load() && nIn > 0){   // recording a sound: the input, before anything else touches the buffers
    const juce::SpinLock::ScopedTryLockType l(micLock_);
    if (l.isLocked() && micOn_.load()){
      const int p = micPos_, k = std::min(n, (int)micL_.size() - p);
      if (k > 0){
        micChans_ = std::min(2, nIn);
        if (p == 0) micNeedT0_ = true;
        if (in[0]) std::copy(in[0], in[0] + k, micL_.begin() + p);
        if (nIn > 1 && in[1]) std::copy(in[1], in[1] + k, micR_.begin() + p);
        micPos_ = p + k;
      }
    }
  }
  const auto t0 = std::chrono::steady_clock::now();
  float* L = nOut > 0 ? out[0] : scratch_.data();
  float* R = nOut > 1 ? out[1] : scratch_.data() + n;
  {
    const double at = juce::Time::getMillisecondCounterHiRes(); const AudioLock l(lock_); most(longWait_, juce::Time::getMillisecondCounterHiRes() - at);
    process(L, R, n);
  }
  if (micNeedT0_ && micPos_ > 0){ micT0_ = blockAt_; micNeedT0_ = false; }   // the capture's first sample, on the sound's clock
  if (latOn_.load()){   // the latency test: a click on the phone at Tp, a note to the device for Ts (sent the way notes are)
    const double t0 = blockAt_;
    for (auto& m : latMarks_){
      for (int i = 0; i < n; i++){ const long k = (long)std::lround((t0 + i / sr_ - m.tp) * sr_); if (k >= 0 && k < (long)latClick_.size()){ L[i] += latClick_[(size_t)k]; R[i] += latClick_[(size_t)k]; } }
      if (!m.sent && m.ts < t0 + n / sr_ + 0.03){ m.sent = true; midi.note(latCh_, latNote_, 120, m.ts - t0, 0.1); }
    }
  }
  if (declick_ > 0){   // a swapped sound: ease from where the old one left off, so its cut doesn't click
    const int d = declick_.load(), k = std::min(n, d); if (d == 256){ easeL_ = lastL_; easeR_ = lastR_; }   // (kept for all of the ease: it goes on over a few blocks when they're short)
    for (int i = 0; i < k; i++){ const float g = (float)(d - i) / 256.f; L[i] += easeL_ * g; R[i] += easeR_ * g; }
    declick_ = d - k;
  }
  if (n > 0){ lastL_ = L[n - 1]; lastR_ = R[n - 1]; }
  if (intoLimiter) for (int i = 0; i < n; i++){ intoLimiter->push_back(L[i]); intoLimiter->push_back(R[i]); }
  limit_.process(L, R, n);   // the last thing before the speaker, and before the recorder: nothing over full scale
  // the times the phone ran out of sound, while there was one: it also misses hundreds in silence, each time Euclid opens and loads
  { float m = 0; for (int i = 0; i < n; i++) m = std::max(m, std::max(std::fabs(L[i]), std::fabs(R[i]))); level_ = m; const bool was = sounding_ > 0; sounding_ = m > 1e-4f && !hush_.load() ? (int)(sr_ / 4) : std::max(0, sounding_ - n);
    if (device_){ const int x = device_->getXRunCount(); if (was){ const int before = dropouts_; countDropouts(x); roomForSound(std::max(0, dropouts_ - before), n); } else xruns_ = std::max(0, x); } }   // (here: the stream can't be closed under us)
  if (device_){   // how far behind the ear is. It wavers by a block from one to the next, so it's smoothed over about a second; another way out (Oboe restarts the stream by itself) is another number, and taken at once
    const double now = measureLatency(), was = outLat_.load(); outLat_ = was < 0 || std::fabs(now - was) > 0.08 ? now : was + (now - was) * std::min(1.0, n / sr_);
    outLatUs_ = (int64_t)(1e6 * outLat_.load());
  }
  if (nOut == 1) for (int i = 0; i < n; i++) L[i] = 0.5f * (L[i] + R[i]);
  for (int c = 2; c < nOut; c++) if (out[c]) juce::FloatVectorOperations::clear(out[c], n);
  {
    const juce::SpinLock::ScopedTryLockType l(recLock_);
    if (l.isLocked() && rec_){
      if (recFrames_ == 0){ takeT0_ = blockAt_ - SafetyLimiter::AHEAD / sr_; takeBpm_ = 0; }   // (what's written was made that long ago)
      if (std::fabs(curBpm_ - takeBpm_) > 0.05 && takeTempos_.size() < takeTempos_.capacity()){ takeTempos_.push_back({ blockAt_, curBpm_ }); takeBpm_ = curBpm_; }
      for (auto& x : blockNotes_) if (takeNotes_.size() < takeNotes_.capacity()) takeNotes_.push_back(x);
      const float* ch[2] = { L, nOut > 1 ? R : L }; rec_->write(ch, n); recFrames_ += n;
    }
  }
  if (const float to = hush_.load() ? 0.f : 1.f; hushG_ != to || to == 0){   // a call or an alarm has the phone's sound. The very last: the run goes on, and a take keeps it
    const float d = (float)(1 / (0.02 * sr_));
    for (int i = 0; i < n; i++){ hushG_ += juce::jlimit(-d, d, to - hushG_); L[i] *= hushG_; if (nOut > 1) R[i] *= hushG_; }
  }
  const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (n / sr_);
  const double w = std::min(1.0, n / (0.4 * sr_)); if (n > 0) cpu_ = (float)(cpu_ + (used - cpu_) * w);   // (by time, not by block: Android asks for a few samples now and then, and one of those said 197 %)
}

// The sound ran dry (on the audio thread): more room for it, by itself. Android's Bluetooth needs far more than a speaker does, and so does a slow or a hot phone
void App::roomForSound(int dry, int frames){
#if JUCE_ANDROID
  using S = juce::EuclidStream; const bool left = S::size.load() < S::capacity.load();
  if (const int d = S::device.load(); deviceHeard_.exchange(d) != d) roomAnew_ = true;   // (a speaker, a cable, Bluetooth: each has its own needs)
#else
  const bool left = false;
#endif
  if (roomAnew_.exchange(false)) room_.anotherWayOut();
  if (roomIs_ != Room::Auto) return;
  const auto ask = room_.ran(dry, frames, sr_, left);
#if JUCE_ANDROID
  if (ask == SoundRoom::More) S::more = 1;
#endif
  if (ask == SoundRoom::Reopen) roomier_ = true;
}
double App::renderOffline(double seconds, std::vector<float>* left){   // (in whole blocks: gives back how much it really was)
  double t = 0; const int B = 256; std::vector<float> L(B), R(B);
  for (; t < seconds; t += (double)B / sr_){ const juce::SpinLock::ScopedLockType l(lock_); process(L.data(), R.data(), B); if (left) left->insert(left->end(), L.begin(), L.end()); }
  return t;
}

// ----- transport -----
void App::play(){
  { const juce::SpinLock::ScopedLockType l(lock_); if (!playUnlocked()) return; }
  wasPlaying_ = true; askSound(true);                          // (after it's playing: whatever Android says, and however long it takes)
  juce::Desktop::getInstance().setScreenSaverEnabled(false);   // the screen stays on while it plays
  phone::askNotice();                                          // (only the first time)
}
bool App::playUnlocked(double atIn, int64_t from){
  if (playing_) return false;
  double at = atIn >= 0 ? atIn : S_->now() + 0.05;
  if (atIn < 0 && linkOn.load() && hostAtBlock_ > 0){   // start on Link's next bar line
    const int64_t want = link.nextBar(hostAtBlock_ + (int64_t)((at - soundAtBlock_) * 1e6));
    at = soundAtBlock_ + (want - hostAtBlock_) / 1e6;
    link.setPlaying(true, want); linkWasPlaying_ = true;
  }
  // a kept seed replays the same run (the rings back where that run began); otherwise a new one each Play
  const bool keep = E_->keepSeed >= 0;
  runSeed_ = keep ? (uint32_t)E_->keepSeed : (uint32_t)juce::Random::getSystemRandom().nextInt();
  E_->start(runSeed_, keep, at, from);
  midi.start(std::max(0.0, at - S_->now()), E_->bpm);
  playing_ = true;
  return true;
}
void App::stop(){
  if (recording() && !recStopAt_) recStopAt_ = juce::Time::getMillisecondCounter() + 600;   // a take ends with the tails
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    if (!playing_) return;
    stopUnlocked();
  }
  juce::Desktop::getInstance().setScreenSaverEnabled(true);
}

// ----- the phone's sound -----
void App::askSound(bool pressed){   // PLAY's, and the timer's (a clock, Link and the end of a song start and stop it too)
  const auto now = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter());
  if (playing_ && heardHere()){
    letGoAt_ = 0;
    if (pressed && (focus_ != Focus::Ours || hush_)){ focus_ = Focus::None; hush_ = false; }   // (PLAY always sounds: asked for anew, also in the middle of a call)
    if (focus_ == Focus::None && (pressed || ticks_ % 30 == 0)) if (const int a = phone::takeSound(); a >= 0) focus_ = a > 0 ? Focus::Ours : Focus::Refused;   // (nobody there to ask: again in a second)
  } else if (focus_ != Focus::None || hush_){
    if (!letGoAt_) letGoAt_ = now;
    const auto t = now - letGoAt_;
    if (t >= GIVE_BACK && (!hush_ || level_ < 1e-4f || t > 20000)){ phone::giveSound(); focus_ = Focus::None; hush_ = false; letGoAt_ = 0; }   // (what still rings after a STOP in a call isn't heard after all)
  }
}
void App::soundTaken(Taken t){
  if (focus_ != Focus::Ours) return;   // (it was on its way when the sound was given back)
  crash::crumb(t == Taken::Away ? "sound lent" : t == Taken::Gone ? "sound gone" : "sound back");
  if (t == Taken::Away) hush_ = true;
  else if (t == Taken::Back){ if (playing_) hush_ = false; backAt_ = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter()); }
  else { focus_ = Focus::Gone; if (playing_ && heardHere()) stop(); }
}

// ----- presets -----
struct Rhythm { const char* name; const char* tag; int p[4][3]; };
static const Rhythm RHYTHMS[] = {
  { "Poly", "16 vs 13", { {16,4,0}, {16,2,4}, {16,9,0}, {13,5,0} } }, { "Four", "house", { {16,4,0}, {16,2,4}, {16,4,2}, {16,3,0} } },
  { "Tresillo", "3 + 3 + 2", { {8,3,0}, {8,2,2}, {8,5,0}, {16,5,3} } }, { "Cinquillo", "Cuba", { {8,5,0}, {16,3,4}, {16,11,0}, {12,5,0} } },
  { "Bossa", "Brazil", { {16,5,0}, {16,2,4}, {16,9,0}, {16,7,2} } }, { "Bemb\xc3\xa9", "12/8", { {12,4,0}, {12,2,3}, {12,7,0}, {12,5,2} } },
  { "Aksak", "2+2+2+3", { {9,4,0}, {9,2,2}, {9,7,0}, {9,5,1} } }, { "Drift", "16 12 10 13", { {16,4,0}, {12,3,2}, {10,7,0}, {13,5,0} } },
  { "Dub", "one drop", { {16,1,8}, {16,1,8}, {16,4,2}, {16,2,4} } }, { "Break", "two-step", { {16,3,6}, {16,2,4}, {16,8,0}, {16,3,9} } },
  { "DnB", "170 BPM", { {16,3,6}, {16,2,4}, {16,11,0}, {16,2,1} } }, { "Cumbia", "Colombia", { {16,2,0}, {16,2,2}, {16,12,0}, {8,3,0} } },
  { "Electro", "808 funk", { {16,3,0}, {16,2,4}, {16,16,0}, {16,5,3} } }, { "DSTEP", "half time", { {16,3,6}, {16,1,8}, {16,6,1}, {16,3,13} } },
  { "Footwork", "160 BPM", { {16,5,4}, {16,2,4}, {16,4,1}, {16,5,2} } } };
juce::StringArray App::rhythms(){
  juce::StringArray s; for (auto& r : RHYTHMS) s.add(juce::String(juce::CharPointer_UTF8(r.name)) + juce::String(juce::CharPointer_UTF8("  \xc2\xb7  ")) + r.tag); return s;
}
void App::applyRhythm(int idx){
  crash::crumb("rhythm " + juce::String(idx));
  if (idx < 0 || idx >= (int)(sizeof(RHYTHMS) / sizeof(RHYTHMS[0]))) return;
  const Rhythm& R = RHYTHMS[idx];
  edit([&R](Engine& E, Sound&){
    for (int i = 0; i < 4 && i < (int)E.rings.size(); i++){ euclid::Ring& t = E.rings[(size_t)i]; t.n = R.p[i][0]; t.k = R.p[i][1]; t.r = R.p[i][2]; t.mode = euclid::Mode::Euclid; E.ringChanged(i); }
  });
  patternName_ = juce::String(juce::CharPointer_UTF8(R.name)); curSlot = -1;
  refresh();
}
void App::loadGenerative(){   // buildGenerative: the same piece, a new tempo, key and progression each time
  int size = 0; const char* d = findResource("Generative.json", size); if (!d) return;
  auto v = juce::JSON::parse(juce::String::fromUTF8(d, size)); if (!v.isObject()) return;
  auto& rnd = juce::Random::getSystemRandom();
  static const int ROOTS[4] = { 9, 2, 4, 7 };
  const int root = ROOTS[rnd.nextInt(4)];
  v.getDynamicObject()->setProperty("bpm", 88 + rnd.nextInt(17));
  if (auto* h = v["harm"].getDynamicObject()){ h->setProperty("seed", rnd.nextInt(0x7fffffff)); h->setProperty("root", root); }
  if (auto* tr = v["tracks"].getArray()) for (auto& t : *tr) if (t["g"].toString() == "stoch") if (auto* o = t.getDynamicObject()) o->setProperty("rt", root);
  loadPattern(juce::JSON::toString(v, true), "Generative", ALL_ASIDE); curSlot = -1;
  edit([](Engine& E, Sound&){ E.setEvolve(true); }, false);
}
juce::StringArray App::demos(){
  return { "Midnight dubbie full", "London culling full", "Broken techno", "Junglist drill", "Breaking dark", "Patch garden" };   // (two whole songs, then a genre each)
}
juce::StringArray App::presets() const {
  juce::StringArray a{ "Empty", "Start", "Jam", "Drone" };
  a.addArray(demos());                                                // the demos: two whole songs, then a genre each
  for (const auto& d : euclid::patchNames()) a.add(juce::String(d));  // the evolving patches: a generator each
  return a;
}
void App::loadPreset(const juce::String& asked){
  const juce::String name = asked == "Live" ? juce::String("Jam") : asked == "Jungle" ? juce::String("Junglist drill") : asked == "Dark breaks" ? juce::String("Breaking dark") : asked;   // (what they were called before; what's saved under an old name keeps it)
  crash::crumb("pattern " + name);
  auto built = euclid::demoNames(); for (const auto& d : euclid::patchNames()) built.push_back(d);
  for (const auto& d : built) if (name == juce::String(d)){   // built fresh, from nothing
    Engine E; Sound S(sr_, Sound::KitLoader(loadKit));
    E.loadPattern("{}"); S.loadPattern(E.savePattern(), E);
    E.start((uint32_t)juce::Random::getSystemRandom().nextInt());
    const auto rnd = euclid::seededRand((uint32_t)juce::Random::getSystemRandom().nextInt());
    const std::string js = euclid::buildDemo(d, E, S, rnd);
    if (!js.empty()){ loadPattern(juce::String::fromUTF8(js.c_str()), name, ALL_ASIDE); curSlot = -1; }
    return;
  }
  if (name == "Drone" || name == "Jam"){   // built fresh each time (a new key, progression and loops), on the pattern there now
    Engine E; Sound S(sr_, Sound::KitLoader(loadKit));
    const std::string cur = currentJson().toStdString();
    if (!cur.empty() && E.loadPattern(cur)){ E.dropParts(); S.loadPattern(cur, E); }
    E.start((uint32_t)juce::Random::getSystemRandom().nextInt());
    const auto rnd = euclid::seededRand((uint32_t)juce::Random::getSystemRandom().nextInt());
    const std::string js = name == "Drone" ? euclid::buildDrone(E, S, rnd) : euclid::buildLive(E, S, rnd);
    if (!js.empty()){ loadPattern(juce::String::fromUTF8(js.c_str()), name, ALL_ASIDE); curSlot = -1; return; }
  }
  const bool empty = name == "Empty";   // Start's rings and sounds, and nothing in them yet
  int size = 0; const char* d = findResource((empty ? juce::String("Start") : name) + ".json", size);
  if (!d && patternsForTests.isDirectory()){ if (const auto f = patternsForTests.getChildFile(name + ".json"); f.existsAsFile()){ loadPattern(f.loadFileAsString(), name, ALL_ASIDE); curSlot = -1; } return; }
  if (!d) return;
  if (!empty){
    const bool on = playing_ && !recording() && !midi.followClock.load() && !linkOn.load();   // (a take, an outside clock and Link go on: the song leads from the next bar. Begun again under a clock, all its steps so far would come at once)
    const auto json = juce::String::fromUTF8(d, size); loadPattern(json, name, ALL_ASIDE); curSlot = -1;
    if (json.contains("\"parts\":") && hasPiece()){ if (on) stop(); playPiece(true, 0); if (on) play(); refresh(); }   // a whole song: it plays as one, from its first section (an A and a B from before there were songs: as ever)
    return;
  }
  auto v = juce::JSON::parse(juce::String::fromUTF8(d, size));
  if (auto* o = v.getDynamicObject()) o->setProperty("name", name);
  if (auto* tr = v["tracks"].getArray()) for (auto& t : *tr) if (auto* o = t.getDynamicObject()) o->setProperty("k", 0);   // (its generators stay: no hits from them yet)
  loadPattern(juce::JSON::toString(v, true), name, ALL_ASIDE); curSlot = -1;
  edit([](Engine& E, Sound&){ if (E.evolving) E.evolveHand = true; }, false);   // (a new piece, not one from before: what's drawn in it evolves too)
}
void App::randomAll(){ cancelPreview(); const auto rnd = euclid::seededRand((uint32_t)juce::Random::getSystemRandom().nextInt()); edit([rnd](Engine& E, Sound&){ E.randomAll(rnd); }); }
void App::randomRing(int i){ cancelPreview(); const auto rnd = euclid::seededRand((uint32_t)juce::Random::getSystemRandom().nextInt()); edit([i, rnd](Engine& E, Sound&){ if (i < (int)E.rings.size()) E.randomRing(i, rnd); }); }
void App::rerollChord(int c){ const auto rnd = euclid::seededRand((uint32_t)juce::Random::getSystemRandom().nextInt()); const bool p = playing_;
  edit([c, rnd, p](Engine& E, Sound&){ if (E.rerollChord(c, rnd, p)) E.harmTouched(false, p); }); }
void App::newProgression(){ const auto rnd = euclid::seededRand((uint32_t)juce::Random::getSystemRandom().nextInt()); const bool p = playing_;
  edit([rnd, p](Engine& E, Sound&){ E.newProgression(rnd); E.harmTouched(true, p); }); }
void App::loadPattern(const juce::String& json, const juce::String& name, int aside){
  cancelPreview();   // (into the undo step goes the pattern as it was)
  if (!loadingUndo_ && !json_.empty()){   // one undo step back to the pattern before (the web app's snapshot)
    Snap w; w.whole = currentJson().toStdString(); w.name = patternName_; w.slot = curSlot; w.aside = aside_;
    undo_.push_back(std::move(w)); if (undo_.size() > 40) undo_.erase(undo_.begin());
  }
  // the heavy part (the sounds, the reverb's impulse) off the lock, in a scratch engine with the same rings; the
  // audio only waits for the engine's own load and a pointer swap. Tails of the old pattern stop (without a click)
  const std::string s = json.toStdString();
  Engine scratch; if (!scratch.loadPattern(s)) return;
  auto next = std::make_unique<Sound>(sr_, Sound::KitLoader(loadKit));
  next->setDx7Pack(dx7Pack()); next->setUserData(ud_); next->scope = &scope_;
  next->loadPattern(s, scratch); next->sync(scratch);
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    if (!E_->loadPattern(s)) return;
    json_ = s; patternName_ = name; patternGen_++; loads_++;
    for (auto& t : E_->rings) t.solo = false;   // a solo belongs to what was playing: in another pattern every ring is heard, but for its own mutes
    next->continueFrom(*S_);
    syncSampleTrim(); aside_ = aside; applySamples(*next);
    std::swap(S_, next);
    S_->sync(*E_);
    reverbSize_ = S_->master.fx.size;
    declick_ = 256;
    sel = juce::jlimit(0, std::max(1, (int)E_->rings.size()) - 1, sel);
  }
  next.reset();   // the old sound, freed here and not on the audio thread
  if (props) props->setValue("pattern", name);
  dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter();
  refresh();
}
void App::setReverbSize(double size){
  auto c = S_->master.makeReverb(size);   // reads only the rate
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    S_->master.fx.size = size; reverbSize_ = size;
    c = S_->master.swapReverb(std::move(c));
    S_->master.apply(S_->now());
  }
  c.reset();
  dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter();
  refresh();
}

// ----- editing and undo -----
App::Snap App::snap() const {
  Snap s{ E_->rings, S_->rings, E_->harm, E_->bpm, S_->kit };
  s.aside = aside_; s.parts = E_->partsKept();
  if (preview_.on && preview_.load == loads_){ const auto i = (size_t)preview_.ring; if (i < s.rings.size() && E_->tryingRing() == preview_.ring) s.rings[i] = preview_.t; if (i < s.snd.size()) s.snd[i] = preview_.s; }
  return s;
}
void App::gesture(){
  const juce::SpinLock::ScopedLockType l(lock_);
  pushUndo(snap());
}
void App::edit(const std::function<void(Engine&, Sound&)>& f, bool undoable, bool plays){
  touched(); if (undoable) gesture();
  dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter();
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    const bool ev = plays && E_->evolving; std::vector<euclid::Ring> was; euclid::Harmony h; if (ev){ was = E_->rings; h = E_->harm; }
    f(*E_, *S_);
    if (ev && E_->evolving) E_->touchedSince(was, h);   // yours now, not only Evolve's: those blocks keep it
    S_->sync(*E_);
  }
  refresh();
}
void App::quiet(const std::function<void(std::vector<euclid::Ring>&)>& f){
  struct Was { int id; bool mute, solo; }; std::vector<Was> was, now;
  read([&](const Engine& E, const Sound&){ for (auto& t : E.rings) was.push_back({ t.id, t.mute, t.solo }); });
  edit([&](Engine& E, Sound&){ f(E.rings); E.tidy(); for (auto& t : E.rings) now.push_back({ t.id, t.mute, t.solo }); }, false);
  auto put = [&](euclid::Ring& t){ for (size_t i = 0; i < std::min(was.size(), now.size()); i++) if (now[i].id == t.id){ if (now[i].mute != was[i].mute) t.mute = now[i].mute; if (now[i].solo != was[i].solo) t.solo = now[i].solo; } };
  int part = 0; read([&](const Engine& E, const Sound&){ part = E.part(); });
  for (auto& s : undo_) if (s.parts.part == part) for (auto& t : s.rings) put(t);   // (a mute belongs to its part)
  if (previewing()) put(preview_.t);
}
bool App::removeMine(int k){
  cancelPreview(); Snap s; s.mine = sounds::takeMine(k); s.mineAt = k; if (s.mine.isEmpty()) return false;
  pushUndo(std::move(s)); refresh(); return true;
}
void App::undo(){
  cancelPreview();
  if (undo_.empty()) return;
  Snap s = std::move(undo_.back()); undo_.pop_back();
  if (s.mine.isNotEmpty()){ sounds::putMine(s.mineAt, s.mine); refresh(); return; }
  { std::vector<int> other; read([&](const Engine&, const Sound& S){ for (size_t i = 0; i < s.snd.size() && i < S.rings.size(); i++) if (s.snd[i].hasSyn != S.rings[i].hasSyn || (s.snd[i].hasSyn && s.snd[i].syn.k != S.rings[i].syn.k)) other.push_back((int)i); });
    if (s.whole.empty()) for (int i : other) readySound(i); }   // back to another engine: no click either
  if (!s.whole.empty()){ loadingUndo_ = true; loadPattern(juce::String::fromUTF8(s.whole.c_str()), s.name, s.aside); loadingUndo_ = false; curSlot = s.slot; return; }
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    E_->rings = s.rings; S_->rings = s.snd; E_->harm = s.harm; E_->bpm = s.bpm; E_->partsBack(s.parts); if (S_->kit != s.kit) S_->setKit(s.kit); S_->sync(*E_); aside_ = s.aside;
    sel = juce::jlimit(0, std::max(1, (int)E_->rings.size()) - 1, sel);
  }
  dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter();   // (kept as any change is: until 0.19.0 what was undone came back after Euclid was closed)
  refresh();
}

// ----- another engine for a ring while it plays -----
void App::spares(){
  if (spareState_.load() == 0){ spareState_ = 1; work_.addJob([this, sr = sr_]{ spare_ = Sound::makeSpare(sr); spareState_ = 2; }); }
  const auto now = juce::Time::getMillisecondCounter();
  for (int i = 0; i < euclid::MAX_RINGS; i++){   // done with: once nothing of it sounds any more
    if (!spareAt_[(size_t)i] || now - spareAt_[(size_t)i] < 2000 || (preview_.on && preview_.ring == i)) continue;
    std::unique_ptr<Sound::Spare> back;           // (freed out here)
    { const juce::SpinLock::ScopedLockType l(lock_); if (!S_->spareQuiet(i)) continue; back = S_->swapSpare(i, nullptr); }
    spareAt_[(size_t)i] = 0;
  }
  for (int i = 0; i < euclid::MAX_RINGS; i++) if (fxFading_[(size_t)i]){
    std::unique_ptr<euclid::FxChain> gone; { const juce::SpinLock::ScopedLockType l(lock_); gone = S_->fxFaded(i); }
    if (gone) fxFading_[(size_t)i] = false;
  }
  if (ticks_ % 15 == 0){ std::unique_ptr<euclid::StereoConvolver> gone; const juce::SpinLock::ScopedLockType l(lock_); gone = S_->master.fadedReverb(); std::swap(gone, reverbGone_); }
  if (ticks_ % 15 == 1) reverbGone_.reset();   // (a reverb of another size, faded: freed off the lock)
}
// (some effects take far too long to make for the audio to wait for: a delay's tape, a cloud's memory. The rings' sounds
// are only ever written on this thread, so they can be read here without the lock)
std::unique_ptr<euclid::FxChain> App::effects(int i, const euclid::RingSound& s){
  if (i < 0 || i >= (int)S_->rings.size()) return nullptr;
  const auto& live = S_->rings[(size_t)i]; bool same = true;
  for (size_t k = 0; k < 3; k++) same = same && s.insOn[k] == live.insOn[k] && (!s.insOn[k] || s.ins[k].k == live.ins[k].k);
  if (same) return nullptr;
  std::array<const euclid::InsSlot*, 3> sl{}; for (size_t k = 0; k < 3; k++) if (s.insOn[k]) sl[k] = &s.ins[k];
  return euclid::FxChain::make(sl, S_->sampleRate());
}
void App::readySound(int i){
  if (i < 0 || i >= euclid::MAX_RINGS) return;
  spareAt_[(size_t)i] = juce::jmax(1u, juce::Time::getMillisecondCounter());
  { const juce::SpinLock::ScopedLockType l(lock_); if (S_->hasSpare(i)) return; }
  std::unique_ptr<Sound::Spare> s;
  if (spareState_.load() == 2){ s = std::move(spare_); spareState_ = 0; }
  if (!s || s->sr != sr_) s = Sound::makeSpare(sr_);   // (none yet, or for another rate: made here, and still not on the audio thread)
  const juce::SpinLock::ScopedLockType l(lock_); s = S_->swapSpare(i, std::move(s)); S_->sync(*E_);
}

// ----- hearing a change before keeping it -----
bool App::beginPreview(int ring){
  cancelPreview();
  const juce::SpinLock::ScopedLockType l(lock_);
  if (ring < 0 || ring >= (int)E_->rings.size() || ring >= (int)S_->rings.size()) return false;
  preview_.t = E_->rings[(size_t)ring]; preview_.s = S_->rings[(size_t)ring];
  preview_.ring = ring; preview_.gen = patternGen_; preview_.load = loads_; preview_.runs = E_->runs(); preview_.on = true; previewId_++;
  E_->tryOn(ring, std::make_shared<const euclid::Ring>(preview_.t)); tryGone_ = false;
  return true;
}
void App::hear(const euclid::Ring& t){
  euclid::Ring r = t;   // copied here, swapped in under the lock, and the one it replaces freed here too: the audio never waits for either
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    if (!previewing() || preview_.ring >= (int)E_->rings.size()) return;
    euclid::Ring& live = E_->rings[(size_t)preview_.ring];
    r.id = live.id; r.hn = live.hn; r.mute = live.mute; r.solo = live.solo;   // (the run goes on counting its hits; M and S are whoever's finger is on them)
    std::swap(live, r);
    E_->ringChanged(preview_.ring);
  }
  refresh();
}
void App::hearEdit(const std::function<void(Engine&, Sound&)>& f, const euclid::RingSound* as){
  if (!previewing()) return;
  auto fx = effects(preview_.ring, as ? *as : preview_.s);
  euclid::Ring r = preview_.t; euclid::RingSound snd = preview_.s;   // (copied and freed out here, as in hear)
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    const size_t i = (size_t)preview_.ring; if (!previewing() || i >= E_->rings.size() || i >= S_->rings.size()) return;
    r.hn = E_->rings[i].hn; std::swap(E_->rings[i], r); std::swap(S_->rings[i], snd);
    if (fx){ fx = S_->swapFx((int)i, std::move(fx)); fxFading_[i] = true; }
    f(*E_, *S_); E_->ringChanged(preview_.ring); S_->sync(*E_);
  }
  refresh();
}
static euclid::Mode another(euclid::Mode m){ return m == Mode::Reply ? Mode::Euclid : Mode::Reply; }
void App::cancelPreview(){
  if (!preview_.on) return;
  preview_.on = false;
  euclid::Ring r = std::move(preview_.t); euclid::RingSound snd = std::move(preview_.s);
  auto fx = preview_.load == loads_ ? effects(preview_.ring, snd) : nullptr;
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    const int i = preview_.ring;
    const bool there = E_->tryingRing() == i; E_->tryOn(-1, nullptr);
    if (preview_.load == loads_ && i < (int)E_->rings.size() && i < (int)S_->rings.size()){
      if (!there){ const auto& now = E_->rings[(size_t)i]; E_->takePatOf(r, now); r.mute = now.mute; r.solo = now.solo; }   // (on another block meanwhile: that one stays as it is, the ring's own things and its sound come back)
      // Play pressed meanwhile: the run remembers its rings as they were then, this one as it was heard. An edit makes it forget
      if (preview_.runs != E_->runs()) E_->setMode(i, another(E_->rings[(size_t)i].mode));
      r.hn = E_->rings[(size_t)i].hn;
      if (fx){ fx = S_->swapFx(i, std::move(fx)); fxFading_[(size_t)i] = true; }
      std::swap(E_->rings[(size_t)i], r); std::swap(S_->rings[(size_t)i], snd);
      E_->ringChanged(i); S_->sync(*E_);
    }
  }
  refresh();
}
bool App::keepPreview(){
  if (!preview_.on) return false;
  if (!previewing()){ cancelPreview(); return false; }
  bool ok = false; Snap before; euclid::Ring heard;
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    const int i = preview_.ring;
    if (previewing() && i < (int)E_->rings.size()){
      euclid::Ring& live = E_->rings[(size_t)i];
      before = snap();
      const Mode m = live.mode;
      if (m != preview_.t.mode){   // the generator chosen, as the engine does it (what it forgets with it), and then what was heard, step for step
        heard = live; std::swap(live, preview_.t);
        E_->setMode(i, m); std::swap(live, heard);
      }
      E_->ringChanged(i); E_->touchedRing(i); E_->tryOn(-1, nullptr); S_->sync(*E_);
      ok = true;
    }
  }
  if (!ok){ cancelPreview(); return false; }         // (it went to another block just now)
  preview_.on = false;
  if (ok){ pushUndo(std::move(before)); dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter(); }
  refresh();
  return ok;
}
std::array<euclid::Ring, App::GENS> App::withGenerators(int i, const std::array<euclid::Mode, GENS>& modes){
  std::array<euclid::Ring, GENS> out;
  if (!genLab_) genLab_ = std::make_unique<Engine>();
  Engine& X = *genLab_; std::vector<euclid::Ring> rings;
  read([&](const Engine& E, const Sound&){ rings = E.rings; X.globals = E.globals; X.flowOn = E.flowOn; });
  if (i < 0 || i >= (int)rings.size()) return out;
  // dice of its own, the same for this ring all through a run: opened again, the tiles show the same patterns
  X.start(runSeed_ ^ ((uint32_t)rings[(size_t)i].id * 0x9E3779B1u));
  X.rings = rings;
  for (size_t k = 0; k < modes.size(); k++){ X.rings[(size_t)i] = rings[(size_t)i]; X.setMode(i, modes[k]); X.ringChanged(i); out[k] = X.rings[(size_t)i]; }
  return out;
}
std::vector<App::Ahead> App::ahead(int i, const std::vector<euclid::Ring>& as){
  std::vector<Ahead> out(as.size()); std::unique_ptr<Engine> base;
  read([&](const Engine& E, const Sound&){ if (i >= 0 && i < (int)E.rings.size()) base = std::make_unique<Engine>(E); });
  if (!base) return out;
  base->stepClock = nullptr; base->song.on = base->piece.on = false; base->evolving = false; base->pendingSlot = base->pendingScene = -1; base->fillAll = false;
  for (auto& t : base->rings) t.solo = t.roll = false;
  if (!playing_) base->start(runSeed_, false, 0);
  std::vector<euclid::CcEvent> cc;
  for (size_t k = 0; k < as.size(); k++) for (bool beats : { false, true }){
    Engine X(*base); euclid::Ring& t = X.rings[(size_t)i]; const int id = t.id, hn = t.hn;
    t = as[k]; t.id = id; t.hn = hn; t.mute = t.solo = t.roll = false;
    if (beats){ if (t.mode != Mode::Euclid) t.mode = Mode::Grid; t.im = 0; t.n = 16; t.k = 4; t.r = 0; t.spd = 1; for (int j = 0; j < t.n; j++){ t.cells[(size_t)j] = euclid::Cell(); t.cells[(size_t)j].on = j % 4 == 0; } }
    X.ringChanged(i);
    Ahead& A = out[k]; A.from = X.stepCount(); A.beats = beats; A.notes.clear();
    std::vector<euclid::NoteEvent> ev; X.run(X.nextTime() + (Ahead::STEPS - 0.5) * 60 / X.bpm / 4, ev, cc);
    for (auto& e : ev) if (e.ring == i && e.gs >= A.from) A.notes.push_back(e);
    if (!A.notes.empty()) break;
  }
  return out;
}
void App::tapStep(Engine& E, int i, int s){
  if (i < 0 || i >= (int)E.rings.size() || s < 0 || s >= E.rings[(size_t)i].n || s >= STEPS_MAX) return;
  const euclid::Ring& t = E.rings[(size_t)i];
  if (t.mode != Mode::Grid && t.mode != Mode::Reply && !E.stepHit(t, s)){
    // (one that draws, at a low density, may only have nothing just now: that one stays)
    const double amount = t.mode == Mode::Stoch ? t.so.d : t.mode == Mode::Turing ? t.tu.d : t.mode == Mode::Map ? t.mp.d : t.mode == Mode::Chaos ? t.lg.d : 0;
    bool none = amount < 0.005; for (int j = 0; j < t.n && none; j++) none = !E.genHit(t, j);
    if (none) E.setMode(i, Mode::Grid);
  }
  E.toggleStep(i, s);
}
App::Picture App::picture(const Engine& E, const euclid::Ring& t, int bar){
  Picture P;
  if (t.mode != Mode::Reply){
    P.n = juce::jlimit(1, (int)STEPS_MAX, t.n);
    const auto& w = Engine::metricWeights(P.n);
    for (int j = 0; j < P.n; j++){
      if (!E.stepHit(t, j)) continue;
      const Cell& c = t.cells[(size_t)j];
      double v = t.mode == Mode::Grid || c.pin > 0 ? c.vel : Engine::sqMode(t) && j < (int)t.sq.size() ? t.sq[(size_t)j].vel : 100;
      if (t.ac > 0) v *= Engine::accentGain(t.ac, w[(size_t)j]);
      P.v[(size_t)j] = (float)juce::jlimit(0.05, 1.0, v / 127.0);
    }
    return P;
  }
  // an answer: what the ring it answers plays in a bar, its lag back, turned as the answer turns it
  P.n = 16;
  const int src = t.rp.src; if (src < 0 || src >= (int)E.rings.size() || E.rings[(size_t)src].id == t.id) return P;
  const euclid::Ring& s = E.rings[(size_t)src];
  const int from = juce::jmax(0, bar - t.rp.lag) * 16;
  if (s.mode == Mode::Reply) return P;   // (an answer to an answer: only the run knows)
  const Picture q = picture(E, s); const double spd = s.spd ? s.spd : 1;
  for (int g = 0; g < 16; g++){
    const double p0 = (from + g) * spd;
    for (int64_t k = (int64_t)std::ceil(p0 - 1e-9); (double)k < p0 + spd - 1e-9; k++){
      const float v = q.v[(size_t)juce::jlimit(0, (int)STEPS_MAX - 1, E.ringPos(s, k))];
      const int at = t.rp.fx == "rev" ? 15 - g : g;
      P.v[(size_t)at] = juce::jmax(P.v[(size_t)at], t.rp.fx == "thin" ? v * 0.5f : v);   // (thin: each comes back half the time)
    }
  }
  return P;
}
bool App::keepRing(int i){
  cancelPreview();
  const double h = heardNow(); bool ok = false; Snap before;
  { const juce::SpinLock::ScopedLockType l(lock_); before = snap(); ok = E_->keepThat(i, h); if (ok){ E_->touchedRing(i); S_->sync(*E_); } }
  if (ok){ pushUndo(std::move(before)); dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter(); }
  refresh();
  return ok;
}

void App::select(int i){ if (preview_.on && i != preview_.ring) cancelPreview(); sel = juce::jlimit(0, std::max(0, (int)view.rings.size() - 1), i); selA_ = sel; refresh(); }

void App::randomize(){   // Random as on the web app's Perform page: every ring that isn't muted varies; Back undoes it
  cancelPreview();
  const auto seed = (uint32_t)juce::Random::getSystemRandom().nextInt();
  edit([seed](Engine& E, Sound&){ E.randomPerform(seed); }, false);
}
void App::randomBack(){
  cancelPreview(); bool all = false, ok = false; Snap before;
  { const juce::SpinLock::ScopedLockType l(lock_); all = E_->backIsEvolve(); if (all) before = snap(); }   // (back to when Evolve was turned on takes what was played in since: Undo has it)
  edit([&ok](Engine& E, Sound&){ ok = E.randomBack(); }, false); if (all && ok) pushUndo(std::move(before));
}
void App::setEvolve(int bars){ edit([bars](Engine& E, Sound&){ E.setEvolve(bars > 0, bars > 0 ? bars : 4, bars > 0); }, false); }
void App::scene(int i, bool capture){
  cancelPreview();
  const bool p = playing_;
  if (i == view.parts){ newPart(); return; }
  if (!capture) edit([i, p](Engine& E, Sound&){ E.goPart(i, p); }, false, false);
}
// ----- parts and the song made of them (core.h) -----
int App::newPart(){ cancelPreview(); int n = -1; edit([&n](Engine& E, Sound&){ n = E.newPart(); }, true, false); return n; }
void App::goPart(int i){ cancelPreview(); const bool p = playing_; edit([i, p](Engine& E, Sound&){ E.goPart(i, p); }, false, false); }
bool App::partBack(int i){ cancelPreview(); bool ok = false; edit([&ok, i](Engine& E, Sound&){ ok = E.partBack(i); }, true, false); return ok; }
int App::copyPart(int i){ cancelPreview(); int n = -1; edit([&n, i](Engine& E, Sound&){ n = E.copyPart(i); }, true, false); return n; }
int App::newPartAt(int s){   // a copy of what section s plays, there in its place
  cancelPreview(); int n = -1;
  edit([&n, s](Engine& E, Sound&){ if (s < 0 || s >= (int)E.piece.rows.size()) return;
    auto w = E.piece.rows[(size_t)s]; const size_t had = E.piece.rows.size(); n = E.copyPart(w.p); if (n < 0) return;
    if (E.piece.rows.size() > had) E.piece.rows.pop_back();   // (a copy brings a section of its own along)
    w.p = n; w.m = -1; E.setSection(s, w); }, true, false);
  return n;
}
bool App::deletePart(int i){ cancelPreview(); bool ok = false; edit([&ok, i](Engine& E, Sound&){ ok = E.deletePart(i); }, true, false); return ok; }
euclid::Piece App::piece(){ const juce::SpinLock::ScopedLockType l(lock_); return E_->piece; }
void App::setSection(int i, const euclid::Section& s, bool undoable){
  euclid::Section w = s; w.b = juce::jlimit(1, 64, w.b); w.k = juce::jlimit(-12, 12, w.k);
  edit([i, w](Engine& E, Sound&){ if (E.hasScene(w.p)) E.setSection(i, w); }, undoable, false);
}
int App::addSection(int at, const euclid::Section& s){ int k = -1; edit([&k, at, s](Engine& E, Sound&){ k = E.addSection(at, s); }, true, false); return k; }
void App::moveSection(int from, int to, bool undoable){ edit([from, to](Engine& E, Sound&){ E.moveSection(from, to); }, undoable, false); }
bool App::deleteSection(int i){ bool ok = false; edit([&ok, i](Engine& E, Sound&){ ok = E.deleteSection(i); }, true, false); return ok; }
void App::setPieceLoop(bool loop){ edit([loop](Engine& E, Sound&){ E.piece.loop = loop; }, true, false); }
void App::playPiece(bool on, int from){
  cancelPreview(); if (on && view.songOn){ auto s = song(); s.on = false; setSong(s); }   // one of the two leads
  const bool p = playing_; edit([on, from, p](Engine& E, Sound&){ E.playPiece(on, p, from); }, false, false);
}
// ----- LIVE -----
void App::launch(int ring, int what){ cancelPreview(); const bool p = playing_; edit([ring, what, p](Engine& E, Sound&){ E.launch(ring, what, p); }, false, false); }
void App::dice(){ cancelPreview(); const bool p = playing_; const auto seed = (juce::uint32)juce::Random::getSystemRandom().nextInt(); edit([p, seed](Engine& E, Sound&){ E.dice(seed, p); }, false, false); }
void App::together(){   // (an Undo step when it takes a ring's BY ITSELF away)
  cancelPreview(); const bool p = playing_; bool any = false; read([&](const Engine& E, const Sound&){ for (auto& s : E.self) any = any || s.how != euclid::ByItself::HAND; }); edit([p](Engine& E, Sound&){ E.together(p); }, any, false);
}
void App::takeOver(){ cancelPreview(); const bool p = playing_; edit([p](Engine& E, Sound&){ if (p) E.takeOver(); else E.playPiece(false, false); }, false, false); }
void App::setLaunchOn(int k){ k = juce::jlimit(0, 2, k); { const juce::SpinLock::ScopedLockType l(lock_); E_->launchOn = k; } if (props) props->setValue("launchOn", k); }
int App::launchOn() const { const juce::SpinLock::ScopedLockType l(lock_); return E_->launchOn; }
bool App::keepPlayed(){
  cancelPreview(); if (view.playedBars < 1) return false;
  const bool p = playing_; bool ok = false; edit([&ok, p](Engine& E, Sound&){ ok = E.keepPlayed(p); }, true, false); return ok;
}

// ----- recording -----
void App::sayNoRoom(const juce::String& title, const juce::String& what){
  noRoom_ = juce::AlertWindow::showScopedAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::NoIcon).withTitle(title).withMessage(juce::String(whole::NO_ROOM) + ". " + what).withButton("OK"), nullptr);
}
void App::toggleRec(){
  std::vector<TakeNote> notes; std::vector<std::pair<double, double>> tempos; double t0 = 0, secs = 0; juce::File wavFile;
  {
    const juce::SpinLock::ScopedLockType l(recLock_);
    if (rec_){
      rec_.reset(); recOn_ = false;
      notes.swap(takeNotes_); tempos.swap(takeTempos_); t0 = takeT0_; secs = recFrames_ / sr_; wavFile = lastRecording;
    }
  }
  if (wavFile != juce::File()){   // stopped: the notes beside the WAV, and room for the next take
    takeNotes_.reserve(1 << 17); takeTempos_.reserve(1024);
    if (secs > 0){ writeTakeMidi(wavFile, std::move(notes), std::move(tempos), t0, secs); takeSaved = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter()); }
    return;
  }
  const auto dir = takesDir();
  if (const auto room = dir.getBytesFreeOnVolume(); room > 0 && room < REC_ROOM + 10000000){ sayNoRoom("Record", "Nothing is recorded."); return; }
  auto f = dir.getNonexistentChildFile("euclid-" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S"), ".wav");
  auto os = f.createOutputStream();
  if (!os) return;
  juce::WavAudioFormat wav;
  auto* w = wav.createWriterFor(os.get(), sr_, 2, 24, {}, 0);
  if (!w) return;
  os.release();   // the writer owns it now
  auto writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(w, recThread_, 1 << 15);
  recStopAt_ = 0;
  const juce::SpinLock::ScopedLockType l(recLock_);
  takeNotes_.clear(); takeTempos_.clear(); takeT0_ = -1;
  recFrames_ = 0; lastRecording = f; recOn_ = true; takeFull = false;
  rec_ = std::move(writer);
  if (!playing_) play();   // Rec starts Play, as on the web app
}
// the take's notes as a .mid lined up with its WAV: tick 0 is the WAV's first sample (the web app's take.mid)
void App::writeTakeMidi(const juce::File& wavFile, std::vector<TakeNote> notes, std::vector<std::pair<double, double>> tempos, double t0, double secs){
  if (tempos.empty()) tempos.push_back({ t0, view.bpm > 0 ? view.bpm : 120.0 });
  tempos.front().first = t0;
  struct Seg { double time, bpm; int64_t tick; };
  std::vector<Seg> segs; const double P = euclid::SMF_PPQ;
  for (auto& [time, bpm] : tempos){
    if (segs.empty()){ segs.push_back({ time, bpm, 0 }); continue; }
    const Seg& b = segs.back(); segs.push_back({ time, bpm, (int64_t)std::llround(b.tick + (time - b.time) * b.bpm / 60 * P) });
  }
  auto segAt = [&](double at) -> const Seg& { size_t k = 0; while (k + 1 < segs.size() && segs[k + 1].time <= at) k++; return segs[k]; };
  auto tickAt = [&](double at){ const Seg& g = segAt(at); return (int64_t)std::llround(g.tick + (at - g.time) * g.bpm / 60 * P); };
  int nRings = 0; std::vector<std::string> names;
  read([&](const Engine& E, const Sound& S){ nRings = (int)E.rings.size(); for (int i = 0; i < nRings; i++) names.push_back(ringName(i, E.rings[(size_t)i], S).toStdString()); });
  std::vector<euclid::MidiTrack> trks((size_t)nRings);
  for (int i = 0; i < nRings; i++) trks[(size_t)i].name = names[(size_t)i];
  int64_t end = 0;
  for (auto& n : notes){
    if (n.at < t0 || n.ring < 0 || n.ring >= nRings) continue;
    const int64_t tick = tickAt(n.at), dur = std::max<int64_t>(4, (int64_t)std::llround(n.dur * 0.5 * segAt(n.at).bpm / 60 * P));
    const uint8_t ch = (uint8_t)((n.ch - 1) & 15), nt = (uint8_t)juce::jlimit(0, 127, n.note);
    trks[(size_t)n.ring].ev.push_back({ tick, { (uint8_t)(0x90 | ch), nt, (uint8_t)juce::jlimit(1, 127, n.vel) } });
    trks[(size_t)n.ring].ev.push_back({ tick + dur, { (uint8_t)(0x80 | ch), nt, 0 } });
    end = std::max(end, tick + dur);
  }
  std::vector<std::pair<int64_t, double>> tp; for (auto& g : segs) tp.push_back({ g.tick, g.bpm });
  const auto bytes = euclid::smfFile(trks, tp, std::max(end, tickAt(t0 + secs)));
  whole::write(wavFile.withFileExtension("mid"), bytes.data(), bytes.size());
}
juce::File App::takesDir(){
  auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Euclid");
  if (!dir.createDirectory() || !dir.hasWriteAccess())   // shared Documents not writable here: the app's own folder
    dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Recordings");
  dir.createDirectory(); return dir;
}
std::unique_ptr<ExportSource> App::exportSource(){
  cancelPreview();
  auto X = std::make_unique<ExportSource>(); X->json = currentJson().toStdString();
  juce::StringArray called; std::array<bool, euclid::MAX_RINGS> alone{};
  read([&](const Engine& E, const Sound& S){ for (int i = 0; i < (int)E.rings.size(); i++){ called.add(ringName(i, E.rings[(size_t)i], S)); alone[(size_t)i] = S.ownKitSound(i); } X->E = E; X->rings = S.rings; X->kit = S.kit; X->fx = S.master.fx; X->dj = S.master.dj; X->keep = E.keepSeed >= 0; X->seed = X->keep ? (uint32_t)E.keepSeed : runSeed_ ? runSeed_ : (uint32_t)juce::Random::getSystemRandom().nextInt(); });
  X->sr = sr_; X->name = patternName().isEmpty() ? juce::String("Euclid") : patternName(); X->dx7 = dx7Pack(); X->ud = ud_; X->loader = Sound::KitLoader(loadKit);
  for (auto& s : samples_) X->own.push_back({ s.buf, s.start, s.end }); X->aside = slotAside_; X->piece = hasPiece();
  for (int i = 0; i < SLOTS && i < (int)X->slots.size(); i++) X->slots[(size_t)i] = slotJson_[(size_t)i].toStdString();
  for (int i = 0; i < (int)X->E.rings.size(); i++){   // what each one does, for whoever opens the files: its part, or its model, or the kit's drum
    const auto& t = X->E.rings[(size_t)i]; const auto* s = i < (int)X->rings.size() ? &X->rings[(size_t)i] : nullptr; juce::String nm;
    if (t.role == "bass") nm = "Bass"; else if (t.role == "chord") nm = "Chords"; else if (t.role == "arp") nm = "Arp"; else if (t.role == "melody") nm = "Melody";
    else if (s && s->hasSyn) nm = s->syn.k == "beads" ? juce::String("Grains") : sounds::models(s->syn.k)[s->syn.m];
    else if (s && s->custom) nm = "Sample"; else nm = kitName(i, X->kit, alone[(size_t)i]);
    X->ringNames.push_back((nm.isEmpty() || !t.name.empty() ? called[i] : nm).toStdString());   // (your own name for it, before any of these)
  }
  return X;
}
bool App::hasPiece(){ bool has = false; read([&](const Engine& E, const Sound&){ has = E.piece.rows.size() > 1 || (E.piece.rows.size() == 1 && !(E.piece.rows[0] == euclid::Section())); }); return has; }
bool App::canExportSong(){ if (hasPiece()) return true; for (auto& r : song().rows) if (slotUsed(r.p)) return true; return false; }
Exporter* App::startExport(const ExportSpec& spec, juce::File folder){
  exporter.reset(); auto X = exportSource(); { const auto P = exportPlan(spec); X->seconds = P.seconds; X->tracks = P.tracks; }
  if (folder == juce::File()){ const auto dir = takesDir(); const auto nm = juce::File::createLegalFileName(X->name + (spec.song ? " song" : "")); folder = dir.getChildFile(nm); for (int k = 2; folder.exists(); k++) folder = dir.getChildFile(nm + " (" + juce::String(k) + ")"); }
  exporter = std::make_unique<Exporter>(std::move(X), spec, folder); exporter->startThread(juce::Thread::Priority::low); return exporter.get();
}
juce::String App::songsWay(int bars, bool made){
  bool dice = false, open = false; read([&](const Engine& E, const Sound&){ open = E.pieceLength() < 0; dice = E.pieceDice(); }); if (!hasPiece() || (!open && !dice)) return {};
  const juce::String n = (open && dice && !made ? "up to " : "") + juce::String(bars) + (bars == 1 ? " bar" : " bars"); return dice ? "This song goes its own way each time. This is one take, " + n + "." : "This song goes round without an end. This is " + n + " of it.";
}
App::ExportPlan App::exportPlan(const ExportSpec& spec){
  ExportPlan P; std::set<int> rings; bool fx[3] = {};
  auto sends = [&](const Ring& t, double d, double r, double b){   // (a modulation can open one that's shut)
    fx[0] |= d > 0; fx[1] |= r > 0; fx[2] |= b > 0;
    for (auto& m : t.mod.routes) if (!m.x){ fx[0] |= m.d == "a.sd"; fx[1] |= m.d == "a.sr"; fx[2] |= m.d == "a.sb"; }
  };
  if (!spec.song) read([&](const Engine& E, const Sound& S){
    P.bars = spec.bars; P.seconds = spec.bars * 240 / E.bpm;
    for (int i = 0; i < (int)E.rings.size() && i < (int)S.rings.size(); i++) if (!E.hushed(E.rings[(size_t)i])){ const auto& s = S.rings[(size_t)i]; rings.insert(i); sends(E.rings[(size_t)i], s.dly, s.rev, s.bds); }
  });
  else if (hasPiece()) read([&](const Engine& E, const Sound& S){
    P.bars = E.pieceLength() >= 0 ? E.pieceLength() : E.pieceBars(); P.seconds = P.bars * 240 / E.bpm;
    for (const auto& w : E.piece.rows){ const uint32_t m = E.mutesAt(w); for (int i = 0; i < (int)E.rings.size() && i < (int)S.rings.size(); i++) if (!((m >> i) & 1u)){ const auto& s = S.rings[(size_t)i]; rings.insert(i); sends(E.rings[(size_t)i], s.dly, s.rev, s.bds); } }
  });
  else {
    bool own = false; double bpm = 120; euclid::Song sg; read([&](const Engine& E, const Sound&){ own = E.followPatternBpm; bpm = E.bpm; sg = E.song; });
    std::array<double, SLOTS> tempo{};                                      // each pattern of it once
    for (auto& r : sg.rows){ if (!slotUsed(r.p)) continue; const auto& js = slotJson_[(size_t)r.p]; double& b = tempo[(size_t)r.p];
      if (b == 0){ Engine E; b = E.loadPattern(js.toStdString()) && own ? E.bpm : bpm; const auto T = juce::JSON::parse(js)["tracks"];
        for (int i = 0; i < (int)E.rings.size(); i++) if (!E.hushed(E.rings[(size_t)i])){ const auto t = T[i]; rings.insert(i); sends(E.rings[(size_t)i], (double)t["d"], (double)t["rv"], (double)t["bd"]); } }
      P.bars += std::max(1, r.b); P.seconds += std::max(1, r.b) * 240 / b; }
  }
  P.tracks = (int)rings.size() + fx[0] + fx[1] + fx[2]; P.most = spec.rings;
  const int wavs = (spec.mix ? 1 : 0) + (spec.rings ? P.tracks : 0); P.files = wavs + (spec.midi ? 1 : 0);
  P.bytes = wavs * (P.seconds + (spec.loop ? 0 : 3)) * sr_ * 6 + (spec.midi ? 5000 : 0);   // (ringing out: three seconds, more or less)
  return P;
}
ExportSpec App::exportChoice() const {
  ExportSpec s; if (!props) return s;
  s.song = props->getBoolValue("exSong", false); s.bars = props->getIntValue("exBars", 8); s.loop = props->getBoolValue("exLoop", true);
  if (!juce::Array<int>{ 1, 2, 4, 8, 16, 32 }.contains(s.bars)) s.bars = 8;
  const int f = props->getIntValue("exFiles", 5); s.mix = f & 1; s.rings = f & 2; s.midi = f & 4; if (!s.mix && !s.rings && !s.midi) s.mix = s.midi = true;
  return s;
}
void App::setExportChoice(const ExportSpec& s){
  if (!props) return;
  props->setValue("exSong", s.song); props->setValue("exBars", s.bars); props->setValue("exLoop", s.loop); props->setValue("exFiles", (s.mix ? 1 : 0) | (s.rings ? 2 : 0) | (s.midi ? 4 : 0));
}
bool App::shareExport(){
  if (!exporter || !exporter->done || exporter->files.isEmpty()) return false;
  const auto& files = exporter->files;
  auto send = [](const juce::Array<juce::File>& fs){ juce::Array<juce::URL> u; for (auto& f : fs) if (f.existsAsFile()) u.add(juce::URL(f)); if (!u.isEmpty()) phone::share(u); };
  if (files.size() <= 2){ send(files); return false; }
  if (zip && zip->in() == files){
    if (!zip->done) return true;
    if (zip->error.isEmpty() && zip->out().existsAsFile()){ send({ zip->out() }); return false; }
  }
  zip.reset(); const auto dir = dataDir().getChildFile("exports"); dir.createDirectory();
  for (auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.zip")) f.deleteFile();   // (the last one: it's as big as the files)
  zip = std::make_unique<ZipMaker>(files, dir.getChildFile(files[0].getParentDirectory().getFileName() + ".zip")); zip->startThread(juce::Thread::Priority::low); return true;
}
void App::shareTake(){
  if (!lastRecording.existsAsFile()) return;
  juce::Array<juce::URL> files{ juce::URL(lastRecording) }; const auto m = lastRecording.withFileExtension("mid"); if (m.existsAsFile()) files.add(juce::URL(m));
  phone::share(files);
}
juce::String App::placeOf(const juce::File& folder){
  const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
  return folder.isAChildOf(docs) ? docs.getFileName() + "/" + folder.getRelativePathFrom(docs).replaceCharacter('\\', '/') : folder.getFileName();
}

// ----- names -----
juce::String App::ringName(int i, const euclid::Ring& t, const Sound& S){ return t.name.empty() ? ownName(i, t, S) : juce::String::fromUTF8(t.name.c_str()); }
void App::renameRing(int i, const juce::String& name){
  juce::String was, own; read([&](const Engine& E, const Sound& S){ if (i >= 0 && i < (int)E.rings.size()){ was = juce::String::fromUTF8(E.rings[(size_t)i].name.c_str()); own = ownName(i, E.rings[(size_t)i], S); } });
  if (own.isEmpty()) return;
  std::string to = Engine::cleanName(name.toStdString()); if (i < 4 && juce::String::fromUTF8(to.c_str()).equalsIgnoreCase(own)) to.clear();   // (from the fifth ring on ours goes with the sound, and what was written stays)
  if (juce::String::fromUTF8(to.c_str()) != was) edit([i, to](Engine& E, Sound&){ E.setName(i, to); });
}
juce::String App::soundName(int i){
  if (i < 0) return {};
  juce::String nm; bool syn = false; read([&](const Engine&, const Sound& S){ if (i < (int)S.rings.size() && S.rings[(size_t)i].hasSyn){ const auto& y = S.rings[(size_t)i].syn; syn = true; if (y.k != "beads"){ const auto M = sounds::models(y.k); if (juce::isPositiveAndBelow((int)y.m, M.size())) nm = M[(int)y.m]; } else nm = "Grains"; } });
  return syn ? nm : sampleName(i);
}
juce::String App::kitName(int i, const std::string& kit, bool own){
  static const char* fixed[4] = { "Kick", "Clap", "Hat", "Blip" }; static const char* yard[4] = { "Kick 2", "Static", "Metal", "Drone" };   // (Scrapyard's own for the sixth, seventh and eighth ring)
  if (i < 4) return fixed[juce::jmax(0, i)];
  if (own) return kit == "yard" && i < 8 ? juce::String(yard[i - 4]) : "Sound " + juce::String(i + 1);
  return juce::String(fixed[i % 4]) + " " + juce::String(i / 4 + 1);
}
// a ring's channel says where its notes go, not what's heard: only a synth on one of the channels meant for them is called after it
juce::String App::ownName(int i, const euclid::Ring& t, const Sound& S){
  static const char* chn[4] = { "Synth 1", "Synth 2", "DX", "Sampler" }; const auto* r = i >= 4 && i < (int)S.rings.size() ? &S.rings[(size_t)i] : nullptr;
  if (!r || (!r->hasSyn && !r->custom)) return kitName(i, S.kit, i >= 4 && S.ownKitSound(i));
  if (!r->hasSyn) return t.ch == 11 ? juce::String(chn[3]) : "Sample " + juce::String(i + 1);
  return t.ch >= 8 && t.ch <= 11 ? juce::String(chn[t.ch - 8]) : "Synth " + juce::String(i + 1);
}
juce::String App::modeWord(Mode m){
  switch (m){ case Mode::Grid: return "By hand"; case Mode::Stoch: return "Stochastic"; case Mode::Turing: return "Turing";
    case Mode::Map: return "Drum map"; case Mode::Life: return "Life"; case Mode::Reply: return "Reply"; case Mode::Chaos: return "Order to chaos"; default: return "Euclid"; }
}
juce::String App::srcName(const std::string& id, const Engine& E, const Sound* S){
  static const std::map<std::string, const char*> N = { {"lfo1", "LFO 1"}, {"lfo2", "LFO 2"}, {"env", "Envelope"}, {"t1", "Slopes 1"}, {"t2", "Slopes 2"},
    {"t3", "Slopes 3"}, {"t4", "Slopes 4"}, {"mx1", "Dice X1"}, {"mx2", "Dice X2"}, {"mx3", "Dice X3"}, {"mt", "Dice T"}, {"vel", "Velocity"},
    {"key", "Note"}, {"rnd", "Random"}, {"la", "Lane A"}, {"lb", "Lane B"}, {"m1", "Macro 1"}, {"m2", "Macro 2"}, {"m3", "Macro 3"}, {"m4", "Macro 4"},
    {"xy.x", "XY across"}, {"xy.y", "XY up"}, {"flow", "Flow"}, {"arc", "Arc"} };
  auto it = N.find(id); if (it != N.end()) return it->second;
  auto ring = [&](int i){ return i < 0 || i >= (int)E.rings.size() ? juce::String("A removed ring") : S ? ringName(i, E.rings[(size_t)i], *S) : "Ring " + juce::String(i + 1); };
  if (id.rfind("hit:", 0) == 0) return ring(std::atoi(id.c_str() + 4)) + " hits";
  if (id.rfind("fol:", 0) == 0) return ring(std::atoi(id.c_str() + 4)) + " level";
  if (id.size() == 3 && id.rfind("mo", 0) == 0) return "Automation";
  if (id.rfind("cc:", 0) == 0) return "CC " + juce::String(id.substr(3));
  return id;
}
juce::String App::destName(const std::string& id){
  static const std::map<std::string, const char*> N = { {"s.ti", "Tone"}, {"s.co", "Shape"}, {"s.pt", "Pitch"}, {"s.m", "Model"}, {"s.sh", "Decay"},
    {"s.ha", "Body"}, {"s.dc", "Decay"}, {"s.pc", "Gate colour"}, {"s.fa", "Env → FM"}, {"s.ta", "Env → Tone"}, {"s.ma", "Env → Shape"}, {"s.ax", "Aux mix"},
    {"s.acc", "Accent"}, {"s.tm", "Time"}, {"s.sz", "Size"}, {"s.sp", "Shape"}, {"s.dn", "Density"}, {"s.dw", "Grains"}, {"s.rv", "Reverb"},
    {"s.bt", "Bits"}, {"s.rt", "Rate"}, {"s.aa", "AD attack"}, {"s.ad", "Env decay"}, {"s.af", "AD → FM"}, {"s.at", "AD → Tone"}, {"s.ac", "AD → Shape"}, {"s.dr", "Drift"}, {"s.sg", "Signature"},
    {"s.tr", "Time spread"}, {"s.zr", "Size spread"}, {"s.hr", "Shape spread"}, {"s.pr", "Pitch spread"},
    {"k.pt", "Pitch"}, {"k.dc", "Decay"}, {"k.st", "Start"}, {"q.k", "Hits"}, {"q.r", "Rotate"}, {"q.mx", "Map X"}, {"q.my", "Map Y"}, {"q.md", "Map density"},
    {"q.ch", "Chance"}, {"q.vel", "Velocity"}, {"q.nt", "Note"}, {"q.oc", "Octave"}, {"q.rp", "Repeats"}, {"q.tm", "Timing"}, {"q.gl", "Gate length"},
    {"g.dj", "DJ filter"}, {"g.dfb", "Delay feedback"}, {"g.dtn", "Delay tone"}, {"g.dwb", "Delay wobble"}, {"g.dlv", "Delay out"}, {"g.rlv", "Reverb out"},
    {"a.lv", "Level"}, {"a.pan", "Pan"}, {"a.sd", "Delay send"}, {"a.sr", "Reverb send"}, {"a.sb", "Cloud send"} };
  auto it = N.find(id); if (it != N.end()) return juce::String(juce::CharPointer_UTF8(it->second));
  if (id.size() > 3 && id[0] == 'x' && id[2] == '.') return "Insert " + juce::String::charToString((juce::juce_wchar)id[1]) + " " + juce::String(id.substr(3));
  return id;
}

// ----- the snapshot the screens draw -----
static float laneValue(const Cell& c, Lane L){
  switch (L){
    case Lane::Velocity: return c.vel / 127.f;
    case Lane::Chance: return (float)c.prob;
    case Lane::Repeat: return (c.rat - 1) / 7.f;
    case Lane::Gate: return c.gt == 0 ? -1.f : c.gt < 0 ? 1.f : (float)std::min(1.0, c.gt / 4);
    case Lane::Timbre: return (float)c.pl[0];
    case Lane::LaneA: return (float)c.ma;
    case Lane::LaneB: return (float)c.mb;
    default: return c.on ? 1.f : 0.f;
  }
}
void App::pullView(){
  const Engine& E = *E_; const Sound& S = *S_;
  View& v = view;
  v.rings.resize(E.rings.size());
  const double now = S.now();
  const double gs = playing_ ? E.stepCount() - (E.nextTime() - now) / E.stepDur() : -1;
  v.maxN = 1;
  for (int i = 0; i < (int)E.rings.size(); i++){
    const Ring& t = E.rings[i]; RingView& r = v.rings[(size_t)i];
    r.name = ringName(i, t, S); r.n = t.n; r.m = t.mode; r.mode = modeWord(t.mode);
    r.hits = 0;
    for (int j = 0; j < STEPS_MAX; j++){
      const bool on = stepOn(t, j);
      r.hit[(size_t)j] = on; if (on) r.hits++;
      r.lane[(size_t)j] = laneValue(t.cells[(size_t)j], lane);
    }
    r.info = r.mode + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + (t.mode == Mode::Reply ? juce::String("answers ") + (t.rp.src >= 0 && t.rp.src < (int)E.rings.size() ? ringName(t.rp.src, E.rings[(size_t)t.rp.src], S) : juce::String()) : juce::String(r.hits) + "/" + juce::String(t.n));
    if (gs >= 0){
      const double spd = t.spd ? t.spd : 1; const int64_t k = (int64_t)std::floor(gs * spd + 1e-9);
      r.pos = k >= 0 ? (t.mode == Mode::Reply ? (int)(k % t.n) : E.ringPos(t, k)) : -1;
    } else r.pos = -1;
    r.mute = t.mute; r.solo = t.solo; r.hushed = E.hushed(t); r.roll = t.roll;
    r.syn = i < (int)S.rings.size() && S.rings[(size_t)i].hasSyn;
    r.level = (float)S.level(i);
    if (const uint64_t of = moves::stamp(E, S, i); of != r.movesOf){ r.movesOf = of; r.moves = moves::of(E, S, i); }
    v.maxN = std::max(v.maxN, t.n);
  }
  v.bpm = E.bpm; v.playing = playing_;
  v.bar = gs >= 0 ? (int)std::floor(gs / 16) : 0;
  Engine& Em = *E_;
  v.chord = juce::String(Em.chordName(v.bar)); v.nextChord = {};
  for (int b = v.bar + 1; b < v.bar + 17 && v.chord.isNotEmpty(); b++){ auto c = juce::String(Em.chordName(b)); if (c != v.chord){ v.nextChord = c; break; } }
  static const char* NN[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
  v.key = juce::String(NN[((E.harm.root % 12) + 12) % 12]) + " " + juce::String(E.harm.scale);
  v.pattern = patternName_;
  v.arc = E.arcNow(); v.arcOn = E.harm.arc.on; v.arcLen = E.harm.arc.len;
  v.flow = E.flowOn; v.frozen = E.frozen; v.fill = E.fillAll; v.evolve = E.evolving;
  v.evolveBars = E.evolveBars; v.evolveWaits = E.evolveWaits(); v.evolvedRing = E.evolvedRing; v.evolves = E.evolves;
  v.dejaVu = E.dejaVu; v.dejaLen = E.dejaLen;
  auto g = [&](const char* k, double d){ auto it = E.globals.find(k); return it == E.globals.end() ? d : it->second; };
  for (int k = 0; k < 4; k++) v.macro[(size_t)k] = (float)g(("m" + std::to_string(k + 1)).c_str(), 0);
  v.x = (float)g("xy.x", 0.5); v.y = (float)g("xy.y", 0.5);
  v.dj = S.master.dj;
  v.scene[0] = E.hasScene(0); v.scene[1] = E.hasScene(1); v.activeScene = E.activeScene; v.pendingScene = E.pendingPart;
  v.parts = E.parts(); v.part = E.part(); v.pendingPart = E.pendingPart; v.pieceOn = E.piece.on; v.pieceRow = E.pieceRow(); v.pieceBar = E.pieceBar(); v.sections = (int)E.piece.rows.size(); v.pieceBars = E.pieceBars(); v.playedBars = E.playedBars(); v.pieceNext = E.pieceNext(); v.pieceTime = E.pieceTime(); v.pieceComes = E.pieceComes();
  for (int i = 0; i < euclid::MAX_RINGS; i++){ v.on[(size_t)i] = E.ringPart(i); v.wants[(size_t)i] = E.waitsFor(i); v.self[(size_t)i] = E.self[(size_t)i]; } v.mixed = E.mixed();
  v.pieceAt = gs >= 0 && E.stepCount() > 0 ? v.pieceBar * 16 + gs - (double)((E.stepCount() - 1) / 16 * 16) : 0;   // (the engine is a little ahead: just before a section it's below 0)
  v.randomDepth = E.randomDepth();
  v.cpu = cpu_; v.rec = rec_ != nullptr; v.recSecs = recFrames_ / sr_;
  v.songOn = E.song.on; v.songRow = E.songRow(); v.songBar = E.songBar(); v.songParts = (int)E.song.rows.size();
  v.pendingSlot = E.pendingSlot; v.curSlot = curSlot;
  v.transpose = E.transpose; v.rollRate = E.rollRate; v.runKept = E.keepSeed >= 0; v.runSeed = runSeed_;
}

double App::heardNow(){ euclid::LiveState st; if (!live.read(st) || st.time < 0) return 1e300; return st.timeAt(euclid::LiveBus::wallNow()); }

// ----- OSC out -----
bool App::setOsc(bool on, const juce::String& host, int port, int leadMs){
  if (!osc_) osc_ = std::make_unique<eui::OscOut>(live);
  bool ok = true;
  if (on){
    ok = osc_->start(host.trim(), port, juce::jlimit(0, 500, leadMs));
    if (ok){ juce::StringArray names; for (auto& r : view.rings) names.add(r.name); osc_->setNames(names, patternName_); }
    oscLead_ = juce::jlimit(0, 500, leadMs);
  } else osc_->stop();
  if (props){ props->setValue("oscOn", on && ok); if (on){ props->setValue("oscHost", host.trim()); props->setValue("oscPort", port); props->setValue("oscLead", oscLead_); } }
  crash::crumb(on ? "osc on " + host + ":" + juce::String(port) + (ok ? "" : " (failed)") : juce::String("osc off"));
  return ok;
}
bool App::oscOn() const { return osc_ && osc_->running(); }
juce::String App::oscHost() const { return props ? props->getValue("oscHost") : juce::String(); }
int App::oscPort() const { return props ? props->getIntValue("oscPort", 9000) : 9000; }
int App::oscLead() const { return props ? props->getIntValue("oscLead", 30) : 30; }
uint32_t App::oscSent() const { return osc_ ? osc_->sent() : 0; }

void App::setShowMoves(bool on){ showMoves = on; if (props) props->setValue("showMoves", on); }
void App::setLink(bool on){ on = on && EUCLID_LINK; link.enable(on); linkOn = on; linkWasPlaying_ = on && link.sessionPlaying(); if (props) props->setValue("link", on); }
void App::saveSettings(){
  midi.save(*props);
  props->setValue("keyMode", keyMode.load()); props->setValue("keyCh", midi.keyChannel);
  props->saveIfNeeded();
}
void App::timerCallback(){
  // MIDI coming in: Start and Stop, the clock's tempo, CCs as mod sources (cc:N)
  // following a clock: the audio thread starts, stops and places the steps; here only the screen follows
  { const bool p = playing_.load(), was = wasPlaying_; if (p != was){ wasPlaying_ = p; juce::Desktop::getInstance().setScreenSaverEnabled(!p); } askSound(p && !was); }
  if (backAt_ && juce::Time::getMillisecondCounter() - backAt_ > 1500){   // after a call the sound should run again. If Android left it standing: stopped cleanly, and opened anew for the next PLAY
    backAt_ = 0; if (playing_ && juce::Time::getMillisecondCounterHiRes() - wallAtBlock_ > 1000){ stop(); openSound(); } }
  {
    bool any = false; for (auto& c : ccIn_) if (c.load() >= 0) any = true;
    if (any){ const juce::SpinLock::ScopedLockType l(lock_); for (int k = 0; k < 128; k++){ const int v = ccIn_[(size_t)k].exchange(-1); if (v >= 0) E_->globals["cc:" + std::to_string(k)] = v / 127.0; } }
  }
  if (rePrepare_.exchange(false)) prepareSlots();   // a new sample rate
  watchSound();
  if (recording()){
    const bool tailsDone = recStopAt_ && !playing_ && juce::Time::getMillisecondCounter() >= recStopAt_;
    const auto room = ticks_ % 15 == 0 ? lastRecording.getBytesFreeOnVolume() : 0; const bool full = room > 0 && room < REC_ROOM;
    if (tailsDone || full || recFrames_ / sr_ >= REC_MAX || cut_.load()){ const bool ten = recFrames_ / sr_ >= REC_MAX; toggleRec(); takeFull = ten; }   // after Stop, or at 10 minutes, or with hardly any room left (or at another rate than it began with)
    if (full) sayNoRoom("Record", "The recording ended here. It's saved.");
    if (playing_) recStopAt_ = 0;
  }
  cut_ = false;
  { const int k = landed_.exchange(-1); if (k >= 0) afterLanding(k); }
  { bool end = false; { const juce::SpinLock::ScopedLockType l(lock_); end = playing_ && (E_->songEnded() || E_->pieceEnded()); } if (end) stop(); }   // a Song played once through
  if (++ticks_ % 90 == 0) midi.reconnect();   // a device plugged in again
  if (preview_.on && !previewing()) cancelPreview();   // another pattern took over: this one's copy has nowhere to go back to. Another block: its sound has
  if (dirty_ && !preview_.on && juce::Time::getMillisecondCounter() - dirtyAt_ > 2500) autosave();   // a moment after the last change (never of what's only being heard)
  if (keyFifoU_.getNumReady()) keysUi();
  if (osc_ && osc_->running() && ticks_ % 15 == 0){   // the names OSC sends as text, twice a second
    juce::StringArray names; for (auto& r : view.rings) names.add(r.name);
    osc_->setNames(names, patternName_);
  }
  selA_ = sel; spares();
  if (linkOn.load()){   // someone else pressed play or stop
    const bool lp = link.sessionPlaying();
    if (lp != linkWasPlaying_){ linkWasPlaying_ = lp; if (lp && !playing_) play(); else if (!lp && playing_) stop(); }
  }
  if (away_) eui::asleep = resting_ || unseen_;
  else {
    const auto now = juce::Time::getMillisecondCounter(); if (anyoneThere()) touchedAt_ = now;
    still_ = now - touchedAt_.load() >= (juce::uint32)stillAfter;
    eui::calm = still_ && resting_; calmFor_ = eui::calm ? calmFor_ + 1 : 0; eui::asleep = calmFor_ > 45;   // (a second and a half: the light has come to its stand, and that has been drawn)
  }
  if (eui::asleep && ticks_ % 15) return;   // resting: the screens nobody sees, or nobody touches, twice a second (all that listens is above, as often as ever)
  refresh();
}
bool App::anyoneThere(){
  return playing_ || recording() || micOn_ || latOn_ || previewing() || (exporter && !exporter->done) || juce::Desktop::getInstance().getNumDraggingMouseSources() > 0;   // (a finger that's held, too)
}
void App::refresh(){
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    pullView();
    for (auto* w : watchers) w->pull(*E_, *S_);
  }
  live.read(heard);
  auto ws = watchers;   // a tick may open or close a screen
  for (auto* w : ws) if (std::find(watchers.begin(), watchers.end(), w) != watchers.end()) w->tick();
}

// ----- your patterns -----
juce::File App::dataDir() const {
  auto d = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Euclid");
  d.createDirectory(); return d;
}
juce::String App::currentJson(){
  cancelPreview();   // what's saved, sent or shared is the pattern, not what's being tried on it
  std::unique_ptr<Engine> e; Sound::Kept k; { const juce::SpinLock::ScopedLockType l(lock_); e = std::make_unique<Engine>(*E_); k = S_->kept(); }   // (copied, and written without the lock: with sixteen parts the sound waited 8 ms for it on the PC)
  const std::string s = Sound::patternText(*e, k);
  return juce::String::fromUTF8(s.c_str());
}
static juce::String asides(int a){ return a ? ",\"aside\":" + juce::String(a) : juce::String(); }   // (only where there are any: beside the pattern, whose own format stays as it is)
static int asideOf(const juce::var& v){ return (int)v["aside"] & App::ALL_ASIDE; }
static juce::String wrap(const juce::String& name, const juce::String& pattern, int aside = 0){   // the web app's export: { app, v, name, pattern }
  return "{\"app\":\"euclid\",\"v\":2,\"name\":" + juce::JSON::toString(name) + asides(aside) + ",\"pattern\":" + pattern + "}";
}
void App::autosave(){
  if (preview_.on){ dirty_ = true; return; }   // (the timer comes back to it)
  dirty_ = false;
  { const juce::SpinLock::ScopedLockType l(lock_); syncSampleTrim(); }
  writeSampleTrims();
  if (!whole::write(dataDir().getChildFile("current.json"), wrap(patternName_, currentJson(), aside_))){ dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter(); }   // whole or not at all: a crash mid-write keeps the last one. No room: tried again
  if (props){ props->setValue("pattern", patternName_); props->setValue("slot", curSlot);
    read([this](const Engine& E, const Sound& S){ props->setValue("evolve", E.evolving); props->setValue("dj", S.master.dj); props->setValue("rollRate", E.rollRate); }); }
}
bool App::restoreSession(){
  const auto f = dataDir().getChildFile("current.json");
  if (!f.existsAsFile()) return false;
  const auto v = juce::JSON::parse(f.loadFileAsString());
  if (!v.isObject() || !v.hasProperty("pattern")) return false;
  loadPattern(juce::JSON::toString(v["pattern"], true), v["name"].toString().isNotEmpty() ? v["name"].toString() : juce::String("Pattern"), asideOf(v));
  curSlot = props ? props->getIntValue("slot", -1) : -1;
  dirty_ = false;
  return true;
}
void App::readSlots(){
  for (int i = 0; i < SLOTS; i++){
    const auto f = dataDir().getChildFile("slots").getChildFile("slot-" + juce::String(i + 1) + ".json");
    slotNames_[(size_t)i] = {}; slotJson_[(size_t)i] = {}; slotAside_[(size_t)i] = 0;
    if (f.existsAsFile()){ const auto v = juce::JSON::parse(f.loadFileAsString());
      if (v.isObject() && v.hasProperty("state")){ slotNames_[(size_t)i] = v["name"].toString().isNotEmpty() ? v["name"].toString() : "Pattern " + juce::String(i + 1);
        slotJson_[(size_t)i] = juce::JSON::toString(v["state"], true); slotAside_[(size_t)i] = asideOf(v); } }
  }
}
bool App::saveSlot(int i, const juce::String& name){   // as the web app keeps its slots: { t, name, state }. False: no room, and the slot is as it was
  if (i < 0 || i >= SLOTS) return false;
  const auto dir = dataDir().getChildFile("slots"); dir.createDirectory();
  const juce::String nm = name.trim().isNotEmpty() ? name.trim() : "Pattern " + juce::String(i + 1);
  const juce::String state = currentJson();
  if (!whole::write(dir.getChildFile("slot-" + juce::String(i + 1) + ".json"), "{\"t\":" + juce::String(juce::Time::currentTimeMillis()) + ",\"name\":" + juce::JSON::toString(nm) + asides(aside_) + ",\"state\":" + state + "}")) return false;
  slotNames_[(size_t)i] = nm; slotJson_[(size_t)i] = state; slotAside_[(size_t)i] = aside_; curSlot = i; patternName_ = nm;
  prepareSlot(i);
  autosave(); refresh();
  return true;
}
bool App::loadSlot(int i){
  if (!slotUsed(i) || slotJson_[(size_t)i].isEmpty()) return false;
  loadPattern(slotJson_[(size_t)i], slotNames_[(size_t)i], slotAside_[(size_t)i]);
  curSlot = i; autosave();
  return true;
}
void App::clearSlot(int i){
  if (i < 0 || i >= SLOTS) return;
  dataDir().getChildFile("slots").getChildFile("slot-" + juce::String(i + 1) + ".json").deleteFile();
  slotNames_[(size_t)i] = {}; slotJson_[(size_t)i] = {}; slotAside_[(size_t)i] = 0; if (curSlot == i) curSlot = -1;
  prepareSlot(i);
  refresh();
}
juce::String App::slug() const {
  juce::String slug; for (auto c : patternName_.toLowerCase()) slug << (juce::CharacterFunctions::isLetterOrDigit(c) ? juce::String::charToString(c) : juce::String("-"));
  while (slug.contains("--")) slug = slug.replace("--", "-");
  slug = slug.trimCharactersAtStart("-").trimCharactersAtEnd("-"); return slug.isEmpty() ? juce::String("pattern") : slug;
}
juce::File App::exportFile(){
  const auto dir = dataDir().getChildFile("exports"); dir.createDirectory();
  const auto f = dir.getChildFile("euclid-" + slug() + "-" + juce::String((int)std::round(view.bpm)) + "bpm.json");
  return whole::write(f, wrap(patternName_, currentJson())) ? f : juce::File();   // (an older one of the same name is still there: never that one)
}
bool App::importText(const juce::String& text, const juce::String& fallbackName){
  const auto v = juce::JSON::parse(text);
  if (!v.isObject()) return false;
  const bool wrapped = v.hasProperty("pattern");
  const auto st = wrapped ? v["pattern"] : v;
  if (!st.isObject() || !st.hasProperty("tracks")) return false;
  loadPattern(juce::JSON::toString(st, true), wrapped && v["name"].toString().isNotEmpty() ? v["name"].toString() : fallbackName.upToLastOccurrenceOf(".", false, false));
  curSlot = -1; autosave();
  return true;
}
bool App::addRing(){
  cancelPreview();
  bool ok = false;
  edit([&](Engine& E, Sound& S){ ok = E.addRing(); if (ok) S.rings.resize(E.rings.size()); });
  if (ok) select((int)view.rings.size() - 1);
  return ok;
}
bool App::removeRing(){
  cancelPreview();
  bool ok = false;
  edit([&](Engine& E, Sound& S){ ok = E.removeRing(); if (ok && S.rings.size() > E.rings.size()) S.rings.resize(E.rings.size()); });
  if (ok) select(std::min(sel, (int)view.rings.size() - 1));
  return ok;
}

// ----- a keyboard: transpose, or record into the selected ring (42-midi-in.js) -----
void App::setRecKeys(bool on){
  if (on && !recKeys.load()){ gesture(); cursor_ = 0; held_.clear(); chordStep_ = -1; if (keyMode.load() == 0) keyMode = 1; }
  recKeys = on; refresh();
}
double App::heardAt(double ms) const {
  const double lag = (juce::Time::getMillisecondCounterHiRes() - ms) / 1000;
  return S_->now() - std::max(0.0, lag) - outLatUs_ / 1e6;
}
void App::keysUi(){
  int a, b, c, d; keyFifoU_.prepareToRead(keyFifoU_.getNumReady(), a, b, c, d);
  std::vector<Key> keys; for (int k = 0; k < b; k++) keys.push_back(keyU_[(size_t)(a + k)]); for (int k = 0; k < d; k++) keys.push_back(keyU_[(size_t)(c + k)]);
  keyFifoU_.finishedRead(b + d);
  for (const Key& k : keys){
    if (keyMode.load() == 2){   // transpose: the last key played, C3 (60) = no change
      if (k.vel > 0){ transpose_ = juce::jlimit(-24, 24, k.note - 60); const int tr = transpose_; edit([tr](Engine& E, Sound&){ E.transpose = tr; }, false); }
      continue;
    }
    if (keyMode.load() != 1 || !recKeys.load()) continue;
    const int i = sel;
    if (k.vel > 0){
      const bool chord = !held_.empty() && chordStep_ >= 0 && std::any_of(held_.begin(), held_.end(), [&](auto& h){ return h.second.ring == i && h.second.step == chordStep_; });
      Held h{ i, -1, 0, 0 };
      edit([&](Engine& E, Sound& S){
        if (i >= (int)E.rings.size()) return;
        euclid::Ring& t = E.rings[(size_t)i];
        if (t.role != "note"){ t.role = "note"; t.style = "-"; }
        if (t.mode != euclid::Mode::Grid) E.freezeToGrid(i);
        if (t.scale == "off"){ t.scale = E.harm.scale; t.root = E.harm.root; }
        bool anyOn = false; for (int j = 0; j < t.n; j++) anyOn |= t.cells[(size_t)j].on;
        if (!anyOn) t.oct = juce::jlimit(0, 6, (int)std::floor((k.note - t.root) / 12.0) - 2);
        int s;
        if (playing_){
          const double sd = E.stepDur(), spd = t.spd ? t.spd : 1, at = S.now() - std::max(0.0, (juce::Time::getMillisecondCounterHiRes() - k.ms) / 1000) - outLatUs_ / 1e6;
          const double g = E.stepCount() - (E.nextTime() - at) / sd; const int64_t kk = std::max<int64_t>(0, (int64_t)std::llround(g * spd));
          s = chord ? chordStep_ : E.ringPos(t, kk); h.at = at; h.rDur = sd / spd;
        } else { s = chord ? chordStep_ : cursor_ % t.n; if (!chord) cursor_ = (s + 1) % t.n; }
        int deg = 0, bd = 1 << 30; for (int dd = 0; dd <= euclid::DEG_MAX; dd++){ const int x = std::abs(E.stepNote(t, dd) - k.note); if (x < bd){ bd = x; deg = dd; } }
        euclid::Cell& cl = t.cells[(size_t)s];
        if (chord && cl.on){ if (cl.deg != deg && std::find(cl.xs.begin(), cl.xs.end(), deg) == cl.xs.end() && cl.xs.size() < 7) cl.xs.push_back(deg); }
        else { cl.on = true; cl.deg = deg; cl.xs.clear(); cl.gt = 0; }
        cl.vel = juce::jlimit(1, 127, k.vel);
        E.ringChanged(i); h.step = s;
      }, false);
      if (h.step >= 0){ held_[k.note] = h; chordStep_ = h.step; }
    } else {
      auto it = held_.find(k.note); if (it == held_.end()) continue;
      const Held h = it->second; held_.erase(it);
      const bool other = std::any_of(held_.begin(), held_.end(), [&](auto& x){ return x.second.ring == h.ring && x.second.step == h.step; });
      if (playing_ && h.rDur > 0 && !other){   // the note lasts as long as the key was held
        edit([&](Engine& E, Sound& S){
          if (h.ring >= (int)E.rings.size()) return; euclid::Ring& t = E.rings[(size_t)h.ring]; euclid::Cell& cl = t.cells[(size_t)h.step];
          const double at = S.now() - std::max(0.0, (juce::Time::getMillisecondCounterHiRes() - k.ms) / 1000) - outLatUs_ / 1e6;
          const double steps = (at - h.at) / h.rDur;
          if (cl.on) cl.gt = steps < 0.7 ? 0 : juce::jlimit(1, std::min(64, t.n), (int)std::round(steps));
        }, false);
      }
      if (held_.empty()) chordStep_ = -1;
    }
  }
}

// a file's name to show, from a file or a phone's document URL ("primary%3AMusic%2FMy%20kick.wav" -> "My kick")
static juce::String shownName(const juce::URL& url){
  if (url.isLocalFile()) return url.getLocalFile().getFileNameWithoutExtension();
  juce::String n = juce::URL::removeEscapeChars(url.getFileName());
  n = n.fromLastOccurrenceOf("/", false, false).fromLastOccurrenceOf(":", false, false);
  return n.upToLastOccurrenceOf(".", false, false).isNotEmpty() ? n.upToLastOccurrenceOf(".", false, false) : n;
}
// ----- your own sounds -----
void App::syncSampleTrim(){   // engine locked: the trims as the Sound page left them
  for (int i = 0; i < 8 && i < (int)S_->rings.size(); i++){
    auto& sm = samples_[(size_t)i]; const auto& r = S_->rings[(size_t)i];
    if (sm.buf && r.custom && r.buffer == sm.buf && (r.start != sm.start || r.end != sm.end)){ sm.start = r.start; sm.end = r.end; sm.trimDirty = true; }
  }
}
void App::writeSampleTrims(){
  const auto dir = dataDir().getChildFile("samples");
  for (int i = 0; i < 8; i++){ auto& sm = samples_[(size_t)i]; if (!sm.buf || !sm.trimDirty) continue; sm.trimDirty = false;
    auto* o = new juce::DynamicObject(); o->setProperty("name", sm.name); o->setProperty("start", sm.start); o->setProperty("end", sm.end);
    if (!whole::write(dir.getChildFile("ring-" + juce::String(i + 1) + ".json"), juce::JSON::toString(juce::var(o), true))) sm.trimDirty = true; }
}
void App::applySamples(Sound& S){
  for (int i = 0; i < 8 && i < (int)S.rings.size(); i++) if (onRing(i)) S.setCustom(i, samples_[(size_t)i].buf, samples_[(size_t)i].start, samples_[(size_t)i].end);
}
static bool readAudio(juce::AudioFormatReader& rd, euclid::wa::Buffer& out){   // (restoring a kept sound: already shaped)
  const int64_t n = std::min<int64_t>(rd.lengthInSamples, (int64_t)(rd.sampleRate * 30));
  if (n <= 0 || rd.sampleRate <= 0) return false;
  juce::AudioBuffer<float> b((int)rd.numChannels, (int)n);
  rd.read(&b, 0, (int)n, 0, true, true);
  out.sampleRate = rd.sampleRate; out.data.assign(b.getReadPointer(0), b.getReadPointer(0) + n);
  return true;
}
// what a sound file says of itself, before it's believed: a damaged one that claimed 4097 channels kept Euclid busy for good, and one with none ended it
static bool plain(const juce::AudioFormatReader* rd){
  return rd && rd->lengthInSamples > 0 && rd->sampleRate >= 1000 && rd->sampleRate <= 1e6 && rd->numChannels >= 1 && rd->numChannels <= 64 && rd->bitsPerSample >= 1 && rd->bitsPerSample <= 64;
}
juce::String App::loadSample(int ring, const juce::URL& url){
  if (ring < 0 || ring >= 8) return "No ring";
  juce::AudioFormatManager fm; fm.registerBasicFormats();
  std::unique_ptr<juce::InputStream> in(phone::open(url));
  if (!in) return "Couldn't open that file";
  // read it whole first: a phone's file streams can't seek, and the readers do
  juce::MemoryBlock mb; in->readIntoMemoryBlock(mb, 200 * 1024 * 1024); in.reset();
  std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(std::make_unique<juce::MemoryInputStream>(std::move(mb))));
  if (!plain(rd.get())) return "That isn't a sound file this can read (WAV, AIFF, FLAC, Ogg, MP3)";
  const int n = (int)std::min<int64_t>(rd->lengthInSamples, (int64_t)(rd->sampleRate * 30));   // 30 s at most, as the web app
  juce::AudioBuffer<float> b((int)rd->numChannels, n); rd->read(&b, 0, n, 0, true, true);
  euclid::wa::Shaped sh;
  if (!euclid::wa::shapeSample(b.getArrayOfReadPointers(), b.getNumChannels(), (size_t)n, rd->sampleRate, 30, sh)) return "That file is silent or too quiet to use";
  const juce::String nm = shownName(url).substring(0, 28);
  useSample(ring, sh, nm.isNotEmpty() ? nm : juce::String("Your sound"));
  return {};
}
void App::useSample(int ring, const euclid::wa::Shaped& sh, const juce::String& name){
  Sample sm; sm.buf = sh.buf; sm.start = sh.start; sm.end = sh.end; sm.name = name;
  samples_[(size_t)ring] = sm;
  // kept: the sound as a WAV and its trim, ring by ring
  const auto dir = dataDir().getChildFile("samples"); dir.createDirectory();
  const auto f = dir.getChildFile("ring-" + juce::String(ring + 1) + ".wav"); juce::MemoryBlock file;
  if (auto os = std::make_unique<juce::MemoryOutputStream>(file, false)){
    juce::WavAudioFormat wav;
    if (auto* w = wav.createWriterFor(os.get(), sh.buf->sampleRate, 1, 24, {}, 0)){ os.release(); std::unique_ptr<juce::AudioFormatWriter> W(w); const float* ch[1] = { sh.buf->data.data() }; W->writeFromFloatArrays(ch, 1, (int)sh.buf->data.size()); }
  }
  if (!whole::write(f, file.getData(), file.getSize())) sayNoRoom("Your sound", "It plays now, but it won't be here next time.");
  else { auto* o = new juce::DynamicObject(); o->setProperty("name", sm.name); o->setProperty("start", sm.start); o->setProperty("end", sm.end);
    whole::write(dir.getChildFile("ring-" + juce::String(ring + 1) + ".json"), juce::JSON::toString(juce::var(o), true)); }
  const Sample keep = sm;
  edit([this, ring, keep](Engine&, Sound& S){ aside_ &= ~(1 << ring); S.setCustom(ring, keep.buf, keep.start, keep.end); });   // (in the edit: Undo has it as it was)
  prepareSlots();
  audition(ring);
}
// ----- hold to record: the mic into the selected ring, up to 10 s (the web app's red button) -----
juce::AudioDeviceManager::AudioDeviceSetup App::micSetup(juce::AudioDeviceManager& d){
  auto s = d.getAudioDeviceSetup();
  if (s.inputDeviceName.isEmpty()) if (auto* t = d.getCurrentDeviceTypeObject())   // Euclid starts with no input, so none is named; and JUCE opens no channels of an input without a name, and says nothing
    s.inputDeviceName = t->getDeviceNames(true)[std::max(0, t->getDefaultDeviceIndex(true))];
  s.useDefaultInputChannels = false; s.inputChannels.clear(); s.inputChannels.setRange(0, 2, true);
  return s;
}
void App::openMic(std::function<void(const juce::String&)> then){   // then("") when it's open and capturing
  juce::RuntimePermissions::request(juce::RuntimePermissions::recordAudio, [this, then](bool granted){
    juce::MessageManager::callAsync([this, then, granted]{
      if (!granted){ then(phone::blocked(false)); return; }
      micSetupBefore_ = devices.getAudioDeviceSetup();
      if (micSetupBefore_.useDefaultInputChannels){ micSetupBefore_.useDefaultInputChannels = false; micSetupBefore_.inputChannels.clear(); }   // (the default is none; after this JUCE would take it for two, and leave the mic open)
      askStream(); const juce::String err = devices.setAudioDeviceSetup(micSetup(devices), false);
      auto* d = devices.getCurrentAudioDevice();
      if (err.isNotEmpty() || !d || d->getActiveInputChannels().countNumberOfSetBits() == 0){
        devices.setAudioDeviceSetup(micSetupBefore_, true);
        then("Couldn't open the microphone" + (err.isNotEmpty() ? ": " + err : juce::String())); return;
      }
      { const juce::SpinLock::ScopedLockType l(micLock_);
        const size_t n = (size_t)(d->getCurrentSampleRate() * 12); micL_.assign(n, 0.f); micR_.assign(n, 0.f); micPos_ = 0; micChans_ = 0; micSr_ = d->getCurrentSampleRate();
        micNeedT0_ = true; micOn_ = true; }
      micStartMs_ = juce::Time::getMillisecondCounterHiRes();
      then({});
    });
  });
}
int App::closeMic(std::vector<float>& L, std::vector<float>& R, int& chans){
  int n = 0;
  { const juce::SpinLock::ScopedLockType l(micLock_); micOn_ = false; n = micPos_; chans = micChans_; L.swap(micL_); R.swap(micR_); }
  askStream(); devices.setAudioDeviceSetup(micSetupBefore_, true);   // the mic closed again
  return n;
}
void App::startMicRec(int ring, std::function<void(const juce::String&)> report){
  micWanted_ = true; micRing_ = ring; micReport_ = std::move(report);
  openMic([this](const juce::String& err){
    if (err.isNotEmpty()){ micWanted_ = false; if (micReport_) micReport_(err); return; }
    if (!micWanted_){ std::vector<float> L, R; int ch = 0; closeMic(L, R, ch); if (micReport_) micReport_("The mic is ready: hold the button to record"); }
  });
}
juce::String App::stopMicRec(){
  micWanted_ = false;
  if (!micOn_.load() || latOn_.load()) return {};   // not started (still asking), or the latency test has it
  std::vector<float> L, R; int chans = 0; const int n = closeMic(L, R, chans);
  if (juce::Time::getMillisecondCounterHiRes() - micStartMs_ < 150) return "Hold the button a little longer to record";
  euclid::wa::Shaped sh; const float* ch[2] = { L.data(), R.data() };
  if (n <= 0 || !euclid::wa::shapeSample(ch, std::max(1, chans), (size_t)n, micSr_, 10, sh)) return "That was too quiet to use. Try again closer to the mic";
  useSample(micRing_, sh, "Your recording");
  return {};
}
void App::takeSample(int ring){
  if (!sampleAside(ring)) return;
  const Sample keep = samples_[(size_t)ring];
  edit([this, ring, keep](Engine&, Sound& S){ aside_ &= ~(1 << ring); S.setCustom(ring, keep.buf, keep.start, keep.end); });
  audition(ring);
}
void App::clearSample(int ring){
  if (ring < 0 || ring >= 8) return;
  samples_[(size_t)ring] = {};
  const auto dir = dataDir().getChildFile("samples");
  dir.getChildFile("ring-" + juce::String(ring + 1) + ".wav").deleteFile(); dir.getChildFile("ring-" + juce::String(ring + 1) + ".json").deleteFile();
  edit([ring](Engine&, Sound& S){ S.setCustom(ring, nullptr); });
  prepareSlots();
}
void App::restoreSamples(){
  const auto dir = dataDir().getChildFile("samples");
  juce::AudioFormatManager fm; fm.registerBasicFormats();
  for (int i = 0; i < 8; i++){
    const auto f = dir.getChildFile("ring-" + juce::String(i + 1) + ".wav"); if (!f.existsAsFile()) continue;
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f)); if (!plain(rd.get())) continue;
    auto buf = std::make_shared<euclid::wa::Buffer>(); if (!readAudio(*rd, *buf)) continue;
    const auto v = juce::JSON::parse(dir.getChildFile("ring-" + juce::String(i + 1) + ".json").loadFileAsString());
    Sample sm; sm.buf = buf; sm.start = v.hasProperty("start") ? (double)v["start"] : 0.0; sm.end = v.hasProperty("end") ? (double)v["end"] : buf->duration();
    sm.name = v["name"].toString().isNotEmpty() ? v["name"].toString() : juce::String("Your sound");
    samples_[(size_t)i] = sm;
  }
}

void App::renameSlot(int i, const juce::String& name){
  if (!slotUsed(i)) return;
  const juce::String nm = name.trim().substring(0, 24).isNotEmpty() ? name.trim().substring(0, 24) : "Pattern " + juce::String(i + 1);
  const auto f = dataDir().getChildFile("slots").getChildFile("slot-" + juce::String(i + 1) + ".json");
  auto v = juce::JSON::parse(f.loadFileAsString()); if (auto* o = v.getDynamicObject()) o->setProperty("name", nm); else return;
  if (!whole::write(f, juce::JSON::toString(v, true))) return;
  slotNames_[(size_t)i] = nm; if (curSlot == i){ patternName_ = nm; dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter(); }
  refresh();
}

// ----- Song, and patterns that land on the bar -----
void App::prepareSlot(int i){
  if (i < 0 || i >= SLOTS) return;
  const std::string js = slotJson_[(size_t)i].toStdString();
  Engine::Parsed parsed = Engine::parseSlot(js);
  Sound::Part P; std::shared_ptr<const Engine::PartsKept> kept;
  if (parsed){
    Engine scratch; scratch.usesParts = true;
    if (scratch.loadPattern(js)){
      kept = std::make_shared<const Engine::PartsKept>(scratch.partsKept());
      P = Sound::preparePart(js, scratch, sr_, Sound::KitLoader(loadKit));
      for (size_t r = 0; r < P.rings.size() && r < samples_.size(); r++) if (samples_[r].buf && !((slotAside_[(size_t)i] >> r) & 1)){   // your own sounds stay on their rings
        auto& R = P.rings[r]; R.custom = true; R.buffer = samples_[r].buf; R.start = samples_[r].start; R.end = samples_[r].end; }
    }
  }
  { const juce::SpinLock::ScopedLockType l(lock_); parsed = E_->swapSlot(i, std::move(parsed)); std::swap(E_->slotParts[(size_t)i], kept); std::swap(parts_[(size_t)i], P); }
  // the old ones are freed here, not on the audio thread
}
void App::afterLanding(int k){
  double size = 0;
  { const juce::SpinLock::ScopedLockType l(lock_); size = S_->master.fx.size; json_ = slotJson_[(size_t)k].toStdString(); }
  if (std::fabs(size - reverbSize_) > 1e-9){   // its reverb's size: built here, swapped in
    auto c = S_->master.makeReverb(size);
    { const juce::SpinLock::ScopedLockType l(lock_); c = S_->master.swapReverb(std::move(c)); reverbSize_ = size; }
  }
  patternName_ = slotNames_[(size_t)k]; curSlot = k; aside_ = slotAside_[(size_t)k];
  prepareSlot(k);   // ready for its next turn (the part now holds what played before, freed here)
  dirty_ = true; dirtyAt_ = juce::Time::getMillisecondCounter();
}
void App::queueSlot(int i){
  if (!slotUsed(i)) return;
  if (!playing_){ loadSlot(i); return; }
  { const juce::SpinLock::ScopedLockType l(lock_); E_->pendingSlot = E_->pendingSlot == i ? -1 : i; }
  refresh();
}
euclid::Song App::song(){ const juce::SpinLock::ScopedLockType l(lock_); return E_->song; }
void App::setSong(const euclid::Song& in, bool keep){
  euclid::Song s = in;   // as the web app keeps it: at most 32 parts, 1 to 64 bars, a key change of an octave either way
  if (s.rows.size() > 32) s.rows.resize(32);
  s.rows.erase(std::remove_if(s.rows.begin(), s.rows.end(), [](const euclid::SongRow& r){ return r.p < 0 || r.p >= SLOTS; }), s.rows.end());
  for (auto& r : s.rows){ r.b = juce::jlimit(1, 64, r.b); r.k = juce::jlimit(-12, 12, r.k); }
  {
    const juce::SpinLock::ScopedLockType l(lock_);
    if (s.on != E_->song.on) E_->songReset();
    E_->song = s;
  }
  if (!keep) return;
  auto* o = new juce::DynamicObject(); juce::Array<juce::var> rows;
  for (auto& r : s.rows){ auto* x = new juce::DynamicObject(); x->setProperty("p", r.p); x->setProperty("b", r.b); if (r.k) x->setProperty("k", r.k); rows.add(juce::var(x)); }
  o->setProperty("on", s.on); o->setProperty("loop", s.loop); o->setProperty("shuffle", s.shuffle); o->setProperty("rows", rows);
  whole::write(dataDir().getChildFile("song.json"), juce::JSON::toString(juce::var(o), true));
  refresh();
}
void App::readSong(){
  const auto v = juce::JSON::parse(dataDir().getChildFile("song.json").loadFileAsString());
  if (!v.isObject()) return;
  euclid::Song s; s.on = (bool)v["on"]; s.loop = !v.hasProperty("loop") || (bool)v["loop"]; s.shuffle = (bool)v["shuffle"];
  if (auto* a = v["rows"].getArray()) for (auto& r : *a){ euclid::SongRow x; x.p = (int)r["p"]; x.b = r.hasProperty("b") ? (int)r["b"] : 4; if (x.b == 0) x.b = 4; x.k = (int)r["k"]; s.rows.push_back(x); }
  const juce::SpinLock::ScopedLockType l(lock_);
  for (auto& r : s.rows){ r.b = juce::jlimit(1, 64, r.b); r.k = juce::jlimit(-12, 12, r.k); }
  s.rows.erase(std::remove_if(s.rows.begin(), s.rows.end(), [](const euclid::SongRow& r){ return r.p < 0 || r.p >= SLOTS; }), s.rows.end());
  E_->song = s;
}

// ----- your own Plaits data: DX7 banks (.syx), wavetables (.wav), terrains (pictures), kept with the app -----
void App::restoreUserFiles(){
  const auto dir = dataDir().getChildFile("userdata");
  auto store = std::make_shared<euclid::UserDataStore>(); userFiles_.clear();
  const auto v = juce::JSON::parse(dir.getChildFile("index.json").loadFileAsString());
  if (auto* a = v.getArray()) for (auto& e : *a){
    UserFile u{ e["k"].toString(), e["kind"].toString(), e["name"].toString() };
    juce::MemoryBlock mb; if (u.key.isEmpty() || !dir.getChildFile(u.key + ".bin").loadFileAsData(mb) || mb.getSize() != 4096) continue;
    std::array<uint8_t, 4096> page; std::memcpy(page.data(), mb.getData(), 4096); (*store)[u.key.toStdString()] = page;
    userFiles_.add(u);
  }
  ud_ = store;
}
juce::Array<App::UserFile> App::userFiles(const juce::String& kind) const { juce::Array<UserFile> a; for (auto& u : userFiles_) if (u.kind == kind) a.add(u); return a; }
juce::String App::loadUserFile(int ring, int slot, const juce::URL& url){
  // slot: 0..2 the 6-OP models' DX7 banks, 3 the wavetable (WTABLE's 4th bank), 4 the terrain (TERRAIN's 9th)
  std::unique_ptr<juce::InputStream> in(phone::open(url));
  if (!in) return "Couldn't open that file";
  juce::MemoryBlock mb; in->readIntoMemoryBlock(mb, 64 * 1024 * 1024); in.reset();
  std::array<uint8_t, 4096> page{}; juce::String kind;
  if (slot <= 2){
    auto b = euclid::syxParse((const uint8_t*)mb.getData(), mb.getSize());
    if (!b) return "That isn't a bank of 32 FM sounds (.syx)";
    page = *b; kind = "dx";
  } else if (slot == 3){
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(std::make_unique<juce::MemoryInputStream>(mb, false)));
    if (!plain(rd.get())) return "That file couldn't be read as audio";
    const int n = (int)std::min<int64_t>(rd->lengthInSamples, 4 * 1024 * 1024);
    juce::AudioBuffer<float> b((int)rd->numChannels, n); rd->read(&b, 0, n, 0, true, true);
    page = euclid::wavToTable(b.getReadPointer(0), (size_t)n);   // its first channel, as the web app takes it
    kind = "wt";
  } else {
    if (mb.getSize() > 3 && memcmp(mb.getData(), "GIF", 3) == 0) return "Use a PNG or a JPEG";   // (JUCE's GIF reader believes the file: a damaged one ended Euclid)
    juce::Image img; try { img = juce::ImageFileFormat::loadFrom(mb.getData(), mb.getSize()); } catch (...) {}   // (a damaged JPEG: patch-juce.sh, the fourth repair)
    if (!img.isValid()) return "That picture couldn't be read";
    const juce::Image sm = img.rescaled(64, 64, juce::Graphics::highResamplingQuality);
    std::vector<float> L(4096);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++){ const auto c = sm.getPixelAt(x, y); L[(size_t)(y * 64 + x)] = (float)(0.2126 * c.getRed() + 0.7152 * c.getGreen() + 0.0722 * c.getBlue()); }
    page = euclid::lumaToTerrain(L.data());
    kind = "tr";
  }
  const juce::String key = euclid::udKey(page.data(), page.size());
  juce::String name = shownName(url).substring(0, 28);
  if (name.isEmpty()) name = kind == "dx" ? "Your bank" : kind == "wt" ? "Your wavetable" : "Your terrain";
  // kept: the page, and the list (newest first, 40 at most, as the web app keeps them)
  const auto dir = dataDir().getChildFile("userdata"); dir.createDirectory();
  if (!whole::write(dir.getChildFile(key + ".bin"), page.data(), page.size())) return whole::NO_ROOM;
  for (int i = userFiles_.size(); --i >= 0;) if (userFiles_[i].key == key && userFiles_[i].kind == kind) userFiles_.remove(i);
  userFiles_.insert(0, { key, kind, name });
  while (userFiles_.size() > 40) userFiles_.removeLast();
  juce::Array<juce::var> idx;
  for (auto& u : userFiles_){ auto* o = new juce::DynamicObject(); o->setProperty("k", u.key); o->setProperty("kind", u.kind); o->setProperty("name", u.name); idx.add(juce::var(o)); }
  whole::write(dir.getChildFile("index.json"), juce::JSON::toString(juce::var(idx), true));
  auto store = std::make_shared<euclid::UserDataStore>(*ud_); (*store)[key.toStdString()] = page; ud_ = store;
  const std::string id = "u:" + key.toStdString();
  edit([ring, slot, id, store](Engine&, Sound& S){
    S.setUserData(store);
    if (ring < 0 || ring >= (int)S.rings.size()) return;
    auto& r = S.rings[(size_t)ring]; if (!r.hasSyn || r.syn.k != "plaits") return;
    if (slot <= 2) r.syn.dx[(size_t)slot] = id; else if (slot == 3){ r.syn.wavetable = id; r.syn.ha = 1; } else { r.syn.terrain = id; r.syn.ha = 1; }
  });
  return {};
}

// ----- hearing a change while stopped (the web app's audition) -----
void App::audition(int ring){
  if (playing_) return;
  const juce::SpinLock::ScopedLockType l(lock_);
  if (ring < 0 || ring >= (int)E_->rings.size() || ring >= (int)S_->rings.size()) return;
  const auto& t = E_->rings[(size_t)ring]; const bool syn = S_->rings[(size_t)ring].hasSyn;
  euclid::NoteEvent e; e.ring = ring; e.ch = t.ch; e.at = S_->now() + 0.01; e.dur = 0.6;
  if (syn){ e.note = t.role == "note" && t.scale != "off" ? E_->stepNote(t, 0) : t.note; e.vel = 110; }
  else { e.note = 60; e.vel = 100; e.pitched = false; }
  S_->play(e, *E_); live.extra(e);
}
void App::audition(int ring, const Ahead& a){
  if (playing_ || a.notes.empty()) return;
  const juce::SpinLock::ScopedLockType l(lock_);
  if (ring < 0 || ring >= (int)E_->rings.size() || ring >= (int)S_->rings.size()) return;
  const double at = S_->now() + 0.01, grp = a.notes[0].grp, t0 = a.notes[0].at;
  for (auto e : a.notes){ if (e.grp != grp) break; e.at = at + (e.at - t0); e.grp = at; e.dur = 0.6; S_->play(e, *E_); live.extra(e); }
}
void App::setKitNamed(const std::string& k){   // the Dub kit comes with its echo, room and sends (applyDubFx)
  auto c = k == "dub" ? S_->master.makeReverb(26) : nullptr;
  edit([k, &c](Engine&, Sound& S){
    S.setKit(k);
    if (k != "dub") return;
    auto& F = S.master.fx; F.steps = 3; F.fb = 55; F.tone = 35; F.pp = true; F.size = 26; F.dlv = 100; F.rlv = 100;
    c = S.master.swapReverb(std::move(c));
    const double d[4] = { 0, 0.55, 0, 0.5 }, r[4] = { 0, 0.10, 0.15, 0.25 };
    for (size_t i = 0; i < 4 && i < S.rings.size(); i++){ S.rings[i].dly = d[i]; S.rings[i].rev = r[i]; }
    S.master.apply(S.now());
  });
  if (k == "dub") reverbSize_ = 26;
  c.reset();
}
// ----- the XY pad's axes (the web app's Perform): each axis drives one thing, as well as being a mod source -----
juce::String App::xyAxisName(int axis) const {
  switch (axis){ case XY_FILTER: return "Filter"; case XY_TENSION: return "Tension"; case XY_COLOUR: return "Colour"; case XY_ECHO: return "Echo";
    case XY_GROOVE: return "Groove"; case XY_SWING: return "Swing"; case XY_MAP: return "Only the map"; default: break; }
  const juce::String to = juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + (xyRing >= 0 && xyRing < (int)view.rings.size() ? view.rings[(size_t)xyRing].name : juce::String("ring"));
  if (axis == XY_TIMBRE) return "Tone" + to;
  if (axis == XY_COLOR) return "Shape" + to;
  return "CC " + juce::String(axis) + to;
}
void App::xyMove(double x, double y){
  const int ax = xyX, ay = xyY, ring = xyRing;
  bool cc = false;
  edit([&](Engine& E, Sound& S){
    E.globals["xy.x"] = x; E.globals["xy.y"] = y;
    auto apply = [&](int axis, double v){
      switch (axis){
        case XY_MAP: return;
        case XY_TENSION: E.harm.tension = juce::jlimit(0.0, 1.0, v); E.harm.fixed.clear(); E.harmTouched(false, playing_); return;
        case XY_COLOUR: E.harm.colour = juce::jlimit(0.0, 1.0, v); E.harm.fixed.clear(); E.harmTouched(false, playing_); return;
        case XY_FILTER: S.master.dj = std::round(v * 200 - 100); S.master.apply(S.now()); return;
        case XY_ECHO: S.master.fx.fb = std::round(v * 85); S.master.apply(S.now()); return;
        case XY_GROOVE: E.grooveAmt = v; return;
        case XY_SWING: E.swing = (int)std::round(50 + v * 25); return;
        case XY_TIMBRE: case XY_COLOR: {
          if (ring < 0 || ring >= (int)S.rings.size() || !S.rings[(size_t)ring].hasSyn) return;
          auto& sy = S.rings[(size_t)ring].syn;
          if (axis == XY_TIMBRE) sy.ti = v; else if (sy.k == "plaits") sy.mo = v; else sy.co = v;
          return; }
        default: cc = true; return;
      }
    };
    apply(ax, x); if (ay != ax) apply(ay, y);
  }, false);
  if (cc && midi.mode.load() != MidiOut::Off){   // a MIDI CC to the ring's channel
    int ch = 1; read([&](const Engine& E, const Sound&){ if (ring >= 0 && ring < (int)E.rings.size()) ch = E.rings[(size_t)ring].ch; });
    const juce::SpinLock::ScopedLockType l(lock_);   // (the sound's thread writes to the same queue)
    if (ax >= 0) midi.cc(ch, ax, (int)std::round(x * 127), 0, true);
    if (ay >= 0 && ay != ax) midi.cc(ch, ay, (int)std::round(y * 127), 0, true);
  }
}
void App::setXyAxes(int x, int y, int ring){
  xyX = x; xyY = y; xyRing = ring;
  if (props){ props->setValue("xyX", x); props->setValue("xyY", y); props->setValue("xyRing", ring); }
  refresh();
}
void App::keepRun(bool on){
  edit([this, on](Engine& E, Sound&){ E.keepSeed = on ? (int64_t)runSeed_ : -1; }, false);
}
void App::resetTranspose(){ edit([](Engine& E, Sound&){ E.transpose = 0; }, false); transpose_ = 0; }
void App::setRollRate(int r){ edit([r](Engine& E, Sound&){ E.rollRate = juce::jlimit(0, 3, r); }, false); if (props) props->setValue("rollRate", r); }

// ----- MIDI timing: how much later the device sounds than the phone, through the mic (the web app's test) -----
void App::latencyTest(std::function<void(const juce::String&)> report){
  if (midi.mode.load() == MidiOut::Off || midi.outputs().isEmpty()){ report("Pick the device under Send to first (and Notes on)."); return; }
  if (latOn_.load()) return;
  stop();
  openMic([this, report](const juce::String& err){
    if (err.isNotEmpty()){ report(err); return; }
    latKeep_ = midi.latencyMs.load(); midi.latencyMs = 0;   // measure the raw delay
    juce::Timer::callAfterDelay(500, [this, report]{
      { const juce::SpinLock::ScopedLockType l(lock_);
        latCh_ = E_->rings.empty() ? 1 : E_->rings[0].ch; latNote_ = E_->rings.empty() ? 36 : E_->rings[0].note;
        const double start = S_->now() + 0.35;
        latMarks_.clear(); for (int k = 0; k < 8; k++) latMarks_.push_back({ start + k * 1.0, start + k * 1.0 + 0.45, false });
        juce::Random rnd(7); latClick_.resize((size_t)std::lround(sr_ * 0.012));
        for (size_t i = 0; i < latClick_.size(); i++) latClick_[i] = (float)((rnd.nextFloat() * 2 - 1) * std::exp(-(double)i / (sr_ * 0.002)) * 0.9);
        latOn_ = true; }
      juce::Timer::callAfterDelay((int)((0.35 + 8 * 1.0 + 0.3) * 1000), [this, report]{
        latOn_ = false; midi.latencyMs = latKeep_;
        std::vector<float> L, R; int chans = 0; const int n = closeMic(L, R, chans);
        std::vector<std::pair<double, double>> marks; for (auto& m : latMarks_) marks.push_back({ m.tp, m.ts });
        L.resize((size_t)std::max(0, n));
        const auto res = lat::find(L, micSr_, micT0_, marks);
        if (res.failPhone){ report("Couldn't hear the phone's clicks. Turn the phone's volume up and try again."); return; }
        if (res.failDevice){ report("Couldn't hear the device. Turn it up, put the phone right next to it, and try again (it plays the first ring's channel)."); return; }
        midi.latencyMs = juce::jlimit(-100, 250, res.ms); saveSettings(); refresh();
        report("The device sounds " + juce::String(res.ms) + " ms after the phone, give or take " + juce::String(res.jitter) + " ms. MIDI now goes out "
               + juce::String((int)midi.latencyMs.load()) + " ms early to line them up." + (res.jitter > 8 ? " That wobble is Bluetooth; a USB cable is steadier." : ""));
      });
    });
  });
}

// ----- following an outside clock (the web app's 43-clock-in): 24 ticks a beat, the tempo from a straight line fitted
// through the last 48 ticks and each step placed where its tick falls on it, so Bluetooth and USB jitter even out.
// Start plays from the top on the next tick, Continue from the song position, Stop stops, and so does silence.
// Audio thread, engine locked.
void App::followClock(){
  const double outLatMs = outLatUs_ / 1000.0;
  auto heardAt = [&](double ms){ return blockAt_ + (ms - wallAtBlock_ - outLatMs) / 1000; };   // a tick's time on the sound's clock, as heard
  MidiOut::ClockEv c;
  while (midi.popClock(c)){
    if (c.type == 0xF2){ if (!playing_) xc_.spp = c.value; continue; }
    if (c.type == 0xFA || c.type == 0xFB){
      if (c.type == 0xFB && playing_) continue;
      if (playing_) stopUnlocked();
      xc_.pos = c.type == 0xFA ? 0 : xc_.spp; xc_.armed = true; xc_.m = 0; xc_.ok = false; continue;
    }
    if (c.type == 0xFC){ xc_.armed = false; if (playing_) stopUnlocked(); continue; }
    const double at = heardAt(c.ms); xc_.lastWall = c.ms;
    if (xc_.armed){ xc_.armed = false; xc_.n = 0; xc_.m = 0; xc_.add(0, at); xc_.ok = false; playUnlocked(std::max(at + midi.clockOffsetMs.load() / 1000, blockAt_), xc_.pos); continue; }
    if (!playing_) continue;
    xc_.n++; xc_.add(xc_.n, at);
    if (xc_.m >= 6){   // least squares: at = a + b * tick
      double sx = 0, sy = 0, sxx = 0, sxy = 0; for (int i = 0; i < xc_.m; i++){ const double x = xc_.px[(size_t)i], y = xc_.py[(size_t)i]; sx += x; sy += y; sxx += x * x; sxy += x * y; }
      const double b = (xc_.m * sxy - sx * sy) / (xc_.m * sxx - sx * sx);
      if (b > 0.004 && b < 0.1){   // 25..625 bpm: anything else is noise
        xc_.b = b; xc_.a = (sy - b * sx) / xc_.m; xc_.ok = true;
        const double nb = 60 / (b * 24); if (std::fabs(nb - E_->bpm) / E_->bpm > 0.004) E_->bpm = nb;
      }
    }
  }
  if (playing_ && xc_.lastWall > 0 && wallAtBlock_ - xc_.lastWall > 600){ xc_.lastWall = 0; stopUnlocked(); }   // the clock went quiet
}
double App::clockStepTime(int64_t k) const {
  return midi.followClock.load() && xc_.ok ? xc_.a + xc_.b * (double)(k - xc_.pos) * 6 + midi.clockOffsetMs.load() / 1000 : -1.0;
}
void App::stopUnlocked(){
  if (!playing_) return;
  playing_ = false; S_->stop(S_->now()); E_->pieceStopped();
  midi.stop();
  if (linkOn.load()){ link.setPlaying(false, link.micros()); linkWasPlaying_ = false; }
}

// ----- share links, as the web app makes and reads them: #s= + base64url(JSON {app, v: 2, name, pattern}), the scenes
// left out and untouched steps not sent -----
static const char* SHARE_BASE = "https://c-u.studio/playground/euclid/";
juce::String App::shareLink(){
  auto st = juce::JSON::parse(currentJson());
  if (auto* o = st.getDynamicObject()){
    o->removeProperty("scenes"); o->removeProperty("parts");   // (the link has the part that plays; Share file has the whole song)
    if (auto* tr = o->getProperty("tracks").getArray())
      for (auto& t : *tr) if (auto* to = t.getDynamicObject()) if (auto* cells = to->getProperty("c").getArray()){
        bool untouched = true;
        for (auto& c : *cells){ juce::StringArray parts; if (auto* a = c.getArray()) for (auto& x : *a) parts.add(x.toString()); if (parts.joinIntoString(",") != "0,100,100,1,0,-1,0,0"){ untouched = false; break; } }
        if (untouched) to->removeProperty("c");
      }
    if (auto* h = o->getProperty("harm").getDynamicObject()){ const auto f = h->getProperty("fixed"); if (f.isVoid() || f.isUndefined() || (f.isArray() && f.getArray()->isEmpty()) || f.isBool()) h->removeProperty("fixed"); }
  }
  auto* w = new juce::DynamicObject(); w->setProperty("app", "euclid"); w->setProperty("v", 2); w->setProperty("name", patternName_); w->setProperty("pattern", st);
  const juce::String json = juce::JSON::toString(juce::var(w), true);
  const juce::MemoryBlock mb(json.toRawUTF8(), json.getNumBytesAsUTF8());
  juce::String b = juce::Base64::toBase64(mb.getData(), mb.getSize());
  b = b.replaceCharacter('+', '-').replaceCharacter('/', '_').trimCharactersAtEnd("=");
  return juce::String(SHARE_BASE) + "#s=" + b;
}
bool App::openLink(const juce::String& text){
  const int at = text.indexOf("s=");
  if (at < 0) return false;
  juce::String b = text.substring(at + 2).upToFirstOccurrenceOf("&", false, false).trim();
  b = b.replaceCharacter('-', '+').replaceCharacter('_', '/'); while (b.length() % 4) b << "=";
  juce::MemoryOutputStream out;
  if (!juce::Base64::convertFromBase64(out, b)) return false;
  return importText(out.toUTF8(), "Shared beat");
}

void App::hearChord(int bar){
  const juce::SpinLock::ScopedLockType l(lock_);
  int notes[6]; const int n = E_->chordNotes(std::max(0, bar), notes, 6); if (n <= 0) return;
  int ring = -1;
  for (int i = 0; i < (int)E_->rings.size() && i < (int)S_->rings.size() && ring < 0; i++) if (S_->rings[(size_t)i].hasSyn && E_->rings[(size_t)i].role == "chord") ring = i;
  for (int i = 0; i < (int)E_->rings.size() && i < (int)S_->rings.size() && ring < 0; i++) if (S_->rings[(size_t)i].hasSyn) ring = i;
  if (ring < 0) return;
  const auto& t = E_->rings[(size_t)ring];
  for (int k = 0; k < n; k++){
    euclid::NoteEvent e; e.ring = ring; e.ch = t.ch; e.note = juce::jlimit(0, 127, 48 + notes[k]); e.vel = 92; e.at = S_->now() + 0.01 + k * 0.012; e.dur = 0.9;
    e.pitched = true; e.grp = S_->now() + 0.01; e.gain = 1 / std::sqrt((double)n); e.rd = E_->stepDur(); e.hasLen = true;
    S_->play(e, *E_); live.extra(e);
  }
}
std::vector<App::ChordAt> App::chordsAhead(int bar, int n){
  std::vector<ChordAt> out;
  const juce::SpinLock::ScopedLockType l(lock_);
  bar = std::max(0, bar);
  const std::string now = E_->chordName(bar);
  if (now.empty()) return out;
  int b0 = bar; while (b0 > 0 && bar - b0 < 32 && E_->chordName(b0 - 1) == now) b0--;
  const int L = E_->harm.loop > 0 ? E_->harm.loop : 0;
  auto idxAt = [&](int b){ return L ? ((E_->chordIndexAt(b) % L) + L) % L : -1; };
  ChordAt cur{ juce::String(now), b0, 1, idxAt(b0) };
  for (int b = b0 + 1; b < bar + 96 && (int)out.size() < n; b++){
    const std::string c = E_->chordName(b);
    if (c == cur.name.toStdString() && idxAt(b) == cur.idx){ cur.bars++; continue; }
    out.push_back(cur); cur = ChordAt{ juce::String(c), b, 1, idxAt(b) };
  }
  if ((int)out.size() < n) out.push_back(cur);
  return out;
}
std::vector<juce::String> App::chordNames(int n){
  std::vector<juce::String> out; const juce::SpinLock::ScopedLockType l(lock_);
  for (int c = 0; c < n; c++) out.push_back(juce::String(E_->chordLabel(c)));
  return out;
}
