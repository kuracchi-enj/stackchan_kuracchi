#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hardware_stub {
inline uint32_t clockMs = 0;
}

inline uint32_t millis() { return hardware_stub::clockMs; }
inline void delay(uint32_t ms) { hardware_stub::clockMs += ms; }

constexpr int TFT_BLACK = 0;
constexpr int TFT_WHITE = 0xFFFF;
constexpr int TFT_RED = 0xF800;
constexpr int TFT_GREEN = 0x07E0;

// 描いた結果をピクセルで調べられる320×240の画面。文字は描かない。
struct DisplayStub {
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 240;
  std::array<uint16_t, kWidth * kHeight> pixels{};

  int at(int x, int y) const { return pixels[y * kWidth + x]; }

  void setBrightness(int) {}
  void setTextColor(int, int) {}
  void setTextSize(int) {}
  void setCursor(int, int) {}
  void println(const char*) {}
  void startWrite() {}
  void endWrite() {}

  void fillScreen(int color) { fillRect(0, 0, kWidth, kHeight, color); }
  void fillRect(int x, int y, int w, int h, int color) {
    fillWhere(color, [=](int px, int py) {
      return px >= x && px < x + w && py >= y && py < y + h;
    });
  }
  void fillCircle(int x, int y, int r, int color) {
    fillWhere(color, [=](int px, int py) {
      return (px - x) * (px - x) + (py - y) * (py - y) <= r * r;
    });
  }
  void fillEllipse(int x, int y, int rx, int ry, int color) {
    fillWhere(color, [=](int px, int py) {
      const int dx = px - x, dy = py - y;
      return dx * dx * ry * ry + dy * dy * rx * rx <= rx * rx * ry * ry;
    });
  }
  // M5GFXと同じく、右を0度として時計回りに数える。
  void fillArc(int x, int y, int r0, int r1, float from, float to, int color) {
    fillWhere(color, [=](int px, int py) {
      const int dx = px - x, dy = py - y, d2 = dx * dx + dy * dy;
      double angle = std::atan2(dy, dx) * 180.0 / 3.14159265358979;
      if (angle < 0) angle += 360;
      return d2 >= r0 * r0 && d2 <= r1 * r1 && angle >= from && angle <= to;
    });
  }

 private:
  template <typename Inside>
  void fillWhere(int color, Inside inside) {
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        if (inside(x, y)) pixels[y * kWidth + x] = uint16_t(color);
      }
    }
  }
};

namespace hardware_stub {
inline bool screenTouched = false;
inline int screenX = 0;
inline int screenY = 0;
}

// M5.update()のたびに、触れた瞬間か触れ続けているかを決める。
struct TouchStub {
  struct Detail {
    int x, y;
    bool began;
    bool wasPressed() const { return began; }
  };
  bool touching = false;
  bool began = false;
  void update() {
    began = hardware_stub::screenTouched && !touching;
    touching = hardware_stub::screenTouched;
  }
  int getCount() const { return touching ? 1 : 0; }
  Detail getDetail() const {
    return {hardware_stub::screenX, hardware_stub::screenY, began};
  }
};

namespace hardware_stub {
struct PlayedSound {
  uint32_t atMs;
  const int16_t* samples;
  std::size_t length;
};
inline std::vector<PlayedSound> playedSounds;
inline bool speakerStarts = true;
}

struct SpeakerStub {
  bool isEnabled() const { return true; }
  bool begin() { return hardware_stub::speakerStarts; }
  void setVolume(uint8_t) {}
  bool playRaw(const int16_t* samples, std::size_t length, uint32_t, bool,
               uint32_t, int, bool) {
    hardware_stub::playedSounds.push_back({millis(), samples, length});
    return true;
  }
};

struct M5Stub {
  struct Config {
    bool internal_mic = true;
    bool internal_spk = true;
    bool internal_imu = true;
    bool internal_rtc = true;
  };
  DisplayStub Display;
  TouchStub Touch;
  SpeakerStub Speaker;
  Config config() { return {}; }
  void begin(Config) {}
  void update() { Touch.update(); }
};

struct SerialStub {
  void begin(int) {}
  void println(const char*) {}
  void printf(const char*, ...) {}
};

inline M5Stub M5;
inline SerialStub Serial;

// 首への命令を記録する。範囲外への命令はテスト側で調べる。
namespace hardware_stub {
struct NeckCommand {
  uint32_t atMs;
  int angle;
};
inline std::vector<NeckCommand> neckCommands;  // 上下
inline std::vector<NeckCommand> neckTurns;     // 左右
inline int neckInitCount = 0;
inline int neckReleaseCount = 0;
}

struct MotionStub {
  void movePitch(int angle, int) {
    hardware_stub::neckCommands.push_back({millis(), angle});
  }
  void moveYaw(int angle, int) {
    hardware_stub::neckTurns.push_back({millis(), angle});
  }
  void setTorqueEnabled(bool enabled) {
    if (!enabled) ++hardware_stub::neckReleaseCount;
  }
};

namespace m5 {
class M5StackChan_Class {
 public:
  MotionStub Motion;

 protected:
  void servo_init() { ++hardware_stub::neckInitCount; }
};
}  // namespace m5
