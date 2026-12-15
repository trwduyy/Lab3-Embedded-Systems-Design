# BÁO CÁO THỰC HÀNH THIẾT KẾ HỆ THỐNG NHÚNG
## LAB 3.1: XÂY DỰNG HỆ THỐNG QUẢN LÝ NÔNG TRẠI THÔNG MINH (SMART FARM – HTTP POLLING)

---

## 1. Kiến trúc tổng thể hệ thống

Hệ thống **Quản lý nông trại thông minh (Smart Farm)** được thiết kế theo mô hình IoT **3 tầng giao tiếp trực tiếp qua HTTPS / WebSocket (không dùng MQTT Broker)**, kết hợp xử lý tự động tại biên trên ESP32 với giám sát và điều khiển từ xa theo thời gian thực trên Web Dashboard:

```text
┌─────────────────────────┐   HTTPS POST /api/esp/sync   ┌─────────────────────────┐
│   TẦNG THIẾT BỊ BIÊN    │ ───────────────────────────► │     TẦNG MÁY CHỦ        │
│  ESP32 DevKit-C V4      │  (Pinggy / Tunnel / Render)  │   Node.js + Express     │
│  (Wokwi - HTTP Polling) │ ◄─────────────────────────── │   + Socket.IO + RAM     │
└─────────────────────────┘   JSON Response (cmd, cmdSeq) └────────────┬────────────┘
                                                                       │ WebSocket / REST API
                                                                       ▼
                                                          ┌─────────────────────────┐
                                                          │     TẦNG ỨNG DỤNG       │
                                                          │  Web Dashboard          │
                                                          │  (PC & Điện thoại)      │
                                                          └─────────────────────────┘
```

* **Tầng thiết bị biên (Wokwi - ESP32):** Thu thập thông số môi trường từ cảm biến, hiển thị tại chỗ trên LCD 20x4, tự động vận hành thiết bị theo ngưỡng an toàn và chủ động đồng bộ với Server bằng cơ chế **HTTP Polling** qua kết nối `HTTPS` (Pinggy / Cloudflare Tunnel / Render) tới endpoint `POST /api/esp/sync`.
* **Tầng máy chủ (Backend - Node.js):** Tiếp nhận dữ liệu cảm biến qua REST API có xác thực khóa thiết bị (`X-Device-Key`), quản lý **hàng đợi lệnh (`pendingCmd`)** kèm số thứ tự `cmdSeq` / `ackSeq`, lưu bộ đệm lịch sử 50 mẫu gần nhất và phát dữ liệu thời gian thực qua Socket.IO xuống trình duyệt.
* **Tầng ứng dụng (Frontend - Web Responsive):** Giao diện trực quan dùng trên máy tính và điện thoại, hiển thị 6 thông số môi trường, biểu đồ diễn biến, công tắc gạt thiết bị, 4 mức đóng/mở mái che và thanh trượt cài đặt ngưỡng tự động.

---

## 2. Thuyết minh sơ đồ nguyên lý phần cứng

### 2.1. Khối xử lý trung tâm và nguyên tắc phân phối nguồn
* **Vi điều khiển trung tâm:** Module **ESP32 DevKit-C V4** tích hợp sẵn Wi-Fi 2.4 GHz, bộ chuyển đổi ADC độ phân giải 12-bit (dải giá trị `0 – 4095`), giao tiếp nối tiếp I2C và bộ tạo xung PWM phần cứng.
* **Phân tách đường nguồn cấp:**
  * **Nguồn `3.3V`:** Cấp cho toàn bộ khối cảm biến đầu vào (`DHT22`, chiết áp độ ẩm đất, quang điện trở `LDR`, chiết áp trượt mực nước) nhằm đảm bảo mức điện áp tín hiệu đầu vào không vượt quá ngưỡng chịu đựng `3.3V` của các chân GPIO trên ESP32.
  * **Nguồn `5V`:** Cấp cho khối chấp hành và hiển thị công suất lớn hơn (`3 module Relay`, động cơ `Servo` mái che, màn hình `LCD 20x4`) để đảm bảo dòng điện ổn định, tránh sụt áp gây reset vi điều khiển. Toàn bộ linh kiện dùng chung một đường tham chiếu đất (`GND`).
* **Lựa chọn nhóm chân ADC1:** Khi ESP32 bật Wi-Fi, bộ chuyển đổi `ADC2` bị chiếm dụng bởi trình điều khiển mạng không dây. Vì vậy, tất cả cảm biến xuất tín hiệu tương tự đều được đấu nối vào nhóm chân **ADC1** (`GPIO 32`, `GPIO 34`, `GPIO 35`) để đảm bảo đọc dữ liệu chính xác, không xung đột.

### 2.2. Bảng phân chân và chức năng linh kiện

| Khối chức năng | Linh kiện trên Wokwi | Chuẩn giao tiếp | Chân ESP32 | Nguyên lý hoạt động & Quy đổi tín hiệu |
| :--- | :--- | :--- | :--- | :--- |
| **Cảm biến môi trường** | Cảm biến nhiệt độ & độ ẩm `DHT22` | Digital (1-Wire) | `GPIO 15` | Truyền dữ liệu số nhiệt độ (°C) và độ ẩm không khí (%) trực tiếp về vi điều khiển. |
| **Cảm biến độ ẩm đất** | Chiết áp xoay (`Potentiometer`) | Analog (`ADC1`) | `GPIO 34` | Mô phỏng điện áp cảm biến độ ẩm đất (`0 – 3.3V`), quy đổi tuyến tính `0 – 4095` sang `0 – 100%`. |
| **Cảm biến ánh sáng** | Quang điện trở (`Photoresistor LDR`) | Analog (`ADC1`) | `GPIO 35` | Xuất điện áp giảm dần theo độ rọi; firmware đảo dải `4095 → 0` sang `0 → 2000 lux`. |
| **Cảm biến mực nước** | Chiết áp trượt (`Slide Pot`) | Analog (`ADC1`) | `GPIO 32` | Mô phỏng mức nước trong bể chứa, quy đổi `0 – 4095` sang `0 – 100%`. |
| **Cảm biến mưa** | Công tắc gạt (`Slide Switch`) | Digital Input (`PULLUP`) | `GPIO 4` | Gạt sang trái nối `GND` (`LOW`) báo hiệu **Đang mưa**; gạt sang phải (`HIGH`) báo hiệu **Tạnh ráo**. |
| **Nút chuyển chế độ** | Nút nhấn (`Pushbutton`) | Digital Input (`PULLUP`) | `GPIO 5` | Chuyển đổi nhanh giữa hai chế độ `AUTO` và `MANUAL` ngay tại vườn (chống dội phím `400 ms`). |
| **Chấp hành tưới tiêu** | `Relay 1` + LED xanh lá + R `220Ω` | Digital Output | `GPIO 25` | Kích mức cao (`HIGH`) đóng tiếp điểm thường mở `NO`, cấp nguồn `5V` bật LED mô phỏng máy bơm. |
| **Chấp hành chiếu sáng** | `Relay 2` + LED vàng + R `220Ω` | Digital Output | `GPIO 26` | Kích mức cao (`HIGH`) đóng tiếp điểm `NO`, bật LED mô phỏng đèn chiếu sáng bổ sung. |
| **Chấp hành thông gió** | `Relay 3` + LED xanh dương + R `220Ω` | Digital Output | `GPIO 27` | Kích mức cao (`HIGH`) đóng tiếp điểm `NO`, bật LED mô phỏng quạt thông gió làm mát. |
| **Chấp hành mái che** | Động cơ `Servo` | PWM (`50 Hz`) | `GPIO 13` | Điều chế độ rộng xung (`500 – 2400 µs`) xoay các góc: `0°` (Mở), `45°` (Mở 1/2), `60°` (Mở hé), `90°` (Đóng). |
| **Cảnh báo tại chỗ** | Còi báo (`Buzzer`) | Digital Output | `GPIO 14` | Kích mức cao (`HIGH`) phát âm thanh cảnh báo khi bể cạn nước, nhiệt độ quá cao hoặc đất quá khô. |
| **Hiển thị tại chỗ** | Màn hình `LCD 20x4 I2C` (địa chỉ `0x27`) | I2C (`400 kHz`) | `GPIO 21` (SDA)<br>`GPIO 22` (SCL) | Hiển thị xoay vòng 3 trang thông tin môi trường, trạng thái thiết bị và trạng thái `HTTP: Online/Offline`. |

---

## 3. Giải thích chi tiết mã nguồn Firmware trên Wokwi ([wowki/sketch.ino](wowki/sketch.ino))

Chương trình trên ESP32 được tổ chức theo kiến trúc **bất đồng bộ theo mốc thời gian (`millis()`)** kết hợp giao tiếp **HTTP Polling tái sử dụng phiên TLS (`http.setReuse(true)`)**.

### 3.1. Cấu hình kết nối & Cấu trúc dữ liệu
* **Cấu hình mạng & xác thực:**
  * `SERVER_SYNC_URL`: Đường dẫn HTTPS công khai trỏ tới endpoint `/api/esp/sync` của Server (qua Pinggy, Cloudflare Tunnel hoặc Render).
  * `DEVICE_KEY = "smartfarm-duy-2026"`: Khóa gửi trong HTTP header `X-Device-Key` để Server xác thực thiết bị.
  * `secureClient.setInsecure()`: Bỏ qua bước kiểm tra chứng chỉ SSL khi chạy mô phỏng Wokwi qua tunnel HTTPS.
* **3 cấu trúc `struct` quản lý trạng thái:**
  * `Sensors sv`: Lưu giá trị tức thời của 6 cảm biến (`temp`, `humi`, `soil`, `lux`, `tank`, `rain`).
  * `Devices dev`: Lưu trạng thái điều khiển của 4 cơ cấu chấp hành (`pump`, `light`, `fan`, góc `roof`).
  * `Config cfg`: Lưu 5 ngưỡng vận hành tự động (`soilMin`, `tempMax`, `luxMin`, `luxMax`, `tankMin`).
* **Biến đồng bộ lệnh:** `lastAckSeq` (số thứ tự lệnh gần nhất đã thực thi) và `needQuickSync` (cờ kích hoạt đồng bộ ngay mà không đợi hết chu kỳ `1500 ms`).

### 3.2. Giải thích các hàm cốt lõi trong `sketch.ino`

1. **`connectWiFi()`:**
   * Thiết lập `WiFi.mode(WIFI_STA)` và truyền kênh cố định `WiFi.begin(WIFI_SSID, WIFI_PASS, 6)` cho mạng ảo `Wokwi-GUEST` (giúp bỏ qua bước quét 13 kênh, kết nối nhanh và tự thử lại sau `15 giây` nếu mất kết nối).
2. **`readSensors()`:**
   * Đọc nhiệt độ, độ ẩm từ `DHT22` (kiểm tra `!isnan()`).
   * Đọc ADC 12-bit từ `GPIO 34` (độ ẩm đất) và `GPIO 32` (mực nước) quy đổi sang `0 – 100%` qua `adcToPercent()`.
   * Đọc quang trở `LDR` tại `GPIO 35` và dùng `map(rawL, 4095, 0, 0, 2000)` sang `lux`.
   * Đọc công tắc mưa tại `GPIO 4` (`LOW` = đang mưa).
3. **`autoControl()` (Thuật toán tự động có vùng trễ Hysteresis):**
   * Chỉ thực thi khi `autoMode == true`.
   * Áp dụng vùng trễ giữa ngưỡng bật và ngưỡng tắt (ví dụ: bật bơm khi `soil < soilMin` và chỉ tắt khi `soil >= soilMin + 10`; đóng mái che `90°` khi có mưa hoặc `lux >= luxMax`, chỉ mở lại `0°` khi tạnh mưa và `lux <= luxMax - 150`) để tránh relay đóng/ngở liên tục.
   * Nếu bất kỳ thiết bị nào đổi trạng thái, gọi `applyDevices()` và bật `needQuickSync = true` để báo lên Server ngay.
4. **`checkAlarm()`:**
   * Kiểm tra 3 điều kiện nguy hiểm theo thứ tự ưu tiên: cạn nước bể (`tank < tankMin`), quá nhiệt (`temp > tempMax + 5°C`), đất quá khô (`soil < 10%`). Khi có cảnh báo, bật `PIN_BUZZER` mức `HIGH` và gán chuỗi `alarmMsg`.
5. **`syncWithServer(bool isAckPacket)`:**
   * Đóng gói `StaticJsonDocument<384>` gồm 6 thông số cảm biến, `mode`, `alarm`, `ackSeq`, `isAck` và object `dev`.
   * Gửi `HTTP POST` tới `SERVER_SYNC_URL` với `http.setReuse(true)` (tái sử dụng kết nối TLS để giảm độ trễ bắt tay HTTPS) và timeout `4000 ms`.
   * Nếu `httpCode == 200`: đặt `serverOnline = true`, phân tích `resBody` (`StaticJsonDocument<512>`). Nếu `!resDoc["cmd"].isNull()`, gọi `applyCommandFromServer()`, cập nhật `lastAckSeq = cmdSeq` và đặt `needQuickSync = true` để gửi gói xác nhận (`isAck = true`) ngược lại ngay lập tức.
   * Nếu lỗi HTTP: đặt `serverOnline = false` và gọi `http.end()` để dọn phiên kết nối lỗi.
6. **`applyCommandFromServer(JsonObject d)`:**
   * Cập nhật `autoMode`, điều khiển thiết bị (khi `!autoMode`) và các ngưỡng mới (`soilMin`, `tempMax`, `luxMin`, `luxMax`, `tankMin`), chạy `autoControl()` nếu đang ở `AUTO`, rồi xuất tín hiệu phần cứng qua `applyDevices()`.
7. **`loop()`:**
   * Kiểm tra Wi-Fi; quét nút cứng `PIN_BTN_MODE` (chống dội `400 ms`) để đổi `AUTO`/`MANUAL` tại chỗ (bật `needQuickSync`).
   * **Nhịp `300 ms`:** Đọc cảm biến, chạy `autoControl()`, `checkAlarm()`, `applyDevices()`. Nếu `prevRain != sv.rain`, bật `needQuickSync = true` và cập nhật LCD ngay.
   * **Đồng bộ nhanh (`needQuickSync`):** Gọi ngay `syncWithServer(true)` và đặt lại `tSync = millis()`.
   * **Nhịp `1500 ms` (`SYNC_INTERVAL_MS`):** Gọi `syncWithServer(false)` để gửi telemetry định kỳ và lấy lệnh mới (nếu có).
   * **Nhịp `2500 ms`:** Xoay vòng 3 trang LCD 20x4 (bus I2C `400 kHz`).

---

## 4. Giải thích chi tiết mã nguồn Server Backend ([smartfarm-lab31/server.js](smartfarm-lab31/server.js))

File `server.js` đóng vai trò **máy chủ trung tâm giao tiếp hai chiều**: nhận bản tin HTTP Polling từ ESP32 và đồng bộ thời gian thực qua WebSocket (Socket.IO) với các trình duyệt Web.

### 4.1. Khởi tạo máy chủ và hàng đợi lệnh
* **Express & HTTP Server:** Phục vụ giao diện tĩnh trong `public/`, bật middleware `cors()` và `compression()`, cung cấp REST API (`/api/esp/sync`, `/api/state`, `/api/history`, `/api/cmd`).
* **Socket.IO Server:** Thiết lập `transports: ['websocket', 'polling']` (`pingInterval: 10000`, `pingTimeout: 5000`) để đẩy cập nhật tức thời xuống PC và điện thoại.
* **Bộ nhớ đệm trong RAM (`state` và `history`):** Lưu trạng thái hiện tại của nông trại và tối đa `MAX_HISTORY = 50` điểm dữ liệu gần nhất cho biểu đồ.
* **Cơ chế hàng đợi lệnh chống giật công tắc:**
  * `pendingCmd`: Lưu lệnh đang chờ ESP32 đến lấy trong lần polling kế tiếp.
  * `currentCmdSeq`: Số thứ tự lệnh mới nhất.
  * `waitingAckSeq` & `waitingAckUntil`: Khóa tạm thời việc ghi đè trạng thái thiết bị cũ từ ESP32 (tối đa `5000 ms`) cho tới khi ESP32 gửi lên `ackSeq >= waitingAckSeq`.

### 4.2. Xử lý `POST /api/esp/sync` và Heartbeat
1. **Xác thực khóa:** Kiểm tra header `x-device-key === DEVICE_KEY`; nếu sai trả về `401`.
2. **Cập nhật trạng thái kết nối & cảm biến:** Ghi nhận `lastPacketTs = Date.now()`, `state.online = true`, cập nhật `state.sensors` và `state.alarm`.
3. **Kiểm tra ACK & cập nhật thiết bị:** Nếu `ackSeq >= waitingAckSeq` thì mở khóa (`waitingAckSeq = 0`). Khi không trong trạng thái `isWaitingForAck`, cập nhật `state.mode` và `state.dev` theo dữ liệu ESP32 gửi lên.
4. **Phân loại gói tin (`isAck`):**
   * Nếu `isAck == false` (gói định kỳ `1.5s`): lưu thêm 1 điểm vào `history` và phát `io.emit('telemetry', { state, point })`.
   * Nếu `isAck == true` (gói xác nhận nhanh): phát `io.emit('state_ack', { state })` mà không làm trùng điểm trên biểu đồ.
5. **Trả lệnh trong chính HTTP Response:** Nếu `pendingCmd !== null`, lấy `cmdToSend = pendingCmd`, `seqToSend = currentCmdSeq`, xóa `pendingCmd` và trả JSON `{ ok: true, cmdSeq, cmd }` ngay cho ESP32.
* **Heartbeat Watchdog:** `setInterval` mỗi `2000 ms` kiểm tra `lastPacketTs`; nếu quá `7000 ms` không thấy ESP32 gọi `/api/esp/sync`, tự đặt `state.online = false` và phát `state_sync` xuống Web.

### 4.3. Hàm điều phối lệnh `dispatchCommand(rawCmd)`
* **Gộp lệnh thông minh (Command Coalescing):** Nếu đang ở chế độ `auto` mà người dùng bật/tắt một thiết bị trên Web, hàm tự chèn `"mode": "manual"` vào lệnh (ví dụ `{"mode":"manual","pump":1}`) và cập nhật `state` ngay trên RAM.
* Nếu người dùng bấm nhiều nút liên tiếp trước khi ESP32 kịp hỏi, lệnh mới được gộp vào `pendingCmd = { ...(pendingCmd || {}), ...payload }`, tăng `currentCmdSeq`, đặt `waitingAckUntil = Date.now() + 5000` và phát `state_sync` (hoặc `cfg_sync` nếu đổi ngưỡng) xuống tất cả trình duyệt khác.

---

## 5. Mô tả chi tiết quá trình tương tác giữa Wokwi và Server

### 5.1. Kịch bản A: Thao tác trên Wokwi → Cập nhật lên Server và Web
Ví dụ: Người dùng **gạt công tắc mưa** sang trái trên mạch mô phỏng Wokwi.

1. **Bước 1 – Thu nhận tín hiệu trên ESP32:** Trong chu kỳ `300 ms`, `readSensors()` đọc `digitalRead(PIN_RAIN) == LOW` và gán `sv.rain = true`.
2. **Bước 2 – Xử lý tự động tại biên (khi đang ở chế độ `AUTO`):** `autoControl()` đóng mái che (`dev.roof = 90`), ngắt máy bơm (`dev.pump = false`), gọi `applyDevices()` và bật `needQuickSync = true`.
3. **Bước 3 – Đồng bộ tức thời lên Server:** `loop()` phát hiện `prevRain != sv.rain` hoặc `needQuickSync == true`, lập tức gọi `syncWithServer(true)` gửi `HTTPS POST /api/esp/sync` kèm header `X-Device-Key` lên Server Node.js qua tunnel.
4. **Bước 4 – Server xử lý & phát Socket.IO:** Route `/api/esp/sync` cập nhật `state` trong RAM, ghi nhận `lastPacketTs` và phát `state_ack` (hoặc `telemetry` ở chu kỳ `1.5s`) qua Socket.IO tới mọi trình duyệt đang mở.
5. **Bước 5 – Cập nhật giao diện Web:** `index.html` nhận sự kiện WebSocket, hiển thị **Thời tiết: Đang mưa**, nút mái che chuyển sang **Đóng** và biểu đồ được cập nhật ở các gói định kỳ.

### 5.2. Kịch bản B: Thao tác trên Web → Thực thi trên Wokwi
Ví dụ: Người dùng **gạt công tắc Bơm tưới nước** trên trình duyệt điện thoại hoặc máy tính.

1. **Bước 1 – Giao diện gửi lệnh:** `toggleDev('pump')` cập nhật UI tức thì và phát sự kiện WebSocket `socket.emit('cmd', { mode: 'manual', pump: 1 })` tới Server.
2. **Bước 2 – Server xếp lệnh vào hàng đợi:** `dispatchCommand()` gộp lệnh vào `pendingCmd`, tăng `currentCmdSeq`, đặt khóa chờ ACK `5 giây` và phát `state_sync` tới các trình duyệt khác.
3. **Bước 3 – ESP32 lấy lệnh trong lần Polling kế tiếp (≤ `1.5 giây`):** Ở chu kỳ `syncWithServer(false)`, ESP32 gửi `POST /api/esp/sync` và nhận về response HTTP `200` chứa `{ "ok": true, "cmdSeq": N, "cmd": { "mode": "manual", "pump": 1 } }`.
4. **Bước 4 – ESP32 thực thi & xác nhận ACK:** `applyCommandFromServer()` chuyển `autoMode = false`, bật `dev.pump = true`, kích `GPIO 25` làm sáng LED xanh lá trên Relay 1, lưu `lastAckSeq = N` và đặt `needQuickSync = true` để gọi lại `syncWithServer(true)` báo `ackSeq: N` xác nhận hoàn tất với Server.
