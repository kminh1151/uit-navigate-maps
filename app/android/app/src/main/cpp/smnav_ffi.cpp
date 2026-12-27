// Bo tinh duong cua man hinh xe (firmware/lib/nav) chay tren DIEN THOAI qua dart:ffi.
// Dien thoai tinh duong (nhanh gap tram lan ESP32), roi gui danh sach cung xuong man hinh.
#include <cstdio>
#include <cstdint>
#include <vector>
#include "nav/smap.h"
#include "nav/router.h"
#include "nav/navigator.h"
#include "nav/table.h"

namespace {
struct StdFile : nav::IFile {
  FILE* f = nullptr; uint32_t sz = 0;
  bool read(uint32_t off, void* d, uint32_t n) override { if (fseek(f, off, SEEK_SET)) return false; return fread(d, 1, n, f) == n; }
  uint32_t size() const override { return sz; }
};
struct StdFS : nav::IFileSystem {
  nav::IFile* open(const char* p) override {
    FILE* f = fopen(p, "rb"); if (!f) return nullptr;
    auto* x = new StdFile; x->f = f; fseek(f, 0, SEEK_END); x->sz = (uint32_t)ftell(f); return x;
  }
  void close(nav::IFile* f) override { fclose(((StdFile*)f)->f); delete f; }
};
struct H {
  StdFS fs; nav::PageCache pc; nav::Package P; nav::Router* R = nullptr; nav::Navigator* N = nullptr;
  ~H() { delete N; delete R; P.close(); }
};
}

extern "C" {

__attribute__((visibility("default"))) void* smnav_open(const char* dir) {
  H* h = new H;
  if (!h->pc.init(4096) || !h->P.open(&h->fs, dir, &h->pc)) { delete h; return nullptr; }   // 16 MB bo dem
  h->R = new nav::Router(h->P, 17);
  h->N = new nav::Navigator(h->P, *h->R);
  return h;
}

__attribute__((visibility("default"))) void smnav_close(void* p) { delete (H*)p; }

__attribute__((visibility("default"))) uint32_t smnav_key(void* p) { return p ? ((H*)p)->P.key() : 0; }

// tinh duong tu vi tri xe (fix) toi dich. Tra 0 = co duong; khac 0 = ma loi (failCode cua Navigator, 99 = khong mo duoc ban do)
// out: arcs[0..*nArcs), *sa / *ea (m doc cung dau / cuoi), *totalM, *timeS
__attribute__((visibility("default"))) int smnav_route(void* p, int32_t lat, int32_t lon, float speed, float course, float hacc,
    int32_t dlat, int32_t dlon, int wday, int hour, int minute,
    uint32_t* arcs, int cap, int* nArcs, float* sa, float* ea, float* totalM, float* timeS) {
  if (!p) return 99;
  H* h = (H*)p;
  h->N->setSlot(nav::Package::slotOf(wday, hour, minute, h->P.slotMin));
  nav::GpsFix f; f.t = 0; f.valid = true; f.lat = lat; f.lon = lon; f.speed = speed; f.course = course; f.hacc = hacc < 3 ? 3 : hacc;
  h->N->cancel();
  bool ok = h->N->setDestination(dlat, dlon, f);
  if (!ok || !h->N->route.valid()) return h->N->failCode ? h->N->failCode : 3;
  const nav::Route& r = h->N->route;
  int n = (int)r.arcs.size(); if (n > cap) return 98;
  for (int i = 0; i < n; i++) arcs[i] = r.arcs[i];
  *nArcs = n; *sa = r.startAlong; *ea = r.endAlong; *totalM = r.total; *timeS = r.totalTime;
  return 0;
}

// Bang chi duong cho 1 diem den (o slot 1..10): ghi ra outPath. Tra 0 = ok; 1 = dich ngoai duong; 2 = khong ghi duoc file; 99 = khong mo duoc ban do
// wday/hour/minute: khung gio dung de tinh thoi gian (cam duong theo gio)
__attribute__((visibility("default"))) int smnav_table(void* p, int32_t dlat, int32_t dlon, int wday, int hour, int minute, const char* outPath, uint32_t* outBytes) {
  if (!p) return 99;
  H* h = (H*)p;
  uint32_t slot = nav::Package::slotOf(wday, hour, minute, h->P.slotMin);
  std::vector<uint8_t> buf;
  if (!nav::buildDestTable(h->P, dlat, dlon, slot, buf) || buf.empty()) return 1;
  FILE* f = fopen(outPath, "wb"); if (!f) return 2;
  size_t w = fwrite(buf.data(), 1, buf.size(), f); fclose(f);
  if (w != buf.size()) return 2;
  if (outBytes) *outBytes = (uint32_t)buf.size();
  return 0;
}

}
