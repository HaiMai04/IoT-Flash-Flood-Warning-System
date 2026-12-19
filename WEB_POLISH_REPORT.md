# === WEB POLISH REPORT ===

**PASS** — Kiểm thử ngày 19/11/2026 bằng Chrome và Playwright trên dashboard phục vụ từ thư mục `web`.

## Phạm vi chỉnh sửa

| Tệp | Thay đổi |
| --- | --- |
| [`web/index.html`](web/index.html) | Đưa độ bão hòa đất lên dòng chính, cùng cỡ chữ với Cường độ mưa, ΔTilt và Mực nước. Trong bản tin thử, `0,0 %` chuyển từ 13 px lên 37 px ở desktop và 26 px ở mobile. ADC `2360` chuyển xuống dòng phụ 13 px. Hai DOM ID được giữ nguyên. |
| [`web/styles.css`](web/styles.css) | Nền Risk đổi từ `#0d1d31` sang navy `#1b3047`. Cân lại màu viền, phần ngữ cảnh và vòng gauge. Giữ bố cục, gauge và màu badge theo mức Risk. Chữ chính trên nền Risk đạt tỷ lệ tương phản 12,47:1. |
| [`web/styles.css`](web/styles.css) | Khi banner stale hiện, badge **CHẬM CẬP NHẬT** trong sensor card dùng nền nhạt hơn, padding giảm từ `4px 7px` xuống `3px 6px` và chấm giảm từ 6 px xuống 4 px. Chữ badge giữ cỡ 10 px và đạt tương phản 5,58:1. Banner toàn hệ thống vẫn là cảnh báo chính. |

`web/app.js` khớp từng byte với bản gốc. Điều này giữ nguyên nguồn `n1.soilWetness`, kiểm tra hiệu chuẩn, Risk Engine, ngưỡng, trọng số, stale, trạng thái kết nối và các Firebase listener. Schema Firebase và cấu hình Hosting được giữ nguyên.

## Kết quả trên trình duyệt

| Hạng mục | Kết quả |
| --- | --- |
| Realtime | PASS. Firebase Emulator phát bản tin qua WebSocket. Soil, ADC, Risk và lịch sử thay đổi trên cùng trang. Risk hiển thị đúng **CẢNH BÁO**, **NGUY HIỂM** và **AN TOÀN** qua các bản tin thử. Rain, Tilt và Water khớp bản gốc về giá trị và kiểu hiển thị ở trạng thái realtime. |
| Stale | PASS. Khi bản tin vượt ngưỡng 15 giây, banner và bốn badge stale xuất hiện, Risk về `--` và **CHƯA ĐỦ DỮ LIỆU**, phần tiến độ gauge được ẩn. Bản tin mới khôi phục Risk và trạng thái realtime. |
| Thiếu dữ liệu | PASS. Soil giữ các trạng thái **CHƯA HIỆU CHUẨN** và **CHƯA NHẬN DỮ LIỆU**. Badge **CHƯA HỢP LỆ** của N02 giữ kiểu hiển thị hiện có. |
| Firebase thật | PASS. Lượt kiểm tra chỉ đọc nhận `/live` và 20 bản ghi `/history/events` qua WebSocket. Bản tin hiện có đang stale. Các ca realtime với bản tin mới và chuyển mức được kiểm chứng trên Emulator. |
| Console | PASS. 0 lỗi console, 0 lỗi Firebase, 0 lỗi DOM null và 0 unhandled promise rejection trên cả Firebase thật và Emulator. Kiểm tra đủ 43 DOM ID được JavaScript tra cứu. |

## Responsive

| Viewport | Normal, stale và Soil thiếu dữ liệu trên Emulator | Stale trên Firebase thật |
| --- | --- | --- |
| 1920×1080 | PASS | PASS |
| 1366×768 | PASS | PASS |
| 1024×768 | PASS | PASS |
| 390×844 | PASS | PASS |

Cả bốn viewport đều không tràn ngang, cắt chữ hoặc chồng lấn card.

## Ảnh trước và sau

Hai ảnh chụp toàn trang với viewport 1920×1080, cùng bản tin Gateway stale và cùng lịch sử thử từ Firebase Emulator. [Ảnh trước](WEB_POLISH_BEFORE_STALE.png) · [Ảnh sau](WEB_POLISH_AFTER_STALE.png)

## Chạy local

Dashboard là web tĩnh. Từ thư mục gốc dự án, chạy lệnh sau và mở `http://127.0.0.1:8080/`.

```powershell
python -m http.server 8080 --bind 127.0.0.1 --directory web
```
