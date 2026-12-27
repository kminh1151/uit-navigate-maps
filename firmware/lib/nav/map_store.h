// map_store.h - quan ly cac goi ban do vung tren the nho cua node 2.
//
//   /maps/<ma>/            goi dang dung duoc (manifest.json + *.bin)      vd /maps/hcm, /maps/dng
//   /maps/<ma>.part/       goi dang chep do qua Wi-Fi (chua dung)          -> xoa hoac chep tiep
//   /maps/active.txt       ma vung dang dung
//
// Chep ban do tu app (qua Wi-Fi cua node 2) - MOI FILE deu duoc kiem kich thuoc + CRC-32 (zlib) theo manifest:
//   beginUpload(manifest) -> [openFile(ten) -> write()... -> finishFile()] x n -> commit()
//   File nao sai CRC bi xoa ngay (app chep lai rieng file do). Mat Wi-Fi giua chung: cac file da xong (.ok) duoc giu,
//   lan sau app hoi uploadStatus() va chi chep file con thieu.
//   commit() chi thay goi cu cung ma (vd cap nhat TP.HCM thang moi) khi TAT CA file da dung -> khong bao gio
//   con lai mot goi "nua cu nua moi".
// Xoa: remove(ma) xoa ca thu muc; neu la goi dang dung thi ben goi (DisplayNode) phai dong Package truoc.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace nav {

class IWFile {
 public:
  virtual ~IWFile() {}
  virtual size_t write(const uint8_t* d, size_t n) = 0;
  virtual void close() = 0;            // dong + giai phong
};

class IStoreFS {
 public:
  virtual ~IStoreFS() {}
  // goi cb(ten) cho moi thu muc con truc tiep cua dir
  virtual void listDirs(const char* dir, void (*cb)(const char* name, void* u), void* u) = 0;
  virtual bool readText(const char* path, char* buf, size_t cap) = 0;
  virtual bool writeText(const char* path, const char* s) = 0;
  virtual bool exists(const char* path) = 0;
  virtual bool mkdir(const char* path) = 0;
  virtual bool removeFile(const char* path) = 0;
  virtual bool removeTree(const char* path) = 0;
  virtual bool rename(const char* from, const char* to) = 0;
  virtual uint64_t freeBytes() = 0;
  virtual uint64_t totalBytes() = 0;
  virtual uint64_t fileSize(const char* path) = 0;   // 0 neu khong co
  virtual IWFile* openWrite(const char* path) = 0;   // tao moi (xoa noi dung cu)
};

uint32_t crc32Update(uint32_t crc, const uint8_t* d, size_t n);   // crc khoi dau 0, giong zlib.crc32

struct MapInfo {
  char id[8] = "";
  char name[48] = "";
  char date[12] = "";          // ngay du lieu OSM (dd/mm/yyyy)
  int32_t bbox[4] = {0, 0, 0, 0};   // minLat, minLon, maxLat, maxLon (1e-7 do)
  uint32_t mb = 0;
  bool active = false, partial = false;
  bool contains(int32_t lat, int32_t lon, int32_t marginE7 = 0) const {
    return lat >= bbox[0] - marginE7 && lat <= bbox[2] + marginE7 && lon >= bbox[1] - marginE7 && lon <= bbox[3] + marginE7;
  }
};

enum StoreErr : int {
  ST_OK = 0, ST_BAD_ID = -1, ST_BAD_MANIFEST = -2, ST_NO_SPACE = -3, ST_NOT_IN_MANIFEST = -4, ST_SIZE = -5, ST_CRC = -6,
  ST_IO = -7, ST_INCOMPLETE = -8, ST_NO_UPLOAD = -9, ST_NOT_FOUND = -10, ST_BUSY = -11
};
const char* storeErrText(int e);

class MapStore {
 public:
  static const int MAX_MAPS = 40, MAX_FILES = 16;   // 40: du cho ca nuoc (35 khu vuc) tren 1 the
  void begin(IStoreFS* fs, const char* root = "/maps");
  void refresh();                                       // quet lai the nho
  int count() const { return n_; }
  const MapInfo& at(int i) const { return maps_[i]; }
  int find(const char* id) const;
  int activeIndex() const;
  const char* activeId() const { return active_; }
  bool setActive(const char* id);                       // "" = khong dung goi nao
  void dirOf(const char* id, char* out, size_t cap) const;
  int remove(const char* id);
  int findCovering(int32_t lat, int32_t lon) const;     // goi (da cai) chua vi tri, uu tien goi nho nhat
  uint32_t freeMB() const { return free_mb_; }        // doc lai khi refresh() (hoi the SD cham, khong goi moi khung hinh)
  uint32_t usedMB() const;

  // ---- chep qua Wi-Fi ----
  int beginUpload(const char* manifestJson, size_t n);  // doc ma, danh sach file; kiem dung luong
  int openFile(const char* name);                       // bat dau 1 file (ghi lai tu dau)
  int write(const uint8_t* d, size_t n);
  int finishFile();                                     // kiem kich thuoc + CRC -> danh dau .ok
  int commit(bool* replacedActive = nullptr);           // tat ca file .ok -> doi .part thanh goi dung duoc
  int abort();
  // trang thai cho app (JSON nho): {"id":"hcm","done":["seg.bin",...],"need":[...]}
  size_t uploadStatus(char* out, size_t cap) const;
  bool uploading() const { return up_.active; }
  const char* uploadId() const { return up_.id; }

  static bool validId(const char* id);
  static bool parseManifest(const char* js, MapInfo& mi, char names[][24], uint32_t* sizes, uint32_t* crcs, int& nfiles);

 private:
  IStoreFS* fs_ = nullptr;
  char root_[16] = "/maps";
  MapInfo maps_[MAX_MAPS]; int n_ = 0;
  char active_[8] = ""; uint32_t free_mb_ = 0;
  struct Up {
    bool active = false; char id[8] = ""; int nfiles = 0; char names[MAX_FILES][24]; uint32_t sizes[MAX_FILES], crcs[MAX_FILES];
    bool done[MAX_FILES]; int cur = -1; IWFile* f = nullptr; uint32_t wrote = 0, crc = 0;
  } up_;
  void loadInfo(const char* dirName, bool partial);
  static void onDir(const char* name, void* u);
};

}  // namespace nav
