#include "Midi.h"
#include <algorithm>
#include <cmath>

using namespace juce;

static double nowMs(){ return Time::getMillisecondCounterHiRes(); }

MidiOut::MidiOut() : Thread("Euclid MIDI"){ pending_.reserve(Q); startThread(Thread::Priority::highest); }
MidiOut::~MidiOut(){
  stopThread(1000);
  // nothing left hanging on the other end
  for (auto& e : pending_) if ((e.b[0] & 0xF0) == 0x80) sendNow(e.b, 3);
  for (int ch = 0; ch < 16; ch++){ const uint8 b[3] = { (uint8)(0xB0 | ch), 123, 0 }; sendNow(b, 3); }
  const ScopedLock l(lock_);
  for (auto& i : ins_) i->stop();
  ins_.clear(); outs_.clear();
}

// ----- devices -----
StringArray MidiOut::outputs() const { const ScopedLock l(lock_); StringArray s; for (auto& o : outs_) s.add(o->getName()); return s; }
StringArray MidiOut::inputs() const { const ScopedLock l(lock_); StringArray s; for (auto& i : ins_) s.add(i->getName()); return s; }
bool MidiOut::isOutputOn(const String& id) const { const ScopedLock l(lock_); for (auto& o : outs_) if (o->getIdentifier() == id) return true; return false; }
bool MidiOut::isInputOn(const String& id) const { const ScopedLock l(lock_); for (auto& i : ins_) if (i->getIdentifier() == id) return true; return false; }
void MidiOut::setOutput(const MidiDeviceInfo& d, bool on){
  const ScopedLock l(lock_);
  for (auto& o : outs_) if (o->getIdentifier() == d.identifier) for (int ch = 0; ch < 16; ch++) o->sendMessageNow(MidiMessage::allNotesOff(ch + 1));
  outs_.erase(std::remove_if(outs_.begin(), outs_.end(), [&](auto& o){ return o->getIdentifier() == d.identifier; }), outs_.end());
  wantOut_.removeString(d.name);
  if (on){ if (auto o = MidiOutput::openDevice(d.identifier)){ outs_.push_back(std::move(o)); wantOut_.addIfNotAlreadyThere(d.name); } }
}
void MidiOut::setInput(const MidiDeviceInfo& d, bool on){
  const ScopedLock l(lock_);
  for (auto& i : ins_) if (i->getIdentifier() == d.identifier) i->stop();
  ins_.erase(std::remove_if(ins_.begin(), ins_.end(), [&](auto& i){ return i->getIdentifier() == d.identifier; }), ins_.end());
  wantIn_.removeString(d.name);
  if (on){ if (auto i = MidiInput::openDevice(d.identifier, this)){ i->start(); ins_.push_back(std::move(i)); wantIn_.addIfNotAlreadyThere(d.name); } }
}
void MidiOut::reconnect(){
  StringArray wo, wi; { const ScopedLock l(lock_); wo = wantOut_; wi = wantIn_; }
  for (auto& d : MidiOutput::getAvailableDevices()) if (wo.contains(d.name) && !isOutputOn(d.identifier)) setOutput(d, true);
  for (auto& d : MidiInput::getAvailableDevices()) if (wi.contains(d.name) && !isInputOn(d.identifier)) setInput(d, true);
}
void MidiOut::save(PropertiesFile& p) const {
  const ScopedLock l(lock_);
  p.setValue("midiMode", mode.load()); p.setValue("midiPhoneSound", phoneSound.load()); p.setValue("midiFollow", followClock.load());
  p.setValue("midiLat", latencyMs.load()); p.setValue("clockOffset", clockOffsetMs.load()); p.setValue("midiOuts", wantOut_.joinIntoString("\n")); p.setValue("midiIns", wantIn_.joinIntoString("\n"));
}
void MidiOut::load(PropertiesFile& p){
  mode = p.getIntValue("midiMode", Off); phoneSound = p.getBoolValue("midiPhoneSound", true); followClock = p.getBoolValue("midiFollow", false);
  latencyMs = p.containsKey("midiLat") ? p.getDoubleValue("midiLat", 0) : -p.getDoubleValue("midiOffset", 0);   // the old offset was "later"
  clockOffsetMs = p.getDoubleValue("clockOffset", 0);
  { const ScopedLock l(lock_); wantOut_ = StringArray::fromLines(p.getValue("midiOuts")); wantOut_.removeEmptyStrings(); wantIn_ = StringArray::fromLines(p.getValue("midiIns")); wantIn_.removeEmptyStrings(); }
  reconnect();
}

// ----- from the audio thread -----
void MidiOut::push(const Ev& e){
  int s1, n1, s2, n2; fifo_.prepareToWrite(1, s1, n1, s2, n2);
  if (n1 > 0) q_[(size_t)s1] = e; else if (n2 > 0) q_[(size_t)s2] = e; else return;   // full: drop it rather than wait
  fifo_.finishedWrite(n1 + n2);
}
void MidiOut::note(int ch, int note, int vel, double inSec, double lenSec){
  if (mode.load() == Off) return;
  const double t = nowMs() + inSec * 1000 - latencyMs.load();
  const uint8 c = (uint8)((ch - 1) & 15);
  push({ t, { (uint8)(0x90 | c), (uint8)jlimit(0, 127, note), (uint8)jlimit(1, 127, vel) }, 3 });
  push({ t + jmax(10.0, lenSec * 1000), { (uint8)(0x80 | c), (uint8)jlimit(0, 127, note), 0 }, 3 });
}
void MidiOut::cc(int ch, int cc, int value, double inSec, bool force){
  if (mode.load() == Off) return;
  push({ nowMs() + inSec * 1000 - latencyMs.load(), { (uint8)(0xB0 | ((ch - 1) & 15)), (uint8)(cc & 127), (uint8)jlimit(0, 127, value) }, force ? 4 : 3 });
}
void MidiOut::start(double inSec, double bpm){
  bpm_ = bpm;
  const double t = nowMs() + inSec * 1000 - latencyMs.load();
  if (mode.load() == NotesClock) push({ t, { 0xFA, 0, 0 }, 1 });
  clockStart_ = t;
}
void MidiOut::stop(){ clockStart_ = -1; push({ 0, { 0, 0, 0 }, -1 }); }   // a marker, in order with what's around it

// ----- the MIDI thread -----
void MidiOut::sendNow(const uint8* b, int n){
  if (tap) tap(b, n, nowMs());
  if (n == 3 && (b[0] & 0xF0) == 0x90 && b[2] > 0){ const juce::SpinLock::ScopedLockType sl(sentLock_); const int k = (b[0] & 15) * 128 + (b[1] & 127); sent_[(size_t)k][(size_t)(sentN_[(size_t)k]++ & 7)] = nowMs(); }
  const ScopedLock l(lock_);
  if (outs_.empty()) return;
  const MidiMessage m = n == 1 ? MidiMessage(b[0]) : n == 2 ? MidiMessage(b[0], b[1]) : MidiMessage(b[0], b[1], b[2]);
  for (auto& o : outs_) o->sendMessageNow(m);
}
void MidiOut::panic(){
  pending_.clear(); held_.clear();
  for (int ch = 0; ch < 16; ch++){ const uint8 b[3] = { (uint8)(0xB0 | ch), 123, 0 }; sendNow(b, 3); }
}
void MidiOut::run(){
  while (!threadShouldExit()){
    // take what the audio thread scheduled
    int s1, n1, s2, n2; fifo_.prepareToRead(fifo_.getNumReady(), s1, n1, s2, n2);
    auto take = [&](const Ev& e){
      if (e.n >= 0){ pending_.push_back(e); return; }
      // Stop: what was still to come before it is dropped, what's sounding gets its note-off now
      std::vector<Ev> offs; for (auto& p : pending_) if ((p.b[0] & 0xF0) == 0x80 && p.n > 0) offs.push_back(p);
      pending_.clear(); held_.clear(); nextTick_ = -1;
      for (auto& p : offs) sendNow(p.b, 3);
      if (mode.load() == NotesClock){ const uint8 b = 0xFC; sendNow(&b, 1); }
    };
    for (int i = 0; i < n1; i++) take(q_[(size_t)(s1 + i)]);
    for (int i = 0; i < n2; i++) take(q_[(size_t)(s2 + i)]);
    fifo_.finishedRead(n1 + n2);
    if (n1 + n2 > 0) std::stable_sort(pending_.begin(), pending_.end(), [](const Ev& a, const Ev& b){ return a.t < b.t; });
    const double now = nowMs();
    size_t k = 0;
    for (; k < pending_.size() && pending_[k].t <= now + 0.3; k++){
      Ev& e = pending_[k]; const int type = e.b[0] & 0xF0, ch = e.b[0] & 15;
      if (type == 0x90){   // the voice cap per channel, as the web app
        auto& h = held_[ch]; h.erase(std::remove_if(h.begin(), h.end(), [&](double off){ return off <= e.t; }), h.end());
        if ((int)h.size() >= voiceCap.load()){ // skip it, and its note-off
          for (size_t j = k + 1; j < pending_.size(); j++) if ((pending_[j].b[0] & 0xF0) == 0x80 && (pending_[j].b[0] & 15) == ch && pending_[j].b[1] == e.b[1]){ pending_[j].n = 0; break; }
          continue;
        }
        double off = e.t + 10; for (size_t j = k + 1; j < pending_.size(); j++) if ((pending_[j].b[0] & 0xF0) == 0x80 && (pending_[j].b[0] & 15) == ch && pending_[j].b[1] == e.b[1]){ off = pending_[j].t; break; }
        h.push_back(off);
      } else if (type == 0xB0){   // CC lanes: no repeats, and at most one every 15 ms per lane (BLE has little room)
        auto& last = ccLast_.try_emplace(ch * 128 + e.b[1], std::make_pair(-1, -1e9)).first->second;
        if (last.first == e.b[2]) continue;
        if (e.n != 4 && e.t - last.second < 15) continue;
        last = { e.b[2], e.t }; e.n = 3;
      }
      if (e.n > 0) sendNow(e.b, e.n);
    }
    pending_.erase(pending_.begin(), pending_.begin() + (long)k);

    // the clock: 24 a beat from Start, following tempo changes from tick to tick
    const double cs = clockStart_.load();
    if (mode.load() == NotesClock && cs >= 0){
      if (nextTick_ < 0) nextTick_ = cs;
      while (nextTick_ <= now + 0.3){ const uint8 b = 0xF8; if (nextTick_ >= now - 20) sendNow(&b, 1); nextTick_ += 60000.0 / (jmax(20.0, bpm_.load()) * 24); }
    } else nextTick_ = -1;

    double wake = now + 2;
    if (!pending_.empty()) wake = jmin(wake, pending_.front().t);
    if (nextTick_ >= 0) wake = jmin(wake, nextTick_);
    const double ms = wake - nowMs();
    if (ms > 1.2) wait((int)(ms - 0.8)); else if (ms > 0.05) Thread::yield();
  }
}

// ----- coming in -----
void MidiOut::pushClock(const ClockEv& e){
  int s1, n1, s2, n2; clkFifo_.prepareToWrite(1, s1, n1, s2, n2);
  if (n1 > 0) clk_[(size_t)s1] = e; else if (n2 > 0) clk_[(size_t)s2] = e; else return;
  clkFifo_.finishedWrite(n1 + n2);
}
bool MidiOut::popClock(ClockEv& e){
  int s1, n1, s2, n2; clkFifo_.prepareToRead(1, s1, n1, s2, n2);
  if (n1 + n2 == 0) return false;
  e = n1 > 0 ? clk_[(size_t)s1] : clk_[(size_t)s2]; clkFifo_.finishedRead(n1 + n2); return true;
}
void MidiOut::handleIncomingMidiMessage(MidiInput*, const MidiMessage& m){
  if (onAny && !m.isActiveSense() && (followClock.load() || !m.isMidiClock())) onAny();
  if (followClock.load()){   // for the audio thread, which places the steps on the ticks
    const double ms = m.getTimeStamp() > 0 ? m.getTimeStamp() * 1000 : nowMs();
    const uint8* raw = m.getRawData();
    if (m.isMidiClock()) pushClock({ 0xF8, 0, ms });
    else if (m.isMidiStart()) pushClock({ 0xFA, 0, ms });
    else if (m.isMidiContinue()) pushClock({ 0xFB, 0, ms });
    else if (m.isMidiStop()) pushClock({ 0xFC, 0, ms });
    else if (m.getRawDataSize() >= 3 && raw[0] == 0xF2) pushClock({ 0xF2, (raw[2] << 7) | raw[1], ms });
  }
  if (m.isMidiClock()){
    const double t = m.getTimeStamp() > 0 ? m.getTimeStamp() * 1000 : nowMs();
    if (lastTick_ > 0){
      const double d = t - lastTick_;
      if (d > 2 && d < 200){ tickAvg_ = ticks_ < 4 ? d : tickAvg_ * 0.92 + d * 0.08; ticks_++; if (ticks_ > 12) inBpm = std::round(60000.0 / (tickAvg_ * 24) * 10) / 10; }
    }
    lastTick_ = t;
  } else if (m.isMidiStart() || m.isMidiContinue()){ inStart++; ticks_ = 0; lastTick_ = 0; }
  else if (m.isMidiStop()){ inStop++; }
  else if (m.isController() && onCc) onCc(m.getControllerNumber(), m.getControllerValue());
  else if ((m.isNoteOn() || m.isNoteOff()) && onNote){
    const int ch = m.getChannel(); if (keyChannel && ch != keyChannel) return;
    const double t = m.getTimeStamp() > 0 ? m.getTimeStamp() * 1000 : nowMs();
    if (isEcho(ch - 1, m.getNoteNumber(), t)) return;
    onNote(ch, m.getNoteNumber(), m.isNoteOn() ? m.getVelocity() : 0, t);
  }
}
bool MidiOut::isEcho(int ch, int note, double ms){
  const juce::SpinLock::ScopedLockType sl(sentLock_); const int k = (ch & 15) * 128 + (note & 127);
  for (double w : sent_[(size_t)k]) if (w > 0 && ms >= w - 15 && ms <= w + 120) return true;
  return false;
}
