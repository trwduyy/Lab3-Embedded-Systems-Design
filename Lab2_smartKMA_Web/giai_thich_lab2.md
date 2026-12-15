# BÁO CÁO & GIẢI THÍCH HỆ THỐNG THỰC HÀNH
## LAB 2: HỆ THỐNG ĐẠI HỌC THÔNG MINH – HVKTMM SMART UNIVERSITY (`Lab2_smartKMA_Web`)

---

## 1. Kiến trúc tổng thể hệ thống

Hệ thống **HVKTMM Smart University** được xây dựng theo mô hình IoT kết nối trực tiếp qua MQTT (**không cần Backend trung gian**). Trình duyệt web dùng thư viện `MQTT.js` kết nối thẳng tới MQTT Broker qua WebSocket bảo mật (`WSS`), trong khi mạch ESP32 trên Wokwi kết nối tới cùng Broker qua TCP:

```text
┌─────────────────────────┐     MQTT / TCP (1883)     ┌─────────────────────────────┐
│   TẦNG THIẾT BỊ BIÊN    │ ◄───────────────────────► │      TẦNG TRUNG GIAN        │
│  ESP32 DevKit-C v4      │   /status, /attendance,   │      MQTT Broker            │
│  (Wokwi Simulation)     │   /alert, /online, /cmd   │      (broker.hivemq.com)    │
└─────────────────────────┘                           └──────────────┬──────────────┘
                                                                     │ MQTT over WSS (8884)
                                                                     ▼
                                                      ┌─────────────────────────────┐
                                                      │       TẦNG ỨNG DỤNG         │
                                                      │  Web Dashboard (index.html) │
                                                      │  HTML/CSS/JS + MQTT.js      │
                                                      └─────────────────────────────┘
```

* **Tầng thiết bị biên ([wowki/sketch.ino](wowki/sketch.ino), [wowki/diagram.json](wowki/diagram.json)):** Thu thập dữ liệu cảm biến phòng họp và ký túc xá, xử lý tự động tại biên (chống quá tải, tắt thiết bị khi phòng trống, bật/tắt đèn, bơm nước chống tràn), điểm danh vân tay mô phỏng và hiển thị tại chỗ trên LCD 20x4.
* **Tầng trung gian (MQTT Broker):** Sử dụng `broker.hivemq.com` với cổng `1883` (TCP cho ESP32) và cổng `8884` (`wss://broker.hivemq.com:8884/mqtt` cho trình duyệt).
* **Tầng ứng dụng ([index.html](index.html)):** Trang web tĩnh chạy trực tiếp trên trình duyệt, nhận bản tin thời gian thực, hiển thị thông số điện năng – môi trường – mực nước bể, bảng điểm danh, danh sách cảnh báo và gửi lệnh điều khiển từ xa.

> [!NOTE]
> **Đồng bộ Topic MQTT:** Cả [wowki/sketch.ino](wowki/sketch.ino#L31) và [index.html](index.html#L1172) đều đang dùng chung `TOPIC_BASE` là `"tkhtnhung/duy/lab2_smartuni"`. Nếu cần đổi sang mã khác để tránh trùng trên broker công cộng, cần đổi đồng bộ ở cả 2 file này.

---

## 2. Các chức năng chính của hệ thống

1. **Giám sát điện năng & bảo vệ quá tải phòng họp:** Đo dòng điện giả lập cho **Máy chiếu** và **Điều hòa** (thang `0–10 A`, điện áp quy đổi `220 V`), tính công suất tức thời (`W`) và điện năng tích lũy (`Wh`). Tự động ngắt relay và phát cảnh báo `danger` khi dòng vượt ngưỡng `8.0 A`.
2. **Tự động tắt thiết bị khi phòng họp trống:** Theo dõi chuyển động từ cảm biến `PIR`. Nếu không có người quá `30 giây` (`EMPTY_OFF_MS = 30000`), tự động tắt máy chiếu và điều hòa (khi `roomAuto = true`).
3. **Chiếu sáng thông minh (PIR + LDR):** Tự động bật đèn phòng họp khi gần đây có người (`< 15 giây`, `LIGHT_HOLD_MS = 15000`) **và** ánh sáng môi trường tối (`lux < 200.0`, `DARK_LUX`), khi `lightAuto = true`.
4. **Điểm danh vân tay:** Mô phỏng bằng 3 nút nhấn tương ứng ID 1, ID 2 và vân tay chưa đăng ký; phát còi Buzzer theo kết quả, hiển thị lên màn hình LCD trong `3 giây`, chống quét trùng trong `60 giây` và gửi lịch sử về Web.
5. **Quản lý ký túc xá (KTX):** Đo mực nước bể bằng cảm biến siêu âm `HC-SR04` (chiều cao bể `200 cm`). Tự động bật bơm khi mực nước `≤ 20%`, tắt bơm khi `≥ 95%` (khi `pumpAuto = true`), và **cưỡng chế ngắt bơm khi `≥ 98%`** để chống tràn kể cả ở chế độ tay. Đồng thời điều khiển từ xa đèn KTX, quạt KTX và máy bơm.

---

## 3. Thuyết minh phần cứng và sơ đồ nối chân (`diagram.json`)

* **Vi điều khiển:** `ESP32 DevKit-C v4`.
* **Phân phối nguồn & chân ADC:**
  * Nhóm cảm biến analog (`potP`, `potA`, `ldr1`) dùng nguồn `3.3V` và nối vào các chân **ADC1** (`GPIO 34`, `GPIO 35`, `GPIO 32`) để tránh xung đột với Wi-Fi (vì Wi-Fi chiếm ADC2).
  * Cảm biến `PIR`, `HC-SR04`, `LCD 20x4 I2C` và cuộn hút `6 Relay` cấp nguồn `5V`.
  * Tiếp điểm `COM` của các relay nối `3.3V`, qua `NO` → LED mô phỏng → điện trở `220 Ω` → `GND` (kích mức `HIGH` ở chân `IN` là đóng relay, bật LED).

| Nhóm chức năng | Linh kiện trên Wokwi | Chân ESP32 | Chức năng & Ghi chú |
| :--- | :--- | :--- | :--- |
| **Môi trường phòng họp** | `DHT22` (`dht1`) | `GPIO 15` | Đọc nhiệt độ (°C) và độ ẩm không khí (%) qua thư viện `DHTesp`. |
| **Dòng máy chiếu** | Chiết áp (`potP`) | `GPIO 34` | Mô phỏng cảm biến dòng `ACS712` (`0–10 A`). |
| **Dòng điều hòa** | Chiết áp (`potA`) | `GPIO 35` | Mô phỏng cảm biến dòng `ACS712` (`0–10 A`). |
| **Ánh sáng** | Quang trở (`ldr1`) | `GPIO 32` (`AO`) | Tính độ rọi `lux` theo đặc tuyến mô phỏng Wokwi. |
| **Hiện diện** | Cảm biến `PIR` (`pir1`) | `GPIO 27` | `HIGH` khi phát hiện chuyển động. |
| **Mực nước KTX** | Siêu âm `HC-SR04` (`sonar`) | `GPIO 5` (TRIG), `GPIO 18` (ECHO) | Đo khoảng cách mặt nước, quy đổi `%` theo chiều cao bể `200 cm`. |
| **Vân tay ID 1** | Nút nhấn xanh lá (`fp1`) | `GPIO 4` (`INPUT_PULLUP`) | Sinh viên: `Nguyễn Văn An` – MSSV `AT190101`. |
| **Vân tay ID 2** | Nút nhấn xanh dương (`fp2`) | `GPIO 16` (`INPUT_PULLUP`) | Sinh viên: `Trần Thị Bình` – MSSV `AT190102`. |
| **Vân tay lạ** | Nút nhấn đỏ (`fp3`) | `GPIO 17` (`INPUT_PULLUP`) | Trả về `id = -1` (vân tay không hợp lệ). |
| **Còi báo** | `Buzzer` (`bz1`) | `GPIO 14` | Phát âm `2000 Hz` qua `tone()` khi quét vân tay. |
| **Hiển thị tại chỗ** | `LCD 20x4 I2C` (`lcd1`, `0x27`) | `GPIO 21` (SDA), `GPIO 22` (SCL) | Hiển thị trạng thái Wi-Fi/MQTT, T/H, công suất, thiết bị, mực nước hoặc kết quả điểm danh. |
| **Tải phòng họp** | `rlP` (trắng), `rlA` (cyan), `rlL` (vàng) | `GPIO 23`, `GPIO 19`, `GPIO 26` | Máy chiếu, Điều hòa, Đèn phòng họp. |
| **Tải KTX** | `rlDL` (vàng), `rlDF` (xanh dương), `rlPU` (xanh lá) | `GPIO 25`, `GPIO 33`, `GPIO 13` | Đèn KTX, Quạt KTX, Máy bơm KTX. |

---

## 4. Giải thích chi tiết Firmware (`sketch.ino`)

### 4.1. Thư viện sử dụng ([wowki/libraries.txt](wowki/libraries.txt))
* `PubSubClient`: Giao tiếp MQTT.
* `ArduinoJson`: Đóng gói và giải mã bản tin JSON (`JsonDocument`).
* `DHT sensor library for ESPx` (`DHTesp`): Đọc cảm biến `DHT22` trên ESP32.
* `LiquidCrystal I2C`: Điều khiển màn hình LCD 20x4 qua I2C.

### 4.2. Các hàm và luồng xử lý chính
1. **`setup()`:**
   * Khởi tạo 6 relay ở trạng thái tắt (`LOW`), các nút nhấn vân tay `INPUT_PULLUP`, độ phân giải ADC 12-bit (`analogReadResolution(12)`).
   * Kết nối Wi-Fi `Wokwi-GUEST` (kênh 6, timeout 15 giây; nếu thất bại vẫn cho chạy offline).
   * Đồng bộ thời gian thực qua NTP (`configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com")`) theo múi giờ `GMT+7`. Nếu chưa lấy được giờ NTP, `nowStr()` trả về dạng `"T+<giây>s"`.
   * Cấu hình `mqtt.setBufferSize(1024)` để đủ sức chứa gói JSON trạng thái tổng hợp.

2. **`readSensors()` (chạy mỗi `1000 ms`):**
   * Đọc nhiệt độ, độ ẩm từ `DHT22`.
   * `readCurrentA()`: Lấy trung bình 8 lần đọc ADC để giảm nhiễu, quy đổi ra Ampe (`0–10 A`). Khi relay tương ứng đang tắt, dòng điện được gán bằng `0` (`iProj = devs[D_PROJ].on ? rawP : 0`).
   * `readLux()`: Chuyển giá trị ADC sang điện áp `0–3.3V`, tính điện trở quang trở $R$ và quy đổi ra cường độ sáng `lux` (`RL10 = 50 kΩ`, `gamma = 0.7`).
   * `readTankDistanceCm()`: Kích xung `TRIG` `10 µs`, đo thời gian phản hồi `ECHO` (timeout `30000 µs`), tính khoảng cách `us / 58.0` cm rồi suy ra phần trăm mực nước bể.

3. **`autoLogic()` (chạy liên tục trong `loop()`):**
   * Cập nhật `lastMotionMs` mỗi khi `PIN_PIR == HIGH`.
   * **Đèn tự động (`lightAuto`):** Bật đèn nếu có người trong `15s` gần nhất và `lux < 200`.
   * **Phòng trống (`roomAuto`):** Nếu quá `30s` không có chuyển động mà máy chiếu hoặc điều hòa đang bật → tắt cả hai và gửi cảnh báo `info`.
   * **Bảo vệ quá tải:** Nếu `iProj > 8.0 A` hoặc `iAC > 8.0 A` → ngắt relay tương ứng và gửi cảnh báo `danger`.
   * **Bơm KTX (`pumpAuto`) & chống tràn:** Bật bơm khi `tankLevel <= 20%`, tắt khi `>= 95%`; nếu `>= 98%` thì cưỡng chế tắt bơm kể cả khi `pumpAuto == false`.
   * **Tích lũy điện năng:** Cộng dồn `energyWh += (iProj + iAC) * 220.0 * deltaMs / 3600000.0`.

4. **`handleAttendance()` & `scanFingerprint()`:**
   * Chống dội phím `600 ms`. Khi nhấn `PIN_FP1` (`id = 1`), `PIN_FP2` (`id = 2`), hoặc `PIN_FP3` (`id = -1`):
     * Không khớp trong mảng `students[]`: LCD báo `"VAN TAY KHONG HOP LE"`, còi kêu `3` hồi ngắn, gửi JSON `"ok": false`.
     * Đã quét trong vòng `60 giây` trước đó: LCD báo `"Da diem danh roi"`, còi kêu `2` hồi, gửi JSON `"ok": true, "dup": true`.
     * Hợp lệ: cập nhật `lastScan`, LCD hiển thị tên + MSSV + giờ trong `3 giây` (`lcdMsgUntil`), còi kêu `1` hồi `200 ms`, gửi JSON `"ok": true`.

5. **Giao tiếp MQTT (`mqttLoop()`, `publishStatus()`, `onMqtt()`):**
   * Kết nối kèm **Last Will and Testament (LWT)**: topic `/online` giữ cờ `retain = true` (`"1"` khi kết nối, `"0"` tự động khi mất kết nối đột ngột).
   * `publishStatus()` gửi định kỳ mỗi `2000 ms` (hoặc ngay lập tức sau khi nhận lệnh từ Web vì `onMqtt()` đặt `tPub = 0`).
   * `onMqtt()` nhận JSON từ `/cmd`:
     * Điều khiển thiết bị: `{"dev":"projector","state":true}` (khi thao tác tay đèn phòng họp hoặc máy bơm, firmware tự tắt `lightAuto`/`pumpAuto`; nếu bật bơm khi bể `>= 98%` sẽ từ chối và gửi cảnh báo; nếu bật máy chiếu/điều hòa thì cập nhật `lastMotionMs` để không bị tắt nhầm ngay).
     * Đổi chế độ tự động: `{"mode":"pumpAuto","state":false}`.
     * Đặt lại điện năng: `{"action":"resetEnergy"}`.

---

## 5. Giải thích giao thức MQTT & Giao diện Web (`index.html`)

### 5.1. Danh sách các Topic MQTT (`<TOPIC_BASE>` = `tkhtnhung/.../lab2_smartuni`)

| Topic | Chiều truyền | Chu kỳ / Sự kiện | Nội dung JSON / Giá trị tiêu biểu |
| :--- | :--- | :--- | :--- |
| `<TOPIC_BASE>/status` | ESP32 → Web | Mỗi `2s` & ngay sau lệnh | `{"meeting":{"temp":29.5,"hum":68,"motion":true,"lux":350,"iProj":1.2,"pProj":264,"iAC":3.5,"pAC":770,"power":1034,"energyWh":12.34},"dorm":{"level":40,"distance":120},"dev":{...},"mode":{...},"uptime":120,"time":"..."}` |
| `<TOPIC_BASE>/attendance` | ESP32 → Web | Mỗi lần quét nút vân tay | `{"time":"...","fingerId":1,"ok":true,"name":"Nguyễn Văn An","mssv":"AT190101","status":"Có mặt"}` |
| `<TOPIC_BASE>/alert` | ESP32 → Web | Khi có sự cố / sự kiện | `{"level":"danger","msg":"Điều hòa quá tải 8.5A -> đã ngắt relay","time":"..."}` |
| `<TOPIC_BASE>/online` | ESP32 → Web | Kết nối / LWT (`retain`) | `"1"` (online) hoặc `"0"` (offline) |
| `<TOPIC_BASE>/cmd` | Web → ESP32 | Khi người dùng thao tác | `{"dev":"ac","state":true}` hoặc `{"mode":"lightAuto","state":false}` hoặc `{"action":"resetEnergy"}` |

### 5.2. Hoạt động của Web Dashboard ([index.html](index.html))
* Không cần backend Node.js hay build tool; mở trực tiếp file [index.html](index.html) trên trình duyệt (yêu cầu có Internet để tải `mqtt.min.js` từ CDN và kết nối `wss://broker.hivemq.com:8884/mqtt`).
* **Theo dõi trạng thái:**
  * 8 thẻ thông số phòng họp (nhiệt độ, độ ẩm, công suất, điện năng Wh có nút **Đặt lại**, dòng máy chiếu/điều hòa kèm thanh tiến độ đổi màu vàng ở `≥ 6A` và đỏ ở `≥ 8A`, độ sáng lux, trạng thái có người/phòng trống).
  * Khối điều khiển 6 thiết bị (công tắc bật máy bơm có hộp thoại `confirm()` xác nhận an toàn) và 3 nút bật/tắt chế độ `AUTO ON / AUTO OFF`.
  * Mô phỏng trực quan mực nước bể KTX (`tankWater`) đổi màu theo ngưỡng (`≤ 20%` thấp, `≥ 95%` đầy, `≥ 98%` tràn).
  * Bảng lịch sử điểm danh vân tay (giữ tối đa `30` lượt gần nhất) và danh sách cảnh báo (tối đa `30` mục; cảnh báo `danger` hiện thêm Toast thông báo).
* **Giám sát dữ liệu cũ (Watchdog):** Bộ đếm `setInterval` mỗi `2 giây` kiểm tra `lastStatusAt`; nếu quá `8 giây` không có gói `/status` mới, huy hiệu đồng bộ chuyển sang trạng thái cảnh báo *"Dữ liệu đã cũ"*.

---

## 6. Hướng dẫn chạy nhanh

1. **Đồng bộ Topic:** Đảm bảo `TOPIC_BASE` trong [wowki/sketch.ino](wowki/sketch.ino#L31) và [index.html](index.html#L1172) giống hệt nhau (ví dụ đều là `"tkhtnhung/duy/lab2_smartuni"`).
2. **Chạy mô phỏng Wokwi:** Mở project trên Wokwi (hoặc dùng [wowki/wokwi-project.txt](wowki/wokwi-project.txt), [wowki/diagram.json](wowki/diagram.json), [wowki/sketch.ino](wowki/sketch.ino), [wowki/libraries.txt](wowki/libraries.txt)) rồi bấm **Start Simulation**, chờ LCD báo kết nối Wi-Fi (`W`) và MQTT (`M`).
3. **Mở giao diện Web:** Mở trực tiếp file [index.html](index.html) bằng trình duyệt. Khi góc trên bên phải hiện **MQTT đã kết nối** và **ESP32 online**, có thể thử gạt biến trở dòng `potP`/`potA` vượt `8A`, thay đổi khoảng cách `HC-SR04`, kích `PIR`, hoặc bấm 3 nút vân tay để quan sát phản hồi hai chiều.
