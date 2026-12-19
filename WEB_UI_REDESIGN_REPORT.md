# Báo cáo redesign dashboard cảnh báo lũ quét

Kiểm thử ngày 19/11/2026 bằng Chromium và Playwright. Bản kiểm kê trước khi sửa nằm trong [WEB_CURRENT_AUDIT.md](WEB_CURRENT_AUDIT.md).

## Giao diện và tệp bàn giao

| Tệp | Thay đổi |
| --- | --- |
| `dashboard/index.html` | Header gọn, năm thẻ kết nối, banner quá hạn, vòng Risk, bốn thẻ cảm biến và bảng lịch sử bốn cột. Xóa hai khối **NGƯỠNG DEMO ĐANG ÁP DỤNG** và **NGUYÊN LÝ ĐÁNH GIÁ NGUY CƠ** trực tiếp khỏi HTML. |
| `dashboard/styles.css` | Hệ màu trạng thái, biến CSS, thẻ và lưới responsive. Đóng góp Risk dùng thanh ngang trên cùng thang 0–100 điểm để so sánh số điểm đóng góp. |
| `dashboard/app.js` | Nối vòng Risk, thanh đóng góp, badge lịch sử và trạng thái cảm biến với dữ liệu hiện có. Bản ghi cũ được đánh dấu khi Gateway quá hạn hoặc Firebase mất kết nối. Khi Firebase ngắt, dashboard tạm ẩn điểm Risk hiện tại và hiển thị lại khi kết nối phục hồi và bản tin còn mới. |

Trên desktop, Risk nằm cạnh bốn thẻ Mưa, Bão hòa đất tương đối, Biến dạng sườn và Mực nước thượng lưu. Đóng góp và lịch sử nằm ngay phía dưới. Trên tablet, Risk chiếm ngang trang và cảm biến xếp hai cột. Trên điện thoại, Risk và cảm biến xếp một cột, năm thẻ kết nối vẫn hiển thị compact ở hai cột.

Bản tin thiếu lượng mưa tích lũy hoặc số lần lật gầu hiển thị `--`. Giá trị 0 có trong bản tin được hiển thị bình thường. Chỉ số bão hòa đất chỉ có phần trăm khi có dữ liệu đã hiệu chuẩn. Khi `/live` trả về rỗng, giao diện xóa các số đo đã hiển thị và đưa Risk về **CHƯA ĐỦ DỮ LIỆU**.

So sánh mã nguồn xác nhận 43 ID JavaScript gốc đều còn, và hàm khởi tạo Firebase, bốn listener, bộ đếm độ trễ, ngưỡng 15 giây, trọng số, nhánh phân loại 40/70 và điều kiện kết nối từng trạm đều khớp với bản gốc. Các ca kiểm thử cũng xác nhận thứ tự, giới hạn 20 bản ghi và bản cập nhật mới của lịch sử. Dashboard dùng Firebase SDK 11.0.2 và icon SVG nội tuyến.

Biểu đồ xu hướng được bỏ qua vì 20 sự kiện Firebase gần nhất chỉ có 4 điểm Risk từ các lần chuyển mức, và thiếu chuỗi mưa hoặc mực nước cho các cửa sổ 1h, 6h và 24h.

## Kết quả trên trình duyệt

| Hạng mục | Kết quả | Bằng chứng |
| --- | --- | --- |
| Web load | PASS | Tải qua máy chủ HTTP cục bộ. HTML, CSS, JavaScript và Firebase SDK tải thành công. |
| Firebase realtime | PASS | Firebase thật mở WebSocket và trả dữ liệu qua hai subscription `/live` và `/history/events` trong lượt đọc trên desktop và mobile. Kiểm thử chỉ đọc ghi nhận 20 bản ghi lịch sử và bản tin Gateway đã quá hạn. |
| Risk cập nhật | PASS | Trên Firebase Emulator, `30 → 50 → 75` đổi lần lượt **AN TOÀN → CẢNH BÁO → NGUY HIỂM** trên cùng trang. Đã thử thêm 39,99 / 40 / 69,99 / 70, Risk dự phòng 52,5 và độ dài vòng theo điểm. |
| Gateway stale | PASS | Bản tin vượt 15 giây hiện banner, xóa vòng điểm và đưa Risk về `--` ngay cả khi không có bản tin mới. |
| Firebase stale | PASS | Ngắt WebSocket trong khi tuổi bản tin còn dưới ngưỡng. Thẻ Firebase chuyển **CHẬM CẬP NHẬT**, banner xuất hiện và Risk cũ được rút khỏi trạng thái hiện tại. Kết nối phục hồi cập nhật giao diện trên cùng trang. |
| N01 và N02 offline | PASS | Thử từng trạm mất kết nối độc lập với bản tin Gateway còn mới. Badge trạm và trạng thái cảm biến tương ứng cập nhật realtime. |
| Gateway và 4G offline | PASS | Thử Gateway mất kết nối và riêng 4G mất kết nối. Các nhánh trạng thái hiển thị đúng. |
| Số liệu còn thiếu | PASS | Thử bản tin rỗng, bản tin bị xóa sau khi đã có số đo, giá trị mưa thiếu và giá trị 0 thực, đất chưa hiệu chuẩn, N02 có cảm biến báo dữ liệu chưa hợp lệ. |
| Lịch sử | PASS | Giữ thứ tự mới nhất trước, truy vấn 20 bản ghi, cập nhật hàng qua realtime và hiển thị đủ **ONLINE**, **OFFLINE**, **SAFE**, **WARNING**, **DANGER** với dữ liệu thử. |
| DOM | PASS | W3C Nu Validator cục bộ và Node báo 0 lỗi cú pháp. Kiểm tra HTML5 xác nhận 66 ID duy nhất và đủ 43 ID JavaScript tra cứu. Các tham chiếu tới tiêu đề ARIA và icon đều hợp lệ. |
| Console | PASS | 0 lỗi console, 0 lỗi Firebase/request/WebSocket, 0 lỗi DOM null và 0 unhandled promise rejection trong các lượt kiểm thử. |

Các ca chuyển mức, mất kết nối và khôi phục dùng dữ liệu thử trên Firebase Realtime Database Emulator v4.11.2. Trình duyệt dùng SDK chính thức và luồng WebSocket. Firebase thật được kiểm tra bằng lượt đọc ban đầu, với bản tin Gateway gần nhất lúc 11:32:58 ngày 19/11/2026 theo giờ Việt Nam. Các ca chuyển mức có kiểm soát chạy trong Emulator.

## Responsive

| Khung nhìn | Risk và cảm biến | Tràn ngang trang | Kết quả |
| --- | --- | --- | --- |
| 1920×1080 | Risk cạnh lưới 2×2 | 0 px | PASS |
| 1366×768 | Risk cạnh lưới 2×2 | 0 px | PASS |
| 1024×768 | Risk toàn chiều rộng, cảm biến 2 cột | 0 px | PASS |
| 768×1024 | Risk toàn chiều rộng, cảm biến 2 cột | 0 px | PASS |
| 390×844 | Risk và cảm biến xếp dọc | 0 px | PASS |

## Ảnh trước và sau

- [WEB BEFORE](WEB_BEFORE.png) — bản HTML, CSS và JavaScript gốc trong khung nhìn 1920×1080.
- [WEB AFTER](WEB_AFTER.png) — dashboard mới trong khung nhìn 1920×1080.
- [WEB AFTER MOBILE](WEB_AFTER_MOBILE.png) — dashboard mới trong khung nhìn 390×844.

Các ảnh dùng cùng kịch bản **CẢNH BÁO 52,5 / 100** và cùng bộ lịch sử minh họa trên Firebase Emulator.

## Chạy và triển khai

Đã chạy dashboard bằng máy chủ HTTP cục bộ. Ba tệp dự án cung cấp không có cấu hình Firebase Hosting nên đợt kiểm thử chỉ dùng máy chủ cục bộ.

```bash
cd dashboard
python -m http.server 8080
```
