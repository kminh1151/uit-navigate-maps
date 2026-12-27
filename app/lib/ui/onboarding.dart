// Lần đầu mở app: 3 bước — cấp quyền → hồ sơ + người thân → ghép nối màn hình phụ.
import 'package:flutter/material.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';
import '../core/models.dart';
import '../main.dart';
import 'screens.dart';
import 'theme.dart';

class OnboardingScreen extends StatefulWidget {
  const OnboardingScreen({super.key});
  @override State<OnboardingScreen> createState() => _OnbState();
}

class _Perm { final String title, why; final IconData icon; final Future<bool> Function() check, ask;
  _Perm(this.title, this.why, this.icon, this.check, this.ask); }

class _OnbState extends State<OnboardingScreen> {
  int step = 0;
  final _name = TextEditingController(), _cName = TextEditingController(), _cRel = TextEditingController(), _cPhone = TextEditingController();
  final _form = GlobalKey<FormState>();
  final _granted = <String, bool>{};

  late final perms = <_Perm>[
    _Perm('Bluetooth', 'Kết nối với màn hình phụ', Icons.bluetooth,
        () async => await Permission.bluetoothConnect.isGranted, () async => (await [Permission.bluetoothScan, Permission.bluetoothConnect].request()).values.every((s) => s.isGranted)),
    _Perm('Vị trí (luôn cho phép)', 'Gửi vị trí trong tin nhắn SOS, tốc độ để tự hủy báo động giả', Icons.location_on_outlined,
        () async => await Permission.locationAlways.isGranted, () async { await Permission.location.request(); return (await Permission.locationAlways.request()).isGranted; }),
    _Perm('Tin nhắn SMS', 'Tự gửi SMS cho người thân khi bạn không thể bấm', Icons.sms_outlined,
        () async => await Permission.sms.isGranted, () async => (await Permission.sms.request()).isGranted),
    _Perm('Gọi điện', 'Tự gọi người thân sau khi gửi SMS', Icons.call_outlined,
        () async => await Permission.phone.isGranted, () async => (await Permission.phone.request()).isGranted),
    _Perm('Thiết bị Wi-Fi ở gần', 'Chép bản đồ sang màn hình qua Wi-Fi riêng của nó', Icons.wifi,
        () async => (await Permission.nearbyWifiDevices.status).isGranted, () async => (await Permission.nearbyWifiDevices.request()).isGranted),
    _Perm('Thông báo', 'Hiện thông báo khi app đang giữ kết nối với xe', Icons.notifications_outlined,
        () async => await Permission.notification.isGranted, () async => (await Permission.notification.request()).isGranted),
    _Perm('Chạy nền không giới hạn pin', 'Giữ kết nối khi điện thoại nằm trong cốp', Icons.battery_charging_full,
        () async => await Permission.ignoreBatteryOptimizations.isGranted, () async => (await Permission.ignoreBatteryOptimizations.request()).isGranted),
  ];

  @override
  void initState() { super.initState(); _refresh(); }
  Future<void> _askAll() async { for (final p in perms) { if (_granted[p.title] != true) await p.ask(); } await _refresh(); }
  Future<void> _refresh() async { for (final p in perms) { _granted[p.title] = await p.check(); } if (mounted) setState(() {}); }

  @override
  Widget build(BuildContext context) {
    final t = Theme.of(context).textTheme;
    final pages = [
      ListView(padding: const EdgeInsets.all(20), children: [
        Text('Cấp quyền cho app', style: t.headlineSmall),
        const SizedBox(height: 6),
        const Text('Mỗi quyền đều cần để màn hình phụ báo SOS đúng lúc. Bạn có thể đổi lại trong Cài đặt.'),
        const SizedBox(height: 12),
        if (_granted.values.any((g) => !g)) OutlinedButton.icon(onPressed: _askAll, icon: const Icon(Icons.done_all), label: const Text('Cho phép tất cả')),
        const SizedBox(height: 12),
        ...perms.map((p) => Padding(padding: const EdgeInsets.only(bottom: 10), child: Card(child: ListTile(
              leading: Icon(p.icon, color: C.brand), title: Text(p.title, style: const TextStyle(color: C.ink, fontWeight: FontWeight.w600)),
              subtitle: Text(p.why),
              trailing: _granted[p.title] == true ? const Icon(Icons.check_circle, color: C.ok)
                  : TextButton(onPressed: () async { await p.ask(); await _refresh(); }, child: const Text('Cho phép')),
            )))),
      ]),
      Form(key: _form, child: ListView(padding: const EdgeInsets.all(20), children: [
        Text('Bạn và người thân', style: t.headlineSmall),
        const SizedBox(height: 6),
        const Text('Thông tin này nằm trong tin nhắn SOS và hiện trên màn hình phụ khi gặp nạn.'),
        const SizedBox(height: 16),
        SegmentedButton<bool>(segments: const [ButtonSegment(value: false, label: Text('Anh')), ButtonSegment(value: true, label: Text('Chị'))],
            selected: {app.settings.isFemale}, onSelectionChanged: (v) => setState(() => app.settings.isFemale = v.first)),
        const SizedBox(height: 12),
        TextFormField(controller: _name, textInputAction: TextInputAction.next, decoration: const InputDecoration(labelText: 'Họ tên của bạn'),
            validator: (v) => (v ?? '').trim().isEmpty ? 'Nhập họ tên' : null),
        const SizedBox(height: 20),
        const Text('Người thân khẩn cấp', style: TextStyle(fontWeight: FontWeight.w700, color: C.ink)),
        const SizedBox(height: 10),
        TextFormField(controller: _cRel, textInputAction: TextInputAction.next, decoration: const InputDecoration(labelText: 'Quan hệ (VD: Mẹ)')),
        const SizedBox(height: 10),
        TextFormField(controller: _cName, textInputAction: TextInputAction.next, decoration: const InputDecoration(labelText: 'Họ tên người thân'),
            validator: (v) => (v ?? '').trim().isEmpty ? 'Nhập họ tên' : null),
        const SizedBox(height: 10),
        TextFormField(controller: _cPhone, keyboardType: TextInputType.phone, decoration: const InputDecoration(labelText: 'Số điện thoại'),
            validator: (v) => validateVnPhone(v ?? '')),
      ])),
      ListView(padding: const EdgeInsets.all(20), children: [
        Text('Ghép nối màn hình phụ', style: t.headlineSmall),
        const SizedBox(height: 6),
        const Text('1. Bật khóa xe — màn hình phụ sáng lên.\n2. Bấm "Tìm thiết bị", chọn ManHinhXe-….\n3. Nhập mã 6 số đang hiện trên màn hình phụ.'),
        const SizedBox(height: 16),
        FilledButton.icon(onPressed: () => showPairSheet(context, app), icon: const Icon(Icons.bluetooth_searching), label: const Text('Tìm thiết bị')),
        const SizedBox(height: 8),
        ListenableBuilder(listenable: app, builder: (_, __) => Text(
            app.settings.mirrorId != null ? '✓ Đã ghép nối' : 'Có thể ghép nối sau trong tab Thiết bị.',
            style: TextStyle(color: app.settings.mirrorId != null ? C.ok : C.sub))),
      ]),
    ];
    return Scaffold(
      body: SafeArea(child: Column(children: [
        Padding(padding: const EdgeInsets.fromLTRB(20, 12, 20, 0), child: Row(children: List.generate(3, (i) => Expanded(child: Container(
            height: 4, margin: const EdgeInsets.symmetric(horizontal: 3),
            decoration: BoxDecoration(color: i <= step ? C.brand : C.line, borderRadius: BorderRadius.circular(2))))))),
        Expanded(child: pages[step]),
        Padding(padding: const EdgeInsets.all(20), child: Row(children: [
          if (step > 0) Expanded(child: OutlinedButton(onPressed: () => setState(() => step--), child: const Text('Quay lại'))),
          if (step > 0) const SizedBox(width: 12),
          Expanded(flex: 2, child: FilledButton(onPressed: _next, child: Text(step == 2 ? 'Bắt đầu sử dụng' : 'Tiếp tục'))),
        ])),
      ])),
    );
  }

  Future<void> _next() async {
    if (step == 1) {
      if (!_form.currentState!.validate()) return;
      app.settings.userName = _name.text.trim();
      app.settings.contacts = [EmergencyContact(name: _cName.text.trim(), relation: _cRel.text.trim(),
          phone: _cPhone.text.replaceAll(RegExp(r'[\s.\-()]'), ''))];
      await app.saveSettings();
    }
    if (step < 2) { setState(() => step++); return; }
    (await SharedPreferences.getInstance()).setBool('onboarded', true);
    if (mounted) Navigator.of(context).pushReplacement(MaterialPageRoute(builder: (_) => const Shell()));
  }
}
