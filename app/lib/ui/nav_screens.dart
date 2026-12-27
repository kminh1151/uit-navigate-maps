// v6.2: tab "Đi đâu" = 10 ĐIỂM ĐẾN ĐÃ LƯU (ô 1..10).
//   App tìm địa điểm (bản đồ trong máy + mạng), lưu vào ô, rồi "Chép vào thẻ": điện thoại tính BẢNG CHỈ ĐƯỜNG
//   cho từng điểm và ghi vào thẻ nhớ của màn hình (maps/<vùng>/dest/list.txt + NN.tbl).
//   Màn hình xe không tự tính đường: bấm ĐIỂM -> chọn số 1..10 -> xác nhận tên -> dẫn đường ngay, đi lệch có đường mới tức thì.
//   tab "Bản đồ": xem sd_screens.dart
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/material.dart';
import 'package:geolocator/geolocator.dart';
import 'package:path_provider/path_provider.dart';
import '../core/maps.dart';
import '../core/models.dart';
import '../core/protocol.dart';
import '../services/controller.dart';
import '../services/native.dart';
import '../services/router_native.dart';
import 'sd_screens.dart';
import 'theme.dart';

const _big = TextStyle(fontSize: 17, height: 1.35, color: C.ink);
const _bigBold = TextStyle(fontSize: 19, height: 1.3, color: C.ink, fontWeight: FontWeight.w700);

/// Trạng thái 1 ô so với thẻ nhớ
enum SlotState { unknown, onCard, pending, toDelete, outside, empty }

/// 1 dòng trong list.txt trên thẻ
class _CardLine { final int n, lat, lon; final String name; _CardLine(this.n, this.lat, this.lon, this.name); }

/// Điểm đến của 1 bản đồ trên thẻ
class _CardDest {
  final SdMap map; final int crc; final Map<int, _CardLine> lines; final Map<String, int> tbl;
  _CardDest(this.map, this.crc, this.lines, this.tbl);
  bool has(int n, SavedDest d) {
    final l = lines[n];
    return l != null && l.lat == d.latE7 && l.lon == d.lonE7 && l.name == cardName(d.name) && (tbl[_tblName(n)] ?? 0) > 64 && crc == map.man?.routeCrc;
  }
}

String _tblName(int n) => '${n.toString().padLeft(2, '0')}.tbl';

/// Tên ghi lên thẻ: bỏ tab/xuống dòng, tối đa 60 byte UTF-8 (màn hình giữ 64 byte), không cắt giữa 1 chữ
String cardName(String s) {
  var t = s.replaceAll(RegExp(r'[\t\r\n]+'), ' ').trim();
  while (utf8.encode(t).length > 60) { t = t.substring(0, t.length - 1); }
  return t.trim();
}

_CardDest _parseCard(SdMap m, String list, Map<String, int> tbl) {
  var crc = -1; final lines = <int, _CardLine>{};
  for (final raw in const LineSplitter().convert(list)) {
    final p = raw.split('\t');
    if (p.length >= 2 && p[0] == '#map') { crc = int.tryParse(p[1]) ?? -1; continue; }
    if (p.length < 4) continue;
    final n = int.tryParse(p[0]), la = int.tryParse(p[1]), lo = int.tryParse(p[2]);
    if (n == null || la == null || lo == null || n < 1 || n > 10) continue;
    lines[n] = _CardLine(n, la, lo, p.sublist(3).join('\t'));
  }
  return _CardDest(m, crc, lines, tbl);
}

// =================================================================== ĐI ĐÂU (10 ô)
class DestinationScreen extends StatefulWidget {
  final AppController c;
  const DestinationScreen({super.key, required this.c});
  @override State<DestinationScreen> createState() => _DestState();
}

class _DestState extends State<DestinationScreen> with WidgetsBindingObserver {
  SdCardInfo? _sd;
  List<_CardDest> _card = [];
  bool _busy = false;
  Timer? _poll;

  // ---- chế độ trình diễn: giả lập thẻ nhớ có bản đồ TP.HCM (không cần thẻ thật)
  static final Map<int, SavedDest> demoCard = {};
  static bool _demoInit = false;
  static final demoMap = SdMap('hcm', Manifest('hcm', 'TP. Hồ Chí Minh', '2025-12-01', [ManifestFile('ch.bin', 43953560, 123456)], '',
      [10.598758, 106.4889064, 10.9811432, 106.9330112]), 101000000, true);

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    if (widget.c.settings.demo && !_demoInit) {
      _demoInit = true;
      final s = widget.c.settings.slots;
      if (s.every((d) => d == null)) {
        s[0] = SavedDest('Nhà', 10.86021, 106.62155);
        s[1] = SavedDest('Trường UIT', 10.87003, 106.80305);
        s[2] = SavedDest('Chợ Bến Thành', 10.77245, 106.69803);
      }
      for (var i = 0; i < 10; i++) { if (s[i] != null) demoCard[i + 1] = s[i]!; }
    }
    widget.c.syncSearch();
    _reload();
    _poll = Timer.periodic(const Duration(seconds: 5), (_) { if (!_busy) _reload(); });   // tự thấy khi cắm / rút thẻ
  }
  @override
  void dispose() { _poll?.cancel(); WidgetsBinding.instance.removeObserver(this); super.dispose(); }
  @override
  void didChangeAppLifecycleState(AppLifecycleState s) { if (s == AppLifecycleState.resumed) _reload(); }

  Future<void> _reload() async {
    if (widget.c.settings.demo) {
      final lines = {for (final e in demoCard.entries) e.key: _CardLine(e.key, e.value.latE7, e.value.lonE7, cardName(e.value.name))};
      final tbl = {for (final k in demoCard.keys) _tblName(k): 2132512};
      if (mounted) setState(() {
        _sd = SdCardInfo(true, '', 'Thẻ nhớ màn hình xe', 'hcm', 14500000000, 15900000000, [demoMap]);
        _card = [_CardDest(demoMap, 123456, lines, tbl)];
      });
      return;
    }
    final s = await Native.sdStatus();
    final card = <_CardDest>[];
    if (s.ok) {
      for (final m in s.maps) {
        if (!m.complete || m.man == null) continue;
        final r = await Native.sdDestList(m.dir);
        if (r.ok) card.add(_parseCard(m, r.list, r.tbl));
      }
    }
    if (mounted) setState(() { _sd = s; _card = card; });
  }

  List<SavedDest?> get _slots => widget.c.settings.slots;

  SlotState _state(int i) {
    final d = _slots[i], n = i + 1;
    if (_sd?.ok != true) return d == null ? SlotState.empty : SlotState.unknown;
    if (d == null) return _card.any((c) => c.lines.containsKey(n)) ? SlotState.toDelete : SlotState.empty;
    final inMaps = _card.where((c) => c.map.man!.contains(d.lat, d.lon)).toList();
    if (inMaps.isEmpty) return SlotState.outside;
    return inMaps.every((c) => c.has(n, d)) ? SlotState.onCard : SlotState.pending;
  }

  bool get _dirty => List.generate(10, _state).any((s) => s == SlotState.pending || s == SlotState.toDelete);

  Future<void> _add(int i) async {
    final p = await Navigator.push<Place>(context, MaterialPageRoute(builder: (_) => PickPlaceScreen(c: widget.c, slot: i + 1)));
    if (p == null || !mounted) return;
    final name = await _askName(i + 1, p.name.split(',').first.trim());
    if (name == null || name.isEmpty) return;
    _slots[i] = SavedDest(name, p.lat, p.lon);
    await widget.c.settings.save();
    if (mounted) setState(() {});
    _snack('Đã lưu "$name" vào ô ${i + 1}. Cắm thẻ nhớ của màn hình rồi bấm "Chép vào thẻ".');
  }

  Future<String?> _askName(int n, String init) {
    final t = TextEditingController(text: init.length > 40 ? init.substring(0, 40) : init);
    return showDialog<String>(context: context, builder: (ctx) => AlertDialog(
          title: Text('Tên cho ô $n', style: _bigBold),
          content: TextField(controller: t, autofocus: true, maxLength: 40, style: const TextStyle(fontSize: 18),
              textInputAction: TextInputAction.done, onSubmitted: (v) => Navigator.pop(ctx, v.trim()),
              decoration: const InputDecoration(hintText: 'vd: Nhà, Trường, Nhà bà ngoại')),
          actions: [TextButton(onPressed: () => Navigator.pop(ctx), child: const Text('Thôi', style: TextStyle(fontSize: 17))),
            FilledButton(style: kCompact, onPressed: () => Navigator.pop(ctx, t.text.trim()), child: Text('Lưu vào ô $n', style: const TextStyle(fontSize: 17)))]));
  }

  Future<void> _menu(int i) async {
    final d = _slots[i]!;
    final a = await showModalBottomSheet<int>(context: context, builder: (ctx) => SafeArea(child: Column(mainAxisSize: MainAxisSize.min, children: [
          ListTile(title: Text('Ô ${i + 1}: ${d.name}', style: _bigBold)),
          ListTile(leading: const Icon(Icons.edit_outlined), title: const Text('Đổi tên', style: _big), onTap: () => Navigator.pop(ctx, 1)),
          ListTile(leading: const Icon(Icons.edit_location_alt_outlined), title: const Text('Đổi sang nơi khác', style: _big), onTap: () => Navigator.pop(ctx, 2)),
          ListTile(leading: const Icon(Icons.delete_outline, color: C.sos), title: const Text('Xóa điểm này', style: TextStyle(fontSize: 17, color: C.sos)), onTap: () => Navigator.pop(ctx, 3)),
        ])));
    if (a == 1) {
      final n = await _askName(i + 1, d.name);
      if (n != null && n.isNotEmpty) { _slots[i] = SavedDest(n, d.lat, d.lon); await widget.c.settings.save(); }
    } else if (a == 2) {
      await _add(i);
    } else if (a == 3) {
      final ok = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
            icon: const Icon(Icons.delete_outline, color: C.sos, size: 40),
            title: Text('Xóa ô ${i + 1}\n"${d.name}"?', style: _bigBold, textAlign: TextAlign.center),
            content: const Text('Lần chép vào thẻ tới, điểm này cũng được xóa khỏi màn hình xe.', style: _big),
            actions: [TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Thôi', style: TextStyle(fontSize: 17))),
              FilledButton(style: FilledButton.styleFrom(backgroundColor: C.sos), onPressed: () => Navigator.pop(ctx, true), child: const Text('Xóa', style: TextStyle(fontSize: 17)))]));
      if (ok == true) { _slots[i] = null; await widget.c.settings.save(); }
    }
    if (mounted) setState(() {});
  }

  Future<void> _copy() async {
    var sd = _sd;
    if (widget.c.settings.demo) {
      setState(() => _busy = true);
      await Navigator.push<String>(context, MaterialPageRoute(builder: (_) => CopyDestScreen(c: widget.c, sd: sd!, demo: true)));
      if (!mounted) return;
      setState(() => _busy = false);
      await _reload();
      return;
    }
    if (sd == null || !sd.ok) { sd = await ensureCard(context); if (sd == null || !mounted) return; }
    if (!sd.maps.any((m) => m.complete && m.man != null)) { _snack('Thẻ chưa có bản đồ. Vào tab Bản đồ để chép bản đồ trước.'); return; }
    setState(() => _busy = true);
    await Native.keepScreenOn(true);
    final r = await Navigator.push<String>(context, MaterialPageRoute(builder: (_) => CopyDestScreen(c: widget.c, sd: sd!)));
    await Native.keepScreenOn(false);
    if (!mounted) return;
    setState(() => _busy = false);
    await _reload();
    if (r != null && r.isNotEmpty) _snack(r);
  }

  void _snack(String s) { if (mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(s, style: const TextStyle(fontSize: 16)))); }

  Widget _chip(SlotState s) {
    final (txt, col) = switch (s) {
      SlotState.onCard => ('Đã có trên thẻ', C.ok),
      SlotState.pending => ('Mới, chưa chép', C.warn),
      SlotState.toDelete => ('Sẽ xóa khỏi thẻ', C.sos),
      SlotState.outside => ('Ngoài bản đồ trên thẻ', C.sos),
      SlotState.unknown => ('Cắm thẻ để kiểm tra', C.sub),
      SlotState.empty => ('Trống', C.sub),
    };
    return Text(txt, style: TextStyle(fontSize: 14, color: col, fontWeight: FontWeight.w600));
  }

  String _dist(SavedDest d) {
    final c = widget.c;
    final lat = c.bike?.valid == true ? c.bike!.lat : c.lastPos?.latitude, lon = c.bike?.valid == true ? c.bike!.lon : c.lastPos?.longitude;
    if (lat == null || lon == null) return '';
    return ' · cách ${fmtDist(Geolocator.distanceBetween(lat, lon, d.lat, d.lon).round())}';
  }

  @override
  Widget build(BuildContext context) {
    final c = widget.c, t = Theme.of(context).textTheme, ns = c.navStat;
    final navigating = ns != null && (ns.state == NavState.onRoute || ns.state == NavState.rerouting || ns.state == NavState.noGps);
    final cardOk = _sd?.ok == true;
    return ListView(padding: const EdgeInsets.fromLTRB(16, 12, 16, 24), children: [
      Text('Điểm đến trên thẻ', style: t.headlineSmall),
      const SizedBox(height: 4),
      const Text('Lưu tối đa 10 nơi hay đi. Trên xe: bấm ĐIỂM, chọn số 1–10 rồi xác nhận tên.', style: TextStyle(fontSize: 15)),
      const SizedBox(height: 10),
      if (navigating) Card(color: const Color(0xFFE8F5E9), child: ListTile(
          leading: const Icon(Icons.navigation, color: C.ok),
          title: const Text('Màn hình đang dẫn đường', style: TextStyle(color: C.ink, fontWeight: FontWeight.w600)),
          subtitle: Text('${fmtDist(ns.remainM)} · còn ${ns.etaMin} phút'))),
      Card(color: cardOk ? const Color(0xFFE8F5E9) : const Color(0xFFFFF4E5), child: ListTile(
          leading: Icon(cardOk ? Icons.sd_card : Icons.sd_card_alert_outlined, color: cardOk ? C.ok : C.warn),
          title: Text(cardOk ? 'Đã cắm thẻ: ${_sd!.name}' : 'Chưa cắm thẻ nhớ của màn hình', style: const TextStyle(color: C.ink, fontWeight: FontWeight.w600)),
          subtitle: Text(cardOk ? 'Bản đồ: ${_sd!.maps.where((m) => m.complete).map((m) => m.name).join(', ')}' : 'Rút thẻ ở cạnh màn hình xe, cắm vào điện thoại để chép điểm đến'))),
      const SizedBox(height: 6),
      for (var i = 0; i < 10; i++) _row(i),
      const SizedBox(height: 12),
      FilledButton.icon(
          style: FilledButton.styleFrom(minimumSize: const Size.fromHeight(60), textStyle: const TextStyle(fontSize: 18, fontWeight: FontWeight.w700),
              shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16))),
          onPressed: _busy || (cardOk && !_dirty) ? null : _copy,
          icon: const Icon(Icons.sd_card_outlined, size: 26),
          label: Text(!cardOk ? 'Chép vào thẻ (cắm thẻ trước)' : _dirty ? 'Chép vào thẻ' : 'Thẻ đã có đủ điểm đến')),
      if (cardOk && !_dirty) const Padding(padding: EdgeInsets.only(top: 8),
          child: Text('Xong rồi: rút thẻ ra, cắm lại vào màn hình xe.', textAlign: TextAlign.center, style: TextStyle(color: C.ok, fontSize: 15))),
    ]);
  }

  Widget _row(int i) {
    final d = _slots[i], s = _state(i);
    return Card(child: ListTile(
      contentPadding: const EdgeInsets.fromLTRB(12, 4, 8, 4),
      leading: CircleAvatar(radius: 22, backgroundColor: d == null ? const Color(0xFFEFF2F6) : C.brand, foregroundColor: d == null ? C.sub : Colors.white,
          child: Text('${i + 1}', style: const TextStyle(fontSize: 19, fontWeight: FontWeight.w800))),
      title: Text(d?.name ?? (s == SlotState.toDelete ? '(đã xóa trong app)' : 'Ô trống'),
          style: TextStyle(fontSize: 17, color: d == null ? C.sub : C.ink, fontWeight: d == null ? FontWeight.w400 : FontWeight.w600), maxLines: 2, overflow: TextOverflow.ellipsis),
      subtitle: Row(children: [_chip(s), if (d != null) Flexible(child: Text(_dist(d), style: const TextStyle(fontSize: 14), overflow: TextOverflow.ellipsis))]),
      trailing: d == null
          ? FilledButton.tonal(style: kCompact, onPressed: _busy ? null : () => _add(i), child: const Text('Thêm'))
          : IconButton(icon: const Icon(Icons.more_vert), onPressed: _busy ? null : () => _menu(i)),
      onTap: _busy ? null : () => d == null ? _add(i) : _menu(i),
    ));
  }
}

// =================================================================== tìm nơi để lưu vào ô
class PickPlaceScreen extends StatefulWidget {
  final AppController c; final int slot;
  const PickPlaceScreen({super.key, required this.c, required this.slot});
  @override State<PickPlaceScreen> createState() => _PickState();
}

class _PickState extends State<PickPlaceScreen> {
  final _q = TextEditingController();
  List<Place> _res = [];
  bool _online = false;
  Timer? _deb;

  ({double? lat, double? lon}) get _here {
    final c = widget.c;
    return c.bike?.valid == true ? (lat: c.bike!.lat, lon: c.bike!.lon) : (lat: c.lastPos?.latitude, lon: c.lastPos?.longitude);
  }

  void _onType(String s) {
    _deb?.cancel();
    _deb = Timer(const Duration(milliseconds: 300), () async {
      final c = widget.c, h = _here;
      final local = c.settings.demo && c.maps.local.isEmpty ? c.demoSearch(s) : await c.maps.search(s, lat: h.lat, lon: h.lon);
      if (mounted) setState(() => _res = local);
      // LUÔN tìm thêm trên mạng (nếu có mạng): kết quả mạng lên trước, bỏ trùng với kết quả trong bản đồ (cùng tên, cách < 150 m)
      if (s.trim().length >= 3 && !c.settings.demo) {
        await Future.delayed(const Duration(milliseconds: 400));
        if (_q.text != s) return;
        if (mounted) setState(() => _online = true);
        try {
          final g = await c.maps.searchOnline(s, lat: h.lat, lon: h.lon);
          final on = g.map((e) => Place(e.detail.isEmpty ? e.name : '${e.name}, ${e.detail}', e.lat, e.lon, 1)).toList();
          bool dup(Place a, Place b) => (a.lat - b.lat).abs() < 0.0014 && (a.lon - b.lon).abs() < 0.0014 &&
              a.name.toLowerCase().split(',').first == b.name.toLowerCase().split(',').first;
          final merged = [...on, ...local.where((l) => !on.any((o) => dup(o, l)))];
          if (mounted && _q.text == s) setState(() => _res = merged);
        } catch (_) {}
        if (mounted) setState(() => _online = false);
      }
    });
  }

  String _sub(Place p) {
    final h = _here;
    if (h.lat == null || h.lon == null) return p.kindText;
    return '${p.kindText} · cách ${fmtDist(Geolocator.distanceBetween(h.lat!, h.lon!, p.lat, p.lon).round())}';
  }

  @override
  Widget build(BuildContext context) => Scaffold(
        appBar: AppBar(title: Text('Chọn nơi cho ô ${widget.slot}')),
        body: ListView(padding: const EdgeInsets.fromLTRB(16, 8, 16, 24), children: [
          TextField(controller: _q, onChanged: _onType, autofocus: true, textInputAction: TextInputAction.search, style: const TextStyle(fontSize: 18),
              decoration: const InputDecoration(prefixIcon: Icon(Icons.search), hintText: 'Tên địa điểm, số nhà + tên đường…')),
          const SizedBox(height: 8),
          if (_online) const LinearProgressIndicator(),
          if (_q.text.trim().isEmpty) const Padding(padding: EdgeInsets.all(16),
              child: Text('Gõ tên nơi cần đến, vd "công viên gia định", "chợ bến thành", "123 lê lợi". Có mạng thì tìm thêm trên mạng.', textAlign: TextAlign.center, style: _big)),
          if (_q.text.trim().isNotEmpty && _res.isEmpty && !_online) const Padding(padding: EdgeInsets.all(16),
              child: Text('Không thấy kết quả. Thử gõ ngắn hơn, không cần dấu (vd "ben thanh").', textAlign: TextAlign.center)),
          ..._res.map((p) => Card(child: ListTile(
                leading: Icon(p.kind == 1 ? Icons.place_outlined : p.kind == 2 ? Icons.home_outlined : Icons.add_road, color: C.brand),
                title: Text(p.name, style: const TextStyle(color: C.ink, fontSize: 16)),
                subtitle: Text(_sub(p)),
                trailing: FilledButton(style: kCompact, onPressed: () => Navigator.pop(context, p), child: const Text('Chọn')),
                onTap: () => Navigator.pop(context, p),
              ))),
        ]),
      );
}

// =================================================================== chép vào thẻ
class CopyDestScreen extends StatefulWidget {
  final AppController c; final SdCardInfo sd; final bool demo;
  const CopyDestScreen({super.key, required this.c, required this.sd, this.demo = false});
  @override State<CopyDestScreen> createState() => _CopyState();
}

class _CopyState extends State<CopyDestScreen> {
  String _step = 'Đang chuẩn bị…';
  double? _p;
  String? _err;
  final List<String> _notes = [];
  bool _done = false;

  @override
  void initState() { super.initState(); widget.demo ? _runDemo() : _run(); }

  /// Trình diễn: chạy y như thật (đọc bản đồ, tính bảng, ghi thẻ) nhưng chỉ giả lập thời gian
  Future<void> _runDemo() async {
    final slots = widget.c.settings.slots, card = _DestState.demoCard;
    bool same(int n) { final a = slots[n - 1], b = card[n]; return a != null && b != null && a.name == b.name && a.lat == b.lat && a.lon == b.lon; }
    final build = [for (var n = 1; n <= 10; n++) if (slots[n - 1] != null && !same(n)) n];
    Future<void> anim(String s, int ms) async { for (var k = 0; k <= 20; k++) { _set(s, k / 20); await Future.delayed(Duration(milliseconds: ms ~/ 20)); } }
    if (build.isNotEmpty) await anim('Đang đọc bản đồ TP. Hồ Chí Minh từ thẻ…', 2500);
    for (var k = 0; k < build.length; k++) {
      final n = build[k];
      _set('Đang tính bảng chỉ đường ${k + 1}/${build.length}\nÔ $n: ${slots[n - 1]!.name}', k / build.length);
      await Future.delayed(const Duration(milliseconds: 1500));
    }
    await anim('Đang ghi vào thẻ (TP. Hồ Chí Minh)…', 1800);
    card.clear();
    for (var n = 1; n <= 10; n++) { if (slots[n - 1] != null) card[n] = slots[n - 1]!; }
    if (mounted) setState(() { _done = true; _step = 'Xong! Đã ghi ${build.length} bảng chỉ đường mới${card.length > build.length ? ', giữ ${card.length - build.length} điểm cũ' : ''}.'; _p = 1; });
  }

  void _set(String s, [double? p]) { if (mounted) setState(() { _step = s; _p = p; }); }

  Future<void> _run() async {
    try {
      if (!RouterNative.available) throw 'Bản app này thiếu bộ tính đường. Cài lại app bản mới.';
      final tmp = (await getTemporaryDirectory()).path;
      final slots = widget.c.settings.slots;
      var wrote = 0, kept = 0;
      for (final m in widget.sd.maps) {
        final man = m.man;
        if (!m.complete || man == null) continue;
        final r = await Native.sdDestList(m.dir);
        if (!r.ok) throw r.err;
        final card = _parseCard(m, r.list, r.tbl);
        final want = <int>[for (var i = 0; i < 10; i++) if (slots[i] != null && man.contains(slots[i]!.lat, slots[i]!.lon)) i + 1];
        final build = want.where((n) => !card.has(n, slots[n - 1]!)).toList();
        final same = build.isEmpty && card.lines.keys.toSet().containsAll(want) && want.toSet().containsAll(card.lines.keys);
        if (same) { kept += want.length; continue; }

        final files = <String, String>{};
        final ok = <int>[...want.where((n) => !build.contains(n))];
        if (build.isNotEmpty) {
          final dir = await _mapDir(m, man, tmp);
          for (var k = 0; k < build.length; k++) {
            final n = build[k], d = slots[n - 1]!;
            _set('Đang tính bảng chỉ đường ${k + 1}/${build.length}\nÔ $n: ${d.name}', k / build.length);
            final out = '$tmp/tbl_${m.dir}_${_tblName(n)}';
            final t = await RouterNative.table(dir, d.lat, d.lon, out);
            if (t.code == 0) { files[_tblName(n)] = out; ok.add(n); }
            else if (t.code == 1) { _notes.add('Ô $n "${d.name}": không gần đường xe máy đi được - chọn lại điểm gần đường hơn'); }
            else { throw 'Không tính được bảng cho ô $n (mã ${t.code})'; }
          }
        }
        ok.sort();
        final list = StringBuffer('#map\t${man.routeCrc}\n');
        for (final n in ok) {
          final d = slots[n - 1]!;
          list.write('$n\t${d.latE7}\t${d.lonE7}\t${cardName(d.name)}\n');
        }
        _set('Đang ghi vào thẻ (${m.name})…', 0);
        final e = await Native.sdDestWrite(m.dir, ok.isEmpty ? '' : list.toString(), files, (ph, done, total) => _set('Đang ghi vào thẻ (${m.name})…', total > 0 ? done / total : null));
        for (final f in files.values) { try { File(f).deleteSync(); } catch (_) {} }
        if (e.isNotEmpty) throw e;
        wrote += files.length; kept += ok.length - files.length;
      }
      for (var i = 0; i < 10; i++) {
        final d = slots[i];
        if (d != null && !widget.sd.maps.any((m) => m.complete && m.man?.contains(d.lat, d.lon) == true)) _notes.add('Ô ${i + 1} "${d.name}": ngoài các bản đồ trên thẻ - thêm bản đồ vùng đó trước');
      }
      if (mounted) setState(() { _done = true; _step = 'Xong! Đã ghi $wrote bảng chỉ đường mới${kept > 0 ? ', giữ $kept điểm cũ' : ''}.'; _p = 1; });
    } catch (e) {
      if (mounted) setState(() { _err = e.toString(); });
    }
  }

  /// Thư mục bản đồ để tính bảng: bản đầy đủ trong máy nếu đúng bản trên thẻ, không thì chép từ thẻ về (giữ lại cho lần sau)
  Future<String> _mapDir(SdMap m, Manifest man, String tmp) async {
    final maps = widget.c.maps, loc = maps.local[man.id];
    if (maps.isFull(man.id) && loc != null && loc.routeCrc == man.routeCrc) return maps.dirOf(man.id);
    final dir = '$tmp/tblmap/${m.dir}', mark = File('$dir/route_crc.txt');
    if (await mark.exists() && (await mark.readAsString()).trim() == '${man.routeCrc}') return dir;
    _set('Đang đọc bản đồ ${man.name} từ thẻ…', 0);
    final e = await Native.sdCopyMapOut(m.dir, dir, (ph, done, total) => _set('Đang đọc bản đồ ${man.name} từ thẻ…', total > 0 ? done / total : null));
    if (e.isNotEmpty) throw e;
    await mark.writeAsString('${man.routeCrc}');
    return dir;
  }

  @override
  Widget build(BuildContext context) => PopScope(
        canPop: _done || _err != null,
        child: Scaffold(
          appBar: AppBar(title: const Text('Chép điểm đến vào thẻ'), automaticallyImplyLeading: _done || _err != null),
          body: Padding(padding: const EdgeInsets.all(20), child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
            Icon(_err != null ? Icons.error_outline : _done ? Icons.task_alt : Icons.sd_card_outlined, size: 64, color: _err != null ? C.sos : _done ? C.ok : C.brand),
            const SizedBox(height: 16),
            Text(_err != null ? 'Chưa chép xong' : _step, style: _bigBold, textAlign: TextAlign.center),
            const SizedBox(height: 16),
            if (_err == null && !_done) LinearProgressIndicator(value: _p, minHeight: 10, borderRadius: BorderRadius.circular(5)),
            if (_err == null && !_done) const Padding(padding: EdgeInsets.only(top: 12),
                child: Text('Đừng rút thẻ. Mỗi điểm mất vài giây.', textAlign: TextAlign.center, style: _big)),
            if (_err != null) Text(_err!, style: _big, textAlign: TextAlign.center),
            for (final n in _notes) Padding(padding: const EdgeInsets.only(top: 8), child: Text('• $n', style: const TextStyle(fontSize: 15, color: C.warn))),
            if (_done) const Padding(padding: EdgeInsets.only(top: 12),
                child: Text('Rút thẻ ra, cắm lại vào khe ở cạnh màn hình xe. Trên xe bấm ĐIỂM để chọn số.', style: _big, textAlign: TextAlign.center)),
            const Spacer(),
            if (_done || _err != null) FilledButton(style: FilledButton.styleFrom(minimumSize: const Size.fromHeight(56)),
                onPressed: () => Navigator.pop(context, _err == null ? 'Đã chép điểm đến vào thẻ' : null),
                child: const Text('Xong', style: TextStyle(fontSize: 18))),
          ])),
        ),
      );
}
