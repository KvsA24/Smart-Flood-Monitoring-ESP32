# SMART FLOOD MONITORING

Hệ thống giám sát mực nước và điều khiển máy bơm sử dụng hai ESP32 và một PC IoT Gateway.

README này hướng dẫn chuẩn bị phần cứng, build/nạp firmware, cấu hình mạng, chạy PC Gateway, kết nối CoreIOT và kiểm tra hệ thống sau khi khởi động.

> **Lưu ý:** Tên thư mục bên dưới là cấu trúc đề xuất thống nhất cho repository. Nếu repository hiện tại đang dùng tên khác, giữ nguyên thư mục của bạn và áp dụng hướng dẫn tại project tương ứng.

---

## 1. Kiến trúc hệ thống

```text
 HY-SRF05 + TFT + Relay/Pump
             |
             v
 +---------------------------+
 | ESP32-S3 SENSOR NODE      |
 | - SensorTask / FreeRTOS   |
 | - Median(5) + EMA         |
 | - TFT / LVGL              |
 | - PumpTask / PumpManager  |
 +---------------------------+
             |
             | ESP-NOW
             | FloodData / Config ACK
             | PumpCommand / PumpStatus
             v
 +---------------------------+       HTTP over LAN       +------------------------+
 | YoloUNO / ESP32-C3        | <------------------------> | PC IoT Gateway          |
 | - SoftAP + STA            |       GET /api/state       | - FastAPI               |
 | - ESP-NOW Gateway         |       POST /api/config     | - HTTPX YoloUnoClient   |
 | - Local WebServer         |                             | - SQLite                |
 | - Pump/Web APIs           |                             | - MQTT Client           |
 +---------------------------+                             +------------------------+
                                                                       |
                                                                       | MQTT
                                                                       v
                                                            +----------------------+
                                                            | CoreIOT              |
                                                            | Device / Telemetry   |
                                                            | Dashboard / RPC      |
                                                            +----------------------+
```

### Vai trò của từng project

| Project | Phần cứng / nền tảng | Trách nhiệm |
|---|---|---|
| `SensorNode/` | ESP32-S3 | Đọc cảm biến, lọc dữ liệu, tính mực nước, cập nhật TFT, điều khiển relay/máy bơm và giao tiếp ESP-NOW. |
| `YoloUNO/` | YoloUNO / ESP32-C3 | Local Gateway: nhận/gửi ESP-NOW, phát SoftAP, kết nối router bằng STA, cung cấp WebServer và REST API. |
| `PC_IoT_Gateway/` | PC Windows/Linux | Polling API YoloUNO, lưu lịch sử SQLite, publish telemetry qua MQTT và nhận RPC cấu hình bồn từ CoreIOT. |

---

## 2. Cấu trúc repository

```text
SmartFloodMonitoring/
|
+-- SensorNode/                 # ESP32-S3 Sensor Node (PlatformIO)
|   +-- platformio.ini
|   +-- include/
|   |   +-- Sensor.h
|   |   +-- ESPNow.h
|   |   +-- PumpManager.h
|   |   +-- PumpTask.h
|   |   +-- Protocol.h
|   |   +-- global.h
|   |   `-- ...
|   +-- src/
|       +-- main.cpp
|       +-- Sensor.cpp
|       +-- ESPNow.cpp
|       +-- PumpManager.cpp
|       +-- PumpTask.cpp
|       +-- Display.cpp / UI.cpp
|       `-- ...
|
+-- YoloUNO/                    # ESP32-C3 WebServer + ESP-NOW Gateway
|   +-- platformio.ini
|   +-- include/                 # Headers theo cấu trúc project thực tế
|   `-- src/
|       +-- main.cpp
|       +-- mainserver.cpp
|       +-- ESPNow.cpp
|       +-- WiFiManager.cpp
|       +-- Protocol.h
|       `-- ...
|
+-- PC_IoT_Gateway/              # Python FastAPI Gateway
|   +-- app.py
|   +-- config.py
|   +-- gateway.py hoặc gateway_service.py
|   +-- yolo_client.py
|   +-- coreiot_client.py
|   +-- storage.py
|   +-- requirements.txt
|   +-- .env.example
|   +-- .env                    # Tạo tại máy chạy, KHÔNG commit
|   `-- data/                   # SQLite database, được tạo khi chạy
|
+-- Docs/                       # Sơ đồ dây, ảnh demo, log kiểm thử, tài liệu
`-- README.md
```

Một số project có thể đặt file header trong `include/` hoặc chung trong `src/`. Không di chuyển file chỉ để giống sơ đồ nếu `platformio.ini` hiện tại đã cấu hình một cấu trúc khác.

---

## 3. Phần cứng và đấu nối

### 3.1. Thành phần chính

- 01 ESP32-S3 làm Sensor Node.
- 01 YoloUNO / ESP32-C3 làm Local Gateway và WebServer.
- 01 cảm biến siêu âm HY-SRF05.
- 01 TFT LCD 2.8 inch, driver ILI9341.
- Relay driver và máy bơm mini (nếu triển khai phần điều khiển bơm).
- Nguồn phù hợp, dây nối và mạch chuyển mức logic khi cần.

### 3.2. Pin map tham khảo của Sensor Node

| Thiết bị | Tín hiệu | GPIO ESP32-S3 |
|---|---|---:|
| HY-SRF05 | TRIG | GPIO17 |
| HY-SRF05 | ECHO | GPIO16 |
| TFT ILI9341 | CS | GPIO10 |
| TFT ILI9341 | DC | GPIO9 |
| TFT ILI9341 | RST | GPIO3 |
| TFT ILI9341 | MOSI | GPIO11 |
| TFT ILI9341 | SCK | GPIO12 |
| TFT ILI9341 | MISO | GPIO13 |
| Relay bơm | IN | GPIO6 |

Pin map phải được đối chiếu với `global.h`, `main.cpp` và dây nối thực tế trước khi cấp nguồn. Cực tính relay trong cấu hình hiện được ghi nhận là `relayActiveLow = false`; không mặc định mọi module relay đều có cùng cực tính.

**An toàn điện:** GPIO ESP32 là mức logic 3.3 V. Không đưa ECHO 5 V trực tiếp vào GPIO. Đo mức logic của đúng revision cảm biến và sử dụng mạch chuyển mức phù hợp nếu cần. Tách nguồn tải máy bơm khỏi nguồn logic theo thiết kế phần cứng; kiểm tra relay/MOSFET, dòng tải, nối mass và bảo vệ trước khi cấp điện cho bơm.

### 3.3. Kết nối và hiệu chuẩn HY-SRF05

- Sử dụng hai tín hiệu `TRIG` (ESP32-S3 output) và `ECHO` (ESP32-S3 input) để đo khoảng cách. Với pin map trong bảng trên, `TRIG` nối GPIO17 và `ECHO` nối GPIO16.
- Cấp nguồn cho module theo đúng nhãn chân và tài liệu của phiên bản HY-SRF05 đang sử dụng; nhiều module HY-SRF05 được cấp nguồn 5 V.
- Nối chung GND giữa cảm biến và ESP32-S3. Nếu mức `ECHO` lên 5 V, phải dùng mạch chia áp hoặc bộ chuyển mức logic phù hợp trước khi đưa vào GPIO 3.3 V. Kiểm tra điện áp thực tế ở chân ECHO; không nối trực tiếp tín hiệu 5 V vào ESP32.
- Một số biến thể module có thêm chân `OUT`; nếu firmware đang đo bằng TRIG/ECHO thì chân này không dùng, trừ khi tài liệu của đúng module yêu cầu cách đấu khác.
- Không áp dụng thông số vùng mù của cảm biến khác cho HY-SRF05. Hãy đo kiểm dải hoạt động tối thiểu/tối đa của chính module, độ ổn định ở các khoảng cách dự kiến và phản xạ từ mặt nước trong bồn thử nghiệm.
- Đảm bảo tên chân trong `global.h`/`Sensor.cpp` tương ứng với dây thực tế: `SENSOR_RX` đang được dùng làm TRIG (GPIO17) và `SENSOR_TX` làm ECHO (GPIO16) nếu vẫn giữ pin map hiện tại.

---

## 4. Chuẩn bị môi trường phát triển

### 4.1. Firmware ESP32

Cài đặt:

- Visual Studio Code.
- PlatformIO IDE extension.
- USB driver phù hợp với board.
- Arduino framework/toolchain được khai báo trong `platformio.ini` của từng project.

Mở riêng từng project `SensorNode/` và `YoloUNO/` trong VS Code. Không dùng nhầm `platformio.ini` của project còn lại.

### 4.2. PC IoT Gateway

Cài Python 3 (khuyến nghị Python 3.10 trở lên) và tạo virtual environment trong thư mục `PC_IoT_Gateway`.

**Windows PowerShell:**

```powershell
cd PC_IoT_Gateway
python -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install --upgrade pip
pip install -r requirements.txt
```

Nếu PowerShell chặn activate script, có thể gọi Python trực tiếp bằng `.\.venv\Scripts\python.exe` hoặc điều chỉnh execution policy theo chính sách máy tính đang sử dụng.

`requirements.txt` của project gồm các gói chính: FastAPI, Uvicorn, HTTPX, python-dotenv và Paho MQTT.

---

## 5. Build và nạp firmware

### 5.1. Kiểm tra PlatformIO environment

Trong từng project, mở `platformio.ini` và kiểm tra:

- `platform` và `board` đúng với board đang sử dụng.
- `framework = arduino` nếu project dùng Arduino framework.
- Các build flags, thư viện LVGL/TFT và cấu hình USB CDC tương ứng với board.
- `monitor_speed` là `115200` nếu firmware đang dùng Serial Monitor 115200 baud.

Nếu project khai báo nhiều `[env:...]`, dùng đúng tên environment sau `-e`. Không tự thay board ID bằng tên gần giống nếu chưa xác nhận board definition.

### 5.2. Sensor Node — ESP32-S3

Mở thư mục `SensorNode/` trong VS Code, kết nối ESP32-S3 với máy tính và chạy:

```powershell
pio project config
pio run
pio run -t upload
pio device monitor -b 115200
```

Nếu có nhiều environment:

```powershell
pio run -e <SENSOR_ENV>
pio run -e <SENSOR_ENV> -t upload
pio device monitor -b 115200
```

Khi khởi động, kiểm tra Serial Monitor để xác nhận:

1. Board khởi tạo thành công.
2. TFT/LVGL được khởi tạo và giao diện hiển thị.
3. SensorTask lấy mẫu, validation và bộ lọc hoạt động.
4. PumpTask/PumpManager được tạo nếu build có phần bơm.
5. ESP-NOW khởi tạo và Sensor Node có thể kết nối/reconnect với SoftAP của YoloUNO.

### 5.3. YoloUNO — ESP32-C3 WebServer

Mở thư mục `YoloUNO/`, kết nối YoloUNO và chạy:

```powershell
pio project config
pio run
pio run -t upload
pio device monitor -b 115200
```

Nếu có nhiều environment:

```powershell
pio run -e <YOLOUNO_ENV>
pio run -e <YOLOUNO_ENV> -t upload
pio device monitor -b 115200
```

Kiểm tra Serial Monitor để xác nhận:

- SoftAP được khởi tạo.
- ESP-NOW đã khởi tạo và peer/channel được cấu hình đúng.
- WebServer bắt đầu lắng nghe request.
- Khi kết nối STA vào router, YoloUNO nhận IP LAN.
- Khi Sensor Node gửi dữ liệu, YoloUNO nhận được FloodData và trạng thái PumpStatus.

### 5.4. Đồng bộ giao thức giữa hai ESP32

Hai firmware phải sử dụng cùng phiên bản định nghĩa packet trong `Protocol.h`. Với bản giao thức có phân biệt `SET_STATE` và `SET_MODE`, cần đồng bộ các file `Protocol.h` tương ứng ở cả `SensorNode/` và `YoloUNO/` trước khi build/flash.

Không trộn header giao thức cũ với firmware mới. Sau khi thay đổi struct/enum/packet, build và nạp lại cả hai board.

---

## 6. Cấu hình mạng YoloUNO

### 6.1. SoftAP và WebServer cục bộ

YoloUNO duy trì SoftAP để Sensor Node và người dùng truy cập mạng nội bộ. SSID được ghi nhận trong cấu hình hiện tại là:

```text
FloodMonitor_Gateway
```

Mật khẩu SoftAP và địa chỉ AP phải xem trong cấu hình firmware hoặc Serial Monitor; không giả định mật khẩu mặc định nếu project đã được thay đổi.

Kết nối điện thoại/máy tính vào SoftAP rồi mở địa chỉ WebServer được in trong Serial Monitor (thường là địa chỉ gateway của SoftAP, ví dụ `192.168.4.1` nếu firmware dùng subnet mặc định).

### 6.2. Kết nối YoloUNO vào router (STA)

Để PC Gateway truy cập YoloUNO qua LAN, YoloUNO cần kết nối router bằng STA:

1. Kết nối điện thoại hoặc máy tính với SoftAP YoloUNO.
2. Mở WebServer cục bộ.
3. Vào phần Wi-Fi, quét mạng và chọn SSID router 2.4 GHz.
4. Nhập mật khẩu và channel theo thông tin mạng được WebServer hiển thị.
5. Chờ trạng thái Wi-Fi chuyển sang connected.
6. Ghi lại STA IP hiển thị trên WebServer hoặc Serial Monitor.

Trong chế độ AP+STA, SoftAP và ESP-NOW dùng chung radio/channel với STA. Khi YoloUNO chuyển sang channel của router, Sensor Node có thể cần reconnect/reassociate. Nếu sử dụng cơ chế AP recovery, SoftAP có thể trở về fallback channel khi STA mất kết nối; kiểm tra log Wi-Fi và trạng thái ESP-NOW sau khi reconnect.

### 6.3. Dùng IP cố định cho PC Gateway

Cấu hình đang dùng trong quá trình tích hợp:

```text
YoloUNO STA IP: 192.168.1.15
PC IP:          192.168.1.5 (ví dụ)
```

Để PC Gateway luôn gọi đúng IP `192.168.1.15`, nên cấu hình DHCP Reservation trên router theo MAC STA của YoloUNO. Chỉ đặt IP trong `.env` là chưa đủ nếu router vẫn cấp DHCP động và có thể đổi IP.

Lấy MAC STA bằng firmware/Serial Monitor hoặc lệnh `WiFi.macAddress()` khi STA interface đang hoạt động. Gán MAC đó với IP `192.168.1.15` trong trang quản trị router. PC và YoloUNO phải ở mạng LAN có thể định tuyến tới nhau.

Kiểm tra API từ PC:

```powershell
Test-NetConnection 192.168.1.15 -Port 80
curl.exe --noproxy "*" -v http://192.168.1.15/api/state
```

Kết quả mong đợi là `TcpTestSucceeded : True` và HTTP `200 OK` với JSON telemetry.

---

## 7. Sử dụng WebServer YoloUNO

WebServer YoloUNO được dùng để giám sát và cấu hình thiết bị trong mạng cục bộ. Các API chính được triển khai/đối chiếu trong firmware gồm:

| Method | Endpoint | Chức năng |
|---|---|---|
| `GET` | `/api/state` | Đọc trạng thái cảm biến và PumpGatewayStatus. |
| `POST` | `/api/config` | Gửi chiều cao bồn tới Gateway để chuyển tiếp đến Sensor Node. |
| `POST` | `/api/pump` | Gửi yêu cầu bật/tắt bơm thủ công. |
| `POST` | `/api/pump/mode` | Chuyển chế độ AUTO/MANUAL. |
| `GET` | `/api/wifi/status` | Đọc trạng thái STA/SoftAP, IP, channel. |
| `POST` | `/api/wifi/scan` | Yêu cầu quét Wi-Fi. |
| `GET` | `/api/wifi/scan-results` | Đọc kết quả quét Wi-Fi. |
| `POST` | `/api/wifi/connect` | Yêu cầu kết nối router. |

API Wi-Fi có thể yêu cầu các trường `ssid`, `password` và `channel`. Dùng Web UI để thao tác thay vì gửi thủ công nếu chưa nắm schema request của firmware hiện tại.

### 7.1. Cấu hình chiều cao bồn

- Nhập chiều cao bồn hợp lệ trên Web UI.
- Gửi cấu hình.
- Theo dõi phản hồi/ACK và xác nhận Sensor Node đã nhận giá trị mới.
- Không chỉ dựa vào việc HTTP trả `200`/`202`; cần xác nhận cấu hình đã được Sensor Node áp dụng.

### 7.2. Điều khiển máy bơm

- `AUTO`: PumpManager tự điều khiển theo ngưỡng đã cấu hình. Mốc đang dùng trong PumpManager là bật ở khoảng 85% và tắt ở khoảng 60%.
- `MANUAL`: người dùng có thể bật/tắt từ Web UI.
- Muốn tiếp tục điều khiển theo ngưỡng sau khi thao tác thủ công, chuyển chế độ về `AUTO`.
- Các interlock an toàn tại Sensor Node vẫn phải được giữ: dữ liệu cảm biến invalid/stale, chống chạy khô, Emergency Stop và runtime lockout.

Không thử bơm khi chưa xác nhận relay, nguồn và mạch công suất. Kiểm thử logic bơm trước bằng tải giả/relay indicator nếu có thể.

---

## 8. Cài đặt và cấu hình PC IoT Gateway

### 8.1. Tạo file `.env`

Trong `PC_IoT_Gateway/`, sao chép file mẫu:

**Windows PowerShell:**

```powershell
Copy-Item .env.example .env
```

Nếu chưa có `.env.example`, tạo `.env` với cấu hình tương tự bên dưới và điền token của thiết bị PC Gateway trên CoreIOT.

```ini
# YoloUNO local HTTP API
YOLOUNO_BASE_URL=http://192.168.1.15
HTTP_TIMEOUT_SECONDS=5

# Polling and telemetry intervals
POLL_INTERVAL_SECONDS=1
TELEMETRY_PUBLISH_INTERVAL_SECONDS=5

# Mock mode: false = use real YoloUNO; true = simulated data
MOCK_MODE=false

# Tank-height validation limits
MIN_TANK_HEIGHT_CM=10.0
MAX_TANK_HEIGHT_CM=500.0
COMMAND_ACK_TIMEOUT_SECONDS=8
COMMAND_ACK_POLL_INTERVAL_SECONDS=0.25

# Local FastAPI server
GATEWAY_HOST=127.0.0.1
GATEWAY_PORT=8000
GATEWAY_NAME=SmartFlood-PC-Gateway
LOCAL_API_KEY=

# SQLite
DATABASE_PATH=data/smart_flood_gateway.db

# CoreIOT MQTT
COREIOT_ENABLED=true
COREIOT_HOST=app.coreiot.io
COREIOT_PORT=1883
COREIOT_TLS=false
COREIOT_DEVICE_TOKEN=PASTE_PC_GATEWAY_DEVICE_ACCESS_TOKEN_HERE
COREIOT_CLIENT_ID=smart-flood-pc-gateway
COREIOT_KEEPALIVE_SECONDS=60

# Logging
LOG_LEVEL=INFO
```

**Quan trọng:**

- `YOLOUNO_BASE_URL` phải trỏ tới STA IP hiện tại của YoloUNO. Ví dụ `192.168.1.15` chỉ đúng nếu DHCP Reservation đã giữ IP này.
- `MOCK_MODE=false` để chạy dữ liệu thật. Giá trị được đọc khi process khởi động; phải restart Gateway sau khi sửa `.env`.
- `COREIOT_DEVICE_TOKEN` phải là Access Token của **device PC Gateway** được tạo trên CoreIOT, không phải token admin và không phải token của thiết bị khác.
- Không commit `.env`, Wi-Fi password, Telegram bot token hoặc CoreIOT access token lên Git.
- `COREIOT_HOST`, port và TLS phải khớp với thông tin MQTT endpoint của instance CoreIOT đang dùng. Các giá trị ở trên là cấu hình mẫu hiện được dùng trong project; thay đổi nếu giảng viên/instance cung cấp endpoint khác.

### 8.2. Cài dependency

```powershell
cd PC_IoT_Gateway
.\.venv\Scripts\Activate.ps1
pip install -r requirements.txt
```

### 8.3. Chạy PC Gateway

Từ thư mục `PC_IoT_Gateway/` và sau khi đã kích hoạt virtual environment:

```powershell
python app.py
```

Nếu project cung cấp `run.bat`, có thể chạy script đó sau khi xác nhận script đang kích hoạt đúng virtual environment và thư mục làm việc. Khi khởi động thành công, log cần hiển thị địa chỉ YoloUNO được cấu hình và trạng thái MQTT.

Mặc định FastAPI lắng nghe tại:

```text
http://127.0.0.1:8000
```

Nếu muốn truy cập API từ thiết bị khác trong LAN, chỉ đổi `GATEWAY_HOST` sang `0.0.0.0` khi cần thiết và cân nhắc firewall/API key; không mở cổng điều khiển ra Internet trực tiếp.

### 8.4. Kiểm tra API PC Gateway

| Method | Endpoint | Chức năng |
|---|---|---|
| `GET` | `/health` | Trạng thái YoloUNO và CoreIOT MQTT. |
| `GET` | `/api/state` | Snapshot hiện tại của Gateway và Sensor. |
| `GET` | `/api/history?limit=100` | Lịch sử telemetry trong SQLite. |
| `GET` | `/api/commands?limit=100` | Nhật ký lệnh cấu hình. |
| `POST` | `/api/commands/tank-height` | Gửi yêu cầu thay đổi chiều cao bồn. |
| `GET` | `/docs` | Tài liệu Swagger UI do FastAPI tạo. |

Kiểm tra nhanh bằng PowerShell:

```powershell
curl.exe http://127.0.0.1:8000/health
curl.exe http://127.0.0.1:8000/api/state
curl.exe "http://127.0.0.1:8000/api/history?limit=10"
```

Khi chạy dữ liệu thật, `/api/state` cần có:

- `gateway.yolouno_reachable = true`.
- `sensor.valid = true` khi mẫu cảm biến hợp lệ.
- `sensor.connected = true` khi dữ liệu cảm biến báo kết nối.
- `sensor.distance_cm`, `sensor.water_level_cm`, `sensor.tank_height_cm` và `sensor.water_level_percent` có giá trị phù hợp.

Giao diện PC phải đọc `/api/state` khi dùng dữ liệu thật, không tiếp tục gọi endpoint mock như `/api/mock/state`.

---

## 9. Kết nối và kiểm tra CoreIOT

### 9.1. Tạo device Gateway

1. Đăng nhập CoreIOT.
2. Tạo một device đại diện cho PC IoT Gateway, ví dụ `SmartFlood-PC-Gateway`.
3. Sao chép Access Token của chính device này.
4. Điền token vào `COREIOT_DEVICE_TOKEN` trong `.env`.
5. Restart PC Gateway.

### 9.2. MQTT telemetry

PC Gateway dùng MQTT client để publish telemetry lên topic:

```text
v1/devices/me/telemetry
```

Topic attributes:

```text
v1/devices/me/attributes
```

RPC request subscription:

```text
v1/devices/me/rpc/request/+
```

Telemetry được gửi theo chu kỳ `TELEMETRY_PUBLISH_INTERVAL_SECONDS` (mặc định 5 giây). Payload MQTT sử dụng timestamp và object `values`, ví dụ:

```json
{
  "ts": 1797800000000,
  "values": {
    "yolouno_connected": true,
    "sensor_connected": true,
    "sensor_valid": true,
    "distance_cm": 9.07,
    "water_level_cm": 5.93,
    "tank_height_cm": 15.0,
    "water_level_percent": 39.52,
    "alarm": "NORMAL"
  }
}
```

Giá trị trong JSON chỉ là ví dụ định dạng, không phải số đo cố định.

### 9.3. Xác nhận dữ liệu trên CoreIOT

1. Mở device `SmartFlood-PC-Gateway`.
2. Kiểm tra Latest Telemetry/Timeseries.
3. Tìm các key như `yolouno_connected`, `sensor_connected`, `sensor_valid`, `distance_cm`, `water_level_cm`, `tank_height_cm`, `water_level_percent`, `alarm`.
4. Thay đổi mực nước hoặc điều kiện cảm biến để xác nhận timestamp và giá trị được cập nhật.

Kiểm tra `/health` trên PC:

```json
{
  "status": "ok",
  "yolouno_reachable": true,
  "coreiot_enabled": true,
  "coreiot_connected": true,
  "coreiot_last_error": null
}
```

Nếu `coreiot_connected=false`, kiểm tra host, port, TLS, token, quyền truy cập Internet và log MQTT. Nếu MQTT connected nhưng Latest Telemetry không đổi, kiểm tra log publish, topic, device đang mở trên CoreIOT và kết quả trả về từ hàm `publish_telemetry()`.

> `publish()` được Paho chấp nhận không đồng nghĩa telemetry đã được xác nhận lưu trên CoreIOT. Cần xác minh bằng Latest Telemetry/Timeseries và log MQTT.

### 9.4. RPC và giới hạn chức năng

PC Gateway hiện xử lý các RPC đọc trạng thái và cấu hình chiều cao bồn theo các handler trong `gateway.py`/`gateway_service.py`, ví dụ `getState`, `getWaterLevel`, `getTankHeight`, `setTankHeight`.

Trong phiên bản `GatewayService` được rà soát, `setStatePUMP` và `getStatePUMP` vẫn trả về thông báo chưa triển khai. Vì vậy, không xem điều khiển bơm từ CoreIOT là chức năng hoạt động end-to-end nếu chưa bổ sung handler, endpoint YoloUNO và kiểm thử ACK tương ứng. Điều khiển bơm cục bộ thực hiện qua WebServer YoloUNO.

Luồng `setTankHeight` cần firmware YoloUNO hỗ trợ đúng response sequence và endpoint command-status mà `YoloUnoClient` đang gọi. Nếu API firmware và client không cùng schema, cần đồng bộ trước khi đánh giá RPC cấu hình bồn là hoàn tất.

---

## 10. Trình tự khởi động hệ thống

Khuyến nghị khởi động theo thứ tự sau:

1. **Kiểm tra nguồn và phần cứng:** bảo đảm Sensor Node, YoloUNO, TFT, cảm biến và relay được đấu đúng; chưa cấp tải bơm nếu chưa kiểm tra an toàn.
2. **Khởi động YoloUNO:** chờ SoftAP/WebServer khởi tạo và xác nhận ESP-NOW sẵn sàng.
3. **Kết nối YoloUNO vào router:** dùng WebServer chọn Wi-Fi STA; ghi lại IP LAN, ví dụ `192.168.1.15`.
4. **Kiểm tra API YoloUNO từ PC:** `curl.exe http://192.168.1.15/api/state` phải trả `HTTP 200 OK`.
5. **Khởi động Sensor Node:** kiểm tra TFT, cảm biến, PumpTask và ESP-NOW; xác nhận YoloUNO nhận được dữ liệu.
6. **Khởi động PC Gateway:** xác nhận log polling `GET http://192.168.1.15/api/state` trả `HTTP 200 OK`.
7. **Kiểm tra PC API:** mở `/health` và `/api/state` trên `127.0.0.1:8000`.
8. **Kiểm tra CoreIOT:** `coreiot_connected` phải là `true`; mở device PC Gateway và kiểm tra Latest Telemetry.
9. **Kiểm tra điều khiển:** thử cấu hình chiều cao bồn, AUTO/MANUAL, ON/OFF và interlock an toàn theo điều kiện kiểm thử có kiểm soát.

---

## 11. Quy trình kiểm thử nhanh

| STT | Nội dung | Kết quả mong đợi |
|---:|---|---|
| 1 | Sensor Node khởi động | TFT hiển thị, SensorTask/PumpTask hoạt động. |
| 2 | YoloUNO khởi động | SoftAP và WebServer truy cập được. |
| 3 | ESP-NOW Sensor Node → YoloUNO | YoloUNO nhận dữ liệu và sequence tăng. |
| 4 | HTTP YoloUNO `/api/state` | PC nhận HTTP 200 và JSON mới. |
| 5 | PC Gateway polling | `yolouno_reachable=true`, telemetry được lưu SQLite. |
| 6 | MQTT CoreIOT | `coreiot_connected=true` và Latest Telemetry được cập nhật. |
| 7 | Cấu hình chiều cao bồn | Sensor Node áp dụng chiều cao mới và có ACK phù hợp. |
| 8 | Chuyển AUTO/MANUAL | Mode hiển thị đúng trên WebServer. |
| 9 | Manual ON/OFF | Relay phản hồi đúng, không vô tình chuyển mode ngoài ý muốn. |
| 10 | Sensor invalid/stale hoặc E-stop | Bơm bị khóa/tắt theo safety policy. |

Ghi log, ảnh chụp Serial Monitor, Web UI, PC Gateway và CoreIOT cho từng phép thử. Không ghi PASS nếu mới chỉ build được code mà chưa kiểm thử trên phần cứng.

---

## 12. Khắc phục sự cố

### 12.1. YoloUNO không truy cập được từ PC

Kiểm tra:

```powershell
ipconfig
Test-NetConnection 192.168.1.15 -Port 80
curl.exe --noproxy "*" -v http://192.168.1.15/api/state
```

- YoloUNO phải kết nối router bằng STA.
- PC và YoloUNO phải cùng LAN hoặc có route giữa hai subnet.
- Kiểm tra IP hiện tại trên Web UI/Serial Monitor.
- Nếu muốn dùng IP cố định `192.168.1.15`, thiết lập DHCP Reservation theo MAC STA trên router.

### 12.2. Python báo `ConnectTimeout`

- Chạy `python -c "from config import settings; print(settings.yolouno_base_url, settings.mock_mode)"` trong đúng virtual environment.
- Xác nhận URL là `http://192.168.1.15` và `mock_mode` là `False`.
- Thử HTTPX trực tiếp với `trust_env=False` để loại trừ proxy môi trường.
- Kiểm tra `yolo_client.py` đang được import từ đúng thư mục bằng `python -c "import yolo_client; print(yolo_client.__file__)"`.
- Dừng hẳn process cũ và khởi động lại sau khi sửa `.env` hoặc source code.

### 12.3. Giao diện vẫn gọi `/api/mock/state`

Tìm toàn project bằng `Ctrl + Shift + F` với từ khóa:

```text
/api/mock/state
```

Khi chạy dữ liệu thật, frontend phải dùng endpoint PC Gateway thật:

```javascript
fetch("/api/state", { cache: "no-store" })
```

Đảm bảo frontend xử lý schema thật có nhánh `gateway` và `sensor`; không giả định schema mock giống schema thật.

### 12.4. PC Gateway có dữ liệu nhưng CoreIOT không cập nhật

- Mở `http://127.0.0.1:8000/health` và kiểm tra `coreiot_connected`.
- Kiểm tra `COREIOT_ENABLED=true` và token đúng device PC Gateway.
- Kiểm tra MQTT host/port/TLS khớp instance CoreIOT.
- Kiểm tra log `Connected to CoreIOT` và lỗi publish.
- Kiểm tra topic `v1/devices/me/telemetry` và đúng device trên giao diện CoreIOT.
- Kiểm tra hàm `publish_telemetry()` có trả `True`; sau đó xác minh thời gian Latest Telemetry thay đổi.

### 12.5. Không nhận ESP-NOW sau khi YoloUNO kết nối router

Trong AP+STA, channel của SoftAP/ESP-NOW có thể đồng bộ theo router. Kiểm tra channel ở YoloUNO và Sensor Node, peer interface/channel và log reconnect. Nếu router đổi channel, Sensor Node cần reconnect theo SoftAP hiện tại.

### 12.6. Bơm không tự chạy sau khi thao tác thủ công

Thao tác ON/OFF thủ công đặt hệ thống ở MANUAL. Muốn trở lại điều khiển theo ngưỡng, phải chọn AUTO. Kiểm tra PumpStatus phản ánh `mode=AUTO`, sensor valid/fresh và không có Emergency Stop/runtime lockout.

---

## 13. An toàn và bảo mật

- Không cấp điện cho máy bơm nếu chưa kiểm tra nguồn, relay/MOSFET, dòng tải, cách điện và dây nối.
- Không nối tín hiệu ECHO 5 V trực tiếp vào GPIO 3.3 V.
- Không vô hiệu hóa các điều kiện an toàn của PumpManager để làm demo.
- Không xem lệnh được gửi là lệnh đã thực thi; cần kiểm tra ACK/PumpStatus hoặc trạng thái thiết bị.
- Chỉ dùng HTTP WebServer trong mạng LAN thử nghiệm; không port-forward endpoint điều khiển relay trực tiếp ra Internet.
- Bảo vệ `COREIOT_DEVICE_TOKEN`, Wi-Fi password và các secret khác trong `.env`; không commit file này.
- Đặt `GATEWAY_HOST=127.0.0.1` khi chỉ truy cập PC Gateway từ chính máy tính. Chỉ bind `0.0.0.0` trong LAN khi hiểu rõ firewall và bảo mật API.

---

## 14. Thông tin cấu hình cần ghi nhận khi bàn giao

Điền các thông tin thực tế của mô hình trước khi chia sẻ repository:

| Thông tin | Giá trị thực tế |
|---|---|
| Sensor Node board / PlatformIO env | `<điền theo platformio.ini>` |
| YoloUNO board / PlatformIO env | `<điền theo platformio.ini>` |
| SoftAP SSID | `FloodMonitor_Gateway` (xác nhận lại firmware) |
| SoftAP password | `<không ghi mật khẩu công khai nếu không cần>` |
| SoftAP IP | `<đọc từ Web UI/Serial Monitor>` |
| YoloUNO STA IP | `192.168.1.15` nếu đã reserve trên router |
| Router SSID / channel | `<điền mạng dùng khi demo>` |
| Sensor Node MAC | `<đọc từ Serial Monitor>` |
| YoloUNO MAC | `<đọc từ Serial Monitor>` |
| CoreIOT device name | `SmartFlood-PC-Gateway` hoặc tên đã tạo thực tế |
| CoreIOT MQTT host/port/TLS | `<xác nhận theo instance>` |

---

## 15. Giấy phép và ghi chú

Đây là tài liệu vận hành cho project học tập Smart Flood Monitoring. Các giá trị GPIO, IP, ngưỡng và chu kỳ là cấu hình của prototype ở thời điểm biên soạn; luôn đối chiếu mã nguồn và phần cứng thực tế trước khi vận hành.
