/*
 * microSD 卡驱动（SDMMC 4-bit + FATFS）
 * 硬件：CLK=GPIO24、CMD=GPIO25、D0..D3=GPIO20..23（S31 固定 IO MUX）；
 *       SD_DET=GPIO19（低有效）；VDD 由 AXP2101 ALDO4 3.3V 提供。
 * 约束：调用 mount 前必须已打开 ALDO4 并等待电源稳定；禁止格式化用户卡。
 */
#include "sd_card.hpp"

#include <cinttypes>
#include <cstring>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

SdCard::SdCard(const SdCardConfig &cfg) : m_cfg(cfg)
{
}

SdCard::~SdCard()
{
    (void)unmount();
}

bool SdCard::pinsValid() const
{
    return m_cfg.clk_io != GPIO_NUM_NC && m_cfg.cmd_io != GPIO_NUM_NC &&
           m_cfg.d0_io != GPIO_NUM_NC && m_cfg.d1_io != GPIO_NUM_NC &&
           m_cfg.d2_io != GPIO_NUM_NC && m_cfg.d3_io != GPIO_NUM_NC &&
           (m_cfg.bus_width == 1 || m_cfg.bus_width == 4);
}

esp_err_t SdCard::initDetectPin()
{
    if (m_cfg.cd_io == GPIO_NUM_NC) {
        return ESP_OK;
    }
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = 1ULL << m_cfg.cd_io;
    cfg.mode = GPIO_MODE_INPUT;
    cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_RETURN_ON_ERROR(gpio_config(&cfg), TAG, "配置 SD_DET 失败");
    m_detect_inited = true;
    return ESP_OK;
}

bool SdCard::cardPresent()
{
    if (m_mounted) {
        return true;
    }
    if (m_cfg.cd_io == GPIO_NUM_NC) {
        return true; /* 无检测脚：按已插入处理，由挂载结果判断 */
    }
    if (!m_detect_inited) {
        if (initDetectPin() != ESP_OK) {
            return false;
        }
    }
    const int level = gpio_get_level(m_cfg.cd_io);
    return m_cfg.cd_active_low ? (level == 0) : (level != 0);
}

esp_err_t SdCard::mount()
{
    /* 步骤 1: 幂等与参数校验 */
    if (m_mounted) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(pinsValid(), ESP_ERR_INVALID_ARG, TAG, "SDMMC 引脚或位宽配置非法");
    ESP_RETURN_ON_FALSE(m_cfg.mount_point != nullptr && m_cfg.mount_point[0] != '\0',
                        ESP_ERR_INVALID_ARG, TAG, "挂载点未配置");
    ESP_RETURN_ON_ERROR(initDetectPin(), TAG, "初始化检测脚失败");

    /* 步骤 2: 上电后等待卡稳定，再检查 SD_DET */
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_FALSE(cardPresent(), ESP_ERR_NOT_FOUND, TAG, "未检测到 SD 卡 (SD_DET=%d)",
                        m_cfg.cd_io == GPIO_NUM_NC ? -1 : gpio_get_level(m_cfg.cd_io));

    /* 步骤 3: SDMMC 主机与插槽配置 */
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = m_cfg.max_freq_khz;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = m_cfg.clk_io;
    slot.cmd = m_cfg.cmd_io;
    slot.d0 = m_cfg.d0_io;
    slot.d1 = m_cfg.d1_io;
    slot.d2 = m_cfg.d2_io;
    slot.d3 = m_cfg.d3_io;
    slot.width = m_cfg.bus_width;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    if (m_cfg.cd_io != GPIO_NUM_NC) {
        slot.cd = m_cfg.cd_io;
    } else {
        slot.cd = SDMMC_SLOT_NO_CD;
    }
    slot.wp = SDMMC_SLOT_NO_WP;

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
    mount_cfg.format_if_mount_failed = m_cfg.format_if_mount_failed;
    mount_cfg.max_files = m_cfg.max_files;
    mount_cfg.allocation_unit_size = 16 * 1024;

    /* 步骤 4: 挂载 FATFS；format_if_mount_failed 固定 false，绝不清卡 */
    ESP_LOGI(TAG, "挂载 SDMMC %u-bit @%ukHz 到 %s", static_cast<unsigned>(m_cfg.bus_width),
             static_cast<unsigned>(m_cfg.max_freq_khz), m_cfg.mount_point);
    esp_err_t ret = esp_vfs_fat_sdmmc_mount(m_cfg.mount_point, &host, &slot, &mount_cfg, &m_card);
    if (ret != ESP_OK) {
        m_card = nullptr;
        ESP_LOGE(TAG, "SD 挂载失败: %s", esp_err_to_name(ret));
        return ret;
    }
    m_mounted = true;
    const uint64_t bytes = static_cast<uint64_t>(m_card->csd.capacity) *
                           static_cast<uint64_t>(m_card->csd.sector_size);
    ESP_LOGI(TAG, "SD 已挂载: %.8s, %" PRIu64 " MiB, sector=%uB",
             m_card->cid.name, bytes / (1024ULL * 1024ULL),
             static_cast<unsigned>(m_card->csd.sector_size));
    return ESP_OK;
}

esp_err_t SdCard::unmount()
{
    if (!m_mounted) {
        return ESP_OK;
    }
    const esp_err_t ret = esp_vfs_fat_sdcard_unmount(m_cfg.mount_point, m_card);
    if (ret == ESP_OK) {
        m_mounted = false;
        m_card = nullptr;
        ESP_LOGI(TAG, "SD 已卸载");
    } else {
        ESP_LOGW(TAG, "SD 卸载失败: %s", esp_err_to_name(ret));
    }
    return ret;
}

esp_err_t SdCard::info(SdCardInfo *out)
{
    ESP_RETURN_ON_FALSE(out != nullptr, ESP_ERR_INVALID_ARG, TAG, "空指针");
    *out = {};
    out->mounted = m_mounted;
    out->present = cardPresent();
    if (m_mounted && m_card != nullptr) {
        out->capacity_bytes = static_cast<uint64_t>(m_card->csd.capacity) *
                              static_cast<uint64_t>(m_card->csd.sector_size);
        out->sector_size = static_cast<uint32_t>(m_card->csd.sector_size);
        std::memcpy(out->name, m_card->cid.name, 8);
        out->name[8] = '\0';
    }
    return ESP_OK;
}
