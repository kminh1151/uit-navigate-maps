// router.h - tim duong tren CH (2 chieu) + tim doan duong gan 1 diem + dung tuyen duong + chi dan re.
#pragma once
#include <vector>
#include "smap.h"
#include "geo.h"

namespace nav {

struct ArcCand {        // 1 chieu cua 1 doan duong gan diem can tim
  uint32_t arc, seg, node;
  uint8_t dir, cls; int8_t layer; uint8_t segFlags;
  float dist;           // m tu diem toi duong
  float along;          // m tu dau CUNG (theo chieu di) toi diem chieu
  float len;            // chieu dai doan (m)
  float bearing;        // huong di cua cung tai diem chieu
  uint32_t time_ds;     // thoi gian di het cung (0,1 s)
  uint32_t tailJ, headJ;
};

// tim cac cung xe may di duoc trong ban kinh r (m) quanh diem; sap theo khoang cach
int findArcs(Package& P, int32_t latE7, int32_t lonE7, float r, ArcCand* out, int cap);
// lay hinh dang cung: diem theo chieu di
int arcPoints(Package& P, uint32_t arc, LatLonE7* out, int cap);

struct SearchEnd { uint32_t node; uint32_t init; };   // init: chi phi ban dau (0,1 s)

class Router {
 public:
  explicit Router(Package& p, uint32_t tableBits = 15);
  ~Router();
  // tra ve true neu tim duoc. path = day nut CH (da bung duong tat), cost = tong chi phi (0,1 s)
  bool query(const SearchEnd* src, int ns, const SearchEnd* dst, int nd, const uint8_t* act,
             std::vector<uint32_t>& path, uint32_t& cost, int* srcIdx = nullptr, int* dstIdx = nullptr);
  // Tim nguoc DAY DU tu dich (giu lai), roi moi lan tinh lai chi tim xuoi tu vi tri xe.
  void setTargets(const SearchEnd* dst, int nd, const uint8_t* act, uint32_t slot);
  bool targetsValid(uint32_t slot) const { return bwValid_ && bwSlot_ == slot; }
  void invalidateTargets() { bwValid_ = false; }
  bool queryFwd(const SearchEnd* src, int ns, const uint8_t* act, std::vector<uint32_t>& path, uint32_t& cost, int* srcIdx = nullptr, int* dstIdx = nullptr);
  uint32_t settled = 0, relaxed = 0, maxSettle = 60000, bwSettled = 0;
 private:
  struct Ent { uint32_t key, dist, parent, mid; };
  Package& P_;
  Ent* tab_[2]; uint32_t cap_, mask_;
  std::vector<uint32_t> used_[2];
  Ent* get(int side, uint32_t node, bool create);
  void clear();
  void clearSide(int s);
  bool bwValid_ = false; uint32_t bwSlot_ = 0;
  bool buildPath(uint32_t meet, std::vector<uint32_t>& path);
  void unpack(uint32_t u, uint32_t w, uint32_t mid, std::vector<uint32_t>& out);
};

// ---------------- tuyen duong + chi dan ----------------
enum ManType : uint8_t {
  M_DEPART = 0, M_STRAIGHT, M_SLIGHT_RIGHT, M_RIGHT, M_SHARP_RIGHT, M_UTURN, M_SHARP_LEFT, M_LEFT, M_SLIGHT_LEFT,
  M_KEEP_RIGHT, M_KEEP_LEFT, M_ROUNDABOUT, M_ARRIVE
};
struct Maneuver {
  float s;              // vi tri tren tuyen (m tu dau tuyen)
  uint8_t type, exitNo;
  int16_t angle;
  uint32_t junc;        // nga re
  uint32_t arcIdx;      // chi so cung SAU khi re trong route.arcs
  char street[64];      // ten duong sau khi re
};

struct Route {
  std::vector<uint32_t> arcs;      // cung theo thu tu
  std::vector<float> arcS;         // vi tri dau moi cung tren tuyen (m)
  std::vector<LatLonE7> pts;       // hinh dang ca tuyen
  std::vector<float> ptS;          // vi tri tung diem tren tuyen (m)
  std::vector<uint32_t> ptArc;     // diem thuoc cung thu may
  std::vector<uint32_t> juncAt;    // nga re cuoi moi cung (NONE voi cung cuoi)
  std::vector<Maneuver> man;
  float total = 0;                 // m
  float totalTime = 0;             // s (uoc tinh)
  float startAlong = 0, endAlong = 0;
  int32_t destLat = 0, destLon = 0;
  bool valid() const { return !arcs.empty(); }
};

bool buildRoute(Package& P, const std::vector<uint32_t>& arcs, float startAlong, float endAlong, Route& R);
void makeManeuvers(Package& P, Route& R);
const char* manText(uint8_t type);     // "Re phai"... (tieng Viet co dau, UTF-8)

}  // namespace nav
