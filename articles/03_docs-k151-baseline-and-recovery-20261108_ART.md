<!--
タイトル: StackChan（K151）をバックアップしてから自作ファームウェアを書き込む
タグ: M5stack, StackChan, ESP32, esptool, Arduino
ブランチ: docs/k151-baseline-and-recovery-20261108（PR #3）
-->

## はじめに

StackChanを自作プログラムに置き換えていく記録の第3回です。今回は`docs/k151-baseline-and-recovery-20261108`ブランチを扱います。

このブランチにコードの変更はありません。**元の状態をバックアップし、最小プログラムを初めて実機に書き込んで確認した記録**です。

## 書き込み前に確認したこと

- 型番がK151であること
- 標準プログラムで顔が表示されること
- StackChan Worldとの紐付けを解除したこと
- チップがESP32-S3、Flashが16MBであること

紐付けの解除は、標準プログラムが動くうちに済ませました。

## M5Burnerを使わずバックアップする

元に戻す方法として、最初は公式のM5Burnerを考えていました。しかし、Macアプリ版でOSのセキュリティ警告が出たため、起動を中止しました。警告の原因は特定できておらず、安全かどうかも判断していません。

代わりに、Espressifの`esptool`でFlash全体を読み出しました。コマンドの形は次のとおりです。

```bash
# 読み出し（<PORT>は自分の環境のポート）
esptool --chip esp32s3 --port <PORT> --baud 115200 --after no-reset \
  read-flash 0x0 0x1000000 backup.bin

# 本体とファイルの比較（書き込みは行わない）
esptool --chip esp32s3 --port <PORT> --baud 115200 --after no-reset \
  verify-flash 0x0 backup.bin
```

`0x1000000`は16,777,216バイト、つまり16MB全体です。

:::note alert
バックアップにはWi-Fi設定などが残っている可能性があります。公開リポジトリや外部サービスには置かないでください。
:::

## つまずいたところ

### 高速転送で通信エラーになった

USBハブ経由の高速転送では通信エラーが出ました。115200bpsに下げると、16MB全体を読み取れました。

### バックアップと本体が一致しなかった

読み取りは成功したのに、あとで本体と比較すると差がありました。調べると、差があったのはNVS（設定の保存領域）とOTA（更新の管理領域）だけでした。読み取り後に標準プログラムが再起動しており、そのあとに内容が変わっていたのです。

標準プログラムを起動させない状態でこの領域だけを読み直し、復旧用のファイルを別に作りました。このファイルは`verify-flash`で本体全体との一致を確認できました。

`--after no-reset`を付けると、読み取り後の再起動を避けられます。

## 書き込みと結果

Arduino CLIを使い、115200bps、全消去なしで書き込みました。転送した4つの領域は、すべてハッシュが一致しました。

そのうえで、本体を目で見て確認しました。

| 確認したこと | 結果 |
| --- | --- |
| 画面 | `Minimal offline v0.1`、`Offline ready`、`Servo power: OFF cmd`を表示 |
| LED | 弱い青色で、約0.5秒ごとに点灯・消灯 |
| 首 | 勝手に動かない |
| 異音・異常な発熱 | なし |
| 電源の入れ直し3回 | 毎回同じ表示とLED |
| 10分間の継続動作 | 勝手な再起動や異常なし |

## まだ確認していないこと

- バックアップを書き戻して、元の状態に復旧できるか
- サーボへの供給電圧

バックアップが本体と一致することと、実際に復旧できることは別です。復旧はまだ試していません。また、紐付けを解除したあとのバックアップなので、解除前の会話履歴やクラウド側の紐付けは戻りません。

## まとめ

- 書き込む前にFlash全体を保存し、本体と一致することまで確認した
- 通信が不安定なときは、転送速度を下げると読み取れた
- 自作の最小プログラムが実機で動いた

次回は、ここまでを`v0.0.1`としてまとめます。

## 参考

- [このブランチのPR #3](https://github.com/kuracchi-enj/stackchan_kuracchi/pull/3)
- [復旧手順](https://github.com/kuracchi-enj/stackchan_kuracchi/blob/b0d032b/docs/recovery.md)
- [初回の書き込み手順](https://github.com/kuracchi-enj/stackchan_kuracchi/blob/b0d032b/docs/first-flash.md)
- [esptoolの基本コマンド](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html)
