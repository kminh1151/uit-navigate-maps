import 'package:flutter/material.dart';
import 'dart:async';
import 'package:flutter_foreground_task/flutter_foreground_task.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'core/models.dart';
import 'core/protocol.dart';
import 'services/controller.dart';
import 'ui/onboarding.dart';
import 'ui/screens.dart';
import 'ui/nav_screens.dart';
import 'ui/sd_screens.dart';
import 'ui/sos_overlay.dart';
import 'ui/theme.dart';

final app = AppController();

/// Bản build thử: flutter build apk --dart-define=DEMO=true -> bỏ qua màn hình chào, bật sẵn chế độ trình diễn
const kDemoBuild = bool.fromEnvironment('DEMO');

// Dịch vụ nền: giữ tiến trình sống khi tắt màn hình / điện thoại để trong cốp xe
@pragma('vm:entry-point')
void startCallback() => FlutterForegroundTask.setTaskHandler(_KeepAlive());
class _KeepAlive extends TaskHandler {
  @override Future<void> onStart(DateTime t, TaskStarter s) async {}
  @override void onRepeatEvent(DateTime t) {}
  @override Future<void> onDestroy(DateTime t) async {}
}

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  FlutterForegroundTask.initCommunicationPort();
  FlutterForegroundTask.init(
    androidNotificationOptions: AndroidNotificationOptions(
        channelId: 'mirror_link', channelName: 'Kết nối màn hình phụ', channelImportance: NotificationChannelImportance.LOW),
    iosNotificationOptions: const IOSNotificationOptions(),
    foregroundTaskOptions: ForegroundTaskOptions(eventAction: ForegroundTaskEventAction.repeat(60000), allowWakeLock: true),
  );
  final prefs = await SharedPreferences.getInstance();
  var onboarded = prefs.getBool('onboarded') ?? false;
  if (kDemoBuild && !onboarded) {
    final s = await Settings.load();
    s.demo = true; if (s.userName.isEmpty) s.userName = 'Nguyễn Văn An';
    if (s.contacts.isEmpty) s.contacts = [EmergencyContact(name: 'Trần Thị Bình', relation: 'Mẹ', phone: '0912345678')];
    await s.save(); await prefs.setBool('onboarded', true); onboarded = true;
  }
  await app.init();
  runApp(MirrorApp(onboarded: onboarded));
}

class MirrorApp extends StatelessWidget {
  final bool onboarded;
  const MirrorApp({super.key, required this.onboarded});
  @override
  Widget build(BuildContext context) => MaterialApp(
        title: 'UIT Navigate',
        debugShowCheckedModeBanner: false,
        theme: buildTheme(),
        home: IntroGate(child: WithForegroundTask(child: onboarded ? const Shell() : const OnboardingScreen())),
      );
}

/// Màn hình mở app: logo UIT + "UIT Navigate" ~1,4 s rồi mờ dần sang app
class IntroGate extends StatefulWidget {
  final Widget child;
  const IntroGate({super.key, required this.child});
  @override
  State<IntroGate> createState() => _IntroGateState();
}

class _IntroGateState extends State<IntroGate> {
  bool _done = false;
  @override
  void initState() {
    super.initState();
    Timer(const Duration(milliseconds: 1400), () { if (mounted) setState(() => _done = true); });
  }
  @override
  Widget build(BuildContext context) => ColoredBox(   // nen sang phia sau -> chuyen canh khong loe den
        color: Colors.white,
        child: AnimatedSwitcher(duration: const Duration(milliseconds: 450), child: _done ? widget.child : const _Intro()),
      );
}

class _Intro extends StatelessWidget {
  const _Intro();
  @override
  Widget build(BuildContext context) => Scaffold(
        backgroundColor: Colors.white,
        body: Center(child: Column(mainAxisSize: MainAxisSize.min, children: [
          TweenAnimationBuilder<double>(
            tween: Tween(begin: 0.85, end: 1), duration: const Duration(milliseconds: 700), curve: Curves.easeOutBack,
            builder: (_, v, child) => Transform.scale(scale: v, child: child),
            child: Image.asset('assets/uit_emblem.png', width: 190),
          ),
          const SizedBox(height: 28),
          const Text('UIT Navigate', style: TextStyle(fontSize: 32, fontWeight: FontWeight.w800, color: Color(0xFF2452CC), letterSpacing: 0.5)),
          const SizedBox(height: 6),
          const Text('Màn hình dẫn đường xe máy', style: TextStyle(fontSize: 15, color: Color(0xFF64748B))),
        ])),
      );
}

class Shell extends StatefulWidget {
  const Shell({super.key});
  @override State<Shell> createState() => _ShellState();
}

class _ShellState extends State<Shell> {
  int tab = 0;
  Timer? _svcTimer;
  @override
  void initState() {
    super.initState();
    _startService();
    _svcTimer = Timer.periodic(const Duration(seconds: 5), (_) => _startService());
  }
  @override
  void dispose() { _svcTimer?.cancel(); super.dispose(); }

  /// Dịch vụ nền khai báo loại "connectedDevice|location": Android 14+ bắt buộc ĐÃ CÓ quyền Bluetooth + Vị trí
  /// trước khi khởi động, nếu không app bị dừng (SecurityException). Chưa có quyền thì chờ, có rồi mới bật.
  Future<void> _startService() async {
    try {
      if (await FlutterForegroundTask.isRunningService) { _svcTimer?.cancel(); return; }
      if (!await Permission.location.isGranted || !await Permission.bluetoothConnect.isGranted) return;
      await FlutterForegroundTask.startService(
          notificationTitle: 'Màn hình phụ đang bảo vệ bạn', notificationText: 'Giữ kết nối với màn hình phụ', callback: startCallback);
    } catch (_) {}
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
        listenable: app,
        builder: (context, _) {
          final pages = [HomeScreen(c: app), DestinationScreen(c: app), MapsScreen(c: app), ContactsScreen(c: app), SettingsScreen(c: app)];
          final showSos = app.sos == SosState.countdown || app.sos == SosState.sending || app.sos == SosState.sent;
          return Stack(children: [
            Scaffold(
              body: SafeArea(child: pages[tab]),
              bottomNavigationBar: NavigationBar(
                selectedIndex: tab,
                onDestinationSelected: (i) => setState(() => tab = i),
                destinations: const [
                  NavigationDestination(icon: Icon(Icons.two_wheeler_outlined), selectedIcon: Icon(Icons.two_wheeler), label: 'Thiết bị'),
                  NavigationDestination(icon: Icon(Icons.search), label: 'Đi đâu'),
                  NavigationDestination(icon: Icon(Icons.map_outlined), selectedIcon: Icon(Icons.map), label: 'Bản đồ'),
                  NavigationDestination(icon: Icon(Icons.contact_emergency_outlined), selectedIcon: Icon(Icons.contact_emergency), label: 'Người thân'),
                  NavigationDestination(icon: Icon(Icons.tune_outlined), selectedIcon: Icon(Icons.tune), label: 'Cài đặt'),
                ],
              ),
            ),
            if (showSos) SosOverlay(c: app),
          ]);
        },
      );
}
