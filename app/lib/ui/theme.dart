import 'package:flutter/material.dart';
import '../core/protocol.dart';

class C {
  static const ink = Color(0xFF14181F), sub = Color(0xFF5B6472), line = Color(0xFFE3E6EA), bg = Color(0xFFF6F7F9);
  static const brand = Color(0xFF0B6E69), sos = Color(0xFFD92D20), ok = Color(0xFF12805C), warn = Color(0xFFB54708);
}

/// Nút gọn cho hàng/danh sách/hộp thoại (nút mặc định của theme rộng hết hàng)
final ButtonStyle kCompact = FilledButton.styleFrom(minimumSize: const Size(64, 40), padding: const EdgeInsets.symmetric(horizontal: 18),
    textStyle: const TextStyle(fontSize: 15, fontWeight: FontWeight.w600), shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)));

ThemeData buildTheme() {
  final base = ColorScheme.fromSeed(seedColor: C.brand, primary: C.brand, error: C.sos, surface: Colors.white);
  return ThemeData(
    useMaterial3: true,
    colorScheme: base,
    scaffoldBackgroundColor: C.bg,
    textTheme: const TextTheme(
      headlineSmall: TextStyle(fontWeight: FontWeight.w700, color: C.ink, letterSpacing: -0.2),
      titleMedium: TextStyle(fontWeight: FontWeight.w600, color: C.ink),
      bodyMedium: TextStyle(color: C.sub, height: 1.35),
    ),
    cardTheme: CardThemeData(
      color: Colors.white, elevation: 0, margin: EdgeInsets.zero,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16), side: const BorderSide(color: C.line)),
    ),
    filledButtonTheme: FilledButtonThemeData(
      style: FilledButton.styleFrom(minimumSize: const Size.fromHeight(52), textStyle: const TextStyle(fontSize: 16, fontWeight: FontWeight.w600),
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(14))),
    ),
    outlinedButtonTheme: OutlinedButtonThemeData(
      style: OutlinedButton.styleFrom(minimumSize: const Size.fromHeight(48), shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(14))),
    ),
    inputDecorationTheme: InputDecorationTheme(
      filled: true, fillColor: Colors.white,
      border: OutlineInputBorder(borderRadius: BorderRadius.circular(12), borderSide: const BorderSide(color: C.line)),
    ),
  );
}

/// Biểu tượng chỉ dẫn theo mã nav::ManType của firmware (router.h)
IconData maneuverIcon(int m) => switch (m) {
      2 => Icons.turn_slight_right, 3 => Icons.turn_right, 4 => Icons.turn_sharp_right, 5 => Icons.u_turn_left,
      6 => Icons.turn_sharp_left, 7 => Icons.turn_left, 8 => Icons.turn_slight_left, 9 => Icons.fork_right, 10 => Icons.fork_left,
      11 => Icons.roundabout_right, 12 => Icons.place, _ => Icons.straight,
    };

String fmtDist(int m) => m < 1000 ? '$m m' : '${(m / 1000).toStringAsFixed(1).replaceAll('.', ',')} km';

/// Mức sóng GPS của xe 0..4 (giống nút sóng GPS trên màn hình xe)
int gpsLevel(BikeMsg? b) {
  if (b == null || !b.valid) return 0;
  if (b.sats >= 8) return 4;
  if (b.sats >= 6) return 3;
  if (b.sats >= 4) return 2;
  return 1;
}

class GpsBars extends StatelessWidget {
  final int level;
  const GpsBars({super.key, required this.level});
  @override
  Widget build(BuildContext context) {
    final on = level >= 3 ? C.ok : level == 2 ? const Color(0xFFCA8A04) : level == 1 ? C.warn : C.line;
    return Row(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.end, children: [
      for (var i = 0; i < 4; i++) Container(width: 5, height: 6.0 + i * 4, margin: const EdgeInsets.only(right: 3),
          decoration: BoxDecoration(color: i < level ? on : C.line, borderRadius: BorderRadius.circular(1.5))),
    ]);
  }
}
