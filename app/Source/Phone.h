// What only the phone itself can do or tell us (EuclidActivity.java): a light tick under the finger, touches the system
// took away, the edges where a sideways drag is ours and not Back, and how much of the foot is the home swipe's.
// On a desktop all of it does nothing.
#pragma once
#include <JuceHeader.h>

namespace phone {

void tick();                                          // a light tick (as strong as the phone's own touch feedback is set)
int ticks();                                          // how many were asked for (tests)
void watch(juce::Component& window, juce::Rectangle<int> notBack);   // often: the touches of the window this is in (a cancelled one lets
                                                      // go of the keys), and where on the screen a sideways drag isn't Back (empty: nowhere)
bool startGone();                                     // Android's own start screen has gone (it's in front of everything until then)
bool animations();                                    // false: "Remove animations" is on in Android's settings
juce::Point<int> hole();                              // the middle of the camera in the screen ({ -1, -1 }: none, or Android doesn't say)
void share(const juce::Array<juce::URL>& files);       // Android's sheet to share files with, or a text
void shareText(const juce::String& text);
void shareDone();                                     // back on the screen: lets go of the last one, or JUCE's empty dialog that opened it stays over Euclid
void leave();                                         // out of Euclid, as Home does: it plays on
bool openPage(const juce::String& address);            // a page of the web, in the phone's own browser (false: there's none. JUCE's own way ends Euclid then)
juce::String& pageAsked();                             // (tests: the address a desktop was asked for; "-": ask, and it's only kept here)
std::unique_ptr<juce::InputStream> open(const juce::URL& chosen);   // a file picked in Android's own picker, by the leave the picker gave (null: it can't be read)
juce::String blocked(bool bluetooth);                  // Android has a no to it (or to the microphone): the one line that says so, and where to change it
// the phone's sound (Android's audio focus), as music. What becomes of it afterwards comes to App::soundTaken
int takeSound();                                      // 1: ours, 0: refused (PLAY goes on all the same), -1: nobody there to ask just now
void giveSound();
struct SoundLog { int asked = 0, given = 0, answer = 1; }; SoundLog& soundLog();   // (tests: what a desktop was asked, and what it says)
// the ways out for music: the phone's speaker, a cable, USB, Bluetooth, a TV. Never the ones for calls. key: what a choice is kept by (the number is another one each
// time it's plugged in or comes near). quick: Android gives it a quick stream, most likely
struct Way { juce::String key, name; int id = 0; bool quick = true; };
std::vector<Way> ways();
std::vector<Way> waysFrom(const juce::String& lines);  // out of what the phone tells: number, kind (AudioDeviceInfo's) and name, a line each
juce::String& waysForTests();                          // (a desktop's own lines)
void askNotice();                                      // at the first PLAY, once ever: may Euclid show its notification? A no changes nothing else
int homeSwipe();                                      // the foot of the screen where a swipe goes home (0: none, or not known)

}  // namespace phone
