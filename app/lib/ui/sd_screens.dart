// Tab "Bản đồ" v6.1: bản đồ nằm trên THẺ NHỚ của màn hình xe.
// Muốn thêm / xóa bản đồ: rút thẻ ở màn hình -> cắm vào điện thoại -> app tải bản đồ từ mạng và chép thẳng vào thẻ.
// Điện thoại không giữ bản đồ đầy đủ (chỉ giữ search.bin vài MB để tìm địa điểm offline) -> app nhẹ.
// Thiết kế cho người lớn tuổi: chữ to, mỗi màn hình 1 việc chính, nút to, nói bằng lời thường, có hình từng bước.
import 'dart:async';
import 'dart:io';
import 'package:flutter/material.dart';
import '../core/maps.dart';
import '../services/controller.dart';
import '../services/native.dart';
import 'theme.dart';

const _big = TextStyle(fontSize: 18, height: 1.35, color: C.ink);
const _bigBold = TextStyle(fontSize: 19, height: 1.3, color: C.ink, fontWeight: FontWeight.w700);
const _small = TextStyle(fontSize: 15, height: 1.35, color: C.sub);
final ButtonStyle _hugeBtn = FilledButton.styleFrom(minimumSize: const Size.fromHeight(62),
    textStyle: const TextStyle(fontSize: 18, fontWeight: FontWeight.w700), shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)));
final ButtonStyle _bigOutline = OutlinedButton.styleFrom(minimumSize: const Size.fromHeight(56),
    textStyle: const TextStyle(fontSize: 17, fontWeight: FontWeight.w600), shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)));

String _mb(int b) => b >= 1e9 ? '${(b / 1e9).toStringAsFixed(1).replaceAll('.', ',')} GB' : '${(b / 1e6).round()} MB';
String _date(String d) => d.length == 10 ? '${d.substring(8)}/${d.substring(5, 7)}/${d.substring(0, 4)}' : d;

/// Hàng "bước": vòng số to + biểu tượng + chữ
class _Step extends StatelessWidget {
  final int n; final IconData icon; final String text; final bool done;
  const _Step(this.n, this.icon, this.text, {this.done = false});
  @override
  Widget build(BuildContext context) => Padding(padding: const EdgeInsets.symmetric(vertical: 8), child: Row(children: [
        CircleAvatar(radius: 22, backgroundColor: done ? C.ok : C.brand,
            child: done ? const Icon(Icons.check, color: Colors.white) : Text('$n', style: const TextStyle(color: Colors.white, fontSize: 19, fontWeight: FontWeight.w800))),
        const SizedBox(width: 14),
        Icon(icon, size: 30, color: done ? C.ok : C.brand),
        const SizedBox(width: 12),
        Expanded(child: Text(text, style: _big)),
      ]));
}

/// Hỏi thẻ nhớ: đã nhớ thẻ -> kiểm luôn; chưa -> giải thích rồi mở hộp chọn của Android. Trả null nếu chưa có thẻ.
Future<SdCardInfo?> ensureCard(BuildContext context, {bool forcePick = false}) async {
  if (!forcePick) { final s = await Native.sdStatus(); if (s.ok) return s; }
  if (!context.mounted) return null;
  final go = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
        title: const Text('Chọn thẻ nhớ', style: _bigBold),
        content: const Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text('Điện thoại sẽ mở màn hình chọn thư mục. Bạn chỉ cần:', style: _big),
          SizedBox(height: 10),
          _Step(1, Icons.folder_open, 'Màn hình chọn mở sẵn thư mục "maps" (thư mục bản đồ) trong thẻ nhớ'),
          _Step(2, Icons.check_box_outlined, 'Bấm nút "SỬ DỤNG THƯ MỤC NÀY" ở dưới cùng'),
          _Step(3, Icons.verified_user_outlined, 'Bấm "CHO PHÉP"'),
          SizedBox(height: 6),
          Text('Nếu không thấy thư mục "maps": bấm vào tên thẻ nhớ, rồi bấm vào thư mục "maps".', style: _small),
        ]),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Thôi', style: TextStyle(fontSize: 17))),
          FilledButton(style: kCompact, onPressed: () => Navigator.pop(ctx, true), child: const Text('Mở', style: TextStyle(fontSize: 17))),
        ]));
  if (go != true) return null;
  var s = await Native.sdPick();
  if (!context.mounted) return null;
  if (s.ok) return s;
  if (s.err == 'cancel') return null;
  final msg = switch (s.err) {
    'primary' => 'Bạn vừa chọn BỘ NHỚ ĐIỆN THOẠI, không phải thẻ nhớ.\n\nỞ màn hình chọn, bấm nút ☰ (góc trên bên trái), bấm vào tên thẻ nhớ, rồi bấm vào thư mục "maps".',
    'notmaps' => 'Bạn vừa chọn nhầm thư mục.\n\nỞ màn hình chọn, bấm vào thư mục "maps" trong thẻ nhớ, rồi bấm "SỬ DỤNG THƯ MỤC NÀY".',
    'nopicker' => 'Điện thoại này không mở được màn hình chọn thẻ nhớ.',
    'absent' => 'Chưa đọc được thẻ. Rút thẻ ra cắm lại cho chặt rồi thử lại.',
    _ => 'Chưa dùng được thẻ nhớ: ${s.err}',
  };
  final again = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
        title: const Text('Chưa đúng thẻ nhớ', style: _bigBold), content: Text(msg, style: _big),
        actions: [TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Thôi', style: TextStyle(fontSize: 17))),
          FilledButton(style: kCompact, onPressed: () => Navigator.pop(ctx, true), child: const Text('Chọn lại', style: TextStyle(fontSize: 17)))]));
  if (again == true && context.mounted) return ensureCard(context, forcePick: true);
  return null;
}

// =================================================================== TAB BẢN ĐỒ
class MapsScreen extends StatefulWidget {
  final AppController c;
  const MapsScreen({super.key, required this.c});
  @override State<MapsScreen> createState() => _MapsState();
}

class _MapsState extends State<MapsScreen> with WidgetsBindingObserver {
  SdCardInfo? _sd;
  bool _busy = false;
  Timer? _poll;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _reload();
    _poll = Timer.periodic(const Duration(seconds: 4), (_) { if (!_busy) _reload(); });   // tự thấy khi cắm / rút thẻ
  }
  @override
  void dispose() { _poll?.cancel(); WidgetsBinding.instance.removeObserver(this); super.dispose(); }
  @override
  void didChangeAppLifecycleState(AppLifecycleState s) { if (s == AppLifecycleState.resumed) _reload(); }

  Future<void> _reload() async {
    final s = await Native.sdStatus();
    if (mounted) setState(() => _sd = s);
  }

  Future<void> _connect() async {
    setState(() => _busy = true);
    final s = await ensureCard(context);
    if (mounted) setState(() { _busy = false; if (s != null) _sd = s; });
  }

  Future<void> _delete(SdMap m) async {
    final ok = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
          icon: const Icon(Icons.delete_outline, color: C.sos, size: 40),
          title: Text('Xóa bản đồ\n"${m.name}"?', style: _bigBold, textAlign: TextAlign.center),
          content: Text('Thẻ nhớ sẽ trống thêm ${_mb(m.bytes)}. Cần lại thì thêm lại lúc nào cũng được (cần mạng).', style: _big),
          actions: [TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Thôi', style: TextStyle(fontSize: 17))),
            FilledButton(style: FilledButton.styleFrom(backgroundColor: C.sos, minimumSize: const Size(96, 48)),
                onPressed: () => Navigator.pop(ctx, true), child: const Text('Xóa', style: TextStyle(fontSize: 17)))]));
    if (ok != true) return;
    setState(() => _busy = true);
    final s = await Native.sdRemove(m.dir);
    await widget.c.maps.deleteLocal(m.id);
    if (!mounted) return;
    setState(() { _busy = false; _sd = s.ok ? s : _sd; });
    _snack(s.ok ? 'Đã xóa "${m.name}" khỏi thẻ' : 'Chưa xóa được: ${s.err}');
  }

  Future<void> _add() async {
    await Navigator.push(context, MaterialPageRoute(builder: (_) => AddMapScreen(c: widget.c)));
    _reload();
  }

  void _finish() {
    showDialog(context: context, builder: (ctx) => AlertDialog(
          icon: const Icon(Icons.task_alt, color: C.ok, size: 48),
          title: const Text('Xong rồi!', style: _bigBold, textAlign: TextAlign.center),
          content: const Column(mainAxisSize: MainAxisSize.min, children: [
            _Step(1, Icons.sd_card_outlined, 'Rút thẻ nhớ ra khỏi điện thoại'),
            _Step(2, Icons.screen_share_outlined, 'Cắm thẻ lại vào khe ở cạnh màn hình xe'),
            _Step(3, Icons.power_settings_new, 'Bật màn hình xe. Đi tới khu vực nào, màn hình tự dùng bản đồ khu vực đó'),
          ]),
          actions: [FilledButton(style: kCompact, onPressed: () => Navigator.pop(ctx), child: const Text('Đã hiểu', style: TextStyle(fontSize: 17)))]));
  }

  void _snack(String s) { if (mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(s, style: const TextStyle(fontSize: 16)))); }

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme, sd = _sd;
    return ListView(padding: const EdgeInsets.fromLTRB(16, 12, 16, 28), children: [
      Text('Bản đồ trên thẻ nhớ', style: t.headlineSmall?.copyWith(fontSize: 26)),
      const SizedBox(height: 6),
      const Text('Bản đồ nằm trong thẻ nhớ của màn hình xe. Muốn thêm hay xóa bản đồ thì cắm thẻ vào điện thoại.', style: _small),
      const SizedBox(height: 14),
      if (sd == null) const Center(child: Padding(padding: EdgeInsets.all(32), child: CircularProgressIndicator()))
      else if (!sd.ok) ..._noCard(sd)
      else ..._card(sd),
      const SizedBox(height: 16),
      const Text('Dữ liệu bản đồ © OpenStreetMap contributors (ODbL).', style: TextStyle(color: C.sub, fontSize: 12)),
    ]);
  }

  /// Bản đồ đang có trên thẻ của màn hình xe (màn hình báo qua Bluetooth) - xem được mà không cần rút thẻ
  Widget _onScreen() {
    final c = widget.c, ids = c.settings.screenMaps, at = c.settings.screenMapsAt;
    final cat = {for (final r in c.maps.catalog) r.id: r};
    final act = c.mapStat?.active;
    String two(int v) => v.toString().padLeft(2, '0');
    return Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      Row(children: [const Icon(Icons.two_wheeler, color: C.brand, size: 28), const SizedBox(width: 10),
        Expanded(child: Text('Trên màn hình xe đang có (${ids.length})', style: _bigBold))]),
      if (at != null) Text(c.link == LinkState.connected ? 'Màn hình đang kết nối' : 'Cập nhật lúc ${two(at.hour)}:${two(at.minute)} ${two(at.day)}/${two(at.month)}', style: _small),
      const SizedBox(height: 6),
      if (at == null) const Text('Chưa biết. Kết nối điện thoại với xe (tab Thiết bị) là app tự biết thẻ có bản đồ gì.', style: _big)
      else if (ids.isEmpty) const Text('Thẻ của màn hình chưa có bản đồ nào.', style: _big),
      for (var i = 0; i < ids.length; i++) Padding(padding: const EdgeInsets.symmetric(vertical: 4), child: Row(children: [
        Icon(i == act && c.link == LinkState.connected ? Icons.check_circle : Icons.map_outlined, color: i == act && c.link == LinkState.connected ? C.ok : C.sub),
        const SizedBox(width: 10),
        Expanded(child: Text(cat[ids[i]]?.name ?? regionDisplayName(ids[i]), style: _big)),
      ])),
    ])));
  }

  List<Widget> _noCard(SdCardInfo sd) => [
        _onScreen(),
        const SizedBox(height: 12),
        Card(child: Padding(padding: const EdgeInsets.fromLTRB(16, 14, 16, 16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          const Text('Thêm hoặc xóa bản đồ trong 3 bước', style: _bigBold),
          const SizedBox(height: 6),
          const _Step(1, Icons.power_settings_new, 'Tắt màn hình xe, rút thẻ nhớ ở cạnh màn hình'),
          const _Step(2, Icons.sd_card_outlined, 'Cắm thẻ vào điện thoại: vào khe thẻ nhớ, hoặc qua đầu đọc thẻ cắm ở cổng sạc'),
          const _Step(3, Icons.touch_app_outlined, 'Bấm nút xanh bên dưới'),
          const SizedBox(height: 12),
          FilledButton.icon(style: _hugeBtn, onPressed: _busy ? null : _connect,
              icon: const Icon(Icons.sd_card, size: 26), label: const Text('Tôi đã cắm thẻ vào điện thoại')),
          if (sd.err == 'absent') const Padding(padding: EdgeInsets.only(top: 10),
              child: Text('Chưa thấy thẻ nhớ. Kiểm tra thẻ đã cắm chặt chưa, rồi bấm lại nút trên.', style: TextStyle(fontSize: 16, color: C.warn))),
        ]))),
        const SizedBox(height: 12),
        const Card(child: Padding(padding: EdgeInsets.all(16), child: Row(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Icon(Icons.lightbulb_outline, color: C.warn, size: 28), SizedBox(width: 12),
          Expanded(child: Text('Điện thoại không có khe thẻ nhớ? Dùng đầu đọc thẻ microSD loại cắm cổng sạc (USB-C hoặc micro-USB, gọi là "OTG"), bán ở tiệm điện thoại.', style: _small)),
        ]))),
      ];

  List<Widget> _card(SdCardInfo sd) {
    final cat = {for (final r in widget.c.maps.catalog) r.id: r};
    final used = sd.cap > 0 && sd.free >= 0 ? (sd.cap - sd.free) / sd.cap : null;
    return [
      Card(color: const Color(0xFFE8F5E9), child: Padding(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [const Icon(Icons.sd_card, color: C.ok, size: 32), const SizedBox(width: 12),
          Expanded(child: Text(sd.name.isEmpty || sd.name == 'Thẻ nhớ' ? 'Đã nhận thẻ nhớ' : 'Đã nhận thẻ nhớ\n${sd.name}', style: _bigBold))]),
        if (sd.free >= 0) ...[
          const SizedBox(height: 10),
          if (used != null) ClipRRect(borderRadius: BorderRadius.circular(6), child: LinearProgressIndicator(value: used, minHeight: 10, color: C.ok, backgroundColor: Colors.white)),
          const SizedBox(height: 6),
          Text('Còn trống ${_mb(sd.free)}${sd.cap > 0 ? ' / ${_mb(sd.cap)}' : ''}', style: _big),
        ],
      ]))),
      const SizedBox(height: 16),
      Text('Bản đồ trên thẻ (${sd.maps.length})', style: _bigBold),
      const SizedBox(height: 8),
      if (sd.maps.isEmpty) const Card(child: Padding(padding: EdgeInsets.all(16), child: Text('Thẻ chưa có bản đồ nào. Bấm "Thêm bản đồ" bên dưới.', style: _big))),
      ...sd.maps.map((m) {
        final r = cat[m.id], newer = r != null && m.man != null && r.osmDate.compareTo(m.man!.osmDate) > 0;
        return Padding(padding: const EdgeInsets.only(bottom: 10), child: Card(child: Padding(padding: const EdgeInsets.all(14), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(crossAxisAlignment: CrossAxisAlignment.start, children: [
            const Icon(Icons.map, color: C.brand, size: 30), const SizedBox(width: 12),
            Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text(m.name, style: _bigBold),
              Text('${_mb(m.bytes)} · dữ liệu ngày ${_date(m.man?.osmDate ?? '')}', style: _small),
              if (sd.active == m.dir) const Padding(padding: EdgeInsets.only(top: 6), child: Chip(
                  avatar: Icon(Icons.check_circle, color: C.ok, size: 18), label: Text('Màn hình đang dùng', style: TextStyle(fontSize: 14)),
                  visualDensity: VisualDensity.compact)),
              if (!m.complete) const Padding(padding: EdgeInsets.only(top: 6), child: Text('Chép chưa xong, màn hình sẽ không dùng được. Nên xóa rồi thêm lại.', style: TextStyle(fontSize: 15, color: C.warn))),
            ])),
          ]),
          const SizedBox(height: 10),
          Row(children: [
            Expanded(child: OutlinedButton.icon(style: _bigOutline.copyWith(foregroundColor: const WidgetStatePropertyAll(C.sos)),
                onPressed: _busy ? null : () => _delete(m), icon: const Icon(Icons.delete_outline), label: const Text('Xóa'))),
            if (newer) ...[const SizedBox(width: 10), Expanded(child: FilledButton.icon(style: _hugeBtn.copyWith(minimumSize: const WidgetStatePropertyAll(Size.fromHeight(56))),
                onPressed: _busy ? null : () async {
                  await Navigator.push(context, MaterialPageRoute(builder: (_) => InstallScreen(c: widget.c, regions: [r])));
                  _reload();
                }, icon: const Icon(Icons.system_update_alt), label: const Text('Cập nhật')))],
          ]),
        ]))));
      }),
      const SizedBox(height: 8),
      FilledButton.icon(style: _hugeBtn, onPressed: _busy ? null : _add, icon: const Icon(Icons.add_circle_outline, size: 26), label: const Text('Thêm bản đồ khu vực khác')),
      const SizedBox(height: 12),
      OutlinedButton.icon(style: _bigOutline, onPressed: _finish, icon: const Icon(Icons.eject), label: const Text('Xong, tôi sẽ rút thẻ ra')),
    ];
  }
}

// =================================================================== THÊM BẢN ĐỒ
class AddMapScreen extends StatefulWidget {
  final AppController c; final String initialQuery;
  const AddMapScreen({super.key, required this.c, this.initialQuery = ''});
  @override State<AddMapScreen> createState() => _AddState();
}

class _AddState extends State<AddMapScreen> {
  late final _q = TextEditingController(text: widget.initialQuery);
  bool _loading = false; String? _err;
  ({bool internet, bool wifi}) _net = (internet: true, wifi: true);
  SdCardInfo? _sd;
  // tìm địa danh bất kỳ trên mạng (chợ, trường, phường...) -> gói chứa nó
  bool _geoBusy = false; List<(GeoPlaceHit, List<Region>)> _geo = [];

  @override
  void initState() {
    super.initState();
    _init();
  }

  Future<void> _init() async {
    final c = widget.c;
    _net = await Native.net();
    _sd = await Native.sdStatus();
    if (mounted) setState(() {});
    if (c.maps.catalog.isEmpty || _net.internet) await _loadCatalog(silent: c.maps.catalog.isNotEmpty);
    if (widget.initialQuery.isNotEmpty) _findPlace();
  }

  Future<void> _loadCatalog({bool silent = false}) async {
    if (!silent) setState(() { _loading = true; _err = null; });
    try { await widget.c.maps.refreshCatalog(widget.c.settings.catalogUrl); _err = null; }
    catch (e) { if (widget.c.maps.catalog.isEmpty) _err = _net.internet ? 'Chưa lấy được danh sách bản đồ. Bấm "Thử lại".' : 'Điện thoại chưa có mạng. Bật Wi-Fi hoặc 4G rồi bấm "Thử lại".'; }
    if (mounted) setState(() => _loading = false);
  }

  Future<void> _findPlace() async {
    final q = _q.text.trim(); if (q.length < 2 || !_net.internet) return;
    FocusScope.of(context).unfocus();
    setState(() => _geoBusy = true);
    final out = <(GeoPlaceHit, List<Region>)>[];
    try {
      for (final g in (await widget.c.maps.geocode(q)).take(4)) {
        out.add((GeoPlaceHit(g.name, g.detail), regionsAt(widget.c.maps.catalog, g.lat, g.lon, hint: g.full).take(2).toList()));
      }
    } catch (_) {}
    if (mounted) setState(() { _geoBusy = false; _geo = out; });
  }

  Future<void> _pick(Region r) async {
    // thẻ nhớ
    var sd = _sd;
    if (sd == null || !sd.ok) { sd = await ensureCard(context); if (sd == null) return; setState(() => _sd = sd); }
    if (!mounted) return;
    _net = await Native.net();
    if (!mounted) return;
    final card = sd;
    final have = sd.maps.any((m) => m.id == r.id && m.complete);
    final enough = sd.free < 0 || sd.free + (sd.maps.where((m) => m.id == r.id).fold<int>(0, (a, m) => a + m.bytes)) > r.totalBytes + 4000000;
    final go = await showModalBottomSheet<bool>(context: context, isScrollControlled: true, showDragHandle: true, builder: (ctx) => SafeArea(child: Padding(
          padding: const EdgeInsets.fromLTRB(20, 0, 20, 20), child: Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
            Text(have ? 'Cập nhật bản đồ\n${r.name}?' : 'Thêm bản đồ\n${r.name}?', style: _bigBold.copyWith(fontSize: 22)),
            const SizedBox(height: 14),
            Row(children: [const Icon(Icons.download, color: C.brand), const SizedBox(width: 10), Expanded(child: Text('Tải qua mạng: ${_mb(r.zipBytes)}', style: _big))]),
            const SizedBox(height: 8),
            Row(children: [const Icon(Icons.sd_card_outlined, color: C.brand), const SizedBox(width: 10),
              Expanded(child: Text('Chiếm trên thẻ: ${_mb(r.totalBytes)}${card.free >= 0 ? ' (thẻ còn trống ${_mb(card.free)})' : ''}', style: _big))]),
            const SizedBox(height: 8),
            Row(children: [const Icon(Icons.timer_outlined, color: C.brand), const SizedBox(width: 10), const Expanded(child: Text('Mất khoảng 1–3 phút', style: _big))]),
            if (!_net.internet) const Padding(padding: EdgeInsets.only(top: 12), child: Text('Điện thoại chưa có mạng. Bật Wi-Fi hoặc 4G trước.', style: TextStyle(fontSize: 17, color: C.sos))),
            if (_net.internet && !_net.wifi) Padding(padding: const EdgeInsets.only(top: 12),
                child: Text('Bạn đang dùng 4G: sẽ tốn khoảng ${_mb(r.zipBytes)} dung lượng mạng.', style: const TextStyle(fontSize: 17, color: C.warn))),
            if (!enough) const Padding(padding: EdgeInsets.only(top: 12), child: Text('Thẻ nhớ không đủ chỗ. Hãy quay lại xóa bớt bản đồ cũ.', style: TextStyle(fontSize: 17, color: C.sos))),
            const SizedBox(height: 18),
            FilledButton.icon(style: _hugeBtn, onPressed: _net.internet && enough ? () => Navigator.pop(ctx, true) : null,
                icon: const Icon(Icons.download_for_offline, size: 26), label: Text(have ? 'Cập nhật vào thẻ' : 'Thêm vào thẻ nhớ')),
            const SizedBox(height: 8),
            OutlinedButton(style: _bigOutline, onPressed: () => Navigator.pop(ctx, false), child: const Text('Thôi')),
          ]))));
    if (go != true || !mounted) return;
    final res = await Navigator.push<bool>(context, MaterialPageRoute(builder: (_) => InstallScreen(c: widget.c, regions: [r])));
    _sd = await Native.sdStatus();
    if (!mounted) return;
    setState(() {});
    if (res == true) Navigator.pop(context);   // "Xong" -> về tab Bản đồ
  }

  /// Cả nước: mọi khu vực còn thiếu (hoặc có bản mới hơn) trên thẻ
  Widget _countryCard(List<Region> cat) {
    final sd = _sd;
    bool onCard(Region r) { final m = sd?.maps.where((m) => m.id == r.id && m.complete).firstOrNull;
      return m != null && !(m.man != null && r.osmDate.compareTo(m.man!.osmDate) > 0); }
    final need = cat.where((r) => !onCard(r)).toList();
    final dl = need.fold<int>(0, (a, r) => a + r.zipBytes), disk = need.fold<int>(0, (a, r) => a + r.totalBytes);
    final all = cat.fold<int>(0, (a, r) => a + r.totalBytes);
    final ok = sd == null || !sd.ok || sd.free < 0 || sd.free > disk + 50000000;
    return Padding(padding: const EdgeInsets.only(bottom: 14), child: Card(color: const Color(0xFFE6F2F1), child: Padding(padding: const EdgeInsets.all(14), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      Row(children: [const Icon(Icons.public, size: 32, color: C.brand), const SizedBox(width: 12),
        Expanded(child: Text('Cả nước (${cat.length} khu vực)', style: _bigBold))]),
      const SizedBox(height: 6),
      if (need.isEmpty) const Text('Thẻ nhớ đã có đủ bản đồ cả nước.', style: _big)
      else Text('Còn thiếu ${need.length} khu vực: tải ${_mb(dl)} · chiếm ${_mb(disk)} trên thẻ (cả nước khoảng ${_mb(all)}).', style: _small),
      if (need.isNotEmpty && !ok) Padding(padding: const EdgeInsets.only(top: 6),
          child: Text('Thẻ nhớ không đủ chỗ (còn trống ${_mb(sd!.free)}). Cần thẻ trống ít nhất ${_mb(disk + 50000000)}, nên dùng thẻ 8 GB trở lên.',
              style: const TextStyle(fontSize: 16, color: C.sos))),
      if (need.isNotEmpty) ...[
        const SizedBox(height: 10),
        FilledButton.icon(style: _hugeBtn.copyWith(minimumSize: const WidgetStatePropertyAll(Size.fromHeight(56))),
            onPressed: ok ? () => _pickAll(need, dl, disk) : null, icon: const Icon(Icons.download_for_offline), label: const Text('Tải bản đồ cả nước')),
      ],
    ]))));
  }

  Future<void> _pickAll(List<Region> need, int dl, int disk) async {
    var sd = _sd;
    if (sd == null || !sd.ok) { sd = await ensureCard(context); if (sd == null) return; setState(() => _sd = sd); }
    if (!mounted) return;
    _net = await Native.net();
    if (!mounted) return;
    final card = sd;
    final enough = card.free < 0 || card.free > disk + 50000000;
    final go = await showModalBottomSheet<bool>(context: context, isScrollControlled: true, showDragHandle: true, builder: (ctx) => SafeArea(child: Padding(
          padding: const EdgeInsets.fromLTRB(20, 0, 20, 20), child: Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
            Text('Tải bản đồ cả nước?\n(${need.length} khu vực)', style: _bigBold.copyWith(fontSize: 22)),
            const SizedBox(height: 14),
            Row(children: [const Icon(Icons.download, color: C.brand), const SizedBox(width: 10), Expanded(child: Text('Tải qua mạng: ${_mb(dl)}', style: _big))]),
            const SizedBox(height: 8),
            Row(children: [const Icon(Icons.sd_card_outlined, color: C.brand), const SizedBox(width: 10),
              Expanded(child: Text('Chiếm trên thẻ: ${_mb(disk)}${card.free >= 0 ? ' (thẻ còn trống ${_mb(card.free)})' : ''}', style: _big))]),
            const SizedBox(height: 8),
            Row(children: [const Icon(Icons.timer_outlined, color: C.brand), const SizedBox(width: 10),
              Expanded(child: Text('Mất khoảng ${(dl / 4e6 / 60).ceil()}–${(dl / 1e6 / 60).ceil()} phút. Nên dùng Wi-Fi và cắm sạc điện thoại.', style: _big))]),
            if (!_net.internet) const Padding(padding: EdgeInsets.only(top: 12), child: Text('Điện thoại chưa có mạng. Bật Wi-Fi trước.', style: TextStyle(fontSize: 17, color: C.sos))),
            if (_net.internet && !_net.wifi) Padding(padding: const EdgeInsets.only(top: 12),
                child: Text('Bạn đang dùng 4G: sẽ tốn khoảng ${_mb(dl)} dung lượng mạng. Nên chuyển sang Wi-Fi.', style: const TextStyle(fontSize: 17, color: C.sos, fontWeight: FontWeight.w600))),
            if (!enough) const Padding(padding: EdgeInsets.only(top: 12), child: Text('Thẻ nhớ không đủ chỗ.', style: TextStyle(fontSize: 17, color: C.sos))),
            const SizedBox(height: 6),
            const Text('Có thể bấm "Dừng" giữa chừng; lần sau bấm lại sẽ làm tiếp phần còn thiếu.', style: _small),
            const SizedBox(height: 18),
            FilledButton.icon(style: _hugeBtn, onPressed: _net.internet && enough ? () => Navigator.pop(ctx, true) : null,
                icon: const Icon(Icons.download_for_offline, size: 26), label: const Text('Bắt đầu tải')),
            const SizedBox(height: 8),
            OutlinedButton(style: _bigOutline, onPressed: () => Navigator.pop(ctx, false), child: const Text('Thôi')),
          ]))));
    if (go != true || !mounted) return;
    final res = await Navigator.push<bool>(context, MaterialPageRoute(builder: (_) => InstallScreen(c: widget.c, regions: need)));
    _sd = await Native.sdStatus();
    if (!mounted) return;
    setState(() {});
    if (res == true) Navigator.pop(context);
  }

  Widget _regionCard(Region r, {String? why}) {
    final on = _sd?.maps.where((m) => m.id == r.id && m.complete).firstOrNull;
    final newer = on != null && on.man != null && r.osmDate.compareTo(on.man!.osmDate) > 0;
    // chưa cắm thẻ vào điện thoại: dựa vào danh sách màn hình xe báo qua Bluetooth
    if (on == null && !(_sd?.ok ?? false) && widget.c.settings.screenMaps.contains(r.id)) {
      return Padding(padding: const EdgeInsets.only(bottom: 10), child: Card(child: Padding(padding: const EdgeInsets.all(14), child: Row(children: [
        const Icon(Icons.check_circle, size: 32, color: C.ok), const SizedBox(width: 12),
        Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text(r.name, style: _bigBold), if (why != null) Text(why, style: const TextStyle(fontSize: 15, color: C.brand, fontWeight: FontWeight.w600)),
          const Text('Đã có trên màn hình xe', style: _small)])),
      ]))));
    }
    return Padding(padding: const EdgeInsets.only(bottom: 10), child: Card(child: InkWell(borderRadius: BorderRadius.circular(16),
        onTap: on != null && !newer ? null : () => _pick(r),
        child: Padding(padding: const EdgeInsets.all(14), child: Row(children: [
          Icon(on != null ? Icons.check_circle : Icons.map_outlined, size: 32, color: on != null ? C.ok : C.brand),
          const SizedBox(width: 12),
          Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
            Text(r.name, style: _bigBold),
            if (why != null) Text(why, style: const TextStyle(fontSize: 15, color: C.brand, fontWeight: FontWeight.w600)),
            Text(on != null && !newer ? 'Đã có trên thẻ nhớ' : 'Tải ${_mb(r.zipBytes)} · chiếm ${_mb(r.totalBytes)} trên thẻ', style: _small),
          ])),
          const SizedBox(width: 8),
          if (on == null || newer) FilledButton(style: kCompact.copyWith(minimumSize: const WidgetStatePropertyAll(Size(88, 48))),
              onPressed: () => _pick(r), child: Text(newer ? 'Cập nhật' : 'Thêm', style: const TextStyle(fontSize: 17))),
        ])))));
  }

  @override
  Widget build(BuildContext context) {
    final c = widget.c, q = _q.text.trim();
    final cat = c.maps.catalog;
    final list = q.length >= 2 ? regionsByName(cat, q) : ([...cat]..sort((a, b) => a.name.compareTo(b.name)));
    // gợi ý: nơi xe / điện thoại đang ở
    final lat = c.bike?.valid == true ? c.bike!.lat : c.lastPos?.latitude, lon = c.bike?.valid == true ? c.bike!.lon : c.lastPos?.longitude;
    final here = (q.isEmpty && lat != null && lon != null) ? regionsAt(cat, lat, lon).take(1).toList() : <Region>[];
    return Scaffold(
      appBar: AppBar(title: const Text('Thêm bản đồ', style: TextStyle(fontSize: 22, fontWeight: FontWeight.w700))),
      body: ListView(padding: const EdgeInsets.fromLTRB(16, 4, 16, 28), children: [
        const Text('Chọn khu vực bạn sắp đi. Bản đồ sẽ được tải qua mạng và chép thẳng vào thẻ nhớ.', style: _small),
        const SizedBox(height: 12),
        TextField(controller: _q, style: const TextStyle(fontSize: 18), textInputAction: TextInputAction.search,
            onChanged: (_) => setState(() => _geo = []), onSubmitted: (_) => _findPlace(),
            decoration: InputDecoration(prefixIcon: const Icon(Icons.search, size: 28), hintText: 'Gõ tên tỉnh, thành phố, hoặc nơi sắp đi',
                hintStyle: const TextStyle(fontSize: 16), contentPadding: const EdgeInsets.symmetric(vertical: 18),
                suffixIcon: q.isEmpty ? null : IconButton(icon: const Icon(Icons.close), onPressed: () { _q.clear(); setState(() => _geo = []); }))),
        const SizedBox(height: 6),
        const Text('Ví dụ: Đà Lạt, Vũng Tàu, Hà Nội, làng đại học', style: TextStyle(fontSize: 14, color: C.sub)),
        const SizedBox(height: 12),
        if (_loading) const Padding(padding: EdgeInsets.all(24), child: Column(children: [CircularProgressIndicator(), SizedBox(height: 12), Text('Đang lấy danh sách bản đồ…', style: _big)])),
        if (_err != null) Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [const Icon(Icons.wifi_off, color: C.warn, size: 28), const SizedBox(width: 10), Expanded(child: Text(_err!, style: _big))]),
          const SizedBox(height: 12),
          FilledButton.icon(style: _hugeBtn, onPressed: () async { _net = await Native.net(); _loadCatalog(); }, icon: const Icon(Icons.refresh), label: const Text('Thử lại')),
        ]))),
        if (q.isEmpty && cat.length > 1 && !_loading) _countryCard(cat),
        if (here.isNotEmpty) ...[const Text('Nơi bạn đang ở', style: _bigBold), const SizedBox(height: 8), ...here.map((r) => _regionCard(r)), const SizedBox(height: 6)],
        if (!_loading && cat.isNotEmpty) Text(q.length >= 2 ? 'Kết quả' : 'Tất cả khu vực (${cat.length})', style: _bigBold),
        const SizedBox(height: 8),
        ...list.map((r) => _regionCard(r)),
        // không khớp tên tỉnh -> tìm như địa danh (cần mạng)
        if (q.length >= 2 && !_loading && cat.isNotEmpty) ...[
          if (list.isEmpty) const Padding(padding: EdgeInsets.only(bottom: 8), child: Text('Không có tỉnh / thành tên như vậy.', style: _big)),
          if (_geo.isEmpty) OutlinedButton.icon(style: _bigOutline, onPressed: _geoBusy || !_net.internet ? null : _findPlace,
              icon: _geoBusy ? const SizedBox(width: 20, height: 20, child: CircularProgressIndicator(strokeWidth: 2)) : const Icon(Icons.travel_explore),
              label: Text(_geoBusy ? 'Đang tìm…' : 'Tìm "$q" như tên một địa điểm')),
          for (final (g, regs) in _geo) ...[
            const SizedBox(height: 10),
            Text(g.name, style: _bigBold), if (g.detail.isNotEmpty) Text(g.detail, style: _small),
            const SizedBox(height: 6),
            if (regs.isEmpty) const Text('Chưa có bản đồ cho nơi này.', style: TextStyle(fontSize: 16, color: C.warn)),
            ...regs.map((r) => _regionCard(r, why: 'Có "${g.name}"')),
          ],
        ],
      ]),
    );
  }
}

class GeoPlaceHit { final String name, detail; GeoPlaceHit(this.name, this.detail); }

// =================================================================== ĐANG CHÉP (1 hoặc nhiều khu vực)
class InstallScreen extends StatefulWidget {
  final AppController c; final List<Region> regions;
  const InstallScreen({super.key, required this.c, required this.regions});
  @override State<InstallScreen> createState() => _InstallState();
}

class _InstallState extends State<InstallScreen> {
  int _idx = 0;            // khu vực đang làm
  int _stage = 0;          // 0 tải, 1 chép vào thẻ, 2 kiểm tra, 3 xong (khu vực hiện tại)
  double _frac = 0;
  String? _err;
  bool _stop = false, _done = false;
  bool get _working => _err == null && !_done;
  bool get _multi => widget.regions.length > 1;
  Region get _r => widget.regions[_idx < widget.regions.length ? _idx : widget.regions.length - 1];

  @override
  void initState() { super.initState(); Native.keepScreenOn(true); _run(); }
  @override
  void dispose() { Native.keepScreenOn(false); super.dispose(); }

  Future<void> _run() async {
    setState(() { _err = null; _stop = false; });
    final c = widget.c;
    while (_idx < widget.regions.length) {
      if (_stop) break;
      final r = widget.regions[_idx];
      setState(() { _stage = 0; _frac = 0; });
      File? zip;
      try {
        zip = await c.maps.fetchZip(r, (step, f) { if (mounted) setState(() => _frac = f); });
        if (!mounted) return;
        setState(() { _stage = 1; _frac = 0; });
        final e = await Native.sdInstall(zip.path, c.maps.rootPath, (ph, done, total) {
          if (mounted) setState(() { _stage = 1 + ph; _frac = total > 0 ? done / total : 0; });
        });
        if (e.isNotEmpty) throw Exception(e);
        // giữ 1 bản GIỐNG HỆT trên điện thoại: điện thoại tự tính đường rồi gửi xuống màn hình (nhanh hơn trăm lần)
        try { await c.maps.installZip(zip, (_, __) {}); } catch (_) {}
      } catch (e) {
        final s = e.toString().replaceFirst('Exception: ', '');
        final msg = s.contains('SocketException') || s.contains('HttpException') || s.contains('TimeoutException') || s.contains('ClientException')
            ? 'Mạng bị ngắt hoặc yếu. Kiểm tra Wi-Fi / 4G rồi bấm "Thử lại".'
            : s.contains('absent') ? 'Không ghi được vào thẻ. Thẻ có thể đã bị rút ra. Cắm lại thẻ rồi bấm "Thử lại".' : s;
        if (mounted) setState(() => _err = msg);
        return;
      } finally {
        try { if (zip != null && await zip.exists()) await zip.delete(); } catch (_) {}
      }
      _idx++;
    }
    await c.maps.rescan();
    if (mounted) setState(() { _done = true; _stage = 3; _frac = 1; });
  }

  double get _overall {
    final n = widget.regions.length;
    if (_done) return 1;
    return ((_idx + (_stage + _frac.clamp(0.0, 1.0)) / 3) / n).clamp(0.0, 1.0);
  }

  @override
  Widget build(BuildContext context) {
    final n = widget.regions.length, okCount = _done ? _idx : _idx;
    final steps = ['Tải bản đồ qua mạng', 'Chép vào thẻ nhớ', 'Kiểm tra lại thẻ nhớ'];
    final title = _multi ? 'Cả nước ($n khu vực)' : widget.regions.first.name;
    final stopped = _done && _idx < n;
    return PopScope(canPop: !_working, child: Scaffold(
      appBar: AppBar(automaticallyImplyLeading: !_working, title: Text(title, style: const TextStyle(fontSize: 20, fontWeight: FontWeight.w700))),
      body: SafeArea(child: ListView(padding: const EdgeInsets.fromLTRB(20, 16, 20, 24), children: [
        const SizedBox(height: 8),
        Center(child: SizedBox(width: 180, height: 180, child: Stack(alignment: Alignment.center, children: [
          SizedBox(width: 180, height: 180, child: CircularProgressIndicator(
              value: _err != null ? 1 : _overall, strokeWidth: 14,
              color: _err != null ? C.sos : _done ? C.ok : C.brand, backgroundColor: C.line)),
          if (_err != null) const Icon(Icons.error_outline, size: 72, color: C.sos)
          else if (_done) const Icon(Icons.check_rounded, size: 96, color: C.ok)
          else Text('${(_overall * 100).round()}%', style: const TextStyle(fontSize: 40, fontWeight: FontWeight.w800, color: C.ink)),
        ]))),
        const SizedBox(height: 20),
        Text(_err != null ? 'Chưa xong' : _done ? (stopped ? 'Đã dừng' : 'Đã thêm bản đồ!') : 'Đang thêm bản đồ…',
            textAlign: TextAlign.center, style: _bigBold.copyWith(fontSize: 24)),
        const SizedBox(height: 8),
        if (_multi && !_done) Text('Khu vực ${_idx + 1}/$n: ${_r.name}', textAlign: TextAlign.center, style: _bigBold),
        if (_working) const Text('Đừng rút thẻ nhớ ra. Nên cắm sạc cho điện thoại.', textAlign: TextAlign.center, style: TextStyle(fontSize: 17, color: C.warn, fontWeight: FontWeight.w600)),
        if (_err != null) Text(_err!, textAlign: TextAlign.center, style: _big),
        if (_done) Text(_multi ? 'Đã có $okCount/$n khu vực trong thẻ nhớ.${stopped ? ' Bấm "Thêm bản đồ" lần nữa để làm tiếp phần còn lại.' : ''}' : '"${_r.name}" đã nằm trong thẻ nhớ.',
            textAlign: TextAlign.center, style: _big),
        const SizedBox(height: 18),
        if (!_done) Card(child: Padding(padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 6), child: Column(children: [
          for (var i = 0; i < 3; i++) _Step(i + 1, [Icons.cloud_download_outlined, Icons.sd_card_outlined, Icons.fact_check_outlined][i],
              steps[i] + (i == _stage && _working ? '  ${(_frac * 100).round()}%' : ''), done: _stage > i),
        ]))),
        const SizedBox(height: 20),
        if (_working && _multi) OutlinedButton.icon(style: _bigOutline, onPressed: _stop ? null : () => setState(() => _stop = true),
            icon: const Icon(Icons.pause_circle_outline), label: Text(_stop ? 'Sẽ dừng sau khu vực này…' : 'Dừng sau khu vực này')),
        if (_err != null) ...[
          FilledButton.icon(style: _hugeBtn, onPressed: _run, icon: const Icon(Icons.refresh), label: const Text('Thử lại')),
          const SizedBox(height: 10),
          OutlinedButton(style: _bigOutline, onPressed: () => Navigator.pop(context, false), child: const Text('Quay lại')),
        ],
        if (_done) ...[
          FilledButton(style: _hugeBtn, onPressed: () => Navigator.pop(context, true), child: const Text('Xong')),
          const SizedBox(height: 10),
          OutlinedButton(style: _bigOutline, onPressed: () => Navigator.pop(context, false), child: const Text('Thêm bản đồ khác')),
        ],
      ])),
    ));
  }
}
