/*
 * CS43131 DAC 驱动
 * 依据本地数据手册 DS1155F2：
 *  - 控制口帧格式（pp.59~61）：24-bit MAP 地址（高字节在前）+ control byte(0x00) + 数据，
 *    与 AXP2101 的 8-bit 寄存器地址格式完全不同；
 *  - 晶振模式：0x20052 设 XTAL_IBIAS → 0x20000 清 PDN_XTAL(bit3) → 等 0xF0000 bit4(XTAL_READY_INT)
 *    → 0x10006 切 MCLK_SRC_SEL=00 直接 XTAL（bit2 MCLK_INT: 0=24.576MHz, 1=22.5792MHz）→ 等待 >150us；
 *  - PCM 上电参考 5.7.1 Ex.5-5 与已验证实现：0x40018 bit4=0 为 ASP slave、0x40019=0x0A Philips 50/50、
 *    音量软斜坡/软静音、PDN_HP 置位后等 PDN_DONE（0xF0000 bit0）。
 *  - RCO 模式不支持 DAC 播放（手册 4.1.6 节），仅用于配置与待机切换的过渡时钟。
 */
#include "cs43131.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static constexpr uint32_t REG_ID0 = 0x10000;       /* 0x43 */
static constexpr uint32_t REG_ID1 = 0x10001;       /* 0x13 */
static constexpr uint32_t REG_ID2 = 0x10002;       /* 高 4bit = 0x1 */
static constexpr uint32_t REG_CLOCK = 0x10006;     /* System Clocking Control 1 */
static constexpr uint32_t REG_ASP_SPRATE = 0x1000B;
static constexpr uint32_t REG_SPSIZE = 0x1000C;
static constexpr uint32_t REG_POP_FREE = 0x10010;
static constexpr uint32_t REG_POWER = 0x20000;     /* Power Down Control（高电平=下电） */
static constexpr uint32_t REG_XTAL_BIAS = 0x20052;
static constexpr uint32_t REG_ASP_CLK_CFG = 0x40018;
static constexpr uint32_t REG_ASP_FRAME = 0x40019;
static constexpr uint32_t REG_PCM_FILTER = 0x90000;
static constexpr uint32_t REG_VOL_B = 0x90001;
static constexpr uint32_t REG_VOL_A = 0x90002;
static constexpr uint32_t REG_PCM_CTRL = 0x90003;
static constexpr uint32_t REG_PCM_CTRL2 = 0x90004;
static constexpr uint32_t REG_HP_CTRL = 0x80000;
static constexpr uint32_t REG_HP_POP = 0x80032;
static constexpr uint32_t REG_CLASS_H = 0xB0000;
static constexpr uint32_t REG_HP_DETECT = 0xD0000;
static constexpr uint32_t REG_HP_STATUS = 0xD0001;
static constexpr uint32_t REG_IRQ1 = 0xF0000;      /* bit4=XTAL_READY, bit3=XTAL_ERROR, bit0=PDN_DONE（读后清除） */
static constexpr uint32_t REG_IRQ2 = 0xF0001;      /* bit7..3=ASP_OVFL/ERROR/LATE/EARLY/NOLRCK */
static constexpr uint32_t REG_MASK1 = 0xF0010;

/* 小数分频 PLL 寄存器（DS1155F2 7.1 节、Table 4-4、Example 5-7/5-9） */
static constexpr uint32_t REG_PLL_START = 0x30001;
static constexpr uint32_t REG_PLL_FRAC0 = 0x30002;
static constexpr uint32_t REG_PLL_FRAC1 = 0x30003;
static constexpr uint32_t REG_PLL_FRAC2 = 0x30004;
static constexpr uint32_t REG_PLL_DIV_INT = 0x30005;
static constexpr uint32_t REG_PLL_OUT_DIV = 0x30008;
static constexpr uint32_t REG_PLL_CAL_RATIO = 0x3000A;
static constexpr uint32_t REG_PLL_MODE = 0x3001B;
static constexpr uint32_t REG_PLL_REF_PREDIV = 0x40002;

static constexpr uint8_t IRQ1_XTAL_READY = 0x10;
static constexpr uint8_t IRQ1_XTAL_ERROR = 0x08;
static constexpr uint8_t IRQ1_PLL_READY = 0x04;
static constexpr uint8_t IRQ1_PLL_ERROR = 0x02;
static constexpr uint8_t PWR_PDN_HP = 0x10;
static constexpr uint8_t PWR_PDN_XTAL = 0x08;
static constexpr uint8_t PWR_PDN_PLL = 0x04;
static constexpr uint8_t PWR_PDN_ASP = 0x40;
static constexpr uint8_t PCM_MUTE_BITS = 0x03;
static constexpr uint32_t MCLK_22M = 22579200U;
static constexpr uint32_t MCLK_24M = 24576000U;

Cs43131::Cs43131(MyIic &iic, const Cs43131Config &cfg)
    : m_iic(iic), m_cfg(cfg), m_volume_percent(cfg.default_volume_percent)
{
}

Cs43131::~Cs43131()
{
    deinit();
}

esp_err_t Cs43131::readReg(uint32_t reg, uint8_t *value)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr && value != nullptr, ESP_ERR_INVALID_STATE, TAG, "I2C 设备未就绪");
    uint8_t map[4] = {
        static_cast<uint8_t>((reg >> 16) & 0xFF),
        static_cast<uint8_t>((reg >> 8) & 0xFF),
        static_cast<uint8_t>(reg & 0xFF),
        0x00,
    };
    return i2c_master_transmit_receive(m_dev, map, sizeof(map), value, 1, static_cast<int>(m_cfg.timeout_ms));
}

esp_err_t Cs43131::writeReg(uint32_t reg, uint8_t value)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "I2C 设备未就绪");
    uint8_t data[5] = {
        static_cast<uint8_t>((reg >> 16) & 0xFF),
        static_cast<uint8_t>((reg >> 8) & 0xFF),
        static_cast<uint8_t>(reg & 0xFF),
        0x00,
        value,
    };
    return i2c_master_transmit(m_dev, data, sizeof(data), static_cast<int>(m_cfg.timeout_ms));
}

esp_err_t Cs43131::modifyReg(uint32_t reg, uint8_t mask, uint8_t bits)
{
    uint8_t old_val = 0;
    ESP_RETURN_ON_ERROR(readReg(reg, &old_val), TAG, "读寄存器 0x%05X 失败", static_cast<unsigned>(reg));
    return writeReg(reg, static_cast<uint8_t>((old_val & ~mask) | (bits & mask)));
}

uint8_t Cs43131::directClockReg() const
{
    /* MCLK_SRC_SEL=00（直接 MCLK/XTAL）；MCLK_INT=1 表示 22.5792MHz，=0 表示 24.576MHz */
    return (m_cfg.mclk_freq_hz == MCLK_22M) ? 0x04 : 0x00;
}

uint8_t Cs43131::rcoClockReg() const
{
    /* MCLK_SRC_SEL=10（RCO 过渡时钟），保持 bit2 与目标晶振频率档位一致 */
    return static_cast<uint8_t>(directClockReg() | 0x02);
}

esp_err_t Cs43131::waitIrq1(uint8_t mask, uint32_t timeout_ms, uint8_t *observed)
{
    const uint32_t step_ms = 2;
    uint32_t waited = 0;
    while (waited <= timeout_ms) {
        uint8_t v = 0;
        ESP_RETURN_ON_ERROR(readReg(REG_IRQ1, &v), TAG, "读 IRQ1 失败");
        if (observed != nullptr) {
            *observed = v;
        }
        if (mask != 0 && (v & mask) != 0) {
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(step_ms));
        waited += step_ms;
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t Cs43131::init()
{
    if (m_inited) {
        return ESP_OK;
    }
    if (m_dev != nullptr) {
        /* 上次 init 半途失败遗留的句柄先移除，保证重试不泄漏 I2C 设备槽位 */
        (void)i2c_master_bus_rm_device(m_dev);
        m_dev = nullptr;
    }
    ESP_RETURN_ON_FALSE(m_cfg.rst_io != GPIO_NUM_NC, ESP_ERR_INVALID_ARG, TAG, "rst_io 未配置");
    ESP_RETURN_ON_FALSE(m_cfg.mclk_freq_hz == MCLK_22M || m_cfg.mclk_freq_hz == MCLK_24M,
                        ESP_ERR_INVALID_ARG, TAG, "mclk_freq_hz 仅支持 22579200 或 24576000");
    ESP_RETURN_ON_FALSE(m_iic.inited(), ESP_ERR_INVALID_STATE, TAG, "音频 I2C 总线尚未初始化");

    /* 步骤 1: 硬复位（tPUD >=1.5ms） */
    gpio_config_t rst_cfg = {};
    rst_cfg.pin_bit_mask = (1ULL << static_cast<int>(m_cfg.rst_io));
    rst_cfg.mode = GPIO_MODE_OUTPUT;
    rst_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    rst_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    rst_cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_RETURN_ON_ERROR(gpio_config(&rst_cfg), TAG, "RST GPIO 配置失败");
    ESP_RETURN_ON_ERROR(gpio_set_level(m_cfg.rst_io, 0), TAG, "RST 拉低失败");
    vTaskDelay(pdMS_TO_TICKS(5));
    ESP_RETURN_ON_ERROR(gpio_set_level(m_cfg.rst_io, 1), TAG, "RST 拉高失败");
    vTaskDelay(pdMS_TO_TICKS(5));

    /* 步骤 2: ADR 脚决定地址 0x30~0x33，逐个探测并读 ID 校验 */
    bool found = false;
    for (uint8_t addr = 0x30; addr <= 0x33; ++addr) {
        i2c_master_dev_handle_t dev = nullptr;
        esp_err_t ret = m_iic.addDevice(addr, &dev, m_cfg.scl_hz);
        if (ret != ESP_OK) {
            continue;
        }
        m_dev = dev;
        uint8_t id0 = 0, id1 = 0, id2 = 0;
        const esp_err_t r0 = readReg(REG_ID0, &id0);
        const esp_err_t r1 = readReg(REG_ID1, &id1);
        const esp_err_t r2 = readReg(REG_ID2, &id2);
        if (r0 == ESP_OK && r1 == ESP_OK && r2 == ESP_OK &&
            id0 == 0x43 && id1 == 0x13 && (id2 & 0xF0) == 0x10) {
            m_addr = addr;
            ESP_LOGI(TAG, "找到 CS43131 @0x%02X, ID=%02X %02X %02X", addr, id0, id1, id2);
            found = true;
            break;
        }
        (void)i2c_master_bus_rm_device(m_dev);
        m_dev = nullptr;
    }
    if (!found) {
        ESP_LOGE(TAG, "未找到 CS43131（0x30~0x33 均无正确 ID），检查 ALDO1=1.8V、ESP_LDO_V04=1.8V 与上拉");
        return ESP_ERR_NOT_FOUND;
    }

    /* 步骤 3: 初始静音并切到 RCO 过渡时钟 */
    ESP_RETURN_ON_ERROR(writeReg(REG_PCM_CTRL, 0xEF), TAG, "初始软静音失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_CLOCK, rcoClockReg()), TAG, "切 RCO 失败");
    vTaskDelay(pdMS_TO_TICKS(2));

    /* 步骤 4: 板上无源晶振上电：设 XTAL_IBIAS → 清 PDN_XTAL → 等 XTAL_READY → 切直接 XTAL */
    if (m_cfg.xtal_is_crystal) {
        ESP_RETURN_ON_ERROR(writeReg(REG_XTAL_BIAS, m_cfg.xtal_bias_reg), TAG, "写 XTAL_IBIAS 失败");
        uint8_t dummy = 0;
        (void)readReg(REG_IRQ1, &dummy); /* 清历史中断位 */
        ESP_RETURN_ON_ERROR(modifyReg(REG_POWER, PWR_PDN_XTAL, 0x00), TAG, "开启 XTAL 失败");

        uint8_t irq = 0;
        const uint32_t start_wait = pdTICKS_TO_MS(xTaskGetTickCount());
        const uint32_t step_ms = 1;
        uint32_t elapsed = 0;
        bool ready = false;
        while (elapsed <= m_cfg.xtal_ready_timeout_ms) {
            ESP_RETURN_ON_ERROR(readReg(REG_IRQ1, &irq), TAG, "轮询 XTAL_READY 失败");
            if (irq & IRQ1_XTAL_READY) {
                ready = true;
                break;
            }
            if (irq & IRQ1_XTAL_ERROR) {
                ESP_LOGE(TAG, "晶振起振报错（XTAL_ERROR_INT=1, 0xF0000=0x%02X）：检查晶振负载电容/偏流/频率",
                         irq);
                return ESP_ERR_INVALID_RESPONSE;
            }
            vTaskDelay(pdMS_TO_TICKS(step_ms));
            elapsed = pdTICKS_TO_MS(xTaskGetTickCount()) - start_wait;
        }
        if (!ready) {
            ESP_LOGE(TAG, "晶振 %u ms 内未就绪（检查 0x20052 偏流或 mclk_freq_hz 设置）",
                     static_cast<unsigned>(m_cfg.xtal_ready_timeout_ms));
            return ESP_ERR_TIMEOUT;
        }
        m_xtal_ready = true;
        ESP_LOGI(TAG, "板上晶振起振就绪");
    } else {
        ESP_LOGI(TAG, "按外部时钟直送 XTI 配置（不开 XTAL 振荡器）");
    }

    ESP_RETURN_ON_ERROR(writeReg(REG_CLOCK, directClockReg()), TAG, "切 XTAL 时钟源失败");
    vTaskDelay(pdMS_TO_TICKS(2)); /* 手册要求切换 MCLK_SRC_SEL 后至少 150us 再发起后续事务 */

    /* 步骤 5: 耳机插入检测（手册 4.5.1.4 去抖流程 + 官方推荐 0x04/0xC4 参数；本板耳机座未插时引脚为低电平，需 hp_detect_invert=true） */
    if (m_cfg.enable_hp_detect) {
        ESP_RETURN_ON_ERROR(writeReg(REG_MASK1, 0x9F), TAG, "HP MASK1 配置失败");
        ESP_RETURN_ON_ERROR(writeReg(REG_HP_DETECT, static_cast<uint8_t>(0x04 | (m_cfg.hp_detect_invert ? 0x20 : 0))), TAG, "HP DBC 配置失败");
        ESP_RETURN_ON_ERROR(writeReg(REG_HP_DETECT, static_cast<uint8_t>(0xC4 | (m_cfg.hp_detect_invert ? 0x20 : 0))), TAG, "HP CTRL 使能失败");
    }

    ESP_RETURN_ON_ERROR(writeVolumeRegs(m_volume_percent), TAG, "初始化音量失败");
    m_inited = true;
    ESP_LOGI(TAG, "CS43131 初始化完成: MCLK=%uHz, XTAL ready=%d, ASP %s",
             static_cast<unsigned>(m_cfg.mclk_freq_hz), m_xtal_ready ? 1 : 0,
             m_cfg.asp_master ? "master" : "slave");
    return ESP_OK;
}

void Cs43131::deinit()
{
    if (m_dev != nullptr) {
        if (m_playing || m_prepared) {
            (void)stop();
        }
        (void)i2c_master_bus_rm_device(m_dev);
        m_dev = nullptr;
    }
    m_inited = false;
    m_prepared = false;
    m_playing = false;
}

esp_err_t Cs43131::writeVolumeRegs(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    /* 百分比映射到 0~-60dB：0.5dB/码 → attenuation = (100-p)*120/100；0 用最大衰减配合数字静音 */
    const uint8_t atten = percent ? static_cast<uint8_t>(((100 - percent) * 120 + 50) / 100) : 255;
    ESP_RETURN_ON_ERROR(writeReg(REG_VOL_A, atten), TAG, "写音量 A 失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_VOL_B, atten), TAG, "写音量 B 失败");
    return ESP_OK;
}

esp_err_t Cs43131::setVolume(uint8_t percent, bool mute)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "未初始化");
    if (percent > 100) {
        percent = 100;
    }
    m_volume_percent = percent;
    ESP_RETURN_ON_ERROR(writeVolumeRegs(percent), TAG, "写音量失败");
    /* PCM_MUTE_A/B 位（0x90003 bit0/bit1）：3=双声道静音，0=按软斜坡取消静音 */
    return modifyReg(REG_PCM_CTRL, PCM_MUTE_BITS, (mute || percent == 0) ? 3 : 0);
}

bool Cs43131::isSampleRateSupported(uint32_t sample_rate_hz)
{
    switch (sample_rate_hz) {
    case 32000:
    case 44100:
    case 48000:
    case 88200:
    case 96000:
    case 176400:
    case 192000:
        return true;
    default:
        return false;
    }
}

/* 24.576MHz XTAL 作参考，小数 PLL 输出 22.5792MHz（DS1155F2 Table 4-4 第 2 行，MCLK_SRC_SEL=01、MCLK_INT=1） */
esp_err_t Cs43131::startInternalPll221m()
{
    /* 先确保系统不在 PLL 上（prepare 已切 RCO，调用方若从播放态切入需先切 RCO） */
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_START, 0x00), TAG, "停旧 PLL 失败");
    ESP_RETURN_ON_ERROR(modifyReg(REG_POWER, PWR_PDN_PLL, 0x00), TAG, "PLL 模块上电失败（保留 PDN_XTAL 不动）");
    vTaskDelay(pdMS_TO_TICKS(1));

    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_REF_PREDIV, 0x03), TAG, "PLL 预分频 8 失败");     /* 24.576M / 8 = 3.072M */
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_OUT_DIV, 0x0A), TAG, "PLL 输出分频 10 失败");      /* 偶数 /10 */
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_FRAC0, 0x00), TAG, "PLL_FRAC0 失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_FRAC1, 0x00), TAG, "PLL_FRAC1 失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_FRAC2, 0x80), TAG, "PLL_FRAC2 失败");              /* FRAC = 0x800000 */
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_DIV_INT, 0x49), TAG, "PLL_DIV_INT 失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_MODE, 0x01), TAG, "PLL_MODE 500/512 失败");

    uint8_t dummy = 0;
    (void)readReg(REG_IRQ1, &dummy); /* 清历史中断位 */
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_CAL_RATIO, 0x76), TAG, "PLL_CAL_RATIO=118 失败"); /* 118 = 0x76 */
    ESP_RETURN_ON_ERROR(modifyReg(REG_MASK1, IRQ1_PLL_READY | IRQ1_PLL_ERROR, 0x00), TAG, "打开 PLL 中断状态失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_PLL_START, 0x01), TAG, "PLL_START 失败");

    const uint32_t start_ms = static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    while (static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS) - start_ms < 50U) {
        uint8_t irq = 0;
        ESP_RETURN_ON_ERROR(readReg(REG_IRQ1, &irq), TAG, "读 PLL 状态失败");
        if (irq & IRQ1_PLL_ERROR) {
            ESP_LOGE(TAG, "PLL 报错 (IRQ1=0x%02X)，检查晶振参考频率与 PLL 参数", irq);
            (void)writeReg(REG_PLL_START, 0x00);
            (void)modifyReg(REG_POWER, PWR_PDN_PLL, PWR_PDN_PLL);
            return ESP_ERR_INVALID_RESPONSE;
        }
        if (irq & IRQ1_PLL_READY) {
            m_pll_active = true;
            ESP_LOGI(TAG, "内部小数 PLL 就绪：24.576MHz XTAL -> 22.5792MHz PLL_OUT");
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    (void)writeReg(REG_PLL_START, 0x00);
    (void)modifyReg(REG_POWER, PWR_PDN_PLL, PWR_PDN_PLL);
    ESP_LOGE(TAG, "PLL 50ms 内未就绪");
    return ESP_ERR_TIMEOUT;
}

esp_err_t Cs43131::stopInternalPll()
{
    if (m_dev == nullptr) {
        m_pll_active = false;
        return ESP_OK;
    }
    esp_err_t ret = writeReg(REG_PLL_START, 0x00);
    if (modifyReg(REG_POWER, PWR_PDN_PLL, PWR_PDN_PLL) != ESP_OK && ret == ESP_OK) {
        ret = ESP_FAIL;
    }
    m_pll_active = false;
    return ret;
}

esp_err_t Cs43131::prepare(uint32_t sample_rate_hz)
{
    ESP_RETURN_ON_FALSE(m_inited && m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "未初始化");
    ESP_RETURN_ON_FALSE(!m_playing, ESP_ERR_INVALID_STATE, TAG, "播放中请先 stop()");

    uint8_t code = 0;
    uint8_t denom = 0;
    bool family44 = false;
    switch (sample_rate_hz) {
    case 32000:  code = 0; denom = 12; break;
    case 44100:  code = 1; denom = 8; family44 = true; break;
    case 48000:  code = 2; denom = 8; break;
    case 88200:  code = 3; denom = 4; family44 = true; break;
    case 96000:  code = 4; denom = 4; break;
    case 176400: code = 5; denom = 2; family44 = true; break;
    case 192000: code = 6; denom = 2; break;
    default:
        ESP_LOGE(TAG, "不支持的采样率 %u Hz", static_cast<unsigned>(sample_rate_hz));
        return ESP_ERR_NOT_SUPPORTED;
    }

    /* 44.1k 家族：22.5792MHz 晶振直接 XTAL；24.576MHz 晶振经内置小数 PLL 合成 22.5792MHz。
     * 32/48k 家族：需 24.576MHz XTAL 直出（保持原有行为不变）。 */
    const bool use_pll = family44 && (m_cfg.mclk_freq_hz == MCLK_24M);
    if (!family44 && m_cfg.mclk_freq_hz != MCLK_24M) {
        ESP_LOGE(TAG, "采样率 %u 与晶振 %u Hz 不匹配（32/48k 家族需 24.576MHz 晶振）",
                 static_cast<unsigned>(sample_rate_hz), static_cast<unsigned>(m_cfg.mclk_freq_hz));
        return ESP_ERR_NOT_SUPPORTED;
    }
    const uint8_t target_clock = use_pll ? 0x05 : directClockReg(); /* 0x05 = PLL 源 + MCLK_INT(22.5792M)=1 */

    /* 配置过程中切回 RCO，避免改比率寄存器时时钟不稳 */
    ESP_RETURN_ON_ERROR(writeReg(REG_PCM_CTRL, 0xEF), TAG, "prepare 静音失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_CLOCK, rcoClockReg()), TAG, "prepare 切 RCO 失败");
    vTaskDelay(pdMS_TO_TICKS(2));

    ESP_RETURN_ON_ERROR(writeReg(REG_ASP_SPRATE, code), TAG, "写 ASP_SPRATE 失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_SPSIZE, 0x04), TAG, "写 SPSIZE 失败"); /* ASP=00 32bit slot */
    /* ASP 比率/分频参数（手册 Example 5-14 参考序列） */
    ESP_RETURN_ON_ERROR(writeReg(0x40010, 1), TAG, "比率配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40011, 0), TAG, "比率配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40012, denom), TAG, "分母配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40013, 0), TAG, "分母配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40014, 31), TAG, "比率配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40015, 0), TAG, "比率配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40016, 63), TAG, "比率配置");
    ESP_RETURN_ON_ERROR(writeReg(0x40017, 0), TAG, "比率配置");

    ESP_RETURN_ON_ERROR(writeReg(REG_ASP_CLK_CFG, m_cfg.asp_master ? 0x1C : 0x0C), TAG, "写 ASP 主从配置失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_ASP_FRAME, 0x0A), TAG, "写 ASP 帧格式失败"); /* Philips 50/50, 1 SCLK delay */

    ESP_RETURN_ON_ERROR(writeReg(0x50000, 0x00), TAG, "通道 1 起始 SCLK");
    ESP_RETURN_ON_ERROR(writeReg(0x50001, 0x00), TAG, "通道 2 起始 SCLK");
    ESP_RETURN_ON_ERROR(writeReg(0x5000A, 0x07), TAG, "通道 1 使能");
    ESP_RETURN_ON_ERROR(writeReg(0x5000B, 0x0F), TAG, "通道 2 使能");

    ESP_RETURN_ON_ERROR(writeReg(REG_PCM_FILTER, 0x02), TAG, "PCM 滤波器配置");
    ESP_RETURN_ON_ERROR(writeReg(REG_PCM_CTRL2, 0x00), TAG, "PCM 通道映射配置");
    ESP_RETURN_ON_ERROR(writeVolumeRegs(m_volume_percent), TAG, "音量预置失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_CLASS_H, 0x1E), TAG, "Class H 配置");
    ESP_RETURN_ON_ERROR(writeReg(REG_HP_CTRL, 0x30), TAG, "HP 控制配置");
    ESP_RETURN_ON_ERROR(writeReg(REG_POP_FREE, 0x99), TAG, "pop-free 配置 1");
    ESP_RETURN_ON_ERROR(writeReg(REG_HP_POP, 0x20), TAG, "pop-free 配置 2");

    /* 仅清 PDN_ASP 给接口上电（保留 PDN_XTAL 不动，避免关掉晶振！） */
    ESP_RETURN_ON_ERROR(modifyReg(REG_POWER, PWR_PDN_ASP, 0x00), TAG, "ASP 上电失败");

    if (use_pll) {
        ESP_RETURN_ON_ERROR(startInternalPll221m(), TAG, "启动内部小数 PLL 失败");
    }

    /* 切到目标 MCLK（直接 XTAL 或 PLL）并等待 >150us */
    ESP_RETURN_ON_ERROR(writeReg(REG_CLOCK, target_clock), TAG, "切换 MCLK 源失败");
    vTaskDelay(pdMS_TO_TICKS(2));

    if (!use_pll && m_pll_active) {
        /* 系统已切回直接 XTAL 后再停 PLL，避免断时钟 */
        (void)stopInternalPll();
    }

    m_sample_rate = sample_rate_hz;
    m_prepared = true;
    ESP_LOGI(TAG, "prepare 完成: Fs=%uHz, MCLK=%s, ASP %s Philips 32bit slot",
             static_cast<unsigned>(sample_rate_hz), use_pll ? "PLL 22.5792M" : "XTAL",
             m_cfg.asp_master ? "master" : "slave");
    return ESP_OK;
}

esp_err_t Cs43131::start()
{
    ESP_RETURN_ON_FALSE(m_inited && m_prepared, ESP_ERR_INVALID_STATE, TAG, "请先 init + prepare");
    /* Example 5-5：清 PDN_HP 上电耳放 → 等 >=12ms（取 15ms）→ 恢复 pop-free 默认 → 软斜坡开音 */
    ESP_RETURN_ON_ERROR(modifyReg(REG_POWER, PWR_PDN_HP, 0x00), TAG, "PDN_HP 清零失败");
    m_playing = true; /* 即使后续步骤报错，stop() 也会走完整下电序列 */
    vTaskDelay(pdMS_TO_TICKS(15));
    ESP_RETURN_ON_ERROR(writeReg(REG_HP_POP, 0x00), TAG, "恢复 HP_POP 失败");
    ESP_RETURN_ON_ERROR(writeReg(REG_POP_FREE, 0x00), TAG, "恢复 POP_FREE 失败");
    ESP_RETURN_ON_ERROR(setVolume(m_volume_percent, false), TAG, "取消静音失败");
    ESP_LOGI(TAG, "耳机功放输出已开启，音量=%u%%", static_cast<unsigned>(m_volume_percent));
    return ESP_OK;
}

esp_err_t Cs43131::stop()
{
    if (m_dev == nullptr) {
        return ESP_OK;
    }
    esp_err_t first = modifyReg(REG_PCM_CTRL, PCM_MUTE_BITS, 3);
    if (m_playing) {
        vTaskDelay(pdMS_TO_TICKS(150)); /* 软静音须在时钟仍运行时完成 */
        uint8_t discard = 0;
        (void)readReg(REG_IRQ1, &discard);
        if (modifyReg(REG_POWER, PWR_PDN_HP, PWR_PDN_HP) == ESP_OK) {
            uint8_t dummy = 0;
            const esp_err_t w = waitIrq1(0x01, 100, &dummy); /* PDN_DONE_INT */
            if (first == ESP_OK) {
                first = w;
            }
        }
        m_playing = false;
    }
    (void)modifyReg(REG_POWER, PWR_PDN_ASP, PWR_PDN_ASP);
    (void)writeReg(REG_POP_FREE, 0x00);
    (void)writeReg(REG_HP_POP, 0x00);
    /* 切回 RCO 作为空闲时钟（保持晶振振荡不关闭，避免下次重启晶振等待） */
    (void)writeReg(REG_CLOCK, rcoClockReg());
    if (m_pll_active) {
        (void)stopInternalPll(); /* 已在 RCO 下，停 PLL 不影响时钟输出 */
    }
    m_prepared = false;
    m_sample_rate = 0;
    return first;
}

esp_err_t Cs43131::headphonePresent(bool *present)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr && present != nullptr, ESP_ERR_INVALID_STATE, TAG, "未初始化或参数为空");
    if (!m_cfg.enable_hp_detect) {
        *present = false;
        return ESP_OK;
    }
    uint8_t hp = 0;
    ESP_RETURN_ON_ERROR(readReg(REG_HP_STATUS, &hp), TAG, "读 HP 状态失败");
    *present = (hp & 0x40) != 0;
    return ESP_OK;
}

esp_err_t Cs43131::readDiagnostics(uint8_t *irq1, uint8_t *asp_irq, bool *headphone_present)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "未初始化");
    uint8_t r1 = 0, r2 = 0, hp = 0;
    ESP_RETURN_ON_ERROR(readReg(REG_IRQ1, &r1), TAG, "读 IRQ1");
    ESP_RETURN_ON_ERROR(readReg(REG_IRQ2, &r2), TAG, "读 IRQ2");
    if (m_cfg.enable_hp_detect) {
        ESP_RETURN_ON_ERROR(readReg(REG_HP_STATUS, &hp), TAG, "读 HP 状态");
    }
    if (irq1 != nullptr) {
        *irq1 = r1;
    }
    if (asp_irq != nullptr) {
        *asp_irq = r2;
    }
    if (headphone_present != nullptr) {
        *headphone_present = (hp & 0x40) != 0; /* 手册 0xD0001 bit6：耳机插入去抖状态 */
    }
    return ESP_OK;
}
