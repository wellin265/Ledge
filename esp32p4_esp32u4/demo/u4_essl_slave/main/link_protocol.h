/*
 * ESP32-P4 <-> ESP32-U4WDH ESSL 轻量链路协议（Wi-Fi 扫描子集）。
 * 帧格式为本板 P4<->U4 ESSL 自定义轻量链路协议，与 P4 侧 main/APP/U4_ESSL_DEMO/u4_link_protocol.h 保持一致：
 * 8 字节包头（magic=0xA5），CRC8 覆盖包头 type/len/seq/flags 与 payload，
 * SDIO 传输长度向上按 4 字节对齐填充 0（填充不计入 len 与 CRC）。
 */
#ifndef LINK_PROTOCOL_H
#define LINK_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LINK_PROTO_VERSION   1
#define LINK_MAGIC           0xA5
#define LINK_HEADER_BYTES    8
#define LINK_MAX_PAYLOAD     1024
#define LINK_MAX_PACKET      (LINK_HEADER_BYTES + LINK_MAX_PAYLOAD)

/* 消息类型 */
enum {
    LINK_MSG_CMD    = 2,
    LINK_MSG_EVENT  = 3,
};

/* 命令（P4 -> U4），payload[0] = opcode */
enum {
    LINK_CMD_HELLO           = 1,
    LINK_CMD_WIFI_ENABLE     = 16,
    LINK_CMD_WIFI_DISABLE    = 17,
    LINK_CMD_WIFI_SCAN_START = 18,
};

/* 事件（U4 -> P4），payload[0] = event code */
enum {
    LINK_EVT_READY            = 1,
    LINK_EVT_ERROR            = 7,
    LINK_EVT_WIFI_STATE       = 11,
    LINK_EVT_WIFI_SCAN_RESULT = 12,
};

/* LINK_EVT_WIFI_STATE.state */
#define LINK_WIFI_SSID_MAX   32U
enum {
    LINK_WIFI_IDLE = 0,
    LINK_WIFI_ON,
    LINK_WIFI_SCANNING,
    LINK_WIFI_CONNECTING,
    LINK_WIFI_CONNECTED,
    LINK_WIFI_ERROR,
};

typedef struct __attribute__((packed)) {
    uint8_t  magic;
    uint8_t  type;
    uint16_t len;
    uint16_t seq;
    uint8_t  crc;
    uint8_t  flags;
} link_header_t;

static inline uint8_t link_crc8_byte(uint8_t crc, uint8_t data)
{
    crc ^= data;
    for (unsigned i = 0; i < 8; ++i)
        crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    return crc;
}

static inline uint8_t link_crc_packet(const uint8_t *header, const uint8_t *payload,
                                      size_t payload_len)
{
    uint8_t crc = 0;
    crc = link_crc8_byte(crc, header[1]);
    crc = link_crc8_byte(crc, header[2]);
    crc = link_crc8_byte(crc, header[3]);
    crc = link_crc8_byte(crc, header[4]);
    crc = link_crc8_byte(crc, header[5]);
    crc = link_crc8_byte(crc, header[7]);
    for (size_t i = 0; i < payload_len; ++i)
        crc = link_crc8_byte(crc, payload[i]);
    return crc;
}

#ifdef __cplusplus
}
#endif

#endif /* LINK_PROTOCOL_H */
