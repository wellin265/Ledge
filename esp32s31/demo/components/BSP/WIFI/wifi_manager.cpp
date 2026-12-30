/*
 * WiFi STA 扫描/连接测试驱动
 * 硬件：ESP32-S31 内置 WiFi（2.4GHz），无需外部引脚；与经典蓝牙共用射频，IDF 自动共存。
 * 流程：init 创建默认 STA → startTest 异步扫描 → 有 SSID 时连接 / DHCP → 上报 IP/RSSI。
 * 坑：事件回调运行在默认事件循环任务；共享状态必须用互斥量保护；不把密码打印到日志。
 */
#include "wifi_manager.hpp"

#include <cinttypes>
#include <cstring>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static esp_err_t ensureDefaultEventLoop()
{
    const esp_err_t ret = esp_event_loop_create_default();
    return ret == ESP_ERR_INVALID_STATE ? ESP_OK : ret;
}

WifiManager::WifiManager(const WifiConfig &cfg) : m_cfg(cfg)
{
}

WifiManager::~WifiManager()
{
    deinit();
}

esp_err_t WifiManager::init()
{
    /* 步骤 1: 幂等与参数校验 */
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_cfg.ssid != nullptr && m_cfg.password != nullptr,
                        ESP_ERR_INVALID_ARG, TAG, "WiFi 配置字符串为空指针");
    if (m_mutex == nullptr) {
        m_mutex = xSemaphoreCreateMutex();
        ESP_RETURN_ON_FALSE(m_mutex != nullptr, ESP_ERR_NO_MEM, TAG, "创建 WiFi 状态锁失败");
    }
    m_status = {};
    m_status.ssid_configured = m_cfg.ssid[0] != '\0';

    /* 步骤 2: netif 与默认事件循环 */
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif 初始化失败");
    ESP_RETURN_ON_ERROR(ensureDefaultEventLoop(), TAG, "默认事件循环初始化失败");
    m_netif = esp_netif_create_default_wifi_sta();
    ESP_RETURN_ON_FALSE(m_netif != nullptr, ESP_ERR_NO_MEM, TAG, "创建默认 STA netif 失败");

    /* 步骤 3: WiFi 驱动初始化、STA 模式 */
    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init_cfg), TAG, "esp_wifi_init 失败");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                            &WifiManager::eventHandler, this, nullptr),
                        TAG, "注册 WIFI_EVENT 失败");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                            &WifiManager::eventHandler, this, nullptr),
                        TAG, "注册 IP_EVENT 失败");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "设置 WiFi RAM 存储失败");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "设置 STA 模式失败");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "启动 WiFi 失败");

    m_inited = true;
    ESP_LOGI(TAG, "WiFi STA 就绪, SSID %s", m_status.ssid_configured ? "已配置" : "未配置（仅扫描）");
    return ESP_OK;
}

void WifiManager::deinit()
{
    if (!m_inited) {
        return;
    }
    (void)esp_wifi_disconnect();
    (void)esp_wifi_stop();
    (void)esp_wifi_deinit();
    if (m_netif != nullptr) {
        esp_netif_destroy_default_wifi(m_netif);
        m_netif = nullptr;
    }
    m_inited = false;
}

esp_err_t WifiManager::connectStationLocked()
{
    wifi_config_t wc = {};
    strlcpy(reinterpret_cast<char *>(wc.sta.ssid), m_cfg.ssid, sizeof(wc.sta.ssid));
    strlcpy(reinterpret_cast<char *>(wc.sta.password), m_cfg.password, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.pmf_cfg.required = false;

    esp_err_t ret = esp_wifi_set_config(WIFI_IF_STA, &wc);
    if (ret == ESP_OK) {
        m_status.state = WifiState::Connecting;
        m_status.retries = 0;
        m_status.ip[0] = '\0';
        ret = esp_wifi_connect();
    }
    if (ret != ESP_OK) {
        m_status.state = WifiState::Failed;
        m_status.last_error = ret;
    }
    return ret;
}

esp_err_t WifiManager::startTest()
{
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "WiFi 尚未初始化");
    xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_mutex), portMAX_DELAY);
    m_status.state = WifiState::Scanning;
    m_status.scan_count = 0;
    m_status.best_rssi = -127;
    m_status.ap_rssi = -127;
    m_status.retries = 0;
    m_status.last_error = ESP_OK;
    m_status.ip[0] = '\0';
    const esp_err_t ret = esp_wifi_scan_start(nullptr, false);
    if (ret != ESP_OK) {
        m_status.state = WifiState::Failed;
        m_status.last_error = ret;
    }
    xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_mutex));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "启动 WiFi 扫描失败: %s", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "WiFi 扫描已启动");
    }
    return ret;
}

WifiStatus WifiManager::status() const
{
    WifiStatus copy;
    if (m_mutex != nullptr) {
        xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_mutex), portMAX_DELAY);
    }
    copy = m_status;
    if (m_mutex != nullptr) {
        xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_mutex));
    }
    return copy;
}

void WifiManager::eventHandler(void *arg, const char *event_base, int32_t event_id, void *event_data)
{
    auto *self = static_cast<WifiManager *>(arg);
    if (self == nullptr) {
        return;
    }
    if (event_base == WIFI_EVENT) {
        self->onWifiEvent(event_id, event_data);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        self->onGotIp(event_data);
    }
}

void WifiManager::onWifiEvent(int32_t event_id, void *event_data)
{
    if (event_id == WIFI_EVENT_SCAN_DONE) {
        wifi_ap_record_t *records = static_cast<wifi_ap_record_t *>(
            heap_caps_calloc(20, sizeof(wifi_ap_record_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        uint16_t number = 0;
        uint16_t got = 0;
        (void)esp_wifi_scan_get_ap_num(&number);
        if (records != nullptr) {
            got = 20;
            if (esp_wifi_scan_get_ap_records(&got, records) != ESP_OK) {
                got = 0;
            }
        }
        int8_t best = -127;
        for (uint16_t i = 0; i < got; ++i) {
            if (records[i].rssi > best) {
                best = records[i].rssi;
            }
        }
        if (records != nullptr) {
            heap_caps_free(records);
        }
        xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_mutex), portMAX_DELAY);
        m_status.scan_count = number;
        m_status.best_rssi = best;
        if (!m_status.ssid_configured) {
            m_status.state = WifiState::Idle;
            m_status.last_error = ESP_OK;
        }
        xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_mutex));
        ESP_LOGI(TAG, "扫描完成: %u 个 AP，最强 RSSI=%d dBm", static_cast<unsigned>(number), best);
        if (m_status.ssid_configured) {
            xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_mutex), portMAX_DELAY);
            const esp_err_t ret = connectStationLocked();
            xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_mutex));
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "连接 AP 失败: %s", esp_err_to_name(ret));
            }
        }
    } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
        bool retry = false;
        xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_mutex), portMAX_DELAY);
        if (m_status.state == WifiState::Connecting || m_status.state == WifiState::Connected) {
            if (m_status.retries < m_cfg.max_retries) {
                ++m_status.retries;
                m_status.state = WifiState::Connecting;
                retry = true;
            } else {
                m_status.state = WifiState::Failed;
                m_status.last_error = ESP_FAIL;
            }
            m_status.ip[0] = '\0';
        }
        xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_mutex));
        if (retry) {
            ESP_LOGW(TAG, "STA 断开，重连中");
            (void)esp_wifi_connect();
        }
    } else if (event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "STA 已启动");
    }
}

void WifiManager::onGotIp(void *event_data)
{
    const auto *event = static_cast<const ip_event_got_ip_t *>(event_data);
    wifi_ap_record_t ap = {};
    const int8_t rssi = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) ? ap.rssi : static_cast<int8_t>(-127);
    xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_mutex), portMAX_DELAY);
    esp_ip4addr_ntoa(&event->ip_info.ip, m_status.ip, sizeof(m_status.ip));
    m_status.ap_rssi = rssi;
    m_status.state = WifiState::Connected;
    m_status.last_error = ESP_OK;
    m_status.retries = 0;
    xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_mutex));
    ESP_LOGI(TAG, "已取得 IP: %s, RSSI=%d dBm", m_status.ip, rssi);
}
