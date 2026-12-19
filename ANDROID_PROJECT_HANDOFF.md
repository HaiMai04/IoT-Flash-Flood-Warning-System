# Bàn giao dự án Android cảnh báo lũ quét

## Cấu trúc và lệnh chạy

Dự án Android nằm trong `FloodWarningApp`, dùng Java 11 cho mã ứng dụng, Gradle Wrapper 8.9 và Android Gradle Plugin 8.4.2. Cấu hình build cần JDK 17 trở lên. Mã ứng dụng đặt trong `app/src/main/java/com/example/floodwarning`, giao diện đặt trong `app/src/main/res`. Package là `com.example.floodwarning`, min SDK 24 và target SDK 34.

Chạy PowerShell từ thư mục `FloodWarningApp`. Đường dẫn JBR dưới đây là đường dẫn dùng trên máy tiếp quản.

```powershell
$jbr = 'C:\Users\Ideapad\.jdks\jbr-21.0.11'
.\gradlew.bat "-Dorg.gradle.java.home=$jbr" assembleDebug
.\gradlew.bat "-Dorg.gradle.java.home=$jbr" test lint
adb devices -l
.\gradlew.bat "-Dorg.gradle.java.home=$jbr" installDebug
adb shell am start -n com.example.floodwarning/.MainActivity
```

APK debug nằm ở `app/build/outputs/apk/debug/app-debug.apk`. Có thể dùng `platform-tools\adb.exe` trong Android SDK nếu lệnh `adb` trên `PATH` trỏ tới chương trình khác. Khi kiểm tra runtime, lấy PID bằng `adb shell pidof com.example.floodwarning`, rồi dùng `adb logcat --pid=<PID> -d`.

## Màn hình và luồng realtime

`MainActivity` chứa ba vùng XML và điều khiển chúng bằng `BottomNavigationView`. Project hiện dùng một Activity và ba vùng giao diện, vì vậy mỗi lần chuyển tab vẫn dùng chung kết nối Firebase. `FirebaseDataManager` đăng ký listener, `FloodData` ánh xạ bản tin hiện hành và `EventAdapter` hiển thị danh sách của tab Cảnh báo.

| Nhánh RTDB | Vai trò |
| --- | --- |
| `/live/gateway` | Điểm `risk`, mã `level`, `valid`, `online`, `cellularConnected` và mốc `updatedAt` từ Gateway |
| `/live/n1` | Cường độ và tích lũy mưa, số lần lật gầu, dữ liệu đất, góc nghiêng và trạng thái N01 |
| `/live/n2` | Mực nước, khoảng cách đến mặt nước, `sensorValid` và trạng thái N02 |
| `/live/scores`, `/live/contributions` | Điểm thành phần và điểm đóng góp trong phần mở rộng của thẻ cảm biến |
| `/history/events` | Lịch sử sự kiện. Các sự kiện có `risk` và mốc thời gian hợp lệ cung cấp điểm cho biểu đồ Risk |
| `/history/rain` | Lịch sử đầu đo mưa có `rainIntensityMmH` và `timestamp` |
| `/.info/connected`, `/.info/serverTimeOffset` | Kết nối Firebase của app và độ lệch đồng hồ so với Firebase |

- **Tổng quan** hiển thị Risk do Gateway gửi, thời gian cập nhật, trạng thái N01/N02/GW/4G/Firebase và bốn thẻ cảm biến. Chạm thẻ để mở số liệu kỹ thuật. `soilWetness` là phần trăm bão hòa tương đối khi Gateway đánh dấu đã hiệu chuẩn.
- **Xu hướng** lọc theo 1, 6 hoặc 24 giờ. Canvas vẽ các điểm Risk và mưa theo mốc lịch sử. Mực nước có số đo hiện hành trên Home và trạng thái thiếu lịch sử ở Xu hướng.
- **Cảnh báo** dùng RecyclerView để hiện các sự kiện gần đây, mới nhất trên đầu. Mỗi mục hiện thời gian, loại, nội dung, mức và Risk nếu bản ghi có giá trị đó.

Mỗi giây, Activity so sánh `updatedAt` với thời gian ước tính của Firebase. Gateway quá 15 giây hoặc dữ liệu nguy cơ chưa hợp lệ dẫn đến `CHƯA ĐỦ DỮ LIỆU` và ẩn điểm Risk hiện hành. Khi `n2.sensorValid=false`, thẻ mực nước hiển thị `Không có dữ liệu hợp lệ`. Mực nước `0 mm` chỉ xuất hiện nếu đó là một giá trị hợp lệ từ N02.

## Thông báo

`FirebaseDataManager` đọc bản tin live hợp lệ và `MyFirebaseMessagingService` nhận FCM topic `flood_danger`. Cả hai gọi `NotificationHelper`, dùng kênh `flood_danger_channel` và lưu hai mốc thời gian Firebase cục bộ để chống báo lặp. Trạng thái `AN_TOAN` hoặc `CANH_BAO` hợp lệ mở lại khả năng báo cho lần nguy hiểm sau. Khi Android yêu cầu quyền thông báo, app kiểm tra lại bản tin hiện tại sau khi người dùng cấp quyền.

Cloud Function `notifyOnDangerTransition` nằm trong `FloodWarningApp/functions/index.js`. Function quan sát snapshot `/live/gateway` để lấy đúng `risk` và `updatedAt` của lần chuyển sang `NGUY_HIEM`, rồi gửi FCM data message. Ứng dụng đăng ký topic qua Firebase Messaging và chỉ đọc dữ liệu qua RTDB.

## Việc còn lại khi bàn giao

- Kết quả kiểm thử từng tình huống và thiết bị được ghi trong [ANDROID_UI_REDESIGN_REPORT.md](ANDROID_UI_REDESIGN_REPORT.md).
- Cấu hình nguồn Functions nằm trong `firebase.json` ở thư mục gốc. Trước khi triển khai, dùng tài khoản có quyền xem Functions để đối chiếu tên trigger, vùng và instance với `functions/index.js`. Nếu đã có trigger cũ, lập kế hoạch chuyển đổi để chỉ một trigger gửi cảnh báo cho mỗi sự kiện. [Hướng dẫn đổi vùng và trigger của Firebase](https://firebase.google.com/docs/functions/1st-gen/manage-functions-1st#modify-a-functions-name-region-or-trigger)
- Kiểm tra đăng ký topic, thông báo foreground và background trên điện thoại thật. Để tạo chuỗi Risk thử, dùng Firebase dự án thử nghiệm với cấu hình Android và instance trong Functions trỏ về dự án đó.
- Firebase hiện không có nguồn lịch sử mực nước trong firmware và rules của dự án. Khi hệ thống có lịch sử mực nước thật, đưa nguồn đó vào tab Xu hướng qua `FirebaseDataManager` và `TrendChartView`.
- Workspace tiếp quản không có Git. Báo cáo audit và đối chiếu source trước/sau nằm trong báo cáo redesign.

## Tài liệu học bảo vệ

Đọc [ANDROID_APP_EXPLANATION.md](ANDROID_APP_EXPLANATION.md) để ôn Activity, XML, listener, RecyclerView, thanh điều hướng, FCM và xử lý dữ liệu quá hạn.
