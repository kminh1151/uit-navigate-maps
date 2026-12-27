#include "gfx.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

namespace ui {

void Canvas::blend(int x, int y, uint16_t c, int a) {
  if (x < cx0 || x >= cx1 || y < cy0 || y >= cy1 || a <= 0) return;
  uint16_t& d = px[y * w + x];
  if (a >= 255) { d = c; return; }
  int r = ((c >> 11) * a + (d >> 11) * (255 - a)) / 255, g = (((c >> 5) & 63) * a + ((d >> 5) & 63) * (255 - a)) / 255,
      b = ((c & 31) * a + (d & 31) * (255 - a)) / 255;
  d = (uint16_t)((r << 11) | (g << 5) | b);
}
void Canvas::rect(int x, int y, int rw, int rh, uint16_t c) {
  int x0 = x < cx0 ? cx0 : x, y0 = y < cy0 ? cy0 : y, x1 = x + rw > cx1 ? cx1 : x + rw, y1 = y + rh > cy1 ? cy1 : y + rh;
  for (int yy = y0; yy < y1; yy++) { uint16_t* p = px + yy * w; for (int xx = x0; xx < x1; xx++) p[xx] = c; }
}
void Canvas::roundRect(int x, int y, int rw, int rh, int r, uint16_t c) {
  rect(x + r, y, rw - 2 * r, rh, c); rect(x, y + r, r, rh - 2 * r, c); rect(x + rw - r, y + r, r, rh - 2 * r, c);
  circle(x + r - 0.5f, y + r - 0.5f, (float)r, c); circle(x + rw - r - 0.5f, y + r - 0.5f, (float)r, c);
  circle(x + r - 0.5f, y + rh - r - 0.5f, (float)r, c); circle(x + rw - r - 0.5f, y + rh - r - 0.5f, (float)r, c);
}
// --- kinh long: mo (box blur tach 2 chieu, tong truot, duyet theo HANG cho nhanh tren PSRAM) + tint + bong sang + vien ---
#if defined(ARDUINO)
#include <esp_heap_caps.h>
static void* fastAlloc(size_t n) { void* p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); return p ? p : malloc(n); }
#else
static void* fastAlloc(size_t n) { return malloc(n); }
#endif
void Canvas::glass(int x, int y, int rw, int rh, int r, uint16_t tint, int alpha, int blurR, int shine) {
  int x0 = x < cx0 ? cx0 : x, y0 = y < cy0 ? cy0 : y, x1 = x + rw > cx1 ? cx1 : x + rw, y1 = y + rh > cy1 ? cy1 : y + rh;
  int W = x1 - x0, H = y1 - y0; if (W <= 0 || H <= 0) return;
  static uint16_t* tmp = nullptr; static int tmpN = 0; static int32_t* col = nullptr; static int colN = 0;
  if (tmpN < W * H) { free(tmp); tmp = (uint16_t*)fastAlloc(sizeof(uint16_t) * W * H); tmpN = tmp ? W * H : 0; if (!tmp) return; }
  if (colN < W) { free(col); col = (int32_t*)fastAlloc(sizeof(int32_t) * 3 * W); colN = col ? W : 0; if (!col) return; }
  const int R = blurR < 1 ? 1 : blurR, N = 2 * R + 1, inv = 65536 / N;
  // 1) ngang: moi hang doc 1 lan tu khung hinh (tuan tu), tong truot
  for (int yy = 0; yy < H; yy++) {
    const uint16_t* row = px + (y0 + yy) * w; int sr = 0, sg = 0, sb = 0;
    for (int k = x0 - R; k <= x0 + R; k++) { int kk = k < 0 ? 0 : k >= w ? w - 1 : k; uint16_t p = row[kk]; sr += p >> 11; sg += (p >> 5) & 63; sb += p & 31; }
    uint16_t* o = tmp + yy * W;
    for (int xx = 0; xx < W; xx++) {
      o[xx] = (uint16_t)((((sr * inv) >> 16) << 11) | (((sg * inv) >> 16) << 5) | ((sb * inv) >> 16));
      int ka = x0 + xx - R, kb = x0 + xx + R + 1; ka = ka < 0 ? 0 : ka; kb = kb >= w ? w - 1 : kb;
      uint16_t pa = row[ka], pb = row[kb]; sr += (pb >> 11) - (pa >> 11); sg += ((pb >> 5) & 63) - ((pa >> 5) & 63); sb += (pb & 31) - (pa & 31);
    }
  }
  // 2) doc: tong theo cot giu trong mang col[], tien tung hang (truy cap tuan tu)
  int32_t *cr = col, *cg = col + W, *cb = col + 2 * W;
  for (int xx = 0; xx < W; xx++) { cr[xx] = cg[xx] = cb[xx] = 0; }
  for (int k = -R; k <= R; k++) { const uint16_t* t = tmp + (k < 0 ? 0 : k >= H ? H - 1 : k) * W;
    for (int xx = 0; xx < W; xx++) { uint16_t p = t[xx]; cr[xx] += p >> 11; cg[xx] += (p >> 5) & 63; cb[xx] += p & 31; } }
  const int tr = tint >> 11, tg = (tint >> 5) & 63, tb = tint & 31, a = alpha < 0 ? 0 : alpha > 255 ? 255 : alpha, na = 255 - a;
  const int tra = tr * a, tga = tg * a, tba = tb * a;
  const float fr = (float)r, hx = rw * 0.5f, hy = rh * 0.5f, cxm = x + hx, cym = y + hy, shineH = rh * 0.5f;
  for (int yy = 0; yy < H; yy++) {
    int Y = y0 + yy, ly = Y - y; uint16_t* dst = px + Y * w;
    int hlRow = 0; if (ly < shineH) { float t = 1.f - ly / shineH; hlRow = (int)(shine * t * t); }
    float qy = fabsf(Y + 0.5f - cym) - (hy - fr);
    for (int xx = 0; xx < W; xx++) {
      int X = x0 + xx;
      float qx = fabsf(X + 0.5f - cxm) - (hx - fr), d;
      if (qx > 0 && qy > 0) d = sqrtf(qx * qx + qy * qy) - fr; else if (qx > 0) d = qx - fr; else if (qy > 0) d = qy - fr; else d = (qx > qy ? qx : qy) - fr;
      if (d >= 1.f) continue;                                   // ngoai goc tron: giu nguyen nen
      int br = (cr[xx] * inv) >> 16, bg = (cg[xx] * inv) >> 16, bb = (cb[xx] * inv) >> 16;
      int R5 = (br * na + tra) / 255, G6 = (bg * na + tga) / 255, B5 = (bb * na + tba) / 255;
      int hl = hlRow;
      if (d > -1.6f) hl += d > -0.6f ? 120 : 70;                // vien kinh sang
      else if (d > -3.2f && ly > rh / 2) hl += 22;              // khuc xa nhe o mep duoi
      if (hl > 0) { if (hl > 255) hl = 255; R5 += (31 - R5) * hl / 255; G6 += (63 - G6) * hl / 255; B5 += (31 - B5) * hl / 255; }
      uint16_t c = (uint16_t)((R5 << 11) | (G6 << 5) | B5);
      if (d > 0.f) blend(X, Y, c, (int)(255 * (1.f - d)));     // khu rang cua mep ngoai
      else dst[X] = c;
    }
    // tien cua so doc xuong 1 hang
    const uint16_t* ta = tmp + (yy - R < 0 ? 0 : yy - R) * W; const uint16_t* tb2 = tmp + (yy + R + 1 >= H ? H - 1 : yy + R + 1) * W;
    for (int xx = 0; xx < W; xx++) { uint16_t pa = ta[xx], pb = tb2[xx]; cr[xx] += (pb >> 11) - (pa >> 11); cg[xx] += ((pb >> 5) & 63) - ((pa >> 5) & 63); cb[xx] += (pb & 31) - (pa & 31); }
  }
}
void Canvas::line(float x0, float y0, float x1, float y1, float width, uint16_t c) {
  float r = width * 0.5f;
  int bx0 = (int)floorf(fminf(x0, x1) - r - 1), bx1 = (int)ceilf(fmaxf(x0, x1) + r + 1);
  int by0 = (int)floorf(fminf(y0, y1) - r - 1), by1 = (int)ceilf(fmaxf(y0, y1) + r + 1);
  if (bx1 < cx0 || bx0 >= cx1 || by1 < cy0 || by0 >= cy1) return;
  if (bx0 < cx0) bx0 = cx0; if (by0 < cy0) by0 = cy0; if (bx1 > cx1) bx1 = cx1; if (by1 > cy1) by1 = cy1;
  float dx = x1 - x0, dy = y1 - y0, L = dx * dx + dy * dy;
  for (int y = by0; y < by1; y++) {
    float py = y + 0.5f;
    for (int x = bx0; x < bx1; x++) {
      float px_ = x + 0.5f, t = L > 0 ? ((px_ - x0) * dx + (py - y0) * dy) / L : 0;
      if (t < 0) t = 0; else if (t > 1) t = 1;
      float qx = x0 + t * dx - px_, qy = y0 + t * dy - py, d = sqrtf(qx * qx + qy * qy);
      float a = r - d + 0.5f;
      if (a >= 1) put(x, y, c); else if (a > 0) blend(x, y, c, (int)(a * 255));
    }
  }
}
void Canvas::polyline(const float* xy, int n, float width, uint16_t c) { for (int i = 0; i + 1 < n; i++) line(xy[2 * i], xy[2 * i + 1], xy[2 * i + 2], xy[2 * i + 3], width, c); }
void Canvas::polyFill(const float* xy, int n, uint16_t c) {
  if (n < 3) return;
  float ymin = 1e9f, ymax = -1e9f; for (int i = 0; i < n; i++) { ymin = fminf(ymin, xy[2 * i + 1]); ymax = fmaxf(ymax, xy[2 * i + 1]); }
  int y0 = (int)fmaxf((float)cy0, floorf(ymin)), y1 = (int)fminf((float)cy1 - 1, ceilf(ymax));
  float xs[256];
  for (int y = y0; y <= y1; y++) {
    float sy = y + 0.5f; int k = 0;
    for (int i = 0, j = n - 1; i < n; j = i++) {
      float ya = xy[2 * i + 1], yb = xy[2 * j + 1];
      if ((ya > sy) != (yb > sy) && k < 256) xs[k++] = xy[2 * i] + (sy - ya) * (xy[2 * j] - xy[2 * i]) / (yb - ya);
    }
    for (int a = 1; a < k; a++) { float v = xs[a]; int b = a - 1; while (b >= 0 && xs[b] > v) { xs[b + 1] = xs[b]; b--; } xs[b + 1] = v; }
    for (int a = 0; a + 1 < k; a += 2) {
      int xa = (int)ceilf(xs[a] - 0.5f), xb = (int)floorf(xs[a + 1] - 0.5f);
      if (xa < cx0) xa = cx0; if (xb >= cx1) xb = cx1 - 1;
      uint16_t* p = px + y * w; for (int x = xa; x <= xb; x++) p[x] = c;
    }
  }
}
void Canvas::circle(float cx, float cy, float r, uint16_t c) { line(cx, cy, cx, cy, 2 * r, c); }
void Canvas::ring(float cx, float cy, float r, float t, uint16_t c, float a0, float a1) {
  int x0 = (int)(cx - r - t), x1 = (int)(cx + r + t + 1), y0 = (int)(cy - r - t), y1 = (int)(cy + r + t + 1);
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
    float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
    float ang = atan2f(dx, -dy) * 57.2958f; if (ang < 0) ang += 360;
    if (ang < a0 || ang > a1) continue;
    float a = t * 0.5f - fabsf(d - r) + 0.5f;
    if (a >= 1) put(x, y, c); else if (a > 0) blend(x, y, c, (int)(a * 255));
  }
}

uint32_t utf8Next(const char*& s) {
  uint8_t c = (uint8_t)*s++;
  if (c < 0x80) return c;
  int n = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : 1;
  uint32_t cp = c & (0x3F >> n);
  for (int i = 0; i < n && *s; i++) cp = (cp << 6) | ((uint8_t)*s++ & 0x3F);
  return cp;
}
static const Glyph* findG(const Font& f, uint32_t cp) {
  if (cp == 0x0110) cp = 0x0110;
  int lo = 0, hi = f.n - 1;
  while (lo <= hi) { int m = (lo + hi) / 2; if (f.g[m].cp == cp) return &f.g[m]; if (f.g[m].cp < cp) lo = m + 1; else hi = m - 1; }
  return cp == 0x00D0 ? findG(f, 0x0110) : nullptr;
}
int Canvas::textW(const Font& f, const char* s) { int x = 0; while (*s) { const Glyph* g = findG(f, utf8Next(s)); x += g ? g->adv : f.height / 3; } return x; }
int Canvas::text(const Font& f, int x, int y, const char* s, uint16_t c, int maxW) {
  int x0 = x;
  while (*s) {
    const Glyph* g = findG(f, utf8Next(s));
    if (!g) { x += f.height / 3; continue; }
    if (x + g->adv - x0 > maxW) break;
    const uint8_t* b = f.bits + g->off;
    for (int yy = 0; yy < g->h; yy++) for (int xx = 0; xx < g->w; xx++) {
      int i = yy * g->w + xx; int v = (i & 1) ? (b[i >> 1] & 15) : (b[i >> 1] >> 4);
      if (v) blend(x + g->x + xx, y + g->y + yy, c, v * 17);
    }
    x += g->adv;
  }
  return x - x0;
}
void Canvas::textHalo(const Font& f, int x, int y, const char* s, uint16_t c, uint16_t halo) {
  for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) if (dx * dx + dy * dy <= 5 && (dx || dy)) text(f, x + dx, y + dy, s, halo);
  text(f, x, y, s, c);
}
int Canvas::textFit(const Font& f, int x, int y, const char* s, uint16_t c, int maxW) {
  if (textW(f, s) <= maxW) return text(f, x, y, s, c);
  int ell = textW(f, "…"); int wdt = text(f, x, y, s, c, maxW - ell); text(f, x + wdt, y, "…", c); return wdt + ell;
}

}  // namespace ui
