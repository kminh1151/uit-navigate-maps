// Kho bản đồ trên điện thoại + chép sang màn hình qua Wi-Fi.
//
//  1. Danh mục: regions.json (GitHub Releases của dự án, tools/mapgen/build_region.py + .github/workflows/maps.yml tạo).
//  2. Tải .zip của vùng -> kiểm SHA-256 -> giải nén vào bộ nhớ app: <docs>/maps/<id>/ (manifest.json + *.bin)
//     -> kiểm CRC-32 từng file theo manifest. Điện thoại dùng search.bin để TÌM ĐỊA ĐIỂM OFFLINE.
//  3. Chép sang màn hình: app gửi lệnh bật Wi-Fi (BLE -> node 1 -> CAN -> node 2), nhận tên + mật khẩu Wi-Fi ngẫu nhiên,
//     điện thoại tự vào Wi-Fi đó (MainActivity.kt, WifiNetworkSpecifier), rồi HTTP tới 192.168.4.1:
//       POST /api/upload/begin (manifest) -> danh sách file còn thiếu -> POST /api/upload/file?name=... từng file
//       -> POST /api/upload/commit. Màn hình kiểm CRC từng file; mất sóng giữa chừng thì lần sau chỉ chép file còn thiếu.
//  4. Xóa bản đồ cũ trên màn hình: lệnh BLE (không cần Wi-Fi), hoặc HTTP khi đang nối Wi-Fi.
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:archive/archive_io.dart';
import 'package:crypto/crypto.dart';
import 'package:http/http.dart' as http;
import 'package:path_provider/path_provider.dart';
import '../core/maps.dart';

typedef Progress = void Function(String step, double frac);

/// Kết quả tìm địa danh trên mạng (Nominatim / OpenStreetMap)
class GeoPlace { final String name, detail, full; final double lat, lon;
  GeoPlace(this.name, this.detail, this.lat, this.lon, this.full); }

class DeviceMap { final String id, name, date; final int mb; final bool active, partial;
  DeviceMap(this.id, this.name, this.date, this.mb, this.active, this.partial); }

class MapService {
  static const deviceBase = 'http://192.168.4.1';
  List<Region> catalog = [];
  final Map<String, Manifest> local = {};          // vùng đã tải về điện thoại
  final Map<String, SearchIndex> _search = {};
  late Directory _root;

  Future<void> init() async {
    _root = Directory('${(await getApplicationDocumentsDirectory()).path}/maps');
    await _root.create(recursive: true);
    final cat = File('${_root.path}/regions.json');
    if (await cat.exists()) { try { catalog = parseCatalog(await cat.readAsString()); } catch (_) {} }
    await _scanLocal();
  }

  Future<void> _scanLocal() async {
    local.clear();
    await for (final e in _root.list()) {
      if (e is! Directory) continue;
      final m = File('${e.path}/manifest.json');
      if (!await m.exists() || await File('${e.path}/.ok').exists() == false) continue;   // .ok = đã kiểm CRC xong
      try { final man = Manifest.parse(await m.readAsString()); local[man.id] = man; } catch (_) {}
    }
  }

  String dirOf(String id) => '${_root.path}/$id';

  /// Có ĐỦ gói bản đồ (không chỉ dữ liệu tìm kiếm) để điện thoại tự tính đường
  bool isFull(String id) => local.containsKey(id) && File('${dirOf(id)}/ch.bin').existsSync() && !File('${dirOf(id)}/.lite').existsSync();
  List<String> get fullIds => local.keys.where(isFull).toList();

  /// "chu/repo" (GitHub) -> đường dẫn regions.json của bản phát hành mới nhất; đường dẫn đầy đủ thì giữ nguyên.
  static String catalogUrlOf(String s) {
    s = s.trim();
    final m = RegExp(r'^(?:https?://github\.com/)?([\w.-]+)/([\w.-]+?)(?:\.git)?/?$').firstMatch(s);
    if (m != null && !s.endsWith('.json')) return 'https://github.com/${m[1]}/${m[2]}/releases/latest/download/regions.json';
    return s;
  }

  /// Tải danh mục vùng (cần Internet)
  Future<List<Region>> refreshCatalog(String url) async {
    final r = await http.get(Uri.parse(catalogUrlOf(url))).timeout(const Duration(seconds: 20));
    if (r.statusCode != 200) throw HttpException('danh mục: HTTP ${r.statusCode}');
    final body = utf8.decode(r.bodyBytes);
    catalog = parseCatalog(body);
    await File('${_root.path}/regions.json').writeAsString(body);
    return catalog;
  }

  /// Tải + kiểm + giải nén 1 vùng về điện thoại
  Future<Manifest> download(Region r, Progress p) async {
    final zip = File('${_root.path}/${r.id}.zip.part');
    final req = http.Request('GET', Uri.parse(r.zipUrl));
    final res = await http.Client().send(req);
    if (res.statusCode != 200) throw HttpException('tải ${r.id}: HTTP ${res.statusCode}');
    final total = res.contentLength ?? r.zipBytes;
    final sink = zip.openWrite(); var got = 0;
    await for (final c in res.stream) { sink.add(c); got += c.length; p('Đang tải', total > 0 ? got / total : 0); }
    await sink.close();
    p('Đang kiểm tra file tải về', 1);
    final digest = await sha256.bind(zip.openRead()).first;
    if (r.sha256.isNotEmpty && digest.toString() != r.sha256) { await zip.delete(); throw const FormatException('file tải về bị hỏng (sai SHA-256) - thử lại'); }
    return installZip(zip, p);
  }

  String get rootPath => _root.path;

  /// Đồng bộ dữ liệu TÌM KIẾM với bản đồ đang có trên thẻ màn hình xe (màn hình báo danh sách qua Bluetooth):
  /// tải file tìm kiếm riêng (vài MB) cho vùng còn thiếu, xóa bản "nhẹ" của vùng màn hình không còn. Trả số vùng vừa tải.
  Future<int> syncSearch(List<String> ids, {bool allowMobile = false, int mobileLimit = 30000000}) async {
    final want = ids.toSet(); var got = 0;
    // xóa bản nhẹ (.lite) không còn trên màn hình
    for (final id in local.keys.toList()) {
      if (!want.contains(id) && await File('${dirOf(id)}/.lite').exists()) await deleteLocal(id);
    }
    final cat = {for (final r in catalog) r.id: r};
    final need = want.where((id) => !local.containsKey(id) && (cat[id]?.searchUrl.isNotEmpty ?? false)).map((id) => cat[id]!).toList();
    if (need.isEmpty) return 0;
    final total = need.fold<int>(0, (a, r) => a + r.searchBytes);
    if (!allowMobile && total > mobileLimit) return 0;
    for (final r in need) {
      try {
        final res = await http.get(Uri.parse(r.searchUrl)).timeout(const Duration(minutes: 2));
        if (res.statusCode != 200) continue;
        if (r.searchSha.isNotEmpty && sha256.convert(res.bodyBytes).toString() != r.searchSha) continue;
        final d = Directory(dirOf(r.id)); await d.create(recursive: true);
        await File('${d.path}/search.bin').writeAsBytes(res.bodyBytes);
        await File('${d.path}/manifest.json').writeAsString(jsonEncode({'format': 'SMAP', 'version': 1, 'id': r.id, 'name': r.name, 'osm_date': r.osmDate, 'files': []}));
        await File('${d.path}/.lite').writeAsString('1'); await File('${d.path}/.ok').writeAsString('ok');
        _search.remove(r.id); got++;
      } catch (_) {}
    }
    await _scanLocal();
    return got;
  }
  Future<void> rescan() => _scanLocal();

  /// Tải gói .zip của vùng về thư mục tạm (để chép thẳng vào thẻ nhớ), kiểm SHA-256. Tải xong thì xóa ngay sau khi chép.
  Future<File> fetchZip(Region r, Progress p) async {
    final zip = File('${(await getTemporaryDirectory()).path}/${r.id}.zip');
    final client = http.Client();
    try {
      final res = await client.send(http.Request('GET', Uri.parse(r.zipUrl))).timeout(const Duration(seconds: 30));
      if (res.statusCode != 200) throw HttpException('máy chủ bản đồ trả lỗi ${res.statusCode}');
      final total = res.contentLength ?? r.zipBytes;
      final sink = zip.openWrite(); var got = 0;
      try {
        await for (final c in res.stream.timeout(const Duration(seconds: 60))) { sink.add(c); got += c.length; p('download', total > 0 ? got / total : 0); }
      } finally { await sink.close(); }
      if (r.zipBytes > 0 && got != r.zipBytes) throw const HttpException('mạng bị ngắt giữa chừng');
    } finally { client.close(); }
    p('check', 1);
    final digest = await sha256.bind(zip.openRead()).first;
    if (r.sha256.isNotEmpty && digest.toString() != r.sha256) { await zip.delete(); throw const FormatException('file tải về bị hỏng'); }
    return zip;
  }

  /// Giải nén 1 file .zip vùng (tải từ danh mục, hoặc chép tay vào điện thoại) -> kiểm CRC từng file
  Future<Manifest> installZip(File zip, Progress p) async {
    p('Đang giải nén', 0);
    final tmp = Directory('${_root.path}/_tmp'); if (await tmp.exists()) await tmp.delete(recursive: true);
    await tmp.create();
    await extractFileToDisk(zip.path, tmp.path);
    final man = Manifest.parse(await File('${tmp.path}/manifest.json').readAsString());
    var i = 0;
    for (final f in man.files) {
      final file = File('${tmp.path}/${f.name}');
      if (!await file.exists() || await file.length() != f.size) throw FormatException('thiếu / sai cỡ ${f.name}');
      var crc = 0; await for (final c in file.openRead()) { crc = crc32Update(crc, c); }
      if (crc != f.crc32) throw FormatException('sai CRC ${f.name}');
      p('Đang kiểm tra', ++i / man.files.length);
    }
    final dst = Directory(dirOf(man.id)); if (await dst.exists()) await dst.delete(recursive: true);
    await tmp.rename(dst.path);
    await File('${dst.path}/.ok').writeAsString('ok');
    if (zip.path.endsWith('.part')) await zip.delete();
    _search.remove(man.id); local[man.id] = man;
    return man;
  }

  DateTime _lastGeo = DateTime(2000);
  /// Tìm địa danh bất kỳ ở Việt Nam qua Nominatim (OpenStreetMap) - CẦN INTERNET. Chỉ gọi khi người dùng bấm Tìm
  /// (quy định của Nominatim: tối đa 1 lần/giây, không tìm theo từng chữ gõ, phải có User-Agent riêng).
  /// Tìm trên mạng, ưu tiên gần [lat],[lon]: Photon (gõ thiếu / sai chính tả / không dấu vẫn ra), không được thì Nominatim.
  Future<List<GeoPlace>> searchOnline(String q, {double? lat, double? lon}) async {
    final out = <GeoPlace>[];
    try {
      final p = <String, String>{'q': q, 'limit': '12', 'bbox': '102.1,8.3,109.6,23.5'};
      if (lat != null && lon != null) { p['lat'] = lat.toStringAsFixed(5); p['lon'] = lon.toStringAsFixed(5); p['location_bias_scale'] = '0.4'; }
      final r = await http.get(Uri.https('photon.komoot.io', '/api/', p), headers: {'User-Agent': 'ManHinhXe/6.0 (do an UIT)'})
          .timeout(const Duration(seconds: 8));
      if (r.statusCode == 200) {
        final j = jsonDecode(utf8.decode(r.bodyBytes)) as Map<String, dynamic>;
        for (final f in (j['features'] as List? ?? [])) {
          final pr = (f['properties'] ?? {}) as Map<String, dynamic>;
          if ((pr['countrycode'] ?? 'VN').toString().toUpperCase() != 'VN') continue;
          final c = ((f['geometry'] ?? {})['coordinates'] ?? []) as List; if (c.length < 2) continue;
          final name = (pr['name'] ?? [pr['housenumber'], pr['street']].where((x) => x != null).join(' ')).toString();
          if (name.trim().isEmpty) continue;
          final det = [pr['street'] != pr['name'] ? pr['street'] : null, pr['district'], pr['city'] ?? pr['county'], pr['state']]
              .where((x) => x != null && x.toString().isNotEmpty).map((x) => x.toString()).toSet().take(3).join(', ');
          out.add(GeoPlace(name, det, (c[1] as num).toDouble(), (c[0] as num).toDouble(), '$name, $det'));
        }
      }
    } catch (_) {}
    if (out.isNotEmpty) return out;
    return geocode(q, lat: lat, lon: lon);
  }

  Future<List<GeoPlace>> geocode(String q, {double? lat, double? lon}) async {
    final wait = const Duration(milliseconds: 1100) - DateTime.now().difference(_lastGeo);
    if (!wait.isNegative) await Future.delayed(wait);
    _lastGeo = DateTime.now();
    final u = Uri.https('nominatim.openstreetmap.org', '/search',
        {'q': q, 'format': 'jsonv2', 'countrycodes': 'vn', 'limit': '10', 'accept-language': 'vi', 'addressdetails': '0',
         if (lat != null && lon != null) 'viewbox': '${(lon - 0.4).toStringAsFixed(3)},${(lat + 0.4).toStringAsFixed(3)},${(lon + 0.4).toStringAsFixed(3)},${(lat - 0.4).toStringAsFixed(3)}'});
    final r = await http.get(u, headers: {'User-Agent': 'ManHinhXe/6.0 (do an UIT, ban do offline xe may)'})
        .timeout(const Duration(seconds: 15));
    if (r.statusCode != 200) throw HttpException('tìm địa danh: HTTP ${r.statusCode}');
    final j = jsonDecode(utf8.decode(r.bodyBytes)) as List;
    return j.map((e) {
      final disp = (e['display_name'] ?? '') as String;
      final parts = disp.split(', ');
      return GeoPlace(e['name']?.toString().isNotEmpty == true ? e['name'] : parts.first,
          parts.skip(1).where((x) => x != 'Việt Nam' && !RegExp(r'^\d+$').hasMatch(x)).take(3).join(', '),
          double.parse(e['lat'].toString()), double.parse(e['lon'].toString()), disp);
    }).toList();
  }

  Future<void> deleteLocal(String id) async {
    final d = Directory(dirOf(id)); if (await d.exists()) await d.delete(recursive: true);
    local.remove(id); _search.remove(id);
  }

  /// Tìm địa điểm offline trong mọi vùng đã tải (gần vị trí hiện tại được ưu tiên)
  Future<List<Place>> search(String q, {double? lat, double? lon}) async {
    final out = <Place>[];
    for (final id in local.keys) {
      _search[id] ??= SearchIndex(await File('${dirOf(id)}/search.bin').readAsBytes());
      out.addAll(_search[id]!.search(q, lat: lat, lon: lon, limit: 15));
    }
    return out.take(25).toList();
  }

  // ------------------------------------------------------------------ màn hình (qua Wi-Fi của nó)
  Future<({int freeMb, String active, List<DeviceMap> maps})> deviceInfo() async {
    final r = await http.get(Uri.parse('$deviceBase/api/info')).timeout(const Duration(seconds: 6));
    final j = jsonDecode(utf8.decode(r.bodyBytes)) as Map<String, dynamic>;
    final maps = ((j['maps'] ?? []) as List).map((m) => DeviceMap(m['id'], m['name'], m['date'], m['mb'], m['active'] == true, m['partial'] == true)).toList();
    return (freeMb: (j['free_mb'] ?? 0) as int, active: (j['active'] ?? '') as String, maps: maps);
  }

  /// Chép 1 vùng đã tải sang màn hình. Mỗi file tối đa 3 lần; màn hình tự kiểm CRC.
  Future<void> upload(String id, Progress p) async {
    final man = local[id] ?? (throw StateError('chưa tải vùng $id về điện thoại'));
    var r = await http.post(Uri.parse('$deviceBase/api/upload/begin'), body: man.raw).timeout(const Duration(seconds: 15));
    var j = jsonDecode(utf8.decode(r.bodyBytes)) as Map<String, dynamic>;
    if (j['ok'] != true) throw HttpException('màn hình từ chối: ${j['err']}');
    final need = ((j['need'] ?? []) as List).cast<String>();
    final total = man.files.where((f) => need.contains(f.name)).fold<int>(0, (a, f) => a + f.size);
    var sent = 0;
    for (final name in need) {
      final f = man.files.firstWhere((x) => x.name == name);
      for (var attempt = 1;; attempt++) {
        final req = http.MultipartRequest('POST', Uri.parse('$deviceBase/api/upload/file?name=$name'));
        final file = File('${dirOf(id)}/$name');
        var done = 0;
        final stream = file.openRead().map((c) { done += c.length; p('Chép $name', total > 0 ? (sent + done) / total : 1); return c; });
        req.files.add(http.MultipartFile('f', stream, f.size, filename: name));
        try {
          final res = await http.Response.fromStream(await req.send().timeout(const Duration(minutes: 10)));
          j = jsonDecode(utf8.decode(res.bodyBytes)) as Map<String, dynamic>;
          if (j['ok'] == true) break;
          if (attempt >= 3) throw HttpException('$name: ${j['err']}');
        } on TimeoutException { if (attempt >= 3) rethrow; }
      }
      sent += f.size;
    }
    p('Đang hoàn tất', 1);
    r = await http.post(Uri.parse('$deviceBase/api/upload/commit')).timeout(const Duration(seconds: 60));
    j = jsonDecode(utf8.decode(r.bodyBytes)) as Map<String, dynamic>;
    if (j['ok'] != true) throw HttpException('hoàn tất lỗi: ${j['err']}');
  }

  Future<void> deviceDelete(String id) async => http.post(Uri.parse('$deviceBase/api/maps/delete?id=$id')).timeout(const Duration(seconds: 15));
  Future<void> deviceActivate(String id) async => http.post(Uri.parse('$deviceBase/api/maps/activate?id=$id')).timeout(const Duration(seconds: 15));
}
