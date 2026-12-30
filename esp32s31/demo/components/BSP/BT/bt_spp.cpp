/*
 * 经典蓝牙 SPP 回环测试（Bluedroid，BR/EDR only）
 * 硬件：ESP32-S31 内置双模射频，无外部控制引脚；WiFi 与 BT 由 coexistence 共存。
 * 流程：controller init → enable CLASSIC → Bluedroid init/enable → SSP SPP acceptor
 *       → 可发现/可连接 → 手机连接后 DATA_IND 原样 esp_spp_write 回显。
 * 坑：Bluedroid 会回调到自己的任务，UI 共享状态加互斥量；回调里不打印大块数据。
 */
#include "bt_spp.hpp"

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "esp_bt.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "esp_spp_api.h"

/* IDF 的 BT_CONTROLLER_INIT_CONFIG_DEFAULT / BLUEDROID_INIT_CONFIG_DEFAULT
 * 是 C 聚合初始化宏，C++ 下缺少字段初始化器会触发 -Werror，显式关闭该诊断。 */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

static constexpr char SPP_SERVER_NAME[] = "S31_SPP_ECHO";

BtSpp::BtSpp(const BtSppConfig &cfg) : m_cfg(cfg)
{
}

BtSpp::~BtSpp()
{
    deinit();
}

esp_err_t BtSpp::init()
{
    /* 步骤 1: 幂等与状态锁 */
    if (m_inited) {
        return ESP_OK;
    }
    if (m_mutex == nullptr) {
        m_mutex = xSemaphoreCreateMutex();
        if (m_mutex == nullptr) {
            return ESP_ERR_NO_MEM;
        }
    }
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_status = {};
    m_status.state = BtSppState::Starting;
    xSemaphoreGive(m_mutex);

    /* 步骤 2: 控制器仅启用经典蓝牙，释放未使用的 BLE 内存 */
    esp_err_t ret = esp_bt_controller_mem_release(ESP_BT_MODE_BLE);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "释放 BLE 控制器内存: %s", esp_err_to_name(ret));
    }
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "蓝牙控制器 init 失败: %s", esp_err_to_name(ret));
        goto fail;
    }
    ret = esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "蓝牙控制器 enable 失败: %s", esp_err_to_name(ret));
        (void)esp_bt_controller_deinit();
        goto fail;
    }

    /* 步骤 3: Bluedroid 主机与 SSP */
    {
        esp_bluedroid_config_t bd_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
        ret = esp_bluedroid_init_with_cfg(&bd_cfg);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Bluedroid init 失败: %s", esp_err_to_name(ret));
            (void)esp_bt_controller_disable();
            (void)esp_bt_controller_deinit();
            goto fail;
        }
        ret = esp_bluedroid_enable();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Bluedroid enable 失败: %s", esp_err_to_name(ret));
            (void)esp_bluedroid_deinit();
            (void)esp_bt_controller_disable();
            (void)esp_bt_controller_deinit();
            goto fail;
        }
    }

    /* 步骤 4: 注册 GAP/SPP 回调与 SPP 服务配置 */
    ret = esp_bt_gap_register_callback(&BtSpp::gapCallback);
    if (ret == ESP_OK) {
        ret = esp_spp_register_callback(&BtSpp::sppCallback);
    }
    if (ret == ESP_OK) {
        esp_spp_cfg_t spp_cfg = {};
        spp_cfg.mode = ESP_SPP_MODE_CB;
        spp_cfg.enable_l2cap_ertm = true;
        spp_cfg.tx_buffer_size = 0;
        ret = esp_spp_enhanced_init(&spp_cfg);
        if (ret == ESP_OK) {
            m_spp_inited = true;
        }
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPP 初始化失败: %s", esp_err_to_name(ret));
        goto fail;
    }

    /* 步骤 5: SSP Just Works/数值确认，兼容旧 PIN；具体配对由手机发起 */
    {
        esp_bt_sp_param_t param_type = ESP_BT_SP_IOCAP_MODE;
        esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_IO;
        (void)esp_bt_gap_set_security_param(param_type, &iocap, sizeof(uint8_t));
        esp_bt_pin_code_t pin = {'1', '2', '3', '4'};
        (void)esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_FIXED, 4, pin);
    }

    m_inited = true;
    /* SPP_INIT_EVT 回调里会启动 SPP 服务并设置可发现/可连接 */
    ESP_LOGI(TAG, "经典蓝牙控制器/Bluedroid 已启动，等待 SPP 服务就绪");
    return ESP_OK;

fail:
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_status.state = BtSppState::Error;
    m_status.last_error = ret;
    xSemaphoreGive(m_mutex);
    return ret;
}

void BtSpp::deinit()
{
    if (!m_inited) {
        return;
    }
    if (m_spp_server_started) {
        (void)esp_spp_stop_srv();
        m_spp_server_started = false;
    }
    if (m_spp_inited) {
        (void)esp_spp_deinit();
        m_spp_inited = false;
    }
    (void)esp_bluedroid_disable();
    (void)esp_bluedroid_deinit();
    (void)esp_bt_controller_disable();
    (void)esp_bt_controller_deinit();
    m_inited = false;
}

BtSppStatus BtSpp::status() const
{
    BtSppStatus copy;
    if (m_mutex != nullptr) {
        xSemaphoreTake(m_mutex, portMAX_DELAY);
    }
    copy = m_status;
    if (m_mutex != nullptr) {
        xSemaphoreGive(m_mutex);
    }
    return copy;
}

void BtSpp::sppCallback(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    if (g_bt_spp_instance != nullptr) {
        g_bt_spp_instance->onSppEvent(event, param);
    }
}

void BtSpp::gapCallback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    if (g_bt_spp_instance != nullptr) {
        g_bt_spp_instance->onGapEvent(event, param);
    }
}

void BtSpp::onSppEvent(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    auto *p = param;
    switch (event) {
    case ESP_SPP_INIT_EVT:
        if (p->init.status == ESP_SPP_SUCCESS) {
            if (esp_spp_start_srv(ESP_SPP_SEC_AUTHENTICATE, ESP_SPP_ROLE_SLAVE, 0,
                                  const_cast<char *>(SPP_SERVER_NAME)) == ESP_OK) {
                m_spp_server_started = true;
            }
        } else {
            xSemaphoreTake(m_mutex, portMAX_DELAY);
            m_status.state = BtSppState::Error;
            m_status.last_error = p->init.status;
            xSemaphoreGive(m_mutex);
        }
        break;

    case ESP_SPP_START_EVT:
        if (p->start.status == ESP_SPP_SUCCESS) {
            (void)esp_bt_gap_set_device_name(m_cfg.device_name);
            (void)esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
            xSemaphoreTake(m_mutex, portMAX_DELAY);
            m_status.state = BtSppState::Pairable;
            m_status.last_error = 0;
            xSemaphoreGive(m_mutex);
            ESP_LOGI(TAG, "SPP 服务启动，设备名=%s，可发现/可连接", m_cfg.device_name);
        } else {
            xSemaphoreTake(m_mutex, portMAX_DELAY);
            m_status.state = BtSppState::Error;
            m_status.last_error = p->start.status;
            xSemaphoreGive(m_mutex);
        }
        break;

    case ESP_SPP_SRV_OPEN_EVT: {
        char peer[18] = {};
        std::snprintf(peer, sizeof(peer), "%02X:%02X:%02X:%02X:%02X:%02X",
                      p->srv_open.rem_bda[0], p->srv_open.rem_bda[1], p->srv_open.rem_bda[2],
                      p->srv_open.rem_bda[3], p->srv_open.rem_bda[4], p->srv_open.rem_bda[5]);
        xSemaphoreTake(m_mutex, portMAX_DELAY);
        m_status.connected = p->srv_open.status == ESP_SPP_SUCCESS;
        m_status.state = m_status.connected ? BtSppState::Connected : BtSppState::Pairable;
        m_status.handle = p->srv_open.handle;
        m_status.rx_bytes = 0;
        m_status.tx_bytes = 0;
        m_status.rx_packets = 0;
        m_status.last_error = p->srv_open.status;
        strlcpy(m_status.peer, peer, sizeof(m_status.peer));
        xSemaphoreGive(m_mutex);
        ESP_LOGI(TAG, "SPP 连接%s，对端=%s，handle=%" PRIu32,
                 m_status.connected ? "成功" : "失败", peer, static_cast<uint32_t>(p->srv_open.handle));
        break;
    }

    case ESP_SPP_CLOSE_EVT:
        xSemaphoreTake(m_mutex, portMAX_DELAY);
        if (p->close.handle == m_status.handle) {
            m_status.connected = false;
            m_status.state = m_spp_server_started ? BtSppState::Pairable : BtSppState::Starting;
            m_status.handle = 0;
        }
        xSemaphoreGive(m_mutex);
        ESP_LOGI(TAG, "SPP 已断开，status=%d", p->close.status);
        break;

    case ESP_SPP_DATA_IND_EVT: {
        const uint32_t handle = p->data_ind.handle;
        xSemaphoreTake(m_mutex, portMAX_DELAY);
        m_status.rx_bytes += p->data_ind.len;
        ++m_status.rx_packets;
        xSemaphoreGive(m_mutex);
        if (m_cfg.echo && p->data_ind.data != nullptr && p->data_ind.len > 0) {
            const esp_err_t ret = esp_spp_write(handle, p->data_ind.len, p->data_ind.data);
            if (ret != ESP_OK) {
                ESP_LOGW(TAG, "SPP 回写入队失败: %s", esp_err_to_name(ret));
            }
        }
        break;
    }

    case ESP_SPP_WRITE_EVT:
        if (p->write.status == ESP_SPP_SUCCESS && !p->write.cong) {
            xSemaphoreTake(m_mutex, portMAX_DELAY);
            m_status.tx_bytes += p->write.len;
            xSemaphoreGive(m_mutex);
        }
        break;

    default:
        break;
    }
}

void BtSpp::onGapEvent(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "蓝牙配对认证成功: %s", param->auth_cmpl.device_name);
        } else {
            ESP_LOGW(TAG, "蓝牙配对认证失败: status=%d", param->auth_cmpl.stat);
        }
        break;
    case ESP_BT_GAP_PIN_REQ_EVT: {
        esp_bt_pin_code_t pin = {'1', '2', '3', '4'};
        (void)esp_bt_gap_pin_reply(param->pin_req.bda, true, 4, pin);
        break;
    }
    case ESP_BT_GAP_CFM_REQ_EVT:
        (void)esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;
    case ESP_BT_GAP_KEY_NOTIF_EVT:
        ESP_LOGI(TAG, "配对码: %06" PRIu32, static_cast<uint32_t>(param->key_notif.passkey));
        break;
    case ESP_BT_GAP_KEY_REQ_EVT:
        ESP_LOGI(TAG, "请在手机上输入配对码");
        break;
    default:
        break;
    }
}

/* 文件作用域单实例指针：构造后由业务层初始化，析构前清除。IDF 回调没有 user_data。 */
BtSpp *g_bt_spp_instance = nullptr;
