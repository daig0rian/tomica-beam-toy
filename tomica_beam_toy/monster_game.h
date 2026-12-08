/*
  monster_game.h  モンスター退治モード

  tomica_beam_toy.ino の途中で読み込む。受信・音のチャンネル・画面の座標（sx・sy・sr）・canvas はそちらのものを使う。

  流れ
    待っている画面（目）でビームを当てると始まる。
    キャラクターが1体ずつ右から歩いてくる。
      モンスター : ビームを当てるたびに体力が減る。0 になるとやっつけて★が1つ増える
      仲間       : 犬・猫・人。当てると「いて！」と言って、ばんそうこうを貼った困った顔になる。
                   当てずに待つと手を振って帰り、★が1つ増える
    ★が STARS_FOR_BOSS 個たまるとボスが出る。やっつけると花火が上がって★が 0 に戻る。
    GAME_IDLE_MS のあいだビームが来なければ、待っている画面に戻る。

  1発の数え方
    離したあとに押した信号が来たら 1 発。押しっぱなしのときは HOLD_HIT_MS ごとに 1 発。
*/
#pragma once

// ---------------------------------------------------------------- 遊びの調整

const uint8_t  SLIME_HP        = 3;       // 小さいモンスター（緑）
const uint8_t  CYCLOPS_HP      = 4;       // 中くらいのモンスター（紫・1つ目）
const uint8_t  OGRE_HP         = 5;       // 大きいモンスター（赤）
const uint8_t  BOSS_HP         = 12;
const uint8_t  FRIEND_PERCENT  = 30;      // 仲間が出る割合（%）。仲間は2回続けては出ない
const uint8_t  STARS_FOR_BOSS  = 5;
const uint32_t HOLD_HIT_MS     = 500;     // 押しっぱなしのときに 1 発当たる間隔
const uint32_t FRIEND_WAIT_MS  = 4500;    // 仲間が立ち止まっている時間
const uint32_t GAME_IDLE_MS    = 30000;   // これだけビームが来なければ、待っている画面に戻る

// 演出の長さ
const uint32_t ENTER_MS    = 1200;        // 歩いてくる
const uint32_t BLAST_MS    = 900;         // 爆発
const uint32_t STAR_FLY_MS = 600;         // ★が右上に飛んでいく
const uint32_t LEAVE_MS    = 1600;        // 仲間が帰る
const uint32_t GAP_MS      = 700;         // 次のキャラクターが出るまで
const uint32_t FINALE_MS   = 4500;        // ボスのあとの花火
const uint32_t BEAM_MS     = 160;         // ビームが見えている時間
const uint32_t SHAKE_MS    = 250;         // 当たったときに揺れる時間
const uint32_t FLASH_MS    = 90;          // 当たったときに白く光る時間
const uint32_t SAD_MS      = 1500;        // 仲間が当てられたあと困った顔をしている時間

const float GROUND_Y = 122;               // キャラクターの足元
const float CENTER_X = 120;

// ---------------------------------------------------------------- 状態

enum Kind   : uint8_t { K_SLIME, K_CYCLOPS, K_OGRE, K_BOSS, K_DOG, K_CAT, K_PERSON };
enum GState : uint8_t { G_IDLE, G_ENTER, G_WAIT, G_DEFEAT, G_LEAVE, G_GAP, G_FINALE };

static inline bool isFriend(Kind k) { return k >= K_DOG; }

struct Game {
  GState   st = G_IDLE;
  uint32_t stMs = 0;                      // 今の状態になった時刻
  Kind     kind = K_SLIME;
  uint8_t  hp = 0, maxHp = 1;
  uint8_t  stars = 0;
  uint8_t  shown = 0;                     // 始めてから出たキャラクターの数
  Kind     lastMonster = K_SLIME, lastFriend = K_DOG;
  bool     friendHit = false;             // この仲間にビームを当てたか
  bool     starComing = false;            // ★が飛んでいく途中か

  // ビーム
  bool     held = false;
  Team     heldTeam = NO_TEAM;
  uint32_t lastPressMs = 0, nextHoldHitMs = 0;
  uint32_t lastInputMs = 0;
  Team     hitTeam = RESCUE;
  uint32_t hitMs = 0;                     // 最後に当たった時刻（0 は当たっていない）
};

Game game;

void playOn(uint8_t ch, const int8_t* data, size_t len) {
  M5.Speaker.playRaw(data, len, SND_RATE, false, 1, ch, true);
}
#define PLAY(ch, snd) playOn(ch, snd, sizeof(snd))

void setState(GState s, uint32_t now) {
  game.st   = s;
  game.stMs = now;
}

uint8_t hpOf(Kind k) {
  switch (k) {
    case K_SLIME:   return SLIME_HP;
    case K_CYCLOPS: return CYCLOPS_HP;
    case K_OGRE:    return OGRE_HP;
    case K_BOSS:    return BOSS_HP;
    default:        return 1;
  }
}

// 次のキャラクターを決めて、歩いてこさせる
void spawnNext(uint32_t now) {
  Kind k;
  bool lastWasFriend = game.shown > 0 && isFriend(game.kind);
  if (game.stars >= STARS_FOR_BOSS) {
    k = K_BOSS;
  } else if (game.shown > 0 && !lastWasFriend && (uint8_t)random(100) < FRIEND_PERCENT) {
    do { k = (Kind)(K_DOG + random(3)); } while (k == game.lastFriend);
    game.lastFriend = k;
  } else {
    do { k = (Kind)(K_SLIME + random(3)); } while (k == game.lastMonster);
    game.lastMonster = k;
  }
  game.kind = k;
  game.hp = game.maxHp = hpOf(k);
  game.friendHit = false;
  game.starComing = false;
  game.hitMs = 0;
  game.shown++;
  setState(G_ENTER, now);
  switch (k) {
    case K_BOSS:   PLAY(CH_VOICE, snd_voice_boss);    break;
    case K_DOG:    PLAY(CH_VOICE, snd_voice_dog);     break;
    case K_CAT:    PLAY(CH_VOICE, snd_voice_cat);     break;
    case K_PERSON: PLAY(CH_VOICE, snd_voice_person);  break;
    default:       PLAY(CH_VOICE, snd_voice_monster); break;
  }
  Serial.printf("game: spawn %d (hp %d, stars %d)\n", k, game.hp, game.stars);
}

void gameReset() {
  game = Game();
}

void startGame(uint32_t now) {
  M5.Speaker.stop();
  game.stars = 0;
  game.shown = 0;
  game.lastInputMs = now;
  spawnNext(now);
}

// ビームが 1 発当たった
void gameHit(Team t, uint32_t now) {
  game.lastInputMs = now;
  if (game.st == G_IDLE) { startGame(now); return; }
  if (game.st != G_ENTER && game.st != G_WAIT) return;
  if (game.st == G_ENTER && now - game.stMs < ENTER_MS / 3) return;   // まだ画面の外
  game.hitTeam = t;
  game.hitMs   = now;
  if (isFriend(game.kind)) {
    PLAY(CH_VOICE, snd_voice_friend_hit);   // 出てきたときのセリフの途中でも、当たったことがわかるように言う
    game.friendHit = true;
    Serial.println("game: friend hit");
    return;
  }
  if (t == RESCUE) PLAY(CH_HIT, snd_hit_water);
  else             PLAY(CH_HIT, snd_hit_zap);
  if (game.hp > 0) game.hp--;
  Serial.printf("game: hit (hp %d)\n", game.hp);
  if (game.hp == 0) {
    setState(G_DEFEAT, now);
    PLAY(CH_FX, snd_explode);
    if (game.kind == K_BOSS) PLAY(CH_VOICE, snd_voice_boss_defeat);
    else                  PLAY(CH_VOICE, snd_voice_defeat);
  }
}

void gamePress(Team t, uint32_t now) {
  bool fresh = !game.held || t != game.heldTeam || now - game.lastPressMs > HOLD_TIMEOUT_MS;
  game.lastPressMs = now;
  if (fresh) {
    game.held = true;
    game.heldTeam = t;
    game.nextHoldHitMs = now + HOLD_HIT_MS;
    gameHit(t, now);
  } else if ((int32_t)(now - game.nextHoldHitMs) >= 0) {
    game.nextHoldHitMs = now + HOLD_HIT_MS;
    gameHit(t, now);
  }
}

void gameRelease(Team t) {
  if (t == game.heldTeam) game.held = false;
}

// ---------------------------------------------------------------- 絵の部品

// 線（座標は 240×135、太さは半径）
void dLine(float x0, float y0, float x1, float y1, float r, uint16_t c) {
  canvas.drawWideLine(sx(x0), sy(y0), sx(x1), sy(y1), r * S, c);
}
void dCircle(float x, float y, float r, uint16_t c) { canvas.fillCircle(sx(x), sy(y), sr(r), c); }
void dEllipse(float x, float y, float rx, float ry, uint16_t c) { canvas.fillEllipse(sx(x), sy(y), sr(rx), sr(ry), c); }
void dTri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
  canvas.fillTriangle(sx(x0), sy(y0), sx(x1), sy(y1), sx(x2), sy(y2), c);
}
void dRRect(float x, float y, float w, float h, float r, uint16_t c) {
  canvas.fillRoundRect(sx(x), sy(y), sr(w), sr(h), sr(r), c);
}
// 弧。角度は度で、0 が右、時計回り（90 が真下）
void dArc(float x, float y, float r0, float r1, float a0, float a1, uint16_t c) {
  canvas.fillArc(sx(x), sy(y), sr(r0), sr(r1), a0, a1, c);
}
// にっこりした口
void dSmile(float x, float y, float r, float w, uint16_t c) { dArc(x, y, r, r - w, 25, 155, c); }
// 目を細めた笑い目（へ の字を逆さにした形）
void dHappyEye(float x, float y, float r, float w, uint16_t c) { dArc(x, y, r, r - w, 205, 335, c); }
void dHeart(float x, float y, float r, uint16_t c) {
  dCircle(x - r * 0.5f, y - r * 0.2f, r * 0.55f, c);
  dCircle(x + r * 0.5f, y - r * 0.2f, r * 0.55f, c);
  dTri(x - r * 1.02f, y, x + r * 1.02f, y, x, y + r * 1.1f, c);
}

const uint16_t C_BLACK = TFT_BLACK;
const uint16_t C_WHITE = TFT_WHITE;
const uint16_t C_PINK  = RGB565(255, 120, 160);

// 困った顔の部品
// への字の口
void dFrown(float x, float y, float r, float w, uint16_t c) { dArc(x, y, r, r - w, 205, 335, c); }
// 困った眉（ハの字。内側が上がる）。(x, y) は眉間、gap は眉間から眉の内側まで
void dSadBrows(float x, float y, float gap, float len, float w, uint16_t c) {
  dLine(x - gap - len, y, x - gap, y - len * 0.5f, w, c);
  dLine(x + gap + len, y, x + gap, y - len * 0.5f, w, c);
}
// 涙。(x, y) は下の丸いところの真ん中
void dTear(float x, float y, float r) {
  dTri(x - r * 0.95f, y - r * 0.3f, x + r * 0.95f, y - r * 0.3f, x, y - r * 2.4f, RGB565(60, 160, 255));
  dCircle(x, y, r, RGB565(60, 160, 255));
  dCircle(x - r * 0.3f, y - r * 0.2f, r * 0.35f, C_WHITE);
}
// ばんそうこう 1 枚。(x, y) は真ん中、a は傾き（ラジアン）
void dBandage(float x, float y, float len, float w, float a, float k) {
  float dx = cosf(a) * len / 2, dy = sinf(a) * len / 2;
  dLine(x - dx, y - dy, x + dx, y + dy, w / 2 + 0.8f * k, RGB565(170, 100, 40));   // ふち
  dLine(x - dx, y - dy, x + dx, y + dy, w / 2, RGB565(255, 200, 140));
  dLine(x - dx * 0.25f, y - dy * 0.25f, x + dx * 0.25f, y + dy * 0.25f, w * 0.32f, C_WHITE);   // ガーゼ
  for (int s = -1; s <= 1; s += 2)                               // 小さな穴
    for (int i = 0; i < 2; i++) {
      float f = s * (0.55f + i * 0.2f);
      dCircle(x + dx * f, y + dy * f, 0.7f * k, RGB565(200, 130, 70));
    }
}
// ばんそうこうを × に 2 枚貼る。(x, y) から上下に 9k、左右に 11k ほど広がるので、眉にかからない高さに置く
void dBandageCross(float x, float y, float k) {
  dBandage(x, y, 17 * k, 6 * k, 0.6f, k);
  dBandage(x, y, 17 * k, 6 * k, -0.6f, k);
}

// ---------------------------------------------------------------- モンスター
// (x, gy) は足元の真ん中、k は大きさ。flash のときは体を白くする。怒った目・牙・角でモンスターだとわかるようにする

// 怒った眉（ハの字の逆）
void angryBrows(float x, float y, float gap, float len, float k) {
  dLine(x - gap - len, y - len * 0.45f, x - gap, y, 3 * k, C_BLACK);
  dLine(x + gap + len, y - len * 0.45f, x + gap, y, 3 * k, C_BLACK);
}

void fang(float x, float y, float w, float h, bool down) {
  dTri(x - w / 2, y, x + w / 2, y, x, down ? y + h : y - h, C_WHITE);
}

void drawSlime(float x, float gy, float k, uint32_t now, bool flash) {
  uint16_t body = flash ? C_WHITE : RGB565(60, 200, 60);
  float sq = sinf(now * 0.008f) * 0.06f;  // ぷるぷる
  float rx = 44 * k * (1 + sq), ry = 36 * k * (1 - sq);
  dEllipse(x, gy - ry + 2 * k, rx + 3 * k, ry + 3 * k, RGB565(0, 90, 0));
  dRRect(x - rx - 3 * k, gy - ry, 2 * rx + 6 * k, ry + 3 * k, 12 * k, RGB565(0, 90, 0));
  dEllipse(x, gy - ry + 2 * k, rx, ry, body);
  dRRect(x - rx, gy - ry, 2 * rx, ry, 10 * k, body);
  dEllipse(x - rx * 0.55f, gy - ry * 1.45f, 7 * k, 5 * k, RGB565(200, 255, 200));   // てかり
  float ey = gy - ry * 1.05f;
  for (int s = -1; s <= 1; s += 2) {
    dEllipse(x + s * 15 * k, ey, 10 * k, 11 * k, C_WHITE);
    dCircle(x + s * 11 * k, ey + 3 * k, 5 * k, C_BLACK);
  }
  angryBrows(x, ey - 10 * k, 4 * k, 18 * k, k);
  dEllipse(x, gy - ry * 0.4f, 17 * k, 8 * k, C_BLACK);
  fang(x - 8 * k, gy - ry * 0.4f - 7 * k, 7 * k, 9 * k, true);
  fang(x + 8 * k, gy - ry * 0.4f - 7 * k, 7 * k, 9 * k, true);
}

void drawCyclops(float x, float gy, float k, uint32_t now, bool flash) {
  uint16_t body = flash ? C_WHITE : RGB565(150, 60, 200);
  uint16_t dark = RGB565(70, 20, 100);
  float hop = fabsf(sinf(now * 0.006f)) * 5 * k;
  float cy = gy - 42 * k - hop;
  dEllipse(x - 17 * k, gy - 5 * k, 13 * k, 7 * k, dark);   // 足
  dEllipse(x + 17 * k, gy - 5 * k, 13 * k, 7 * k, dark);
  float wave = sinf(now * 0.01f) * 6 * k;                   // 腕をふり上げる
  dLine(x - 34 * k, cy, x - 50 * k, cy - 14 * k + wave, 6 * k, dark);
  dLine(x + 34 * k, cy, x + 50 * k, cy - 14 * k - wave, 6 * k, dark);
  dTri(x - 26 * k, cy - 22 * k, x - 12 * k, cy - 32 * k, x - 32 * k, cy - 52 * k, RGB565(255, 220, 80));  // 角
  dTri(x + 26 * k, cy - 22 * k, x + 12 * k, cy - 32 * k, x + 32 * k, cy - 52 * k, RGB565(255, 220, 80));
  dCircle(x, cy, 39 * k, dark);
  dCircle(x, cy, 36 * k, body);
  dCircle(x, cy - 8 * k, 16 * k, C_WHITE);
  dCircle(x, cy - 5 * k, 9 * k, RGB565(220, 0, 0));
  dCircle(x, cy - 5 * k, 5 * k, C_BLACK);
  angryBrows(x, cy - 22 * k, 0, 20 * k, k);
  dRRect(x - 19 * k, cy + 12 * k, 38 * k, 14 * k, 5 * k, C_BLACK);
  for (int i = 0; i < 4; i++) {
    float tx = x - 14 * k + i * 9.4f * k;
    fang(tx, cy + 12 * k, 7 * k, 6 * k, true);
    fang(tx + 4.7f * k, cy + 26 * k, 7 * k, 6 * k, false);
  }
}

void drawOgre(float x, float gy, float k, uint32_t now, bool flash) {
  uint16_t body = flash ? C_WHITE : RGB565(230, 50, 30);
  uint16_t dark = RGB565(110, 10, 0);
  float stomp = fabsf(sinf(now * 0.005f)) * 3 * k;
  float top = gy - 84 * k - stomp;
  dRRect(x - 30 * k, gy - 12 * k, 22 * k, 12 * k, 5 * k, dark);   // 足
  dRRect(x + 8 * k, gy - 12 * k, 22 * k, 12 * k, 5 * k, dark);
  for (int s = -1; s <= 1; s += 2) {                               // 爪のある腕
    float ax = x + s * 50 * k, ay = top + 50 * k + sinf(now * 0.012f + s) * 4 * k;
    dLine(x + s * 36 * k, top + 36 * k, ax, ay, 8 * k, dark);
    for (int c = -1; c <= 1; c++) fang(ax + c * 6 * k, ay + 6 * k, 5 * k, 9 * k, true);
  }
  dTri(x - 30 * k, top + 6 * k, x - 14 * k, top, x - 34 * k, top - 22 * k, C_WHITE);   // 角
  dTri(x + 30 * k, top + 6 * k, x + 14 * k, top, x + 34 * k, top - 22 * k, C_WHITE);
  dRRect(x - 41 * k, top - 3 * k, 82 * k, 78 * k, 20 * k, dark);
  dRRect(x - 38 * k, top, 76 * k, 72 * k, 18 * k, body);
  for (int s = -1; s <= 1; s += 2) {
    dEllipse(x + s * 16 * k, top + 26 * k, 11 * k, 9 * k, RGB565(255, 230, 0));
    dEllipse(x + s * 16 * k, top + 27 * k, 3 * k, 7 * k, C_BLACK);
  }
  angryBrows(x, top + 17 * k, 5 * k, 20 * k, k);
  dRRect(x - 26 * k, top + 44 * k, 52 * k, 18 * k, 8 * k, C_BLACK);
  fang(x - 15 * k, top + 44 * k, 9 * k, 12 * k, true);
  fang(x + 15 * k, top + 44 * k, 9 * k, 12 * k, true);
  fang(x - 4 * k, top + 62 * k, 7 * k, 7 * k, false);
  fang(x + 4 * k, top + 62 * k, 7 * k, 7 * k, false);
}

void drawBoss(float x, float gy, float k, uint32_t now, bool flash) {
  uint16_t body = flash ? C_WHITE : RGB565(90, 40, 160);
  uint16_t dark = RGB565(30, 0, 60);
  uint16_t wing = RGB565(60, 0, 90);
  float flap = sinf(now * 0.008f) * 10 * k;
  float cy = gy - 50 * k;
  for (int s = -1; s <= 1; s += 2) {                               // つばさ
    dTri(x + s * 30 * k, cy - 20 * k, x + s * 110 * k, cy - 45 * k - flap, x + s * 95 * k, cy + 15 * k, wing);
    dTri(x + s * 30 * k, cy - 20 * k, x + s * 95 * k, cy + 15 * k, x + s * 40 * k, cy + 20 * k, wing);
  }
  dEllipse(x - 22 * k, gy - 6 * k, 16 * k, 8 * k, dark);
  dEllipse(x + 22 * k, gy - 6 * k, 16 * k, 8 * k, dark);
  dEllipse(x, cy, 55 * k, 47 * k, dark);
  dEllipse(x, cy, 52 * k, 44 * k, body);
  dEllipse(x, cy + 18 * k, 28 * k, 22 * k, flash ? C_WHITE : RGB565(170, 120, 220));   // おなか
  // 王冠
  uint16_t gold = RGB565(255, 200, 0);
  float ct = cy - 44 * k;
  dRRect(x - 24 * k, ct - 4 * k, 48 * k, 12 * k, 2 * k, gold);
  for (int i = -1; i <= 1; i++) dTri(x + i * 18 * k - 8 * k, ct - 3 * k, x + i * 18 * k + 8 * k, ct - 3 * k, x + i * 18 * k, ct - 15 * k, gold);
  dCircle(x, ct + 2 * k, 3.5f * k, RGB565(255, 0, 0));
  dCircle(x - 14 * k, ct + 2 * k, 2.5f * k, RGB565(0, 180, 255));
  dCircle(x + 14 * k, ct + 2 * k, 2.5f * k, RGB565(0, 180, 255));
  // 顔
  for (int s = -1; s <= 1; s += 2) {
    dCircle(x + s * 17 * k, cy - 14 * k, 11 * k, RGB565(255, 230, 0));
    dCircle(x + s * 15 * k, cy - 12 * k, 5 * k, RGB565(220, 0, 0));
    dCircle(x + s * 15 * k, cy - 12 * k, 2.5f * k, C_BLACK);
  }
  angryBrows(x, cy - 25 * k, 4 * k, 22 * k, k);
  dRRect(x - 26 * k, cy + 4 * k, 52 * k, 16 * k, 7 * k, C_BLACK);
  for (int i = 0; i < 5; i++) fang(x - 20 * k + i * 10 * k, cy + 4 * k, 8 * k, 9 * k, true);
}

// ---------------------------------------------------------------- 仲間
// にっこり顔・丸い目・明るい色でモンスターと見分けられるようにする。wave は手やしっぽを振る量（0〜1）
// sad のときは困った顔（ハの字の眉・への字の口・涙）、bandage のときは頭にばんそうこうを貼る

void drawDog(float x, float gy, float k, uint32_t now, float wave, bool sad, bool bandage) {
  uint16_t fur = RGB565(200, 130, 60), dark = RGB565(110, 60, 20), cream = RGB565(255, 230, 190);
  float wag = sinf(now * (0.02f + 0.02f * wave)) * 10 * k;
  dLine(x + 24 * k, gy - 24 * k, x + 40 * k + wag * 0.3f, gy - 42 * k + wag * 0.4f, 4 * k, fur);   // しっぽ
  dEllipse(x + 4 * k, gy - 22 * k, 30 * k, 17 * k, fur);       // 体
  for (int i = 0; i < 4; i++) dRRect(x - 20 * k + i * 13 * k, gy - 12 * k, 8 * k, 12 * k, 3 * k, fur);
  float hx = x - 12 * k, hy = gy - 54 * k + sinf(now * 0.006f) * 2 * k;
  dEllipse(hx - 22 * k, hy + 2 * k, 9 * k, 17 * k, dark);       // たれ耳
  dEllipse(hx + 22 * k, hy + 2 * k, 9 * k, 17 * k, dark);
  dCircle(hx, hy, 24 * k, fur);
  dRRect(hx - 16 * k, hy + 20 * k, 32 * k, 6 * k, 3 * k, RGB565(230, 30, 30));   // 首輪
  dCircle(hx, hy + 27 * k, 3.5f * k, RGB565(255, 210, 0));
  dEllipse(hx, hy + 9 * k, 14 * k, 11 * k, cream);
  for (int s = -1; s <= 1; s += 2) {
    dCircle(hx + s * 9 * k, hy - 6 * k, 4.5f * k, C_BLACK);
    dCircle(hx + s * 9 * k + 1.5f * k, hy - 7.5f * k, 1.6f * k, C_WHITE);
  }
  dEllipse(hx, hy + 3 * k, 5 * k, 3.5f * k, C_BLACK);          // 鼻
  if (sad) {
    dSadBrows(hx, hy - 12 * k, 3.5f * k, 7 * k, 1.6f * k, dark);
    dFrown(hx, hy + 15 * k, 6 * k, 2 * k, C_BLACK);
    dTear(hx - 13 * k, hy + 2 * k, 2.8f * k);
  } else {
    dEllipse(hx, hy + 14 * k, 4 * k, 5 * k, C_PINK);          // 舌
    dSmile(hx, hy + 6 * k, 8 * k, 2 * k, C_BLACK);
  }
  if (bandage) dBandageCross(hx + 9 * k, hy - 26 * k, k);        // 頭のてっぺん
}

void drawCat(float x, float gy, float k, uint32_t now, float wave, bool sad, bool bandage) {
  uint16_t fur = RGB565(255, 170, 60), dark = RGB565(200, 100, 20), cream = RGB565(255, 240, 210);
  float sway = sinf(now * (0.004f + 0.01f * wave)) * 8 * k;
  dLine(x + 18 * k, gy - 8 * k, x + 34 * k, gy - 22 * k, 4 * k, fur);       // しっぽ
  dLine(x + 34 * k, gy - 22 * k, x + 32 * k + sway, gy - 46 * k, 4 * k, fur);
  dEllipse(x, gy - 20 * k, 23 * k, 20 * k, fur);               // 座った体
  dEllipse(x, gy - 16 * k, 13 * k, 14 * k, cream);
  dEllipse(x - 10 * k, gy - 3 * k, 8 * k, 4 * k, cream);       // 前足
  dEllipse(x + 10 * k, gy - 3 * k, 8 * k, 4 * k, cream);
  float hx = x, hy = gy - 58 * k + sinf(now * 0.005f) * 2 * k;
  for (int s = -1; s <= 1; s += 2) {                           // とがった耳
    dTri(hx + s * 22 * k, hy - 4 * k, hx + s * 6 * k, hy - 18 * k, hx + s * 22 * k, hy - 30 * k, fur);
    dTri(hx + s * 19 * k, hy - 8 * k, hx + s * 11 * k, hy - 16 * k, hx + s * 19 * k, hy - 23 * k, C_PINK);
  }
  dCircle(hx, hy, 23 * k, fur);
  for (int i = -1; i <= 1; i++) dLine(hx + i * 6 * k, hy - 21 * k, hx + i * 5 * k, hy - 14 * k, 1.8f * k, dark);  // しま
  for (int s = -1; s <= 1; s += 2) {
    if (sad) {                                                 // 目を開いて困っている
      dCircle(hx + s * 9 * k, hy - 1 * k, 3.8f * k, C_BLACK);
      dCircle(hx + s * 9 * k + 1.2f * k, hy - 2.2f * k, 1.3f * k, C_WHITE);
    } else {
      dHappyEye(hx + s * 9 * k, hy - 1 * k, 6 * k, 2.2f * k, C_BLACK);
    }
    dEllipse(hx + s * 14 * k, hy + 8 * k, 4 * k, 2.5f * k, C_PINK);   // ほっぺ
    for (int w = -1; w <= 1; w++)                              // ひげ
      dLine(hx + s * 12 * k, hy + 7 * k + w * 3 * k, hx + s * 30 * k, hy + 5 * k + w * 6 * k, 0.8f * k, C_BLACK);
  }
  dTri(hx - 3 * k, hy + 4 * k, hx + 3 * k, hy + 4 * k, hx, hy + 7 * k, C_PINK);
  if (sad) {
    dSadBrows(hx, hy - 8 * k, 3 * k, 8 * k, 1.5f * k, C_BLACK);
    dFrown(hx, hy + 13 * k, 4.5f * k, 1.6f * k, C_BLACK);
    dTear(hx - 10 * k, hy + 6 * k, 2.6f * k);
  } else {
    dSmile(hx - 3 * k, hy + 8 * k, 3.5f * k, 1.4f * k, C_BLACK);  // ω の口
    dSmile(hx + 3 * k, hy + 8 * k, 3.5f * k, 1.4f * k, C_BLACK);
  }
  if (bandage) dBandageCross(hx + 2 * k, hy - 22 * k, k);         // 頭のてっぺん（しまの上）
}

void drawPerson(float x, float gy, float k, uint32_t now, float wave, bool sad, bool bandage) {
  uint16_t skin = RGB565(255, 210, 170), hair = RGB565(60, 30, 10), shirt = RGB565(40, 150, 255), pants = RGB565(30, 60, 160);
  float bob = fabsf(sinf(now * 0.006f)) * 2 * k;
  float top = gy - bob;
  dRRect(x - 12 * k, top - 16 * k, 9 * k, 14 * k, 3 * k, skin);     // 足
  dRRect(x + 3 * k, top - 16 * k, 9 * k, 14 * k, 3 * k, skin);
  dRRect(x - 14 * k, top - 4 * k, 12 * k, 5 * k, 2 * k, RGB565(240, 40, 40));   // くつ
  dRRect(x + 2 * k, top - 4 * k, 12 * k, 5 * k, 2 * k, RGB565(240, 40, 40));
  dRRect(x - 15 * k, top - 26 * k, 30 * k, 12 * k, 4 * k, pants);
  // 腕。右手は振る
  dLine(x - 14 * k, top - 44 * k, x - 24 * k, top - 26 * k, 4 * k, skin);
  float wa = sinf(now * (0.008f + 0.012f * wave)) * (6 + 6 * wave) * k;
  float hx = x + 30 * k + wa, hy = top - 66 * k;
  dLine(x + 14 * k, top - 44 * k, hx, hy, 4 * k, skin);
  dCircle(hx, hy, 6 * k, skin);
  dRRect(x - 17 * k, top - 50 * k, 34 * k, 28 * k, 9 * k, shirt);
  fillStar(x, top - 36 * k, 7 * k, RGB565(255, 230, 0));               // シャツの星
  float fy = top - 70 * k;
  dCircle(x, fy - 3 * k, 22 * k, hair);
  dCircle(x, fy + 1 * k, 19 * k, skin);
  dEllipse(x, fy - 15 * k, 18 * k, 7 * k, hair);                     // 前髪
  for (int s = -1; s <= 1; s += 2) {
    dCircle(x + s * 7 * k, fy - 1 * k, 3 * k, C_BLACK);
    dCircle(x + s * 7 * k + 1 * k, fy - 2 * k, 1 * k, C_WHITE);
    dEllipse(x + s * 12 * k, fy + 6 * k, 4 * k, 2.5f * k, C_PINK);
  }
  if (sad) {
    dSadBrows(x, fy - 6 * k, 2.5f * k, 6 * k, 1.3f * k, C_BLACK);
    dFrown(x, fy + 12 * k, 5 * k, 1.8f * k, C_BLACK);
    dTear(x - 8 * k, fy + 5 * k, 2.4f * k);
  } else {
    dSmile(x, fy + 4 * k, 8 * k, 2.2f * k, C_BLACK);
  }
  if (bandage) dBandageCross(x + 6 * k, fy - 20 * k, k);          // 前髪の上
}

// ---------------------------------------------------------------- 演出

// キャラクターのだいたいの真ん中の高さ（ビームの的・爆発の中心）
float targetY(Kind k) {
  switch (k) {
    case K_SLIME:  return GROUND_Y - 28;
    case K_BOSS:   return GROUND_Y - 50;
    case K_PERSON: return GROUND_Y - 50;
    default:       return GROUND_Y - 45;
  }
}

float charScale(Kind k) {
  switch (k) {
    case K_SLIME: return 0.9f;
    case K_OGRE:  return 1.05f;
    case K_BOSS:  return 0.95f;            // 背が高いと王冠が上の★に重なるので、つばさで大きく見せる
    default:      return 1.0f;
  }
}

// flash はモンスターだけ、wave・sad・bandage は仲間だけが使う
void drawCharacter(Kind kind, float x, float k, uint32_t now, bool flash, float wave, bool sad = false, bool bandage = false) {
  switch (kind) {
    case K_SLIME:   drawSlime(x, GROUND_Y, k, now, flash);                   break;
    case K_CYCLOPS: drawCyclops(x, GROUND_Y, k, now, flash);                 break;
    case K_OGRE:    drawOgre(x, GROUND_Y, k, now, flash);                    break;
    case K_BOSS:    drawBoss(x, GROUND_Y, k, now, flash);                    break;
    case K_DOG:     drawDog(x, GROUND_Y, k, now, wave, sad, bandage);        break;
    case K_CAT:     drawCat(x, GROUND_Y, k, now, wave, sad, bandage);        break;
    case K_PERSON:  drawPerson(x, GROUND_Y, k, now, wave, sad, bandage);     break;
  }
}

void drawBackground(bool boss, uint32_t now) {
  canvas.fillScreen(boss ? RGB565(110, 70, 160) : RGB565(150, 210, 255));
  if (!boss) {                                                  // ゆっくり流れる雲
    for (int i = 0; i < 2; i++) {
      float cx = fmodf(now * 0.004f + i * 150, 330) - 45, cy = 34 + i * 22;
      dEllipse(cx, cy, 20, 8, C_WHITE);
      dEllipse(cx + 12, cy - 5, 12, 8, C_WHITE);
    }
  }
  canvas.fillRect(0, sy(108), W, H - sy(108), boss ? RGB565(40, 110, 40) : RGB565(90, 200, 70));
}

// ビーム。レスキューチームは水、スポーツカーチームは稲妻。下から的に向かって飛ぶ
void drawBeam(Team t, float tx, float ty, uint32_t since) {
  float bx = CENTER_X, by = 150;
  if (t == RESCUE) {
    dLine(bx, by, tx, ty, 8, RGB565(0, 90, 255));
    dLine(bx, by, tx, ty, 4.5f, RGB565(120, 200, 255));
    dLine(bx, by, tx, ty, 1.5f, C_WHITE);
    for (int i = 0; i < 7; i++) {                               // しぶき
      float a = i * 0.9f + since * 0.004f, d = 14 + since * 0.15f;
      dCircle(tx + cosf(a) * d, ty + sinf(a) * d * 0.8f, 4, RGB565(80, 170, 255));
    }
  } else {
    float px = bx, py = by;
    for (int i = 1; i <= 6; i++) {
      float f = i / 6.0f;
      float nx = bx + (tx - bx) * f + (i < 6 ? ((i % 2) ? 12 : -12) : 0);
      float ny = by + (ty - by) * f;
      dLine(px, py, nx, ny, 5, RGB565(255, 200, 0));
      dLine(px, py, nx, ny, 1.8f, C_WHITE);
      px = nx; py = ny;
    }
    fillStar(tx, ty, 16, RGB565(255, 230, 0));
    fillStar(tx, ty, 8, C_WHITE);
  }
}

// 当たったところに出るギザギザ
void drawImpact(float x, float y) {
  fillStar(x, y, 22, RGB565(255, 120, 0));
  fillStar(x, y, 14, RGB565(255, 240, 0));
}

void drawExplosion(float x, float y, float p, uint16_t debris) {
  float q = 1 - p;
  if (p < 0.65f) {
    dCircle(x, y, 12 + 60 * p, RGB565(255, 90, 0));
    dCircle(x, y, 8 + 45 * p, RGB565(255, 200, 0));
    dCircle(x, y, 4 + 25 * p, C_WHITE);
  } else {                                                      // けむり
    float s = (p - 0.65f) / 0.35f;
    for (int i = 0; i < 5; i++) {
      float a = i * 2 * PI / 5;
      dCircle(x + cosf(a) * 30, y + sinf(a) * 22 - s * 10, 18 * (1 - s) + 2, RGB565(200, 200, 200));
    }
  }
  for (int i = 0; i < 10; i++) {                                // 飛び散るかけら
    float a = i * 2 * PI / 10 + 0.3f, d = 20 + 90 * p;
    dCircle(x + cosf(a) * d, y + sinf(a) * d * 0.7f + 40 * p * p, 6 * q + 1, (i % 2) ? debris : RGB565(255, 150, 0));
  }
}

float starSlotX(uint8_t i) { return 148 + i * 20; }
const float STAR_SLOT_Y = 12;

void drawStars(uint8_t n) {
  for (uint8_t i = 0; i < STARS_FOR_BOSS; i++) {
    if (i < n) {
      fillStar(starSlotX(i), STAR_SLOT_Y, 10, RGB565(230, 120, 0));
      fillStar(starSlotX(i), STAR_SLOT_Y, 7.5f, RGB565(255, 230, 0));
    } else {
      fillStar(starSlotX(i), STAR_SLOT_Y, 8, RGB565(255, 255, 255));
    }
  }
}

void drawHpBar(uint8_t hp, uint8_t maxHp) {
  dHeart(10, 10, 7, RGB565(255, 40, 80));
  dRRect(20, 5, 110, 12, 5, C_BLACK);
  dRRect(22, 7, 106, 8, 4, RGB565(80, 80, 80));
  if (hp > 0) dRRect(22, 7, 106.0f * hp / maxHp, 8, 4, RGB565(255, 40, 40));
}

uint16_t bodyColor(Kind k) {
  switch (k) {
    case K_SLIME:   return RGB565(60, 200, 60);
    case K_CYCLOPS: return RGB565(150, 60, 200);
    case K_OGRE:    return RGB565(230, 50, 30);
    default:        return RGB565(90, 40, 160);
  }
}

// ★が的から右上の枠に飛んでいく。p は 0〜1
void drawFlyingStar(float fromX, float fromY, uint8_t slot, float p) {
  float e = p * p * (3 - 2 * p);
  float x = fromX + (starSlotX(slot) - fromX) * e;
  float y = fromY + (STAR_SLOT_Y - fromY) * e - sinf(p * PI) * 30;
  float r = 10 + 14 * sinf(p * PI);
  fillStar(x, y, r + 3, RGB565(230, 120, 0));
  fillStar(x, y, r, RGB565(255, 230, 0));
}

void drawFireworks(uint32_t t) {
  canvas.fillScreen(RGB565(20, 20, 70));
  static const float    FX[]  = {60, 170, 110, 200, 40, 130};
  static const float    FY[]  = {45, 35, 70, 80, 85, 30};
  static const uint16_t FC[]  = {RGB565(255, 60, 60), RGB565(255, 230, 0), RGB565(0, 220, 255), RGB565(255, 120, 220), RGB565(120, 255, 80), RGB565(255, 160, 0)};
  for (int b = 0; b < 6; b++) {
    int32_t bt = (int32_t)t - b * 600;
    if (bt < 0 || bt > 1400) continue;
    float p = bt / 1400.0f, r = 10 + 45 * sqrtf(p);
    for (int i = 0; i < 12; i++) {
      float a = i * 2 * PI / 12;
      float x0 = FX[b] + cosf(a) * r * 0.6f, y0 = FY[b] + sinf(a) * r * 0.6f + 15 * p * p;
      float x1 = FX[b] + cosf(a) * r,        y1 = FY[b] + sinf(a) * r + 15 * p * p;
      dLine(x0, y0, x1, y1, 2.5f * (1 - p) + 0.8f, FC[b]);
    }
  }
}

// ---------------------------------------------------------------- 毎フレーム

float easeOut(float p) { return 1 - (1 - p) * (1 - p); }

void gameUpdate(uint32_t now) {
  static uint32_t lastDraw = 0;
  static bool     idleShown = false;
  static int      lastFireworkBurst = -1;

  // 状態を進める
  uint32_t t = now - game.stMs;
  switch (game.st) {
    case G_IDLE: break;
    case G_ENTER:
      if (t >= ENTER_MS) setState(G_WAIT, now);
      break;
    case G_WAIT:
      if (isFriend(game.kind) && t >= FRIEND_WAIT_MS) {
        setState(G_LEAVE, now);
        if (!game.friendHit) {
          PLAY(CH_VOICE, snd_voice_bye);
          PLAY(CH_FX, snd_kira);
          game.starComing = true;
        }
      }
      break;
    case G_DEFEAT:
      if (game.kind == K_BOSS) {
        if (t >= BLAST_MS) {
          setState(G_FINALE, now);
          PLAY(CH_FX, snd_fanfare);
          lastFireworkBurst = -1;
        }
      } else {
        if (!game.starComing && t >= BLAST_MS) { game.starComing = true; PLAY(CH_FX, snd_kira); }
        if (t >= BLAST_MS + STAR_FLY_MS) {
          game.stars++;
          game.starComing = false;
          setState(G_GAP, now);
        }
      }
      break;
    case G_LEAVE:
      if (t >= LEAVE_MS) {
        if (game.starComing) { game.stars++; game.starComing = false; }
        setState(G_GAP, now);
      }
      break;
    case G_GAP:
      if (t >= GAP_MS) spawnNext(now);
      break;
    case G_FINALE: {
      int burst = t / 600;
      if (burst != lastFireworkBurst && burst < 6) { lastFireworkBurst = burst; PLAY(CH_HIT, snd_kira); }
      if (t >= FINALE_MS) {
        game.stars = 0;
        setState(G_GAP, now);
      }
      break;
    }
  }
  if ((game.st == G_ENTER || game.st == G_WAIT) && now - game.lastInputMs > GAME_IDLE_MS) {
    Serial.println("game: idle");
    gameReset();
  }

  // 描く
  if (now - lastDraw < FRAME_MS) return;
  lastDraw = now;
  if (game.st == G_IDLE) {
    showIdle(now, !idleShown);
    idleShown = true;
    return;
  }
  idleShown = false;
  t = now - game.stMs;

  if (game.st == G_FINALE) {
    drawFireworks(t);
    for (uint8_t i = 0; i < STARS_FOR_BOSS; i++) {             // ★がはねる
      float jump = fabsf(sinf(now * 0.008f + i * 0.7f)) * 12;
      fillStar(48 + i * 36, 112 - jump, 14, RGB565(230, 120, 0));
      fillStar(48 + i * 36, 112 - jump, 10, RGB565(255, 230, 0));
    }
    canvas.pushSprite(0, 0);
    return;
  }

  bool boss = game.kind == K_BOSS && game.st != G_GAP;
  drawBackground(boss, now);

  float k  = charScale(game.kind);
  float ty = targetY(game.kind);
  float x  = CENTER_X;
  if (game.st == G_ENTER) x = CENTER_X + (240 + 90 - CENTER_X) * (1 - easeOut((float)t / ENTER_MS));
  if (game.st == G_LEAVE) x = CENTER_X - (CENTER_X + 90) * powf((float)t / LEAVE_MS, 1.6f);

  uint32_t sinceHit = game.hitMs ? now - game.hitMs : UINT32_MAX;
  bool monster = !isFriend(game.kind);

  if (game.st == G_ENTER || game.st == G_WAIT || game.st == G_LEAVE) {
    float shake = sinceHit < SHAKE_MS ? sinf(sinceHit * 0.09f) * 5 * (1 - (float)sinceHit / SHAKE_MS) : 0;
    if (monster) {
      float km = k * (0.8f + 0.2f * game.hp / game.maxHp);           // やられるほど小さくなる
      drawCharacter(game.kind, x + shake, km, now, sinceHit < FLASH_MS, 0);
    } else {
      float wave = game.st == G_LEAVE ? 1 : 0;
      drawCharacter(game.kind, x + shake, k, now, false, wave, sinceHit < SAD_MS, game.friendHit);
      if (game.st == G_LEAVE && !game.friendHit) {                   // やさしくできたらハート
        float hp = fminf(1, (float)t / 400);
        dHeart(x, ty - 58 - 10 * hp, 9 * hp + 1, C_PINK);
      }
    }
    if (sinceHit < BEAM_MS) {
      drawBeam(game.hitTeam, x, ty, sinceHit);
      if (monster) drawImpact(x, ty);
    }
    if (monster) drawHpBar(game.hp, game.maxHp);
  } else if (game.st == G_DEFEAT) {
    if (t < 120) drawCharacter(game.kind, x, k * 0.8f, now, true, 0);
    if (t < BLAST_MS) drawExplosion(x, ty, (float)t / BLAST_MS, bodyColor(game.kind));
    if (game.kind == K_BOSS) { drawExplosion(x - 50, ty + 10, fminf(1, t * 1.3f / BLAST_MS), bodyColor(game.kind));
                            drawExplosion(x + 50, ty - 10, fminf(1, t * 1.15f / BLAST_MS), bodyColor(game.kind)); }
    drawHpBar(0, game.maxHp);
  }

  drawStars(game.stars);
  if (game.starComing) {
    float p;
    if (game.st == G_DEFEAT) p = (float)(t - BLAST_MS) / STAR_FLY_MS;
    else                  p = fminf(1, (float)t / STAR_FLY_MS);
    if (p < 1) drawFlyingStar(game.st == G_LEAVE ? CENTER_X : x, ty, game.stars, fmaxf(0, p));
    else       { fillStar(starSlotX(game.stars), STAR_SLOT_Y, 10, RGB565(230, 120, 0)); fillStar(starSlotX(game.stars), STAR_SLOT_Y, 7.5f, RGB565(255, 230, 0)); }
  }
  canvas.pushSprite(0, 0);
}
