// スケッチを PC で動かして、ゲームの流れと絵を確かめる（M5Stack Basic と同じ 320×240・8 ビット色で描く）
//
//   cd tomica_beam_toy/tools/sim
//   g++ -std=gnu++17 -O2 -Wall -Imock -I../.. -o sim sim.cpp
//   mkdir -p out && ./sim 1 flow      # ビームを当て続けてボスまで進め、ログと画面（out/f_*.ppm）を出す
//   ./sim 1 gallery                   # キャラクターと演出の絵を out/g_*.ppm に出す
//   uv run --no-project --with pillow -- python sheet.py gallery.png 'g*.ppm'   # 一覧の PNG にする
//
// 最初の数字は乱数の種。mock/ は M5Unified のまねで、このスケッチが使うところだけ作ってある
#include "M5Unified.h"
int simPinLevel = 0;
uint32_t simNowUs = 0;
SerialT Serial;
M5T M5;
#include "../../tomica_beam_toy.ino"

void push(uint32_t dur, bool mark) {
  uint8_t h = ringHead, n = (h + 1) % RING;
  ringDur[h] = dur; ringMark[h] = mark; ringHead = n;
}
// 1回分の信号（直前の長い消灯つき）
void frame(Team t, bool press) {
  uint32_t v = t == RESCUE ? (press ? 0x341 : 0x242) : (press ? 0x1112111 : 0x143);
  int digits[8], n = 0;
  for (uint32_t x = v; x; x >>= 4) digits[n++] = x & 15;
  push(10000, false);
  bool mark = true;
  for (int i = n - 1; i >= 0; i--) { push(digits[i] * 590, mark); mark = !mark; }
}

void savePPM(const char* path) {
  FILE* f = fopen(path, "wb");
  fprintf(f, "P6 %d %d 255\n", canvas.w, canvas.h);
  for (uint32_t c : canvas.px) { uint8_t b[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; fwrite(b, 1, 3, f); }
  fclose(f);
}

void stepMs(uint32_t ms) { for (uint32_t i = 0; i < ms; i++) { simNowUs += 1000; loop(); } }

// 押して離す。pressMs のあいだ 50ms ごとに押した信号、そのあと離した信号を 3 回
void tap(Team t, uint32_t pressMs) {
  for (uint32_t e = 0; e < pressMs; e += 50) { frame(t, true); stepMs(50); }
  for (int i = 0; i < 3; i++) { frame(t, false); stepMs(50); }
}

int main(int argc, char** argv) {
  srand(argc > 1 ? atoi(argv[1]) : 3);
  std::string smode = argc > 2 ? argv[2] : "flow";
  setup();
  if (smode == "gallery") {
    Serial.quiet = true;
    simNowUs = 5000000;
    toyMode = MODE_MONSTER;
    int idx = 0;
    char p[64];
    auto snap = [&](const char* name) { snprintf(p, sizeof p, "out/g%02d_%s.ppm", idx++, name); savePPM(p); };
    drawEyes(); snap("idle");
    const char* names[] = {"slime", "cyclops", "ogre", "boss", "dog", "cat", "person"};
    for (int k = 0; k <= K_PERSON; k++) {
      drawBackground(k == K_BOSS, 5000);
      drawCharacter((Kind)k, CENTER_X, charScale((Kind)k), 5000, false, 0);
      if (!isFriend((Kind)k)) drawHpBar(2, 4);
      drawStars(2);
      snap(names[k]);
    }
    drawBackground(false, 5000); drawCharacter(K_CYCLOPS, CENTER_X, 0.9f, 5000, true, 0);
    drawBeam(RESCUE, CENTER_X, targetY(K_CYCLOPS), 60); drawImpact(CENTER_X, targetY(K_CYCLOPS)); drawHpBar(1, 4); drawStars(3); snap("hit_water");
    drawBackground(false, 5000); drawCharacter(K_OGRE, CENTER_X, 1.0f, 5000, false, 0);
    drawBeam(SPORTS, CENTER_X, targetY(K_OGRE), 60); drawImpact(CENTER_X, targetY(K_OGRE)); drawHpBar(3, 5); drawStars(3); snap("hit_zap");
    const char* sadNames[] = {"dog_hit", "cat_hit", "person_hit"};
    for (int k = K_DOG; k <= K_PERSON; k++) {         // 当てられた仲間（困った顔とばんそうこう）
      drawBackground(false, 5000); drawCharacter((Kind)k, CENTER_X, 1, 5000, false, 0, true, true);
      if (k == K_DOG) drawBeam(RESCUE, CENTER_X, targetY(K_DOG), 60);
      drawStars(3); snap(sadNames[k - K_DOG]);
    }
    drawBackground(false, 5000); drawCharacter(K_CAT, CENTER_X, 1, 5000, false, 0, false, true); drawStars(3); snap("cat_bandage_only");
    drawBackground(false, 5000); drawCharacter(K_PERSON, 90, 1, 5000, false, 1); dHeart(90, targetY(K_PERSON) - 68, 10, C_PINK); drawStars(3); drawFlyingStar(120, 60, 3, 0.5f); snap("person_leave");
    drawBackground(false, 5000); drawExplosion(CENTER_X, targetY(K_SLIME), 0.3f, bodyColor(K_SLIME)); drawHpBar(0, 3); drawStars(3); snap("blast");
    drawFireworks(1500); snap("fireworks");
    return 0;
  }

  stepMs(500);
  M5.BtnB.pressed = true; stepMs(1000);
  printf("prefs saved mode=%d\n", prefs.v);
  tap(SPORTS, 150);                     // 始める
  int friendHits = 0; GState lastSt = G_IDLE; Kind lastKind = K_SLIME; int shots = 0;
  uint32_t end = simNowUs + 120 * 1000000u;
  bool holdTested = false;
  while (simNowUs < end) {
    if (game.st != lastSt || game.kind != lastKind) {
      lastSt = game.st; lastKind = game.kind;
    }
    if ((game.st == G_WAIT || game.st == G_ENTER) && !isFriend(game.kind)) {
      if (!holdTested && game.kind != K_BOSS && game.st == G_WAIT) {
        // 押しっぱなし 1.6 秒: 0.5 秒ごとに当たるはず
        holdTested = true;
        uint8_t before = game.hp;
        tap(RESCUE, 1600);
        printf("HOLD TEST: hp %d -> %d\n", before, game.hp);
      } else {
        tap(shots++ % 2 ? RESCUE : SPORTS, 150); stepMs(200);
      }
    } else if (game.st == G_WAIT && isFriend(game.kind) && friendHits == 0) {
      friendHits++; tap(RESCUE, 150); stepMs(100); savePPM("out/f_friend_hit.ppm");
    } else {
      stepMs(10);
    }
    if (game.st == G_FINALE) { stepMs(2000); savePPM("out/f_finale.ppm"); stepMs(3000); break; }
  }
  printf("after finale: stars=%d state=%d\n", game.stars, game.st);
  // 放っておくと待ち画面に戻る
  stepMs(35000);
  printf("after 35s idle: state=%d (0=idle)\n", game.st);
  savePPM("out/f_idle.ppm");
  M5.BtnA.pressed = true; stepMs(100);
  printf("mode now=%d prefs=%d\n", toyMode, prefs.v);
  tap(RESCUE, 600); printf("dispatch mode: sound mode=%d\n", (int)::mode);
  return 0;
}
