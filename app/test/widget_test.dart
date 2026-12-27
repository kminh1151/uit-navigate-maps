// Thay file mau cua "flutter create" (tham chieu MyApp khong ton tai).
import 'package:flutter_test/flutter_test.dart';
import 'package:smart_mirror/core/protocol.dart';

void main() {
  test('UUID JDY-23 (FFE0/FFE1) khop firmware', () {
    expect(kServiceUuid, '0000ffe0-0000-1000-8000-00805f9b34fb');
    expect(kCharUuid, '0000ffe1-0000-1000-8000-00805f9b34fb');
  });
}
