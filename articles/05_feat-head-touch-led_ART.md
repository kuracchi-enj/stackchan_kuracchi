<!--
タイトル: StackChanの頭をタッチしてLEDの色を切り替える
タグ: M5stack, StackChan, Arduino, ESP32, C++
ブランチ: feat/head-touch-led（PR #5）
-->

## はじめに

StackChanを自作プログラムに置き換えていく記録の第5回です。今回は`feat/head-touch-led`ブランチを扱います。

点滅するだけだったLEDに、初めて入力への反応を付けました。**頭の上部をタッチするたびに、点滅の色が青と緑で切り替わります。**

## 動作の仕様

- 電源を入れると青色で点滅する
- 上部に触れると緑、指を離してもう一度触れると青に戻る
- 触れ続けても、切り替わるのは1回だけ
- 消灯中に触れたときは、次の点灯から新しい色になる
- 上部の3区画は、どこに触れてもよい

## タッチを読み取る

上部のタッチセンサーには、M5StackのSi12Tドライバーを使います。

```cpp:minimal_offline.ino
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
```

この関数は、新しく触れたと確定したときに1回だけ`true`を返します。工夫した点は4つです。

### 1. 短いノイズを無視する

読み取った状態をすぐには信じず、40ミリ秒続いたら確定します。`candidateTouch`が「確認中の状態」、`stableTouch`が「確定した状態」です。

### 2. 触れ続けても1回だけ反応する

確定した状態が変わったときだけ反応します。触れている間は状態が変わらないので、色が何度も切り替わることはありません。

### 3. 通信エラーを「指を離した」と扱わない

読み取りの失敗を「触れていない」とみなすと、触れ続けている途中のエラーで「離して、また触れた」ことになってしまいます。失敗したときは、直前に確定した状態を保ちます。第2回で直した「通信失敗と値の0を区別する」考え方と同じです。

### 4. 起動時に触れていても反応しない

`stableTouch`の初期値を`true`（触れている）にしました。指を置いたまま電源を入れても、一度離すまで色は変わりません。

## 点滅と組み合わせる

```cpp:minimal_offline.ino
const bool colorChanged = headWasPressed(nowMs);
if (colorChanged) {
  useGreen = !useGreen;
}
const bool blinkChanged = nowMs - lastBlinkMs >= kBlinkIntervalMs;
if (blinkChanged) {
  lastBlinkMs = nowMs;
  ledOn = !ledOn;
}
if (blinkChanged || (colorChanged && ledOn)) {
  setLed(ledOn);
}
```

点灯中に触れると、次の点滅を待たずに色が変わります。消灯中は色の設定だけを変え、LEDは消えたままにします。タッチしても点滅のリズムは崩れません。

## テストと実機での確認

Mac上のテストに、タッチと点滅の9項目を追加しました。通信エラー、短いノイズ、消灯中の入力なども含みます。以前からある初期化の4項目と合わせて、13項目すべてが成功しています。

実機のK151でも、次の動作を確認しました。

| 確認したこと | 結果 |
| --- | --- |
| 画面 | `Minimal offline v0.2`を表示 |
| 上部へのタッチ | 青→緑→青に切り替わる |
| 約2秒触れ続ける | 切り替わるのは1回だけ |
| 電源の入れ直し | 青色の点滅から始まる |
| 首の動き、異音、発熱 | 異常なし |

## まとめ

- 頭へのタッチで、LEDの点滅色を切り替えられるようになった
- 触れた瞬間だけを検出し、ノイズや通信エラーで誤反応しないようにした
- 点滅を経過時間で管理していたので、入力処理を自然に追加できた

## 参考

- [このブランチのPR #5](https://github.com/kuracchi-enj/stackchan_kuracchi/pull/5)
- [この時点のソースコード](https://github.com/kuracchi-enj/stackchan_kuracchi/blob/14bfab0/firmware/arduino/minimal_offline/minimal_offline.ino)
- [操作方法と検証記録](https://github.com/kuracchi-enj/stackchan_kuracchi/blob/14bfab0/docs/touch-led.md)
- [M5Stackのタッチセンサー資料](https://docs.m5stack.com/ja/arduino/stackchan/touchsensor)
