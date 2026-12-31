#include <M5StackChan.h>
#include <Preferences.h>
#include <algorithm>
#include <drivers/FTServo_Arduino/src/SCSCL.h>
#include <drivers/PY32IOExpander/PY32IOExpander.hpp>
#include <drivers/Si12T/Si12T.h>
#include "reaction_sounds.h"

// 対象はM5Stack製StackChan完成品。実機の型番確認後に書き込む。
// M5StackChan.begin()は使わない機能も起動するため、必要な初期化だけを行う。
// Wi-Fi、BLE、マイク、カメラは起動しない。
static_assert(PY32IOEXPANDER_STATUS_API,
              "Use M5StackChan 1.1.1 and M5Unified 0.2.21 or newer.");

namespace {
constexpr uint8_t kServoPowerPin = 0;
constexpr uint8_t kGpioOutputLowRegister = 0x05;
constexpr uint8_t kGpioInputLowRegister = 0x07;
constexpr uint8_t kGpioDriveLowRegister = 0x13;
constexpr uint32_t kServoReplyTimeoutMs = 1500;
constexpr uint8_t kLedOutputPin = 13;
constexpr uint8_t kLedCount = 12;
constexpr uint8_t kLedIntensity = 16;
constexpr uint8_t kSleepLedIntensity = 3;
constexpr uint8_t kHeadTouchMask = 0x3F;  // 上部3区画の接触レベルを表す下位6ビット。
constexpr uint32_t kBlinkIntervalMs = 500;
constexpr uint32_t kTouchDebounceMs = 40;
constexpr uint32_t kBaseInitTimeoutMs = 1500;
constexpr uint32_t kEyesOpenMs = 4000;
constexpr uint32_t kEyesClosedMs = 150;
constexpr uint32_t kSleepAfterMs = 30000;

// 画面は320×240。顔の位置はここで調整する。
constexpr int kLeftEyeX = 122;
constexpr int kRightEyeX = 198;
constexpr int kEyeY = 100;
constexpr int kMouthX = 160;
constexpr int kMouthY = 158;
constexpr int kNoseX = 160;
constexpr int kNoseY = 137;
constexpr int kNoseTouchRadius = 24;
constexpr int kLeftCheekX = 98;
constexpr int kRightCheekX = 222;
constexpr int kCheekY = 152;
constexpr int kCheekTouchRadius = 30;
constexpr int kEyeTouchRadius = 26;

// 色はRGB565形式。
constexpr uint16_t kFurColor = 0x7A26;     // 茶色の毛
constexpr uint16_t kSkinColor = 0xF674;    // ベージュの肌
constexpr uint16_t kLineColor = 0x3103;    // こげ茶の目・鼻・口
constexpr uint16_t kMouthColor = 0x9145;   // 開いた口
constexpr uint16_t kTongueColor = 0xF3AE;  // 舌
constexpr uint16_t kCheekColor = 0xF38F;   // 照れたほお
constexpr uint16_t kSprayColor = 0x7E9F;   // くしゃみのしぶき

// 首の上下の角度。単位は0.1度で、0が正面、プラスが上向き。
// 公式の推奨範囲は50〜850。端で無理な力がかからないよう、さらに狭める。
constexpr int kNeckMin = 70;
constexpr int kNeckMax = 260;
constexpr int kNeckRest = 150;
constexpr int kNeckDown = 80;
constexpr int kNeckUp = 240;
constexpr int kNeckInhale = 220;
constexpr int kNeckShy = 90;
constexpr uint32_t kNeckReleaseMs = 2500;
// 左右の角度。0が正面。首は±128°まで回せるが、小さな動きだけを使う。
constexpr int kNeckTurnMax = 200;
constexpr int kNeckGlance = 150;
constexpr int kNeckShake = 120;

constexpr uint8_t kSpeakerVolume = 64;  // 0〜255。大きすぎるときはここを下げる。

enum class Face {
  Idle, EyesClosed, Smile, Sleep, Surprise, Inhale, Sneeze, Shy, Refuse
};
enum class Voice { None, Inhale, Sneeze, Shy, Laugh, Surprise };
enum class ScreenTouch { None, Nose, Cheek, Eye, Elsewhere };

m5::PY32IOExpander_Class base;
Si12T headTouch(SI12T_Type_Low, SI12T_Sensitivity_Level_3);

// servo_init()は公開されていないため、継承して首の初期化だけを呼ぶ。
struct NeckDriver : m5::M5StackChan_Class {
  using m5::M5StackChan_Class::servo_init;
};
NeckDriver neck;
bool neckReady = false;
bool neckMoved = false;
bool neckHolding = false;
uint32_t neckCommandMs = 0;

// 反応は最大4段階で進む。atMsは反応の始まりからの時刻。endMsで待機に戻る。
struct ReactionStep {
  uint32_t atMs;
  Face face;
  int neckAngle;
  int neckSpeed;
  Voice voice = Voice::None;
  int neckTurn = 0;  // 左右の角度。0が正面。
};
struct Reaction {
  uint8_t red, green, blue;
  uint32_t endMs;
  uint8_t stepCount;
  ReactionStep steps[4];
};
constexpr Reaction kSmile{0, kLedIntensity, 0, 1000, 2, {
    {0, Face::Smile, kNeckDown, 500, Voice::Laugh},
    {350, Face::Smile, kNeckRest, 400}}};
constexpr Reaction kSurprise{kLedIntensity, kLedIntensity, 0, 1000, 2, {
    {0, Face::Surprise, kNeckUp, 600, Voice::Surprise},
    {600, Face::Surprise, kNeckRest, 300}}};
// 息を吸って上を向き、くしゃみで一気に下を向く。
constexpr Reaction kSneeze{kLedIntensity, kLedIntensity, kLedIntensity, 1400, 2, {
    {0, Face::Inhale, kNeckInhale, 300, Voice::Inhale},
    {700, Face::Sneeze, kNeckDown, 800, Voice::Sneeze}}};
constexpr Reaction kShy{kLedIntensity, 2, 6, 1700, 2, {
    {0, Face::Shy, kNeckShy, 250, Voice::Shy},
    {1200, Face::Shy, kNeckRest, 250}}};
// 目をつつかれると、首を左右に振っていやがる。
constexpr Reaction kRefuse{kLedIntensity, 4, 0, 1300, 4, {
    {0, Face::Refuse, kNeckRest, 600, Voice::None, kNeckShake},
    {300, Face::Refuse, kNeckRest, 600, Voice::None, -kNeckShake},
    {600, Face::Refuse, kNeckRest, 600, Voice::None, kNeckShake},
    {900, Face::Refuse, kNeckRest, 500}}};

// 待機中に左右を見回す時刻と角度。待機に戻るたびに最初から数える。
struct Glance {
  uint32_t atMs;
  int neckTurn;
};
constexpr Glance kGlances[] = {{7000, kNeckGlance},   {8300, -kNeckGlance},
                               {9800, 0},             {19000, -kNeckGlance},
                               {20300, kNeckGlance},  {21800, 0}};
constexpr size_t kGlanceCount = sizeof(kGlances) / sizeof(kGlances[0]);

// 再生中も読まれるため、消えない場所に置く。
Sound inhaleSound;
Sound sneezeSound;
Sound shySound;
Sound laughSound;
Sound surpriseSound;
bool speakerReady = false;

bool baseReady = false;
bool ledOn = false;
const Reaction* reaction = nullptr;  // 待機中はnullptr。
uint8_t nextStep = 0;
size_t nextGlance = 0;
bool sleeping = false;
bool eyesClosed = false;
uint32_t lastBlinkMs = 0;
uint32_t lastEyeChangeMs = 0;
uint32_t reactionStartedMs = 0;
uint32_t lastActivityMs = 0;
uint32_t idleStartedMs = 0;
// 起動時にすでに指が触れていても、一度離してから反応する。
bool stableTouch = true;
bool candidateTouch = true;
uint32_t candidateSinceMs = 0;

bool initializeBase() {
  const uint32_t startedMs = millis();
  bool detected = false;
  while (millis() - startedMs < kBaseInitTimeoutMs) {
    if (base.begin()) {
      detected = true;
      break;
    }
    delay(50);
  }
  if (!detected) {
    return false;
  }

  // 出力をLOWにしてから出力モードにする。サーボへ位置命令は送らない。
  if (!base.digitalWrite(kServoPowerPin, false) ||
      !base.setPullMode(kServoPowerPin,
                        m5::PY32IOExpander_Class::pull_down) ||
      !base.setDirection(kServoPowerPin, true)) {
    return false;
  }
  // getWriteValue()は読み取り失敗もfalseにするため、成功状態と値を分ける。
  uint8_t gpioOutputs = 0;
  if (!base.readRegister(kGpioOutputLowRegister, &gpioOutputs,
                         sizeof(gpioOutputs)) ||
      (gpioOutputs & (1U << kServoPowerPin)) != 0) {
    return false;
  }

  if (!base.setPullMode(kLedOutputPin,
                        m5::PY32IOExpander_Class::pull_up) ||
      !base.setDirection(kLedOutputPin, true)) {
    return false;
  }
  base.setDriveMode(kLedOutputPin, false);
  base.setLedCount(kLedCount);
  for (uint8_t index = 0; index < kLedCount; ++index) {
    base.setLedColor(index, uint8_t(0), uint8_t(0), uint8_t(0));
  }
  base.refreshLeds();
  return true;
}

void powerOffNeck() {
  base.digitalWrite(kServoPowerPin, false);
  base.setPullMode(kServoPowerPin, m5::PY32IOExpander_Class::pull_down);
}

// 2つのサーボが位置を返すまで待つ。読み取るだけで、動かす命令は送らない。
bool waitForServos() {
  SCSCL bus;
  if (!bus.begin(UART_NUM_1, 1000000, 6, 7)) {
    return false;
  }
  const uint32_t startedMs = millis();
  int yaw = -1;
  int pitch = -1;
  bool replied = false;
  while (!replied && millis() - startedMs < kServoReplyTimeoutMs) {
    delay(50);
    yaw = bus.ReadPos(1);
    pitch = bus.ReadPos(2);
    replied = yaw >= 0 && yaw <= 1000 && pitch >= 0 && pitch <= 1000;
  }
  bus.end();  // servo_init()が同じ通信路を開き直す。

  // 動かないときに原因を絞るための記録。
  uint8_t drive = 0;
  uint8_t level = 0;
  const bool pinRead =
      base.readRegister(kGpioDriveLowRegister, &drive, sizeof(drive)) &&
      base.readRegister(kGpioInputLowRegister, &level, sizeof(level));
  Serial.printf("[neck] pin_read=%d open_drain=%d level=%d yaw=%d pitch=%d\n",
                pinRead, (drive >> kServoPowerPin) & 1,
                (level >> kServoPowerPin) & 1, yaw, pitch);
  return replied;
}

// サーボ電源を入れる。首はまだ動かさない。失敗したら電源を切り、顔だけで動く。
bool initializeNeck() {
  // 校正値がないとBSPが既定値を本体へ保存してしまうため、先に確かめる。
  Preferences settings;
  if (!settings.begin("servo", true)) {
    return false;
  }
  const int32_t yawZero = settings.getInt("zero_pos_1", -1);
  const int32_t pitchZero = settings.getInt("zero_pos_2", -1);
  settings.end();
  if (yawZero < 0 || yawZero > 1000 || pitchZero < 0 || pitchZero > 1000) {
    return false;
  }

  uint8_t gpioOutputs = 0;
  // 公式BSPと同じく引き上げる。引き下げたままでは電源が入らないことがある。
  if (!base.digitalWrite(kServoPowerPin, true) ||
      !base.setPullMode(kServoPowerPin, m5::PY32IOExpander_Class::pull_up) ||
      !base.readRegister(kGpioOutputLowRegister, &gpioOutputs,
                         sizeof(gpioOutputs)) ||
      (gpioOutputs & (1U << kServoPowerPin)) == 0 || !waitForServos()) {
    powerOffNeck();
    return false;
  }
  neck.servo_init();
  return true;
}

void moveNeck(uint32_t nowMs, int angle, int speed) {
  if (!neckReady) {
    return;
  }
  neck.Motion.movePitch(std::min(std::max(angle, kNeckMin), kNeckMax), speed);
  neckMoved = true;
  neckHolding = true;
  neckCommandMs = nowMs;
}

void turnNeck(uint32_t nowMs, int angle, int speed) {
  if (!neckReady) {
    return;
  }
  neck.Motion.moveYaw(std::min(std::max(angle, -kNeckTurnMax), kNeckTurnMax), speed);
  neckMoved = true;
  neckHolding = true;
  neckCommandMs = nowMs;
}

// 引っ掛かって目標に届かないときも力をかけ続けないよう、時間で脱力する。
void releaseNeck(uint32_t nowMs) {
  if (neckHolding && nowMs - neckCommandMs >= kNeckReleaseMs) {
    neckHolding = false;
    neck.Motion.setTorqueEnabled(false);
  }
}

// スピーカーを使えなくても、顔・首・LEDはそのまま動かす。
bool initializeSpeaker() {
  renderSound(kInhaleParts, inhaleSound);
  renderSound(kSneezeParts, sneezeSound);
  renderSound(kShyParts, shySound);
  renderSound(kLaughParts, laughSound);
  renderSound(kSurpriseParts, surpriseSound);
  if (!M5.Speaker.isEnabled() || !M5.Speaker.begin()) {
    return false;
  }
  M5.Speaker.setVolume(kSpeakerVolume);
  return true;
}

// 再生の終わりは待たない。前の音が残っていれば止めて差し替える。
void playVoice(Voice voice) {
  if (!speakerReady || voice == Voice::None) {
    return;
  }
  const Sound& sound = voice == Voice::Inhale   ? inhaleSound
                       : voice == Voice::Sneeze ? sneezeSound
                       : voice == Voice::Shy    ? shySound
                       : voice == Voice::Laugh  ? laughSound
                                                : surpriseSound;
  M5.Speaker.playRaw(sound.samples, sound.length, kSoundRate, false, 1, 0, true);
}

void setLed(uint8_t red, uint8_t green, uint8_t blue) {
  for (uint8_t index = 0; index < kLedCount; ++index) {
    base.setLedColor(index, red, green, blue);
  }
  base.refreshLeds();
}

// 表情が変わっても動かない部分。起動時に一度だけ描く。
void drawMonkeyHead() {
  M5.Display.startWrite();
  M5.Display.fillScreen(TFT_BLACK);
  for (const int earX : {38, 282}) {
    M5.Display.fillCircle(earX, 118, 34, kFurColor);
    M5.Display.fillCircle(earX, 118, 20, kSkinColor);
  }
  for (const int tuftX : {146, 160, 174}) {
    M5.Display.fillEllipse(tuftX, 20, 7, 16, kFurColor);
  }
  M5.Display.fillEllipse(160, 126, 116, 106, kFurColor);
  // 目のまわりの2つの円と口元の楕円を重ね、猿らしい顔の形にする。
  M5.Display.fillCircle(kLeftEyeX, 96, 46, kSkinColor);
  M5.Display.fillCircle(kRightEyeX, 96, 46, kSkinColor);
  M5.Display.fillEllipse(160, 162, 84, 56, kSkinColor);
  M5.Display.fillEllipse(kNoseX - 9, kNoseY, 3, 4, kLineColor);
  M5.Display.fillEllipse(kNoseX + 9, kNoseY, 3, 4, kLineColor);
  M5.Display.endWrite();
}

// 右上の黒い背景に、寝息の「Z」を描く。
void drawZ(int x, int y, int size) {
  M5.Display.fillRect(x, y, size, 3, TFT_WHITE);
  M5.Display.fillRect(x, y + size - 3, size, 3, TFT_WHITE);
  for (int i = 0; i < size; ++i) {
    M5.Display.fillRect(x + size - 1 - i, y + i, i == size - 1 ? 1 : 2, 1,
                        TFT_WHITE);
  }
}

// くしゃみの「><」の目。左右とも、とがった側を鼻に向ける。
void drawSqueezedEye(int eyeX) {
  const int inward = eyeX < kNoseX ? 1 : -1;
  for (int i = -13; i <= 13; ++i) {
    const int x = eyeX + inward * (12 - std::abs(i) * 24 / 13);
    M5.Display.fillRect(x - 3, kEyeY + i - 1, 6, 3, kLineColor);
  }
}

// 目・ほお・口の範囲だけを肌の色で塗り直し、画面全体のちらつきを避ける。
void drawFace(Face face) {
  M5.Display.startWrite();
  for (const int eyeX : {kLeftEyeX, kRightEyeX}) {
    M5.Display.fillRect(eyeX - 20, kEyeY - 20, 40, 40, kSkinColor);
    if (face == Face::Idle) {
      M5.Display.fillCircle(eyeX, kEyeY, 12, kLineColor);
      M5.Display.fillCircle(eyeX + 4, kEyeY - 4, 3, TFT_WHITE);
    } else if (face == Face::Sneeze || face == Face::Refuse) {
      drawSqueezedEye(eyeX);
    } else if (face == Face::EyesClosed || face == Face::Inhale) {
      M5.Display.fillRect(eyeX - 13, kEyeY - 2, 26, 4, kLineColor);
    } else if (face == Face::Surprise) {
      M5.Display.fillCircle(eyeX, kEyeY, 18, kLineColor);
      M5.Display.fillCircle(eyeX, kEyeY, 16, TFT_WHITE);
      M5.Display.fillCircle(eyeX, kEyeY, 6, kLineColor);
    } else if (face == Face::Sleep) {
      M5.Display.fillArc(eyeX, kEyeY - 6, 13, 18, 20, 160, kLineColor);
    } else {
      // 角度は右が0度で時計回り。上半分の弧で、笑った目にする。
      M5.Display.fillArc(eyeX, kEyeY + 6, 13, 18, 200, 340, kLineColor);
    }
  }
  for (const int cheekX : {kLeftCheekX, kRightCheekX}) {
    M5.Display.fillRect(cheekX - 14, kCheekY - 9, 29, 19, kSkinColor);
    if (face == Face::Shy) {
      M5.Display.fillEllipse(cheekX, kCheekY, 14, 9, kCheekColor);
    }
  }
  M5.Display.fillRect(kMouthX - 42, kMouthY - 8, 84, 48, kSkinColor);
  if (face == Face::Smile) {
    M5.Display.fillArc(kMouthX, kMouthY, 0, 34, 0, 180, kMouthColor);
    M5.Display.fillEllipse(kMouthX, kMouthY + 23, 16, 8, kTongueColor);
  } else if (face == Face::Surprise) {
    M5.Display.fillEllipse(kMouthX, kMouthY + 16, 13, 17, kMouthColor);
  } else if (face == Face::Sleep) {
    M5.Display.fillEllipse(kMouthX, kMouthY + 14, 8, 5, kMouthColor);
  } else if (face == Face::Inhale) {
    M5.Display.fillEllipse(kMouthX, kMouthY + 15, 9, 9, kMouthColor);
  } else if (face == Face::Sneeze) {
    M5.Display.fillEllipse(kMouthX, kMouthY + 16, 23, 16, kMouthColor);
    for (const int side : {-1, 1}) {
      M5.Display.fillCircle(kMouthX + side * 32, kMouthY + 4, 3, kSprayColor);
      M5.Display.fillCircle(kMouthX + side * 37, kMouthY + 18, 4, kSprayColor);
      M5.Display.fillCircle(kMouthX + side * 30, kMouthY + 32, 3, kSprayColor);
    }
  } else if (face == Face::Refuse) {
    M5.Display.fillRect(kMouthX - 16, kMouthY + 14, 32, 4, kLineColor);
  } else if (face == Face::Shy) {
    M5.Display.fillArc(kMouthX, kMouthY + 4, 12, 16, 20, 160, kLineColor);
  } else {
    M5.Display.fillArc(kMouthX, kMouthY - 22, 38, 42, 35, 145, kLineColor);
  }
  M5.Display.endWrite();
}

void enterIdle(uint32_t nowMs) {
  reaction = nullptr;
  eyesClosed = false;
  lastEyeChangeMs = nowMs;
  lastActivityMs = nowMs;
  idleStartedMs = nowMs;
  nextGlance = 0;
  ledOn = true;
  lastBlinkMs = nowMs;
  drawFace(Face::Idle);
  setLed(0, 0, kLedIntensity);
}

void enterSleep(uint32_t nowMs) {
  sleeping = true;
  drawFace(Face::Sleep);
  drawZ(268, 44, 14);
  drawZ(290, 16, 20);
  setLed(0, 0, kSleepLedIntensity);
  // 起動後に一度も触られていなければ、首を動かさない。
  if (neckMoved) {
    moveNeck(nowMs, kNeckDown, 150);
    turnNeck(nowMs, 0, 150);
  }
}

// 予定の時刻になった段階を1つ進める。
void runNextStep(uint32_t nowMs) {
  const ReactionStep& step = reaction->steps[nextStep];
  if (nextStep == 0 || step.face != reaction->steps[nextStep - 1].face) {
    drawFace(step.face);
  }
  moveNeck(nowMs, step.neckAngle, step.neckSpeed);
  turnNeck(nowMs, step.neckTurn, step.neckSpeed);
  playVoice(step.voice);
  ++nextStep;
}

void startReaction(uint32_t nowMs, const Reaction& next) {
  if (sleeping) {
    sleeping = false;
    M5.Display.fillRect(266, 14, 46, 46, TFT_BLACK);  // 「Z」を消す
  }
  reaction = &next;
  nextStep = 0;
  reactionStartedMs = nowMs;
  setLed(next.red, next.green, next.blue);
  runNextStep(nowMs);
}

void updateReaction(uint32_t nowMs) {
  const uint32_t elapsedMs = nowMs - reactionStartedMs;
  if (nextStep < reaction->stepCount &&
      elapsedMs >= reaction->steps[nextStep].atMs) {
    runNextStep(nowMs);
  }
  if (elapsedMs >= reaction->endMs) {
    if (reaction->steps[reaction->stepCount - 1].neckAngle != kNeckRest) {
      moveNeck(nowMs, kNeckRest, 300);
    }
    enterIdle(nowMs);
  }
}

void updateIdle(uint32_t nowMs) {
  if (stableTouch || M5.Touch.getCount() > 0) {
    lastActivityMs = nowMs;  // 触れられている間は眠らない。
  } else if (nowMs - lastActivityMs >= kSleepAfterMs) {
    enterSleep(nowMs);
    return;
  }
  // 起動後に一度も触られていなければ、首を動かさない。
  if (neckMoved && nextGlance < kGlanceCount &&
      nowMs - idleStartedMs >= kGlances[nextGlance].atMs) {
    turnNeck(nowMs, kGlances[nextGlance].neckTurn, 250);
    ++nextGlance;
  }
  if (nowMs - lastBlinkMs >= kBlinkIntervalMs) {
    lastBlinkMs = nowMs;
    ledOn = !ledOn;
    setLed(0, 0, ledOn ? kLedIntensity : 0);
  }
  if (nowMs - lastEyeChangeMs >= (eyesClosed ? kEyesClosedMs : kEyesOpenMs)) {
    lastEyeChangeMs = nowMs;
    eyesClosed = !eyesClosed;
    drawFace(eyesClosed ? Face::EyesClosed : Face::Idle);
  }
}

bool headWasPressed(uint32_t nowMs) {
  uint8_t result = 0;
  if (!headTouch.readRegister(SI12T_OUTPUT1_ADDR, &result, sizeof(result))) {
    // 通信エラーは指を離したことにせず、判定途中の入力も破棄する。
    candidateTouch = stableTouch;
    return false;
  }

  const bool touching = (result & kHeadTouchMask) != 0;
  if (touching != candidateTouch) {
    candidateTouch = touching;
    candidateSinceMs = nowMs;
  }
  if (candidateTouch == stableTouch || nowMs - candidateSinceMs < kTouchDebounceMs) {
    return false;
  }
  stableTouch = candidateTouch;
  return stableTouch;
}

bool isNear(int x, int y, int centerX, int centerY, int radius) {
  const int dx = x - centerX;
  const int dy = y - centerY;
  return dx * dx + dy * dy <= radius * radius;
}

// 画面に触れた瞬間だけ、触れた場所を返す。触れ続けている間はNone。
ScreenTouch readScreenTouch() {
  if (M5.Touch.getCount() == 0) {
    return ScreenTouch::None;
  }
  const auto touch = M5.Touch.getDetail();
  if (!touch.wasPressed()) {
    return ScreenTouch::None;
  }
  if (isNear(touch.x, touch.y, kNoseX, kNoseY, kNoseTouchRadius)) {
    return ScreenTouch::Nose;
  }
  if (isNear(touch.x, touch.y, kLeftCheekX, kCheekY, kCheekTouchRadius) ||
      isNear(touch.x, touch.y, kRightCheekX, kCheekY, kCheekTouchRadius)) {
    return ScreenTouch::Cheek;
  }
  if (isNear(touch.x, touch.y, kLeftEyeX, kEyeY, kEyeTouchRadius) ||
      isNear(touch.x, touch.y, kRightEyeX, kEyeY, kEyeTouchRadius)) {
    return ScreenTouch::Eye;
  }
  return ScreenTouch::Elsewhere;
}
}  // namespace

void setup() {
  auto config = M5.config();
  config.internal_mic = false;
  config.internal_spk = true;
  config.internal_imu = false;
  config.internal_rtc = false;
  M5.begin(config);

  Serial.begin(115200);
  M5.Display.setBrightness(64);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
  M5.Display.setTextSize(2);
  M5.Display.setCursor(12, 16);
  M5.Display.println("StackChan");
  M5.Display.println(" Minimal offline v0.9");

  baseReady = initializeBase();
  if (!baseReady) {
    M5.Display.setTextColor(TFT_RED, TFT_BLACK);
    M5.Display.println(" BASE INIT FAILED");
    M5.Display.println(" Power off and check");
    Serial.println("[boot] base_error; motor_power_state_unknown");
    return;
  }

  headTouch.begin();
  neckReady = initializeNeck();
  Serial.println(neckReady ? "[boot] minimal_offline; neck_ready"
                           : "[boot] minimal_offline; neck_disabled");
  speakerReady = initializeSpeaker();
  Serial.println(speakerReady ? "[boot] speaker_ready"
                              : "[boot] speaker_disabled");
  drawMonkeyHead();
  enterIdle(millis());
  M5.update();  // 起動時から画面に触れている指には反応しない。
}

void loop() {
  M5.update();
  const uint32_t nowMs = millis();
  if (baseReady) {
    // 反応中も読み取りを続け、触れ続けた指で次の反応が始まるのを防ぐ。
    const bool pressed = headWasPressed(nowMs);
    const ScreenTouch screen = readScreenTouch();
    if (reaction != nullptr) {
      updateReaction(nowMs);
    } else if (sleeping && (pressed || screen != ScreenTouch::None)) {
      startReaction(nowMs, kSurprise);  // 寝ているときは、どこでも驚いて起きる。
    } else if (pressed) {
      startReaction(nowMs, kSmile);
    } else if (screen == ScreenTouch::Nose) {
      startReaction(nowMs, kSneeze);
    } else if (screen == ScreenTouch::Cheek) {
      startReaction(nowMs, kShy);
    } else if (screen == ScreenTouch::Eye) {
      startReaction(nowMs, kRefuse);
    } else if (!sleeping) {
      updateIdle(nowMs);
    }
    releaseNeck(nowMs);
  }
  delay(10);
}
