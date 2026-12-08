// PC で動かすための M5Unified のまね（使うところだけ）
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <cstdarg>
#include <vector>
#include <string>
#include <algorithm>
#define IRAM_ATTR
#define PI 3.1415926535897932384626433832795
#define HIGH 1
#define LOW 0
#define INPUT_PULLUP 2
#define CHANGE 3
inline int digitalPinToInterrupt(int p) { return p; }
inline void pinMode(int, int) {}
inline void attachInterrupt(int, void (*)(), int) {}
extern int simPinLevel;
inline int digitalRead(int) { return simPinLevel; }
extern uint32_t simNowUs;
inline uint32_t micros() { return simNowUs; }
inline uint32_t millis() { return simNowUs / 1000; }
inline long random(long n) { return n <= 0 ? 0 : rand() % n; }
inline long random(long a, long b) { return a + random(b - a); }
struct SerialT {
  bool quiet = false;
  void begin(int) {}
  void printf(const char* f, ...) { if (quiet) return; va_list a; va_start(a, f); std::printf("[%7.3f] ", millis() / 1000.0); std::vprintf(f, a); va_end(a); }
  void println(const char* s) { if (!quiet) std::printf("[%7.3f] %s\n", millis() / 1000.0, s); }
};
extern SerialT Serial;

enum : uint16_t { TFT_BLACK = 0x0000, TFT_WHITE = 0xFFFF, TFT_RED = 0xF800, TFT_BLUE = 0x001F };

struct Button { bool pressed = false; bool wasPressed() { bool p = pressed; pressed = false; return p; } };

struct SpeakerT {
  struct Ch { const int8_t* d = nullptr; uint32_t endUs = 0; bool loop = false; };
  Ch ch[8];
  std::vector<std::string> log;
  void setVolume(int) {}
  bool playRaw(const int8_t* d, size_t len, uint32_t rate, bool, uint32_t rep, int c, bool) {
    ch[c].d = d; ch[c].loop = rep > 1; ch[c].endUs = simNowUs + (uint64_t)len * 1000000 / rate;
    char b[64]; std::snprintf(b, sizeof b, "ch%d:%p", c, (const void*)d); log.push_back(b);
    return true;
  }
  void stop() { for (auto& c : ch) c = Ch(); }
  void stop(int c) { ch[c] = Ch(); }
  size_t isPlaying(int c) { return ch[c].d && (ch[c].loop || simNowUs < ch[c].endUs) ? 1 : 0; }
};

struct DisplayT {
  int w = 320, h = 240, rot = 1;
  int width() { return w; }
  int height() { return h; }
  int getRotation() { return rot; }
  void setRotation(int r) { rot = r; }
  void fillScreen(uint16_t) {}
};

struct M5T {
  DisplayT Display; SpeakerT Speaker; Button BtnA, BtnB, BtnC;
  struct Cfg {};
  Cfg config() { return {}; }
  void begin(Cfg) {}
  void update() {}
};
extern M5T M5;

struct M5Canvas {
  int w = 0, h = 0, depth = 16;
  std::vector<uint32_t> px;     // RGB888
  int pushes = 0;
  M5Canvas(DisplayT*) {}
  void setColorDepth(int d) { depth = d; }
  int getColorDepth() { return depth; }
  bool createSprite(int W, int H) {
    if (depth == 16 && W * H * 2 > 110000) return false;   // Basic は 16 ビットの全画面が取れない
    w = W; h = H; px.assign(W * H, 0); return true;
  }
  uint32_t conv(uint16_t c) {
    uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    r = r << 3 | r >> 2; g = g << 2 | g >> 4; b = b << 3 | b >> 2;
    if (depth == 8) { // RGB332 にまるめる
      uint32_t r3 = r >> 5, g3 = g >> 5, b2 = b >> 6;
      r = r3 * 255 / 7; g = g3 * 255 / 7; b = b2 * 255 / 3;
    }
    return r << 16 | g << 8 | b;
  }
  void put(int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < w && y < h) px[y * w + x] = c; }
  void fillScreen(uint16_t c) { std::fill(px.begin(), px.end(), conv(c)); }
  void fillRect(int x, int y, int W, int H, uint16_t c) { uint32_t v = conv(c); for (int j = y; j < y + H; j++) for (int i = x; i < x + W; i++) put(i, j, v); }
  void fillEllipse(int cx, int cy, int rx, int ry, uint16_t c) {
    if (rx <= 0 || ry <= 0) { put(cx, cy, conv(c)); return; }
    uint32_t v = conv(c);
    for (int j = -ry; j <= ry; j++) for (int i = -rx; i <= rx; i++)
      if ((double)i * i / ((double)rx * rx) + (double)j * j / ((double)ry * ry) <= 1.0) put(cx + i, cy + j, v);
  }
  void fillCircle(int x, int y, int r, uint16_t c) { fillEllipse(x, y, r, r, c); }
  void drawCircle(int cx, int cy, int r, uint16_t c) {
    uint32_t v = conv(c);
    for (int j = -r - 1; j <= r + 1; j++) for (int i = -r - 1; i <= r + 1; i++) { double d = std::sqrt(i * i + j * j); if (std::fabs(d - r) < 0.5) put(cx + i, cy + j, v); }
  }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    uint32_t v = conv(c);
    int minx = std::min({x0, x1, x2}), maxx = std::max({x0, x1, x2}), miny = std::min({y0, y1, y2}), maxy = std::max({y0, y1, y2});
    auto e = [](double ax, double ay, double bx, double by, double px, double py) { return (bx - ax) * (py - ay) - (by - ay) * (px - ax); };
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) {
      double a = e(x0, y0, x1, y1, x, y), b = e(x1, y1, x2, y2, x, y), d = e(x2, y2, x0, y0, x, y);
      if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) put(x, y, v);
    }
  }
  void fillRoundRect(int x, int y, int W, int H, int r, uint16_t c) {
    if (W <= 0 || H <= 0) return;
    r = std::min({r, W / 2, H / 2});
    fillRect(x + r, y, W - 2 * r, H, c); fillRect(x, y + r, W, H - 2 * r, c);
    fillCircle(x + r, y + r, r, c); fillCircle(x + W - 1 - r, y + r, r, c);
    fillCircle(x + r, y + H - 1 - r, r, c); fillCircle(x + W - 1 - r, y + H - 1 - r, r, c);
  }
  void drawWideLine(float x0, float y0, float x1, float y1, float r, uint16_t c) {
    uint32_t v = conv(c);
    int minx = std::floor(std::min(x0, x1) - r), maxx = std::ceil(std::max(x0, x1) + r);
    int miny = std::floor(std::min(y0, y1) - r), maxy = std::ceil(std::max(y0, y1) + r);
    double dx = x1 - x0, dy = y1 - y0, L = dx * dx + dy * dy;
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) {
      double t = L > 0 ? ((x - x0) * dx + (y - y0) * dy) / L : 0; t = std::clamp(t, 0.0, 1.0);
      double ex = x0 + t * dx - x, ey = y0 + t * dy - y;
      if (ex * ex + ey * ey <= r * r) put(x, y, v);
    }
  }
  void fillArc(int cx, int cy, int r0, int r1, float a0, float a1, uint16_t c) {
    uint32_t v = conv(c); int ro = std::max(r0, r1), ri = std::min(r0, r1);
    for (int j = -ro; j <= ro; j++) for (int i = -ro; i <= ro; i++) {
      double d = std::sqrt(i * i + j * j); if (d > ro || d < ri) continue;
      double a = std::atan2(j, i) * 180 / M_PI; if (a < 0) a += 360;
      if (a >= a0 && a <= a1) put(cx + i, cy + j, v);
    }
  }
  void pushSprite(int, int) { pushes++; }
};

struct Preferences {
  uint8_t v = 255;
  void begin(const char*, bool) {}
  uint8_t getUChar(const char*, uint8_t d) { return v == 255 ? d : v; }
  void putUChar(const char*, uint8_t x) { v = x; }
};
