# TÀI LIỆU GIẢI THÍCH ỨNG DỤNG ANDROID CHO ĐỒ ÁN TỐT NGHIỆP

**Đề tài**: “Thiết kế hệ thống giám sát và cảnh báo lũ quét dựa trên nền tảng IoT và WSN”  
**Đối tượng**: Sinh viên ngành Kỹ thuật Nhúng / IoT & WSN tự tin bảo vệ trước Hội đồng chấm tốt nghiệp.

---

## 1. CÔNG NGHỆ SỬ DỤNG TRONG ỨNG DỤNG

Ứng dụng được xây dựng theo tiêu chuẩn phát triển Android cơ bản, tường minh và dễ bảo vệ:

1. **Ngôn ngữ**: **Java** thuần túy. Cú pháp rõ ràng, hướng đối tượng chặt chẽ, dễ đọc luồng chương trình từ trên xuống dưới mà không cần kiến thức nâng cao về Coroutines, Flow hay cú pháp rút gọn của Kotlin.
2. **Giao diện**: **XML Layout**. Tách biệt hoàn toàn giữa giao diện (`res/layout/activity_main.xml`) và logic xử lý (`MainActivity.java`), tuân thủ chuẩn thiết kế giao diện gốc của Android.
3. **Thư viện thành phần**: **Google Material Components (MDC)**. Sử dụng `MaterialCardView`, `NestedScrollView`, `RecyclerView` để hiển thị các thẻ cảm biến lớn, rõ ràng và hiện đại.
4. **Cơ sở dữ liệu đám mây**: **Firebase Realtime Database SDK for Android**. Kết nối qua giao thức WebSocket hai chiều an toàn, tự động nhận cập nhật dữ liệu ngay khi Gateway G01 đẩy thông số mới lên đám mây.
5. **Thông báo đẩy (Push Notification)**: **Firebase Cloud Messaging (FCM)** chuyển bản tin đến điện thoại. **Android Notification Channel** là kênh hiển thị, âm báo và rung trên thiết bị.

---

## 2. KIẾN TRÚC VÀ CÁC SƠ ĐỒ HỆ THỐNG

### Sơ đồ 1 — Luồng hoạt động bên trong ứng dụng Android
```mermaid
flowchart TD
    DB[("Firebase Realtime Database\n/live & /history/events")] -->|WebSocket OnDataChange| FDM["FirebaseDataManager.java\n(Bộ quản lý dữ liệu trung gian)"]
    FDM -->|FloodData snapshot| MA["MainActivity.java\n(Điều khiển giao diện)"]
    FDM -->|List EventHistory| EA["EventAdapter.java\n(Đổ dữ liệu vào RecyclerView)"]
    MA -->|Hiển thị trạng thái| UI["Giao diện XML\n(Card Điểm Nguy Cơ & 4 Thẻ Cảm Biến)"]
    FDM -.->|Kiểm tra chuyển mức| NH["NotificationHelper.java\n(Bộ lọc chống spam)"]
    NH -.->|Chuyển sang NGUY HIỂM| NOTIF["Android Notification\n(Âm báo + Rung khẩn cấp)"]
```

### Sơ đồ 2 — Luồng gửi thông báo khẩn cấp (Push Notification khi NGUY HIỂM)
```mermaid
sequenceDiagram
    autonumber
    participant GW as Gateway G01
    participant FB as Firebase RTDB (/live)
    participant CF as Firebase Cloud Function
    participant FCM as Firebase Cloud Messaging
    participant APP as Android App (Background/Foreground)
    participant USER as Điện thoại Người dùng

    GW->>FB: Gửi HTTP PATCH /live (level = NGUY_HIEM, risk = 76.5)
    Note over FB: Lưu trữ trạng thái mới nhất
    FB-->>CF: Trigger onUpdate(/live/gateway)
    Note over CF: Kiểm tra điều kiện:<br/>before != NGUY_HIEM && after == NGUY_HIEM
    CF->>FCM: Gửi level, risk và updatedAt tới topic "flood_danger"
    FCM->>APP: Chuyển phát bản tin Push Notification
    APP->>USER: Hiển thị Notification trên thanh trạng thái (Rung + Chuông)
    USER->>APP: Nhấn vào thông báo -> Mở ngay Dashboard theo dõi
```

### Sơ đồ 3 — Kiến trúc tổng thể toàn bộ hệ thống
```mermaid
graph LR
    subgraph WSN [Mạng cảm biến không dây WSN]
        N01["Trạm N01\n(Mưa + Đất + ADXL345)"]
        N02["Trạm N02\n(Mực nước AJ-SR04M)"]
    end

    subgraph GW [Trạm Gateway G01]
        G01["Gateway G01\nESP32 + E32 LoRa\nRisk Engine V2\nSimCom A7680C 4G"]
    end

    subgraph CLOUD [Nền tảng Đám mây]
        FIREBASE[("Firebase Realtime Database\nProject: flood-warning-64203")]
        CFN["Firebase Cloud Functions\n(Push Notification Trigger)"]
    end

    subgraph CLIENTS [Giao diện Người dùng]
        WEB["Web Dashboard\n(Firebase Hosting)"]
        APP["Ứng dụng Android\n(Theo dõi + Nhận cảnh báo)"]
    end

    N01 -->|LoRa 433 MHz| G01
    N02 -->|LoRa 433 MHz| G01
    G01 -->|4G LTE / HTTPS| FIREBASE
    FIREBASE --> CFN
    CFN -->|FCM Push| APP
    FIREBASE -->|WebSocket Listener| WEB
    FIREBASE -->|WebSocket Listener| APP
```

---

## 3. GIẢI THÍCH CHI TIẾT CÁC THÀNH PHẦN MÃ NGUỒN

### 1. `MainActivity.java` làm gì?
Là lớp Activity chính, phụ trách toàn bộ chu trình sống (lifecycle) của màn hình:
* Ánh xạ các phần tử giao diện từ XML (Header, các thẻ cảm biến, thanh trạng thái kết nối).
* Đăng ký nhận sự kiện từ `FirebaseDataManager`: mỗi khi có dữ liệu mới thì cập nhật số liệu và đổi màu sắc tương ứng.
* Chạy bộ đếm thời gian (Ticker) mỗi giây để cập nhật nhãn `Độ trễ: Cách đây X giây` và kiểm tra xem dữ liệu Gateway có bị quá hạn (>15s) hay không.
* Xin quyền hiển thị thông báo `POST_NOTIFICATIONS` đối với Android 13+.

**Fragment và BottomNavigation.** Fragment là một phần màn hình có vòng đời riêng bên trong Activity. Dự án này dùng một MainActivity và ba vùng XML cho Tổng quan, Xu hướng và Cảnh báo. Khi bấm BottomNavigationView, Activity đổi vùng đang hiển thị. Listener Firebase được dùng chung qua các tab.

### 2. XML Layout là gì?
XML Layout (`activity_main.xml`) là tệp định nghĩa cấu trúc giao diện người dùng. Việc sử dụng XML giúp tách biệt hoàn toàn giữa việc **vẽ giao diện** (vị trí, màu sắc, kích thước lề) và **xử lý logic** trong tệp Java. Trong đồ án này, layout sử dụng `NestedScrollView` chứa các `MaterialCardView` xếp chồng dọc, giúp màn hình cuộn mượt mà trên mọi kích cỡ điện thoại.

### 3. `FirebaseDataManager.java` hoạt động như thế nào?
Đóng vai trò là tầng trung gian (Data Manager) độc lập với giao diện:
* Gọi `FirebaseDatabase.getInstance().getReference("live")` và gắn một `ValueEventListener`.
* Bất cứ khi nào Gateway đẩy bản tin mới qua 4G lên Firebase, hàm `onDataChange(DataSnapshot snapshot)` sẽ được máy chủ Firebase tự động kích hoạt.
* Dữ liệu JSON được parse thành đối tượng Java `FloodData` và chuyển cho `MainActivity` qua interface `OnLiveUpdateListener`.

### 4. `RecyclerView` dùng để làm gì?
Khác với danh sách `ListView` truyền thống, `RecyclerView` (`item_history_event.xml` và `EventAdapter.java`) là thành phần hiển thị danh sách tối ưu hóa bộ nhớ:
* Khi danh sách lịch sử có hàng chục bản ghi, nó chỉ tạo đủ số lượng View hiển thị vừa vặn trên màn hình.
* Khi người dùng cuộn lên xuống, các ô View cũ trôi khỏi màn hình sẽ được **tái sử dụng (recycle)** để chứa dữ liệu của ô mới, giúp ứng dụng không bị giật lag và không gây tràn bộ nhớ RAM (OutOfMemory).

### 5. Firebase Cloud Messaging (FCM) và Cloud Function hoạt động thế nào?
- **FCM** là dịch vụ truyền tin đẩy của Google. App đăng ký topic flood_danger. MyFirebaseMessagingService nhận bản tin dữ liệu rồi chuyển cho NotificationHelper khi Android cho phép.
- **Cloud Function** chạy trên hạ tầng Google sau khi triển khai. Function so sánh mức trước và sau trong /live/gateway. Khi Gateway chuyển sang NGUY_HIEM và bản tin hợp lệ, function gửi mức, điểm Risk và thời điểm cập nhật tới topic flood_danger.

### 6. Notification Channel là gì?
Từ Android 8.0 (API 26), ứng dụng đặt mỗi thông báo vào một **Notification Channel**. Kênh **“Cảnh báo lũ quét”** có mức ưu tiên IMPORTANCE_HIGH và chế độ rung. Người dùng quản lý âm báo, quyền thông báo và chế độ im lặng trong cài đặt hệ thống.

### 7. Vì sao thông báo chỉ gửi khi CHUYỂN SANG NGUY HIỂM (Anti-Spam)?
NotificationHelper lưu thời điểm gần nhất hệ thống ở mức an toàn hoặc cảnh báo và thời điểm đã phát thông báo trong SharedPreferences. Chuỗi 50 → 75 → 80 → 85 phát một thông báo khi lên 75. Chuỗi 75 → 20 → 75 mở lại cảnh báo sau khi Risk về 20. App đối chiếu mốc thời gian trong bản tin FCM để tránh phát cùng lần nguy hiểm đã nhận qua listener realtime.

### 8. Ứng dụng biết trạm đo bị Offline hoặc dữ liệu quá hạn bằng cách nào?
* **Với Gateway G01**: Ứng dụng so sánh mốc `now - updatedAt` với ngưỡng `STALE_THRESHOLD_MS = 15000` (15 giây). Nếu quá 15 giây mà Firebase không có bản tin cập nhật thời gian từ Gateway, ứng dụng hiện banner vàng và chuyển Risk sang **CHƯA ĐỦ DỮ LIỆU**, ngăn ngừa việc hiển thị dữ liệu cũ gây ngộ nhận.
* **Với Trạm N01 / N02**: Dựa vào trường `status` do Gateway gửi lên (`"ONLINE"`, `"STALE"` hoặc `"NEVER"`). Nếu trạm đo quá 12 giây không có gói tin LoRa tới Gateway, Gateway sẽ đánh dấu trạm là `STALE`/`OFFLINE` và đẩy lên Firebase, app đổi nhãn và màu trạng thái của trạm.

### 9. Luồng dữ liệu hoàn chỉnh từ cảm biến tới màn hình điện thoại
1. **Tại hiện trường**: Cảm biến mưa lật gầu / đất ngấm nước / sườn nghiêng / mực nước dâng cao $\rightarrow$ ESP32 tại trạm đo đọc tín hiệu.
2. **Truyền không dây nội bộ (WSN)**: Trạm đo đóng gói bản tin gửi qua sóng **LoRa E32 433 MHz** về Gateway G01.
3. **Tại trạm trung tâm Gateway G01**: ESP32 thu nhận LoRa, bộ xử lý **Risk Engine V2** tính toán điểm thành phần và tính điểm nguy cơ `Risk` tổng hợp duy nhất.
4. **Truyền lên Đám mây (IoT)**: Gateway kích hoạt module **SimCom A7680C** kết nối mạng di động 4G LTE, thực hiện yêu cầu `HTTPS PATCH` đẩy JSON lên Firebase Realtime Database.
5. **Đến ứng dụng Android**: 
   - Listener realtime nhận snapshot mới từ Firebase, rồi Activity cập nhật các thẻ đang hiển thị. Tốc độ cập nhật phụ thuộc kết nối và thời gian Gateway gửi bản tin.
   - Tab Xu hướng lấy Risk từ các sự kiện có điểm và lấy cường độ mưa từ lịch sử đầu đo mưa. Mỗi điểm giữ nguyên mốc thời gian Firebase. Mực nước có số đo hiện tại, còn biểu đồ chờ hệ thống có lịch sử thực tế.
   - Khi mức chuyển sang NGUY_HIEM, Cloud Function đã triển khai gửi FCM. Điện thoại hiển thị nếu nhận bản tin và còn quyền thông báo.
