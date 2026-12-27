// table.cpp - bang chi duong (xem table.h)
#include "table.h"
#include "router.h"
#include <cstring>
#include <queue>
#include <algorithm>

namespace nav {

bool DestTable::attach(const uint8_t* buf, size_t len) {
  e = nullptr;
  if (!buf || len < sizeof(DestTableHdr)) return false;
  memcpy(&h, buf, sizeof h);
  if (memcmp(h.magic, "SMDT", 4) != 0 || h.ver != 1 || h.bitsNext < 2 || h.bitsNext > 30) return false;
  if (len < sizeof(DestTableHdr) + (size_t)h.numNodes * 4) return false;
  nextMask = (1u << h.bitsNext) - 1;
  e = (const uint32_t*)(buf + sizeof(DestTableHdr));
  return true;
}

bool DestTable::path(uint32_t n, std::vector<uint32_t>& out) const {
  out.clear();
  if (!valid() || !reachable(n)) return false;
  for (uint32_t steps = 0; steps <= h.numNodes; steps++) {
    out.push_back(n);
    if (isTarget(n)) return true;
    uint32_t nx = next(n);
    if (nx >= h.numNodes || !reachable(nx)) return false;
    n = nx;
  }
  return false;   // vong lap (khong the voi bang dung)
}

// Cac cung gan dich -> nut dich + chi phi ban dau (GIONG Navigator::compute de man hinh tim lai dung cac nut nay)
static int destEnds(Package& P, int32_t dlat, int32_t dlon, SearchEnd* T) {
  static ArcCand tc[24];
  int nt = findArcs(P, dlat, dlon, 80, tc, 24);
  if (!nt) nt = findArcs(P, dlat, dlon, 400, tc, 24);
  int k = 0; for (int i = 0; i < nt; i++) if (P.inBigCC(tc[i].node)) tc[k++] = tc[i];
  if (k) nt = k;
  for (int i = 0; i < nt; i++) {
    float f = tc[i].along / std::max(1.f, tc[i].len);
    T[i].node = tc[i].node; T[i].init = (uint32_t)(tc[i].time_ds * f) + (uint32_t)(tc[i].dist * 10);
  }
  return nt;
}

bool buildDestTable(Package& P, int32_t dlat, int32_t dlon, uint32_t slot, std::vector<uint8_t>& out) {
  const uint32_t N = P.numNodes;
  if (!N) return false;
  SearchEnd T[24]; int nt = destEnds(P, dlat, dlon, T);
  if (!nt) return false;
  uint8_t act[64] = {0}; P.activeConds(slot, act);
  // 1) do thi GOC dao chieu (CSR): moi canh goc u->v (khong phai duong tat CH) -> rev[v] gom (u, w)
  //    canh goc u->v nam o fw[u] (v xep hang cao hon) hoac bw[v] (n = u, u xep hang cao hon)
  std::vector<uint32_t> cnt(N + 1, 0);
  std::vector<ChEdge> buf(64);
  auto edges = [&](bool fwd, uint32_t n) -> uint32_t {
    uint32_t c = P.chEdges(fwd, n, buf.data(), (uint32_t)buf.size());
    if (c > buf.size()) { buf.resize(c); c = P.chEdges(fwd, n, buf.data(), (uint32_t)buf.size()); }
    return c;
  };
  auto usable = [&](const ChEdge& e, uint32_t& w) -> bool {
    w = e.w;
    if (w & CH_COND) { if (P.condSetBlocked(e.mid, act)) return false; w &= ~CH_COND; return true; }
    return e.mid == NONE;
  };
  for (int pass = 0; pass < 2; pass++) {
    std::vector<uint32_t> fill;
    std::vector<uint32_t> src, wt;
    if (pass == 1) {
      for (uint32_t v = 0; v < N; v++) cnt[v + 1] += cnt[v];
      src.resize(cnt[N]); wt.resize(cnt[N]); fill.assign(cnt.begin(), cnt.end() - 1);
    }
    for (uint32_t n = 0; n < N; n++) {
      uint32_t c = edges(true, n);
      for (uint32_t k = 0; k < c; k++) { uint32_t w; if (!usable(buf[k], w) || buf[k].n >= N) continue;
        uint32_t v = buf[k].n; if (pass == 0) cnt[v + 1]++; else { uint32_t p = fill[v]++; src[p] = n; wt[p] = w; } }
      c = edges(false, n);
      for (uint32_t k = 0; k < c; k++) { uint32_t w; if (!usable(buf[k], w) || buf[k].n >= N) continue;
        if (pass == 0) cnt[n + 1]++; else { uint32_t p = fill[n]++; src[p] = buf[k].n; wt[p] = w; } }
    }
    if (pass == 1) {
      // 2) Dijkstra NGUOC tu cac nut dich: d[u] = thoi gian ngan nhat tu u toi dich, nx[u] = nut ke tiep
      std::vector<uint32_t> d(N, NONE), nx(N, NONE); std::vector<uint8_t> tgt(N, 0);
      typedef std::pair<uint32_t, uint32_t> QI;
      std::priority_queue<QI, std::vector<QI>, std::greater<QI>> H;
      for (int i = 0; i < nt; i++) if (T[i].node < N && T[i].init < d[T[i].node]) { d[T[i].node] = T[i].init; tgt[T[i].node] = 1; H.push({T[i].init, T[i].node}); }
      while (!H.empty()) {
        QI q = H.top(); H.pop(); uint32_t x = q.second;
        if (q.first > d[x]) continue;
        for (uint32_t p = cnt[x]; p < cnt[x + 1]; p++) {
          uint32_t u = src[p], nd = d[x] + wt[p];
          if (nd < d[u]) { d[u] = nd; nx[u] = x; tgt[u] = 0; H.push({nd, u}); }
        }
      }
      // 3) dong goi
      uint32_t bits = 2; while ((1u << bits) < N + 2) bits++;
      uint32_t maxD = 0; for (uint32_t v = 0; v < N; v++) if (d[v] != NONE && d[v] > maxD) maxD = d[v];
      uint32_t dbits = 32 - bits, dmax = (dbits >= 32 ? 0xFFFFFFFFu : ((1u << dbits) - 1));
      uint32_t unit = maxD / std::max<uint32_t>(1, dmax) + 1;     // 0,1 s / don vi
      DestTableHdr h{}; memcpy(h.magic, "SMDT", 4); h.ver = 1; h.key = P.key(); h.numNodes = N; h.bitsNext = bits; h.unitDs = unit;
      h.dlat = dlat; h.dlon = dlon; h.slot = slot; h.nTargets = (uint32_t)nt;
      out.resize(sizeof h + (size_t)N * 4);
      memcpy(out.data(), &h, sizeof h);
      uint32_t* e = (uint32_t*)(out.data() + sizeof h); const uint32_t mask = (1u << bits) - 1;
      for (uint32_t v = 0; v < N; v++) {
        uint32_t nxt = d[v] == NONE ? mask : tgt[v] ? mask - 1 : nx[v];
        uint32_t dd = d[v] == NONE ? dmax : std::min(dmax, d[v] / unit);
        e[v] = (nxt & mask) | (dbits ? (dd << bits) : 0);
      }
    }
  }
  return true;
}

}  // namespace nav
