/*
 * U4 侧 SDIO 从机链路实现。
 * 关键点：SEND_PACKET 模式，单包精确长度收发，避免经典 ESP32 在 STREAM 下的补齐读超时。
 */
#include "sdio_link.h"
#include "link_protocol.h"

#include <string.h>
#include <stdatomic.h>

#include "driver/sdio_slave.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "u4_link";

#define LINK_RECV_BUFS       8U
#define LINK_EVENT_SLOTS     16U
#define LINK_EVENT_MAX       128U
#define LINK_SEND_QUEUE_SIZE 20U
#define LINK_TASK_STACK      4096U
#define LINK_RECV_PRIO       5U
#define LINK_EVENT_PRIO      4U

static DMA_ATTR uint8_t s_recv_buf[LINK_RECV_BUFS][LINK_MAX_PACKET];
static DMA_ATTR uint8_t s_event_buf[LINK_EVENT_SLOTS][LINK_EVENT_MAX];
static size_t s_event_len[LINK_EVENT_SLOTS];
static atomic_uint s_event_used;
static atomic_uint s_event_seq;

static QueueHandle_t s_event_q;
static link_cmd_cb_t s_cmd_cb;
static bool s_link_ready;
static atomic_bool s_host_present;

static int event_alloc(void)
{
    unsigned used = atomic_load(&s_event_used);
    for (;;) {
        for (int i = 0; i < (int)LINK_EVENT_SLOTS; ++i) {
            unsigned bit = 1U << i;
            if (!(used & bit)) {
                if (atomic_compare_exchange_weak(&s_event_used, &used, used | bit))
                    return i;
                break;
            }
        }
        if (used == (1U << LINK_EVENT_SLOTS) - 1U) return -1;
    }
}

static void event_free(int slot)
{
    atomic_fetch_and(&s_event_used, ~(1U << slot));
}

static void send_event(uint8_t code, const void *payload, size_t len)
{
    if (!s_link_ready || !s_event_q) return;
    size_t cap = LINK_EVENT_MAX - LINK_HEADER_BYTES - 1U;
    if (len > cap) len = cap;
    int slot = event_alloc();
    if (slot < 0) return;

    uint8_t *buf = s_event_buf[slot];
    link_header_t *hdr = (link_header_t *)buf;
    hdr->magic = LINK_MAGIC;
    hdr->type = LINK_MSG_EVENT;
    hdr->len = (uint16_t)(1U + len);
    hdr->seq = (uint16_t)atomic_fetch_add(&s_event_seq, 1);
    hdr->flags = 0;
    buf[LINK_HEADER_BYTES] = code;
    if (len && payload) memcpy(buf + LINK_HEADER_BYTES + 1, payload, len);
    hdr->crc = link_crc_packet(buf, buf + LINK_HEADER_BYTES, hdr->len);

    size_t total = LINK_HEADER_BYTES + hdr->len;
    size_t padded = (total + 3U) & ~(size_t)3U;
    if (padded > total) memset(buf + total, 0, padded - total);
    s_event_len[slot] = padded;
    if (xQueueSend(s_event_q, &slot, pdMS_TO_TICKS(50)) != pdTRUE) {
        event_free(slot);
    }
}

void link_send_ready(void)
{
    uint8_t ver = LINK_PROTO_VERSION;
    send_event(LINK_EVT_READY, &ver, sizeof(ver));
}

void link_send_error(uint8_t code)
{
    send_event(LINK_EVT_ERROR, &code, 1);
}

void link_send_wifi_state(uint8_t state, uint8_t reason)
{
    uint8_t payload[2] = {state, reason};
    send_event(LINK_EVT_WIFI_STATE, payload, sizeof(payload));
}

void link_send_wifi_scan_result(const char *ssid, uint8_t ssid_len,
                                int8_t rssi, uint8_t authmode)
{
    if (ssid_len > LINK_WIFI_SSID_MAX) ssid_len = LINK_WIFI_SSID_MAX;
    uint8_t payload[1 + LINK_WIFI_SSID_MAX + 2];
    memset(payload, 0, sizeof(payload));
    payload[0] = ssid_len;
    if (ssid && ssid_len) memcpy(payload + 1, ssid, ssid_len);
    payload[1 + LINK_WIFI_SSID_MAX] = (uint8_t)rssi;
    payload[1 + LINK_WIFI_SSID_MAX + 1] = authmode;
    send_event(LINK_EVT_WIFI_SCAN_RESULT, payload, sizeof(payload));
}

static void handle_packet(const uint8_t *buf, size_t len)
{
    if (!buf || len < LINK_HEADER_BYTES) return;
    const link_header_t *hdr = (const link_header_t *)buf;
    size_t actual = (size_t)LINK_HEADER_BYTES + hdr->len;
    if (hdr->magic != LINK_MAGIC || hdr->len > LINK_MAX_PAYLOAD ||
        len < actual || len > actual + 3U)
        return;
    if (hdr->crc != link_crc_packet(buf, buf + LINK_HEADER_BYTES, hdr->len))
        return;

    if (!atomic_exchange(&s_host_present, true)) {
        ESP_LOGI(TAG, "P4 host detected");
    }

    if (hdr->type == LINK_MSG_CMD && hdr->len && s_cmd_cb)
        s_cmd_cb(buf + LINK_HEADER_BYTES, hdr->len);
}

static void link_recv_task(void *arg)
{
    (void)arg;
    bool discard = false;
    for (;;) {
        sdio_slave_buf_handle_t handle = NULL;
        esp_err_t ret = sdio_slave_recv_packet(&handle, portMAX_DELAY);
        if (ret == ESP_ERR_NOT_FINISHED) {
            discard = true;
            sdio_slave_recv_load_buf(handle);
            continue;
        }
        if (ret != ESP_OK) {
            discard = false;
            continue;
        }
        if (!discard) {
            size_t len = 0;
            uint8_t *buf = sdio_slave_recv_get_buf(handle, &len);
            handle_packet(buf, len);
        }
        discard = false;
        sdio_slave_recv_load_buf(handle);
    }
}

static void link_event_task(void *arg)
{
    (void)arg;
    uint8_t slot;
    for (;;) {
        if (xQueueReceive(s_event_q, &slot, portMAX_DELAY) != pdTRUE) continue;
        void *done_arg = NULL;
        if (sdio_slave_send_queue(s_event_buf[slot], s_event_len[slot],
                                  (void *)(uintptr_t)slot, portMAX_DELAY) == ESP_OK) {
            sdio_slave_send_host_int(0);
            sdio_slave_send_get_finished(&done_arg, portMAX_DELAY);
        }
        event_free(slot);
    }
}

void link_init(link_cmd_cb_t cmd_cb)
{
    if (s_link_ready) return;
    s_cmd_cb = cmd_cb;
    atomic_store(&s_host_present, false);
    atomic_init(&s_event_used, 0);
    atomic_init(&s_event_seq, 1);

    sdio_slave_config_t config = {
        .sending_mode = SDIO_SLAVE_SEND_PACKET,
        .send_queue_size = LINK_SEND_QUEUE_SIZE,
        .recv_buffer_size = LINK_MAX_PACKET,
        .event_cb = NULL,
        .flags = 0, /* eFuse 已固定 VDD_SDIO=3.3V，DAT2 可保持上拉 */
    };
    esp_err_t ret = sdio_slave_initialize(&config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "sdio_slave_initialize failed: %s", esp_err_to_name(ret));
        return;
    }
    for (unsigned i = 0; i < LINK_RECV_BUFS; ++i) {
        sdio_slave_buf_handle_t h = sdio_slave_recv_register_buf(s_recv_buf[i]);
        if (!h || sdio_slave_recv_load_buf(h) != ESP_OK) {
            ESP_LOGE(TAG, "SDIO receive buffer %u registration failed", i);
            sdio_slave_deinit();
            return;
        }
    }
    sdio_slave_set_host_intena(SDIO_SLAVE_HOSTINT_BIT0 |
                               SDIO_SLAVE_HOSTINT_SEND_NEW_PACKET);
    s_event_q = xQueueCreate(LINK_SEND_QUEUE_SIZE, sizeof(uint8_t));
    s_link_ready = true;
    sdio_slave_start();

    ESP_LOGI(TAG, "SDIO slave ESSL link ready (packet mode, max_pkt=%u)", LINK_MAX_PACKET);
    xTaskCreate(link_recv_task, "u4_link_rx", LINK_TASK_STACK, NULL,
                LINK_RECV_PRIO, NULL);
    xTaskCreate(link_event_task, "u4_link_tx", LINK_TASK_STACK, NULL,
                LINK_EVENT_PRIO, NULL);
}
