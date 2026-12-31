<!--
タイトル: StackChanを自作ファームウェアで動かす準備：画面とLEDだけの最小プログラムを作る
タグ: M5stack, StackChan, Arduino, ESP32, C++
ブランチ: feat/minimal-standalone-firmware（PR #1）
-->

## はじめに

M5Stack製のStackChan完成品を、少しずつ自作プログラムに置き換えています。この連載では、ブランチごとに何を実装したかを記録します。

第1回は`feat/minimal-standalone-firmware`ブランチです。**画面表示とLEDの点滅だけを行う最小プログラム**と、そのビルド環境を用意しました。

:::note info
このブランチの時点では、実機への書き込みはまだ行っていません。確認したのはビルドまでです。実機での確認は第3回で扱います。
:::

## このブランチで作ったもの

- 画面表示とLED点滅だけの最小プログラム
- プロジェクトのフォルダ内で完結するArduino CLI環境
- セットアップとビルドのスクリプト
- 書き込み前の確認事項と、元に戻すための手順書

## 環境

| 項目 | バージョンなど |
| --- | --- |
| PC | Apple SiliconのMac |
| Arduino CLI | 1.5.1 |
| ボード定義 | `m5stack:esp32@3.2.2` |
| ボード（FQBN） | `m5stack:esp32:m5stack_cores3` |
| M5StackChan | 1.1.1 |
| M5Unified | 0.2.21 |
| M5GFX | 0.2.28 |

## 首を動かさずに起動する

StackChanの首はサーボ（角度を指定して動かすモーター）で動きます。最初は画面とLEDだけを確かめたいので、首には動いてほしくありません。

ところが、公式ライブラリの`M5StackChan.begin()`は、サーボの電源を有効にして初期化まで行います。そこで`begin()`は呼ばず、ライブラリに含まれるI/O拡張ドライバーを直接使って台座を初期化しました。

```cpp:minimal_offline.ino
// 出力をLOWにしてから出力モードにする。サーボへ位置命令は送らない。
if (!base.digitalWrite(kServoPowerPin, false) ||
    !base.setPullMode(kServoPowerPin,
                      m5::PY32IOExpander_Class::pull_down) ||
    !base.setDirection(kServoPowerPin, true)) {
  return false;
}
```

先に出力値をLOWにしてから出力モードへ切り替えます。順番を逆にすると、切り替えた瞬間に意図しない値が出る可能性があるためです。

Wi-Fi、BLE、マイク、カメラ、音声再生を使う処理も入れていません。

## LEDを点滅させる

台座にある12個のLEDを、500ミリ秒ごとに点灯・消灯します。明るさは最大255のうち16に抑えました。

```cpp:minimal_offline.ino
void loop() {
  M5.update();
  const uint32_t nowMs = millis();
  if (baseReady && nowMs - lastBlinkMs >= kBlinkIntervalMs) {
    lastBlinkMs = nowMs;
    ledOn = !ledOn;
    setLed(ledOn);
  }
  delay(10);
}
```

`delay(500)`で待つのではなく、前回の切り替えからの経過時間で判断しています。待ち時間の間も`loop()`が回るので、あとから入力処理を足しやすくなります。

## 開発環境をプロジェクト内に閉じ込める

Arduino CLIの保存先を環境変数で指定し、普段使うArduino環境と分けました。

```bash:scripts/arduino.sh
export ARDUINO_DIRECTORIES_DATA="$STACKCHAN_PROJECT_ROOT/private/arduino/data"
export ARDUINO_DIRECTORIES_DOWNLOADS="$STACKCHAN_PROJECT_ROOT/private/arduino/downloads"
export ARDUINO_DIRECTORIES_USER="$STACKCHAN_PROJECT_ROOT/private/arduino/user"
```

使うバージョンはスクリプトで固定し、Arduino CLIはダウンロード後にSHA-256も照合します。準備とビルドは次の2つだけです。

```bash
./scripts/setup-arduino.sh   # 初回だけ
./scripts/build-minimal.sh   # ビルドのみ。本体へは書き込まない
```

## 結果

ビルドは成功しました。

| 項目 | 使用量 | 上限 |
| --- | --- | --- |
| プログラム領域 | 538,970バイト | 3,145,728バイト |
| 静的なグローバル変数 | 26,732バイト | 327,680バイト |

`--warnings all`を付けたところ、警告が444件出ました。すべてボード定義やライブラリなどの依存コードによるもので、自作スケッチの警告は0件でした。

## まとめ

- 公式の一括初期化を使わず、サーボ電源に無効化命令を送る最小プログラムを作った
- バージョンを固定したビルド環境をプロジェクト内に用意した
- 実機での動作は、この時点では未確認

実は、このブランチのコードにはサーボ電源の確認処理に不具合がありました。次回はその修正を扱います。

## 参考

- [このブランチのPR #1](https://github.com/kuracchi-enj/stackchan_kuracchi/pull/1)
- [この時点のソースコード](https://github.com/kuracchi-enj/stackchan_kuracchi/blob/b0e9147/firmware/arduino/minimal_offline/minimal_offline.ino)
- [StackChan公式のArduino手順](https://docs.m5stack.com/en/arduino/stackchan/program)
- [StackChan-BSP](https://github.com/m5stack/StackChan-BSP)
