// cosim_v6.cpp - gia lap TOAN HE THONG v6 tren ban do TP.HCM that:
//   Dien thoai (app) <-BLE-> Node 1 (ESP32-C3: SensorNode) <-CAN 500k-> Node 2 (ESP32-S3: Node2App)
//   GPS tao cau NMEA that (RMC + GGA, 10 Hz) -> NmeaParser; IMU 100 Hz -> FallDetector; cam ung -> hitTest;
//   the nho = thu muc tren may (std::filesystem), chep ban do qua "Wi-Fi" dung API cua may chu HTTP.
// Moi kich ban kiem bang CHECK; in bang ket qua + chup man hinh node 2 o cac thoi diem quan trong.
//   ./cosim_v6 <goi_hcm> <thu_muc_anh>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <vector>
#include <string>
#include <random>
#include <filesystem>
#include <functional>
#include "../nav/stdfs.h"
#include "../../firmware/lib/core/sensor_node.h"
#include "../../firmware/lib/core/nmea.h"
#include "../../firmware/lib/app/node2_app.h"
#include "../../firmware/lib/nav/geo.h"
namespace fs = std::filesystem;
using namespace sm;

static int g_fail = 0, g_pass = 0;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; printf("  [LOI] %s:%d  %s  -- ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ------------------------------------------------------------------ the nho gia lap
struct SimWFile : nav::IWFile { FILE* f; size_t write(const uint8_t* d, size_t n) override { return fwrite(d, 1, n, f); } void close() override { fclose(f); delete this; } };
struct SimStore : nav::IStoreFS {
  std::string base; uint64_t cap = 8000000000ull;   // the 8 GB
  std::string P(const char* p) const { return base + p; }
  void listDirs(const char* dir, void (*cb)(const char*, void*), void* u) override {
    std::error_code ec; for (auto& e : fs::directory_iterator(P(dir), ec)) if (e.is_directory()) cb(e.path().filename().c_str(), u);
  }
  bool readText(const char* p, char* buf, size_t cap_) override {
    FILE* f = fopen(P(p).c_str(), "rb"); if (!f) return false; size_t n = fread(buf, 1, cap_ - 1, f); fclose(f); buf[n] = 0; return true;
  }
  bool writeText(const char* p, const char* s) override { FILE* f = fopen(P(p).c_str(), "wb"); if (!f) return false; fputs(s, f); fclose(f); return true; }
  bool exists(const char* p) override { return fs::exists(P(p)); }
  bool mkdir(const char* p) override { std::error_code ec; fs::create_directories(P(p), ec); return !ec; }
  bool removeFile(const char* p) override { std::error_code ec; fs::remove(P(p), ec); return true; }
  bool removeTree(const char* p) override { std::error_code ec; fs::remove_all(P(p), ec); return !ec; }
  bool rename(const char* a, const char* b) override { std::error_code ec; fs::rename(P(a), P(b), ec); return !ec; }
  uint64_t used() const { uint64_t s = 0; std::error_code ec; for (auto& e : fs::recursive_directory_iterator(base, ec)) if (e.is_regular_file()) s += e.file_size(); return s; }
  uint64_t freeBytes() override { uint64_t u = used(); return u > cap ? 0 : cap - u; }
  uint64_t totalBytes() override { return cap; }
  uint64_t fileSize(const char* p) override { std::error_code ec; auto s = fs::file_size(P(p), ec); return ec ? 0 : s; }
  nav::IWFile* openWrite(const char* p) override { FILE* f = fopen(P(p).c_str(), "wb"); if (!f) return nullptr; auto* w = new SimWFile; w->f = f; return w; }
};
// doc goi ban do qua duong dan tuong doi voi the
struct SimReadFS : StdFS {
  std::string base;
  nav::IFile* open(const char* p) override { return StdFS::open((base + p).c_str()); }
};

// ------------------------------------------------------------------ bus CAN gia lap
struct CanBus {
  struct Item { uint32_t t; CanFrame f; int from; };
  std::deque<Item> q; bool cut = false; double loss = 0; std::mt19937 rng{7};
  uint64_t frames = 0, bits = 0; uint32_t now = 0;
  bool send(const CanFrame& f, int from) {
    if (cut) return false;   // khong co ACK -> TWAI bao loi (hang doi day dan)
    if (loss > 0 && std::uniform_real_distribution<>(0, 1)(rng) < loss) return true;   // mat sau khi gui (gia nhieu nang)
    frames++; bits += 47 + 8 * f.len + 10;   // khung chuan + nhoi bit uoc tinh
    q.push_back({now + 1, f, from}); return true;
  }
};

// ------------------------------------------------------------------ dien thoai
struct Phone : FrameHandler {
  std::vector<uint8_t> toNode;   // byte gui toi node 1
  StreamParser parser{*this};
  bool authOk = false; int authRes = -1;
  int destAck = -1, destAckTid = -1; uint32_t tDestAck = 0;
  int routeAck = -1, routeAckRid = -1, rreqCount = 0; int32_t rreqLat = 0, rreqLon = 0, rreqDLat = 0, rreqDLon = 0; uint32_t rreqKey = 0; float rreqSpeed = 0, rreqCourse = 0;
  // gui tuyen do dien thoai tinh (giong app: Frames.routeHeader + routeParts)
  void route(uint8_t rid, uint32_t key, int32_t dlat, int32_t dlon, const nav::Route& r, const char* name, bool reroute) {
    std::vector<uint8_t> v{0x01, rid}; auto u32 = [&](uint32_t x) { for (int i = 0; i < 4; i++) v.push_back((x >> (8 * i)) & 0xFF); };
    u32(key); u32((uint32_t)dlat); u32((uint32_t)dlon); uint32_t a, b; memcpy(&a, &r.startAlong, 4); memcpy(&b, &r.endAlong, 4); u32(a); u32(b);
    v.push_back(r.arcs.size() & 0xFF); v.push_back(r.arcs.size() >> 8); v.push_back(reroute ? 1 : 0);
    size_t nl = strlen(name); v.push_back((uint8_t)nl); v.insert(v.end(), name, name + nl); send(F_TUN, v); routeAck = -1;
    for (size_t i = 0; i < r.arcs.size(); i += 35) {
      size_t k = std::min<size_t>(35, r.arcs.size() - i);
      std::vector<uint8_t> q{0x02, rid, (uint8_t)(i & 0xFF), (uint8_t)(i >> 8), (uint8_t)k};
      for (size_t j = 0; j < k; j++) { uint32_t x = r.arcs[i + j]; q.push_back(x & 0xFF); q.push_back((x >> 8) & 0xFF); q.push_back((x >> 16) & 0xFF); }
      send(F_TUN, q);
    }
  }
  CanNavStat nav; int navCount = 0; CanMapStat map; int mapCount = 0;
  int32_t bikeLat = 0, bikeLon = 0; uint8_t bikeFix = 0; int bikeCount = 0;
  int sosReq = -1, sosSeq = -1, sosReqCount = 0; int lastBikeBeforeSos = 0;
  uint8_t status[6] = {0}; int events[8] = {0};
  bool wifiOn = false; std::string wifiSsid, wifiPass;
  uint32_t now = 0;
  void send(uint8_t type, const std::vector<uint8_t>& p) { uint8_t b[160]; size_t n = buildFrame(b, sizeof b, type, p.data(), (uint8_t)p.size()); toNode.insert(toNode.end(), b, b + n); }
  bool onRaw(uint8_t type, const uint8_t* p, uint8_t len) override {
    switch (type) {
      case F_AUTH_RESULT: authRes = p[0]; authOk = p[0] == AUTH_OK; return true;
      case F_STATUS: memcpy(status, p, 6); return true;
      case F_EVENT: if (p[0] < 8) events[p[0]]++; return true;
      case F_SOS_REQ: sosSeq = p[0]; sosReq = p[1]; sosReqCount++; lastBikeBeforeSos = bikeFix; return true;
      case F_BIKE: memcpy(&bikeLat, p, 4); memcpy(&bikeLon, p + 4, 4); bikeFix = p[10]; bikeCount++; return true;
      case F_NAVSTAT: { CanFrame f; f.id = canid::NAV_STAT; f.len = 8; memcpy(f.d, p, 8); unpackNavStat(f, nav); navCount++; return true; }
      case F_MAPSTAT: { CanFrame f; f.id = canid::MAP_STAT; f.len = 8; memcpy(f.d, p, 8); unpackMapStat(f, map); mapCount++; return true; }
      case F_DEST_ACK: destAckTid = p[0]; destAck = p[1]; tDestAck = now; return true;
      case F_PONG: return true;
      case F_TUN_UP:
        if (len >= 5 && p[0] == 0x81) { routeAck = p[2]; routeAckRid = p[1]; return true; }
        if (len >= 33 && p[0] == 0x82) { rreqCount++; memcpy(&rreqLat, p + 2, 4); memcpy(&rreqLon, p + 6, 4); memcpy(&rreqDLat, p + 10, 4); memcpy(&rreqDLon, p + 14, 4);
          rreqSpeed = (p[18] | (p[19] << 8)) / 100.f; rreqCourse = (p[20] | (p[21] << 8)) / 100.f; memcpy(&rreqKey, p + 23, 4); return true; }
        return true;
      case F_WIFI: { wifiOn = p[0]; wifiSsid.assign((const char*)p + 2, p[1]); wifiPass.assign((const char*)p + 3 + p[1], p[2 + p[1]]); return true; }
    }
    return false;
  }
  void auth(const uint8_t* tok, uint32_t code) { std::vector<uint8_t> v(tok, tok + 16); if (code) for (int i = 0; i < 4; i++) v.push_back((code >> (8 * i)) & 0xFF); send(F_AUTH, v); }
  void dest(uint8_t tid, int32_t lat, int32_t lon, const char* name, uint8_t flags = 0) {
    std::vector<uint8_t> v{tid}; for (int i = 0; i < 4; i++) v.push_back(((uint32_t)lat >> (8 * i)) & 0xFF); for (int i = 0; i < 4; i++) v.push_back(((uint32_t)lon >> (8 * i)) & 0xFF);
    v.push_back(flags); size_t n = strlen(name); v.push_back((uint8_t)n); v.insert(v.end(), name, name + n); send(F_DEST, v); destAck = -1;
  }
  void mapCmd(uint8_t cmd, const char* r) { std::vector<uint8_t> v{cmd, (uint8_t)strlen(r)}; v.insert(v.end(), r, r + strlen(r)); send(F_MAP, v); }
};

// ------------------------------------------------------------------ HAL 2 node
struct N1Hal : SensorHal {
  Phone* ph; CanBus* bus; bool ble = false, buzzer = false; uint32_t buzzOnMs = 0;
  void bleWrite(const uint8_t* d, size_t n) override { ph->parser.feed(d, n); }
  bool bleConnected() override { return ble; }
  bool canSend(const CanFrame& f) override { return bus->send(f, 1); }
  void setBuzzer(bool on) override { buzzer = on; }
  uint32_t random32() override { return 0x1234567u; }
};
struct N2Hal : app::Hal {
  CanBus* bus; bool buzzer = false, wifi = false; uint8_t bl = 0; int beepEdges = 0; float temp = 45;
  bool canSend(const CanFrame& f) override { return bus->send(f, 2); }
  void setBuzzer(bool on) override { if (on && !buzzer) beepEdges++; buzzer = on; }
  void setBacklight(uint8_t p) override { bl = p; }
  std::string ssid, pass;
  void setWifi(bool on, const char* s, const char* p) override { wifi = on; ssid = s; pass = p; }
  uint32_t random32() override { static uint32_t x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
  float chipTempC() override { return temp; }
};

// ------------------------------------------------------------------ the gioi
struct World {
  CanBus bus; Phone phone; N1Hal h1; N2Hal h2; SensorNode n1;
  SimStore store; SimReadFS rfs; nav::PageCache cache; app::Node2App* n2 = nullptr; NmeaParser nmea;
  uint32_t t = 0;
  // trang thai vat ly
  double lat = 10.7725, lon = 106.6980, speed = 0, course = 90; bool gpsOn = true; double gpsNoise = 2.0; std::mt19937 rng{42};
  double tiltDeg = 0; bool touchDown = false; int tx = 0, ty = 0;
  std::vector<std::string> shots; const char* shotDir = "/tmp/shots_v6";
  void init(const char* sdBase) {
    store.base = sdBase; rfs.base = sdBase; cache.init(768);
    h1.ph = &phone; h1.bus = &bus; h2.bus = &bus;
    FallConfig fc; n1.begin(&h1, Vec3{0, 0, 1}, fc);
    n2 = new app::Node2App(&rfs, &store, &cache);
    app::Settings s; n2->begin(&h2, s, nullptr, 0); n2->wake();
  }
  std::string nmeaLine(const char* body) { char out[128]; pcasCommand(body, out, sizeof out); return out; }
  void emitGps() {
    std::normal_distribution<double> N(0, gpsNoise);
    double la = lat + N(rng) / 111320.0, lo = lon + N(rng) / (111320.0 * cos(lat * M_PI / 180));
    auto dm = [](double v, int dd, char* o, size_t cap) { double a = fabs(v); int d = (int)a; double m = (a - d) * 60; snprintf(o, cap, dd == 2 ? "%02d%09.6f" : "%03d%09.6f", d, m); };
    char sla[24], slo[24]; dm(la, 2, sla, sizeof sla); dm(lo, 3, slo, sizeof slo);
    uint32_t sec = 10 * 3600 + 30 * 60 + t / 1000;   // 10:30 UTC = 17:30 gio VN
    char body[160];
    snprintf(body, sizeof body, "GNGGA,%02u%02u%02u.%01u,%s,N,%s,E,%d,%02d,%.1f,12.0,M,0.0,M,,", sec / 3600 % 24, sec / 60 % 60, sec % 60, (t / 100) % 10, sla, slo, gpsOn ? 1 : 0, gpsOn ? 14 : 0, gpsOn ? 0.8 : 99.9);
    std::string a = nmeaLine(body);
    snprintf(body, sizeof body, "GNRMC,%02u%02u%02u.%01u,%c,%s,N,%s,E,%.2f,%.1f,221226,,,%c", sec / 3600 % 24, sec / 60 % 60, sec % 60, (t / 100) % 10, gpsOn ? 'A' : 'V', sla, slo, speed / 0.514444, course, gpsOn ? 'A' : 'N');
    std::string b = nmeaLine(body);
    std::string junk = "$GPTXT,01,01,02,ANTSTATUS=OK*3B\r\n$BDGSV,1,1,04,0";   // nhieu + cau cat ngang
    for (char c : junk + a + b) if (nmea.feed(c)) n2->onGps(t, nmea.data());
  }
  void imu() {
    double r = tiltDeg * M_PI / 180; std::normal_distribution<double> N(0, 0.02);
    Vec3 a{(float)(sin(r) + N(rng)), (float)N(rng), (float)(cos(r) + N(rng))}, w{0, 0, 0};
    n1.onImu(t, a, w);
  }
  // 1 ms buoc
  void step() {
    t++; bus.now = t; phone.now = t;
    while (!bus.q.empty() && bus.q.front().t <= t) { auto it = bus.q.front(); bus.q.pop_front(); if (it.from == 1) n2->onCan(t, it.f); else n1.onCan(t, it.f); }
    if (!phone.toNode.empty() && h1.ble) {   // BLE: goi 20 byte moi 15 ms
      static uint32_t lastBle = 0;
      if (t - lastBle >= 15) { lastBle = t; size_t n = std::min<size_t>(20, phone.toNode.size()); n1.onBleBytes(t, phone.toNode.data(), n); phone.toNode.erase(phone.toNode.begin(), phone.toNode.begin() + n); }
    }
    if (t % 10 == 0) { imu(); n1.tick(t, SensorInputs{}); }
    if (t % 100 == 0) {   // 10 Hz GPS + vat ly
      double d = speed * 0.1, cr = course * M_PI / 180;
      lat += d * cos(cr) / 111320.0; lon += d * sin(cr) / (111320.0 * cos(lat * M_PI / 180));
      emitGps();
    }
    if (t % 20 == 0) { n2->onTouch(t, touchDown, tx, ty); n2->onAmbient(80); n2->tick(t); }
  }
  void run(uint32_t ms, std::function<bool()> stop = nullptr) { for (uint32_t i = 0; i < ms; i++) { step(); if (stop && i % 20 == 0 && stop()) return; } }
  void tap(int x, int y, uint32_t holdMs = 120) { tx = x; ty = y; touchDown = true; run(holdMs); touchDown = false; run(60); }
  void shot(const char* name) {
    static uint16_t buf[ui::SCR_W * ui::SCR_H]; ui::Canvas c; c.init(buf, ui::SCR_W, ui::SCR_H);
    ui::drawScreen(c, n2->package(), n2->ui());
    fs::create_directories(shotDir);
    std::string fn = std::string(shotDir) + "/" + name + ".ppm";
    FILE* f = fopen(fn.c_str(), "wb"); fprintf(f, "P6\n%d %d\n255\n", c.w, c.h);
    for (int i = 0; i < c.w * c.h; i++) { uint16_t p = c.px[i]; unsigned char rgb[3] = {(unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3)}; fwrite(rgb, 1, 3, f); }
    fclose(f); shots.push_back(name);
  }
  void setPos(int32_t la, int32_t lo) { lat = la / 1e7; lon = lo / 1e7; }
};

// chep goi ban do qua "Wi-Fi" giong may chu HTTP tren node 2 (chunk 4 KB); corruptFile: lat 1 bit trong file do
static int uploadMap(World& W, const char* srcDir, const char* manifestOverride, const char* corruptFile, int* crcErrors) {
  std::string man;
  if (manifestOverride) man = manifestOverride;
  else { FILE* f = fopen((std::string(srcDir) + "/manifest.json").c_str(), "rb"); char b[4096]; size_t n = fread(b, 1, sizeof b, f); fclose(f); man.assign(b, n); }
  nav::MapStore& S = W.n2->store();
  int r = S.beginUpload(man.c_str(), man.size()); if (r) return r;
  for (int pass = 0; pass < 2; pass++) {
    char st[1024]; S.uploadStatus(st, sizeof st);
    std::string need = strstr(st, "\"need\":[") ? strstr(st, "\"need\":[") + 8 : "";
    size_t p = 0;
    while ((p = need.find('"', p)) != std::string::npos) {
      size_t q = need.find('"', p + 1); std::string name = need.substr(p + 1, q - p - 1); p = q + 1;
      if (S.openFile(name.c_str())) return -100;
      FILE* f = fopen((std::string(srcDir) + "/" + name).c_str(), "rb"); std::vector<uint8_t> b(4096); size_t n, off = 0;
      while ((n = fread(b.data(), 1, b.size(), f)) > 0) {
        if (corruptFile && pass == 0 && name == corruptFile && off == 8192) b[17] ^= 0x10;
        if (S.write(b.data(), n)) { fclose(f); return -101; }
        off += n; if (off % (1 << 20) == 0) W.run(1);   // node 2 van chay trong luc chep
      }
      fclose(f);
      int e = S.finishFile(); if (e == nav::ST_CRC && crcErrors) (*crcErrors)++; else if (e) return e;
    }
  }
  W.n2->beforeCommit(S.uploadId());
  r = S.commit(); W.n2->afterStoreChange(); return r;
}

static void driveRoute(World& W, const nav::Route& R, float fromS, float toS, float v, std::function<bool()> stop = nullptr) {
  // di theo hinh dang tuyen R tu fromS toi toS voi toc do v (dung o den do khong mo phong)
  size_t k = 0; while (k + 1 < R.ptS.size() && R.ptS[k + 1] < fromS) k++;
  float s = fromS; W.speed = v;
  while (s < toS && k + 1 < R.pts.size()) {
    W.run(100); s += v * 0.1f;
    while (k + 1 < R.ptS.size() && R.ptS[k + 1] < s) k++;
    if (k + 1 >= R.pts.size()) break;
    float seg = R.ptS[k + 1] - R.ptS[k]; float u = seg > 0 ? (s - R.ptS[k]) / seg : 0;
    double la = R.pts[k].lat + (R.pts[k + 1].lat - R.pts[k].lat) * u, lo = R.pts[k].lon + (R.pts[k + 1].lon - R.pts[k].lon) * u;
    W.course = nav::bearingXY((float)((R.pts[k + 1].lon - R.pts[k].lon) * cos(W.lat * M_PI / 180)), (float)(R.pts[k + 1].lat - R.pts[k].lat));
    W.lat = la / 1e7; W.lon = lo / 1e7;
    if (stop && stop()) break;
  }
  W.speed = 0;
}

int main(int argc, char** argv) {
  const char* pkg = argc > 1 ? argv[1] : "/home/claude/osm/pkg_hcm";
  World W; if (argc > 2) W.shotDir = argv[2];
  std::string sd = "/tmp/sd_v6"; fs::remove_all(sd); fs::create_directories(sd);
  W.init(sd.c_str());
  W.speed = 0; W.course = 90;
  const uint8_t token[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

  printf("== 1. Khoi dong, chua co ban do, ghep dien thoai ==\n");
  W.run(3000);
  CHECK(W.n2->canPeerOk(W.t) && W.n1.peerOk(W.t), "2 node phai thay heartbeat cua nhau qua CAN");
  CHECK(W.n2->package() == nullptr && W.n2->ui().idle1 && strstr(W.n2->ui().idle1, "Chưa có bản đồ"), "chua co ban do");
  CHECK(W.n2->ui().gpsOk, "GPS NMEA phai duoc doc");
  CHECK(W.n1.speedValid(), "node 1 phai co toc do tu GPS cua xe qua CAN");
  W.h1.ble = true; W.run(2500);
  uint32_t code = W.n2->ui().pairCode;
  CHECK(code == W.n1.pairCode() && code >= 100000, "ma ghep hien tren man hinh phai = ma node 1 (%u vs %u)", code, W.n1.pairCode());
  W.shot("v6_01_ma_ghep");
  W.phone.auth(token, code); W.run(500);
  CHECK(W.phone.authOk, "app ghep bang ma tren man hinh");
  W.run(1200);
  CHECK(W.n2->ui().pairCode == 0, "ghep xong thi tat ma tren man hinh");
  W.phone.send(F_TIME, {0x60, 0x5E, 0x4B, 0x69, 0xA4, 0x01});
  { std::vector<uint8_t> c{0, 2, 'M', 0xE1, 0xBA, 0xB9}; c[1] = 4; c.push_back(10); for (char ch : std::string("0909123456")) c.push_back((uint8_t)ch); W.phone.send(F_CONTACT, c); }
  W.run(1500);
  CHECK(W.phone.bikeCount > 0 && W.phone.bikeFix > 0, "app nhan vi tri xe (GPS node 2 -> CAN -> node 1 -> BLE)");

  printf("== 2. Chep ban do TP.HCM qua Wi-Fi (kiem CRC tung file) ==\n");
  W.phone.mapCmd(MAPCMD_WIFI_ON, ""); W.run(800);
  CHECK(W.h2.wifi && W.n2->wifiOn(), "lenh bat Wi-Fi tu app phai toi node 2");
  W.run(800);
  CHECK(W.phone.wifiOn && W.phone.wifiSsid == W.h2.ssid && W.phone.wifiPass == W.h2.pass && W.phone.wifiPass.size() == 10,
        "app nhan ten + mat khau Wi-Fi (%s / %s)", W.phone.wifiSsid.c_str(), W.phone.wifiPass.c_str());
  int crcErr = 0;
  int r = uploadMap(W, pkg, nullptr, "ch.bin", &crcErr);
  CHECK(r == 0, "chep + commit thanh cong (%d %s)", r, nav::storeErrText(r));
  CHECK(crcErr == 1, "file ch.bin bi hong 1 bit phai bi CRC phat hien va chep lai (%d)", crcErr);
  CHECK(W.n2->package() != nullptr, "goi TP.HCM phai duoc mo");
  W.run(2500);
  CHECK(W.phone.map.n_maps == 1 && W.phone.map.active == 0 && W.phone.map.wifi_on == 1, "app nhan trang thai ban do (n=%d a=%d)", W.phone.map.n_maps, W.phone.map.active);
  W.shot("v6_02_cho_diem_den");

  printf("== 3. App gui diem den: Cho Ben Thanh -> DH CNTT (UIT) ==\n");
  uint32_t t0 = W.t;
  W.phone.dest(7, 108700000, 1068030000, "Trường ĐH Công nghệ Thông tin, Khu phố 6, Linh Trung, Thủ Đức");
  W.run(3000, [&] { return W.phone.destAck >= 0; });
  uint32_t lat = W.phone.tDestAck - t0;
  CHECK(W.phone.destAck == 0 && W.phone.destAckTid == 7, "DEST_ACK = 0 (ack=%d tid=%d)", W.phone.destAck, W.phone.destAckTid);
  printf("  app -> man hinh -> app (gom 3 chang BLE + CAN + tinh duong): %u ms\n", lat);
  CHECK(lat < 1500, "phan hoi diem den < 1,5 s (%u ms)", lat);
  nav::Navigator* N = W.n2->navigator();
  CHECK(N && N->route.valid() && N->state == nav::NS_ON_ROUTE, "co tuyen");
  float total = N ? N->route.total : 0;
  printf("  tuyen %.2f km, %.1f phut, %zu chi dan\n", total / 1000, N->route.totalTime / 60, N->route.man.size());
  W.run(1500);
  CHECK(W.phone.nav.state == nav::NS_ON_ROUTE && W.phone.nav.remain_100m > 100, "app nhan NAV_STAT (state %d, %u x100m)", W.phone.nav.state, W.phone.nav.remain_100m);
  CHECK(W.n2->ui().page == ui::PG_MAP && W.n2->ui().hasRoute, "man hinh chuyen ve trang dan duong");

  printf("== 4. Chay theo tuyen 3 km (GPS nhieu 2 m) - khong duoc tinh lai sai ==\n");
  nav::Route R0 = N->route;
  int edges0 = W.h2.beepEdges; uint32_t rr0 = N->reroutes;
  driveRoute(W, R0, 0, 3000, 9.0f, [&] { static int k = 0; if (++k == 120) W.shot("v6_03_dang_chay"); return false; });
  CHECK(N->reroutes == rr0, "khong tinh lai khi di dung tuyen (%u)", N->reroutes - rr0);
  CHECK(W.h2.beepEdges - edges0 >= 2, "co tieng bao re truoc nga re (%d)", W.h2.beepEdges - edges0);
  CHECK(N->s > 2700 && N->s < 3300, "tien do tren tuyen dung (s = %.0f)", N->s);

  printf("== 5. Di lech: bo qua 1 nga re, re vao duong khac ==\n");
  {
    // Chon 1 nga re THAT (trai/phai) phia truoc; tao duong di sai = tuyen toi 1 diem 900 m theo huong khac,
    // chi nhan neu duong sai THUC SU tach khoi tuyen (diem cach 150 m sau nga re o xa tuyen cu > 40 m).
    auto distToR0 = [&](int32_t la, int32_t lo) { float b = 1e9f; for (auto& p : R0.pts) b = std::min(b, nav::distE7(la, lo, p.lat, p.lon)); return b; };
    nav::Router R2(*W.n2->package()); nav::Navigator Nd(*W.n2->package(), R2);
    nav::Route Rd; int k = N->nextMan; float sTurn = 0; bool found = false;
    for (; k >= 0 && k < (int)R0.man.size() && !found; k++) {
      uint8_t ty = R0.man[k].type;
      if (R0.man[k].s < N->s + 300 || !(ty == nav::M_LEFT || ty == nav::M_RIGHT || ty == nav::M_SHARP_LEFT || ty == nav::M_SHARP_RIGHT)) continue;
      sTurn = R0.man[k].s;
      size_t q = 0; while (q + 1 < R0.ptS.size() && R0.ptS[q + 1] < sTurn - 3) q++;
      int32_t jl = R0.pts[q].lat, jn = R0.pts[q].lon;
      float hd = nav::bearingXY((float)((R0.pts[q].lon - R0.pts[q > 0 ? q - 1 : 0].lon) * cos(W.lat * M_PI / 180)), (float)(R0.pts[q].lat - R0.pts[q > 0 ? q - 1 : 0].lat));
      for (float off : {0.f, 90.f, -90.f}) {   // di thang / re huong khac
        nav::GpsFix f; f.t = 0; f.valid = true; f.lat = jl; f.lon = jn; f.speed = 9; f.course = hd; f.hacc = 4;
        float b = (hd + off) * (float)M_PI / 180;
        int32_t tl = jl + (int32_t)(900 * cos(b) / 111320.0 * 1e7), tn = jn + (int32_t)(900 * sin(b) / (111320.0 * cos(W.lat * M_PI / 180)) * 1e7);
        if (!Nd.setDestination(tl, tn, f) || Nd.route.total < 400) continue;
        size_t z = 0; while (z + 1 < Nd.route.ptS.size() && Nd.route.ptS[z] < 150) z++;
        size_t z30 = 0; while (z30 + 1 < Nd.route.ptS.size() && Nd.route.ptS[z30] < 30) z30++;   // phai tach tuyen NGAY tai nga re (bo lo cho re that)
        if (distToR0(Nd.route.pts[z].lat, Nd.route.pts[z].lon) > 40 && distToR0(Nd.route.pts[z30].lat, Nd.route.pts[z30].lon) > 12) { Rd = Nd.route; found = true; printf("  nga re #%d (%s) o s=%.0f m, di sai lech huong %+.0f do\n", k, nav::manText(ty), sTurn, off); break; }
      }
    }
    CHECK(found, "tim duoc nga re de thu");
    if (getenv("DBG6")) { for (size_t q = 0; q < Rd.arcs.size() && Rd.arcS[q] < 250; q++) printf("    Rd arc %u (seg %u) tu s=%.0f\n", Rd.arcs[q], Rd.arcs[q] >> 1, Rd.arcS[q]);
      for (size_t q = 0; q < R0.arcs.size(); q++) if (fabsf(R0.arcS[q] - sTurn) < 80) printf("    R0 arc %u (seg %u) tu s=%.0f\n", R0.arcs[q], R0.arcs[q] >> 1, R0.arcS[q]); }
    driveRoute(W, R0, N->s, sTurn - 45, 9.0f);
    W.shot("v6_04a_sap_toi_nga_re");
    driveRoute(W, R0, N->s, sTurn - 4, 9.0f);
    bool shotB = false, shotC = false; uint32_t tLeave = 0; float dStart0 = 1e9f;
    uint32_t rr = N->reroutes; uint32_t tDev = W.t; float sDev = 0; bool got = false; uint32_t tGot = 0;
    nav::Route prevR = N->route; uint32_t lastRR = N->reroutes; int falseRR = 0;
    driveRoute(W, Rd, 0, 500, 9.0f, [&] {
      if (N->reroutes != lastRR) {   // moi lan tinh lai: vi tri THAT (khong nhieu) co thuc su roi tuyen truoc do khong?
        int32_t la = (int32_t)(W.lat * 1e7), lo = (int32_t)(W.lon * 1e7);
        float bd = 1e9f; size_t bi = 0; for (size_t i = 0; i < prevR.pts.size(); i++) { float d = nav::distE7(la, lo, prevR.pts[i].lat, prevR.pts[i].lon); if (d < bd) { bd = d; bi = i; } }
        // huong tuyen cu tai diem gan nhat so voi huong xe
        size_t j = bi + 1 < prevR.pts.size() ? bi + 1 : bi; size_t i0 = j > 0 ? j - 1 : 0;
        float rh = nav::bearingXY((float)((prevR.pts[j].lon - prevR.pts[i0].lon) * cos(W.lat * M_PI / 180)), (float)(prevR.pts[j].lat - prevR.pts[i0].lat));
        float dh = fabsf(fmodf(rh - (float)W.course + 540.f, 360.f) - 180.f);
        bool real = bd > 8 || dh > 100;
        printf("  tinh lai #%u: ly do %d (headMis %.0f m, minHd %.0f do, sDR %.0f / s %.0f), xe that cach tuyen truoc %.0f m, lech huong %.0f do -> %s\n", N->reroutes - rr, (int)N->lastCause, N->headMis, N->minHeadDiff, N->sDR, N->s, bd, dh, real ? "DUNG (xe da roi tuyen)" : "SAI");
        if (!real) falseRR++;
        prevR = N->route; lastRR = N->reroutes;
      }
      static int q = 0; if (getenv("DBG5") && ++q % 10 == 0) printf("    t=%u st=%d dR=%.1f ev=%.1f ww=%.1f s=%.0f adm=%u\n", W.t, N->state, N->dRoute, N->evidence, N->wrongWay, N->s, N->admCount);
      if (tLeave == 0 && distToR0((int32_t)(W.lat * 1e7), (int32_t)(W.lon * 1e7)) > 10.f) tLeave = W.t;
      if (!got && !shotB && tLeave && W.t - tLeave >= 1500) { shotB = true; W.shot("v6_04b_dang_di_sai"); }
      if (!got && N->reroutes > rr) { got = true; tGot = W.t; dStart0 = N->route.pts.empty() ? 1e9f : nav::distE7(N->route.pts[0].lat, N->route.pts[0].lon, (int32_t)(W.lat * 1e7), (int32_t)(W.lon * 1e7)); sDev = (W.t - tDev) / 1000.f * 9.0f; W.shot("v6_04_vua_tinh_lai"); }
      if (got && !shotC && W.t - tGot >= 4000) { shotC = true; W.shot("v6_04c_theo_tuyen_moi"); }
      if (getenv("DBG6") && got && (W.t - tGot) % 500 < 100) {
        auto& R = N->route; printf("    +%.1fs s=%.0f dR=%.1f minHd=%.0f course=%.0f next=%d dist=%.0f st=%d nPts=%zu tot=%.0f man0 s=%.0f ty=%d p0->car %.0f m p_end-car %.0f\n", (W.t-tGot)/1000.f, N->s, N->dRoute, N->minHeadDiff, W.course, N->nextMan, N->distToNext, N->state, R.pts.size(), R.total, R.man.empty()?-1.f:R.man[0].s, R.man.empty()?-1:R.man[0].type, nav::distE7(R.pts[0].lat,R.pts[0].lon,(int32_t)(W.lat*1e7),(int32_t)(W.lon*1e7)), nav::distE7(R.pts.back().lat,R.pts.back().lon,(int32_t)(W.lat*1e7),(int32_t)(W.lon*1e7)));
      }
      return false;
    });
    CHECK(got, "phai tinh lai duong khi di lech");
    // diem roi tuyen that = noi tuyen sai tach khoi tuyen cu: uoc bang khoang cach tu nga re
    printf("  tinh lai sau %.1f s / %.0f m ke tu nga re bi bo qua; %.1f s / %.0f m ke tu luc xe THAT SU roi tuyen (> 10 m)\n", (tGot - tDev) / 1000.f, sDev, (tGot - tLeave) / 1000.f, (tGot - tLeave) / 1000.f * 9.0f);
    CHECK(N->state == nav::NS_ON_ROUTE && N->route.valid(), "tuyen moi hop le");
    CHECK(dStart0 < 60, "tuyen moi bat dau ngay cho xe luc tinh lai (%.0f m)", dStart0);
    CHECK(falseRR == 0, "moi lan tinh lai deu do xe that su roi tuyen (sai %d)", falseRR);
    CHECK(N->destLat() == 108700000, "dich giu nguyen");
    W.run(1500);
    CHECK(W.phone.nav.state == nav::NS_ON_ROUTE, "app thay da co tuyen moi");
    printf("  thoi gian tinh lai uoc tinh tren ESP32-S3: %.0f ms\n", N->lastRouteMsEst);
  }

  printf("== 6. Nga xe -> dem lui 30 s -> cham TOI ON - HUY tren man hinh ==\n");
  W.speed = 0; W.run(2000);
  W.tiltDeg = 85; W.run(11500, [&] { return W.n1.sos().state() == SosState::Countdown; });
  CHECK(W.n1.sos().state() == SosState::Countdown, "node 1 phat hien nga");
  W.run(400);
  CHECK(W.n2->ui().page == ui::PG_SOS && W.n2->ui().sosState == 1, "man hinh tu bat trang SOS (page %d)", W.n2->ui().page);
  CHECK(strstr(W.n2->ui().contact, "0909123456") != nullptr, "trang SOS hien nguoi than (%s)", W.n2->ui().contact);
  W.run(2000); W.shot("v6_05_nga_xe");
  W.tx = 280; W.ty = 230; W.touchDown = true; uint32_t tc = W.t;
  W.run(1000, [&] { return W.n1.sos().state() == SosState::Cancelled; });
  uint32_t dtc = W.t - tc; W.touchDown = false;
  CHECK(W.n1.sos().state() == SosState::Cancelled, "cham HUY -> node 1 huy SOS");
  CHECK(dtc < 250, "huy trong < 250 ms ke tu luc cham (%u ms)", dtc);
  W.tiltDeg = 0; W.run(4000);
  CHECK(W.n2->ui().page == ui::PG_MAP, "3 s sau quay lai trang ban do");
  CHECK(W.phone.events[EVT_CANCELLED] >= 1, "app nhan su kien huy");

  printf("== 7. Nga xe, khong ai huy -> gui SOS qua app -> bao an toan tren man hinh ==\n");
  W.run(3000);
  W.tiltDeg = 85; W.run(11500, [&] { return W.n1.sos().state() == SosState::Countdown; });
  W.run(31000, [&] { return W.phone.sosReqCount > 0; });
  CHECK(W.phone.sosReqCount > 0 && W.phone.sosReq == 0, "app nhan yeu cau SOS (nga xe)");
  CHECK(W.phone.lastBikeBeforeSos > 0, "kem vi tri GPS cua xe");
  W.phone.send(F_SOS_ACK, {(uint8_t)W.phone.sosSeq, 0}); W.run(800);
  CHECK(W.n1.sos().state() == SosState::Sent, "da gui");
  CHECK(W.n2->ui().sosState == 2, "man hinh: da gui SOS");
  W.shot("v6_06_da_gui_sos");
  W.tap(280, 230); W.run(600);
  CHECK(W.n1.sos().state() == SosState::Idle, "cham TOI DA AN TOAN -> node 1 ve binh thuong");
  W.tiltDeg = 0; W.run(3000);

  printf("== 8. SOS chu dong: giu nut SOS 3 s ==\n");
  W.tx = 40; W.ty = 290; W.touchDown = true; W.run(1500); W.shot("v6_07_giu_sos");
  W.run(1700); W.touchDown = false; W.run(300);
  CHECK(W.n1.sos().state() == SosState::Countdown && W.n1.sos().reason() == 1, "giu 3,2 s -> SOS chu dong (dem 5 s)");
  W.tap(280, 230); W.run(300);
  CHECK(W.n1.sos().state() == SosState::Cancelled, "huy duoc");
  W.run(4000);
  // giu chi 1 s -> khong duoc kich
  W.tx = 40; W.ty = 290; W.touchDown = true; W.run(1000); W.touchDown = false; W.run(3000);
  CHECK(W.n1.sos().state() == SosState::Idle || W.n1.sos().state() == SosState::Cancelled, "giu 1 s khong kich SOS");

  printf("== 9. Dut cap CAN ==\n");
  W.run(2000);
  W.tiltDeg = 85; W.run(11500, [&] { return W.n1.sos().state() == SosState::Countdown; });
  W.bus.cut = true; W.bus.q.clear();
  bool backup = false; W.run(3000, [&] { backup |= W.h1.buzzer; return false; });
  CHECK(!W.n1.peerOk(W.t) && !W.n2->canPeerOk(W.t), "2 node deu biet mat CAN");
  CHECK(backup, "coi du phong duoi yen keu khi man hinh mat lien lac");
  W.run(500);
  CHECK(!W.n2->ui().canOk, "man hinh bao CAN do");
  CHECK(W.n2->ui().page == ui::PG_MAP || W.n2->ui().sosState == 0, "mat CAN qua 1,5 s: man hinh khong hien trang SOS cu (khong biet trang thai that)");
  W.bus.cut = false; W.run(1500);
  CHECK(W.n1.peerOk(W.t) && W.n2->canPeerOk(W.t), "cam lai cap -> tu ket noi lai");
  CHECK(W.n2->ui().page == ui::PG_SOS, "dong bo lai trang SOS sau khi noi lai");
  W.tap(280, 230); W.run(300); W.tiltDeg = 0;
  CHECK(W.n1.sos().state() == SosState::Cancelled, "huy sau khi noi lai");
  W.run(4000);
  // giu nut SOS roi dut cap giua chung -> node 1 khong bi "ket nut"
  W.tx = 40; W.ty = 290; W.touchDown = true; W.run(1000); W.bus.cut = true; W.bus.q.clear(); W.run(4000); W.bus.cut = false; W.touchDown = false; W.run(1000);
  CHECK(W.n1.sos().state() == SosState::Idle || W.n1.sos().state() == SosState::Cancelled, "dut cap luc dang giu SOS: khong tu kich SOS (%d)", (int)W.n1.sos().state());

  printf("== 10. Nhieu bus 5 %% mat khung ==\n");
  W.bus.loss = 0.05; W.phone.dest(9, 107880000, 1066750000, "Bệnh viện Chợ Rẫy, Nguyễn Chí Thanh, Chợ Lớn");
  W.run(4000, [&] { return W.phone.destAck >= 0; });
  CHECK(W.phone.destAck == 0, "diem den van toi duoc (gui lai nhieu manh) ack=%d", W.phone.destAck);
  W.run(3000); CHECK(W.n1.peerOk(W.t) && W.n2->canPeerOk(W.t), "heartbeat chiu duoc mat 5 %%");
  W.bus.loss = 0;

  printf("== 11. GPS mat 8 s (ham / cau vuot) ==\n");
  {
    nav::Route R1 = W.n2->navigator()->route; float s0 = W.n2->navigator()->s;
    uint32_t rr = W.n2->navigator()->reroutes;
    driveRoute(W, R1, s0, s0 + 300, 8.0f);
    W.gpsOn = false; float sOff = W.n2->navigator()->s;
    driveRoute(W, R1, sOff, sOff + 64, 8.0f);
    CHECK(W.n2->navigator()->state == nav::NS_NO_GPS && !W.n2->ui().gpsOk, "bao mat GPS");
    W.shot("v6_08_mat_gps");
    float sDr = W.n2->navigator()->s;
    CHECK(fabsf(sDr - (sOff + 64)) < 25, "chay mu theo tuyen (s = %.0f, that %.0f)", sDr, sOff + 64);
    W.gpsOn = true; driveRoute(W, R1, sOff + 64, sOff + 250, 8.0f);
    CHECK(W.n2->navigator()->state == nav::NS_ON_ROUTE && W.n2->navigator()->reroutes == rr, "co GPS lai: tiep tuc, khong tinh lai sai");
  }

  printf("== 12. Ban do thu 2 (Da Nang) + tu doi vung + xoa ban do cu ==\n");
  {
    // goi "dng" dung chung file voi TP.HCM nhung khung bao Da Nang: chi de kiem tra logic quan ly ban do
    std::string man; { FILE* f = fopen((std::string(pkg) + "/manifest.json").c_str(), "rb"); char b[4096]; size_t n = fread(b, 1, sizeof b, f); fclose(f); man.assign(b, n); }
    auto rep = [&](const std::string& a, const std::string& b) { size_t p = man.find(a); if (p != std::string::npos) man.replace(p, a.size(), b); };
    rep("\"id\": \"hcm\"", "\"id\": \"dng\""); rep("\"name\": \"TP. Hồ Chí Minh\"", "\"name\": \"Đà Nẵng\"");
    size_t b0 = man.find("\"bbox\""), b1 = man.find("]", b0);
    man.replace(b0, b1 - b0 + 1, "\"bbox\": [\n  15.90,\n  107.90,\n  16.20,\n  108.35\n ]");
    uint64_t freeBefore = W.store.freeBytes();
    W.store.cap = W.store.used() + 50000000ull;   // the gan day: chi con 50 MB
    int r2 = uploadMap(W, pkg, man.c_str(), nullptr, nullptr);
    CHECK(r2 == nav::ST_NO_SPACE, "the khong du cho -> tu choi truoc khi chep (%d)", r2);
    W.store.cap = 8000000000ull; (void)freeBefore;
    r2 = uploadMap(W, pkg, man.c_str(), nullptr, nullptr);
    CHECK(r2 == 0, "chep goi Da Nang (%d)", r2);
    CHECK(W.n2->store().count() == 2, "2 goi tren the");
    CHECK(!strcmp(W.n2->store().activeId(), "hcm"), "dang o TP.HCM: van dung goi hcm");
    W.tap(40, 240); W.tap(200, 50 + 3 * 53 + 20); W.run(200);
    CHECK(W.n2->ui().page == ui::PG_MAPS, "MENU > Ban do tren the nho");
    W.shot("v6_09_quan_ly_ban_do");
    // cham Xoa 1 lan -> hoi "Chac?"; cham lan 2 -> xoa
    int idx = W.n2->store().find("dng");
    W.tap(440, 76 + idx * 58 + 26); W.run(100);
    CHECK(W.n2->ui().confirmDel == idx && W.n2->store().count() == 2, "lan cham dau chi hoi xac nhan");
    W.shot("v6_10_xac_nhan_xoa");
    W.tap(440, 76 + idx * 58 + 26); W.run(300);
    CHECK(W.n2->store().count() == 1 && W.n2->store().find("dng") < 0, "cham lan 2 -> xoa Da Nang");
    CHECK(W.n2->package() != nullptr && W.n2->navigator()->route.valid(), "xoa goi KHONG dung -> van dan duong binh thuong");
    W.tap(440, 20);
    r2 = uploadMap(W, pkg, man.c_str(), nullptr, nullptr); CHECK(r2 == 0, "chep lai Da Nang");
    // ra Da Nang (khong co tuyen) -> tu chuyen goi
    W.phone.dest(3, 0, 0, "", 1); W.run(1500);
    W.setPos(160544000, 1082022000); W.run(12000);
    CHECK(!strcmp(W.n2->store().activeId(), "dng"), "xe o Da Nang -> tu dung goi Da Nang (%s)", W.n2->store().activeId());
    W.setPos(107725000, 1066980000); W.run(12000);
    CHECK(!strcmp(W.n2->store().activeId(), "hcm"), "ve TP.HCM -> tu dung lai goi hcm (%s)", W.n2->store().activeId());
    // app xoa goi Da Nang (thang truoc di Da Nang, thang nay o TP.HCM)
    W.phone.mapCmd(MAPCMD_DELETE, "dng"); W.run(2500);
    CHECK(W.n2->store().count() == 1 && W.phone.map.n_maps == 1, "app xoa Da Nang -> con 1 goi (app thay %d)", W.phone.map.n_maps);
    CHECK(!fs::exists(sd + "/maps/dng"), "thu muc da bi xoa that tren the");
  }

  printf("== 13. Xoa goi DANG DUNG trong luc dan duong ==\n");
  W.phone.dest(11, 108700000, 1068030000, "UIT"); W.run(2500, [&] { return W.phone.destAck >= 0; });
  CHECK(W.phone.destAck == 0, "dang dan duong");
  W.phone.mapCmd(MAPCMD_DELETE, "hcm"); W.run(2500);
  CHECK(W.n2->package() == nullptr && W.n2->navigator() == nullptr, "dong goi truoc khi xoa (khong doc file da xoa)");
  CHECK(W.phone.map.n_maps == 0 && W.phone.nav.state == 0, "app thay: 0 goi, khong dan duong");
  W.run(500); W.shot("v6_11_khong_ban_do");
  W.phone.dest(12, 108700000, 1068030000, "UIT"); W.run(2500, [&] { return W.phone.destAck >= 0; });
  CHECK(W.phone.destAck == 2, "gui diem den khi khong co ban do -> ma 2 (%d)", W.phone.destAck);
  int r3 = uploadMap(W, pkg, nullptr, nullptr, nullptr);
  CHECK(r3 == 0 && W.n2->package(), "chep lai TP.HCM");
  W.phone.dest(13, 160544000, 1082022000, "Cầu Rồng, Đà Nẵng"); W.run(2500, [&] { return W.phone.destAck >= 0; });
  CHECK(W.phone.destAck == 1, "dich ngoai ban do -> ma 1 (%d)", W.phone.destAck);

  printf("== 14. Chay het tuyen toi dich ==\n");
  W.phone.dest(14, 107880000, 1066750000, "Bệnh viện Chợ Rẫy"); W.run(2500, [&] { return W.phone.destAck >= 0; });
  {
    nav::Route R3 = W.n2->navigator()->route; uint32_t rr = W.n2->navigator()->reroutes;
    driveRoute(W, R3, 0, R3.total + 20, 9.0f, [&] { return W.n2->navigator()->state == nav::NS_ARRIVED; });
    W.run(2000);
    CHECK(W.n2->navigator()->state == nav::NS_ARRIVED, "toi dich (state %d)", W.n2->navigator()->state);
    CHECK(W.n2->navigator()->reroutes == rr, "khong tinh lai sai suot tuyen (%u)", W.n2->navigator()->reroutes - rr);
    W.shot("v6_12_toi_noi");
  }

  printf("== 16. Bang chi duong (app tinh san, man chi tra bang) ==\n");
  {
    StdFS pfs; nav::PageCache ppc; ppc.init(4096); nav::Package PP; PP.open(&pfs, pkg, &ppc);
    int32_t dla = 107769000, dlo = 1067009000;   // Ben Thanh
    std::vector<uint8_t> tb; bool okb = nav::buildDestTable(PP, dla, dlo, nav::Package::slotOf(1, 10, 0, PP.slotMin), tb);
    static nav::DestTable T; bool oka = okb && T.attach(tb.data(), tb.size());
    CHECK(oka && T.h.key == W.n2->package()->key(), "tao bang chi duong %.1f MB, cung ban ban do", tb.size() / 1e6);
    W.n2->cancelRoute(); W.run(300);
    nav::Navigator* N2 = W.n2->navigator();
    N2->table = &T; N2->allowSearch = false;
    nav::GpsFix f; f.t = W.t / 1000.0; f.valid = true; f.lat = (int32_t)(W.lat * 1e7); f.lon = (int32_t)(W.lon * 1e7); f.hacc = 5;
    bool ok = N2->setDestination(dla, dlo, f);
    CHECK(ok && N2->route.valid(), "dan duong tu bang: %.1f km, %zu chi dan", N2->route.total / 1000, N2->route.man.size());
    nav::Route R = N2->route; uint32_t rr0 = N2->reroutes;
    driveRoute(W, R, 0, 400, 9.0f);
    double c0 = W.course * M_PI / 180 + 1.2; W.speed = 9;
    for (int i = 0; i < 300 && N2->reroutes == rr0; i++) { W.run(100); W.lat += 0.9 * cos(c0) / 110574.0; W.lon += 0.9 * sin(c0) / (111320.0 * cos(W.lat * M_PI / 180)); W.course = (float)(c0 * 180 / M_PI); }
    CHECK(N2->reroutes > rr0 && N2->route.valid(), "di lech -> tuyen moi tu bang (%u lan)", N2->reroutes - rr0);
    N2->table = nullptr; N2->cancel();
    CHECK(!N2->setDestination(dla, dlo, f) && N2->failCode == 9, "khong co bang -> man KHONG tim duong");
    N2->allowSearch = true;
    W.shot("v6_13_bang_chi_duong");
  }

  printf("== 15. Dem + qua nhiet ==\n");
  W.h2.temp = 75; W.run(600); CHECK(W.h2.bl <= 40, "chip 75 do -> giam den nen <= 40 %% (%u)", W.h2.bl);
  W.h2.temp = 45; W.run(600);

  double secs = W.t / 1000.0;
  printf("\nTai bus CAN: %.0f khung/s, %.1f kbit/s = %.2f %% cua 500 kbit/s (trung binh %.0f s)\n", W.bus.frames / secs, W.bus.bits / secs / 1000, W.bus.bits / secs / 5000, secs);
  const app::Stats& S = W.n2->stats();
  printf("Node 2: CAN nhan %u (hong %u), gui %u (loi %u), tinh duong %u, tinh lai %u\n", S.canRx, S.canBad, S.canTx, S.canTxFail, S.routes, S.reroutes);
  printf("Node 1: CAN gui %u (loi %u), tu choi %u\n", W.n1.canTx(), W.n1.canTxFail(), W.n1.canRejected());
  printf("\nKET QUA: %d dat, %d loi\n", g_pass, g_fail);
  FILE* lf = fopen((std::string(W.shotDir) + "/list.txt").c_str(), "w"); for (auto& s : W.shots) fprintf(lf, "%s\n", s.c_str()); fclose(lf);
  return g_fail ? 1 : 0;
}
