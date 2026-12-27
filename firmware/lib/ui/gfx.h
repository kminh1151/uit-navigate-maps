// gfx.h - ve 2D toi gian tren bo dem RGB565 (trong PSRAM cua ESP32-S3), co khu rang cua.
#pragma once
#include <stdint.h>
#include "font.h"

namespace ui {

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
static inline uint16_t hex(uint32_t c) { return rgb((c >> 16) & 255, (c >> 8) & 255, c & 255); }

struct Canvas {
  uint16_t* px = nullptr; int w = 0, h = 0;
  int cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;            // vung cat [cx0,cx1) x [cy0,cy1)
  void init(uint16_t* buf, int W, int H) { px = buf; w = W; h = H; noClip(); }
  void clip(int x0, int y0, int x1, int y1) { cx0 = x0 < 0 ? 0 : x0; cy0 = y0 < 0 ? 0 : y0; cx1 = x1 > w ? w : x1; cy1 = y1 > h ? h : y1; }
  void noClip() { cx0 = 0; cy0 = 0; cx1 = w; cy1 = h; }
  inline void put(int x, int y, uint16_t c) { if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) px[y * w + x] = c; }
  void blend(int x, int y, uint16_t c, int a);       // a 0..255
  void fill(uint16_t c) { rect(0, 0, w, h, c); }
  void rect(int x, int y, int rw, int rh, uint16_t c);
  void roundRect(int x, int y, int rw, int rh, int r, uint16_t c);
  // "Kinh long" (liquid glass): lam mo phan nen phia sau, phu mau tint (alpha 0..255), anh sang loang o mep tren, vien sang 1 px
  void glass(int x, int y, int rw, int rh, int r, uint16_t tint, int alpha, int blurR = 7, int shine = 46);
  void line(float x0, float y0, float x1, float y1, float width, uint16_t c);      // net day, dau tron
  void polyline(const float* xy, int n, float width, uint16_t c);
  void polyFill(const float* xy, int n, uint16_t c);                             // to da giac (chan-le)
  void circle(float cx, float cy, float r, uint16_t c);
  void ring(float cx, float cy, float r, float t, uint16_t c, float a0 = 0, float a1 = 360);
  int text(const Font& f, int x, int y, const char* s, uint16_t c, int maxW = 100000);   // y = dinh dong chu; tra ve do rong
  int textW(const Font& f, const char* s);
  void textHalo(const Font& f, int x, int y, const char* s, uint16_t c, uint16_t halo);
  int textFit(const Font& f, int x, int y, const char* s, uint16_t c, int maxW);    // cat "…" neu dai qua
};

uint32_t utf8Next(const char*& s);

}  // namespace ui
