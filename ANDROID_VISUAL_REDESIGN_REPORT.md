# === ANDROID VISUAL REDESIGN REPORT ===

## 1. Phạm vi và tệp đã sửa

Đợt này thay bố cục, hệ màu, kiểu chữ, icon và cách trình bày các trạng thái trong ba tab có sẵn.

| Tệp | Thay đổi |
| --- | --- |
| `res/layout/home_overview.xml` | Bố cục Tổng quan gồm đầu trang gọn, thẻ cảnh báo, lưới cảm biến và chip kết nối |
| `res/layout/activity_main.xml` | Ghép layout Tổng quan, chỉnh hai tab còn lại và chỉ báo tab đang chọn |
| `res/layout/item_history_event.xml` | Hàng lịch sử dạng thẻ thông báo |
| `MainActivity.java`, `EventAdapter.java` | Binding icon, màu, nội dung trạng thái, lưới và vùng mở rộng |
| `res/values/colors.xml`, `strings.xml`, `visual_overview.xml`, `visual_secondary.xml`, `visual_navigation.xml` | Màu, kiểu chữ, kích thước và chuỗi giao diện |
| `res/color/bottom_nav_item.xml`, `res/drawable/bg_visual_*.xml`, các vector `ic_visual_*` và icon tab/cảm biến | Chỉ báo tab, bề mặt, chip và bộ icon nét viền |

## 2. Thứ tự đọc trên Tổng quan

Thẻ cảnh báo chiếm vị trí đầu tiên sau thanh tên ứng dụng. Mức cảnh báo có icon riêng. Điểm Risk là con số lớn nhất, theo sau là một câu hướng dẫn ngắn. Lưới cảm biến 2×2 đưa các số đo và trạng thái lên cùng một vùng quan sát. Năm chip N01, N02, GW, 4G và FB nằm ngay dưới lưới. Chi tiết kỹ thuật chỉ xuất hiện khi mở thẻ, gồm số đo, ADC, khoảng cách, điểm thành phần và điểm đóng góp tương ứng.

Thẻ chờ có icon, tiêu đề **ĐANG CHỜ DỮ LIỆU** và lời giải thích. Khi Gateway quá hạn, Risk được ẩn và có nhãn chỉ rõ các số đo còn lại chỉ dùng để tham khảo. Nhãn kết nối dùng đồng thời icon và chữ. Tab Xu hướng có bộ chọn 1/6/24 giờ và biểu đồ trong các thẻ. Tab Cảnh báo dùng icon theo mức, thời gian, nội dung và Risk nếu có.

## 3. Hệ màu, kiểu chữ và cảm biến

Nền kem nhạt `#F6F5EF`, chữ xanh mực `#142C3A` và teal `#00766B` tạo nhận diện chung. Lớp nền màu nhạt và họa tiết đường đồng mức phân biệt thẻ cảnh báo chính. Thẻ cảm biến dùng bóng thấp hơn. Thanh điều hướng đánh dấu tab hiện tại bằng icon teal và nền chỉ báo. Các icon giao diện dùng Vector Drawable nét viền.

| Trạng thái | Màu chữ / nền | Độ tương phản |
| --- | --- | --- |
| SAFE | Xanh `#17604D` / `#E5F2E9` | 6,46:1 |
| WARNING | Hổ phách `#894407` / `#FBEDD5` | 6,28:1 |
| DANGER | Đỏ `#A82630` / `#FBE7E4` | 5,91:1 |
| Chờ dữ liệu | Xám xanh `#465B66` / `#EAEFED` | 6,13:1 |

| Cảm biến | Dấu hiệu nhận diện |
| --- | --- |
| Mưa | Mây mưa và xanh lam `#245D94` trên nền xanh nhạt |
| Bão hòa đất | Biểu tượng đất và nâu `#755138` trên nền màu đất |
| Sườn dốc | Đường núi và cam đất `#8B4B26` |
| Mực nước | Sóng nước và teal `#006D70` |

Risk dùng 55sp. Số đo cảm biến dùng 30sp với đơn vị nhỏ hơn. Tiêu đề phần dùng 19sp, nhãn cảm biến 13sp và thông tin phụ 11–14sp. Bố cục chuyển sang một cột với cỡ chữ hệ thống từ 1,3 trở lên hoặc màn hình hữu dụng hẹp hơn 320dp.

## 4. Ảnh trước và sau

Ảnh **BEFORE** và **AFTER WARNING** dùng cùng khung 411dp và cùng dữ liệu thử, gồm Risk 52. Bản cũ đặt bảng kết nối phía trên các thẻ cảm biến dài. Bản mới ưu tiên cảnh báo và lưới số đo trước, rồi mới tới kết nối và chi tiết.

| Ảnh | Tệp |
| --- | --- |
| BEFORE · WARNING 52 | [BEFORE.png](ANDROID_VISUAL_REDESIGN/BEFORE.png) |
| AFTER · SAFE | [AFTER_SAFE.png](ANDROID_VISUAL_REDESIGN/AFTER_SAFE.png) |
| AFTER · WARNING | [AFTER_WARNING.png](ANDROID_VISUAL_REDESIGN/AFTER_WARNING.png) |
| AFTER · DANGER | [AFTER_DANGER.png](ANDROID_VISUAL_REDESIGN/AFTER_DANGER.png) |
| AFTER · STALE | [AFTER_STALE.png](ANDROID_VISUAL_REDESIGN/AFTER_STALE.png) |

## 5. Build và kiểm thử

- Pha Tổng quan và điều hướng. `assembleDebug` PASS, 11 giây.
- Pha Xu hướng và Cảnh báo. `assembleDebug` PASS, 5 giây.
- Lần kiểm tra ảnh phát hiện họa tiết đang giữ chiều cao của thẻ chờ. Họa tiết hiện co theo nội dung thẻ. Đánh dấu heading chuyển sang `ViewCompat` để tương thích min SDK 24.
- Bản cuối. `assembleDebug test lint` PASS, 8 giây với JBR 21. Lint có 0 lỗi, 53 cảnh báo. Gradle `test` ghi `NO-SOURCE` ở hai variant.
- APK chuẩn. `installDebug` PASS trên emulator API 37. Mở offline hiện trạng thái chờ và Firebase mất kết nối. Logcat lượt mở không ghi nhận lỗi.

| Kịch bản runtime | Kết quả trên bản cuối |
| --- | --- |
| SAFE 24 và WARNING 52 | PASS · thẻ xanh / hổ phách, không có thông báo |
| WARNING → DANGER 78 | PASS · icon cảnh báo và thẻ đỏ nhạt, Android đăng một thông báo local |
| DANGER 78 → 82 | PASS · điểm đổi, thời điểm đăng thông báo giữ nguyên |
| Gateway ngừng gửi | PASS · thẻ chờ thu gọn, ẩn điểm, hiển thị ghi chú quá hạn |
| N01 offline / N02 offline | PASS · chip tương ứng hiện mất kết nối |
| Chi tiết, điều hướng và danh sách | PASS · mở được chi tiết khoảng cách N02, chuyển đủ ba tab và xem hàng cảnh báo |
| Xu hướng | PASS · khung 1 giờ có empty state, 24 giờ vẽ Risk và mưa, mực nước hiện thiếu lịch sử |
| 320×568, 360×780, 411×875 và 480×960dp | PASS · cả bốn khung giữ lưới 2×2, đọc được số đo và cuộn tới chip kết nối, thanh điều hướng không chồng nội dung |
| Logcat | PASS · crash buffer trống, không có lỗi inflate hoặc lỗi bố cục trong phạm vi kiểm tra |

Ảnh lưu ở `ANDROID_VISUAL_REDESIGN`. Logcat và ảnh kiểm tra các kích thước nằm trong `FloodWarningApp/build/visual-evidence`. Kiểm thử thông báo dùng nhánh local của ứng dụng với RTDB Emulator. Gửi FCM production nằm ngoài lượt kiểm thử giao diện này.

## 6. Logic được giữ nguyên

Đối chiếu trước/sau xác nhận manifest, Firebase listener, các model, mã vẽ chart, notification service, helper chống spam và icon thông báo hệ thống giữ nguyên từng byte. Điều kiện xác định Risk, mức, ngưỡng cũ, mất kết nối và truy vấn lịch sử giữ nguyên. Việc dựng các kịch bản hình ảnh dùng RTDB Emulator cô lập.
