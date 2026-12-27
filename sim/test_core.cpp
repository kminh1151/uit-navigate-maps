// Kiem thu don vi lib/core + lib/nav (v6) - chay tren may tinh:  bash sim/run_tests.sh
//   nga xe, SOS, giao thuc dien thoai (F_DEST / F_MAP / F_WIFI), CAN (dong goi + nhieu manh + chiu loi),
//   NMEA (cau that cua ATGM336H + truong hop xau), manifest ban do (ky tu nguy hiem), CRC-32 so voi zlib.
#include "../firmware/lib/core/sensor_node.h"
#include "../firmware/lib/core/can_proto.h"
#include "../firmware/lib/core/nmea.h"
#include "../firmware/lib/core/util.h"
#include "../firmware/lib/nav/map_store.h"
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include <random>

using namespace sm;
static int fails = 0, passes = 0;
#define CHECK(c) do { if (c) passes++; else { fails++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

struct Cap : FrameHandler {
  DestReq dest; int dests = 0, maps = 0, bad = 0; uint8_t mapCmd = 0; char region[8] = "";
  void onDest(const DestReq& d) override { dest = d; dests++; }
  void onMapCmd(uint8_t c, const char* r) override { mapCmd = c; snprintf(region, sizeof region, "%s", r); maps++; }
  void onBadFrame(uint8_t) override { bad++; }
};
static std::vector<uint8_t> frame(uint8_t type, const std::vector<uint8_t>& p) {
  uint8_t b[200]; size_t n = buildFrame(b, sizeof(b), type, p.data(), (uint8_t)p.size()); return std::vector<uint8_t>(b, b + n);
}
static std::vector<uint8_t> destPayload(uint8_t tid, int32_t la, int32_t lo, uint8_t fl, const char* s) {
  std::vector<uint8_t> v{tid}; for (int i = 0; i < 4; i++) v.push_back(((uint32_t)la >> (8 * i)) & 255); for (int i = 0; i < 4; i++) v.push_back(((uint32_t)lo >> (8 * i)) & 255);
  v.push_back(fl); v.push_back((uint8_t)strlen(s)); v.insert(v.end(), s, s + strlen(s)); return v;
}

static void testPhone() {
  printf("[giao thuc dien thoai v6]\n");
  Cap c; StreamParser p(c);
  auto f = frame(F_DEST, destPayload(5, 108700000, 1068030000, 0, "Trường ĐH Công nghệ Thông tin"));
  for (size_t i = 0; i < f.size(); i += 7) p.feed(f.data() + i, std::min<size_t>(7, f.size() - i));   // cat vun nhu goi BLE
  CHECK(c.dests == 1 && c.dest.tid == 5 && c.dest.lat_e7 == 108700000 && c.dest.lon_e7 == 1068030000 && !strcmp(c.dest.name, "Trường ĐH Công nghệ Thông tin"));
  auto g = frame(F_DEST, destPayload(6, 950000000, 0, 0, "x")); p.feed(g.data(), g.size()); CHECK(c.dests == 1);   // vi do > 90
  auto h = frame(F_DEST, destPayload(7, 0, 0, 1, "")); p.feed(h.data(), h.size()); CHECK(c.dests == 2 && (c.dest.flags & 1));   // huy
  auto m = frame(F_MAP, {MAPCMD_DELETE, 3, 'd', 'n', 'g'}); p.feed(m.data(), m.size()); CHECK(c.maps == 1 && c.mapCmd == MAPCMD_DELETE && !strcmp(c.region, "dng"));
  auto m2 = frame(F_MAP, {MAPCMD_DELETE, 5, '.', '.', '/', 'x', 'y'}); p.feed(m2.data(), m2.size()); CHECK(c.maps == 1);   // chan "../"
  auto m3 = frame(F_MAP, {9, 0}); p.feed(m3.data(), m3.size()); CHECK(c.maps == 1);
  // rac + khung hong CRC giua 2 khung tot
  std::vector<uint8_t> s = {0x00, 0xA5, 0x13}; auto f2 = f; f2[10] ^= 1; s.insert(s.end(), f2.begin(), f2.end()); s.insert(s.end(), f.begin(), f.end());
  int before = c.dests; p.feed(s.data(), s.size()); CHECK(c.dests == before + 1);
  uint8_t b[64]; size_t n = buildWifi(b, sizeof b, true, "ManHinhXe-3F2A", "0123456789"); CHECK(n == 3 + (1 + 1 + 14 + 1 + 10) + 1 && b[1] == F_WIFI);
}

static void testCan() {
  printf("[CAN: dong goi, nhieu manh, chiu loi]\n");
  CanSos s; s.state = 1; s.secs_left = 23; s.seq = 9; CanSos s2; CHECK(unpackSos(packSos(s), s2) && s2.secs_left == 23 && s2.seq == 9);
  CanFrame bad = packSos(s); bad.d[0] = 7; CHECK(!unpackSos(bad, s2));
  CanGps g; g.lat = 107724000; g.lon = 1066982000; g.speed_cms = 833; g.course_cdeg = 35999; g.sats = 14; g.fixq = 1;
  CanFrame a, b; packGps(g, a, b); CanGps g2; CHECK(unpackGpsPos(a, g2) && unpackGpsMot(b, g2) && g2.lat == g.lat && g2.lon == g.lon && g2.course_cdeg == 35999);
  CanWifi w; w.on = true; w.suffix = 0x3F2A; strcpy(w.pass, "0918273645"); CanWifi w2; CHECK(unpackWifi(packWifi(w), w2) && !strcmp(w2.pass, "0918273645") && w2.suffix == 0x3F2A);
  uint8_t cmd; char arg[8]; CHECK(unpackMapCmd(packMapCmd(MAPCMD_DELETE, "hcm"), cmd, arg, sizeof arg) && cmd == MAPCMD_DELETE && !strcmp(arg, "hcm"));
  CanFrame mc = packMapCmd(MAPCMD_DELETE, "hcm"); mc.d[2] = '/'; CHECK(!unpackMapCmd(mc, cmd, arg, sizeof arg));
  int16_t y; CHECK(unpackImu(packImu(-1234, 1), y) && y == -1234);
  // nhieu manh: diem den dai nhat (ten 96 byte co dau) + mat 1 manh + dao thu tu + giao dich chen ngang
  DestMsg d; d.lat = 108700000; d.lon = 1068030000;
  { const char* L = "Trường Đại học Công nghệ Thông tin - ĐHQG TP.HCM, Khu phố 6, Linh Trung, Thủ Đức"; copyUtf8(d.name, sizeof d.name, (const uint8_t*)L, strlen(L)); }
  uint8_t buf[MF_MAX]; size_t n = encodeDest(d, buf, sizeof buf); CHECK(n > 9 && n <= MF_MAX);
  CanFrame fr[16]; size_t k = mfSplit(canid::DEST, 3, buf, n, fr, 16); CHECK(k >= 2 && k <= 16);
  MfRx rx; bool done = false; for (size_t i = 0; i < k; i++) done = rx.feed(fr[i], 10 + (uint32_t)i);
  DestMsg d2; CHECK(done && decodeDest(rx.data(), rx.size(), d2) && d2.lat == d.lat && !strncmp(d2.name, d.name, strlen(d2.name)));
  // UTF-8 khong bi cat giua ky tu
  auto validUtf8 = [](const char* z) { const uint8_t* u = (const uint8_t*)z; while (*u) { int k = *u < 0x80 ? 0 : (*u >> 5) == 6 ? 1 : (*u >> 4) == 14 ? 2 : (*u >> 3) == 30 ? 3 : -1; if (k < 0) return false; u++; for (int j = 0; j < k; j++, u++) if ((*u & 0xC0) != 0x80) return false; } return true; };
  CHECK(validUtf8(d2.name) && strlen(d2.name) > 80);
  MfRx r2; bool got = false; for (size_t i = 0; i < k; i++) if (i != 1) got |= r2.feed(fr[i], 20); CHECK(!got);   // mat manh 1
  MfRx r3; got = false; for (size_t i = 0; i < k; i++) got |= r3.feed(fr[k - 1 - i], 30); CHECK(!got);   // dao thu tu
  MfRx r4; got = false; r4.feed(fr[0], 0); for (size_t i = 1; i < k; i++) got |= r4.feed(fr[i], 900); CHECK(!got);   // qua 0,5 s
  // fuzz: 200k khung ngau nhien khong lam treo / tran bo dem
  std::mt19937 rng(1); MfRx fz; int junk = 0;
  for (int i = 0; i < 200000; i++) { CanFrame f; f.id = canid::DEST; f.len = 8; for (auto& x : f.d) x = (uint8_t)rng(); if (fz.feed(f, i)) { DestMsg dd; junk += decodeDest(fz.data(), fz.size(), dd); } }
  CHECK(junk >= 0);
  ContactMsg c; strcpy(c.name, "Mẹ"); strcpy(c.phone, "0909123456"); strcpy(c.owner, "Nguyễn Văn A"); c.blood = 3;
  n = encodeContact(c, buf, sizeof buf); ContactMsg c2; CHECK(decodeContact(buf, n, c2) && !strcmp(c2.owner, "Nguyễn Văn A") && c2.blood == 3);
  CHECK(!decodeContact(buf, 3, c2));
}

static void testNmea() {
  printf("[NMEA ATGM336H]\n");
  NmeaParser p; int cyc = 0;
  // cau that dang thuong gap cua ATGM336H (GN = nhieu he ve tinh), toa do Q1 TP.HCM
  const char* s =
    "$GNGGA,103012.100,1046.35400,N,10641.89200,E,1,14,0.8,12.0,M,0.0,M,,*7F\r\n"
    "$GNGSA,A,3,05,13,15,18,20,24,,,,,,,1.4,0.8,1.1,1*0B\r\n"
    "$GNRMC,103012.100,A,1046.35400,N,10641.89200,E,16.20,87.5,221226,,,A,V*0E\r\n";
  // tinh lai checksum dung cho tung cau (de du lieu mau khong phu thuoc gia tri go tay)
  std::string out, line;
  for (const char* q = s; *q; q++) { line.push_back(*q); if (*q == '\n') {
      size_t st = line.find('*'); uint8_t cs = 0; for (size_t i = 1; i < st; i++) cs ^= (uint8_t)line[i];
      char h[4]; snprintf(h, sizeof h, "%02X", cs); line[st + 1] = h[0]; line[st + 2] = h[1]; out += line; line.clear(); } }
  for (char ch : out) cyc += p.feed(ch);
  const GpsData& d = p.data();
  CHECK(cyc == 1 && d.fix && d.sats == 14 && fabsf(d.hdop - 0.8f) < 0.01f);
  CHECK(abs(d.lat - 107725667) <= 1 && abs(d.lon - 1066982000) <= 1);   // 10 do 46,354' = 10,7725667
  CHECK(fabsf(d.speed_ms - 16.2f * 0.514444f) < 0.01f && fabsf(d.course - 87.5f) < 0.01f);
  CHECK(d.utc_epoch == 1797935412u);   // 22/12/2026 10:30:12 UTC
  // sai checksum -> bo; mat fix 'V' -> fix = false; ban cau Nam / Tay
  std::string bad = out; bad[bad.size() - 6] = bad[bad.size() - 6] == 'A' ? 'B' : 'A'; NmeaParser p2; int c2 = 0; for (char ch : bad) c2 += p2.feed(ch); CHECK(p2.bad() >= 1);
  char body[] = "GNRMC,103013.000,V,,,,,,,221226,,,N,V"; char cmd[96]; pcasCommand(body, cmd, sizeof cmd);
  for (const char* q = cmd; *q; q++) p.feed(*q); CHECK(!p.data().fix);
  char b2[] = "GPRMC,000000.00,A,3352.12800,S,15112.55800,W,0.0,,010127,,,A"; pcasCommand(b2, cmd, sizeof cmd);
  NmeaParser p3; for (const char* q = cmd; *q; q++) p3.feed(*q); CHECK(p3.data().lat < 0 && p3.data().lon < 0 && !p3.data().course_ok);
  CHECK(pcasCommand("PCAS02,100", cmd, sizeof cmd) && !strcmp(cmd, "$PCAS02,100*1E\r\n"));
  // NEO-6M (u-blox): cau GP*, phut 5 chu so thap phan, toc do 3 so le -> doc giong ATGM336H
  { std::string o; for (const char* b : {"GPRMC,103012.00,A,1046.35400,N,10641.89200,E,16.200,87.50,221226,,,A",
                                         "GPGGA,103012.00,1046.35400,N,10641.89200,E,1,09,0.95,12.3,M,2.1,M,,"}) {
      pcasCommand(b, cmd, sizeof cmd); o += cmd; }
    NmeaParser p5; int cy = 0; for (char ch : o) cy += p5.feed(ch);
    CHECK(cy == 1 && p5.data().fix && abs(p5.data().lat - 107725667) <= 1 && p5.data().sats == 9 && fabsf(p5.data().hdop - 0.95f) < 0.01f); }
  // lenh UBX: CFG-RATE 200 ms = khung chuan B5 62 06 08 06 00 C8 00 01 00 01 00 DE 6A
  { uint8_t u[64]; size_t n = ubxCfgRate(200, u, sizeof u);
    const uint8_t ref[] = {0xB5, 0x62, 0x06, 0x08, 0x06, 0x00, 0xC8, 0x00, 0x01, 0x00, 0x01, 0x00, 0xDE, 0x6A};
    CHECK(n == sizeof ref && !memcmp(u, ref, n));
    n = ubxCfgMsgOff(0x03, u, sizeof u);   // tat GSV: B5 62 06 01 03 00 F0 03 00 FD 15
    const uint8_t r2[] = {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x03, 0x00, 0xFD, 0x15};
    CHECK(n == sizeof r2 && !memcmp(u, r2, n));
    CHECK(ubxCfgPrt115200(u, sizeof u) == 28 && u[14] == 0x00 && u[15] == 0xC2 && u[16] == 0x01 && ubxCfgNav5Automotive(u, sizeof u) == 44 && u[8] == 4); }
  // rac nhi phan dai khong lam tran bo dem
  NmeaParser p4; std::mt19937 r(3); for (int i = 0; i < 100000; i++) p4.feed((char)r()); CHECK(true);
}

static void testStore() {
  printf("[manifest ban do + CRC]\n");
  CHECK(nav::crc32Update(0, (const uint8_t*)"123456789", 9) == 0xCBF43926u);   // gia tri chuan CRC-32 (= zlib.crc32)
  uint32_t c = nav::crc32Update(0, (const uint8_t*)"12345", 5); c = nav::crc32Update(c, (const uint8_t*)"6789", 4); CHECK(c == 0xCBF43926u);
  nav::MapInfo mi; char names[16][24]; uint32_t sz[16], cr[16]; int nf;
  const char* ok = "{\"format\": \"SMAP\", \"version\": 1, \"id\": \"hcm\", \"name\": \"TP. Hồ Chí Minh\", \"osm_date\": \"2025-12-01\", \"bbox\": [10.59, 106.48, 10.98, 106.93], \"files\": [{\"name\": \"seg.bin\", \"size\": 100, \"crc32\": 4294967295}]}";
  CHECK(nav::MapStore::parseManifest(ok, mi, names, sz, cr, nf) && nf == 1 && cr[0] == 0xFFFFFFFFu && !strcmp(mi.date, "01/12/2025") && mi.bbox[0] == 105900000);
  std::string evil = ok; evil.replace(evil.find("seg.bin"), 7, "../x.bin"); CHECK(!nav::MapStore::parseManifest(evil.c_str(), mi, names, sz, cr, nf));
  std::string e2 = ok; e2.replace(e2.find("\"hcm\""), 5, "\"HCM/\""); CHECK(!nav::MapStore::parseManifest(e2.c_str(), mi, names, sz, cr, nf));
  std::string e3 = ok; e3.replace(e3.find("SMAP"), 4, "XXXX"); CHECK(!nav::MapStore::parseManifest(e3.c_str(), mi, names, sz, cr, nf));
  CHECK(nav::MapStore::validId("dng") && !nav::MapStore::validId("") && !nav::MapStore::validId("abcdefg") && !nav::MapStore::validId("a b"));
}

static void testFall() {
  printf("[phat hien nga v4]\n");
  FallConfig fc; FallDetector d; d.begin(fc, {0, 0, 1});
  auto tilt = [](float deg) { float r = deg * 3.14159f / 180; return Vec3{0, sinf(r), cosf(r)}; };
  uint32_t t = 0; int fired = 0;
  // nghieng 62 do (duoi 63) 30 s -> khong bao
  for (; t < 30000; t += 10) fired += d.update(t, tilt(62), {0, 0, 0});
  CHECK(fired == 0);
  d.reset(); for (; t < 31000; t += 10) d.update(t, tilt(0), {0, 0, 0});
  // nghieng 66 do: bao dung sau ~10 s (+ tre bo loc), khong som hon 10 s
  uint32_t t0 = t, tf = 0;
  for (; t < t0 + 20000; t += 10) if (d.update(t, tilt(66), {0, 0, 0}) && !tf) tf = t;
  CHECK(tf && tf - t0 >= 10000 && tf - t0 < 12500);
  // dang chay 40 km/h -> khong bao du thay nghieng 70 do 30 s
  d.reset(); for (uint32_t e = t + 2000; t < e; t += 10) d.update(t, tilt(0), {0, 0, 0}, true, 40);
  fired = 0; for (uint32_t e = t + 30000; t < e; t += 10) fired += d.update(t, tilt(70), {0, 0, 0}, true, 40);
  CHECK(fired == 0);
  // nghieng 70 do 8 s roi dung len -> khong bao
  d.reset(); for (uint32_t e = t + 2000; t < e; t += 10) d.update(t, tilt(0), {0, 0, 0});
  fired = 0; for (uint32_t e = t + 8000; t < e; t += 10) fired += d.update(t, tilt(70), {0, 0, 0});
  for (uint32_t e = t + 15000; t < e; t += 10) fired += d.update(t, tilt(5), {0, 0, 0});
  CHECK(fired == 0);
  // va dap 6 g roi nam 55 do, xe dung -> bao (nguong 50 do)
  d.reset(); for (uint32_t e = t + 2000; t < e; t += 10) d.update(t, tilt(0), {0, 0, 0});
  d.update(t, {0, 6, 1}, {0, 0, 0}, true, 0); t += 10;
  fired = 0; for (uint32_t e = t + 14000; t < e; t += 10) fired += d.update(t, tilt(55), {0, 0, 0}, true, 0);
  CHECK(fired == 1);
  // con quay manh (xe dang bi keo le) -> chua xac nhan
  d.reset(); for (uint32_t e = t + 2000; t < e; t += 10) d.update(t, tilt(0), {0, 0, 0});
  fired = 0; for (uint32_t e = t + 15000; t < e; t += 10) fired += d.update(t, tilt(70), {200, 0, 0});
  CHECK(fired == 0);
  // do nhay
  FallConfig f2; f2.applySensitivity(0); CHECK(f2.dwell_ms == 15000 && f2.tilt_alarm_deg > 63);
  f2.applySensitivity(1); CHECK(f2.dwell_ms == 10000 && f2.tilt_alarm_deg > 62.9f && f2.tilt_alarm_deg < 63.1f);
}

struct FakeAct : SosActions {
  int req = 0; uint8_t lastEv = 0; bool lte = false; int lteCalls = 0;
  void sendSosRequest(uint8_t, uint8_t) override { req++; }
  void sendEvent(uint8_t e, uint8_t) override { lastEv = e; }
  bool lteAvailable() override { return lte; }
  bool sendLteSms(uint8_t) override { lteCalls++; return true; }
};

static void testSos() {
  printf("[may trang thai SOS]\n");
  FakeAct a; SosController s; s.begin(&a);
  uint32_t t = 1000; s.onFall(t);
  CHECK(s.state() == SosState::Countdown && s.secondsLeft(t) == 30 && a.lastEv == EVT_FALL);
  for (; t < 1000 + 30100; t += 50) s.tick(t, false, false, 0, true);
  CHECK(s.state() == SosState::Sending && a.req == 1);
  s.onAck(t, s.seq(), 0); CHECK(s.state() == SosState::Sent);
  s.onButtonLevel(t, true); for (int i = 0; i < 70; i++) { t += 50; s.onButtonLevel(t, true); }
  CHECK(s.state() == SosState::Idle && a.lastEv == EVT_SAFE);
  s.onButtonLevel(t, false);
  s.onFall(t);
  for (int i = 0; i < 100; i++) { t += 50; s.tick(t, true, true, 0, true); }
  CHECK(s.state() == SosState::Countdown);
  for (int i = 0; i < 62; i++) { t += 50; s.tick(t, true, true, 15, true); }
  CHECK(s.state() == SosState::Cancelled && s.cancelReason() == CancelReason::AutoRiding);
  FakeAct b; b.lte = true; SosController s2; s2.begin(&b); t = 0; s2.onFall(t);
  for (; t < 55000; t += 50) s2.tick(t, false, false, 0, false);
  CHECK(b.req == 0 && b.lteCalls == 1 && s2.state() == SosState::Sent);
  int on = 0; for (uint32_t x = 0; x < 10000; x += 10) on += alertPattern(SosState::Countdown, x, 25000); CHECK(on > 100 && on < 140);
}

static void testUtil() {
  printf("[gio]\n");
  uint8_t hh, mm, d, mo, wd; uint16_t y;
  civilFromEpoch(1794029400u + 7 * 3600, hh, mm, d, mo, y, wd); CHECK(y == 2026 && mo == 11 && d == 7 && hh == 12 && mm == 30 && wd == 6);
  civilFromEpoch(951782400u, hh, mm, d, mo, y, wd); CHECK(y == 2000 && mo == 2 && d == 29);
}



// nguon 5 V tu sac du phong: khong duoc tu ngu vi "vin thap"; nguon 12 V mat that thi van ngu
struct PwrHal : SensorHal {
  int off = 0; uint32_t r = 1;
  void bleWrite(const uint8_t*, size_t) override {} bool bleConnected() override { return false; }
  bool canSend(const CanFrame&) override { return true; } void setBuzzer(bool) override {}
  uint32_t random32() override { return r = r * 1664525u + 1013904223u; } void shutdown() override { off++; }
};
static void testUsbPower() {
  puts("[nguon sac du phong]");
  for (int usb = 0; usb < 2; usb++) {
    PwrHal h; SensorNode n; FallConfig fc; n.begin(&h, Vec3{0, 0, 1}, fc);
    for (uint32_t t = 0; t < 12000; t += 10) { n.onImu(t, Vec3{0, 0, 1}, Vec3{0, 0, 0}); SensorInputs in; in.vin = 5.0f; in.usbPower = usb; n.tick(t, in); }
    CHECK(usb ? h.off == 0 : h.off >= 1);
  }
}

int main() {
  testFall(); testSos(); testUtil(); testPhone(); testCan(); testNmea(); testStore(); testUsbPower();
  printf("\n%d dat, %d loi\n", passes, fails);
  return fails ? 1 : 0;
}
