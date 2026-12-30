/*
 * microSD（硬件 SDIO1 = IDF Slot0）+ FATFS 驱动
 * 依赖：ALDO3=3.3V 已开启并稳定；CMD/D0~D3 外部上拉（建议 10~50kΩ），驱动同时开启内部弱上拉兜底。
 * 支持「卡/槽位初始化」与「FATFS 挂载」分离，供 USB MSC 在本地挂载与裸扇区 U 盘之间安全切换。
 */
#include "sd_card.hpp"

#include <cstdlib>
#include <cstring>
#include <inttypes.h>

#include "diskio_impl.h"
#include "diskio_sdmmc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "ff.h"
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
    if (m_cfg.slot != SDMMC_HOST_SLOT_0) {
        return false; /* 本驱动明确限定 Slot0，防止误占 U4 的 Slot1 */
    }
    if (m_cfg.clk_io == GPIO_NUM_NC || m_cfg.cmd_io == GPIO_NUM_NC || m_cfg.d0_io == GPIO_NUM_NC) {
        return false;
    }
    if (m_cfg.bus_width == 4) {
        return m_cfg.d1_io != GPIO_NUM_NC && m_cfg.d2_io != GPIO_NUM_NC && m_cfg.d3_io != GPIO_NUM_NC;
    }
    return m_cfg.bus_width == 1;
}

esp_err_t SdCard::initDetectPin()
{
    if (m_detect_inited || m_cfg.cd_io == GPIO_NUM_NC) {
        return ESP_OK;
    }
    gpio_config_t cd_cfg = {};
    cd_cfg.pin_bit_mask = (1ULL << static_cast<int>(m_cfg.cd_io));
    cd_cfg.mode = GPIO_MODE_INPUT;
    cd_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    cd_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cd_cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_RETURN_ON_ERROR(gpio_config(&cd_cfg), TAG, "SD_DET 引脚配置失败");
    m_detect_inited = true;
    return ESP_OK;
}

bool SdCard::cardPresent()
{
    if (m_cfg.cd_io == GPIO_NUM_NC) {
        return true; /* 无检测脚时假定卡在线 */
    }
    const int level = gpio_get_level(m_cfg.cd_io);
    return m_cfg.cd_active_low ? (level == 0) : (level != 0);
}

static sdmmc_host_t buildHost(const SdCardConfig &cfg)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = cfg.slot;
    host.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
    host.max_freq_khz = cfg.max_freq_khz;
    /* 40MHz(HS) 非 UHS 模式：源时钟 160MHz / host_div 4，相位每档延迟 6.25ns；
     * 默认 PHASE_0 为 0ps 采样沿偏早，PHASE_1(+6.25ns) 将采样点移到数据眼中心提高 40MHz 余量 */
    host.input_delay_phase = SDMMC_DELAY_PHASE_1;
    return host;
}

esp_err_t SdCard::initCard()
{
    if (m_card_inited && m_card != nullptr) {
        return ESP_OK;
    }
    if (m_mounted) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_FALSE(pinsValid(), ESP_ERR_INVALID_ARG, TAG, "SDMMC 引脚/槽位/位宽配置非法");
    ESP_RETURN_ON_ERROR(initDetectPin(), TAG, "检测脚初始化失败");

    vTaskDelay(pdMS_TO_TICKS(20)); /* 上电/插入后短暂稳定时间 */
    if (!cardPresent()) {
        ESP_LOGW(TAG, "未检测到 SD 卡（SD_DET=GPIO%d, level=%d）",
                 static_cast<int>(m_cfg.cd_io), gpio_get_level(m_cfg.cd_io));
        return ESP_ERR_NOT_FOUND;
    }

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = m_cfg.clk_io;
    slot.cmd = m_cfg.cmd_io;
    slot.d0 = m_cfg.d0_io;
    slot.d1 = m_cfg.d1_io;
    slot.d2 = m_cfg.d2_io;
    slot.d3 = m_cfg.d3_io;
    slot.width = m_cfg.bus_width;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    slot.cd = (m_cfg.cd_io != GPIO_NUM_NC) ? m_cfg.cd_io : SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;

    auto try_one = [&](uint32_t freq_khz) -> esp_err_t {
        sdmmc_host_t host = buildHost(m_cfg);
        host.max_freq_khz = freq_khz;
        sdmmc_card_t *card = static_cast<sdmmc_card_t *>(std::calloc(1, sizeof(sdmmc_card_t)));
        if (card == nullptr) return ESP_ERR_NO_MEM;

        auto cleanup = [&]() {
            sdmmc_card_deinit(card);
            if (host.flags & SDMMC_HOST_FLAG_DEINIT_ARG) {
                if (host.deinit_p != nullptr) (void)host.deinit_p(host.slot);
            } else if (host.deinit != nullptr) {
                (void)host.deinit();
            }
            std::free(card);
        };

        esp_err_t ret = (*host.init)();
        if (ret == ESP_OK) {
            ret = sdmmc_host_init_slot(host.slot, &slot);
        }
        if (ret == ESP_OK) {
            /* 在卡时钟初始化前就把 low_power 关掉，减轻 CIU 门控 FSM 与 clock-update 冲突 */
            (void)sdmmc_host_set_cclk_always_on(host.slot, true);
            ret = sdmmc_card_init(&host, card);
        }
        if (ret == ESP_OK) {
            (void)sdmmc_host_set_cclk_always_on(host.slot, true);
            m_card = card;
            m_card_inited = true;
            return ESP_OK;
        }
        cleanup();
        return ret;
    };

    esp_err_t ret = ESP_FAIL;
    if (m_cfg.max_freq_khz >= SDMMC_FREQ_HIGHSPEED) {
        /* 40MHz 时钟更新偶发 CIU 0x107 超时：彻底清理 host/card 后重试最多 5 次，不直接掉 20MHz */
        for (int attempt = 1; attempt <= 5; ++attempt) {
            ret = try_one(SDMMC_FREQ_HIGHSPEED);
            if (ret == ESP_OK) {
                if (attempt > 1) {
                    ESP_LOGI(TAG, "SD 第 %d 次尝试以 40MHz 初始化成功", attempt);
                }
                break;
            }
            ESP_LOGW(TAG, "SD 40MHz 初始化第 %d/5 次失败: %s，60ms 后重试", attempt, esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(60));
        }
    } else {
        ret = try_one(m_cfg.max_freq_khz);
    }
    if (ret != ESP_OK && m_cfg.max_freq_khz > SDMMC_FREQ_DEFAULT) {
        ESP_LOGW(TAG, "SD 40MHz 多次重试仍失败(%s)，回退 20MHz", esp_err_to_name(ret));
        vTaskDelay(pdMS_TO_TICKS(50));
        ret = try_one(SDMMC_FREQ_DEFAULT);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SD 卡初始化失败: %s", esp_err_to_name(ret));
        return ret;
    }

    int real_freq_khz = 0;
    if (sdmmc_host_get_real_freq(m_cfg.slot, &real_freq_khz) == ESP_OK && real_freq_khz > 0) {
        ESP_LOGI(TAG, "SD 实际总线时钟: %d kHz（请求上限 %u kHz）", real_freq_khz,
                 static_cast<unsigned>(m_cfg.max_freq_khz));
    }
    const uint64_t bytes = static_cast<uint64_t>(m_card->csd.capacity) *
                           static_cast<uint64_t>(m_card->csd.sector_size);
    ESP_LOGI(TAG, "SD 卡初始化完成: name=%.8s, %" PRIu64 " MiB, sector=%uB",
             m_card->cid.name, bytes / (1024ULL * 1024ULL),
             static_cast<unsigned>(m_card->csd.sector_size));
    return ESP_OK;
}

esp_err_t SdCard::mountFat()
{
    if (m_mounted) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_card_inited && m_card != nullptr, ESP_ERR_INVALID_STATE,
                        TAG, "请先 initCard() 再挂载 FATFS");
    ESP_RETURN_ON_FALSE(m_cfg.mount_point != nullptr && m_cfg.mount_point[0] != '\0',
                        ESP_ERR_INVALID_ARG, TAG, "挂载点未配置");
    if (ff_diskio_get_pdrv_card(m_card) != 0xFF) {
        ESP_LOGW(TAG, "卡已注册 diskio 但状态未同步，按已挂载处理");
        m_mounted = true;
        return ESP_OK;
    }

    BYTE pdrv = 0xFF;
    esp_err_t ret = ff_diskio_get_drive(&pdrv);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "无可用 FATFS 盘符: %s", esp_err_to_name(ret));
        return ret;
    }
    ff_diskio_register_sdmmc(pdrv, m_card);

    char drv[3] = {static_cast<char>('0' + pdrv), ':', '\0'};
    const esp_vfs_fat_conf_t conf = {
        .base_path = m_cfg.mount_point,
        .fat_drive = drv,
        .max_files = m_cfg.max_files,
    };
    FATFS *fs = nullptr;
    ret = esp_vfs_fat_register(&conf, &fs);
    if (ret != ESP_OK) {
        ff_diskio_unregister(pdrv);
        ESP_LOGE(TAG, "FATFS VFS 注册失败: %s", esp_err_to_name(ret));
        return ret;
    }

    FRESULT fr = f_mount(fs, drv, 1);
    if (fr != FR_OK && m_cfg.format_if_mount_failed) {
        ESP_LOGW(TAG, "挂载失败，按配置格式化 SD 卡");
        (void)f_mount(nullptr, drv, 0);
        MKFS_PARM opt = {};
        opt.fmt = FM_ANY;
        opt.au_size = m_cfg.allocation_unit_size;
        void *work = std::malloc(4096);
        if (work != nullptr) {
            fr = f_mkfs(drv, &opt, work, 4096);
            std::free(work);
        } else {
            fr = FR_NOT_ENOUGH_CORE;
        }
        if (fr == FR_OK) {
            fr = f_mount(fs, drv, 1);
        }
    }
    if (fr != FR_OK) {
        ESP_LOGE(TAG, "FATFS 挂载失败: FRESULT=%d（format_if_mount_failed=%d）",
                 static_cast<int>(fr), m_cfg.format_if_mount_failed ? 1 : 0);
        (void)f_mount(nullptr, drv, 0);
        (void)esp_vfs_fat_unregister_path(m_cfg.mount_point);
        ff_diskio_unregister(pdrv);
        return ESP_FAIL;
    }

    m_fs = fs;
    m_pdrv = pdrv;
    m_mounted = true;
    ESP_LOGI(TAG, "SD FATFS 挂载成功 -> %s (pdrv=%u)", m_cfg.mount_point, static_cast<unsigned>(pdrv));
    return ESP_OK;
}

esp_err_t SdCard::unmountFat()
{
    if (!m_mounted) {
        return ESP_OK;
    }
    esp_err_t first = ESP_OK;
    const uint8_t pdrv = (m_pdrv != 0xFF) ? m_pdrv : ff_diskio_get_pdrv_card(m_card);
    if (pdrv != 0xFF) {
        char drv[3] = {static_cast<char>('0' + pdrv), ':', '\0'};
        const FRESULT fr = f_mount(nullptr, drv, 0);
        if (fr != FR_OK) {
            first = ESP_FAIL;
        }
        (void)ff_diskio_unregister(pdrv);
    }
    const esp_err_t ret = esp_vfs_fat_unregister_path(m_cfg.mount_point);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE && first == ESP_OK) {
        first = ret;
    }
    m_fs = nullptr;
    m_pdrv = 0xFF;
    if (first == ESP_OK) {
        m_mounted = false;
        ESP_LOGI(TAG, "SD FATFS 已卸载（SDMMC 卡保持在线）");
    }
    return first;
}

esp_err_t SdCard::releaseCard()
{
    if (m_mounted) {
        ESP_RETURN_ON_ERROR(unmountFat(), TAG, "释放卡前卸载 FATFS 失败");
    }
    if (!m_card_inited || m_card == nullptr) {
        m_card = nullptr;
        m_card_inited = false;
        return ESP_OK;
    }
    sdmmc_card_t *card = m_card;
    const sdmmc_host_t host = card->host;
    sdmmc_card_deinit(card);
    m_card = nullptr;
    m_card_inited = false;
    std::free(card);

    esp_err_t ret = ESP_OK;
    if (host.flags & SDMMC_HOST_FLAG_DEINIT_ARG) {
        if (host.deinit_p != nullptr) {
            ret = host.deinit_p(host.slot);
        }
    } else if (host.deinit != nullptr) {
        ret = host.deinit();
    }
    ESP_LOGI(TAG, "SD 卡与 SDMMC 槽位已释放");
    return ret;
}

esp_err_t SdCard::mount()
{
    if (m_mounted) {
        return ESP_OK;
    }
    const bool already_card = m_card_inited;
    ESP_RETURN_ON_ERROR(initCard(), TAG, "SD 卡初始化失败");
    const esp_err_t ret = mountFat();
    if (ret != ESP_OK) {
        if (!already_card) {
            (void)releaseCard();
        } else {
            (void)unmountFat();
        }
    }
    return ret;
}

esp_err_t SdCard::unmount()
{
    esp_err_t first = ESP_OK;
    if (m_mounted) {
        first = unmountFat();
        if (first != ESP_OK) {
            ESP_LOGW(TAG, "SD FATFS 卸载失败: %s", esp_err_to_name(first));
        }
    }
    const esp_err_t r2 = releaseCard();
    if (first == ESP_OK) {
        first = r2;
    }
    return first;
}

esp_err_t SdCard::info(SdCardInfo *out)
{
    ESP_RETURN_ON_FALSE(out != nullptr, ESP_ERR_INVALID_ARG, TAG, "out 为空");
    *out = {};
    out->mounted = m_mounted;
    out->present = cardPresent();
    if (m_card_inited && m_card != nullptr) {
        out->capacity_bytes = static_cast<uint64_t>(m_card->csd.capacity) *
                              static_cast<uint64_t>(m_card->csd.sector_size);
        out->sector_size = m_card->csd.sector_size;
        for (int i = 0; i < 8 && m_card->cid.name[i] != 0; ++i) {
            out->name[i] = m_card->cid.name[i];
        }
        out->name[8] = '\0';
    }
    return ESP_OK;
}
