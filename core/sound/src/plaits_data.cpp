#include "euclid/plaits_data.h"
#include "euclid/core.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace euclid {

const std::array<std::pair<const char*, const char*>, 7> DX7_PACK = { {
  {"AQ1", "Aqua deep"}, {"AQ2", "Aqua mid"}, {"AQ3", "Aqua bright"},
  {"SG1", "16-bit bass & brass"}, {"SG2", "16-bit keys & bells"}, {"SG3", "16-bit morph"}, {"SG4", "16-bit synths"} } };

static const std::vector<std::vector<int>> DX_CARRIERS = { {1,3},{1,3},{1,4},{1,4},{1,3,5},{1,3,5},{1,3},{1,3},{1,3},{1,4},{1,4},{1,3},{1,3},{1,3},{1,3},{1},{1},{1},
  {1,4,5},{1,2,4},{1,2,4,5},{1,3,4,5},{1,2,4,5},{1,2,3,4,5},{1,2,3,4,5},{1,2,4},{1,2,4},{1,3,6},{1,2,3,5},{1,2,3,6},{1,2,3,4,5},{1,2,3,4,5,6} };
static const char* FEELS[6] = { "bass", "keys", "bell", "pad", "perc", "wild" };

// as the JavaScript reads, operand by operand: every random draw in the same order
std::array<uint8_t, 4096> dx7Gen(int32_t seed, const std::string& feel){
  int fi = -1; for (int i = 0; i < 6; i++) if (feel == FEELS[i]) fi = i;
  Rng R; R.seed((uint32_t)((int64_t)seed * 7919 + (int64_t)fi * 104729));   // rng(x): x >>> 0
  std::array<uint8_t, 4096> out{};
  auto ri = [&](int lo, int hi){ return lo + (int)std::floor(R.next() * (hi - lo + 1)); };
  const bool pad = feel == "pad", bass = feel == "bass", keys = feel == "keys", bell = feel == "bell", perc = feel == "perc", wild = fi == 5;
  std::vector<int> ALG;
  if (bass) ALG = { 1, 2, 3, 5, 7, 14, 16 }; else if (keys) ALG = { 5, 6, 1, 2, 9, 10, 11, 19 }; else if (bell) ALG = { 5, 7, 8, 9, 15, 28, 29 };
  else if (pad) ALG = { 5, 15, 18, 19, 22, 24, 31 }; else if (perc) ALG = { 16, 17, 18, 1, 3, 31 }; else if (wild) for (int i = 1; i <= 32; i++) ALG.push_back(i);
  std::vector<std::pair<int, int>> MODR;
  if (bass) MODR = { {0, 0}, {1, 0}, {1, 0}, {2, 0}, {3, 0} }; else if (keys) MODR = { {1, 0}, {1, 0}, {2, 0}, {3, 0}, {14, 0}, {7, 0} };
  else if (bell) MODR = { {3, 50}, {1, 41}, {2, 76}, {5, 0}, {7, 6}, {4, 24} }; else if (pad) MODR = { {1, 0}, {2, 0}, {1, 0}, {3, 0}, {0, 50} };
  else if (perc) MODR = { {1, 41}, {3, 50}, {2, 76}, {5, 13}, {9, 0}, {1, 0} };
  if (ALG.empty()) return out;   // an unknown feel: JavaScript would throw; nothing here
  for (int v = 0; v < 32; v++){
    const int o = v * 128;
    const int alg = ALG[(size_t)std::floor(R.next() * ALG.size())];
    const auto& car = DX_CARRIERS[(size_t)alg - 1];
    for (int op = 1; op <= 6; op++){
      const int b = o + (6 - op) * 17; const bool isC = std::find(car.begin(), car.end(), op) != car.end();
      int r1, r2, r3, r4, l1, l2, l3;
      if (pad){ r1 = ri(25, 55); r2 = ri(25, 45); r3 = ri(20, 40); r4 = ri(25, 45); l1 = 99; l2 = ri(85, 95); l3 = isC ? ri(80, 92) : ri(50, 85); }
      else if (bass){ r1 = 99; r2 = ri(isC ? 45 : 55, isC ? 75 : 85); r3 = ri(30, 55); r4 = ri(50, 75); l1 = 99; l2 = ri(isC ? 85 : 60, isC ? 95 : 85); l3 = isC ? ri(60, 85) : ri(0, 50); }
      else if (keys){ r1 = 99; r2 = ri(isC ? 40 : 55, isC ? 65 : 80); r3 = ri(20, 45); r4 = ri(45, 70); l1 = 99; l2 = ri(isC ? 82 : 50, isC ? 92 : 80); l3 = 0; }
      else if (bell){ r1 = 99; r2 = ri(isC ? 28 : 35, isC ? 40 : 60); r3 = ri(15, 35); r4 = ri(30, 50); l1 = 99; l2 = ri(isC ? 70 : 40, isC ? 85 : 75); l3 = 0; }
      else if (perc){ r1 = 99; r2 = ri(isC ? 60 : 75, isC ? 85 : 99); r3 = ri(40, 70); r4 = ri(55, 80); l1 = 99; l2 = isC ? ri(0, 40) : 0; l3 = 0; }
      else { r1 = ri(40, 99); r2 = ri(20, 90); r3 = ri(10, 80); r4 = ri(20, 80); l1 = ri(80, 99); l2 = ri(30, 99); l3 = ri(0, 90); }
      const int env[8] = { r1, r2, r3, r4, l1, l2, l3, 0 }; for (int k = 0; k < 8; k++) out[(size_t)(b + k)] = (uint8_t)env[k];
      out[(size_t)b + 8] = (uint8_t)(39 + ri(0, 20)); out[(size_t)b + 9] = (uint8_t)ri(0, 30); out[(size_t)b + 10] = (uint8_t)ri(0, 40);
      { const int a = ri(0, 3); const int c = ri(0, 3); out[(size_t)b + 11] = (uint8_t)((a << 2) | c); }
      { const int a = (pad || wild) ? ri(4, 10) : ri(6, 8); const int c = ri(0, isC ? 3 : 5); out[(size_t)b + 12] = (uint8_t)((a << 3) | c); }
      { const int a = isC ? ri(0, 2) : ri(2, 6); out[(size_t)b + 13] = (uint8_t)(a << 2); }
      const int nC = (int)car.size();
      if (isC) out[(size_t)b + 14] = (uint8_t)clampi(99 - (nC - 1) * 3 + ri(-2, 0), 70, 99);
      else {   // the object literal: every entry is drawn, then the feel's is kept
        const int vb = ri(70, 86), vk = ri(62, 84), vbe = ri(66, 88), vp = ri(48, 74), vpe = ri(70, 92), vw = ri(40, 99);
        out[(size_t)b + 14] = (uint8_t)(bass ? vb : keys ? vk : bell ? vbe : pad ? vp : perc ? vpe : vw);
      }
      int coarse = 1, fine = 0;
      if (!isC){ if (!MODR.empty()){ const auto& m = MODR[(size_t)std::floor(R.next() * MODR.size())]; coarse = m.first; fine = m.second; }
                 else { coarse = ri(0, 14); fine = R.next() < 0.3 ? ri(0, 99) : 0; } }
      else if (bass) coarse = R.next() < 0.5 ? 0 : 1;
      else if (wild) coarse = R.next() < 0.7 ? 1 : ri(0, 4);
      else if (bell && R.next() < 0.3){ coarse = 2; fine = 0; }
      out[(size_t)b + 15] = (uint8_t)(coarse << 1); out[(size_t)b + 16] = (uint8_t)fine;
    }
    const int pe[8] = { 99, 99, 99, 99, 50, 50, 50, 50 }; for (int k = 0; k < 8; k++) out[(size_t)(o + 102 + k)] = (uint8_t)pe[k];
    if (perc && R.next() < 0.5){ out[(size_t)o + 102] = (uint8_t)ri(80, 99); out[(size_t)o + 106] = (uint8_t)ri(56, 70); out[(size_t)o + 107] = 50; }
    out[(size_t)o + 110] = (uint8_t)(alg - 1);
    out[(size_t)o + 111] = (uint8_t)((1 << 3) | ((bass || wild) ? ri(0, 7) : ri(0, 5)));
    out[(size_t)o + 112] = (uint8_t)(pad ? ri(18, 34) : ri(25, 40)); out[(size_t)o + 113] = (uint8_t)(pad ? ri(30, 60) : 0);
    out[(size_t)o + 114] = (uint8_t)(pad ? ri(2, 7) : (keys && R.next() < 0.3) ? ri(2, 5) : 0); out[(size_t)o + 115] = 0;
    out[(size_t)o + 116] = (uint8_t)((pad ? 3 : 2) << 4);
    out[(size_t)o + 117] = 24;
    auto pad2 = [](int x){ std::string s = std::to_string(x); while (s.size() < 2) s = "0" + s; return s; };
    std::string up = feel; for (auto& ch : up) ch = (char)std::toupper((unsigned char)ch);
    std::string name = (up + " " + pad2(seed % 100) + "-" + pad2(v + 1)).substr(0, 10);
    while (name.size() < 10) name += ' ';
    for (int k = 0; k < 10; k++) out[(size_t)(o + 118 + k)] = (uint8_t)name[(size_t)k];
  }
  return out;
}

bool plaitsUserData(const std::string& id, const std::vector<uint8_t>& pack, std::array<uint8_t, 4096>& out){ return plaitsUserData(id, pack, nullptr, out); }
bool plaitsUserData(const std::string& id, const std::vector<uint8_t>& pack, const UserDataStore* store, std::array<uint8_t, 4096>& out){
  if (id.size() < 3 || id[1] != ':') return false;
  if (id[0] == 'u'){ if (!store) return false; auto it = store->find(id.substr(2)); if (it == store->end()) return false; out = it->second; return true; }
  const std::string rest = id.substr(2);
  if (id[0] == 'r'){
    for (size_t i = 0; i < DX7_PACK.size(); i++) if (rest == DX7_PACK[i].first){
      if (pack.size() < (i + 1) * 4096) return false;
      std::copy(pack.begin() + (long)(i * 4096), pack.begin() + (long)((i + 1) * 4096), out.begin()); return true;
    }
    return false;
  }
  if (id[0] == 'g'){
    const size_t c = rest.find(':'); std::string a = rest.substr(0, c), f = c == std::string::npos ? "keys" : rest.substr(c + 1);
    bool okF = false; for (auto* x : FEELS) if (f == x) okF = true; if (!okF) f = "keys";
    out = dx7Gen(toInt32(std::strtod(a.c_str(), nullptr)), f); return true;   // +a | 0
  }
  return false;
}

// ----- files into pages -----
std::string udKey(const uint8_t* b, size_t n){
  uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++){ h ^= b[i]; h *= 16777619u; }   // Math.imul keeps the low 32 bits too
  if (!h) return "0";
  std::string s; while (h){ const uint32_t d = h % 36; s.insert(s.begin(), (char)(d < 10 ? '0' + d : 'a' + d - 10)); h /= 36; }
  return s;
}
std::optional<std::array<uint8_t, 4096>> syxParse(const uint8_t* b, size_t n){
  std::array<uint8_t, 4096> out{};
  for (size_t i = 0; i + 4096 + 6 <= n; i++)
    if (b[i] == 0xF0 && b[i + 1] == 0x43 && (b[i + 2] & 0xF0) == 0 && b[i + 3] == 0x09 && b[i + 4] == 0x20 && b[i + 5] == 0x00){ std::copy(b + i + 6, b + i + 6 + 4096, out.begin()); return out; }
  if (n == 4096){ std::copy(b, b + 4096, out.begin()); return out; }
  return std::nullopt;
}
std::array<uint8_t, 4096> wavesToTable(const std::vector<std::array<double, 128>>& cycles){
  std::array<uint8_t, 4096> out{};
  for (int y = 0; y < 8; y++) for (int k = 0; k < 8; k++) out[(size_t)(y * 8 + k)] = (uint8_t)(192 + std::min(14, k + y));   // custom waves 0..14 across the 8x8 grid
  for (size_t w = 0; w < cycles.size() && w < 15; w++){
    // as Plaits' resources script does: two cycles plus 4 wrapped, normalised, integrated, scaled; keep the last 132
    const auto& c = cycles[w]; double y2[260];
    for (int i = 0; i < 260; i++) y2[i] = c[(size_t)(i % 128)];
    double mean = 0; for (int i = 0; i < 260; i++) mean += y2[i] / 260;
    double pk = 1e-9; for (int i = 0; i < 260; i++){ y2[i] -= mean; pk = std::max(pk, std::fabs(y2[i])); }
    for (int i = 0; i < 260; i++) y2[i] /= pk;
    for (int i = 1; i < 260; i++) y2[i] += y2[i - 1];
    mean = 0; for (int i = 0; i < 260; i++) mean += y2[i] / 260;
    for (int i = 0; i < 132; i++){
      const double v = std::min(32767.0, std::max(-32768.0, jsRound((y2[128 + i] - mean) * (4.0 * 32768 / 128))));
      const int16_t q = (int16_t)v; const size_t o = 64 + (w * 132 + (size_t)i) * 2;
      out[o] = (uint8_t)(q & 255); out[o + 1] = (uint8_t)((uint16_t)q >> 8);
    }
  }
  return out;
}
std::array<uint8_t, 4096> wavToTable(const float* x, size_t n){
  size_t frame = 0;
  for (size_t f : { 2048, 1024, 512, 256 }) if (n >= 2 * f && n % f == 0){ frame = f; break; }
  if (!frame) frame = n >= 15 * 128 ? n / 15 : n;   // not a table: 15 slices (or the one cycle)
  if (!frame) frame = 1;
  const size_t frames = std::max<size_t>(1, n / frame);
  std::vector<std::array<double, 128>> cycles;
  for (int w = 0; w < 15; w++){
    const size_t f = (size_t)jsRound(w * (double)(frames - 1) / 14), start = f * frame;
    const size_t len = start < n ? std::min(frame, n - start) : 0;
    std::array<double, 128> c{};
    for (int i = 0; i < 128; i++){   // resample one cycle to 128 points (average over each slice: no aliasing)
      const double a = i * (double)frame / 128, b2 = (i + 1) * (double)frame / 128; double sum = 0; int cnt = 0;
      for (long j = (long)std::floor(a); j < (long)std::ceil(b2); j++){
        const long k = len ? std::min((long)len - 1, j) : -1;   // src[min(len-1, j)] || 0
        sum += k >= 0 ? (double)x[start + (size_t)k] : 0.0; cnt++;
      }
      c[(size_t)i] = cnt ? sum / cnt : 0;
    }
    cycles.push_back(c);
  }
  return wavesToTable(cycles);
}
std::array<uint8_t, 4096> lumaToTerrain(const float* L){
  std::array<uint8_t, 4096> out{};
  double mean = 0; for (int i = 0; i < 4096; i++) mean += L[i] / 4096.0;
  double pk = 1; for (int i = 0; i < 4096; i++) pk = std::max(pk, std::fabs(L[i] - mean));
  for (int i = 0; i < 4096; i++){ const int v = (int)std::min(127.0, std::max(-127.0, jsRound((L[i] - mean) / pk * 127))); out[(size_t)i] = (uint8_t)(v & 255); }
  return out;
}
}  // namespace euclid
