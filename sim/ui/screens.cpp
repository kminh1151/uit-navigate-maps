// screens.cpp - ve cac man hinh that (ban do TP.HCM that, tuyen that) ra anh de kiem tra giao dien.
#include <cstdio>
#include <cstring>
#include <vector>
#include "../nav/stdfs.h"
#include "../../firmware/lib/nav/navigator.h"
#include "../../firmware/lib/ui/screen.h"
using namespace nav; using namespace ui;

static void save(Canvas& c, const char* fn) {
  FILE* f = fopen(fn, "wb"); fprintf(f, "P6\n%d %d\n255\n", c.w, c.h);
  for (int i = 0; i < c.w * c.h; i++) { uint16_t p = c.px[i]; unsigned char rgb[3] = {(unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3)}; fwrite(rgb, 1, 3, f); }
  fclose(f);
}

int main(int argc, char** argv) {
  const char* dir = argv[1]; const char* out = argc > 2 ? argv[2] : ".";
  StdFS fs; PageCache pc; pc.init(1024); Package P; if (!P.open(&fs, dir, &pc)) return 1;
  Router R(P); Navigator N(P, R); N.setSlot(Package::slotOf(1, 17, 30, P.slotMin));
  GpsFix f; f.t = 0; f.valid = true; f.lat = 107724000; f.lon = 1066982000; f.speed = 0; f.course = 90; f.hacc = 4;
  N.setDestination(108700000, 1068030000, f);
  static uint16_t buf[SCR_W * SCR_H]; Canvas c; c.init(buf, SCR_W, SCR_H);
  UiState st; st.route = &N.route; st.hasRoute = true; st.gpsOk = true; st.canOk = true; st.phoneOk = true; st.clockH = 17; st.clockM = 32;
  // dat xe gan chi dan thu k
  auto place = [&](int k, float before) {
    auto& m = N.route.man[k]; float s = m.s - before;
    size_t i = 0; while (i + 1 < N.route.ptS.size() && N.route.ptS[i + 1] < s) i++;
    float t = (s - N.route.ptS[i]) / std::max(0.1f, N.route.ptS[i + 1] - N.route.ptS[i]);
    st.lat = (int32_t)(N.route.pts[i].lat + t * (N.route.pts[i + 1].lat - N.route.pts[i].lat));
    st.lon = (int32_t)(N.route.pts[i].lon + t * (N.route.pts[i + 1].lon - N.route.pts[i].lon));
    LocalProj pr; pr.initE7(N.route.pts[i].lat, N.route.pts[i].lon); float x, y; pr.toXY(N.route.pts[i + 1].lat, N.route.pts[i + 1].lon, x, y);
    st.heading = bearingXY(x, y); st.s = s; st.manType = m.type; st.exitNo = m.exitNo; st.distNext = before; strcpy(st.street, m.street);
    st.remainM = N.route.total - s; st.remainS = N.route.totalTime * st.remainM / N.route.total;
    st.thenType = 255; if (k + 1 < (int)N.route.man.size() && N.route.man[k + 1].s - m.s < 80) { st.thenType = N.route.man[k + 1].type; }
  };
  char fn[256];
  int kTurn = 1; for (size_t k = 0; k < N.route.man.size(); k++) if (N.route.man[k].type == M_LEFT && N.route.man[k].s > 200) { kTurn = (int)k; break; }
  place(kTurn, 120); st.speedKmh = 31; st.zoom = 1;
  snprintf(fn, sizeof fn, "%s/01_dan_duong_ngay.ppm", out); drawScreen(c, &P, st); save(c, fn);
  st.night = true; snprintf(fn, sizeof fn, "%s/02_dan_duong_dem.ppm", out); drawScreen(c, &P, st); save(c, fn); st.night = false;
  int kRound = -1; for (size_t k = 0; k < N.route.man.size(); k++) if (N.route.man[k].type == M_ROUNDABOUT) { kRound = (int)k; break; }
  if (kRound >= 0) { place(kRound, 180); st.zoom = 2; snprintf(fn, sizeof fn, "%s/03_vong_xoay.ppm", out); drawScreen(c, &P, st); save(c, fn); }
  place(kTurn + 2, 60); st.toast = "Đang tính lại đường…"; st.zoom = 1; snprintf(fn, sizeof fn, "%s/04_tinh_lai.ppm", out); drawScreen(c, &P, st); save(c, fn); st.toast = nullptr;
  st.overview = true; snprintf(fn, sizeof fn, "%s/05_toan_tuyen.ppm", out); drawScreen(c, &P, st); save(c, fn); st.overview = false;
  st.page = PG_SOS; st.sosState = 1; st.sosCount = 24; snprintf(fn, sizeof fn, "%s/06_sos_dem_nguoc.ppm", out); drawScreen(c, &P, st); save(c, fn);
  static SlotItem sl[10] = {{true, "Nhà", "2,1 km"}, {true, "Trường UIT", "19,6 km"}, {true, "Chợ Bến Thành", "12,8 km"}, {true, "Công viên Gia Định", "8,2 km"},
                            {false, "", ""}, {false, "", ""}, {false, "", ""}, {false, "", ""}, {false, "", ""}, {false, "", ""}};
  st.page = PG_DEST; st.slots = sl; st.nSlots = 10; st.confirmSlot = -1; st.sosState = 0; snprintf(fn, sizeof fn, "%s/07_chon_diem_1_10.ppm", out); drawScreen(c, &P, st); save(c, fn);
  st.night = true; snprintf(fn, sizeof fn, "%s/07b_chon_diem_1_10_dem.ppm", out); drawScreen(c, &P, st); save(c, fn); st.night = false;
  st.confirmSlot = 3; snprintf(fn, sizeof fn, "%s/07c_xac_nhan_diem.ppm", out); drawScreen(c, &P, st); save(c, fn); st.confirmSlot = -1;
  drawBusy(c, "Đang nạp bảng chỉ đường 4... 63%"); snprintf(fn, sizeof fn, "%s/07d_nap_bang_chi_duong.ppm", out); save(c, fn);
  static MapItem mp[2] = {{"TP. Hồ Chí Minh", "01/12/2025", 82, true}, {"Đà Nẵng", "15/11/2025", 41, false}};
  st.page = PG_MAPS; st.maps = mp; st.nMaps = 2; st.freeMB = 7140; st.wifiOn = true; strcpy(st.wifiInfo, "Wi-Fi: ManHinhXe-3F2A · mật khẩu trên app");
  snprintf(fn, sizeof fn, "%s/08_quan_ly_ban_do.ppm", out); drawScreen(c, &P, st); save(c, fn);
  st.page = PG_MAP; st.gpsOk = false; place(kTurn + 3, 300); snprintf(fn, sizeof fn, "%s/09_mat_gps.ppm", out); drawScreen(c, &P, st); save(c, fn);
  st.page = PG_MAP; st.gpsOk = true; place(kTurn, 120); st.zoomStep = 5; snprintf(fn, sizeof fn, "%s/10_phong_to_5_5.ppm", out); drawScreen(c, &P, st); save(c, fn);
  st.zoomStep = -5; snprintf(fn, sizeof fn, "%s/11_thu_nho_5_5.ppm", out); drawScreen(c, &P, st); save(c, fn); st.zoomStep = 0;
  st.sosState = 2; st.sosReason = 0; strcpy(st.sosSentAt, "17:32"); strcpy(st.contact, "Mẹ · 0909 123 456"); st.page = PG_SOS;
  snprintf(fn, sizeof fn, "%s/12_sos_da_gui.ppm", out); drawScreen(c, &P, st); save(c, fn); st.sosState = 0; st.page = PG_MAP;
  printf("ve xong %zu chi dan, tuyen %.1f km\n", N.route.man.size(), N.route.total / 1000);
  return 0;
}
