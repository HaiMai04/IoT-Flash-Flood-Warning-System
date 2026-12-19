# ANDROID UI REDESIGN REPORT
## Đồ án: Thiết kế hệ thống giám sát và cảnh báo lũ quét dựa trên nền tảng IoT và WSN

## === PROJECT RECOVERY AUDIT ===

Audit trước khi sửa ngày 19/11/2026.

| Hạng mục | Kết quả khi tiếp quản |
| --- | --- |
| Build debug | `assembleDebug` thành công, 33 task, sau khi chọn JBR cho Gradle. Java 11 mặc định dừng ở Android Gradle Plugin vì cần JDK 17 trở lên. Bản sao làm việc mới dùng JBR 21 để tương thích Gradle Wrapper 8.9. |
| Git và tệp sửa gần nhất | Git không nhận diện repository ở thư mục gốc và `FloodWarningApp`. Nhóm sửa gần nhất gồm `MainActivity.java`, `activity_main.xml`, `TrendChartView.java`, layout hàng lịch sử, tài nguyên màu và bottom navigation. |
| Nội dung đã có | Java/XML, ba tab trong một Activity, Risk card, bốn thẻ cảm biến, Firebase listener, xử lý quá hạn 15 giây, RecyclerView, biểu đồ Canvas, kênh Android Notification và mã gửi FCM. |
| Tổng quan | Năm nhãn trạng thái giống nhau khi online/offline. Thời gian dự báo trên thẻ Risk vượt quá dữ liệu Gateway gửi. Hàng ngang của thẻ và lề cố định dưới thanh điều hướng dễ chật với chữ lớn. |
| Xu hướng | Dùng chung 25 sự kiện mới nhất với danh sách cảnh báo. Nối thêm snapshot live theo giờ hiện tại kể cả khi quá hạn, và thứ tự điểm lịch sử ngược với chiều đọc của biểu đồ. |
| Cảnh báo | Danh sách có sẵn, còn thiếu mức và định dạng Risk đầy đủ. Cần phân biệt đang tải, lịch sử rỗng và lỗi đọc dữ liệu. |
| Thông báo và Firebase | Local listener có bộ lọc theo mức. Cloud Function gửi payload ghép cho FCM nên khi chạy nền Android có thể tự hiện thông báo ngoài bộ lọc local. Mã đăng ký token ghi RTDB vào đường dẫn rules không cho phép. `firebase.json` chưa khai báo nguồn Functions. |
| TODO/FIXME | Không tìm thấy trong mã Android đang sử dụng. Các phần dang dở được xác định bằng mã và cấu hình. |
| Kế hoạch | Giữ kiến trúc Java/XML và sơ đồ dữ liệu. Sửa lần lượt Home/điều hướng, lịch sử, xu hướng và thông báo. Build theo nhóm rồi kiểm tra runtime. |

## Công việc tiếp tục

- **Tổng quan và điều hướng** giữ một `MainActivity` và ba tab. Risk dùng điểm và mức do Gateway gửi. Nhãn kết nối có chữ và mô tả TalkBack. Các thẻ cảm biến mở rộng giữ ADC, khoảng cách, điểm thành phần và điểm đóng góp. Khi Gateway quá hạn, banner đánh dấu các số đo còn lại là tham khảo và thẻ Risk bỏ điểm cũ. API 24–26 dùng thanh hệ thống nền tối, API 27 trở lên dùng thanh sáng phù hợp với bố cục.
- **Cảnh báo** giữ RecyclerView và 25 sự kiện gần nhất, sắp xếp theo thời gian giảm dần. Từng thẻ hiện thời gian, loại, mức, nội dung và Risk nếu có. UI có trạng thái đang tải, chờ kết nối, trống và lỗi đọc.
- **Xu hướng** dùng hai query realtime có chỉ mục thời gian cho Risk và cường độ mưa. Các lựa chọn 1/6/24 giờ lọc điểm theo timestamp Firebase. Một biểu đồ cần ít nhất hai mốc hợp lệ. Mực nước có trạng thái thiếu lịch sử. Lần kiểm tra REST ghi nhận Risk và mưa trong 24 giờ, còn `/history/water` trống.
- **Thông báo** giữ kênh `flood_danger_channel`, thông báo local từ RTDB và topic `flood_danger`. Bản tin FCM dùng timestamp của lần chuyển mức để tránh báo lại một lần nguy hiểm đã phát qua RTDB. App đăng ký topic với FCM và bỏ thao tác ghi token vào RTDB. Quyền thông báo được kiểm tra trước khi ghi nhận đã báo. Cấu hình triển khai trỏ đến Cloud Functions có sẵn trong dự án, với Node 22.

### Tệp thay đổi

| Nhóm | Tệp |
| --- | --- |
| Màn hình và dữ liệu | `MainActivity.java`, `FirebaseDataManager.java`, `FloodData.java` |
| Lịch sử và xu hướng | `EventHistory.java`, `EventAdapter.java`, `TrendSample.java`, `TrendChartView.java` |
| Notification | `NotificationHelper.java`, `MyFirebaseMessagingService.java`, `notification_strings.xml` |
| Layout, menu, theme | `activity_main.xml`, `item_history_event.xml`, `bottom_nav_menu.xml`, `bottom_nav_item.xml`, `bg_pill.xml`, `colors.xml`, `strings.xml`, `values/themes.xml`, `values-v27/themes.xml` |
| Cloud Function | `firebase.json`, `FloodWarningApp/functions/index.js`, `FloodWarningApp/functions/package.json` |
| Tài liệu | Báo cáo này, `ANDROID_PROJECT_HANDOFF.md`, `ANDROID_APP_EXPLANATION.md` |

Đối chiếu diff qua bản sao nguồn trước sửa. Firmware Gateway, rules và cấu hình dữ liệu đầu vào giữ nguyên.

### Build và kiểm tra logic

| Kiểm tra | Kết quả |
| --- | --- |
| Baseline `assembleDebug` | PASS, 33 task |
| Tổng quan và điều hướng | PASS, 18 giây |
| Cảnh báo | PASS, 15 giây |
| Xu hướng | PASS, 10 giây |
| APK cuối | `assembleDebug test lint` PASS, 17 giây, 65 task, JBR 21. APK `app/build/outputs/apk/debug/app-debug.apk`, 6.852.962 byte. |
| `test` | Gradle chạy xong, hai variant khai báo `NO-SOURCE` |
| Lint | Baseline 0 lỗi và 134 cảnh báo. Lint phát hiện thanh điều hướng sáng yêu cầu API 27, đã chuyển thuộc tính vào tài nguyên `values-v27`. Lần chạy sau sửa ghi nhận 0 lỗi và 39 cảnh báo. |
| Độ tương phản | Nhãn Risk và nền tương ứng đạt từ 4,56:1 đến 5,68:1, tính từ màu trong `colors.xml`. |
| Kiểm tra Java cục bộ | 13 kiểm tra ánh xạ/sensor/stale, 8 kiểm tra parser/lọc trend, 9 kiểm tra luồng thông báo, quyền và chống gửi lặp đạt |
| Cloud Function | Node kiểm tra cú pháp, SDK nạp được định nghĩa trigger, mock xác nhận chuyển mức và payload gửi đến FCM. Kiểm tra này dùng stub gửi tin. |

### Kiểm thử runtime

APK chuẩn được cài bằng `installDebug` trên emulator API 37, mở thành công ở chế độ offline và hiện `CHƯA ĐỦ DỮ LIỆU`. Crash buffer trống trong lần mở này. Kiểm thử chuyển trạng thái dùng bản build biệt lập với cùng mã giao diện và logic. Bản này trỏ Firebase SDK về RTDB Emulator, đồng thời tắt đăng ký FCM.

| Kịch bản trên RTDB Emulator | Quan sát |
| --- | --- |
| SAFE 20 | PASS · AN TOÀN, 0 thông báo |
| WARNING 50 | PASS · CẢNH BÁO, 0 thông báo |
| WARNING → DANGER 75 | PASS · NGUY HIỂM, Android ghi nhận thông báo |
| DANGER 75 → 80 → 85 | PASS · UI cập nhật điểm, thời điểm đăng thông báo giữ nguyên |
| DANGER → SAFE → DANGER | PASS · Android ghi nhận thời điểm đăng mới ở lần DANGER thứ hai |
| Gateway ngừng cập nhật | PASS · hiện CHƯA ĐỦ DỮ LIỆU, ẩn Risk cũ và không phát thêm thông báo |
| N02 invalid, dữ liệu thô 0 | PASS · mực nước hiện Không có dữ liệu hợp lệ |
| Realtime cảm biến và kết nối | PASS · Mưa, Đất, Nghiêng, Mực nước và chi tiết hiển thị. Mưa thay đổi trên màn hình đang mở. Kiểm tra năm nhãn kết nối, N02 quá hạn, 4G mất và đất chưa hiệu chuẩn. |
| Màu Risk và điều hướng | PASS · ảnh từ emulator cho thấy xanh, cam và đỏ tại thẻ Risk. Chuyển được giữa ba tab. |
| Cảnh báo | PASS · hiển thị hàng chuyển mức mới nhất với thời gian, loại, nội dung và điểm Risk |
| Xu hướng | PASS · khung 1 giờ hiện thông báo thiếu dữ liệu. Khung 24 giờ vẽ hai điểm Risk và hai điểm mưa từ RTDB Emulator. Mực nước hiện thiếu lịch sử. |
| Bố cục điện thoại | PASS · 320×568 dp, 411×875 dp và 480×960 dp. Thẻ Risk và thanh điều hướng hiện đủ, cuộn tới Mực nước được. |
| Logcat | PASS · crash buffer trống. Log của bản thử cục bộ không ghi nhận lỗi Firebase, FCM hoặc inflate giao diện. |

Kiểm tra Firebase thật bằng bản build chỉ đọc riêng. SDK kết nối, hiện mốc cập nhật Gateway đang quá hạn và đọc được các hàng sự kiện từ `/history/events`. Các lần thay đổi điểm và cảm biến có kiểm soát chạy trên RTDB Emulator.

Ảnh màn hình, UI dump, bản ghi thông báo và Logcat nằm trong `FloodWarningApp/build/evidence`.
Hai bản build phục vụ kiểm thử vẫn nằm trong `FloodWarningApp/build/app-copy` và `FloodWarningApp/build/app-copy-read-only`. Cơ chế duyệt tự động chặn thao tác xóa đệ quy các thư mục này. APK bàn giao nằm trong `FloodWarningApp/app/build/outputs/apk/debug`.

FCM qua dịch vụ Google trên điện thoại thật còn chờ xác nhận. Lệnh liệt kê Functions bằng phiên Firebase CLI hiện tại không trả về danh sách, nên trạng thái triển khai đang được để mở.

Nội dung bên dưới là báo cáo redesign lưu lại từ đợt trước.

<details>
<summary>Báo cáo redesign trước khi tiếp quản</summary>

---

## 1. TỔNG QUAN

| Mục | Thông tin |
|-----|-----------|
| Tên dự án | Flood Warning Android App |
| Package | `com.example.floodwarning` |
| Ngôn ngữ | Java (XML Layout) |
| SDK Target | Android 34 (Android 14) |
| SDK Min | Android 24 (Android 7.0) |
| Firebase BoM | 32.8.0 |
| Phiên bản APK | Debug – 6.35 MB |
| Build result | ✅ **BUILD SUCCESSFUL in ~20s (33 tasks)** |

---

## 2. AUDIT TRƯỚC KHI REDESIGN

### 2.1 Java Source Files

| File | Package | Vai trò | Dòng code |
|------|---------|---------|-----------|
| `MainActivity.java` | `com.example.floodwarning` | Activity chính, 3-tab switcher, render toàn bộ UI | 636 |
| `FirebaseDataManager.java` | `com.example.floodwarning` | Singleton quản lý Firebase listener `/live`, `/history/events`, `.info/*` | 206 |
| `FloodData.java` | `com.example.floodwarning.model` | Model parse snapshot Firebase thành POJO | 172 |
| `EventHistory.java` | `com.example.floodwarning.model` | Model lịch sử sự kiện từ `/history/events` | 48 |
| `EventAdapter.java` | `com.example.floodwarning.adapter` | RecyclerView adapter cho tab Cảnh báo | 86 |
| `NotificationHelper.java` | `com.example.floodwarning.notification` | Tạo Notification Channel, chống spam trạng thái | 126 |
| `MyFirebaseMessagingService.java` | `com.example.floodwarning.service` | Nhận FCM push notification từ Cloud Function | 83 |
| `TrendChartView.java` | `com.example.floodwarning.view` | Custom Canvas chart – không dùng thư viện ngoài | 203 |
| **Tổng** | | | **~1.560 dòng** |

### 2.2 Resource Files

| Loại | File | Mục đích |
|------|------|---------|
| Layout | `activity_main.xml` | Root layout: CoordinatorLayout + FrameLayout (3 container) + BottomNavigationView |
| Layout | `item_history_event.xml` | Card item sự kiện lịch sử trong RecyclerView |
| Menu | `bottom_nav_menu.xml` | 3 mục: Tổng quan / Xu hướng / Cảnh báo |
| Colors | `colors.xml` | Màu Safe/Warning/Danger/Gray + chart |
| Strings | `strings.xml` | Toàn bộ chuỗi văn bản tiếng Việt |
| Themes | `themes.xml` | MaterialComponents.DayNight.NoActionBar |
| Drawable | `bg_badge_*.xml` × 4 | Badge màu cho mức cảnh báo |
| Drawable | `bg_pill.xml` | Nền pill bo tròn cho score badge |
| Drawable | `ic_home/trending_up/notifications.xml` | Icon bottom nav |
| Drawable | `ic_rain/soil/tilt/water.xml` | Icon 4 cảm biến |
| Drawable | `ic_chevron_down/up.xml` | Icon expand/collapse sensor card |
| Drawable | `ic_warning.xml` | Icon cảnh báo notification |
| Mipmap | `ic_launcher.xml`, `ic_launcher_round.xml` | App icon adaptive |

---

## 3. MÀN HÌNH VÀ TÍNH NĂNG

### Tab 1 – Tổng quan (Home)

```
┌─────────────────────────────────────────┐
│  🌊 CẢNH BÁO LŨ QUÉT       Updated 2s  │
├─────────────────────────────────────────┤
│  ⚠️  [BANNER STALE nếu dữ liệu cũ >15s]│
├─────────────────────────────────────────┤
│                                         │
│           52.5 / 100                    │
│           CẢNH BÁO                      │
│     Nguy cơ đang tăng. Chú ý           │
│                                         │
├─────────────────────────────────────────┤
│ 🌧 Mưa           HIGH  [∨]              │
│ 30.3 mm/h                               │
│ [EXPAND] Tích lũy: 15.5mm · Score: 72  │
├─────────────────────────────────────────┤
│ 💧 Bão hòa đất   LOW   [∨]              │
│ 35 %                                    │
│ [EXPAND] ADC: 1842 · Score: 25         │
├─────────────────────────────────────────┤
│ ⛰ Biến dạng      MID   [∨]              │
│ 5.9°                                    │
│ [EXPAND] Score: 50                      │
├─────────────────────────────────────────┤
│ 🌊 Mực nước       LOW   [∨]              │
│ 40 mm                                   │
│ [EXPAND] Khoảng cách: 460mm · Score: 20│
└─────────────────────────────────────────┘
```

**Tính năng chính Tab 1:**
- Hero Risk Card: số Risk lớn, màu xanh/vàng/đỏ theo mức, text mô tả tình trạng
- 4 Sensor Card expand/collapse để xem thông số kỹ thuật chi tiết
- Badge HIGH/MID/LOW xác định mức đóng góp từng cảm biến
- Banner Stale data khi `updatedAt` > 15s (màu xám, không hiện AN TOÀN)
- Hiển thị thời gian cập nhật ("2 giây trước")

### Tab 2 – Xu hướng (Trends)

```
┌─────────────────────────────────────────┐
│ XU HƯỚNG NGUY CƠ (24 giờ qua)          │
│                                         │
│  100 ┤                 ╭────╮           │
│   70 ┤ · · · DANGER · ·│    │· ·        │
│   52 ┤ ─────────────── ╯    ╰────       │
│   40 ┤ · · · WARNING · · · · · ·        │
│    0 └──────────────────────────→       │
│       00:00  06:00  12:00  18:00        │
└─────────────────────────────────────────┘
```

**Tính năng chính Tab 2:**
- Custom `TrendChartView` vẽ bằng Android Canvas (không có thư viện ngoài)
- Dữ liệu từ `/history/events` lấy field `risk` + `timestamp`
- Đường ngưỡng DANGER (70) và WARNING (40) màu khác
- Gradient fill dưới đường Risk
- Trục X hiển thị giờ, trục Y: 0–100

### Tab 3 – Cảnh báo (Alerts)

```
┌─────────────────────────────────────────┐
│ LỊCH SỬ CẢNH BÁO                        │
├─────────────────────────────────────────┤
│ [NGUY HIỂM] 10:32:15 19/11/2026        │
│ Hệ thống chuyển sang NGUY HIỂM         │
│ Risk: 71.2                              │
├─────────────────────────────────────────┤
│ [CẢNH BÁO]  09:51:00 19/11/2026        │
│ Node N01 kết nối lại                    │
│ Risk: 48.5                              │
└─────────────────────────────────────────┘
```

**Tính năng chính Tab 3:**
- RecyclerView hiển thị sự kiện từ `/history/events`
- Badge màu tương ứng mức cảnh báo (đỏ/vàng/xanh/xám)
- Thời gian định dạng Việt Nam (dd/MM/yyyy HH:mm:ss)
- Tải 50 sự kiện gần nhất, sắp xếp mới nhất trên cùng

---

## 4. FIREBASE PATHS SỬ DỤNG

| Path | Mục đích | Listener |
|------|---------|---------|
| `/live` | Toàn bộ trạng thái hệ thống | `ValueEventListener` |
| `/live/gateway` | `risk`, `level`, `valid`, `online`, `updatedAt` | (nằm trong /live) |
| `/live/n1` | Mưa, đất, nghiêng: `rainIntensity`, `rainAccumulatedSession`, `soilCalibrated`, `soilWetness`, `tiltDeg`, `status`, `ageMs` | (nằm trong /live) |
| `/live/n2` | Mực nước: `waterLevelMm`, `sensorValid`, `status`, `ageMs` | (nằm trong /live) |
| `/live/scores` | `rain`, `soil`, `tilt`, `water` | (nằm trong /live) |
| `/history/events` | Lịch sử sự kiện cho Tab Cảnh báo và biểu đồ Xu hướng | `ValueEventListener` (limitToLast 50) |
| `.info/connected` | Firebase connection status | `ValueEventListener` |
| `.info/serverTimeOffset` | Đồng bộ giờ server | `ValueEventListener` |

---

## 5. NOTIFICATION FLOW

```
Gateway G01 (ESP32)
        │ HTTPS/4G
        ▼
Firebase RTDB: /live/gateway/level = "NGUY_HIEM"
        │
        ▼
Cloud Function (functions/index.js)
  - Watch: /live/gateway/level
  - On change to "NGUY_HIEM":
      FCM.send(topic="flood_danger")
        │
        ▼
Android App (MyFirebaseMessagingService)
  - onMessageReceived()
  - NotificationHelper.showDangerNotification()
  - NotificationChannel: "flood_warning"
  - Vibrate + Sound
```

**Anti-spam logic (NotificationHelper.java):**
```
SharedPreferences lưu lastNotifiedLevel
Chỉ hiển thị notification khi:
  currentLevel == "NGUY_HIEM"
  AND lastNotifiedLevel != "NGUY_HIEM"
Khi rời NGUY_HIEM → reset lastNotifiedLevel
```

---

## 6. STALE DATA HANDLING

| Điều kiện | Hành vi |
|-----------|---------|
| `updatedAt` cập nhật trong 15s | Hiển thị bình thường |
| `updatedAt` > 15s hoặc null | Banner "⚠️ CHƯA ĐỦ DỮ LIỆU", Risk card chuyển xám |
| `gateway.valid == false` | Không hiển thị AN TOÀN, hiển thị xám |
| `n2.sensorValid == false` | Hiển thị "Không có dữ liệu hợp lệ" thay vì 0 mm |

---

## 7. BUILD RESULT

```
> Task :app:preBuild UP-TO-DATE
> Task :app:preDebugBuild UP-TO-DATE
> Task :app:compileDebugKotlinScript
> Task :app:mergeDebugResources
> Task :app:processDebugManifest
> Task :app:compileDebugJavaWithJavac
> Task :app:dexBuilderDebug
> Task :app:packageDebug
> Task :app:assembleDebug

BUILD SUCCESSFUL in ~20s
33 actionable tasks: 32 executed, 1 up-to-date
```

| Chỉ số | Giá trị |
|--------|---------|
| APK size | **6.35 MB** |
| APK location | `app/build/outputs/apk/debug/app-debug.apk` |
| Compile errors | **0** |
| Warnings | Chỉ có deprecation warning nhỏ (JavaVersion.VERSION_1_8) – đã sửa thành VERSION_11 |

---

## 8. SO SÁNH TRƯỚC / SAU REDESIGN

| Khía cạnh | Trước (phiên bản gốc) | Sau (redesign) |
|-----------|----------------------|----------------|
| Layout | ScrollView đơn giản | CoordinatorLayout + BottomNavigationView |
| Navigation | 1 màn hình duy nhất | 3 tab (Tổng quan / Xu hướng / Cảnh báo) |
| Risk Display | TextView nhỏ | Hero Card to, full-width, màu động |
| Sensor Cards | TextView list | Expandable card với icon + badge + detail |
| Chart | Không có | TrendChartView Canvas tự vẽ |
| Alert History | Không có | RecyclerView từ `/history/events` |
| Stale Handling | Không có | Banner + Risk card xám khi >15s |
| sensorValid | Hiển thị 0 | "Không có dữ liệu hợp lệ" |
| Font size | Nhỏ, đồng đều | Phân cấp: 72sp Risk, 24sp label, 16sp detail |

---

## 9. PHÂN BIỆT WEB DASHBOARD vs ANDROID APP

| Tiêu chí | Web Dashboard | Android App |
|----------|--------------|-------------|
| Mục đích | Giám sát toàn diện | Cảnh báo nhanh, glanceable |
| Người dùng | Kỹ thuật viên / Admin | Người dân trong vùng nguy hiểm |
| Layout | Multi-column, charts lớn | Single-column, card lớn |
| Data | Đầy đủ thông số kỹ thuật | Thông số chính + expand chi tiết |
| Navigation | Tabs ngang + sidebar | Bottom Navigation (1 tay) |
| Primary info | Biểu đồ thời gian thực | Risk score + màu cảnh báo |
| Dùng chung | Màu Safe/Warning/Danger, tên hệ thống | (như Web) |

---

## 10. DEPENDENCIES QUAN TRỌNG (app/build.gradle)

```gradle
implementation platform('com.google.firebase:firebase-bom:32.8.0')
implementation 'com.google.firebase:firebase-database'
implementation 'com.google.firebase:firebase-messaging'
implementation 'com.google.android.material:material:1.11.0'
implementation 'androidx.appcompat:appcompat:1.6.1'
implementation 'androidx.recyclerview:recyclerview:1.3.2'
```

> **Không có thư viện chart ngoài** – TrendChartView tự vẽ bằng Android Canvas API.

---

## 11. ĐIỀU CẦN HOÀN THIỆN TRƯỚC KHI BẢO VỆ

| # | Việc | Trạng thái |
|---|------|-----------|
| 1 | Thay `google-services.json` placeholder bằng file thật từ Firebase Console | ⚠️ **CẦN LÀM** |
| 2 | Deploy Cloud Function (`firebase deploy --only functions`) | ⚠️ **CẦN LÀM** |
| 3 | Cài APK lên thiết bị Android thật để kiểm thử | ⚠️ **CẦN LÀM** |
| 4 | Đăng ký package `com.example.floodwarning` trong Firebase Console | ⚠️ **CẦN LÀM** |
| 5 | Build thành công | ✅ DONE |
| 6 | UI redesign 3-tab | ✅ DONE |
| 7 | Firebase listener + stale handling | ✅ DONE |
| 8 | Notification + anti-spam | ✅ DONE |
| 9 | Tài liệu kỹ thuật | ✅ DONE |

---

*Báo cáo tạo ngày: 19/11/2026*
*Build environment: Android Studio / Gradle 9.6.0 / JDK 25 (Android Studio JBR)*

</details>
