// Màn hình SOS toàn màn hình: nút hủy rất to (người vừa ngã tay run), đồng hồ đếm ngược đồng bộ với màn hình phụ.
import 'package:flutter/material.dart';
import '../core/protocol.dart';
import '../services/controller.dart';
import 'theme.dart';

class SosOverlay extends StatelessWidget {
  final AppController c;
  const SosOverlay({super.key, required this.c});

  @override
  Widget build(BuildContext context) {
    final counting = c.sos == SosState.countdown;
    final total = c.settings.countdownS;
    final first = c.settings.contacts.isNotEmpty ? c.settings.contacts.first : null;
    return Material(
      color: counting ? C.sos : C.ink,
      child: SafeArea(child: Padding(padding: const EdgeInsets.all(24), child: Column(children: [
        const SizedBox(height: 12),
        Text(counting ? 'PHÁT HIỆN NGÃ XE' : c.sos == SosState.sent ? 'ĐÃ GỬI SOS' : 'ĐANG GỬI SOS…',
            style: const TextStyle(color: Colors.white, fontSize: 26, fontWeight: FontWeight.w800, letterSpacing: .5)),
        const SizedBox(height: 8),
        Text(counting ? 'Tin nhắn kèm vị trí sẽ gửi cho người thân khi hết giờ'
                      : 'Người thân${first != null ? ' (${first.display})' : ''} đã nhận vị trí của bạn',
            textAlign: TextAlign.center, style: const TextStyle(color: Colors.white70, fontSize: 16)),
        const Spacer(),
        if (counting) SizedBox(width: 220, height: 220, child: Stack(fit: StackFit.expand, children: [
          CircularProgressIndicator(value: c.sosLeft / total, strokeWidth: 12, color: Colors.white, backgroundColor: Colors.white24),
          Center(child: Text('${c.sosLeft}', style: const TextStyle(color: Colors.white, fontSize: 88, fontWeight: FontWeight.w800))),
        ]))
        else const Icon(Icons.mark_chat_read_outlined, color: Colors.white, size: 120),
        const Spacer(),
        if (counting) ...[
          SizedBox(width: double.infinity, height: 88, child: FilledButton(
            style: FilledButton.styleFrom(backgroundColor: Colors.white, foregroundColor: C.sos,
                shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(22))),
            onPressed: c.cancelSos,
            child: const Text('TÔI ỔN – HỦY', style: TextStyle(fontSize: 26, fontWeight: FontWeight.w800)))),
          const SizedBox(height: 12),
          const Text('hoặc bấm nút SOS trên tay lái', style: TextStyle(color: Colors.white70)),
        ] else ...[
          if (c.lastSmsText != null) Container(padding: const EdgeInsets.all(14), margin: const EdgeInsets.only(bottom: 16),
              decoration: BoxDecoration(color: Colors.white10, borderRadius: BorderRadius.circular(14)),
              child: Text(c.lastSmsText!, style: const TextStyle(color: Colors.white, fontSize: 14, height: 1.4))),
          SizedBox(width: double.infinity, height: 64, child: FilledButton(
            style: FilledButton.styleFrom(backgroundColor: C.ok), onPressed: c.imSafe,
            child: const Text('Tôi đã an toàn', style: TextStyle(fontSize: 20, fontWeight: FontWeight.w700)))),
        ],
      ]))),
    );
  }
}
