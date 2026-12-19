=== CURRENT WEB AUDIT ===

Bản kiểm kê giao diện gốc trước khi sửa, dựa trên ba tệp đính kèm và một lượt đọc Firebase công khai.

## Tệp và bố cục hiện tại

| Tệp | Nội dung |
| --- | --- |
| `index.html` | Header và độ mới bản tin, 5 thẻ kết nối, banner cấu hình và dữ liệu cũ, khối Risk kèm thông tin tham chiếu, 4 thẻ cảm biến, bảng đóng góp, bảng ngưỡng demo, phần nguyên lý Risk, bảng lịch sử và footer. Import map tải Firebase SDK 11.0.2. |
| `styles.css` | Định kiểu header, thẻ kết nối, banner, Risk, cảm biến và các bảng. Giao diện gốc đổi cột tại 1024 px và 640 px. |
| `app.js` | Khởi tạo Firebase, nhận dữ liệu theo thời gian thực, định dạng và hiển thị Risk, cảm biến, trạng thái kết nối và lịch sử. |

Ba tệp đính kèm không có cấu hình Firebase Hosting. Trong workspace cũng không tìm thấy `firebase.json` hoặc `.firebaserc`.

## DOM

HTML gốc có 46 ID duy nhất. `app.js` tra cứu tĩnh 43 ID, tất cả đều có trong HTML. Các hàng lịch sử được tạo bằng DOM API và không dùng ID động.

| Nhóm | ID được `app.js` dùng |
| --- | --- |
| Header | `last-updated-text`, `data-age-text` |
| Kết nối | `status-n01`, `age-n01`, `status-n02`, `age-n02`, `status-g01`, `uptime-g01`, `status-4g`, `status-firebase`, `firebase-sync-note` |
| Banner | `setup-banner`, `setup-banner-message`, `stale-banner`, `stale-banner-text` |
| Risk | `main-risk-panel`, `risk-score-value`, `risk-level-badge`, `time-window-primary`, `time-window-secondary`, `time-window-action` |
| Mưa | `rain-intensity`, `rain-accumulated`, `rain-tips`, `rain-score`, `rain-contribution` |
| Đất | `soil-adc`, `soil-wetness`, `soil-score`, `soil-contribution` |
| Biến dạng sườn | `tilt-deg`, `tilt-score`, `tilt-contribution` |
| Mực nước | `water-level`, `water-distance`, `water-score`, `water-contribution` |
| Đóng góp | `contrib-row-rain`, `contrib-row-soil`, `contrib-row-tilt`, `contrib-row-water`, `contrib-row-total` |
| Lịch sử | `history-tbody` |

Ba ID thuộc các tiêu đề dùng bởi `aria-labelledby` trong HTML gồm `sensor-section-heading`, `history-heading` và `algo-heading`. Các hàm hiển thị thay toàn bộ `className` của thẻ trạng thái, panel Risk và badge Risk, nên CSS mới cần tương thích với các lớp động `status-*`, `panel-*` và `badge-*`.

## Firebase và hiển thị Risk

| Đường dẫn | Listener và xử lý |
| --- | --- |
| `.info/serverTimeOffset` | `onValue` nhận độ lệch đồng hồ máy chủ để tính tuổi bản tin. |
| `.info/connected` | `onValue` theo dõi kết nối của Firebase SDK và gọi hiển thị lại. |
| `/live` | `onValue` nhận `gateway`, `n1`, `n2`, `scores` và `contributions` nếu bản tin có các trường này. |
| `/history/events` | `onValue` theo truy vấn `orderByChild("timestamp")` và `limitToLast(20)`. |

Dashboard đọc dữ liệu công khai. Bộ đếm chạy mỗi giây để cập nhật tuổi bản tin. Bản tin Gateway cũ khi tuổi vượt 15 giây hoặc khi thiếu thời điểm cập nhật. Khi đó banner xuất hiện, Risk về `--` và nhãn **CHƯA ĐỦ DỮ LIỆU**. Các số cảm biến có sẵn trong bản tin cuối vẫn được hiển thị. Nếu riêng kết nối Firebase bị mất trong lúc bản tin cuối vẫn còn mới, trạng thái Firebase đổi ngay và Risk theo điều kiện tuổi bản tin hiện có.

Gateway cần bản tin mới và `gateway.online === true` để hoạt động. Thẻ 4G dùng cùng điều kiện và yêu cầu `cellularConnected !== false`. N01 và N02 kiểm tra trạng thái `NEVER` trước, sau đó dùng độ mới của bản tin Gateway và cờ `online` của từng trạm.

Risk chỉ có kết luận khi `gateway.valid === true`, có đủ bốn đóng góp kiểu số và bản tin Gateway còn mới. Dashboard ưu tiên `gateway.risk`, rồi mới cộng bốn đóng góp dự phòng. Hệ số mưa, đất, biến dạng và mực nước tương ứng 0,45, 0,25, 0,15 và 0,15. Dashboard ưu tiên `gateway.level` hợp lệ, với dự phòng phân loại dưới 40, từ 40 đến dưới 70, và từ 70 trở lên.

## Lịch sử và khả năng vẽ xu hướng

Bảng giữ thứ tự mới nhất trước, dùng `timestamp` hoặc `createdAt`, sau đó hiển thị loại sự kiện, thông báo và Risk nếu có. Các loại mã gốc hỗ trợ gồm `LEVEL_CHANGE`, `NODE_STATUS`, `RAIN_TIP` và mẫu định kỳ.

Truy vấn REST công khai nhận HTTP 200 cho cả `/live` và truy vấn lịch sử. 20 sự kiện gần nhất gồm 16 sự kiện kết nối và 4 chuyển mức cảnh báo. Chỉ 4 bản ghi chứa Risk dạng số. Tập sự kiện này không có chuỗi đo mưa hoặc mực nước. Trường `level` của sự kiện có các giá trị đã xác nhận `ONLINE`, `OFFLINE`, `AN_TOAN` và `CANH_BAO`, đủ dùng để gắn badge trực tiếp theo dữ liệu. Tập 20 sự kiện hỗn hợp không đủ làm biểu đồ liên tục cho các cửa sổ 1 giờ, 6 giờ và 24 giờ.

## Phạm vi có thể redesign

- Có thể đổi cấu trúc và thứ tự các khối HTML, hệ màu, typography, khoảng cách, icon và bố cục responsive khi giữ các điểm gắn dữ liệu của `app.js`.
- Có thể chuyển điểm Risk sang vòng tiến độ, bảng đóng góp sang thanh ngang và thêm badge lịch sử từ `item.level` tại lớp hiển thị.
- Có thể xóa hai khối ngưỡng demo và nguyên lý Risk khỏi HTML. Logic Risk của JavaScript không phụ thuộc hai khối này.
- Giao diện gốc có giá trị dự phòng 0 cho mưa tích lũy và số lần lật gầu khi thiếu cả khóa mới lẫn khóa cũ trong bản tin N01 đã nhận. Đây là chỗ cần trả về ký hiệu thiếu số liệu ở lớp hiển thị.
- Nếu giá trị `/live` từng có dữ liệu chuyển thành rỗng, nhánh hiện tại đưa Risk về trạng thái thiếu dữ liệu và trả về sớm. Metadata, số đo hoặc banner cũ đã hiển thị có thể còn trên màn hình.
