# Kiến trúc v6 – chọn vi điều khiển, CAN, bộ nhớ, nguồn, nhiệt

## 1. Hệ thống

```
 Điện thoại (app)                      Node 1 – dưới yên                       Node 2 – tay lái
 ─────────────────                     ──────────────────                      ───────────────────────────
 tìm địa điểm OFFLINE      BLE         ESP32-C3-DevKitM-1        CAN 500k      ESP32-S3 N16R8
 kho bản đồ vùng      ◄──────────►     GY-521 (MPU6050)      ◄═════════════►   màn 4" ST7796S + cảm ứng
 gửi SMS khi SOS                       phát hiện ngã + SOS       cáp Cat5e     thẻ nhớ (bản đồ 80 MB/vùng)
 Wi-Fi chép bản đồ ───────────────────────────────────────────────────────►   GPS NEO-6M 5 Hz (hoặc ATGM336H 10 Hz)
                                       còi dự phòng                            còi chính, quang trở
            12 V sau khóa ──► cầu chì ──► node 1 ──(2 đôi dây của cùng cáp Cat5e)──► node 2
```

- **Dẫn đường hoàn toàn trên node 2**: bản đồ, tìm đường, tính lại đường, vẽ bản đồ đều nằm trên ESP32-S3 + thẻ nhớ. Không có Bluetooth hay 4G nào trong vòng dẫn đường → không có độ trễ truyền.
- **Điện thoại** cũng có bản đồ (cùng gói) để **tìm địa điểm không cần mạng**; chỉ gửi tọa độ điểm đến (1 khung BLE + vài khung CAN, < 0,1 s).
- **2 node nối bằng CAN** (bắt buộc theo đề bài), không còn Bluetooth giữa 2 node.

## 2. Chọn vi điều khiển – tính toán

### 2.1. Node 2 cần gì (số đo từ firmware + mô phỏng)

| Nhu cầu | Con số | Nguồn |
|---|---|---|
| Khung hình 480×320, 16 bit | 300 KB RAM liên tục | 480·320·2 |
| Bộ đệm trang bản đồ | 3 MB (768 trang 4 KB) → 90%+ trang trúng bộ đệm | `PageCache`, navsim |
| Bảng băm tìm đường | 2 × 2¹⁵ × 16 B = 1 MB | `Router` |
| Tính lại đường xấu nhất | 967 nút, 833 trang thẻ nhớ → ~1,1 s | navsim 200 chuyến |
| Truyền 1 khung lên màn | 2.457.600 bit ÷ 40 MHz = **61 ms** | SPI |
| GPS 10 Hz (GGA+GSA+RMC) | ~2,1 KB/s = 18% của UART 115.200 | NMEA |
| Nhận bản đồ mới | 80 MB → Wi-Fi (BLE 4.x chỉ ~10–30 KB/s = >1 giờ) | |
| CAN | bộ điều khiển CAN trong chip (TWAI) | |
| Firmware + font tiếng Việt | 1,18 MB flash | bản build thật |

### 2.2. So sánh các phương án

| Phương án | Node 2 làm được dẫn đường offline? | Node 1 | Giá MCU (shop) | Kết luận |
|---|---|---|---|---|
| 2 × STM32F103 (v5) | **Không**: RAM 20 KB, không PSRAM, không Wi-Fi; khung hình 300 KB và bảng băm 1 MB không thể chứa | được | 2 × 64.980 đ | loại |
| STM32F4 (F407/F411) + STM32F103 | Rất khó: 128–192 KB RAM, không PSRAM → vẽ theo dải, bộ đệm bản đồ ≤ 64 KB (đọc thẻ gấp ~10 lần, tính lại vài giây); không Wi-Fi (phải tháo thẻ chép bản đồ); F411 không có CAN | được (+HC-08 cho BLE) | — | loại |
| **ESP32-S3** + STM32F103 + HC-08 | Có | phải thêm HC-08 (BLE) + ST-Link, 2 bộ công cụ | 192.660 + 64.980 + 120.000 + 44.460 = **422.100 đ** | được nhưng đắt, nhiều linh kiện |
| **ESP32-S3 + ESP32-C3 (chọn)** | **Có** (PSRAM 8 MB, 240 MHz × 2 nhân, Wi-Fi, TWAI) | C3 có sẵn BLE 5 + TWAI, 1 bộ công cụ | 192.660 + 95.000 = **287.660 đ** | **tối ưu: rẻ nhất, ít linh kiện nhất** |
| 2 × ESP32-S3 | Có | thừa sức, mạch to hơn | 2 × 192.660 | không lợi gì thêm |

Bộ nhớ node 2 đã dùng: PSRAM ~4,5 MB / 8 MB (bộ đệm 3 MB + khung hình 0,3 MB + bảng băm 1 MB + vùng nháp 0,13 MB); RAM trong chip: 84 KB tĩnh, còn ~240 KB cho Wi-Fi/TWAI/thẻ nhớ. Node 1: 554 KB flash, 26 KB RAM tĩnh. (Số từ bản biên dịch thật bằng bộ công cụ Espressif.)

**Dự phòng nhiệt (xem mục 5):** firmware tự nhận PSRAM. Nếu dùng **ESP32-S3 N8R2** (chịu 85 °C, PSRAM 2 MB) thì tự giảm bộ đệm còn 0,75 MB và bảng băm 512 KB; mô phỏng 100 chuyến cho kết quả dẫn đường giống hệt, tính lại xấu nhất vẫn ~1 s.

## 3. CAN giữa 2 node

- Vật lý: CAN 2.0A, **500 kbit/s**, 2 module SN65HVD230 (3,3 V), cáp Cat5e: đôi cam = CANH/CANL (xoắn), dây nâu = GND; điện trở 120 Ω ở **mỗi đầu** (đo CANH–CANL khi nối đủ phải ≈ 60 Ω).
- Phần cứng CAN tự gửi lại khi lỗi, tự kiểm CRC-15. Firmware: gửi lại **định kỳ mọi trạng thái** (không cần hỏi lại), heartbeat 5 Hz, khung dài chia mảnh kiểu ISO-TP (tối đa 16 × 7 byte), bus-off tự phục hồi.
- Tải bus đo trong đồng mô phỏng: **58 khung/s, 5,8 kbit/s = 1,2%**. Khung SOS có ID nhỏ nhất (ưu tiên cao nhất) → chờ tối đa 1 khung ≈ 0,25 ms.

| ID | Hướng | Chu kỳ | Nội dung |
|---|---|---|---|
| 0x080 SOS_STATE | N1→N2 | 4 Hz + khi đổi | trạng thái SOS, giây còn lại, lý do, giờ gửi |
| 0x081 SOS_CMD | N2→N1 | khi chạm, 150 ms khi giữ | mức nút SOS cảm ứng, lệnh HỦY / AN TOÀN |
| 0x0F0 / 0x0F1 | N1 / N2 | 5 Hz | heartbeat (mất 1 s → báo mất kết nối) |
| 0x100 IMU | N1→N2 | 25 Hz | tốc độ quay hướng (chạy mù trong hầm) |
| 0x110 / 0x111 / 0x112 | N1→N2 | 5 / 1 / 1 Hz | cảm biến; mã ghép app; giờ |
| 0x200 / 0x201 | N2→N1 | 5 Hz | GPS của xe: vị trí; tốc độ, hướng, sai số, số vệ tinh |
| 0x202 NAV_STAT | N2→N1 | 1 Hz + khi đổi | trạng thái dẫn đường → app |
| 0x300 DEST / 0x301 | N1→N2 / N2→N1 | khi có | điểm đến (nhiều mảnh) / kết quả |
| 0x302 CONTACT | N1→N2 | khi đổi + 10 s | người thân 1 (hiện trên màn SOS) |
| 0x310 / 0x311 / 0x312 | N1→N2 / N2→N1 | khi có / 2 s / 5 s | lệnh bản đồ / trạng thái bản đồ / tên + mật khẩu Wi-Fi |

Đã kiểm: mất 5% khung (nhiễu) vẫn nhận điểm đến; rút cáp CAN → 2 node biết trong 1 s, còi dự phòng dưới yên kêu nếu đang SOS; cắm lại → tự đồng bộ.

## 4. Nguồn

Mỗi node: 12 V sau khóa → **PTC tự phục hồi** → **1N5822** (chống cắm ngược) → **TVS 1.5KE22CA** + tụ 100 µF/35 V → **MP1584** chỉnh 5,0 V → tụ 220 µF/16 V → chân 5V của mạch ESP32 (mạch có LDO 3,3 V riêng).

| | Node 1 | Node 2 |
|---|---|---|
| Tải 5 V (ước tính, đo lại khi lắp) | ~0,1 A (C3 BLE, MPU, CAN) | ~0,35 A thường, ~0,6 A khi Wi-Fi phát + đèn nền 100% |
| Dòng từ 12 V (MP1584 ~88%) | ~0,05 A | ~0,17 A thường, ~0,3 A đỉnh |
| PTC | RXEF110 (1,1 A) | RXEF110 (1,1 A) — ở 60 °C còn giữ ~0,8 A |

Tổng < 0,4 A từ ắc quy (máy phát xe số/tay ga dư hàng chục A). Tắt khóa = cả 2 node tắt, không hao ắc quy.

## 5. Nhiệt – giới hạn thật

| Linh kiện | Nhiệt độ làm việc |
|---|---|
| Màn 4" (MSP4021) | −20…**60 °C** ← giới hạn thấp nhất |
| ESP32-S3-WROOM-1 **N16R8** | −40…**65 °C** (bản R8 dùng PSRAM octal) |
| ESP32-S3 N8R2, ESP32-C3, NEO-6M / ATGM336H, SN65HVD230, MP1584 | −40…85 °C |

Biện pháp: hộp nhựa ABS **trắng** IP65, **mái che nắng** 40 mm (tấm nhựa uốn, không in 3D), chừa khe hở giữa bo mạch và nắp, firmware **giảm đèn nền còn 40% khi nhiệt chip ≥ 70 °C** (≈ 60 °C trong hộp) và **tắt màn ≥ 80 °C** (SOS vẫn chạy, còi vẫn kêu). Đỗ xe giữa trưa nắng gắt: nên tháo màn hoặc che lại.

## 6. Hai kiểu kiểm thử đã chạy

| Kiểm thử | Phạm vi | Kết quả |
|---|---|---|
| `sim/test_core.cpp` | nga xe, SOS, giao thức điện thoại, CAN (đóng gói, nhiều mảnh, 200.000 khung ngẫu nhiên), NMEA ATGM336H, manifest, CRC-32 | 59/59 |
| `sim/v6/cosim_v6.cpp` | app ↔ node 1 ↔ CAN ↔ node 2 trên bản đồ TP.HCM thật: ghép app, chép bản đồ (có file hỏng 1 bit), dẫn đường 19 km, đi sai, ngã xe + hủy cảm ứng, SOS gửi qua app, SOS giữ 3 s, đứt cáp CAN, nhiễu bus 5%, mất GPS, 2 vùng bản đồ + tự đổi vùng + xóa, xóa bản đồ đang dùng, quá nhiệt | 79/79 |
| `sim/nav/navsim.cpp` | 200 chuyến ~2.200 km, 3 kiểu GPS, 4 kiểu đi sai | xem docs/DAN_DUONG.md |
| Biên dịch thật cho chip | arduino-esp32 2.0.17 (ESP-IDF 4.4), LovyanGFX 1.1.16, NimBLE 1.4.2 | node 1: 554 KB; node 2: 1,18 MB, 0 lỗi |
| `app/test/core_test.dart` | giao thức app khớp từng byte với firmware, tìm kiếm offline, CRC, manifest | cần chạy `flutter test` trên máy có Flutter |

Chưa thể kiểm trên phần cứng thật trong môi trường này: thời gian vẽ thực tế, dòng tiêu thụ, sóng GPS ngoài đường. Firmware in nhật ký hiệu năng `[perf]` qua USB để đo khi lắp (xem hướng dẫn lắp đặt, bước kiểm tra).

## 7. Thay linh kiện do hết hàng (23/12)

| Thiết kế ban đầu | Hết hàng ở | Thay bằng | Ảnh hưởng |
|---|---|---|---|
| ESP32-C3 SuperMini | ICDayRoi, Thế Giới IC | ESP32-C3-DevKitM-1 (cùng chip) | Không đổi chức năng. Nạp bằng `pio run -e node1_devkitm`; LED trên mạch là LED RGB. Mạch to hơn, vẫn vừa hộp 85×58 |
| GPS ATGM336H (GPS + BeiDou, 10 Hz) | ICDayRoi, Thế Giới IC | NEO-6M V2 (u-blox, chỉ GPS, 5 Hz, kèm anten gốm) | Firmware tự nhận loại module (gửi cả lệnh PCAS lẫn UBX). Mô phỏng 200 chuyến với 5 Hz + sai số lớn hơn 30 %: phát hiện đi lệch trung vị 3,3 s (ATGM336H: 3,0 s), tính lại nhầm 0,43 / 100 km khi GPS thường, 200/200 chuyến tới đích. Có ATGM336H lại thì thay vào, không phải sửa gì |
| Tụ 220 µF 16 V | ICDayRoi | 220 µF 25 V | Không ảnh hưởng |
