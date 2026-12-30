# BT — 经典蓝牙 SPP 回环

## 硬件连接

使用 ESP32-S31 内置双模蓝牙射频与板载天线，无外部控制引脚。仅启用 Bluetooth Classic（BR/EDR），不启用 BLE。与 WiFi 共存。

## 用法示例

```cpp
static BtSpp bt({"S31-PERIPH-TEST", true});
g_bt_spp_instance = &bt;
ESP_ERROR_CHECK(bt.init());
/* 手机搜索 S31-PERIPH-TEST，配对并连接 SPP；发送的字符串会原样回显 */
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `device_name` | `S31-PERIPH-TEST` | 广播/蓝牙设备名 |
| `echo` | `true` | SPP 收到数据即回写 |
| `max_acl_links` | `1` | 说明字段，实际数量由 sdkconfig 控制 |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t init()` | 启动 BR/EDR 控制器、Bluedroid 与 SPP acceptor，幂等 |
| `void deinit()` | 停止 SPP 与 Bluedroid、关闭控制器 |
| `BtSppStatus status()` | 状态、连接句柄、对端地址、RX/TX 字节/包计数、最近错误 |

## 配对与测试

- SSP 数值确认由应用自动回复；旧配对 PIN 固定为 `1234`。
- 使用 Android 的经典蓝牙串口工具连接并发送 `hello`，应收到 `hello`；iOS 不开放通用 SPP 客户端。
- 设备名和 PIN 不是安全凭据，勿用于可信数据链路。
- 全局单实例指针 `g_bt_spp_instance` 由业务层在 `init()` 前设置。
