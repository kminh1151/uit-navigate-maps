// Giao thuc CAN giua node 1 (ESP32-C3, duoi yen) va node 2 (ESP32-S3, man hinh tay lai) - ban v6.
//
// Lop vat ly: CAN 2.0A (ID 11 bit), 500 kbit/s, 2 module SN65HVD230 (3,3 V), cap 3 loi xoan CANH/CANL + GND,
// dien tro 120 ohm o MOI dau (da co san tren module). Bo dieu khien CAN la TWAI co san trong ESP32-C3/S3.
// Phan cung CAN tu gui lai khung khi loi / mat ACK, tu kiem CRC-15 -> lop nay chi lo: noi dung, chu ky, tuoi du lieu.
//
// Quy tac thiet ke:
//  * ID nho = uu tien cao: SOS (0x08x) thang tranh chap truoc IMU/GPS/chi duong.
//  * Moi trang thai duoc gui lai DINH KY (khong can hoi lai). Mat cap / rut ra cam lai -> dong bo trong <= 1 s.
//  * Moi khung co byte dem (seq) -> ben nhan phat hien khung cu/lap; nut SOS dung "muc + giu song" (150 ms):
//    qua 600 ms khong nghe -> coi nhu da nha (khong bao gio "ket nut" khi dut day).
//  * Heartbeat moi node 5 Hz mang ma so 32 bit cua node 1 -> node 2 chi tin dung node 1 da ghep cap.
//  * Du lieu dai (ten diem den, ten nguoi than) di bang khung nhieu manh kieu ISO-TP rut gon (toi da 16 x 7 byte).
//
// Tai bus (tinh trong docs/KIEN_TRUC_V6.md): ~ 70 khung/s luc thuong, ~ 8 000 bit/s = 1,6 % cua 500 kbit/s.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sm {

struct CanFrame { uint16_t id = 0; uint8_t len = 0; uint8_t d[8] = {0}; };

namespace canid {
//                        ID      huong    chu ky                 noi dung
constexpr uint16_t SOS_STATE = 0x080; // N1->N2  4 Hz + khi doi   state, secs_left, reason, cancel, sent_hh, sent_mm, flags, seq
constexpr uint16_t SOS_CMD   = 0x081; // N2->N1  khi doi + 150 ms khi giu   level(nut SOS), cmd, seq
constexpr uint16_t IMU       = 0x100; // N1->N2  25 Hz            toc do doi huong (0,01 do/s, duong = re phai) i16, seq -> chay mu trong ham
constexpr uint16_t HB1       = 0x0F0; // N1      5 Hz             id u32, uptime_s u16, flags, fw
constexpr uint16_t HB2       = 0x0F1; // N2      5 Hz             bound_id u32, nav_state, map_ok, sats, fw
constexpr uint16_t SENSOR    = 0x110; // N1->N2  5 Hz             tilt, temp, vin_dV, fall_state, flags, pair_mode
constexpr uint16_t PAIR      = 0x111; // N1->N2  1 Hz             mode, code u32 (ma 6 so ghep dien thoai)
constexpr uint16_t TIME      = 0x112; // N1->N2  1 Hz             epoch_utc u32, tz_min i16, valid
constexpr uint16_t GPS_POS   = 0x200; // N2->N1  5 Hz             lat_e7 i32, lon_e7 i32
constexpr uint16_t GPS_MOT   = 0x201; // N2->N1  5 Hz             speed_cms u16, course_cdeg u16, hacc_dm u16, sats, fixq
constexpr uint16_t NAV_STAT  = 0x202; // N2->N1  1 Hz + khi doi   state, man, dist_m u16, remain_100m u16, eta_min u16
constexpr uint16_t DEST      = 0x300; // N1->N2  khi app gui      nhieu manh: lat i32, lon i32, flags, ten (UTF-8)
constexpr uint16_t DEST_ACK  = 0x301; // N2->N1  khi nhan xong    tid, ket qua
constexpr uint16_t CONTACT   = 0x302; // N1->N2  khi doi + 10 s   nhieu manh: ten nguoi than 1 + sdt (hien tren man SOS)
constexpr uint16_t MAP_CMD   = 0x310; // N1->N2  khi app gui      cmd, arg...
constexpr uint16_t WIFI_CRED = 0x312; // N2->N1  khi bat Wi-Fi + 5 s  ssid_suffix u16, mat khau 10 so (BCD 5 byte), on
constexpr uint16_t MAP_ITEM  = 0x313; // N2->N1  khi doi + vong 2 s   idx, tong so, ma vung[6] (danh sach ban do tren the)
constexpr uint16_t TUN_DN    = 0x320; // N1->N2  app gui          nhieu manh: goi trong suot (tuyen do dien thoai tinh)
constexpr uint16_t TUN_UP    = 0x321; // N2->N1  khi can          nhieu manh: goi trong suot (xac nhan / xin tinh lai)
constexpr uint16_t MAP_STAT  = 0x311; // N2->N1  2 s              wifi_on, n_maps, active_idx, free_mb u16, used_mb u16, busy
}

// --- SOS ---
enum : uint8_t { SOSCMD_NONE = 0, SOSCMD_CANCEL = 1, SOSCMD_SAFE = 2, SOSCMD_ZERO = 3 };   // ZERO: dat tu the hien tai cua hop node 1 lam 0 do
struct CanSos { uint8_t state = 0, secs_left = 0, reason = 0, cancel = 0, sent_hh = 0, sent_mm = 0, flags = 0, seq = 0; };
struct CanSosCmd { bool level = false; uint8_t cmd = 0, seq = 0; };
// --- heartbeat ---
struct CanHb1 { uint32_t id = 0; uint16_t uptime_s = 0; uint8_t flags = 0, fw = 6; };      // flags: bit0 app noi, bit1 app xac thuc
struct CanHb2 { uint32_t bound_id = 0; uint8_t nav_state = 0, map_ok = 0, sats = 0, fw = 6; };
struct CanSensor { uint8_t tilt = 0; int8_t temp = 0; uint8_t vin_dv = 0, fall_state = 0, flags = 0; };
struct CanPair { uint8_t mode = 0; uint32_t code = 0; };
struct CanTime { uint32_t epoch_utc = 0; int16_t tz_min = 420; bool valid = false; };
struct CanGps { int32_t lat = 0, lon = 0; uint16_t speed_cms = 0, course_cdeg = 0, hacc_dm = 0; uint8_t sats = 0, fixq = 0; };
struct CanNavStat { uint8_t state = 0, man = 0; uint16_t dist_m = 0, remain_100m = 0, eta_min = 0; };
struct CanMapStat { uint8_t wifi_on = 0, n_maps = 0, active = 0xFF, busy = 0; uint16_t free_mb = 0, used_mb = 0; };
enum : uint8_t { MAPCMD_WIFI_ON = 1, MAPCMD_WIFI_OFF = 2, MAPCMD_DELETE = 3, MAPCMD_ACTIVATE = 4, MAPCMD_REQ_LIST = 5 };

CanFrame packSos(const CanSos& s);         bool unpackSos(const CanFrame& f, CanSos& s);
CanFrame packSosCmd(const CanSosCmd& s);   bool unpackSosCmd(const CanFrame& f, CanSosCmd& s);
CanFrame packImu(int16_t yaw_cdps, uint8_t seq);  bool unpackImu(const CanFrame& f, int16_t& yaw_cdps);
CanFrame packHb1(const CanHb1& h);         bool unpackHb1(const CanFrame& f, CanHb1& h);
CanFrame packHb2(const CanHb2& h);         bool unpackHb2(const CanFrame& f, CanHb2& h);
CanFrame packSensor(const CanSensor& s);   bool unpackSensor(const CanFrame& f, CanSensor& s);
CanFrame packPair(const CanPair& p);       bool unpackPair(const CanFrame& f, CanPair& p);
CanFrame packTime(const CanTime& t);       bool unpackTime(const CanFrame& f, CanTime& t);
void packGps(const CanGps& g, CanFrame& pos, CanFrame& mot);
bool unpackGpsPos(const CanFrame& f, CanGps& g);
bool unpackGpsMot(const CanFrame& f, CanGps& g);
CanFrame packNavStat(const CanNavStat& n); bool unpackNavStat(const CanFrame& f, CanNavStat& n);
CanFrame packMapStat(const CanMapStat& m); bool unpackMapStat(const CanFrame& f, CanMapStat& m);
struct CanWifi { uint16_t suffix = 0; char pass[11] = ""; bool on = false; };
CanFrame packWifi(const CanWifi& w);       bool unpackWifi(const CanFrame& f, CanWifi& w);
CanFrame packMapCmd(uint8_t cmd, const char* arg);   // arg: ma vung (toi da 6 ky tu), vd "hcm"
bool unpackMapCmd(const CanFrame& f, uint8_t& cmd, char* arg, size_t cap);

// --- khung nhieu manh (ISO-TP rut gon) ---
// manh dau: d0 = 0x10 | (tong so manh - 1) [toi da 16], d1 = ma giao dich (tid), d2 = tong so byte, d3..7 = 5 byte du lieu
// manh sau: d0 = 0x20 | so thu tu (1..15), d1..7 = 7 byte du lieu
// Ben nhan chi ghep khi du tat ca manh cung tid theo dung thu tu; manh lac / thieu -> bo ca giao dich (ben gui tu gui lai).
constexpr size_t MF_MAX = 5 + 15 * 7;   // 110 byte
size_t mfSplit(uint16_t id, uint8_t tid, const uint8_t* data, size_t n, CanFrame* out, size_t cap);
class MfRx {
 public:
  // tra ve true khi vua ghep xong 1 goi (data()/size()/tid())
  bool feed(const CanFrame& f, uint32_t now_ms);
  const uint8_t* data() const { return buf_; }
  size_t size() const { return n_; }
  uint8_t tid() const { return tid_; }
 private:
  uint8_t buf_[MF_MAX] = {0}; size_t n_ = 0, want_ = 0; uint8_t tid_ = 0, next_ = 0, total_ = 0; bool active_ = false; uint32_t t_ = 0;
};

// Diem den: lat/lon (1e-7 do) + ten hien thi
struct DestMsg { int32_t lat = 0, lon = 0; uint8_t flags = 0; char name[96] = {0}; };   // flags bit0 = huy dan duong
size_t encodeDest(const DestMsg& d, uint8_t* out, size_t cap);
bool decodeDest(const uint8_t* p, size_t n, DestMsg& d);
struct ContactMsg { char name[32] = {0}; char phone[16] = {0}; char owner[32] = {0}; uint8_t blood = 0; };
size_t encodeContact(const ContactMsg& c, uint8_t* out, size_t cap);
bool decodeContact(const uint8_t* p, size_t n, ContactMsg& c);

}  // namespace sm
