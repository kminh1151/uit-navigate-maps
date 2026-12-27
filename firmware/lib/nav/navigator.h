// navigator.h - bam tuyen (map matching), phat hien LECH TUYEN, TU TINH LAI DUONG, dem nguoc chi dan.
// Chay tren ESP32-S3 (node 2) moi lan co toa do GPS (10 lan/giay). Khong can dien thoai, khong can mang.
#pragma once
#include <vector>
#include "router.h"
#include "table.h"

namespace nav {

struct GpsFix {
  double t = 0;          // giay
  bool valid = false;
  int32_t lat = 0, lon = 0;
  float speed = 0;       // m/s
  float course = 0;      // do (huong di theo GPS)
  float hacc = 5;        // m, sai so ngang uoc tinh (= HDOP x 2,5)
};

enum NavState : uint8_t { NS_IDLE, NS_ON_ROUTE, NS_REROUTING, NS_NO_GPS, NS_ARRIVED, NS_NO_ROUTE, NS_OUT_OF_MAP };
enum NavEvent : uint32_t {
  EV_ROUTE_NEW = 1, EV_REROUTED = 2, EV_ARRIVED = 4, EV_OFFROUTE = 8, EV_GPS_LOST = 16, EV_GPS_BACK = 32
};
enum OffCause : uint8_t { OC_NONE, OC_EVIDENCE, OC_MISSED_TURN, OC_WRONG_WAY, OC_FAR, OC_FLYOVER_STOP };

struct NavParams {              // nguong (giai thich trong docs/DAN_DUONG.md)
  float evidenceTrip = 6.0f;    // diem tich luy de ket luan lech
  float minOffDist = 12.0f;     // m: phai cach tuyen it nhat chung nay (va >= 1,5 sigma)
  float wrongWayDist = 20.0f;   // m di nguoc chieu tuyen -> da quay dau
  float minOffTravel = 25.0f;   // m phai di (khi dang xa tuyen) truoc khi ket luan bang chung
  float missedTurnAlong = 10.0f;// m da di vao nhanh sai ke tu nga re
  float farDist = 60.0f;        // m cach tuyen -> chac chan lech
  float graceTime = 3.0f;       // s sau khi tinh lai khong xet lech
  float graceDist = 25.0f;      // m
  float minRerouteGap = 2.0f;   // s giua 2 lan tinh lai
  float maxDeadReckon = 30.0f;  // s chay mu (mat GPS) van theo tuyen
  float headMisDeg = 18.0f;     // huong Doppler lech MOI doan tuyen quanh xe qua muc nay = hinh dang duong di khac tuyen
#ifndef NAV_SRC_LOOK
#define NAV_SRC_LOOK 0.0f
#endif
  float srcLookahead = NAV_SRC_LOOK;   // s: tinh lai -> chon cung xuat phat quanh vi tri du doan sau chung nay giay
  float lostShapeDist = 60.0f;   // m: hinh dang khac tuyen lien tuc chung nay + xa tuyen -> chac chan lac
  float holdConfirmDist = 15.0f; // giu chi dan vua qua tren banner toi khi xe di them chung nay tren nhanh dung huong
  float headMisDist = 6.0f;     // m phai di voi huong lech do de xac nhan (chong nhieu huong)
  float shiftOnlyTime = 14.0f;  // s: lech kieu "dich ngang, cung huong" (da duong / duong song hanh) phai keo dai chung nay
};

// Tren chip: dong ho that (s) va thong bao "dang tinh" (tinh duong tren the nho cham co the mat 10-20 s)
extern double (*g_navClock)();
extern void (*g_navBusy)(bool reroute);

class Navigator {
 public:
  Navigator(Package& P, Router& R) : P_(P), R_(R) {}
  NavParams prm;
  void setSlot(uint32_t slot) { slot_ = slot; P_.activeConds(slot, act_); }
  const DestTable* table = nullptr;   // bang chi duong cua dich: KHONG tim duong, chi tra bang (xuat phat / lech duong tuc thi)
  bool allowSearch = true;            // false (man hinh): khong bao gio tim duong - chi dung bang chi duong
  bool setDestination(int32_t lat, int32_t lon, const GpsFix& fix);
  void cancel() { state = NS_IDLE; route = Route(); dLat_ = dLon_ = 0; }
  int32_t destLat() const { return dLat_; }   // dich nguoi dung chon (route.destLat la diem da bam vao duong)
  int32_t destLon() const { return dLon_; }
  void update(const GpsFix& fix, float yawRateDps = 0);

  // --- ket qua cho man hinh ---
  NavState state = NS_IDLE;
  Route route;
  float s = 0;                  // da di (m) tren tuyen
  int nextMan = -1;             // chi so chi dan sap toi trong route.man
  float distToNext = 0, remainM = 0, remainS = 0;
  int32_t dispLat = 0, dispLon = 0; float dispHeading = 0;   // vi tri / huong ve tren ban do
  uint32_t events = 0;          // EV_* trong lan cap nhat nay
  // --- chan doan ---
  float evidence = 0, dRoute = 0, wrongWay = 0;
  OffCause lastCause = OC_NONE;
  uint32_t reroutes = 0, lastSettled = 0, lastRelaxed = 0, lastMiss = 0;
  float lastRouteMsEst = 0;     // uoc tinh thoi gian tinh tren ESP32-S3 (ms)
  uint32_t srcArc = NONE;       // cung xuat phat cua lan tinh gan nhat
  uint32_t admCount = 0;
  float xtDR = 0;               // m dich ngang so voi tuyen tinh theo Doppler (chan doan)
  float headMis = 0;            // m da di voi huong Doppler khong khop doan tuyen nao gan xe (chan doan)
  float minHeadDiff = 0;        // do: huong xe so voi doan tuyen gan nhat ve huong (chan doan)
  float sDR = -1;               // m: vi tri tren tuyen theo DOPPLER (trung vi tu nhieu diem neo tin cay), -1 = chua co
  bool timedFallback = false;   // tuyen phai bo qua luat theo gio (canh bao)
  int failCode = 0;             // 1 khong co duong gan, 2 dich khong co duong, 3 khong tim duoc        // so cung co the toi duoc khi roi tuyen (chan doan)
  // bo loc vi tri (van toc Doppler + chan diem nhay) - de doc trong chan doan / gia lap
  int32_t fLat = 0, fLon = 0; float fSig = 5; bool fOutlier = false; float outlierT = 0;

 private:
  Package& P_; Router& R_;
  uint8_t act_[64] = {0}; uint32_t slot_ = 0;
  int32_t dLat_ = 0, dLon_ = 0;
  double lastCompS_ = 0;   // thoi gian that cua lan tinh truoc (s)
  int failN_ = 0;          // so lan tinh lien tiep that bai
  double lastT_ = -1, lastRerouteT_ = -1e9, graceT_ = -1e9, noGpsT_ = 0, stopT_ = 0;
  float graceS_ = -1, lastSpeed_ = 0, flyBoost_ = 0;
  int32_t lastLat_ = 0, lastLon_ = 0; bool haveLast_ = false;
  float offTravel_ = 0; float lastCourse_ = 0; bool fInit_ = false; double offSinceT_ = -1;
  // odometer Doppler + diem neo tin cay (s, odo) moi >= 1 s -> uoc luong vi tri doc tuyen khong bi da duong lam lech
  double graceOdo_ = 0;
  int heldMan_ = -1, shownMan_ = -1; double heldOdo_ = 0;   // giu chi dan vua qua cho toi khi xac nhan da re
  double odo_ = 0; struct Anchor { float s; double odo, t; }; Anchor anc_[24]; int nAnc_ = 0, ancHead_ = 0; double lastAncT_ = -1e9;
  void updateSDR(double t);
  // dich ngang theo van toc Doppler (doc lap voi sai so vi tri): xe that su sang ngang bao nhieu m
  float xtDR_ = 0; double drAnchorT_ = -1; int32_t drLat_ = 0, drLon_ = 0; float drX_ = 0, drY_ = 0;
  // cung "co the toi duoc" khi roi tuyen: chi xuat phat tu nga re vua di qua (xe khong the nhay sang duong song song)
  std::vector<uint32_t> adm_; std::vector<float> admD_; float admS_ = -1e9f, admL_ = 0;
  void buildAdmissible(float L);
  bool admissible(uint32_t arc) const { for (uint32_t a : adm_) if (a == arc) return true; return false; }
  bool compute(const GpsFix& fix, bool reroute);
  GpsFix filterFix(const GpsFix& raw, double dt);
  void progress(const GpsFix& fix);
};

}  // namespace nav
