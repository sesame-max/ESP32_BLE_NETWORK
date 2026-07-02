# SmartConfig BLE 配网

基于 **ESP32-C3** + **ESP-IDF v5.5** 的蓝牙配网示例工程，使用 NimBLE GATT 服务器实现 BLE 无线配置 WiFi 功能。

## 功能

- **BLE 手动配网** — 连接 BLE 后手动写入 SSID 和密码
- **BLE 扫描配网** — 触发设备扫描周围 WiFi，从列表中选择，无需手动输入 SSID
- **WiFi 自动重连** — 保存凭证后上电自动连接，断线自动重试 5 次
- **BLE 智能启停** — WiFi 未连接时 BLE 自动开启，WiFi 已连接时 BLE 自动关闭
- **按键重置** — 长按 3 秒按键断开 BLE/停止广播/开启 BLE（取决于当前状态）
- **状态指示** — LED 快闪（BLE 配网中）/ 常亮（WiFi 已连接）/ 慢闪（WiFi 未连接）

## 硬件要求

- ESP32-C3 开发板（或其他 ESP32-C 系列）
- USB 数据线（供电 + 串口）
- GPIO12 — LED 指示灯
- GPIO9 — 按键（内部上拉，低电平按下）

## 快速开始

### 环境

安装 [ESP-IDF v5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32c3/get-started/index.html) 并配置环境变量。

### 构建

```bash
idf.py set-target esp32c3
idf.py build
```

### 烧录

```bash
idf.py flash monitor
```

按住 **Ctrl+]** 退出串口监视器。

## BLE 服务

服务 UUID：`6e400001-b5a3-f393-e0a9-e50e24dcca9e`

| 特征值                 | UUID            | 权限          | 说明                       |
| ---------------------- | --------------- | ------------- | -------------------------- |
| **SSID**         | `...0002-...` | Write         | WiFi 名称                  |
| **Password**     | `...0003-...` | Write         | WiFi 密码                  |
| **Command**      | `...0004-...` | Write         | `0x01` = 连接            |
| **Status**       | `...0005-...` | Read + Notify | `CONNECTED\|IP\|RSSI\|SSID` |
| **Scan Command** | `...0006-...` | Write         | `0x01` = 开始扫描        |
| **Scan Results** | `...0007-...` | Read + Notify | 扫描结果列表               |
| **Select SSID**  | `...0008-...` | Write         | 按索引选择 WiFi            |

详见 [doc/ble.md](doc/ble.md)。

## 项目结构

```
smart_config/
├── CMakeLists.txt              # 顶层构建配置
├── sdkconfig                   # ESP-IDF 配置
├── main/
│   ├── CMakeLists.txt
│   ├── idf_component.yml
│   ├── main.c                  # 入口
│   ├── app_wifi.c/h            # WiFi 初始化 + 自动重连
│   ├── app_ble.c/h             # NimBLE GATT 服务器
│   ├── app_led.c/h             # LED 指示灯
│   └── app_key.c/h             # 按键长按检测
├── doc/
│   └── ble.md                  # BLE 配网使用说明
└── README.md
```

## 串口日志

```
I (548) app_wifi: Connecting with stored Wi-Fi config   # 自动重连
I (618) app_ble: Advertising as 'SmartConfig-0792'     # BLE 广播
I (618) app_ble: Status: DISCONNECTED|0.0.0.0|0        # 初始状态
I (321) app_ble: Scan done: 5 AP(s)                    # 扫描完成
I (721) app_ble: Reconfiguring WiFi for MyWiFi          # BLE 配网
I (6748) app_ble: Status: CONNECTED|192.168.0.110|-30|MyWiFi  # 连接成功
```

## 许可

ESP-IDF 项目模板，Apache 2.0 许可。
