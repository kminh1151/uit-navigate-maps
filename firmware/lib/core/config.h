// =============================================================
//  Man hinh dan duong thong minh cho xe may - ban v6 - cau hinh chung cho 2 node (firmware + gia lap)
//   Node 1 - cam bien (ESP32-C3 SuperMini, duoi yen): GY-521 (MPU6050), BLE toi dien thoai, logic nga + SOS,
//            coi du phong, TWAI + SN65HVD230 (CAN).
//   Node 2 - man hinh (ESP32-S3 N16R8, tren tay lai): man 4" ST7796S cam ung XPT2046 + khe the nho, GPS ATGM336H,
//            ban do + dan duong OFFLINE, coi chinh, quang tro, TWAI + SN65HVD230 (CAN).
//   2 node noi bang CAN 500 kbit/s (cap 3 loi: CANH, CANL, GND). Moi node lay 12 V sau khoa qua MP1584 rieng.
//  Gan chan cu the: firmware/nodeX/src/pins.h
// =============================================================
#pragma once
#include <stdint.h>

namespace cfg {
constexpr uint32_t IMU_HZ              = 100;    // tan so lay mau MPU6050 (node 1)
constexpr uint32_t SOS_COUNTDOWN_S     = 30;     // yeu cau de bai
constexpr uint32_t MANUAL_SOS_HOLD_MS  = 3000;   // giu nut SOS (cam ung) 3 s = SOS chu dong / bao an toan
constexpr uint32_t MANUAL_SOS_COUNT_S  = 5;
constexpr uint32_t SOS_RETRY_MS        = 3000;   // gui lai yeu cau SOS toi dien thoai den khi co ACK
constexpr uint32_t LTE_FALLBACK_MS     = 20000;  // (mo rong) khong co ACK sau 20 s -> SMS qua 4G neu co module
constexpr uint8_t  AUTO_CANCEL_KMH     = 10;     // xe dung thang + chay >= 10 km/h lien tuc 3 s -> tu huy
constexpr uint32_t AUTO_CANCEL_MS      = 3000;
// Bao ve man LCD (tam TFT lam viec toi ~ 70 do C)
constexpr float    OVERHEAT_DIM_C      = 60.0f;
constexpr float    OVERHEAT_OFF_C      = 70.0f;
constexpr float    VIN_LOST_V          = 9.0f;
constexpr int      MAX_CONTACTS        = 3;

// ---- Phat hien nga (nghieng qua 70 % cua 90 do = 63 do, keo dai > 10 s) ----
constexpr float    FALL_TILT_PCT       = 70.0f;
constexpr float    FALL_TILT_DEG       = FALL_TILT_PCT * 0.9f;     // = 63 do
constexpr uint32_t FALL_DWELL_MS       = 10000;
constexpr float    FALL_TILT_IMPACT_DEG = 50.0f;                   // co va dap >= 3.5 g va xe da dung -> 50 do
constexpr uint8_t  RIDING_KMH          = 15;                       // GPS bao >= 15 km/h -> dang chay, khong the la nga
constexpr uint8_t  STOPPED_KMH         = 5;

// ---- CAN giua 2 node ----
constexpr uint32_t CAN_BITRATE         = 500000;

// ---- BLE dien thoai (node 1, NimBLE; service FFE0 / characteristic FFE1 giong HC-08 cu) ----
constexpr uint32_t BLE_AUTH_TIMEOUT_MS = 30000;

// ---- Giao dien node 2 ----
constexpr uint8_t  THEME_DAY_ON        = 60;     // anh sang moi truong (0..100) >= 60 -> giao dien NGAY
constexpr uint8_t  THEME_NIGHT_ON      = 35;     // <= 35 -> giao dien DEM; o giua giu nguyen (tre)
constexpr uint32_t THEME_DWELL_MS      = 1500;   // phai vuot nguong lien tuc 1,5 s moi doi giao dien ngay/dem
}
