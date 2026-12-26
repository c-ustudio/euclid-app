#pragma once
#include <JuceHeader.h>

// A file written whole or not at all. JUCE's own replaceWithText and replaceWithData don't look whether everything was written: on a full
// phone they put a cut-off file in the place of the good one. Everything Euclid keeps goes through here; false: the old file is still there
namespace whole {
inline bool write(const juce::File& f, const void* data, size_t bytes){
  if (bytes == 0) return f.deleteFile();   // (as JUCE's does)
  juce::TemporaryFile t(f, juce::TemporaryFile::useHiddenFile);
  { juce::FileOutputStream o(t.getFile()); if (o.failedToOpen() || !o.write(data, bytes)) return false; o.flush(); if (o.getStatus().failed()) return false; }
  return t.getFile().getSize() == (juce::int64)bytes && t.overwriteTargetFileWithTemporary();
}
inline bool write(const juce::File& f, const juce::String& text){   // (the same bytes as replaceWithText)
  juce::MemoryOutputStream m; m.writeText(text, false, false, "\r\n"); return write(f, m.getData(), m.getDataSize());
}
constexpr const char* NO_ROOM = "There's no room left on the phone";
}
