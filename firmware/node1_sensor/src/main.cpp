#include <stdarg.h>
// =====================================================================
//  NODE 1 - BO CAM BIEN + CONG DIEN THOAI (ESP32-C3 SuperMini, duoi yen) - v6
//  GY-521/MPU6050 (I2C 400 kHz) · BLE NimBLE (FFE0/FFE1 nhu HC-08 cu) · CAN (TWAI + SN65HVD230) · coi du phong
//  Toan bo logic: lib/core/sensor_node.* (da chay gia lap 2 node + CAN + dien thoai: sim/v6/cosim_v6.cpp)
// =====================================================================
#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <esp_task_wdt.h>
#include "driver/twai.h"
#include "pins.h"
#include "sensor_node.h"

using namespace sm;
static Preferences prefs;
static SensorNode node;

// ------------------------------------------------------------------ MPU6050
namespace imu {
constexpr uint8_t ADDR = 0x68;
static void w(uint8_t r, uint8_t v) { Wire.beginTransmission(ADDR); Wire.write(r); Wire.write(v); Wire.endTransmission(); }
static bool begin() {
  Wire.beginTransmission(ADDR); if (Wire.endTransmission() != 0) return false;
  w(0x6B, 0x01);   // thuc day, dong ho tu PLL con quay X
  w(0x1A, 0x03);   // loc so 44 Hz: cat rung dong co / khung xe
  w(0x19, 9);      // 100 Hz
  w(0x1B, 0x18);   // +-2000 do/s
  w(0x1C, 0x18);   // +-16 g
  return true;
}
static bool read(Vec3& a, Vec3& g, float& temp) {
  Wire.beginTransmission(ADDR); Wire.write(0x3B); if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)ADDR, 14) != 14) return false;
  int16_t v[7]; for (auto& x : v) { x = (int16_t)(Wire.read() << 8); x |= Wire.read(); }
  a = {v[0] / 2048.f, v[1] / 2048.f, v[2] / 2048.f};
  temp = v[3] / 340.f + 36.53f;
  g = {v[4] / 16.4f, v[5] / 16.4f, v[6] / 16.4f};
  return true;
}
}  // namespace imu

// ------------------------------------------------------------------ BLE (NimBLE-Arduino 1.4.x)
static NimBLECharacteristic* chr = nullptr;
static volatile bool bleConn = false; static volatile uint16_t bleHandle = 0;
static uint8_t rxBuf[1024]; static volatile size_t rxHead = 0, rxTail = 0;   // vong dem: callback BLE -> loop()
static portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;

class SrvCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, ble_gap_conn_desc* d) override {
    bleConn = true; bleHandle = d->conn_handle;
    s->updateConnParams(d->conn_handle, 12, 24, 0, 400);   // 15-30 ms, timeout 4 s
  }
  void onDisconnect(NimBLEServer*) override { bleConn = false; NimBLEDevice::startAdvertising(); }
};
class ChrCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    std::string v = c->getValue();
    portENTER_CRITICAL(&rxMux);
    for (char ch : v) { size_t n = (rxHead + 1) % sizeof rxBuf; if (n == rxTail) break; rxBuf[rxHead] = (uint8_t)ch; rxHead = n; }
    portEXIT_CRITICAL(&rxMux);
  }
};

// ------------------------------------------------------------------ HAL cho SensorNode
class Hal : public SensorHal {
 public:
  void bleWrite(const uint8_t* d, size_t n) override {
    if (!chr || !bleConn) return;
    size_t mtu = NimBLEDevice::getServer()->getPeerMTU(bleHandle); size_t chunk = mtu > 23 ? mtu - 3 : 20; if (chunk > 180) chunk = 180;
    for (size_t o = 0; o < n; o += chunk) { chr->setValue(d + o, n - o < chunk ? n - o : chunk); chr->notify(); }
  }
  bool bleConnected() override { return bleConn; }
  bool canSend(const CanFrame& f) override {
    twai_message_t m = {}; m.identifier = f.id; m.data_length_code = f.len; memcpy(m.data, f.d, f.len);
    return twai_transmit(&m, 0) == ESP_OK;   // khong cho: hang doi day (mat day CAN) -> bao loi, logic tu xu ly
  }
  uint32_t deviceId() override { return (uint32_t)(ESP.getEfuseMac() >> 16); }   // 4 byte cuoi cua MAC
  void setBuzzer(bool on) override { digitalWrite(PIN_BUZZER, on); }
#ifdef NODE1_RGB_LED
  void setLed(bool on) override { neopixelWrite(PIN_LED, 0, on ? 24 : 0, 0); }   // DevKitM-1: LED RGB WS2812 o GPIO8
#else
  void setLed(bool on) override { digitalWrite(PIN_LED, !on); }                  // SuperMini: LED xanh, muc thap = sang
#endif
  uint32_t random32() override { return esp_random(); }
  void saveToken(const uint8_t* t, bool valid) override { uint8_t b[17]; memcpy(b, t, 16); b[16] = valid; prefs.putBytes("tok", b, 17); }
  void saveContact(uint8_t i, const Contact& c) override { char k[4] = {'c', (char)('0' + i), 0}; prefs.putBytes(k, &c, sizeof c); }
  void saveProfile(const Profile& p) override { prefs.putBytes("prof", &p, sizeof p); }
  void saveReference(const Vec3& g) override { prefs.putBytes("ref", &g, sizeof g); }
  void saveConfig(uint8_t cd, uint8_t s) override { uint8_t b[2] = {cd, s}; prefs.putBytes("cfg", b, 2); }
  void shutdown() override { digitalWrite(PIN_BUZZER, 0); esp_deep_sleep_start(); }   // het 12 V: ngu (dong ~ vai chuc uA)
} hal;

// ------------------------------------------------------------------ CAN (TWAI)
static uint32_t canRx = 0;
static bool canStart() {
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)PIN_CAN_TX, (gpio_num_t)PIN_CAN_RX, TWAI_MODE_NORMAL);
  g.tx_queue_len = 32; g.rx_queue_len = 64;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  return twai_driver_install(&g, &t, &f) == ESP_OK && twai_start() == ESP_OK;
}
static void canService() {
  twai_status_info_t st;
  if (twai_get_status_info(&st) == ESP_OK) {
    if (st.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery();   // dut / chap day: tu phuc hoi khi het loi
    else if (st.state == TWAI_STATE_STOPPED) twai_start();
  }
  twai_message_t m; uint32_t now = millis();
  while (twai_receive(&m, 0) == ESP_OK) {
    canRx++;
    if (m.extd || m.rtr) continue;
    CanFrame f; f.id = (uint16_t)m.identifier; f.len = m.data_length_code > 8 ? 8 : m.data_length_code; memcpy(f.d, m.data, f.len);
    node.onCan(now, f);
  }
}

static float readVin() {   // trung binh 8 mau, he so theo cau chia 100k/10k (+0,35 V sut ap diode 1N5822)
  uint32_t mv = 0; for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(PIN_VSEN);
  return mv / 8.f / 1000.f * (110.f / 10.f) + 0.35f;
}

// Log ra CA 2 cong USB-C cua bo XH-C3M: cong USB goc (Serial, USB-CDC) va cong COM (Serial0 = UART0 -> chip USB-UART)
static void logf(const char* fmt, ...) {
  char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  if (Serial) Serial.print(b);
  Serial0.print(b);
}

static void bleStart() {
  // Khoi dong lech pha: Bluetooth (hieu chinh song RF an dong vot ~300 mA) bat SAU khi node 2 da khoi dong xong (~6 s).
  // Chi 1 day sac du phong -> C3 -> cap mang: neu bat cung luc voi luc S3 + man khoi dong thi sut ap, S3 reset lien tuc.
  char name[24]; snprintf(name, sizeof name, "ManHinhXe-%04X", (unsigned)(hal.deviceId() & 0xFFFF));
  NimBLEDevice::init(name);
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);   // +9 dBm (toi da). Dung 2 nguon (S3 co cap rieng) nen khong lo sut ap
  NimBLEDevice::setMTU(185);
  NimBLEServer* srv = NimBLEDevice::createServer(); srv->setCallbacks(new SrvCb());
  NimBLEService* svc = srv->createService("FFE0");
  chr = svc->createCharacteristic("FFE1", NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY);
  chr->setCallbacks(new ChrCb());
  svc->start();
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising(); adv->addServiceUUID("FFE0"); adv->setScanResponse(true); adv->start();
  logf("[node1] BLE quang ba \"%s\"\n", name);
}

void setup() {
  pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, 0);
#ifdef NODE1_RGB_LED
  neopixelWrite(PIN_LED, 0, 0, 0);
#else
  pinMode(PIN_LED, OUTPUT); digitalWrite(PIN_LED, 1);
#endif
  Serial.begin(115200); Serial0.begin(115200);
#ifndef NODE1_USB_POWER
  analogSetPinAttenuation(PIN_VSEN, ADC_11db);
#endif
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL, 400000);
  prefs.begin("node1", false);
  bool imuOk = imu::begin();
  logf("[node1] MPU6050 %s\n", imuOk ? "OK" : "KHONG THAY - kiem tra day SDA/SCL, VCC 3V3");

  Vec3 ref{0, 0, 1};
  if (prefs.getBytes("ref", &ref, sizeof ref) != sizeof ref) {   // chua hieu chuan: trung binh 1 s luc khoi dong (xe dung thang)
    Vec3 s{0, 0, 0}, a, g; float tc; int n = 0;
    for (int i = 0; i < 100; i++) { if (imu::read(a, g, tc)) { s.x += a.x; s.y += a.y; s.z += a.z; n++; } delay(10); }
    if (n > 50) ref = {s.x / n, s.y / n, s.z / n};
  }
  FallConfig fc; uint8_t cfgb[2] = {cfg::SOS_COUNTDOWN_S, 1}; prefs.getBytes("cfg", cfgb, 2); fc.applySensitivity(cfgb[1]);
  node.begin(&hal, ref, fc);
  node.sos().setCountdown(cfgb[0]);
  uint8_t tok[17]; if (prefs.getBytes("tok", tok, 17) == 17) node.loadToken(tok, tok[16]);
  Profile p; if (prefs.getBytes("prof", &p, sizeof p) == sizeof p) node.loadProfile(p);
  for (uint8_t i = 0; i < 3; i++) { char k[4] = {'c', (char)('0' + i), 0}; Contact c; if (prefs.getBytes(k, &c, sizeof c) == sizeof c) node.loadContact(i, c); }

  logf("[node1] CAN %s\n", canStart() ? "OK 500 kbit/s" : "LOI khoi tao TWAI");

  esp_task_wdt_init(5, true); esp_task_wdt_add(nullptr);   // treo > 5 s -> tu khoi dong lai
}

void loop() {
  static uint32_t tImu = 0, tTick = 0, tVin = 0, tLog = 0; static Vec3 lastA{0, 0, 0}; static float vin = 13.f, tempC = 30.f;
  uint32_t now = millis();
  esp_task_wdt_reset();
  { static bool bleOn = false; if (!bleOn && now >= 8000) { bleOn = true; bleStart(); } }   // Bluetooth bat tre 8 s (xem bleStart)
  // byte tu dien thoai (callback BLE chay o task NimBLE) -> logic chay o loop() (1 luong, khong can khoa)
  uint8_t tmp[64]; size_t n = 0;
  portENTER_CRITICAL(&rxMux); while (rxTail != rxHead && n < sizeof tmp) { tmp[n++] = rxBuf[rxTail]; rxTail = (rxTail + 1) % sizeof rxBuf; } portEXIT_CRITICAL(&rxMux);
  if (n) node.onBleBytes(now, tmp, n);
  canService();
  if (now - tImu >= 10) {   // 100 Hz
    tImu = now; Vec3 a, g; float tc;
    if (imu::read(a, g, tc)) { node.onImu(now, a, g); tempC = tc; lastA = a; }
  }
  if (now - tLog >= 5000) {   // log kiem tra moi 5 s (chi khi co may tinh doc cong USB)
    tLog = now;
    {
      twai_status_info_t st{}; twai_get_status_info(&st);
      static const char* S[] = {"STOPPED", "RUNNING", "BUS_OFF", "RECOVERING"};
      logf("[node1] CAN %s nhan=%lu loiTX=%lu loiRX=%lu chuaGui=%lu guiHong=%lu loiBus=%lu | gia toc x=%.2f y=%.2f z=%.2f g | %.1f C\n",
                    S[st.state & 3], (unsigned long)canRx, (unsigned long)st.tx_error_counter, (unsigned long)st.rx_error_counter,
                    (unsigned long)st.msgs_to_tx, (unsigned long)st.tx_failed_count, (unsigned long)st.bus_error_count,
                    lastA.x, lastA.y, lastA.z, tempC);
    }
  }
#ifndef NODE1_USB_POWER
  if (now - tVin >= 200) { tVin = now; vin = vin * 0.7f + readVin() * 0.3f; }
#endif
  if (now - tTick >= 10) { tTick = now; SensorInputs in; in.vin = vin; in.temp_c = tempC;
#ifdef NODE1_USB_POWER
    in.usbPower = true;   // nguon 5 V tu sac du phong: khong co cau chia do ap, khong tu ngu khi "mat 12 V"
#endif
    node.tick(now, in); }
  delay(1);
}
