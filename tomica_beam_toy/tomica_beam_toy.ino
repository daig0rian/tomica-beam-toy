/*
  tomica_beam_toy.ino

  トミカビームを M5Stack Basic に当てると、チームに合わせて声・効果音・画面が動くおもちゃ。
  本体のボタンでモードを切り替える。A: 出動モード、B: モンスター退治モード（最後に選んだモードを覚えておく）

  出動モード
    レスキューチーム（パトカー・消防車）            : 「レスキューチーム出動！」のあと、押している間サイレン。
                                                     画面は赤色灯、背景は白と赤の点滅
    スポーツカーチーム（茶色GT-R・セーフティーカー）: 「スポーツカーチーム出動！」のあと、押している間エンジン音。
                                                     画面はタイヤ、背景は白と青の点滅
  離すと止まる。声は押すたびに言う。
  待っている間は、白い画面に2つの目が出て、黒目が左右にきょろきょろ動く。

  モンスター退治モード（monster_game.h）
    ビームを当てると始まる。モンスターと仲間（犬・猫・人）が1体ずつ出てくる。
    モンスターはビームを何発か当てるとやっつけられて★が1つ増える。仲間には当てずに待つと★が増える。
    ★が5つたまるとボスが出る。

  配線   : CHQ1838D の VCC -> 3V3、GND -> GND、OUT -> G21（M5StickC Plus は G26）
           M5Stack Basic は画面の上のソケットに G21・GND・3V3 が並んでいるので、足を切って直接差せる
           VCC は 3V3 から取る（赤い Grove ポートは 5V なので不可）。
           G21 は本体内の I2C（電源管理チップ）と共用。このスケッチは I2C を使わないので問題ない
  音     : 本体のスピーカー（M5StickC Plus はブザーなので小さい）
  ボード : M5Core（esp32:esp32:m5stack_core）または M5StickCPlus。ライブラリ: M5Unified
           受光ピンと画面の大きさはボードに合わせて切り替わる
  音声   : VOICEVOX:ずんだもん。音のデータ sounds.h は tools/make_sounds.py で作る
  信号の形は ../docs/tomica_beam_protocol.png を参照
*/

#include <M5Unified.h>
#include <Preferences.h>
#include "sounds.h"

const uint8_t VOLUME = 255;               // 音量（0〜255）

// Arduino は関数の宣言をスケッチ先頭に自動で足すので、関数が使う型は最初の関数より前に置く
enum Frame : uint8_t { F_NONE, F_RESCUE_PRESS, F_RESCUE_RELEASE, F_SPORTS_PRESS, F_SPORTS_RELEASE };
enum Team  : uint8_t { NO_TEAM, RESCUE, SPORTS };
enum Mode  : uint8_t { IDLE, VOICE, EFFECT };          // 出動モードの音の状態
enum ToyMode : uint8_t { MODE_DISPATCH, MODE_MONSTER };  // おもちゃのモード

ToyMode toyMode = MODE_DISPATCH;

// ---------------------------------------------------------------- 受信

#if defined(ARDUINO_M5STACK_STICKC_PLUS)
const uint8_t  IR_PIN        = 26;        // M5StickC Plus: 上面ヘッダの G26
#else
const uint8_t  IR_PIN        = 21;        // M5Stack Basic: G21
#endif
const uint32_t T_US          = 590;       // 1マスの長さ。車によって 580〜604us
const uint32_t RESYNC_GAP_US = 2900;      // これより長く消えたあとなら、次の光から1回分を読み始める

const uint8_t RING = 64;
volatile uint32_t ringDur[RING];
volatile uint8_t  ringMark[RING];
volatile uint8_t  ringHead = 0, ringTail = 0;
volatile uint32_t lastEdgeUs = 0;

void IRAM_ATTR onEdge() {
  uint32_t now = micros();
  uint32_t d   = now - lastEdgeUs;
  lastEdgeUs   = now;
  uint8_t h = ringHead, n = (h + 1) % RING;
  if (n == ringTail) return;
  ringDur[h]  = d;
  ringMark[h] = digitalRead(IR_PIN) == HIGH;   // High に戻った = 直前の区間は光っていた
  ringHead    = n;
}

// 光る・消えるの長さをマス数にして並べ、8マスたまったら形を判定する
struct Decoder {
  bool    armed   = false;
  bool    inFrame = false;
  uint8_t runs[8];
  uint8_t n = 0, total = 0;

  Frame feed(uint32_t dur, bool mark) {
    if (!inFrame) {
      if (!mark) { if (dur >= RESYNC_GAP_US) armed = true; return F_NONE; }
      if (!armed) return F_NONE;
      armed = false; inFrame = true; n = 0; total = 0;
    }
    uint32_t u = (dur + T_US / 2) / T_US;
    if (u == 0 || u > 4 || total + u > 8) {
      inFrame = false;
      armed   = !mark && dur >= RESYNC_GAP_US;
      return F_NONE;
    }
    runs[n++] = u;
    total += u;
    if (total < 8) return F_NONE;
    inFrame = false;
    if (!mark) return F_NONE;
    armed = true;                           // 1回分のすぐあとの消灯は、長さによらず区切りとみなす

    uint32_t v = 0;
    for (uint8_t i = 0; i < n; i++) v = (v << 4) | runs[i];
    switch (v) {
      case 0x341:     return F_RESCUE_PRESS;    // 光3・消4・光1
      case 0x242:     return F_RESCUE_RELEASE;  // 光2・消4・光2
      case 0x1112111: return F_SPORTS_PRESS;    // 光1・消1・光1・消2・光1・消1・光1
      case 0x143:     return F_SPORTS_RELEASE;  // 光1・消4・光3
    }
    return F_NONE;
  }
};

Decoder decoder;

// ---------------------------------------------------------------- 音

const uint8_t  CH_VOICE        = 0;
const uint8_t  CH_FX           = 1;
const uint8_t  CH_HIT          = 2;       // モンスター退治でビームが当たった音
const uint32_t HOLD_TIMEOUT_MS = 300;     // 押している間の信号がこれだけ来なければ、離したとみなす
const uint32_t RESUME_MS       = 1000;    // 信号が途切れて止めたあと、これ以内に戻れば声を飛ばして効果音から再開する

Team     team         = NO_TEAM;
Mode     mode         = IDLE;
bool     held         = false;
uint32_t lastPressMs  = 0;
uint32_t voiceStartMs = 0;
Team     lostTeam     = NO_TEAM;
uint32_t lostMs       = 0;

static const char* teamName(Team t) { return t == RESCUE ? "rescue" : "sports"; }

void startVoice(Team t, uint32_t now) {
  M5.Speaker.stop();
  if (t == RESCUE) M5.Speaker.playRaw(snd_voice_rescue, sizeof(snd_voice_rescue), SND_RATE, false, 1, CH_VOICE, true);
  else             M5.Speaker.playRaw(snd_voice_sports, sizeof(snd_voice_sports), SND_RATE, false, 1, CH_VOICE, true);
  mode = VOICE;
  voiceStartMs = now;
  Serial.printf("%s: voice\n", teamName(t));
}

void startEffect(Team t) {
  if (t == RESCUE) {
    M5.Speaker.playRaw(snd_siren_loop, sizeof(snd_siren_loop), SND_RATE, false, UINT32_MAX, CH_FX, true);
  } else {
    M5.Speaker.playRaw(snd_engine_intro, sizeof(snd_engine_intro), SND_RATE, false, 1, CH_FX, true);
    M5.Speaker.playRaw(snd_engine_loop, sizeof(snd_engine_loop), SND_RATE, false, UINT32_MAX, CH_FX, false);
  }
  mode = EFFECT;
  Serial.printf("%s: effect\n", teamName(t));
}

void stopAll(const char* why) {
  M5.Speaker.stop();
  mode = IDLE;
  Serial.printf("stop (%s)\n", why);
}

void onPress(Team t, uint32_t now) {
  lastPressMs = now;
  if (mode != IDLE && t == team) { held = true; lostTeam = NO_TEAM; return; }
  bool resume = mode == IDLE && t == lostTeam && now - lostMs < RESUME_MS;
  team = t;
  held = true;
  lostTeam = NO_TEAM;
  if (resume) { M5.Speaker.stop(); startEffect(t); }
  else        startVoice(t, now);
}

void onRelease(Team t) {
  if (t != team) return;
  held = false;
  lostTeam = NO_TEAM;
  if (mode == EFFECT) stopAll("release");
}

void updateSound(uint32_t now) {
  if (held && now - lastPressMs > HOLD_TIMEOUT_MS) {      // 離した信号を受け損ねた、またはビームが外れた
    held = false;
    lostTeam = team;
    lostMs = now;
    if (mode == EFFECT) stopAll("lost");
  }
  if (mode == VOICE && now - voiceStartMs > 100 && M5.Speaker.isPlaying(CH_VOICE) == 0) {
    if (held) startEffect(team);
    else      stopAll("voice end");
  }
}

// ---------------------------------------------------------------- 画面

int   W = 240, H = 135;                   // setup で実際の画面の大きさにする
// 絵は 240×135 の座標で描き、画面に合わせて拡大して真ん中に置く
float S = 1, OX = 0, OY = 0;
static inline int sx(float x) { return (int)lroundf(OX + x * S); }
static inline int sy(float y) { return (int)lroundf(OY + y * S); }
static inline int sr(float r) { return (int)lroundf(r * S); }

const uint32_t BLINK_MS = 250;            // 背景の点滅（白と色を 0.25 秒ずつ）
const uint32_t FRAME_MS = 33;

M5Canvas canvas(&M5.Display);

void drawRescue(bool white, uint32_t now) {
  canvas.fillScreen(white ? TFT_WHITE : TFT_RED);
  const float cx = 120, cy = 100, r = 50;
  // 回る光
  uint16_t rayColor = white ? TFT_RED : TFT_WHITE;
  float a0 = (now % 900) / 900.0f * 2 * PI;
  for (int i = 0; i < 3; i++) {
    float a = a0 + i * 2 * PI / 3;
    if (sinf(a) > 0.1f) continue;         // 下向きの光は台座に隠れるので描かない
    float w = 0.16f, len = 300;
    canvas.fillTriangle(sx(cx), sy(cy - r / 2),
                        sx(cx + cosf(a - w) * len), sy(cy - r / 2 + sinf(a - w) * len),
                        sx(cx + cosf(a + w) * len), sy(cy - r / 2 + sinf(a + w) * len), rayColor);
  }
  // 赤色灯のドーム
  canvas.fillCircle(sx(cx), sy(cy), sr(r + 4), TFT_BLACK);
  canvas.fillCircle(sx(cx), sy(cy), sr(r), TFT_RED);
  canvas.fillCircle(sx(cx), sy(cy), sr(r - 14), 0xFA28);
  canvas.fillEllipse(sx(cx - 20), sy(cy - 30), sr(7), sr(13), TFT_WHITE);
  // 台座（画面の下まで）
  canvas.fillRoundRect(sx(cx - r - 18), sy(cy - 4), sr(2 * r + 36), H, sr(8), TFT_BLACK);
  canvas.fillRoundRect(sx(cx - r - 14), sy(cy), sr(2 * r + 28), H, sr(6), 0x5AEB);
}

void drawTire(bool white, uint32_t now) {
  canvas.fillScreen(white ? TFT_WHITE : TFT_BLUE);
  const float cx = 120, cy = 67.5f;
  float rot = now * 0.0131f;              // 約 0.75 度 / ms
  canvas.fillCircle(sx(cx), sy(cy), sr(64), TFT_BLACK);
  canvas.fillCircle(sx(cx), sy(cy), sr(61), 0x2104);  // タイヤ
  for (int i = 0; i < 18; i++) {          // トレッド
    float a = rot + i * 2 * PI / 18;
    canvas.drawWideLine(sx(cx + cosf(a) * 52), sy(cy + sinf(a) * 52),
                        sx(cx + cosf(a) * 60), sy(cy + sinf(a) * 60), 2.5f * S, 0x4A69);
  }
  canvas.fillCircle(sx(cx), sy(cy), sr(42), 0xC618);  // ホイールの縁
  canvas.fillCircle(sx(cx), sy(cy), sr(37), 0x2945);  // スポークのすき間
  for (int i = 0; i < 5; i++) {           // スポーク
    float a = rot + i * 2 * PI / 5;
    canvas.drawWideLine(sx(cx), sy(cy), sx(cx + cosf(a) * 38), sy(cy + sinf(a) * 38), 4.5f * S, 0xC618);
  }
  canvas.fillCircle(sx(cx), sy(cy), sr(12), 0xC618);
  canvas.fillCircle(sx(cx), sy(cy), sr(5), 0x4208);
}

// 色を RGB565 で作る。M5Stack Basic は 8 ビット（RGB332）で描くので、色は粗くなる
// （関数にしないのは、Arduino が自動で足す関数の宣言と constexpr が食い違わないようにするため）
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

// 5つの角の星
void fillStar(float cx, float cy, float r, uint16_t color) {
  float px[10], py[10];
  for (int i = 0; i < 10; i++) {
    float a  = -PI / 2 + i * PI / 5;
    float rr = (i % 2 == 0) ? r : r * 0.45f;
    px[i] = cx + cosf(a) * rr;
    py[i] = cy + sinf(a) * rr;
  }
  for (int i = 0; i < 10; i++) {
    int j = (i + 1) % 10;
    canvas.fillTriangle(sx(cx), sy(cy), sx(px[i]), sy(py[i]), sx(px[j]), sy(py[j]), color);
  }
}

// 待っている間の目。黒目が左右にきょろきょろ動く
const int EYE_X[2]   = {72, 168};
const int EYE_R      = 46;                // 外側の黒い円
const int EYE_WHITE  = 40;                // 白目
const int PUPIL_R    = 15;                // 黒目
const int PUPIL_MAX  = EYE_WHITE - PUPIL_R - 3;

float    pupilX     = 0;
float    pupilGoal  = 0;
uint32_t nextGlance = 0;

// 戻り値: 描き直しが要るか
bool updateEyes(uint32_t now) {
  if (now >= nextGlance) {
    long r = random(10);
    float goal = r < 4 ? -PUPIL_MAX : (r < 8 ? PUPIL_MAX : 0);
    if (goal != 0 && goal == pupilGoal) goal = -goal;
    pupilGoal  = goal;
    nextGlance = now + random(500, 1600);
  }
  float before = pupilX;
  pupilX += (pupilGoal - pupilX) * 0.35f;
  if (fabsf(pupilGoal - pupilX) < 0.5f) pupilX = pupilGoal;
  return (int)before != (int)pupilX;
}

void drawEyes() {
  canvas.fillScreen(TFT_WHITE);
  for (int i = 0; i < 2; i++) {
    canvas.fillCircle(sx(EYE_X[i]), sy(67.5f), sr(EYE_R), TFT_BLACK);
    canvas.fillCircle(sx(EYE_X[i]), sy(67.5f), sr(EYE_WHITE), TFT_WHITE);
    canvas.fillCircle(sx(EYE_X[i] + pupilX), sy(67.5f), sr(PUPIL_R), TFT_BLACK);
  }
  if (toyMode == MODE_MONSTER) {          // モンスター退治モードの目印に、右上に小さな星を出す
    fillStar(226, 12, 10, RGB565(240, 150, 0));
    fillStar(226, 12, 7, RGB565(255, 230, 0));
  }
}

// 待っている画面。force が true なら目が動いていなくても描き直す
void showIdle(uint32_t now, bool force) {
  bool moved = updateEyes(now);
  if (moved || force) { drawEyes(); canvas.pushSprite(0, 0); }
}

void updateScreen(uint32_t now) {
  static uint32_t lastDraw = 0;
  static bool     idleShown = false;
  if (now - lastDraw < FRAME_MS) return;
  lastDraw = now;
  if (mode == IDLE) {
    showIdle(now, !idleShown);
    idleShown = true;
    return;
  }
  idleShown = false;
  bool white = (now / BLINK_MS) % 2 == 0;
  if (team == RESCUE) drawRescue(white, now);
  else                drawTire(white, now);
  canvas.pushSprite(0, 0);
}

// ---------------------------------------------------------------- モンスター退治モード

#include "monster_game.h"

// ---------------------------------------------------------------- モードの切り替え

Preferences prefs;

void setToyMode(ToyMode m) {
  M5.Speaker.stop();
  mode     = IDLE;                        // 出動モードの状態を戻す
  held     = false;
  lostTeam = NO_TEAM;
  gameReset();
  if (m != toyMode) prefs.putUChar("mode", m);
  toyMode = m;
  if (m == MODE_DISPATCH) M5.Speaker.playRaw(snd_voice_mode_dispatch, sizeof(snd_voice_mode_dispatch), SND_RATE, false, 1, CH_VOICE, true);
  else                    M5.Speaker.playRaw(snd_voice_mode_monster, sizeof(snd_voice_mode_monster), SND_RATE, false, 1, CH_VOICE, true);
  showIdle(millis(), true);
  Serial.printf("mode: %s\n", m == MODE_DISPATCH ? "dispatch" : "monster");
}

// ---------------------------------------------------------------- メイン

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);
  M5.Speaker.setVolume(VOLUME);
  if (M5.Display.width() < M5.Display.height()) {   // 機種ごとの標準の向きが縦長なら横にする（M5StickC Plus）
    M5.Display.setRotation(M5.Display.getRotation() ^ 1);
  }
  W  = M5.Display.width();
  H  = M5.Display.height();
  S  = fminf(W / 240.0f, H / 135.0f);
  OX = (W - 240 * S) / 2;
  OY = (H - 135 * S) / 2;
  M5.Display.fillScreen(TFT_WHITE);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(W, H)) {       // 全画面 16 ビットのメモリが取れない機種（M5Stack Basic など）は 8 ビットで描く
    canvas.setColorDepth(8);
    canvas.createSprite(W, H);
  }
  Serial.printf("screen %dx%d, %d bit\n", W, H, canvas.getColorDepth());

  prefs.begin("tomica_toy", false);
  toyMode = prefs.getUChar("mode", MODE_DISPATCH) == MODE_MONSTER ? MODE_MONSTER : MODE_DISPATCH;
  Serial.printf("mode: %s\n", toyMode == MODE_DISPATCH ? "dispatch" : "monster");

  pinMode(IR_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(IR_PIN), onEdge, CHANGE);
  Serial.println("tomica_beam_toy ready");
}

void loop() {
  M5.update();
  if (M5.BtnA.wasPressed()) setToyMode(MODE_DISPATCH);
  if (M5.BtnB.wasPressed()) setToyMode(MODE_MONSTER);
  uint32_t now = millis();
  bool dispatch = toyMode == MODE_DISPATCH;

  while (ringTail != ringHead) {
    uint8_t t = ringTail;
    Frame f = decoder.feed(ringDur[t], ringMark[t]);
    ringTail = (t + 1) % RING;
    switch (f) {
      case F_RESCUE_PRESS:   dispatch ? onPress(RESCUE, now) : gamePress(RESCUE, now); break;
      case F_SPORTS_PRESS:   dispatch ? onPress(SPORTS, now) : gamePress(SPORTS, now); break;
      case F_RESCUE_RELEASE: dispatch ? onRelease(RESCUE)    : gameRelease(RESCUE);    break;
      case F_SPORTS_RELEASE: dispatch ? onRelease(SPORTS)    : gameRelease(SPORTS);    break;
      default: break;
    }
  }

  if (dispatch) {
    updateSound(now);
    updateScreen(now);
  } else {
    gameUpdate(now);
  }
}
