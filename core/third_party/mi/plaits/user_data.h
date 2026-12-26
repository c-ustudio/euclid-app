// Euclid: replaces Plaits' flash-backed user data with buffers the page fills (custom DX7 banks, wavetable, terrain).
#ifndef PLAITS_USER_DATA_H_
#define PLAITS_USER_DATA_H_
#include "stmlib/stmlib.h"
extern "C" const uint8_t* euclid_user_data(int slot);
namespace plaits {
class UserData {
 public:
  enum { SIZE = 0x1000 };
  inline const uint8_t* ptr(int slot) const { return euclid_user_data(slot); }
};
}  // namespace plaits
#endif
