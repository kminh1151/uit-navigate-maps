// table.h - "bang chi duong" cho 1 diem den: voi MOI nut CH (cung co huong), nut KE TIEP tren duong ngan nhat toi dich
// + thoi gian con lai. Dien thoai tinh san (tim nguoc Dijkstra tren do thi goc), man hinh chi doc:
// xuat phat tu dau, di lech dau cung tra bang ra tuyen ngay, khong tim duong.
//
// File (little-endian):  "SMDT" | u32 ver=1 | u32 key (Package::key) | u32 numNodes | u32 bitsNext | u32 unitDs
//                        | i32 dlat | i32 dlon | u32 slot | u32 nTargets | 24 byte du tru  (64 byte)
//                        | u32 e[numNodes]: bit [0, bitsNext) = nut ke tiep (ALL1 = khong toi duoc, ALL1-1 = nut dich)
//                                           bit [bitsNext, 32) = thoi gian con lai / unitDs (0,1 s), bao hoa
#pragma once
#include <cstdint>
#include <vector>
#include "smap.h"

namespace nav {

struct DestTableHdr {
  char magic[4]; uint32_t ver, key, numNodes, bitsNext, unitDs; int32_t dlat, dlon; uint32_t slot, nTargets; uint8_t pad[24];
};
static_assert(sizeof(DestTableHdr) == 64, "hdr 64");

struct DestTable {
  DestTableHdr h{};
  const uint32_t* e = nullptr;      // bang trong RAM/PSRAM (khong so huu)
  uint32_t nextMask = 0;
  bool attach(const uint8_t* buf, size_t len);   // kiem tra dau file + kich thuoc
  bool valid() const { return e != nullptr; }
  bool reachable(uint32_t n) const { return n < h.numNodes && (e[n] & nextMask) != nextMask; }
  bool isTarget(uint32_t n) const { return n < h.numNodes && (e[n] & nextMask) == nextMask - 1; }
  uint32_t next(uint32_t n) const { return e[n] & nextMask; }
  uint32_t distDs(uint32_t n) const { return (e[n] >> h.bitsNext) * h.unitDs; }   // 0,1 s
  // chuoi nut tu n toi dich (gom ca n va nut dich). false neu khong toi duoc / vong lap
  bool path(uint32_t n, std::vector<uint32_t>& out) const;
};

// Dien thoai: tao bang cho dich (dlat, dlon) trong khung gio slot. Tra ve false neu dich ngoai ban do.
// buildMs (tuy chon): thoi gian tinh.
bool buildDestTable(Package& P, int32_t dlat, int32_t dlon, uint32_t slot, std::vector<uint8_t>& out);

}  // namespace nav
