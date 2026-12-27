import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import '../core/models.dart';
import '../core/protocol.dart';
import '../services/controller.dart';
import '../services/native.dart';
import 'theme.dart';

// =================================================================== TRANG CHỦ
class HomeScreen extends StatelessWidget {
  final AppController c;
  const HomeScreen({super.key, required this.c});

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    final first = c.settings.contacts.isNotEmpty ? c.settings.contacts.first : null;
    return ListView(padding: const EdgeInsets.fromLTRB(16, 12, 16, 24), children: [
      Row(children: [
        Expanded(child: Text('Xin chào${c.settings.userName.isEmpty ? '' : ', ${c.settings.userName.split(' ').last}'}', style: t.headlineSmall)),
        _LinkChip(c: c),
      ]),
      const SizedBox(height: 16),
      _ConnectionCard(c: c),
      const SizedBox(height: 12),
      // ---- dẫn đường (màn hình trên xe tự dẫn đường offline)
      Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text('Dẫn đường trên màn hình xe', style: t.titleMedium),
        const SizedBox(height: 10),
        if (c.navStat != null && (c.navStat!.state == NavState.onRoute || c.navStat!.state == NavState.rerouting || c.navStat!.state == NavState.noGps))
          Row(children: [
            Container(width: 64, height: 64, decoration: BoxDecoration(color: C.ink, borderRadius: BorderRadius.circular(14)),
                child: Icon(maneuverIcon(c.navStat!.maneuver), color: Colors.white, size: 40)),
            const SizedBox(width: 14),
            Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text(fmtDist(c.navStat!.distM), style: const TextStyle(fontSize: 26, fontWeight: FontWeight.w700, color: C.ink)),
              Text(c.destName ?? 'Đang dẫn đường', maxLines: 2, overflow: TextOverflow.ellipsis, style: const TextStyle(fontSize: 15, color: C.ink)),
              Text('Còn ${fmtDist(c.navStat!.remainM)} · ${c.navStat!.etaMin} phút${c.navStat!.state == NavState.rerouting ? ' · đang tính lại' : ''}', style: t.bodyMedium),
            ])),
          ])
        else
          Text(c.navStat?.state == NavState.arrived ? 'Đã tới nơi.' : 'Chưa có điểm đến. Vào tab "Đi đâu" để tìm địa điểm (không cần mạng) và gửi cho màn hình.', style: t.bodyMedium),
      ]))),
      const SizedBox(height: 12),
      // ---- an toàn
      Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [
          Icon(Icons.health_and_safety, color: c.link == LinkState.connected ? C.ok : C.sub), const SizedBox(width: 8),
          Expanded(child: Text(c.link == LinkState.connected ? 'Cảnh báo ngã xe đang bật' : 'Cảnh báo ngã xe (chờ kết nối xe)', style: t.titleMedium)),
        ]),
        const SizedBox(height: 6),
        Text(first == null
            ? 'Chưa có người thân. Thêm ít nhất 1 số điện thoại để nhận SMS khi gặp nạn.'
            : 'Sau ${c.settings.countdownS} giây không bấm hủy, SMS kèm vị trí sẽ gửi tới ${first.display} (${first.phone})'
              '${c.settings.contacts.length > 1 ? ' và ${c.settings.contacts.length - 1} người khác' : ''}.',
            style: t.bodyMedium),
        const SizedBox(height: 12),
        Row(children: [
          Expanded(child: OutlinedButton.icon(onPressed: c.link == LinkState.connected ? c.testFall : null,
              icon: const Icon(Icons.science_outlined), label: const Text('Thử cảnh báo'))),
          const SizedBox(width: 10),
          Expanded(child: OutlinedButton.icon(onPressed: () => _preview(context), icon: const Icon(Icons.sms_outlined), label: const Text('Xem tin nhắn'))),
        ]),
      ]))),
      const SizedBox(height: 12),
      Text('Nhật ký', style: t.titleMedium),
      const SizedBox(height: 6),
      if (c.history.isEmpty) Text('Chưa có sự kiện.', style: t.bodyMedium),
      ...c.history.take(8).map((h) => ListTile(
            dense: true, contentPadding: EdgeInsets.zero,
            leading: Icon(h.alert ? Icons.warning_amber_rounded : Icons.check_circle_outline, color: h.alert ? C.warn : C.sub),
            title: Text(h.text, style: const TextStyle(color: C.ink)),
            trailing: Text('${h.t.hour.toString().padLeft(2, '0')}:${h.t.minute.toString().padLeft(2, '0')}'),
          )),
    ]);
  }

  void _preview(BuildContext context) {
    final msg = c.settings.sosMessage(address: '97 Võ Văn Ngân, Linh Chiểu, Thủ Đức, TP.HCM', lat: 10.8507, lng: 106.7720);
    showModalBottomSheet(context: context, showDragHandle: true, builder: (_) => Padding(
        padding: const EdgeInsets.fromLTRB(20, 0, 20, 28),
        child: Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
          const Text('Tin nhắn người thân sẽ nhận (ví dụ)', style: TextStyle(fontWeight: FontWeight.w600, fontSize: 16)),
          const SizedBox(height: 12),
          Container(padding: const EdgeInsets.all(14), decoration: BoxDecoration(color: const Color(0xFFE9F2F1), borderRadius: BorderRadius.circular(14)),
              child: Text(msg, style: const TextStyle(color: C.ink, fontSize: 15, height: 1.4))),
          const SizedBox(height: 8),
          Text('${msg.length} ký tự · ${(msg.length / 67).ceil()} phần SMS (tiếng Việt có dấu)', style: const TextStyle(color: C.sub)),
        ])));
  }
}

class _LinkChip extends StatelessWidget {
  final AppController c;
  const _LinkChip({required this.c});
  @override
  Widget build(BuildContext context) {
    final (txt, col) = switch (c.link) {
      LinkState.connected => ('Đã kết nối', C.ok),
      LinkState.reconnecting => ('Đang nối lại', C.warn),
      LinkState.pairing => ('Nhập mã trên màn hình phụ', C.warn),
      LinkState.connecting || LinkState.scanning => ('Đang tìm', C.warn),
      LinkState.off => ('Chưa kết nối', C.sub),
    };
    return Container(padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
        decoration: BoxDecoration(color: col.withValues(alpha: .1), borderRadius: BorderRadius.circular(20)),
        child: Row(mainAxisSize: MainAxisSize.min, children: [
          Container(width: 8, height: 8, decoration: BoxDecoration(color: col, shape: BoxShape.circle)),
          const SizedBox(width: 6), Text(txt, style: TextStyle(color: col, fontWeight: FontWeight.w600)),
        ]));
  }
}

class _ConnectionCard extends StatelessWidget {
  final AppController c;
  const _ConnectionCard({required this.c});
  @override
  Widget build(BuildContext context) {
    final s = c.status;
    if (c.settings.mirrorId == null && c.link != LinkState.connected) {
      return Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        const Text('Chưa ghép nối màn hình phụ', style: TextStyle(fontSize: 18, fontWeight: FontWeight.w700, color: C.ink)),
        const SizedBox(height: 6),
        const Text('Bật khóa xe để màn hình phụ khởi động, sau đó bấm nút dưới. Màn hình phụ sẽ hiện mã 6 số để nhập vào điện thoại.'),
        const SizedBox(height: 12),
        FilledButton.icon(onPressed: () => showPairSheet(context, c), icon: const Icon(Icons.bluetooth_searching), label: const Text('Tìm và ghép nối màn hình phụ')),
      ])));
    }
    final bars = c.rssi == 0 ? 0 : c.rssi > -65 ? 4 : c.rssi > -75 ? 3 : c.rssi > -85 ? 2 : 1;
    Widget stat(String k, String v, {Color? col}) => Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text(k, style: const TextStyle(fontSize: 12, color: C.sub)),
          const SizedBox(height: 2),
          Text(v, style: TextStyle(fontSize: 17, fontWeight: FontWeight.w700, color: col ?? C.ink)),
        ]));
    return Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(children: [
      Row(children: [
        stat('Tín hiệu', c.link == LinkState.connected ? ['—', 'Yếu', 'Khá', 'Tốt', 'Rất tốt'][bars] : '—',
            col: bars <= 1 && c.link == LinkState.connected ? C.warn : null),
        stat('Độ trễ', c.link == LinkState.connected && c.latencyMs > 0 ? '${c.latencyMs} ms' : '—'),
        stat('Màn hình', s == null ? '—' : (s.dispOk ? 'Tốt' : 'Mất'), col: (s != null && !s.dispOk) ? C.sos : null),
        stat(s != null && s.vin < 0.1 ? 'Nguồn' : 'Ắc quy', s == null ? '—' : (s.vin < 0.1 ? 'Sạc DP' : '${s.vin.toStringAsFixed(1)} V'), col: (s?.powerLost ?? false) ? C.sos : null),
      ]),
      const Divider(height: 24),
      Row(children: [
        stat('Độ nghiêng xe', s == null ? '—' : '${s.tiltDeg}°', col: (s?.tiltDeg ?? 0) >= 40 ? C.warn : null),
        const Expanded(flex: 2, child: SizedBox()),
      ]),
      if (bars == 1 && c.link == LinkState.connected) ...[
        const SizedBox(height: 10),
        const Text('Tín hiệu yếu: thử để điện thoại gần yên xe hơn.', style: TextStyle(color: C.warn)),
      ],
    ])));
  }
}

Future<void> showPairSheet(BuildContext context, AppController c) async {
  final err = await c.prepareBle();
  if (!context.mounted) return;
  if (err != null) { ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(err))); return; }
  await showModalBottomSheet(context: context, showDragHandle: true, isScrollControlled: true, builder: (ctx) => SizedBox(
      height: MediaQuery.of(ctx).size.height * .6,
      child: StreamBuilder<List<ScanResult>>(
        stream: c.scan(),
        builder: (ctx, snap) {
          final list = snap.data ?? [];
          return ListView(padding: const EdgeInsets.fromLTRB(16, 0, 16, 16), children: [
            const Text('Thiết bị ở gần', style: TextStyle(fontWeight: FontWeight.w700, fontSize: 18)),
            const SizedBox(height: 4),
            const Text('Chọn thiết bị ManHinhXe-…, sau đó nhập mã 6 số đang hiện trên màn hình xe.'),
            const SizedBox(height: 12),
            if (list.isEmpty) StreamBuilder<bool>(stream: FlutterBluePlus.isScanning, initialData: true, builder: (ctx, sc) => (sc.data ?? false)
                ? const Padding(padding: EdgeInsets.all(24), child: Center(child: CircularProgressIndicator()))
                : Padding(padding: const EdgeInsets.symmetric(vertical: 16), child: Column(children: [
                    const Icon(Icons.bluetooth_disabled, size: 40, color: C.sub),
                    const SizedBox(height: 8),
                    const Text('Không thấy màn hình phụ. Kiểm tra đã bật khóa xe (bộ dưới yên có điện) và điện thoại ở gần xe.', textAlign: TextAlign.center),
                    const SizedBox(height: 12),
                    OutlinedButton.icon(onPressed: () => FlutterBluePlus.startScan(timeout: const Duration(seconds: 12)), icon: const Icon(Icons.refresh), label: const Text('Quét lại')),
                  ]))),
            ...list.map((r) => Card(child: ListTile(
                  leading: const Icon(Icons.two_wheeler, color: C.brand),
                  title: Text(r.device.platformName.isEmpty ? 'Màn hình phụ' : r.device.platformName),
                  subtitle: Text('Cường độ ${r.rssi} dBm'),
                  trailing: const Icon(Icons.chevron_right),
                  onTap: () async {
                    Navigator.pop(ctx);
                    await c.connect(r.device);
                    if (context.mounted && c.authResult != Auth.ok) await promptPairCode(context, c);
                  },
                ))),
          ]);
        },
      )));
  c.scanClosed();
}

/// Lần ghép đầu: màn hình hiện mã 6 số (node 1 sinh ngẫu nhiên, gửi sang màn hình qua CAN) -> người dùng nhập vào đây
Future<void> promptPairCode(BuildContext context, AppController c) async {
  final ctl = TextEditingController();
  String? err;
  await showDialog(context: context, barrierDismissible: false, builder: (ctx) => StatefulBuilder(builder: (ctx, setSt) => AlertDialog(
    title: const Text('Nhập mã trên màn hình phụ'),
    content: Column(mainAxisSize: MainAxisSize.min, children: [
      const Text('Màn hình phụ đang hiện 6 chữ số. Chỉ cần nhập 1 lần cho điện thoại này.'),
      const SizedBox(height: 12),
      TextField(controller: ctl, keyboardType: TextInputType.number, maxLength: 6, autofocus: true,
          style: const TextStyle(fontSize: 28, letterSpacing: 6, fontWeight: FontWeight.w700),
          decoration: InputDecoration(counterText: '', errorText: err)),
    ]),
    actions: [
      TextButton(onPressed: () => Navigator.pop(ctx), child: const Text('Để sau')),
      FilledButton(style: kCompact, onPressed: () async {
        final code = int.tryParse(ctl.text.trim());
        if (code == null || ctl.text.trim().length != 6) { setSt(() => err = 'Mã gồm 6 chữ số'); return; }
        final r = await c.authenticate(code);
        if (r == Auth.ok) { if (ctx.mounted) Navigator.pop(ctx); }
        else { setSt(() => err = r == Auth.badCode ? 'Sai mã, xem lại số trên màn hình phụ' : 'Thiết bị không phản hồi, thử lại'); }
      }, child: const Text('Ghép nối')),
    ],
  )));
}

// =================================================================== NGƯỜI THÂN
class ContactsScreen extends StatelessWidget {
  final AppController c;
  const ContactsScreen({super.key, required this.c});
  @override
  Widget build(BuildContext context) {
    final list = c.settings.contacts;
    return ListView(padding: const EdgeInsets.fromLTRB(16, 12, 16, 24), children: [
      Text('Người thân khẩn cấp', style: Theme.of(context).textTheme.headlineSmall),
      const SizedBox(height: 6),
      const Text('Tối đa 3 người. Người đầu tiên được hiện số trên màn hình phụ để người đi đường gọi giúp, và được gọi tự động sau khi gửi SMS.'),
      const SizedBox(height: 16),
      for (var i = 0; i < list.length; i++) Padding(padding: const EdgeInsets.only(bottom: 10), child: Card(child: ListTile(
        contentPadding: const EdgeInsets.fromLTRB(16, 6, 8, 6),
        leading: CircleAvatar(backgroundColor: i == 0 ? C.sos : C.line, foregroundColor: i == 0 ? Colors.white : C.ink, child: Text('${i + 1}')),
        title: Text(list[i].display, style: const TextStyle(fontWeight: FontWeight.w600, color: C.ink)),
        subtitle: Text(i == 0 ? '${list[i].phone} · hiện trên màn hình phụ' : list[i].phone),
        trailing: PopupMenuButton<String>(onSelected: (v) async {
          if (v == 'up' && i > 0) { final x = list.removeAt(i); list.insert(0, x); }
          if (v == 'edit') { await _edit(context, existing: list[i], index: i); return; }
          if (v == 'del') list.removeAt(i);
          await c.saveSettings();
        }, itemBuilder: (_) => [
          if (i > 0) const PopupMenuItem(value: 'up', child: Text('Đặt làm người liên hệ chính')),
          const PopupMenuItem(value: 'edit', child: Text('Sửa')),
          const PopupMenuItem(value: 'del', child: Text('Xóa')),
        ]),
      ))),
      if (list.length < 3) OutlinedButton.icon(onPressed: () => _edit(context), icon: const Icon(Icons.person_add_alt), label: const Text('Thêm người thân')),
    ]);
  }

  Future<void> _edit(BuildContext context, {EmergencyContact? existing, int? index}) async {
    final name = TextEditingController(text: existing?.name), rel = TextEditingController(text: existing?.relation),
        phone = TextEditingController(text: existing?.phone);
    final form = GlobalKey<FormState>();
    await showModalBottomSheet(context: context, isScrollControlled: true, showDragHandle: true, builder: (ctx) => Padding(
        padding: EdgeInsets.fromLTRB(20, 0, 20, MediaQuery.of(ctx).viewInsets.bottom + 24),
        child: Form(key: form, child: Column(mainAxisSize: MainAxisSize.min, children: [
          TextFormField(controller: rel, decoration: const InputDecoration(labelText: 'Quan hệ (VD: Mẹ, Vợ, Anh trai)')),
          const SizedBox(height: 10),
          TextFormField(controller: name, decoration: const InputDecoration(labelText: 'Họ tên'),
              validator: (v) => (v ?? '').trim().isEmpty ? 'Nhập họ tên' : null),
          const SizedBox(height: 10),
          TextFormField(controller: phone, keyboardType: TextInputType.phone, decoration: const InputDecoration(labelText: 'Số điện thoại'),
              validator: (v) => validateVnPhone(v ?? '')),
          const SizedBox(height: 16),
          FilledButton(onPressed: () async {
            if (!form.currentState!.validate()) return;
            final ct = EmergencyContact(name: name.text.trim(), relation: rel.text.trim(), phone: phone.text.replaceAll(RegExp(r'[\s.\-()]'), ''));
            if (index != null) { c.settings.contacts[index] = ct; } else { c.settings.contacts.add(ct); }
            await c.saveSettings();
            if (ctx.mounted) Navigator.pop(ctx);
          }, child: const Text('Lưu')),
        ]))));
  }
}

// =================================================================== CÀI ĐẶT
class SettingsScreen extends StatefulWidget {
  final AppController c;
  const SettingsScreen({super.key, required this.c});
  @override State<SettingsScreen> createState() => _SettingsState();
}

class _SettingsState extends State<SettingsScreen> {
  late final _name = TextEditingController(text: widget.c.settings.userName);
  @override
  Widget build(BuildContext context) {
    final s = widget.c.settings;
    Future<void> save() async { await widget.c.saveSettings(); setState(() {}); }
    Widget head(String x) => Padding(padding: const EdgeInsets.fromLTRB(4, 18, 4, 8), child: Text(x, style: const TextStyle(fontWeight: FontWeight.w700, color: C.ink)));
    return ListView(padding: const EdgeInsets.fromLTRB(16, 12, 16, 24), children: [
      Text('Cài đặt', style: Theme.of(context).textTheme.headlineSmall),
      head('Hồ sơ của bạn'),
      Card(child: Padding(padding: const EdgeInsets.all(16), child: Column(children: [
        SegmentedButton<bool>(segments: const [ButtonSegment(value: false, label: Text('Anh')), ButtonSegment(value: true, label: Text('Chị'))],
            selected: {s.isFemale}, onSelectionChanged: (v) { s.isFemale = v.first; save(); }),
        const SizedBox(height: 12),
        TextField(controller: _name, decoration: const InputDecoration(labelText: 'Họ tên (xuất hiện trong tin nhắn SOS)'),
            onSubmitted: (v) { s.userName = v.trim(); save(); }),
      ]))),
      head('Cảnh báo ngã xe'),
      Card(child: Column(children: [
        ListTile(title: const Text('Thời gian chờ trước khi gửi SOS'), subtitle: Text('${s.countdownS} giây (mặc định 30)')),
        Slider(value: s.countdownS.toDouble(), min: 15, max: 60, divisions: 9, label: '${s.countdownS}s',
            onChanged: (v) => setState(() => s.countdownS = v.round()), onChangeEnd: (_) => save()),
        Padding(padding: const EdgeInsets.fromLTRB(16, 0, 16, 12), child: SegmentedButton<int>(
            segments: const [ButtonSegment(value: 0, label: Text('Ít nhạy')), ButtonSegment(value: 1, label: Text('Vừa')), ButtonSegment(value: 2, label: Text('Nhạy'))],
            selected: {s.sensitivity}, onSelectionChanged: (v) { s.sensitivity = v.first; save(); })),
        SwitchListTile(value: s.autoCall, onChanged: (v) { s.autoCall = v; save(); },
            title: const Text('Tự gọi người thân sau khi gửi SMS')),
        SwitchListTile(value: s.phoneBackup, onChanged: (v) { s.phoneBackup = v; save(); },
            title: const Text('Điện thoại tự phát hiện va chạm'), subtitle: const Text('Dự phòng khi bộ cảm biến mất kết nối lúc ngã')),
      ])),
      head('Thiết bị'),
      Card(child: Column(children: [
        ListTile(leading: const Icon(Icons.straighten), title: const Text('Hiệu chuẩn tư thế xe (bộ cảm biến)'),
            subtitle: const Text('Dựng xe bằng chân chống giữa trên nền phẳng, tay lái thẳng rồi bấm'),
            onTap: widget.c.link == LinkState.connected ? widget.c.calibrate : null),
        ListTile(leading: const Icon(Icons.cloud_download_outlined), title: const Text('Nguồn bản đồ'),
            subtitle: Text(widget.c.settings.catalogUrl.isEmpty ? 'Chưa đặt - nhập tên-bạn/tên-repo trên GitHub (nơi GitHub Actions đăng bản đồ)' : widget.c.settings.catalogUrl),
            onTap: () => _editCatalog()),
        SwitchListTile(value: widget.c.settings.mapOnMobileData,
            onChanged: (v) async { widget.c.settings.mapOnMobileData = v; await widget.c.settings.save(); setState(() {}); },
            title: const Text('Cho phép tải bản đồ bằng 4G'),
            subtitle: const Text('Mặc định chỉ tải khi có Wi-Fi (mỗi gói vài chục MB)')),
        ListTile(leading: const Icon(Icons.battery_saver_outlined), title: const Text('Không tối ưu pin cho app'),
            subtitle: const Text('Tránh Android tắt kết nối khi điện thoại trong cốp'), onTap: () => _battery()),
        if (widget.c.settings.mirrorId != null)
          ListTile(leading: const Icon(Icons.link_off, color: C.sos), title: const Text('Hủy ghép nối thiết bị'), onTap: widget.c.forget),
      ])),
      head('Trình diễn'),
      Card(child: SwitchListTile(value: s.demo, secondary: const Icon(Icons.slideshow_outlined),
          title: const Text('Chế độ trình diễn'),
          subtitle: const Text('Giả lập màn hình xe đang kết nối và dẫn đường để xem thử giao diện. Không gửi SMS thật.'),
          onChanged: (v) async { s.demo = v; await s.save(); if (v) { widget.c.startDemo(); } else { widget.c.stopDemo(); } setState(() {}); })),
      const SizedBox(height: 20),
      const Center(child: Text('Màn hình dẫn đường xe máy v6 · Đồ án Thiết kế hệ thống nhúng - UIT', textAlign: TextAlign.center, style: TextStyle(fontSize: 12, color: C.sub))),
    ]);
  }

  Future<void> _editCatalog() async {
    final ctl = TextEditingController(text: widget.c.settings.catalogUrl);
    final v = await showDialog<String>(context: context, builder: (ctx) => AlertDialog(
        title: const Text('Nguồn bản đồ'),
        content: TextField(controller: ctl, decoration: const InputDecoration(hintText: 'tên-bạn/tên-repo  hoặc  đường dẫn regions.json', helperText: 'Vd: khoi-uit/man-hinh-xe', helperMaxLines: 2)),
        actions: [TextButton(onPressed: () => Navigator.pop(ctx), child: const Text('Thôi')), FilledButton(style: kCompact, onPressed: () => Navigator.pop(ctx, ctl.text.trim()), child: const Text('Lưu'))]));
    if (v != null) { widget.c.settings.catalogUrl = v.trim().isEmpty ? Settings.defaultCatalog : v.trim(); await widget.c.settings.save(); setState(() {}); }
  }
  Future<void> _battery() => Native.requestBatteryExemption();
}
