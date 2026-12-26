#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "Phone.h"
#include "LivingKey.h"
#include "ScopeView.h"
#include "RingsView.h"
#include "Screen.h"
#include "Lists.h"
#include "App.h"

namespace phone {
SoundLog& soundLog(){ static SoundLog l; return l; }
static int ticks_ = 0;
int ticks(){ return ticks_; }
juce::String& pageAsked(){ static juce::String p; return p; }
static juce::ScopedMessageBox& shared(){ static juce::ScopedMessageBox b; return b; }
void share(const juce::Array<juce::URL>& files){ shared() = juce::ContentSharer::shareFilesScoped(files, [](bool, const juce::String&){}); }
void shareText(const juce::String& text){ shared() = juce::ContentSharer::shareTextScoped(text, [](bool, const juce::String&){}); }
void shareDone(){ shared().close(); }

std::vector<Way> waysFrom(const juce::String& lines){
  std::vector<Way> all;
  for (const auto& l : juce::StringArray::fromLines(lines)){
    auto t = juce::StringArray::fromTokens(l, "\t", ""); if (t.size() < 3) continue;
    const int id = t[0].getIntValue(), kind = t[1].getIntValue(); juce::String name = t[2].trim(), group;
    switch (kind){
      case 2: group = "speaker"; name = "Speaker"; break;                                  // (its own name is the phone's)
      case 3: case 4: group = "cable"; name = "Headphones, by cable"; break;
      case 5: case 6: case 19: group = "line"; name = "By cable"; break;
      case 11: case 12: case 22: group = "usb"; if (name.isEmpty()) name = "USB"; break;
      case 9: case 10: case 29: group = "hdmi"; name = "TV or screen"; break;
      case 13: group = "dock"; name = "Dock"; break;
      case 8: case 23: case 26: case 27: group = "bt"; if (name.isEmpty()) name = "Bluetooth"; break;
      default: continue;                                                                   // the earpiece, a call's Bluetooth, telephony, a safe speaker for alarms, other machines
    }
    const juce::String key = group == "bt" || group == "usb" ? group + ":" + name : group;
    bool twice = false; for (const auto& w : all) twice = twice || w.key == key;           // (earbuds with both kinds of Bluetooth)
    if (!twice) all.push_back({ key, name, id, group != "bt" });
  }
  return all;
}
juce::String& waysForTests(){ static juce::String l("1\t2\tThis computer\n"); return l; }
juce::String blocked(bool bluetooth){
  if (!bluetooth) return "No microphone: allow it in Settings, Apps, Euclid";
 #if JUCE_ANDROID
  if (juce::getAndroidSDKVersion() < 31) return "No Bluetooth: allow Location in Settings, Apps";   // (Android 11 and older want that one to look for it)
 #endif
  return "No Bluetooth: allow Nearby devices in Settings, Apps";
}
#if JUCE_ANDROID
using namespace juce;
// a method of EuclidActivity (JUCE's activity can be another one while a dialog is up: then nothing happens)
template <typename F> static void onActivity(const char* name, const char* sig, F&& call){
  auto* env = getEnv(); if (!env) return;
  const LocalRef<jobject> a = getMainActivity(); if (a.get() == nullptr) return;
  const LocalRef<jclass> c(env->GetObjectClass(a.get()));
  const jmethodID m = env->GetMethodID(c.get(), name, sig);
  if (m == nullptr || env->ExceptionCheck()){ env->ExceptionClear(); return; }
  call(env, a.get(), m);
  if (env->ExceptionCheck()) env->ExceptionClear();
}
void tick(){ ticks_++; onActivity("touchTick", "()V", [](JNIEnv* e, jobject a, jmethodID m){ e->CallVoidMethod(a, m); }); }
void watch(Component& window, Rectangle<int> r){
  auto* peer = window.getPeer(); if (!peer) return;
  static uint32 lastPeer = 0; static Rectangle<int> last;
  auto* view = (jobject)peer->getNativeHandle();       // JUCE's own view, in its own window: the activity's never sees a touch
  const bool fresh = peer->getUniqueID() != lastPeer;  // a new one (after a turn, a dialog)
  // 60 frames a second, every one of them shown: at 120 the phone can't finish one in time, so they queue up behind each other
  // (the grid on the Pixel 8: 26 ms from its turn to the glass at 120, 18 at 60) and it gets hot, which slows it further
  static int calls = 0;
  if (fresh || ++calls % 30 == 0) onActivity("steady", "(Landroid/view/View;F)V", [&](JNIEnv* e, jobject a, jmethodID m){ e->CallVoidMethod(a, m, view, (jfloat)60); });
  if (!fresh && r == last) return;
  if (fresh) onActivity("watchTouches", "(Landroid/view/View;)V", [&](JNIEnv* e, jobject a, jmethodID m){ e->CallVoidMethod(a, m, view); });
  lastPeer = peer->getUniqueID(); last = r;
  double k = 1; if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) k = d->scale;
  if (!r.isEmpty()) r -= peer->getBounds().getPosition();
  onActivity("keepBackOff", "(Landroid/view/View;IIII)V", [&](JNIEnv* e, jobject a, jmethodID m){
    e->CallVoidMethod(a, m, view, (jint)roundToInt(r.getX() * k), (jint)roundToInt(r.getY() * k), (jint)roundToInt(r.getRight() * k), (jint)roundToInt(r.getBottom() * k)); });
}
bool startGone(){ bool gone = true; onActivity("startGone", "()Z", [&](JNIEnv* e, jobject a, jmethodID m){ gone = e->CallBooleanMethod(a, m) != 0; }); return gone; }
bool animations(){ bool on = true; onActivity("animations", "()Z", [&](JNIEnv* e, jobject a, jmethodID m){ on = e->CallBooleanMethod(a, m) != 0; }); return on; }
void askNotice(){ onActivity("askNotice", "()V", [](JNIEnv* e, jobject a, jmethodID m){ e->CallVoidMethod(a, m); }); }
int takeSound(){ int ours = -1; onActivity("takeSound", "()Z", [&](JNIEnv* e, jobject a, jmethodID m){ ours = e->CallBooleanMethod(a, m) != 0 ? 1 : 0; }); return ours; }
void giveSound(){ onActivity("giveSound", "()V", [](JNIEnv* e, jobject a, jmethodID m){ e->CallVoidMethod(a, m); }); }
std::vector<Way> ways(){
  String l; onActivity("ways", "()Ljava/lang/String;", [&](JNIEnv* e, jobject a, jmethodID m){ const LocalRef<jstring> s((jstring)e->CallObjectMethod(a, m)); if (s.get() != nullptr) l = juceString(s.get()); });
  return waysFrom(l);
}
void leave(){ onActivity("leave", "()V", [](JNIEnv* e, jobject a, jmethodID m){ e->CallVoidMethod(a, m); }); }
bool openPage(const String& address){ bool ok = false; onActivity("openPage", "(Ljava/lang/String;)Z", [&](JNIEnv* e, jobject a, jmethodID m){ ok = e->CallBooleanMethod(a, m, javaString(address).get()) != 0; }); return ok; }
Point<int> hole(){
  jlong at = -1; double k = 1; if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) k = d->scale;
  onActivity("hole", "()J", [&](JNIEnv* e, jobject a, jmethodID m){ at = e->CallLongMethod(a, m); });
  return at < 0 ? Point<int>(-1, -1) : Point<int>(roundToInt((double)(at >> 32) / jmax(0.1, k)), roundToInt((double)(at & 0xffffffff) / jmax(0.1, k)));
}
int homeSwipe(){
  int px = 0; double k = 1; if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) k = d->scale;
  onActivity("homeSwipe", "()I", [&](JNIEnv* e, jobject a, jmethodID m){ px = (int)e->CallIntMethod(a, m); });
  return (int)std::ceil(px / jmax(0.1, k));
}
#else
void tick(){ ticks_++; }
void watch(juce::Component&, juce::Rectangle<int>){}
bool startGone(){ return true; }
bool animations(){ return true; }
void askNotice(){}
int takeSound(){ soundLog().asked++; return soundLog().answer; }
void giveSound(){ soundLog().given++; }
void leave(){}
bool openPage(const juce::String& address){ if (pageAsked().isNotEmpty()){ pageAsked() = address; return true; } return juce::URL(address).launchInDefaultBrowser(); }
std::vector<Way> ways(){ return waysFrom(waysForTests()); }
juce::Point<int> hole(){ return { -1, -1 }; }
int homeSwipe(){ return 0; }
#endif
// JUCE's own way finds out where on the phone the file is and opens it there, which Android refuses for anything in Downloads or picked from the
// phone's storage: no pattern, sound or bank opened from there. The document itself may be read
std::unique_ptr<juce::InputStream> open(const juce::URL& u){
#if JUCE_ANDROID
  if (u.getScheme() == "content") if (const auto d = juce::AndroidDocument::fromDocument(u); d.hasValue()) if (auto in = d.createInputStream()) return in;
#endif
  return u.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress));
}
}  // namespace phone

#if JUCE_ANDROID
// the system took a touch away (its own gesture, a palm): JUCE only sees a finger lifted, so the keys hear it here first.
// Android calls this on the thread JUCE's messages run on. pointer -1: every finger
extern "C" JNIEXPORT void JNICALL Java_studio_cu_euclid_EuclidActivity_touchCancelled(JNIEnv*, jobject, jint pointer){ eui::LivingKey::cancelTouch((int)pointer); eui::ScopeView::cancelTouch((int)pointer); Screen::touchesLost((int)pointer); List::touchesLost(); if (pointer < 0) eui::RingsView::touchesLost(); }
// earbuds, a cable: something came or went (EuclidActivity.ways)
extern "C" JNIEXPORT void JNICALL Java_studio_cu_euclid_EuclidActivity_seen(JNIEnv*, jobject, jboolean yes){ if (juce::JUCEApplicationBase::getInstance() && App::alive()) App::get().setUnseen(!yes); }
extern "C" JNIEXPORT void JNICALL Java_studio_cu_euclid_EuclidActivity_waysChanged(JNIEnv*, jobject){
  juce::MessageManager::callAsync([]{ if (juce::JUCEApplicationBase::getInstance() && App::alive()) App::get().waysChanged(); });
}
// what became of the phone's sound, on that thread too (EuclidActivity.takeSound). 0: a call, an alarm. 1: another app's music. 2: ours again
extern "C" JNIEXPORT void JNICALL Java_studio_cu_euclid_EuclidActivity_soundTaken(JNIEnv*, jobject, jint how){
  juce::MessageManager::callAsync([how]{ if (juce::JUCEApplicationBase::getInstance() && App::alive()) App::get().soundTaken(how == 0 ? App::Taken::Away : how == 1 ? App::Taken::Gone : App::Taken::Back); });
}
#endif
