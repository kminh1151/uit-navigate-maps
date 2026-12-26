// Buoc 3: tien xu ly Contraction Hierarchies (CH) co "loi" cho cac luot re co dieu kien theo gio.
//   * Luot re khong dieu kien: rut gon binh thuong (CH) -> tim duong chi duyet vai tram nut.
//   * Luot re co dieu kien (vd cam re trai 06-09h, tru xe may...) : 2 dau cua no la nut LOI,
//     khong bao gio bi rut gon; luc tim duong thiet bi xet tung canh loi theo GIO HIEN TAI.
//     => chinh xac theo tung 15 phut, chi can 1 file thay vi nhieu bien the.
// Dau vao: ebg.bin (build_graph.py) ; Dau ra: ch.bin, cc.bin (thanh phan lien thong lon nhat)
//   g++ -O2 -std=c++17 ch_build.cpp -o ch_build && ./ch_build <thu muc goi> [so cau kiem tra]
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <queue>
#include <algorithm>
#include <string>
#include <chrono>
#include <random>
#include <map>
using namespace std;
typedef uint32_t u32;
static const u32 NONE = 0xFFFFFFFFu, CONDBIT = 0x80000000u;

struct E { u32 n, w, mid; };   // w co bit 31 = canh co dieu kien, khi do mid = chi so tap dieu kien
struct Raw { u32 u, v, w, nc; };
static bool rd(void* p, size_t sz, size_t n, FILE* f) { return fread(p, sz, n, f) == n; }

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "dung: ch_build <thu muc goi> [so cau kiem tra]\n"); return 1; }
  string dir = argv[1];
  int nverify = argc > 2 ? atoi(argv[2]) : 400;
  auto T0 = chrono::steady_clock::now();
  FILE* f = fopen((dir + "/ebg.bin").c_str(), "rb");
  if (!f) { perror("ebg.bin"); return 1; }
  char mg[4]; u32 ver, N, M;
  if (!rd(mg, 1, 4, f) || !rd(&ver, 4, 1, f) || !rd(&N, 4, 1, f) || !rd(&M, 4, 1, f) || ver != 2) { fprintf(stderr, "ebg.bin sai phien ban\n"); return 1; }
  vector<Raw> raw(M); if (!rd(raw.data(), sizeof(Raw), M, f)) return 1;
  size_t ncond = 0; for (auto& r : raw) ncond += r.nc;
  vector<u32> condv(ncond); if (ncond && !rd(condv.data(), 4, ncond, f)) return 1; fclose(f);
  // bitmap dieu kien theo o 15 phut
  FILE* fc = fopen((dir + "/conds.bin").c_str(), "rb"); u32 cver, NC, slotmin; char cm[4];
  if (!fc || !rd(cm, 1, 4, fc) || !rd(&cver, 4, 1, fc) || !rd(&NC, 4, 1, fc) || !rd(&slotmin, 4, 1, fc)) { fprintf(stderr, "thieu conds.bin\n"); return 1; }
  const u32 NSLOT = 7 * 24 * 60 / slotmin;
  vector<vector<uint8_t>> cbm(NC, vector<uint8_t>(NSLOT / 8)); for (auto& b : cbm) if (!rd(b.data(), 1, b.size(), fc)) return 1; fclose(fc);
  auto cond_on = [&](u32 c, u32 slot) { return (cbm[c][slot >> 3] >> (slot & 7)) & 1; };
  // tap dieu kien cua tung canh -> bang
  map<vector<u32>, u32> setid; vector<vector<u32>> sets;
  vector<u32> ecs(M, NONE);
  { size_t k = 0; for (u32 i = 0; i < M; i++) { vector<u32> s(condv.begin() + k, condv.begin() + k + raw[i].nc); k += raw[i].nc;
      if (s.empty()) continue; sort(s.begin(), s.end()); auto it = setid.find(s);
      if (it == setid.end()) { setid[s] = (u32)sets.size(); sets.push_back(s); ecs[i] = (u32)sets.size() - 1; } else ecs[i] = it->second; } }
  printf("do thi: %u nut (cung), %u luot re, %zu tap dieu kien\n", N, M, sets.size());
  vector<vector<E>> out(N), in(N);
  vector<char> core(N, 0);
  size_t kept = 0;
  for (u32 i = 0; i < M; i++) {
    auto& r = raw[i]; if (r.u == r.v) continue;
    u32 w = r.w, mid = NONE;
    if (ecs[i] != NONE) { w |= CONDBIT; mid = ecs[i]; core[r.u] = core[r.v] = 1; }
    bool dup = false;
    if (ecs[i] == NONE) for (auto& e : out[r.u]) if (e.n == r.v && !(e.w & CONDBIT)) { if (w < e.w) { e.w = w; for (auto& x : in[r.v]) if (x.n == r.u && !(x.w & CONDBIT)) x.w = w; } dup = true; break; }
    if (dup) continue;
    out[r.u].push_back({r.v, w, mid}); in[r.v].push_back({r.u, w, mid}); kept++;
  }
  u32 ncore = 0; for (u32 v = 0; v < N; v++) ncore += core[v];
  vector<vector<E>> gout = out;   // de kiem tra
  // ---- rut gon ----
  vector<char> done(N, 0); vector<u32> rank(N, NONE), deleted(N, 0);
  vector<u32> wd(N, NONE), wt;
  typedef pair<u32, u32> PU;
  auto witness = [&](u32 s, u32 skip, u32 maxd, int limit) {
    for (u32 t : wt) wd[t] = NONE; wt.clear();
    priority_queue<PU, vector<PU>, greater<PU>> pq; wd[s] = 0; wt.push_back(s); pq.push({0, s}); int settled = 0;
    while (!pq.empty()) {
      auto [d, x] = pq.top(); pq.pop(); if (d > wd[x]) continue;
      if (d > maxd || ++settled > limit) break;
      for (auto& e : out[x]) {
        if (done[e.n] || e.n == skip || (e.w & CONDBIT)) continue;   // canh co dieu kien KHONG duoc lam nhan chung
        u32 nd = d + e.w;
        if (nd < wd[e.n]) { if (wd[e.n] == NONE) wt.push_back(e.n); wd[e.n] = nd; pq.push({nd, e.n}); }
      }
    }
  };
  auto contract = [&](u32 v, bool sim, int limit) -> int {
    int added = 0;
    for (auto& ei : in[v]) {
      u32 u = ei.n; if (done[u]) continue;
      u32 maxd = 0; for (auto& eo : out[v]) if (!done[eo.n] && eo.n != u) maxd = max(maxd, ei.w + eo.w);
      if (!maxd) continue;
      witness(u, v, maxd, limit);
      for (auto& eo : out[v]) {
        u32 x = eo.n; if (done[x] || x == u) continue;
        u32 c = ei.w + eo.w; if (wd[x] <= c) continue;
        added++;
        if (!sim) {
          bool found = false;
          for (auto& e : out[u]) if (e.n == x && !(e.w & CONDBIT)) { found = true; if (c < e.w) { e.w = c; e.mid = v; for (auto& q : in[x]) if (q.n == u && !(q.w & CONDBIT)) { q.w = c; q.mid = v; } } break; }
          if (!found) { out[u].push_back({x, c, v}); in[x].push_back({u, c, v}); }
        }
      }
    }
    return added;
  };
  auto degree = [&](u32 v) { int d = 0; for (auto& e : in[v]) d += !done[e.n]; for (auto& e : out[v]) d += !done[e.n]; return d; };
  auto prio = [&](u32 v) -> long { int a = contract(v, true, 60); return (long)(a - degree(v)) * 4 + (long)deleted[v] * 2; };
  vector<vector<E>> fw(N), bw(N); size_t total = 0, coreedges = 0;
  typedef pair<long, u32> PL;
  priority_queue<PL, vector<PL>, greater<PL>> pq;
  for (u32 v = 0; v < N; v++) if (!core[v]) pq.push({prio(v), v});
  u32 r = 0;
  while (!pq.empty()) {
    auto [p, v] = pq.top(); pq.pop(); if (done[v]) continue;
    long np = prio(v); if (!pq.empty() && np > pq.top().first) { pq.push({np, v}); continue; }
    contract(v, false, 500);
    // canh cua v toi cac nut chua rut = canh "di len" cua v (luu ngay, truoc khi don danh sach)
    for (auto& e : out[v]) if (!done[e.n]) fw[v].push_back(e);
    for (auto& e : in[v]) if (!done[e.n]) bw[v].push_back(e);
    done[v] = 1; rank[v] = r++;
    for (auto& e : in[v]) if (!done[e.n]) deleted[e.n]++;
    for (auto& e : out[v]) if (!done[e.n]) deleted[e.n]++;
    // bo nut da rut khoi danh sach ke de giu toc do
    if ((r & 0xFFFF) == 0) {
      for (u32 x = 0; x < N; x++) if (!done[x]) { auto cl = [&](vector<E>& l) { l.erase(remove_if(l.begin(), l.end(), [&](const E& e) { return done[e.n] != 0; }), l.end()); }; cl(out[x]); cl(in[x]); }
    }
  }
  for (u32 v = 0; v < N; v++) if (core[v]) rank[v] = r++;
  // canh trong loi: dat ca 2 chieu tim (loi duoc tim nhu do thi thuong)
  for (u32 u = 0; u < N; u++) if (core[u]) for (auto& e : out[u]) if (core[e.n]) { fw[u].push_back(e); bw[e.n].push_back({u, e.w, e.mid}); coreedges++; }
  for (u32 v = 0; v < N; v++) total += fw[v].size() + bw[v].size();
  total -= coreedges;
  // ---- thanh phan lien thong manh lon nhat (Tarjan lap) tren do thi day du ----
  vector<u32> comp(N, NONE), idx(N, NONE), low(N, 0); vector<char> onst(N, 0); vector<u32> stk; u32 index = 0, ncomp = 0;
  vector<pair<u32, u32>> cs;
  for (u32 s = 0; s < N; s++) {
    if (idx[s] != NONE) continue;
    cs.push_back({s, 0});
    while (!cs.empty()) {
      auto& [v, i] = cs.back();
      if (i == 0) { idx[v] = low[v] = index++; stk.push_back(v); onst[v] = 1; }
      if (i < gout[v].size()) {
        u32 w = gout[v][i].n; i++;
        if (idx[w] == NONE) cs.push_back({w, 0}); else if (onst[w]) low[v] = min(low[v], idx[w]);
      } else {
        if (low[v] == idx[v]) { u32 w; do { w = stk.back(); stk.pop_back(); onst[w] = 0; comp[w] = ncomp; } while (w != v); ncomp++; }
        u32 vv = v; cs.pop_back(); if (!cs.empty()) low[cs.back().first] = min(low[cs.back().first], low[vv]);
      }
    }
  }
  vector<u32> csz(ncomp, 0); for (u32 v = 0; v < N; v++) csz[comp[v]]++;
  u32 big = (u32)(max_element(csz.begin(), csz.end()) - csz.begin());
  vector<uint8_t> inbig(N); for (u32 v = 0; v < N; v++) inbig[v] = comp[v] == big;
  { FILE* o = fopen((dir + "/cc.bin").c_str(), "wb"); u32 h[3]; memcpy(h, "SMCC", 4); h[1] = 1; h[2] = N; fwrite(h, 4, 3, o); fwrite(inbig.data(), 1, N, o); fclose(o); }
  auto dt = chrono::duration<double>(chrono::steady_clock::now() - T0).count();
  printf("CH: %u nut (%u nut loi), %zu canh goc, %zu duong tat, %zu canh trong loi, %.0f s; TPLT lon nhat %u/%u nut\n",
         N, ncore, kept, total - kept, coreedges, dt, csz[big], N);
  // ---- ghi ch.bin ----
  {
    FILE* o = fopen((dir + "/ch.bin").c_str(), "wb");
    size_t mf = 0, mb = 0; for (u32 v = 0; v < N; v++) { mf += fw[v].size(); mb += bw[v].size(); }
    u32 h[8] = {0, 3, N, (u32)mf, (u32)mb, (u32)sets.size(), NC, slotmin}; memcpy(h, "SMCH", 4); fwrite(h, 4, 8, o);
    // bang tap dieu kien: off[nsets+1] + list
    vector<u32> so(sets.size() + 1, 0), sl; for (size_t i = 0; i < sets.size(); i++) { so[i + 1] = so[i] + (u32)sets[i].size(); sl.insert(sl.end(), sets[i].begin(), sets[i].end()); }
    fwrite(so.data(), 4, so.size(), o); fwrite(sl.data(), 4, sl.size(), o);
    for (int side = 0; side < 2; side++) {
      auto& G = side ? bw : fw; vector<u32> off(N + 1, 0);
      for (u32 v = 0; v < N; v++) off[v + 1] = off[v] + (u32)G[v].size();
      fwrite(off.data(), 4, N + 1, o);
      for (u32 v = 0; v < N; v++) { auto& l = G[v]; sort(l.begin(), l.end(), [](const E& a, const E& b) { return a.n < b.n; }); fwrite(l.data(), sizeof(E), l.size(), o); }
    }
    fclose(o);
  }
  // ---- kiem tra voi Dijkstra thuong, o gio ngau nhien ----
  mt19937 rng(20261222); int bad = 0, unreach = 0; double sum_settled = 0; int cond_paths = 0;
  vector<u32> df(N, NONE), db(N, NONE), dd(N, NONE); vector<u32> tf, tb, td;
  vector<char> act(NC, 0);
  auto ok = [&](const E& e) { if (!(e.w & CONDBIT)) return true; for (u32 c : sets[e.mid]) if (act[c]) return false; return true; };
  vector<u32> cn; for (u32 v = 0; v < N; v++) if (core[v]) cn.push_back(v);   // vung khong co duong cam theo gio -> cn rong
  for (int q = 0; q < nverify; q++) {
    u32 slot = rng() % NSLOT; for (u32 c = 0; c < NC; c++) act[c] = cond_on(c, slot);
    // nua so cau: di ngang qua mot nut loi de chac chan thu canh co dieu kien
    u32 s, t;
    if (q % 2 && !cn.empty()) { u32 c0 = cn[rng() % cn.size()];
      s = c0; for (int k = 0; k < 6; k++) { auto& L = gout[s]; if (L.empty()) break; s = L[rng() % L.size()].n; } s = (rng() & 1) ? c0 : rng() % N; t = rng() % N; if (q % 4 == 1) swap(s, t); }
    else { s = rng() % N; t = rng() % N; }
    for (u32 x : td) dd[x] = NONE; td.clear();
    priority_queue<PU, vector<PU>, greater<PU>> h; dd[s] = 0; td.push_back(s); h.push({0, s});
    while (!h.empty()) { auto [d, x] = h.top(); h.pop(); if (d > dd[x]) continue; if (x == t) break;
      for (auto& e : gout[x]) { if (!ok(e)) continue; u32 nd = d + (e.w & ~CONDBIT); if (nd < dd[e.n]) { if (dd[e.n] == NONE) td.push_back(e.n); dd[e.n] = nd; h.push({nd, e.n}); } } }
    u32 ref = dd[t];
    for (u32 x : tf) df[x] = NONE; for (u32 x : tb) db[x] = NONE; tf.clear(); tb.clear();
    priority_queue<PU, vector<PU>, greater<PU>> hf, hb; df[s] = 0; tf.push_back(s); hf.push({0, s}); db[t] = 0; tb.push_back(t); hb.push({0, t});
    u32 best = NONE; int settled = 0; bool usedcore = false;
    while (!hf.empty() || !hb.empty()) {
      u32 kf = hf.empty() ? NONE : hf.top().first, kb = hb.empty() ? NONE : hb.top().first;
      if (min(kf, kb) >= best) break;
      bool fs = kf <= kb; auto& H = fs ? hf : hb; auto& D = fs ? df : db; auto& O = fs ? db : df; auto& T = fs ? tf : tb; auto& G = fs ? fw : bw;
      auto [d, x] = H.top(); H.pop(); if (d > D[x]) continue; settled++;
      if (core[x]) usedcore = true;
      if (O[x] != NONE && d + O[x] < best) best = d + O[x];
      for (auto& e : G[x]) { if (!ok(e)) continue; u32 nd = d + (e.w & ~CONDBIT); if (nd < D[e.n]) { if (D[e.n] == NONE) T.push_back(e.n); D[e.n] = nd; H.push({nd, e.n}); } }
    }
    sum_settled += settled; cond_paths += usedcore;
    if (ref == NONE) { unreach++; if (best != NONE) bad++; continue; }
    if (best != ref) { bad++; if (bad < 5) printf("  SAI s=%u t=%u slot=%u ref=%u ch=%u\n", s, t, slot, ref, best); }
  }
  printf("kiem tra %d cau (gio ngau nhien, %d cau co cham loi): sai %d, khong toi duoc %d, trung binh duyet %.0f nut / lan\n",
         nverify, cond_paths, bad, unreach, sum_settled / nverify);
  return bad ? 2 : 0;
}
