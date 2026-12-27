#include "sensor_node.h"
#include "util.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace sm {

void SensorNode::begin(SensorHal* hal, const Vec3& ref, const FallConfig& fc) {
  hal_ = hal; fc_ = fc;
  det_.begin(fc_, ref);
  sos_.begin(this);
  pair_code_ = hal_ ? 100000 + hal_->random32() % 900000 : 123456;
}

void SensorNode::loadToken(const uint8_t* tok, bool valid) { memcpy(token_, tok, TOKEN_LEN); token_valid_ = valid; }
void SensorNode::setClock(uint32_t epoch_utc, int16_t tz, uint32_t now) { epoch_ = epoch_utc; epoch_ms_ = now; tz_ = tz; time_ok_ = true; t_c_time_ = 0; }

void SensorNode::unpair() {
  token_valid_ = false; authed_ = false; if (hal_) hal_->saveToken(token_, false);
  pair_code_ = 100000 + (hal_ ? hal_->random32() : 7) % 900000;
}

// ------------------------------------------------------------------ dien thoai (BLE)
void SensorNode::onAuth(const uint8_t* tok, bool has_code, uint32_t code) {
  uint8_t r;
  if (token_valid_ && memcmp(tok, token_, TOKEN_LEN) == 0) r = AUTH_OK;
  else if (has_code && pair_code_ && code == pair_code_) {
    memcpy(token_, tok, TOKEN_LEN); token_valid_ = true; r = AUTH_OK;
    if (hal_) hal_->saveToken(token_, true);
  } else if (has_code) {
    r = AUTH_BAD_CODE;
    if (++bad_codes_ >= 5 && hal_) { pair_code_ = 100000 + hal_->random32() % 900000; bad_codes_ = 0; }   // chong do ma
  } else r = AUTH_NEED_CODE;
  authed_ = (r == AUTH_OK);
  if (authed_) { bad_codes_ = 0; mapst_new_ = navst_new_ = wifi_new_ = true; for (int i = 0; i < 40; i++) if (mapItems_[i][1]) mapItemPend_ |= 1ull << i; }
  uint8_t b[8]; bleRaw(b, buildAuthResult(b, sizeof(b), r));
  t_c_pair_ = 0;
}

void SensorNode::onTime(uint32_t epoch, int16_t tz) { if (authed_) setClock(epoch, tz, now_); }

void SensorNode::onDest(const DestReq& d) {
  if (!authed_) return;
  dest_ = d; dest_pending_ = true; dest_tries_ = 0; t_dest_ = 0;   // gui o canTx(), cho DEST_ACK, toi da 3 lan
}

void SensorNode::onMapCmd(uint8_t cmd, const char* region) {
  if (!authed_) return;
  can(packMapCmd(cmd, region));
}

void SensorNode::onTun(const uint8_t* p, uint8_t len) {
  if (!authed_ || len == 0 || len > MF_MAX) return;
  uint8_t nx = (uint8_t)((tunTail_ + 1) % TUNQ); if (nx == tunHead_) return;   // day: bo (app tu gui lai khi khong duoc xac nhan)
  tunQ_[tunTail_][0] = len; memcpy(tunQ_[tunTail_] + 1, p, len); tunTail_ = nx;
}

void SensorNode::onContact(uint8_t i, const Contact& c) {
  if (!authed_ || i >= 3) return;
  contacts_[i] = c; if (hal_) hal_->saveContact(i, c);
  if (i == 0) info_dirty_ = true;
}

void SensorNode::onProfile(const Profile& p) {
  if (!authed_) return;
  profile_ = p; if (hal_) hal_->saveProfile(p);
  info_dirty_ = true;
}

void SensorNode::onCommand(uint8_t cmd) {
  if (!authed_) return;
  switch (cmd) {
    case CMD_CANCEL: sos_.onRemoteCancel(now_); break;
    case CMD_TEST_FALL: sos_.onFall(now_); break;
    case CMD_SAFE: sos_.onRemoteSafe(now_); break;
    case CMD_MANUAL_SOS: sos_.onRemoteManual(now_); break;
    case CMD_CALIBRATE: {   // xe dung tren chan chong giua, nen phang
      Vec3 g = det_.gravity();
      if (vnorm(g) > 0.9f && vnorm(g) < 1.1f) { det_.setReference(g); if (hal_) hal_->saveReference(g); }
      break;
    }
    case CMD_UNPAIR: unpair(); break;
  }
}

void SensorNode::onConfig(uint8_t cd, uint8_t sens) {
  if (!authed_) return;
  sos_.setCountdown(cd);
  fc_.applySensitivity(sens);
  det_.setConfig(fc_);
  if (hal_) hal_->saveConfig(cd, sens);
}

void SensorNode::sendSosRequest(uint8_t seq, uint8_t reason) {
  uint8_t b[20];
  // Vi tri GPS cua XE gui kem ngay truoc yeu cau SOS (app dung neu GPS dien thoai kem hon / dien thoai roi xa xe)
  if (bikeGpsOk(now_)) ble(b, buildBike(b, sizeof(b), gps_.lat, gps_.lon, speed_kmh_, gps_.sats, gps_.fixq));
  ble(b, buildSosReq(b, sizeof(b), seq, reason));
}

bool SensorNode::sendLteSms(uint8_t) {
  if (!hal_) return false;
  int32_t la = 0, lo = 0; bool ok_loc = false;
  if (bikeGpsOk(now_)) { la = gps_.lat; lo = gps_.lon; ok_loc = true; }
  else if (loc_.valid) { la = loc_.lat_e7; lo = loc_.lng_e7; ok_loc = true; }
  char txt[200];
  const char* title = profile_.title ? "Chị" : "Anh";
  if (ok_loc)
    snprintf(txt, sizeof(txt), "%s %s có khả năng đang gặp tai nạn tại vị trí https://maps.google.com/?q=%s%ld.%07ld,%s%ld.%07ld",
             title, profile_.name, la < 0 ? "-" : "", labs(la / 10000000), labs(la % 10000000),
             lo < 0 ? "-" : "", labs(lo / 10000000), labs(lo % 10000000));
  else snprintf(txt, sizeof(txt), "%s %s có khả năng đang gặp tai nạn (chưa có vị trí GPS).", title, profile_.name);
  bool ok = false;
  for (auto& c : contacts_) if (c.phone[0]) ok |= hal_->lteSendSms(c.phone, txt);
  return ok;
}

// ------------------------------------------------------------------ cam bien
void SensorNode::onImu(uint32_t t, const Vec3& a, const Vec3& w) {
  now_ = t;
  updateSpeed(t);
  bool fell = det_.update(t, a, w, speed_ok_, speed_kmh_);
  if (fell && armed_) sos_.onFall(t);
  // Toc do quay quanh truc dung (chieu gyro len vecto trong luc) -> node 2 dung de giu huong khi mat GPS (ham Thu Thiem...)
  Vec3 g = det_.gravity(); float gn = vnorm(g);
  if (gn > 0.5f) { yaw_acc_ += (w.x * g.x + w.y * g.y + w.z * g.z) / gn; yaw_n_++; }
  if (yaw_n_ >= 4) {   // 100 Hz / 4 = 25 Hz
    // gia toc ke do vecto HUONG LEN khi dung yen -> quay quanh truc len duong = re TRAI; huong la ban tang khi re PHAI -> doi dau
    float y = -yaw_acc_ / yaw_n_ * 100.f; yaw_acc_ = 0; yaw_n_ = 0;
    if (y > 29999) y = 29999; if (y < -29999) y = -29999;
    can(packImu((int16_t)y, imu_seq_++));
  }
}

void SensorNode::updateSpeed(uint32_t t) {
  // Uu tien GPS cua xe (node 2, 10 Hz, anten tren dau xe); du phong GPS dien thoai (F_LOC) neu man hinh mat
  if (bikeGpsOk(t)) { uint32_t k = (gps_.speed_cms * 36u + 500u) / 1000u; speed_kmh_ = (uint8_t)(k > 255 ? 255 : k); speed_ok_ = true; }
  else if (authed_ && loc_.valid && t - t_loc_ < 5000) { speed_kmh_ = loc_.speed_kmh; speed_ok_ = true; }
  else { speed_ok_ = false; speed_kmh_ = 0; }
}

// ------------------------------------------------------------------ CAN tu node 2
void SensorNode::onCan(uint32_t t, const CanFrame& f) {
  now_ = t;
  switch (f.id) {
    case canid::HB2: { CanHb2 h; if (unpackHb2(f, h)) t_peer_ = t ? t : 1; else can_rej_++; return; }
    case canid::SOS_CMD: {
      CanSosCmd c; if (!unpackSosCmd(f, c)) { can_rej_++; return; }
      t_btn_rx_ = t;
      if (c.level != btn_level_) { btn_level_ = c.level; sos_.onButtonLevel(t, btn_level_); }
      else if (c.level) sos_.onButtonLevel(t, true);            // giu song -> SosController tinh giu 3 s
      if (c.cmd && c.seq != last_cmd_seq_) {                    // node 2 gui lap 3 lan -> chi thuc hien 1 lan
        last_cmd_seq_ = c.seq;
        if (c.cmd == SOSCMD_CANCEL) sos_.onLocalCancel(t);
        else if (c.cmd == SOSCMD_SAFE) sos_.onRemoteSafe(t);
        else if (c.cmd == SOSCMD_ZERO) {   // nguoi lai bam o do nghieng tren man: hop dat sao thi coi do la xe dung thang
          Vec3 g = det_.gravity();
          if (vnorm(g) > 0.9f && vnorm(g) < 1.1f) { det_.setReference(g); if (hal_) hal_->saveReference(g); }
        }
      }
      return;
    }
    case canid::GPS_POS: { CanGps g = gps_; if (unpackGpsPos(f, g)) { gps_.lat = g.lat; gps_.lon = g.lon; } else can_rej_++; return; }
    case canid::GPS_MOT: {
      CanGps g = gps_; if (!unpackGpsMot(f, g)) { can_rej_++; return; }
      gps_ = g; t_gps_ = t ? t : 1; return;
    }
    case canid::NAV_STAT: {
      CanNavStat n; if (!unpackNavStat(f, n)) return;
      if (memcmp(&n, &navst_, sizeof n)) navst_new_ = true;
      navst_ = n; return;
    }
    case canid::MAP_STAT: {
      CanMapStat m; if (!unpackMapStat(f, m)) return;
      if (memcmp(&m, &mapst_, sizeof m)) mapst_new_ = true;
      mapst_ = m; return;
    }
    case canid::MAP_ITEM: {
      if (f.len < 8 || f.d[0] >= 40) return;
      if (memcmp(mapItems_[f.d[0]], f.d, 8)) { memcpy(mapItems_[f.d[0]], f.d, 8); mapItemPend_ |= 1ull << f.d[0]; }
      return;
    }
    case canid::WIFI_CRED: {
      CanWifi w; if (!unpackWifi(f, w)) { can_rej_++; return; }
      if (w.on != wifi_.on || w.suffix != wifi_.suffix || strcmp(w.pass, wifi_.pass)) wifi_new_ = true;
      wifi_ = w; return;
    }
    case canid::TUN_UP: {
      if (tunUp_.feed(f, t)) { uint8_t b[MF_MAX + 8]; ble(b, buildTunUp(b, sizeof b, tunUp_.data(), (uint8_t)tunUp_.size())); }
      return;
    }
    case canid::DEST_ACK: {
      if (f.len < 2) return;
      if (dest_pending_ && (uint8_t)(dest_tid_ - f.d[0]) < 3) {   // tra loi cho 1 trong 3 lan gui (man hinh tinh duong cham)
        dest_pending_ = false;
        uint8_t b[8]; ble(b, buildDestAck(b, sizeof(b), dest_.tid, f.d[1]));
      }
      return;
    }
    default: return;
  }
}

static bool due(uint32_t& last, uint32_t t, uint32_t period) {
  if (last == 0 || t - last >= period) { last = t ? t : 1; return true; }
  return false;
}

void SensorNode::tick(uint32_t t, const SensorInputs& in) {
  now_ = t; if (!t_boot_) t_boot_ = t ? t : 1;
  temp_c_ = in.temp_c; vin_ = in.vin;
  updateSpeed(t);
  bool conn = hal_ && hal_->bleConnected();
  if (conn && !ble_was_) t_conn_ = t;
  if (!conn && ble_was_) { authed_ = false; parser_.reset(); t_c_pair_ = 0; }
  ble_was_ = conn;

  // Nut SOS tren man hinh: qua 600 ms khong nghe -> coi nhu da nha (dut cap CAN khong lam "ket nut")
  if (btn_level_ && t - t_btn_rx_ > CAN_BTN_STALE_MS) { btn_level_ = false; sos_.onButtonLevel(t, false); }

  bool link = conn && authed_;
  sos_.tick(t, det_.upright(), speed_ok_, speed_kmh_, link);

  SosState s = sos_.state();
  if (s == SosState::Cancelled && last_sos_ != SosState::Cancelled) { det_.reset(); armed_ = !rearm_after_upright; t_upright_ = 0; }
  if (!armed_) {
    if (det_.upright()) { if (!t_upright_) t_upright_ = t; if (t - t_upright_ >= 2000) armed_ = true; }
    else { t_upright_ = 0; det_.reset(); }
  }
  if (s == SosState::Idle && last_sos_ == SosState::Sent) det_.reset();
  if (s != last_sos_) t_c_sos_ = 0;           // trang thai doi -> bao node 2 ngay
  last_sos_ = s;

  // Mat nguon 12 V (tat khoa) ma khong co dau hieu tai nan -> ngu sau 8 s
  bool lost = !in.usbPower && in.vin < cfg::VIN_LOST_V;
  if (lost && !power_lost_) t_power_lost_ = t;
  power_lost_ = lost;
  if (lost && s == SosState::Idle && det_.state() == FallState::Normal && !det_.recentImpact(t) && t - t_power_lost_ > 8000 && hal_) hal_->shutdown();

  // Coi du phong: chi keu khi mat lien lac voi node 2 (coi chinh nam o man hinh tren tay lai)
  if (hal_) { hal_->setBuzzer(!peerOk(t) && sos_.alertOn(t)); hal_->setLed(link ? true : (t / 500) % 2); }

  if (link) {
    uint8_t b[24];
    if (t - t_status_ >= 500) {
      t_status_ = t;
      uint8_t flags = FLAG_LINK | (power_lost_ ? FLAG_POWER_LOST : 0) | (in.temp_c >= cfg::OVERHEAT_DIM_C ? FLAG_OVERHEAT : 0) |
                      (lteAvailable() ? FLAG_LTE : 0) | (navst_.state == 1 || navst_.state == 2 || navst_.state == 3 ? FLAG_NAV : 0) |
                      (peerOk(t) ? FLAG_DISP_OK : 0);
      float tl = det_.tiltDeg(); if (tl > 180) tl = 180;
      ble(b, buildStatus(b, sizeof(b), (uint8_t)s, (uint8_t)sos_.secondsLeft(t), (uint8_t)tl, (int8_t)in.temp_c, flags,
                         (uint8_t)(in.usbPower ? 0 : (in.vin * 10 > 255 ? 255 : in.vin * 10))));
    }
    if (t - t_gps_ble_ >= 1000) {   // vi tri xe 1 Hz -> app hien "xe dang o dau", dung cho SOS
      t_gps_ble_ = t;
      bool ok = bikeGpsOk(t);
      ble(b, buildBike(b, sizeof(b), ok ? gps_.lat : 0, ok ? gps_.lon : 0, speed_kmh_, gps_.sats, ok ? gps_.fixq : 0));
    }
    if (navst_new_) { navst_new_ = false; uint8_t r[8]; CanFrame f = packNavStat(navst_); memcpy(r, f.d, 8); ble(b, buildRaw8(b, sizeof(b), F_NAVSTAT, r)); }
    if (wifi_new_) {
      wifi_new_ = false; char ssid[24]; snprintf(ssid, sizeof ssid, "ManHinhXe-%04X", wifi_.suffix);
      uint8_t w[64]; ble(w, buildWifi(w, sizeof w, wifi_.on, ssid, wifi_.on ? wifi_.pass : ""));
    }
    if (mapst_new_) { mapst_new_ = false; uint8_t r[8]; CanFrame f = packMapStat(mapst_); memcpy(r, f.d, 8); ble(b, buildRaw8(b, sizeof(b), F_MAPSTAT, r)); }
    for (int i = 0, sent = 0; i < 40 && sent < 4 && mapItemPend_; i++) if (mapItemPend_ & (1ull << i)) {   // toi da 4 khung / lan
      mapItemPend_ &= ~(1ull << i); sent++; ble(b, buildRaw8(b, sizeof(b), F_MAPITEM, mapItems_[i]));
    }
  }
  canTx(t);
}

void SensorNode::canTx(uint32_t t) {
  // heartbeat 5 Hz
  if (due(t_c_hb_, t, 200)) {
    CanHb1 h; h.id = hal_ ? hal_->deviceId() : 0; h.uptime_s = (uint16_t)((t - t_boot_) / 1000);
    h.flags = (uint8_t)((hal_ && hal_->bleConnected() ? 1 : 0) | (authed_ ? 2 : 0)); h.fw = 6;
    can(packHb1(h));
  }
  // SOS: 4 Hz, va ngay khi doi trang thai
  if (due(t_c_sos_, t, 250)) {
    CanSos m; m.state = (uint8_t)sos_.state(); m.secs_left = (uint8_t)sos_.secondsLeft(t); m.reason = sos_.reason();
    m.cancel = (uint8_t)sos_.cancelReason();
    if (sos_.state() == SosState::Sent && time_ok_) {
      uint8_t d, mo, wd; uint16_t y; uint32_t ls = epoch_ + (sos_.sentAtMs() - epoch_ms_) / 1000 + tz_ * 60;
      civilFromEpoch(ls, m.sent_hh, m.sent_mm, d, mo, y, wd);
    }
    m.flags = (uint8_t)((hal_ && hal_->bleConnected() && authed_ ? 1 : 0) | (sos_.sentViaLte() ? 2 : 0));
    m.seq = sos_seq_++;
    can(packSos(m));
  }
  if (due(t_c_sensor_, t, 200)) {
    CanSensor m; float tl = det_.tiltDeg(); m.tilt = (uint8_t)(tl > 180 ? 180 : tl); m.temp = (int8_t)temp_c_;
    m.vin_dv = (uint8_t)(vin_ * 10 > 255 ? 255 : vin_ * 10); m.fall_state = (uint8_t)det_.state();
    m.flags = (uint8_t)((hal_ && hal_->bleConnected() && authed_ ? 1 : 0) | (power_lost_ ? 4 : 0) | (temp_c_ >= cfg::OVERHEAT_DIM_C ? 8 : 0));
    can(packSensor(m));
  }
  if (due(t_c_time_, t, 1000)) {
    CanTime m; m.valid = time_ok_; m.tz_min = tz_; m.epoch_utc = time_ok_ ? epoch_ + (t - epoch_ms_) / 1000 : 0;
    can(packTime(m));
  }
  if (due(t_c_pair_, t, 1000)) {
    CanPair m; bool conn = hal_ && hal_->bleConnected();
    m.mode = conn && !authed_ && t - t_conn_ > 1500 ? 1 : 0;   // app co token se xac thuc truoc 1,5 s
    m.code = m.mode ? pair_code_ : 0;
    can(packPair(m));
  }
  // Nguoi than 1 + chu xe: khi doi va nhac lai moi 10 s (man SOS cua node 2 hien "Se gui cho: ...")
  if (info_dirty_ || due(t_c_info_, t, 10000)) {
    if (info_dirty_) t_c_info_ = t ? t : 1;
    info_dirty_ = false;
    ContactMsg c; strncpy(c.name, contacts_[0].name, 31); strncpy(c.phone, contacts_[0].phone, 15);
    strncpy(c.owner, profile_.name, 31); c.blood = profile_.blood;
    uint8_t buf[MF_MAX]; size_t n = encodeContact(c, buf, sizeof buf);
    CanFrame fr[16]; size_t k = mfSplit(canid::CONTACT, ++contact_tid_, buf, n, fr, 16);
    for (size_t i = 0; i < k; i++) can(fr[i]);
  }
  if (tunHead_ != tunTail_ && (t_tun_ == 0 || t - t_tun_ >= 40)) {
    t_tun_ = t ? t : 1; tun_tid_++;
    CanFrame fr[16]; size_t k = mfSplit(canid::TUN_DN, tun_tid_, tunQ_[tunHead_] + 1, tunQ_[tunHead_][0], fr, 16);
    for (size_t i = 0; i < k; i++) can(fr[i]);
    tunHead_ = (uint8_t)((tunHead_ + 1) % TUNQ);
  }
  // Diem den tu app: gui nhieu manh, cho DEST_ACK 500 ms, toi da 3 lan
  if (dest_pending_ && (t_dest_ == 0 || t - t_dest_ >= 500)) {
    if (dest_tries_ >= 3) {   // da gui 3 lan: cho toi 25 s (man hinh tu tinh duong mat 10-20 s) roi moi bao khong tra loi
      if (t - t_dest_ >= 25000) { dest_pending_ = false; uint8_t b[8]; ble(b, buildDestAck(b, sizeof(b), dest_.tid, 4)); }
    } else {
      dest_tries_++; t_dest_ = t ? t : 1; dest_tid_ = (uint8_t)(dest_tid_ + 1);
      DestMsg d; d.lat = dest_.lat_e7; d.lon = dest_.lon_e7; d.flags = dest_.flags; strncpy(d.name, dest_.name, sizeof d.name - 1);
      uint8_t buf[MF_MAX]; size_t n = encodeDest(d, buf, sizeof buf);
      CanFrame fr[16]; size_t k = mfSplit(canid::DEST, dest_tid_, buf, n, fr, 16);
      for (size_t i = 0; i < k; i++) can(fr[i]);
    }
  }
}

}  // namespace sm
