// He thong file tren may tinh cho bo gia lap (thiet bi that dung the SD).
#pragma once
#include <cstdio>
#include "smap.h"
struct StdFile : nav::IFile {
  FILE* f; uint32_t sz; uint64_t reads = 0, bytes = 0;
  bool read(uint32_t off, void* d, uint32_t n) override { reads++; bytes += n; fseek(f, off, SEEK_SET); return fread(d, 1, n, f) == n; }
  uint32_t size() const override { return sz; }
};
struct StdFS : nav::IFileSystem {
  nav::IFile* open(const char* p) override { FILE* f = fopen(p, "rb"); if (!f) return nullptr; auto* x = new StdFile; x->f = f; fseek(f, 0, SEEK_END); x->sz = (uint32_t)ftell(f); return x; }
  void close(nav::IFile* f) override { fclose(((StdFile*)f)->f); delete f; }
};
