#include <M5StackChan.h>
#include <drivers/PY32IOExpander/PY32IOExpander.hpp>
#include <drivers/Si12T/Si12T.h>

// 対象はM5Stack製StackChan完成品。実機の型番確認後に書き込む。
// M5StackChan.begin()はサーボ電源も有効にするため、ここでは使わない。
// Wi-Fi、BLE、マイク、カメラ、音声再生、サーボ位置制御は起動しない。
static_assert(PY32IOEXPANDER_STATUS_API,
              "Use M5StackChan 1.1.1 and M5Unified 0.2.21 or newer.");

namespace {
constexpr uint8_t kServoPowerPin = 0;
constexpr uint8_t kGpioOutputLowRegister = 0x05;
constexpr uint8_t kLedOutputPin = 13;
constexpr uint8_t kLedCount = 12;
constexpr uint8_t kLedIntensity = 16;
constexpr uint8_t kSleepLedIntensity = 3;
constexpr uint8_t kHeadTouchMask = 0x3F;  // 上部3区画の接触レベルを表す下位6ビット。
constexpr uint32_t kBlinkIntervalMs = 500;
constexpr uint32_t kTouchDebounceMs = 40;
constexpr uint32_t kBaseInitTimeoutMs = 1500;
constexpr uint32_t kReactionMs = 1000;
constexpr uint32_t kEyesOpenMs = 4000;
constexpr uint32_t kEyesClosedMs = 150;
constexpr uint32_t kSleepAfterMs = 30000;

// 画面は320×240。顔の位置はここで調整する。
constexpr int kLeftEyeX = 122;
constexpr int kRightEyeX = 198;
constexpr int kEyeY = 100;
constexpr int kMouthX = 160;
constexpr int kMouthY = 158;

// 色はRGB565形式。
constexpr uint16_t kFurColor = 0x7A26;     // 茶色の毛
constexpr uint16_t kSkinColor = 0xF674;    // ベージュの肌
constexpr uint16_t kLineColor = 0x3103;    // こげ茶の目・鼻・口
constexpr uint16_t kMouthColor = 0x9145;   // 開いた口
constexpr uint16_t kTongueColor = 0xF3AE;  // 舌

enum class Face { Idle, EyesClosed, Smile, Sleep, Surprise };

m5::PY32IOExpander_Class base;
Si12T headTouch(SI12T_Type_Low, SI12T_Sensitivity_Level_3);
bool baseReady = false;
bool ledOn = false;
bool reacting = false;
bool sleeping = false;
bool eyesClosed = false;
uint32_t lastBlinkMs = 0;
uint32_t lastEyeChangeMs = 0;
uint32_t reactionStartedMs = 0;
uint32_t lastActivityMs = 0;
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
  M5.Display.fillEllipse(151, 137, 3, 4, kLineColor);
  M5.Display.fillEllipse(169, 137, 3, 4, kLineColor);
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

// 目と口の範囲だけを肌の色で塗り直し、画面全体のちらつきを避ける。
void drawFace(Face face) {
  M5.Display.startWrite();
  for (const int eyeX : {kLeftEyeX, kRightEyeX}) {
    M5.Display.fillRect(eyeX - 20, kEyeY - 20, 40, 40, kSkinColor);
    if (face == Face::Idle) {
      M5.Display.fillCircle(eyeX, kEyeY, 12, kLineColor);
      M5.Display.fillCircle(eyeX + 4, kEyeY - 4, 3, TFT_WHITE);
    } else if (face == Face::EyesClosed) {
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
  M5.Display.fillRect(kMouthX - 42, kMouthY - 8, 84, 48, kSkinColor);
  if (face == Face::Smile) {
    M5.Display.fillArc(kMouthX, kMouthY, 0, 34, 0, 180, kMouthColor);
    M5.Display.fillEllipse(kMouthX, kMouthY + 23, 16, 8, kTongueColor);
  } else if (face == Face::Surprise) {
    M5.Display.fillEllipse(kMouthX, kMouthY + 16, 13, 17, kMouthColor);
  } else if (face == Face::Sleep) {
    M5.Display.fillEllipse(kMouthX, kMouthY + 14, 8, 5, kMouthColor);
  } else {
    M5.Display.fillArc(kMouthX, kMouthY - 22, 38, 42, 35, 145, kLineColor);
  }
  M5.Display.endWrite();
}

void enterIdle(uint32_t nowMs) {
  reacting = false;
  eyesClosed = false;
  lastEyeChangeMs = nowMs;
  lastActivityMs = nowMs;
  ledOn = true;
  lastBlinkMs = nowMs;
  drawFace(Face::Idle);
  setLed(0, 0, kLedIntensity);
}

void enterSleep() {
  sleeping = true;
  drawFace(Face::Sleep);
  drawZ(268, 44, 14);
  drawZ(290, 16, 20);
  setLed(0, 0, kSleepLedIntensity);
}

// 起きているときは笑い、寝ているときは驚いて起きる。
void startReaction(uint32_t nowMs) {
  reacting = true;
  reactionStartedMs = nowMs;
  if (sleeping) {
    sleeping = false;
    M5.Display.fillRect(266, 14, 46, 46, TFT_BLACK);  // 「Z」を消す
    drawFace(Face::Surprise);
    setLed(kLedIntensity, kLedIntensity, 0);
  } else {
    drawFace(Face::Smile);
    setLed(0, kLedIntensity, 0);
  }
}

void updateIdle(uint32_t nowMs) {
  if (stableTouch) {
    lastActivityMs = nowMs;  // 触れられている間は眠らない。
  } else if (nowMs - lastActivityMs >= kSleepAfterMs) {
    enterSleep();
    return;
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
}  // namespace

void setup() {
  auto config = M5.config();
  config.internal_mic = false;
  config.internal_spk = false;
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
  M5.Display.println(" Minimal offline v0.5");

  baseReady = initializeBase();
  if (!baseReady) {
    M5.Display.setTextColor(TFT_RED, TFT_BLACK);
    M5.Display.println(" BASE INIT FAILED");
    M5.Display.println(" Power off and check");
    Serial.println("[boot] base_error; motor_power_state_unknown");
    return;
  }

  headTouch.begin();
  Serial.println("[boot] minimal_offline; servo_power_off_requested");
  drawMonkeyHead();
  enterIdle(millis());
}

void loop() {
  M5.update();
  const uint32_t nowMs = millis();
  if (baseReady) {
    // 反応中も読み取りを続け、触れ続けた指で次の反応が始まるのを防ぐ。
    const bool pressed = headWasPressed(nowMs);
    if (reacting) {
      if (nowMs - reactionStartedMs >= kReactionMs) {
        enterIdle(nowMs);
      }
    } else if (pressed) {
      startReaction(nowMs);
    } else if (!sleeping) {
      updateIdle(nowMs);
    }
  }
  delay(10);
}
