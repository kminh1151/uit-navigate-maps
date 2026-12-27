// Bản đồ vùng trên điện thoại: danh mục tải về, tìm kiếm địa điểm OFFLINE (search.bin), manifest + CRC-32.
// Định dạng file do tools/mapgen/build_graph.py + pack_region.py tạo; khớp firmware/lib/nav/smap.h, map_store.cpp.
import 'dart:convert';
import 'dart:math' as math;
import 'dart:typed_data';

/// Một vùng trong danh mục (regions.json trên GitHub Releases)
class Region {
  final String id, name, osmDate, zipUrl, sha256, note, searchUrl, searchSha;
  final int searchBytes;   // file tìm kiếm riêng (vài MB) cho bản đồ đã có trên thẻ màn hình
  final List<double> bbox; // lat0, lon0, lat1, lon1
  final int totalBytes, zipBytes;
  final List<String> aliases; // tên cũ trước sáp nhập + nơi nổi tiếng (Đà Lạt, Phú Quốc...) để tìm gói theo tên không cần mạng
  Region({required this.id, required this.name, required this.osmDate, required this.zipUrl, required this.sha256,
      required this.bbox, required this.totalBytes, required this.zipBytes, this.note = '', this.aliases = const [],
      this.searchUrl = '', this.searchSha = '', this.searchBytes = 0});
  factory Region.fromJson(Map<String, dynamic> j) => Region(
      id: j['id'], name: j['name'], osmDate: j['osm_date'] ?? '', zipUrl: j['zip_url'] ?? '', sha256: j['sha256'] ?? '',
      bbox: ((j['bbox'] ?? [0, 0, 0, 0]) as List).map((e) => (e as num).toDouble()).toList(),
      totalBytes: j['total_bytes'] ?? 0, zipBytes: j['zip_bytes'] ?? 0, note: j['note'] ?? '',
      aliases: ((j['aliases'] ?? []) as List).cast<String>(),
      searchUrl: j['search_url'] ?? '', searchSha: j['search_sha256'] ?? '', searchBytes: j['search_bytes'] ?? 0);
  Map<String, dynamic> toJson() => {'id': id, 'name': name, 'osm_date': osmDate, 'zip_url': zipUrl, 'sha256': sha256,
        'bbox': bbox, 'total_bytes': totalBytes, 'zip_bytes': zipBytes, 'note': note, 'aliases': aliases,
        'search_url': searchUrl, 'search_sha256': searchSha, 'search_bytes': searchBytes};
  bool contains(double lat, double lon) => lat >= bbox[0] && lat <= bbox[2] && lon >= bbox[1] && lon <= bbox[3];
  double get area => (bbox[2] - bbox[0]) * (bbox[3] - bbox[1]);
  String get sizeText => '${(totalBytes / 1e6).toStringAsFixed(0)} MB trên thẻ · tải ${(zipBytes / 1e6).toStringAsFixed(0)} MB';
  String get dateText => osmDate.length == 10 ? '${osmDate.substring(8)}/${osmDate.substring(5, 7)}/${osmDate.substring(0, 4)}' : osmDate;

  /// Điểm khớp tên (0 = không khớp): tên gói / tên cũ / nơi nổi tiếng, không dấu, khớp đầu từ.
  int nameScore(String q) {
    final k = normVi(q); if (k.length < 2) return 0;
    var best = 0;
    for (final (i, n) in [name, ...aliases].indexed) {
      final v = normVi(n);
      final sc = v == k ? 100 : (v.startsWith(k) || v.contains(' $k')) ? 60 : v.contains(k) ? 30 : 0;
      if (sc > 0) best = best > sc + (i == 0 ? 5 : 0) ? best : sc + (i == 0 ? 5 : 0);
    }
    return best;
  }
}

/// Các gói chứa điểm (lat, lon). Khung các gói chồng nhau ở ranh giới tỉnh, nên xếp: gói có tên tỉnh nằm trong địa chỉ
/// (hint, vd "..., Tỉnh Nghệ An") trước, rồi gói mà điểm nằm gần GIỮA khung nhất (0 = giữa, 1 = sát mép).
List<Region> regionsAt(List<Region> cat, double lat, double lon, {String hint = ''}) {
  final h = ' ${normVi(hint)} ';
  bool named(Region r) => hint.isNotEmpty && [r.name.split(' (').first, ...r.aliases].any((n) { final v = normVi(n); return v.length > 2 && h.contains(' $v '); });
  double cen(Region r) { final b = r.bbox;
    return math.max((lat - (b[0] + b[2]) / 2).abs() / ((b[2] - b[0]) / 2), (lon - (b[1] + b[3]) / 2).abs() / ((b[3] - b[1]) / 2)); }
  final l = cat.where((r) => r.contains(lat, lon)).toList();
  l.sort((a, b) { final na = named(a), nb = named(b); if (na != nb) return na ? -1 : 1; return cen(a).compareTo(cen(b)); });
  return l;
}

/// Tìm gói theo tên khi KHÔNG có mạng (tên tỉnh mới, tên tỉnh cũ, nơi nổi tiếng)
List<Region> regionsByName(List<Region> cat, String q) {
  final sc = {for (final r in cat) r: r.nameScore(q)}..removeWhere((_, v) => v == 0);
  return sc.keys.toList()..sort((a, b) => sc[b]!.compareTo(sc[a]!));
}

List<Region> parseCatalog(String json) {
  final j = jsonDecode(json) as Map<String, dynamic>;
  return ((j['regions'] ?? []) as List).map((e) => Region.fromJson(e as Map<String, dynamic>)).toList();
}

/// File trong manifest: tên, kích thước, CRC-32 (zlib)
class ManifestFile { final String name; final int size, crc32; ManifestFile(this.name, this.size, this.crc32); }

class Manifest {
  final String id, name, osmDate; final List<ManifestFile> files; final String raw;
  final List<double>? bbox;   // [lat min, lon min, lat max, lon max]
  Manifest(this.id, this.name, this.osmDate, this.files, this.raw, [this.bbox]);
  bool contains(double lat, double lon) { final b = bbox; return b != null && b.length == 4 && lat >= b[0] && lat <= b[2] && lon >= b[1] && lon <= b[3]; }
  /// dấu vân tay dữ liệu tính đường (CRC của ch.bin): đổi bản đồ thì bảng chỉ đường cũ hết dùng được
  int get routeCrc => files.firstWhere((f) => f.name == 'ch.bin', orElse: () => ManifestFile('', 0, 0)).crc32;
  factory Manifest.parse(String raw) {
    final j = jsonDecode(raw) as Map<String, dynamic>;
    if (j['format'] != 'SMAP') throw const FormatException('không phải gói bản đồ SMAP');
    final files = ((j['files'] ?? []) as List).map((f) => ManifestFile(f['name'], f['size'], f['crc32'])).toList();
    for (final f in files) {
      if (!RegExp(r'^[a-z0-9._]+$').hasMatch(f.name) || f.name.contains('..')) throw FormatException('tên file lạ: ${f.name}');
    }
    if (!RegExp(r'^[a-z0-9_-]{1,6}$').hasMatch(j['id'] ?? '')) throw const FormatException('mã vùng sai');
    final bb = (j['bbox'] as List?)?.map((e) => (e as num).toDouble()).toList();
    return Manifest(j['id'], j['name'] ?? j['id'], j['osm_date'] ?? '', files, raw, bb);
  }
  int get totalBytes => files.fold(0, (a, f) => a + f.size);
}

// ------------------------------------------------------------------ CRC-32 (giống zlib.crc32 và firmware crc32Update)
final Uint32List _crcTab = () {
  final t = Uint32List(256);
  for (var i = 0; i < 256; i++) { var c = i; for (var k = 0; k < 8; k++) { c = (c & 1) != 0 ? 0xEDB88320 ^ (c >> 1) : c >> 1; } t[i] = c; }
  return t;
}();
int crc32Update(int crc, List<int> d) {
  var c = (~crc) & 0xFFFFFFFF;
  for (final b in d) { c = _crcTab[(c ^ b) & 0xFF] ^ (c >> 8); }
  return (~c) & 0xFFFFFFFF;
}

// ------------------------------------------------------------------ chuẩn hóa tiếng Việt (giống norm_vi trong build_graph.py)
const _from = 'àáảãạăằắẳẵặâầấẩẫậèéẻẽẹêềếểễệìíỉĩịòóỏõọôồốổỗộơờớởỡợùúủũụưừứửữựỳýỷỹỵđ';
const _to   = 'aaaaaaaaaaaaaaaaaeeeeeeeeeeeiiiiiooooooooooooooooouuuuuuuuuuuyyyyyd';
final Map<int, int> _fold = {for (var i = 0; i < _from.runes.length; i++) _from.runes.elementAt(i): _to.codeUnitAt(i)};

String normVi(String s) {
  final b = StringBuffer();
  for (final r in s.toLowerCase().runes) {
    if (r >= 0x300 && r <= 0x36F) continue;   // dấu rời (bàn phím gõ kiểu tổ hợp / NFD)
    final f = _fold[r] ?? r;
    final ok = (f >= 0x30 && f <= 0x39) || (f >= 0x61 && f <= 0x7A);
    b.writeCharCode(ok ? f : 0x20);
  }
  return b.toString().replaceAll(RegExp(r'\s+'), ' ').trim();
}

// ------------------------------------------------------------------ tìm kiếm offline (search.bin)
class Place {
  final String name; final double lat, lon; final int kind; // 1 địa điểm có tên, 2 số nhà, 3 tên đường
  Place(this.name, this.lat, this.lon, this.kind);
  String get kindText => switch (kind) { 1 => 'Địa điểm', 2 => 'Số nhà', 3 => 'Đường', _ => '' };
}

/// Đọc search.bin: header 'SMSR' u32 version u32 n; n bản ghi 16 byte (off u32, lat i32, lon i32, kind u8, klen u8, dlen u16);
/// sau đó là khối chữ (khóa không dấu + tên hiển thị UTF-8). Khóa đã sắp xếp tăng dần.
class SearchIndex {
  final ByteData _d; final Uint8List _b; final int n, _blob;
  SearchIndex(Uint8List bytes)
      : _b = bytes, _d = ByteData.sublistView(bytes),
        n = ByteData.sublistView(bytes).getUint32(8, Endian.little),
        _blob = 12 + 16 * ByteData.sublistView(bytes).getUint32(8, Endian.little) {
    if (String.fromCharCodes(bytes.sublist(0, 4)) != 'SMSR') throw const FormatException('search.bin hỏng');
  }

  String _key(int i) { final o = _d.getUint32(12 + i * 16, Endian.little), kl = _b[12 + i * 16 + 13]; return String.fromCharCodes(_b, _blob + o, _blob + o + kl); }

  Place _place(int i) {
    final r = 12 + i * 16, o = _d.getUint32(r, Endian.little), kl = _b[r + 13], dl = _d.getUint16(r + 14, Endian.little);
    return Place(utf8.decode(_b.sublist(_blob + o + kl, _blob + o + kl + dl), allowMalformed: true),
        _d.getInt32(r + 4, Endian.little) / 1e7, _d.getInt32(r + 8, Endian.little) / 1e7, _b[r + 12]);
  }

  /// Tìm theo từ khóa (không cần dấu). Ưu tiên: khớp đầu chuỗi, rồi địa điểm có tên, rồi gần vị trí [lat],[lon].
  List<Place> search(String q, {int limit = 20, double? lat, double? lon}) {
    final k = normVi(q);
    if (k.length < 2) return [];
    final words = k.split(' ');
    final hits = <(int, double)>[];
    for (var i = 0; i < n; i++) {
      final key = _key(i);
      if (!words.every(key.contains)) continue;
      var score = key.startsWith(k) ? 0.0 : (key.contains(' $k') ? 1.0 : 2.0);
      final kind = _b[12 + i * 16 + 12];
      score += kind == 1 ? 0 : kind == 2 ? 0.3 : 0.6;
      if (lat != null && lon != null) {
        final dl = _d.getInt32(12 + i * 16 + 4, Endian.little) / 1e7 - lat, dn = _d.getInt32(12 + i * 16 + 8, Endian.little) / 1e7 - lon;
        score += (dl * dl + dn * dn) * 50;   // ~ +0,5 điểm cho mỗi ~10 km
      }
      score += key.length / 200;
      hits.add((i, score));
    }
    hits.sort((a, b) => a.$2.compareTo(b.$2));
    final out = <Place>[]; final seen = <String>{};
    for (final h in hits) {
      final p = _place(h.$1);
      if (seen.add('${p.name}|${(p.lat * 200).round()}|${(p.lon * 200).round()}')) out.add(p);   // trùng tên trong ~500 m: giữ 1
      if (out.length >= limit) break;
    }
    return out;
  }
}

/// Tên dễ đọc cho mã vùng khi app chưa có danh mục (vd gói chép từ máy tính)
String regionDisplayName(String id) => const {
      'q12': 'Quận 12, TP. Hồ Chí Minh', 'hcm': 'TP. Hồ Chí Minh', 'hn': 'Hà Nội', 'dn': 'Đà Nẵng',
    }[id] ?? id;
