#include "OscOut.h"
#include <cmath>
#include <array>
#include <vector>

using namespace juce;

namespace eui {

OscOut::OscOut(euclid::LiveBus& bus) : Thread("Euclid OSC"), bus_(bus) {}
OscOut::~OscOut(){ stop(); }

bool OscOut::start(const String& host, int port, double leadMs){
  stop();
  if (host.isEmpty() || port <= 0 || port > 65534) return false;
  if (!num_.connect(host, port)) return false;
  txt_.connect(host, port + 1);
  host_ = host; port_ = port; lead_ = leadMs / 1000.0;
  { std::lock_guard<std::mutex> l(m_); sentNames_.clear(); sentPattern_.clear(); sentChord_.clear(); }
  for (auto& g : gateOff_) g = 0;
  sub_ = bus_.subscribe();
  on_ = true; startThread(Thread::Priority::high);
  return true;
}
void OscOut::stop(){
  if (!on_.exchange(false) && !isThreadRunning()) return;
  stopThread(500);
  if (sub_ >= 0){ bus_.unsubscribe(sub_); sub_ = -1; }
  num_.disconnect(); txt_.disconnect();
}
String OscOut::target() const { return host_ + ":" + String(port_); }
void OscOut::setNames(const StringArray& rings, const String& pattern){ std::lock_guard<std::mutex> l(m_); names_ = rings; pattern_ = pattern; }
void OscOut::send(OSCBundle& b, const String& addr, float v){ b.addElement(OSCMessage(OSCAddressPattern(addr), v)); }

void OscOut::run(){
  std::vector<euclid::LiveEvent> pend;
  euclid::LiveState st; bool have = false; double lastCont = 0, lastAgain = 0;
  std::array<float, 4> lastMacro{ { -1, -1, -1, -1 } };
  while (!threadShouldExit()){
    const double wall = euclid::LiveBus::wallNow();
    if (bus_.read(st)) have = true;
    euclid::LiveEvent e; while (sub_ >= 0 && bus_.pop(sub_, e)) pend.push_back(e);
    if (have){
      const double heard = st.timeAt(wall) + lead_;
      OSCBundle now, text;
      // what's heard now: hits, steps, chords
      for (size_t k = 0; k < pend.size();){
        const auto& x = pend[k];
        if (x.at > heard){ k++; continue; }
        if (heard - x.at < 0.25){   // (too late to matter: dropped)
          if (x.type == euclid::LiveType::Hit && x.ring < euclid::MAX_RINGS){
            const String r = "/euclid/ring/" + String(x.ring + 1);
            count_[x.ring] += 1; gateOff_[x.ring] = wall + 0.05;
            send(now, r + "/hit", x.vel / 127.f); send(now, r + "/count", count_[x.ring]);
            send(now, r + "/note", (float)x.note); send(now, r + "/step", (float)x.step);
            OSCMessage all("/euclid/hit"); all.addInt32(x.ring + 1); all.addInt32(x.note); all.addFloat32(x.vel / 127.f); all.addFloat32(x.dur); text.addElement(all);
          } else if (x.type == euclid::LiveType::Step){
            send(now, "/euclid/step", (float)x.step);
            if (x.step % 16 == 0) send(now, "/euclid/bar", (float)(x.step / 16));
          } else if (x.type == euclid::LiveType::Chord){
            send(now, "/euclid/chord/root", (float)x.note); send(now, "/euclid/chord/size", (float)x.vel);
          }
        }
        pend.erase(pend.begin() + (long)k);
      }
      // gates back down
      for (int i = 0; i < euclid::MAX_RINGS; i++)
        if (gateOff_[i] > 0 && wall >= gateOff_[i]){ gateOff_[i] = 0; send(now, "/euclid/ring/" + String(i + 1) + "/hit", 0.f); }
      // the continuous values, about 60 a second
      if (wall - lastCont > 1.0 / 60){
        lastCont = wall;
        const bool again = wall - lastAgain > 3;   // now and then everything, for a listener that joined late
        if (again) lastAgain = wall;
        const double step = st.stepAt(wall + lead_);   // (as the hits: what will be heard by the time it shows)
        send(now, "/euclid/playing", st.playing ? 1.f : 0.f); send(now, "/euclid/bpm", (float)st.bpm);
        if (step >= 0){ const double beat = step / 4; send(now, "/euclid/beat", (float)beat); send(now, "/euclid/phase", (float)(beat - std::floor(beat))); }
        for (int k = 0; k < 4; k++) if (st.macro[k] != lastMacro[(size_t)k] || again){ lastMacro[(size_t)k] = st.macro[k]; send(now, "/euclid/macro/" + String(k + 1), st.macro[k]); }
        send(now, "/euclid/x", st.x); send(now, "/euclid/y", st.y); send(now, "/euclid/arc", st.arc);
        send(now, "/euclid/deja", st.dejaBar >= 0 ? st.dejaVu : 0.f); send(now, "/euclid/deja/bar", (float)st.dejaBar);
        for (int i = 0; i < st.nRings && i < euclid::MAX_RINGS; i++){
          const auto& R = st.rings[i]; const String r = "/euclid/ring/" + String(i + 1);
          send(now, r + "/level", R.env); send(now, r + "/lfo1", R.lfo1); send(now, r + "/lfo2", R.lfo2);
          send(now, r + "/mute", (R.flags & euclid::LIVE_HUSHED) ? 1.f : 0.f); send(now, r + "/len", (float)R.n);
          float f = 0; const int pos = R.stepAt(wall + lead_ - st.wall, f);
          if (pos >= 0){ send(now, r + "/pos", (float)pos + f); if (R.n > 0) send(now, r + "/phase", ((float)pos + f) / (float)R.n); }
        }
        // the names: when they change (and now and then)
        const String chord(st.chord);
        std::lock_guard<std::mutex> l(m_);
        if (chord != sentChord_ || again){ sentChord_ = chord; text.addElement(OSCMessage("/euclid/chord/name", chord)); }
        if (names_ != sentNames_ || again){ sentNames_ = names_; for (int i = 0; i < names_.size(); i++) text.addElement(OSCMessage(OSCAddressPattern("/euclid/ring/" + String(i + 1) + "/name"), names_[i])); }
        if (pattern_ != sentPattern_ || again){ sentPattern_ = pattern_; text.addElement(OSCMessage("/euclid/pattern", pattern_)); }
      }
      if (now.size() > 0 && num_.send(now)) sent_ += (uint32_t)now.size();
      if (text.size() > 0 && txt_.send(text)) sent_ += (uint32_t)text.size();
    }
    if (pend.size() > 4096) pend.erase(pend.begin(), pend.begin() + 2048);   // (nobody playing them out)
    Thread::wait(1);
  }
}

}  // namespace eui
