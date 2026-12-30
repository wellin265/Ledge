# WIFI — ESP32-S31 WiFi STA 扫描/连接测试

## 硬件连接

使用 ESP32-S31 内置 WiFi 与板载天线，无外部控制引脚。与经典蓝牙共享射频，由 ESP-IDF coexistence 协调。

## 用法示例

```cpp
static WifiManager wifi({CONFIG_TEST_WIFI_SSID, CONFIG_TEST_WIFI_PASSWORD});
ESP_ERROR_CHECK(wifi.init());
ESP_ERROR_CHECK(wifi.startTest());   /* 异步扫描，SSID 非空则随后连接 */
WifiStatus st = wifi.status();
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `ssid` | `""` | 空串表示只扫描不连接；业务层从 menuconfig 传入 |
| `password` | `""` | 开放网络留空；凭据不写进仓库 |
| `max_retries` | `3` | 断开后自动重连次数 |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t init()` | 初始化 netif、默认事件循环、STA 与 WiFi 驱动，幂等 |
| `void deinit()` | 停止 WiFi 并销毁默认 netif |
| `esp_err_t startTest()` | 启动异步扫描；配置了 SSID 时在扫描完成后连接并等待 DHCP |
| `WifiStatus status()` | 返回状态、扫描数、最强/当前 RSSI、重试次数、IP、最近错误 |

## 状态

`Idle`、`Scanning`、`Connecting`、`Connected`、`Failed`。
