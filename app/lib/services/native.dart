// Cầu nối tới mã Kotlin (android/app/src/main/kotlin/.../MainActivity.kt)
import 'package:flutter/services.dart';
import '../core/maps.dart';

/// 1 bản đồ đang có trên thẻ nhớ
class SdMap { final String dir; final Manifest? man; final int bytes; final bool complete;
  SdMap(this.dir, this.man, this.bytes, this.complete);
  String get id => man?.id ?? dir;
  String get name => man?.name ?? dir; }

/// Thẻ nhớ đang cắm vào điện thoại. err: none = chưa chọn thẻ, absent = đã rút thẻ, primary = chọn nhầm bộ nhớ máy,
/// cancel = người dùng bấm quay lại, hoặc câu báo lỗi tiếng Việt.
class SdCardInfo { final bool ok; final String err, name, active; final int free, cap; final List<SdMap> maps;
  SdCardInfo(this.ok, this.err, this.name, this.active, this.free, this.cap, this.maps);
  factory SdCardInfo.from(Map? m) {
    m ??= const {};
    final maps = <SdMap>[];
    for (final e in (m['maps'] ?? const []) as List) {
      Manifest? man; try { man = Manifest.parse(e['manifest'] as String); } catch (_) {}
      maps.add(SdMap(e['dir'] as String, man, (e['bytes'] ?? 0) as int, e['complete'] == true));
    }
    return SdCardInfo(m['ok'] == true, (m['err'] ?? '') as String, (m['name'] ?? 'Thẻ nhớ') as String, (m['active'] ?? '') as String,
        (m['free'] ?? -1) as int, (m['cap'] ?? -1) as int, maps);
  }
}

class Native {
  static const _m = MethodChannel('smartmirror/native');
  static void Function(int phase, int done, int total)? _sdProg;
  static bool _inited = false;
  static void _init() {
    if (_inited) return; _inited = true;
    _m.setMethodCallHandler((call) async {
      if (call.method == 'sdProgress') { final a = call.arguments as Map; _sdProg?.call(a['phase'] as int, a['done'] as int, a['total'] as int); }
      return null;
    });
  }

  // ---- thẻ nhớ của màn hình (cắm vào điện thoại)
  static Future<SdCardInfo> sdPick() async => SdCardInfo.from(await _m.invokeMethod<Map>('sdPick'));
  static Future<SdCardInfo> sdStatus() async {
    try { return SdCardInfo.from(await _m.invokeMethod<Map>('sdStatus')); } catch (e) { return SdCardInfo(false, 'none', '', '', -1, -1, const []); }
  }
  /// Chép gói .zip vào thẻ (phase 0 = chép, 1 = kiểm lại). Trả '' nếu xong, không thì câu báo lỗi.
  static Future<String> sdInstall(String zip, String localDir, void Function(int phase, int done, int total) onProgress) async {
    _init(); _sdProg = onProgress;
    try {
      final r = await _m.invokeMethod<Map>('sdInstall', {'zip': zip, 'local': localDir});
      return r?['ok'] == true ? '' : (r?['err'] ?? 'lỗi không rõ').toString();
    } finally { _sdProg = null; }
  }
  static Future<void> openUrl(String url) async { try { await _m.invokeMethod('openUrl', {'url': url}); } catch (_) {} }
  /// Giữ màn hình điện thoại sáng (lúc đang chép bản đồ)
  static Future<void> keepScreenOn(bool on) async { try { await _m.invokeMethod('keepScreenOn', {'on': on}); } catch (_) {} }
  /// list.txt điểm đến của 1 bản đồ trên thẻ + kích thước các NN.tbl
  static Future<({bool ok, String err, String list, Map<String, int> tbl})> sdDestList(String id) async {
    try {
      final r = await _m.invokeMethod<Map>('sdDestList', {'id': id});
      if (r?['ok'] != true) return (ok: false, err: (r?['err'] ?? 'lỗi').toString(), list: '', tbl: <String, int>{});
      return (ok: true, err: '', list: (r!['list'] ?? '') as String, tbl: ((r['tbl'] ?? {}) as Map).map((k, v) => MapEntry(k as String, (v as num).toInt())));
    } catch (e) { return (ok: false, err: e.toString(), list: '', tbl: <String, int>{}); }
  }
  /// Chép file bản đồ cần để tính bảng chỉ đường từ thẻ về máy. '' = xong
  static Future<String> sdCopyMapOut(String id, String out, void Function(int phase, int done, int total) onProgress) =>
      _call('sdCopyMapOut', {'id': id, 'out': out}, onProgress);
  /// Ghi điểm đến lên thẻ (files: "01.tbl" -> đường dẫn trong máy). '' = xong
  static Future<String> sdDestWrite(String id, String list, Map<String, String> files, void Function(int phase, int done, int total) onProgress) =>
      _call('sdDestWrite', {'id': id, 'list': list, 'files': files}, onProgress);
  static Future<String> _call(String m, Map<String, dynamic> a, void Function(int, int, int) onProgress) async {
    _init(); _sdProg = onProgress;
    try {
      final r = await _m.invokeMethod<Map>(m, a);
      return r?['ok'] == true ? '' : (r?['err'] ?? 'lỗi không rõ').toString();
    } catch (e) { return e.toString(); } finally { _sdProg = null; }
  }
  static Future<SdCardInfo> sdRemove(String id) async => SdCardInfo.from(await _m.invokeMethod<Map>('sdRemove', {'id': id}));
  static Future<SdCardInfo> sdSetActive(String id) async => SdCardInfo.from(await _m.invokeMethod<Map>('sdSetActive', {'id': id}));

  /// Gửi SMS trực tiếp (SmsManager, tự chia nhiều phần vì tiếng Việt có dấu dùng UCS-2 = 70 ký tự/phần)
  static Future<bool> sendSms(String phone, String text) async =>
      (await _m.invokeMethod<bool>('sendSms', {'phone': phone, 'text': text})) ?? false;

  static Future<String?> address(double lat, double lng) => _m.invokeMethod<String>('address', {'lat': lat, 'lng': lng});
  static Future<void> call(String phone) => _m.invokeMethod('call', {'phone': phone});
  static Future<void> requestBatteryExemption() => _m.invokeMethod('batteryExemption');

  /// Vào Wi-Fi riêng của màn hình (Android 10+ hiện hộp hỏi 1 lần). false = Android cũ / người dùng từ chối.
  static Future<bool> wifiJoin(String ssid, String pass) async =>
      (await _m.invokeMethod<bool>('wifiJoin', {'ssid': ssid, 'pass': pass})) ?? false;
  static Future<void> wifiLeave() => _m.invokeMethod('wifiLeave');

  /// Mạng mặc định của điện thoại: có Internet không, có phải Wi-Fi (không tính tiền theo dung lượng) không
  static Future<({bool internet, bool wifi})> net() async {
    try {
      final m = await _m.invokeMapMethod<String, bool>('netInfo') ?? {};
      return (internet: m['internet'] == true, wifi: m['wifi'] == true);
    } catch (_) { return (internet: true, wifi: false); }
  }
}
