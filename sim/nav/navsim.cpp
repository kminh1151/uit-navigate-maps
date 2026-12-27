// navsim.cpp - gia lap lai xe may tren ban do TP.HCM that + GPS co nhieu, de do kha nang
// PHAT HIEN LECH TUYEN va TU TINH LAI DUONG cua lib/nav (dung y code chay tren ESP32-S3).
//
// Moi chuyen: chon diem di/den ngau nhien -> navigator tinh duong -> "nguoi lai" di theo chi dan,
// co the co tinh lam sai (re nham, re sai phia, re som, quay dau) -> do:
//   * do tre phat hien (giay, met) tu luc di sai toi luc thiet bi tinh lai
//   * tinh lai co dung cung xe dang di khong, tuyen moi co toi uu khong (so voi tinh lai tu vi tri that)
//   * so lan tinh lai NHAM khi nguoi lai di dung tuyen (/100 km), ke ca khi GPS bi nhieu da duong
//   * chi phi tinh lai tren ESP32-S3 (so nut, so trang the doc, ms uoc tinh)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <random>
#include <string>
#include <algorithm>
#include "stdfs.h"
#include "navigator.h"
using namespace nav;

static std::mt19937 rng;
static double U(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }
static double N01() { return std::normal_distribution<double>(0, 1)(rng); }

struct ArcGeo { std::vector<float> x, y, s; float len; };
static LocalProj PR;     // chieu phang chung cho ca thanh pho

static ArcGeo geo(Package& P, uint32_t arc) {
  static LatLonE7 pts[4096]; int n = arcPoints(P, arc, pts, 4096);
  ArcGeo g; SegRec sr; P.seg(arc >> 1, sr); g.len = sr.len_dm / 10.f;
  float acc = 0;
  for (int k = 0; k < n; k++) {
    float x, y; PR.toXY(pts[k].lat, pts[k].lon, x, y);
    if (k) acc += hypotf(x - g.x.back(), y - g.y.back());
    g.x.push_back(x); g.y.push_back(y); g.s.push_back(acc);
  }
  if (g.len < 0.5f) g.len = 0.5f;
  float sc = acc > 0 ? g.len / acc : 1; for (auto& v : g.s) v *= sc;
  return g;
}
static void posAt(const ArcGeo& g, float a, float& x, float& y, float& hdg) {
  if (g.x.size() < 2) { x = g.x[0]; y = g.y[0]; hdg = 0; return; }
  size_t k = 1; while (k + 1 < g.s.size() && g.s[k] < a) k++;
  float s0 = g.s[k - 1], s1 = g.s[k], t = s1 > s0 ? (a - s0) / (s1 - s0) : 0; t = std::max(0.f, std::min(1.f, t));
  x = g.x[k - 1] + t * (g.x[k] - g.x[k - 1]); y = g.y[k - 1] + t * (g.y[k] - g.y[k - 1]);
  hdg = bearingXY(g.x[k] - g.x[k - 1], g.y[k] - g.y[k - 1]);
}
static float arcStartBear(Package& P, uint32_t a) { ArcGeo g = geo(P, a); float x, y, h; posAt(g, std::min(10.f, g.len * 0.5f), x, y, h); return h; }
static float arcEndBear(Package& P, uint32_t a) { ArcGeo g = geo(P, a); float x, y, h; posAt(g, std::max(0.f, g.len - 10), x, y, h); return h; }
static uint32_t headJ(Package& P, uint32_t a) { SegRec s; P.seg(a >> 1, s); return (a & 1) ? s.jA : s.jB; }
static float targetSpeed(uint8_t cls) { static const float v[] = {50, 40, 36, 32, 30, 24, 16, 12}; return v[std::min<int>(cls, 7)] / 3.6f; }

enum DevType { D_NONE, D_MISSED, D_WRONG, D_EARLY, D_UTURN };
static const char* devName[] = {"di dung tuyen", "re nham (di thang)", "re sai phia", "re som 1 nga", "quay dau giua duong"};

struct GpsModel {
  bool canyonZone(double lat, double lon) const { return lat > 10.765 && lat < 10.800 && lon > 106.685 && lon < 106.715; }  // Q1/Q3 nha cao tang
  double bx = 0, by = 0, mpx = 0, mpy = 0, mpUntil = -1, outUntil = -1;
  float rateHz = 10, sigW = 2.5f, sigB = 3.5f, canyonRate = 1.0f / 60, outRate = 1.0f / 2500;  // outRate: /m
  bool harsh = false;
  GpsFix sample(double t, float x, float y, float v, float hdg, double dt, float dsMoved, double lat, double lon) {
    GpsFix f; f.t = t;
    double a = exp(-dt / 30.0); bx = a * bx + sqrt(1 - a * a) * sigB * N01(); by = a * by + sqrt(1 - a * a) * sigB * N01();
    bool can = canyonZone(lat, lon) || harsh;
    float hdop = can ? (float)U(1.4, 2.6) : (float)U(0.8, 1.4);
    if (can && t > mpUntil && U(0, 1) < (harsh ? 2.0 : 1.0) * canyonRate * dt) {   // da duong: lech 15-40 m trong 3-12 s
      double ang = U(0, 2 * kPi), mag = U(15, 40); mpx = mag * cos(ang); mpy = mag * sin(ang); mpUntil = t + U(3, 12);
    }
    double ex = bx + sigW * hdop * N01() * 0.5, ey = by + sigW * hdop * N01() * 0.5;
    if (t < mpUntil) { ex += mpx; ey += mpy; }
    if (t > outUntil && U(0, 1) < outRate * dsMoved) outUntil = t + U(2, 15);    // mat song (gam cau, mai che...)
    f.valid = t >= outUntil;
    int32_t la, lo; PR.toLL((float)(x + ex), (float)(y + ey), la, lo); f.lat = la; f.lon = lo;
    f.speed = std::max(0.f, v + (float)(0.25 * N01()));
    float cs = 3 + 15 / std::max(v, 1.f);
    f.course = v < 0.8f ? (float)U(0, 360) : fmodf(hdg + (float)(cs * N01()) + 360, 360);
    f.hacc = 2.5f * hdop;      // GPS KHONG biet minh dang bi da duong -> bao sai so nho
    return f;
  }
};

struct TripResult {
  DevType dev = D_NONE; bool arrived = false, devDone = false, detected = false, rejoined = false, srcOk = true, optimal = true;
  double devT = -1, detT = -1, devDist = 0, detDist = 0; float km = 0; int falseRR = 0, reroutes = 0, cascade = 0;
  float worstRatio = 1; OffCause cause = OC_NONE; bool deadEnd = false; float rrMs = 0; uint32_t rrSettled = 0, rrMiss = 0;
};

static TripResult runTrip(Package& P, Router& R, Router& Rref, uint32_t slot, int32_t aLat, int32_t aLon, int32_t bLat, int32_t bLon,
                          DevType dev, GpsModel gm, bool verbose) {
  TripResult res; res.dev = dev;
  Navigator nav(P, R); nav.setSlot(slot);
  // vi tri xuat phat that: cung gan diem A
  ArcCand c[24]; int nc = findArcs(P, aLat, aLon, 60, c, 24); if (!nc) return res;
  int k0 = 0; while (k0 < nc && !P.inBigCC(c[k0].node)) k0++; if (k0 == nc) return res;
  uint32_t arc = c[k0].arc; float along = c[k0].along;
  ArcGeo g = geo(P, arc);
  float x, y, hdg; posAt(g, along, x, y, hdg);
  GpsFix f0; f0.t = 0; f0.valid = true; PR.toLL(x, y, f0.lat, f0.lon); f0.speed = 0; f0.course = hdg; f0.hacc = 4;
  if (!nav.setDestination(bLat, bLon, f0)) return res;
  if (nav.route.total < 800) return res;
  // nguoi lai: ke hoach = tuyen cua thiet bi
  std::vector<uint32_t> plan = nav.route.arcs; size_t pi = 0;
  if (plan[0] != arc) { if (plan[0] == (arc ^ 1)) { arc ^= 1; along = g.len - along; g = geo(P, arc); } else return res; }
  float endAlong = nav.route.endAlong;
  // chon cho lam sai
  int devJ = -1; uint32_t devArcBefore = NONE; double devAtS = -1;
  if (dev == D_MISSED || dev == D_WRONG || dev == D_EARLY) {
    std::vector<int> cand;
    for (size_t m = 0; m + 1 < nav.route.man.size(); m++) {
      auto& mm = nav.route.man[m];
      bool turn = mm.type == M_RIGHT || mm.type == M_LEFT || mm.type == M_SLIGHT_RIGHT || mm.type == M_SLIGHT_LEFT || mm.type == M_KEEP_LEFT || mm.type == M_KEEP_RIGHT;
      if (turn && mm.s > 300 && mm.s < nav.route.total - 400 && mm.arcIdx >= 1) cand.push_back((int)m);
    }
    if (cand.empty()) return res;
    int m = cand[rng() % cand.size()]; auto& mm = nav.route.man[m];
    if (dev == D_EARLY) {
      int ai = (int)mm.arcIdx - 2;   // nga re truoc do
      while (ai >= 0 && nav.route.arcS[mm.arcIdx] - nav.route.arcS[ai + 1] < 30) ai--;
      if (ai < 0) return res;
      devArcBefore = plan[ai]; devJ = (int)mm.angle;   // luu goc de biet phia re
    } else { devArcBefore = plan[mm.arcIdx - 1]; devJ = (int)mm.angle; }
  } else if (dev == D_UTURN) devAtS = U(400, std::max(500.f, nav.route.total - 600));
  double t = 0, dt = 1.0 / gm.rateHz, simDt = 0.05, nextGps = 0;
  float v = 0, distTot = 0, stopUntil = -1; bool deviated = false;
  double sinceDev = 0; float routeLenStart = nav.route.total;
  uint32_t lastJStop = NONE;
  auto chooseNext = [&](uint32_t cur) -> uint32_t {
    uint32_t J = headJ(P, cur); JuncRec jr; P.junc(J, jr);
    std::vector<uint32_t> outs; for (uint32_t q = 0; q < jr.nout; q++) outs.push_back(P.juncOut(jr.out_off + q));
    // lam sai tai nga re da chon
    if (!deviated && cur == devArcBefore && (dev == D_MISSED || dev == D_WRONG || dev == D_EARLY)) {
      uint32_t planned = (pi + 1 < plan.size() && plan[pi] == cur) ? plan[pi + 1] : NONE;
      float bin = arcEndBear(P, cur); uint32_t pick = NONE; float best = 1e9;
      for (uint32_t o : outs) {
        if (o == planned || (o >> 1) == (cur >> 1)) continue;
        SegRec so; P.seg(o >> 1, so);
        float d = angDiff(arcStartBear(P, o), bin);
        float sc;
        if (dev == D_MISSED) sc = fabsf(d);
        else { int side = devJ > 0 ? 1 : -1; if (dev == D_WRONG) side = -side; sc = (d * side > 20) ? fabsf(fabsf(d) - 90) : 1e6; }
        if (sc < best) { best = sc; pick = o; }
      }
      if (pick != NONE && best < 1e5) {
        deviated = true; res.devDone = true; res.devT = t;
        if (verbose) { float dp = planned != NONE ? angDiff(arcStartBear(P, planned), bin) : 999, dk = angDiff(arcStartBear(P, pick), bin);
          SegRec s1, s2; P.seg(pick >> 1, s1); if (planned != NONE) P.seg(planned >> 1, s2);
          printf("    lam sai t=%.0f: tuyen %+.0f do (cap %d), xe di %+.0f do (cap %d, dai %.0f m)\n", t, dp, planned != NONE ? s2.cls : -1, dk, s1.cls, s1.len_dm / 10.0); }
        return pick; }
    }
    if (pi + 1 < plan.size() && plan[pi] == cur) { pi++; return plan[pi]; }
    // ngoai ke hoach: di thang nhat (khong quay dau neu co duong khac)
    float bin = arcEndBear(P, cur); uint32_t pick = NONE; float best = 1e9;
    for (uint32_t o : outs) { if ((o >> 1) == (cur >> 1) && outs.size() > 1) continue; float d = fabsf(angDiff(arcStartBear(P, o), bin)); if (d < best) { best = d; pick = o; } }
    if (pick == NONE) {   // ngo cut / het duong cho xe may: nguoi lai that quay dau xe (neu duong 2 chieu)
      SegRec sc; P.seg(cur >> 1, sc);
      if ((sc.flags & SF_FWD) && (sc.flags & SF_BWD)) { if (verbose) printf("    ngo cut t=%.0f: quay dau\n", t); return cur ^ 1u; }
      if (verbose) printf("    ngo cut t=%.0f: duong 1 chieu, het duong -> dung\n", t);
      res.deadEnd = true;
    }
    return pick;
  };
  bool done = false; int wrongSrcLogged = 0; double onSince = -1, endT = -1;
  float routeCostAtRR = 0;
  while (t < 4 * 3600 && !done) {
    // --- chuyen dong ---
    SegRec sr; P.seg(arc >> 1, sr);
    float vt = targetSpeed(sr.cls);
    bool lastArc = (pi + 1 >= plan.size() && plan.size() && arc == plan.back());
    float remainArc = (lastArc ? endAlong : g.len) - along;
    if (lastArc && remainArc < 20) vt = std::min(vt, 3.f);
    if (!lastArc && remainArc < 25) vt = std::min(vt, 4.5f);
    if (t < stopUntil) vt = 0;
    if (endT >= 0) { vt = 0; v = 0; }   // da toi diem den: dung xe, GPS van chay de thiet bi ket luan
    if (dev == D_UTURN && !deviated && devAtS >= 0 && nav.s > devAtS && (sr.flags & SF_FWD) && (sr.flags & SF_BWD) && along > 5 && along < g.len - 5) {
      // quay dau giua duong: dung 2 s roi quay xe
      arc ^= 1; along = g.len - along; g = geo(P, arc); deviated = true; res.devDone = true; res.devT = t; v = 0; stopUntil = t + 2;
      plan.clear(); pi = 0; lastArc = false;
      if (verbose) printf("    QUAY DAU t=%.0f tai s=%.0f cung %u (cap %d, 2 chieu)\n", t, nav.s, arc, sr.cls);
    }
    float acc = vt > v ? 1.5f : -3.0f; v += acc * (float)simDt; if ((acc > 0 && v > vt) || (acc < 0 && v < vt)) v = vt; if (v < 0) v = 0;
    float step = v * (float)simDt; along += step; distTot += step; if (deviated) res.devDist += step;
    while (along >= g.len) {
      if (lastArc) { along = g.len - 0.01f; if (endT < 0) endT = t; break; }
      uint32_t nx = chooseNext(arc); if (nx == NONE) { done = true; break; }
      along -= g.len; arc = nx; g = geo(P, arc);
      uint32_t J = (arc & 1) ? 0 : 0; (void)J;
      SegRec ns; P.seg(arc >> 1, ns);
      // den do o nga re co den: 45% phai dung 5-45 s
      JuncRec jr; uint32_t tj = (arc & 1) ? ns.jB : ns.jA; P.junc(tj, jr);
      if ((jr.flags & 1) && tj != lastJStop && U(0, 1) < 0.45) { stopUntil = t + U(5, 45); lastJStop = tj; }
      lastArc = (pi + 1 >= plan.size() && plan.size() && arc == plan.back());
    }
    if (lastArc && along >= endAlong - 1 && endT < 0) endT = t;
    if (endT >= 0 && t - endT > 10) done = true;
    t += simDt;
    // --- GPS ---
    if (t >= nextGps) {
      nextGps += dt;
      float px, py, ph; posAt(g, std::min(along, g.len), px, py, ph);
      int32_t tla, tlo; PR.toLL(px, py, tla, tlo);
      GpsFix fx = gm.sample(t, px, py, v, ph, dt, v * (float)dt, tla * kDegE7, tlo * kDegE7);
      int rrBefore = nav.reroutes;
      bool onPlanBefore = !deviated || (res.detected);
      bool onOld = false; for (uint32_t a2 : nav.route.arcs) if (a2 == arc) { onOld = true; break; }
      float gx, gy; PR.toXY(fx.lat, fx.lon, gx, gy);
      float dRB = nav.dRoute, xtB = nav.xtDR, evB = nav.evidence;
      nav.update(fx, 0);
      if (nav.events & EV_REROUTED) { /* gia tri ngay truoc khi ket luan duoc giu o nav (xtDR/dRoute cap nhat trong update) */ dRB = nav.dRoute; xtB = nav.xtDR; }
      if (verbose && deviated && !res.detected && ((gm.rateHz < 5 && t - res.devT < 200) || ((int)(t * 10) % 100 == 0 && t - res.devT < 1500))) {
        // vi tri THAT so voi toan bo tuyen: diem gan nhat (s) + huong tuyen tai do so voi huong xe that
        float bd = 1e9f, bs = 0, bh = 0;
        for (size_t q = 0; q + 1 < nav.route.pts.size(); q++) { float ax, ay, bx2, by2, tt; PR.toXY(nav.route.pts[q].lat, nav.route.pts[q].lon, ax, ay); PR.toXY(nav.route.pts[q + 1].lat, nav.route.pts[q + 1].lon, bx2, by2);
          float d = projSeg(px, py, ax, ay, bx2, by2, tt); if (d < bd) { bd = d; bs = nav.route.ptS[q] + tt * (nav.route.ptS[q + 1] - nav.route.ptS[q]); bh = bearingXY(bx2 - ax, by2 - ay); } }
        SegRec sc; P.seg(arc >> 1, sc); char nm[48]; P.name(sc.name, nm, sizeof nm);
        printf("      [that] cach tuyen %.1f m tai s=%.0f, lech huong %.0f do, duong '%s' cap %d, huong xe %.0f\n", bd, bs, angDiff(ph, bh), nm, sc.cls, ph);
        printf("      t=%.0f +%.0fs lech %.1f bang chung %.1f quang %.0f ngoai-le %d adm %u v %.1f s %.0f nguoc %.1f dDR %.1f hm %.0f mhd %.0f sDR %.0f xe-tren-tuyen %d\n", t, t - res.devT, nav.dRoute, nav.evidence, res.devDist, nav.fOutlier, nav.admCount, v, nav.s, nav.wrongWay, nav.xtDR, nav.headMis, nav.minHeadDiff, nav.sDR, [&]{for (auto a2 : nav.route.arcs) if (a2 == arc) return 1; for (auto a2 : nav.route.arcs) if ((a2 >> 1) == (arc >> 1)) return 2; return 0;}());
      }
      if (nav.events & EV_REROUTED) {
        res.reroutes++;
        res.rrMs = std::max(res.rrMs, nav.lastRouteMsEst); res.rrSettled = std::max(res.rrSettled, nav.lastSettled); res.rrMiss = std::max(res.rrMiss, nav.lastMiss);
        bool attributable = deviated && !res.detected && !res.rejoined;
        if (!attributable && onPlanBefore && !onOld) res.cascade++;
        if (!attributable && onPlanBefore && onOld) {
          res.falseRR++;
          if (verbose) printf("    !! NHAM t=%.0f ly do %d xe-o-cung %u (tren tuyen cu: %s) nguoc-tuyen-moi %u  sai-so-GPS-that %.1f m  ngoai-le %d  v=%.1f  [truoc: lech %.1f dDR %.1f bc %.1f]\n",
                              t, nav.lastCause, arc, onOld ? "co" : "KHONG", nav.route.arcs[0], hypot(gx - px, gy - py), nav.fOutlier, v, dRB, xtB, evB);
        }
        if (attributable) { res.detected = true; res.detT = t; res.detDist = res.devDist; res.cause = nav.lastCause; }
        // nguon dung? (cung thiet bi chon == cung xe dang di, hoac chieu nguoc neu tuyen bat quay dau)
        uint32_t na0 = nav.route.arcs[0];
        if (na0 != arc && (na0 >> 1) != (arc >> 1)) {
          // co the xe vua qua nga re trong luc tinh: chap nhan neu tuyen moi chua cung hien tai o vi tri 1
          if (!(nav.route.arcs.size() > 1 && nav.route.arcs[1] == arc)) { res.srcOk = false; if (verbose && wrongSrcLogged++ < 2) printf("    nguon sai: thiet bi %u, that %u (cach %.1f m)\n", na0, arc, nav.dRoute); }
        }
        // toi uu? so voi tinh lai tu dung vi tri that (chi cung that, khong nhieu GPS)
        {
          ArcCand tc[24]; int nt = findArcs(P, bLat, bLon, 80, tc, 24);
          int k = 0; for (int i = 0; i < nt; i++) if (P.inBigCC(tc[i].node)) tc[k++] = tc[i]; if (k) nt = k;
          SearchEnd S[1], T[24]; S[0].node = P.arcNode(arc); S[0].init = 0;
          for (int i = 0; i < nt; i++) { T[i].node = tc[i].node; T[i].init = (uint32_t)(tc[i].time_ds * tc[i].along / std::max(1.f, tc[i].len)) + (uint32_t)(tc[i].dist * 10); }
          uint8_t act[64]; P.activeConds(slot, act);
          std::vector<uint32_t> path; uint32_t cost; int si, di;
          if (Rref.query(S, 1, T, nt, act, path, cost, &si, &di)) {
            SegRec s0; P.seg(arc >> 1, s0); uint32_t ta = (arc & 1) ? s0.time_b : s0.time_f;
            float refS = (cost - ta * (along / std::max(1.f, g.len))) / 10.f;
            float ratio = nav.route.totalTime / std::max(30.f, refS);
            if (ratio > res.worstRatio) res.worstRatio = ratio;
            if (ratio > 1.15f) res.optimal = false;
          }
        }
        plan = nav.route.arcs; pi = 0; endAlong = nav.route.endAlong;
        if (plan[0] != arc) {
          if (plan.size() > 1 && plan[1] == arc) pi = 1;
          else if ((plan[0] >> 1) == (arc >> 1)) { arc = plan[0]; along = g.len - along; g = geo(P, arc); v = 0; stopUntil = t + 3; }   // tuyen bao quay dau: quay xe
        }
      }
      // xe di sai nhung da nhap lai CHINH TUYEN (vd bo qua 1 vong vong qua khoi nha): thiet bi tiep tuc dan, khong can tinh lai
      if (deviated && !res.detected && !res.rejoined) {
        bool onNow = false;   // xe THAT nam tren tuyen (hinh hoc, < 4 m) cung chieu, gan vi tri thiet bi dang tinh
        { float px2, py2, ph2; posAt(g, std::min(along, g.len), px2, py2, ph2);
          for (size_t q = 0; q + 1 < nav.route.pts.size(); q++) { if (nav.route.ptS[q + 1] < nav.s - 60 || nav.route.ptS[q] > nav.s + 60) continue;
            float ax, ay, bx2, by2, tt; PR.toXY(nav.route.pts[q].lat, nav.route.pts[q].lon, ax, ay); PR.toXY(nav.route.pts[q + 1].lat, nav.route.pts[q + 1].lon, bx2, by2);
            if (projSeg(px2, py2, ax, ay, bx2, by2, tt) < 4 && fabsf(angDiff(ph2, bearingXY(bx2 - ax, by2 - ay))) < 30) { onNow = true; break; } } }
        if (onNow && nav.state == NS_ON_ROUTE) { if (onSince < 0) onSince = t; if (t - onSince > 5 && res.devDist > 40) { res.rejoined = true; res.detT = t; res.detDist = res.devDist;
          // nguoi lai lai di theo chi dan cua thiet bi tu day
          plan = nav.route.arcs; pi = 0; endAlong = nav.route.endAlong; for (size_t q = 0; q < plan.size(); q++) if (plan[q] == arc) { pi = q; break; } } } else onSince = -1;
      }
      if (nav.state == NS_ARRIVED) { res.arrived = true; done = true; }
      if (verbose && (nav.state == NS_NO_ROUTE || nav.state == NS_OUT_OF_MAP) && ((int)(t * 10) % 50 == 0)) printf("      t=%.0f KHONG CO TUYEN state %d fail %d (xe o cung %u) dich %d %d\n", t, nav.state, nav.failCode, arc, bLat, bLon);
      (void)rrBefore;
    }
  }
  res.km = distTot / 1000;
  (void)routeLenStart; (void)sinceDev; (void)routeCostAtRR;
  return res;
}

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : "pkg";
  int ntrips = argc > 2 ? atoi(argv[2]) : 120;
  const char* outJson = argc > 3 ? argv[3] : nullptr;
  StdFS fs; PageCache pc; pc.init(getenv("NAVSIM_PAGES") ? atoi(getenv("NAVSIM_PAGES")) : 768);           // 3 MB bo dem trong PSRAM
  Package P; if (!P.open(&fs, dir, &pc)) { fprintf(stderr, "khong mo duoc goi\n"); return 1; }
  PR.init(10.78, 106.70);
  Router R(P, getenv("NAVSIM_BITS") ? atoi(getenv("NAVSIM_BITS")) : 15), Rref(P);
  rng.seed(20261222);
  struct Agg { int n = 0, arrived = 0, detected = 0, srcOk = 0, optimal = 0, falseRR = 0, cascade = 0; double km = 0; std::vector<double> dT, dD; double rrMs = 0; uint32_t rrMiss = 0, rrSet = 0; float worst = 1; } A[5], ALL;
  const char* gpsName[] = {"GPS 10 Hz binh thuong", "GPS 10 Hz nhieu da duong nang (khu nha cao tang)", "GPS 1 Hz"};
  FILE* js = outJson ? fopen(outJson, "w") : nullptr;
  if (js) fprintf(js, "{\"trips\":[\n");
  int tripNo = 0; int attempt = 0;
  for (int mode = 0; mode < 3; mode++) {
    GpsModel gm; if (mode == 1) gm.harsh = true; if (mode == 2) gm.rateHz = 1;
    // NAVSIM_HZ=5: mo phong module NEO-6M (5 Hz, chi GPS -> sai so lon hon ~30 %) thay cho ATGM336H 10 Hz o che do 0 va 1
    if (getenv("NAVSIM_HZ") && mode != 2) { gm.rateHz = (float)atof(getenv("NAVSIM_HZ")); gm.sigW *= 1.3f; gm.sigB *= 1.3f; }
    int nm = mode == 0 ? ntrips : ntrips / 3;
    printf("\n=== %s: %d chuyen ===\n", gpsName[mode], nm);
    for (int i = 0; i < nm; i++) {
      DevType dev = (DevType)(i % 5);
      rng.seed(20261222u + 7919u * (uint32_t)(attempt++));   // moi chuyen co hat giong rieng: so sanh 2 phien ban tren CUNG kich ban
      // diem di/den trong noi thanh (Q1, Q3, Q5, Q10, Binh Thanh, Phu Nhuan, Go Vap, Tan Binh, Thu Duc...)
      int32_t aLat = (int32_t)(U(10.74, 10.86) / kDegE7), aLon = (int32_t)(U(106.62, 106.78) / kDegE7);
      int32_t bLat = (int32_t)(U(10.74, 10.86) / kDegE7), bLon = (int32_t)(U(106.62, 106.78) / kDegE7);
      uint32_t slot = (uint32_t)(rng() % 672);
      TripResult r = runTrip(P, R, Rref, slot, aLat, aLon, bLat, bLon, dev, gm, getenv("NAVSIM_V") != nullptr && (!getenv("NAVSIM_ONLY") || atoi(getenv("NAVSIM_ONLY")) == tripNo));
      if (r.km < 0.5f) { i--; continue; }
      if (dev != D_NONE && !r.devDone) { i--; continue; }
      if (r.deadEnd) { i--; continue; }   // xe mo phong di vao ngo cut 1 chieu: kich ban khong hop le, tao chuyen khac
      Agg* gs[2] = {&A[dev], &ALL};
      for (Agg* a : gs) {
        a->n++; a->cascade += r.cascade; a->arrived += r.arrived; a->km += r.km; a->falseRR += r.falseRR; a->srcOk += r.srcOk; a->optimal += r.optimal;
        a->worst = std::max(a->worst, r.worstRatio); a->rrMs = std::max<double>(a->rrMs, r.rrMs); a->rrMiss = std::max(a->rrMiss, r.rrMiss); a->rrSet = std::max(a->rrSet, r.rrSettled);
        if (dev != D_NONE && (r.detected || r.rejoined)) a->detected++;
        if (dev != D_NONE && r.detected) { a->dT.push_back(r.detT - r.devT); a->dD.push_back(r.detDist); }
      }
      printf("  #%03d %-22s %5.1f km  toi:%s  phat hien:%s %5.1f s %5.0f m  tinh lai %d  nham %d  keo %d  nguon %s  toi uu %.2f  %4.0f ms\n",
             tripNo, devName[dev], r.km, r.arrived ? "co" : "KHONG", dev == D_NONE ? "  -" : (r.detected ? " co" : r.rejoined ? "nhap" : "KHONG"),
             r.detected ? r.detT - r.devT : 0.0, r.detected ? r.detDist : 0.0, r.reroutes, r.falseRR, r.cascade, r.srcOk ? "dung" : "SAI", r.worstRatio, r.rrMs);
      if (js) fprintf(js, "%s{\"mode\":%d,\"dev\":%d,\"km\":%.2f,\"arrived\":%d,\"detected\":%d,\"rejoined\":%d,\"delay_s\":%.2f,\"delay_m\":%.1f,\"reroutes\":%d,\"false\":%d,\"cascade\":%d,\"src_ok\":%d,\"ratio\":%.3f,\"ms\":%.0f,\"cause\":%d}\n",
                      tripNo ? "," : "", mode, dev, r.km, r.arrived, r.detected, r.rejoined, r.detected ? r.detT - r.devT : -1, r.detected ? r.detDist : -1, r.reroutes, r.falseRR, r.cascade, r.srcOk, r.worstRatio, r.rrMs, r.cause);
      tripNo++;
    }
  }
  auto pct = [](std::vector<double> v, double p) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, (size_t)(p * (v.size() - 1) + 0.5))]; };
  printf("\n=== TONG HOP (%d chuyen, %.0f km) ===\n", ALL.n, ALL.km);
  for (int d = 0; d < 5; d++) {
    Agg& a = A[d]; if (!a.n) continue;
    printf("%-22s %3d chuyen %6.0f km | toi noi %3d | ", devName[d], a.n, a.km, a.arrived);
    if (d) printf("phat hien %d/%d, tre trung vi %.1f s / %.0f m, p95 %.1f s / %.0f m | ", a.detected, a.n, pct(a.dT, .5), pct(a.dD, .5), pct(a.dT, .95), pct(a.dD, .95));
    printf("nham %d (%.2f /100 km) | keo theo %d | nguon dung %d/%d | toi uu %d | xau nhat %.2f\n", a.falseRR, a.falseRR * 100 / std::max(1.0, a.km), a.cascade, a.srcOk, a.n, a.optimal, a.worst);
  }
  printf("tinh lai xau nhat: %u nut, %u trang the, ~%.0f ms tren ESP32-S3\n", ALL.rrSet, ALL.rrMiss, ALL.rrMs);
  if (js) { fprintf(js, "],\"summary\":{\"trips\":%d,\"km\":%.1f,\"false\":%d,\"arrived\":%d}}\n", ALL.n, ALL.km, ALL.falseRR, ALL.arrived); fclose(js); }
  return 0;
}
