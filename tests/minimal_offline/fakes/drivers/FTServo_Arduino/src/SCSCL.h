#pragma once

#include <drivers/PY32IOExpander/PY32IOExpander.hpp>

constexpr int UART_NUM_1 = 1;

namespace hardware_stub {
inline bool servosReply = true;
inline bool servoBusOpen = false;
}

// 電源が届いているサーボだけが返事をする。
class SCSCL {
 public:
  bool begin(int, int, int, int) { return hardware_stub::servoBusOpen = true; }
  void end() { hardware_stub::servoBusOpen = false; }
  int ReadPos(int) {
    return hardware_stub::servoBusOpen && hardware_stub::servosReply &&
                   hardware_stub::servoPinHigh()
               ? 640 : -1;
  }
};
