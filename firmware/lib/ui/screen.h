// screen.h - giao dien man hinh 4" 480x320: COT NUT CAM UNG BEN TRAI (84 px) + noi dung ben phai.
// Dung chung cho firmware (node 2) va bo gia lap (xuat anh PNG).
#pragma once
#include <stdint.h>
#include "gfx.h"
#include "../nav/router.h"

namespace ui {

static const int SCR_W = 480, SCR_H = 320, BAR_W = 84, TILT_BTN_W = 116;
static const int PWR_BTN = 44;   // nut tat man hinh goc phai tren (trang ban do)
static const int MENU_SEG_W = 84, MENU_SEG_X = SCR_W - 16 - 3 * MENU_SEG_W;   // 3 o chon giao dien trong menu
enum Btn { B_DEST = 0, B_ZOOM_IN, B_ZOOM_OUT, B_VIEW, B_MENU, B_SOS, B_COUNT };
struct Rect { int x, y, w, h; bool hit(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
extern const Rect kBtn[B_COUNT];
extern const float kZoomMpp[7];          // met / diem anh cho tung muc zoom

int gpsBars(bool fix, int sats, float hdop, int strong = 0);   // 0..4 vach song GPS (strong = so ve tinh song >= 25 dB, dung khi chua co vi tri)
extern const float kZoomStep[11];  // he so phong to cho buoc -5..+5 (nut + / -)
enum Page : uint8_t { PG_MAP = 0, PG_DEST, PG_MENU, PG_MAPS, PG_SOS };

struct DestItem { char name[48]; char sub[48]; };
struct SlotItem { bool has = false; char name[64] = ""; char km[16] = ""; };   // 10 diem den luu tren the (app ghi)
struct MapItem { char name[32]; char date[12]; uint16_t mb; bool active; };

struct UiState {
  Page page = PG_MAP;
  bool night = false;
  int zoom = 2;              // muc zoom tu dong theo toc do (chi so kZoomMpp)
  int zoomStep = 0;          // nut + / -: -3..+3 so voi muc tu dong (toi da 3 lan moi phia)
  bool overview = false;     // nut TUYEN / XE: xem toan bo quang duong con lai (huong Bac len tren)
  uint8_t skySig = 0, skyStrong = 0;   // ve tinh nhin thay co song / song manh >= 25 dB (GSV)
  // dan duong
  uint8_t navState = 0;                  // nav::NavState
  bool hasRoute = false;
  uint8_t manType = 0, exitNo = 0; float distNext = 0; char street[64] = "";
  uint8_t thenType = 255; float thenDist = 0;   // chi dan ke tiep neu sat (<= 80 m)
  float remainM = 0, remainS = 0, speedKmh = 0; int tiltDeg = -1;   // do nghieng xe (node 1), -1 = khong co
  int clockH = 0, clockM = 0; bool clockOk = false; int dateD = 0, dateMo = 0, dateY = 0, wday = 0;   // wday 0 = CN
  bool gpsOk = false; int sats = 0; float hdop = 99; bool canOk = false; bool phoneOk = false; bool timedWarn = false;
  int32_t lat = 0, lon = 0; float heading = 0;
  const nav::Route* route = nullptr; float s = 0;
  // lop phu
  const char* toast = nullptr;
  uint8_t sosState = 0;                  // 0 khong, 1 dem nguoc / dang gui, 2 da gui, 3 da huy, 4 dang giu nut SOS
  int sosCount = 0; float sosHold = 0;   // 0..1 khi dang giu nut SOS 3 s
  uint8_t sosReason = 0;                 // 0 nga xe, 1 SOS chu dong (giu nut)
  bool sosSending = false;               // het dem nguoc, dang cho app gui tin
  char sosSentAt[8] = "";                // "17:32"
  char contact[48] = "";                 // "Mẹ · 0909 123 456"
  uint32_t pairCode = 0;                 // != 0: hien ma ghep dien thoai
  const char* idle1 = nullptr; const char* idle2 = nullptr;   // dong chu banner khi chua dan duong (khong co ban do...)
  int pressed = -1;
  int pressCode = -1;       // ma dang bi cham (hang menu, o chon...) de to sang phan hoi ngay
  uint8_t theme = 0;        // 0 tu dong, 1 ngay, 2 dem
  uint8_t tapSeq = 0;       // tang moi lan bam -> ve lai ngay
  bool standby = false;     // man hinh cho (tat thu cong / vua cap dien): giu 3 s de bat
  float wakeHold = 0;       // 0..1 tien do giu de bat
  // trang chon dich / ban do
  const DestItem* dests = nullptr; int nDest = 0; int destSel = -1;
  const SlotItem* slots = nullptr; int nSlots = 0; int confirmSlot = -1;   // trang DIEM: 10 o so + bang xac nhan
  const MapItem* maps = nullptr; int nMaps = 0; int mapPage = 0, mapPages = 1; bool wifiOn = false; char wifiInfo[64] = ""; uint32_t freeMB = 0;   // mapPage/mapPages: the nho chua toi 12 goi, 3 goi / trang
  int confirmDel = -1;                   // dang hoi "Xoa that?" cho ban do so may
  const char* menu[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
};

void drawScreen(Canvas& c, nav::Package* P, const UiState& st);
void drawBusy(Canvas& c, const char* msg);
void drawMap(Canvas& c, nav::Package& P, int x0, int y0, int w, int h, int32_t lat, int32_t lon, float heading, float mpp,
             const nav::Route* R, float s, bool night, float anchorY, const int32_t* car = nullptr, float carHeading = 0);
void drawManIcon(Canvas& c, int x, int y, int size, uint8_t type, uint8_t exitNo, uint16_t col, uint16_t dim);
// cham man hinh -> nut (B_*) hoac -1; trang con tra ma rieng:
//  100 HUY SOS, 102 TOI DA AN TOAN, 101 dong trang, 200+i chon dich, 300+i xoa ban do, 320+i dung ban do, 310 Wi-Fi, 400+i menu
int hitTest(const UiState& st, int x, int y);
// man hinh khoi dong / thong bao toan man (hieu chinh cam ung, loi the nho...)
void drawSplash(Canvas& c, const char* title, const char* l1, const char* l2, bool night);

}  // namespace ui
