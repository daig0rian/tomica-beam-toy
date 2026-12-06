/*
  tomica_beam_ir_capture.ino

  トミカビームの赤外線を CHQ1838D（38kHz 受光モジュール）で受けて、
  生タイミングと簡易デコード結果をシリアル（115200bps）に出すスケッチ。
  ライブラリ不要。M5Stack Basic（ボード選択は M5Core）と M5StickC Plus（M5StickCPlus）で受光ピンを自動で選ぶ。
  ほかの ESP32 なら IR_PIN を変えるだけで動く。Arduino Uno/Nano でもビルドできる。

  配線
    CHQ1838D はドーム側から見て左から OUT / GND / VCC の品が多いが、ロット差があるので現物で確認。
    VCC -> 3V3 ピン（5V で給電すると OUT が 5V まで上がり ESP32 に入れられないので不可）
    GND -> GND ピン
    OUT -> G21（M5Stack Basic）/ G26（M5StickC Plus）
    Uno の場合は VCC -> 5V、OUT -> D2。
    余裕があれば VCC に 100Ω 直列 + 10〜47uF を GND へ入れると誤検出が減る。

  使い方
    1. シリアルモニタを 115200bps で開く
    2. トミカビームを 5〜30cm 程度の距離から受光部に向けて 1 回スイッチを入れる
    3. 無信号が 0.3 秒続くか、バッファが埋まったら結果を出力する

  出力
    raw     : +mark / -space の長さ（us）。mark = 受光中（OUT が Low）
    frames  : 10ms 以上の無信号で区切ったフレームごとの解析
              F0 だけ詳しく出す（リーダー、符号化方式の推定、ビット列、T 単位の並び、sendRaw 用配列）
*/

#include <Arduino.h>

#if defined(ARDUINO_M5STACK_CORE)
  const uint8_t  IR_PIN    = 21;    // M5Stack Basic の G21（tomica_beam_toy と同じ配線）
  const uint16_t MAX_EDGES = 1000;
  typedef uint32_t dur_t;
  #define ISR_ATTR IRAM_ATTR
#elif defined(ESP32)
  const uint8_t  IR_PIN    = 26;    // M5StickC Plus 上面ヘッダの G26。他の ESP32 なら空いている入力ピンに変える
  const uint16_t MAX_EDGES = 1000;
  typedef uint32_t dur_t;
  #define ISR_ATTR IRAM_ATTR
#else
  const uint8_t  IR_PIN    = 2;     // Uno / Nano は外部割り込みが使える D2
  const uint16_t MAX_EDGES = 300;
  typedef uint16_t dur_t;           // RAM 節約のため 65535us で頭打ち
  #define ISR_ATTR
#endif

const uint32_t FRAME_GAP_US     = 10000;   // これより長い space をフレームの区切りとみなす
const uint32_t END_US           = 300000;  // これだけ無信号が続いたら 1 回分の取り込みを終える
const uint8_t  MAX_FRAMES_SHOWN = 12;

volatile dur_t    durs[MAX_EDGES];
volatile uint8_t  marks[MAX_EDGES];        // 1 = mark, 0 = space
volatile uint16_t nEdges     = 0;
volatile uint32_t lastEdgeUs = 0;
volatile bool     started    = false;
volatile bool     capturing  = true;

// Arduino は関数の宣言をスケッチ先頭に自動で足すので、関数が使う型は最初の関数より前に置く
struct Stats {
  uint32_t mMin, mMax, sMin, sMax;
  uint16_t nm, ns;
};

// ---------------------------------------------------------------- 割り込み

void ISR_ATTR onEdge() {
  uint32_t now = micros();
  uint32_t d   = now - lastEdgeUs;
  lastEdgeUs   = now;
  if (!capturing) return;

  bool levelNow = digitalRead(IR_PIN);     // 変化した後のレベル
  if (!started) {
    // 十分な無信号のあとに mark が始まったところから記録する（フレームの途中から拾わない）
    if (levelNow == LOW && d > FRAME_GAP_US) started = true;
    return;
  }
  if (nEdges >= MAX_EDGES) return;

  const uint32_t lim = (dur_t)~(dur_t)0;
  if (d > lim) d = lim;
  durs[nEdges]  = (dur_t)d;
  marks[nEdges] = (levelNow == HIGH);      // High に戻った = 直前の区間は mark
  nEdges++;
}

// ---------------------------------------------------------------- 補助

static inline uint32_t D(uint16_t i) { return durs[i]; }
static inline bool     M(uint16_t i) { return marks[i] != 0; }

static bool approx(uint32_t x, uint32_t target, uint8_t pct) {
  uint32_t tol = target * pct / 100;
  return x + tol >= target && x <= target + tol;
}

static void printHex2(uint8_t v) {
  if (v < 0x10) Serial.print('0');
  Serial.print(v, HEX);
}

static uint8_t reverse8(uint8_t v) {
  uint8_t r = 0;
  for (uint8_t i = 0; i < 8; i++) if (v & (1 << i)) r |= 1 << (7 - i);
  return r;
}

static Stats stats(uint16_t from, uint16_t e) {
  Stats st = {0xFFFFFFFFUL, 0, 0xFFFFFFFFUL, 0, 0, 0};
  for (uint16_t i = from; i < e; i++) {
    uint32_t d = D(i);
    if (M(i)) { st.nm++; if (d < st.mMin) st.mMin = d; if (d > st.mMax) st.mMax = d; }
    else      { st.ns++; if (d < st.sMin) st.sMin = d; if (d > st.sMax) st.sMax = d; }
  }
  return st;
}

// ---------------------------------------------------------------- フレーム解析
// [s, e) が 1 フレーム。e は区切りの space を含まない位置

static void analyzeFrame(uint8_t idx, uint16_t s, uint16_t e, bool verbose) {
  Serial.print('F'); Serial.print(idx); Serial.print(F(": "));
  if (e - s < 3) { Serial.println(F("too short")); return; }

  // リーダー判定: 先頭の mark か space が残りの最大値の 1.5 倍を超えていればリーダーとみなす
  Stats r = stats(s + 2, e);
  bool leader = (r.nm > 0 && D(s) * 2 > r.mMax * 3) || (r.ns > 0 && D(s + 1) * 2 > r.sMax * 3);
  uint16_t ds = leader ? s + 2 : s;
  Stats st = leader ? r : stats(s, e);

  if (verbose) {
    Serial.println();
    Serial.print(F("  entries: ")); Serial.println(e - s);
    if (leader) {
      uint32_t lm = D(s), ls = D(s + 1);
      Serial.print(F("  leader : +")); Serial.print(lm); Serial.print(F(" -")); Serial.print(ls);
      if      (approx(lm, 9000, 20) && approx(ls, 4500, 25)) Serial.println(F("  -> NEC like"));
      else if (approx(lm, 9000, 20) && approx(ls, 2250, 25)) Serial.println(F("  -> NEC repeat like"));
      else if (approx(lm, 3400, 30) && approx(ls, 1700, 30)) Serial.println(F("  -> AEHA (kaseikyo) like"));
      else if (approx(lm, 2400, 20))                         Serial.println(F("  -> SONY SIRC like"));
      else                                                   Serial.println(F("  -> unknown / custom"));
    } else {
      Serial.println(F("  leader : none"));
    }
    if (st.nm) { Serial.print(F("  mark   : ")); Serial.print(st.mMin); Serial.print(F(" .. ")); Serial.println(st.mMax); }
    if (st.ns) { Serial.print(F("  space  : ")); Serial.print(st.sMin); Serial.print(F(" .. ")); Serial.println(st.sMax); }
  }

  if (st.ns == 0 && st.nm <= 1) {
    Serial.println(verbose ? F("  no data bits (repeat code?)") : F("no data bits (repeat code?)"));
    return;
  }

  // 符号化方式の推定: 長さが 2 種類あるのが mark か space か
  bool mVar = st.nm >= 2 && st.mMax * 2 > st.mMin * 3;
  bool sVar = st.ns >= 2 && st.sMax * 2 > st.sMin * 3;
  bool pwm;            // true = mark 長で 0/1（SIRC 型）, false = space 長で 0/1（NEC/AEHA 型）
  uint32_t thr;

  if (sVar && !mVar)      { pwm = false; thr = (st.sMin + st.sMax) / 2; }
  else if (mVar && !sVar) { pwm = true;  thr = (st.mMin + st.mMax) / 2; }
  else {
    if (verbose) {
      Serial.println(sVar ? F("  coding : mark and space both vary (Manchester / biphase?)")
                          : F("  coding : all pulses same length"));
    } else {
      Serial.println(sVar ? F("both vary") : F("uniform"));
    }
    if (!verbose) return;
    pwm = false;
    thr = sVar ? (st.sMin + st.sMax) / 2 : 0xFFFFFFFFUL;
  }

  if (verbose && (sVar != mVar)) {
    Serial.print(F("  coding : "));
    Serial.print(pwm ? F("pulse-width (bit in mark), thr=") : F("pulse-distance (bit in space), thr="));
    Serial.print(thr); Serial.println(F("us"));
  }

  // ビット取り出し（取り出した順に LSB から詰める）
  uint8_t  bits[16];
  uint16_t nb = 0;
  memset(bits, 0, sizeof(bits));
  for (uint16_t i = ds; i < e; i++) {
    if (pwm != M(i)) continue;
    if (nb >= 128) break;
    if (D(i) > thr) bits[nb >> 3] |= 1 << (nb & 7);
    nb++;
  }
  uint8_t nbytes = (nb + 7) / 8;

  if (verbose && (sVar != mVar)) {
    Serial.print(F("  bits(")); Serial.print(nb); Serial.print(F("): "));
    for (uint16_t k = 0; k < nb; k++) {
      Serial.print((bits[k >> 3] >> (k & 7)) & 1);
      if ((k & 7) == 7) Serial.print(' ');
    }
    Serial.println();
    Serial.print(F("  LSB-first: "));
    for (uint8_t b = 0; b < nbytes; b++) { printHex2(bits[b]); Serial.print(' '); }
    Serial.println();
    Serial.print(F("  MSB-first: "));
    for (uint8_t b = 0; b < nbytes; b++) { printHex2(reverse8(bits[b])); Serial.print(' '); }
    Serial.println();
    if (nb % 8) { Serial.print(F("  (last byte has ")); Serial.print(nb % 8); Serial.println(F(" bits)")); }

    if (nb == 32) {
      Serial.print(F("  NEC view : addr=")); printHex2(bits[0]); printHex2(bits[1]);
      Serial.print(F(" cmd=")); printHex2(bits[2]);
      Serial.println((uint8_t)(bits[2] ^ bits[3]) == 0xFF ? F(" (cmd check OK)") : F(" (cmd check NG)"));
    }
  }

  if (verbose) {
    // 最小 mark を T とした並び（独自フォーマットを手で読むとき用）
    uint32_t T = st.mMin;
    if (T > 0 && T != 0xFFFFFFFFUL) {
      Serial.print(F("  in T (T~")); Serial.print(T); Serial.print(F("us): "));
      for (uint16_t i = s; i < e; i++) { Serial.print((D(i) + T / 2) / T); Serial.print(' '); }
      Serial.println();
    }

    // 再送テスト用（IRremote / IRremoteESP8266 の sendRaw にそのまま渡せる）
    Serial.print(F("  uint16_t raw[] = {"));
    for (uint16_t i = s; i < e; i++) {
      uint32_t v = D(i);
      Serial.print(v > 65535 ? 65535 : v);
      if (i + 1 < e) Serial.print(',');
    }
    Serial.println(F("};"));
  } else {
    Serial.print(nb); Serial.print(F(" bits, LSB-first: "));
    for (uint8_t b = 0; b < nbytes; b++) { printHex2(bits[b]); Serial.print(' '); }
    Serial.println();
  }
}

// ---------------------------------------------------------------- 出力

static void dump(uint16_t n, bool full) {
  Serial.println();
  Serial.print(F("=== capture: ")); Serial.print(n); Serial.print(F(" entries"));
  if (full) Serial.print(F(" (buffer full: maybe continuous transmission)"));
  Serial.println(F(" ==="));
  if (n < 2) return;

  Serial.println(F("-- raw (+mark / -space, us) --"));
  for (uint16_t i = 0; i < n; i++) {
    Serial.print(M(i) ? '+' : '-');
    Serial.print(D(i));
    Serial.print(' ');
    if (!M(i) && D(i) > FRAME_GAP_US) Serial.println();
  }
  Serial.println();

  Serial.println(F("-- frames --"));
  uint16_t s = 0;
  uint8_t  f = 0;
  for (uint16_t i = 0; i <= n; i++) {
    bool endHere = (i == n) || (!M(i) && D(i) > FRAME_GAP_US);
    if (!endHere) continue;
    if (i > s) {
      if (f < MAX_FRAMES_SHOWN) analyzeFrame(f, s, i, f == 0);
      f++;
    }
    s = i + 1;
  }
  Serial.print(F("frames: ")); Serial.println(f);
}

// ---------------------------------------------------------------- メイン

void setup() {
  Serial.begin(115200);
  delay(500);
  pinMode(IR_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(IR_PIN), onEdge, CHANGE);
  Serial.println(F("Tomica Beam IR capture ready. Point the beam at the receiver."));
}

void loop() {
  noInterrupts();
  bool     st   = started;
  uint16_t n    = nEdges;
  uint32_t last = lastEdgeUs;
  interrupts();

  if (!st) return;
  bool full = n >= MAX_EDGES;
  if (!full && (uint32_t)(micros() - last) < END_US) return;

  capturing = false;
  dump(n, full);

  noInterrupts();
  nEdges    = 0;
  started   = false;
  capturing = true;
  interrupts();
}
