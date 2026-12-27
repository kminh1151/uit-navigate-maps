// Giao thuc dien thoai <-> node 1 qua module BLE HC-08 #1 (UART trong suot, service 0xFFE0, characteristic 0xFFE1).
// BLE cua HC-08 chi gui toi da 20 byte/goi va khong co ma hoa/ghep doi -> giao thuc tu lo:
//   * Khung tren luong byte: [0xA5][type][len][payload len byte][crc8]   (CRC-8 da thuc 0x07 tren type,len,payload)
//   * Bo nhan tu dong bo lai khi mat byte / sai CRC (tim 0xA5 tiep theo).
//   * Xac thuc: lan dau app gui token 16 byte + ma 6 so dang hien tren guong; sau do chi can token.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sm {

#define SM_BLE_SERVICE_UUID16 0xFFE0
#define SM_BLE_CHAR_UUID16    0xFFE1
constexpr uint8_t FRAME_SYNC = 0xA5;
constexpr uint8_t CRC8_POLY = 0x07;
constexpr uint8_t MAX_PAYLOAD = 110;  // DEST: 12 + ten toi da 96 byte
constexpr uint8_t TOKEN_LEN = 16;

enum : uint8_t {
  // app -> node 1
  F_TIME = 0x01,      // u32 epoch_utc, i16 tz_minutes
  // 0x02 / 0x03 (F_NAV, F_NAV_END cua v5 - app gui chi duong Google Maps) DA BO o v6: node 2 tu dan duong offline
  F_LOC = 0x04,       // i32 lat_e7, i32 lng_e7, u8 speed_kmh, u8 acc_m  (GPS dien thoai - chi de du phong khi GPS xe chua co)
  F_CONTACT = 0x05,   // u8 idx, u8 n, name[n], u8 m, phone[m]
  F_PROFILE = 0x06,   // u8 title(0=Anh,1=Chi), u8 blood(0..8), u8 n, name[n]
  F_SOS_ACK = 0x07,   // u8 seq, u8 status (0=da gui SMS,1=loi SMS,2=da goi dien)
  F_CMD = 0x08,       // u8 cmd
  F_CFG = 0x09,       // u8 countdown_s, u8 sensitivity(0..2)
  F_PING = 0x0A,      // u16 seq
  F_AUTH = 0x0B,      // token[16], (tuy chon) u32 ma 6 so
  F_DEST = 0x0C,      // u8 tid, i32 lat_e7, i32 lon_e7, u8 flags(bit0 = huy dan duong), u8 n, ten[n]  -> CAN 0x300 -> node 2
  F_TUN = 0x0E,       // tuyen duong do app tinh: goi trong suot (<= 110 byte) -> CAN 0x320 -> node 2 (xem node2_app: T_*)
  F_MAP = 0x0D,       // u8 cmd (MAPCMD_*), u8 n, ma vung[n]                                       -> CAN 0x310 -> node 2
  // node 1 -> app
  F_STATUS = 0x81,    // u8 sos_state, u8 countdown, u8 tilt_deg, i8 temp_c, u8 flags, u8 vin_dV
  F_EVENT = 0x82,     // u8 evt, u8 seq
  F_SOS_REQ = 0x83,   // u8 seq, u8 reason (0=nga xe, 1=SOS chu dong)
  F_BIKE = 0x84,      // i32 lat_e7, i32 lon_e7, u8 speed_kmh, u8 sats, u8 fixq (0 = chua co)   (GPS cua xe, tu node 2)
  F_NAVSTAT = 0x85,   // 8 byte giong khung CAN NAV_STAT
  F_MAPSTAT = 0x86,   // 8 byte giong khung CAN MAP_STAT
  F_DEST_ACK = 0x87,  // u8 tid, u8 ket qua (0 = da nhan, 1 = ngoai ban do, 2 = khong co ban do, 3 = khong tim duoc duong, 4 = man hinh mat ket noi)
  F_WIFI = 0x88,      // u8 on, u8 n, ssid[n], u8 m, mat khau[m]  (chi gui khi app da xac thuc)
  F_MAPITEM = 0x89,   // 8 byte giong khung CAN MAP_ITEM: idx, tong so, ma vung[6]
  F_PONG = 0x8A,      // u16 seq
  F_AUTH_RESULT = 0x8B,  // u8 ket qua (AUTH_*)
  F_TUN_UP = 0x8C,    // goi trong suot tu node 2 (CAN 0x321): xac nhan tuyen, xin tinh lai duong
};

enum class Maneuver : uint8_t {
  None = 0, Straight, Left, Right, SlightLeft, SlightRight, SharpLeft, SharpRight,
  UTurn, Roundabout, Arrive, KeepLeft, KeepRight
};

enum : uint8_t { CMD_CANCEL = 1, CMD_TEST_FALL = 2, CMD_SAFE = 3, CMD_CALIBRATE = 4, CMD_MANUAL_SOS = 5, CMD_UNPAIR = 6 };
enum : uint8_t { EVT_FALL = 1, EVT_CANCELLED = 2, EVT_AUTO_CANCELLED = 3, EVT_SAFE = 4, EVT_SOS_SENT_LTE = 5 };
enum : uint8_t { FLAG_LINK = 1, FLAG_POWER_LOST = 2, FLAG_OVERHEAT = 4, FLAG_LTE = 8, FLAG_NAV = 16, FLAG_DISP_OK = 32 };
enum : uint8_t { AUTH_OK = 0, AUTH_NEED_CODE = 1, AUTH_BAD_CODE = 2 };

struct DestReq { uint8_t tid = 0; int32_t lat_e7 = 0, lon_e7 = 0; uint8_t flags = 0; char name[96] = {0}; };
struct Contact { char name[32] = {0}; char phone[16] = {0}; };
struct Profile { uint8_t title = 0, blood = 0; char name[32] = {0}; };
struct Location { int32_t lat_e7 = 0, lng_e7 = 0; uint8_t speed_kmh = 0, acc_m = 0; bool valid = false; };

uint8_t crc8(const uint8_t* d, size_t n, uint8_t crc = 0);

class FrameHandler {
 public:
  virtual ~FrameHandler() {}
  virtual void onTime(uint32_t epoch, int16_t tz) {}
  virtual void onDest(const DestReq& d) {}
  virtual void onMapCmd(uint8_t cmd, const char* region) {}
  virtual void onTun(const uint8_t* p, uint8_t len) {}
  virtual void onLocation(const Location& l) {}
  virtual void onContact(uint8_t idx, const Contact& c) {}
  virtual void onProfile(const Profile& p) {}
  virtual void onSosAck(uint8_t seq, uint8_t status) {}
  virtual void onCommand(uint8_t cmd) {}
  virtual void onConfig(uint8_t countdown_s, uint8_t sens) {}
  virtual void onPing(uint16_t seq) {}
  virtual void onAuth(const uint8_t* token, bool has_code, uint32_t code) {}
  virtual void onBadFrame(uint8_t type) {}
  virtual bool onRaw(uint8_t type, const uint8_t* p, uint8_t len) { return false; }   // phia dien thoai / gia lap
};

// Giai ma 1 khung da tach (type + payload). Tra ve true neu hop le.
bool dispatchFrame(uint8_t type, const uint8_t* p, uint8_t len, FrameHandler& h);

// Bo nhan luong byte UART (chiu duoc goi BLE 20 byte cat ngang khung, nhieu, mat byte)
class StreamParser {
 public:
  explicit StreamParser(FrameHandler& h) : h_(h) {}
  void feed(const uint8_t* d, size_t n);
  void reset() { win_len_ = 0; }
  uint32_t good() const { return good_; }
  uint32_t crcErrors() const { return crc_err_; }
 private:
  void shift(size_t k);
  FrameHandler& h_;
  uint8_t win_[MAX_PAYLOAD + 4];
  size_t win_len_ = 0;
  uint32_t good_ = 0, crc_err_ = 0;
};

// Dong goi khung day du (sync + crc). Tra ve so byte (0 neu bo dem nho / payload qua dai).
size_t buildFrame(uint8_t* out, size_t cap, uint8_t type, const uint8_t* payload, uint8_t n);
size_t buildStatus(uint8_t* out, size_t cap, uint8_t sos_state, uint8_t countdown, uint8_t tilt, int8_t temp, uint8_t flags, uint8_t vin_dv);
size_t buildEvent(uint8_t* out, size_t cap, uint8_t evt, uint8_t seq);
size_t buildSosReq(uint8_t* out, size_t cap, uint8_t seq, uint8_t reason);
size_t buildPong(uint8_t* out, size_t cap, uint16_t seq);
size_t buildAuthResult(uint8_t* out, size_t cap, uint8_t result);
size_t buildBike(uint8_t* out, size_t cap, int32_t lat, int32_t lon, uint8_t kmh, uint8_t sats, uint8_t fixq);
size_t buildRaw8(uint8_t* out, size_t cap, uint8_t type, const uint8_t* p8);   // F_NAVSTAT / F_MAPSTAT
size_t buildWifi(uint8_t* out, size_t cap, bool on, const char* ssid, const char* pass);
size_t buildDestAck(uint8_t* out, size_t cap, uint8_t tid, uint8_t result);
size_t buildTunUp(uint8_t* out, size_t cap, const uint8_t* p, uint8_t n);

void copyUtf8(char* dst, size_t cap, const uint8_t* src, size_t n);

}  // namespace sm
