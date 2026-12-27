#include "router.h"
#include "mem.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <algorithm>

namespace nav {

static const int kMaxPts = 4096;

int arcPoints(Package& P, uint32_t arc, LatLonE7* out, int cap) {
  SegRec s; if (!P.seg(arc >> 1, s)) return 0;
  int n = s.npts < cap ? s.npts : cap;
  for (int k = 0; k < n; k++) {
    uint32_t i = (arc & 1) ? s.geom_off + s.npts - 1 - k : s.geom_off + k;
    out[k] = P.point(i);
  }
  return n;
}

int findArcs(Package& P, int32_t latE7, int32_t lonE7, float r, ArcCand* out, int cap) {
  LocalProj pr; pr.initE7(latE7, lonE7);
  int32_t dLat = (int32_t)(r / 110574.0 / kDegE7) + 1, dLon = (int32_t)(r / pr.kx / kDegE7) + 1;
  int r0 = (latE7 - dLat - P.gLat0) / P.gStep, r1 = (latE7 + dLat - P.gLat0) / P.gStep;
  int c0 = (lonE7 - dLon - P.gLon0) / P.gStep, c1 = (lonE7 + dLon - P.gLon0) / P.gStep;
  static uint32_t seen[2048]; int nseen = 0;
  static LatLonE7* pts = (LatLonE7*)big_alloc(sizeof(LatLonE7) * kMaxPts);   // 32 KB -> PSRAM
  int n = 0;
  for (int rr = r0; rr <= r1; rr++) for (int cc = c0; cc <= c1; cc++) {
    uint32_t b, e; if (rr < 0 || cc < 0 || !P.cell(rr, cc, b, e)) continue;
    for (uint32_t k = b; k < e; k++) {
      uint32_t sid = P.cellSeg(k);
      if (sid >= P.numRoutSeg) continue;
      bool dup = false; for (int q = 0; q < nseen; q++) if (seen[q] == sid) { dup = true; break; }
      if (dup) continue; if (nseen < 2048) seen[nseen++] = sid;
      SegRec s; P.seg(sid, s);
      if (!(s.flags & SF_ROUTABLE)) continue;
      int np = s.npts < kMaxPts ? s.npts : kMaxPts;
      float best = 1e9f, bestAlong = 0, bestBear = 0, acc = 0, px, py, qx, qy;
      for (int q = 0; q < np; q++) pts[q] = P.point(s.geom_off + q);
      pr.toXY(pts[0].lat, pts[0].lon, px, py);
      for (int q = 1; q < np; q++) {
        pr.toXY(pts[q].lat, pts[q].lon, qx, qy);
        float t, d = projSeg(0, 0, px, py, qx, qy, t), L = sqrtf((qx - px) * (qx - px) + (qy - py) * (qy - py));
        if (d < best) { best = d; bestAlong = acc + t * L; bestBear = bearingXY(qx - px, qy - py); }
        acc += L; px = qx; py = qy;
      }
      if (best > r) continue;
      float len = s.len_dm / 10.f;
      for (int dir = 0; dir < 2; dir++) {
        if (!(s.flags & (dir ? SF_BWD : SF_FWD))) continue;
        uint32_t arc = sid * 2 + dir, node = P.arcNode(arc);
        if (node == NONE) continue;
        ArcCand c; c.arc = arc; c.seg = sid; c.node = node; c.dir = dir; c.cls = s.cls; c.layer = s.layer; c.segFlags = s.flags;
        c.dist = best; c.len = len;
        float al = bestAlong * (acc > 0 ? len / acc : 1);
        c.along = dir ? len - al : al;
        c.bearing = dir ? fmodf(bestBear + 180, 360) : bestBear;
        c.time_ds = dir ? s.time_b : s.time_f;
        c.tailJ = dir ? s.jB : s.jA; c.headJ = dir ? s.jA : s.jB;
        if (n < cap) out[n++] = c;
        else { int w = 0; for (int q = 1; q < n; q++) if (out[q].dist > out[w].dist) w = q; if (out[w].dist > c.dist) out[w] = c; }
      }
    }
  }
  std::sort(out, out + n, [](const ArcCand& a, const ArcCand& b) { return a.dist < b.dist; });
  return n;
}

// ------------------------- Router -------------------------
Router::Router(Package& p, uint32_t bits) : P_(p) {
  cap_ = 1u << bits; mask_ = cap_ - 1;
  for (int s = 0; s < 2; s++) { tab_[s] = (Ent*)big_alloc(sizeof(Ent) * cap_); for (uint32_t i = 0; i < cap_; i++) tab_[s][i].key = NONE; }
}
Router::~Router() { free(tab_[0]); free(tab_[1]); }
void Router::clearSide(int s) { for (uint32_t i : used_[s]) tab_[s][i].key = NONE; used_[s].clear(); }
void Router::clear() { clearSide(0); clearSide(1); bwValid_ = false; }
Router::Ent* Router::get(int side, uint32_t node, bool create) {
  uint32_t h = (node * 2654435761u) & mask_;
  for (uint32_t probe = 0; probe < cap_; probe++) {
    Ent& e = tab_[side][h];
    if (e.key == node) return &e;
    if (e.key == NONE) { if (!create || used_[side].size() > cap_ * 3 / 4) return nullptr; e.key = node; e.dist = NONE; e.parent = NONE; e.mid = NONE; used_[side].push_back(h); return &e; }
    h = (h + 1) & mask_;
  }
  return nullptr;
}

struct HeapItem { uint32_t key, node; };
struct MinHeap {
  std::vector<HeapItem> v;
  void push(uint32_t k, uint32_t n) { v.push_back({k, n}); size_t i = v.size() - 1; while (i) { size_t p = (i - 1) / 2; if (v[p].key <= v[i].key) break; std::swap(v[p], v[i]); i = p; } }
  HeapItem pop() { HeapItem t = v[0]; v[0] = v.back(); v.pop_back(); size_t i = 0, n = v.size(); for (;;) { size_t l = 2 * i + 1, r = l + 1, m = i; if (l < n && v[l].key < v[m].key) m = l; if (r < n && v[r].key < v[m].key) m = r; if (m == i) break; std::swap(v[m], v[i]); i = m; } return t; }
  bool empty() const { return v.empty(); }
  uint32_t top() const { return v[0].key; }
};

void Router::setTargets(const SearchEnd* dst, int nd, const uint8_t* act, uint32_t slot) {
  clearSide(1); bwValid_ = false; bwSettled = 0;
  MinHeap H;
  for (int i = 0; i < nd; i++) { Ent* e = get(1, dst[i].node, true); if (e && dst[i].init < e->dist) { e->dist = dst[i].init; e->parent = NONE; e->mid = NONE; H.push(e->dist, dst[i].node); } }
  static ChEdge buf[512];
  while (!H.empty()) {                       // khong dung som: lay TRON vung di len tu dich
    HeapItem it = H.pop(); Ent* e = get(1, it.node, false);
    if (!e || it.key > e->dist) continue;
    if (++bwSettled > maxSettle) break;
    uint32_t cnt = P_.chEdges(false, it.node, buf, 512); if (cnt > 512) cnt = 512;
    for (uint32_t k = 0; k < cnt; k++) {
      uint32_t w = buf[k].w, mid = buf[k].mid;
      if (w & CH_COND) { if (P_.condSetBlocked(mid, act)) continue; w &= ~CH_COND; mid = NONE; }
      Ent* t = get(1, buf[k].n, true); if (!t) continue;
      if (e->dist + w < t->dist) { t->dist = e->dist + w; t->parent = it.node; t->mid = mid; H.push(t->dist, buf[k].n); }
    }
  }
  bwValid_ = true; bwSlot_ = slot;
}

bool Router::queryFwd(const SearchEnd* src, int ns, const uint8_t* act, std::vector<uint32_t>& path, uint32_t& cost, int* srcIdx, int* dstIdx) {
  clearSide(0); path.clear(); settled = relaxed = 0;
  MinHeap H;
  for (int i = 0; i < ns; i++) { Ent* e = get(0, src[i].node, true); if (e && src[i].init < e->dist) { e->dist = src[i].init; e->parent = NONE; e->mid = NONE; H.push(e->dist, src[i].node); } }
  uint32_t best = NONE, meet = NONE;
  static ChEdge buf[512];
  while (!H.empty()) {
    if (H.top() >= best) break;
    HeapItem it = H.pop(); Ent* e = get(0, it.node, false);
    if (!e || it.key > e->dist) continue;
    if (++settled > maxSettle) break;
    Ent* o = get(1, it.node, false);
    if (o && o->dist != NONE && e->dist + o->dist < best) { best = e->dist + o->dist; meet = it.node; }
    uint32_t cnt = P_.chEdges(true, it.node, buf, 512); if (cnt > 512) cnt = 512;
    for (uint32_t k = 0; k < cnt; k++) {
      uint32_t w = buf[k].w, mid = buf[k].mid;
      if (w & CH_COND) { if (P_.condSetBlocked(mid, act)) continue; w &= ~CH_COND; mid = NONE; }
      Ent* t = get(0, buf[k].n, true); if (!t) continue;
      relaxed++;
      if (e->dist + w < t->dist) { t->dist = e->dist + w; t->parent = it.node; t->mid = mid; H.push(t->dist, buf[k].n); }
    }
  }
  if (meet == NONE) return false;
  cost = best;
  bool ok = buildPath(meet, path);
  if (srcIdx) { *srcIdx = -1; for (int i = 0; i < ns; i++) if (src[i].node == path.front()) *srcIdx = i; }
  if (dstIdx) *dstIdx = -1;
  return ok;
}

bool Router::buildPath(uint32_t meet, std::vector<uint32_t>& path) {
  std::vector<uint32_t> fchain, bchain, fmid, bmid;
  for (uint32_t x = meet;;) { Ent* e = get(0, x, false); if (!e) return false; fchain.push_back(x); fmid.push_back(e->mid); if (e->parent == NONE) break; x = e->parent; }
  std::reverse(fchain.begin(), fchain.end()); std::reverse(fmid.begin(), fmid.end());
  for (uint32_t x = meet;;) { Ent* e = get(1, x, false); if (!e) return false; if (e->parent == NONE) break; bchain.push_back(e->parent); bmid.push_back(e->mid); x = e->parent; }
  path.push_back(fchain[0]);
  for (size_t i = 1; i < fchain.size(); i++) unpack(fchain[i - 1], fchain[i], fmid[i], path);
  uint32_t prev = meet;
  for (size_t i = 0; i < bchain.size(); i++) { unpack(prev, bchain[i], bmid[i], path); prev = bchain[i]; }
  return true;
}

bool Router::query(const SearchEnd* src, int ns, const SearchEnd* dst, int nd, const uint8_t* act,
                   std::vector<uint32_t>& path, uint32_t& cost, int* srcIdx, int* dstIdx) {
  clear(); path.clear(); settled = relaxed = 0;
  MinHeap H[2];
  for (int i = 0; i < ns; i++) { Ent* e = get(0, src[i].node, true); if (e && src[i].init < e->dist) { e->dist = src[i].init; e->parent = NONE; H[0].push(e->dist, src[i].node); } }
  for (int i = 0; i < nd; i++) { Ent* e = get(1, dst[i].node, true); if (e && dst[i].init < e->dist) { e->dist = dst[i].init; e->parent = NONE; H[1].push(e->dist, dst[i].node); } }
  uint32_t best = NONE, meet = NONE;
  static ChEdge buf[512];
  while (!H[0].empty() || !H[1].empty()) {
    uint32_t k0 = H[0].empty() ? NONE : H[0].top(), k1 = H[1].empty() ? NONE : H[1].top();
    if ((k0 < k1 ? k0 : k1) >= best) break;
    int side = k0 <= k1 ? 0 : 1;
    HeapItem it = H[side].pop();
    Ent* e = get(side, it.node, false);
    if (!e || it.key > e->dist) continue;
    if (++settled > maxSettle) break;
    Ent* o = get(side ^ 1, it.node, false);
    if (o && o->dist != NONE && e->dist + o->dist < best) { best = e->dist + o->dist; meet = it.node; }
    uint32_t cnt = P_.chEdges(side == 0, it.node, buf, 512);
    if (cnt > 512) cnt = 512;
    for (uint32_t k = 0; k < cnt; k++) {
      const ChEdge& ed = buf[k];
      uint32_t w = ed.w, mid = ed.mid;
      if (w & CH_COND) { if (P_.condSetBlocked(mid, act)) continue; w &= ~CH_COND; mid = NONE; }
      uint32_t nd2 = e->dist + w;
      Ent* t = get(side, ed.n, true); if (!t) continue;
      relaxed++;
      if (nd2 < t->dist) { t->dist = nd2; t->parent = it.node; t->mid = mid; H[side].push(nd2, ed.n); }
    }
  }
  if (meet == NONE) return false;
  cost = best;
  // dung day nut: s ... meet ... t
  std::vector<uint32_t> fchain, bchain;      // nut + mid cua canh di toi
  std::vector<uint32_t> fmid, bmid;
  for (uint32_t x = meet;;) { Ent* e = get(0, x, false); fchain.push_back(x); fmid.push_back(e->mid); if (e->parent == NONE) break; x = e->parent; }
  std::reverse(fchain.begin(), fchain.end()); std::reverse(fmid.begin(), fmid.end());
  for (uint32_t x = meet;;) { Ent* e = get(1, x, false); if (e->parent == NONE) break; bchain.push_back(e->parent); bmid.push_back(e->mid); x = e->parent; }
  path.push_back(fchain[0]);
  if (srcIdx) { *srcIdx = -1; for (int i = 0; i < ns; i++) if (src[i].node == fchain[0]) *srcIdx = i; }
  for (size_t i = 1; i < fchain.size(); i++) unpack(fchain[i - 1], fchain[i], fmid[i], path);
  uint32_t prev = meet;
  for (size_t i = 0; i < bchain.size(); i++) { unpack(prev, bchain[i], bmid[i], path); prev = bchain[i]; }
  if (dstIdx) { *dstIdx = -1; for (int i = 0; i < nd; i++) if (dst[i].node == path.back()) *dstIdx = i; }
  return true;
}

// bung canh u->w (co the la duong tat qua mid) thanh cac nut, them vao out (khong gom u)
void Router::unpack(uint32_t u, uint32_t w, uint32_t mid, std::vector<uint32_t>& out) {
  struct Job { uint32_t u, w, mid; };
  std::vector<Job> st; st.push_back({u, w, mid});
  while (!st.empty()) {
    Job j = st.back(); st.pop_back();
    if (j.mid == NONE) { out.push_back(j.w); continue; }
    ChEdge a, b;
    // u->mid nam trong bw[mid] (mid bi rut truoc u); mid->w nam trong fw[mid]
    bool okA = P_.chFindEdge(false, j.mid, j.u, a), okB = P_.chFindEdge(true, j.mid, j.w, b);
    uint32_t ma = okA && !(a.w & CH_COND) ? a.mid : NONE, mb = okB && !(b.w & CH_COND) ? b.mid : NONE;
    st.push_back({j.mid, j.w, mb});
    st.push_back({j.u, j.mid, ma});
  }
}

// ------------------------- tuyen duong -------------------------
bool buildRoute(Package& P, const std::vector<uint32_t>& arcs, float startAlong, float endAlong, Route& R) {
  R.arcs = arcs; R.arcS.clear(); R.pts.clear(); R.ptS.clear(); R.ptArc.clear(); R.juncAt.clear(); R.man.clear();
  R.startAlong = startAlong; R.endAlong = endAlong; R.total = 0; R.totalTime = 0;
  static LatLonE7* pts = (LatLonE7*)big_alloc(sizeof(LatLonE7) * kMaxPts);   // 32 KB -> PSRAM
  float s = 0;
  for (size_t i = 0; i < arcs.size(); i++) {
    uint32_t a = arcs[i]; SegRec sr; P.seg(a >> 1, sr);
    int n = arcPoints(P, a, pts, kMaxPts);
    float len = sr.len_dm / 10.f, from = (i == 0) ? startAlong : 0, to = (i + 1 == arcs.size()) ? endAlong : len;
    if (to < from) to = from;
    // tinh chieu dai hinh hoc de doi 'along' ra diem
    float geo = 0; for (int k = 1; k < n; k++) geo += distE7(pts[k - 1].lat, pts[k - 1].lon, pts[k].lat, pts[k].lon);
    float sc = geo > 0 ? len / geo : 1, acc = 0;
    R.arcS.push_back(s);
    for (int k = 0; k < n; k++) {
      float d = k ? distE7(pts[k - 1].lat, pts[k - 1].lon, pts[k].lat, pts[k].lon) * sc : 0;
      float a0 = acc, a1 = acc + d;
      if (k == 0) { if (from <= 0) { R.pts.push_back(pts[0]); R.ptS.push_back(s); R.ptArc.push_back(i); } acc = 0; continue; }
      if (a1 > from && a0 < to) {
        // diem bat dau giua doan
        if (a0 < from) { float t = (from - a0) / d; LatLonE7 q{(int32_t)(pts[k - 1].lat + t * (pts[k].lat - pts[k - 1].lat)), (int32_t)(pts[k - 1].lon + t * (pts[k].lon - pts[k - 1].lon))};
          R.pts.push_back(q); R.ptS.push_back(s); R.ptArc.push_back(i); }
        if (a1 <= to) { R.pts.push_back(pts[k]); R.ptS.push_back(s + (a1 - from)); R.ptArc.push_back(i); }
        else { float t = (to - a0) / d; LatLonE7 q{(int32_t)(pts[k - 1].lat + t * (pts[k].lat - pts[k - 1].lat)), (int32_t)(pts[k - 1].lon + t * (pts[k].lon - pts[k - 1].lon))};
          R.pts.push_back(q); R.ptS.push_back(s + (to - from)); R.ptArc.push_back(i); }
      }
      acc = a1;
    }
    uint32_t t = (a & 1) ? sr.time_b : sr.time_f;
    R.totalTime += (len > 0 ? (to - from) / len : 0) * t / 10.f;
    s += to - from;
    R.juncAt.push_back(i + 1 < arcs.size() ? ((a & 1) ? sr.jA : sr.jB) : NONE);
  }
  R.total = s;
  if (!R.pts.empty()) { R.destLat = R.pts.back().lat; R.destLon = R.pts.back().lon; }
  makeManeuvers(P, R);
  return !R.pts.empty();
}

// huong cua cung o dau / cuoi (lay diem cach ~15 m cho on dinh)
static float arcBear(Package& P, uint32_t arc, bool atEnd) {
  static LatLonE7* pts = (LatLonE7*)big_alloc(sizeof(LatLonE7) * kMaxPts);   // 32 KB -> PSRAM
  int n = arcPoints(P, arc, pts, kMaxPts);
  if (n < 2) return 0;
  LocalProj pr; float x, y, acc = 0, px = 0, py = 0;
  if (!atEnd) {
    pr.initE7(pts[0].lat, pts[0].lon);
    for (int k = 1; k < n; k++) { pr.toXY(pts[k].lat, pts[k].lon, x, y); acc += sqrtf((x - px) * (x - px) + (y - py) * (y - py)); px = x; py = y; if (acc >= 15 || k == n - 1) return bearingXY(x, y); }
  } else {
    pr.initE7(pts[n - 1].lat, pts[n - 1].lon);
    for (int k = n - 2; k >= 0; k--) { pr.toXY(pts[k].lat, pts[k].lon, x, y); acc += sqrtf((x - px) * (x - px) + (y - py) * (y - py)); px = x; py = y; if (acc >= 15 || k == 0) return bearingXY(-x, -y); }
  }
  return 0;
}

const char* manText(uint8_t t) {
  switch (t) {
    case M_DEPART: return "Xuất phát";
    case M_STRAIGHT: return "Đi thẳng";
    case M_SLIGHT_RIGHT: return "Chếch phải";
    case M_RIGHT: return "Rẽ phải";
    case M_SHARP_RIGHT: return "Rẽ gắt phải";
    case M_UTURN: return "Quay đầu";
    case M_SHARP_LEFT: return "Rẽ gắt trái";
    case M_LEFT: return "Rẽ trái";
    case M_SLIGHT_LEFT: return "Chếch trái";
    case M_KEEP_RIGHT: return "Giữ bên phải";
    case M_KEEP_LEFT: return "Giữ bên trái";
    case M_ROUNDABOUT: return "Vào vòng xoay";
    case M_ARRIVE: return "Đến nơi";
  }
  return "";
}

void makeManeuvers(Package& P, Route& R) {
  R.man.clear();
  size_t na = R.arcs.size();
  for (size_t i = 0; i + 1 < na; i++) {
    uint32_t a = R.arcs[i], b = R.arcs[i + 1];
    SegRec sa, sb; P.seg(a >> 1, sa); P.seg(b >> 1, sb);
    uint32_t J = R.juncAt[i];
    JuncRec jr; P.junc(J, jr);
    float bin = arcBear(P, a, true), bout = arcBear(P, b, false);
    float d = angDiff(bout, bin);
    bool uturn = (a >> 1) == (b >> 1);
    // vong xoay: vao -> dem loi ra toi khi roi vong xoay
    if ((sb.flags & SF_ROUNDABOUT) && !(sa.flags & SF_ROUNDABOUT)) {
      int exitNo = 0; size_t k = i + 1;
      for (; k + 1 < na; k++) {
        SegRec sk; P.seg(R.arcs[k] >> 1, sk); if (!(sk.flags & SF_ROUNDABOUT)) break;
        JuncRec jk; P.junc(R.juncAt[k], jk);
        for (uint32_t q = 0; q < jk.nout; q++) { uint32_t o = P.juncOut(jk.out_off + q); SegRec so; P.seg(o >> 1, so); if (!(so.flags & SF_ROUNDABOUT)) { exitNo++; break; } }
      }
      Maneuver m{}; m.s = R.arcS[i + 1]; m.type = M_ROUNDABOUT; m.exitNo = (uint8_t)(exitNo > 0 ? exitNo : 1); m.angle = (int16_t)d; m.junc = J;
      m.arcIdx = (uint32_t)(k < na ? k : na - 1);
      SegRec se; P.seg(R.arcs[m.arcIdx] >> 1, se); P.name(se.name, m.street, sizeof m.street);
      R.man.push_back(m); i = k - 1; continue;
    }
    if (sa.flags & SF_ROUNDABOUT) continue;
    // cac lua chon khac o nga re nay (bo hem/duong phu khi dang di duong lon, bo quay dau)
    int nalt = 0, nrel = 0; float closestAlt = 999; bool altLeft = false;
    for (uint32_t q = 0; q < jr.nout; q++) {
      uint32_t o = P.juncOut(jr.out_off + q);
      if (o == b || (o >> 1) == (a >> 1)) continue;
      SegRec so; P.seg(o >> 1, so);
      float da = angDiff(arcBear(P, o, false), bin);
      nalt++;
      bool minor = (so.cls >= 6 && sb.cls <= 5) || (so.cls > sb.cls + 1 && fabsf(d) < 35 && !(sb.flags & SF_LINK));
      if (minor) continue;                         // nhanh vao hem khi dang di thang duong lon: khong gay nham
      nrel++;
      if (fabsf(da - d) < fabsf(closestAlt)) { closestAlt = da - d; altLeft = da < d; }
    }
    char nmA[64], nmB[64]; P.name(sa.name, nmA, 64); P.name(sb.name, nmB, 64);
    bool sameRoad = strcmp(nmA, nmB) == 0 && nmA[0];
    uint8_t type = 255;
    if (uturn) type = M_UTURN;
    else if (nalt == 0) type = 255;                                     // khong co duong khac
    else if (fabsf(d) < 25) {
      if (nrel && fabsf(closestAlt) < 30 && !(sameRoad && sa.cls == sb.cls))
        type = altLeft ? M_KEEP_RIGHT : M_KEEP_LEFT;                    // re nhanh chech nhau thuc su
      else if (!sameRoad && nmB[0] && nrel && fabsf(closestAlt) < 60) type = M_STRAIGHT;
    } else if (fabsf(d) < 50) {
      if (nrel && fabsf(closestAlt) < 40) type = d > 0 ? M_SLIGHT_RIGHT : M_SLIGHT_LEFT;
      else if (!sameRoad && nrel) type = d > 0 ? M_SLIGHT_RIGHT : M_SLIGHT_LEFT;
    } else if (fabsf(d) < 140) type = d > 0 ? M_RIGHT : M_LEFT;
    else type = d > 0 ? M_SHARP_RIGHT : M_SHARP_LEFT;
    if (type == 255) continue;
    Maneuver m{}; m.s = R.arcS[i + 1]; m.type = type; m.angle = (int16_t)d; m.junc = J; m.arcIdx = (uint32_t)(i + 1);
    if (nmB[0]) strncpy(m.street, nmB, sizeof m.street - 1);
    else {
      // duong nhanh (link) khong ten: bao ten con duong se nhap vao phia truoc (<= 400 m)
      char ahead[64] = ""; float run = 0;
      for (size_t k = i + 2; k < na && run < 400; k++) {
        SegRec sk; P.seg(R.arcs[k] >> 1, sk); run += sk.len_dm / 10.f;
        if (sk.name) { P.name(sk.name, ahead, 64); break; }
      }
      if (ahead[0] && (sb.flags & SF_LINK)) snprintf(m.street, sizeof m.street, "hướng %s", ahead);
      else strncpy(m.street, sb.cls >= 6 ? "hẻm" : "đường không tên", sizeof m.street - 1);
    }
    // 2 chi dan cach nhau < 25 m: giu cai quan trong hon (re > chech > giu ben > di thang)
    auto weight = [](uint8_t t) { return (t == M_RIGHT || t == M_LEFT || t == M_UTURN || t == M_SHARP_LEFT || t == M_SHARP_RIGHT) ? 3 :
                                         (t == M_SLIGHT_LEFT || t == M_SLIGHT_RIGHT) ? 2 : (t == M_KEEP_LEFT || t == M_KEEP_RIGHT) ? 1 : 0; };
    if (!R.man.empty() && m.s - R.man.back().s < 25 && R.man.back().type != M_ROUNDABOUT) {
      if (weight(m.type) >= weight(R.man.back().type)) R.man.back() = m;
      continue;
    }
    R.man.push_back(m);
  }
  Maneuver m{}; m.s = R.total; m.type = M_ARRIVE; m.junc = NONE; m.arcIdx = (uint32_t)(na ? na - 1 : 0); m.street[0] = 0;
  R.man.push_back(m);
}

}  // namespace nav
