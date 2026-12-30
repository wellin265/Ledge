/*
 * U4 侧 SDIO 从机链路（sdio_slave SEND_PACKET 模式，经 ESSL 与 P4 通信）。
 */
#ifndef SDIO_LINK_H
#define SDIO_LINK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 命令回调在 SDIO 接收任务上下文中调用，入参仅当次有效。 */
typedef void (*link_cmd_cb_t)(const uint8_t *payload, size_t len);

void link_init(link_cmd_cb_t cmd_cb);
void link_send_ready(void);
void link_send_error(uint8_t code);
void link_send_wifi_state(uint8_t state, uint8_t reason);
void link_send_wifi_scan_result(const char *ssid, uint8_t ssid_len,
                                int8_t rssi, uint8_t authmode);

#ifdef __cplusplus
}
#endif

#endif /* SDIO_LINK_H */
