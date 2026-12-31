#include <iostream>
#include <drivers/Si12T/Si12T.h>

#include "../../firmware/arduino/minimal_offline/minimal_offline.ino"

namespace {
int failures = 0;

void expect(const char* name, bool passed) {
  (passed ? std::cout << "PASS: " : std::cerr << "FAIL: ") << name << '\n';
  failures += passed ? 0 : 1;
}

void runFor(uint32_t duration, uint8_t touchResult, bool readSucceeds = true) {
  hardware_stub::touchResult = touchResult;
  hardware_stub::touchReadSucceeds = readSucceeds;
  const uint32_t end = millis() + duration;
  while (millis() < end) {
    loop();
  }
}

// 目の中心と口の両端の色から、実際に描かれた表情を判定する。
bool lit(int x, int y) { return M5.Display.at(x, y) == TFT_WHITE; }
bool showsIdle() {
  return lit(90, 85) && lit(230, 85) && lit(160, 160) && !lit(160, 187);
}
bool showsClosedEyes() {
  return !lit(90, 85) && lit(90, 95) && !lit(230, 85) && lit(230, 95) &&
         lit(160, 160);
}
bool showsSmile() {
  return !lit(90, 95) && lit(90, 84) && !lit(230, 95) && lit(230, 84) &&
         !lit(160, 160) && lit(160, 187);
}
bool led(uint8_t green, uint8_t blue) {
  return hardware_stub::ledColor == std::array<uint8_t, 3>{0, green, blue};
}
}  // namespace

int main() {
  hardware_stub::readSucceeds = false;
  setup();
  runFor(5000, 0x01);
  expect("no face is drawn when base initialization fails",
         !showsIdle() && !showsClosedEyes() && !showsSmile());

  hardware_stub::readSucceeds = true;
  hardware_stub::touchResult = 0x01;
  setup();
  expect("boot shows the idle face with blue LEDs", showsIdle() && led(0, 16));
  runFor(200, 0x01);
  expect("a finger on the sensor at boot does not react",
         showsIdle() && led(0, 16));
  runFor(400, 0x00);
  expect("LEDs turn off during the idle blink", showsIdle() && led(0, 0));
  runFor(500, 0x00);
  expect("LEDs turn blue again", showsIdle() && led(0, 16));

  runFor(10, 0x04);
  runFor(60, 0x00);
  expect("a single noisy sample does not react", showsIdle());

  runFor(60, 0x04);
  expect("a touch shows a smile with green LEDs", showsSmile() && led(16, 0));
  runFor(800, 0x20);
  expect("the reaction stays on without blinking", showsSmile() && led(16, 0));
  runFor(200, 0x20);
  expect("the idle face returns after one second", showsIdle() && led(0, 16));
  runFor(1500, 0x20);
  expect("a held touch does not react again", showsIdle());
  runFor(60, 0x00, false);
  runFor(100, 0x20);
  expect("a read failure does not rearm a held touch", showsIdle());

  runFor(60, 0x00);
  runFor(60, 0x01);
  runFor(500, 0x00);
  runFor(100, 0x01);
  expect("a second touch during the reaction keeps the smile", showsSmile());
  runFor(400, 0x01);
  expect("a second touch does not extend the reaction", showsIdle());

  int reactions = 0;
  for (int i = 0; i < 10; ++i) {
    runFor(100, 0x00);
    runFor(100, 0x02);
    reactions += showsSmile() ? 1 : 0;
    runFor(1000, 0x00);
    reactions -= showsIdle() ? 0 : 1;
  }
  expect("ten touches produce ten reactions", reactions == 10);

  // 直前の反応から待機へ戻った時刻を基準に、まばたきの周期を調べる。
  runFor(100, 0x00);
  runFor(100, 0x02);
  while (reacting) loop();
  runFor(3900, 0x00);
  expect("eyes stay open before the blink", showsIdle());
  runFor(150, 0x00);
  expect("eyes close for the blink", showsClosedEyes());
  runFor(60, 0x01);
  expect("a touch during the blink still smiles", showsSmile());
  while (reacting) loop();
  runFor(4300, 0x00);
  expect("eyes open again after the blink", showsIdle());
  return failures ? 1 : 0;
}
