#include <cstring>
#include <stdint.h>
#include <stdlib.h>
#include "screen.h"
#include "fonts_vi.h"
#include "../nav/mem.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <algorithm>

namespace ui {
using namespace nav;

const Rect kBtn[B_COUNT] = {{0, 0, BAR_W, 54}, {0, 54, BAR_W, 54}, {0, 108, BAR_W, 54}, {0, 162, BAR_W, 54}, {0, 216, BAR_W, 46}, {0, 262, BAR_W, 58}};
const float kZoomMpp[7] = {0.7f, 1.1f, 1.8f, 2.8f, 4.5f, 7.5f, 13.f};
const float kZoomStep[11] = {3.4f, 2.8f, 2.2f, 1.7f, 1.3f, 1.f, 0.77f, 0.6f, 0.45f, 0.35f, 0.27f};   // buoc -5 (xa nhat) .. +5 (gan nhat)

// mui ten xe (dung chung cho ban do bam theo xe va man xem toan tuyen)
static void drawCar(Canvas& c, float cx, float cy, float angDeg, bool night) {   // vi tri xe: cham xanh vien trang (khong con mui ten)
  (void)angDeg;
  c.circle(cx, cy, 13.5f, night ? hex(0x0B0C0E) : hex(0x9AA0A6));   // vien toi mong cho noi tren nen
  c.circle(cx, cy, 12.f, hex(0xFFFFFF));
  c.circle(cx, cy, 8.5f, night ? hex(0x4C9BFF) : hex(0x1A73E8));
}

struct Pal { uint16_t bg, water, park, casing, minor, res, ter, sec, pri, trunk, route, routeCase, text, halo, bar, barTxt, btn, btnTxt, accent, red, green, banner, bannerTxt; };
static Pal palDay() { return {hex(0xF1EEE8), hex(0x9CC9E0), hex(0xC9E6B0), hex(0x8A8A8A), hex(0xFFFFFF), hex(0xFFFFFF), hex(0xFFFFFF), hex(0xFFE39A), hex(0xFFC680), hex(0xF79E83),
                              hex(0x1565FF), hex(0x0B3DA8), hex(0x202124), hex(0xFFFFFF), hex(0x24272E), hex(0xFFFFFF), hex(0x343944), hex(0xFFFFFF), hex(0x1565FF), hex(0xD32F2F), hex(0x2E9E44), hex(0x0F5132), hex(0xFFFFFF)}; }
static Pal palNight() { return {hex(0x15181D), hex(0x1F3A52), hex(0x1D2B1F), hex(0x0B0C0E), hex(0x3A3F48), hex(0x464C57), hex(0x4F5662), hex(0x6B6346), hex(0x7A5E3C), hex(0x7E4C42),
                                hex(0x3DA9FF), hex(0x0A2A55), hex(0xE8EAED), hex(0x15181D), hex(0x0E1013), hex(0xE8EAED), hex(0x252A33), hex(0xE8EAED), hex(0x3DA9FF), hex(0xE53935), hex(0x43C463), hex(0x0D3B26), hex(0xFFFFFF)}; }

// ---------------- ban do ----------------
struct Xf { double lat0, lon0, kx, ky; float cs, sn, mpp, cx, cy;
  inline void p(int32_t la, int32_t lo, float& sx, float& sy) const {
    float x = (float)((lo * 1e-7 - lon0) * kx), y = (float)((la * 1e-7 - lat0) * ky);
    float u = x * cs - y * sn, v = x * sn + y * cs; sx = cx + u / mpp; sy = cy - v / mpp; } };

void drawMap(Canvas& c, Package& P, int x0, int y0, int w, int h, int32_t lat, int32_t lon, float heading, float mpp,
             const Route* R, float s, bool night, float anchorY, const int32_t* car, float carHeading) {
  Pal pl = night ? palNight() : palDay();
  c.clip(x0, y0, x0 + w, y0 + h); c.rect(x0, y0, w, h, pl.bg);
  Xf X; X.lat0 = lat * 1e-7; X.lon0 = lon * 1e-7; X.kx = 111320.0 * cos(X.lat0 * 3.14159265 / 180); X.ky = 110574.0;
  float th = heading * 3.14159265f / 180; X.cs = cosf(th); X.sn = sinf(th); X.mpp = mpp; X.cx = x0 + w * 0.5f; X.cy = y0 + h * anchorY;
  float radius = sqrtf((float)(w * w + h * h)) * mpp;      // met
  int32_t dLat = (int32_t)(radius / 110574.0 / 1e-7), dLon = (int32_t)(radius / X.kx / 1e-7);
  int r0 = (lat - dLat - P.gLat0) / P.gStep, r1 = (lat + dLat - P.gLat0) / P.gStep, c0 = (lon - dLon - P.gLon0) / P.gStep, c1 = (lon + dLon - P.gLon0) / P.gStep;
  if (r0 < 0) r0 = 0; if (c0 < 0) c0 = 0;
  static std::vector<float> pts; static std::vector<uint32_t> segSeen; pts.clear(); segSeen.clear();
  // vung nuoc / cong vien
  for (int rr = r0; rr <= r1; rr++) for (int cc = c0; cc <= c1; cc++) {
    uint32_t b, e; if (!P.areaCell(rr, cc, b, e)) continue;
    for (uint32_t k = b; k < e; k++) {
      uint32_t pi = P.areaCellPoly(k); bool dup = false; for (uint32_t q : segSeen) if (q == (pi | 0x80000000u)) { dup = true; break; }
      if (dup) continue; segSeen.push_back(pi | 0x80000000u);
      uint32_t off; uint16_t n; uint8_t cls; P.areaPoly(pi, off, n, cls);
      pts.clear(); for (uint16_t q = 0; q < n; q++) { LatLonE7 a = P.areaPoint(off + q); float sx, sy; X.p(a.lat, a.lon, sx, sy); pts.push_back(sx); pts.push_back(sy); }
      c.polyFill(pts.data(), n, cls == 0 ? pl.water : pl.park);
    }
  }
  segSeen.clear();
  // gom doan duong trong vung nhin
  struct SegDraw { uint32_t off, n, name; uint8_t cls; float len; };
  static std::vector<SegDraw> sd; sd.clear(); static std::vector<float> sp; sp.clear();
  int maxCls = mpp > 6 ? 4 : mpp > 3.5f ? 5 : mpp > 1.9f ? 6 : 7;
  static uint32_t* seen = (uint32_t*)big_alloc(sizeof(uint32_t) * 8192); int nseen = 0;   // 32 KB -> PSRAM
  for (int rr = r0; rr <= r1; rr++) for (int cc = c0; cc <= c1; cc++) {
    uint32_t b, e; if (!P.cell(rr, cc, b, e)) continue;
    for (uint32_t k = b; k < e; k++) {
      uint32_t sid = P.cellSeg(k);
      bool dup = false; for (int q = nseen - 1; q >= 0 && q > nseen - 400; q--) if (seen[q] == sid) { dup = true; break; }
      if (dup) continue; if (nseen < 8192) seen[nseen++] = sid;
      SegRec sr; P.seg(sid, sr); if (sr.cls > maxCls) continue;
      SegDraw d; d.off = (uint32_t)sp.size(); d.n = sr.npts; d.cls = sr.cls; d.name = sr.name; d.len = sr.len_dm / 10.f;
      for (uint16_t q = 0; q < sr.npts; q++) { LatLonE7 a = P.point(sr.geom_off + q); float sx, sy; X.p(a.lat, a.lon, sx, sy); sp.push_back(sx); sp.push_back(sy); }
      sd.push_back(d);
    }
  }
  static const float wm[8] = {24, 22, 18, 14, 11, 8, 5, 3}, wmin[8] = {4, 4, 3.5f, 3, 2.5f, 2, 1.3f, 1};
  auto widthPx = [&](int cls) { float v = wm[cls] / mpp; return v < wmin[cls] ? wmin[cls] : v > 26 ? 26 : v; };
  uint16_t fillC[8] = {pl.trunk, pl.trunk, pl.pri, pl.sec, pl.ter, pl.res, pl.minor, pl.minor};
  for (int pass = 0; pass < 2; pass++)
    for (int cls = 7; cls >= 0; cls--)
      for (auto& d : sd) if (d.cls == cls) {
        float wpx = widthPx(cls);
        if (pass == 0) c.polyline(&sp[d.off], d.n, wpx + (cls <= 5 ? 2.f : 1.2f), pl.casing);
        else c.polyline(&sp[d.off], d.n, wpx, fillC[cls]);
      }
  // tuyen duong
  if (R && R->valid()) {
    pts.clear();
    float sMin = s - 300, sMax = s + radius * 2;
    size_t i0 = std::lower_bound(R->ptS.begin(), R->ptS.end(), sMin) - R->ptS.begin();
    for (size_t i = i0 ? i0 - 1 : 0; i < R->pts.size() && R->ptS[i] <= sMax; i++) { float sx, sy; X.p(R->pts[i].lat, R->pts[i].lon, sx, sy); pts.push_back(sx); pts.push_back(sy); }
    int n = (int)pts.size() / 2;
    float rw = mpp < 2 ? 11 : mpp < 5 ? 9 : 7;
    c.polyline(pts.data(), n, rw + 4, pl.routeCase); c.polyline(pts.data(), n, rw, pl.route);
    // mui ten re tai nga re sap toi
    for (auto& m : R->man) if (m.s > s && m.type != M_ARRIVE) {
      std::vector<float> a;
      for (size_t i = 0; i < R->pts.size(); i++) if (R->ptS[i] >= m.s - 28 && R->ptS[i] <= m.s + 22) { float sx, sy; X.p(R->pts[i].lat, R->pts[i].lon, sx, sy); a.push_back(sx); a.push_back(sy); }
      int na = (int)a.size() / 2;
      if (na >= 2) {
        c.polyline(a.data(), na, 3.5f, hex(0xFFFFFF));
        float ex = a[2 * na - 2], ey = a[2 * na - 1], bx = a[2 * na - 4], by = a[2 * na - 3], dx = ex - bx, dy = ey - by, L = sqrtf(dx * dx + dy * dy);
        if (L > 0.1f) { dx /= L; dy /= L; float tri[6] = {ex + dx * 7, ey + dy * 7, ex - dy * 6, ey + dx * 6, ex + dy * 6, ey - dx * 6}; c.polyFill(tri, 3, hex(0xFFFFFF)); }
      }
      break;
    }
    // dich
    { float sx, sy; X.p(R->destLat, R->destLon, sx, sy); c.circle(sx, sy, 9, pl.red); c.circle(sx, sy, 4, hex(0xFFFFFF)); }
  }
  // ten duong (dung thang, co vien), tranh chong nhau
  struct Box { int x0, y0, x1, y1; }; static std::vector<Box> used; used.clear();
  std::vector<int> order; for (int i = 0; i < (int)sd.size(); i++) if (sd[i].name && sd[i].cls <= 5) order.push_back(i);
  std::sort(order.begin(), order.end(), [&](int a, int b) { return sd[a].cls != sd[b].cls ? sd[a].cls < sd[b].cls : sd[a].len > sd[b].len; });
  int placed = 0; char nm[64];
  for (int i : order) {
    if (placed >= 9) break;
    auto& d = sd[i]; uint32_t mi = d.off + (d.n / 2) * 2; float mx = sp[mi], my = sp[mi + 1];
    if (d.n >= 2 && (d.n % 2 == 0)) { mx = (sp[mi] + sp[mi - 2]) / 2; my = (sp[mi + 1] + sp[mi - 1]) / 2; }
    if (mx < x0 + 10 || mx > x0 + w - 10 || my < y0 + 10 || my > y0 + h - 10) continue;
    bool dupName = false; for (uint32_t q : segSeen) if (q == d.name) { dupName = true; break; }
    if (dupName) continue;
    P.name(d.name, nm, sizeof nm);
    int tw = c.textW(F16, nm); float segLenPx = d.len / mpp; if (segLenPx < tw * 0.6f) continue;
    Box b{(int)mx - tw / 2 - 3, (int)my - 11, (int)mx + tw / 2 + 3, (int)my + 11};
    if (b.x0 < x0 || b.x1 > x0 + w || b.y0 < y0 || b.y1 > y0 + h) continue;
    bool hit = false; for (auto& u : used) if (!(b.x1 < u.x0 || b.x0 > u.x1 || b.y1 < u.y0 || b.y0 > u.y1)) { hit = true; break; }
    if (hit) continue;
    if (fabsf(mx - X.cx) < 40 && fabsf(my - X.cy) < 40) continue;   // khong che xe
    used.push_back(b); placed++; segSeen.push_back(d.name);
    c.textHalo(F16, b.x0 + 3, b.y0 + 2, nm, pl.text, pl.halo);
  }
  // xe (mui ten) tai diem neo
  if (!(car && car[0] == 0 && car[1] == 0)) {   // car = {0,0}: khong ve xe (lop nen de luu dem)
    float cx = X.cx, cy = X.cy, ang = 0;
    if (car) { X.p(car[0], car[1], cx, cy); ang = carHeading - heading; }
    drawCar(c, cx, cy, ang, night);
  }
  c.noClip();
}

// ---------------- bieu tuong chi dan ----------------
void drawManIcon(Canvas& c, int x, int y, int sz, uint8_t type, uint8_t exitNo, uint16_t col, uint16_t dim) {
  float cx = x + sz * 0.5f, by = y + sz * 0.92f, t = sz * 0.13f;
  auto arrowTo = [&](float x1, float y1, float x2, float y2) {    // than + dau mui ten
    float dx = x2 - x1, dy = y2 - y1, L = sqrtf(dx * dx + dy * dy); dx /= L; dy /= L;
    float hl = sz * 0.22f, hw = sz * 0.2f, bx = x2 - dx * hl, by2 = y2 - dy * hl;
    c.line(x1, y1, bx, by2, t, col);
    float tri[6] = {x2, y2, bx - dy * hw, by2 + dx * hw, bx + dy * hw, by2 - dx * hw}; c.polyFill(tri, 3, col);
  };
  float mid = y + sz * 0.45f;
  switch (type) {
    case M_STRAIGHT: case M_DEPART: arrowTo(cx, by, cx, y + sz * 0.06f); break;
    case M_RIGHT: case M_LEFT: { float s = type == M_RIGHT ? 1 : -1; c.line(cx - s * sz * 0.15f, by, cx - s * sz * 0.15f, mid, t, col); arrowTo(cx - s * sz * 0.15f, mid, cx + s * sz * 0.42f, mid); break; }
    case M_SLIGHT_RIGHT: case M_SLIGHT_LEFT: case M_KEEP_RIGHT: case M_KEEP_LEFT: {
      float s = (type == M_SLIGHT_RIGHT || type == M_KEEP_RIGHT) ? 1 : -1;
      if (type == M_KEEP_RIGHT || type == M_KEEP_LEFT) c.line(cx, by - sz * 0.35f, cx - s * sz * 0.25f, y + sz * 0.1f, t * 0.6f, dim);
      c.line(cx, by, cx, by - sz * 0.35f, t, col); arrowTo(cx, by - sz * 0.35f, cx + s * sz * 0.3f, y + sz * 0.08f); break; }
    case M_SHARP_RIGHT: case M_SHARP_LEFT: { float s = type == M_SHARP_RIGHT ? 1 : -1; c.line(cx - s * sz * 0.2f, by, cx - s * sz * 0.2f, y + sz * 0.2f, t, col); arrowTo(cx - s * sz * 0.2f, y + sz * 0.2f, cx + s * sz * 0.35f, by - sz * 0.1f); break; }
    case M_UTURN: { c.line(cx + sz * 0.18f, by, cx + sz * 0.18f, y + sz * 0.35f, t, col); c.ring(cx, y + sz * 0.35f, sz * 0.18f, t, col, 270, 360); c.ring(cx, y + sz * 0.35f, sz * 0.18f, t, col, 0, 90);
      arrowTo(cx - sz * 0.18f, y + sz * 0.35f, cx - sz * 0.18f, by - sz * 0.02f); break; }
    case M_ROUNDABOUT: { c.ring(cx, mid, sz * 0.22f, t * 0.8f, col); c.line(cx, by, cx, mid + sz * 0.22f, t, col);
      char b[4]; snprintf(b, sizeof b, "%d", exitNo); c.text(F20B, (int)cx - c.textW(F20B, b) / 2, (int)mid - 12, b, col); arrowTo(cx + sz * 0.2f, mid - sz * 0.1f, cx + sz * 0.45f, y + sz * 0.1f); break; }
    case M_ARRIVE: { c.line(cx - sz * 0.2f, by, cx - sz * 0.2f, y + sz * 0.08f, t * 0.8f, col); float fl[6] = {cx - sz * 0.2f, y + sz * 0.08f, cx + sz * 0.35f, y + sz * 0.22f, cx - sz * 0.2f, y + sz * 0.38f}; c.polyFill(fl, 3, col); break; }
    default: break;
  }
}

static void fmtDist(float m, char* b, int n) {
  if (m >= 1000) snprintf(b, n, "%.1f km", m / 1000); else if (m >= 100) snprintf(b, n, "%d m", ((int)m + 5) / 10 * 10); else snprintf(b, n, "%d m", ((int)m + 2) / 5 * 5);
  for (char* p = b; *p; p++) if (*p == '.') *p = ',';
}

// ---------------- cot nut ben trai ----------------
static void drawBar(Canvas& c, const UiState& st, const Pal& pl) {
  c.rect(0, 0, BAR_W, SCR_H, pl.bar);
  static const char* lab[B_COUNT] = {"ĐẾN", "+", "−", "", "MENU", "SOS"};
  for (int i = 0; i < B_COUNT; i++) {
    Rect r = kBtn[i];
    uint16_t bg = i == B_SOS ? pl.red : (st.pressed == i ? pl.accent : pl.btn);
    c.roundRect(r.x + 5, r.y + 4, r.w - 10, r.h - 8, 9, bg);
    uint16_t tc = pl.btnTxt;
    const char* L = lab[i];
    if (i == B_DEST) {   // ghim dich
      // chi icon ghim (khong chu), to hon va nam giua nut
      float cx = r.x + r.w / 2.f, cy = r.y + r.h / 2.f - 6; c.circle(cx, cy, 11, tc);
      float tri[6] = {cx - 9.2f, cy + 6, cx + 9.2f, cy + 6, cx, cy + 21}; c.polyFill(tri, 3, tc); c.circle(cx, cy, 4.5f, bg);
    } else if (i == B_VIEW) {   // TUYEN <-> XE: xem toan bo quang duong / quay ve bam theo xe
      bool can = st.hasRoute; uint16_t ic = can ? tc : (st.night ? hex(0x5A606A) : hex(0x9AA0A8));
      float cx = r.x + r.w / 2.f, cy = r.y + 20;
      if (!st.overview) {   // bieu tuong tuyen: duong cong + co dich
        float pp[8] = {cx - 16, cy + 10, cx - 4, cy - 2, cx + 4, cy + 8, cx + 14, cy - 6};
        c.polyline(pp, 4, 4, ic); c.circle(cx - 16, cy + 10, 4, ic);
        c.line(cx + 14, cy - 6, cx + 14, cy - 16, 2.5f, ic); float fl[6] = {cx + 14, cy - 16, cx + 24, cy - 12, cx + 14, cy - 8}; c.polyFill(fl, 3, ic);
      } else { float tri[8] = {cx, cy - 13, cx + 10, cy + 11, cx, cy + 5, cx - 10, cy + 11}; c.polyFill(tri, 4, st.night ? hex(0xFFB300) : hex(0xFF7043)); }   // mui ten xe nho
      const char* t = st.overview ? "XE" : "TUYẾN";
      c.text(F16, r.x + (r.w - c.textW(F16, t)) / 2, r.y + r.h - 25, t, ic);
    } else if (i == B_ZOOM_IN || i == B_ZOOM_OUT) {   // + / - kem so lan da bam / 3
      int used = i == B_ZOOM_IN ? (st.zoomStep > 0 ? st.zoomStep : 0) : (st.zoomStep < 0 ? -st.zoomStep : 0);
      bool full = used >= 5; uint16_t ic = full ? (st.night ? hex(0x5A606A) : hex(0x9AA0A8)) : tc;
      float cx = r.x + r.w / 2.f, cy = r.y + r.h / 2.f - 7;
      c.line(cx - 11, cy, cx + 11, cy, 4.5f, ic); if (i == B_ZOOM_IN) c.line(cx, cy - 11, cx, cy + 11, 4.5f, ic);
      char nb[8]; snprintf(nb, sizeof nb, "%d/5", used);
      c.text(F16, (int)cx - c.textW(F16, nb) / 2, (int)cy + 12, nb, used ? (full ? hex(0xFF8A3D) : hex(0x8FD4B0)) : hex(0xA8ADB5));
    } else if (i == B_SOS) {
      c.text(F28B, r.x + (r.w - c.textW(F28B, L)) / 2, r.y + 9, L, hex(0xFFFFFF));
      c.text(F16, r.x + (r.w - c.textW(F16, "giữ 3 giây")) / 2, r.y + 36, "giữ 3 giây", hex(0xFFE0E0));
      if (st.sosState == 4) c.ring(r.x + r.w / 2.f, r.y + r.h / 2.f, 24, 5, hex(0xFFFFFF), 0, 360 * st.sosHold);
    } else c.text(i == B_MENU ? F16 : F20B, r.x + (r.w - c.textW(i == B_MENU ? F16 : F20B, L)) / 2, r.y + r.h / 2 - 10, L, tc);
  }
}

static void drawStatus(Canvas& c, const UiState& st, const Pal& pl, int y) {
  int x0 = BAR_W, w = SCR_W - BAR_W;
  c.rect(x0, y, w, SCR_H - y, pl.bar);
  char b[48];
  // do nghieng xe (thay cho toc do): vang tu 40 do, do tu 63 do (nguong bao nga)
  if (st.tiltDeg >= 0) snprintf(b, sizeof b, "%d°", st.tiltDeg); else snprintf(b, sizeof b, "--°");
  { uint16_t tc = st.tiltDeg >= 63 ? pl.red : st.tiltDeg >= 40 ? hex(0xF5C518) : pl.barTxt;
    c.roundRect(x0 + 3, y + 3, TILT_BTN_W - 6, SCR_H - y - 6, 8, st.night ? hex(0x2A2F36) : hex(0x3A4048));   // nen nut: bam = dat 0 do
    int sw = c.text(F28B, x0 + 10, y + 1, b, tc); c.text(F16, x0 + 14 + sw, y + 12, "nghiêng", hex(0xA8ADB5)); }
  // giua: ngay gio (luon hien) + quang duong con lai (khi co tuyen) -> 2 dong
  static const char* TH[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
  char ck[40];
  if (st.clockOk) snprintf(ck, sizeof ck, "%02d:%02d · %s %02d/%02d/%04d", st.clockH, st.clockM, TH[st.wday % 7], st.dateD, st.dateMo, st.dateY);
  else snprintf(ck, sizeof ck, "--:-- · chưa có giờ");
  int mx = x0 + 118, mw = SCR_W - 72 - mx;
  if (st.hasRoute) {
    char d[16]; fmtDist(st.remainM, d, sizeof d);
    int eta = st.clockH * 60 + st.clockM + (int)(st.remainS / 60 + 0.5f);
    snprintf(b, sizeof b, "%s · %d phút · đến %02d:%02d", d, (int)(st.remainS / 60 + 0.5f), (eta / 60) % 24, eta % 60);
    if (c.textW(F16, b) > mw) snprintf(b, sizeof b, "%s · %d phút · %02d:%02d", d, (int)(st.remainS / 60 + 0.5f), (eta / 60) % 24, eta % 60);
    c.textFit(F16, mx, y + 1, ck, pl.barTxt, mw);
    c.textFit(F16, mx, y + 20, b, hex(0xA8ADB5), mw);
  } else c.textFit(F16, mx, y + 11, ck, pl.barTxt, mw);
  // trang thai goc phai: Bluetooth (dien thoai) + song GPS + CAN (hop cam bien)
  int sx = SCR_W - 66, cyb = y + 20;   // chi bieu tuong, khong chu / so ve tinh
  uint16_t dim = st.night ? hex(0x4A505A) : hex(0x6B7280);
  {   // Bluetooth: xanh = da ghep noi voi dien thoai
    uint16_t bc = st.phoneOk ? hex(0x2D8CFF) : dim; float bx = sx + 7;
    c.line(bx, cyb - 10, bx, cyb + 10, 2.2f, bc);
    c.line(bx, cyb - 10, bx + 6, cyb - 5, 2.2f, bc); c.line(bx + 6, cyb - 5, bx - 5, cyb + 5, 2.2f, bc);
    c.line(bx, cyb + 10, bx + 6, cyb + 5, 2.2f, bc); c.line(bx + 6, cyb + 5, bx - 5, cyb - 5, 2.2f, bc);
  }
  {   // GPS: 4 vach + so ve tinh. Co vi tri: xanh/vang; chua co nhung dang bat song: 1 vach cam; khong song: gach do
    int nb = gpsBars(st.gpsOk, st.sats, st.hdop, st.skyStrong);
    uint16_t on = !st.gpsOk ? hex(0xFF8A3D) : nb >= 3 ? pl.green : hex(0xF5C518);
    int gx = sx + 20, base = cyb + 9;
    for (int k = 0; k < 4; k++) { int hh = 5 + k * 4; c.rect(gx + k * 6, base - hh, 4, hh, k < nb ? on : dim); }
    if (!nb) { c.line(gx, base - 17, gx + 22, base + 1, 2.5f, pl.red); }
  }
  c.circle(SCR_W - 10, cyb, 4.5f, st.canOk ? pl.green : pl.red);   // CAN: hop cam bien duoi yen
}

static void drawBanner(Canvas& c, const UiState& st, const Pal& pl) {
  int x0 = BAR_W, w = SCR_W - BAR_W, h = 78;
  c.rect(x0, 0, w, h, pl.banner);
  if (!st.hasRoute) {
    c.textFit(F20B, x0 + 14, 14, st.idle1 ? st.idle1 : "Chưa có điểm đến", pl.bannerTxt, w - 28 - PWR_BTN);
    c.textFit(F16, x0 + 14, 46, st.idle2 ? st.idle2 : "Bấm ĐẾN, hoặc gửi điểm đến từ điện thoại", hex(0xBFE3CF), w - 28);
    return;
  }
  drawManIcon(c, x0 + 8, 7, 64, st.manType, st.exitNo, hex(0xFFFFFF), hex(0x6FA88A));
  char d[16]; fmtDist(st.distNext, d, sizeof d);
  if (st.manType == M_ARRIVE && st.distNext < 15) strcpy(d, "Đã tới");
  else if (st.manType != M_ARRIVE && st.distNext < 1) strcpy(d, "Ngay đây");   // dang qua cho re, chua xac nhan da re
  c.text(F40B, x0 + 82, 0, d, pl.bannerTxt);
  char line[96];
  if (st.manType == M_ROUNDABOUT) snprintf(line, sizeof line, "Vòng xoay, lối ra thứ %d %s", st.exitNo, st.street);
  else if (st.manType == M_ARRIVE) snprintf(line, sizeof line, "Điểm đến ở phía trước");
  else snprintf(line, sizeof line, "%s %s%s", manText(st.manType), st.street[0] && strncmp(st.street, "hướng ", 9) ? "vào " : "", st.street);
  c.textFit(F20B, x0 + 84, 48, line, pl.bannerTxt, w - 96);
  if (st.thenType != 255) {   // re tiep ngay sau
    int rx = SCR_W - 74 - PWR_BTN - 4;   // chua cho nut tat man hinh o goc phai
    c.roundRect(rx, 6, 68, 40, 8, hex(0x0A3A24));
    c.text(F16, rx + 4, 16, "rồi", hex(0xBFE3CF)); drawManIcon(c, rx + 34, 9, 32, st.thenType, 0, hex(0xFFFFFF), hex(0x6FA88A));
  }
}

static void drawSos(Canvas& c, const UiState& st, const Pal& pl) {
  int x0 = BAR_W, w = SCR_W - BAR_W;
  bool red = st.sosState == 1;
  c.rect(x0, 0, w, SCR_H, red ? hex(0xB71C1C) : st.sosState == 2 ? hex(0x8E2A0B) : hex(0x1B5E20));
  char b[96];
  if (st.sosState == 1) {
    c.text(F28B, x0 + 20, 12, st.sosReason ? "SOS chủ động" : "Phát hiện ngã xe!", hex(0xFFFFFF));
    if (st.sosSending) {
      c.text(F20B, x0 + 20, 56, "Đang gửi SOS qua điện thoại...", hex(0xFFFFFF));
      c.textFit(F16, x0 + 20, 90, st.contact[0] ? st.contact : "Người thân trong app", hex(0xFFD7D7), w - 40);
    } else {
      snprintf(b, sizeof b, "Sẽ gửi SOS + vị trí cho %s sau:", st.contact[0] ? st.contact : "người thân");
      c.textFit(F16, x0 + 20, 52, b, hex(0xFFD7D7), w - 40);
      snprintf(b, sizeof b, "%d", st.sosCount); c.text(F40B, x0 + w / 2 - c.textW(F40B, b) / 2, 92, b, hex(0xFFFFFF));
    }
    c.roundRect(x0 + 30, 170, w - 60, 120, 16, hex(0xFFFFFF));
    c.text(F40B, x0 + w / 2 - c.textW(F40B, "TÔI ỔN - HỦY") / 2, 200, "TÔI ỔN - HỦY", hex(0xB71C1C));
    c.text(F16, x0 + w / 2 - c.textW(F16, "chạm vào đây") / 2, 252, "chạm vào đây", hex(0x7A1C1C));
  } else if (st.sosState == 2) {
    snprintf(b, sizeof b, "Đã gửi SOS%s%s", st.sosSentAt[0] ? " lúc " : "", st.sosSentAt);
    c.text(F28B, x0 + 20, 16, b, hex(0xFFFFFF));
    snprintf(b, sizeof b, "Tin nhắn + vị trí đã gửi cho %s", st.contact[0] ? st.contact : "người thân");
    c.textFit(F16, x0 + 20, 58, b, hex(0xFFE3D6), w - 40);
    c.text(F16, x0 + 20, 84, "Khi đã an toàn: chạm nút dưới để báo lại.", hex(0xFFE3D6));
    c.roundRect(x0 + 30, 170, w - 60, 120, 16, hex(0xFFFFFF));
    c.text(F28B, x0 + w / 2 - c.textW(F28B, "TÔI ĐÃ AN TOÀN") / 2, 206, "TÔI ĐÃ AN TOÀN", hex(0x8E2A0B));
    c.text(F16, x0 + w / 2 - c.textW(F16, "chạm để kết thúc SOS") / 2, 250, "chạm để kết thúc SOS", hex(0x7A3A1C));
  } else {
    c.text(F28B, x0 + 20, 30, "Đã hủy SOS", hex(0xFFFFFF));
    c.text(F16, x0 + 20, 76, "Không gửi tin nhắn nào.", hex(0xD7FFD9));
  }
  (void)pl;
}

static void drawList(Canvas& c, const UiState& st, const Pal& pl, const char* title) {
  int x0 = BAR_W, w = SCR_W - BAR_W;
  c.rect(x0, 0, w, SCR_H, pl.bg);
  c.rect(x0, 0, w, 44, pl.bar); c.text(F20B, x0 + 14, 9, title, pl.barTxt);
  c.roundRect(SCR_W - 96, 6, 88, 32, 8, pl.btn); c.text(F16, SCR_W - 80, 12, "Đóng ✕", pl.btnTxt);
  if (st.page == PG_DEST) {
    // 10 O SO (ten diem xem tren app): o sang = co diem, o vien mo = trong. Cham so -> bang xac nhan ten.
    const int tw = (w - 16 - 4 * 8) / 5, th = 92, gy = 54;
    int nHas = 0;
    for (int i = 0; i < 10; i++) {
      bool has = st.slots && i < st.nSlots && st.slots[i].has; nHas += has;
      int x = x0 + 8 + (i % 5) * (tw + 8), y = gy + (i / 5) * (th + 8);
      bool pr = st.pressCode == 200 + i;
      uint16_t bg = has ? (pr ? hex(0x2B5C94) : hex(0x1D3A5F)) : (st.night ? hex(0x161C24) : hex(0xE6EAF0));
      c.roundRect(x, y, tw, th, 10, bg);
      char nb[4]; snprintf(nb, sizeof nb, "%d", i + 1);
      uint16_t nc = has ? hex(0xFFFFFF) : (st.night ? hex(0x4A5A6B) : hex(0x9AA3AE));
      c.text(F40B, x + (tw - c.textW(F40B, nb)) / 2, y + 14, nb, nc);
      const char* sub = has ? (st.slots[i].km[0] ? st.slots[i].km : " ") : "trống";
      c.text(F16, x + (tw - c.textW(F16, sub)) / 2, y + 64, sub, has ? hex(0xA7F3D0) : nc);
    }
    char hb[72];
    if (nHas) snprintf(hb, sizeof hb, "%d điểm trên thẻ · tên điểm xem trên app", nHas);
    else snprintf(hb, sizeof hb, "Chưa có điểm. App > Điểm đến > Chép vào thẻ");
    c.textFit(F16, x0 + 12, gy + 2 * (th + 8) + 6, hb, hex(0x6B7280), w - 24);
    if (st.confirmSlot >= 0 && st.slots && st.confirmSlot < st.nSlots) {
      const SlotItem& s = st.slots[st.confirmSlot];
      c.rect(x0, 44, w, SCR_H - 44, st.night ? hex(0x05090E) : hex(0x1F2933));
      int bx = x0 + 14, bw = w - 28, by = 62, bh = 230;
      c.roundRect(bx, by, bw, bh, 14, hex(0x172331));
      c.roundRect(bx + 14, by + 14, 56, 56, 12, hex(0x2563EB));
      char nb[4]; snprintf(nb, sizeof nb, "%d", st.confirmSlot + 1);
      c.text(F40B, bx + 14 + (56 - c.textW(F40B, nb)) / 2, by + 20, nb, hex(0xFFFFFF));
      snprintf(hb, sizeof hb, "Điểm %d là", st.confirmSlot + 1); c.text(F16, bx + 84, by + 16, hb, hex(0x9FB0C2));
      c.textFit(F20B, bx + 84, by + 40, s.name, hex(0xFFFFFF), bw - 98);
      if (s.km[0]) { snprintf(hb, sizeof hb, "Cách khoảng %s (đường chim bay)", s.km); c.textFit(F16, bx + 14, by + 90, hb, hex(0x9FB0C2), bw - 28); }
      c.text(F16, bx + 14, by + 116, "Đúng nơi muốn đến?", hex(0xE6EDF3));
      int bw2 = (bw - 14 * 3) / 2, yb = by + bh - 70;
      c.roundRect(bx + 14, yb, bw2, 56, 10, st.pressCode == 251 ? hex(0x3A4D63) : hex(0x243446));
      c.text(F20B, bx + 14 + (bw2 - c.textW(F20B, "Không phải")) / 2, yb + 16, "Không phải", hex(0xE6EDF3));
      c.roundRect(bx + 28 + bw2, yb, bw2, 56, 10, st.pressCode == 250 ? hex(0x16A34A) : hex(0x22C55E));
      c.text(F20B, bx + 28 + bw2 + (bw2 - c.textW(F20B, "Đúng, đi")) / 2, yb + 16, "Đúng, đi", hex(0x052E14));
    }
  } else if (st.page == PG_MAPS) {
    char b[96];
    snprintf(b, sizeof b, "Thẻ nhớ còn trống: %u MB", (unsigned)st.freeMB); c.text(F16, x0 + 14, 52, b, pl.text);
    if (st.mapPages > 1) {                    // lat trang: < 1/4 >
      snprintf(b, sizeof b, "%d/%d", st.mapPage + 1, st.mapPages);
      c.roundRect(SCR_W - 178, 44, 44, 30, 8, pl.btn); c.text(F20B, SCR_W - 162, 47, "<", pl.btnTxt);
      c.text(F16, SCR_W - 124, 50, b, pl.text);
      c.roundRect(SCR_W - 74, 44, 44, 30, 8, pl.btn); c.text(F20B, SCR_W - 58, 47, ">", pl.btnTxt);
    }
    for (int i = 0; i < st.nMaps && i < 3; i++) {
      int y = 76 + i * 58; c.roundRect(x0 + 8, y, w - 16, 52, 8, st.night ? hex(0x252A33) : hex(0xFFFFFF));
      c.text(F20B, x0 + 18, y + 4, st.maps[i].name, pl.text);
      snprintf(b, sizeof b, "%u MB · cập nhật %s%s", st.maps[i].mb, st.maps[i].date, st.maps[i].active ? " · đang dùng" : "");
      c.text(F16, x0 + 18, y + 29, b, hex(0x6B7280));
      bool conf = st.confirmDel == i;
      c.roundRect(SCR_W - 82, y + 9, 66, 34, 8, conf ? hex(0xFF6F00) : pl.red);
      const char* L = conf ? "Chắc?" : "Xóa"; c.text(F16, SCR_W - 49 - c.textW(F16, L) / 2, y + 16, L, hex(0xFFFFFF));
    }
    c.roundRect(x0 + 8, 254, w - 16, 58, 10, st.wifiOn ? pl.green : pl.accent);
    c.text(F20B, x0 + 20, 259, st.wifiOn ? "Wi-Fi bản đồ: ĐANG BẬT" : "Bật Wi-Fi để nhận bản đồ", hex(0xFFFFFF));
    c.textFit(F16, x0 + 20, 287, st.wifiOn ? st.wifiInfo : "Chạm để bật, rồi mở app > Bản đồ > Chép", hex(0xEAF2FF), w - 40);
  } else if (st.page == PG_MENU) {
    static const char* def[] = {"Giao diện: Tự động", "Độ sáng: Tự động", "Âm báo rẽ: Bật", "Bản đồ trên thẻ nhớ", "Hủy dẫn đường"};
    for (int i = 0; i < 5; i++) {
      const char* L = st.menu[i] ? st.menu[i] : def[i];
      int y = 50 + i * 53; bool pr = st.pressCode == 400 + i;
      uint16_t bg = st.night ? hex(0x252A33) : hex(0xFFFFFF), bgP = st.night ? hex(0x3A4250) : hex(0xD6E4F5);
      c.roundRect(x0 + 8, y, w - 16, 47, 8, pr ? bgP : bg);
      if (i == 0) {   // Giao dien: 3 o chon thang (khong phai bam vong) -> 1 cham la xong
        c.text(F20B, x0 + 18, y + 11, "Giao diện", pl.text);
        static const char* opt[3] = {"Tự động", "Ngày", "Đêm"};
        for (int k = 0; k < 3; k++) {
          int sx = MENU_SEG_X + k * MENU_SEG_W, sel = st.theme == k, prk = st.pressCode == 410 + k;
          uint16_t f = sel ? pl.accent : prk ? bgP : (st.night ? hex(0x1B1F26) : hex(0xEEF1F5));
          c.roundRect(sx + 2, y + 5, MENU_SEG_W - 4, 37, 7, f);
          c.text(F16, sx + MENU_SEG_W / 2 - c.textW(F16, opt[k]) / 2, y + 14, opt[k], sel ? hex(0xFFFFFF) : pl.text);
        }
        continue;
      }
      c.textFit(F20B, x0 + 18, y + 11, L, i == 4 ? (st.hasRoute ? pl.red : hex(0x9AA0A6)) : pl.text, w - 40);
    }
  }
}

int gpsBars(bool fix, int sats, float hdop, int strong) {
  if (!fix) return strong > 0 ? 1 : 0;   // chua co vi tri nhung dang bat duoc song ve tinh: 1 vach (cam)
  if (sats >= 8 && hdop < 1.5f) return 4;
  if (sats >= 6 && hdop < 2.5f) return 3;
  return 2;   // co vi tri nhung it ve tinh / sai so lon
}

static void drawStandby(Canvas& c, const UiState& st) {
  c.noClip(); c.rect(0, 0, SCR_W, SCR_H, hex(0x0B0D10));
  int cy = 112;
  if (st.clockOk) {
    char tb[8]; snprintf(tb, sizeof tb, "%02d:%02d", st.clockH, st.clockM);
    c.text(F40B, (SCR_W - c.textW(F40B, tb)) / 2, 22, tb, hex(0xE8EAED));
    static const char* wd[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
    char db[32]; snprintf(db, sizeof db, "%s %02d/%02d/%04d", wd[st.wday % 7], st.dateD, st.dateMo, st.dateY);
    c.text(F16, (SCR_W - c.textW(F16, db)) / 2, 74, db, hex(0x9AA0A6));
    cy = 168;
  }
  float cx = SCR_W / 2.f;
  // vong tien do khi dang giu + bieu tuong nguon
  c.ring(cx, cy, 46, 6, hex(0x2A2F36));
  if (st.wakeHold > 0) c.ring(cx, cy, 46, 6, hex(0x2E7D32), 0, 360.f * (st.wakeHold > 1 ? 1 : st.wakeHold));
  uint16_t ic = st.wakeHold > 0 ? hex(0x66BB6A) : hex(0xBDC1C6);
  c.ring(cx, cy + 2, 20, 5, ic, 40, 320); c.line(cx, cy - 22, cx, cy - 2, 5, ic);
  const char* m = st.wakeHold > 0 ? "Giữ tiếp..." : "Giữ 3 giây để bật màn hình";
  c.text(F20B, (SCR_W - c.textW(F20B, m)) / 2, cy + 62, m, hex(0xE8EAED));
  if (st.hasRoute) { const char* n = "Đang dẫn đường (chạy nền)"; c.text(F16, (SCR_W - c.textW(F16, n)) / 2, cy + 96, n, hex(0x81C995)); }
}

// Xem toan tuyen (nut TUYEN): khung nhin CO DINH (huong Bac len tren) bao toan bo quang duong con lai.
// Ve ban do nen 1 lan vao bo dem PSRAM; cac khung sau chi chep lai nen + ve mui ten xe -> muot, khong doc the nho.
// Chi ve lai nen khi: doi tuyen / tinh lai duong, doi ngay-dem, hoac xe chay ra sat mep khung.
// Zoom rat xa (toan tuyen dai): KHONG doc luoi chi tiet (hang chuc MB tren the -> treo), chi ve lop duong lon ovw.bin
// (nap 1 lan vao PSRAM) + tuyen.
static void drawOvwMap(Canvas& c, Package& P, int x0, int y0, int w, int h, int32_t lat, int32_t lon, float mpp, const Route* R, bool night) {
  Pal pl = night ? palNight() : palDay();
  c.clip(x0, y0, x0 + w, y0 + h); c.rect(x0, y0, w, h, pl.bg);
  Xf X; X.lat0 = lat * 1e-7; X.lon0 = lon * 1e-7; X.kx = 111320.0 * cos(X.lat0 * 3.14159265 / 180); X.ky = 110574.0;
  X.cs = 1; X.sn = 0; X.mpp = mpp; X.cx = x0 + w * 0.5f; X.cy = y0 + h * 0.5f;
  struct OvH { uint32_t off; uint16_t n; uint8_t cls; int32_t la0, la1, lo0, lo1; };
  static OvH* H = nullptr; static LatLonE7* PT = nullptr; static uint32_t nH = 0, kKey = 0xFFFFFFFFu;
  uint32_t key = P.numOvw * 2654435761u ^ P.numSeg;
  if (key != kKey) {
    if (H) free(H); if (PT) free(PT); H = nullptr; PT = nullptr; nH = 0; kKey = key;
    uint32_t n = P.numOvw, np = 0;
    if (n) H = (OvH*)big_alloc(sizeof(OvH) * n);
    for (uint32_t i = 0; H && i < n; i++) { uint32_t off, nm; uint16_t k; uint8_t cls; P.ovw(i, off, nm, k, cls); H[i].off = off; H[i].n = k; H[i].cls = cls; if (off + k > np) np = off + k; }
    if (H && np) PT = (LatLonE7*)big_alloc(sizeof(LatLonE7) * np);
    if (H && PT) {
      for (uint32_t q = 0; q < np; q++) PT[q] = P.ovwPoint(q);
      for (uint32_t i = 0; i < n; i++) { OvH& o = H[i]; o.la0 = o.lo0 = INT32_MAX; o.la1 = o.lo1 = INT32_MIN;
        for (uint16_t q = 0; q < o.n; q++) { const LatLonE7& a = PT[o.off + q]; o.la0 = a.lat < o.la0 ? a.lat : o.la0; o.la1 = a.lat > o.la1 ? a.lat : o.la1; o.lo0 = a.lon < o.lo0 ? a.lon : o.lo0; o.lo1 = a.lon > o.lo1 ? a.lon : o.lo1; } }
      nH = n;
    }
  }
  int32_t dLa = (int32_t)(h * 0.5f * mpp / 110574.0 / 1e-7) + 1, dLo = (int32_t)(w * 0.5f * mpp / X.kx / 1e-7) + 1;
  int maxCls = mpp > 40 ? 2 : mpp > 15 ? 3 : 4;
  static const float wd[5] = {3.5f, 3.5f, 3, 2.2f, 1.6f};
  uint16_t fillC[5] = {pl.trunk, pl.trunk, pl.pri, pl.sec, pl.ter};
  static std::vector<float> v;
  for (int cls = maxCls; cls >= 0; cls--)
    for (uint32_t i = 0; i < nH; i++) {
      const OvH& o = H[i]; if (o.cls != cls || o.n < 2) continue;
      if (o.la1 < lat - dLa || o.la0 > lat + dLa || o.lo1 < lon - dLo || o.lo0 > lon + dLo) continue;
      v.clear(); for (uint16_t q = 0; q < o.n; q++) { float sx, sy; X.p(PT[o.off + q].lat, PT[o.off + q].lon, sx, sy); v.push_back(sx); v.push_back(sy); }
      c.polyline(v.data(), o.n, wd[cls], fillC[cls]);
    }
  if (R && R->valid()) {
    v.clear(); for (size_t i = 0; i < R->pts.size(); i++) { float sx, sy; X.p(R->pts[i].lat, R->pts[i].lon, sx, sy); v.push_back(sx); v.push_back(sy); }
    c.polyline(v.data(), (int)R->pts.size(), 9, pl.routeCase); c.polyline(v.data(), (int)R->pts.size(), 6, pl.route);
  }
  c.noClip();
}

static void drawOverview(Canvas& c, Package& P, const UiState& st, int mapY, int mapH) {
  const nav::Route& R = *st.route; const int vw = SCR_W - BAR_W, m = 30;
  static uint16_t* cache = nullptr; static bool valid = false, kNight = false;
  static const void* kRoute = nullptr; static float kTotal = -1; static size_t kN = 0;
  static int32_t cLat = 0, cLon = 0; static float cMpp = 1;
  if (!cache) cache = (uint16_t*)big_alloc((size_t)vw * mapH * 2);
  const double ky = 110574.0;
  auto toScr = [&](int32_t la, int32_t lo, float& sx, float& sy) {
    double kx = 111320.0 * cos(cLat * 1e-7 * 3.14159265 / 180);
    sx = BAR_W + vw * 0.5f + (float)((lo - cLon) * 1e-7 * kx / cMpp); sy = mapY + mapH * 0.5f - (float)((la - cLat) * 1e-7 * ky / cMpp); };
  bool refit = !valid || kRoute != (const void*)&R || kTotal != R.total || kN != R.pts.size();
  if (!refit) { float sx, sy; toScr(st.lat, st.lon, sx, sy); refit = sx < BAR_W + 12 || sx > SCR_W - 12 || sy < mapY + 12 || sy > mapY + mapH - 12; }
  if (refit) {   // khung bao: xe + phan tuyen con lai
    double kx = 111320.0 * cos(st.lat * 1e-7 * 3.14159265 / 180);
    float mnx = 0, mxx = 0, mny = 0, mxy = 0;
    for (size_t k = 0; k < R.pts.size(); k++) {
      if (R.ptS[k] < st.s - 1) continue;
      float x = (float)((R.pts[k].lon - st.lon) * 1e-7 * kx), y = (float)((R.pts[k].lat - st.lat) * 1e-7 * ky);
      mnx = x < mnx ? x : mnx; mxx = x > mxx ? x : mxx; mny = y < mny ? y : mny; mxy = y > mxy ? y : mxy;
    }
    float fm = fmaxf((mxx - mnx) / (vw - 2 * m), (mxy - mny) / (mapH - 2 * m));
    cMpp = fm < kZoomMpp[1] ? kZoomMpp[1] : fm;
    cLat = st.lat + (int32_t)(((mny + mxy) / 2) / ky / 1e-7); cLon = st.lon + (int32_t)(((mnx + mxx) / 2) / kx / 1e-7);
    kRoute = &R; kTotal = R.total; kN = R.pts.size(); valid = false;
  }
  if (!valid || kNight != st.night) {
    int32_t nocar[2] = {0, 0};
    if (cMpp > 6.5f) drawOvwMap(c, P, BAR_W, mapY, vw, mapH, cLat, cLon, cMpp, &R, st.night);
    else drawMap(c, P, BAR_W, mapY, vw, mapH, cLat, cLon, 0, cMpp, &R, st.s, st.night, 0.5f, nocar, 0);
    if (cache) { for (int yy = 0; yy < mapH; yy++) memcpy(cache + (size_t)yy * vw, c.px + (size_t)(mapY + yy) * c.w + BAR_W, (size_t)vw * 2); valid = true; }
    kNight = st.night;
  } else for (int yy = 0; yy < mapH; yy++) memcpy(c.px + (size_t)(mapY + yy) * c.w + BAR_W, cache + (size_t)yy * vw, (size_t)vw * 2);
  float sx, sy; toScr(st.lat, st.lon, sx, sy);
  c.clip(BAR_W, mapY, SCR_W, mapY + mapH); drawCar(c, sx, sy, st.heading, st.night); c.noClip();
  const char* t = "Toàn tuyến"; int tw = c.textW(F16, t) + 14;
  c.roundRect(BAR_W + 6, mapY + 6, tw, 24, 6, hex(0x202124)); c.text(F16, BAR_W + 13, mapY + 8, t, hex(0xFFFFFF));
}

// Thong bao noi: tu xuong dong (toi da 3 dong) cho vua be ngang ban do, khong tran ra ngoai man hinh.
// '\n' trong chuoi = xuong dong chu dong. bottom = mep duoi cua khung.
static void drawToast(Canvas& c, const char* msg, int bottom) {
  const int maxW = SCR_W - BAR_W - 24 - 28;   // be ngang chu toi da (tru le 14 px moi ben)
  char lines[3][96]; int nl = 0; char cur[96] = ""; int cl = 0;
  const char* p = msg;
  auto flush = [&]() { if (nl < 3) { memcpy(lines[nl], cur, cl + 1); nl++; } cl = 0; cur[0] = 0; };
  while (*p && nl < 3) {
    if (*p == '\n') { flush(); p++; continue; }
    const char* q = p; while (*q && *q != ' ' && *q != '\n') q++;   // 1 tu
    int wl = (int)(q - p); char trial[96]; int tl = 0;
    if (cl) { memcpy(trial, cur, cl); trial[cl] = ' '; tl = cl + 1; }
    if (tl + wl > 94) wl = 94 - tl;
    memcpy(trial + tl, p, wl); tl += wl; trial[tl] = 0;
    if (cl && c.textW(F20B, trial) > maxW) { flush(); continue; }   // tu nay sang dong moi
    memcpy(cur, trial, tl + 1); cl = tl; p = q; while (*p == ' ') p++;
  }
  if (cl && nl < 3) flush();
  if (!nl) return;
  int tw = 0; for (int i = 0; i < nl; i++) { int w = c.textW(F20B, lines[i]); tw = w > tw ? w : tw; }
  tw = (tw > maxW ? maxW : tw) + 28; int th = 12 + nl * 28, tx = BAR_W + (SCR_W - BAR_W - tw) / 2, ty = bottom - th;
  c.roundRect(tx, ty, tw, th, 10, hex(0x202124));
  for (int i = 0; i < nl; i++) c.textFit(F20B, tx + (tw - (c.textW(F20B, lines[i]) > maxW ? maxW : c.textW(F20B, lines[i]))) / 2, ty + 6 + i * 28, lines[i], hex(0xFFFFFF), maxW);
}

void drawScreen(Canvas& c, Package* P, const UiState& st) {
  if (st.standby) { drawStandby(c, st); return; }
  Pal pl = st.night ? palNight() : palDay();
  c.noClip();
  if (st.page == PG_MAP) {
    int mapY = 78, mapH = SCR_H - 78 - 40;
    int zs = st.zoomStep < -5 ? -5 : st.zoomStep > 5 ? 5 : st.zoomStep;
    float mpp = kZoomMpp[st.zoom < 0 ? 0 : st.zoom > 6 ? 6 : st.zoom] * kZoomStep[zs + 5];
    mpp = mpp < 0.25f ? 0.25f : mpp > 6.5f ? 6.5f : mpp;   // gioi han: xa hon nua thi phai doc qua nhieu duong -> giat
    if (P && st.overview && st.hasRoute && st.route && st.route->pts.size() >= 2) drawOverview(c, *P, st, mapY, mapH);
    else if (P) drawMap(c, *P, BAR_W, mapY, SCR_W - BAR_W, mapH, st.lat, st.lon, st.heading, mpp, st.route, st.s, st.night, 0.74f);
    drawBanner(c, st, pl);
    {   // nut TAT MAN HINH (bieu tuong nguon) goc phai tren
      int bx = SCR_W - PWR_BTN - 4, by = 4; bool pr = st.pressCode == 600;
      c.roundRect(bx, by, PWR_BTN, PWR_BTN, 10, pr ? hex(0xC62828) : hex(0x0A3A24));
      float cx = bx + PWR_BTN / 2.f, cy = by + PWR_BTN / 2.f + 1;
      c.ring(cx, cy, 12, 3.5f, hex(0xFFFFFF), 40, 320); c.line(cx, cy - 15, cx, cy - 3, 3.5f, hex(0xFFFFFF));
    }
    drawStatus(c, st, pl, SCR_H - 40);
    if (st.timedWarn) { c.roundRect(BAR_W + 8, mapY + 6, c.textW(F16, "Có đường cấm theo giờ: đang bỏ qua") + 16, 26, 6, hex(0xFFB300)); c.text(F16, BAR_W + 16, mapY + 9, "Có đường cấm theo giờ: đang bỏ qua", hex(0x202124)); }
    if (st.toast) drawToast(c, st.toast, mapY + mapH - 12);
    if (st.sosState == 4) {   // dang giu nut SOS
      char hb[48]; int left = (int)ceilf(3.f * (1.f - st.sosHold)); snprintf(hb, sizeof hb, "Giữ thêm %d giây để gọi SOS", left < 1 ? 1 : left);
      int tw = c.textW(F20B, hb) + 28, tx = BAR_W + (SCR_W - BAR_W - tw) / 2;
      c.roundRect(tx, mapY + mapH - 52, tw, 40, 10, pl.red); c.text(F20B, tx + 14, mapY + mapH - 46, hb, hex(0xFFFFFF));
    }
    if (!P && !st.pairCode) {   // chua co ban do: nen trong + huong dan
      c.rect(BAR_W, mapY, SCR_W - BAR_W, mapH, st.night ? hex(0x14171C) : hex(0xE9E5DC));
      const char* a = "Thẻ nhớ chưa có bản đồ vùng này"; const char* b2 = "App điện thoại > Bản đồ > Chép sang màn hình";
      c.text(F20B, BAR_W + (SCR_W - BAR_W - c.textW(F20B, a)) / 2, mapY + mapH / 2 - 26, a, pl.text);
      c.text(F16, BAR_W + (SCR_W - BAR_W - c.textW(F16, b2)) / 2, mapY + mapH / 2 + 6, b2, hex(0x6B7280));
    }
    if (!P && st.pairCode) c.rect(BAR_W, mapY, SCR_W - BAR_W, mapH, st.night ? hex(0x14171C) : hex(0xE9E5DC));
    if (st.pairCode) {
      char pc[40]; snprintf(pc, sizeof pc, "%06lu", (unsigned long)st.pairCode);
      int bx = BAR_W + 40, bw = SCR_W - BAR_W - 80;
      c.roundRect(bx, mapY + 20, bw, 112, 14, hex(0x1A237E));
      c.text(F20B, bx + (bw - c.textW(F20B, "Mã ghép điện thoại")) / 2, mapY + 28, "Mã ghép điện thoại", hex(0xFFFFFF));
      c.text(F40B, bx + (bw - c.textW(F40B, pc)) / 2, mapY + 60, pc, hex(0xFFFFFF));
    }
  } else if (st.page == PG_SOS) drawSos(c, st, pl);
  else drawList(c, st, pl, st.page == PG_DEST ? "Chọn điểm đến (1–10)" : st.page == PG_MAPS ? "Bản đồ trên thẻ nhớ" : "Cài đặt");
  drawBar(c, st, pl);
}

void drawSplash(Canvas& c, const char* title, const char* l1, const char* l2, bool night) {
  c.noClip(); c.rect(0, 0, SCR_W, SCR_H, night ? hex(0x111418) : hex(0x0B5D3B));
  c.text(F28B, (SCR_W - c.textW(F28B, title)) / 2, 96, title, hex(0xFFFFFF));
  if (l1) c.textFit(F20B, 20, 160, l1, hex(0xE3F2EA), SCR_W - 40);
  if (l2) c.textFit(F16, 20, 200, l2, hex(0xBFE3CF), SCR_W - 40);
}

int hitTest(const UiState& st, int x, int y) {
  if (st.standby) return 700;   // man hinh cho: cham bat ky dau (giu 3 s de bat)
  if (st.page == PG_SOS && (st.sosState == 1 || st.sosState == 2)) {   // nut lon HUY / AN TOAN; cot trai van bam duoc nut SOS
    if (x >= BAR_W + 30 && x < SCR_W - 30 && y >= 170 && y < 290) return st.sosState == 1 ? 100 : 102;
    if (kBtn[B_SOS].hit(x, y)) return B_SOS;
    return -1;
  }
  // cot nut trai: cam ung dien tro doc lech len tren vai diem (bam "+" hay ra "DEN") -> bu 6 px xuong duoi
  if (x < BAR_W) { int yy = y + 6 > SCR_H - 1 ? SCR_H - 1 : y + 6; for (int i = 0; i < B_COUNT; i++) if (kBtn[i].hit(x, yy)) return i; }
  if (st.page == PG_MAP && x >= SCR_W - PWR_BTN - 10 && y < PWR_BTN + 10) return 600;   // nut tat man hinh
  if (st.page == PG_MAP && y >= SCR_H - 40 && x >= BAR_W && x < BAR_W + TILT_BTN_W) return 500;   // o do nghieng = nut dat 0 do
  if (st.page != PG_MAP) {
    if (x >= SCR_W - 96 && y < 44) return 101;                               // dong
    if (st.page == PG_DEST) {
      const int w = SCR_W - BAR_W, tw = (w - 16 - 4 * 8) / 5, th = 92, gy = 54;
      if (st.confirmSlot >= 0) {   // bang xac nhan: 2 nut duoi
        int bx = BAR_W + 14, bw = w - 28, bw2 = (bw - 14 * 3) / 2, yb = 62 + 230 - 70;
        if (y >= yb - 6 && y < yb + 62) { if (x >= bx + 8 && x < bx + 14 + bw2 + 6) return 251; if (x >= bx + 22 + bw2 && x < bx + bw) return 250; }
        return -1;
      }
      if (y >= gy && y < gy + 2 * th + 8 && x >= BAR_W + 8) {
        int col = (x - BAR_W - 8) / (tw + 8), row = (y - gy) / (th + 8);
        if (col >= 0 && col < 5 && row >= 0 && row < 2) return 200 + row * 5 + col;
      }
    }
    if (st.page == PG_MAPS) {
      int i = (y - 76) / 58;
      if (st.mapPages > 1 && y >= 40 && y < 76) { if (x >= SCR_W - 186 && x < SCR_W - 126) return 330; if (x >= SCR_W - 82) return 331; }
      if (y >= 76 && y < 250 && i < st.nMaps && i < 3) return x >= SCR_W - 86 ? 300 + i : 320 + i;
      if (y >= 254) return 310;
    }
    if (st.page == PG_MENU) {
      int i = (y - 50) / 53;
      if (y >= 50 && i == 0 && x >= MENU_SEG_X - 6) { int k = (x - MENU_SEG_X) / MENU_SEG_W; return 410 + (k < 0 ? 0 : k > 2 ? 2 : k); }
      if (y >= 50 && i < 5) return 400 + i;
    }
  }
  return -1;
}

// thong bao giua man (ve de len khung hinh dang co, khong doc ban do)
void drawBusy(Canvas& c, const char* msg) { drawToast(c, msg, SCR_H / 2 + 24); }
}  // namespace ui
