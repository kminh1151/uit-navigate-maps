#include "map_store.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace nav {

static uint32_t kCrcTab[256];
static bool kCrcInit = false;
uint32_t crc32Update(uint32_t crc, const uint8_t* d, size_t n) {
  if (!kCrcInit) {
    for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; kCrcTab[i] = c; }
    kCrcInit = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < n; i++) crc = kCrcTab[(crc ^ d[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

const char* storeErrText(int e) {
  switch (e) {
    case ST_OK: return "ok"; case ST_BAD_ID: return "ma vung sai"; case ST_BAD_MANIFEST: return "manifest loi";
    case ST_NO_SPACE: return "the nho khong du cho"; case ST_NOT_IN_MANIFEST: return "file khong co trong manifest";
    case ST_SIZE: return "sai kich thuoc"; case ST_CRC: return "sai CRC"; case ST_IO: return "loi ghi the nho";
    case ST_INCOMPLETE: return "con thieu file"; case ST_NO_UPLOAD: return "chua bat dau chep"; case ST_NOT_FOUND: return "khong co ban do nay";
    case ST_BUSY: return "dang ban";
  }
  return "?";
}

bool MapStore::validId(const char* id) {
  size_t n = strlen(id); if (n < 1 || n > 6) return false;
  for (size_t i = 0; i < n; i++) { char c = id[i]; if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false; }
  return true;
}

// ---------- doc JSON toi gian (chi cac truong can thiet, manifest do tools/mapgen/pack_region.py tao) ----------
static const char* jkey(const char* js, const char* key) {
  char pat[40]; snprintf(pat, sizeof pat, "\"%s\"", key);
  const char* p = strstr(js, pat); if (!p) return nullptr;
  p += strlen(pat); while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
  if (*p != ':') return nullptr; p++;
  while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
  return p;
}
static bool jstr(const char* js, const char* key, char* out, size_t cap) {
  const char* p = jkey(js, key); if (!p || *p != '"') return false; p++;
  size_t k = 0; while (*p && *p != '"' && k + 1 < cap) { if (*p == '\\' && p[1]) p++; out[k++] = *p++; }
  out[k] = 0; return *p == '"';
}

bool MapStore::parseManifest(const char* js, MapInfo& mi, char names[][24], uint32_t* sizes, uint32_t* crcs, int& nf) {
  char fmt[8]; if (!jstr(js, "format", fmt, sizeof fmt) || strcmp(fmt, "SMAP")) return false;
  if (!jstr(js, "id", mi.id, sizeof mi.id) || !validId(mi.id)) return false;
  {   // ten hien thi: dai qua thi CAT GON (khong bao loi) - vd "Quan 12 (goi nho, vua bo nho trong ESP32)" = 52 byte
    const char* p = jkey(js, "name"); if (!p || *p != '"') return false; p++;
    size_t k = 0; bool cut = false; while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; if (k + 1 < sizeof mi.name) mi.name[k++] = *p; else cut = true; p++; }
    if (*p != '"') return false;
    if (cut) {   // khong cat giua 1 ky tu UTF-8
      while (k > 0 && ((uint8_t)mi.name[k - 1] & 0xC0) == 0x80) k--;
      if (k > 0 && ((uint8_t)mi.name[k - 1] & 0xC0) == 0xC0) k--;
    }
    mi.name[k] = 0;
  }
  char d[12]; if (jstr(js, "osm_date", d, sizeof d) && strlen(d) == 10) snprintf(mi.date, sizeof mi.date, "%.2s/%.2s/%.4s", d + 8, d + 5, d);
  const char* b = jkey(js, "bbox"); if (!b || *b != '[') return false; b++;
  for (int i = 0; i < 4; i++) {
    char* e; double v = strtod(b, &e); if (e == b) return false;
    mi.bbox[i] = (int32_t)(v * 1e7 + (v >= 0 ? 0.5 : -0.5)); b = e; while (*b == ',' || *b == ' ' || *b == '\n') b++;
  }
  // "files": [ {"name": "seg.bin", "size": 123, "crc32": 456}, ... ]
  const char* f = jkey(js, "files"); nf = 0; uint64_t tot = 0;
  if (!f || *f != '[') return false;
  const char* end = strchr(f, ']'); if (!end) return false;
  while (nf < MAX_FILES) {
    const char* o = strchr(f, '{'); if (!o || o > end) break;
    const char* c = strchr(o, '}'); if (!c || c > end) return false;
    char tmp[160]; size_t L = (size_t)(c - o + 1); if (L >= sizeof tmp) return false; memcpy(tmp, o, L); tmp[L] = 0;
    if (!jstr(tmp, "name", names[nf], 24)) return false;
    for (const char* q = names[nf]; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '.' || *q == '_')) return false;  // chan "../"
    const char* s = jkey(tmp, "size"); const char* r = jkey(tmp, "crc32"); if (!s || !r) return false;
    sizes[nf] = (uint32_t)strtoul(s, nullptr, 10); crcs[nf] = (uint32_t)strtoul(r, nullptr, 10);
    tot += sizes[nf]; nf++; f = c + 1;
  }
  if (nf == 0) return false;
  mi.mb = (uint32_t)((tot + 999999) / 1000000);
  return true;
}

// ---------- quet the ----------
void MapStore::begin(IStoreFS* fs, const char* root) {
  fs_ = fs; snprintf(root_, sizeof root_, "%s", root);
  if (!fs_->exists(root_)) fs_->mkdir(root_);
  char p[40], a[16] = ""; snprintf(p, sizeof p, "%s/active.txt", root_);
  if (fs_->readText(p, a, sizeof a)) { char* nl = strpbrk(a, "\r\n "); if (nl) *nl = 0; if (validId(a)) snprintf(active_, sizeof active_, "%s", a); }
  refresh();
}

void MapStore::onDir(const char* name, void* u) {
  MapStore* s = (MapStore*)u;
  char id[16]; snprintf(id, sizeof id, "%s", name);
  size_t n = strlen(id); bool part = n > 5 && !strcmp(id + n - 5, ".part");
  if (part) id[n - 5] = 0;
  if (validId(id)) s->loadInfo(name, part);
}

void MapStore::loadInfo(const char* dirName, bool partial) {
  if (n_ >= MAX_MAPS) return;
  char p[96]; snprintf(p, sizeof p, "%s/%s/manifest.json", root_, dirName);
  static char js[3072];
  if (!fs_->readText(p, js, sizeof js)) return;
  MapInfo mi; char names[MAX_FILES][24]; uint32_t sz[MAX_FILES], cr[MAX_FILES]; int nf;
  if (!parseManifest(js, mi, names, sz, cr, nf)) return;
  // goi day du: moi file phai co mat va dung kich thuoc (CRC da kiem luc chep)
  if (!partial) for (int i = 0; i < nf; i++) {
    snprintf(p, sizeof p, "%s/%.12s/%.23s", root_, dirName, names[i]);
    if (fs_->fileSize(p) != sz[i]) return;
  }
  mi.partial = partial; mi.active = !partial && !strcmp(mi.id, active_);
  maps_[n_++] = mi;
}

void MapStore::refresh() {
  n_ = 0; fs_->listDirs(root_, onDir, this);
  // dang dung len dau, roi theo ten
  for (int i = 0; i < n_; i++) for (int j = i + 1; j < n_; j++) {
    bool sw = (maps_[j].active && !maps_[i].active) || (maps_[j].active == maps_[i].active && strcmp(maps_[j].name, maps_[i].name) < 0);
    if (sw) { MapInfo t = maps_[i]; maps_[i] = maps_[j]; maps_[j] = t; }
  }
  if (active_[0] && activeIndex() < 0) active_[0] = 0;   // goi dang dung da mat / hong
  free_mb_ = (uint32_t)(fs_->freeBytes() / 1000000ull);
}

int MapStore::find(const char* id) const { for (int i = 0; i < n_; i++) if (!maps_[i].partial && !strcmp(maps_[i].id, id)) return i; return -1; }
int MapStore::activeIndex() const { return active_[0] ? find(active_) : -1; }
void MapStore::dirOf(const char* id, char* out, size_t cap) const { snprintf(out, cap, "%s/%s", root_, id); }

bool MapStore::setActive(const char* id) {
  if (id[0] && find(id) < 0) return false;
  snprintf(active_, sizeof active_, "%s", id);
  char p[40]; snprintf(p, sizeof p, "%s/active.txt", root_);
  fs_->writeText(p, active_);
  for (int i = 0; i < n_; i++) maps_[i].active = !maps_[i].partial && !strcmp(maps_[i].id, active_);
  return true;
}

int MapStore::remove(const char* id) {
  if (!validId(id)) return ST_BAD_ID;
  if (up_.active && !strcmp(up_.id, id)) abort();
  char p[48]; bool any = false;
  snprintf(p, sizeof p, "%s/%s", root_, id); if (fs_->exists(p)) { if (!fs_->removeTree(p)) return ST_IO; any = true; }
  snprintf(p, sizeof p, "%s/%s.part", root_, id); if (fs_->exists(p)) { if (!fs_->removeTree(p)) return ST_IO; any = true; }
  if (!strcmp(active_, id)) setActive("");
  refresh();
  return any ? ST_OK : ST_NOT_FOUND;
}

int MapStore::findCovering(int32_t lat, int32_t lon) const {
  int best = -1; double ba = 1e30;
  for (int i = 0; i < n_; i++) {
    const MapInfo& m = maps_[i]; if (m.partial || !m.contains(lat, lon)) continue;
    double a = (double)(m.bbox[2] - m.bbox[0]) * (double)(m.bbox[3] - m.bbox[1]);
    if (a < ba) { ba = a; best = i; }
  }
  return best;
}

uint32_t MapStore::usedMB() const { uint32_t s = 0; for (int i = 0; i < n_; i++) s += maps_[i].mb; return s; }

// ---------- chep qua Wi-Fi ----------
int MapStore::beginUpload(const char* js, size_t n) {
  if (up_.f) { up_.f->close(); up_.f = nullptr; }
  static char buf[3072]; if (n >= sizeof buf) return ST_BAD_MANIFEST;
  memcpy(buf, js, n); buf[n] = 0;
  MapInfo mi; Up u;
  if (!parseManifest(buf, mi, u.names, u.sizes, u.crcs, u.nfiles)) return ST_BAD_MANIFEST;
  char dir[48], p[72]; snprintf(dir, sizeof dir, "%s/%s.part", root_, mi.id);
  // chep tiep: giu cac file da .ok neu manifest giong het lan truoc
  static char old[3072]; snprintf(p, sizeof p, "%s/manifest.json", dir);
  bool resume = fs_->readText(p, old, sizeof old) && !strcmp(old, buf);
  if (!resume) { if (fs_->exists(dir)) fs_->removeTree(dir); if (!fs_->mkdir(dir) || !fs_->writeText(p, buf)) return ST_IO; }
  uint64_t need = 0;
  for (int i = 0; i < u.nfiles; i++) {
    u.done[i] = false;
    if (resume) {
      char okp[80], okv[16] = ""; snprintf(okp, sizeof okp, "%s/%s.ok", dir, u.names[i]);
      snprintf(p, sizeof p, "%s/%s", dir, u.names[i]);
      if (fs_->readText(okp, okv, sizeof okv) && strtoul(okv, nullptr, 10) == u.crcs[i] && fs_->fileSize(p) == u.sizes[i]) u.done[i] = true;
    }
    if (!u.done[i]) need += u.sizes[i];
  }
  if (fs_->freeBytes() < need + 8000000ull) { if (!resume) fs_->removeTree(dir); return ST_NO_SPACE; }   // chua 8 MB du phong
  snprintf(u.id, sizeof u.id, "%s", mi.id); u.active = true; u.cur = -1; u.f = nullptr;
  up_ = u;
  return ST_OK;
}

int MapStore::openFile(const char* name) {
  if (!up_.active) return ST_NO_UPLOAD;
  if (up_.f) { up_.f->close(); up_.f = nullptr; }
  int k = -1; for (int i = 0; i < up_.nfiles; i++) if (!strcmp(up_.names[i], name)) k = i;
  if (k < 0) return ST_NOT_IN_MANIFEST;
  char p[80]; snprintf(p, sizeof p, "%s/%s.part/%s.ok", root_, up_.id, name); fs_->removeFile(p);
  snprintf(p, sizeof p, "%s/%s.part/%s", root_, up_.id, name);
  up_.f = fs_->openWrite(p); if (!up_.f) return ST_IO;
  up_.cur = k; up_.done[k] = false; up_.wrote = 0; up_.crc = 0;
  return ST_OK;
}

int MapStore::write(const uint8_t* d, size_t n) {
  if (!up_.active || !up_.f || up_.cur < 0) return ST_NO_UPLOAD;
  if ((uint64_t)up_.wrote + n > up_.sizes[up_.cur]) return ST_SIZE;
  if (up_.f->write(d, n) != n) return ST_IO;
  up_.crc = crc32Update(up_.crc, d, n); up_.wrote += (uint32_t)n;
  return ST_OK;
}

int MapStore::finishFile() {
  if (!up_.active || !up_.f || up_.cur < 0) return ST_NO_UPLOAD;
  up_.f->close(); up_.f = nullptr;
  int k = up_.cur; up_.cur = -1;
  char p[80]; snprintf(p, sizeof p, "%s/%s.part/%s", root_, up_.id, up_.names[k]);
  if (up_.wrote != up_.sizes[k]) { fs_->removeFile(p); return ST_SIZE; }
  if (up_.crc != up_.crcs[k]) { fs_->removeFile(p); return ST_CRC; }
  char okp[88], v[16]; snprintf(okp, sizeof okp, "%s.ok", p); snprintf(v, sizeof v, "%lu", (unsigned long)up_.crc);
  if (!fs_->writeText(okp, v)) return ST_IO;
  up_.done[k] = true;
  return ST_OK;
}

int MapStore::commit(bool* replacedActive) {
  if (!up_.active) return ST_NO_UPLOAD;
  for (int i = 0; i < up_.nfiles; i++) if (!up_.done[i]) return ST_INCOMPLETE;
  char part[48], dst[48], p[88];
  snprintf(part, sizeof part, "%s/%s.part", root_, up_.id); snprintf(dst, sizeof dst, "%s/%s", root_, up_.id);
  for (int i = 0; i < up_.nfiles; i++) { snprintf(p, sizeof p, "%s/%s.ok", part, up_.names[i]); fs_->removeFile(p); }
  bool wasActive = !strcmp(active_, up_.id);
  if (replacedActive) *replacedActive = wasActive;
  if (fs_->exists(dst) && !fs_->removeTree(dst)) return ST_IO;   // ban cu cung vung (ben goi da dong neu dang dung)
  if (!fs_->rename(part, dst)) return ST_IO;
  up_.active = false;
  refresh();
  if (!active_[0] || wasActive) setActive(up_.id);
  return ST_OK;
}

int MapStore::abort() {
  if (up_.f) { up_.f->close(); up_.f = nullptr; }
  up_.active = false;   // giu .part de lan sau chep tiep; xoa han bang remove(ma)
  return ST_OK;
}

size_t MapStore::uploadStatus(char* out, size_t cap) const {
  size_t k = (size_t)snprintf(out, cap, "{\"id\":\"%s\",\"active\":%s,\"done\":[", up_.id, up_.active ? "true" : "false");
  bool first = true;
  for (int i = 0; i < up_.nfiles && k < cap; i++) if (up_.done[i]) { k += (size_t)snprintf(out + k, cap - k, "%s\"%s\"", first ? "" : ",", up_.names[i]); first = false; }
  if (k < cap) k += (size_t)snprintf(out + k, cap - k, "],\"need\":["); first = true;
  for (int i = 0; i < up_.nfiles && k < cap; i++) if (!up_.done[i]) { k += (size_t)snprintf(out + k, cap - k, "%s\"%s\"", first ? "" : ",", up_.names[i]); first = false; }
  if (k < cap) k += (size_t)snprintf(out + k, cap - k, "]}");
  return k < cap ? k : 0;
}

}  // namespace nav
