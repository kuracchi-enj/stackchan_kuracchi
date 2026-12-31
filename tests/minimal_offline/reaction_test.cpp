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

// 塗られた色から、実際に描かれた表情を判定する。
bool at(int x, int y, int color) { return M5.Display.at(x, y) == color; }
bool bothEyes(int y, int color) {
  return at(122, y, color) && at(198, y, color);
}
bool showsHead() {
  return at(38, 118, kSkinColor) && at(282, 118, kSkinColor) &&
         at(160, 40, kFurColor) && at(151, 137, kLineColor) &&
         at(169, 137, kLineColor) && at(2, 2, TFT_BLACK);
}
bool mouthClosed() {
  return at(160, 176, kLineColor) && at(160, 164, kSkinColor) &&
         at(160, 188, kSkinColor);
}
bool showsIdle() {
  return showsHead() && bothEyes(100, kLineColor) && bothEyes(110, kLineColor) &&
         mouthClosed();
}
bool showsClosedEyes() {
  return showsHead() && bothEyes(100, kLineColor) && bothEyes(110, kSkinColor) &&
         mouthClosed();
}
bool showsSmile() {
  return showsHead() && bothEyes(91, kLineColor) && bothEyes(100, kSkinColor) &&
         at(160, 164, kMouthColor) && at(160, 181, kTongueColor);
}
bool screenIsBlank() {
  for (const int color : M5.Display.pixels) {
    if (color != TFT_BLACK) return false;
  }
  return true;
}
bool showsSnore() {
  return at(300, 17, TFT_WHITE) && at(275, 45, TFT_WHITE);
}
bool snoreAreaIsClear() {
  for (int y = 0; y < 70; ++y) {
    for (int x = 264; x < 320; ++x) {
      if (!at(x, y, TFT_BLACK)) return false;
    }
  }
  return true;
}
bool showsSleep() {
  return showsHead() && showsSnore() && bothEyes(109, kLineColor) &&
         bothEyes(100, kSkinColor) && at(160, 172, kMouthColor) &&
         at(160, 182, kSkinColor);
}
bool showsSurprise() {
  return showsHead() && snoreAreaIsClear() && bothEyes(100, kLineColor) &&
         bothEyes(88, TFT_WHITE) && at(160, 186, kMouthColor);
}
bool led(uint8_t green, uint8_t blue, uint8_t red = 0) {
  return hardware_stub::ledColor == std::array<uint8_t, 3>{red, green, blue};
}
}  // namespace

std::vector<int> neckAngles() {
  std::vector<int> angles;
  for (const auto& command : hardware_stub::neckCommands) {
    angles.push_back(command.angle);
  }
  return angles;
}
std::vector<int> neckTurns() {
  std::vector<int> angles;
  for (const auto& command : hardware_stub::neckTurns) {
    angles.push_back(command.angle);
  }
  return angles;
}
bool servoPowered() { return hardware_stub::servoPinHigh(); }

// 首の動きを、起動からの流れに沿って調べる。
void testNeck() {
  hardware_stub::neckCommands.clear();
  hardware_stub::neckTurns.clear();
  hardware_stub::neckInitCount = 0;
  hardware_stub::neckReleaseCount = 0;
  hardware_stub::touchResult = 0;
  neckMoved = false;
  neckHolding = false;
  sleeping = false;

  hardware_stub::neckCalibrated = false;
  setup();
  runFor(100, 0x00);
  runFor(100, 0x01);
  expect("without calibration the neck stays off but the face works",
         !servoPowered() && hardware_stub::neckInitCount == 0 &&
             neckAngles().empty() && showsSmile());
  while (reaction != nullptr) loop();

  hardware_stub::neckCalibrated = true;
  hardware_stub::gpioWritesApply = false;
  setup();
  expect("the neck stays off when power cannot be confirmed",
         !neckReady && hardware_stub::neckInitCount == 0);
  hardware_stub::gpioWritesApply = true;

  hardware_stub::servosReply = false;
  hardware_stub::neckInitCount = 0;
  setup();
  expect("the neck is powered off when the servos do not reply",
         !neckReady && !servoPowered() && hardware_stub::neckInitCount == 0);
  hardware_stub::servosReply = true;

  setup();
  expect("the neck is powered at boot",
         servoPowered() && hardware_stub::neckInitCount == 1);
  runFor(35000, 0x00);
  expect("booting and falling asleep untouched does not move the neck",
         showsSleep() && neckAngles().empty() && neckTurns().empty());

  runFor(1200, 0x01);
  expect("the surprise looks up and returns",
         neckAngles() == std::vector<int>{240, 150});
  runFor(1000, 0x00);
  hardware_stub::neckCommands.clear();
  runFor(1200, 0x01);
  expect("a smile nods down and returns",
         neckAngles() == std::vector<int>{80, 150});
  const auto& nod = hardware_stub::neckCommands;
  expect("the nod reverses after 350 ms",
         nod.size() == 2 && nod[1].atMs - nod[0].atMs >= 350 &&
             nod[1].atMs - nod[0].atMs <= 370);
  hardware_stub::neckReleaseCount = 0;
  runFor(1000, 0x00);
  expect("the neck still holds shortly after moving",
         hardware_stub::neckReleaseCount == 0);
  runFor(2000, 0x00);
  expect("the neck is released once after moving",
         hardware_stub::neckReleaseCount == 1);
  hardware_stub::neckCommands.clear();
  runFor(30000, 0x00);
  expect("falling asleep after a touch lowers the head",
         showsSleep() && neckAngles() == std::vector<int>{80});
  hardware_stub::neckCommands.clear();
  moveNeck(millis(), -1000, 100);
  moveNeck(millis(), 1000, 100);
  expect("neck commands are limited to the safe range",
         neckAngles() == std::vector<int>{70, 260});
}

void touchScreen(uint32_t duration, int x, int y) {
  hardware_stub::screenTouched = true;
  hardware_stub::screenX = x;
  hardware_stub::screenY = y;
  runFor(duration, 0x00);
  hardware_stub::screenTouched = false;
}
bool cheeksAreClear() {
  for (int y = 143; y <= 161; ++y) {
    for (int x = 84; x <= 112; ++x) {
      if (!at(x, y, kSkinColor) || !at(320 - x, y, kSkinColor)) return false;
    }
  }
  return true;
}
bool showsInhale() {
  return showsHead() && bothEyes(100, kLineColor) && bothEyes(110, kSkinColor) &&
         at(160, 173, kMouthColor) && at(160, 188, kSkinColor);
}
bool showsSneeze() {
  return showsHead() && at(133, 100, kLineColor) && at(187, 100, kLineColor) &&
         at(111, 88, kLineColor) && at(209, 88, kLineColor) &&
         bothEyes(100, kSkinColor) && at(160, 186, kMouthColor) &&
         at(123, 176, kSprayColor) && at(197, 176, kSprayColor);
}
bool showsShy() {
  return showsHead() && at(98, 152, kCheekColor) && at(222, 152, kCheekColor) &&
         bothEyes(91, kLineColor) && at(160, 176, kLineColor) &&
         at(160, 164, kSkinColor);
}

// 画面の鼻とほおへのタッチを調べる。
void testScreenTouch() {
  hardware_stub::touchResult = 0;
  sleeping = false;
  hardware_stub::screenTouched = true;
  hardware_stub::screenX = 160;
  hardware_stub::screenY = 137;
  setup();
  hardware_stub::neckCommands.clear();
  runFor(300, 0x00);
  expect("a finger on the screen at boot does not react",
         showsIdle() && neckAngles().empty());
  hardware_stub::screenTouched = false;
  runFor(200, 0x00);

  touchScreen(100, 160, 137);
  expect("the nose starts an inhale with white LEDs",
         showsInhale() && led(16, 16, 16));
  runFor(700, 0x00);
  expect("the inhale turns into a sneeze", showsSneeze() && led(16, 16, 16));
  runFor(800, 0x00);
  expect("it returns to idle after the sneeze",
         showsIdle() && cheeksAreClear() && led(0, 16));
  expect("the sneeze looks up, drops and returns",
         neckAngles() == std::vector<int>{220, 80, 150});

  for (const int cheekX : {98, 222}) {
    hardware_stub::neckCommands.clear();
    touchScreen(100, cheekX, 152);
    expect("a cheek makes it shy with pink LEDs", showsShy() && led(2, 6, 16));
    runFor(1800, 0x00);
    expect("the blush disappears afterwards",
           showsIdle() && cheeksAreClear() && neckAngles() == std::vector<int>{90, 150});
  }

  hardware_stub::neckCommands.clear();
  touchScreen(5000, 160, 137);
  expect("holding the nose sneezes only once",
         reaction == nullptr && neckAngles() == std::vector<int>{220, 80, 150});
  runFor(100, 0x00);
  hardware_stub::neckCommands.clear();
  for (const auto& spot : {std::array<int, 2>{160, 40}, {160, 60}, {160, 190}, {5, 5}}) {
    touchScreen(100, spot[0], spot[1]);
    runFor(100, 0x00);
  }
  expect("touching elsewhere does nothing while awake",
         reaction == nullptr && neckAngles().empty());

  touchScreen(100, 98, 152);
  touchScreen(100, 160, 137);
  runFor(100, 0x00);
  touchScreen(100, 160, 137);
  expect("the nose does not interrupt being shy", showsShy());
  while (reaction != nullptr) loop();
  touchScreen(40000, 5, 5);
  expect("it does not fall asleep while the screen is touched", !sleeping);

  for (const int x : {160, 98, 5}) {
    runFor(31000, 0x00);
    const bool slept = showsSleep();
    touchScreen(100, x, x == 160 ? 137 : 152);
    expect("any screen touch surprises it awake", slept && showsSurprise());
    while (reaction != nullptr) loop();
  }
}

bool played(std::vector<const Sound*> wanted) {
  const auto& sounds = hardware_stub::playedSounds;
  if (sounds.size() != wanted.size()) return false;
  for (std::size_t i = 0; i < wanted.size(); ++i) {
    if (sounds[i].samples != wanted[i]->samples ||
        sounds[i].length != wanted[i]->length) return false;
  }
  return true;
}
// 無音・音割れ・始まりと終わりの「プツッ」がなく、制限時間に収まるか。
bool isClean(const Sound& sound, uint32_t maxMs) {
  int peak = 0;
  for (std::size_t i = 0; i < sound.length; ++i) {
    peak = std::max(peak, std::abs(int(sound.samples[i])));
  }
  return sound.length > 0 && sound.length <= maxMs * kSoundRate / 1000 &&
         peak > 15000 && peak <= 20000 && std::abs(sound.samples[0]) < 200 &&
         std::abs(sound.samples[sound.length - 1]) < 200;
}

bool showsRefuse() {
  return showsHead() && at(133, 100, kLineColor) && at(187, 100, kLineColor) &&
         bothEyes(100, kSkinColor) && at(160, 173, kLineColor) &&
         at(160, 186, kSkinColor) && cheeksAreClear();
}

// 左右の動きを調べる。待機中の見回しと、目をつつかれたときの首振り。
void testNeckTurns() {
  auto& turns = hardware_stub::neckTurns;
  hardware_stub::touchResult = 0;
  sleeping = false;
  setup();
  runFor(200, 0x00);
  turns.clear();
  runFor(100, 0x01);
  expect("a reaction faces the front", neckTurns() == std::vector<int>{0});
  while (reaction != nullptr) loop();
  turns.clear();
  hardware_stub::neckCommands.clear();
  hardware_stub::neckReleaseCount = 0;
  const uint32_t idleAt = millis();
  runFor(6900, 0x00);
  expect("it does not look around right after a reaction", turns.empty());
  runFor(8000, 0x00);
  expect("it looks to both sides and back while idle",
         neckTurns() == std::vector<int>{150, -150, 0} &&
             neckAngles().empty() && turns[0].atMs - idleAt >= 6980 &&
             turns[0].atMs - idleAt <= 7030);
  expect("the neck is released after looking around",
         hardware_stub::neckReleaseCount == 2 && !neckHolding);
  runFor(16000, 0x00);
  expect("it looks around twice, then sleeps facing the front",
         showsSleep() &&
             neckTurns() == std::vector<int>{150, -150, 0, -150, 150, 0, 0});
  turns.clear();
  runFor(20000, 0x00);
  expect("it does not look around while asleep", turns.empty());
  runFor(1200, 0x01);
  runFor(7500, 0x00);
  turns.clear();
  runFor(100, 0x01);
  expect("a touch while looking around faces the front again",
         showsSmile() && neckTurns() == std::vector<int>{0});
  while (reaction != nullptr) loop();
  runFor(100, 0x00);

  for (const int eyeX : {122, 198}) {
    turns.clear();
    hardware_stub::playedSounds.clear();
    touchScreen(100, eyeX, 100);
    const bool refused = showsRefuse() && led(4, 0, 16);
    runFor(1500, 0x00);
    expect("poking an eye shakes the head once",
           refused && showsIdle() &&
               neckTurns() == std::vector<int>{120, -120, 120, 0} &&
               hardware_stub::playedSounds.empty());
  }
  turns.clear();
  turnNeck(millis(), -2000, 100);
  turnNeck(millis(), 2000, 100);
  expect("turns are limited to the safe range",
         neckTurns() == std::vector<int>{-200, 200});
  neckReady = false;
  turns.clear();
  turnNeck(millis(), 100, 100);
  expect("a disabled neck does not turn", turns.empty());
  neckReady = true;
}

// 声が、決めた場面だけで鳴るかを調べる。
void testSounds() {
  auto& sounds = hardware_stub::playedSounds;
  sleeping = false;
  sounds.clear();
  setup();
  expect("the inhale sound is clean and fits its step",
         isClean(inhaleSound, kSneeze.steps[1].atMs));
  expect("the sneeze sound is clean and fits its step",
         isClean(sneezeSound, kSneeze.endMs - kSneeze.steps[1].atMs));
  expect("the shy sound is clean and fits its step",
         isClean(shySound, kShy.steps[1].atMs));
  expect("the laugh is clean and fits its reaction",
         isClean(laughSound, kSmile.endMs));
  expect("the surprised voice is clean and fits its reaction",
         isClean(surpriseSound, kSurprise.endMs));
  runFor(200, 0x00);
  expect("booting is silent", sounds.empty());
  runFor(1200, 0x01);
  expect("the head plays the laugh once", played({&laughSound}));
  sounds.clear();
  runFor(31000, 0x00);
  expect("looking around and falling asleep are silent",
         showsSleep() && sounds.empty());
  runFor(1200, 0x01);
  expect("waking up plays the surprised voice once", played({&surpriseSound}));
  runFor(200, 0x00);
  sounds.clear();

  touchScreen(100, 160, 137);
  expect("the nose plays the inhale first", played({&inhaleSound}));
  runFor(1500, 0x00);
  expect("the sneeze sound follows once", played({&inhaleSound, &sneezeSound}));
  expect("the sneeze sound starts with the sneeze face",
         sounds.size() == 2 && sounds[1].atMs - sounds[0].atMs >= 700 &&
             sounds[1].atMs - sounds[0].atMs <= 720);
  for (const int cheekX : {98, 222}) {
    sounds.clear();
    touchScreen(100, cheekX, 152);
    runFor(2000, 0x00);
    expect("a cheek plays the shy sound once", played({&shySound}));
  }

  hardware_stub::speakerStarts = false;
  sounds.clear();
  setup();
  runFor(200, 0x00);
  touchScreen(100, 98, 152);
  expect("without a speaker it is silent but still shy",
         sounds.empty() && showsShy());
  while (reaction != nullptr) loop();
  hardware_stub::speakerStarts = true;
}

int main() {
  hardware_stub::readSucceeds = false;
  setup();
  runFor(5000, 0x01);
  expect("no face is drawn when base initialization fails",
         screenIsBlank() && !servoPowered() && hardware_stub::neckInitCount == 0);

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
  while (reaction != nullptr) loop();
  runFor(3900, 0x00);
  expect("eyes stay open before the blink", showsIdle());
  runFor(150, 0x00);
  expect("eyes close for the blink", showsClosedEyes());
  runFor(60, 0x01);
  expect("a touch during the blink still smiles", showsSmile());
  while (reaction != nullptr) loop();
  runFor(4300, 0x00);
  expect("eyes open again after the blink", showsIdle());

  runFor(100, 0x02);
  while (reaction != nullptr) loop();
  runFor(29900, 0x00);
  expect("stays awake just before thirty seconds", !showsSleep() && !sleeping);
  runFor(200, 0x00);
  expect("falls asleep after thirty seconds without a touch",
         showsSleep() && led(0, 3));
  runFor(10000, 0x00);
  expect("keeps sleeping without blinking", showsSleep() && led(0, 3));
  runFor(60, 0x01, false);
  expect("a read failure does not wake it", showsSleep());
  runFor(60, 0x01);
  expect("a touch while asleep surprises it with yellow LEDs",
         showsSurprise() && led(16, 0, 16));
  runFor(1000, 0x01);
  expect("it returns to idle after the surprise",
         showsIdle() && snoreAreaIsClear() && led(0, 16));
  runFor(40000, 0x01);
  expect("it does not fall asleep while being touched", !sleeping);
  runFor(20000, 0x00);
  runFor(60, 0x01);
  expect("a touch while awake still smiles", showsSmile());
  while (reaction != nullptr) loop();
  runFor(20000, 0x00);
  expect("a touch restarts the sleep timer", !sleeping);

  testNeck();
  testScreenTouch();
  testSounds();
  testNeckTurns();
  return failures ? 1 : 0;
}
