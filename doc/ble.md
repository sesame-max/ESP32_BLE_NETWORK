# BLE 配网与 WiFi 管理

## 概述

SmartExhaust 使用 **NimBLE** (ESP-IDF 内置 BLE 协议栈) 实现 BLE GATT 服务器，手机/电脑可通过 BLE 配置 WiFi 并读取网络状态。同时具备**周期扫描自动重连**机制，在网络恢复时自动连接。

## 系统初始化流程

```
main()
  ├─ app_wifi_start()       ← NVS → WiFi 初始化 → 注册事件 → esp_wifi_start()
  ├─ app_ble_init()         ← 注册 BLE 事件处理器 + NimBLE 初始化 + 启动 host task
  ├─ app_housekeeping_start()  ← LED/按键/传感器 统一管理任务
  ├─ app_web_start_delayed()   ← WiFi 就绪后启动 Web 服务器（后台）
  └─ app_bambu_mqtt_auto_connect()  ← MQTT 自动连接（后台）
```

**事件处理器注册说明**（两个模块各自注册同名事件，按注册顺序执行）:

| 事件 | 注册方(顺序) | 职责 |
|------|-------------|------|
| `WIFI_EVENT_SCAN_DONE` | app_wifi (先) | 消费原始结果 → 去重 → 存入共享缓冲区 |
| `WIFI_EVENT_SCAN_DONE` | app_ble (后) | 从共享缓冲区读取结果 → Notify 客户端 |
| `IP_EVENT_STA_GOT_IP` | app_wifi (先) | 停止扫描/停止闪烁 → 设 WIFI_CONNECTED_BIT |
| `IP_EVENT_STA_GOT_IP` | app_ble (后) | 更新状态字符串 → 停止 BLE 广播 |
| `WIFI_EVENT_STA_DISCONNECTED` | app_wifi (先) | 重试逻辑/设 DISCONNECTED_BIT |
| `WIFI_EVENT_STA_DISCONNECTED` | app_ble (后) | 更新 DISCONNECTED 状态字符串 |

## 整体 WiFi 状态机

```
                    ┌──────────────────────────────────────┐
                    │          上电 / 重启                  │
                    │  app_wifi_start() + app_ble_init()    │
                    └──────────────────┬───────────────────┘
                                       │
                                       ▼
                    ┌──────────────────────────────────────┐
                    │      WIFI_EVENT_STA_START             │
                    │      has_stored_wifi_config()?         │
                    └──────────┬───────────────┬───────────┘
                          是   │               │  否
                    ┌─────────▼───────┐  ┌────▼────────────┐
                    │  start_wifi_scan()│  │ BLE on_sync() →  │
                    │  (扫描所有信道)    │  │ 无保存配置 →      │
                    └────────┬────────┘  │ 立即 start_adv()  │
                             │           │ LED 100ms 快闪     │
               ┌─────────────┼─────────┐ └──────────────────┘
               ▼             ▼         ▼
       ┌───────────┐ ┌───────────┐ ┌──────────┐
       │ 找到存储的 │ │ 找到其他AP │ │ 未找到AP │
       │ SSID      │ │ 非 SSID   │ │          │
       └─────┬─────┘ └─────┬─────┘ └─────┬────┘
             │             │              │
             │             ▼              ▼
             │    ┌──────────────────────────┐
             │    │ 重试扫描 < 3 次 → 重新扫描│
             │    │ 重试 ≥ 3 次 →             │
             │    │ 周期扫描 + BLE 广播        │
             │    │ LED 1000ms 慢闪           │
             │    │ 每 15 秒扫描一次           │
             │    └────────┬─────────────────┘
             │             │
             ▼             ▼
    ┌────────────────┐    │ 找到存储的 SSID 后
    │ 连接 WiFi      │←───┤ → 停定时器 → 停 BLE
    │ (选择最强 BSSID)│    │ → LED 300ms 闪烁
    └───────┬────────┘    │ → esp_wifi_connect()
            │             │
            ▼             │
    ┌──────────────────────────────┐
    │     IP_EVENT_STA_GOT_IP      │
    │     LED 常亮                  │
    │     WIFI_CONNECTED_BIT 置位   │
    │     BLE 停止广播              │
    └──────────────┬───────────────┘
                   │
     WIFI_EVENT_STA_DISCONNECTED
                   │
                   ▼
    ┌──────────────────────────────────┐
    │ 重试 < 5 次 → esp_wifi_connect() │
    │ 重试 ≥ 5 次 →                    │
    │   BLE 广播 + 周期扫描            │
    │   LED 1000ms 慢闪                │
    └──────────────────────────────────┘
```

## 配网方式

### BLE 手动配网

通过手机 APP（nRF Connect / LightBlue）连接 BLE，手动写入 SSID 和密码。

```
BLE 写入 SSID (特征值 6E400002)
  → BLE 写入 Password (特征值 6E400003)
  → BLE 写入 Command = 0x01 (特征值 6E400004)
  → esp_wifi_disconnect() + esp_wifi_stop()
  → esp_wifi_set_mode(STA) + esp_wifi_set_config(SSID+PWD)
  → LED 300ms 闪烁 → esp_wifi_start()
  → 自动连接
```

### BLE 扫描配网

触发设备扫描周围 WiFi，按索引选择，无需手动输入 SSID。

```
BLE 写入 Scan Command = 0x01 (特征值 6E400006)
  → 设备扫描 WiFi (约 3-5 秒)
  → Notify/Read Scan Results (去重后列表)
  → BLE 写入 Select SSID = 索引 (特征值 6E400008)
  → BLE 写入 Password (特征值 6E400003)
  → BLE 写入 Command = 0x01 (特征值 6E400004)
  → 连接所选 WiFi
```

### Web UI 配网

设备获取 IP 后（自动连接或 BLE 配网后），通过浏览器访问 Web 界面：

```
打开浏览器 → http://设备IP/
  → 🔍 Search Printers (SSDP 发现)
  → 选择打印机 → 输入访问码
  → MQTT 连接 → 显示打印状态
```

### 自动重连（周期扫描）

当已存储 WiFi 凭证但无法连接时（如路由器重启），设备进入**周期扫描模式**：

1. 扫描重试 3 次均未找到 AP → 进入周期扫描模式
2. 每 **15 秒** 扫描一次周围 WiFi（使用 one-shot 定时器反复重设）
3. 扫描到存储的 SSID → 自动连接到信号最强的 BSSID
4. 同时 **BLE 保持开启**，可用手机 APP 手动配网
5. 连接成功后自动停止扫描、关闭 BLE 省电

## BLE 启停逻辑

```
NimBLE on_sync() 回调
  ├─ WiFi 已连接 → 不广播 ✓
  ├─ 有存储的 WiFi 凭证
  │   └─ 不立即广播，由 WiFi 重试耗尽后决定
  └─ 无存储的 WiFi 凭证 → 立即 start_advertising()（LED 100ms 快闪）

WiFi STA_START → 有存储凭证 → 扫描
  ├─ 扫描找到 SSID → 连接 → 停止 BLE ✓
  ├─ 扫描未找到 SSID → 重试 3 次 → 仍失败 → BLE 广播 + 周期扫描
  └─ 无存储凭证 → BLE on_sync() 已广播

WiFi 已连接 → GOT_IP → BLE 停止广播（省电）
WiFi 断开   → 重试 5 次 → 仍断开 → BLE 广播 + 周期扫描
按键长按 3 秒 → 见下方按键逻辑
周期扫描找到 SSID → 连接 → 停 BLE
```

## BLE 服务定义

### UUID

所有特征值使用自定义 128-bit UUID，基础 UUID：`6E400001-B5A3-F393-E0A9-E50E24DCCA9E`

服务 UUID 在 BLE 扫描响应（Scan Response）中广播。

#### 配网核心特征值

| 特征值 | UUID | 权限 | 最大长度 | 说明 |
|--------|------|------|----------|------|
| 服务声明 | `6E400001-...` | — | — | WiFi Config 主服务 |
| **SSID** | `6E400002-...` | Write | 32 字节 | 写入 WiFi 名称 (UTF-8) |
| **Password** | `6E400003-...` | Write | 64 字节 | 写入 WiFi 密码 (UTF-8) |
| **Command** | `6E400004-...` | Write | 1 字节 | `0x01` = 使用已写入凭证连接 |
| **Status** | `6E400005-...` | Read + Notify | 可变 | 读取/订阅网络状态 |

#### WiFi 扫描特征值

| 特征值 | UUID | 权限 | 最大长度 | 说明 |
|--------|------|------|----------|------|
| **Scan Command** | `6E400006-...` | Write | 1 字节 | `0x01` = 开始扫描 |
| **Scan Results** | `6E400007-...` | Read + Notify | 1024 字节 | 扫描结果列表（去重后） |
| **Select SSID** | `6E400008-...` | Write | 1 字节 | 按索引选择（0-based） |

### 数据格式

**Status：**
```
CONNECTED|<IP>|<RSSI>|<SSID>
DISCONNECTED|0.0.0.0|0
```

示例：`CONNECTED|192.168.0.110|-30|MyWiFi`

**Scan Results：**（已去重，同 SSID 只保留信号最强的）
```
<数量> AP(s) found
<索引>|<SSID>|<RSSI>|<认证方式>
```

示例：
```
4 AP(s) found
0|MyWiFi|-45|WPA2
1|Neighbor|-60|WPA3
```

认证方式：`OPEN`、`WEP`、`WPA`、`WPA2`、`WPA3`、`WPA/WPA2` 等。

## 按键与 LED

| 引脚 | 功能 | 说明 |
|------|------|------|
| GPIO9 | 按键（内部上拉） | 长按 3 秒切换 BLE/WiFi 模式 |
| GPIO12 | LED 指示灯 | 见下表 |

| LED 状态 | 含义 |
|----------|------|
| 100ms 快闪 | BLE 广播中（等待配网） |
| 300ms 闪烁 | WiFi 连接中 |
| 1000ms 慢闪 | WiFi 断开 / 周期扫描模式 |
| 常亮 | WiFi 已连接 |

### 按键长按行为（3 种状态切换）

```
当前状态 → 长按 3 秒后：
  BLE 已连接（有客户端）→ 断开 BLE 连接 → 尝试连接已保存 WiFi
  BLE 广播中（无客户端）→ 停止广播 → 尝试连接已保存 WiFi
  BLE 关闭（WiFi 正常） → 开启 BLE 广播
```

## 串口日志

### WiFi 扫描重试后进入周期扫描 + BLE

```
I (580) app_wifi: Stored Wi-Fi config found, scanning…
W (2990) app_wifi: No networks found, retrying scan (1/3)
W (6140) app_wifi: No networks found, retrying scan (2/3)
W (9290) app_wifi: No networks found, retrying scan (3/3)
W (9290) app_wifi: Scan found no networks after 3 attempts, periodic scan + BLE
I (9290) app_ble: Advertising as 'SmartConfig-0792'
```

### WiFi 自动连接成功

```
I (580) app_wifi: Stored Wi-Fi config found, scanning…
I (2990) app_wifi: Found 'MyWiFi' at RSSI=-45 dBm, connecting to xx:xx:xx:xx:xx:xx
I (3000) app_wifi: Got IP: 192.168.0.110
```

### 初始扫描未找到存储 SSID → 周期扫描 + BLE

```
I (580) app_wifi: Stored Wi-Fi config found, scanning…
W (2990) app_wifi: SSID 'MyWiFi' not in range, periodic scan + BLE
I (2990) app_ble: Advertising as 'SmartConfig-0792'
I (2990) app_ble: Scan done: 4 AP(s) (after dedup)
```

之后每 15 秒扫描一次，出现存储的 SSID 时自动连接：

```
I (17990) app_wifi: Found 'MyWiFi' at RSSI=-42 dBm
I (18000) app_wifi: Got IP: 192.168.0.110
```

### 断线后周期扫描

```
W (8000) app_wifi: Wi-Fi disconnected, retrying (5/5)
W (8050) app_wifi: Max retries reached, periodic scan + BLE
I (8050) app_wifi: Scanning Wi-Fi networks...
```

## 去重逻辑

WiFi 扫描结果在 `app_wifi.c` 和 `app_ble.c` 中各自做了一次去重：

1. **app_wifi** (第一个 SCAN_DONE 处理器)：从 `esp_wifi_scan_get_ap_records()` 获取原始数据，按 SSID 去重（保留最强 RSSI），存入共享缓冲区 `s_scan_aps`
2. **app_ble** (第二个 SCAN_DONE 处理器)：从共享缓冲区 `app_wifi_get_scan_results()` 读取已去重结果，格式化为通知字符串

## 代码结构

| 文件 | 说明 |
|------|------|
| `main/app_wifi.h` | 接口：`app_wifi_start()`、`app_wifi_get_evg()`、`app_wifi_get_scan_results()`、`WIFI_*_BIT` 定义 |
| `main/app_wifi.c` | WiFi 初始化、NVS、周期扫描、自动重连、扫描结果共享缓冲区 |
| `main/app_ble.h` | 接口：`app_ble_init()`、`app_ble_advertise(bool on)` |
| `main/app_ble.c` | BLE GATT 服务器（含 WiFi 扫描、状态监控、按键回调） |
| `main/app_led.h/c` | LED 驱动（GPIO12），支持常亮/闪烁（周期可配） |
| `main/app_key.h/c` | 按键驱动（GPIO9），支持长按 3 秒回调 |
| `main/app_housekeeping.h/c` | 统一管理任务：传感器读值 + LED/按键 tick |
| `main/main.c` | 入口，初始化编排 |

### sdkconfig 关键配置

```
CONFIG_BT_ENABLED=y
CONFIG_BT_NIMBLE_ENABLED=y
CONFIG_BT_NIMBLE_ROLE_PERIPHERAL=y
CONFIG_BT_NIMBLE_GATT_SERVER=y
CONFIG_FREERTOS_HZ=100
```

### 常见问题

**WiFi 连接失败 / 重试耗尽**
- 扫描重试：扫描 3 次都未发现任何 AP 后进入周期扫描
- 连接重试：连接后断开达到 5 次后进入周期扫描
- 周期扫描每 15 秒一次，网络恢复后自动连接，无需人工干预。
- 也可通过 BLE 或 Web UI 重新配置。

**找不到 BLE 设备**
检查设备是否处于 BLE 广播模式（LED 快闪）。如果 LED 常亮，说明 WiFi 已连接，BLE 已自动关闭。长按 3 秒按键可强制开启 BLE。

**长按按键异常**
按键长按行为取决于当前 BLE 状态：
- BLE 已连接 → 断开 BLE 并尝试连接已保存 WiFi
- BLE 广播中 → 停止广播并尝试连接已保存 WiFi
- BLE 关闭 → 开启 BLE 广播

**GPIO 引脚与旧版不同**
SmartExhaust 使用 GPIO9 作为按键，GPIO12 作为 LED。不同于旧版 SmartConfig 示例的 GPIO19。
