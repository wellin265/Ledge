#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_err.h"
#include "sdmmc_cmd.h"

/**
 * @brief microSD 卡配置
 *
 * ESP32-S31 的 SDMMC 引脚由 IO MUX 固定为 CLK=24/CMD=25/D0..D3=20..23，
 * 业务层仍显式传入实际引脚，驱动不写死板号。SD_DET 为低有效检测脚。
 * 电源由 AXP2101 ALDO4 3.3V 提供，必须在上电稳定后调用 mount()。
 */
struct SdCardConfig {
    gpio_num_t clk_io = GPIO_NUM_NC;
    gpio_num_t cmd_io = GPIO_NUM_NC;
    gpio_num_t d0_io = GPIO_NUM_NC;
    gpio_num_t d1_io = GPIO_NUM_NC;
    gpio_num_t d2_io = GPIO_NUM_NC;
    gpio_num_t d3_io = GPIO_NUM_NC;
    gpio_num_t cd_io = GPIO_NUM_NC;        /* SD_DET，NC 时不检查插卡 */
    bool cd_active_low = true;             /* 卡插入时检测脚拉低 */
    uint8_t bus_width = 4;                 /* 1 或 4 */
    uint32_t max_freq_khz = SDMMC_FREQ_DEFAULT; /* 20MHz 默认速度，优先稳定 */
    const char *mount_point = "/sdcard";
    uint8_t max_files = 5;
    bool format_if_mount_failed = false;   /* 禁止自动格式化用户卡 */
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
 * @brief SDMMC 4-bit + FATFS 挂载驱动
 */
class SdCard {
public:
    explicit SdCard(const SdCardConfig &cfg = {});
    ~SdCard();
    SdCard(const SdCard &) = delete;
    SdCard &operator=(const SdCard &) = delete;

    /* 幂等：初始化检测脚并挂载 FATFS；不自动格式化 */
    esp_err_t mount();
    /* 幂等：卸载 FATFS 与 SDMMC 主机 */
    esp_err_t unmount();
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
    bool m_mounted = false;
    bool m_detect_inited = false;
    static constexpr const char *TAG = "SD";
};
