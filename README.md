# uit-navigate-maps

Bản đồ offline cho app **UIT Navigate** (màn hình dẫn đường xe máy, đồ án UIT).

- App tự đọc danh mục: `https://github.com/kminh1151/uit-navigate-maps/releases/latest/download/regions.json`
- Mỗi vùng là 1 file `.zip` (manifest.json + các file .bin). App tải về rồi giải nén thẳng vào thẻ nhớ, thư mục `maps/<mã vùng>/`.
- Tự cập nhật hằng tháng bằng GitHub Actions (`.github/workflows/maps.yml`): tải dữ liệu Việt Nam từ Geofabrik,
  tạo gói 34 tỉnh/thành + TP.HCM nội thành cũ, đăng lên Releases. Chạy tay: tab **Actions > Ban do vung > Run workflow**.

Dữ liệu bản đồ © OpenStreetMap contributors, giấy phép ODbL.
