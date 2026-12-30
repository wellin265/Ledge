#pragma once

#include <cstdint>

#include "esp_err.h"

struct esp_netif_obj;
typedef struct esp_netif_obj esp_netif_t;
typedef void *wifi_manager_mutex_t;

/**
 * @brief WiFi STA 测试配置（凭据由业务层从 menuconfig 传入，不写死）
 */
struct WifiConfig {
    const char *ssid = "";
    const char *password = "";
    uint8_t max_retries = 3;
};

enum class WifiState : uint8_t {
    Idle = 0,
    Scanning,
    Connecting,
    Connected,
    Failed,
};

struct WifiStatus {
    WifiState state = WifiState::Idle;
    uint16_t scan_count = 0;
    int8_t best_rssi = -127;
    int8_t ap_rssi = -127;
    uint8_t retries = 0;
    bool ssid_configured = false;
    esp_err_t last_error = ESP_OK;
    char ip[16] = {};
};

/**
 * @brief WiFi STA 扫描/连接测试管理器
 *
 * init() 创建 netif/事件循环/STA；startTest() 异步扫描，若配置了 SSID 则连接，
 * 事件回调只更新状态，网络操作不阻塞 UI 或 GSP 回调。
 */
class WifiManager {
public:
    explicit WifiManager(const WifiConfig &cfg = {});
    ~WifiManager();
    WifiManager(const WifiManager &) = delete;
    WifiManager &operator=(const WifiManager &) = delete;

    esp_err_t init();
    void deinit();
    esp_err_t startTest();
    WifiStatus status() const;
    bool initialized() const { return m_inited; }

private:
    static void eventHandler(void *arg, const char *event_base, int32_t event_id, void *event_data);
    void onWifiEvent(int32_t event_id, void *event_data);
    void onGotIp(void *event_data);
    esp_err_t connectStationLocked();

    WifiConfig m_cfg;
    esp_netif_t *m_netif = nullptr;
    wifi_manager_mutex_t m_mutex = nullptr;
    WifiStatus m_status;
    bool m_inited = false;
    static constexpr const char *TAG = "WIFI";
};
