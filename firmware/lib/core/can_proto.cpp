#include "can_proto.h"
#include <string.h>

namespace sm {

static void w16(uint8_t* p, uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
static void w32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (v >> (8 * i)) & 0xFF; }
static uint16_t r16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t r32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static CanFrame mk(uint16_t id, uint8_t len) { CanFrame f; f.id = id; f.len = len; return f; }

CanFrame packSos(const CanSos& s) {
  CanFrame f = mk(canid::SOS_STATE, 8);
  uint8_t v[8] = {s.state, s.secs_left, s.reason, s.cancel, s.sent_hh, s.sent_mm, s.flags, s.seq};
  memcpy(f.d, v, 8); return f;
}
bool unpackSos(const CanFrame& f, CanSos& s) {
  if (f.id != canid::SOS_STATE || f.len < 8 || f.d[0] > 4) return false;
  s.state = f.d[0]; s.secs_left = f.d[1]; s.reason = f.d[2]; s.cancel = f.d[3]; s.sent_hh = f.d[4]; s.sent_mm = f.d[5];
  s.flags = f.d[6]; s.seq = f.d[7]; return true;
}
CanFrame packSosCmd(const CanSosCmd& s) { CanFrame f = mk(canid::SOS_CMD, 3); f.d[0] = s.level; f.d[1] = s.cmd; f.d[2] = s.seq; return f; }
bool unpackSosCmd(const CanFrame& f, CanSosCmd& s) {
  if (f.id != canid::SOS_CMD || f.len < 3 || f.d[0] > 1 || f.d[1] > 3) return false;
  s.level = f.d[0]; s.cmd = f.d[1]; s.seq = f.d[2]; return true;
}
CanFrame packImu(int16_t y, uint8_t seq) { CanFrame f = mk(canid::IMU, 3); w16(f.d, (uint16_t)y); f.d[2] = seq; return f; }
bool unpackImu(const CanFrame& f, int16_t& y) { if (f.id != canid::IMU || f.len < 3) return false; y = (int16_t)r16(f.d); return y > -30000 && y < 30000; }
CanFrame packHb1(const CanHb1& h) { CanFrame f = mk(canid::HB1, 8); w32(f.d, h.id); w16(f.d + 4, h.uptime_s); f.d[6] = h.flags; f.d[7] = h.fw; return f; }
bool unpackHb1(const CanFrame& f, CanHb1& h) {
  if (f.id != canid::HB1 || f.len < 8) return false;
  h.id = r32(f.d); h.uptime_s = r16(f.d + 4); h.flags = f.d[6]; h.fw = f.d[7]; return true;
}
CanFrame packHb2(const CanHb2& h) {
  CanFrame f = mk(canid::HB2, 8); w32(f.d, h.bound_id); f.d[4] = h.nav_state; f.d[5] = h.map_ok; f.d[6] = h.sats; f.d[7] = h.fw; return f;
}
bool unpackHb2(const CanFrame& f, CanHb2& h) {
  if (f.id != canid::HB2 || f.len < 8) return false;
  h.bound_id = r32(f.d); h.nav_state = f.d[4]; h.map_ok = f.d[5]; h.sats = f.d[6]; h.fw = f.d[7]; return true;
}
CanFrame packSensor(const CanSensor& s) {
  CanFrame f = mk(canid::SENSOR, 5); f.d[0] = s.tilt; f.d[1] = (uint8_t)s.temp; f.d[2] = s.vin_dv; f.d[3] = s.fall_state; f.d[4] = s.flags; return f;
}
bool unpackSensor(const CanFrame& f, CanSensor& s) {
  if (f.id != canid::SENSOR || f.len < 5) return false;
  s.tilt = f.d[0]; s.temp = (int8_t)f.d[1]; s.vin_dv = f.d[2]; s.fall_state = f.d[3]; s.flags = f.d[4]; return true;
}
CanFrame packPair(const CanPair& p) { CanFrame f = mk(canid::PAIR, 5); f.d[0] = p.mode; w32(f.d + 1, p.code); return f; }
bool unpackPair(const CanFrame& f, CanPair& p) {
  if (f.id != canid::PAIR || f.len < 5 || f.d[0] > 2) return false;
  p.mode = f.d[0]; p.code = r32(f.d + 1); return p.code < 1000000;
}
CanFrame packTime(const CanTime& t) { CanFrame f = mk(canid::TIME, 7); w32(f.d, t.epoch_utc); w16(f.d + 4, (uint16_t)t.tz_min); f.d[6] = t.valid; return f; }
bool unpackTime(const CanFrame& f, CanTime& t) {
  if (f.id != canid::TIME || f.len < 7) return false;
  t.epoch_utc = r32(f.d); t.tz_min = (int16_t)r16(f.d + 4); t.valid = f.d[6]; return true;
}
void packGps(const CanGps& g, CanFrame& pos, CanFrame& mot) {
  pos = mk(canid::GPS_POS, 8); w32(pos.d, (uint32_t)g.lat); w32(pos.d + 4, (uint32_t)g.lon);
  mot = mk(canid::GPS_MOT, 8); w16(mot.d, g.speed_cms); w16(mot.d + 2, g.course_cdeg); w16(mot.d + 4, g.hacc_dm); mot.d[6] = g.sats; mot.d[7] = g.fixq;
}
bool unpackGpsPos(const CanFrame& f, CanGps& g) {
  if (f.id != canid::GPS_POS || f.len < 8) return false;
  g.lat = (int32_t)r32(f.d); g.lon = (int32_t)r32(f.d + 4);
  return g.lat > -900000000 && g.lat < 900000000 && g.lon > -1800000000 && g.lon < 1800000000;
}
bool unpackGpsMot(const CanFrame& f, CanGps& g) {
  if (f.id != canid::GPS_MOT || f.len < 8) return false;
  g.speed_cms = r16(f.d); g.course_cdeg = r16(f.d + 2); g.hacc_dm = r16(f.d + 4); g.sats = f.d[6]; g.fixq = f.d[7];
  return g.course_cdeg < 36000;
}
CanFrame packNavStat(const CanNavStat& n) {
  CanFrame f = mk(canid::NAV_STAT, 8); f.d[0] = n.state; f.d[1] = n.man; w16(f.d + 2, n.dist_m); w16(f.d + 4, n.remain_100m); w16(f.d + 6, n.eta_min); return f;
}
bool unpackNavStat(const CanFrame& f, CanNavStat& n) {
  if (f.id != canid::NAV_STAT || f.len < 8) return false;
  n.state = f.d[0]; n.man = f.d[1]; n.dist_m = r16(f.d + 2); n.remain_100m = r16(f.d + 4); n.eta_min = r16(f.d + 6); return true;
}
CanFrame packMapStat(const CanMapStat& m) {
  CanFrame f = mk(canid::MAP_STAT, 8); f.d[0] = m.wifi_on; f.d[1] = m.n_maps; f.d[2] = m.active; f.d[3] = m.busy; w16(f.d + 4, m.free_mb); w16(f.d + 6, m.used_mb); return f;
}
bool unpackMapStat(const CanFrame& f, CanMapStat& m) {
  if (f.id != canid::MAP_STAT || f.len < 8) return false;
  m.wifi_on = f.d[0]; m.n_maps = f.d[1]; m.active = f.d[2]; m.busy = f.d[3]; m.free_mb = r16(f.d + 4); m.used_mb = r16(f.d + 6); return true;
}
CanFrame packWifi(const CanWifi& w) {
  CanFrame f = mk(canid::WIFI_CRED, 8); w16(f.d, w.suffix);
  for (int i = 0; i < 5; i++) { uint8_t a = (uint8_t)(w.pass[2 * i] - '0'), b = (uint8_t)(w.pass[2 * i + 1] - '0'); f.d[2 + i] = (uint8_t)((a << 4) | (b & 0x0F)); }
  f.d[7] = w.on; return f;
}
bool unpackWifi(const CanFrame& f, CanWifi& w) {
  if (f.id != canid::WIFI_CRED || f.len < 8) return false;
  w.suffix = r16(f.d); w.on = f.d[7];
  for (int i = 0; i < 5; i++) { uint8_t a = f.d[2 + i] >> 4, b = f.d[2 + i] & 0x0F; if (a > 9 || b > 9) return false; w.pass[2 * i] = (char)('0' + a); w.pass[2 * i + 1] = (char)('0' + b); }
  w.pass[10] = 0; return true;
}
CanFrame packMapCmd(uint8_t cmd, const char* arg) {
  CanFrame f = mk(canid::MAP_CMD, 8); f.d[0] = cmd;            // mk() da xoa 0 ca 8 byte
  if (arg) { size_t n = strnlen(arg, 6); memcpy(f.d + 1, arg, n); }
  return f;
}
bool unpackMapCmd(const CanFrame& f, uint8_t& cmd, char* arg, size_t cap) {
  if (f.id != canid::MAP_CMD || f.len < 8 || f.d[0] < 1 || f.d[0] > 5 || cap < 8) return false;
  cmd = f.d[0];
  for (int i = 0; i < 7; i++) {
    uint8_t c = f.d[1 + i]; arg[i] = (char)c; if (!c) break;
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;   // ma vung: chu thuong, so
  }
  arg[7] = 0; return true;
}

size_t mfSplit(uint16_t id, uint8_t tid, const uint8_t* data, size_t n, CanFrame* out, size_t cap) {
  if (n > MF_MAX) return 0;
  size_t rest = n > 5 ? n - 5 : 0, nf = 1 + (rest + 6) / 7;
  if (nf > cap || nf > 16) return 0;
  CanFrame f = mk(id, 8); f.d[0] = (uint8_t)(0x10 | (nf - 1)); f.d[1] = tid; f.d[2] = (uint8_t)n;
  memcpy(f.d + 3, data, n < 5 ? n : 5); out[0] = f;
  size_t o = 5;
  for (size_t k = 1; k < nf; k++) {
    CanFrame g = mk(id, 8); g.d[0] = (uint8_t)(0x20 | k);
    size_t m = n - o < 7 ? n - o : 7; memcpy(g.d + 1, data + o, m); o += m; out[k] = g;
  }
  return nf;
}

bool MfRx::feed(const CanFrame& f, uint32_t now) {
  if (f.len < 8) return false;
  if (active_ && now - t_ > 500) active_ = false;          // giao dich bo do qua 0,5 s
  uint8_t kind = f.d[0] & 0xF0, k = f.d[0] & 0x0F;
  if (kind == 0x10) {
    total_ = k + 1; tid_ = f.d[1]; want_ = f.d[2]; t_ = now;
    if (want_ > MF_MAX || want_ > 5 + (size_t)k * 7 || (k > 0 && want_ <= 5 + (size_t)(k - 1) * 7)) { active_ = false; return false; }
    memcpy(buf_, f.d + 3, 5); n_ = want_ < 5 ? want_ : 5; next_ = 1; active_ = true;
  } else if (kind == 0x20 && active_) {
    if (k != next_) { active_ = false; return false; }      // mat manh -> huy, cho ben gui gui lai
    size_t m = want_ - n_ < 7 ? want_ - n_ : 7; memcpy(buf_ + n_, f.d + 1, m); n_ += m; next_++; t_ = now;
  } else return false;
  if (active_ && next_ == total_) { active_ = false; return n_ == want_; }
  return false;
}

size_t encodeDest(const DestMsg& d, uint8_t* out, size_t cap) {
  size_t nl = strnlen(d.name, sizeof(d.name) - 1);
  if (nl > MF_MAX - 9) nl = MF_MAX - 9;
  while (nl > 0 && ((uint8_t)d.name[nl] & 0xC0) == 0x80) nl--;   // khong cat giua ky tu UTF-8
  if (cap < 9 + nl) return 0;
  w32(out, (uint32_t)d.lat); w32(out + 4, (uint32_t)d.lon); out[8] = d.flags; memcpy(out + 9, d.name, nl);
  return 9 + nl;
}
bool decodeDest(const uint8_t* p, size_t n, DestMsg& d) {
  if (n < 9) return false;
  d.lat = (int32_t)r32(p); d.lon = (int32_t)r32(p + 4); d.flags = p[8];
  size_t nl = n - 9; if (nl >= sizeof(d.name)) nl = sizeof(d.name) - 1;
  memcpy(d.name, p + 9, nl); d.name[nl] = 0;
  if (!(d.flags & 1) && (d.lat < -900000000 || d.lat > 900000000 || d.lon < -1800000000 || d.lon > 1800000000)) return false;
  return true;
}
size_t encodeContact(const ContactMsg& c, uint8_t* out, size_t cap) {
  size_t a = strnlen(c.name, 31), b = strnlen(c.phone, 15), o = strnlen(c.owner, 31);
  if (cap < 4 + a + b + o || 4 + a + b + o > MF_MAX) return 0;
  size_t k = 0; out[k++] = (uint8_t)a; memcpy(out + k, c.name, a); k += a;
  out[k++] = (uint8_t)b; memcpy(out + k, c.phone, b); k += b;
  out[k++] = (uint8_t)o; memcpy(out + k, c.owner, o); k += o; out[k++] = c.blood; return k;
}
bool decodeContact(const uint8_t* p, size_t n, ContactMsg& c) {
  size_t k = 0;
  auto str = [&](char* dst, size_t cap) -> bool {
    if (k >= n) return false; size_t l = p[k++]; if (l >= cap || k + l > n) return false;
    memcpy(dst, p + k, l); dst[l] = 0; k += l; return true;
  };
  if (!str(c.name, sizeof c.name) || !str(c.phone, sizeof c.phone) || !str(c.owner, sizeof c.owner) || k >= n) return false;
  c.blood = p[k]; return true;
}

}  // namespace sm
