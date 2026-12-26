// When the app crashes: a short report written as it goes down (the signal, where in the code, the chain of calls that
// got there, which build, and the last things done on the screen), kept for the next launch, which offers to share it.
// The report gives each place as an offset in the app's library, so the build's symbols turn it into source lines.
#pragma once
#include <JuceHeader.h>

namespace crash {

// as early as possible: where reports go, and which build this is
void install(const juce::File& dir, const juce::String& version);
// what was just done, kept (the last 40) for a report: "menu: Demos > Footwork", "route M1 > Timbre"
void crumb(const juce::String& what);
// a report from the last run, moved out of the way as crash-<when>.txt (none: a file that doesn't exist)
juce::File takePending();
juce::Array<juce::File> reports();             // every report kept (the latest last; at most 10)
juce::String buildId();                        // the library's build ID (to match the symbols)

}  // namespace crash
