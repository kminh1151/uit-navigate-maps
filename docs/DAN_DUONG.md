# Màn hình tự tính đường và tự tính lại đường khi đi lệch (v6)

Mọi thứ trong tài liệu này chạy **trên chính màn hình (node 2, ESP32-S3)**, bằng bản đồ trên thẻ nhớ và GPS của xe.
Không cần điện thoại, không cần 4G, không qua Bluetooth. Điện thoại chỉ dùng để chọn điểm đến (cũng tìm offline) và chép bản đồ.

Mã nguồn: `firmware/lib/nav/` (router, navigator), dữ liệu: `tools/mapgen/`. Kiểm thử: `sim/nav/navsim.cpp` (200 chuyến, ~2.200 km trên bản đồ TP.HCM thật), `sim/v6/cosim_v6.cpp` (toàn hệ thống).

---

## 1. Bản đồ trên thẻ nhớ được chuẩn bị thế nào

| Bước | Làm gì | Vì sao |
|---|---|---|
| Dữ liệu | OpenStreetMap (Geofabrik, cập nhật hằng tháng bằng GitHub Actions) | Nguồn bản đồ mở duy nhất được phép chép vào thiết bị; TP.HCM có đủ đường hẻm, một chiều, cấm rẽ, đèn tín hiệu |
| Lọc cho **xe máy** | Bỏ cao tốc, đường cấm xe máy (`motorcycle=no`), làn ô tô riêng; giữ hẻm (`service`), xét `oneway:motorcycle` | Tuyến phải đi được bằng xe máy ở Việt Nam |
| Chi phí | Thời gian chạy theo loại đường + 15 s mỗi đèn đỏ + chi phí rẽ: phải 3 s, trái 8 s, gắt 12–15 s, quay đầu 30 s | Tuyến "nhanh và dễ đi", không chỉ ngắn nhất |
| Cấm rẽ | Cấm qua 1 nút và qua 1 đoạn đường; bỏ qua cấm có `except=motorcycle`; cấm **theo giờ** chia thành ô 15 phút (672 ô/tuần) | Đúng luật tại thời điểm đi |
| Đồ thị theo **cung** | Mỗi nút đồ thị = một chiều của một đoạn đường; cạnh = rẽ từ cung này sang cung kia (có chi phí rẽ) | Biểu diễn được cấm rẽ và chi phí rẽ chính xác |
| Contraction Hierarchies có "lõi" | Đánh số độ quan trọng, thêm đường tắt; nút dính luật theo giờ giữ ở lõi | Tìm đường trên ~530.000 cung chỉ phải duyệt ~800 nút; kết quả đúng với mọi khung giờ |
| Tự kiểm | Sau khi tạo: so 300–2.000 truy vấn ngẫu nhiên với Dijkstra đầy đủ | Kết quả TP.HCM: **sai 0** |

Gói TP.HCM: 80 MB trên thẻ (32 MB khi tải), 289.567 đoạn đường, 1.566 luật cấm rẽ, 2.443 đèn tín hiệu, 70.693 mục tìm kiếm.

## 2. Tính đường lần đầu

1. Tìm các đoạn đường gần vị trí xe (bán kính theo sai số GPS) và gần điểm đến.
2. Chấm **khả năng** cho mỗi đoạn gần xe: khoảng cách + lệch hướng so với hướng Doppler của GPS. Chọn đoạn xe **đang đi**, không phải đoạn cho tuyến ngắn nhất.
3. Tìm **ngược toàn phần** từ điểm đến (giữ lại trong RAM), rồi tìm xuôi từ xe. Đã có phần ngược, các lần tính lại sau chỉ cần tìm xuôi.
4. Mở các đường tắt ra thành tuyến thật, tạo chỉ dẫn tiếng Việt: rẽ trái/phải/chếch/gắt, giữ làn, vòng xoay lối ra thứ mấy, quay đầu, tên đường.

Thời gian ước tính trên ESP32-S3 (mô hình 4 µs/nút, 0,8 µs/cạnh, 1,3 ms mỗi trang 4 KB đọc từ thẻ): lần đầu ~1–2 s, **tính lại: trung vị khoảng 30 ms, 90% dưới 0,33 s, chậm nhất khoảng 1,2 s**. Firmware in số đo thật qua cổng USB (`[perf] tinh lai duong: … ms`).

## 3. Mỗi lần có vị trí GPS (10 lần/giây), màn hình làm gì

```
GPS (RMC+GGA) ─► lọc vị trí theo Doppler ─► chiếu lên tuyến ─► 5 dấu hiệu lệch ─► kết luận? ─► TÍNH LẠI
                                │                                   ▲
                                └─► odometer Doppler + điểm neo ────┘ (chặn báo nhầm do đa đường)
```

### 3.1. Lọc vị trí
GPS báo vận tốc Doppler (tốc độ + hướng) chính xác hơn tọa độ rất nhiều. Bộ lọc dự đoán vị trí kế tiếp từ vận tốc; điểm nhảy xa dự đoán bị coi là **ngoại lệ** (đa đường ở khu nhà cao tầng). Nếu lệch kéo dài quá 10 s thì chấp nhận (có thể là lệch thật).

### 3.2. Chiếu lên tuyến
Tìm điểm gần nhất trên tuyến trong cửa sổ [s − 40 m, s + tầm nhìn], có phạt lệch hướng 40·(1 − cos Δ)/2 m. `s` là quãng đã đi trên tuyến, **không bao giờ lùi** (tránh nhảy ngược khi GPS nhiễu).

### 3.3. Odometer Doppler (mới ở v6, chống đa đường)
Cứ mỗi giây xe **chắc chắn** trên tuyến, lưu một điểm neo (vị trí trên tuyến, quãng đường Doppler lúc đó). Vị trí dọc tuyến theo Doppler `sDR` = **trung vị** của (vị trí neo + quãng Doppler đi thêm) trên các điểm neo trong 40 s. Một đợt đa đường (3–12 s) chỉ làm hỏng vài điểm neo, trung vị vẫn đúng. `sDR` cho biết xe **đã thật sự qua ngã rẽ hay chưa**, kể cả khi tọa độ GPS bị đẩy lệch 30–40 m.

### 3.4. Sáu dấu hiệu lệch tuyến

| # | Dấu hiệu | Điều kiện (ngưỡng thật trong `NavParams`) | Bắt được trường hợp |
|---|---|---|---|
| 1 | **Rẽ nhầm ngay tại ngã rẽ** | Xe đã vào nhánh khác ≥ 10 m; `sDR` xác nhận đã qua ngã rẽ ≥ 10 m; hướng Doppler khớp nhánh sai (< 30°) và **gần nhánh sai hơn hướng tuyến đi ra ít nhất 15°**; nhánh khác hướng tuyến > 25° | Bỏ lỡ chỗ rẽ, rẽ nhầm phía — nhanh nhất |
| 2 | **Bằng chứng tích lũy** | Tỷ lệ khả năng (tuyến so với đoạn đường khác gần nhất) cộng dồn theo **mỗi 5 m đi được**, không theo số lần đọc GPS; vượt 6 điểm, cách tuyến ≥ 12 m (và ≥ 1,5σ), đã đi xa tuyến ≥ 25 m, **và hình dạng đường đi khác tuyến** (xem 3.5) | Rẽ sớm, đường nhỏ tách dần |
| 3 | **Đi ngược chiều** | Hướng Doppler ngược tuyến > 130°, cách tuyến < 30 m, **không có đoạn tuyến nào gần xe cùng chiều**, tích lũy 20 m | Quay đầu giữa đường |
| 4 | **Quá xa** | Cách tuyến > 60 m sau ≥ 10 m đi, không phải ngoại lệ, có xác nhận hình dạng (hoặc > 90 m) | Mọi trường hợp còn lại |
| 5 | **Dừng lâu trên cầu vượt** | Tuyến đi trên cầu vượt nhưng xe đứng yên > 8 s (cầu vượt không có đèn đỏ) và có đường bên dưới gần đó → cộng thêm bằng chứng | Nhầm cầu vượt với đường dưới (GPS không phân biệt được tầng) |
| 6 | **Lạc (mới, 23/12)** | Hướng Doppler không khớp đoạn tuyến nào suốt ≥ 60 m đi, xe cách tuyến > 12 m | Bỏ lỡ lối ra rồi chạy vòng quanh bùng binh: xe luôn trong 60 m quanh tuyến nên dấu hiệu 4 không bắt được (mô phỏng từng có 1 chuyến chạy vòng 13 phút không báo) |

### 3.5. Xác nhận bằng **hình dạng đường đi** (chìa khóa chống báo nhầm)
Đa đường chỉ **dịch** tọa độ, không làm đổi **hướng** Doppler. Xe rẽ nhầm thật thì hướng Doppler không còn khớp với **bất kỳ đoạn tuyến nào** quanh vị trí `sDR` (từ `sDR − 30 m` tới `+50 m`).
- Lệch hướng > 18° liên tục ≥ 6 m → **hình dạng khác tuyến** → cho phép kết luận ngay.
- Lệch "chỉ dịch ngang, cùng hướng" (đa đường, hoặc đường song hành sát bên như Phạm Văn Đồng, Võ Văn Kiệt) → phải kéo dài **≥ 14 s** (lâu hơn một đợt đa đường) mới kết luận.

### 3.6. Những lúc KHÔNG xét lệch
- **3 s và 25 m xe đã chạy** (đo bằng odometer Doppler) sau mỗi lần tính lại, chờ xe đi vào tuyến mới. *Sửa 23/12:* trước đây 25 m tính theo tiến độ **trên tuyến mới**; nếu tuyến mới sai thì tiến độ đứng yên và màn hình không bao giờ báo lệch lại được (đồng mô phỏng bắt được: xe chạy xa tuyến mới 90 m mà không tính lại).
- Hai lần tính lại cách nhau tối thiểu 2 s.
- **Mất GPS** (hầm Thủ Thiêm, gầm cầu, dưới mái che): chạy mù theo tuyến bằng tốc độ cuối + con quay của node 1 (gửi qua CAN 25 lần/giây) tối đa 30 s, không kết luận lệch; có GPS lại thì khởi tạo lại bộ lọc.
- **Chỉ đi được bằng đường tắt rồi nhập lại đúng tuyến** (vd. bỏ qua một vòng xoay): không tính lại, tiếp tục dẫn.

## 4. Khi đã kết luận lệch: tính lại thế nào

1. **Chọn điểm xuất phát = đoạn đường xe ĐANG ĐI**, không phải đoạn gần nhất:
   - khả năng = khoảng cách + 1,5 × phạt lệch hướng Doppler,
   - +6 m nếu đoạn không nối với ngã rẽ nào của tuyến cũ trong 400 m,
   - +15 m nếu **không thể tới** từ ngã rẽ xe vừa đi qua (tìm theo chiều rộng từ các ngã rẽ trong [s − 200, s + 40]).
   - *Mới 23/12:* nếu xe đang ở sát **cuối** một đoạn (còn < 8 m) mà có đoạn nối tiếp ngay sau ngã rẽ đó, cùng hướng xe, điểm gần bằng → ưu tiên đoạn nối tiếp (+4 m cho đoạn trước). Vị trí GPS đã lọc trễ vài mét, nên xe gần như chắc đã qua ngã rẽ; trước đây tuyến mới có thể bắt "rẽ trái sau 19 m" ngay chỗ xe vừa đi qua.
   Chỉ giữ các ứng viên kém nhất 4 m so với tốt nhất; mỗi mét kém hơn cộng 6 s vào chi phí (thuật toán vẫn có thể chọn ứng viên kém hơn nếu tuyến từ đó tốt hơn hẳn).
2. **Chỉ tìm xuôi** từ xe tới tập nút đã tìm ngược sẵn (bước 2.3) → thường vài chục ms.
3. Nếu tuyến duy nhất bị **cấm theo giờ** chặn: tính lại bỏ qua luật theo giờ và **hiện cảnh báo vàng** "Có đường cấm theo giờ: đang bỏ qua".
4. Dạng không tới được (xe ngoài đường trên bản đồ, đích trong khu kín): báo trên banner, **thử lại mỗi 5 s**.
5. Tuyến mới đi ngay: banner chỉ dẫn mới, thông báo "Đã tính lại đường", **3 tiếng bíp ngắn**. Tính lại liên tiếp trong 10 s (sửa điểm xuất phát) thì cập nhật **im lặng**, không bíp lại.

## 5. Người lái thấy và nghe gì

| Lúc | Màn hình | Còi |
|---|---|---|
| Còn ~max(150 m, 12 s đi) tới chỗ rẽ | Mũi tên + khoảng cách + tên đường | 1 tiếng |
| Còn ~max(40 m, 4 s đi) | (giữ nguyên, tự phóng to bản đồ) | 2 tiếng |
| Vừa qua chỗ rẽ, chưa chắc đã rẽ đúng | **"Ngay đây"** + chỉ dẫn cũ, giữ tới khi xe chạy thêm 15 m đúng hướng tuyến (*mới 23/12*; trước đây banner nhảy ngay sang chỉ dẫn kế tiếp dù xe đã bỏ lỡ chỗ rẽ) | — |
| Đã tính lại | "Đã tính lại đường", tuyến mới | 3 tiếng ngắn |
| Mất GPS | Nhãn đỏ "Mất GPS - đang chạy theo tuyến" | — |
| Tới nơi (< 15 m) | "Đã tới" | 1 tiếng dài |

## 6. Kết quả kiểm thử (mô phỏng vòng kín trên bản đồ TP.HCM thật)

Mô phỏng: 200 chuyến ngẫu nhiên trong nội thành (Q1, Q3, Q5, Q10, Bình Thạnh, Phú Nhuận, Gò Vấp, Tân Bình, Thủ Đức…), ~2.350 km. Người lái mô phỏng chạy theo tuyến của thiết bị, dừng đèn đỏ ngẫu nhiên (45% ngã có đèn, 5–45 s), và cố tình đi sai một lần. GPS mô phỏng có sai lệch trôi chậm (3,5 m), nhiễu trắng theo HDOP, **đa đường 15–40 m trong 3–12 s ở khu nhà cao tầng Q1/Q3**, mất sóng ngẫu nhiên 2–15 s. Từ 23/12 mỗi chuyến có hạt giống ngẫu nhiên riêng, nên hai phiên bản firmware được so trên **đúng cùng 200 kịch bản**.

**Phát hiện đi lệch** (trung vị \| 90% số lần, tính từ lúc rời tuyến):

| Kiểu đi sai | GPS 10 Hz thường | Đa đường nặng | GPS 1 Hz |
|---|---|---|---|
| Bỏ lỡ chỗ rẽ (đi thẳng) | 2,2 s / 12 m \| 11,2 s / 70 m | 2,4 s / 12 m \| 9,0 s / 48 m | 3,4 s / 17 m \| 7,1 s / 48 m |
| Rẽ nhầm phía | 2,5 s / 12 m \| 6,4 s / 26 m | 2,3 s / 13 m \| 6,7 s / 34 m | 3,7 s / 17 m \| 7,0 s / 32 m |
| Rẽ sớm 1 ngã | 2,7 s / 12 m \| 14,8 s / 71 m | 2,3 s / 11 m \| 2,9 s / 17 m | 3,1 s / 15 m \| 5,3 s / 29 m |
| Quay đầu giữa đường | 7,3 s / 19 m \| 16,2 s / 73 m | 7,8 s / 19 m \| 9,8 s / 43 m | 7,8 s / 20 m \| 11,0 s / 39 m |

(Quay đầu chậm hơn vì gồm cả 2 s dừng xe để quay và quãng tăng tốc lại. Các lần chậm 10–15 s phần lớn là đường mới tách dần khỏi tuyến, chạy song song sát tuyến một đoạn.)

| Chỉ số | GPS 10 Hz thường | Đa đường nặng | GPS 1 Hz |
|---|---|---|---|
| Số chuyến / km | 120 / 1.391 km | 40 / 495 km | 40 / 467 km |
| Phát hiện mọi lần đi sai | 96/96 | 32/32 | 31/32 (1 lần người lái tự quay lại tuyến trước khi cần báo) |
| Tính lại **nhầm** khi đang đi đúng | 1 lần (0,07 / 100 km) | 13 lần (2,63 / 100 km) | 1 lần (0,21 / 100 km) |
| Tới đích | 120/120 | 40/40 | 40/40 |
| Tính lại mất (ước tính ESP32-S3) | trung vị ~30 ms, 90% < 0,33 s, chậm nhất ~1,2 s | | |

Cùng 200 kịch bản, bản trước các sửa ngày 23/12: phát hiện giống hệt (lần lệch đầu tiên không đổi), nhưng tính lại nhầm khi đa đường 15 lần (bản mới 13), tính lại dây chuyền 19 lần (bản mới 15). Bản mới còn bắt được trường hợp chạy vòng bùng binh và trường hợp tuyến mới sai.

**Giới hạn còn lại (nói thật):**
- Đường **song hành sát nhau < 15 m, cùng hướng** (đường chính và đường gom): GPS dân dụng không phân biệt được → cần ~14 s đi tiếp mới chắc chắn. Khi hai đường tách hướng thì phát hiện ngay.
- Đa đường **liên tục** nhiều phút ở khu cực dày nhà cao tầng có thể gây tính lại nhầm (~2,6 lần/100 km trong mô phỏng khắc nghiệt). Mỗi lần nhầm chỉ làm tuyến được tính lại từ đúng chỗ xe, không dẫn sai đường.
- Chất lượng tuyến phụ thuộc OpenStreetMap: đường mới mở / biển cấm mới có thể chưa có. Bản đồ tự cập nhật hằng tháng; sửa lỗi trực tiếp trên openstreetmap.org.

## 7. Bảng tham số (firmware/lib/nav/navigator.h)

| Tham số | Giá trị | Ý nghĩa |
|---|---|---|
| `evidenceTrip` | 6 | điểm bằng chứng để kết luận |
| `minOffDist` | 12 m | phải cách tuyến ít nhất (và ≥ 1,5σ) |
| `minOffTravel` | 25 m | quãng phải đi khi đang xa tuyến |
| `missedTurnAlong` | 10 m | đã vào nhánh sai bao xa |
| `wrongWayDist` | 20 m | đi ngược chiều bao xa |
| `farDist` | 60 m | xa tuyến chắc chắn lệch |
| `headMisDeg` / `headMisDist` | 18° / 6 m | hình dạng đường đi khác tuyến |
| `shiftOnlyTime` | 14 s | lệch kiểu dịch ngang cùng hướng phải kéo dài |
| `graceTime` / `graceDist` | 3 s / 25 m xe đã chạy | không xét lệch ngay sau khi tính lại |
| `lostShapeDist` | 60 m | hình dạng khác tuyến liên tục bấy nhiêu + xa tuyến → lạc |
| `holdConfirmDist` | 15 m | giữ chỉ dẫn vừa qua ("Ngay đây") tới khi xe chạy bấy nhiêu đúng hướng |
| `minRerouteGap` | 2 s | giãn cách 2 lần tính lại |
| `maxDeadReckon` | 30 s | chạy mù theo tuyến khi mất GPS |
