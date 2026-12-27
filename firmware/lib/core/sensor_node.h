// Node 1 - bo cam bien + cong dien thoai (ESP32-C3 SuperMini, dat duoi yen, bat vao khung xe) - ban v6.
//  * Doc MPU6050 (GY-521) 100 Hz, phat hien nga, chay may trang thai SOS (dem lui 30 s, gui SOS qua app).
//  * BLE (NimBLE, service FFE0 / FFE1 nhu HC-08 cu -> app cu chi them lenh moi) noi chuyen voi dien thoai.
//  * Noi voi node 2 (man hinh tay lai) bang CAN 500 kbit/s (TWAI + SN65HVD230).
//  * v6: KHONG con nhan chi duong tu Google Maps. App chi gui: diem den (F_DEST), lenh ban do (F_MAP), nguoi than,
//    gio, cau hinh. Node 1 chuyen tiep sang node 2 qua CAN va gui nguoc trang thai xe/ban do ve app.
//  * Toc do xe dung cho logic nga / tu huy SOS lay tu GPS CUA XE (node 2, qua CAN), du phong bang GPS dien thoai.
// Khong phu thuoc phan cung -> chay duoc ca trong gia lap (sim/cosim_v6.cpp).
#pragma once
#include "fall_detector.h"
#include "sos_controller.h"
#include "protocol.h"
#include "can_proto.h"

namespace sm {

class SensorHal {
 public:
  virtual ~SensorHal() {}
  virtual void bleWrite(const uint8_t* d, size_t n) = 0;
  virtual bool bleConnected() = 0;
  virtual bool canSend(const CanFrame& f) = 0;         // false = hang doi TWAI day / bus off
  virtual uint32_t deviceId() { return 0x5EED0001u; }  // 32 bit thap cua MAC -> node 2 ghep cap theo ma nay
  virtual void setBuzzer(bool on) = 0;                 // coi du phong duoi yen (chi keu khi mat lien lac voi node 2)
  virtual void setLed(bool on) {}
  virtual uint32_t random32() = 0;
  virtual void saveToken(const uint8_t* tok, bool valid) {}
  virtual void saveContact(uint8_t idx, const Contact& c) {}
  virtual void saveProfile(const Profile& p) {}
  virtual void saveReference(const Vec3& g) {}
  virtual void saveConfig(uint8_t countdown_s, uint8_t sens) {}
  virtual bool lteAvailable() { return false; }
  virtual bool lteSendSms(const char* phone, const char* text) { return false; }
  virtual void shutdown() {}
};

struct SensorInputs { float vin = 13.2f; float temp_c = 30.f; bool usbPower = false; };   // usbPower: cap 5 V tu sac du phong, khong do ac quy

class SensorNode : public FrameHandler, public SosActions {
 public:
  void begin(SensorHal* hal, const Vec3& ref, const FallConfig& fc);
  void loadToken(const uint8_t* tok, bool valid);
  void loadContact(uint8_t i, const Contact& c) { if (i < 3) contacts_[i] = c; info_dirty_ = true; }
  void loadProfile(const Profile& p) { profile_ = p; info_dirty_ = true; }
  void setClock(uint32_t epoch_utc, int16_t tz_min, uint32_t now_ms);

  void onImu(uint32_t t, const Vec3& acc_g, const Vec3& gyro_dps);
  void onBleBytes(uint32_t t, const uint8_t* d, size_t n) { now_ = t; parser_.feed(d, n); }
  void onCan(uint32_t t, const CanFrame& f);
  void tick(uint32_t t, const SensorInputs& in);

  SosController& sos() { return sos_; }
  FallDetector& detector() { return det_; }
  bool authed() const { return authed_; }
  bool peerOk(uint32_t t) const { return t_peer_ && t - t_peer_ < CAN_PEER_TIMEOUT_MS; }
  bool bikeGpsOk(uint32_t t) const { return gps_.fixq && t_gps_ && t - t_gps_ < 2500; }
  uint32_t pairCode() const { return pair_code_; }
  bool rearm_after_upright = true;
  uint32_t canTx() const { return can_tx_; }
  uint32_t canTxFail() const { return can_fail_; }
  uint32_t canRejected() const { return can_rej_; }
  uint8_t speedKmh() const { return speed_kmh_; }
  bool speedValid() const { return speed_ok_; }

  static constexpr uint32_t CAN_PEER_TIMEOUT_MS = 1000;   // 5 heartbeat lien tiep mat -> bao mat man hinh
  static constexpr uint32_t CAN_BTN_STALE_MS = 600;       // nut SOS tren man hinh: qua 600 ms khong nghe -> coi nhu nha

  // FrameHandler (tu dien thoai) - moi lenh tru AUTH/PING chi nhan khi da xac thuc
  void onTime(uint32_t epoch, int16_t tz) override;
  void onDest(const DestReq& d) override;
  void onMapCmd(uint8_t cmd, const char* region) override;
  void onTun(const uint8_t* p, uint8_t len) override;
  void onLocation(const Location& l) override { if (authed_) { loc_ = l; t_loc_ = now_; } }
  void onContact(uint8_t idx, const Contact& c) override;
  void onProfile(const Profile& p) override;
  void onSosAck(uint8_t seq, uint8_t st) override { if (authed_) sos_.onAck(now_, seq, st); }
  void onCommand(uint8_t cmd) override;
  void onConfig(uint8_t cd, uint8_t sens) override;
  void onPing(uint16_t seq) override { uint8_t b[8]; ble(b, buildPong(b, sizeof(b), seq)); }
  void onAuth(const uint8_t* token, bool has_code, uint32_t code) override;

  // SosActions
  void sendSosRequest(uint8_t seq, uint8_t reason) override;
  void sendEvent(uint8_t evt, uint8_t seq) override { uint8_t b[8]; ble(b, buildEvent(b, sizeof(b), evt, seq)); }
  bool lteAvailable() override { return hal_ && hal_->lteAvailable(); }
  bool sendLteSms(uint8_t reason) override;

 private:
  void ble(const uint8_t* b, size_t n) { if (hal_ && n && hal_->bleConnected() && authed_) hal_->bleWrite(b, n); }
  void bleRaw(const uint8_t* b, size_t n) { if (hal_ && n && hal_->bleConnected()) hal_->bleWrite(b, n); }
  void can(const CanFrame& f) { if (!hal_) return; if (hal_->canSend(f)) can_tx_++; else can_fail_++; }
  void canTx(uint32_t t);
  void updateSpeed(uint32_t t);
  void unpair();

  SensorHal* hal_ = nullptr;
  StreamParser parser_{*this};
  FallDetector det_; FallConfig fc_; SosController sos_;
  Location loc_; Contact contacts_[3]; Profile profile_;
  uint8_t token_[TOKEN_LEN] = {0}; bool token_valid_ = false, authed_ = false, ble_was_ = false;
  uint32_t pair_code_ = 0, t_conn_ = 0; uint8_t bad_codes_ = 0;
  uint32_t now_ = 0, t_loc_ = 0, t_status_ = 0, t_upright_ = 0, t_power_lost_ = 0, epoch_ = 0, epoch_ms_ = 0;
  int16_t tz_ = 420; bool time_ok_ = false, armed_ = true, power_lost_ = false;
  SosState last_sos_ = SosState::Idle;
  // CAN toi node 2
  CanGps gps_; uint32_t t_gps_ = 0, t_gps_ble_ = 0; uint8_t speed_kmh_ = 0; bool speed_ok_ = false;
  CanNavStat navst_; CanMapStat mapst_; bool navst_new_ = false, mapst_new_ = false;
  CanWifi wifi_; bool wifi_new_ = false;
  uint8_t mapItems_[40][8] = {}; uint64_t mapItemPend_ = 0;   // danh sach ban do tren the man hinh -> app
  uint32_t t_peer_ = 0, t_btn_rx_ = 0, can_tx_ = 0, can_fail_ = 0, can_rej_ = 0;
  bool btn_level_ = false; uint8_t last_cmd_seq_ = 0xFF;
  uint8_t sos_seq_ = 0, dest_tid_ = 0, contact_tid_ = 0;
  DestReq dest_; bool dest_pending_ = false; uint8_t dest_tries_ = 0; uint32_t t_dest_ = 0;
  bool info_dirty_ = true;
  // goi trong suot app <-> node 2 (tuyen do dien thoai tinh): hang doi, gui CAN cach nhau 40 ms (node 2 kip doc)
  static constexpr int TUNQ = 48;
  uint8_t tunQ_[TUNQ][MF_MAX + 1] = {}; uint8_t tunHead_ = 0, tunTail_ = 0, tun_tid_ = 0; uint32_t t_tun_ = 0;
  MfRx tunUp_;
  uint32_t t_c_sos_ = 0, t_c_sensor_ = 0, t_c_time_ = 0, t_c_info_ = 0, t_c_pair_ = 0, t_c_hb_ = 0;
  float temp_c_ = 30, vin_ = 13.2f;
  uint32_t t_boot_ = 0;
  float yaw_acc_ = 0; int yaw_n_ = 0; uint8_t imu_seq_ = 0;
};

}  // namespace sm
