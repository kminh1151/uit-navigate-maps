#include "sos_controller.h"
#include "protocol.h"

namespace sm {

void SosController::enter(SosState s, uint32_t t) {
  st_ = s; t_state_ = t;
  if (s == SosState::Sending) {
    seq_++; pending_req_ = true; t_last_req_ = t - cfg::SOS_RETRY_MS;  // gui ngay o tick ke tiep
  }
  if (s == SosState::Sent) t_sent_ = t;
}

void SosController::cancel(uint32_t t, CancelReason r) {
  cancel_ = r;
  if (act_) act_->sendEvent(r == CancelReason::AutoRiding ? EVT_AUTO_CANCELLED : EVT_CANCELLED, seq_);
  enter(SosState::Cancelled, t);
}

void SosController::onFall(uint32_t t) {
  if (st_ != SosState::Idle && st_ != SosState::Cancelled) return;
  reason_ = 0; cancel_ = CancelReason::None; via_lte_ = false; riding_ = false;
  cd_len_ms_ = countdown_s_ * 1000;
  if (act_) act_->sendEvent(EVT_FALL, seq_);
  enter(SosState::Countdown, t);
}

void SosController::onRemoteManual(uint32_t t) {
  if (st_ != SosState::Idle && st_ != SosState::Cancelled) return;
  reason_ = 1; cancel_ = CancelReason::None; via_lte_ = false; riding_ = false;
  cd_len_ms_ = cfg::MANUAL_SOS_COUNT_S * 1000;
  enter(SosState::Countdown, t);
}

void SosController::onButtonLevel(uint32_t t, bool pressed) {
  if (pressed && !btn_) {                     // canh nhan
    btn_ = true; t_btn_down_ = t; long_fired_ = false;
    // Dang dem lui / dang gui: nhan la huy NGAY (nguoi lai vua nga can phan hoi nhanh)
    if (st_ == SosState::Countdown || st_ == SosState::Sending) cancel(t, CancelReason::Button);
  } else if (!pressed && btn_) {
    btn_ = false;
  } else if (pressed && btn_ && !long_fired_ && t - t_btn_down_ >= cfg::MANUAL_SOS_HOLD_MS) {
    long_fired_ = true;
    if (st_ == SosState::Idle) onRemoteManual(t);
    else if (st_ == SosState::Sent) onRemoteSafe(t);
  }
}

void SosController::onRemoteCancel(uint32_t t) {
  if (st_ == SosState::Countdown || st_ == SosState::Sending) cancel(t, CancelReason::App);
}

void SosController::onLocalCancel(uint32_t t) {
  if (st_ == SosState::Countdown || st_ == SosState::Sending) cancel(t, CancelReason::Button);
}

void SosController::onRemoteSafe(uint32_t t) {
  if (st_ != SosState::Sent) return;
  if (act_) act_->sendEvent(EVT_SAFE, seq_);
  enter(SosState::Idle, t);
}

void SosController::onAck(uint32_t t, uint8_t seq, uint8_t status) {
  if (st_ != SosState::Sending || seq != seq_) return;
  if (status == 0 || status == 2) { pending_req_ = false; via_lte_ = false; enter(SosState::Sent, t); }
  // status 1 = app gui SMS loi -> tiep tuc thu lai / chuyen 4G
}

void SosController::tick(uint32_t t, bool upright, bool speed_valid, uint8_t kmh, bool link_up) {
  switch (st_) {
    case SosState::Countdown: {
      // Tu huy: xe da dung len VA dang chay >= 10 km/h lien tuc 3s -> nguoi lai chac chan tinh tao
      bool riding = upright && speed_valid && kmh >= cfg::AUTO_CANCEL_KMH;
      if (riding && !riding_) { riding_ = true; t_riding_ = t; }
      if (!riding) riding_ = false;
      if (riding_ && t - t_riding_ >= cfg::AUTO_CANCEL_MS) { cancel(t, CancelReason::AutoRiding); break; }
      if (t - t_state_ >= cd_len_ms_) enter(SosState::Sending, t);
      break;
    }
    case SosState::Sending:
      if (link_up && t - t_last_req_ >= cfg::SOS_RETRY_MS) {
        if (act_) act_->sendSosRequest(seq_, reason_);
        t_last_req_ = t;
      }
      if (t - t_state_ >= cfg::LTE_FALLBACK_MS && act_ && act_->lteAvailable()) {
        if (act_->sendLteSms(reason_)) { via_lte_ = true; act_->sendEvent(EVT_SOS_SENT_LTE, seq_); enter(SosState::Sent, t); }
      }
      break;
    case SosState::Cancelled:
      if (t - t_state_ >= 3000) st_ = SosState::Idle;   // hien "Da huy" 3s
      break;
    default: break;
  }
}

uint32_t SosController::secondsLeft(uint32_t t) const {
  if (st_ != SosState::Countdown) return 0;
  uint32_t el = t - t_state_;
  if (el >= cd_len_ms_) return 0;
  return (cd_len_ms_ - el + 999) / 1000;
}

bool alertPattern(SosState st, uint32_t el, uint32_t left_ms) {
  switch (st) {
    case SosState::Countdown: {
      uint32_t period = left_ms <= 10000 ? 500 : 1000;      // 10 s cuoi keu nhanh hon
      return (el % period) < 120;
    }
    case SosState::Sending:
    case SosState::Sent: {
      // SOS Morse ". . . - - - . . ." lap lai: 2 phut dau lien tuc, sau do 1 lan moi 30 s (do on, do ton dien)
      static const uint16_t pat[] = {150,150,150,150,150,450, 450,150,450,150,450,450, 150,150,150,150,150,1500};
      if (st == SosState::Sent && el > 120000 && (el % 30000) > 4800) return false;
      uint32_t cyc = 0; for (uint16_t d : pat) cyc += d;
      uint32_t x = el % cyc, acc = 0;
      for (int i = 0; i < 18; i++) { acc += pat[i]; if (x < acc) return (i % 2) == 0; }
      return false;
    }
    default: return false;
  }
}

bool SosController::alertOn(uint32_t t) const {
  uint32_t el = t - t_state_;
  uint32_t left = (st_ == SosState::Countdown && cd_len_ms_ > el) ? cd_len_ms_ - el : 0;
  return alertPattern(st_, el, left);
}

uint32_t SosController::msInState(uint32_t t) const { return t - t_state_; }

}  // namespace sm
