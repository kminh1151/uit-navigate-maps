// =====================================================================
//  NODE 2 - MAN HINH DAN DUONG (ESP32-S3 N16R8, tren tay lai) - v6
//  Man 4" ST7796S 480x320 + cam ung XPT2046 + the nho · GPS ATGM336H 10 Hz hoac NEO-6M 5 Hz · CAN (TWAI + SN65HVD230)
//  Ban do + tim duong + tinh lai duong: OFFLINE hoan toan tren the nho (khong phu thuoc dien thoai / Bluetooth).
//  Toan bo logic: lib/app/node2_app.* (da chay gia lap 2 node + CAN + dien thoai tren ban do TP.HCM that).
// =====================================================================
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include "driver/twai.h"
#include "pins.h"
#include "lgfx_conf.h"
#include "sdfs.h"
#include "node2_app.h"
#include "nmea.h"
#include "web.h"

using namespace sm;
static LGFX lcd;
static SPIClass sdSpi(HSPI);
static Preferences prefs;
static SdReadFS rfs; static SdStoreFS sfs;
static nav::PageCache cache;
static app::Node2App* A = nullptr;
static NmeaParser nmea;
static uint16_t* fb = nullptr;            // khung hinh 480x320 RGB565 trong PSRAM (300 KB)
static ui::Canvas canvas;
// Nhat ky CHI ra cong COM (chip CH343, UART0). Da thu ghi them ra cong USB thuong (USB-CDC) nhung khi cam laptop
// ma khong mo cong doc log thi chuong trinh bi ket (man dung o "Khong co the nho") -> bo.
#define LOG Serial
// false = KHONG dung the nho (da thao module): ban do chi lay tu flash trong (LittleFS). Mai test the: doi thanh true.
static constexpr bool USE_SD = true;
static bool sdOk = false, wifiUp = false;

// ------------------------------------------------------------------ HAL cho Node2App
class Hal : public app::Hal {
 public:
  bool canSend(const CanFrame& f) override {
    twai_message_t m = {}; m.identifier = f.id; m.data_length_code = f.len; memcpy(m.data, f.d, f.len);
    return twai_transmit(&m, 0) == ESP_OK;
  }
  void setBuzzer(bool on) override { digitalWrite(PIN_BUZZER, on); }
  // Den nen: app dat muc dich, fadeBacklight() trong loop() chuyen tu tu (1 % moi 25 ms, PWM 12 bit) -> khong giat
  // Co the nho: khoa den nen 100 % (dong DC, khong bam xung) - xung PWM 5 kHz lam gon ap ray -> the nho treo (log 26/12)
  bool blLock = false;
  void setBacklight(uint8_t pct) override { blTarget = blLock ? 100 : pct; }
  // Tran do sang that: 100 % tren giao dien = BL_MAX_PCT % PWM. Nguon di qua 2 diot (C3 5Vout -> S3 5Vin) khong
  // kham noi den nen 100 % (~100 mA) + S3 -> sut ap, chop/reset. Cam them cap USB thang vao S3 thi co the dat 100.
  float BL_MAX_PCT = 100.f;   // 100 khi S3 co cap USB rieng. Vua bi reset do SUT AP (chi 1 day qua cap mang) -> tu ha 60 cho lan chay nay
  float blTarget = 100, blCur = 100;
  void fadeBacklight(uint32_t dtMs) {
    float step = dtMs * 0.04f, d = blTarget - blCur;   // 1 % moi 25 ms (nhu ban on dinh truoc day)
    blCur += d > step ? step : d < -step ? -step : d;
    static uint32_t last = 0xFFFFFFFF; uint32_t duty = (uint32_t)(blCur * 40.95f * BL_MAX_PCT / 100.f + 0.5f);
    if (duty != last) { last = duty; ledcWrite(0, duty); }
  }
  void setWifi(bool on, const char* ssid, const char* pass) override {
    if (on) {
      WiFi.mode(WIFI_AP); WiFi.softAP(ssid, pass, 6, 0, 2);   // kenh 6, toi da 2 may
      WiFi.setTxPower(WIFI_POWER_15dBm);
      web::server.begin(); wifiUp = true;
      LOG.printf("[wifi] bat %s / %s  http://%s\n", ssid, pass, WiFi.softAPIP().toString().c_str());
    } else {
      web::server.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_OFF); wifiUp = false;
      LOG.println("[wifi] tat");
    }
  }
  int wifiClients() override { return wifiUp ? WiFi.softAPgetStationNum() : 0; }
  uint32_t random32() override { return esp_random(); }
  uint16_t chipSuffix() override { uint64_t m = ESP.getEfuseMac(); return (uint16_t)((m >> 32) & 0xFFFF); }
  void saveSettings(const app::Settings& s) override { prefs.putBytes("set", &s, sizeof s); }
  void saveRecents(const app::Recent* r, int n) override { prefs.putBytes("rec", r, sizeof(app::Recent) * n); prefs.putUChar("nrec", (uint8_t)n); }
  float chipTempC() override { return temperatureRead(); }
  void busy(const char* m) override;
} hal;

// ------------------------------------------------------------------ GPS
static void gpsSend(const char* body) { char b[64]; size_t n = pcasCommand(body, b, sizeof b); Serial1.write((const uint8_t*)b, n); Serial1.flush(); delay(60); }
static void ubxSend(size_t n, const uint8_t* b) { Serial1.write(b, n); Serial1.flush(); delay(60); }
static void gpsInit() {
  // Chay voi CA HAI loai module, tu nhan biet khong can chinh code:
  //  * ATGM336H (chip CASIC AT6558, GPS + BeiDou): lenh chu $PCAS..., toi 10 Hz
  //  * NEO-6M / NEO-M8N (u-blox): lenh nhi phan UBX, NEO-6M toi da 5 Hz, chi GPS
  // Moi module bo qua lenh cua loai kia. Ca hai mac dinh 9600 baud -> doi sang 115200 roi dat tan so + cau NMEA.
  Serial1.setRxBufferSize(8192);   // tinh duong lan dau ~1-2 s: van khong tran cau NMEA
  uint8_t u[64];
  Serial1.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
  gpsSend("PCAS01,5");                                  // ATGM: 115200 baud
  ubxSend(ubxCfgPrt115200(u, sizeof u), u);             // u-blox: 115200 baud
  Serial1.end(); Serial1.begin(115200, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
  ubxSend(ubxCfgPrt115200(u, sizeof u), u);             // da o 115200 tu truoc (khoi dong nong): gui lai cho chac
  gpsSend("PCAS04,3");                                  // ATGM: GPS + BeiDou (mac dinh cua module; bo GLONASS cho on dinh)
  gpsSend("PCAS03,1,0,1,10,1,0,0,0,0,0,,,0,0");         // ATGM: GGA, GSA, RMC moi nghiem + GSV 1 lan/10 nghiem (log so ve tinh thay duoc)
  gpsSend("PCAS02,100");                                // ATGM: 10 Hz
  for (uint8_t id : {0x01, 0x05}) ubxSend(ubxCfgMsgOff(id, u, sizeof u), u);   // u-blox: tat GLL, VTG (giu GSV: log so ve tinh thay duoc)
  { uint8_t g[11] = {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x03, 5, 0, 0};   // u-blox: BAT GSV 1 lan / 5 nghiem (1 Hz)
    for (int i = 2; i < 9; i++) { g[9] += g[i]; g[10] += g[9]; } ubxSend(sizeof g, g); }
  ubxSend(ubxCfgNav5Automotive(u, sizeof u), u);        // u-blox: mo hinh xe chay tren duong
  ubxSend(ubxCfgRate(200, u, sizeof u), u);             // u-blox: 5 Hz (NEO-M8N lam duoc 10 Hz nhung 5 Hz la du)
}

// ------------------------------------------------------------------ CAN
static bool canStart() {
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)PIN_CAN_TX, (gpio_num_t)PIN_CAN_RX, TWAI_MODE_NORMAL);
  g.tx_queue_len = 32; g.rx_queue_len = 64;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  return twai_driver_install(&g, &t, &f) == ESP_OK && twai_start() == ESP_OK;
}
static uint32_t canRxN = 0, touchDownN = 0; static int ldrMvLast = 0;
static void canService(uint32_t now) {
  twai_status_info_t st;
  if (twai_get_status_info(&st) == ESP_OK) {
    if (st.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery();
    else if (st.state == TWAI_STATE_STOPPED) twai_start();
  }
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
    canRxN++;
    if (m.extd || m.rtr) continue;
    CanFrame f; f.id = (uint16_t)m.identifier; f.len = m.data_length_code > 8 ? 8 : m.data_length_code; memcpy(f.d, m.data, f.len);
    A->onCan(now, f);
  }
}

// ------------------------------------------------------------------ man hinh
// Chi day ra man cac dai 16 dong DA DOI (so bang ma bam FNV). Man dung yen -> gan nhu khong day gi -> bot tai nguon
// theo nhip 3-8 hinh/s (tai dao dong qua 2 diot lam den nen sang-toi nhe) va bot nong. pushDirty=false -> day lai het.
static const int BAND = 16;
static uint32_t bandHash[ui::SCR_H / BAND]; static bool pushValid = false;
static void push() {
  for (int y = 0; y < ui::SCR_H; y += BAND) {
    const uint32_t* p = (const uint32_t*)(fb + y * ui::SCR_W); uint32_t h = 2166136261u;
    for (int i = 0, n = ui::SCR_W * BAND / 2; i < n; i++) h = (h ^ p[i]) * 16777619u;
    if (!pushValid || h != bandHash[y / BAND]) { bandHash[y / BAND] = h; lcd.pushImage(0, y, ui::SCR_W, BAND, (const lgfx::rgb565_t*)(fb + y * ui::SCR_W)); }
  }
  pushValid = true;
}
void Hal::busy(const char* m) { ui::drawBusy(canvas, m); push(); esp_task_wdt_reset(); }
static void wdtFeed() { esp_task_wdt_reset(); }
static void splash(const char* t, const char* a, const char* b) { ui::drawSplash(canvas, t, a, b, false); push(); }

static void touchCalibrate(bool force) {
  uint16_t cal[8];
  if (!force && prefs.getBytes("tcal2", cal, sizeof cal) == sizeof cal) { lcd.setTouchCalibrate(cal); return; }
  // Thu cam ung 8 s truoc khi hieu chinh: hien so doc tho len man + Serial -> biet 5 day T_ co tin hieu khong
  lcd.fillScreen(TFT_BLACK); lcd.setTextColor(TFT_WHITE, TFT_BLACK); lcd.setTextSize(2);
  lcd.drawString("THU CAM UNG 8 giay: an manh vao man", 10, 10);
  lcd.drawString("n=1 va so thay doi = cam ung tot", 10, 40);
  uint32_t t1 = millis(); int hits = 0;
  while (millis() - t1 < 8000) {
    lgfx::touch_point_t r; int n = lcd.getTouchRaw(&r, 1);
    char b[64]; snprintf(b, sizeof b, "n=%d x=%4d y=%4d z=%4d    ", n, n ? r.x : 0, n ? r.y : 0, n ? r.size : 0);
    lcd.drawString(b, 10, 100); LOG.printf("[touch] %s\n", b); if (n) hits++;
    delay(100);
  }
  LOG.printf("[touch] thay cham %d/80 lan\n", hits);
  splash("Hiệu chỉnh cảm ứng", "Chạm CHÍNH XÁC vào đầu mũi tên ở 4 góc", "dùng đầu bút hoặc móng tay");
  delay(1500);
  lcd.fillScreen(TFT_BLACK);
  lcd.calibrateTouch(cal, TFT_WHITE, TFT_BLACK, 24);
  prefs.putBytes("tcal2", cal, sizeof cal);
}



void setup() {
  // Khoi dong mem: tat den nen NGAY (den nen 4" an ~100 mA). Bat 100 % luc S3 vua khoi dong + man + PSRAM cung luc
  // -> sut ap qua 2 diot (C3 5Vout, S3 5Vin) -> S3 reset lien tuc (man trang - tat). Den nen tang dan sau khi da chay on.
  pinMode(PIN_LCD_BL, OUTPUT); digitalWrite(PIN_LCD_BL, 0);
  const bool brownout = esp_reset_reason() == ESP_RST_BROWNOUT;
  // Khoi dong mem: 1,2 s dau chay 80 MHz, khong lam gi -> de tu nguon va C3 khoi dong xong roi moi khoi dong man/PSRAM nang
  setCpuFrequencyMhz(80); while (millis() < 1200) delay(10); setCpuFrequencyMhz(240);
  if (brownout) hal.BL_MAX_PCT = 60.f;   // lan truoc sut ap -> nguon yeu: giam den nen de khong reset lai
  // Den RGB (WS2812) tren bo S3 (GPIO48, ban khac GPIO38): khong dung -> tat han. Khong tat thi nhieu luc cap dien co the lam no sang ngau nhien
  neopixelWrite(48, 0, 0, 0); neopixelWrite(38, 0, 0, 0);
  Serial.begin(115200);
  if (brownout) LOG.println("[nguon] LAN TRUOC BI SUT AP -> den nen toi da 60% (cam them cap USB vao S3 de sang 100%)");
  pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, 0);
  // PWM den nen 5 kHz (19,5 kHz o 12 bit vuot gioi han bo chia LEDC -> den nen khong bat duoc, da tra lai)
  ledcSetup(0, 5000, 12); ledcAttachPin(PIN_LCD_BL, 0); ledcWrite(0, 0);
  hal.blCur = 0;
  analogSetPinAttenuation(PIN_LDR, ADC_11db);
  prefs.begin("node2", false);

  lcd.init(); lcd.setRotation(1);   // ngang 480x320; man lap nguoc thi doi 3
  fb = (uint16_t*)heap_caps_malloc(ui::SCR_W * ui::SCR_H * 2, MALLOC_CAP_SPIRAM);
  canvas.init(fb, ui::SCR_W, ui::SCR_H);
  splash("Màn hình dẫn đường v6", "Đang khởi động...", "Giữ tay trên màn hình để hiệu chỉnh cảm ứng");
  delay(200);
  // KHOI DONG MEM (giu nguyen ban da chay on): 0 -> 35 % trong 0,4 s, loop() tang tiep. Bat thang 100 % lam sut ap luc cap nguon -> S3 khoi dong lai lien tuc (den trang, man khong len).
  for (int i = 1; i <= 35; i++) { hal.blCur = i; ledcWrite(0, (uint32_t)(i * 40.95f * hal.BL_MAX_PCT / 100.f)); delay(12); }
  // giu tay tren man 2 s luc khoi dong = hieu chinh lai cam ung
  uint32_t t0 = millis(); bool held = true; lgfx::touch_point_t tp;
  while (millis() - t0 < 1500) { if (!lcd.getTouchRaw(&tp, 1)) held = false; delay(20); }
  touchCalibrate(held); pushValid = false;
  // THE NHO GAN SAU KHI DEN NEN DA LEN HAN 100 % (DC, het bam xung) va on dinh 0,3 s: lan truoc the doc duoc luc den tat,
  // nhung treo ngay khi den nen bat dau bam xung 35 % (Select Failed, phai rut dien moi het).
  if (USE_SD) { for (int i = 36; i <= 100; i++) { hal.blCur = i; ledcWrite(0, (uint32_t)(i * 40.95f * hal.BL_MAX_PCT / 100.f + 0.5f)); delay(25); }
    hal.blTarget = 100; delay(300); }
  sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  // Thu the nho nhieu lan, ha dan toc do: day jumper dai + nguon qua cap mang -> lan dau hay hut (f_mount failed).
  // 32 file mo cung luc: goi ban do giu ~12 file MO SUOT + quet thu muc/manifest khi vao menu (mac dinh SD chi cho 5). 25 MHz doc sai du lieu tren breadboard.
  { static const uint32_t F[] = {4000000, 4000000, 4000000, 4000000, 1000000, 1000000, 1000000, 1000000};
    for (int i = 0; USE_SD && i < 8 && !sdOk; i++) {
      if (i) { SD.end(); delay(300); }
      if (i == 4) LOG.println("[sd] 4 lan dau hut -> ha toc do 1 MHz");
      sdOk = SD.begin(PIN_SD_CS, sdSpi, F[i], "/sd", 32);
      if (sdOk) LOG.printf("[sd] nhan the o lan thu %d (%lu kHz)\n", i + 1, (unsigned long)(F[i] / 1000));
    } }
  if (sdOk) { hal.blLock = true; hal.blTarget = 100; LOG.println("[sd] khoa den nen 100 % (khong bam xung) de the on dinh"); }

  if (!sdOk) {
    // Khong co the -> dung bo nho flash trong (LittleFS, phan vung "spiffs"): ban do nho nap tu laptop bang
    // "pio run -e node2 -t uploadfs" (thu muc data/), hoac tai qua app nhu voi the (chi vua vung nho, vd quan 12)
    SD.end();
    if (LittleFS.begin(true, "/littlefs", 32, "spiffs")) {
      store::useFlash();
      splash("Không có thẻ nhớ", "Dùng bản đồ trong bộ nhớ trong ESP32 (vùng nhỏ)", "Nạp từ laptop: pio run -e node2 -t uploadfs"); delay(1500);
    } else {
      splash("Không đọc được thẻ nhớ", "Kiểm tra thẻ microSD (FAT32, <= 32 GB) đã cắm chặt", "Vẫn chạy được SOS; dẫn đường cần thẻ nhớ"); delay(3000);
    }
  }
  LOG.printf("[sd] %s %llu MB\n", sdOk ? "OK" : store::flash ? "KHONG CO THE -> FLASH TRONG" : "LOI", store::total() / 1000000ull);
  if (sdOk) {   // kiem tra noi dung the: thu muc /maps va kich thuoc tung file
    File d = SD.open("/maps");
    if (!d || !d.isDirectory()) LOG.println("[sd] KHONG THAY thu muc /maps");
    else for (File e = d.openNextFile(); e; e = d.openNextFile()) {
      LOG.printf("[sd]  /maps: %s %s %u\n", e.name(), e.isDirectory() ? "<thu muc>" : "", (unsigned)e.size());
      if (e.isDirectory()) { char q[48]; snprintf(q, sizeof q, "/maps/%s", strrchr(e.name(), '/') ? strrchr(e.name(), '/') + 1 : e.name());
        File d2 = SD.open(q); for (File g = d2.openNextFile(); g; g = d2.openNextFile()) { LOG.printf("[sd]    %s %u\n", g.name(), (unsigned)g.size()); g.close(); } d2.close(); }
      e.close();
    }
  }

  // Bo dem trang ban do theo PSRAM that: N16R8 (8 MB) -> 3 MB; N8R2 (2 MB, chiu 85 do C) -> 0,75 MB + bang bam nho hon
  uint32_t psram = ESP.getPsramSize();
  uint32_t pages = psram >= 6000000 ? 768 : psram >= 1800000 ? 192 : 96;
  if (psram < 6000000) app::Node2App::routerBits = 14;
  if (!cache.init(pages)) LOG.println("[mem] khong cap phat duoc bo dem ban do (PSRAM?)");
  LOG.printf("[mem] PSRAM %u KB -> bo dem ban do %u trang 4 KB\n", psram / 1024, pages);
  app::Settings s; prefs.getBytes("set", &s, sizeof s);
  // Ban diem luu tren the: XOA danh sach diem den cu luu trong chip (1 lan), khong dung nua
  app::Recent rec[app::Node2App::MAX_RECENT]; int nrec = 0;
  if (prefs.isKey("nrec")) { prefs.remove("rec"); prefs.remove("nrec"); }
  app::Node2App::allowSearch = false;   // chip KHONG tinh duong: chi dan toi diem 1-10 (bang chi duong app tinh san, tren the)
  app::Node2App::routerBits = 8;        // khong tim duong -> bang bam nho, nhuong PSRAM cho bang chi duong (~2 MB)
  A = new app::Node2App(&rfs, &sfs, &cache);
  A->begin(&hal, s, rec, nrec);
  {   // chan doan doc goi ban do (tung buoc nhu MapStore) -> log
    static char js[3072]; struct Ctx { int n; char names[4][16]; } cx{0, {}};
    LOG.printf("[map] exists(/maps)=%d\n", (int)sfs.exists("/maps"));
    sfs.listDirs("/maps", [](const char* n, void* u) { Ctx* c = (Ctx*)u; if (c->n < 4) snprintf(c->names[c->n++], 16, "%s", n); }, &cx);
    LOG.printf("[map] thu muc con: %d\n", cx.n);
    for (int i = 0; i < cx.n; i++) {
      char p2[64]; snprintf(p2, sizeof p2, "/maps/%s/manifest.json", cx.names[i]);
      bool ok = sfs.readText(p2, js, sizeof js);
      LOG.printf("[map]  '%s' validId=%d readText=%d len=%u\n", cx.names[i], (int)nav::MapStore::validId(cx.names[i]), (int)ok, (unsigned)strlen(js));
      if (!ok) continue;
      nav::MapInfo mi; char nm[nav::MapStore::MAX_FILES][24]; uint32_t sz[nav::MapStore::MAX_FILES], cr[nav::MapStore::MAX_FILES]; int nf = 0;
      bool pm = nav::MapStore::parseManifest(js, mi, nm, sz, cr, nf);
      LOG.printf("[map]  parseManifest=%d id=%s nf=%d\n", (int)pm, mi.id, nf);
      for (int k = 0; k < nf; k++) { snprintf(p2, sizeof p2, "/maps/%s/%s", cx.names[i], nm[k]);
        uint64_t fsz = sfs.fileSize(p2); if (fsz != sz[k]) LOG.printf("[map]   SAI KICH THUOC %s: the=%llu manifest=%u\n", nm[k], fsz, (unsigned)sz[k]); }
      LOG.printf("[map]  head: %.60s\n", js);
    }
  }
  web::begin(A);
  gpsInit();
  LOG.printf("[can] %s\n", canStart() ? "OK 500 kbit/s" : "LOI khoi tao TWAI");
  LOG.printf("[mem] PSRAM con %u KB, RAM trong con %u KB\n", ESP.getFreePsram() / 1024, ESP.getFreeHeap() / 1024);
  esp_task_wdt_init(8, true); esp_task_wdt_add(nullptr);
  nav::g_navClock = [] { return millis() / 1000.0; };
  nav::g_navBusy = [](bool reroute) { if (reroute) hal.busy("Đang tính lại đường..."); };
  nav::g_ioHook = wdtFeed;   // tinh duong dai tren the nho (doc nhieu) khong bi watchdog khoi dong lai   // tinh duong lau nhat ~2 s; treo > 8 s -> khoi dong lai
}

void loop() {
  static uint32_t tTouch = 0, tTick = 0, tLdr = 0, tFrame = 0, ldrSum = 0; static int ldrN = 0; static ui::Page lastPage = ui::PG_MAP;
  uint32_t now = millis();
  esp_task_wdt_reset();
  // GPS: doc het byte co san (moi cau RMC = 1 chu ky dinh vi)
  static uint32_t gpsBytes = 0, tGpsLog = 0;
  if (now - tGpsLog >= 5000) {   // log GPS moi 5 s: 0 byte = day TX/RX hoac nguon GPS hong; co cau ma khong fix = cho troi thoang
    tGpsLog = now; const auto& g = nmea.data();
    LOG.printf("[gps] %u byte/5s, cau tot %u, loi %u, fix %s, %u ve tinh, hdop %.1f\n", gpsBytes, nmea.good(), nmea.bad(), g.fix ? "CO" : "chua", g.sats, g.hdop);
    gpsBytes = 0;
  }
  // GSV (ve tinh NHIN THAY, chua chac dung duoc): bat song chua? -> biet loi do ang-ten / cho dat hay do tre
  // Moi he ve tinh (GPS = GP, BeiDou = BD/GB, GLONASS = GL...) gui nhom GSV rieng -> dem rieng tung he roi cong lai.
  static char gl[96]; static uint8_t gn = 0;
  static int gsvView = 0, gsvSig = 0, gsvMax = 0, gsvStrong = 0;
  static uint8_t tSig[6], tStrong[6], tView[6], tMax[6]; static uint32_t tAt[6]; static int accSig = 0, accStrong = 0, accMax = 0;
  auto gsvLine = [&](char c) {
    if (c == '$') { gn = 0; }
    if (c == '\n' || c == '\r') {
      gl[gn] = 0;
      if (gn > 10 && gl[3] == 'G' && gl[4] == 'S' && gl[5] == 'V') {   // $xxGSV,tong,so,view,(prn,el,az,snr)x4
        int ti = gl[2] == 'P' ? 0 : (gl[2] == 'D' || gl[1] == 'B' || gl[2] == 'B') ? 1 : gl[2] == 'L' ? 2 : gl[2] == 'A' ? 3 : gl[2] == 'N' ? 4 : 5;
        const char* f[24]; int nf = 0; f[nf++] = gl;
        for (char* q = gl; *q && nf < 24; q++) if (*q == ',' || *q == '*') { *q = 0; f[nf++] = q + 1; }
        if (nf > 3) { int msg = atoi(f[2]); if (msg == 1) { accSig = accStrong = accMax = 0; }
          for (int k = 7; k < nf; k += 4) { int snr = f[k][0] ? atoi(f[k]) : 0; if (snr > 0) { accSig++; if (snr >= 25) accStrong++; if (snr > accMax) accMax = snr; } }
          if (msg == atoi(f[1])) {   // het nhom cua he nay
            tSig[ti] = accSig; tStrong[ti] = accStrong; tMax[ti] = accMax; tView[ti] = atoi(f[3]); tAt[ti] = millis() | 1;
            gsvSig = gsvStrong = gsvMax = gsvView = 0; uint32_t nowm = millis();
            for (int i = 0; i < 6; i++) if (tAt[i] && nowm - tAt[i] < 5000) { gsvSig += tSig[i]; gsvStrong += tStrong[i]; gsvView += tView[i]; if (tMax[i] > gsvMax) gsvMax = tMax[i]; }
            A->setSky(gsvSig, gsvStrong);
          } }
      }
      gn = 0; return;
    }
    if (gn < sizeof gl - 1) gl[gn++] = c;
  };
  if (tGpsLog == now) {   // kiem tra tong: CAN, quang tro, den nen, cam ung, node 1
    twai_status_info_t cs{}; twai_get_status_info(&cs); const auto& u = A->ui();
    LOG.printf("[n2] CAN nhan=%lu loiTX=%lu loiRX=%lu loiBus=%lu node1=%s nghieng=%d | quang tro %d mV | den nen %.0f%% | cham man %lu lan | %s\n",
                  (unsigned long)canRxN, (unsigned long)cs.tx_error_counter, (unsigned long)cs.rx_error_counter, (unsigned long)cs.bus_error_count,
                  u.canOk ? "CO" : "MAT", u.tiltDeg, ldrMvLast, hal.blCur, (unsigned long)touchDownN, u.menu[3] ? u.menu[3] : "-");
  }
  if (tGpsLog == now) LOG.printf("[gps] nhin thay %d ve tinh, %d co song, %d song manh >= 25 dB (manh nhat %d dB; can >= 4 song manh moi co vi tri)\n", gsvView, gsvSig, gsvStrong, gsvMax);
  while (Serial1.available()) if (char ch = (char)Serial1.read(); gsvLine(ch), gpsBytes++, nmea.feed(ch)) {
    uint32_t t0 = micros(); A->onGps(millis(), nmea.data()); uint32_t us = micros() - t0;
    if (A->navigator() && (A->navigator()->events & (nav::EV_ROUTE_NEW | nav::EV_REROUTED)))   // do THAT tren chip (so voi uoc tinh)
      LOG.printf("[perf] %s: %u ms (uoc tinh %.0f ms)\n", (A->navigator()->events & nav::EV_REROUTED) ? "tinh lai duong" : "tinh duong", us / 1000, A->navigator()->lastRouteMsEst);
  }
  // The nho: rot giua chung, hoac luc bat may khong nhan (nguon yeu) -> thu gan lai moi 3 s.
  // Khong dong vao den nen (tat/bat lam man chop). Toi da 5 lan.
  {
    static uint32_t tSd = 0; static uint16_t sdTry = 0;
    if (USE_SD && now - tSd >= (sdTry < 5 ? 3000u : 10000u) && now > 6000) {   // 5 lan dau moi 3 s, sau do moi 10 s (cam the bat ky luc nao)
      tSd = now;
      bool lost = sdOk && !SD.exists("/maps");
      if (lost || !sdOk) {
        sdTry++;
        if (lost) { LOG.println("[sd] mat the -> gan lai"); A->beforeCommit(A->store().activeId()); }
        else if (sdTry % 10 == 1) LOG.printf("[sd] chua co the -> thu gan (lan %u)\n", sdTry);
        SD.end(); delay(50);
        bool ok = SD.begin(PIN_SD_CS, sdSpi, 4000000, "/sd", 32) || (SD.end(), delay(100), SD.begin(PIN_SD_CS, sdSpi, 1000000, "/sd", 32));
        if (ok) {
          if (store::flash) { LittleFS.end(); store::useSD(); }
          sdOk = true; sdTry = 0;
          LOG.printf("[sd] gan the OK %llu MB\n", SD.totalBytes() / 1000000ull);
          A->afterStoreChange();
        } else if (lost) { sdOk = false; LOG.println("[sd] gan lai that bai, thu lai sau 3 s"); }
      }
    }
  }
  // Luoi an toan: luc cam nguon, den nen + BLE node 1 (giay ~8) lam sut ap ray 5 V -> chip man hinh co the tu reset
  // va "dong bang" o hinh cu (vd man "Khong co the nho") trong khi S3 van chay. Khoi tao lai man 1 lan o giay thu 9.
  { static bool lcdRe = false;
    if (!lcdRe && now >= 9000) { lcdRe = true; lcd.init(); lcd.setRotation(1); touchCalibrate(false); pushValid = false; tFrame = 0;
      LOG.println("[lcd] khoi tao lai man hinh (chong dong bang sau sut ap luc khoi dong)"); } }
  canService(now);
  if (now - tTouch >= 20) {   // 50 Hz
    tTouch = now; lgfx::touch_point_t tp; bool raw = false;
    {   // Loc nhieu cam ung dien tro: doc 5 mau lien tiep, can >= 3 mau co an, lay TRUNG VI;
        // cac mau lech nhau qua 30 px (an hoi, ngon tay dang truot, nhieu tu day dai) thi bo ca lan doc
      int16_t xs[5], ys[5]; int n = 0;
      for (int k = 0; k < 5; k++) { lgfx::touch_point_t q; if (lcd.getTouch(&q, 1) > 0) { xs[n] = q.x; ys[n] = q.y; n++; } }
      if (n >= 3) {
        for (int i = 1; i < n; i++) for (int j = i; j > 0 && xs[j] < xs[j - 1]; j--) { int16_t v = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = v; }
        for (int i = 1; i < n; i++) for (int j = i; j > 0 && ys[j] < ys[j - 1]; j--) { int16_t v = ys[j]; ys[j] = ys[j - 1]; ys[j - 1] = v; }
        int q1 = n / 4, q3 = n - 1 - n / 4;
        if (xs[q3] - xs[q1] <= 30 && ys[q3] - ys[q1] <= 30) { raw = true; tp.x = xs[n / 2]; tp.y = ys[n / 2]; }
      }
    }
    // Chong rung: cam ung dien tro hay "nha" gia 1-2 mau khi luc an yeu -> bam 2 lan / mat bam.
    // Chi coi la nha tay khi khong cham lien tuc >= 60 ms; trong luc do giu toa do cuoi.
    static uint32_t tLastDown = 0; static int16_t lx = 0, ly = 0;
    if (raw) { tLastDown = now; lx = tp.x; ly = tp.y; } else { tp.x = lx; tp.y = ly; }
    bool down = raw || (tLastDown && now - tLastDown < 60);
    { static bool wasDown = false; if (down && !wasDown) touchDownN++; wasDown = down; }
    A->onTouch(now, down, tp.x, tp.y);
  }
  // Quang tro: doc moi 20 ms, trung binh 10 lan (= 200 ms, tron 10 chu ky den 50 Hz) -> den phong nhap nhay khong anh huong
  if (now - tLdr >= 20) { tLdr = now; ldrSum += analogReadMilliVolts(PIN_LDR); ldrN++; }
  if (ldrN >= 10) { int mv = ldrSum / ldrN; ldrMvLast = mv; ldrSum = 0; ldrN = 0; A->onAmbient((uint8_t)constrain(mv / 30, 0, 100)); }   // 0..3 V -> 0..100
  { static uint32_t tFade = 0; if (now - tFade >= 10) { hal.fadeBacklight(now - tFade); tFade = now; } }
  if (now - tTick >= 20) { tTick = now; A->tick(now); }
  if (wifiUp) web::server.handleClient();
  // ve: 8 hinh/s khi xe chay / dang cham, 3 hinh/s khi dung yen; doi trang -> ve ngay
  const ui::UiState& u = A->ui();
  uint32_t period = (u.speedKmh > 3 || u.pressed >= 0 || u.pressCode >= 0 || u.sosState) ? 125 : 333;
  static int lastPress = -1; static uint8_t lastTap = 0;
  // cham / nha tay / doi trang -> ve NGAY (phan hoi tuc thi), con lai theo nhip
  if (now - tFrame >= period || u.page != lastPage || u.pressCode != lastPress || u.tapSeq != lastTap) {
    tFrame = now; lastPage = u.page; lastPress = u.pressCode; lastTap = u.tapSeq;
    static uint32_t sumDraw = 0, sumPush = 0, nf = 0, tLog = 0;
    uint32_t t0 = micros(); ui::drawScreen(canvas, A->package(), u);
    uint32_t t1 = micros(); push();   // 480x320x16 bit @ 40 MHz ~ 62 ms
    sumDraw += t1 - t0; sumPush += micros() - t1; nf++;
    if (now - tLog >= 10000) {   // nhat ky hieu nang moi 10 s (xem bang: pio device monitor)
      tLog = now; nav::PageCache& pc = cache;
      LOG.printf("[perf] ve %u ms, day ra man %u ms /khung; bo dem ban do trung %u%%; nhiet chip %.0f C; RAM %u KB\n",
                    sumDraw / nf / 1000, sumPush / nf / 1000, pc.hits + pc.misses ? 100 * pc.hits / (pc.hits + pc.misses) : 0,
                    temperatureRead(), ESP.getFreeHeap() / 1024);
      sumDraw = sumPush = nf = 0; pc.resetStats();
    }
  }
  delay(1);
}
