#include "euclid/host.h"
#include "euclid/live.h"
#include <algorithm>
#include <cmath>

namespace euclid {

// ---------- MidiWriter: midiNoteOut and ccSendTo ----------
void MidiWriter::note(const NoteEvent& e, double stepDur, std::vector<MidiMsg>& out){
  const int ch = (e.ch - 1) & 15;
  const double durSec = e.durStep * stepDur;
  const double offStep = e.atStep + std::max(0.010, e.hasLen ? durSec - 0.004 : durSec * 0.5) / stepDur;
  auto& live = live_[ch];
  live.erase(std::remove_if(live.begin(), live.end(), [&](double t){ return t <= e.atStep; }), live.end());
  if ((int)live.size() >= voiceCap) return;
  live.push_back(offStep);
  MidiMsg on; on.atStep = e.atStep; on.b[0] = (uint8_t)(0x90 | ch); on.b[1] = (uint8_t)e.note; on.b[2] = (uint8_t)e.vel; on.ring = e.ring;
  MidiMsg off; off.atStep = offStep; off.b[0] = (uint8_t)(0x80 | ch); off.b[1] = (uint8_t)e.note; off.b[2] = 0; off.ring = e.ring;
  out.push_back(on); out.push_back(off);
}
void MidiWriter::cc(const CcEvent& e, double stepDur, std::vector<MidiMsg>& out){
  (void)stepDur;
  const int ch = (e.ch - 1) & 15, val = (int)clampd(jsRound(e.value), 0, 127), key = ch * 128 + e.cc;
  auto it = ccState_.find(key);
  if (it != ccState_.end()){
    if (it->second.v == val) return;
    if (!e.force && (e.at - it->second.atSec) * 1000 < 15) return;
  }
  MidiMsg m; m.atStep = e.atStep; m.b[0] = (uint8_t)(0xB0 | ch); m.b[1] = (uint8_t)e.cc; m.b[2] = (uint8_t)val; m.ring = e.ring;
  out.push_back(m);
  ccState_[key] = CcState{ val, e.at };
}

// ---------- HostClock ----------
void HostClock::schedule(double untilEngineStep){
  std::vector<NoteEvent> notes; std::vector<CcEvent> ccs;
  const int target = (int)std::ceil(untilEngineStep - 1e-9);
  while (E.stepCount() < target){
    notes.clear(); ccs.clear();
    E.run(E.nextTime() + 1e-9, notes, ccs);
    W.voiceCap = E.harm.cap;
    // notes and CCs go out in the order the engine made them (the voice cap counts in that order)
    for (auto& n : notes) W.note(n, E.stepDur(), pending_);
    for (auto& c : ccs) W.cc(c, E.stepDur(), pending_);
    if (live) live->scheduled(E, notes);
  }
}
bool HostClock::engineTime(double hostStep, double& t) const {
  if (!running_) return false;
  const double s = hostStep - offset_; const int64_t k = (int64_t)std::floor(s);
  double a, b;
  if (!E.stepTime(k, a)) return false;
  if (!E.stepTime(k + 1, b)) b = a + E.stepDur();
  t = a + (s - (double)k) * (b - a);
  return true;
}
void HostClock::startAt(double hostStep, std::vector<Out>& out, int sample){
  allNotesOff(out, sample);
  running_ = true; offset_ = 0;
  E.start(seed, onJump == OnJump::Restart); W.reset(); pending_.clear();
  dropBefore_ = hostStep;                  // the run up to here plays silently: a position always plays the same
  schedule(std::floor(hostStep));          // (repeats from before it that land later are still flushed later, and dropped then)
}
void HostClock::allNotesOff(std::vector<Out>& out, int sample){
  for (auto& h : held_) for (int i = 0; i < h.second; i++) out.push_back(Out{ sample, { (uint8_t)(0x80 | (h.first >> 7)), (uint8_t)(h.first & 127), 0 }, 3 });
  held_.clear();
  pending_.clear();
}
void HostClock::process(bool playing, double ppqStart, double bpm, int numSamples, double sampleRate, std::vector<Out>& out){
  if (!playing){ if (running_){ allNotesOff(out, 0); running_ = false; } expectPpq_ = -1; return; }
  if (bpm <= 0 || numSamples <= 0 || sampleRate <= 0) return;
  E.bpm = bpm;
  const double blockQ = numSamples / sampleRate * bpm / 60.0, hostStart = ppqStart * 4, hostEnd = (ppqStart + blockQ) * 4;
  if (!running_) startAt(hostStart, out, 0);
  else if (std::fabs(ppqStart - expectPpq_) > 1e-3){         // the host jumped: a loop, a locate
    if (onJump == OnJump::Restart) startAt(hostStart, out, 0);
    else offset_ = hostStart - (expectPpq_ * 4 - offset_);  // carry on from where the run was
  }
  schedule(hostEnd - offset_ + lookaheadSteps);
  std::stable_sort(pending_.begin(), pending_.end(), [](const MidiMsg& a, const MidiMsg& b){ return a.atStep < b.atStep; });
  size_t i = 0;
  for (; i < pending_.size(); i++){
    const MidiMsg& m = pending_[i];
    const double hs = m.atStep + offset_;
    if (hs >= hostEnd) break;
    int sample = (int)std::floor((hs - hostStart) / (hostEnd - hostStart) * numSamples);
    sample = std::max(0, std::min(numSamples - 1, sample));
    const int k = (m.b[0] & 15) << 7 | m.b[1], st = m.b[0] & 0xF0;
    if (st != 0x80 && m.atStep < dropBefore_ - 1e-9) continue;   // made for before the start: its note-off finds nothing held
    if (st == 0x90) held_[k]++;
    else if (st == 0x80){ auto it = held_.find(k); if (it == held_.end()) continue; if (--it->second <= 0) held_.erase(it); }
    out.push_back(Out{ sample, { m.b[0], m.b[1], m.b[2] }, m.len });
  }
  pending_.erase(pending_.begin(), pending_.begin() + i);
  expectPpq_ = ppqStart + blockQ;
}

}  // namespace euclid
