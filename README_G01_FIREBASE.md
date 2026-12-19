# Gateway G01 & Bảng Giám Sát Trực Tuyến Firebase

Dự án: **“Thiết kế hệ thống giám sát và cảnh báo lũ quét dựa trên nền tảng IoT và WSN”**

---

## 1. Kiến trúc tổng thể

```text
Trạm N01 (Mưa + Độ ẩm đất + ADXL345)  --\
                                         +--> LoRa E32-433T20D (UART2) --> Gateway G01 (ESP32)
Trạm N02 (Siêu âm mực nước + Tốc độ)  --/
                                                                                |
                                                                    UART1 (GPIO26/27, 115200)
                                                                                v
                                                                       SIMCom A7680C 4G LTE
                                                                                |
                                                                           HTTPS REST
                                                                                v
                                                                   Firebase Realtime Database
                                                                                |
                                                                                v
                                                                 Firebase Hosting Web Dashboard
```

- **Không sử dụng bảng điều khiển nội bộ (localhost / 192.168.4.1 / ESP32 WebServer / Wi-Fi AP).**
- Cảnh báo tại chỗ trên Gateway G01 (Đèn Xanh / Vàng / Đỏ và Còi tích cực điều khiển không chặn bằng `millis()`) hoạt động hoàn toàn độc lập ngay cả khi mất kết nối 4G hoặc Firebase.

---

## 2. Cơ sở khoa học và ý nghĩa khung thời gian tham chiếu

> **Ghi chú học thuật bắt buộc:**
> The dashboard time window is an operational reference for the prototype, not a deterministic forecast of disaster occurrence.
> *(Khung thời gian trên bảng giám sát là khoảng tham chiếu vận hành phục vụ mô hình thử nghiệm, không phải dự báo tất định chính xác thời điểm xảy ra thiên tai).*

Các nguồn tài liệu khoa học tham khảo cho thiết kế đa biến và khung thời gian tham chiếu:

1. **Nghiên cứu trượt lở Làng Nủ 2024 (Việt Nam):**
   - *Pham Van Tien, Vu Cao Minh, Dao Minh Duc, Le Hong Luong, Dao Hai Nam, Tran Trung Hieu (2024/2025)*, *"Rainfall-induced catastrophic rapid and long-traveling landslide in Lang Nu hamlet: the worst natural landslide disaster in Vietnam"*, tạp chí **Landslides** (Springer).
   - Ghi nhận lượng mưa tích lũy cực đoan khoảng **356,6 mm trong 55 giờ** trước thảm họa ngày 10/09/2024; sự dâng cao mực nước ngầm và áp lực thủy tĩnh trong đới đá phiến phong hóa nứt nẻ là cơ chế kích hoạt chính.
2. **Hệ thống cảnh báo thiên tai bùn đá Nhật Bản (JMA / MLIT):**
   - Cơ quan Khí tượng Nhật Bản (JMA) và Bộ Đất đai, Hạ tầng, Giao thông và Du lịch (MLIT) kết hợp lượng mưa 60 phút với **Chỉ số nước trong đất (Soil Water Index - SWI)** và dự báo mưa định lượng nhiều giờ trước, hướng tới mục tiêu vận hành tạo khoảng **~2 giờ** chuẩn bị sơ tán an toàn (Cấp cảnh báo 4).
3. **Nghiên cứu cảnh báo sớm đa biến Yindongzi (Trung Quốc):**
   - *Zongji Yang, Liyong Wang, Jianping Qiao, Taro Uchimura, Lin Wang (2020)*, *"Application and verification of a multivariate real-time early warning method for rainfall-induced landslides: implication for evolution of landslide-generated debris flows"*, tạp chí **Landslides** (Springer).
   - Kết hợp cường độ mưa, độ ẩm đất và góc nghiêng biến dạng sườn dốc MEMS tại lưu vực Yindongzi (Tứ Xuyên), ghi nhận các giai đoạn cảnh báo sớm nhiều giờ trước sự kiện: Vàng (~11 giờ), Cam (~5 giờ) và Đỏ (~2 giờ).
4. **Hệ thống cảnh báo dòng bùn đá Đài Loan (ARDSWC):**
   - Cơ quan Phát triển Nông thôn và Bảo tồn Đất - Nước Đài Loan (ARDSWC) ban hành **Cảnh báo Vàng** khi lượng mưa dự báo vượt ngưỡng cảnh báo khu vực (khuyến nghị sơ tán sớm) và **Cảnh báo Đỏ** khi lượng mưa thực đo vượt ngưỡng tới hạn (bắt buộc sơ tán).

---

## 3. Các bước hoàn tất cấu hình thực tế trước khi vận hành đám mây

### Bước 1 — Tạo Realtime Database và lấy `databaseURL` chính xác
1. Mở [Firebase Console](https://console.firebase.google.com/) -> chọn dự án **`flood-warning-64203`**.
2. Vào **Build -> Realtime Database -> Create Database**.
3. Sao chép chính xác địa chỉ URL của cơ sở dữ liệu (ví dụ dạng `https://<ten-db>.<khu-vuc>.firebasedatabase.app`, không có dấu `/` ở cuối).
4. Điền chính xác URL này vào 2 nơi:
   - `Gateway_G01/gateway_config.h`: hằng số `FIREBASE_DATABASE_URL`
   - `web/app.js`: thuộc tính `firebaseConfig.databaseURL`

### Bước 2 — Bật Firebase Authentication và tạo tài khoản thiết bị Gateway
1. Trong Firebase Console -> **Build -> Authentication -> Sign-in method**:
   - Bật **Email/Password**.
   - (Tùy chọn) Bật **Anonymous** nếu muốn người xem bảng giám sát đọc dữ liệu ở chế độ khách đã xác thực mà không cần nhập mật khẩu, trong khi quyền ghi vẫn bị khóa chặt.
2. Vào tab **Users -> Add user**:
   - Tạo tài khoản riêng cho Gateway G01 (ví dụ email thiết bị + mật khẩu mạnh).
   - Sao chép **User UID** của tài khoản thiết bị này.
   - Điền email và mật khẩu vào `FIREBASE_DEVICE_EMAIL` và `FIREBASE_DEVICE_PASSWORD` trong `Gateway_G01/gateway_config.h`.
3. (Khuyến nghị khóa cứng UID thiết bị) Trong **Realtime Database -> Data**, tạo khóa:
   ```json
   {
     "acl": {
       "gatewayUid": "<UID_TAI_KHOAN_GATEWAY_G01>"
     }
   }
   ```

### Bước 3 — Cấu hình APN nhà mạng 4G trên `gateway_config.h`
Xác định đúng nhà mạng của thẻ SIM lắp trên module A7680C và cập nhật `MODEM_APN` trong `Gateway_G01/gateway_config.h` trước khi biên dịch nạp lại cho Gateway G01.

### Bước 4 — Triển khai quy tắc bảo mật và ứng dụng Web lên Firebase Hosting
Trên máy tính đã cài đặt Node.js LTS và `firebase-tools` (`npm install -g firebase-tools`):

```bash
cd c:\Users\Ideapad\Documents\Arduino\DATN
firebase login
firebase deploy
```

Sau khi triển khai thành công, bảng giám sát trực tuyến hoạt động tại địa chỉ HTTPS chính thức của dự án (`https://flood-warning-64203.web.app`).
