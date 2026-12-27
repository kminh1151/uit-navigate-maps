// Chạy: flutter test
// Giao thức app <-> node 1 (v6) khớp TỪNG BYTE với firmware C++: các mảng "từ C++" dưới đây do firmware/lib/core/protocol.cpp
// sinh ra (chương trình /tmp/vec trong quá trình kiểm thử), và khung app gửi đã được bộ đọc C++ giải mã đúng.
import 'dart:convert';
import 'dart:typed_data';
import 'package:flutter_test/flutter_test.dart';
import 'package:smart_mirror/core/maps.dart';
import 'package:smart_mirror/core/models.dart';
import 'package:smart_mirror/core/protocol.dart';

List<MirrorMsg> parse(List<int> b) => StreamParser().feed(b);

void main() {
  test('CRC-8 trùng giá trị chuẩn (giống firmware)', () {
    expect(crc8('123456789'.codeUnits), 0xF4);
  });

  test('Frames.dest giống hệt khung C++ đã kiểm (tid 7, UIT)', () {
    final f = Frames.dest(7, 10.87, 106.803, 'Trường ĐH Công nghệ Thông tin');
    expect(f, [0xA5,0x0C,0x30,0x07,0x60,0xA1,0x7A,0x06,0x30,0xD8,0xA8,0x3F,0x00,0x25,0x54,0x72,0xC6,0xB0,0xE1,0xBB,0x9D,0x6E,0x67,0x20,0xC4,0x90,0x48,0x20,0x43,0xC3,0xB4,0x6E,0x67,0x20,0x6E,0x67,0x68,0xE1,0xBB,0x87,0x20,0x54,0x68,0xC3,0xB4,0x6E,0x67,0x20,0x74,0x69,0x6E,0xE6]);
  });

  test('Frames.map xóa vùng "dng" giống khung C++', () {
    expect(Frames.map(MapCmd.delete, 'dng'), [0xA5,0x0D,0x05,0x03,0x03,0x64,0x6E,0x67,0x2E]);
    expect(() => Frames.map(MapCmd.delete, '../x'), throwsArgumentError);
  });

  test('tên điểm đến dài: cắt ≤ 96 byte, không cắt giữa ký tự có dấu', () {
    final f = Frames.dest(1, 10.8, 106.7, 'Đường ' * 40);
    final n = f[12];
    expect(n <= 96, true);
    expect(() => utf8.decode(f.sublist(13, 13 + n)), returnsNormally);
  });

  test('giải mã gói C++: vị trí xe, trạng thái dẫn đường, bản đồ, ACK, Wi-Fi', () {
    final m = parse([
      0xA5,0x84,0x0B,0x60,0xA1,0x7A,0x06,0x30,0xD8,0xA8,0x3F,0x20,0x0E,0x01,0xA4,
      0xA5,0x85,0x08,0x01,0x07,0x2C,0x01,0xBF,0x00,0x28,0x00,0x7C,
      0xA5,0x86,0x08,0x01,0x02,0x00,0x00,0x9C,0x1E,0xA2,0x00,0x92,
      0xA5,0x87,0x02,0x07,0x00,0xEE,
      0xA5,0x88,0x1B,0x01,0x0E,0x4D,0x61,0x6E,0x48,0x69,0x6E,0x68,0x58,0x65,0x2D,0x33,0x46,0x32,0x41,0x0A,0x30,0x39,0x31,0x38,0x32,0x37,0x33,0x36,0x34,0x35,0x95,
    ]);
    expect(m.length, 5);
    final b = m[0] as BikeMsg; expect(b.lat, closeTo(10.87, 1e-9)); expect(b.lon, closeTo(106.803, 1e-9)); expect(b.kmh, 32); expect(b.sats, 14); expect(b.valid, true);
    final n = m[1] as NavStatMsg; expect(n.state, NavState.onRoute); expect(n.maneuver, 7); expect(n.distM, 300); expect(n.remainM, 19100); expect(n.etaMin, 40);
    final s = m[2] as MapStatMsg; expect(s.wifiOn, true); expect(s.nMaps, 2); expect(s.active, 0); expect(s.freeMb, 7836); expect(s.usedMb, 162);
    final a = m[3] as DestAckMsg; expect(a.tid, 7); expect(a.result, DestResult.ok);
    final w = m[4] as WifiMsg; expect(w.on, true); expect(w.ssid, 'ManHinhXe-3F2A'); expect(w.pass, '0918273645');
  });

  test('bộ nhận chịu được gói BLE cắt vụn + rác + sai CRC', () {
    final good = [0xA5,0x87,0x02,0x07,0x00,0xEE];
    final bad = [...good]..[4] ^= 1;
    final p = StreamParser(); final out = <MirrorMsg>[];
    final all = [0x00, 0x13, ...bad, ...good];
    for (var i = 0; i < all.length; i += 3) { out.addAll(p.feed(all.sublist(i, i + 3 > all.length ? all.length : i + 3))); }
    expect(out.length, 1);
    expect(p.crcErrors, greaterThan(0));
  });

  test('chuẩn hóa tiếng Việt giống norm_vi (Python) - cả kiểu gõ tổ hợp', () {
    expect(normVi('Chợ Bến Thành'), 'cho ben thanh');
    expect(normVi('ĐẠI HỌC  Công-nghệ'), 'dai hoc cong nghe');
    expect(normVi('Võ Văn Ngân'), 'vo van ngan');
    expect(normVi('Nguye\u0302\u0303n'), 'nguyen');   // NFD: e + dấu mũ + dấu ngã rời
  });

  test('CRC-32 = zlib.crc32 (màn hình kiểm file bằng cùng thuật toán)', () {
    expect(crc32Update(0, '123456789'.codeUnits), 0xCBF43926);
    expect(crc32Update(crc32Update(0, '12345'.codeUnits), '6789'.codeUnits), 0xCBF43926);
  });

  test('manifest: đọc danh sách file, chặn tên file lạ', () {
    const ok = '{"format":"SMAP","version":1,"id":"hcm","name":"TP. Hồ Chí Minh","osm_date":"2025-12-01","bbox":[10.6,106.5,11,106.9],'
        '"files":[{"name":"seg.bin","size":100,"crc32":4294967295}]}';
    final m = Manifest.parse(ok);
    expect(m.id, 'hcm'); expect(m.files.single.crc32, 0xFFFFFFFF); expect(m.totalBytes, 100);
    expect(() => Manifest.parse(ok.replaceAll('seg.bin', '../a.bin')), throwsFormatException);
  });

  test('tìm kiếm offline trên search.bin tự tạo', () {
    // 2 bản ghi, khóa đã sắp xếp: "cho ben thanh", "vo van ngan"
    final keys = ['cho ben thanh', 'vo van ngan'], disp = ['Chợ Bến Thành', 'Võ Văn Ngân'];
    final blob = BytesBuilder(); final recs = BytesBuilder();
    for (var i = 0; i < 2; i++) {
      final k = ascii.encode(keys[i]), d = utf8.encode(disp[i]);
      final r = ByteData(16)..setUint32(0, blob.length, Endian.little)..setInt32(4, 107725000 + i, Endian.little)
        ..setInt32(8, 1066980000, Endian.little)..setUint8(12, i == 0 ? 1 : 3)..setUint8(13, k.length)..setUint16(14, d.length, Endian.little);
      recs.add(r.buffer.asUint8List()); blob..add(k)..add(d);
    }
    final h = ByteData(12)..setUint32(4, 1, Endian.little)..setUint32(8, 2, Endian.little);
    final bytes = Uint8List.fromList([...ascii.encode('SMSR'), ...h.buffer.asUint8List().sublist(4), ...recs.toBytes(), ...blob.toBytes()]);
    final idx = SearchIndex(bytes);
    final r = idx.search('ben thanh');
    expect(r.single.name, 'Chợ Bến Thành'); expect(r.single.lat, closeTo(10.7725, 1e-6));
    expect(idx.search('Võ văn').single.kind, 3);
    expect(idx.search('x'), isEmpty);
  });

  test('mẫu tin nhắn SOS đúng đề bài', () {
    final s = Settings()..userName = 'Nguyễn Văn A';
    final m = s.sosMessage(address: '97 Võ Văn Ngân', lat: 10.85, lng: 106.77);
    expect(m.startsWith('Anh Nguyễn Văn A có khả năng đang gặp tai nạn tại vị trí 97 Võ Văn Ngân'), true);
    expect(m.contains('https://maps.google.com/?q=10.850000,106.770000'), true);
  });
}
