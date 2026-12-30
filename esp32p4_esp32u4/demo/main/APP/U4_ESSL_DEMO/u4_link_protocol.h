/*
 * ESP32-P4 <-> ESP32-U4WDH ESSL 轻量链路协议（Wi-Fi 扫描子集）。
 * 线格式与 u4_essl_slave/main/link_protocol.h 保持一致：
 * 8 字节包头（magic=0xA5），CRC8 覆盖包头 type/len/seq/flags 与 payload，
 * SDIO 传输长度按 4 字节对齐填充 0。
 */
#ifndef U4_LINK_PROTOCOL_H
#define U4_LINK_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define U4_LINK_PROTO_VERSION   1
#define U4_LINK_MAGIC           0xA5
#define U4_LINK_HEADER_BYTES    8
#define U4_LINK_MAX_PAYLOAD     1024
#define U4_LINK_MAX_PACKET      (U4_LINK_HEADER_BYTES + U4_LINK_MAX_PAYLOAD)

/* 消息类型 */
enum {
    U4_LINK_MSG_CMD    = 2,
    U4_LINK_MSG_EVENT  = 3,
};

/* 命令（P4 -> U4） */
enum {
    U4_LINK_CMD_HELLO           = 1,
    U4_LINK_CMD_WIFI_ENABLE     = 16,
    U4_LINK_CMD_WIFI_DISABLE    = 17,
    U4_LINK_CMD_WIFI_SCAN_START = 18,
};

/* 事件（U4 -> P4） */
enum {
    U4_LINK_EVT_READY            = 1,
    U4_LINK_EVT_ERROR            = 7,
    U4_LINK_EVT_WIFI_STATE       = 11,
    U4_LINK_EVT_WIFI_SCAN_RESULT = 12,
};

#define U4_LINK_WIFI_SSID_MAX   32U
enum {
    U4_LINK_WIFI_IDLE = 0,
    U4_LINK_WIFI_ON,
    U4_LINK_WIFI_SCANNING,
    U4_LINK_WIFI_CONNECTING,
    U4_LINK_WIFI_CONNECTED,
    U4_LINK_WIFI_ERROR,
};

typedef struct __attribute__((packed)) {
    uint8_t  magic;
    uint8_t  type;
    uint16_t len;
    uint16_t seq;
    uint8_t  crc;
    uint8_t  flags;
} u4_link_header_t;

static inline uint8_t u4_link_crc8_byte(uint8_t crc, uint8_t data)
{
    crc ^= data;
    for (unsigned i = 0; i < 8; ++i)
        crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    return crc;
}

static inline uint8_t u4_link_crc_packet(const uint8_t *header, const uint8_t *payload,
                                         size_t payload_len)
{
    uint8_t crc = 0;
    crc = u4_link_crc8_byte(crc, header[1]);
    crc = u4_link_crc8_byte(crc, header[2]);
    crc = u4_link_crc8_byte(crc, header[3]);
    crc = u4_link_crc8_byte(crc, header[4]);
    crc = u4_link_crc8_byte(crc, header[5]);
    crc = u4_link_crc8_byte(crc, header[7]);
    for (size_t i = 0; i < payload_len; ++i)
        crc = u4_link_crc8_byte(crc, payload[i]);
    return crc;
}

#endif /* U4_LINK_PROTOCOL_H */
