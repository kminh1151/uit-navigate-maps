// Giao thức điện thoại <-> node 1 (ESP32-C3) qua BLE - bản v6.
// Khớp 1-1 với firmware/lib/core/protocol.h (sim/test_core.cpp kiểm phía C++, test/core_test.dart kiểm phía app).
// BLE: service 0xFFE0, characteristic 0xFFE1 (ghi + notify) như HC-08 cũ; ESP32-C3 nhận MTU 185 -> gói tối đa 182 byte.
// Khung trên luồng byte: [0xA5][type][len][payload][crc8]; xác thực bằng token 16 byte + mã 6 số hiện trên màn hình.
// v6: app KHÔNG còn gửi chỉ đường (màn hình tự dẫn đường offline). App gửi: điểm đến, lệnh bản đồ, người thân, giờ, cấu hình.
import 'dart:convert';
import 'dart:math';
import 'dart:typed_data';

const String kServiceUuid = '0000ffe0-0000-1000-8000-00805f9b34fb';
const String kCharUuid = '0000ffe1-0000-1000-8000-00805f9b34fb';
const int kFrameSync = 0xA5;
const int kCrc8Poly = 0x07;
const int kMaxPayload = 110;
const int kTokenLen = 16;
const int kBleChunk = 20; // an toàn khi chưa đổi MTU; sau requestMtu(185) dùng mtu - 3
const List<String> kDeviceNamePrefixes = ['ManHinhXe-'];

class F {
  static const time = 0x01, loc = 0x04, contact = 0x05, profile = 0x06, sosAck = 0x07, cmd = 0x08, cfg = 0x09,
      ping = 0x0A, auth = 0x0B, dest = 0x0C, map = 0x0D, tun = 0x0E;
  static const status = 0x81, event = 0x82, sosReq = 0x83, bike = 0x84, navStat = 0x85, mapStat = 0x86, mapItem = 0x89,
      destAck = 0x87, wifi = 0x88, pong = 0x8A, authResult = 0x8B, tunUp = 0x8C;
}

class Cmd { static const cancel = 1, testFall = 2, safe = 3, calibrate = 4, manualSos = 5, unpair = 6; }
class MapCmd { static const wifiOn = 1, wifiOff = 2, delete = 3, activate = 4, reqList = 5; }
class Evt { static const fall = 1, cancelled = 2, autoCancelled = 3, safe = 4, sosSentLte = 5; }
class Auth { static const ok = 0, needCode = 1, badCode = 2; }
class Flag { static const link = 1, powerLost = 2, overheat = 4, lte = 8, nav = 16, dispOk = 32; }
enum SosState { idle, countdown, sending, sent, cancelled }

/// Trạng thái dẫn đường của màn hình (nav::NavState trong firmware)
enum NavState { idle, onRoute, rerouting, noGps, arrived, noRoute, outOfMap }

/// Kết quả gửi điểm đến (F_DEST_ACK)
class DestResult {
  static const ok = 0, outOfMap = 1, noMap = 2, noRoute = 3, screenOffline = 4, slotsOnly = 7;
  static String text(int r) => switch (r) {
        ok => 'Màn hình đã nhận điểm đến và tính đường',
        outOfMap => 'Điểm đến nằm ngoài các bản đồ trên màn hình - hãy chép thêm bản đồ vùng đó',
        noMap => 'Màn hình chưa có bản đồ - vào tab Bản đồ để chép',
        noRoute => 'Không tìm được đường cho xe máy tới điểm này',
        screenOffline => 'Màn hình không trả lời (kiểm tra dây CAN / nguồn màn hình)',
        slotsOnly => 'Màn hình chỉ dẫn tới điểm đã chép vào thẻ: bấm ĐIỂM trên màn hình để chọn 1-10',
        _ => 'Lỗi $r',
      };
}

int crc8(List<int> d, [int crc = 0]) {
  for (final b in d) {
    crc ^= b;
    for (var i = 0; i < 8; i++) {
      crc = (crc & 0x80) != 0 ? ((crc << 1) ^ kCrc8Poly) & 0xFF : (crc << 1) & 0xFF;
    }
  }
  return crc;
}

Uint8List _frame(int type, List<int> payload) {
  if (payload.length > kMaxPayload) throw ArgumentError('payload quá dài');
  final body = [type, payload.length, ...payload];
  return Uint8List.fromList([kFrameSync, ...body, crc8(body)]);
}

/// Cắt thành các gói BLE (một khung có thể nằm trên nhiều gói)
List<Uint8List> chunk(Uint8List data, [int size = kBleChunk]) =>
    [for (var i = 0; i < data.length; i += size) Uint8List.sublistView(data, i, min(i + size, data.length))];

List<int> _u16(int v) => [v & 0xFF, (v >> 8) & 0xFF];
List<int> _u32(int v) => [v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF];
int _r32s(List<int> p, int o) { final v = p[o] | (p[o + 1] << 8) | (p[o + 2] << 16) | (p[o + 3] << 24); return v >= 0x80000000 ? v - 0x100000000 : v; }
int _r16(List<int> p, int o) => p[o] | (p[o + 1] << 8);

/// Cắt chuỗi UTF-8 không vượt quá [maxBytes] và không cắt giữa ký tự có dấu.
List<int> utf8Clip(String s, int maxBytes) {
  final out = <int>[];
  for (final rune in s.runes) {
    final b = utf8.encode(String.fromCharCode(rune));
    if (out.length + b.length > maxBytes) break;
    out.addAll(b);
  }
  return out;
}

class Frames {
  static Uint8List time(DateTime now) =>
      _frame(F.time, [..._u32(now.toUtc().millisecondsSinceEpoch ~/ 1000), ..._u16(now.timeZoneOffset.inMinutes & 0xFFFF)]);

  /// GPS điện thoại: chỉ để dự phòng (GPS của xe nằm ở màn hình), gửi thưa 10 s/lần
  static Uint8List location(double lat, double lng, double speedKmh, double accM) => _frame(F.loc, [
        ..._u32((lat * 1e7).round()), ..._u32((lng * 1e7).round()),
        speedKmh.round().clamp(0, 255).toInt(), accM.round().clamp(0, 255).toInt()]);

  static Uint8List contact(int idx, String name, String phone) {
    final n = utf8Clip(name, 31), p = utf8Clip(phone.replaceAll(RegExp(r'[^0-9+]'), ''), 15);
    return _frame(F.contact, [idx, n.length, ...n, p.length, ...p]);
  }

  static Uint8List profile({required bool isFemale, required String name, int blood = 0}) {
    final n = utf8Clip(name, 31);
    return _frame(F.profile, [isFemale ? 1 : 0, blood, n.length, ...n]);
  }

  static Uint8List sosAck(int seq, int status) => _frame(F.sosAck, [seq, status]);
  static Uint8List command(int c) => _frame(F.cmd, [c]);
  static Uint8List config(int countdownS, int sensitivity) => _frame(F.cfg, [countdownS, sensitivity]);
  static Uint8List ping(int seq) => _frame(F.ping, _u16(seq));

  static Uint8List auth(List<int> token, [int? code]) {
    if (token.length != kTokenLen) throw ArgumentError('token phải 16 byte');
    return _frame(F.auth, [...token, if (code != null) ..._u32(code)]);
  }

  /// Điểm đến -> node 1 -> CAN -> màn hình tự tính đường offline.
  /// flags: bit0 = hủy dẫn đường, bit1 = chỉ lưu vào danh sách trên màn hình (không dẫn ngay)
  static Uint8List dest(int tid, double lat, double lon, String name, {bool cancel = false, bool saveOnly = false}) {
    final n = utf8Clip(name, 96);
    return _frame(F.dest, [tid & 0xFF, ..._u32((lat * 1e7).round()), ..._u32((lon * 1e7).round()),
      (cancel ? 1 : 0) | (saveOnly ? 2 : 0), n.length, ...n]);
  }

  /// Tuyến do ĐIỆN THOẠI tính -> node 1 chuyển nguyên gói qua CAN -> màn hình (chỉ dựng tuyến từ bản đồ trên thẻ).
  /// Đầu tuyến: mã gói bản đồ [key] (màn hình từ chối nếu khác bản), đích, vị trí trên cung đầu/cuối, số cung, tên.
  static Uint8List routeHeader(int rid, int key, double dlat, double dlon, double sa, double ea, int n, String name, {bool reroute = false}) {
    final nm = utf8Clip(name, 84);
    final f = ByteData(8)..setFloat32(0, sa, Endian.little)..setFloat32(4, ea, Endian.little);
    return _frame(F.tun, [0x01, rid & 0xFF, ..._u32(key), ..._u32((dlat * 1e7).round()), ..._u32((dlon * 1e7).round()),
      ...f.buffer.asUint8List(), ..._u16(n), reroute ? 1 : 0, nm.length, ...nm]);
  }
  /// Danh sách cung, tối đa 35 cung (3 byte/cung) mỗi gói
  static List<Uint8List> routeParts(int rid, List<int> arcs) {
    final out = <Uint8List>[];
    for (var i = 0; i < arcs.length; i += 35) {
      final k = min(35, arcs.length - i);
      out.add(_frame(F.tun, [0x02, rid & 0xFF, ..._u16(i), k, for (var j = 0; j < k; j++) ...[arcs[i + j] & 0xFF, (arcs[i + j] >> 8) & 0xFF, (arcs[i + j] >> 16) & 0xFF]]));
    }
    return out;
  }

  /// Lệnh bản đồ: bật/tắt Wi-Fi màn hình, xóa / dùng gói [region] (mã vùng, vd "hcm")
  static Uint8List map(int cmd, [String region = '']) {
    if (!RegExp(r'^[a-z0-9_-]{0,6}$').hasMatch(region)) throw ArgumentError('mã vùng sai: $region');
    final r = ascii.encode(region);
    return _frame(F.map, [cmd, r.length, ...r]);
  }
}

List<int> newToken([Random? r]) {
  final rnd = r ?? Random.secure();
  return List<int>.generate(kTokenLen, (_) => rnd.nextInt(256));
}

/// Gói tin node 1 gửi lên
sealed class MirrorMsg {}
class StatusMsg extends MirrorMsg {
  final SosState sos; final int countdown, tiltDeg, tempC, flags; final double vin;
  StatusMsg(this.sos, this.countdown, this.tiltDeg, this.tempC, this.flags, this.vin);
  bool get powerLost => flags & Flag.powerLost != 0;
  bool get overheat => flags & Flag.overheat != 0;
  bool get hasLte => flags & Flag.lte != 0;
  bool get dispOk => flags & Flag.dispOk != 0;   // node 1 còn nghe màn hình qua CAN
  bool get navigating => flags & Flag.nav != 0;
}
class EventMsg extends MirrorMsg { final int evt, seq; EventMsg(this.evt, this.seq); }
class SosRequestMsg extends MirrorMsg { final int seq, reason; SosRequestMsg(this.seq, this.reason); }
class PongMsg extends MirrorMsg { final int seq; PongMsg(this.seq); }
class AuthResultMsg extends MirrorMsg { final int result; AuthResultMsg(this.result); }
/// Vị trí GPS của XE (anten GPS trên màn hình) - dùng cho SOS và "xe đang ở đâu"
class BikeMsg extends MirrorMsg {
  final double lat, lon; final int kmh, sats, fixq;
  BikeMsg(this.lat, this.lon, this.kmh, this.sats, this.fixq);
  bool get valid => fixq > 0;
}
/// 1 bản đồ trên thẻ nhớ của màn hình xe (màn hình gửi lần lượt): thứ tự, tổng số, mã vùng
class MapItemMsg extends MirrorMsg { final int idx, count; final String id; MapItemMsg(this.idx, this.count, this.id); }
class NavStatMsg extends MirrorMsg {
  final NavState state; final int maneuver, distM, remainM, etaMin;
  NavStatMsg(this.state, this.maneuver, this.distM, this.remainM, this.etaMin);
}
class MapStatMsg extends MirrorMsg {
  final bool wifiOn, busy; final int nMaps, active, freeMb, usedMb;
  MapStatMsg(this.wifiOn, this.nMaps, this.active, this.busy, this.freeMb, this.usedMb);
}
class DestAckMsg extends MirrorMsg { final int tid, result; DestAckMsg(this.tid, this.result); }
/// Màn hình xác nhận tuyến từ điện thoại: 0 ok, 2 chưa có bản đồ, 3 tuyến hỏng, 5 khác bản bản đồ, 6 thiếu gói
class RouteAckMsg extends MirrorMsg { final int rid, result, got; RouteAckMsg(this.rid, this.result, this.got); }
/// Màn hình báo xe đi lệch tuyến: xin điện thoại tính lại từ vị trí xe
class RerouteReqMsg extends MirrorMsg {
  final int seq, key; final double lat, lon, dlat, dlon, speed, course, hacc; final String mapId;
  RerouteReqMsg(this.seq, this.lat, this.lon, this.dlat, this.dlon, this.speed, this.course, this.hacc, this.key, this.mapId);
}
class WifiMsg extends MirrorMsg { final bool on; final String ssid, pass; WifiMsg(this.on, this.ssid, this.pass); }

/// Bộ nhận luồng byte (gói BLE cắt ngang khung, tự đồng bộ lại khi sai CRC) - giống StreamParser C++
class StreamParser {
  final List<int> _win = [];
  int crcErrors = 0;

  List<MirrorMsg> feed(List<int> data) {
    final out = <MirrorMsg>[];
    for (final b in data) {
      if (_win.isEmpty && b != kFrameSync) continue;
      _win.add(b);
      while (_win.length >= 3) {
        final type = _win[1], len = _win[2];
        if (len > kMaxPayload) { _shift(1); continue; }
        final need = len + 4;
        if (_win.length < need) break;
        if (crc8(_win.sublist(1, 3 + len)) == _win[need - 1]) {
          final m = decode(type, _win.sublist(3, 3 + len));
          if (m != null) out.add(m);
          _shift(need);
        } else {
          crcErrors++;
          _shift(1);
        }
      }
    }
    return out;
  }

  void _shift(int k) {
    _win.removeRange(0, min(k, _win.length));
    final s = _win.indexOf(kFrameSync);
    if (s < 0) { _win.clear(); } else if (s > 0) { _win.removeRange(0, s); }
  }

  void reset() => _win.clear();

  static MirrorMsg? decode(int t, List<int> p) {
    final n = p.length;
    switch (t) {
      case F.status when n >= 6:
        return StatusMsg(SosState.values[p[0].clamp(0, 4).toInt()], p[1], p[2], p[3] > 127 ? p[3] - 256 : p[3], p[4], p[5] / 10);
      case F.event when n >= 2: return EventMsg(p[0], p[1]);
      case F.sosReq when n >= 2: return SosRequestMsg(p[0], p[1]);
      case F.pong when n >= 2: return PongMsg(p[0] | (p[1] << 8));
      case F.authResult when n >= 1: return AuthResultMsg(p[0]);
      case F.bike when n >= 11: return BikeMsg(_r32s(p, 0) / 1e7, _r32s(p, 4) / 1e7, p[8], p[9], p[10]);
      case F.navStat when n >= 8:
        return NavStatMsg(NavState.values[p[0].clamp(0, NavState.values.length - 1).toInt()], p[1], _r16(p, 2), _r16(p, 4) * 100, _r16(p, 6));
      case F.mapItem when n >= 8: return MapItemMsg(p[0], p[1], String.fromCharCodes(p.sublist(2, 8).takeWhile((c) => c != 0)));
      case F.mapStat when n >= 8: return MapStatMsg(p[0] != 0, p[1], p[2], p[3] != 0, _r16(p, 4), _r16(p, 6));
      case F.destAck when n >= 2: return DestAckMsg(p[0], p[1]);
      case F.tunUp when n >= 5 && p[0] == 0x81: return RouteAckMsg(p[1], p[2], _r16(p, 3));
      case F.tunUp when n >= 33 && p[0] == 0x82:
        return RerouteReqMsg(p[1], _r32s(p, 2) / 1e7, _r32s(p, 6) / 1e7, _r32s(p, 10) / 1e7, _r32s(p, 14) / 1e7, _r16(p, 18) / 100, _r16(p, 20) / 100, p[22].toDouble(),
            _r32s(p, 23) & 0xFFFFFFFF, String.fromCharCodes(p.sublist(27, 33).takeWhile((c) => c != 0)));
      case F.wifi when n >= 3:
        final a = p[1]; if (2 + a >= n) return null;
        final b = p[2 + a]; if (3 + a + b > n) return null;
        return WifiMsg(p[0] != 0, utf8.decode(p.sublist(2, 2 + a), allowMalformed: true), utf8.decode(p.sublist(3 + a, 3 + a + b), allowMalformed: true));
      default: return null;
    }
  }
}
