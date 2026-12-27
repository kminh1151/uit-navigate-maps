# Nhật ký 4 quy trình – bản v5 (CAN → Bluetooth, gương → màn hình phụ)

Luật chạy: mỗi quy trình phải đạt mới qua bước sau; **sau mỗi quy trình đều chạy lại QT1** (`python3 tools/realism_check.py`).
Nếu QT1 hỏng ở bất kỳ bước nào → sửa rồi chạy lại từ QT1.

| Vòng | Quy trình | Kết quả | Việc phải sửa |
|---|---|---|---|
| 1 | QT1 – thực tế + tối ưu linh kiện | Chọn: STM32F103C8T6 cho cả 2 node (node 2 bỏ RCT6 vì màn HMI tự vẽ giao diện), 3 HC-08 ra chân, màn TJC4827T143 4.3" UART, bỏ 2 SN65HVD230 + điện trở 120 Ω + cáp CAN, bỏ khối 4G tùy chọn | — |
| 1 | QT2 – lập trình | `link_proto`, `hc08`, `hmi`, `screen`, viết lại `display_node`, 2 `main.cpp` | Khung bị từ chối trước nhịp tim → gửi HB trước; tên `t_speed` bị cắt "32..." → font 1 |
| 1 | QT1 chạy lại | 30/32 | **Tràn bộ đệm HC-08 91 B** khi SOS dồn dữ liệu; **quỹ dư sóng 5,8 dB** (< 6 dB) |
| 2 | QT2 sửa | Chế độ yên lặng 700 ms (`LINK_QUIET_MS`): khi SOS chỉ gửi nhịp tim + SOS | — |
| 2 | QT1 sửa | Quy định vị trí: node 1 ở **đầu** cốp, ăng-ten quay về đầu xe (che chắn 20 dB thay vì 25 dB) + bắt buộc đo RSSI ≥ −85 dBm khi lắp | — |
| 2 | QT1 chạy lại | 32/32 | — |
| 2 | QT3 – giả lập | 755/755 kiểm thử, 29/29 kịch bản (bản v4) | V2 đổi giao diện 32 lần khi qua hàng cây → lọc thông thấp 2 s + giữ 5 s → đúng 1 lần |
| 3 | QT1 chạy lại | 33/33 | — |
| 3 | QT4 – đường phố + thời tiết VN | Thêm V1 nóng 72 °C, V2 hàng cây/chiều tối, V3 ngập + ổ gà, V4 mưa chạm nhầm, V5 nhiễu 2,4 GHz; thiết kế hộp có mái che 45 mm, nghiêng 15°, phim AG, lỗ thoát nước | Mái che tính sai khi nắng thấp hơn góc nghiêng (trả 100 % thay vì 0 %) → sửa công thức |
| 3 | QT1 chạy lại | **35/35** (thêm kiểm tra bóng mái che + vừa hộp) | — |
| 3 | Kiểm tra đồng bộ toàn đồ án | **134/134** | Dọn hết dấu vết CAN / JDY-23 / SSD1963 / RCT6 / "gương" |
| 4 | QT2 – sửa app (09/12) | Câu hỏi: "có phải luôn chĩa đầu điện thoại theo hướng xe chạy?" → Không. Thêm `core/heading.dart`: hướng xe lấy từ GPS (course over ground), đổi chỉ dẫn la bàn "Đi về hướng Đông Bắc" thành mũi tên tương đối | Bản cũ hiện "đi thẳng" cho mọi câu "đi về hướng…", sai khi xe đang quay hướng khác |
| 4 | QT3 → QT1 | Bộ đọc chỉ dẫn + hướng xe: 28/28 (node `sim/test_nav_parser.mjs`); kiểm thử lõi 755/755; QT1 35/35; đồng bộ 134/134 | — |
| 5 | Rà soát trước khi mua (21/12) | Danh sách mua là bản PCB nhưng chưa có Gerber → thêm **bản Blue Pill + mạch đục lỗ** (`tools/bom_bluepill.py` → `hardware/bom_bluepill.csv`): bỏ 48 linh kiện Blue Pill có sẵn, SMD → loại cắm | **R1 22 Ω 0805 (0,125 W) chịu 0,94 W trong ~5 phút mỗi lần bật khóa → cháy**: đổi 22 Ω 2 W + thêm kiểm tra QT1. **Đế HC-08 ghi VCC 3,6–6 V** mà đang cấp 3V3 → chuyển sang ray V5. Thêm thẻ microSD (thiếu), sửa ghi chú CP2102 |
| 5 | QT1 + đồng bộ | QT1 **38/38**; đồng bộ **138/138** (thêm 4 mục bản Blue Pill); siêu tụ vẫn giữ 128 s | — |
| 6 | Chốt danh sách mua (22/12) | Yêu cầu: mọi món mua ở ICDayRoi hoặc Thế Giới IC. Hai shop không có siêu tụ dùng được (Thế Giới IC hết 1F/1,5F/5F, chỉ còn 500F 35×60 mm; ICDayRoi chỉ có 0,22F; loại đồng xu 5,5V có ESR hàng chục Ω, không chịu nổi 68 mA) → **bỏ khối siêu tụ giữ điện**: bỏ SC1, SC2, R1, R2, R3, D3, D4; buck node 1 nối thẳng V5 (chỉnh 5,0 V) | Giới hạn đã chấp nhận: ngã mà đứt dây 12 V thì node 1 tắt, không gửi SOS. Kịch bản S13 đổi kỳ vọng thành "node 1 tắt, không báo nhầm đã gửi" |
| 6 | QT3 → QT1 + đồng bộ | Giả lập v4 **29/29**, kiểm thử lõi 755/755; QT1 **37/37** (nhóm "Siêu tụ" thay bằng "Mất nguồn"); đồng bộ **138/138** | — |
| 7 | Rà tương thích điện (22/12) | Thêm nhóm QT1 "Tương thích" (14 mục): xung sau TVS 25,2 V ≤ 28 V của MP1584; đế HC-08, màn TJC, GY-521, chân 5V/VBAT của Blue Pill đều trong dải; chân không chịu 5 V chỉ nhận mức 3,3 V; ray 3,3 V ≤ 100 mA cho ổn áp Blue Pill. Không trùng chân với Blue Pill (PA11/PA12 USB, PC13 LED, PC14/15 thạch anh, PB2 BOOT1) | **S8050 (25 V) sát xung 25,2 V ở Q3 đóng LED 12 V** → đổi cả 3 transistor sang 2N2222A (40 V, cùng chân E-B-C). Thiếu dây mát cho hộp cảm biến → dây 2 lõi 1,5 m. QT1 **51/51**, đồng bộ 138/138 |

## Số liệu chốt
* Điện từ ắc quy 12 V (sau khóa điện): node 1 **24,8 mA** thường / 41,6 mA xấu nhất; node 2 **104 mA** / 176 mA; tổng **1,6 W** / 2,7 W. Tắt khóa: 0 mA.
* Mất dây 12 V: node 1 tắt ngay (đã bỏ siêu tụ giữ điện, 22/12). RTC vẫn giữ giờ bằng siêu tụ 0,22 F khi tắt khóa.
* Bluetooth 2 node: 145 B/s (≈ 11 % khả năng), trễ ≤ 102 ms, SOS lên màn ≤ 60 ms, 0 tràn bộ đệm; quỹ dư sóng 10,8 dB.
* Dưới nắng gắt: tương phản 3,5 : 1 (đạt ISO 15008 ≥ 3 : 1) nhờ mái che + phim nhám + nền trắng chữ đen; không mái che chỉ 1,3 : 1.
* Mái che 45 mm: che kín 100 % khi mặt trời cao ≥ 66°; giữa trưa tháng 12 ở TP.HCM (thấp nhất 55,8°) vẫn che 72 %.
* Chi phí bản Blue Pill + mạch đục lỗ (mua để làm ngay, đủ ở ICDayRoi + Thế Giới IC + tiệm in 3D/tiệm xe): **1.777.080 đ**. Bản mạch in: 1.888.508 đ (điện tử 1.075.048 đ + cơ khí 813.460 đ, gồm PCB 240.000 đ).

---

# Bản v6 (22–23/12): bản đồ offline trên màn hình, ESP32 + CAN, toàn cảm ứng

| Vòng | Việc | Kết quả | Việc phải sửa |
|---|---|---|---|
| 8 | Chọn vi điều khiển | Node 2 cần khung hình 300 KB + bộ đệm bản đồ 3 MB + bảng tìm đường 1 MB + Wi-Fi + CAN → ESP32-S3 N16R8; node 1 ESP32-C3 (BLE + CAN trong chip). Rẻ hơn phương án S3 + Blue Pill + HC-08 + ST-Link 134.440 đ | STM32F103/F4 loại (RAM, không PSRAM, không Wi-Fi) |
| 8 | Bản đồ | OpenStreetMap, hồ sơ xe máy VN, cấm rẽ theo giờ, CH có lõi; TP.HCM 80 MB, tự kiểm 300 truy vấn sai 0 | — |
| 9 | Firmware + app | CAN 500 kbit/s (tải 1,2 %), kho bản đồ Wi-Fi có CRC + nối tiếp, app tìm offline + kho 11 vùng | Node 2 dùng 218 KB RAM tĩnh → dời sang PSRAM (còn 84 KB); bộ đệm trang không trả file khi đổi vùng → `reset()` |
| 9 | Đồng mô phỏng | 79/79, kiểm thử lõi 59/59 | Đích so sai (điểm chiếu thay vì điểm thật); giờ gửi SOS lệch → dùng giờ GPS node 2 |
| 10 | Dẫn đường 200 chuyến | Trước sửa: phát hiện lệch trung vị 6,1 s / 27 m, 119/120 tới đích | Điểm neo dead-reckoning trôi 10–70 m khi đa đường → báo nhầm |
| 10 | Sửa dẫn đường | Odometer Doppler (trung vị điểm neo) + xác nhận hình dạng hướng (> 18° trên 6 m) + luật rẽ nhầm so hướng đi ra của tuyến: **2,4–3,0 s trung vị**, 200/200 tới đích, báo nhầm 0,08/100 km (GPS thường) | — |
| 11 | Biên dịch thật | arduino-esp32 2.0.17: node 1 554 KB, node 2 1,18 MB; bản N8R2 cũng biên dịch được | — |
| 11 | Chốt | Danh sách mua v6 1.470.596 đ (ICDayRoi 981.500, Thế Giới IC 429.096, thẻ nhớ ước 60.000), hướng dẫn lắp đặt, trang tổng quan | Chưa chạy trên phần cứng thật; app chưa biên dịch (môi trường không có Flutter) |
| 12 | Kiểm hàng (23/12) | ESP32-C3 SuperMini, ATGM336H, tụ 220 µF 16 V hết hàng → ESP32-C3-DevKitM-1, NEO-6M V2, tụ 220 µF 25 V; thêm header đực (thiếu chân cắm dây màn); bỏ anten GPS rời (NEO-6M có sẵn). Danh sách mua 1.258.237 đ | Firmware: tự nhận GPS (PCAS + UBX), bản dựng `node1_devkitm`; kiểm thử lõi 63/63 |
| 12 | Bản đồ cả nước | 34 tỉnh/thành + gói TP.HCM nội thành cũ; app tìm gói theo tên địa điểm (Nominatim khi có mạng, tên tỉnh cũ / nơi nổi tiếng khi không mạng), chỉ tải khi có Wi-Fi; màn hình lật trang danh sách bản đồ (tối đa 12 gói) | Dựng thử gói TP.HCM bằng pipeline mới: 1 phút 36 giây, tự kiểm 300 truy vấn sai 0 |
