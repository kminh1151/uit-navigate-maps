// Phat hien nga xe tu MPU6050 cua node 1 (bat chat vao khung xe duoi yen -> khong quay theo tay lai).
//
//   v3.2 (ban cu, dung khi cam bien nam trong guong): nghieng >= 50 do co va dap / >= 60 do lien tuc 3 s.
//   v4   (ban hien tai, theo yeu cau nguoi dung + chong bao gia khi cua toc do cao):
//        - Goc nghieng = goc giua vector trong luc da loc thong thap 1 Hz va vector luc hieu chuan (xe dung thang).
//          Khi vao cua dung ky thuat, luc ly tam + trong luc van nam trong mat phang xe -> goc do duoc ~0 du xe nghieng 45 do.
//        - Bao nga khi nghieng >= 63 do (70 % cua 90 do) LIEN TUC >= 10 s.
//        - Neu vua co va dap >= 3.5 g va dien thoai bao xe da dung (< 5 km/h): nguong ha xuong 50 do (xe do tua vao le).
//        - Neu GPS bao dang chay >= 15 km/h: khong bao nga (dat lai bo dem 10 s).
//        - Luc xac nhan, xe phai nam yen (con quay trung binh < 90 do/s).
#pragma once
#include <stdint.h>
#include <math.h>
#include "config.h"

namespace sm {

struct Vec3 { float x = 0, y = 0, z = 0; };

inline float vnorm(const Vec3& v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
inline float vangle_deg(const Vec3& a, const Vec3& b) {
  float na = vnorm(a), nb = vnorm(b);
  if (na < 1e-6f || nb < 1e-6f) return 0;
  float c = (a.x*b.x + a.y*b.y + a.z*b.z) / (na*nb);
  if (c > 1) c = 1;
  if (c < -1) c = -1;
  return acosf(c) * 57.29578f;
}

struct FallConfig {
  int      version          = 4;
  // ---- v4 ----
  float    tilt_alarm_deg   = cfg::FALL_TILT_DEG;          // 63
  float    tilt_impact_deg  = cfg::FALL_TILT_IMPACT_DEG;   // 50
  uint32_t dwell_ms         = cfg::FALL_DWELL_MS;          // 10000
  uint8_t  riding_kmh       = cfg::RIDING_KMH;             // 15
  uint8_t  stopped_kmh      = cfg::STOPPED_KMH;            // 5
  // ---- chung ----
  float    tilt_off_deg     = 40.f;   // tre: duoi nguong nay moi coi la da dung len
  float    upright_deg      = 30.f;
  float    impact_g         = 3.5f;
  uint32_t impact_window_ms = 3000;
  float    still_gyro_dps   = 90.f;
  float    lpf_hz           = 1.0f;
  float    fs_hz            = 100.f;
  // ---- v3.2 (so sanh) ----
  float    v3_on_deg = 50.f, v3_hi_deg = 60.f;
  uint32_t v3_confirm_impact_ms = 1000, v3_confirm_noimpact_ms = 3000;

  // do nhay chinh tu app: 0 it nhay, 1 vua (mac dinh, dung yeu cau 70 % / 10 s), 2 nhay
  void applySensitivity(uint8_t s) {
    if (s == 0)      { tilt_alarm_deg = 0.75f * 90; tilt_impact_deg = 55; dwell_ms = 15000; }
    else if (s == 2) { tilt_alarm_deg = 0.65f * 90; tilt_impact_deg = 45; dwell_ms = 7000; }
    else             { tilt_alarm_deg = cfg::FALL_TILT_DEG; tilt_impact_deg = cfg::FALL_TILT_IMPACT_DEG; dwell_ms = cfg::FALL_DWELL_MS; }
  }
};

enum class FallState : uint8_t { Normal = 0, Candidate = 1, Fallen = 2 };

class FallDetector {
 public:
  void begin(const FallConfig& c, const Vec3& ref_gravity_g);
  void setConfig(const FallConfig& c) { cfg_ = c; }
  void setReference(const Vec3& g) { ref_ = g; }
  // Goi moi mau 100 Hz. speed_valid/kmh lay tu GPS dien thoai (qua BLE). Tra ve true dung 1 lan khi xac nhan nga.
  bool update(uint32_t t_ms, const Vec3& acc_g, const Vec3& gyro_dps, bool speed_valid = false, uint8_t speed_kmh = 0);
  void reset();
  FallState state() const { return st_; }
  float tiltDeg() const { return tilt_; }
  float peakG() const { return peak_; }
  bool upright() const { return tilt_ < cfg_.upright_deg; }
  bool recentImpact(uint32_t t) const { return have_impact_ && (t - t_impact_) <= cfg_.impact_window_ms; }
  const Vec3& gravity() const { return g_lp_; }
  uint32_t dwellLeftMs(uint32_t t) const;   // con bao lau nua thi xac nhan (de hien thi/giam sat)
  const FallConfig& config() const { return cfg_; }

 private:
  FallConfig cfg_;
  Vec3 ref_{0, 0, 1}, g_lp_{0, 0, 1};
  float gyro_lp_ = 0, tilt_ = 0, peak_ = 0, alpha_ = 0.06f, alpha_gyro_ = 0.06f;
  FallState st_ = FallState::Normal;
  uint32_t t_cand_ = 0, t_impact_ = 0, t_hi_ = 0;
  bool have_impact_ = false, init_ = false, hi_ = false, impact_path_ = false;
};

}  // namespace sm
