#pragma once

#include <cstdint>

#include "esp_err.h"
#include "esp_gap_bt_api.h"
#include "esp_spp_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/**
 * @brief 经典蓝牙 SPP 回环配置
 */
struct BtSppConfig {
    const char *device_name = "S31-PERIPH-TEST";
    bool echo = true;               /* DATA_IND 到达时原样回写 */
    uint8_t max_acl_links = 1;      /* 仅作说明：实际由 sdkconfig 控制 */
};

enum class BtSppState : uint8_t {
    Off = 0,
    Starting,
    Pairable,
    Connected,
    Error,
};

struct BtSppStatus {
    BtSppState state = BtSppState::Off;
    bool connected = false;
    uint32_t handle = 0;
    uint32_t rx_bytes = 0;
    uint32_t tx_bytes = 0;
    uint32_t rx_packets = 0;
    int32_t last_error = 0;
    char peer[18] = {};
};

/**
 * @brief Bluedroid 经典蓝牙（BR/EDR，不启用 BLE）SPP 回环从设备
 */
class BtSpp {
public:
    explicit BtSpp(const BtSppConfig &cfg = {});
    ~BtSpp();
    BtSpp(const BtSpp &) = delete;
    BtSpp &operator=(const BtSpp &) = delete;

    esp_err_t init();
    void deinit();
    BtSppStatus status() const;
    bool initialized() const { return m_inited; }

private:
    static void sppCallback(esp_spp_cb_event_t event, esp_spp_cb_param_t *param);
    static void gapCallback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);
    void onSppEvent(esp_spp_cb_event_t event, esp_spp_cb_param_t *param);
    void onGapEvent(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);

    BtSppConfig m_cfg;
    mutable SemaphoreHandle_t m_mutex = nullptr;
    BtSppStatus m_status;
    bool m_inited = false;
    bool m_spp_inited = false;
    bool m_spp_server_started = false;
    static constexpr const char *TAG = "BT_SPP";
};

/* Bluedroid 回调没有 user_data，业务层在 init 前登记唯一实例。 */
extern BtSpp *g_bt_spp_instance;
