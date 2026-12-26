// Plaits' user data as the web app names it in a saved pattern (bz.dx[0..2], bz.tr, bz.wt):
//   "r:AQ1" ...     a bank from the pack that ships with Euclid (dx7.bin, 7 banks of 4096 bytes). An id it hasn't
//                   (the old "r:ROM1A" ...) isn't there: the model plays its own bank
//   "g:seed:feel"   a bank of 32 voices generated from musical rules (dx7Gen), the same bytes as the web app's
//   "u:KEY"         a file someone loaded (a .syx, a wavetable, a picture as a terrain): KEY names its 4096 bytes in the
//                   host's own store (udKey); a pattern that names a file this host doesn't have plays the model's own
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace euclid {
// the slots: Plaits' engine numbers that take a page
constexpr int UD_DX[3] = { 2, 3, 4 };
constexpr int UD_TR = 5, UD_WT = 13;
// a bank of 32 DX7 voices for a seed and a feel (bass, keys, bell, pad, perc, wild): dx7Gen in src/js/24-plaits-data.js
std::array<uint8_t, 4096> dx7Gen(int32_t seed, const std::string& feel);
// the 4096 bytes behind an id, from the pack (dx7.bin's bytes, may be empty); false if it can't be had here
bool plaitsUserData(const std::string& id, const std::vector<uint8_t>& pack, std::array<uint8_t, 4096>& out);
// loaded files, by key (the host fills it, Sound reads it)
using UserDataStore = std::map<std::string, std::array<uint8_t, 4096>>;
bool plaitsUserData(const std::string& id, const std::vector<uint8_t>& pack, const UserDataStore* store, std::array<uint8_t, 4096>& out);
// files into pages, as the web app makes them (src/js/24-plaits-data.js):
std::string udKey(const uint8_t* b, size_t n);                       // FNV-1a, base 36: the key a pattern stores ("u:" + key)
std::optional<std::array<uint8_t, 4096>> syxParse(const uint8_t* b, size_t n);   // a 32-voice DX7 bank (.syx, or the bare 4096 bytes)
std::array<uint8_t, 4096> wavesToTable(const std::vector<std::array<double, 128>>& cycles);   // 15 single cycles -> WTABLE's 4th bank
std::array<uint8_t, 4096> wavToTable(const float* x, size_t n);   // Serum/Vital (2048), WaveEdit (256), any table or one cycle
std::array<uint8_t, 4096> lumaToTerrain(const float* luma64x64);   // a picture's brightness, 64 x 64 (Rec. 709), as TERRAIN's 9th
// the pack's banks, in dx7.bin's order: id (after "r:") and name
extern const std::array<std::pair<const char*, const char*>, 7> DX7_PACK;
}  // namespace euclid
