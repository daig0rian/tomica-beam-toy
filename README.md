# tomica-beam-toy

トミカビームを M5Stack に当てると、車のチームに合わせて、ずんだもんの声・効果音・画面が動くおもちゃです。

<img src="docs/photo.jpg" alt="M5Stack Basic の上に受光モジュールを差したところ。画面には待っている間の目が出ている" width="400">

## 動き

| 車 | 押した瞬間 | 押している間 | 画面 |
|---|---|---|---|
| パトカー・消防車（レスキューチーム） | 「レスキューチーム出動！」 | サイレン | 赤色灯。背景は白と赤の点滅 |
| 茶色の GT-R・黄色のセーフティーカー（スポーツカーチーム） | 「スポーツカーチーム出動！」 | エンジン音 | タイヤ。背景は白と青の点滅 |

- 離すと音が止まり、待っている画面に戻ります。
- 待っている間は、白い画面に目が2つ出て、きょろきょろします。
- 動作を確かめたのは上の4台です。ほかの車は試していません。

## 必要なもの

- M5Stack Basic（M5StickC Plus でも動きますが、スピーカーではなくブザーなので音がとても小さくなります）
- 38kHz の赤外線受光モジュール（CHQ1838D など、3.3V で動く 1838 型）
- M5StickC Plus で作るときは、ジャンパーワイヤー 3本（M5Stack Basic はいりません）
- トミカビームと、上の表の車

ソフト

- Arduino IDE
- ボード: esp32 by Espressif Systems（ボードは「M5Core」、M5StickC Plus なら「M5StickCPlus」）
- ライブラリ: M5Unified

## 配線

M5Stack Basic は、画面の上の中央あたりのピンソケットに G21・GND・3V3 が並んでいます。受光モジュールの足（OUT・GND・VCC の並び）を短く切って、そのまま差し込めます。

M5StickC Plus は、ジャンパーワイヤーで上面のピンにつなぎます。

| 受光モジュール | M5Stack Basic | M5StickC Plus |
|---|---|---|
| VCC | 3V3 | 3V3 |
| GND | GND | GND |
| OUT | G21 | G26 |

- VCC は必ず 3V3 から取ってください。赤い Grove ポートは 5V なので、受光モジュールの出力も 5V になり、ESP32 を傷めます。
- 受光モジュールの足の並びは品によって違います。差し込む前に、OUT・GND・VCC の並びになっているかを現物の資料で確かめてください。並びが違うと電源が逆につながります。
- Basic の G21 は、本体の中で I2C（電源管理チップとの通信）と共用です。このスケッチは I2C を使わないので動作に影響はありませんが、赤い Grove ポートに I2C の部品は足せなくなります。

## 使い方

1. [tomica_beam_toy/tomica_beam_toy.ino](tomica_beam_toy/tomica_beam_toy.ino) を書き込みます。受光ピンと画面の大きさはボードに合わせて切り替わります。
2. 電源を入れると、目がきょろきょろする画面になります。
3. トミカビームを受光モジュールに向けて押します。近くから向けると確実に反応します。

音量はスケッチ先頭の `VOLUME`（0〜255）で変えられます。

## 声や効果音を作り直す

[tomica_beam_toy/tools/make_sounds.py](tomica_beam_toy/tools/make_sounds.py) が、声・サイレン・エンジン音を作って `tomica_beam_toy/sounds.h` に書き出します。Python と numpy が必要です。uv があれば次のコマンドで動きます。

```
cd tomica_beam_toy
uv run --no-project --with numpy -- python tools/make_sounds.py
```

- [VOICEVOX](https://voicevox.hiroshiba.jp/) を起動しておくと、ずんだもんの声を作り直します。起動していないときは `tools/voice_cache` にある声を使います。
- セリフはスクリプト先頭の `VOICES` で変えられます。
- 試聴用の WAV を `tomica_beam_toy/sounds_preview/` に書き出します。

## 新しい車の信号を調べる

[tomica_beam_ir_capture/tomica_beam_ir_capture.ino](tomica_beam_ir_capture/tomica_beam_ir_capture.ino) を書き込み、シリアルモニタ（115200bps）を開いてトミカビームを当てると、光っている時間と消えている時間がマイクロ秒で出ます。配線は上と同じです。

上の4台の信号の仕様は次の図にまとめています。実測のログは [captures/](captures/) にあります。

![トミカビームの赤外線信号](docs/tomica_beam_protocol.png)

## クレジット

- 音声: VOICEVOX:ずんだもん
- トミカは株式会社タカラトミーの登録商標です。このリポジトリはタカラトミーとは関係のない個人の工作です。
