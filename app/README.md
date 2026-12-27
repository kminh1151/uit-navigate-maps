# Màn hình phụ xe máy – ứng dụng Android (Flutter)

## Tạo project và build
```bash
flutter create --org vn.edu.uit --project-name smart_mirror --platforms android .
# chép đè lib/, android/app/src/main/AndroidManifest.xml, android/app/src/main/kotlin/ từ thư mục này
flutter pub get
flutter run            # hoặc: flutter build apk --release
```
`minSdkVersion` 23 trở lên (android/app/build.gradle). Cài APK trực tiếp (sideload): Google Play
chỉ cho quyền `SEND_SMS` với ứng dụng SMS mặc định, nên đồ án phát hành dạng APK.
Tên gói giữ `smart_mirror` để máy đã cài bản gương cập nhật đè được, không mất hồ sơ/người thân.

## Vì sao chỉ Android?
iOS không cho ứng dụng tự gửi SMS hay đọc thông báo của app khác. Bản iOS (nếu làm) cần máy chủ gửi SMS
(VD eSMS/SpeedSMS) và dùng Google Maps SDK + Directions API trong app.

## Luồng dữ liệu
- App chỉ nói chuyện với **node 1** (bộ cảm biến dưới yên) qua HC-08 #1, tên Bluetooth `SMIR-xxxx`.
- Google Maps → thông báo dẫn đường → `NavListenerService.kt` → `nav_parser.dart` → BLE → node 1 → Bluetooth 2 node → màn hình phụ
- **Điện thoại để thế nào cũng được** (túi quần, cốp, úp, ngang): không dùng la bàn hay tư thế điện thoại.
  Chỉ dẫn "rẽ trái/phải" của Maps vốn đã là hướng tương đối theo lộ trình; tốc độ lấy từ GPS.
  Riêng chỉ dẫn theo la bàn ("Đi về hướng Đông Bắc…", thường ở đầu lộ trình) được `core/heading.dart` đổi thành
  mũi tên so với **hướng xe đang chạy** do GPS tính từ chuyển động. Xe chưa chạy (chưa biết hướng) thì màn hiện chữ
  "Hướng Đông Bắc (chạy vài mét)" và tự đổi sang mũi tên sau khoảng 8 m.
- GPS (1 Hz) → BLE → node 1 (tự hủy báo động giả khi xe chạy lại; tốc độ hiện trên màn hình phụ)
- Node 1 phát hiện ngã → đếm ngược 30 s (màn hình phụ + app cùng đếm) → gửi `SOS_REQ` → app lấy vị trí + địa chỉ → SMS cho người thân → `SOS_ACK`
- Giao thức điện thoại ↔ node 1 **không đổi** so với bản gương: app cũ chỉ cần cập nhật bộ lọc tên Bluetooth.

## Chế độ trình diễn (không cần phần cứng)
- Trong app: Cài đặt > Trình diễn > bật "Chế độ trình diễn": giả lập màn hình xe đã kết nối, đang dẫn đường, GPS, độ nghiêng; "Thử cảnh báo" chạy đếm ngược SOS nhưng KHÔNG gửi SMS thật.
- Bản build thử: `flutter build apk --release --dart-define=DEMO=true` (bỏ qua màn hình chào, bật sẵn trình diễn).
- Kiểm thử trên máy ảo: tools/pc-scripts (gia-lap-cai.bat, gia-lap-chay.bat, vong-thu.bat + adb-lenh.txt).
