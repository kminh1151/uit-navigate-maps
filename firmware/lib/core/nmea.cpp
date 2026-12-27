#include "nmea.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

namespace sm {

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

bool NmeaParser::feed(char c) {
  if (c == '$') { in_ = true; n_ = 0; return false; }
  if (!in_) return false;
  if (c == '\r' || c == '\n') { in_ = false; buf_[n_] = 0; return n_ > 6 && sentence(); }
  if (n_ >= sizeof(buf_) - 1) { in_ = false; bad_++; return false; }
  buf_[n_++] = c;
  return false;
}

// "ddmm.mmmmm" -> 1e-7 do (khong dung float de giu do chinh xac 1 cm)
static bool parseCoord(const char* s, int degDigits, char hemi, int32_t& out) {
  if (!s[0]) return false;
  int deg = 0; for (int i = 0; i < degDigits; i++) { if (s[i] < '0' || s[i] > '9') return false; deg = deg * 10 + (s[i] - '0'); }
  const char* m = s + degDigits; int mi = 0; int64_t frac = 0, scale = 1;
  while (*m >= '0' && *m <= '9') { mi = mi * 10 + (*m - '0'); m++; }
  if (*m == '.') { m++; while (*m >= '0' && *m <= '9' && scale < 10000000) { frac = frac * 10 + (*m - '0'); scale *= 10; m++; } }
  if (mi >= 60) return false;
  int64_t minE7 = (int64_t)mi * 10000000 + frac * 10000000 / scale;   // phut x 1e7
  int64_t v = (int64_t)deg * 10000000 + minE7 / 60;
  if (hemi == 'S' || hemi == 'W') v = -v;
  out = (int32_t)v; return true;
}

static uint32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2; const int era = y / 400; const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (uint32_t)(era * 146097 + (int)doe - 719468);
}

bool NmeaParser::sentence() {
  // kiem checksum
  char* star = strrchr(buf_, '*');
  if (!star || hexv(star[1]) < 0 || hexv(star[2]) < 0) { bad_++; return false; }
  uint8_t cs = 0; for (char* p = buf_; p < star; p++) cs ^= (uint8_t)*p;
  if (cs != (uint8_t)(hexv(star[1]) * 16 + hexv(star[2]))) { bad_++; return false; }
  *star = 0;
  // tach truong (giu truong rong)
  const char* f[24]; int nf = 0; f[nf++] = buf_;
  for (char* p = buf_; *p && nf < 24; p++) if (*p == ',') { *p = 0; f[nf++] = p + 1; }
  if (strlen(f[0]) != 5) { bad_++; return false; }
  const char* type = f[0] + 2;
  good_++;
  if (!strcmp(type, "RMC") && nf >= 10) {
    bool act = f[2][0] == 'A';
    // mode indicator NMEA 2.3+ (truong 12): N = khong hop le, E = uoc tinh (dead reckoning) -> coi nhu mat fix
    if (nf >= 13 && (f[12][0] == 'N' || f[12][0] == 'E')) act = false;
    int32_t la, lo;
    if (act && parseCoord(f[3], 2, f[4][0], la) && parseCoord(f[5], 3, f[6][0], lo)) { d_.lat = la; d_.lon = lo; }
    else act = false;
    d_.speed_ms = f[7][0] ? (float)atof(f[7]) * 0.514444f : 0;
    d_.course_ok = f[8][0] != 0; if (d_.course_ok) d_.course = (float)atof(f[8]);
    if (strlen(f[1]) >= 6 && strlen(f[9]) == 6) {
      int hh = (f[1][0] - '0') * 10 + f[1][1] - '0', mm = (f[1][2] - '0') * 10 + f[1][3] - '0', ss = (f[1][4] - '0') * 10 + f[1][5] - '0';
      int dd = (f[9][0] - '0') * 10 + f[9][1] - '0', mo = (f[9][2] - '0') * 10 + f[9][3] - '0', yy = (f[9][4] - '0') * 10 + f[9][5] - '0';
      if (mo >= 1 && mo <= 12 && dd >= 1 && dd <= 31 && hh < 24 && mm < 60 && ss < 61 && yy >= 20)
        d_.utc_epoch = daysFromCivil(2000 + yy, (unsigned)mo, (unsigned)dd) * 86400u + (uint32_t)(hh * 3600 + mm * 60 + ss);
    }
    d_.fix = act && d_.quality >= 1;
    if (act && d_.quality == 0) d_.fix = true;   // chua nhan GGA (module chi xuat RMC) -> tin RMC
    d_.seq++;
    return true;
  }
  if (!strcmp(type, "GGA") && nf >= 9) {
    d_.quality = (uint8_t)atoi(f[6]);
    d_.sats = (uint8_t)atoi(f[7]);
    if (f[8][0]) d_.hdop = (float)atof(f[8]);
    if (d_.quality == 0) d_.fix = false;
    return false;
  }
  if (!strcmp(type, "GSA") && nf >= 17) {
    if (f[16][0]) d_.hdop = (float)atof(f[16]);
    if (f[2][0] == '1') d_.fix = false;   // 1 = khong co fix
    return false;
  }
  return false;
}

size_t ubxFrame(uint8_t cls, uint8_t id, const uint8_t* payload, uint16_t len, uint8_t* out, size_t cap) {
  if ((size_t)len + 8 > cap) return 0;
  out[0] = 0xB5; out[1] = 0x62; out[2] = cls; out[3] = id; out[4] = (uint8_t)(len & 0xFF); out[5] = (uint8_t)(len >> 8);
  for (uint16_t i = 0; i < len; i++) out[6 + i] = payload[i];
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < 6u + len; i++) { a += out[i]; b += a; }
  out[6 + len] = a; out[7 + len] = b;
  return 8u + len;
}
size_t ubxCfgPrt115200(uint8_t* out, size_t cap) {
  const uint32_t baud = 115200;
  uint8_t p[20] = {1, 0, 0, 0, 0xD0, 0x08, 0, 0,                 // port 1 (UART1), mode 8N1
                   (uint8_t)baud, (uint8_t)(baud >> 8), (uint8_t)(baud >> 16), (uint8_t)(baud >> 24),
                   0x03, 0x00, 0x02, 0x00, 0, 0, 0, 0};           // vao: UBX+NMEA, ra: NMEA
  return ubxFrame(0x06, 0x00, p, sizeof p, out, cap);
}
size_t ubxCfgRate(uint16_t measMs, uint8_t* out, size_t cap) {
  uint8_t p[6] = {(uint8_t)measMs, (uint8_t)(measMs >> 8), 1, 0, 1, 0};   // navRate 1, timeRef GPS
  return ubxFrame(0x06, 0x08, p, sizeof p, out, cap);
}
size_t ubxCfgMsgOff(uint8_t nmeaId, uint8_t* out, size_t cap) {
  uint8_t p[3] = {0xF0, nmeaId, 0};
  return ubxFrame(0x06, 0x01, p, sizeof p, out, cap);
}
size_t ubxCfgNav5Automotive(uint8_t* out, size_t cap) {
  uint8_t p[36] = {0}; p[0] = 0x01; p[2] = 4;   // mask: chi doi dynModel; 4 = automotive
  return ubxFrame(0x06, 0x24, p, sizeof p, out, cap);
}

size_t pcasCommand(const char* body, char* out, size_t cap) {
  uint8_t cs = 0; for (const char* p = body; *p; p++) cs ^= (uint8_t)*p;
  int n = snprintf(out, cap, "$%s*%02X\r\n", body, cs);
  return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

}  // namespace sm
