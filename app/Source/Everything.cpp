// All of it in one file, for a new phone or another copy of Euclid: the pattern that's open, the eight slots, the song, your
// own sounds (MINE), and what the patterns need to sound the same: your recordings on the rings, your DX7 banks, wavetables
// and terrains. The file holds the app's own files, letter for letter, under their own names, and a sum over all of them: it's
// read and checked whole before anything here changes.
#include "App.h"
#include "Sounds.h"

using namespace juce;
using euclid::Engine; using euclid::Sound;
using Files = App::Everything::Files;

namespace {
String slotPath(int i){ return "slots/slot-" + String(i + 1) + ".json"; }
String minePath(int i){ return "sounds/sound-" + String(i + 1) + ".json"; }
String wavPath(int i){ return "samples/ring-" + String(i + 1) + ".wav"; }
String trimPath(int i){ return "samples/ring-" + String(i + 1) + ".json"; }
const char* const CURRENT = "current.json"; const char* const SONG = "song.json"; const char* const INDEX = "userdata/index.json";

String text(const Files& f, const String& path){ const auto it = f.find(path); return it == f.end() ? String() : it->second.toString(); }
MemoryBlock bytes(const String& s){ return { s.toRawUTF8(), s.getNumBytesAsUTF8() }; }
bool isBin(const String& path){ return path.startsWith("userdata/") && path.endsWith(".bin") && path.length() > 13 && path.substring(9, path.length() - 4).containsOnly("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_"); }
bool known(const String& path){      // only ever these places (a name in a file isn't to be trusted)
  if (path == CURRENT || path == SONG || path == INDEX || isBin(path)) return true;
  for (int i = 0; i < App::SLOTS; i++) if (path == slotPath(i) || path == minePath(i) || path == wavPath(i) || path == trimPath(i)) return true;
  return false;
}
String sumOf(const Files& files){    // (FNV-1a, 64 bits, over the names and what's in them, in the names' order)
  uint64 h = 14695981039346656037ull; auto add = [&h](const void* d, size_t n){ for (size_t i = 0; i < n; i++){ h ^= ((const uint8*)d)[i]; h *= 1099511628211ull; } h ^= 0xff; h *= 1099511628211ull; };
  for (auto& [path, d] : files){ add(path.toRawUTF8(), path.getNumBytesAsUTF8()); add(d.getData(), d.getSize()); }
  return String::toHexString((int64)h).paddedLeft('0', 16);
}
bool plays(const var& pattern){ Engine scratch; return pattern.isObject() && pattern.hasProperty("tracks") && scratch.loadPattern(JSON::toString(pattern, true).toStdString()); }
int songRows(const Files& f){ const auto v = JSON::parse(text(f, SONG)); auto* a = v["rows"].getArray(); return a ? a->size() : 0; }
String freeName(const String& name, const StringArray& taken, int longest){   // "Dub", then "Dub 2", "Dub 3" ...
  if (!taken.contains(name)) return name;
  for (int n = 2;; n++){ const String x = " " + String(n), s = name.substring(0, longest - x.length()).trimEnd() + x; if (!taken.contains(s)) return s; }
}
String named(const String& json, const String& name){ auto v = JSON::parse(json); if (v["name"].toString() == name) return json; if (auto* o = v.getDynamicObject()) o->setProperty("name", name); return JSON::toString(v, true); }
String count(int n, const char* one, const char* many){ return String(n) + " " + (n == 1 ? one : many); }
String join(const StringArray& a){ return a.size() < 2 ? a.joinIntoString({}) : a.joinIntoString(", ", 0, a.size() - 1) + " and " + a[a.size() - 1]; }
}  // namespace

// ----- out -----
Files App::filesHere() const {
  Files f; const auto dir = dataDir();
  auto take = [&](const String& path){ MemoryBlock b; const auto x = dir.getChildFile(path); if (x.existsAsFile() && x.loadFileAsData(b) && b.getSize() > 0) f[path] = std::move(b); };
  take(CURRENT); take(SONG); take(INDEX);
  for (int i = 0; i < SLOTS; i++){ take(slotPath(i)); take(minePath(i)); take(wavPath(i)); take(trimPath(i)); }
  for (auto& u : userFiles_) take("userdata/" + u.key + ".bin");
  return f;
}
String App::everything(){
  cancelPreview(); autosave();                        // (current.json as it is now)
  const auto files = filesHere();
  auto* o = new DynamicObject(); const var v(o);
  o->setProperty("app", "euclid"); o->setProperty("everything", 1); o->setProperty("sum", sumOf(files));
  auto* n = new DynamicObject(); n->setProperty("slot", curSlot); read([n](const Engine& E, const Sound& S){ n->setProperty("evolve", E.evolving); n->setProperty("dj", S.master.dj); n->setProperty("roll", E.rollRate); }); o->setProperty("now", var(n));
  Array<var> list;
  for (auto& [path, d] : files){
    auto* x = new DynamicObject(); x->setProperty("f", path);
    const String t = d.toString(); const auto back = bytes(t);
    if (path.endsWith(".json") && back == d && JSON::fromString(JSON::toString(var(t))).toString() == t) x->setProperty("t", t); else x->setProperty("b", Base64::toBase64(d.getData(), d.getSize()));   // (as text where text comes back the same)
    list.add(var(x));
  }
  o->setProperty("files", list);
  return JSON::toString(v, true);
}
File App::everythingFile(){
  const auto dir = dataDir().getChildFile("exports"); dir.createDirectory();
  const auto f = dir.getChildFile("euclid-everything-" + Time::getCurrentTime().formatted("%Y-%m-%d") + ".json");
  return whole::write(f, everything()) ? f : File();
}

// ----- in: read and checked, nothing changed -----
App::Everything App::readEverything(const String& json) const {
  Everything e; const auto v = JSON::parse(json);
  if (!v.isObject() || v["app"].toString() != "euclid" || !v.hasProperty("everything")){
    e.why = v.isObject() && (v.hasProperty("pattern") || v.hasProperty("tracks")) ? "That's one pattern. OPEN FILE opens it." : "That file isn't one that SAVE EVERYTHING made, or not all of it is there."; return e; }
  if ((int)v["everything"] > 1){ e.why = "A newer Euclid made that file. Update this one first."; return e; }
  const String broken = "That file is damaged. Nothing here has changed.";
  auto* a = v["files"].getArray(); if (!a){ e.why = broken; return e; }
  for (auto& x : *a){
    const String path = x["f"].toString(); MemoryBlock d;
    if (x.hasProperty("b")){ MemoryOutputStream out(d, false); if (!Base64::convertFromBase64(out, x["b"].toString())){ e.why = broken; return e; } } else d = bytes(x["t"].toString());
    if (d.getSize() == 0 || !known(path) || e.files.count(path)){ e.why = broken; return e; }
    e.files[path] = std::move(d);
  }
  if (sumOf(e.files) != v["sum"].toString()){ e.why = broken; return e; }
  // it's what was written: is it what this Euclid can use?
  bool ok = plays(JSON::parse(text(e.files, CURRENT))["pattern"]);
  for (int i = 0; i < SLOTS; i++){
    if (e.files.count(slotPath(i))){ e.patterns++; ok = ok && plays(JSON::parse(text(e.files, slotPath(i)))["state"]); }
    if (e.files.count(minePath(i))){ e.sounds++; euclid::RingSound r; ok = ok && euclid::readSound(text(e.files, minePath(i)).toStdString(), r); }
    if (e.files.count(wavPath(i))) e.recordings++;
  }
  for (auto& [path, d] : e.files) if (isBin(path)) ok = ok && d.getSize() == 4096;
  if (!ok){ e.why = broken; return e; }
  e.song = songRows(e.files) > 0;
  const auto& n = v["now"]; e.slot = n.hasProperty("slot") ? jlimit(-1, SLOTS - 1, (int)n["slot"]) : -1; e.evolve = (bool)n["evolve"]; e.dj = jlimit(-1.0, 1.0, (double)n["dj"]); e.roll = n.hasProperty("roll") ? jlimit(0, 3, (int)n["roll"]) : 1;
  e.ok = true; return e;
}
App::Everything App::hereNow() const {
  Everything e; e.files = filesHere(); e.ok = true; e.song = songRows(e.files) > 0;
  for (int i = 0; i < SLOTS; i++){ e.patterns += e.files.count(slotPath(i)) ? 1 : 0; e.sounds += e.files.count(minePath(i)) ? 1 : 0; e.recordings += e.files.count(wavPath(i)) ? 1 : 0; }
  return e;
}
String App::Everything::what() const {
  StringArray a; if (patterns) a.add(count(patterns, "pattern", "patterns")); if (song) a.add("a set"); if (sounds) a.add(count(sounds, "sound", "sounds") + " in MINE"); if (recordings) a.add(count(recordings, "sound", "sounds") + " on the rings");
  return a.isEmpty() ? String("the pattern that was open") : join(a);
}

// ----- in: beside what's here -----
App::Added App::besides(const Everything& e, const Files& here) const {
  Added r; r.files = here; auto& F = r.files;
  // your banks, wavetables and terrains: each under its own key, so they never get in each other's way
  { Array<var> idx; StringArray seen; auto take = [&](const Files& f){ const auto v = JSON::parse(text(f, INDEX)); if (auto* a = v.getArray()) for (auto& u : *a){ const String id = u["kind"].toString() + u["k"].toString(), bin = "userdata/" + u["k"].toString() + ".bin"; if (seen.contains(id) || idx.size() >= 40 || !f.count(bin)) continue; seen.add(id); idx.add(u); F[bin] = f.at(bin); } };
    take(here); const int n = idx.size(); take(e.files); if (idx.size() > n) F[INDEX] = bytes(JSON::toString(var(idx), true)); }
  // the patterns: into the empty slots. The very same one, by the same name, needn't come twice
  StringArray names; for (int i = 0; i < SLOTS; i++) if (here.count(slotPath(i))) names.add(JSON::parse(text(here, slotPath(i)))["name"].toString());
  auto state = [](const String& slotText){ return JSON::toString(JSON::parse(slotText)["state"], true); };
  auto put = [&](const String& slotText){   // where it is now; -1: no room
    const auto v = JSON::parse(slotText); const String nm = v["name"].toString(), st = state(slotText);
    for (int i = 0; i < SLOTS; i++) if (F.count(slotPath(i)) && JSON::parse(text(F, slotPath(i)))["name"].toString() == nm && state(text(F, slotPath(i))) == st){ r.already++; return i; }
    for (int i = 0; i < SLOTS; i++) if (!F.count(slotPath(i))){ const String n = freeName(nm, names, 24); names.add(n); F[slotPath(i)] = bytes(named(slotText, n)); r.patterns++; return i; }
    r.noRoom++; return -1;
  };
  std::array<int, SLOTS> at; at.fill(-1); bool nowIsSaved = false; const auto cur = JSON::parse(text(e.files, CURRENT)); const String now = JSON::toString(cur["pattern"], true);
  for (int i = 0; i < SLOTS; i++) if (e.files.count(slotPath(i))){ const String t = text(e.files, slotPath(i)); nowIsSaved = nowIsSaved || state(t) == now; at[(size_t)i] = put(t); }
  if (!nowIsSaved && now != JSON::toString(JSON::parse(text(here, CURRENT))["pattern"], true)) put("{\"t\":" + String(Time::currentTimeMillis()) + ",\"name\":" + JSON::toString(cur["name"].toString().isNotEmpty() ? cur["name"].toString().substring(0, 24) : String("Pattern")) + (cur.hasProperty("aside") ? ",\"aside\":" + String((int)cur["aside"] & ALL_ASIDE) : String()) + ",\"state\":" + now + "}");   // the one that was open there, if it's in no slot and isn't what's open here
  // the song, if there's none here and all its patterns are: they may be in other slots now
  if (e.song && songRows(here) == 0){
    auto v = JSON::parse(text(e.files, SONG)); bool all = true;
    auto* rows = v["rows"].getArray(); for (int i = rows->size(); --i >= 0;){ auto& row = rows->getReference(i); const int p = (int)row["p"]; if (p < 0 || p >= SLOTS || !e.files.count(slotPath(p))){ rows->remove(i); continue; }   // (a part with no pattern there: it would play another one here)
      const int q = at[(size_t)p]; if (q < 0) all = false; else if (auto* o = row.getDynamicObject()) o->setProperty("p", q); }
    if (all && !rows->isEmpty()){ F[SONG] = bytes(JSON::toString(v, true)); r.song = true; }
  }
  // your own sounds: into the empty places
  StringArray own; for (int i = 0; i < SLOTS; i++) if (here.count(minePath(i))) own.add(JSON::parse(text(here, minePath(i)))["name"].toString());
  for (int i = 0; i < SLOTS; i++) if (e.files.count(minePath(i))){
    const String t = text(e.files, minePath(i)); bool same = false; int free = -1;
    for (int k = 0; k < SLOTS; k++){ if (!F.count(minePath(k))){ if (free < 0) free = k; } else same = same || text(F, minePath(k)) == t; }
    if (same) continue; if (free < 0){ r.noRoomSounds++; continue; }
    const String n = freeName(JSON::parse(t)["name"].toString(), own, 40); own.add(n); F[minePath(free)] = bytes(named(t, n)); r.sounds++;
  }
  return r;
}

// ----- the files as they should be, and Euclid with them -----
bool App::writeFiles(const Files& want, const Files& here) const {
  const auto dir = dataDir();
  for (auto& [path, d] : want){
    const auto it = here.find(path); if (it != here.end() && it->second == d) continue;
    const auto f = dir.getChildFile(path); if (!f.getParentDirectory().createDirectory() || !whole::write(f, d.getData(), d.getSize())) return false;   // (each whole or not at all)
  }
  for (auto& [path, d] : here) if (!want.count(path) && !dir.getChildFile(path).deleteFile()) return false;
  return true;
}
void App::readAgain(bool samples){   // (as when the app opens)
  restoreUserFiles(); if (samples){ samples_ = {}; restoreSamples(); }
  edit([this, samples](Engine& E, Sound& S){ S.setUserData(ud_); if (samples) for (int i = 0; i < 8 && i < (int)S.rings.size(); i++){ auto& sm = samples_[(size_t)i]; const bool on = onRing(i); if (on || S.rings[(size_t)i].custom) S.setCustom(i, on ? sm.buf : nullptr, sm.start, sm.end); } E.pendingSlot = -1; }, false);
  readSlots(); prepareSlots();
  sounds::readMine(dataDir().getChildFile("sounds"), work_);
  setSong({}, false); readSong(); refresh();
}
String App::openEverything(const Everything& e, bool replace){
  if (!e.ok) return e.why;
  cancelPreview(); autosave();
  const auto here = filesHere(); Added add; if (!replace) add = besides(e, here);
  if (!writeFiles(replace ? e.files : add.files, here)){ writeFiles(here, filesHere()); return "There's no room on the phone for it. Nothing here has changed."; }
  readAgain(replace);
  if (replace){
    const auto cur = JSON::parse(text(e.files, CURRENT));
    loadPattern(JSON::toString(cur["pattern"], true), cur["name"].toString().isNotEmpty() ? cur["name"].toString() : String("Pattern"), (int)cur["aside"] & ALL_ASIDE);   // (what was open is one Undo away)
    edit([&e](Engine& E, Sound& S){ E.evolving = e.evolve; E.rollRate = e.roll; S.master.dj = e.dj; S.master.apply(S.now()); }, false);
    curSlot = e.slot >= 0 && slotUsed(e.slot) ? e.slot : -1; autosave();
  }
  refresh();
  if (replace) return "Opened: " + e.what() + ".";
  StringArray in; if (add.patterns) in.add(count(add.patterns, "pattern", "patterns")); if (add.song) in.add("the set"); if (add.sounds) in.add(count(add.sounds, "sound", "sounds") + " in MINE");
  String s = in.isEmpty() ? String(add.noRoom + add.noRoomSounds > 0 ? "Nothing added." : "It's all here already.") : "Added: " + join(in) + ".";
  if (add.noRoom) s << " No room for " << count(add.noRoom, "pattern", "patterns") << ": all eight slots are taken.";
  if (add.noRoomSounds) s << " No room for " << count(add.noRoomSounds, "sound", "sounds") << " in MINE.";
  return s;
}
