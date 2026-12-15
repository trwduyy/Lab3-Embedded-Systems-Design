# BÁO CÁO THỰC HÀNH THIẾT KẾ HỆ THỐNG NHÚNG

## LAB 3.2: XÂY DỰNG HỆ THỐNG QUẢN LÝ CÁC ĐÈN LED QUẢNG CÁO TỪ XA (HTTP POLLING)

---

## 1. Kiến trúc tổng thể hệ thống

Hệ thống **Quản lý đèn LED quảng cáo (LED Ads Studio)** được thiết kế theo mô hình IoT đa người dùng (Multi-tenant) gồm **3 tầng giao tiếp trực tiếp qua HTTPS / WebSocket (không dùng MQTT Broker)**, trong đó **Server Backend (Node.js)** đóng vai trò trung tâm xử lý xác thực, phân quyền sở hữu thiết bị, lưu trữ bền vững và điều phối hàng đợi lệnh tới các mạch mô phỏng trên Wokwi:

```text
┌─────────────────────────────┐  HTTPS POST /api/esp/sync  ┌─────────────────────────┐
│    TẦNG THIẾT BỊ BIÊN       │ ─────────────────────────► │     TẦNG MÁY CHỦ        │
│  Wokwi: LED01, LED02 ...    │  (Pinggy / Tunnel / Render) │  Node.js + Express      │
│  (ESP32 + 4x MAX7219 32x8)  │ ◄───────────────────────── │  + database.js (JSON)   │
│  Dual-core: HTTP + Display  │  JSON Response (cmdSeq/cmd) └────────────┬────────────┘
└─────────────────────────────┘                                         │ REST API + Socket.IO
                                                                        ▼
                                                           ┌─────────────────────────┐
                                                           │      TẦNG ỨNG DỤNG      │
                                                           │  Web Dashboard 3D       │
                                                           │  (Điện thoại & Máy tính)│
                                                           └─────────────────────────┘
```

---

## 2. Liệt kê linh kiện, cơ chế hoạt động và lý do lựa chọn

Mỗi biển LED quảng cáo (`LED01`, `LED02`) được mô phỏng trên một dự án Wokwi độc lập với cấu trúc phần cứng thống nhất:

| STT | Linh kiện trên Wokwi | Mã linh kiện | Chân nối ESP32 | Cơ chế hoạt động | Lý do lựa chọn |
| :-: | :--- | :--- | :--- | :--- | :--- |
| 1 | **Vi điều khiển ESP32 DevKit v1** | `board-esp32-devkit-v1` | — | Chạy firmware Arduino **2 nhân (Dual-core)**: Core 0 thực hiện HTTP Polling qua Wi-Fi `Wokwi-GUEST`, Core 1 quét LED ma trận SPI và xử lý nút nhấn. | Có 2 nhân độc lập giúp việc gọi HTTPS không làm giật/đứng chữ chạy trên LED; tích hợp NVS (`Preferences`) lưu cấu hình khi mất điện. |
| 2 | **Ma trận LED 4× MAX7219 (32×8)** | `wokwi-max7219-matrix` (`chain: 4`, `layout: parola`) | `DIN → D23`<br>`CS → D5`<br>`CLK → D18`<br>`VCC → VIN`<br>`GND → GND` | 4 module LED 8×8 mắc nối tiếp (daisy-chain) dùng IC giải mã MAX7219, nhận dữ liệu nối tiếp qua bus SPI để quét hàng/cột và điều chỉnh độ sáng (0–15). | Chuẩn công nghiệp cho biển LED ma trận chạy chữ; chỉ tốn 3 chân điều khiển (`DIN, CS, CLK`) để quản lý 256 điểm ảnh, tương thích hoàn hảo với thư viện `MD_Parola`. |
| 3 | **LED xanh lá (ONLINE)** + Điện trở `220Ω` | `wokwi-led` + `wokwi-resistor` | `D2 → R1 → Anode`<br>`Cathode → GND` | Sáng (`HIGH`) khi ESP32 đồng bộ `POST /api/esp/sync` nhận mã HTTP `200`; tắt (`LOW`) khi rớt Wi-Fi hoặc lỗi kết nối Server. Điện trở `220Ω` hạn dòng bảo vệ LED. | Giúp quan sát trực tiếp tình trạng kết nối tới Server của biển quảng cáo ngay tại hiện trường mà không cần mở Serial Monitor. |
| 4 | **LED đỏ (ALERT)** + Điện trở `220Ω` | `wokwi-led` + `wokwi-resistor` | `D4 → R2 → Anode`<br>`Cathode → GND` | Sáng (`HIGH`) khi biển LED đang ở trạng thái tắt nguồn (`power = false`), tắt (`LOW`) khi biển đang trình chiếu bình thường. | Cảnh báo trực quan trạng thái tạm ngừng hiển thị của bảng quảng cáo. |
| 5 | **Nút nhấn ON/OFF tại chỗ** | `wokwi-pushbutton` | `D15` (`INPUT_PULLUP`) & `GND` | Bình thường chân `D15` ở mức `HIGH`; khi nhấn nút sẽ kéo xuống `LOW` (chống dội phím `250 ms`) để đảo trạng thái bật/tắt bảng LED. | Cho phép nhân viên bảo trì tắt/bật biển LED trực tiếp tại chỗ và kích hoạt `needQuickSync` đồng bộ ngược lên Web ngay lập tức. |

---

## 3. Các chức năng đã xây dựng trong hệ thống

### 3.1. Chức năng phía thiết bị (Wokwi ESP32)
* Kết nối Wi-Fi và đồng bộ định kỳ mỗi `1.5 giây` với Server qua `HTTPS POST /api/esp/sync` (kèm xác thực header `X-Device-Key` và tái sử dụng phiên TLS `http.setReuse(true)`).
* Kiến trúc **Dual-core FreeRTOS** tách biệt tác vụ mạng (Core 0) và tác vụ quét LED (Core 1) bảo vệ dữ liệu bằng Mutex (`stateMux`), giúp chữ chạy mượt mà ngay cả khi đang chờ phản hồi mạng.
* Lưu giữ toàn bộ cấu hình (`power`, `text`, `brightness`, `speed`, `effect`) vào bộ nhớ không bay hơi **NVS (`Preferences` namespace `"ledads_http"`)** để tự khôi phục khi khởi động lại.
* Hỗ trợ **4 chế độ hiển thị đồng bộ** với Web: *Chạy sang trái*, *Chạy sang phải*, *Đứng yên* và *Nhấp nháy* (dùng thanh ghi `SHUTDOWN` của MAX7219).
* Điều khiển bật/tắt tại chỗ bằng nút cứng và gửi đồng bộ nhanh (`needQuickSync`) lên Server.

### 3.2. Chức năng phía Server & Giao diện Web (PC & Điện thoại)
* **Đăng nhập & Xác thực:** Mã hóa mật khẩu bằng thuật toán `scrypt` (kèm salt ngẫu nhiên) và cấp phát Token xác thực ký bằng `HMAC-SHA256` có thời hạn 24 giờ.
* **Quản lý người dùng (Dành cho Admin):** Tạo mới, chỉnh sửa, đổi mật khẩu, xóa tài khoản, **gạt công tắc khóa/mở quyền đăng nhập** và **phân quyền sở hữu** từng biển LED (`LED01`, `LED02`...) cho từng người dùng.
* **Quản lý & Điều khiển biển LED:**
  * Người dùng thường (`User`) chỉ nhìn thấy và điều khiển được các biển LED được gán cho mình.
  * Quản trị viên (`Admin`) quản lý toàn bộ biển LED, thêm/sửa/xóa thiết bị và có chức năng **Phát đồng loạt tất cả (`Broadcast`)** tới mọi biển LED cùng lúc.
  * Server tự động nhận diện và đăng ký biển LED mới nếu nhận được `POST /api/esp/sync` từ một `DEVICE_ID` chưa có trong `data.json`.
  * Tự động chuẩn hóa tiếng Việt có dấu sang bảng mã ASCII in hoa không dấu (`toAsciiLedText()`) trước khi xếp vào hàng đợi lệnh.
  * **Mô phỏng bảng LED 32×8 thời gian thực trên Web:** Dùng chung bộ phông điểm ảnh và tốc độ (`ms/cột`) với Wokwi; tự động tắt đèn và dừng chạy chữ trên Web khi thiết bị báo **Ngoại tuyến**.
* **Kho mẫu nội dung quảng cáo:** Lưu sẵn các câu khẩu hiệu mẫu kèm tốc độ, độ sáng và hiệu ứng để phát nhanh lên biển LED chỉ với 1 cú bấm.
* **Nhật ký hoạt động (Audit Log):** Ghi lại toàn bộ lịch sử đăng nhập, điều khiển thiết bị và thay đổi phân quyền theo thời gian thực.

---

## 4. Giải thích chi tiết mã nguồn

### 4.1. Mã nguồn Firmware trên Wokwi ([wowki/LED_1/sketch.ino](wowki/LED_1/sketch.ino) & [wowki/LED_2/sketch.ino](wowki/LED_2/sketch.ino))
* **Khởi tạo & phân chia tác vụ 2 nhân (`setup()`):**
  * Cấu hình `D2`, `D4` là `OUTPUT`, `D15` là `INPUT_PULLUP`; tạo Mutex `stateMux = xSemaphoreCreateMutex()`.
  * Khởi tạo `MD_Parola`, gọi `loadState(sharedSt)` khôi phục cấu hình từ NVS, kết nối Wi-Fi `Wokwi-GUEST` trên kênh cố định `6` và áp dụng trạng thái ban đầu lên ma trận LED.
  * Khởi chạy tác vụ `httpSyncTask` trên **Core 0** với stack `10240` byte (`xTaskCreatePinnedToCore(httpSyncTask, "HttpSync", 10240, NULL, 1, NULL, 0)`).
* **Tác vụ HTTP Polling trên Core 0 (`httpSyncTask()`):**
  * Sử dụng `WiFiClientSecure` (`client.setInsecure()`) và `HTTPClient` (`http.setReuse(true)`, `http.setTimeout(4000)`).
  * Chạy mỗi `SYNC_INTERVAL_MS = 1500 ms` hoặc ngay lập tức khi `needQuickSync == true`.
  * Khóa Mutex `stateMux` để sao chép nhanh `sharedSt` và `lastAckSeq`, đóng gói JSON gửi `POST` tới `SERVER_SYNC_URL` kèm header `X-Device-Key: ledads-duy-2026`.
  * Nếu nhận HTTP `200` và response có `cmd` khác `null`: cập nhật `sharedSt`, ghi nhận `lastAckSeq = cmdSeq`, bật cờ `needApplyFromNet = true` (cho Core 1) và `needQuickSync = true` (để gửi ACK ngược lại Server ngay).
* **Tác vụ hiển thị & nút cứng trên Core 1 (`loop()`, `applyRenderState()`, `pollButton()`):**
  * Khi `needApplyFromNet == true`: lấy `sharedSt` qua Mutex sang `renderSt`, gọi `applyRenderState()` cập nhật độ sáng/hiệu ứng trên `MAX7219` và `saveState(renderSt)` xuống NVS; nếu có cờ `needReboot` thì gọi `ESP.restart()`.
  * `pollButton()`: Kiểm tra sườn xuống (`HIGH → LOW`, chống dội `250 ms`) tại `D15`, đảo `power`, bật `needQuickSync = true`, cập nhật LED ngay và lưu NVS.
  * Quét khung hình liên tục: `P.displayAnimate()` cho `scroll_left` / `scroll_right` / `static`; với `blink`, đóng/mở `MD_MAX72XX::SHUTDOWN` theo chu kỳ `renderSt.speed * 8` ms.

### 4.2. Mã nguồn Cơ sở dữ liệu ([database.js](database.js))
* **Bảo mật mật khẩu (`hashPassword()`, `verifyPassword()`):** Sử dụng module `crypto` tích hợp sẵn của Node.js với hàm băm `scryptSync` (salt 16 byte) và so sánh an toàn thời gian hằng (`timingSafeEqual`) để chống tấn công dò mật khẩu.
* **Lưu trữ bền vững (`loadDB()`, `saveDB()`):** Lưu toàn bộ 4 bảng dữ liệu (`users`, `devices`, `templates`, `logs`) vào tệp [data.json](data.json). Khi ghi file, sử dụng cơ chế ghi file tạm (`data.json.tmp`) rồi đổi tên (`fs.renameSync`) để tránh hỏng dữ liệu nếu server bị tắt đột ngột.
* **Khởi tạo dữ liệu mẫu (`createInitialData()`):** Tự động tạo sẵn tài khoản `admin`, `user1`, `user2`, 2 biển LED (`LED01` gán cho `user1`, `LED02` gán cho `user2`) và 4 mẫu quảng cáo sẵn dùng.

### 4.3. Mã nguồn Máy chủ Backend ([server.js](server.js))
* **Xác thực & Phân quyền (`requireAuth`, `requireAdmin`):** Kiểm tra `Authorization: Bearer <token>` trên mọi request HTTP và trong bước bắt tay (`io.use`) của Socket.IO. Kiểm tra `user.active` để chặn ngay lập tức các tài khoản vừa bị Admin khóa.
* **Endpoint HTTP Polling cho ESP32 (`POST /api/esp/sync`):**
  * Kiểm tra header `x-device-key === DEVICE_KEY` (`401` nếu sai) và mã thiết bị `id` (`400` nếu thiếu).
  * Tự động tạo mới thiết bị trong `db.devices` nếu chưa tồn tại (`ownerId: 'u-admin'`).
  * Cập nhật `online = true`, `lastSeen = Date.now()`, `ip`, `rssi`, `uptime`.
  * Kiểm tra `ackSeq` với `waitingAckMap[devId]` (timeout `6000 ms`) để chỉ ghi đè trạng thái từ ESP32 khi không có lệnh mới đang chờ xác nhận, tránh giật công tắc trên Web.
  * Chỉ gọi `saveDB()` và `broadcastDeviceUpdate(device)` (phát tới phòng `role:admin` và `user:<ownerId>`) khi có thay đổi thực sự (`changed == true`).
  * Lấy lệnh chờ từ `pendingCmds[devId]` (nếu có), xóa khỏi hàng đợi và trả về trong HTTP response `{ ok: true, cmdSeq, cmd }`.
* **Heartbeat Watchdog:** `setInterval` mỗi `2000 ms` kiểm tra `db.devices`; nếu thiết bị quá `7500 ms` không gọi `/api/esp/sync` sẽ đánh dấu `online = false`, lưu DB và phát `device_update` xuống Web để tắt mô phỏng bảng LED.
* **REST API nghiệp vụ:**
  * `POST /api/auth/login` & `GET /api/bootstrap`: Đăng nhập và tải dữ liệu khởi tạo theo đúng quyền của người dùng.
  * `POST /api/devices/:id/cmd` & `POST /api/devices/broadcast/cmd`: Kiểm tra quyền sở hữu, chuẩn hóa chuỗi ASCII (`toAsciiLedText()`), lưu DB, đẩy lệnh vào hàng đợi `enqueueCommand()`, phát Socket.IO và ghi nhật ký.
  * Nhóm API CRUD cho `/api/devices`, `/api/templates`, `/api/users` và `/api/logs`.

---

## 5. Giao thức trao đổi JSON qua HTTP Polling (`POST /api/esp/sync`)

* **Header bắt buộc:** `Content-Type: application/json`, `X-Device-Key: <DEVICE_KEY>`.

### 5.1. Dữ liệu ESP32 gửi lên Server (HTTP Request Body – mỗi `1.5s` hoặc khi `needQuickSync`)
```json
{
  "id": "LED01",
  "name": "Bien LED Cong truong KMA",
  "power": true,
  "text": "CHAO MUNG DEN HVKTMM * LIEN HE 0900 000 000 *",
  "brightness": 10,
  "speed": 45,
  "effect": "scroll_left",
  "ip": "10.10.0.2",
  "rssi": -84,
  "uptime": 128,
  "ackSeq": 3
}
```

### 5.2. Phản hồi Server trả về cho ESP32 (HTTP Response Body)
* **Khi không có lệnh mới:**
  ```json
  {
    "ok": true,
    "cmdSeq": 0,
    "cmd": null
  }
  ```
* **Khi có lệnh đang chờ trong `pendingCmds[devId]` (ví dụ cập nhật nội dung, hiệu ứng hoặc khởi động lại):**
  ```json
  {
    "ok": true,
    "cmdSeq": 4,
    "cmd": {
      "text": "CHAO MUNG TAN SINH VIEN HVKTMM *",
      "effect": "scroll_left",
      "brightness": 12,
      "speed": 40,
      "power": true
    }
  }
  ```
  *(Hoặc lệnh tắt nguồn nhanh `{"power": false}` / khởi động lại `{"reboot": true}`).*

---

## 6. Mô tả chi tiết luồng xử lý khi người dùng thao tác

### 6.1. Luồng 1: Người dùng thao tác trực tiếp trên mạch Wokwi → Đồng bộ lên Server & Web
*Kịch bản: Nhân viên bấm nút cứng `ON/OFF` (chân `D15`) trên mạch `LED01` để tắt bảng quảng cáo.*

1. **Tầng thiết bị (Core 1 – `sketch.ino`):**
   * `pollButton()` phát hiện chân `D15` chuyển `HIGH → LOW` (chống dội `250 ms`), khóa `stateMux`, đảo `sharedSt.power = false`, sao chép sang `renderSt` và đặt `needQuickSync = true`.
   * Gọi `applyRenderState()`: xóa màn hình LED Matrix `MAX7219`, tạm dừng quét (`P.displaySuspend(true)`) và bật sáng đèn đỏ `ALERT` (`D4 = HIGH`).
   * Gọi `saveState(renderSt)` để lưu `power = false` vào NVS.
2. **Tầng truyền tải (Core 0 – `httpSyncTask`):**
   * Phát hiện `needQuickSync == true`, lập tức gửi `HTTPS POST /api/esp/sync` chứa `"power": false` lên Server mà không phải đợi hết `1.5 giây`.
3. **Tầng máy chủ (`server.js` & `database.js`):**
   * Route `/api/esp/sync` cập nhật `device.power = false`, `device.online = true`, `device.lastSeen = Date.now()`, lưu xuống [data.json](data.json).
   * Gọi `broadcastDeviceUpdate(device)` phát sự kiện Socket.IO `device_update` tới đúng 2 phòng: `role:admin` và `user:u-user1` (chủ sở hữu `LED01`).
4. **Tầng ứng dụng (Web trên PC & Điện thoại):**
   * Trình duyệt nhận sự kiện `socket.on('device_update')`, cập nhật danh sách thiết bị và render lại giao diện: công tắc 3D của `LED01` trượt sang **ĐÃ TẮT**, bảng LED mô phỏng trên Web tắt sáng.

### 6.2. Luồng 2: Người dùng cập nhật nội dung từ Web/Điện thoại → Thực thi trên Wokwi
*Kịch bản: Tài khoản `user1` đăng nhập trên điện thoại, nhập nội dung `"Khuyến mãi 50%"`, chọn hiệu ứng `Chạy sang phải`, tốc độ `45 ms` và bấm "Phát lên Wokwi & Web".*

1. **Trình duyệt gửi yêu cầu:** Gửi `POST /api/devices/LED01/cmd` kèm `Authorization: Bearer <token>` và body JSON chứa các thông số mới.
2. **Server kiểm tra bảo mật, chuẩn hóa & xếp hàng đợi:**
   * `requireAuth` xác thực chữ ký Token và kiểm tra tài khoản `user1` chưa bị khóa.
   * Kiểm tra `device.ownerId === req.user.id` (nếu `user1` cố gửi sang `LED02`, Server trả lỗi `403 Forbidden`).
   * `toAsciiLedText()` chuyển `"Khuyến mãi 50%"` thành `"KHUYEN MAI 50%"`, lưu [data.json](data.json), ghi log và gọi `enqueueCommand('LED01', cmd)` đẩy lệnh vào `pendingCmds['LED01']` kèm khóa chờ ACK `6 giây`.
   * Phát ngay `device_update` qua Socket.IO để các màn hình Web khác đồng bộ trước.
3. **ESP32 nhận lệnh trong lần Polling kế tiếp (Core 0, ≤ `1.5 giây`):**
   * `httpSyncTask` gửi `POST /api/esp/sync` và nhận response HTTP `200` chứa `cmdSeq` cùng `cmd`.
   * Cập nhật `sharedSt`, đặt `lastAckSeq = cmdSeq`, bật `needApplyFromNet = true` và `needQuickSync = true` (gửi xác nhận ACK ngược lên Server ngay).
4. **ESP32 thực thi hiển thị (Core 1):**
   * `loop()` nhận `needApplyFromNet`, sao chép sang `renderSt`, gọi `applyRenderState()` chạy chữ `"KHUYEN MAI 50%"` sang phải trên 4 module `MAX7219` và lưu xuống NVS.
