// The ranges the web app keeps its values in: what its loaders clamp to (60-patterns.js applyTrackState, applyHarm,
// applyMix, decodeCells; 23-braids.js decBz; 27-inserts.js decIns), what its setters allow (30-sched.js setBpm) and
// what its controls step through (71-ui-play.js, 73-ui-harm.js). The core's loaders use these, and an app's controls
// can too, so a knob never holds a value the web app wouldn't.
#pragma once
#include <cmath>
#include <cstddef>

namespace euclid {
namespace limits {

// ----- tempo and feel -----
constexpr int BPM_MIN = 60, BPM_MAX = 180, BPM_DEFAULT = 112;
constexpr int SWING_MIN = 50, SWING_MAX = 75;                    // global swing, %
constexpr int RING_SWING[] = { 0, 50, 54, 58, 62, 66, 70, 75 };  // a ring's own swing (0: the global one)
constexpr int GROOVE_AMT_MAX = 100;                              // %

// ----- rings -----
constexpr int RINGS_MIN = 4, RINGS_MAX = 8;
constexpr int STEPS_MIN = 2;                                     // a ring's steps, up to euclid::STEPS_MAX; hits 0..steps, rotate 0..steps-1
constexpr int CH_MIN = 1, CH_MAX = 16, NOTE_MAX = 127, CC_MAX = 119;
constexpr int OCT_MIN = 0, OCT_MAX = 6, ROOT_MAX = 11;
constexpr double SPEEDS[] = { 0.25, 0.5, 0.75, 1, 1.5, 2 };
constexpr int ACC_RANGE_MIN = 1, ACC_RANGE_MAX = 14;             // how far an accumulator goes before it wraps or bounces
constexpr double LFO_RATES[] = { 32, 16, 8, 4, 2, 1, 0.5 };      // a ring's CC LFO, in beats
constexpr double LFO_DEPTH_MIN = 0.25, LFO_DEPTH_MAX = 1;

// ----- a step -----
constexpr int VEL_MIN = 1, VEL_MAX = 127;
constexpr int REPEATS[] = { 1, 2, 3, 4, 6, 8 };                  // the Repeat lane's taps (saved patterns may hold 1..8)
constexpr int REPEAT_MAX = 8, REPEAT_SPREAD_MAX = 4;
constexpr int CHORD_MAX = 3;                                     // 0 none, 1 triad, 2 7th, 3 sus
constexpr int ACC_MIN = -7, ACC_MAX = 7;
constexpr double GATES[] = { 0, 0.25, 0.5, 1, 2, 4, 8, 16, -1 }; // 0 as usual, -1 tie (saved patterns may hold any whole 0..64)

// ----- harmony -----
constexpr int HARM_N[] = { 1, 2, 3, 4, 6, 8, 12, 16 };           // Over: bars the chord changes are spread over
constexpr int HARM_LOOP[] = { 0, 2, 3, 4, 6, 8 };                // Loop: chords before it repeats (0 endless)
constexpr int HARM_STRUM[] = { 0, 12, 25, 50, 90 };              // ms
constexpr int HARM_CAP[] = { 2, 3, 4, 6, 8, 12, 16 };            // voices
constexpr int ARC_LEN[] = { 8, 16, 32, 64 };                     // bars

// ----- sound: a ring's rack and the master effects (the units the saved pattern uses) -----
constexpr int LEVEL_MAX = 150;                                   // % (100 = unity)
constexpr int PITCH_MIN = -12, PITCH_MAX = 12;                   // semitones
constexpr int SEND_MAX = 100;                                    // delay, reverb and Beads sends, %
constexpr int PAN_MIN = -100, PAN_MAX = 100;
constexpr int DELAY_STEPS_MIN = 1, DELAY_STEPS_MAX = 4;          // sixteenths
constexpr int FEEDBACK_MAX = 85, TONE_MAX = 100;                 // %
constexpr int ROOM_MIN = 5, ROOM_MAX = 60;                       // reverb size, tenths of a second
constexpr int RETURN_MAX = 100;                                  // delay and reverb return levels, %
constexpr int BEND_MAX = 100, WOBBLE_MAX = 100;                  // %
constexpr int BEADS_PITCH_MIN = -24, BEADS_PITCH_MAX = 24;       // Beads (effect): semitones
constexpr int BEADS_QUALITY_MAX = 3, BEADS_LEVEL_MAX = 100;
constexpr int BEADS_SEED_MIN = -2;                               // -2 every beat, -1 Density, 0..7 a ring's hits

// ----- helpers -----
template <class T> constexpr T clampTo(T v, T lo, T hi){ return v < lo ? lo : v > hi ? hi : v; }
template <class T, size_t N> constexpr bool inList(const T (&list)[N], double v){ for (size_t i = 0; i < N; i++) if ((double)list[i] == v) return true; return false; }
template <class T, size_t N> constexpr int indexIn(const T (&list)[N], double v){ for (size_t i = 0; i < N; i++) if ((double)list[i] == v) return (int)i; return -1; }
// the value in the list nearest v (the first of two as near)
template <class T, size_t N> T snapTo(const T (&list)[N], double v){
  size_t b = 0; for (size_t i = 1; i < N; i++) if (std::fabs((double)list[i] - v) < std::fabs((double)list[b] - v)) b = i;
  return list[b];
}
// a stepper over a list, as the web app's listStep: d places on from v (a value not in the list goes to the first)
template <class T, size_t N> T listStep(const T (&list)[N], T v, int d){
  const int i = indexIn(list, (double)v);
  return list[clampTo(i + d, 0, (int)N - 1)];
}
// setBpm: rounded, 112 for nothing (0 or not a number), then 60..180
inline int snapBpm(double v){ double r = std::floor(v + 0.5); if (r != r || r == 0) r = BPM_DEFAULT; return (int)clampTo(r, (double)BPM_MIN, (double)BPM_MAX); }

}  // namespace limits
}  // namespace euclid
