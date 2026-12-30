#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "esp_err.h"
#include "my_iic.hpp"

/**
 * @brief CS43131 DAC 配置
 *
 * 板级接口（1.8V VL/VD 域，位于 VDDIO_6，访问前必须使能 ESP_LDO_V04=1.8V）：
 *   RST、SCL/SDA（I2C）、BCK/LRCK/SDIN（ASP 音频串口）。
 * MCLK 由板上晶振接在 XTI/XTO 之间提供，不占用 P4 的 MCLK 引脚。
 */
struct Cs43131Config {
    gpio_num_t rst_io = GPIO_NUM_NC;         /* DAC_RST，低有效硬复位 */
    uint32_t scl_hz = 100 * 1000;            /* 控制口 I2C 速率 */
    uint32_t timeout_ms = 100;               /* I2C 超时 */
    uint32_t mclk_freq_hz = 24576000;        /* 板上晶振频率：原理图 X5 为 24.576MHz（22579200 或 24576000 Hz） */
    bool xtal_is_crystal = true;             /* true=无源晶振（开 PDN_XTAL=0）；false=有源钟直送 XTI */
    uint8_t xtal_bias_reg = 0x06;            /* 晶振偏流 XTAL_IBIAS（0x20052，固定默认值不随 mclk_freq_hz 自动变：24.576M 用 0x06，22.5792M 需手动改 0x04） */
    uint32_t xtal_ready_timeout_ms = 20;     /* tXTAL_pup 典型上限 6.5ms，留裕量 */
    bool asp_master = false;                 /* false=CS43131 ASP 作 slave（P4 出 BCLK/LRCK）；true=DAC 作 master */
    bool enable_hp_detect = true;            /* 使能耳机插入检测（内部去抖） */
    bool hp_detect_invert = true;            /* HP_DETECT 极性反相：本板耳机座未插时引脚为低电平，须置 INV=1（实测验证） */
    uint8_t default_volume_percent = 50;     /* start() 默认音量百分比（0~100 映射 0~-60dB 衰减） */
};

/**
 * @brief CS43131 驱动（仅负责 I2C 控制、晶振/电源状态机与音量；PCM 数据由业务层通过 MyI2s TX 总线写出）
 */
class Cs43131 {
public:
    explicit Cs43131(MyIic &iic, const Cs43131Config &cfg = {});
    ~Cs43131();
    Cs43131(const Cs43131 &) = delete;
    Cs43131 &operator=(const Cs43131 &) = delete;

    /* 幂等：RST 硬复位 → 探测 0x30~0x33 并校验 ID(0x43,0x13,0x1x) → 启动晶振并切 MCLK 源 */
    esp_err_t init();
    void deinit();

    /* 配置采样率与 ASP slave 格式（Philips I2S 32-bit slot），保持耳机功放静音。
     * 24.576MHz 晶振下：32/48/96/192k 直用 XTAL，44.1/88.2/176.4k 自动用芯片内置小数 PLL 合成 22.5792MHz */
    esp_err_t prepare(uint32_t sample_rate_hz);
    static bool isSampleRateSupported(uint32_t sample_rate_hz);
    /* 打开耳机放大器并软解静音（调用前须保证 I2S TX 已启动提供 BCLK/LRCK） */
    esp_err_t start();
    /* 软静音并关闭耳机功放/ASP（保留 XTAL 振荡以便快速重启） */
    esp_err_t stop();
    esp_err_t setVolume(uint8_t percent, bool mute = false);

    /* 读取中断/状态快照（CS43131 中断状态为读后清除，用于诊断 ASP 错、LRCK 缺失、耳机插入） */
    esp_err_t readDiagnostics(uint8_t *irq1, uint8_t *asp_irq, bool *headphone_present);
    /* 只读耳机插入状态寄存器 0xD0001（不清中断位，可供 UI 周期轮询） */
    esp_err_t headphonePresent(bool *present);

    uint8_t i2cAddr() const { return m_addr; }
    uint32_t mclkFreq() const { return m_cfg.mclk_freq_hz; }
    bool xtalReady() const { return m_xtal_ready; }
    bool playing() const { return m_playing; }
    bool inited() const { return m_inited; }

private:
    esp_err_t readReg(uint32_t reg, uint8_t *value);
    esp_err_t writeReg(uint32_t reg, uint8_t value);
    esp_err_t modifyReg(uint32_t reg, uint8_t mask, uint8_t bits);
    esp_err_t waitIrq1(uint8_t mask, uint32_t timeout_ms, uint8_t *observed);
    uint8_t directClockReg() const;
    uint8_t rcoClockReg() const;
    esp_err_t startInternalPll221m();
    esp_err_t stopInternalPll();
    esp_err_t writeVolumeRegs(uint8_t percent);

    MyIic &m_iic;
    Cs43131Config m_cfg;
    i2c_master_dev_handle_t m_dev = nullptr;
    uint8_t m_addr = 0;
    uint8_t m_volume_percent = 50;
    uint32_t m_sample_rate = 0;
    bool m_xtal_ready = false;
    bool m_pll_active = false;
    bool m_prepared = false;
    bool m_playing = false;
    bool m_inited = false;
    static constexpr const char *TAG = "CS43131";
};
