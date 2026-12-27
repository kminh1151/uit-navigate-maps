// Bo doc NMEA 0183 cho module GPS ATGM336H (chip AT6558, GPS + BeiDou + GLONASS) - node 2.
// Doc: RMC (vi tri, toc do Doppler, huong, gio UTC), GGA (chat luong fix, so ve tinh, HDOP), GSA (PDOP/HDOP).
// Chap nhan moi tien to talker: GP, GN, BD, GB, GL.
// Ham pcasCommand() tao lenh cau hinh rieng cua chip CASIC (PCAS) - kem checksum:
//   $PCAS01,5  -> 115200 baud      $PCAS02,100 -> 10 Hz        $PCAS04,3 -> GPS + BeiDou (tot nhat o Viet Nam)
//   $PCAS03,1,0,1,0,1,0,0,0,...   -> chi xuat GGA, GSA, RMC (bot tai UART o 10 Hz)
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sm {

struct GpsData {
  bool fix = false;          // RMC 'A' va GGA chat luong >= 1
  int32_t lat = 0, lon = 0;  // 1e-7 do
  float speed_ms = 0;        // toc do mat dat (Doppler) m/s
  float course = 0;          // do, 0 = Bac
  bool course_ok = false;
  float hdop = 99;
  uint8_t sats = 0, quality = 0;
  uint32_t utc_epoch = 0;    // tu RMC (ngay + gio)
  uint32_t seq = 0;          // tang moi khi co 1 chu ky moi (RMC hop le)
};

class NmeaParser {
 public:
  // tra ve true khi vua nhan xong 1 cau RMC (= 1 chu ky dinh vi)
  bool feed(char c);
  const GpsData& data() const { return d_; }
  uint32_t good() const { return good_; }
  uint32_t bad() const { return bad_; }
 private:
  bool sentence();
  char buf_[120]; size_t n_ = 0; bool in_ = false;
  GpsData d_; uint32_t good_ = 0, bad_ = 0;
};

// Tao cau lenh "$PCASxx,...*CS\r\n" tu than "PCAS02,100". Tra ve do dai.
size_t pcasCommand(const char* body, char* out, size_t cap);

// Khung lenh nhi phan UBX cho module u-blox (NEO-6M / NEO-M8N): B5 62 cls id len(2) payload ck_a ck_b. Tra ve do dai.
size_t ubxFrame(uint8_t cls, uint8_t id, const uint8_t* payload, uint16_t len, uint8_t* out, size_t cap);
// Cac lenh cau hinh u-blox dung o node 2 (khong luu vao module: moi lan khoi dong gui lai):
size_t ubxCfgPrt115200(uint8_t* out, size_t cap);          // UART1 115200 baud, vao UBX+NMEA, ra NMEA
size_t ubxCfgRate(uint16_t measMs, uint8_t* out, size_t cap); // chu ky dinh vi (NEO-6M toi da 5 Hz = 200 ms)
size_t ubxCfgMsgOff(uint8_t nmeaId, uint8_t* out, size_t cap); // tat 1 cau NMEA (0x01 GLL, 0x03 GSV, 0x05 VTG)
size_t ubxCfgNav5Automotive(uint8_t* out, size_t cap);     // mo hinh chuyen dong "o to/xe may" (loc vi tri hop ly hon)

}  // namespace sm
