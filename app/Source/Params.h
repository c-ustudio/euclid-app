// Values in the engine or the sound engine as the controls see them (Param, Widgets.h): the selected ring's, its
// sound's, the master's, a global (macros, XY). Shared by the classic screens (Panels.cpp) and the new one (Screen.cpp).
#pragma once
#include "Widgets.h"

Param ringP(juce::String label, double lo, double hi, double def, double step, std::function<double(const euclid::Ring&)> g,
            std::function<void(euclid::Ring&, double)> s, std::function<juce::String(double)> fmt = {}, bool changed = true);
Param soundP(juce::String label, double lo, double hi, double def, double step, std::function<double(const euclid::RingSound&)> g,
             std::function<void(euclid::RingSound&, double)> s, std::function<juce::String(double)> fmt = {});
Param synP(juce::String label, double lo, double hi, double def, double step, double euclid::SynthSettings::* m, std::function<juce::String(double)> fmt = {});
Param masterP(juce::String label, double lo, double hi, double def, double step, std::function<double(const Sound&)> g, std::function<void(Sound&, double)> s,
              std::function<juce::String(double)> fmt = {});
Param globalP(juce::String label, std::string key);
juce::String pct(double v);
Param startP(double length);                         // where your own sound starts, in seconds

// SIDECHAIN on the selected ring: another ring's hits push it down. By whom: a ring that's there and isn't itself (what's saved may name
// one that's gone, or this one; then it's the first of the others, and it's off). -1: there is no other
int duckBy(const Engine& E, const Sound& S, int ring);
bool ducked(const Engine& E, const Sound& S, int ring);
void duckFrom(Engine& E, Sound& S, int ring, int by);   // that one, and to 60% if it was off
Param duckP(juce::String label);
Param duckBackP(juce::String label);
