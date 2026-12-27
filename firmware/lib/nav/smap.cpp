#include "smap.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "mem.h"

namespace nav {
void (*g_ioHook)() = nullptr;

// ------------------------- PageCache -------------------------
bool PageCache::init(uint32_t npages) {
  np_ = npages; hcap_ = 1; while (hcap_ < npages * 2) hcap_ <<= 1;
  data_ = (uint8_t*)big_alloc((size_t)np_ * PAGE);
  key_ = (uint32_t*)big_alloc(np_ * 4); ref_ = (uint8_t*)big_alloc(np_); hslot_ = (uint32_t*)big_alloc(hcap_ * 4);
  if (!data_ || !key_ || !ref_ || !hslot_) return false;
  for (uint32_t i = 0; i < np_; i++) { key_[i] = NONE; ref_[i] = 0; }
  for (uint32_t i = 0; i < hcap_; i++) hslot_[i] = NONE;
  return true;
}
PageCache::~PageCache() { free(data_); free(key_); free(ref_); free(hslot_); }
void PageCache::reset() {
  for (uint32_t i = 0; i < np_; i++) { key_[i] = NONE; ref_[i] = 0; }
  for (uint32_t i = 0; i < hcap_; i++) hslot_[i] = NONE;
  for (auto& f : files_) f = nullptr;
  nfiles_ = 0; hand_ = 0;
}
int PageCache::addFile(IFile* f) { if (nfiles_ >= 16) return -1; files_[nfiles_] = f; return nfiles_++; }

static inline uint32_t hmix(uint32_t k) { k ^= k >> 16; k *= 0x7feb352d; k ^= k >> 15; k *= 0x846ca68b; k ^= k >> 16; return k; }

const uint8_t* PageCache::page(int fid, uint32_t pno) {
  uint32_t k = ((uint32_t)fid << 24) | (pno & 0xFFFFFF);
  uint32_t h = hmix(k) & (hcap_ - 1);
  while (hslot_[h] != NONE) {
    uint32_t s = hslot_[h];
    if (key_[s] == k) { ref_[s] = 1; hits++; return data_ + (size_t)s * PAGE; }
    h = (h + 1) & (hcap_ - 1);
  }
  // chon trang de thay (dong ho)
  uint32_t victim;
  for (;;) { victim = hand_; hand_ = (hand_ + 1) % np_; if (key_[victim] == NONE || !ref_[victim]) break; ref_[victim] = 0; }
  if (key_[victim] != NONE) {   // xoa khoi bang bam (xoa kieu backward-shift)
    uint32_t ok = key_[victim], hh = hmix(ok) & (hcap_ - 1);
    while (hslot_[hh] != victim) hh = (hh + 1) & (hcap_ - 1);
    uint32_t i = hh;
    for (;;) {
      hslot_[i] = NONE; uint32_t j = i;
      for (;;) {
        j = (j + 1) & (hcap_ - 1);
        if (hslot_[j] == NONE) goto done;
        uint32_t ideal = hmix(key_[hslot_[j]]) & (hcap_ - 1);
        bool between = (i <= j) ? (i < ideal && ideal <= j) : (i < ideal || ideal <= j);
        if (!between) break;
      }
      hslot_[i] = hslot_[j]; i = j;
    }
  done:;
  }
  IFile* f = files_[fid];
  uint32_t off = pno * PAGE, len = PAGE;
  if (off + len > f->size()) len = f->size() > off ? f->size() - off : 0;
  uint8_t* dst = data_ + (size_t)victim * PAGE;
  if (len) f->read(off, dst, len);
  if (len < PAGE) memset(dst + len, 0, PAGE - len);
  key_[victim] = k; ref_[victim] = 1; misses++; if (g_ioHook && !(misses & 15)) g_ioHook();
  h = hmix(k) & (hcap_ - 1); while (hslot_[h] != NONE) h = (h + 1) & (hcap_ - 1); hslot_[h] = victim;
  return dst;
}

bool PageCache::read(int fid, uint32_t off, void* dst, uint32_t len) {
  if (fid < 0 || fid >= nfiles_) return false;
  uint8_t* d = (uint8_t*)dst;
  while (len) {
    uint32_t pno = off / PAGE, po = off % PAGE, n = PAGE - po; if (n > len) n = len;
    const uint8_t* p = page(fid, pno); memcpy(d, p + po, n);
    d += n; off += n; len -= n;
  }
  return true;
}

// ------------------------- Package -------------------------
int Package::openOne(const char* dir, const char* nm, uint32_t magic, bool required) {
  char path[160]; snprintf(path, sizeof path, "%s/%s", dir, nm);
  IFile* f = fs_->open(path);
  if (!f) return required ? -2 : -1;
  uint32_t m = 0; f->read(0, &m, 4);
  if (m != magic) { fs_->close(f); return -2; }
  for (auto& x : files_) if (!x) { x = f; break; }
  return c_->addFile(f);
}

static uint32_t MG(const char* s) { uint32_t v; memcpy(&v, s, 4); return v; }

bool Package::open(IFileSystem* fs, const char* dir, PageCache* cache) {
  fs_ = fs; c_ = cache; ok_ = false;
  fseg_ = openOne(dir, "seg.bin", MG("SMSG"), true);
  fgeom_ = openOne(dir, "geom.bin", MG("SMGM"), true);
  fjunc_ = openOne(dir, "junc.bin", MG("SMJN"), true);
  fnames_ = openOne(dir, "names.bin", MG("SMNM"), true);
  fgrid_ = openOne(dir, "grid.bin", MG("SMGR"), true);
  fnode_ = openOne(dir, "chnode.bin", MG("SMCN"), true);
  fch_ = openOne(dir, "ch.bin", MG("SMCH"), true);
  fconds_ = openOne(dir, "conds.bin", MG("SMCD"), true);
  fcc_ = openOne(dir, "cc.bin", MG("SMCC"), false);
  fsearch_ = openOne(dir, "search.bin", MG("SMSR"), false);
  farea_ = openOne(dir, "area.bin", MG("SMAR"), false);
  fovw_ = openOne(dir, "ovw.bin", MG("SMOV"), false);
  if (fseg_ < 0 || fgeom_ < 0 || fjunc_ < 0 || fnames_ < 0 || fgrid_ < 0 || fnode_ < 0 || fch_ < 0 || fconds_ < 0) return false;
  numSeg = c_->u32(fseg_, 8); numRoutSeg = c_->u32(fseg_, 12);
  numPts = c_->u32(fgeom_, 8);
  numJunc = c_->u32(fjunc_, 8); juncOutBase_ = 12 + numJunc * 16;
  numNames = c_->u32(fnames_, 8); namesBlob_ = 12 + (numNames + 1) * 4;
  uint32_t g[5]; c_->read(fgrid_, 8, g, 20);
  gLat0 = (int32_t)g[0]; gLon0 = (int32_t)g[1]; gStep = (int32_t)g[2]; gRows = g[3]; gCols = g[4];
  gridOffBase_ = 28; gridListBase_ = gridOffBase_ + (gRows * gCols + 1) * 4;
  numNodes = c_->u32(fnode_, 8); numArcNodes = c_->u32(fnode_, 12);
  uint32_t h[8]; c_->read(fch_, 0, h, 32);
  if (h[1] != 3 || h[2] != numNodes) return false;
  uint32_t mf = h[3], mb = h[4], nsets = h[5];
  chSetOff_ = 32; chSetList_ = chSetOff_ + (nsets + 1) * 4;
  uint32_t nsl = c_->u32(fch_, chSetOff_ + nsets * 4);
  chFwOff_ = chSetList_ + nsl * 4; chFwE_ = chFwOff_ + (numNodes + 1) * 4;
  chBwOff_ = chFwE_ + mf * 12; chBwE_ = chBwOff_ + (numNodes + 1) * 4;
  (void)mb;
  numConds = c_->u32(fconds_, 8); slotMin = c_->u32(fconds_, 12);
  if (fsearch_ >= 0) { numSearch = c_->u32(fsearch_, 8); searchBlob_ = 12 + numSearch * 16; }
  if (farea_ >= 0) {
    numArea = c_->u32(farea_, 8); uint32_t np = c_->u32(farea_, 12);
    areaRecBase_ = 16; areaPtsBase_ = areaRecBase_ + numArea * 8; areaOffBase_ = areaPtsBase_ + np * 8;
    areaListBase_ = areaOffBase_ + (gRows * gCols + 1) * 4;
  }
  if (fovw_ >= 0) { numOvw = c_->u32(fovw_, 8); ovwPtsBase_ = 16 + numOvw * 12; }
  ok_ = true; return true;
}

void Package::close() { if (c_) c_->reset(); for (auto& f : files_) if (f) { fs_->close(f); f = nullptr; } ok_ = false; }

int Package::name(uint32_t id, char* buf, int cap) {
  if (id >= numNames) { buf[0] = 0; return 0; }
  uint32_t o[2]; c_->read(fnames_, 12 + id * 4, o, 8);
  uint32_t n = o[1] - o[0]; if ((int)n >= cap) n = cap - 1;
  c_->read(fnames_, namesBlob_ + o[0], buf, n); buf[n] = 0; return (int)n;
}

bool Package::cell(uint32_t r, uint32_t c, uint32_t& b, uint32_t& e) {
  if (r >= gRows || c >= gCols) return false;
  uint32_t o[2]; c_->read(fgrid_, gridOffBase_ + (r * gCols + c) * 4, o, 8); b = o[0]; e = o[1]; return true;
}
bool Package::areaCell(uint32_t r, uint32_t c, uint32_t& b, uint32_t& e) {
  if (farea_ < 0 || r >= gRows || c >= gCols) return false;
  uint32_t o[2]; c_->read(farea_, areaOffBase_ + (r * gCols + c) * 4, o, 8); b = o[0]; e = o[1]; return true;
}
bool Package::areaPoly(uint32_t i, uint32_t& off, uint16_t& n, uint8_t& cls) {
  uint8_t r[8]; if (!c_->read(farea_, areaRecBase_ + i * 8, r, 8)) return false;
  memcpy(&off, r, 4); memcpy(&n, r + 4, 2); cls = r[6]; return true;
}
bool Package::ovw(uint32_t i, uint32_t& off, uint32_t& nm, uint16_t& n, uint8_t& cls) {
  uint8_t r[12]; if (!c_->read(fovw_, 16 + i * 12, r, 12)) return false;
  memcpy(&off, r, 4); memcpy(&nm, r + 4, 4); memcpy(&n, r + 8, 2); cls = r[10]; return true;
}

uint32_t Package::chEdges(bool fwd, uint32_t n, ChEdge* buf, uint32_t cap) {
  uint32_t o[2]; c_->read(fch_, (fwd ? chFwOff_ : chBwOff_) + n * 4, o, 8);
  uint32_t cnt = o[1] - o[0], k = cnt < cap ? cnt : cap;
  if (k) c_->read(fch_, (fwd ? chFwE_ : chBwE_) + o[0] * 12, buf, k * 12);
  return cnt;
}
bool Package::chFindEdge(bool fwd, uint32_t n, uint32_t target, ChEdge& out) {
  uint32_t o[2]; c_->read(fch_, (fwd ? chFwOff_ : chBwOff_) + n * 4, o, 8);
  uint32_t lo = o[0], hi = o[1], base = fwd ? chFwE_ : chBwE_;
  while (lo < hi) { uint32_t m = (lo + hi) / 2; uint32_t v = c_->u32(fch_, base + m * 12); if (v < target) lo = m + 1; else hi = m; }
  // co the co nhieu canh cung dich (vd 1 canh co dieu kien + 1 khong): lay canh khong dieu kien re nhat
  bool found = false; uint32_t best = NONE;
  for (uint32_t k = lo; k < o[1]; k++) {
    ChEdge e; c_->read(fch_, base + k * 12, &e, 12); if (e.n != target) break;
    uint32_t w = e.w & ~CH_COND; if (!found || w < best) { out = e; best = w; found = true; }
  }
  return found;
}

void Package::activeConds(uint32_t slot, uint8_t* act) {
  uint32_t nslot = 7 * 24 * 60 / slotMin, bytes = nslot / 8; slot %= nslot;
  for (uint32_t c = 0; c < numConds; c++) { uint8_t b = 0; c_->read(fconds_, 16 + c * bytes + (slot >> 3), &b, 1); act[c] = (b >> (slot & 7)) & 1; }
}
bool Package::condSetBlocked(uint32_t set, const uint8_t* act) {
  uint32_t o[2]; c_->read(fch_, chSetOff_ + set * 4, o, 8);
  for (uint32_t k = o[0]; k < o[1]; k++) { uint32_t c = c_->u32(fch_, chSetList_ + k * 4); if (c < numConds && act[c]) return true; }
  return false;
}
bool Package::searchKey(const SearchRec& r, char* buf, int cap) {
  int n = r.klen < cap - 1 ? r.klen : cap - 1; c_->read(fsearch_, searchBlob_ + r.off, buf, n); buf[n] = 0; return true;
}
bool Package::searchDisp(const SearchRec& r, char* buf, int cap) {
  int n = r.dlen < cap - 1 ? r.dlen : cap - 1; c_->read(fsearch_, searchBlob_ + r.off + r.klen, buf, n); buf[n] = 0; return true;
}

}  // namespace nav
