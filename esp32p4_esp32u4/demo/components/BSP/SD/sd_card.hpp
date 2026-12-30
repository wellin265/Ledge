#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_err.h"
#include "sdmmc_cmd.h"

/**
 * @brief microSD 卡配置（硬件 SDIO1 = IDF SDMMC Slot0，与 U4 ESSL 的 Slot1 隔离）
 */
struct SdCardConfig {
    gpio_num_t clk_io = GPIO_NUM_NC;
    gpio_num_t cmd_io = GPIO_NUM_NC;
    gpio_num_t d0_io = GPIO_NUM_NC;
    gpio_num_t d1_io = GPIO_NUM_NC;
    gpio_num_t d2_io = GPIO_NUM_NC;
    gpio_num_t d3_io = GPIO_NUM_NC;
    gpio_num_t cd_io = GPIO_NUM_NC;               /* SD_DET，NC 时不做插卡检测 */
    bool cd_active_low = true;                    /* 本板插卡拉低（低有效） */
    uint8_t bus_width = 4;                        /* 4 或 1 */
    int slot = SDMMC_HOST_SLOT_0;                 /* 固定 Slot0（硬件 SDIO1），严禁占用 U4 的 Slot1 */
    uint32_t max_freq_khz = SDMMC_FREQ_DEFAULT;   /* 默认 20MHz 优先稳定 */
    const char *mount_point = "/sdcard";
    uint8_t max_files = 5;
    uint32_t allocation_unit_size = 16 * 1024;
    bool format_if_mount_failed = false;          /* 严禁默认格式化用户卡 */
};

/**
 * @brief SD 卡信息快照
 */
struct SdCardInfo {
    bool mounted = false;
    bool present = false;
    uint64_t capacity_bytes = 0;
    uint32_t sector_size = 512;
    char name[9] = {};
};

/**
 * @brief SDMMC + FATFS 挂载驱动
 */
class SdCard {
public:
    explicit SdCard(const SdCardConfig &cfg = {});
    ~SdCard();
    SdCard(const SdCard &) = delete;
    SdCard &operator=(const SdCard &) = delete;

    /* 挂载 FATFS（幂等）；未插卡返回 ESP_ERR_NOT_FOUND，默认绝不自动格式化。
     * mount() = initCard() + mountFat()；unmount() = unmountFat() + releaseCard()。 */
    esp_err_t mount();
    esp_err_t unmount();

    /* 细分卡初始化与 FAT 挂载，供 USB MSC 共享模式安全接管裸块设备：
     * - initCard()/releaseCard() 管理 SDMMC host/slot/card 生命周期（m_card 句柄）
     * - mountFat()/unmountFat() 只挂载/卸载 FATFS+VFS，保持卡与槽位在线供裸扇区读写 */
    esp_err_t initCard();
    esp_err_t releaseCard();
    esp_err_t mountFat();
    esp_err_t unmountFat();

    bool cardInited() const { return m_card_inited; }
    bool mounted() const { return m_mounted; }
    bool cardPresent();
    esp_err_t info(SdCardInfo *out);
    sdmmc_card_t *card() const { return m_card; }
    const char *mountPoint() const { return m_cfg.mount_point; }

private:
    bool pinsValid() const;
    esp_err_t initDetectPin();

    SdCardConfig m_cfg;
    sdmmc_card_t *m_card = nullptr;
    void *m_fs = nullptr;                         /* FATFS*，避免头文件暴露 FatFs 类型 */
    uint8_t m_pdrv = 0xFF;                        /* 已注册的 FatFs 盘符号 */
    bool m_card_inited = false;
    bool m_mounted = false;
    bool m_detect_inited = false;
    static constexpr const char *TAG = "SD";
};
