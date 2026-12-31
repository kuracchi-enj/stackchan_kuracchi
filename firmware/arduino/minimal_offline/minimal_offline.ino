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
constexpr uint8_t kHeadTouchMask = 0x3F;  // 上部3区画の接触レベルを表す下位6ビット。
constexpr uint32_t kBlinkIntervalMs = 500;
constexpr uint32_t kTouchDebounceMs = 40;
constexpr uint32_t kBaseInitTimeoutMs = 1500;
constexpr uint32_t kReactionMs = 1000;
constexpr uint32_t kEyesOpenMs = 4000;
constexpr uint32_t kEyesClosedMs = 150;

// 画面は320×240。顔の位置はここで調整する。
constexpr int kLeftEyeX = 90;
constexpr int kRightEyeX = 230;
constexpr int kEyeY = 95;
constexpr int kMouthX = 160;
constexpr int kMouthY = 160;

enum class Face { Idle, EyesClosed, Smile };

m5::PY32IOExpander_Class base;
Si12T headTouch(SI12T_Type_Low, SI12T_Sensitivity_Level_3);
bool baseReady = false;
bool ledOn = false;
bool reacting = false;
bool eyesClosed = false;
uint32_t lastBlinkMs = 0;
uint32_t lastEyeChangeMs = 0;
uint32_t reactionStartedMs = 0;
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

void setLed(uint8_t green, uint8_t blue) {
  for (uint8_t index = 0; index < kLedCount; ++index) {
    base.setLedColor(index, uint8_t(0), green, blue);
  }
  base.refreshLeds();
}

// 目と口の範囲だけを塗り直し、画面全体のちらつきを避ける。
void drawFace(Face face) {
  M5.Display.startWrite();
  for (const int eyeX : {kLeftEyeX, kRightEyeX}) {
    M5.Display.fillRect(eyeX - 26, kEyeY - 26, 52, 52, TFT_BLACK);
    if (face == Face::Idle) {
      M5.Display.fillCircle(eyeX, kEyeY, 14, TFT_WHITE);
    } else if (face == Face::EyesClosed) {
      M5.Display.fillRect(eyeX - 14, kEyeY - 2, 28, 4, TFT_WHITE);
    } else {
      // 角度は右が0度で時計回り。上半分の弧で、笑った目にする。
      M5.Display.fillArc(eyeX, kEyeY + 8, 16, 22, 200, 340, TFT_WHITE);
    }
  }
  M5.Display.fillRect(kMouthX - 46, kMouthY - 12, 92, 52, TFT_BLACK);
  if (face == Face::Smile) {
    M5.Display.fillArc(kMouthX, kMouthY - 10, 34, 40, 20, 160, TFT_WHITE);
  } else {
    M5.Display.fillRect(kMouthX - 36, kMouthY - 2, 72, 5, TFT_WHITE);
  }
  M5.Display.endWrite();
}

void enterIdle(uint32_t nowMs) {
  reacting = false;
  eyesClosed = false;
  lastEyeChangeMs = nowMs;
  ledOn = true;
  lastBlinkMs = nowMs;
  drawFace(Face::Idle);
  setLed(0, kLedIntensity);
}

void startReaction(uint32_t nowMs) {
  reacting = true;
  reactionStartedMs = nowMs;
  drawFace(Face::Smile);
  setLed(kLedIntensity, 0);
}

void updateIdle(uint32_t nowMs) {
  if (nowMs - lastBlinkMs >= kBlinkIntervalMs) {
    lastBlinkMs = nowMs;
    ledOn = !ledOn;
    setLed(0, ledOn ? kLedIntensity : 0);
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
  M5.Display.println(" Minimal offline v0.3");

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
  M5.Display.fillScreen(TFT_BLACK);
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
    } else {
      updateIdle(nowMs);
    }
  }
  delay(10);
}
