#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief U4 ESSL Wi-Fi 网卡测试入口（不依赖 esp_wifi_remote / esp_hosted）
 *
 * 默认流程：P4 经 UART1 连接 U4 ROM 只读检查 3.3V flash eFuse（不烧 eFuse、不烧固件）
 * -> 释放 strapping 正常启动 U4（运行 u4_essl_slave 固件）-> 经 SDIO Slot1 建立 ESSL 链路
 * -> 由 U4 本地执行 Wi-Fi 扫描并回传 AP 列表。
 * 若将 U4_ENABLE_UART_FLASH 置为 true，才走 eFuse 固化 + UART 下载 u4_fw/u4_essl_slave.bin 流程。
 */
void u4_essl_demo(void);

/**
 * @brief U4 ESSL Wi-Fi 网卡测试任务函数（由 freertos_demo 统一注册）
 */
void u4_essl_demo_task(void *pvParameters);

/**
 * @brief U4 UART0 控制台日志转发任务（由 freertos_demo 统一注册）
 */
void u4_slave_monitor_task(void *pvParameters);

/**
 * @brief 允许 U4 日志转发任务开始读取 UART1（下载阶段必须保持关闭，避免抢字节）
 */
void u4_slave_monitor_enable(void);

/* ---------------- 供 UI 读取的只读网络快照接口 ---------------- */
typedef struct {
    char ssid[33];
    int rssi;
} U4ApBrief;

/** @brief 最近一次扫描 AP 数量（-1 表示尚未完成首轮扫描） */
int u4_essl_ui_ap_count(void);
/** @brief 拷贝信号最强的前 N 个 AP（按 RSSI 从强到弱），返回实际拷贝个数 */
unsigned u4_essl_ui_top_aps(U4ApBrief *out, unsigned max_count);
/** @brief 本次启动 U4 3.3V flash eFuse 检查/烧写是否确认通过 */
bool u4_essl_ui_efuse_ok(void);

#ifdef __cplusplus
}
#endif
