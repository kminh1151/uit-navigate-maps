#include "node2_app.h"
#include "../core/config.h"
#include "../core/sos_controller.h"
#include "../nav/geo.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "../nav/mem.h"

namespace app {
using namespace sm;
using ui::UiState;

int Node2App::routerBits = 15;
bool Node2App::allowSearch = true;
Node2App::~Node2App() { closePkg(); }

void Node2App::begin(Hal* hal, const Settings& s, const Recent* rec, int nrec) {
  hal_ = hal; set_ = s;
  nrec_ = 0; for (int i = 0; i < nrec && i < MAX_RECENT; i++) rec_[nrec_++] = rec[i];
  store_.begin(sfs_);
  openActive();
  ui_.zoom = 2;
}

// ------------------------------------------------------------------ goi ban do
void Node2App::closePkg() {
  freeTable(); confirmSlot_ = -1; for (auto& sl : slots_) sl = DestSlot();
  if (nav_) { delete nav_; nav_ = nullptr; }
  if (router_) { delete router_; router_ = nullptr; }
  if (pkg_) { pkg_->close(); delete pkg_; pkg_ = nullptr; }
  pkgOpen_ = false; pkgId_[0] = 0;
}

void Node2App::openActive() {
  closePkg();
  const char* id = store_.activeId();
  if (!id[0]) return;
  char dir[48]; store_.dirOf(id, dir, sizeof dir);
  pkg_ = new nav::Package;
  if (!pkg_->open(rfs_, dir, cache_)) { pkg_->close(); delete pkg_; pkg_ = nullptr; toast("Bản đồ hỏng - hãy chép lại từ app", 5000); return; }
  router_ = new nav::Router(*pkg_, (uint32_t)routerBits);
  nav_ = new nav::Navigator(*pkg_, *router_);
  nav_->allowSearch = allowSearch;     // tren chip: chi dung bang chi duong (lech duong = tra bang, tuc thi)
  pkgOpen_ = true; snprintf(pkgId_, sizeof pkgId_, "%s", id);
  if (t_slot_) nav_->setSlot(t_slot_);
  loadSlots();
}

void Node2App::beforeCommit(const char* id) { if (pkgOpen_ && !strcmp(pkgId_, id)) closePkg(); }

void Node2App::afterStoreChange() {
  store_.refresh();
  if (!pkgOpen_ || strcmp(pkgId_, store_.activeId())) {
    bool hadRoute = nav_ && nav_->route.valid(); int32_t dl = hadRoute ? nav_->destLat() : 0, dn = hadRoute ? nav_->destLon() : 0;
    openActive();
    if (hadRoute && nav_ && allowSearch) startRoute(dl, dn, nullptr);
    else if (hadRoute) toast("Thẻ nhớ vừa thay đổi\nBấm ĐIỂM để chọn lại điểm đến", 4000);   // cap nhat ban do cung vung khi dang chay: tinh lai tuyen
  }
  mapStat(t_, true);
}

// Tu doi vung: xe ra khoi vung ban do dang dung (vd tu TP.HCM xuong Can Tho) ma the nho co goi phu vung moi.
void Node2App::autoSelectMap() {
  if (!gpsOk_ || (nav_ && nav_->route.valid())) return;
  int ai = store_.activeIndex();
  if (ai >= 0 && store_.at(ai).contains(gps_.lat, gps_.lon, 20000)) return;   // con trong vung (+2 km)
  int k = store_.findCovering(gps_.lat, gps_.lon);
  if (k < 0 || k == ai) return;
  char id[8]; snprintf(id, sizeof id, "%s", store_.at(k).id);
  store_.setActive(id); openActive();
  snprintf(toastBuf_, sizeof toastBuf_, "Đã chuyển sang bản đồ %s", store_.at(store_.find(id)).name); toast(toastBuf_, 4000);
  mapStat(t_, true);
}

// ------------------------------------------------------------------ dan duong
nav::GpsFix Node2App::lastFix() const {
  nav::GpsFix f; f.t = t_ / 1000.0; f.valid = gpsOk_; f.lat = gps_.lat; f.lon = gps_.lon;
  f.speed = gps_.speed_ms; f.course = gps_.course; f.hacc = gps_.hdop * 2.5f < 2.5f ? 2.5f : gps_.hdop * 2.5f;
  return f;
}

// ------------------------------------------------------------------ 10 diem den tren the
// list.txt: moi dong "so<TAB>lat_e7<TAB>lon_e7<TAB>ten" (so 1..10). Bang: dest/01.tbl .. dest/10.tbl
void Node2App::loadSlots() {
  for (auto& s : slots_) s = DestSlot();
  if (!pkgOpen_ || !rfs_) return;
  char dir[48], p[72]; store_.dirOf(pkgId_, dir, sizeof dir); snprintf(p, sizeof p, "%s/dest/list.txt", dir);
  nav::IFile* f = rfs_->open(p); if (!f) return;
  uint32_t n = f->size(); if (n > 8192) n = 8192;
  static char buf[8193]; bool ok = f->read(0, buf, n); rfs_->close(f); if (!ok) return; buf[n] = 0;
  for (char* line = strtok(buf, "\n"); line; line = strtok(nullptr, "\n")) {
    int k = 0; long la = 0, lo = 0; char nm[64] = "";
    char* t1 = strchr(line, '\t'); if (!t1) continue; k = atoi(line);
    char* t2 = strchr(t1 + 1, '\t'); if (!t2) continue; la = atol(t1 + 1);
    char* t3 = strchr(t2 + 1, '\t'); if (!t3) continue; lo = atol(t2 + 1);
    snprintf(nm, sizeof nm, "%s", t3 + 1); char* r = strchr(nm, '\r'); if (r) *r = 0;
    if (k < 1 || k > 10 || !nm[0]) continue;
    DestSlot& s = slots_[k - 1]; s.has = true; s.lat = (int32_t)la; s.lon = (int32_t)lo; snprintf(s.name, sizeof s.name, "%s", nm);
  }
}

void Node2App::freeTable() {
  if (nav_) nav_->table = nullptr;
  if (tblBuf_) { free(tblBuf_); tblBuf_ = nullptr; }
  tbl_ = nav::DestTable(); tblSlot_ = -1;
}

// nap bang chi duong cua diem i vao PSRAM (~2 MB, vai giay tren the) - lam 1 lan moi lan chon diem
bool Node2App::loadTable(int i) {
  if (tblSlot_ == i && tbl_.valid()) return true;
  freeTable();
  if (!pkgOpen_ || !rfs_) return false;
  char dir[48], p[72]; store_.dirOf(pkgId_, dir, sizeof dir); snprintf(p, sizeof p, "%s/dest/%02d.tbl", dir, i + 1);
  nav::IFile* f = rfs_->open(p); if (!f) { toast("Thiếu bảng chỉ đường trên thẻ\nApp > Điểm đến > Chép vào thẻ", 4000); return false; }
  uint32_t n = f->size();
  tblBuf_ = (uint8_t*)big_alloc(n);
  if (!tblBuf_) { rfs_->close(f); toast("Không đủ bộ nhớ để nạp bảng chỉ đường", 4000); return false; }
  const uint32_t CH = 64 * 1024; bool ok = true;
  for (uint32_t o = 0; o < n && ok; o += CH) {
    uint32_t k = n - o < CH ? n - o : CH;
    ok = f->read(o, tblBuf_ + o, k);
    if (hal_ && (o / CH) % 4 == 0) { snprintf(toastBuf_, sizeof toastBuf_, "Đang nạp bảng chỉ đường %d...\n%u%%", i + 1, (unsigned)((uint64_t)o * 100 / (n ? n : 1))); hal_->busy(toastBuf_); }
  }
  rfs_->close(f);
  if (!ok || !tbl_.attach(tblBuf_, n)) { freeTable(); toast("Bảng chỉ đường hỏng\nChép lại bằng app", 4000); return false; }
  if (tbl_.h.key != pkg_->key()) { freeTable(); toast("Bảng chỉ đường khác bản đồ\nChép lại bằng app", 4000); return false; }
  tblSlot_ = i; nav_->table = &tbl_;
  return true;
}

void Node2App::goSlot(int i) {
  if (i < 0 || i >= 10 || !slots_[i].has || !nav_) return;
  if (!loadTable(i)) return;
  const DestSlot& s = slots_[i];
  bool ok = nav_->setDestination(s.lat, s.lon, lastFix());
  st_.routes++; annMan_ = -1; annLevel_ = 0; prevReroutes_ = nav_->reroutes;
  ui_.page = ui::PG_MAP; ui_.overview = false;
  if (!gpsOk_) { snprintf(toastBuf_, sizeof toastBuf_, "Điểm %d: %.40s\nĐang chờ GPS...", i + 1, s.name); toast(toastBuf_, 3000); return; }
  if (!ok) { toast(nav_->failCode == 1 ? "Xe đang ở ngoài đường có trên bản đồ" : "Không có đường tới điểm này", 4000); return; }
  snprintf(toastBuf_, sizeof toastBuf_, "Đi tới điểm %d\n%.48s", i + 1, s.name); toast(toastBuf_, 2500);
}

uint8_t Node2App::startRoute(int32_t lat, int32_t lon, const char* name) {
  if (!allowSearch) { toast("Màn hình chỉ dẫn tới điểm đã lưu\nBấm ĐIỂM để chọn 1-10", 3500); return 7; }
  // dich nam ngoai goi dang dung: thu goi khac tren the chua CA dich lan vi tri xe
  int ai = store_.activeIndex();
  if (ai < 0 || !store_.at(ai).contains(lat, lon)) {
    int best = -1;
    for (int i = 0; i < store_.count(); i++) {
      const nav::MapInfo& m = store_.at(i);
      if (m.partial || !m.contains(lat, lon)) continue;
      if (gpsOk_ && !m.contains(gps_.lat, gps_.lon)) continue;
      best = i; break;
    }
    if (best < 0) {
      if (ai < 0 && store_.count() == 0) { toast("Chưa có bản đồ trên thẻ nhớ", 4000); return 2; }
      toast("Điểm đến nằm ngoài bản đồ đã tải", 4000); return 1;
    }
    char id[8]; snprintf(id, sizeof id, "%s", store_.at(best).id); store_.setActive(id); openActive();
  }
  if (!nav_) return 2;
  if (name) addRecent(lat, lon, name);
  if (!gpsOk_) {   // chua co GPS: giu dich, tinh ngay khi co fix (Navigator tu thu lai moi 5 s)
    nav_->setDestination(lat, lon, lastFix());
    toast("Đang chờ GPS để tính đường...", 3000);
    return 0;
  }
  if (hal_) hal_->busy("Đang tính đường...");
  bool ok = nav_->setDestination(lat, lon, lastFix());
  st_.routes++; st_.lastRouteMs = nav_->lastRouteMsEst;
  annMan_ = -1; annLevel_ = 0; prevReroutes_ = nav_->reroutes;
  if (!ok) { toast(nav_->failCode == 1 ? "Xe đang ở ngoài đường có trên bản đồ" : "Không tìm được đường tới điểm đến", 4000); return 3; }
  ui_.page = ui::PG_MAP; ui_.overview = false;
  return 0;
}

void Node2App::cancelRoute() { if (nav_) nav_->cancel(); annMan_ = -1; ui_.overview = false; }

void Node2App::addRecent(int32_t lat, int32_t lon, const char* name) {
  if (!allowSearch) return;   // ban diem luu tren the: khong luu diem den trong chip nua
  int k = -1;
  for (int i = 0; i < nrec_; i++) if (nav::distE7(rec_[i].lat, rec_[i].lon, lat, lon) < 30 || !strcmp(rec_[i].name, name)) { k = i; break; }
  Recent r; r.lat = lat; r.lon = lon; snprintf(r.name, sizeof r.name, "%s", name);
  const char* comma = strchr(name, ','); if (comma) { snprintf(r.sub, sizeof r.sub, "%s", comma + 1 + (comma[1] == ' ')); size_t L = (size_t)(comma - name); if (L < sizeof r.name) r.name[L] = 0; }
  if (k < 0) k = nrec_ < MAX_RECENT ? nrec_++ : MAX_RECENT - 1;
  for (int i = k; i > 0; i--) rec_[i] = rec_[i - 1];
  rec_[0] = r;
  if (hal_) hal_->saveRecents(rec_, nrec_);
}

// ------------------------------------------------------------------ GPS
void Node2App::onGps(uint32_t t, const GpsData& g) {
  t_ = t; gps_ = g; gpsOk_ = g.fix; if (gpsOk_) t_gps_ = t;
  // Trang thai GPS HIEN THI co tre (chong nhap nhay khi tin hieu yeu bat/mat lien tuc):
  // co fix lien tuc 2 s moi bao CO, mat fix lien tuc 8 s moi bao MAT. Dan duong van dung fix that tung mau.
  if (g.fix) { if (!t_fixOn_) t_fixOn_ = t; if (t - t_fixOn_ >= 2000) gpsUi_ = true; }
  else { t_fixOn_ = 0; if (gpsUi_ && t - t_gps_ >= 8000) gpsUi_ = false; }
  if (!g.course_ok && nav_) gps_.course = nav_->dispHeading;
  if (nav_) {
    float yaw = (t - t_yaw_ < 500) ? yawRate_ : 0;
    nav_->update(lastFix(), yaw);
    if (nav_->events & nav::EV_REROUTED) { st_.reroutes++; st_.lastRouteMs = nav_->lastRouteMsEst; }
  }
}

// ------------------------------------------------------------------ CAN
void Node2App::onCan(uint32_t t, const CanFrame& f) {
  t_ = t; st_.canRx++;
  switch (f.id) {
    case canid::HB1: { CanHb1 h; if (unpackHb1(f, h)) { t_hb1_ = t ? t : 1; hb1Flags_ = h.flags; } else st_.canBad++; break; }
    case canid::SOS_STATE: {
      CanSos s; if (!unpackSos(f, s)) { st_.canBad++; break; }
      sos_ = s; t_sos_ = t; break;
    }
    case canid::SENSOR: { CanSensor m; if (unpackSensor(f, m)) { tilt_ = m.tilt; t_tilt_ = t ? t : 1; if (tiltShown_ < 0 || tilt_ >= tiltShown_ + 2 || tilt_ + 2 <= tiltShown_) tiltShown_ = tilt_; } break; }   // vung chet 2 do: so khong nhay
    case canid::IMU: { int16_t y; if (unpackImu(f, y)) { yawRate_ = y / 100.f; t_yaw_ = t; } break; }
    case canid::PAIR: { CanPair p; if (unpackPair(f, p)) { pair_ = p; t_pair_ = t; } break; }
    case canid::TIME: { CanTime m; if (unpackTime(f, m)) { time_ = m; t_time_ = t; } break; }
    case canid::CONTACT: if (mfContact_.feed(f, t)) { ContactMsg c; if (decodeContact(mfContact_.data(), mfContact_.size(), c)) contact_ = c; } break;
    case canid::DEST:
      if (mfDest_.feed(f, t)) {
        DestMsg d; uint8_t res = 0;
        if (!decodeDest(mfDest_.data(), mfDest_.size(), d)) break;   // hong: khong ACK -> node 1 gui lai
        st_.destRx++;
        if (d.flags & 1) { cancelRoute(); toast("Đã hủy dẫn đường"); }
        else if (d.flags & 2) { addRecent(d.lat, d.lon, d.name); snprintf(toastBuf_, sizeof toastBuf_, "Đã lưu: %.40s", d.name); toast(toastBuf_); }
        else {
          // ban sao lap cua cung 1 dich (ACK truoc bi mat) -> khong tinh lai, chi ACK
          bool dup = nav_ && nav_->route.valid() && nav_->destLat() == d.lat && nav_->destLon() == d.lon;
          res = dup ? 0 : startRoute(d.lat, d.lon, d.name[0] ? d.name : "Điểm từ điện thoại");
        }
        CanFrame a; a.id = canid::DEST_ACK; a.len = 2; a.d[0] = mfDest_.tid(); a.d[1] = res;
        if (hal_ && hal_->canSend(a)) st_.canTx++; else st_.canTxFail++;
      }
      break;
    case canid::MAP_CMD: {
      uint8_t cmd; char arg[8];
      if (!unpackMapCmd(f, cmd, arg, sizeof arg)) { st_.canBad++; break; }
      if (cmd == MAPCMD_WIFI_ON) setWifi(true);
      else if (cmd == MAPCMD_WIFI_OFF) setWifi(false);
      else if (cmd == MAPCMD_DELETE) {
        if (!strcmp(arg, pkgId_)) { cancelRoute(); closePkg(); }
        int r = store_.remove(arg);
        snprintf(toastBuf_, sizeof toastBuf_, r == nav::ST_OK ? "Đã xóa bản đồ \"%s\"" : "Không xóa được \"%s\"", arg); toast(toastBuf_, 3000);
        if (!pkgOpen_) { if (gpsOk_) { int k = store_.findCovering(gps_.lat, gps_.lon); if (k >= 0) { char id[8]; snprintf(id, 8, "%s", store_.at(k).id); store_.setActive(id); } } openActive(); }
      } else if (cmd == MAPCMD_ACTIVATE) {
        if (store_.setActive(arg)) { cancelRoute(); openActive(); }
      }
      mapStat(t, true);
      break;
    }
    default: break;
  }
}

// ------------------------------------------------------------------ cam ung
void Node2App::onTouch(uint32_t t, bool down, int x, int y) {
  t_ = t;
  if (eatTouch_) { if (!down) { eatTouch_ = false; touchDown_ = false; pressCode_ = -1; tapSeq_++; } return; }   // vua bat xong: bo qua lan nha tay
  if (standby_) {   // man hinh cho: phai giu lien tuc 3 s moi bat (tranh cham nham)
    if (down && !touchDown_) { touchDown_ = true; t_wakeDown_ = t; pressCode_ = 700; }
    else if (down && touchDown_) { if (t - t_wakeDown_ >= 3000) { standby_ = false; eatTouch_ = true; pressCode_ = -1; ui_.page = ui::PG_MAP; tapSeq_++; beep(1); } }
    else if (!down && touchDown_) { touchDown_ = false; pressCode_ = -1; tapSeq_++; }
    return;
  }
  if (down && !touchDown_) {          // vua cham
    touchDown_ = true; downX_ = x; downY_ = y; t_touchDown_ = t;
    pressCode_ = ui::hitTest(ui_, x, y);
    pressBtn_ = pressCode_ >= 0 && pressCode_ < ui::B_COUNT ? pressCode_ : -1;
    if (pressCode_ == ui::B_SOS) { sosHeld_ = true; t_sosDown_ = t; t_sosTx_ = 0; sosRelTx_ = 0; }
    // nut HUY SOS phai phan hoi ngay khi cham (nguoi vua nga, tay run): thuc hien ngay, khong cho nha tay
    if (pressCode_ == 100) { sendSosCmd(SOSCMD_CANCEL); pressCode_ = -1; }
  } else if (down && touchDown_) {   // dang giu: chi huy khi ngon tay TROI XA (> 36 px) - cam ung dien tro hay rung toa do
    // 120 ms dau: mau dau tien cua cam ung dien tro hay lech (luc an chua du manh) -> lay lai nut theo toa do da on dinh
    if (t - t_touchDown_ < 120 && pressCode_ != ui::B_SOS && pressCode_ != 100) {
      int pc = ui::hitTest(ui_, x, y);
      if (pc >= 0 && pc != ui::B_SOS && pc != 100 && pc != pressCode_) { pressCode_ = pc; pressBtn_ = pc < ui::B_COUNT ? pc : -1; downX_ = x; downY_ = y; }
    }
    int dx = x - downX_, dy = y - downY_;
    if (pressCode_ >= 0 && pressCode_ != ui::B_SOS && dx * dx + dy * dy > 36 * 36) { pressCode_ = -1; pressBtn_ = -1; }
  } else if (!down && touchDown_) {   // nha tay = bam
    touchDown_ = false;
    if (sosHeld_) { sosHeld_ = false; sosRelTx_ = 3; t_sosTx_ = 0; }
    int c = pressCode_; pressCode_ = -1; pressBtn_ = -1;
    if (c >= 0 && c != ui::B_SOS) { handleTap(c); tapSeq_++; }
  }
}

void Node2App::handleTap(int c) {
  using namespace ui;
  if (c != 300 && c != 301 && c != 302) confirmDel_ = -1;
  switch (c) {
    case 600: standby_ = true; touchDown_ = false; return;   // nut tat man hinh -> man hinh cho
    case B_DEST: ui_.page = ui_.page == PG_DEST ? PG_MAP : PG_DEST; confirmSlot_ = -1; return;
    case 251: confirmSlot_ = -1; return;
    case 250: { int i = confirmSlot_; confirmSlot_ = -1; goSlot(i); return; }
    // "+" phong to / "-" thu nho: toi da 3 lan moi phia so voi muc tu dong theo toc do (xa hon nua thi ve cham, giat)
    case B_ZOOM_IN: case B_ZOOM_OUT: if (ui_.page == PG_MAP) {
        ui_.overview = false;
        int d = c == B_ZOOM_IN ? 1 : -1;
        if (ui_.zoomStep * d >= 5) { toast(d > 0 ? "Đã phóng to tối đa (5/5)" : "Đã thu nhỏ tối đa (5/5)", 1500); return; }
        ui_.zoomStep += d; }
      return;
    // TUYEN <-> XE: xem toan bo quang duong con lai / quay lai bam theo xe
    case B_VIEW:
      if (!(nav_ && nav_->route.valid())) { toast("Chưa có tuyến đường\nBấm ĐẾN để chọn nơi đến", 2500); return; }
      ui_.overview = !ui_.overview;
      if (ui_.overview && !ovwShown_ && hal_) { hal_->busy("Đang mở toàn tuyến..."); ovwShown_ = true; }   // lan dau nap lop duong lon (~4 s)
      return;
    case B_MENU: ui_.page = ui_.page == PG_MENU ? PG_MAP : PG_MENU; return;
    case 101: ui_.page = PG_MAP; return;
    case 102: sendSosCmd(SOSCMD_SAFE); return;
    case 500: sendSosCmd(SOSCMD_ZERO); tiltShown_ = 0; toast("Đã đặt tư thế hộp hiện tại là 0°", 2500); return;
    case 310: setWifi(!wifi_); mapStat(t_, true); return;
    default: break;
  }
  if (c >= 200 && c < 210) {
    int i = c - 200;
    if (slots_[i].has) confirmSlot_ = i; else { snprintf(toastBuf_, sizeof toastBuf_, "Ô %d trống\nThêm điểm bằng app rồi chép vào thẻ", i + 1); toast(toastBuf_, 3000); }
    return;
  }
  if (allowSearch && c >= 200 && c < 200 + MAX_RECENT && c - 200 < nrec_) { Recent r = rec_[c - 200]; char nm[100]; snprintf(nm, sizeof nm, "%s%s%s", r.name, r.sub[0] ? ", " : "", r.sub); startRoute(r.lat, r.lon, nm); return; }
  if (c == 330 || c == 331) { int pages = (store_.count() + 2) / 3; mapPage_ = (mapPage_ + (c == 331 ? 1 : pages - 1)) % (pages > 0 ? pages : 1); confirmDel_ = -1; return; }
  if (c >= 300 && c < 303) {          // Xoa ban do: cham 2 lan trong 4 s
    int i = c - 300 + mapPage_ * 3; if (i >= store_.count()) return;
    if (confirmDel_ != i || t_ - t_confirm_ > 4000) { confirmDel_ = i; t_confirm_ = t_; return; }
    confirmDel_ = -1;
    char id[8]; snprintf(id, sizeof id, "%s", store_.at(i).id);
    CanFrame f = packMapCmd(MAPCMD_DELETE, id); onCan(t_, f);   // cung duong xu ly voi lenh xoa tu app
    return;
  }
  if (c >= 320 && c < 323) {
    int i = c - 320 + mapPage_ * 3; if (i >= store_.count() || store_.at(i).active) return;
    char id[8]; snprintf(id, sizeof id, "%s", store_.at(i).id);
    if (store_.setActive(id)) { cancelRoute(); openActive(); snprintf(toastBuf_, sizeof toastBuf_, "Đang dùng bản đồ %s", store_.at(store_.find(id)).name); toast(toastBuf_); }
    mapStat(t_, true); return;
  }
  if (c >= 410 && c < 413) { set_.theme = c - 410; t_themeCand_ = 0; if (hal_) hal_->saveSettings(set_); return; }
  if (c >= 400 && c < 405) {
    switch (c - 400) {
      case 0: set_.theme = (set_.theme + 1) % 3; break;
      case 1: set_.bright = (set_.bright + 1) % 5; break;
      case 2: set_.beep = !set_.beep; break;
      case 3: ui_.page = PG_MAPS; store_.refresh(); return;
      case 4: if (nav_ && nav_->route.valid()) { cancelRoute(); ui_.page = PG_MAP; toast("Đã hủy dẫn đường"); } return;
    }
    if (hal_) hal_->saveSettings(set_);
  }
}

// Bat/tat diem phat Wi-Fi nhan ban do. Moi lan bat: mat khau ngau nhien 10 so moi -> gui ve app qua CAN + BLE da xac thuc.
void Node2App::setWifi(bool on) {
  if (on && !wifi_) {
    uint32_t a = hal_ ? hal_->random32() : 12345, b = hal_ ? hal_->random32() : 67890;
    snprintf(pass_, sizeof pass_, "%05lu%05lu", (unsigned long)(a % 100000), (unsigned long)(b % 100000));
    snprintf(ssid_, sizeof ssid_, "ManHinhXe-%04X", hal_ ? hal_->chipSuffix() : 0);
    if (hal_) hal_->setWifi(true, ssid_, pass_);
  } else if (!on && wifi_ && hal_) hal_->setWifi(false, ssid_, pass_);
  if (on) t_wifiOn_ = t_wifi_act_ = t_;
  wifi_ = on; t_wifiTx_ = 0;
}

void Node2App::sendSosCmd(uint8_t cmd) { cmd_ = cmd; cmdSeq_++; cmdRep_ = 3; t_cmd_ = 0; }

// ------------------------------------------------------------------ phu tro
void Node2App::beep(int n, uint16_t on, uint16_t off) { beepN_ = n; beepOn_ = on; beepOff_ = off; t_beep_ = t_; beepPhase_ = true; }
void Node2App::toast(const char* s, uint32_t ms) {
  if (s != toastBuf_) snprintf(toastBuf_, sizeof toastBuf_, "%s", s);
  {   // cat dai qua bo dem: khong de lai nua ky tu UTF-8 (hien thanh chu la)
    size_t n = strlen(toastBuf_);
    if (n == sizeof toastBuf_ - 1) { while (n > 0 && ((uint8_t)toastBuf_[n - 1] & 0xC0) == 0x80) n--; if (n > 0 && ((uint8_t)toastBuf_[n - 1] & 0x80)) n--; toastBuf_[n] = 0; }
  }
  toast_ = toastBuf_; t_toastEnd_ = t_ + ms;
}
// Loc nhe (~0,7 s khi goi moi 200 ms): du em de khong rung, du nhanh de doi ngay/dem trong ~2 s
void Node2App::onAmbient(uint8_t pct) { ambF_ += 0.08f * ((float)pct - ambF_); amb_ = (uint8_t)(ambF_ + 0.5f); }   // loc cham (~2,5 s): bong tay / den xe qua khong lam sang toi

uint32_t Node2App::localEpoch() const {
  int16_t tz = time_.valid ? time_.tz_min : 420;   // mac dinh gio Viet Nam (UTC+7)
  // KHONG lay gio tu GPS (nguoi dung yeu cau): chi dung gio dien thoai gui qua node 1
  if (time_.valid && t_time_) return time_.epoch_utc + (t_ - t_time_) / 1000 + tz * 60;
  return 0;
}

void Node2App::mapStat(uint32_t t, bool force) {
  if (!force && t - t_mapTx_ < 2000) return;
  t_mapTx_ = t;
  CanMapStat m; m.wifi_on = wifi_; m.n_maps = (uint8_t)store_.count(); int ai = store_.activeIndex(); m.active = ai < 0 ? 0xFF : (uint8_t)ai;
  m.busy = store_.uploading(); uint32_t fm = store_.freeMB(); m.free_mb = (uint16_t)(fm > 65535 ? 65535 : fm); m.used_mb = (uint16_t)store_.usedMB();
  if (hal_ && hal_->canSend(packMapStat(m))) st_.canTx++; else st_.canTxFail++;
  // danh sach ma vung tren the -> node 1 -> app (app biet the co ban do gi ma khong can rut the): doi -> gui het, binh thuong -> 1 muc / 2 s
  int n = store_.count();
  auto item = [&](int i) {
    CanFrame f; f.id = canid::MAP_ITEM; f.len = 8; memset(f.d, 0, 8); f.d[0] = (uint8_t)i; f.d[1] = (uint8_t)n;
    if (i < n) strncpy((char*)f.d + 2, store_.at(i).id, 6);
    if (hal_ && hal_->canSend(f)) st_.canTx++; else st_.canTxFail++;
  };
  if (force) { for (int i = 0; i < (n ? n : 1); i++) item(i); mapItemIdx_ = 0; }
  else { item(n ? mapItemIdx_ % n : 0); mapItemIdx_ = n ? (mapItemIdx_ + 1) % n : 0; }
}

// ------------------------------------------------------------------ vong chinh
void Node2App::tick(uint32_t t) {
  t_ = t;

  if (gpsOk_ && t - t_gps_ > 1500) gpsOk_ = false;   // mat cau NMEA (dut day GPS) -> coi nhu mat fix
  if (gpsUi_ && t - t_gps_ > 8000) { gpsUi_ = false; t_fixOn_ = 0; }
  auto tx = [&](const CanFrame& f) { if (hal_ && hal_->canSend(f)) st_.canTx++; else st_.canTxFail++; };

  // --- gio -> khung gio 15 phut cho luat cam theo gio ---
  uint32_t le = localEpoch();
  if (le && nav_) {
    uint32_t days = le / 86400, sec = le % 86400; int wd = (int)((days + 3) % 7);   // 1/1/1970 la thu Nam -> thu Hai = 0
    uint32_t slot = nav::Package::slotOf(wd, (int)(sec / 3600), (int)(sec / 60 % 60), 15);
    if (slot != t_slot_) { t_slot_ = slot; nav_->setSlot(slot); }
  }

  // --- CAN gui di ---
  if (t - t_hb2_ >= 200) {
    t_hb2_ = t; CanHb2 h; h.nav_state = nav_ ? (uint8_t)nav_->state : 0; h.map_ok = pkgOpen_; h.sats = gps_.sats; tx(packHb2(h));
  }
  if (t - t_gpsTx_ >= 200) {
    t_gpsTx_ = t; CanGps g; g.lat = gps_.lat; g.lon = gps_.lon;
    float sp = gps_.speed_ms * 100.f; g.speed_cms = (uint16_t)(sp > 65000 ? 65000 : sp);
    g.course_cdeg = (uint16_t)(fmodf(gps_.course + 360.f, 360.f) * 100.f) % 36000;
    float h = gps_.hdop * 25.f; g.hacc_dm = (uint16_t)(h > 65000 ? 65000 : h); g.sats = gps_.sats; g.fixq = gpsOk_ ? (gps_.quality ? gps_.quality : 1) : 0;
    CanFrame a, b; packGps(g, a, b); tx(a); tx(b);
  }
  {
    CanNavStat n; if (nav_) { n.state = (uint8_t)nav_->state; if (nav_->nextMan >= 0 && nav_->nextMan < (int)nav_->route.man.size()) n.man = nav_->route.man[nav_->nextMan].type;
      n.dist_m = (uint16_t)fminf(nav_->distToNext, 65000); n.remain_100m = (uint16_t)fminf(nav_->remainM / 100.f, 65000); n.eta_min = (uint16_t)fminf(nav_->remainS / 60.f + 0.5f, 65000); }
    bool chg = n.state != lastNav_.state || n.man != lastNav_.man;
    if (chg || t - t_navTx_ >= 1000) { t_navTx_ = t; lastNav_ = n; tx(packNavStat(n)); }
  }
  mapStat(t, false);
  // nut SOS: muc 1 moi 150 ms khi giu; nha ra gui muc 0 ba lan
  if (sosHeld_ && (t_sosTx_ == 0 || t - t_sosTx_ >= 150)) { t_sosTx_ = t; CanSosCmd c; c.level = true; tx(packSosCmd(c)); }
  if (!sosHeld_ && sosRelTx_ > 0 && (t_sosTx_ == 0 || t - t_sosTx_ >= 50)) { t_sosTx_ = t; sosRelTx_--; CanSosCmd c; c.level = false; tx(packSosCmd(c)); }
  if (cmdRep_ > 0 && (t_cmd_ == 0 || t - t_cmd_ >= 100)) { t_cmd_ = t; cmdRep_--; CanSosCmd c; c.level = sosHeld_; c.cmd = cmd_; c.seq = cmdSeq_; tx(packSosCmd(c)); }

  // --- SOS: trang SOS tu bat len / tat ---
  bool sosFresh = t_sos_ && t - t_sos_ < 1500;
  uint8_t ss = sosFresh ? sos_.state : 0;
  if (ss != lastSosState_) {
    if (ss == (uint8_t)SosState::Countdown || ss == (uint8_t)SosState::Sending || ss == (uint8_t)SosState::Sent) standby_ = false;   // nga xe: tu bat man hinh
    if ((ss == (uint8_t)SosState::Countdown || ss == (uint8_t)SosState::Sending || ss == (uint8_t)SosState::Sent) && ui_.page != ui::PG_SOS) { prevPage_ = ui_.page == ui::PG_SOS ? ui::PG_MAP : ui_.page; ui_.page = ui::PG_SOS; }
    if (ss == (uint8_t)SosState::Cancelled) t_sosCancelled_ = t;
    if (ss == (uint8_t)SosState::Sent) { uint32_t le = localEpoch(); sentHH_ = le ? (int)(le % 86400 / 3600) : -1; sentMM_ = (int)(le % 3600 / 60); }
    t_sosEnter_ = t;
    if (ss == (uint8_t)SosState::Idle && ui_.page == ui::PG_SOS) ui_.page = prevPage_;
    lastSosState_ = ss;
  }
  if (ss == (uint8_t)SosState::Cancelled && ui_.page == ui::PG_SOS && t - t_sosCancelled_ > 3000) ui_.page = prevPage_;

  // --- coi: SOS > bao re ---
  bool sosAlert = sosFresh && alertPattern((SosState)sos_.state, t - t_sosEnter_, sos_.secs_left * 1000u);
  if (!sosAlert && nav_ && nav_->route.valid() && set_.beep && gpsOk_) {
    if (nav_->reroutes != prevReroutes_) {   // tinh lai lien tiep trong 10 s (sua nguon) -> cap nhat im lang, khong keu lai
      prevReroutes_ = nav_->reroutes; if (t - t_rrBeep_ > 10000) { beep(3, 60, 70); t_rrBeep_ = t; } annMan_ = -1; }
    int k = nav_->nextMan;
    if (k != annMan_) { annMan_ = k; annLevel_ = 0; }
    if (k >= 0 && k < (int)nav_->route.man.size() && nav_->route.man[k].type != nav::M_STRAIGHT) {
      float v = fmaxf(gps_.speed_ms, 4.f), d = nav_->distToNext;
      if (annLevel_ == 0 && d < fmaxf(150.f, v * 12.f) && d > fmaxf(40.f, v * 4.f)) { annLevel_ = 1; beep(1, 120); }
      else if (annLevel_ <= 1 && d <= fmaxf(40.f, v * 4.f)) { annLevel_ = 2; beep(2, 90, 90); }
    }
    if (nav_->events & nav::EV_ARRIVED) beep(1, 700);
  }
  bool bz = false;
  if (beepN_ > 0) {
    uint32_t el = t - t_beep_;
    if (beepPhase_) { bz = true; if (el >= beepOn_) { beepPhase_ = false; t_beep_ = t; } }
    else if (el >= beepOff_) { beepN_--; beepPhase_ = beepN_ > 0; t_beep_ = t; bz = beepN_ > 0; }
  }
  buz_ = sosAlert || (bz && !standby_);   // man hinh cho: tat am bao re, SOS van keu
  if (hal_) hal_->setBuzzer(buz_);

  // --- ngay/dem + den nen ---
  bool wantNight = set_.theme == 2 ? true : set_.theme == 1 ? false : night_;
  if (set_.theme == 0) {
    bool cand = night_ ? amb_ < cfg::THEME_DAY_ON : amb_ <= cfg::THEME_NIGHT_ON;
    if (cand != night_) { if (!t_themeCand_) t_themeCand_ = t; if (t - t_themeCand_ >= cfg::THEME_DWELL_MS) { night_ = cand; t_themeCand_ = 0; } }
    else t_themeCand_ = 0;
    wantNight = night_;
  }
  ui_.night = wantNight;
  // tu dong 30..100 %: chi doi muc khi lech tu 5 % tro len (vung chet), con lai giu nguyen -> khong rung sang
  // tu dong 30..100 %: vung chet 10 % + chi doi toi da 1 lan / 3 s -> khong dao dong sang-toi
  { uint8_t a = (uint8_t)(30 + amb_ * 7 / 10); static uint32_t tBl = 0;
    if ((a >= blAuto_ + 10 || a + 10 <= blAuto_) && t - tBl >= 3000) { blAuto_ = a; tBl = t; } }
  uint8_t bl = set_.bright ? (uint8_t)(set_.bright * 25) : blAuto_;
  float tc = hal_ ? hal_->chipTempC() : 40;
  if (tc >= cfg::OVERHEAT_OFF_C + 10) bl = 0; else if (tc >= cfg::OVERHEAT_DIM_C + 10 && bl > 40) bl = 40;   // nhiet chip ~ +10 do so voi tam LCD
  if (sosFresh && sos_.state >= 1 && sos_.state <= 3) bl = 100;
  bl_ = bl; if (hal_) hal_->setBacklight(bl);

  // --- Wi-Fi tu tat sau 10 phut khong dung ---
  if (wifi_ && hal_ && hal_->wifiClients() > 0) t_wifi_act_ = t;
  if (wifi_ && !store_.uploading() && t - t_wifi_act_ > 600000) { setWifi(false); mapStat(t, true); }
  if (t_wifiTx_ == 0 || t - t_wifiTx_ >= 5000) {   // thong tin Wi-Fi cho app (khi doi + nhac lai 5 s)
    t_wifiTx_ = t ? t : 1; CanWifi w; w.on = wifi_; w.suffix = hal_ ? hal_->chipSuffix() : 0;
    snprintf(w.pass, sizeof w.pass, "%s", wifi_ ? pass_ : "0000000000"); tx(packWifi(w));
  }

  if (t - t_autoMap_ > 10000) { t_autoMap_ = t; autoSelectMap(); }
  if (confirmDel_ >= 0 && t - t_confirm_ > 4000) confirmDel_ = -1;
  if (toast_ && t > t_toastEnd_) toast_ = nullptr;
  fillUi();
}

void Node2App::fillUi() {
  UiState& u = ui_;
  u.canOk = canPeerOk(t_); u.gpsOk = gpsUi_; u.skySig = skySig_; u.skyStrong = t_ - t_sky_ < 5000 ? skyStrong_ : 0;
  u.phoneOk = t_hb1_ && t_ - t_hb1_ < 3000 && (hb1Flags_ & 3) == 3;   // node 1 bao: app dang noi + da xac thuc
  u.sats = gps_.sats; u.hdop = gps_.hdop; u.speedKmh = gpsOk_ ? gps_.speed_ms * 3.6f : 0;
  u.tiltDeg = (t_tilt_ && t_ - t_tilt_ < 1500) ? tiltShown_ : -1;   // do nghieng tu node 1 (CAN SENSOR 5 Hz); -1 = mat tin
  u.standby = standby_; u.wakeHold = standby_ && touchDown_ ? (float)(t_ - t_wakeDown_) / 3000.f : 0;
  u.pressed = pressBtn_; u.pressCode = pressCode_; u.theme = set_.theme % 3; u.tapSeq = tapSeq_;
  uint32_t le = localEpoch(); u.clockOk = le != 0;
  if (le) {
    u.clockH = (int)(le % 86400 / 3600); u.clockM = (int)(le % 3600 / 60);
    int32_t z = (int32_t)(le / 86400) + 719468; int32_t era = z / 146097; uint32_t doe = (uint32_t)(z - era * 146097);   // ngay -> d/m/y (Howard Hinnant)
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; int32_t y = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100); uint32_t mp = (5 * doy + 2) / 153;
    u.dateD = (int)(doy - (153 * mp + 2) / 5 + 1); u.dateMo = (int)(mp < 10 ? mp + 3 : mp - 9); u.dateY = (int)(y + (u.dateMo <= 2));
    u.wday = (int)((le / 86400 + 4) % 7);   // 1/1/1970 la thu Nam
  }
  u.toast = toast_;
  u.pairCode = (t_pair_ && t_ - t_pair_ < 2500 && pair_.mode == 1) ? pair_.code : 0;
  // SOS
  bool sosFresh = t_sos_ && t_ - t_sos_ < 1500;
  u.sosState = 0; u.sosSending = false;
  if (sosFresh) {
    if (sos_.state == (uint8_t)SosState::Countdown) { u.sosState = 1; u.sosCount = sos_.secs_left; }
    else if (sos_.state == (uint8_t)SosState::Sending) { u.sosState = 1; u.sosSending = true; u.sosCount = 0; }
    else if (sos_.state == (uint8_t)SosState::Sent) {
      u.sosState = 2;   // gio gui: dong ho GPS cua node 2 (khop dong ho tren thanh trang thai), du phong gio cua node 1
      if (sentHH_ >= 0) snprintf(u.sosSentAt, sizeof u.sosSentAt, "%02d:%02d", sentHH_ % 24, sentMM_ % 60);
      else if (sos_.sent_hh || sos_.sent_mm) snprintf(u.sosSentAt, sizeof u.sosSentAt, "%02u:%02u", sos_.sent_hh, sos_.sent_mm);
      else u.sosSentAt[0] = 0;
    }
    else if (sos_.state == (uint8_t)SosState::Cancelled) u.sosState = 3;
    u.sosReason = sos_.reason;
  }
  if (sosHeld_ && u.sosState == 0) { u.sosState = 4; u.sosHold = fminf(1.f, (t_ - t_sosDown_) / (float)cfg::MANUAL_SOS_HOLD_MS); }
  if (contact_.name[0]) snprintf(u.contact, sizeof u.contact, "%.24s · %.15s", contact_.name, contact_.phone); else u.contact[0] = 0;
  // ban do + dan duong
  u.idle1 = u.idle2 = nullptr;
  if (!pkgOpen_) { u.idle1 = store_.count() ? "Chưa chọn bản đồ" : "Chưa có bản đồ"; u.idle2 = "Mở app > Bản đồ > tải vùng > Chép sang màn hình"; }
  nav::Navigator* N = nav_;
  bool route = N && N->route.valid() && (N->state == nav::NS_ON_ROUTE || N->state == nav::NS_REROUTING || N->state == nav::NS_NO_GPS || N->state == nav::NS_ARRIVED);
  u.hasRoute = route; u.route = route ? &N->route : nullptr;
  u.navState = N ? (uint8_t)N->state : 0;
  u.timedWarn = route && N->timedFallback;
  if (N && (N->state == nav::NS_NO_ROUTE || N->state == nav::NS_OUT_OF_MAP)) {
    u.idle1 = N->state == nav::NS_OUT_OF_MAP ? "Xe ở ngoài đường trên bản đồ" : "Không tìm được đường";
    u.idle2 = "Đang thử lại mỗi 5 giây...";
  }   // bo dong "Dang tim GPS..." (nguoi dung yeu cau): trang thai GPS chi hien o nut vach song
  if (N) { u.lat = N->dispLat ? N->dispLat : gps_.lat; u.lon = N->dispLon ? N->dispLon : gps_.lon; u.heading = N->dispHeading; u.s = N->s; }
  else { u.lat = gps_.lat; u.lon = gps_.lon; u.heading = gps_.course; }
  if (route) {
    int k = N->nextMan;
    if (k >= 0 && k < (int)N->route.man.size()) {
      const nav::Maneuver& m = N->route.man[k];
      u.manType = m.type; u.exitNo = m.exitNo; u.distNext = N->distToNext; snprintf(u.street, sizeof u.street, "%s", m.street);
      u.thenType = 255; if (k + 1 < (int)N->route.man.size() && N->route.man[k + 1].s - m.s < 80) u.thenType = N->route.man[k + 1].type;
    }
    u.remainM = N->remainM; u.remainS = N->remainS;
    if (N->state == nav::NS_REROUTING && !u.toast) u.toast = "Đang tính lại đường...";
    if ((N->events & nav::EV_REROUTED) && !toast_) toast("Đã tính lại đường", 2000);
  }
  // tu zoom theo toc do (tay chinh +/- thi giu 20 s)
  if (!(nav_ && nav_->route.valid())) u.overview = false;   // het tuyen (toi noi / huy): ve lai bam theo xe
  {
    float v = u.speedKmh; int z = v < 12 ? 1 : v < 30 ? 2 : v < 50 ? 3 : 4;
    if (route && u.distNext < 120 && z > 1) z--;   // sap re: phong to
    u.zoom = z;
  }
  // danh sach diem den
  for (int i = 0; i < nrec_; i++) { snprintf(destItems_[i].name, 48, "%s", rec_[i].name); snprintf(destItems_[i].sub, 48, "%s", rec_[i].sub[0] ? rec_[i].sub : " "); }
  u.dests = destItems_; u.nDest = nrec_; u.destSel = -1;
  for (int i = 0; i < 10; i++) {
    slotItems_[i].has = slots_[i].has; snprintf(slotItems_[i].name, sizeof slotItems_[i].name, "%s", slots_[i].name); slotItems_[i].km[0] = 0;
    if (slots_[i].has && gpsOk_) { float d = nav::distE7(gps_.lat, gps_.lon, slots_[i].lat, slots_[i].lon) / 1000.f;
      snprintf(slotItems_[i].km, sizeof slotItems_[i].km, d < 10 ? "%.1f km" : "%.0f km", d); }
  }
  u.slots = slotItems_; u.nSlots = 10; u.confirmSlot = confirmSlot_;
  // ban do tren the
  int pages = (store_.count() + 2) / 3; if (pages < 1) pages = 1;
  if (mapPage_ >= pages) mapPage_ = pages - 1;
  int base = mapPage_ * 3, nm = store_.count() - base; if (nm > 3) nm = 3; if (nm < 0) nm = 0;
  for (int i = 0; i < nm; i++) {
    const nav::MapInfo& m = store_.at(base + i);
    snprintf(mapItems_[i].name, sizeof mapItems_[i].name, "%s%s", m.name, m.partial ? " (chép dở)" : "");
    snprintf(mapItems_[i].date, sizeof mapItems_[i].date, "%s", m.date); mapItems_[i].mb = (uint16_t)m.mb; mapItems_[i].active = m.active;
  }
  u.maps = mapItems_; u.nMaps = nm; u.mapPage = mapPage_; u.mapPages = pages;
  u.freeMB = store_.freeMB(); u.wifiOn = wifi_; u.confirmDel = confirmDel_ >= base && confirmDel_ < base + 3 ? confirmDel_ - base : -1;
  snprintf(u.wifiInfo, sizeof u.wifiInfo, "%s · mật khẩu %s", ssid_, pass_);
  static const char* th[] = {"Tự động", "Ngày", "Đêm"};
  static const char* br[] = {"Tự động", "25%", "50%", "75%", "100%"};
  snprintf(menuTxt_[0], 48, "Giao diện: %s", th[set_.theme % 3]);
  snprintf(menuTxt_[1], 48, "Độ sáng: %s", br[set_.bright % 5]);
  snprintf(menuTxt_[2], 48, "Âm báo rẽ: %s", set_.beep ? "Bật" : "Tắt");
  snprintf(menuTxt_[3], 48, "Bản đồ trên thẻ nhớ (%d)", store_.count());
  snprintf(menuTxt_[4], 48, "Hủy dẫn đường");
  for (int i = 0; i < 5; i++) u.menu[i] = menuTxt_[i];
}

}  // namespace app
