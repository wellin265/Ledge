#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * SD 卡资源仲裁 + USB MSC（U 盘）服务：
 * - LOCAL（本地模式）：FATFS 挂载在 /sdcard，播放器、扫描与原有 SD 自检可读写；
 * - USB_MSC（U 盘模式）：先停止本地播放并关闭全部文件，再卸载本地 FATFS（保持 SDMMC 卡/槽位在线），
 *   通过乐鑫 esp_tinyusb 的 MSC 类把整块 SD 卡裸扇区暴露给电脑；
 * - USB 会话结束（UI/按键/API 请求退出，或卡被拔出）后完整关闭 USB 设备栈、释放并重新初始化 SD 卡，
 *   重新挂载 FATFS 并通知播放器重新扫描曲库，杜绝 PC 与本地同时访问同一 FAT 文件系统造成损坏。
 *
 * USB 物理口：ESP32-P4 高速 USB OTG（TINYUSB_PORT_HIGH_SPEED_0，UTMI 内置 PHY，
 * 使用芯片专用 USB_DM(pin49)/USB_DP(pin50) 焊盘，对应 Type-C B7(DN2)/B6(DP2) 网络 USB_DN/USB_DP）。
 * 与 USB-Serial-JTAG 烧录调试口（GPIO24/25，A6/A7）以及 TP_INT(GPIO26)/VCI_EN(GPIO27) 完全独立。
 */

enum {
    USB_SD_STATE_LOCAL = 0,
    USB_SD_STATE_NO_CARD = 1,
    USB_SD_STATE_SWITCHING = 2,
    USB_SD_STATE_USB_MSC = 3,
};

typedef struct {
    int state;
    unsigned sd_present;
    unsigned fat_mounted;
    unsigned usb_running;
    unsigned usb_attached;
    unsigned want_usb;          /* 当前是否处于 USB 模式意向（含等待插卡/切换中） */
    unsigned local_generation;   /* 每次本地 FAT 挂载成功递增，供原外设自检识别新挂载 */
    char status_msg[64];
} UsbSdInfo;

/** 启动仲裁服务任务（sd_card_obj 为 SdCard*）；需在 periph_demo() 完成 SD 初始挂载后调用 */
esp_err_t usb_sd_service_start(void *sd_card_obj);

bool usb_sd_service_running(void);

/** 本地应用是否允许访问 /sdcard（仅 LOCAL 且 FAT 已挂载时 true） */
bool usb_sd_can_access_fat(void);

/** 供外设测试任务在 LOCAL 模式下执行短暂 FAT 查询/自检的互斥保护 */
void usb_sd_fat_lock(void);
void usb_sd_fat_unlock(void);

/** 非阻塞请求：切换到 USB 电脑磁盘模式 */
void usb_sd_request_msc(void);

/** 非阻塞请求：退出 USB 磁盘模式，回到本地 FAT 模式并重新扫描曲库 */
void usb_sd_request_local(void);

/** 非阻塞切换当前模式 */
void usb_sd_toggle_mode(void);

void usb_sd_get_info(UsbSdInfo *out);

#ifdef __cplusplus
}
#endif
