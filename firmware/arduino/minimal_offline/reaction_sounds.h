#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// 反応の声を計算で作る。音声ファイルは使わない。
// 声帯にあたるブザー音と、息にあたる雑音を、口の形に合わせた2つの共鳴に通す。
constexpr uint32_t kSoundRate = 16000;
constexpr size_t kSoundCapacity = kSoundRate * 7 / 10;  // 最長0.7秒

struct Sound {
  int16_t samples[kSoundCapacity];
  size_t length;
};

// 声の一部分。声の高さと音量は、始まりから終わりへなめらかに変える。
struct SoundPart {
  uint16_t ms;
  float pitchFrom, pitchTo;  // 声の高さ（Hz）
  float voice;               // 声の強さ
  float breath;              // 息の強さ
  float formant1, formant2;  // 共鳴する高さ（Hz）
  float volumeFrom, volumeTo;
};

// 「ハァッ」：だんだん大きくなる息。
constexpr SoundPart kInhaleParts[] = {
    {600, 300, 560, 0.35f, 0.7f, 800, 1400, 0.15f, 1.0f},
};
// 「クション」
constexpr SoundPart kSneezeParts[] = {
    {35, 0, 0, 0.0f, 6.0f, 1700, 2600, 1.0f, 0.5f},
    {130, 0, 0, 0.0f, 9.0f, 2900, 4500, 1.0f, 0.9f},
    {170, 620, 470, 1.0f, 0.15f, 520, 950, 1.0f, 0.8f},
    {170, 460, 280, 0.8f, 0.0f, 280, 1200, 0.7f, 0.1f},
};
// 「ウフフ」
constexpr SoundPart kShyParts[] = {
    {150, 430, 500, 0.8f, 0.05f, 350, 1100, 0.6f, 0.8f},
    {60, 0, 0, 0.0f, 1.0f, 900, 1700, 0.5f, 0.5f},
    {130, 600, 540, 0.8f, 0.1f, 350, 1100, 1.0f, 0.7f},
    {60, 0, 0, 0.0f, 1.0f, 900, 1700, 0.5f, 0.5f},
    {230, 560, 400, 0.8f, 0.1f, 350, 1100, 0.9f, 0.2f},
};

// 「アハハ」
constexpr SoundPart kLaughParts[] = {
    {140, 560, 640, 0.9f, 0.1f, 800, 1300, 0.7f, 0.9f},
    {50, 0, 0, 0.0f, 1.5f, 1000, 1900, 0.6f, 0.6f},
    {130, 680, 600, 0.9f, 0.2f, 800, 1300, 1.0f, 0.7f},
    {50, 0, 0, 0.0f, 1.5f, 1000, 1900, 0.6f, 0.6f},
    {190, 620, 460, 0.9f, 0.2f, 800, 1300, 0.9f, 0.2f},
};
// 「ワッ」
constexpr SoundPart kSurpriseParts[] = {
    {60, 480, 620, 1.0f, 0.05f, 350, 800, 0.5f, 0.9f},
    {220, 640, 880, 1.0f, 0.2f, 850, 1350, 1.0f, 0.6f},
};

// 決まった高さの音だけを響かせるフィルター。
struct Resonator {
  float gain = 0, a1 = 0, a2 = 0, y1 = 0, y2 = 0;
  void tune(float hz, float bandwidth) {
    constexpr float kPi = 3.14159265f;
    const float r = std::exp(-kPi * bandwidth / kSoundRate);
    a1 = 2 * r * std::cos(2 * kPi * hz / kSoundRate);
    a2 = -r * r;
    gain = 1 - r;
  }
  float process(float input) {
    const float y = gain * input + a1 * y1 + a2 * y2;
    y2 = y1;
    y1 = y;
    return y;
  }
};

template <size_t Count>
void renderSound(const SoundPart (&parts)[Count], Sound& sound) {
  constexpr float kPeak = 20000;            // 16ビットの上限より余裕を残す
  constexpr size_t kFade = kSoundRate / 125;  // 8ミリ秒。「プツッ」という音を防ぐ

  // 1回目で一番大きい値を調べ、2回目でそろえた音量にして書き込む。
  float scale = 0;
  for (const bool measuring : {true, false}) {
    float peak = 0;
    float phase = 0;
    uint32_t noise = 0x12345678;
    Resonator low, high;
    size_t at = 0;
    for (const SoundPart& part : parts) {
      const size_t count =
          std::min<size_t>(part.ms * kSoundRate / 1000, kSoundCapacity - at);
      low.tune(part.formant1, 120);
      high.tune(part.formant2, 220);
      for (size_t i = 0; i < count; ++i) {
        const float t = float(i) / count;
        phase += (part.pitchFrom + (part.pitchTo - part.pitchFrom) * t) / kSoundRate;
        phase -= std::floor(phase);
        noise ^= noise << 13;
        noise ^= noise >> 17;
        noise ^= noise << 5;
        const float buzz = 1 - 2 * phase;
        const float hiss = float(noise >> 16) / 32768 - 1;
        const float source = part.voice * buzz + part.breath * hiss;
        const float fade =
            std::min(1.0f, float(std::min(i, count - 1 - i)) / kFade);
        const float volume =
            part.volumeFrom + (part.volumeTo - part.volumeFrom) * t;
        const float value =
            (low.process(source) + 0.7f * high.process(source)) * volume * fade;
        if (measuring) {
          peak = std::max(peak, std::fabs(value));
        } else {
          sound.samples[at] = int16_t(value * scale);
        }
        ++at;
      }
    }
    if (measuring) {
      scale = peak > 0 ? kPeak / peak : 0;
    }
    sound.length = at;
  }
}
