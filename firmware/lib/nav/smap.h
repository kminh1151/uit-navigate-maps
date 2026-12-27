// smap.h - doc goi ban do offline (dinh dang SMAP v1) tren the nho, qua bo dem trang (page cache).
// Dung chung cho firmware ESP32-S3 (node 2) va bo gia lap tren may tinh.
// Dinh dang do tools/mapgen/build_graph.py + ch_build.cpp tao ra; moi so deu little-endian.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace nav {

static const uint32_t NONE = 0xFFFFFFFFu;
static const uint32_t CH_COND = 0x80000000u;   // bit 31 cua trong so canh CH: canh co dieu kien theo gio

enum SegFlag : uint8_t {
  SF_FWD = 1, SF_BWD = 2, SF_BRIDGE = 4, SF_TUNNEL = 8, SF_ROUNDABOUT = 16, SF_LINK = 32, SF_ROUTABLE = 64, SF_TIMED = 128
};
#pragma pack(push, 1)
struct SegRec {            // 32 byte / doan duong giua 2 nga re
  uint32_t geom_off, name, jA, jB, len_dm;
  uint16_t npts, time_f, time_b;   // thoi gian di (0,1 s), 0xFFFF = cam chieu do
  uint8_t cls, flags;
  int8_t layer;
  uint8_t pad;
  uint16_t pad2;
};
struct JuncRec {           // 16 byte / nga re
  int32_t lat, lon;        // 1e-7 do
  uint32_t out_off;
  uint16_t nout;
  uint8_t flags, pad;      // flags bit0 = den tin hieu
};
struct ChEdge { uint32_t n, w, mid; };
struct SearchRec { uint32_t off; int32_t lat, lon; uint8_t kind, klen; uint16_t dlen; };
#pragma pack(pop)
static_assert(sizeof(SegRec) == 32, "SegRec");
static_assert(sizeof(JuncRec) == 16, "JuncRec");
static_assert(sizeof(ChEdge) == 12, "ChEdge");
static_assert(sizeof(SearchRec) == 16, "SearchRec");

struct LatLonE7 { int32_t lat, lon; };

// ---- truu tuong file: SD (ESP32) hoac std::FILE (may tinh) ----
class IFile {
 public:
  virtual ~IFile() {}
  virtual bool read(uint32_t off, void* dst, uint32_t len) = 0;
  virtual uint32_t size() const = 0;
};
class IFileSystem {
 public:
  virtual ~IFileSystem() {}
  virtual IFile* open(const char* path) = 0;     // nullptr neu khong co
  virtual void close(IFile* f) = 0;
};

// ---- bo dem trang 4 KB dung chung cho moi file (LRU kieu dong ho) ----
// goi moi lan phai doc the (tinh duong dai tren the cham co the mat > 8 s): ESP32 cho ve watchdog
extern void (*g_ioHook)();

class PageCache {
 public:
  static const uint32_t PAGE = 4096;
  bool init(uint32_t npages);                    // ESP32: cap phat trong PSRAM
  ~PageCache();
  int addFile(IFile* f);                         // -> ma file
  void reset();                                  // bo moi file + trang (khi dong goi / doi vung ban do)
  bool read(int fid, uint32_t off, void* dst, uint32_t len);
  uint32_t u32(int fid, uint32_t off) { uint32_t v = 0; read(fid, off, &v, 4); return v; }
  void resetStats() { hits = misses = 0; }
  uint32_t hits = 0, misses = 0;                 // so trang trung / phai doc the
  uint32_t npages() const { return np_; }
 private:
  const uint8_t* page(int fid, uint32_t pno);
  uint32_t np_ = 0, hcap_ = 0, hand_ = 0;
  uint8_t* data_ = nullptr;
  uint32_t* key_ = nullptr;      // (fid<<24)|pno  ; NONE = trong
  uint8_t* ref_ = nullptr;
  uint32_t* hslot_ = nullptr;    // bang bam -> vi tri trang
  IFile* files_[16] = {};
  int nfiles_ = 0;
};

class Package {
 public:
  bool open(IFileSystem* fs, const char* dir, PageCache* cache);
  void close();
  bool ok() const { return ok_; }
  // dau van tay cua goi ban do (bang chi duong do app tinh phai cung ban ban do)
  uint32_t key() const { return numSeg * 2654435761u ^ numNodes * 40503u ^ numPts * 2246822519u ^ numJunc; }
  // so luong
  uint32_t numSeg = 0, numRoutSeg = 0, numJunc = 0, numNodes = 0, numArcNodes = 0, numPts = 0, numNames = 0;
  // doan / diem / nga re / ten
  bool seg(uint32_t i, SegRec& s) { return c_->read(fseg_, 16 + i * 32, &s, 32); }
  LatLonE7 point(uint32_t i) { LatLonE7 p{0, 0}; c_->read(fgeom_, 12 + i * 8, &p, 8); return p; }
  bool junc(uint32_t j, JuncRec& r) { return c_->read(fjunc_, 12 + j * 16, &r, 16); }
  uint32_t juncOut(uint32_t k) { return c_->u32(fjunc_, juncOutBase_ + k * 4); }
  int name(uint32_t id, char* buf, int cap);
  // luoi o vuong (tim doan duong gan 1 diem)
  int32_t gLat0 = 0, gLon0 = 0, gStep = 1; uint32_t gRows = 0, gCols = 0;
  bool cell(uint32_t r, uint32_t c, uint32_t& b, uint32_t& e);
  uint32_t cellSeg(uint32_t k) { return c_->u32(fgrid_, gridListBase_ + k * 4); }
  // vung nuoc / cong vien
  uint32_t numArea = 0;
  bool areaCell(uint32_t r, uint32_t c, uint32_t& b, uint32_t& e);
  uint32_t areaCellPoly(uint32_t k) { return c_->u32(farea_, areaListBase_ + k * 4); }
  bool areaPoly(uint32_t i, uint32_t& off, uint16_t& n, uint8_t& cls);
  LatLonE7 areaPoint(uint32_t i) { LatLonE7 p{0, 0}; c_->read(farea_, areaPtsBase_ + i * 8, &p, 8); return p; }
  // CH
  uint32_t nodeArc(uint32_t n) { return c_->u32(fnode_, 16 + n * 4); }           // bit31 = ban sao
  uint32_t arcNode(uint32_t a) { return c_->u32(fnode_, 16 + numNodes * 4 + a * 4); }
  bool inBigCC(uint32_t n) { uint8_t v = 0; if (fcc_ < 0) return true; c_->read(fcc_, 12 + n, &v, 1); return v != 0; }
  uint32_t chEdges(bool fwd, uint32_t n, ChEdge* buf, uint32_t cap);   // so canh (co the > cap)
  bool chFindEdge(bool fwd, uint32_t n, uint32_t target, ChEdge& out);   // tim nhi phan (danh sach sap theo n)
  // dieu kien theo gio
  uint32_t numConds = 0, slotMin = 15;
  void activeConds(uint32_t slot, uint8_t* act);                 // act[numConds]
  bool condSetBlocked(uint32_t set, const uint8_t* act);
  static uint32_t slotOf(int weekday_mon0, int hour, int minute, uint32_t slotMin) { return (uint32_t)((weekday_mon0 * 24 * 60 + hour * 60 + minute) / slotMin); }
  // tim kiem
  uint32_t numSearch = 0;
  bool searchRec(uint32_t i, SearchRec& r) { return c_->read(fsearch_, 12 + i * 16, &r, 16); }
  bool searchKey(const SearchRec& r, char* buf, int cap);
  bool searchDisp(const SearchRec& r, char* buf, int cap);
  // duong lon cho zoom xa
  uint32_t numOvw = 0;
  bool ovw(uint32_t i, uint32_t& off, uint32_t& nm, uint16_t& n, uint8_t& cls);
  LatLonE7 ovwPoint(uint32_t i) { LatLonE7 p{0, 0}; c_->read(fovw_, ovwPtsBase_ + i * 8, &p, 8); return p; }
  PageCache* cache() { return c_; }

 private:
  IFileSystem* fs_ = nullptr; PageCache* c_ = nullptr; bool ok_ = false;
  IFile* files_[12] = {};
  int fseg_ = -1, fgeom_ = -1, fjunc_ = -1, fnames_ = -1, fgrid_ = -1, fnode_ = -1, fcc_ = -1, fch_ = -1, fconds_ = -1, fsearch_ = -1, farea_ = -1, fovw_ = -1;
  uint32_t juncOutBase_ = 0, gridOffBase_ = 0, gridListBase_ = 0, namesBlob_ = 0;
  uint32_t areaRecBase_ = 0, areaPtsBase_ = 0, areaOffBase_ = 0, areaListBase_ = 0;
  uint32_t chSetOff_ = 0, chSetList_ = 0, chFwOff_ = 0, chFwE_ = 0, chBwOff_ = 0, chBwE_ = 0;
  uint32_t searchBlob_ = 0, ovwPtsBase_ = 0;
  int openOne(const char* dir, const char* nm, uint32_t magic, bool required);
};

}  // namespace nav
