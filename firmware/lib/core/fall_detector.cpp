#include "fall_detector.h"

namespace sm {

void FallDetector::begin(const FallConfig& c, const Vec3& ref) {
  cfg_ = c; ref_ = ref;
  float dt = 1.0f / cfg_.fs_hz;
  alpha_ = dt / (1.0f / (2.0f * 3.14159265f * cfg_.lpf_hz) + dt);
  alpha_gyro_ = dt / (1.0f / (2.0f * 3.14159265f * 2.0f) + dt);
  reset(); init_ = false;
}

void FallDetector::reset() { st_ = FallState::Normal; have_impact_ = false; peak_ = 0; hi_ = false; impact_path_ = false; }

uint32_t FallDetector::dwellLeftMs(uint32_t t) const {
  if (st_ != FallState::Candidate || !hi_) return cfg_.dwell_ms;
  uint32_t el = t - t_hi_;
  return el >= cfg_.dwell_ms ? 0 : cfg_.dwell_ms - el;
}

bool FallDetector::update(uint32_t t, const Vec3& a, const Vec3& w, bool speed_valid, uint8_t kmh) {
  float an = vnorm(a);
  if (!init_) { g_lp_ = a; init_ = true; }
  if (an > peak_) peak_ = an;
  if (an > cfg_.impact_g) { have_impact_ = true; t_impact_ = t; }

  g_lp_.x += alpha_ * (a.x - g_lp_.x);
  g_lp_.y += alpha_ * (a.y - g_lp_.y);
  g_lp_.z += alpha_ * (a.z - g_lp_.z);
  gyro_lp_ += alpha_gyro_ * (vnorm(w) - gyro_lp_);
  tilt_ = vangle_deg(g_lp_, ref_);
  bool still = gyro_lp_ < cfg_.still_gyro_dps;

  if (st_ == FallState::Fallen) return false;

  // ---------------- v3.2: luat cu (so sanh trong bao cao) ----------------
  if (cfg_.version == 3) {
    if (st_ == FallState::Normal) {
      if (tilt_ > cfg_.v3_on_deg) { st_ = FallState::Candidate; t_cand_ = t; hi_ = false; }
      return false;
    }
    if (tilt_ < cfg_.tilt_off_deg) { st_ = FallState::Normal; return false; }
    bool impact = have_impact_ && (t_impact_ + cfg_.impact_window_ms >= t_cand_);
    bool confirm;
    if (impact) confirm = t - t_cand_ >= cfg_.v3_confirm_impact_ms;
    else {
      if (tilt_ > cfg_.v3_hi_deg) { if (!hi_) { hi_ = true; t_hi_ = t; } }
      else if (tilt_ < cfg_.v3_hi_deg - 5) hi_ = false;
      confirm = hi_ && t - t_hi_ >= cfg_.v3_confirm_noimpact_ms;
    }
    if (confirm && still) { st_ = FallState::Fallen; return true; }
    return false;
  }

  // ---------------- v4 ----------------
  float enter = cfg_.tilt_impact_deg < cfg_.tilt_alarm_deg ? cfg_.tilt_impact_deg : cfg_.tilt_alarm_deg;
  if (st_ == FallState::Normal) {
    if (tilt_ > enter) { st_ = FallState::Candidate; t_cand_ = t; hi_ = false; impact_path_ = recentImpact(t); }
    return false;
  }
  // Candidate
  if (tilt_ < cfg_.tilt_off_deg) { st_ = FallState::Normal; hi_ = false; return false; }
  if (have_impact_ && t_impact_ + cfg_.impact_window_ms >= t_cand_) impact_path_ = true;

  bool riding = speed_valid && kmh >= cfg_.riding_kmh;
  bool impact_ok = impact_path_ && (!speed_valid || kmh < cfg_.stopped_kmh);
  float thr = impact_ok ? cfg_.tilt_impact_deg : cfg_.tilt_alarm_deg;
  if (riding) { hi_ = false; return false; }               // dang chay -> chac chan khong nam duoi duong
  if (tilt_ >= thr) { if (!hi_) { hi_ = true; t_hi_ = t; } }
  else if (tilt_ < thr - 5.f) hi_ = false;                 // tre 5 do tranh dao dong quanh nguong
  if (hi_ && t - t_hi_ >= cfg_.dwell_ms && still) { st_ = FallState::Fallen; return true; }
  return false;
}

}  // namespace sm
