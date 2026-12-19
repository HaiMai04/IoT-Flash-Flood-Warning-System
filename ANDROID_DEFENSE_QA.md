# CẨM NANG VẤN ĐÁP BẢO VỆ ĐỒ ÁN TỐT NGHIỆP — PHẦN ỨNG DỤNG ANDROID

**Đề tài**: “Thiết kế hệ thống giám sát và cảnh báo lũ quét dựa trên nền tảng IoT và WSN”  
**Tập hợp 25 câu hỏi phản biện cốt lõi và câu trả lời chuẩn mực trước Hội đồng chấm tốt nghiệp.**

---

### Câu 1: Tại sao em lại chọn Java và XML thay vì Kotlin hoặc Jetpack Compose?
**Trả lời:**  
Dự án của em là đồ án tích hợp Hệ thống Nhúng (Embedded & IoT), trong đó ứng dụng di động đóng vai trò là client giám sát đầu cuối (Monitoring Dashboard). Em chọn **Java và XML** vì:
1. Java có cú pháp hướng đối tượng tường minh, dễ kiểm soát luồng dữ liệu, giúp em tự tin đọc - hiểu - giải thích từng dòng lệnh trước Hội đồng.
2. Các thư viện chính thức của Firebase SDK hỗ trợ Java cực kỳ ổn định và tương thích ngược cao trên hầu hết các phiên bản Android.
3. Không làm phân tán trọng tâm của đồ án vào các công nghệ giao diện phức tạp (như Compose, Hilt, Coroutines) mà tập trung tối đa vào độ ổn định truyền nhận dữ liệu IoT và cơ chế cảnh báo khẩn cấp.

---

### Câu 2: Tại sao hệ thống lại dùng Firebase Realtime Database mà không dùng Cloud Firestore hoặc REST API thông thường?
**Trả lời:**  
Firebase Realtime Database (RTDB) duy trì kết nối liên tục qua giao thức **WebSocket hai chiều** (bi-directional WebSocket). Đối với bài toán cảnh báo lũ quét, tiêu chí quan trọng nhất là **độ trễ thấp (Low Latency)**. Ngay khi Gateway G01 gửi bản tin cập nhật lên Firebase qua 4G, Firebase sẽ chủ động "đẩy" (push) dữ liệu xuống ứng dụng Android trong vòng vài chục mili-giây mà ứng dụng không cần phải gửi lệnh thăm dò (polling) liên tục như REST API, từ đó tiết kiệm tối đa băng thông 4G và pin điện thoại.

---

### Câu 3: Ứng dụng Android lấy dữ liệu thời gian thực từ Firebase bằng cách nào?
**Trả lời:**  
Ứng dụng sử dụng lớp `FirebaseDataManager` gắn bộ lắng nghe `ValueEventListener` vào nhánh `/live` của Firebase. Phương thức `onDataChange(DataSnapshot snapshot)` sẽ tự động được kích hoạt bất cứ khi nào máy chủ Firebase có dữ liệu thay đổi. Dữ liệu JSON được phân tích (parse) an toàn vào đối tượng Java `FloodData` và chuyển cho `MainActivity` để hiển thị lên màn hình.

---

### Câu 4: `ValueEventListener` khác gì với việc dùng Timer hoặc vòng lặp để kéo dữ liệu?
**Trả lời:**  
* **Vòng lặp/Timer (Polling)**: Cứ mỗi 1–2 giây lại gửi một request HTTP lên server để hỏi "Có dữ liệu mới không?". Cách này gây lãng phí tài nguyên, tốn pin, tốn dung lượng 4G và vẫn có độ trễ giữa hai chu kỳ hỏi.
* **`ValueEventListener` (Event-driven)**: Hoạt động theo cơ chế hướng sự kiện. Ứng dụng chỉ ngồi chờ; máy chủ Firebase khi nào nhận được dữ liệu từ Gateway mới bắn dữ liệu về app. Không có dữ liệu mới thì đường truyền hoàn toàn tĩnh lặng, tối ưu tuyệt đối.

---

### Câu 5: Ứng dụng Android có tự tính toán lại Điểm Nguy Cơ (Risk) hoặc thay đổi trọng số không?
**Trả lời:**  
**Hoàn toàn KHÔNG**. Ứng dụng Android là **Client chỉ đọc (Read-only)**. Toàn bộ thuật toán tính điểm thành phần (Mưa, Đất, Nghiêng, Mực nước) và công thức Risk:
$$\text{Risk} = 0.45 \times \text{Rain} + 0.25 \times \text{Soil} + 0.15 \times \text{Tilt} + 0.15 \times \text{Water}$$
được tính toán tập trung duy nhất tại **Gateway G01** (Risk Engine V2). Android chỉ tiếp nhận kết quả điểm số và mức phân loại (`gw.risk`, `gw.level`) để hiển thị và cảnh báo, nhằm đảm bảo tính toàn vẹn và đồng nhất tuyệt đối giữa Web Dashboard, Gateway và App di động.

---

### Câu 6: Tại sao không cho phép người dùng tự điều chỉnh các ngưỡng (Thresholds) trên ứng dụng?
**Trả lời:**  
Hệ thống cảnh báo lũ quét là hệ thống an toàn công cộng. Các ngưỡng kích hoạt (như góc nghiêng $5^\circ/10^\circ$, mực nước $50\text{ mm}/100\text{ mm}$, Risk $40/70$) phải tuân thủ tiêu chuẩn tính toán của trạm kỹ thuật tại hiện trường. Nếu cho phép người dùng tùy ý can thiệp trên điện thoại sẽ làm sai lệch trạng thái báo động chung của toàn bộ vùng dân cư.

---

### Câu 7: Firebase Cloud Messaging (FCM) là gì và đóng vai trò gì trong đồ án?
**Trả lời:**  
FCM là dịch vụ gửi thông báo đẩy đám mây của Google. Nó cho phép truyền tải các thông điệp cảnh báo từ hệ thống đám mây xuống trực tiếp hệ điều hành Android của người dùng một cách tức thời, đáng tin cậy và không tốn pin điện thoại.

---

### Câu 8: Tại sao cần Cloud Function để gửi Push Notification mà không để Android tự kiểm tra?
**Trả lời:**  
Nếu để Android tự kiểm tra, ứng dụng bắt buộc phải luôn luôn mở hoặc chạy một Background Service ngầm liên tục 24/7. Điều này sẽ khiến Android tiêu diệt tiến trình (kill process) để tiết kiệm pin khi điện thoại tắt màn hình hoặc bị hệ thống tối ưu RAM.  
Sử dụng **Cloud Function**: Logic giám sát nằm trên đám mây của Google. Khi Gateway đẩy dữ liệu lên Firebase, Cloud Function chạy độc lập trên máy chủ, phát hiện mức `NGUY_HIEM` và kích hoạt FCM đánh thức điện thoại người dùng ngay cả khi ứng dụng đã bị đóng hoàn toàn.

---

### Câu 9: Khi điện thoại bị tắt ứng dụng (Kill App) hoặc khóa màn hình, có nhận được cảnh báo không?
**Trả lời:**  
**Có nhận được bình thường**. Nhờ dịch vụ nền của Google Play Services tích hợp sẵn trong hệ điều hành Android luôn duy trì một kết nối bảo trì mức thấp tới máy chủ FCM của Google. Khi Cloud Function phát đi thông báo khẩn cấp, Google Play Services sẽ tiếp nhận và hiển thị ngay thông báo lên thanh trạng thái của điện thoại kèm âm báo và rung.

---

### Câu 10: Notification Channel là gì và vì sao bắt buộc phải tạo?
**Trả lời:**  
Từ Android 8.0 (API 26), Google bắt buộc tất cả thông báo phải thuộc về một Kênh thông báo (Notification Channel) cụ thể. Kênh thông báo cho phép người dùng và hệ thống quản lý mức độ ưu tiên, quyền rung, âm thanh và hiển thị trên màn hình khóa. Trong đồ án, kênh được cấu hình là `IMPORTANCE_HIGH` để phát chuông và rung khẩn cấp.

---

### Câu 11: Tại sao mức CẢNH BÁO (WARNING) không gửi Notification mà chỉ mức NGUY HIỂM (DANGER) mới gửi?
**Trả lời:**  
Đây là nguyên tắc thiết kế công thái học cảnh báo (Human Factors in Alert Systems):
* Mức **CẢNH BÁO** ($40 \le \text{Risk} < 70$) là trạng thái nguy cơ tiềm năng có xu hướng tăng trong khung 2–6 giờ tới. Lúc này người dân chỉ cần mở app để theo dõi diễn biến khi có thời gian rảnh; giao diện app đổi sang màu vàng/cam để cảnh báo trực quan.
* Mức **NGUY HIỂM** ($\text{Risk} \ge 70$) là tình huống khẩn cấp đe dọa trực tiếp (tham chiếu $\le 2$ giờ). Chỉ lúc này mới kích hoạt âm báo và rung để yêu cầu hành động tức thì, tránh gây hiện tượng "nhờn báo động" (Alert Fatigue) cho người dân.

---

### Câu 12: Làm thế nào để ứng dụng chống spam thông báo (Anti-Spam Notification)?
**Trả lời:**  
Ứng dụng áp dụng cơ chế lọc theo **Chuyển dịch trạng thái (State Transition Filter)**:
* Khi hệ thống vượt qua ngưỡng 70 và chuyển mức từ `AN_TOAN`/`CANH_BAO` sang `NGUY_HIEM`, hệ thống phát thông báo lần đầu và lưu trạng thái `last_notified_level = NGUY_HIEM` vào `SharedPreferences`.
* Nếu các bản tin tiếp theo vẫn ở mức nguy hiểm (ví dụ điểm Risk dao động: 71 $\rightarrow$ 74 $\rightarrow$ 79 $\rightarrow$ 82), hệ thống nhận diện vẫn nằm trong cùng một chu kỳ nguy hiểm nên **tuyệt đối không gửi lặp lại**.
* Chỉ khi nào hệ thống hạ mức về an toàn, rồi sau đó lại có đợt mưa mới kéo Risk lên mức `NGUY_HIEM` lần thứ hai, chu kỳ mới mới được phép kích hoạt chuông báo.

---

### Câu 13: Nếu điện thoại bị mất kết nối Internet / 4G / Wi-Fi thì ứng dụng xử lý thế nào?
**Trả lời:**  
Ứng dụng theo dõi nhánh đặc biệt `.info/connected` của Firebase. Khi mất mạng:
* Thẻ Firebase chuyển sang màu đỏ: `Firebase: Mất kết nối`.
* Nhãn độ trễ dữ liệu sẽ tăng dần: `Cách đây 30s, 1p, 5p...`.
* Nếu mất mạng quá 15 giây, ứng dụng lập tức hiện Banner cảnh báo: `DỮ LIỆU CHƯA ĐƯỢC LÀM MỚI` và đưa trạng thái Risk về `CHƯA ĐỦ DỮ LIỆU`, tuyệt đối không hiển thị số liệu cũ như trạng thái an toàn.

---

### Câu 14: Dữ liệu quá hạn (Stale Data) là gì và vì sao cần xử lý nghiêm ngặt?
**Trả lời:**  
Nếu Gateway G01 bị sét đánh, hết pin hoặc đứt cáp 4G trong khi điểm nguy cơ lúc trước đang là 20 điểm (An toàn). Nếu ứng dụng cứ giữ nguyên 20 điểm đó thì người dân sẽ tưởng rằng khu vực vẫn bình yên, trong khi thực tế lũ quét có thể đang tràn về. Do đó, nếu dữ liệu quá 15 giây không được cập nhật (`now - updatedAt > 15000 ms`), hệ thống bắt buộc phải chuyển sang **MẤT KẾT NỐI / CHƯA ĐỦ DỮ LIỆU** để người dùng biết trạm đo đang gặp sự cố.

---

### Câu 15: Làm sao ứng dụng biết được Trạm đo N01 hoặc N02 bị mất kết nối?
**Trả lời:**  
Gateway G01 quản lý bộ đếm thời gian gói tin LoRa của từng trạm (`NODE_TIMEOUT_MS = 12000 ms`). Nếu quá 12 giây không nhận được gói tin LoRa từ N01 hoặc N02, Gateway sẽ đánh dấu `status = STALE`/`OFFLINE` và đẩy lên trường `n1.status` / `n2.status` trên Firebase. Ứng dụng đọc trường này và đổi nhãn trên thanh trạng thái sang `N01: Offline` / `N02: Offline` màu đỏ ngay tức khắc.

---

### Câu 16: Nếu cảm biến siêu âm N02 báo `sensorValid = false`, ứng dụng hiển thị thế nào?
**Trả lời:**  
Ứng dụng sẽ hiển thị rõ ràng: `Mực nước: Không có dữ liệu hợp lệ` và điểm thành phần `WaterScore = --`. Ứng dụng **tuyệt đối không tự gán giá trị 0 mm**, vì 0 mm là đáy suối cạn khô (tương ứng 0 điểm an toàn), gán sai sẽ làm sai lệch hoàn toàn điểm nguy cơ tổng hợp.

---

### Câu 17: Ứng dụng có thể ghi (write) dữ liệu đè lên Firebase không?
**Trả lời:**  
**Không**. Ứng dụng Android chỉ đọc các nhánh `/live`, `/history/events` và chỉ ghi duy nhất chuỗi mã định danh FCM token của thiết bị vào nhánh `/fcm_tokens/{token}` để phục vụ việc nhận thông báo. Ứng dụng không có quyền ghi đè lên các tham số cảm biến hoặc điểm nguy cơ.

---

### Câu 18: Tại sao ứng dụng không yêu cầu màn hình Đăng nhập (Login)?
**Trả lời:**  
Vì đây là ứng dụng phục vụ cảnh báo thiên tai cộng đồng. Mục tiêu quan trọng nhất là: bất kỳ người dân nào khi tải ứng dụng về mở lên đều phải **xem được ngay trạng thái nguy cơ lũ quét tức thời** mà không bị cản trở bởi các bước đăng ký tài khoản, xác thực email hay quên mật khẩu trong tình huống khẩn cấp.

---

### Câu 19: Sự khác biệt giữa Web Dashboard và Android App trong hệ thống là gì?
**Trả lời:**  
* **Web Dashboard**: Phù hợp cho màn hình lớn của ban chỉ huy phòng chống thiên tai, cơ quan quản lý theo dõi bảng biểu, biểu đồ chi tiết và đồ thị lịch sử mà không cần cài đặt phần mềm.
* **Android App**: Phù hợp cho người dân bản địa mang theo bên mình; có khả năng rung, đổ chuông và nhận **Push Notification tức thời** đánh thức người dùng kể cả trong đêm khi có lũ quét tràn về.

---

### Câu 20: Ứng dụng Android có giao tiếp trực tiếp với sóng LoRa không?
**Trả lời:**  
**Không**. Điện thoại thông minh thông thường không có phần cứng thu phát sóng vô tuyến LoRa (tần số Sub-1GHz như 433 MHz). Toàn bộ dữ liệu LoRa từ trạm đo hiện trường được thu thập tập trung về Gateway G01, Gateway đóng gói gửi lên Firebase qua mạng di động 4G LTE, và điện thoại nhận dữ liệu thông qua kết nối Internet (4G/Wi-Fi).

---

### Câu 21: `RecyclerView` trong màn hình lịch sử hoạt động ra sao?
**Trả lời:**  
`RecyclerView` hiển thị danh sách 25 sự kiện gần nhất lấy từ nhánh `/history/events`. Dữ liệu được `EventAdapter` chuyển đổi thành các thẻ sự kiện trực quan: thời gian xảy ra, loại sự kiện (chuyển mức cảnh báo, trạm online/offline), nội dung chi tiết và điểm Risk tại thời điểm đó.

---

### Câu 22: Quyền `POST_NOTIFICATIONS` trên Android 13+ được xử lý như thế nào?
**Trả lời:**  
Từ Android 13 (API 33), quyền gửi thông báo là quyền nguy hiểm (Runtime Permission). Trong `MainActivity.java`, ứng dụng kiểm tra `ContextCompat.checkSelfPermission()` và gọi `ActivityCompat.requestPermissions()` để hiện hộp thoại xin phép người dùng ngay khi khởi chạy app lần đầu, đảm bảo tuân thủ 100% chính sách bảo mật của Google.

---

### Câu 23: Chỉ số bão hòa đất hiển thị trên Card cảm biến được hiểu như thế nào?
**Trả lời:**  
Đó là **Chỉ số ướt hóa tương đối của đất (Relative Soil Wetting Index)** tính theo đơn vị $\%$, được chuẩn hóa dựa trên 2 mốc thực nghiệm: $\text{ADC} = 2100$ là đất khô nền ($0\%$) và $\text{ADC} = 530$ là đất bão hòa sũng nước ($100\%$). Ứng dụng hiển thị đúng đại lượng này kèm giá trị ADC thô, không tự ý gán nhãn là độ ẩm thể tích tuyệt đối (VWC) để đảm bảo tính chính xác khoa học của báo cáo.

---

### Câu 24: Nếu hệ thống muốn mở rộng cho hàng nghìn người dân sử dụng cùng lúc thì có đáp ứng được không?
**Trả lời:**  
**Hoàn toàn đáp ứng tốt**, vì:
1. Firebase Realtime Database có khả năng phục vụ hàng trăm nghìn kết nối đồng thời với băng thông phân tán toàn cầu.
2. FCM sử dụng cơ chế **Topic Messaging (`flood_danger`)**. Khi có nguy hiểm, máy chủ chỉ cần phát đúng 1 thông điệp duy nhất tới Topic, hệ thống hạ tầng máy chủ của Google sẽ tự động nhân bản và gửi tới hàng triệu thiết bị trong vòng vài giây mà không làm nghẽn máy chủ của hệ thống.

---

### Câu 25: Nếu tóm tắt toàn bộ đồ án trong 3 câu thì em sẽ nói gì?
**Trả lời:**  
Hệ thống của em là giải pháp cảnh báo sớm lũ quét hoàn chỉnh từ phần cứng tới phần mềm:  
1. **Thu thập dữ liệu**: Các trạm đo N01, N02 đặt tại thượng lưu đo đạc 4 thông số cảm biến (Mưa, Bão hòa đất, Nghiêng sườn, Mực nước suối) và truyền về Gateway qua mạng không dây LoRa tiết kiệm năng lượng.  
2. **Đánh giá nguy cơ**: Gateway G01 đóng vai trò trung tâm tính toán thuật toán Risk duy nhất và đẩy dữ liệu lên Đám mây Firebase qua 4G LTE tốc độ cao.  
3. **Cảnh báo người dân**: Người dùng theo dõi thời gian thực trên Web Dashboard và nhận thông báo đẩy khẩn cấp (Push Notification kèm âm báo và rung) trên Ứng dụng Android khi nguy cơ chạm ngưỡng Nguy Hiểm.
