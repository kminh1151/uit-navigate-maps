// Node 2 - man hinh dan duong tren tay lai (ESP32-S3 N16R8 + man 4" ST7796S cam ung + GPS ATGM336H + the nho).
// Toan bo logic doc lap phan cung -> chay y het trong bo gia lap (sim/cosim_v6.cpp) va tren ESP32-S3 (node2_display/src/main.cpp).
//
//  GPS 10 Hz -> Navigator (ban do OFFLINE tren the nho, tu tinh duong + tu tinh lai khi di lech) -> giao dien 480x320
//  CAN <-> node 1: trang thai SOS, cam bien, gio, ma ghep app, diem den tu app, lenh ban do; gui lai GPS + trang thai dan duong
//  Cam ung (XPT2046, dien tro -> bam duoc khi deo gang / man uot mua): cot nut ben trai + noi dung ben phai
//  Coi: bao re (1 tieng "chuan bi", 2 tieng "re ngay"), 3 tieng khi tinh lai duong, coi SOS
#pragma once
#include <stdint.h>
#include "../core/can_proto.h"
#include "../core/nmea.h"
#include "../nav/navigator.h"
#include "../nav/map_store.h"
#include "../ui/screen.h"

namespace app {

struct Settings {
  uint8_t theme = 0;    // 0 tu dong (quang tro), 1 ngay, 2 dem
  uint8_t bright = 0;   // 0 tu dong, 1..4 = 25/50/75/100 %
  bool beep = true;
};

struct Recent { int32_t lat = 0, lon = 0; char name[48] = ""; char sub[48] = ""; };

class Hal {
 public:
  virtual ~Hal() {}
  virtual bool canSend(const sm::CanFrame& f) = 0;
  virtual void setBuzzer(bool on) = 0;
  virtual void setBacklight(uint8_t pct) = 0;
  virtual void setWifi(bool on, const char* ssid, const char* pass) = 0;   // diem phat Wi-Fi rieng (WPA2)
  virtual int wifiClients() { return 0; }
  virtual uint32_t random32() = 0;
  virtual uint16_t chipSuffix() { return 0x3F2A; }   // 2 byte cuoi MAC -> ten Wi-Fi ManHinhXe-XXXX
  virtual void saveSettings(const Settings&) {}
  virtual void saveRecents(const Recent*, int) {}
  virtual float chipTempC() { return 45.f; }
  virtual void busy(const char*) {}   // ve ngay 1 thong bao (truoc viec lau, vd tinh duong)
};

struct Stats { uint32_t canRx = 0, canBad = 0, canTx = 0, canTxFail = 0, routes = 0, reroutes = 0, destRx = 0; float lastRouteMs = 0; };

class Node2App {
 public:
  void wake() { standby_ = false; }   // bo qua man hinh cho (test)
  /// so ve tinh nhin thay co song / song manh (>= 25 dB), tu cau GSV (main.cpp)
  void setSky(int sig, int strong) { skySig_ = (uint8_t)(sig > 255 ? 255 : sig); skyStrong_ = (uint8_t)(strong > 255 ? 255 : strong); t_sky_ = t_ ? t_ : 1; }
  bool standby() const { return standby_; }
  static const int MAX_RECENT = 8;
  static int routerBits;
  static bool allowSearch;    // false tren chip: KHONG tim duong, chi dan toi 10 diem luu tren the (bang chi duong do app tinh)   // 15 = bang bam 2 x 512 KB (PSRAM 8 MB); 14 khi chi co PSRAM 2 MB (ban N8R2)
  Node2App(nav::IFileSystem* rfs, nav::IStoreFS* sfs, nav::PageCache* cache) : rfs_(rfs), sfs_(sfs), cache_(cache) {}
  ~Node2App();
  void begin(Hal* hal, const Settings& s, const Recent* rec, int nrec);

  void onGps(uint32_t t, const sm::GpsData& g);   // goi moi chu ky dinh vi (RMC)
  void onCan(uint32_t t, const sm::CanFrame& f);
  void onTouch(uint32_t t, bool down, int x, int y);
  void onAmbient(uint8_t pct);                    // quang tro 0..100
  void tick(uint32_t t);                          // >= 20 Hz

  const ui::UiState& ui() const { return ui_; }
  nav::Package* package() { return pkgOpen_ ? pkg_ : nullptr; }
  nav::Navigator* navigator() { return nav_; }
  nav::MapStore& store() { return store_; }
  const Stats& stats() const { return st_; }
  bool canPeerOk(uint32_t t) const { return t_hb1_ && t - t_hb1_ < 1000; }
  uint8_t backlight() const { return bl_; }
  bool buzzer() const { return buz_; }
  bool wifiOn() const { return wifi_; }
  const char* wifiSsid() const { return ssid_; }
  const char* wifiPass() const { return pass_; }

  // ---- goi tu may chu HTTP (Wi-Fi) khi chep ban do ----
  void beforeCommit(const char* id);   // dong goi dang dung neu sap bi thay
  void afterStoreChange();             // quet lai the, mo goi dang dung
  void noteUploadActivity(uint32_t t) { t_wifi_act_ = t; }

  // dat diem den truc tiep (vd tu danh sach gan day); tra ve ma ket qua DEST_ACK
  uint8_t startRoute(int32_t lat, int32_t lon, const char* name);
  void cancelRoute();

 private:
  void openActive();
  void closePkg();
  void autoSelectMap();
  void fillUi();
  void handleTap(int code);
  void sendSosCmd(uint8_t cmd);
  void beep(int n, uint16_t on_ms = 90, uint16_t off_ms = 110);
  void toast(const char* s, uint32_t ms = 2500);
  void addRecent(int32_t lat, int32_t lon, const char* name);
  void mapStat(uint32_t t, bool force);
  uint32_t localEpoch() const;
  nav::GpsFix lastFix() const;

  bool ovwShown_ = false;
  nav::IFileSystem* rfs_; nav::IStoreFS* sfs_; nav::PageCache* cache_;
  Hal* hal_ = nullptr;
  nav::MapStore store_;
  nav::Package* pkg_ = nullptr; nav::Router* router_ = nullptr; nav::Navigator* nav_ = nullptr;
  bool pkgOpen_ = false; char pkgId_[8] = "";
  Settings set_;
  Recent rec_[MAX_RECENT]; int nrec_ = 0;
  // ---- 10 diem den luu tren the (app ghi maps/<id>/dest/list.txt + NN.tbl) ----
  struct DestSlot { bool has = false; int32_t lat = 0, lon = 0; char name[64] = ""; };
  DestSlot slots_[10]; ui::SlotItem slotItems_[10]; int confirmSlot_ = -1;
  uint8_t* tblBuf_ = nullptr; nav::DestTable tbl_; int tblSlot_ = -1;
  void loadSlots();
  void freeTable();
  bool loadTable(int i);
  void goSlot(int i);
  ui::DestItem destItems_[MAX_RECENT]; ui::MapItem mapItems_[3];
  char menuTxt_[5][48];
  ui::UiState ui_;
  ui::Page prevPage_ = ui::PG_MAP;
  Stats st_;
  uint32_t t_ = 0;
  // GPS
  sm::GpsData gps_; uint32_t t_gps_ = 0; bool gpsOk_ = false, gpsUi_ = false; uint32_t t_fixOn_ = 0; float yawRate_ = 0; uint32_t t_yaw_ = 0; uint8_t tilt_ = 0; int tiltShown_ = -1; uint32_t t_tilt_ = 0;
  uint32_t t_gpsTx_ = 0, t_slot_ = 0;
  // CAN tu node 1
  uint32_t t_hb1_ = 0; sm::CanSos sos_; uint32_t t_sos_ = 0; sm::CanPair pair_; uint32_t t_pair_ = 0;
  sm::CanTime time_; uint32_t t_time_ = 0; sm::ContactMsg contact_;
  sm::MfRx mfDest_, mfContact_;
  uint32_t t_hb2_ = 0, t_navTx_ = 0, t_mapTx_ = 0; sm::CanNavStat lastNav_;
  // SOS / nut
  bool sosHeld_ = false; uint32_t t_sosDown_ = 0, t_sosTx_ = 0; int sosRelTx_ = 0;
  uint8_t cmdSeq_ = 0, cmd_ = 0; int cmdRep_ = 0; uint32_t t_cmd_ = 0;
  uint8_t lastSosState_ = 0; uint32_t t_sosCancelled_ = 0, t_sosEnter_ = 0; int sentHH_ = -1, sentMM_ = 0;
  int pressBtn_ = -1, pressCode_ = -1; bool touchDown_ = false;
  int downX_ = 0, downY_ = 0; uint8_t tapSeq_ = 0;
  bool standby_ = true, eatTouch_ = false; uint32_t t_wakeDown_ = 0, t_touchDown_ = 0;   // vua cap dien = man hinh cho
  // coi
  int beepN_ = 0; uint16_t beepOn_ = 0, beepOff_ = 0; uint32_t t_beep_ = 0; bool beepPhase_ = false; bool buz_ = false;
  int annMan_ = -1; uint8_t annLevel_ = 0; uint32_t prevReroutes_ = 0, t_rrBeep_ = 0;
  // hien thi
  uint8_t amb_ = 60; float ambF_ = 60.f; uint8_t blAuto_ = 72; bool night_ = false; uint32_t t_themeCand_ = 0; uint8_t bl_ = 100;
  const char* toast_ = nullptr; uint32_t t_toastEnd_ = 0; char toastBuf_[160];
  int confirmDel_ = -1; uint32_t t_confirm_ = 0; int mapPage_ = 0;
  uint8_t hb1Flags_ = 0, skySig_ = 0, skyStrong_ = 0, mapItemIdx_ = 0; uint32_t t_sky_ = 0;
  // Wi-Fi
  bool wifi_ = false; uint32_t t_wifiOn_ = 0, t_wifi_act_ = 0, t_wifiTx_ = 0; char ssid_[24] = "", pass_[11] = "";
  void setWifi(bool on);
  uint32_t t_autoMap_ = 0;
};

}  // namespace app
