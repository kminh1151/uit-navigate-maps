// Bộ điều khiển trung tâm của app (v6): BLE với node 1, gửi điểm đến, quản lý bản đồ trên màn hình, xử lý SOS.
//
// Kết nối: BLE tới node 1 (ESP32-C3, dưới yên, cách điện thoại 30–50 cm). Node 1 nối màn hình (node 2) bằng dây CAN.
//  * v6: màn hình TỰ dẫn đường bằng bản đồ offline trên thẻ nhớ + GPS của xe -> không phụ thuộc Bluetooth/4G.
//    App chỉ: tìm địa điểm (offline), gửi điểm đến, tải/chép/xóa bản đồ vùng, đồng bộ người thân, gửi SMS khi SOS.
//  * App tự xác thực: token 16 byte + mã 6 số hiện trên màn hình (lần đầu).
import 'router_native.dart';
import 'dart:async';
import 'dart:math' as math;
import 'package:flutter/foundation.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:geolocator/geolocator.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:sensors_plus/sensors_plus.dart';
import '../core/maps.dart';
import '../core/models.dart';
import '../core/protocol.dart';
import 'map_service.dart';
import 'native.dart';

enum LinkState { off, scanning, connecting, pairing, connected, reconnecting }

class HistoryItem { final DateTime t; final String text; final bool alert; HistoryItem(this.t, this.text, {this.alert = false}); }

class AppController extends ChangeNotifier {
  Settings settings = Settings();
  LinkState link = LinkState.off;
  BluetoothDevice? _dev;
  BluetoothCharacteristic? _ch;
  final _parser = StreamParser();
  int authResult = -1; // -1 chưa có, Auth.ok / needCode / badCode
  Completer<int>? _authWait;
  StatusMsg? status;
  int rssi = 0, latencyMs = 0;
  // ---- v6: dẫn đường trên màn hình + bản đồ
  final maps = MapService();
  NavStatMsg? navStat;            // màn hình đang dẫn đường thế nào
  BikeMsg? bike;                  // vị trí GPS của xe
  MapStatMsg? mapStat;            // bản đồ trên thẻ nhớ màn hình
  WifiMsg? wifi;                  // Wi-Fi riêng của màn hình (khi đang bật)
  String? destName; int _destTid = 0; Completer<int>? _destWait;
  String transferStep = ''; double transferFrac = 0; bool transferring = false;
  Position? lastPos;
  final history = <HistoryItem>[];

  // SOS hiển thị trên điện thoại (đồng bộ với màn hình phụ)
  SosState sos = SosState.idle;
  int sosLeft = 0;
  bool localSos = false; // SOS dự phòng do điện thoại tự phát hiện
  String? lastSmsText;

  final _subs = <StreamSubscription>[];
  Timer? _tick;
  int _pingSeq = 0;
  final _pingSent = <int, int>{};
  int _handledSeq = -1;
  DateTime _lastImpact = DateTime(2000), _lastFast = DateTime(2000), _lastLoc = DateTime(2000);

  Future<void> init() async {
    settings = await Settings.load();
    await maps.init();
    Future.delayed(const Duration(seconds: 5), syncSearch);   // bản đồ trên màn hình xe -> dữ liệu tìm kiếm trên điện thoại
    await startLocation();
    _subs.add(accelerometerEventStream(samplingPeriod: SensorInterval.gameInterval).listen((e) {
      final g = (e.x * e.x + e.y * e.y + e.z * e.z);
      if (g > 39.2 * 39.2) _lastImpact = DateTime.now(); // > 4 g
    }));
    _tick = Timer.periodic(const Duration(seconds: 2), (_) => _housekeeping());
    if (settings.demo) { startDemo(); } else if (settings.mirrorId != null) { reconnect(); }
    notifyListeners();
  }

  List<String?> _mapItems = [];
  bool _syncing = false;
  /// Tải dữ liệu tìm kiếm cho các bản đồ màn hình xe đang có (để tab "Đi đâu" tìm được mà không cần cắm thẻ)
  Future<void> syncSearch() async {
    if (_syncing) return;
    _syncing = true;
    try {
      final n = await Native.net();
      if (!n.internet) return;
      if (maps.catalog.isEmpty) { try { await maps.refreshCatalog(settings.catalogUrl); } catch (_) {} }
      var ids = settings.screenMaps;
      if (ids.isEmpty) {   // chưa biết màn hình có bản đồ gì: lấy vùng chứa vị trí điện thoại (để tìm được ngay)
        final p = lastPos;
        if (p != null) ids = regionsAt(maps.catalog, p.latitude, p.longitude).take(1).map((r) => r.id).toList();
        if (ids.isEmpty) return;
        final got = await maps.syncSearch([...ids, ...maps.local.keys], allowMobile: n.wifi);
        if (got > 0) { log('Đã tải dữ liệu tìm kiếm khu vực bạn đang ở'); notifyListeners(); }
        return;
      }
      final got = await maps.syncSearch(settings.screenMaps, allowMobile: n.wifi);
      if (got > 0) { log('Đã tải dữ liệu tìm kiếm cho $got bản đồ trên màn hình xe'); notifyListeners(); }
      // có Wi-Fi: tải ĐỦ gói bản đồ của màn hình về điện thoại để điện thoại tự tính đường (nhanh, không bắt màn hình tính)
      if (n.wifi && RouterNative.available) {
        final cat = {for (final r in maps.catalog) r.id: r};
        for (final id in settings.screenMaps) {
          final r = cat[id]; if (r == null || maps.isFull(id)) continue;
          try { log('Đang tải bản đồ "${r.name}" về điện thoại để tính đường nhanh...'); await maps.download(r, (_, __) {}); log('Đã tải bản đồ "${r.name}" về điện thoại'); notifyListeners(); }
          catch (e) { log('Chưa tải được bản đồ "${r.name}": $e'); }
        }
      }
    } finally { _syncing = false; }
  }
  void log(String s, {bool alert = false}) { history.insert(0, HistoryItem(DateTime.now(), s, alert: alert)); if (history.length > 100) history.removeLast(); notifyListeners(); }

  // ------------------------------------------------------------ kết nối
  /// Trước khi quét: xin quyền Bluetooth, bật Bluetooth nếu đang tắt. Trả về lý do lỗi (để hiện cho người dùng) hoặc null.
  Future<String?> prepareBle() async {
    try {
      if (!await FlutterBluePlus.isSupported) return 'Điện thoại không hỗ trợ Bluetooth LE';
      final st = await [Permission.bluetoothScan, Permission.bluetoothConnect].request();
      if (st.values.any((s) => !s.isGranted)) return 'Cần cho phép quyền Bluetooth (Thiết bị ở gần) để tìm màn hình phụ';
      if (FlutterBluePlus.adapterStateNow != BluetoothAdapterState.on) {
        try { await FlutterBluePlus.turnOn(); } catch (_) {}
        final on = await FlutterBluePlus.adapterState.where((s) => s == BluetoothAdapterState.on).first
            .timeout(const Duration(seconds: 6), onTimeout: () => BluetoothAdapterState.off);
        if (on != BluetoothAdapterState.on) return 'Hãy bật Bluetooth rồi thử lại';
      }
      return null;
    } catch (e) { return 'Không dùng được Bluetooth: $e'; }
  }

  Stream<List<ScanResult>> scan() {
    link = LinkState.scanning; notifyListeners();
    // node 1 quảng bá tên "ManHinhXe-XXXX" + dịch vụ FFE0
    FlutterBluePlus.startScan(timeout: const Duration(seconds: 12));
    return FlutterBluePlus.scanResults.map((l) => l.where((r) => kDeviceNamePrefixes.any(r.device.platformName.startsWith)).toList());
  }

  /// Đóng bảng tìm thiết bị mà chưa chọn: dừng quét, trả trạng thái về "chưa kết nối"
  void scanClosed() {
    if (link == LinkState.scanning) { FlutterBluePlus.stopScan(); link = LinkState.off; notifyListeners(); }
  }

  Future<bool> connect(BluetoothDevice d) async {
    await FlutterBluePlus.stopScan();
    _dev = d; link = LinkState.connecting; notifyListeners();
    try {
      await d.connect(autoConnect: false, timeout: const Duration(seconds: 10));
      await d.requestConnectionPriority(connectionPriorityRequest: ConnectionPriority.high);
      try { await d.requestMtu(185); } catch (_) {}
      await _attach(d);
      if (authResult != Auth.ok) { link = LinkState.pairing; notifyListeners(); }   // chờ người dùng nhập mã trên màn hình phụ
      settings.mirrorId = d.remoteId.str; await settings.save();
      _watch(d);
      return true;
    } catch (e) {
      log('Kết nối thất bại: $e', alert: true);
      link = LinkState.off; notifyListeners();
      return false;
    }
  }

  Future<void> _attach(BluetoothDevice d) async {
    final svcs = await d.discoverServices();
    final svc = svcs.firstWhere((s) => s.uuid == Guid(kServiceUuid));
    final ch = svc.characteristics.firstWhere((c) => c.uuid == Guid(kCharUuid));   // FFE1: ghi + notify
    _ch = ch; _parser.reset();
    await ch.setNotifyValue(true);
    _subs.add(ch.onValueReceived.listen((v) { for (final m in _parser.feed(v)) { _onMirror(m); } }));
    final r = await authenticate();
    if (r == Auth.ok) { link = LinkState.connected; _noPhoneRoute = false; log('Đã kết nối màn hình phụ'); await syncAll(); }
    notifyListeners();
  }

  /// Gửi token đã lưu; lần đầu node trả "cần mã" -> giao diện hỏi mã 6 số trên màn hình phụ rồi gọi lại với [code].
  Future<int> authenticate([int? code]) async {
    settings.token ??= newToken(); await settings.save();
    _authWait = Completer<int>();
    await _writeRaw(Frames.auth(settings.token!, code));
    authResult = await _authWait!.future.timeout(const Duration(seconds: 3), onTimeout: () => -1);
    if (authResult == Auth.ok && link != LinkState.connected) { link = LinkState.connected; _noPhoneRoute = false; log('Đã ghép nối màn hình phụ'); await syncAll(); }
    notifyListeners();
    return authResult;
  }

  void _watch(BluetoothDevice d) {
    _subs.add(d.connectionState.listen((s) async {
      if (s == BluetoothConnectionState.disconnected && link == LinkState.connected) {
        link = LinkState.reconnecting; _ch = null; authResult = -1; notifyListeners();
        log('Mất kết nối màn hình phụ - đang kết nối lại', alert: true);
        _checkPhoneBackup(); wifi = null;
        try {
          await d.connect(autoConnect: true, mtu: null); // Android tự nối lại ngay khi node 1 quảng bá lại
          await d.connectionState.where((x) => x == BluetoothConnectionState.connected).first;
          await d.requestConnectionPriority(connectionPriorityRequest: ConnectionPriority.high);
          await _attach(d);
        } catch (_) {}
      }
    }));
  }

  Future<void> reconnect() async {
    final id = settings.mirrorId; if (id == null) return;
    final d = BluetoothDevice.fromId(id); _dev = d;
    link = LinkState.reconnecting; notifyListeners();
    try {
      await d.connect(autoConnect: true, mtu: null);
      await d.connectionState.where((x) => x == BluetoothConnectionState.connected).first;
      await d.requestConnectionPriority(connectionPriorityRequest: ConnectionPriority.high);
      await _attach(d); _watch(d);
    } catch (e) { log('Chưa tìm thấy thiết bị: $e'); }
  }

  Future<void> forget() async {
    if (link == LinkState.connected) await send(Frames.command(Cmd.unpair));   // node 1 xóa token
    await _dev?.disconnect();
    settings.mirrorId = null; settings.token = null; await settings.save(); link = LinkState.off; notifyListeners();
  }

  Future<void> send(Uint8List f) async { if (link == LinkState.connected && !settings.demo) await _writeRaw(f); }

  // ESP32-C3 nhận MTU 185 -> tối đa 182 byte/lần ghi; chưa đổi MTU thì 20 byte
  Future<void> _writeRaw(Uint8List f) async {
    final ch = _ch; if (ch == null) return;
    final noRsp = ch.properties.writeWithoutResponse;
    final mtu = _dev?.mtuNow ?? 23; final size = (mtu - 3).clamp(20, 182).toInt();
    try { for (final c in chunk(f, size)) { await ch.write(c, withoutResponse: noRsp); } } catch (_) {}
  }

  Future<void> syncAll() async {
    final s = settings;
    await send(Frames.time(DateTime.now()));
    await send(Frames.profile(isFemale: s.isFemale, name: s.userName));
    for (var i = 0; i < 3; i++) {
      final c = i < s.contacts.length ? s.contacts[i] : null;
      await send(Frames.contact(i, c?.display ?? '', c?.phone ?? ''));
    }
    await send(Frames.config(s.countdownS, s.sensitivity));
  }

  // ------------------------------------------------------------ điểm đến (màn hình tự tính đường offline)
  /// Gửi điểm đến; trả về DestResult.* (màn hình trả lời qua CAN -> node 1 -> BLE)
  Future<int> sendDestination(double lat, double lon, String name, {bool saveOnly = false}) async {
    if (link != LinkState.connected) return DestResult.screenOffline;
    if (settings.demo) return _demoDest(lat, lon, name, saveOnly);
    if (!saveOnly) {   // ĐIỆN THOẠI tính đường (chưa tới 1 s) rồi gửi tuyến; không được thì để màn hình tự tính (chậm, 10-20 s)
      final pr = await _phoneRoute(lat, lon, name);
      if (pr == DestResult.ok) {
        destName = name; log('Dẫn đường tới: $name'); settings.addRecent(name, lat, lon); await settings.save(); notifyListeners();
        return pr;
      }
    }
    _destTid = (_destTid + 1) & 0xFF; _destWait = Completer<int>();
    await send(Frames.dest(_destTid, lat, lon, name, saveOnly: saveOnly));
    final r = await _destWait!.future.timeout(Duration(seconds: saveOnly ? 5 : 30), onTimeout: () => DestResult.screenOffline);
    if (r == DestResult.ok && !saveOnly) { destName = name; log('Dẫn đường tới: $name'); settings.addRecent(name, lat, lon); await settings.save(); }
    notifyListeners();
    return r;
  }

  // ------------------------------------------------------------ tính đường trên điện thoại
  int _rid = 0; Completer<RouteAckMsg>? _routeWait; bool _rerouting = false;
  bool _noPhoneRoute = false;   // màn hình (firmware cũ) không trả lời tuyến -> khỏi thử lại tới lần kết nối sau
  final Set<String> _keyMismatch = {};   // bản đồ trên điện thoại khác bản trên thẻ màn hình
  /// Vị trí xe để tính đường: GPS của xe (màn hình gửi lên) nếu có, không thì GPS điện thoại
  ({double lat, double lon, double speed, double course, double hacc})? _startFix() {
    final b = bike; if (b != null && b.valid) return (lat: b.lat, lon: b.lon, speed: b.kmh / 3.6, course: 0.0, hacc: 6.0);
    final p = lastPos; if (p != null) return (lat: p.latitude, lon: p.longitude, speed: 0.0, course: 0.0, hacc: p.accuracy.clamp(3, 50).toDouble());
    return null;
  }
  List<String> _routeMaps({String? prefer}) {
    final full = maps.fullIds.where((id) => !_keyMismatch.contains(id)).toList();
    final scr = settings.screenMaps;
    full.sort((a, b) { int sc(String x) => x == prefer ? 0 : scr.contains(x) ? 1 : 2; return sc(a).compareTo(sc(b)); });
    return full;
  }

  /// Trả DestResult.ok nếu màn hình đã nhận tuyến điện thoại tính; số âm = không làm được (để màn hình tự tính)
  Future<int> _phoneRoute(double dlat, double dlon, String name, {({double lat, double lon, double speed, double course, double hacc})? fix,
      bool reroute = false, String? prefer, int? wantKey}) async {
    if (!RouterNative.available || _noPhoneRoute) return -1;
    final f = fix ?? _startFix(); if (f == null) return -1;
    for (final id in _routeMaps(prefer: prefer)) {
      NativeRoute? r0;
      try { r0 = await RouterNative.route(maps.dirOf(id), lat: f.lat, lon: f.lon, speed: f.speed, course: f.course, hacc: f.hacc, dlat: dlat, dlon: dlon); }
      catch (_) { return -1; }
      final r = r0;
      if (r.code == 1 || r.code == 2 || r.code == 99) continue;   // vùng này không chứa xe / đích
      if (!r.ok) return -1;
      if (wantKey != null && wantKey != r.key) { _keyMismatch.add(id); continue; }
      for (var attempt = 0; attempt < 2; attempt++) {
        _rid = (_rid + 1) & 0xFF; final w = _routeWait = Completer<RouteAckMsg>();
        await send(Frames.routeHeader(_rid, r.key, dlat, dlon, r.startAlong, r.endAlong, r.arcs.length, name, reroute: reroute));
        for (final part in Frames.routeParts(_rid, r.arcs)) { await send(part); }
        final ack = await w.future.timeout(Duration(seconds: 3 + r.arcs.length ~/ 40), onTimeout: () => RouteAckMsg(_rid, -1, 0));
        if (ack.result == -1) {   // không trả lời: firmware màn hình cũ -> để màn tự tính, không chờ thêm
          _noPhoneRoute = true;
          log('Màn hình chưa nhận tuyến từ điện thoại (cần nạp firmware mới) - màn hình tự tính đường', alert: true);
          return -1;
        }
        if (ack.result == 0) {
          log('${reroute ? 'Đã tính lại đường' : 'Đã tính đường'} trên điện thoại (${(r.totalM / 1000).toStringAsFixed(1)} km, ${r.ms} ms)');
          return DestResult.ok;
        }
        if (ack.result == 5) {
          _keyMismatch.add(id);
          log('Bản đồ "$id" trên thẻ nhớ khác phiên bản trên điện thoại - màn hình sẽ tự tính đường (chậm). Chép lại bản đồ vào thẻ bằng app để tính nhanh.', alert: true);
          break;
        }
        if (ack.result != 6 && ack.result != -1) return -1;   // 2 / 3: để màn hình tự xử lý
      }
    }
    return -1;
  }

  Future<void> _onRerouteReq(RerouteReqMsg m) async {
    if (_rerouting) return;
    _rerouting = true;
    try {
      final r = await _phoneRoute(m.dlat, m.dlon, destName ?? '', fix: (lat: m.lat, lon: m.lon, speed: m.speed, course: m.course, hacc: m.hacc),
          reroute: true, prefer: m.mapId, wantKey: m.key);
      if (r != DestResult.ok) log('Xe đi lệch tuyến nhưng điện thoại chưa tính lại được (cần tải bản đồ "${m.mapId}" về điện thoại)');
    } finally { _rerouting = false; }
  }

  Future<void> cancelNavigation() async { if (settings.demo) { navStat = NavStatMsg(NavState.idle, 0, 0, 0, 0); } await send(Frames.dest((_destTid = (_destTid + 1) & 0xFF), 0, 0, '', cancel: true)); destName = null; notifyListeners(); }

  // ------------------------------------------------------------ bản đồ trên màn hình
  Future<void> deleteDeviceMap(String id) async { await send(Frames.map(MapCmd.delete, id)); log('Đã yêu cầu xóa bản đồ "$id" trên màn hình'); }
  Future<void> activateDeviceMap(String id) => send(Frames.map(MapCmd.activate, id));

  /// Bật Wi-Fi màn hình -> chờ tên + mật khẩu -> điện thoại vào Wi-Fi đó. Trả về null nếu xong, hoặc lý do lỗi.
  Future<String?> joinScreenWifi() async {
    if (link != LinkState.connected) return 'Chưa kết nối thiết bị';
    wifi = null;
    await send(Frames.map(MapCmd.wifiOn));
    final t0 = DateTime.now();
    while (wifi == null || !wifi!.on) {
      if (DateTime.now().difference(t0).inSeconds > 8) return 'Màn hình không bật được Wi-Fi (kiểm tra dây CAN)';
      await Future.delayed(const Duration(milliseconds: 200));
    }
    final ok = await Native.wifiJoin(wifi!.ssid, wifi!.pass);
    if (!ok) return 'Hãy vào Cài đặt Wi-Fi của điện thoại, chọn "${wifi!.ssid}", mật khẩu ${wifi!.pass}, rồi bấm lại';
    return null;
  }

  Future<void> leaveScreenWifi() async { await Native.wifiLeave(); await send(Frames.map(MapCmd.wifiOff)); }

  /// Chép 1 vùng (đã tải về điện thoại) sang màn hình qua Wi-Fi
  Future<String?> copyRegionToScreen(String id) async {
    transferring = true; transferStep = 'Đang bật Wi-Fi màn hình'; transferFrac = 0; notifyListeners();
    try {
      final err = await joinScreenWifi(); if (err != null) return err;
      final info = await maps.deviceInfo();
      final need = (maps.local[id]!.totalBytes / 1e6).ceil() + 8;
      if (info.freeMb < need && !info.maps.any((m) => m.id == id)) {
        return 'Thẻ nhớ màn hình còn ${info.freeMb} MB, cần $need MB. Xóa bớt bản đồ cũ trước (vd vùng không còn đi).';
      }
      await maps.upload(id, (step, f) { transferStep = step; transferFrac = f; notifyListeners(); });
      log('Đã chép bản đồ "${maps.local[id]!.name}" sang màn hình');
      return null;
    } catch (e) { return 'Chép lỗi: $e (chép lại sẽ tiếp tục phần còn thiếu)'; }
    finally { transferring = false; await leaveScreenWifi(); notifyListeners(); }
  }

  // GPS điện thoại: chỉ bật khi đã có quyền; lỗi (bị thu hồi quyền / tắt định vị) thì thả ra, 2 s sau thử lại
  StreamSubscription<Position>? _posSub;
  Future<void> startLocation() async {
    if (_posSub != null) return;
    try {
      final perm = await Geolocator.checkPermission();
      if (perm == LocationPermission.denied || perm == LocationPermission.deniedForever) return;
      _posSub = Geolocator.getPositionStream(
              locationSettings: const LocationSettings(accuracy: LocationAccuracy.bestForNavigation, distanceFilter: 0))
          .listen(_onPos, onError: (_) { _posSub?.cancel(); _posSub = null; }, cancelOnError: true);
    } catch (_) { _posSub = null; }
  }

  void _onPos(Position p) {
    final first = lastPos == null;
    lastPos = p;
    if (first && maps.local.isEmpty) syncSearch();
    final kmh = (p.speed * 3.6).clamp(0, 250).toDouble();
    if (kmh > 15) _lastFast = DateTime.now();
    // GPS điện thoại chỉ dự phòng (xe có GPS riêng ở màn hình): 10 s/lần
    if (DateTime.now().difference(_lastLoc).inSeconds >= 10) {
      _lastLoc = DateTime.now(); send(Frames.location(p.latitude, p.longitude, kmh, p.accuracy));
    }
  }

  Future<void> _housekeeping() async {
    if (_posSub == null) await startLocation();   // người dùng vừa cấp quyền vị trí (màn hình chào / Cài đặt)
    if (link != LinkState.connected) return;
    _pingSeq = (_pingSeq + 1) & 0xFFFF; _pingSent[_pingSeq] = DateTime.now().millisecondsSinceEpoch;
    await send(Frames.ping(_pingSeq));
    try { rssi = await _dev!.readRssi(); } catch (_) {}
    if (_pingSeq % 300 == 0) await send(Frames.time(DateTime.now())); // đồng bộ giờ mỗi 10 phút
  }

  // ------------------------------------------------------------ dữ liệu từ node 1
  void _onMirror(MirrorMsg m) {
    switch (m) {
      case StatusMsg s:
        status = s;
        if (!localSos) { sos = s.sos; sosLeft = s.countdown; }
      case PongMsg p:
        final t0 = _pingSent.remove(p.seq);
        if (t0 != null) latencyMs = (DateTime.now().millisecondsSinceEpoch - t0) ~/ 2; // một chiều ≈ RTT/2
      case EventMsg e:
        if (e.evt == Evt.fall) { sos = SosState.countdown; log('Bộ cảm biến phát hiện NGÃ XE - đang đếm ngược', alert: true); }
        if (e.evt == Evt.cancelled) log('Đã hủy cảnh báo (nút trên xe / app)');
        if (e.evt == Evt.autoCancelled) log('Tự hủy: xe đã chạy lại bình thường');
        if (e.evt == Evt.safe) log('Người lái báo đã an toàn');
        if (e.evt == Evt.sosSentLte) log('Bộ cảm biến đã tự gửi SMS qua module 4G', alert: true);
      case SosRequestMsg r:
        if (r.seq != _handledSeq) { _handledSeq = r.seq; _sendSos(r.seq, r.reason); }
      case AuthResultMsg a:
        final w = _authWait; if (w != null && !w.isCompleted) w.complete(a.result);
      case BikeMsg b:
        bike = b;
      case MapItemMsg mi:
        if (mi.count == 0) { _mapItems = []; settings.screenMaps = []; settings.screenMapsAt = DateTime.now(); settings.save(); break; }
        if (_mapItems.length != mi.count) _mapItems = List<String?>.filled(mi.count, null);
        if (mi.idx < mi.count) _mapItems[mi.idx] = mi.id;
        if (_mapItems.every((e) => e != null)) {
          final l = _mapItems.cast<String>().toList();
          if (l.join(',') != settings.screenMaps.join(',')) { settings.screenMaps = l; settings.screenMapsAt = DateTime.now(); settings.save(); syncSearch(); }
          else settings.screenMapsAt = DateTime.now();
        }
      case NavStatMsg n:
        if (navStat?.state != n.state && n.state == NavState.arrived) log('Đã tới nơi${destName == null ? '' : ': $destName'}');
        navStat = n;
      case MapStatMsg m: mapStat = m;
      case RouteAckMsg a:
        final w = _routeWait; if (w != null && !w.isCompleted && a.rid == _rid) w.complete(a);
      case RerouteReqMsg m:
        _onRerouteReq(m);
      case DestAckMsg d:
        final w = _destWait; if (w != null && !w.isCompleted && d.tid == _destTid) w.complete(d.result);
      case WifiMsg wm: wifi = wm;
    }
    notifyListeners();
  }

  // ------------------------------------------------------------ SOS
  // Đổi tọa độ -> địa chỉ bằng Geocoder có sẵn của Android (MainActivity.kt), không cần thư viện ngoài
  Future<String?> _addressLL(double lat, double lng) async {
    try { return await Native.address(lat, lng).timeout(const Duration(seconds: 4)); } catch (_) { return null; }
  }

  Future<void> _sendSos(int seq, int reason) async {
    Position? p = lastPos;
    try { p = await Geolocator.getCurrentPosition(locationSettings: const LocationSettings(accuracy: LocationAccuracy.high))
        .timeout(const Duration(seconds: 5)); } catch (_) {}
    // Vị trí: GPS của XE (anten trên đầu xe) nếu có, vì điện thoại có thể văng xa xe / nằm trong cốp kim loại
    double? lat = p?.latitude, lng = p?.longitude;
    final b = bike; if (b != null && b.valid && (p == null || p.accuracy > 15)) { lat = b.lat; lng = b.lon; }
    final addr = (lat != null && lng != null) ? await _addressLL(lat, lng) : null;
    final text = settings.sosMessage(address: addr, lat: lat, lng: lng);
    lastSmsText = text;
    var ok = false;
    for (final c in settings.contacts) { ok |= await Native.sendSms(c.phone, text); }
    await send(Frames.sosAck(seq, ok ? 0 : 1));
    sos = ok ? SosState.sent : sos;
    log(ok ? 'ĐÃ GỬI SMS SOS tới ${settings.contacts.length} người thân' : 'Gửi SMS thất bại - bộ cảm biến sẽ thử lại', alert: true);
    if (ok && settings.autoCall && settings.contacts.isNotEmpty) await Native.call(settings.contacts.first.phone);
    notifyListeners();
  }

  /// Dự phòng: màn hình phụ / dây có thể hỏng khi xe ngã đè lên. Nếu BLE mất đúng lúc điện thoại ghi nhận va chạm
  /// mạnh khi đang chạy nhanh -> điện thoại tự đếm ngược 30 s rồi gửi SMS.
  void _checkPhoneBackup() {
    final now = DateTime.now();
    if (!settings.phoneBackup) return;
    if (now.difference(_lastImpact).inSeconds.abs() <= 5 && now.difference(_lastFast).inSeconds <= 10) startLocalSos();
  }

  void startLocalSos() {
    localSos = true; sos = SosState.countdown; sosLeft = settings.countdownS;
    log('Điện thoại phát hiện va chạm + mất kết nối màn hình phụ', alert: true);
    Timer.periodic(const Duration(seconds: 1), (t) async {
      if (!localSos) { t.cancel(); return; }
      sosLeft--; notifyListeners();
      if (sosLeft <= 0) { t.cancel(); await _sendSos(-2, 0); localSos = false; }
    });
    notifyListeners();
  }

  Future<void> cancelSos() async {
    if (settings.demo && !localSos) { sos = SosState.idle; _demoSos?.cancel(); log('Đã hủy cảnh báo (thử)'); notifyListeners(); return; }
    if (localSos) { localSos = false; sos = SosState.idle; log('Đã hủy SOS trên điện thoại'); notifyListeners(); return; }
    await send(Frames.command(Cmd.cancel));
  }

  Future<void> imSafe() async { await send(Frames.command(Cmd.safe)); sos = SosState.idle; notifyListeners(); }
  Future<void> testFall() async { if (settings.demo) { _demoFall(); return; } await send(Frames.command(Cmd.testFall)); }
  Future<void> calibrate() async { await send(Frames.command(Cmd.calibrate)); log('Đã hiệu chuẩn tư thế xe'); }

  Future<void> saveSettings() async { await settings.save(); await syncAll(); notifyListeners(); }

  // ------------------------------------------------------------ chế độ trình diễn (không cần phần cứng)
  // Giả lập thiết bị đã ghép nối: màn hình đang dẫn đường, GPS xe, độ nghiêng... để xem/thuyết trình giao diện.
  Timer? _demoT, _demoSos;
  double _demoS = 0;
  static final demoPlaces = <Place>[
    Place('Trường ĐH Công nghệ Thông tin (UIT)', 10.87003, 106.80305, 1),
    Place('Chợ Bến Thành', 10.77245, 106.69803, 1),
    Place('Landmark 81', 10.79504, 106.72186, 1),
    Place('Công viên phần mềm Quang Trung', 10.85461, 106.62918, 1),
    Place('Bệnh viện Chợ Rẫy', 10.75779, 106.65958, 1),
    Place('Sân bay Tân Sơn Nhất', 10.81869, 106.65182, 1),
    Place('Nhà thờ Đức Bà', 10.77980, 106.69901, 1),
    Place('Đại học Bách khoa TP.HCM', 10.77262, 106.65790, 1),
    Place('Ký túc xá Khu B ĐHQG', 10.88214, 106.78253, 1),
    Place('Công viên Gia Định', 10.81137, 106.67809, 1),
    Place('Đường Tô Ký, Quận 12', 10.86021, 106.62155, 3),
    Place('Đường Nguyễn Ảnh Thủ, Quận 12', 10.86280, 106.61071, 3),
  ];
  List<Place> demoSearch(String q) {
    final k = normVi(q); if (k.isEmpty) return [];
    return demoPlaces.where((p) => normVi(p.name).contains(k)).toList();
  }

  void startDemo() {
    _demoT?.cancel();
    link = LinkState.connected; authResult = Auth.ok; rssi = -61; latencyMs = 18;
    status = StatusMsg(SosState.idle, 0, 3, 41, Flag.link | Flag.dispOk | Flag.nav, 0);
    bike = BikeMsg(10.86021, 106.62155, 28, 9, 1);
    mapStat = MapStatMsg(false, 1, 0, false, 14650, 12);
    if (settings.copiedToScreen.isEmpty) settings.copiedToScreen.add('q12');
    destName ??= 'Trường ĐH Công nghệ Thông tin (UIT)'; _demoS = 0;
    navStat = NavStatMsg(NavState.onRoute, 3, 350, 18400, 39);
    if (history.isEmpty) { log('Đã kết nối màn hình phụ (trình diễn)'); log('Dẫn đường tới: $destName'); }
    _demoT = Timer.periodic(const Duration(seconds: 1), (_) => _demoTick());
    notifyListeners();
  }

  void stopDemo() {
    _demoT?.cancel(); _demoSos?.cancel();
    link = LinkState.off; status = null; bike = null; navStat = null; mapStat = null; destName = null; rssi = 0; latencyMs = 0;
    notifyListeners();
    if (settings.mirrorId != null) reconnect();
  }

  void _demoTick() {
    final n = navStat; if (n == null) return;
    _demoS += 1;
    final kmh = 24 + (8 * math.sin(_demoS / 7)).round();
    final t = (3 + 4 * math.sin(_demoS / 5)).round().abs();
    bike = BikeMsg(10.86021 + _demoS * 0.00006, 106.62155 + _demoS * 0.00008, kmh, 8 + (_demoS ~/ 20) % 3, 1);
    status = StatusMsg(sos, sosLeft, t, 41, Flag.link | Flag.dispOk | (n.state == NavState.onRoute ? Flag.nav : 0), 0);
    if (n.state == NavState.onRoute) {
      var d = n.distM - (kmh / 3.6).round(); var man = n.maneuver;
      if (d <= 0) { d = 250 + (_demoS * 37).toInt() % 400; man = [3, 7, 2, 11, 8][(_demoS ~/ 13) % 5]; }
      final remain = math.max(0, n.remainM - (kmh / 3.6).round());
      navStat = remain == 0 ? NavStatMsg(NavState.arrived, 12, 0, 0, 0) : NavStatMsg(NavState.onRoute, man, d, remain, (remain / 470).ceil());
    }
    if (_demoS % 4 == 0) latencyMs = 14 + (_demoS * 7).toInt() % 12;
    notifyListeners();
  }

  int _demoDest(double lat, double lon, String name, bool saveOnly) {
    if (!saveOnly) {
      destName = name; settings.addRecent(name, lat, lon); settings.save();
      final km = Geolocator.distanceBetween(bike?.lat ?? 10.86, bike?.lon ?? 106.62, lat, lon) / 1000 * 1.3;
      navStat = NavStatMsg(NavState.onRoute, 3, 300, (km * 1000).round(), (km * 1000 / 470).ceil());
      log('Dẫn đường tới: $name');
    }
    notifyListeners();
    return DestResult.ok;
  }

  void _demoFall() {
    _demoSos?.cancel();
    sos = SosState.countdown; sosLeft = settings.countdownS;
    log('Bộ cảm biến phát hiện NGÃ XE - đang đếm ngược (thử)', alert: true);
    _demoSos = Timer.periodic(const Duration(seconds: 1), (t) {
      if (sos != SosState.countdown) { t.cancel(); return; }
      sosLeft--;
      if (sosLeft <= 0) {
        t.cancel(); sos = SosState.sent;
        lastSmsText = settings.sosMessage(address: 'Đường Tô Ký, Tân Chánh Hiệp, Quận 12, TP.HCM', lat: bike?.lat, lng: bike?.lon);
        log('(Thử) Đã tạo tin nhắn SOS - chế độ trình diễn không gửi SMS thật', alert: true);
      }
      notifyListeners();
    });
    notifyListeners();
  }

  @override
  void dispose() { for (final s in _subs) { s.cancel(); } _tick?.cancel(); _posSub?.cancel(); _demoT?.cancel(); _demoSos?.cancel(); super.dispose(); }
}
