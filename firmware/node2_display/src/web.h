// May chu HTTP tren diem phat Wi-Fi cua node 2 (192.168.4.1) - nhan / xoa ban do.
//   GET  /api/info                      -> {"free_mb":..,"active":"hcm","maps":[...],"upload":{...}}
//   POST /api/upload/begin   (than = manifest.json)        -> bat dau (kiem dung luong, chep tiep neu trung manifest)
//   POST /api/upload/file?name=seg.bin  (multipart)        -> ghi + tinh CRC-32; sai CRC/kich thuoc -> loi, file bi xoa
//   POST /api/upload/commit                                -> doi goi .part thanh goi dung duoc
//   POST /api/maps/delete?id=dng    POST /api/maps/activate?id=hcm
//   GET  /                                                  -> trang quan ly cho may tinh (chon thu muc goi ban do)
// App dien thoai dung dung cac API nay (app/lib/map_transfer.dart).
#pragma once
#include <WebServer.h>
#include "node2_app.h"

namespace web {

static WebServer server(80);
static app::Node2App* A = nullptr;
static int upErr = 0;
static char jbuf[2048];

static const char kPage[] PROGMEM = R"HTML(<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Bản đồ - Màn hình xe</title><style>body{font-family:sans-serif;max-width:640px;margin:20px auto;padding:0 12px}
button{padding:6px 12px}li{margin:6px 0}#log{white-space:pre-wrap;background:#f3f3f3;padding:8px}</style>
<h2>Bản đồ trên thẻ nhớ</h2><div id="free"></div><ul id="maps"></ul>
<h3>Chép bản đồ mới</h3><p>Chọn THƯ MỤC đã giải nén (có manifest.json + các file .bin):</p>
<input type="file" id="dir" webkitdirectory multiple><button onclick="up()">Chép</button><div id="log"></div>
<script>
const L=s=>document.getElementById('log').textContent+=s+'\n';
async function info(){const j=await (await fetch('/api/info')).json();document.getElementById('free').textContent='Còn trống: '+j.free_mb+' MB';
const ul=document.getElementById('maps');ul.innerHTML='';for(const m of j.maps){const li=document.createElement('li');
li.textContent=m.name+' ('+m.id+', '+m.mb+' MB, '+m.date+')'+(m.active?' - đang dùng':'')+(m.partial?' - chép dở':'')+' ';
const b=document.createElement('button');b.textContent='Xóa';b.onclick=async()=>{if(confirm('Xóa '+m.name+'?')){await fetch('/api/maps/delete?id='+m.id,{method:'POST'});info();}};
li.appendChild(b);ul.appendChild(li);}}
async function up(){const fs=[...document.getElementById('dir').files];const by={};for(const f of fs)by[f.name]=f;
if(!by['manifest.json']){L('Không thấy manifest.json');return;}const man=await by['manifest.json'].text();
let r=await (await fetch('/api/upload/begin',{method:'POST',body:man})).json();if(!r.ok){L('Lỗi: '+r.err);return;}
for(const n of r.need){if(!by[n]){L('Thiếu file '+n);return;}for(let k=0;k<3;k++){L('Chép '+n+' ('+(by[n].size/1e6).toFixed(1)+' MB)...');
const fd=new FormData();fd.append('f',by[n],n);const x=await (await fetch('/api/upload/file?name='+n,{method:'POST',body:fd})).json();
if(x.ok)break;L('  lỗi '+x.err+', chép lại');if(k==2)return;}}
r=await (await fetch('/api/upload/commit',{method:'POST'})).json();L(r.ok?'Xong!':'Lỗi: '+r.err);info();}
info();</script></html>)HTML";

static void sendJson(int code, const char* s) { server.send(code, "application/json", s); }
static void sendErr(int e) { snprintf(jbuf, sizeof jbuf, "{\"ok\":false,\"err\":\"%s\",\"code\":%d}", nav::storeErrText(e), e); sendJson(e == nav::ST_OK ? 200 : 400, jbuf); }

static void info() {
  nav::MapStore& S = A->store();
  size_t k = (size_t)snprintf(jbuf, sizeof jbuf, "{\"fw\":6,\"free_mb\":%u,\"active\":\"%s\",\"maps\":[", (unsigned)S.freeMB(), S.activeId());
  for (int i = 0; i < S.count() && k < sizeof jbuf - 200; i++) {
    const nav::MapInfo& m = S.at(i);
    k += (size_t)snprintf(jbuf + k, sizeof jbuf - k, "%s{\"id\":\"%s\",\"name\":\"%s\",\"date\":\"%s\",\"mb\":%u,\"active\":%s,\"partial\":%s}",
                          i ? "," : "", m.id, m.name, m.date, (unsigned)m.mb, m.active ? "true" : "false", m.partial ? "true" : "false");
  }
  k += (size_t)snprintf(jbuf + k, sizeof jbuf - k, "],\"upload\":");
  size_t u = S.uploadStatus(jbuf + k, sizeof jbuf - k - 2); k += u ? u : 0; if (!u) k += (size_t)snprintf(jbuf + k, sizeof jbuf - k, "null");
  snprintf(jbuf + k, sizeof jbuf - k, "}");
  sendJson(200, jbuf);
}

static void begin(app::Node2App* a) {
  A = a;
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html; charset=utf-8", kPage); });
  server.on("/api/info", HTTP_GET, [] { A->noteUploadActivity(millis()); info(); });
  server.on("/api/upload/begin", HTTP_POST, [] {
    A->noteUploadActivity(millis());
    const String& m = server.arg("plain");
    int e = A->store().beginUpload(m.c_str(), m.length());
    if (e) { sendErr(e); return; }
    size_t k = (size_t)snprintf(jbuf, sizeof jbuf, "{\"ok\":true,");
    char st[1024]; A->store().uploadStatus(st, sizeof st);
    const char* need = strstr(st, "\"need\":");   // tra ve luon danh sach file can chep
    snprintf(jbuf + k, sizeof jbuf - k, "%s", need ? need : "\"need\":[]}");
    sendJson(200, jbuf);
  });
  server.on("/api/upload/file", HTTP_POST,
    [] { if (upErr) sendErr(upErr); else sendJson(200, "{\"ok\":true}"); },
    [] {
      HTTPUpload& u = server.upload();
      A->noteUploadActivity(millis());
      if (u.status == UPLOAD_FILE_START) upErr = A->store().openFile(server.arg("name").c_str());
      else if (u.status == UPLOAD_FILE_WRITE) { if (!upErr) upErr = A->store().write(u.buf, u.currentSize); }
      else if (u.status == UPLOAD_FILE_END) { if (!upErr) upErr = A->store().finishFile(); }
      else if (u.status == UPLOAD_FILE_ABORTED) { A->store().abort(); upErr = nav::ST_IO; }
    });
  server.on("/api/upload/commit", HTTP_POST, [] {
    A->beforeCommit(A->store().uploadId());
    int e = A->store().commit();
    A->afterStoreChange();
    if (e) sendErr(e); else sendJson(200, "{\"ok\":true}");
  });
  server.on("/api/maps/delete", HTTP_POST, [] {
    sm::CanFrame f = sm::packMapCmd(sm::MAPCMD_DELETE, server.arg("id").c_str());   // cung duong xu ly voi lenh tu app qua BLE
    A->onCan(millis(), f); sendJson(200, "{\"ok\":true}");
  });
  server.on("/api/maps/activate", HTTP_POST, [] {
    sm::CanFrame f = sm::packMapCmd(sm::MAPCMD_ACTIVATE, server.arg("id").c_str());
    A->onCan(millis(), f); sendJson(200, "{\"ok\":true}");
  });
  server.onNotFound([] { server.send(404, "text/plain", "404"); });
}

}  // namespace web
