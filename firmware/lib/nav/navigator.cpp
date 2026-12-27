#include <cstdio>
#include "navigator.h"
#include <string.h>
#include <algorithm>

namespace nav {
double (*g_navClock)() = nullptr;
void (*g_navBusy)(bool) = nullptr;

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
// phat theo lech huong: 0 khi cung huong, toi da 25 m khi nguoc huong (chi dung khi xe dang chay)
static inline float headPen(float course, float bear, bool moving) {
  if (!moving) return 0; float d = fabsf(angDiff(course, bear)); return 40.f * (1 - cosf(d * (float)kPi / 180)) * 0.5f;
}

bool Navigator::setDestination(int32_t lat, int32_t lon, const GpsFix& fix) {
  dLat_ = lat; dLon_ = lon; reroutes = 0; failN_ = 0;
  bool ok = compute(fix, false);
  if (ok) events |= EV_ROUTE_NEW;
  return ok;
}

// tinh duong tu vi tri hien tai (fix) toi dich
bool Navigator::compute(const GpsFix& fix, bool reroute) {
  static ArcCand sc[24], tc[24];
  if (!allowSearch && !(table && table->valid())) { state = NS_NO_ROUTE; failCode = 9; return false; }
  if (g_navBusy) g_navBusy(reroute);
  double tStart = g_navClock ? g_navClock() : fix.t;
  bool moving = fix.speed > 2.0f;
  float sig = clampf(fix.hacc, 3, 25);
  // Tinh lai khi dang chay: tim cung xuat phat quanh vi tri DU DOAN sau prm.srcLookahead giay (tuyen moi hien len khi xe da di them
  // mot doan; vi tri GPS da loc cung tre vai met). Tranh chon cung NGAY TRUOC nga re xe vua qua -> tuyen moi bat re lai cho cu.
  int32_t qLat = fix.lat, qLon = fix.lon;
  if (reroute && moving) { LocalProj pq; pq.initE7(fix.lat, fix.lon); float a = fix.course * (float)kPi / 180, L = fix.speed * prm.srcLookahead;
    pq.toLL(L * sinf(a), L * cosf(a), qLat, qLon); }
  int ns = findArcs(P_, qLat, qLon, std::max(40.f, 3 * sig), sc, 24);
  if (!ns) ns = findArcs(P_, qLat, qLon, 150, sc, 24);
  if (!ns) { state = NS_OUT_OF_MAP; failCode = 1; return false; }
  int nt = findArcs(P_, dLat_, dLon_, 80, tc, 24);
  if (!nt) nt = findArcs(P_, dLat_, dLon_, 400, tc, 24);
  if (!nt) { state = NS_NO_ROUTE; failCode = 2; return false; }
  // uu tien nut thuoc vung lien thong lon (tranh doan cut / khu kin)
  auto filt = [&](ArcCand* c, int& n) { int k = 0; for (int i = 0; i < n; i++) if (P_.inBigCC(c[i].node)) c[k++] = c[i]; if (k) n = k; };
  filt(sc, ns); filt(tc, nt);
  SearchEnd S[24], T[24];
  // DIEM KHA NANG cua tung cung (m): khoang cach + lech huong + lien thong voi tuyen cu.
  // Chon cung xe DANG DI (kha nang cao nhat), KHONG chon cung cho tuyen nhanh nhat.
  float scv[24], bestSc = 1e9f;
  for (int i = 0; i < ns; i++) {
    float sc_ = sc[i].dist + (moving ? 1.5f * headPen(fix.course, sc[i].bearing, true) : 0);
    if (reroute && route.valid()) {
      bool linked = false;
      for (size_t q = 0; q < route.juncAt.size() && !linked; q++) {
        if (route.juncAt[q] == NONE || fabsf(route.arcS[q + 1] - s) > 400) continue;
        if (sc[i].tailJ == route.juncAt[q] || sc[i].headJ == route.juncAt[q]) linked = true;
      }
      for (size_t q = 0; q < route.arcs.size() && !linked; q++) if (fabsf(route.arcS[q] - s) < 300 && (route.arcs[q] >> 1) == sc[i].seg) linked = true;
      if (!linked) sc_ += 6;
      if (!adm_.empty() && !admissible(sc[i].arc) && (sc[i].arc >> 1) != (route.arcs.empty() ? NONE : route.arcs[0] >> 1)) {
        bool onRt = false; for (size_t q = 0; q < route.arcs.size(); q++) if (route.arcs[q] == sc[i].arc && fabsf(route.arcS[q] - s) < 300) onRt = true;
        if (!onRt) sc_ += 15;                   // khong the toi tu tuyen cu -> it kha nang
      }
    }
    if (false && reroute && drAnchorT_ > 0 && fix.t - drAnchorT_ < 40) {   // BO: diem neo chay mu troi 10-70 m khi da duong (xem docs/DAN_DUONG.md)
      LocalProj pa; pa.initE7(drLat_, drLon_); int32_t la, lo; pa.toLL(drX_, drY_, la, lo);
      // khoang cach tu vi tri chay mu toi cung ung vien (chieu len cung)
      static LatLonE7 pp[512]; int np = arcPoints(P_, sc[i].arc, pp, 512); float dmin = 1e9f;
      LocalProj pb; pb.initE7(la, lo); float ax, ay, bx, by, tt;
      for (int q = 0; q + 1 < np; q++) { pb.toXY(pp[q].lat, pp[q].lon, ax, ay); pb.toXY(pp[q + 1].lat, pp[q + 1].lon, bx, by); dmin = std::min(dmin, projSeg(0, 0, ax, ay, bx, by, tt)); }
      sc_ += 0.4f * std::min(dmin, 40.f);
    }
    scv[i] = sc_; bestSc = std::min(bestSc, sc_);
  }
  // Xe dang o sat CUOI cung A (con < 8 m) va co cung B noi tiep ngay sau nga re do, cung huong xe, diem gan bang:
  // GPS da loc tre vai met -> xe gan nhu chac da qua nga re -> uu tien B (tranh tuyen moi bat re lai cho xe vua qua).
  if (reroute && moving) for (int i = 0; i < ns; i++) {
    if (sc[i].len - sc[i].along > 8.f) continue;
    for (int j = 0; j < ns; j++) if (j != i && sc[j].tailJ == sc[i].headJ && sc[j].tailJ != NONE &&
        fabsf(angDiff(fix.course, sc[j].bearing)) < 30 && scv[j] <= scv[i] + 4) { scv[i] += 4; break; }
  }
  bestSc = 1e9f; for (int i = 0; i < ns; i++) bestSc = std::min(bestSc, scv[i]);
#ifdef NAV_DEBUG
  if (reroute) for (int i = 0; i < ns; i++) printf("      cand seg %u arc %u d=%.1f brg=%.0f (xe %.0f) along=%.0f/%.0f score=%.1f adm=%d\n", sc[i].seg, sc[i].arc, sc[i].dist, sc[i].bearing, fix.course, sc[i].along, sc[i].len, scv[i], adm_.empty() ? -1 : (int)admissible(sc[i].arc));
#endif
  int k2 = 0;
  for (int i = 0; i < ns; i++) if (scv[i] <= bestSc + 4) { sc[k2] = sc[i]; scv[k2] = scv[i]; k2++; }
  ns = k2;
  uint32_t K = 0; for (int i = 0; i < ns; i++) K = std::max<uint32_t>(K, (uint32_t)(sc[i].time_ds * (sc[i].along / std::max(1.f, sc[i].len))));
  for (int i = 0; i < ns; i++) {
    float f = sc[i].along / std::max(1.f, sc[i].len);
    float pen = (scv[i] - bestSc) * 60;                       // 6 s / m kem kha nang -> gan nhu chi chon cung tot nhat
    S[i].node = sc[i].node; S[i].init = K - (uint32_t)(sc[i].time_ds * f) + (uint32_t)pen;
  }
  for (int i = 0; i < nt; i++) {
    float f = tc[i].along / std::max(1.f, tc[i].len);
    T[i].node = tc[i].node; T[i].init = (uint32_t)(tc[i].time_ds * f) + (uint32_t)(tc[i].dist * 10);   // 1 s / m di bo vao dich
    for (int j = 0; j < ns; j++) if (sc[j].node == tc[i].node && tc[i].along < sc[j].along) T[i].init += 1000000;   // khong "lui" tren cung
  }
  std::vector<uint32_t> path; uint32_t cost; int si = -1, di = -1;
  P_.cache()->resetStats();
  bool ok = false;
  timedFallback = false;
  if (table && table->valid()) {
    // BANG CHI DUONG: chon cung xuat phat co (chi phi ban dau + thoi gian con lai) nho nhat, roi di theo "nut ke tiep"
    uint64_t best = ~0ull;
    for (int i = 0; i < ns; i++) { uint32_t n = S[i].node; if (!table->reachable(n)) continue;
      uint64_t c = (uint64_t)S[i].init + table->distDs(n); if (c < best) { best = c; si = i; } }
    ok = si >= 0 && table->path(S[si].node, path);
    if (ok) cost = (uint32_t)std::min<uint64_t>(best, 0xFFFFFFF0u);
  } else {
    // Tim nguoc tu dich chi lam 1 lan cho moi dich (va moi khung gio): moi lan tinh lai chi con tim xuoi.
    if (!reroute || !R_.targetsValid(slot_)) R_.setTargets(T, nt, act_, slot_);
    ok = R_.queryFwd(S, ns, act_, path, cost, &si, &di);
  }
  if (!ok && !(table && table->valid())) {
    // Khong co duong hop le TRONG KHUNG GIO NAY (vd xe dang o doan chi mo cho xe may gio cao diem):
    // tinh lai bo qua luat theo gio va canh bao tren man hinh, thay vi bo mac nguoi lai.
    static uint8_t none[64] = {0};
    R_.setTargets(T, nt, none, 0xFFFFFFFFu);
    ok = R_.queryFwd(S, ns, none, path, cost, &si, &di);
    timedFallback = ok;
  }
  if (ok) for (int i = 0; i < nt; i++) if (T[i].node == path.back()) { di = i; break; }
  lastSettled = R_.settled; lastRelaxed = R_.relaxed; lastMiss = P_.cache()->misses;
  // mo hinh thoi gian ESP32-S3 240 MHz + the SD SPI 40 MHz: 4 us/nut, 0,8 us/canh, 1,3 ms/trang 4 KB doc the
  lastRouteMsEst = lastSettled * 0.004f + lastRelaxed * 0.0008f + lastMiss * 1.3f;
  // dong ho tinh tu LUC TINH XONG (tinh lau tren the: khong de het gio an/khoang cach ngay khi vua tinh xong -> tinh lai lien tuc)
  double tEnd = fix.t + (g_navClock ? g_navClock() - tStart : 0); lastCompS_ = tEnd - fix.t;
  if (!ok || si < 0 || di < 0) { failN_++; lastRerouteT_ = tEnd; state = NS_NO_ROUTE; failCode = 3 + (ok ? 1 : 0) + (si < 0 ? 2 : 0); return false; }
  std::vector<uint32_t> arcs; arcs.reserve(path.size());
  for (uint32_t n : path) arcs.push_back(P_.nodeArc(n) & 0x7FFFFFFFu);
  float sa = sc[si].along, ea = tc[di].along;
  if (arcs.size() == 1 && ea < sa) ea = sa;
  buildRoute(P_, arcs, sa, ea, route);
  srcArc = arcs[0];
  s = 0; evidence = 0; wrongWay = 0; flyBoost_ = 0; stopT_ = 0; offTravel_ = 0; adm_.clear(); admS_ = -1e9f; xtDR_ = 0; drAnchorT_ = -1;
  state = NS_ON_ROUTE;
  if (reroute) { reroutes++; events |= EV_REROUTED; }
  failN_ = 0;
  graceT_ = tEnd + prm.graceTime; heldMan_ = -1; shownMan_ = -1; headMis = 0; offSinceT_ = -1; nAnc_ = 0; ancHead_ = 0; sDR = -1; lastAncT_ = -1e9; graceS_ = prm.graceDist; graceOdo_ = odo_; lastRerouteT_ = tEnd;
  progress(fix);
  return true;
}

void Navigator::progress(const GpsFix& fix) {
  int nat = -1;
  for (size_t i = 0; i < route.man.size(); i++) if (route.man[i].s > s + 3) { nat = (int)i; break; }
  // Giu chi dan vua qua tren banner cho toi khi XAC NHAN xe da re dung (di them >= 15 m tren nhanh ra, huong khop tuyen).
  // Neu xe bo lo cho re, banner van hien "Re trai ... Ngay day" thay vi nhay sang chi dan ke tiep, cho den luc tinh lai duong.
  if (shownMan_ >= 0 && shownMan_ < (int)route.man.size() && nat != shownMan_ && heldMan_ < 0) {
    uint8_t ty = route.man[shownMan_].type;
    if (ty != M_STRAIGHT && ty != M_ARRIVE && (nat < 0 || nat > shownMan_)) { heldMan_ = shownMan_; heldOdo_ = odo_; }
  }
  if (heldMan_ >= 0) {
    double gone = odo_ - heldOdo_;
    bool confirmed = gone >= prm.holdConfirmDist && minHeadDiff < prm.headMisDeg && dRoute < 15.f;
    bool nextSoon = nat >= 0 && route.man[nat].s - s < 40.f;
    if (confirmed || nextSoon || gone > 120.0 || heldMan_ >= (int)route.man.size()) heldMan_ = -1;
  }
  if (heldMan_ >= 0) { nextMan = heldMan_; distToNext = 0; }
  else { nextMan = nat; distToNext = nat >= 0 ? route.man[nat].s - s : 0; }
  shownMan_ = nextMan;
  remainM = std::max(0.f, route.total - s);
  remainS = route.total > 0 ? route.totalTime * remainM / route.total : 0;
  (void)fix;
}

// Tap cung co the toi duoc khi roi tuyen: tu cac nga re cua tuyen trong [s-200, s+40] di ra cac nhanh
// KHONG thuoc tuyen, lan tiep toi quang duong L. Ngoai tap nay, mot duong song song chi la nhieu GPS.
void Navigator::buildAdmissible(float L) {
  adm_.clear(); admD_.clear();
  struct Q { uint32_t j; float d; }; std::vector<Q> q;
  for (size_t k = 0; k < route.juncAt.size(); k++) {
    uint32_t J = route.juncAt[k]; if (J == NONE) continue;
    float sj = route.arcS[k + 1];
    if (sj < s - 200 || sj > s + 40) continue;
    q.push_back({J, std::max(0.f, s - sj)});
  }
  // nga re dau tuyen (xe co the quay dau ngay tu dau)
  for (size_t h = 0; h < q.size() && adm_.size() < 400; h++) {
    JuncRec jr; P_.junc(q[h].j, jr);
    for (uint32_t i = 0; i < jr.nout; i++) {
      uint32_t o = P_.juncOut(jr.out_off + i);
      bool onRoute = false;
      for (size_t r = 0; r + 1 < route.arcs.size(); r++) if (route.juncAt[r] == q[h].j && route.arcs[r + 1] == o) { onRoute = true; break; }
      if (onRoute) continue;
      bool seen = false; for (uint32_t a : adm_) if (a == o) { seen = true; break; }
      if (seen) continue;
      adm_.push_back(o); admD_.push_back(q[h].d);
      SegRec sr; P_.seg(o >> 1, sr);
      float nd = q[h].d + sr.len_dm / 10.f;
      if (nd < L && q.size() < 300) q.push_back({(o & 1) ? sr.jA : sr.jB, nd});
    }
  }
  admS_ = s; admL_ = L; admCount = (uint32_t)adm_.size();
}

// Bo loc vi tri: du doan bang van toc Doppler (toc do + huong cua GPS, it bi da duong anh huong),
// chan diem nhay vo ly (da duong o khu nha cao tang). Diem lech dai > 10 s moi duoc chap nhan dan.
GpsFix Navigator::filterFix(const GpsFix& raw, double dt) {
  GpsFix f = raw;
  if (!raw.valid) return f;
  if (!fInit_) { fLat = raw.lat; fLon = raw.lon; fInit_ = true; fSig = raw.hacc; lastCourse_ = raw.course; return f; }
  LocalProj pr; pr.initE7(fLat, fLon);
  float v = raw.speed, c = raw.speed > 1.0f ? raw.course : lastCourse_;
  if (raw.speed > 1.0f) lastCourse_ = raw.course;
  float px = raw.speed > 0.8f ? v * (float)dt * sinf(c * (float)kPi / 180) : 0, py = raw.speed > 0.8f ? v * (float)dt * cosf(c * (float)kPi / 180) : 0;
  float mx, my; pr.toXY(raw.lat, raw.lon, mx, my);
  float ix = mx - px, iy = my - py, inn = sqrtf(ix * ix + iy * iy);
  float sig = std::max(3.f, raw.hacc);
  float gate = std::max(3 * sig, 8.f + 2.f * v * (float)dt);
  float K = (float)(dt / (0.8 + dt));                        // lam tron ~0,8 s
  if (inn < gate) { fOutlier = false; outlierT = 0; }
  else {
    fOutlier = true; outlierT += (float)dt;
    K = outlierT > 10 ? 0.15f : 0.f;                          // lech keo dai -> chap nhan dan
  }
  float nx = px + K * ix, ny = py + K * iy;
  int32_t la, lo; pr.toLL(nx, ny, la, lo); fLat = la; fLon = lo;
  fSig = fOutlier ? std::min(25.f, fSig + 0.6f * (float)dt) : std::max(3.f, 0.6f * sig);
  f.lat = fLat; f.lon = fLon; f.hacc = fSig;
  return f;
}

// vi tri doc tuyen theo Doppler: moi diem neo (s_a, odo_a) trong 40 s gan nhat du doan s_a + (odo - odo_a); lay TRUNG VI.
// Mot dot da duong (3-12 s) chi lam hong vai diem neo -> trung vi van dung.
void Navigator::updateSDR(double t) {
  float v[24]; int n = 0;
  for (int i = 0; i < nAnc_; i++) { const Anchor& a = anc_[i]; if (t - a.t <= 40) v[n++] = a.s + (float)(odo_ - a.odo); }
  if (n < 3) { sDR = -1; return; }
  std::sort(v, v + n); sDR = v[n / 2];
}

void Navigator::update(const GpsFix& rawFix, float yawRate) {
  events = 0;
  double dt = lastT_ < 0 ? 0.1 : rawFix.t - lastT_;
  if (dt <= 0) dt = 0.1;
  lastT_ = rawFix.t;
  GpsFix fix = filterFix(rawFix, dt);
  if (state == NS_IDLE || state == NS_NO_ROUTE || state == NS_OUT_OF_MAP || state == NS_ARRIVED) {
    if (fix.valid) { dispLat = fix.lat; dispLon = fix.lon; if (fix.speed > 2) dispHeading = fix.course; }
    if ((state == NS_NO_ROUTE || state == NS_OUT_OF_MAP) && fix.valid &&
        fix.t - lastRerouteT_ > std::max(failN_ >= 3 ? 60.0 : 5.0, 4 * lastCompS_)) { lastRerouteT_ = fix.t; compute(fix, true); }
    return;
  }
  // ---- 1. mat GPS / sai so qua lon: chay mu theo tuyen, khong ket luan lech ----
  if (!fix.valid || fix.hacc > 75) {   // 75 m ~ HDOP 30: van nhan fix yeu (3 ve tinh), chi bo khi qua te
    if (state != NS_NO_GPS) events |= EV_GPS_LOST;
    noGpsT_ += dt;
    if (noGpsT_ > 1.0) fInit_ = false;          // co GPS lai: khoi tao lai bo loc (xe da di mot doan)
    if (noGpsT_ < prm.maxDeadReckon) s = std::min(route.total, s + lastSpeed_ * (float)dt);
    dispHeading = fmodf(dispHeading + yawRate * (float)dt + 360, 360);
    state = NS_NO_GPS; progress(fix); return;
  }
  if (state == NS_NO_GPS) { events |= EV_GPS_BACK; state = NS_ON_ROUTE; }
  noGpsT_ = 0;
  float sig = clampf(fix.hacc, 5, 25);
  bool moving = fix.speed > 1.5f;
  float ds = haveLast_ ? distE7(lastLat_, lastLon_, fix.lat, fix.lon) : 0;
  ds = std::min(ds, std::max(fix.speed, 1.f) * (float)dt * 2 + 1);
  lastLat_ = fix.lat; lastLon_ = fix.lon; haveLast_ = true; lastSpeed_ = fix.speed;
  LocalProj pr; pr.initE7(fix.lat, fix.lon);
  // ---- 2. chieu len tuyen trong cua so [s-40, s+tam nhin] ----
  float look = 60 + std::max(fix.speed, 3.f) * (float)dt * 2 + 3 * sig;
  float lo = s - 40, hi = s + look;
  size_t i0 = std::lower_bound(route.ptS.begin(), route.ptS.end(), lo) - route.ptS.begin();
  if (i0 > 0) i0--;
  float bestR = 1e9f, bestS = s, bestD = 1e9f, bestB = dispHeading; size_t bestIdx = 0; float bt = 0;
  for (size_t i = i0; i + 1 < route.pts.size() && route.ptS[i] <= hi; i++) {
    float ax, ay, bx, by, t;
    pr.toXY(route.pts[i].lat, route.pts[i].lon, ax, ay); pr.toXY(route.pts[i + 1].lat, route.pts[i + 1].lon, bx, by);
    float d = projSeg(0, 0, ax, ay, bx, by, t);
    float b = bearingXY(bx - ax, by - ay);
    float r = d + headPen(fix.course, b, moving);
    if (r < bestR) { bestR = r; bestD = d; bestB = b; bestIdx = i; bt = t; bestS = route.ptS[i] + t * (route.ptS[i + 1] - route.ptS[i]); }
  }
  dRoute = bestD;
  // ---- 3. ung vien ngoai tuyen gan nhat ----
  static ArcCand oc[24];
  int no = findArcs(P_, fix.lat, fix.lon, std::max(35.f, 3 * sig), oc, 24);
  size_t a0 = 0, a1 = route.arcs.size();
  { float wlo = s - 60, whi = s + 200;
    while (a0 + 1 < route.arcS.size() && route.arcS[a0 + 1] < wlo) a0++;
    a1 = a0; while (a1 < route.arcs.size() && route.arcS[a1] <= whi) a1++; }
  float rOff = 1e9f; int bo = -1;
  float L = std::min(350.f, offTravel_ + 80.f);
  if (no && (fabsf(s - admS_) > 10 || fabsf(L - admL_) > 20)) buildAdmissible(L);
  for (int k = 0; k < no; k++) {
    if (!admissible(oc[k].arc)) continue;      // khong noi voi nga re vua qua -> khong the dang o do
    // xe dang chay > 3 m/s: huong Doppler cua GPS trung huong con duong xe dang di (sai < 45 do)
    if (fix.speed > 3 && fabsf(angDiff(fix.course, oc[k].bearing)) > 45) continue;
    bool onR = false;
    for (size_t q = a0; q < a1; q++) if ((route.arcs[q] >> 1) == oc[k].seg) { onR = true; break; }
    if (onR) continue;
    float r = oc[k].dist + headPen(fix.course, oc[k].bearing, moving) + 6.f;    // 6 m "uu tien" cho tuyen dang di
    if (r < rOff) { rOff = r; bo = k; }
  }
  // ---- 3a. odometer Doppler + diem neo doc tuyen ----
  if (rawFix.speed > 0.5f) odo_ += rawFix.speed * dt;
  if (bestD < std::max(4.f, 0.8f * sig) && !fOutlier && moving && fix.t - lastAncT_ >= 1.0) {
    anc_[ancHead_] = {bestS, odo_, fix.t}; ancHead_ = (ancHead_ + 1) % 24; if (nAnc_ < 24) nAnc_++; lastAncT_ = fix.t;
  }
  updateSDR(fix.t);
  // ---- 3b. dich ngang theo Doppler + diem neo chay mu (DR) ----
  if (bestD < std::max(4.f, 0.8f * sig)) {                 // dang chac chan tren tuyen: neo lai
    xtDR_ = 0; drAnchorT_ = fix.t; drX_ = drY_ = 0;
    if (bestIdx + 1 < route.pts.size()) { drLat_ = (int32_t)(route.pts[bestIdx].lat + bt * (route.pts[bestIdx + 1].lat - route.pts[bestIdx].lat));
                                          drLon_ = (int32_t)(route.pts[bestIdx].lon + bt * (route.pts[bestIdx + 1].lon - route.pts[bestIdx].lon)); }
  } else if (rawFix.speed > 1.0f) {
    float c = rawFix.course * (float)kPi / 180;
    xtDR_ += rawFix.speed * (float)dt * sinf(angDiff(rawFix.course, bestB) * (float)kPi / 180);
    drX_ += rawFix.speed * (float)dt * sinf(c); drY_ += rawFix.speed * (float)dt * cosf(c);
  }
  // vi tri chay mu (neo tren tuyen + quang duong Doppler) -> khoang cach toi tuyen theo Doppler
  float dDR = bestD;
  if (drAnchorT_ > 0 && fix.t - drAnchorT_ < 60 && bestD >= std::max(4.f, 0.8f * sig)) {
    LocalProj pa; pa.initE7(drLat_, drLon_); int32_t la, lo; pa.toLL(drX_, drY_, la, lo);
    float qx, qy; pr.toXY(la, lo, qx, qy);
    dDR = 1e9f;
    for (size_t i = i0; i + 1 < route.pts.size() && route.ptS[i] <= hi + 100; i++) {
      float ax, ay, bx, by, t2;
      pr.toXY(route.pts[i].lat, route.pts[i].lon, ax, ay); pr.toXY(route.pts[i + 1].lat, route.pts[i + 1].lon, bx, by);
      dDR = std::min(dDR, projSeg(qx, qy, ax, ay, bx, by, t2));
    }
  }
  xtDR = dDR;
  // ---- 3c. HINH DANG duong di theo huong Doppler ----
  // Da duong (multipath) chi DICH vi tri, khong doi van toc Doppler. Xe that su roi tuyen (re nham, di thang khi tuyen re)
  // thi huong Doppler khong con khop VOI BAT KY doan tuyen nao trong +-50 m quanh tien do s (du s co sai vai chuc met).
  float minHd = 180.f;
  // Cua so theo vi tri doc tuyen DOPPLER (sDR, khong bi da duong day) neu co: xe da qua nga re thi doan TRUOC nga re
  // khong con duoc tinh la "khop" (truoc day xe di thang qua cho re van khop huong voi doan dang toi nga re).
  float wLo = s - 50, wHi = s + 50;
  if (sDR >= 0) { wLo = std::max(s - 50, sDR - 30); wHi = std::max(s, sDR) + 50; }
  { size_t j0 = std::lower_bound(route.ptS.begin(), route.ptS.end(), wLo) - route.ptS.begin(); if (j0 > 0) j0--;
    for (size_t i = j0; i + 1 < route.pts.size() && route.ptS[i] <= wHi; i++) {
      if (route.ptS[i + 1] - route.ptS[i] < 0.5f) continue;
      float ax, ay, bx, by; pr.toXY(route.pts[i].lat, route.pts[i].lon, ax, ay); pr.toXY(route.pts[i + 1].lat, route.pts[i + 1].lon, bx, by);
      minHd = std::min(minHd, fabsf(angDiff(fix.course, bearingXY(bx - ax, by - ay))));
    } }
  minHeadDiff = minHd;
  if (rawFix.speed > 3.f) { if (minHd > prm.headMisDeg) headMis += ds; else headMis = std::max(0.f, headMis - 0.3f * ds); }
  headMis = std::min(headMis, 200.f);
  bool shapeOff = headMis >= prm.headMisDist;                       // hinh dang duong di da khac tuyen
  if (bestD > std::max(prm.minOffDist, 1.5f * sig)) { if (offSinceT_ < 0) offSinceT_ = fix.t; } else offSinceT_ = -1;
  bool shiftLong = offSinceT_ >= 0 && fix.t - offSinceT_ >= prm.shiftOnlyTime;   // lech ngang keo dai hon 1 dot da duong
  // lech khoi tuyen co that khong: hinh dang khac tuyen, HOAC lech ngang cung huong nhung qua lau (duong song hanh)
  bool lateralOk = shapeOff || shiftLong;
  // an han sau khi tinh lai: theo THOI GIAN va QUANG DUONG XE DA DI (odometer Doppler), KHONG theo tien do tren tuyen moi:
  // neu tuyen moi sai (xe khong di tren no) thi tien do s dung yen -> truoc day an han keo dai mai, khong bao lech lai duoc.
  bool grace = fix.t < graceT_ || (graceS_ > 0 && odo_ - graceOdo_ < graceS_);
  OffCause cause = OC_NONE;
  // ---- 4. tich luy bang chung (theo quang duong di, khong theo so lan doc GPS) ----
  if (moving && !grace) {
    float w = std::min(ds / 5.f, 2.f);
    if (bo >= 0) { float llr = (bestR * bestR - rOff * rOff) / (2 * sig * sig); evidence = std::max(0.f, evidence + clampf(llr, -4, 4) * w); }
    else evidence = std::max(0.f, evidence - 0.5f * w);
    if (bestD < sig) evidence *= 0.7f;
    if (bestD > std::max(prm.minOffDist, 1.5f * sig)) offTravel_ += ds; else offTravel_ = std::max(0.f, offTravel_ - ds);
    if (evidence > prm.evidenceTrip && bestD > std::max(prm.minOffDist, 1.5f * sig) && offTravel_ >= prm.minOffTravel && lateralOk) cause = OC_EVIDENCE;
    // 4b. di nguoc chieu tuyen (quay dau giua duong)
    // (chi khi KHONG co doan tuyen nao gan xe cung chieu: tuyen tu quay dau phia truoc thi khong tinh la di nguoc)
    if (fix.speed > 2 && fabsf(angDiff(fix.course, bestB)) > 130 && bestD < 30 && minHd > 130) wrongWay += ds; else wrongWay = std::max(0.f, wrongWay - ds);
    if (wrongWay > prm.wrongWayDist) cause = OC_WRONG_WAY;
    // 4c. re sai o nga re cua tuyen: nhanh dang di xuat phat tu chinh nga re do
    if (bo >= 0 && bestD > 10) {
      const ArcCand& c = oc[bo];
      for (size_t q = a0; q + 1 < a1 && q < route.juncAt.size(); q++) {
        uint32_t J = route.juncAt[q];
        if (J == NONE || route.arcS[q + 1] < s - 30 || route.arcS[q + 1] > s + 40) continue;
        // nhanh sai phai: bat dau tu nga re J, xe da vao >= 10 m, huong xe khop nhanh, va nhanh nay re khac huong tuyen > 25 do
        // huong TUYEN di ra khoi nga re J (15 m dau cua cung sau J)
        float outB = bestB;
        { float s0 = route.arcS[q + 1], s1 = s0 + 15; size_t k0 = std::lower_bound(route.ptS.begin(), route.ptS.end(), s0) - route.ptS.begin();
          size_t k1 = std::lower_bound(route.ptS.begin(), route.ptS.end(), s1) - route.ptS.begin();
          if (k1 >= route.pts.size()) k1 = route.pts.size() - 1; if (k0 > 0 && k0 >= k1) k0 = k1 - 1;
          if (k1 > k0) { float ax, ay, bx, by; pr.toXY(route.pts[k0].lat, route.pts[k0].lon, ax, ay); pr.toXY(route.pts[k1].lat, route.pts[k1].lon, bx, by); outB = bearingXY(bx - ax, by - ay); } }
        float dBranch = fabsf(angDiff(fix.course, c.bearing)), dRouteOut = fabsf(angDiff(fix.course, outB));
        // Doppler phai RO RANG nghieng ve nhanh sai hon huong tuyen di ra (da duong chi dich vi tri, khong doi huong)
        // Doppler xac nhan xe DA QUA nga re (da duong co the day vi tri vuot truoc nga re khi xe chua toi)
        bool passedJ = sDR < 0 || sDR >= route.arcS[q + 1] + prm.missedTurnAlong;
        if (c.tailJ == J && c.along > prm.missedTurnAlong && passedJ && c.dist < 6 + sig && dBranch < 30 && dBranch + 15 < dRouteOut &&
            fabsf(angDiff(c.bearing, outB)) > 25 && !fOutlier) { cause = OC_MISSED_TURN; break; }
      }
    }
    if (bestD > prm.farDist && offTravel_ >= 10 && !fOutlier && (lateralOk || bestD > 1.5f * prm.farDist)) cause = OC_FAR;
    // 4d. "lac": huong Doppler KHONG khop doan tuyen nao suot >= prm.lostShapeDist m va xe xa tuyen > 12 m
    // (vd xe bo lo loi ra roi chay vong quanh bung binh: luon trong 60 m quanh tuyen, khong co cung "ngoai tuyen" hop le)
    if (headMis >= prm.lostShapeDist && bestD > std::max(prm.minOffDist, 1.5f * sig) && offTravel_ >= prm.lostShapeDist && !fOutlier) cause = OC_FAR;
  }
  // ---- 5. dung lau tren cau vuot? (cau vuot khong co den do) -> nghieng ve duong ben duoi ----
  if (fix.speed < 0.8f) {
    stopT_ += dt;
    if (stopT_ > 8 && flyBoost_ == 0 && bo >= 0 && oc[bo].layer <= 0 && oc[bo].dist < 15 && bestIdx < route.ptArc.size()) {
      SegRec sr; P_.seg(route.arcs[route.ptArc[bestIdx]] >> 1, sr);
      if ((sr.flags & SF_BRIDGE) && sr.layer > 0) { evidence += 4; flyBoost_ = 1; }
    }
  } else stopT_ = 0;
  // ---- 6. ket luan ----
  if (cause != OC_NONE && fix.t - lastRerouteT_ >= std::max((double)prm.minRerouteGap, 2 * lastCompS_)) {
    lastCause = cause; events |= EV_OFFROUTE; state = NS_REROUTING;
    compute(fix, true);
    return;
  }
  // ---- 7. cap nhat tien do ----
  if (!(bestS < s - 5)) s = std::max(s, bestS); else if (moving && fabsf(angDiff(fix.course, bestB)) > 130) {}  // khong lui
  if (bestD < 30 && bestIdx + 1 < route.pts.size()) {
    int32_t la = (int32_t)(route.pts[bestIdx].lat + bt * (route.pts[bestIdx + 1].lat - route.pts[bestIdx].lat));
    int32_t lo2 = (int32_t)(route.pts[bestIdx].lon + bt * (route.pts[bestIdx + 1].lon - route.pts[bestIdx].lon));
    dispLat = la; dispLon = lo2;
    dispHeading = moving ? fix.course : bestB;
    if (moving && fabsf(angDiff(fix.course, bestB)) < 40) dispHeading = bestB;   // dang theo tuyen: ve theo huong duong
  } else { dispLat = fix.lat; dispLon = fix.lon; if (moving) dispHeading = fix.course; }
  progress(fix);
  // ---- 8. toi noi ----
  if (route.total - s < 15 || distE7(fix.lat, fix.lon, dLat_, dLon_) < 20) { state = NS_ARRIVED; events |= EV_ARRIVED; }
}

}  // namespace nav
