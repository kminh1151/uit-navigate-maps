// May trang thai SOS - doc lap phan cung de chay duoc ca tren STM32 va tren may tinh (gia lap).
//
//  Idle --nga xe--> Countdown(30s) --het gio--> Sending --ACK tu app (da gui SMS)--> Sent
//   |  ^                 | nhan nut / app huy / tu huy (xe chay lai)      | khong ACK 20s + co 4G -> SMS qua 4G -> Sent
//   |  +---- Cancelled <-+                                                 |
//   +--giu nut 3s--> Countdown(5s, SOS chu dong)        Sent --giu nut 3s / app "toi an toan"--> Idle
#pragma once
#include <stdint.h>
#include "config.h"

namespace sm {

enum class SosState : uint8_t { Idle = 0, Countdown = 1, Sending = 2, Sent = 3, Cancelled = 4 };
enum class CancelReason : uint8_t { None = 0, Button, App, AutoRiding };

class SosActions {
 public:
  virtual ~SosActions() {}
  virtual void sendSosRequest(uint8_t seq, uint8_t reason) = 0;  // qua BLE toi app
  virtual void sendEvent(uint8_t evt, uint8_t seq) = 0;
  virtual bool lteAvailable() { return false; }
  virtual bool sendLteSms(uint8_t reason) { return false; }       // tuy chon module A7680C
};

// Mau coi/LED dung chung cho ca 2 node (node 2 tu tinh tu trang thai nhan qua lien ket HC-08)
bool alertPattern(SosState st, uint32_t ms_in_state, uint32_t countdown_left_ms);

class SosController {
 public:
  void begin(SosActions* a, uint32_t countdown_s = cfg::SOS_COUNTDOWN_S) { act_ = a; countdown_s_ = countdown_s; }
  void setCountdown(uint32_t s) { if (s >= 10 && s <= 120) countdown_s_ = s; }

  void onFall(uint32_t t);
  void onButtonLevel(uint32_t t, bool pressed);   // muc nut da chong doi
  void onRemoteCancel(uint32_t t);
  void onLocalCancel(uint32_t t);   // cham nut "TOI ON - HUY" tren man hinh (node 2, qua CAN)
  void onRemoteManual(uint32_t t);
  void onRemoteSafe(uint32_t t);
  void onAck(uint32_t t, uint8_t seq, uint8_t status);
  // goi deu (>=10 Hz). speed_kmh tu GPS dien thoai.
  void tick(uint32_t t, bool upright, bool speed_valid, uint8_t speed_kmh, bool link_up);

  SosState state() const { return st_; }
  CancelReason cancelReason() const { return cancel_; }
  uint8_t reason() const { return reason_; }
  uint32_t secondsLeft(uint32_t t) const;
  uint32_t sentAtMs() const { return t_sent_; }
  bool sentViaLte() const { return via_lte_; }
  uint8_t seq() const { return seq_; }
  bool alertOn(uint32_t t) const;   // coi + LED nut theo mau
  uint32_t msInState(uint32_t t) const;

 private:
  void enter(SosState s, uint32_t t);
  void cancel(uint32_t t, CancelReason r);
  SosActions* act_ = nullptr;
  SosState st_ = SosState::Idle;
  CancelReason cancel_ = CancelReason::None;
  uint32_t countdown_s_ = cfg::SOS_COUNTDOWN_S, cd_len_ms_ = 0;
  uint32_t t_state_ = 0, t_last_req_ = 0, t_sent_ = 0, t_btn_down_ = 0, t_riding_ = 0;
  bool btn_ = false, long_fired_ = false, riding_ = false, via_lte_ = false, pending_req_ = false;
  uint8_t seq_ = 0, reason_ = 0;
};

}  // namespace sm
