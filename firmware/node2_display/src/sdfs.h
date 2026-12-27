// Noi chua goi ban do: the nho (SD qua SPI3) hoac, khi khong co the, bo nho flash trong ESP32-S3 (LittleFS,
// phan vung "spiffs" ~11,9 MB trong partitions_nocard.csv) -> chi vua goi nho (vd quan 12), nap tu laptop:
//   pio run -e node2 -t uploadfs      (chep thu muc firmware/node2_display/data/ vao flash)
// Doc ngau nhien (nav::IFileSystem) + quan ly thu muc (nav::IStoreFS) dung chung API fs::FS cho ca 2.
// Tat ca chay trong loop() (1 luong) nen khong can khoa; may chu HTTP cung xu ly trong loop().
#pragma once
#include <SD.h>
#include <SPI.h>
#include <LittleFS.h>
#include "smap.h"
#include "map_store.h"

namespace store {
inline fs::FS* cur = &SD;         // doi sang &LittleFS khi khong co the
inline bool flash = false;
inline void useFlash() { cur = &LittleFS; flash = true; }
inline void useSD() { cur = &SD; flash = false; }
inline uint64_t total() { return flash ? (uint64_t)LittleFS.totalBytes() : SD.totalBytes(); }
inline uint64_t used() { return flash ? (uint64_t)LittleFS.usedBytes() : SD.usedBytes(); }
}

class SdFile : public nav::IFile {
 public:
  File f; uint32_t sz = 0, pos = 0xFFFFFFFF;
  bool read(uint32_t off, void* dst, uint32_t len) override {
    if (pos != off && !f.seek(off)) return false;
    int n = f.read((uint8_t*)dst, len); pos = n > 0 ? off + (uint32_t)n : 0xFFFFFFFF;
    return n == (int)len;
  }
  uint32_t size() const override { return sz; }
};

class SdReadFS : public nav::IFileSystem {
 public:
  nav::IFile* open(const char* p) override {
    File f = store::cur->open(p, FILE_READ); if (!f || f.isDirectory()) return nullptr;
    SdFile* x = new SdFile; x->f = f; x->sz = (uint32_t)f.size(); return x;
  }
  void close(nav::IFile* f) override { SdFile* x = (SdFile*)f; x->f.close(); delete x; }
};

class SdWFile : public nav::IWFile {
 public:
  File f;
  size_t write(const uint8_t* d, size_t n) override { return f.write(d, n); }
  void close() override { f.close(); delete this; }
};

class SdStoreFS : public nav::IStoreFS {
 public:
  void listDirs(const char* dir, void (*cb)(const char*, void*), void* u) override {
    File d = store::cur->open(dir); if (!d || !d.isDirectory()) return;
    for (File e = d.openNextFile(); e; e = d.openNextFile()) { if (e.isDirectory()) { const char* n = strrchr(e.name(), '/'); cb(n ? n + 1 : e.name(), u); } e.close(); }
    d.close();
  }
  bool readText(const char* p, char* buf, size_t cap) override {
    File f = store::cur->open(p, FILE_READ); if (!f) return false; size_t n = f.read((uint8_t*)buf, cap - 1); buf[n] = 0; f.close(); return true;
  }
  bool writeText(const char* p, const char* s) override { File f = store::cur->open(p, FILE_WRITE); if (!f) return false; f.print(s); f.close(); return true; }
  bool exists(const char* p) override { return store::cur->exists(p); }
  bool mkdir(const char* p) override { return store::cur->mkdir(p); }
  bool removeFile(const char* p) override { return store::cur->remove(p); }
  bool removeTree(const char* p) override {
    File d = store::cur->open(p); if (!d) return true;
    if (!d.isDirectory()) { d.close(); return store::cur->remove(p); }
    char child[96];
    for (;;) {   // xoa tung muc (moi lan mo lai thu muc vi xoa lam hong vong lap)
      File e = d.openNextFile(); if (!e) break;
      const char* n = strrchr(e.name(), '/'); snprintf(child, sizeof child, "%s/%s", p, n ? n + 1 : e.name());
      bool isDir = e.isDirectory(); e.close();
      if (isDir) removeTree(child); else store::cur->remove(child);
      d.close(); d = store::cur->open(p);
    }
    d.close(); return store::cur->rmdir(p);
  }
  bool rename(const char* a, const char* b) override { return store::cur->rename(a, b); }
  uint64_t freeBytes() override { return store::total() - store::used(); }
  uint64_t totalBytes() override { return store::total(); }
  uint64_t fileSize(const char* p) override { File f = store::cur->open(p, FILE_READ); if (!f) return 0; uint64_t s = f.size(); f.close(); return s; }
  nav::IWFile* openWrite(const char* p) override { File f = store::cur->open(p, FILE_WRITE); if (!f) return nullptr; SdWFile* w = new SdWFile; w->f = f; return w; }
};
