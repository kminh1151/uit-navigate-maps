// Bộ tính đường C++ của màn hình xe (firmware/lib/nav) chạy NGAY TRÊN ĐIỆN THOẠI (libsmnav.so qua dart:ffi).
// Điện thoại tính đường nhanh gấp trăm lần ESP32 rồi gửi danh sách cung xuống màn hình; màn hình chỉ dựng tuyến từ thẻ nhớ.
import 'dart:ffi';
import 'dart:isolate';

import 'package:ffi/ffi.dart';

class NativeRoute {
  final int code;            // 0 = có đường; khác 0 = mã lỗi (1 xe ngoài đường, 2 đích ngoài đường, 3.. không tìm được, 99 không mở được bản đồ)
  final int key;             // dấu vân tay gói bản đồ (phải trùng với bản trên thẻ nhớ màn hình)
  final List<int> arcs;
  final double startAlong, endAlong, totalM, timeS;
  final int ms;              // thời gian tính trên điện thoại
  const NativeRoute(this.code, this.key, this.arcs, this.startAlong, this.endAlong, this.totalM, this.timeS, this.ms);
  bool get ok => code == 0 && arcs.isNotEmpty;
}

typedef _OpenC = Pointer<Void> Function(Pointer<Utf8>);
typedef _CloseC = Void Function(Pointer<Void>);
typedef _CloseD = void Function(Pointer<Void>);
typedef _KeyC = Uint32 Function(Pointer<Void>);
typedef _KeyD = int Function(Pointer<Void>);
typedef _RouteC = Int32 Function(Pointer<Void>, Int32, Int32, Float, Float, Float, Int32, Int32, Int32, Int32, Int32,
    Pointer<Uint32>, Int32, Pointer<Int32>, Pointer<Float>, Pointer<Float>, Pointer<Float>, Pointer<Float>);
typedef _RouteD = int Function(Pointer<Void>, int, int, double, double, double, int, int, int, int, int,
    Pointer<Uint32>, int, Pointer<Int32>, Pointer<Float>, Pointer<Float>, Pointer<Float>, Pointer<Float>);

typedef _TableC = Int32 Function(Pointer<Void>, Int32, Int32, Int32, Int32, Int32, Pointer<Utf8>, Pointer<Uint32>);
typedef _TableD = int Function(Pointer<Void>, int, int, int, int, int, Pointer<Utf8>, Pointer<Uint32>);

class RouterNative {
  /// Bảng chỉ đường tới 1 điểm (ghi ra file out). code 0 = xong; 1 = điểm đến không gần đường xe máy; 2 = không ghi được; 99 = không mở được bản đồ
  static Future<({int code, int bytes, int key, int ms})> table(String dir, double dlat, double dlon, String out) {
    final t = DateTime.now();
    final wd = t.weekday - 1, h = t.hour, m = t.minute;
    return Isolate.run(() {
      final sw = Stopwatch()..start();
      final lib = DynamicLibrary.open('libsmnav.so');
      final open = lib.lookupFunction<_OpenC, _OpenC>('smnav_open');
      final close = lib.lookupFunction<_CloseC, _CloseD>('smnav_close');
      final key = lib.lookupFunction<_KeyC, _KeyD>('smnav_key');
      final tab = lib.lookupFunction<_TableC, _TableD>('smnav_table');
      final d = dir.toNativeUtf8();
      final hnd = open(d); malloc.free(d);
      if (hnd == nullptr) return (code: 99, bytes: 0, key: 0, ms: sw.elapsedMilliseconds);
      final o = out.toNativeUtf8(), nb = malloc<Uint32>();
      try {
        final r = tab(hnd, (dlat * 1e7).round(), (dlon * 1e7).round(), wd, h, m, o, nb);
        return (code: r, bytes: r == 0 ? nb.value : 0, key: key(hnd), ms: sw.elapsedMilliseconds);
      } finally { malloc.free(o); malloc.free(nb); close(hnd); }
    });
  }

  static bool? _available;

  /// Thư viện có trong APK không (máy lạ / bản build thiếu .so -> để màn hình tự tính)
  static bool get available {
    if (_available != null) return _available!;
    try { DynamicLibrary.open('libsmnav.so'); _available = true; } catch (_) { _available = false; }
    return _available!;
  }

  /// Tính đường trong isolate riêng (không làm giật giao diện)
  static Future<NativeRoute> route(String dir, {required double lat, required double lon, double speed = 0, double course = 0,
      double hacc = 8, required double dlat, required double dlon, DateTime? at}) {
    final t = at ?? DateTime.now();
    final wd = t.weekday - 1, h = t.hour, m = t.minute;
    return Isolate.run(() => _run(dir, lat, lon, speed, course, hacc, dlat, dlon, wd, h, m));
  }

  static NativeRoute _run(String dir, double lat, double lon, double speed, double course, double hacc, double dlat, double dlon, int wd, int h, int m) {
    final sw = Stopwatch()..start();
    final lib = DynamicLibrary.open('libsmnav.so');
    final open = lib.lookupFunction<_OpenC, _OpenC>('smnav_open');
    final close = lib.lookupFunction<_CloseC, _CloseD>('smnav_close');
    final key = lib.lookupFunction<_KeyC, _KeyD>('smnav_key');
    final route = lib.lookupFunction<_RouteC, _RouteD>('smnav_route');
    final d = dir.toNativeUtf8();
    final hnd = open(d); malloc.free(d);
    if (hnd == nullptr) return NativeRoute(99, 0, const [], 0, 0, 0, 0, sw.elapsedMilliseconds);
    const cap = 20000;
    final arcs = malloc<Uint32>(cap), n = malloc<Int32>(), sa = malloc<Float>(), ea = malloc<Float>(), tot = malloc<Float>(), ts = malloc<Float>();
    try {
      final k = key(hnd);
      final r = route(hnd, (lat * 1e7).round(), (lon * 1e7).round(), speed, course, hacc, (dlat * 1e7).round(), (dlon * 1e7).round(), wd, h, m,
          arcs, cap, n, sa, ea, tot, ts);
      if (r != 0) return NativeRoute(r, k, const [], 0, 0, 0, 0, sw.elapsedMilliseconds);
      return NativeRoute(0, k, List<int>.generate(n.value, (i) => arcs[i]), sa.value, ea.value, tot.value, ts.value, sw.elapsedMilliseconds);
    } finally {
      malloc.free(arcs); malloc.free(n); malloc.free(sa); malloc.free(ea); malloc.free(tot); malloc.free(ts);
      close(hnd);
    }
  }
}
