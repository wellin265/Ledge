/*
 * ESP32-U4WDH ESSL Wi-Fi 网卡最小固件：
 * 启动后初始化 SDIO 从机（ESSL packet 模式），接收 P4 的 Wi-Fi 使能/扫描命令，
 * 在 U4 本地执行 2.4G Wi-Fi 扫描并通过 ESSL 链路把 AP 列表回传给 P4。
 */
#include <string.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "link_protocol.h"
#include "sdio_link.h"

static const char *TAG = "u4_scan_app";

#define U4_SCAN_MAX_RESULTS 16
/* U4 供电与射频裕量保护：限制最大发射功率为 10 dBm（单位 0.25 dBm） */
#define U4_WIFI_MAX_TX_POWER_QDBM 40

enum {
    U4_MSG_CMD = 1,
    U4_MSG_SCAN_DONE,
};

typedef struct {
    uint8_t type;
    uint8_t opcode;
} u4_msg_t;

static QueueHandle_t s_msg_q;
static bool s_wifi_env_ready;
static bool s_wifi_inited;
static uint8_t s_wifi_state = LINK_WIFI_IDLE;

static void post_msg(const u4_msg_t *msg)
{
    if (s_msg_q && msg) {
        xQueueSend(s_msg_q, msg, pdMS_TO_TICKS(50));
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_data;
    if (base == WIFI_EVENT && event_id == WIFI_EVENT_SCAN_DONE) {
        u4_msg_t m = {.type = U4_MSG_SCAN_DONE, .opcode = 0};
        post_msg(&m);
    }
}

static esp_err_t ensure_wifi_env(void)
{
    if (s_wifi_env_ready) return ESP_OK;
    esp_err_t ret = esp_netif_init();
    if (ret != ESP_OK) return ret;
    ret = esp_event_loop_create_default();
    if (ret != ESP_OK) return ret;
    ret = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL);
    if (ret != ESP_OK) return ret;
    esp_netif_create_default_wifi_sta();
    s_wifi_env_ready = true;
    return ESP_OK;
}

static void handle_wifi_enable(void)
{
    if (s_wifi_inited) {
        link_send_wifi_state(LINK_WIFI_ON, 0);
        return;
    }
    esp_err_t ret = ensure_wifi_env();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "ensure_wifi_env failed: %s", esp_err_to_name(ret));
        s_wifi_state = LINK_WIFI_ERROR;
        link_send_wifi_state(s_wifi_state, 0x10);
        return;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ret = esp_wifi_init(&cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(ret));
        s_wifi_state = LINK_WIFI_ERROR;
        link_send_wifi_state(s_wifi_state, 0x11);
        return;
    }
    s_wifi_inited = true;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    ret = esp_wifi_set_mode(WIFI_MODE_STA);
    if (ret == ESP_OK) ret = esp_wifi_start();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start failed: %s", esp_err_to_name(ret));
        s_wifi_state = LINK_WIFI_ERROR;
        link_send_wifi_state(s_wifi_state, 0x13);
        return;
    }
    esp_wifi_set_max_tx_power(U4_WIFI_MAX_TX_POWER_QDBM);
    ESP_LOGI(TAG, "Wi-Fi STA enabled");
    s_wifi_state = LINK_WIFI_ON;
    link_send_wifi_state(s_wifi_state, 0);
}

static void handle_wifi_scan_start(void)
{
    if (!s_wifi_inited) {
        handle_wifi_enable();
    }
    if (!s_wifi_inited) return;
    if (s_wifi_state == LINK_WIFI_SCANNING) return;

    esp_err_t ret = esp_wifi_scan_start(NULL, false);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "scan start failed: %s", esp_err_to_name(ret));
        s_wifi_state = LINK_WIFI_ERROR;
        link_send_wifi_state(s_wifi_state, 0x21);
        return;
    }
    s_wifi_state = LINK_WIFI_SCANNING;
    link_send_wifi_state(s_wifi_state, 0);
    ESP_LOGI(TAG, "Wi-Fi scan started");
}

static void handle_scan_done(void)
{
    if (!s_wifi_inited) return;
    uint16_t num = 0;
    uint16_t reported = 0;
    if (esp_wifi_scan_get_ap_num(&num) == ESP_OK && num > 0) {
        uint16_t limit = num > U4_SCAN_MAX_RESULTS ? U4_SCAN_MAX_RESULTS : num;
        for (uint16_t i = 0; i < limit; ++i) {
            wifi_ap_record_t rec;
            if (esp_wifi_scan_get_ap_record(&rec) != ESP_OK) break;
            size_t len = strnlen((const char *)rec.ssid, LINK_WIFI_SSID_MAX);
            link_send_wifi_scan_result((const char *)rec.ssid, (uint8_t)len,
                                       rec.rssi, (uint8_t)rec.authmode);
            reported++;
        }
        if (num > limit) esp_wifi_clear_ap_list();
    }
    ESP_LOGI(TAG, "Scan done: %u AP(s), reported %u", num, reported);
    s_wifi_state = LINK_WIFI_ON;
    link_send_wifi_state(s_wifi_state, 0);
}

static void on_link_cmd(const uint8_t *payload, size_t len)
{
    if (!payload || len == 0) return;
    u4_msg_t m = {.type = U4_MSG_CMD, .opcode = payload[0]};
    post_msg(&m);
}

static void u4_mgr_task(void *pvParameters)
{
    (void)pvParameters;
    u4_msg_t m;
    for (;;) {
        if (xQueueReceive(s_msg_q, &m, portMAX_DELAY) != pdTRUE) continue;
        if (m.type == U4_MSG_CMD) {
            switch (m.opcode) {
            case LINK_CMD_HELLO:
                ESP_LOGI(TAG, "HELLO from P4");
                link_send_ready();
                link_send_wifi_state(s_wifi_state, 0);
                break;
            case LINK_CMD_WIFI_ENABLE:
                handle_wifi_enable();
                break;
            case LINK_CMD_WIFI_SCAN_START:
                handle_wifi_scan_start();
                break;
            case LINK_CMD_WIFI_DISABLE:
                if (s_wifi_inited) {
                    esp_wifi_stop();
                    esp_wifi_deinit();
                    s_wifi_inited = false;
                }
                s_wifi_state = LINK_WIFI_IDLE;
                link_send_wifi_state(s_wifi_state, 0);
                break;
            default:
                link_send_error(m.opcode);
                break;
            }
        } else if (m.type == U4_MSG_SCAN_DONE) {
            handle_scan_done();
        }
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    s_msg_q = xQueueCreate(16, sizeof(u4_msg_t));
    xTaskCreate(u4_mgr_task, "u4_mgr", 6144, NULL, 5, NULL);

    /* 先初始化 SDIO 从机（U4 必须先于 P4 主机就绪；P4 释放 U4 复位后会等待约 1.5s 再初始化 Slot1 主机并握手） */
    link_init(on_link_cmd);
}
