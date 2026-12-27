// Hồ sơ người dùng, người thân, cài đặt + mẫu tin nhắn SOS (theo đúng yêu cầu đề bài).
import 'dart:convert';
import 'package:shared_preferences/shared_preferences.dart';

class EmergencyContact {
  String name, relation, phone;
  EmergencyContact({required this.name, required this.relation, required this.phone});
  String get display => relation.isEmpty ? name : '$relation - $name';
  Map<String, dynamic> toJson() => {'n': name, 'r': relation, 'p': phone};
  factory EmergencyContact.fromJson(Map<String, dynamic> j) => EmergencyContact(name: j['n'], relation: j['r'] ?? '', phone: j['p']);
}

/// Số di động Việt Nam: 10 số bắt đầu 03/05/07/08/09 hoặc +84
String? validateVnPhone(String raw) {
  final d = raw.replaceAll(RegExp(r'[\s.\-()]'), '');
  final ok = RegExp(r'^(0|\+84)(3|5|7|8|9)\d{8}$').hasMatch(d);
  return ok ? null : 'Số điện thoại chưa đúng (VD: 0912 345 678)';
}

const bloodTypes = ['Không rõ', 'O+', 'O-', 'A+', 'A-', 'B+', 'B-', 'AB+', 'AB-'];

class Settings {
  String userName = '';
  bool isFemale = false; // "Anh" / "Chị" trong tin nhắn
  int blood = 0;
  List<EmergencyContact> contacts = [];
  int countdownS = 30;
  int sensitivity = 1; // 0 thấp, 1 vừa, 2 cao
  bool autoCall = true; // gọi người thân đầu tiên sau khi gửi SMS
  bool phoneBackup = true; // điện thoại tự phát hiện va chạm khi mất kết nối màn hình phụ
  String? mirrorId;
  List<int>? token; // 16 byte xác thực với node 1
  static const defaultCatalog = 'kminh1151/uit-navigate-maps';   // GitHub Releases của dự án (Actions tự cập nhật hằng tháng)
  String catalogUrl = defaultCatalog;
  Set<String> copiedToScreen = {}; // mã vùng đã chép sang màn hình
  bool mapOnMobileData = false;     // cho phép tải bản đồ bằng 4G (mặc định chỉ Wi-Fi)
  bool demo = false;
  List<String> screenMaps = [];   // mã vùng trên thẻ nhớ của màn hình xe (màn hình báo qua Bluetooth)
  DateTime? screenMapsAt;
  /// 10 điểm đến đã lưu (ô 1..10, null = trống). App tính bảng chỉ đường rồi chép vào thẻ nhớ của màn hình.
  List<SavedDest?> slots = List<SavedDest?>.filled(10, null);
  List<({String name, double lat, double lon})> recents = [];   // điểm đến gần đây (mới nhất trước, tối đa 6)
  void addRecent(String name, double lat, double lon) {
    recents.removeWhere((r) => r.name == name);
    recents.insert(0, (name: name, lat: lat, lon: lon));
    if (recents.length > 6) recents = recents.sublist(0, 6);
  }                // chế độ trình diễn: giả lập thiết bị đã kết nối (không cần phần cứng)

  String get title => isFemale ? 'Chị' : 'Anh';

  /// “Anh/Chị …(tên) có khả năng đang gặp tai nạn tại vị trí …(địa chỉ Google Maps)”
  String sosMessage({String? address, double? lat, double? lng}) {
    final link = (lat != null && lng != null) ? 'https://maps.google.com/?q=${lat.toStringAsFixed(6)},${lng.toStringAsFixed(6)}' : '';
    final where = [if (address != null && address.isNotEmpty) address, if (link.isNotEmpty) link].join(' - ');
    final place = where.isEmpty ? '(chưa xác định được vị trí)' : where;
    return '$title $userName có khả năng đang gặp tai nạn tại vị trí $place. '
        '(Tin nhắn tự động từ thiết bị trên xe máy)';
  }

  static const _k = 'settings_v1';
  Future<void> save() async {
    final p = await SharedPreferences.getInstance();
    await p.setString(_k, jsonEncode({
      'u': userName, 'f': isFemale, 'b': blood, 'c': contacts.map((e) => e.toJson()).toList(),
      'cd': countdownS, 's': sensitivity, 'ac': autoCall, 'pb': phoneBackup, 'm': mirrorId, 'tk': token,
      'cu': catalogUrl, 'cs': copiedToScreen.toList(), 'md': mapOnMobileData, 'dm': demo,
      'ds': slots.map((d) => d?.toJson()).toList(),
      'rc': recents.map((r) => {'n': r.name, 'a': r.lat, 'o': r.lon}).toList(),
      'sm': screenMaps, 'smt': screenMapsAt?.millisecondsSinceEpoch}));
  }

  static Future<Settings> load() async {
    final p = await SharedPreferences.getInstance();
    final s = Settings();
    final raw = p.getString(_k);
    if (raw == null) return s;
    final j = jsonDecode(raw) as Map<String, dynamic>;
    s.userName = j['u'] ?? ''; s.isFemale = j['f'] ?? false; s.blood = j['b'] ?? 0;
    s.contacts = ((j['c'] ?? []) as List).map((e) => EmergencyContact.fromJson(e)).toList();
    s.countdownS = j['cd'] ?? 30; s.sensitivity = j['s'] ?? 1; s.autoCall = j['ac'] ?? true;
    s.phoneBackup = j['pb'] ?? true; s.mirrorId = j['m'];
    s.token = (j['tk'] as List?)?.cast<int>();
    s.catalogUrl = (j['cu'] ?? '').toString().trim().isEmpty ? defaultCatalog : j['cu']; s.copiedToScreen = ((j['cs'] ?? []) as List).cast<String>().toSet(); s.mapOnMobileData = j['md'] == true; s.demo = j['dm'] == true;
    s.recents = ((j['rc'] ?? []) as List).map((e) => (name: e['n'] as String, lat: (e['a'] as num).toDouble(), lon: (e['o'] as num).toDouble())).toList();
    final ds = (j['ds'] ?? []) as List;
    for (var i = 0; i < 10 && i < ds.length; i++) { if (ds[i] != null) s.slots[i] = SavedDest.fromJson(ds[i]); }
    s.screenMaps = ((j['sm'] ?? []) as List).cast<String>();
    if (j['smt'] != null) s.screenMapsAt = DateTime.fromMillisecondsSinceEpoch(j['smt']);
    return s;
  }
}

/// 1 điểm đến đã lưu trong app
class SavedDest {
  final String name; final double lat, lon;
  SavedDest(this.name, this.lat, this.lon);
  Map<String, dynamic> toJson() => {'n': name, 'a': lat, 'o': lon};
  factory SavedDest.fromJson(Map e) => SavedDest(e['n'] as String, (e['a'] as num).toDouble(), (e['o'] as num).toDouble());
  int get latE7 => (lat * 1e7).round();
  int get lonE7 => (lon * 1e7).round();
}
