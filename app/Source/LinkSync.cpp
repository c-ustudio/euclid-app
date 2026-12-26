// the only file that sees Link (and its Asio): its defines stay here
#include "LinkSync.h"
#if EUCLID_LINK
#ifndef LINK_PLATFORM_UNIX
 #if defined(__APPLE__)
  #define LINK_PLATFORM_UNIX 1
  #define LINK_PLATFORM_MACOSX 1
 #elif defined(_WIN32)
  #define LINK_PLATFORM_WINDOWS 1
 #else
  #define LINK_PLATFORM_UNIX 1
  #define LINK_PLATFORM_LINUX 1
 #endif
#endif
#ifndef ASIO_STANDALONE
 #define ASIO_STANDALONE 1
 #define ASIO_NO_TYPEID 1
#endif
#include <ableton/Link.hpp>
#include <cmath>

using std::chrono::microseconds;

struct LinkSync::Impl { ableton::Link link{ 120.0 }; };

LinkSync::LinkSync() : d(std::make_unique<Impl>()){ d->link.enableStartStopSync(true); }
LinkSync::~LinkSync(){ d->link.enable(false); }
void LinkSync::enable(bool on){ d->link.enable(on); }
bool LinkSync::enabled() const { return d->link.isEnabled(); }
int LinkSync::peers() const { return (int)d->link.numPeers(); }
int64_t LinkSync::micros() const { return d->link.clock().micros().count(); }

LinkSync::State LinkSync::at(int64_t us) const {
  const auto s = d->link.captureAudioSessionState();
  return { s.tempo(), s.beatAtTime(microseconds(us), 4), s.isPlaying() };
}
void LinkSync::setTempo(double bpm, int64_t us){
  auto s = d->link.captureAudioSessionState(); s.setTempo(bpm, microseconds(us)); d->link.commitAudioSessionState(s);
}
int64_t LinkSync::nextBar(int64_t us) const {
  const auto s = d->link.captureAudioSessionState();
  const double b = s.beatAtTime(microseconds(us), 4);
  return s.timeAtBeat(std::ceil(b / 4 + 1e-9) * 4, 4).count();
}
void LinkSync::setPlaying(bool playing, int64_t us){
  auto s = d->link.captureAppSessionState(); s.setIsPlaying(playing, microseconds(us)); d->link.commitAppSessionState(s);
}
bool LinkSync::sessionPlaying() const { return d->link.captureAppSessionState().isPlaying(); }
#else   // without it: always off
struct LinkSync::Impl {};
LinkSync::LinkSync() = default;
LinkSync::~LinkSync() = default;
void LinkSync::enable(bool){}
bool LinkSync::enabled() const { return false; }
int LinkSync::peers() const { return 0; }
int64_t LinkSync::micros() const { return 0; }
LinkSync::State LinkSync::at(int64_t) const { return {}; }
void LinkSync::setTempo(double, int64_t){}
int64_t LinkSync::nextBar(int64_t us) const { return us; }
void LinkSync::setPlaying(bool, int64_t){}
bool LinkSync::sessionPlaying() const { return false; }
#endif
