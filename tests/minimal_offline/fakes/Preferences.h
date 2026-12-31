#pragma once

#include <cstdint>
#include <cstring>

namespace hardware_stub {
inline bool neckCalibrated = true;
}

class Preferences {
 public:
  bool begin(const char* name, bool readOnly) {
    return readOnly && std::strcmp(name, "servo") == 0 &&
           hardware_stub::neckCalibrated;
  }
  int32_t getInt(const char*, int32_t) { return 600; }
  void end() {}
};
