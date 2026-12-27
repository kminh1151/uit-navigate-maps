#include "protocol.h"
#include <string.h>

namespace sm {

uint8_t crc8(const uint8_t* d, size_t n, uint8_t crc) {
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ CRC8_POLY) : (uint8_t)(crc << 1);
  }
  return crc;
}

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

void copyUtf8(char* dst, size_t cap, const uint8_t* src, size_t n) {
  if (cap == 0) return;
  size_t m = n < cap - 1 ? n : cap - 1;
  if (m < n) while (m > 0 && (src[m] & 0xC0) == 0x80) m--;   // khong cat giua ky tu co dau
  memcpy(dst, src, m);
  dst[m] = 0;
}

bool dispatchFrame(uint8_t type, const uint8_t* p, uint8_t len, FrameHandler& h) {
  if (h.onRaw(type, p, len)) return true;
  switch (type) {
    case F_TIME: if (len < 6) return false; h.onTime(rd32(p), (int16_t)rd16(p + 4)); return true;
    case F_DEST: {
      if (len < 11 || 11 + p[10] > len) return false;
      DestReq d; d.tid = p[0]; d.lat_e7 = (int32_t)rd32(p + 1); d.lon_e7 = (int32_t)rd32(p + 5); d.flags = p[9];
      if (!(d.flags & 1) && (d.lat_e7 < -900000000 || d.lat_e7 > 900000000 || d.lon_e7 < -1800000000 || d.lon_e7 > 1800000000)) return false;
      copyUtf8(d.name, sizeof(d.name), p + 11, p[10]); h.onDest(d); return true;
    }
    case F_TUN: if (len < 1) return false; h.onTun(p, len); return true;
    case F_MAP: {
      if (len < 2 || 2 + p[1] > len || p[1] > 6 || p[0] < 1 || p[0] > 5) return false;
      char r[8] = {0}; memcpy(r, p + 2, p[1]);
      for (int i = 0; r[i]; i++) if (!((r[i] >= 'a' && r[i] <= 'z') || (r[i] >= '0' && r[i] <= '9') || r[i] == '_' || r[i] == '-')) return false;
      h.onMapCmd(p[0], r); return true;
    }
    case F_LOC: {
      if (len < 10) return false;
      Location l; l.lat_e7 = (int32_t)rd32(p); l.lng_e7 = (int32_t)rd32(p + 4);
      l.speed_kmh = p[8]; l.acc_m = p[9]; l.valid = true; h.onLocation(l); return true;
    }
    case F_CONTACT: {
      if (len < 3) return false;
      uint8_t nl = p[1]; if (2 + nl + 1 > len) return false;
      uint8_t pl = p[2 + nl]; if (3 + nl + pl > len || p[0] >= 3) return false;
      Contact c; copyUtf8(c.name, sizeof(c.name), p + 2, nl); copyUtf8(c.phone, sizeof(c.phone), p + 3 + nl, pl);
      h.onContact(p[0], c); return true;
    }
    case F_PROFILE: {
      if (len < 3 || 3 + p[2] > len) return false;
      Profile pr; pr.title = p[0]; pr.blood = p[1] < 9 ? p[1] : 0; copyUtf8(pr.name, sizeof(pr.name), p + 3, p[2]);
      h.onProfile(pr); return true;
    }
    case F_SOS_ACK: if (len < 2) return false; h.onSosAck(p[0], p[1]); return true;
    case F_CMD: if (len < 1) return false; h.onCommand(p[0]); return true;
    case F_CFG: if (len < 2) return false; h.onConfig(p[0], p[1]); return true;
    case F_PING: if (len < 2) return false; h.onPing(rd16(p)); return true;
    case F_AUTH:
      if (len < TOKEN_LEN) return false;
      h.onAuth(p, len >= TOKEN_LEN + 4, len >= TOKEN_LEN + 4 ? rd32(p + TOKEN_LEN) : 0); return true;
    default: return false;
  }
}

void StreamParser::feed(const uint8_t* d, size_t n) {
  // Cua so byte tho: luon bat dau bang 0xA5. Khung sai CRC -> bo 1 byte dau roi quet lai (khong de quy, an toan stack).
  for (size_t i = 0; i < n; i++) {
    if (win_len_ == 0 && d[i] != FRAME_SYNC) continue;
    win_[win_len_++] = d[i];
    for (;;) {
      if (win_len_ < 3) break;
      uint8_t type = win_[1], len = win_[2];
      if (len > MAX_PAYLOAD) { shift(1); continue; }
      size_t need = (size_t)len + 4;
      if (win_len_ < need) break;
      uint8_t c = crc8(win_ + 1, len + 2);
      if (c == win_[need - 1]) {
        if (dispatchFrame(type, win_ + 3, len, h_)) good_++; else h_.onBadFrame(type);
        shift(need);
      } else {
        crc_err_++; h_.onBadFrame(type);
        shift(1);
      }
    }
  }
}

void StreamParser::shift(size_t k) {
  if (k > win_len_) k = win_len_;
  memmove(win_, win_ + k, win_len_ - k); win_len_ -= k;
  size_t s = 0; while (s < win_len_ && win_[s] != FRAME_SYNC) s++;   // bo rac toi sync ke tiep
  if (s) { memmove(win_, win_ + s, win_len_ - s); win_len_ -= s; }
}

size_t buildFrame(uint8_t* o, size_t cap, uint8_t type, const uint8_t* pl, uint8_t n) {
  if (n > MAX_PAYLOAD || cap < (size_t)n + 4) return 0;
  o[0] = FRAME_SYNC; o[1] = type; o[2] = n;
  if (n) memcpy(o + 3, pl, n);
  o[3 + n] = crc8(o + 1, n + 2);
  return n + 4;
}
size_t buildStatus(uint8_t* o, size_t cap, uint8_t s, uint8_t cd, uint8_t tilt, int8_t temp, uint8_t flags, uint8_t vin) {
  uint8_t p[6] = {s, cd, tilt, (uint8_t)temp, flags, vin}; return buildFrame(o, cap, F_STATUS, p, 6);
}
size_t buildEvent(uint8_t* o, size_t cap, uint8_t e, uint8_t seq) { uint8_t p[2] = {e, seq}; return buildFrame(o, cap, F_EVENT, p, 2); }
size_t buildSosReq(uint8_t* o, size_t cap, uint8_t seq, uint8_t r) { uint8_t p[2] = {seq, r}; return buildFrame(o, cap, F_SOS_REQ, p, 2); }
size_t buildPong(uint8_t* o, size_t cap, uint16_t seq) { uint8_t p[2] = {(uint8_t)seq, (uint8_t)(seq >> 8)}; return buildFrame(o, cap, F_PONG, p, 2); }
size_t buildAuthResult(uint8_t* o, size_t cap, uint8_t r) { return buildFrame(o, cap, F_AUTH_RESULT, &r, 1); }
size_t buildBike(uint8_t* o, size_t cap, int32_t lat, int32_t lon, uint8_t kmh, uint8_t sats, uint8_t fixq) {
  uint8_t p[11]; for (int i = 0; i < 4; i++) { p[i] = ((uint32_t)lat >> (8 * i)) & 0xFF; p[4 + i] = ((uint32_t)lon >> (8 * i)) & 0xFF; }
  p[8] = kmh; p[9] = sats; p[10] = fixq; return buildFrame(o, cap, F_BIKE, p, 11);
}
size_t buildRaw8(uint8_t* o, size_t cap, uint8_t type, const uint8_t* p8) { return buildFrame(o, cap, type, p8, 8); }
size_t buildWifi(uint8_t* o, size_t cap, bool on, const char* ssid, const char* pass) {
  uint8_t p[64]; size_t a = strnlen(ssid, 24), b = strnlen(pass, 24), k = 0;
  p[k++] = on; p[k++] = (uint8_t)a; memcpy(p + k, ssid, a); k += a; p[k++] = (uint8_t)b; memcpy(p + k, pass, b); k += b;
  return buildFrame(o, cap, F_WIFI, p, (uint8_t)k);
}
size_t buildTunUp(uint8_t* o, size_t cap, const uint8_t* p, uint8_t n) { return buildFrame(o, cap, F_TUN_UP, p, n); }
size_t buildDestAck(uint8_t* o, size_t cap, uint8_t tid, uint8_t r) { uint8_t p[2] = {tid, r}; return buildFrame(o, cap, F_DEST_ACK, p, 2); }

}  // namespace sm
