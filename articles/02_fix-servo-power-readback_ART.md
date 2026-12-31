<!--
タイトル: StackChanのI2C読み取り失敗を「正常」と誤判定していた不具合を直す
タグ: M5stack, StackChan, I2C, C++, テスト
ブランチ: fix/servo-power-readback（PR #2）
-->

## はじめに

StackChanを自作プログラムに置き換えていく記録の第2回です。今回は`fix/servo-power-readback`ブランチを扱います。

前回作った最小プログラムには、**通信に失敗しても「サーボ電源のOFFを確認できた」と判断してしまう**不具合がありました。PR #1のCopilotレビューで指摘されたものです。

## 何が問題だったか

前回のプログラムは、サーボ電源をOFFにする命令を送ったあと、設定を読み戻して確認していました。

```cpp:修正前
if (base.getWriteValue(kServoPowerPin)) {
  return false;  // ONのままなら初期化失敗
}
```

一見よさそうですが、使っているM5Unified 0.2.21では、読み取りに失敗したときも`0`が返ります。`getWriteValue()`は値しか返さないので、次の2つを区別できません。

| 実際の状態 | `getWriteValue()`の結果 | 修正前の判定 |
| --- | --- | --- |
| OFFになっている | `false` | 正常 |
| 通信に失敗した | `false` | **正常（誤り）** |

その後のLED設定が成功すると、画面には`Offline ready`と表示されます。サーボ電源の状態がわからないまま「準備完了」になるわけです。

## 修正内容

通信の成否を戻り値で返す`readRegister()`に切り替え、**通信できたこと**と**値がOFFであること**を別々に確認しました。

```cpp:修正後
// getWriteValue()は読み取り失敗もfalseにするため、成功状態と値を分ける。
uint8_t gpioOutputs = 0;
if (!base.readRegister(kGpioOutputLowRegister, &gpioOutputs,
                       sizeof(gpioOutputs)) ||
    (gpioOutputs & (1U << kServoPowerPin)) != 0) {
  return false;
}
```

`readRegister()`が失敗すれば、値を見る前に初期化失敗になります。読み取れた場合は、サーボ電源に対応するビットだけを調べます。

## 実機なしでテストする

通信エラーを実機で狙って起こすのは大変です。そこで、機器との通信部分だけをスタブ（決まった動きをする代用品）に置き換え、Mac上でテストできるようにしました。

テストでは、本番の`.ino`ファイルをそのまま読み込みます。判定処理をテスト用に書き写していないので、本番のコードとずれません。

```cpp:initialization_test.cpp
#include "../../firmware/arduino/minimal_offline/minimal_offline.ino"
```

確認したのは次の4ケースです。

| ケース | 期待する結果 |
| --- | --- |
| 読み取りに失敗 | 準備完了にしない |
| サーボ電源がOFF | 準備完了 |
| サーボ電源がON | 準備完了にしない |
| サーボ以外の出力だけがON | 準備完了 |

修正前のコードでは「読み取りに失敗」のケースが失敗し、不具合を再現できました。修正後は4ケースとも成功しています。

```bash
./scripts/test-minimal.sh
```

:::note warn
確認できたのはプログラムの判定処理です。OFFの設定を読み戻せても、サーボへの供給電圧を測ったことにはなりません。このブランチの時点では、実機への書き込みもまだ行っていません。
:::

## まとめ

- 値だけを返すAPIでは、「値が0」と「読み取り失敗」を区別できないことがある
- 安全に関わる確認では、通信の成否と値を分けて調べる
- 通信部分をスタブにすると、実機では起こしにくい異常も試せる

次回は、いよいよ実機をバックアップして書き込みます。

## 参考

- [このブランチのPR #2](https://github.com/kuracchi-enj/stackchan_kuracchi/pull/2)
- [きっかけになったレビュー指摘](https://github.com/kuracchi-enj/stackchan_kuracchi/pull/1#discussion_r4500937351)
- [修正のコミット](https://github.com/kuracchi-enj/stackchan_kuracchi/commit/afca668)
