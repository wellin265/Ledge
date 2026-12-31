/*
 * AXS15231B QSPI 屏驱动：经 MySpi 注入总线，不自行创建总线
 * 硬件：3.48 寸 172x640 TFT，QSPI 四线数据 + CS/RST/BL，RGB565（本屏 QSPI 实测仅输出 565）
 * 驱动使用官方 espressif/esp_lcd_axs15231b 2.1.x：QSPI 不发 RASET，只支持整屏顺序刷新
 * 初始化序列取自厂家示例 esp32s3-idf5-axs15231b-qspi-lvgl8/main/axs15231b_init_cmds.h
 */
#include "lcd.hpp"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_axs15231b.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "my_spi.hpp"

/* QSPI 参数写指令头（与官方驱动 tx_param 一致：0x02 opcode + 8bit 命令，32bit 命令相） */
static constexpr uint32_t kQspiCmdHeaderBase = (0x02u << 24);

static esp_err_t sendQspiParam(esp_lcd_panel_io_handle_t io, uint8_t cmd, const void *data, size_t size)
{
    const uint32_t header = kQspiCmdHeaderBase | (static_cast<uint32_t>(cmd) << 8);
    return esp_lcd_panel_io_tx_param(io, header, data, size);
}

/* 步骤 1: 屏厂 QSPI 寄存器配置序列（必须在睡眠态 SLPOUT 之前下发，结尾先不解开显示） */
static const axs15231b_lcd_init_cmd_t s_init_cmds[] = {
    {0xBB, (uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5A, 0xA5}, 8, 0},
    {0xCA, (uint8_t[]){0x21, 0x36, 0x00, 0x22}, 4, 0},
    {0xA0, (uint8_t[]){0x00, 0x30, 0x00, 0x02, 0x00, 0x00, 0x04, 0x3F, 0x20, 0x05, 0x3F, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00}, 17, 0},
    {0xA2, (uint8_t[]){0x30, 0x19, 0x60, 0x64, 0x9b, 0x22, 0x50, 0x80, 0xAC, 0x28, 0x7F, 0x7F, 0x7F, 0x20, 0xF8, 0x10, 0x02, 0xFF, 0xFF, 0xF0, 0x90, 0x01, 0x32, 0xA0, 0x91, 0xC0, 0x20, 0x7F, 0xFF, 0x00, 0x04}, 31, 0},
    {0xD0, (uint8_t[]){0x80, 0xAC, 0x21, 0x24, 0x08, 0x09, 0x10, 0x01, 0x80, 0x12, 0xC2, 0x00, 0x22, 0x22, 0xAA, 0x03, 0x10, 0x12, 0x40, 0x14, 0x1E, 0x51, 0x15, 0x00, 0x40, 0x10, 0x00, 0x03, 0x7D, 0x12}, 30, 0},
    {0xA3, (uint8_t[]){0xA0, 0x06, 0xA9, 0x00, 0x08, 0x02, 0x0A, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x55, 0x55}, 22, 0},
    {0xC1, (uint8_t[]){0x31, 0x04, 0x02, 0x02, 0x71, 0x05, 0x24, 0x55, 0x02, 0x00, 0x41, 0x01, 0x53, 0xFF, 0xFF, 0xFF, 0x4F, 0x52, 0x00, 0x4F, 0x52, 0x00, 0x45, 0x3B, 0x0B, 0x02, 0x0D, 0x00, 0xFF, 0x40}, 30, 0},
    {0xC3, (uint8_t[]){0x00, 0x00, 0x00, 0x50, 0x03, 0x00, 0x00, 0x00, 0x01, 0x80, 0x01}, 11, 0},
    {0xC4, (uint8_t[]){0x00, 0x24, 0x33, 0x80, 0x11, 0xea, 0x64, 0x32, 0xC8, 0x64, 0xC8, 0x32, 0x90, 0x90, 0x11, 0x06, 0xDC, 0xFA, 0x00, 0x00, 0x80, 0xFE, 0x10, 0x10, 0x00, 0x0A, 0x0A, 0x44, 0x50}, 29, 0},
    {0xC5, (uint8_t[]){0x18, 0x00, 0x00, 0x03, 0xFE, 0x08, 0x68, 0x30, 0x10, 0x10, 0x88, 0xDE, 0x0D, 0x08, 0x0F, 0x0F, 0x01, 0x08, 0x68, 0x30, 0x10, 0x10, 0x00}, 23, 0},
    {0xC6, (uint8_t[]){0x05, 0x0A, 0x05, 0x0A, 0x00, 0xE0, 0x2E, 0x0B, 0x12, 0x22, 0x12, 0x22, 0x01, 0x00, 0x00, 0x02, 0x6A, 0x18, 0xC8, 0x22}, 20, 0},
    {0xC7, (uint8_t[]){0x50, 0x36, 0x28, 0x00, 0xa2, 0x80, 0x8f, 0x00, 0x80, 0xff, 0x07, 0x11, 0x9c, 0x6f, 0xff, 0x24, 0x0c, 0x0d, 0x0e, 0x0f}, 20, 0},
    {0xC9, (uint8_t[]){0x33, 0x44, 0x44, 0x01}, 4, 0},
    {0xCF, (uint8_t[]){0x2C, 0x1E, 0x88, 0x58, 0x13, 0x18, 0x56, 0x18, 0x1E, 0x68, 0xF8, 0x00, 0x66, 0x0d, 0x22, 0xC4, 0x0C, 0x77, 0x22, 0x44, 0xAA, 0x55, 0x04, 0x04, 0x12, 0xA0, 0x08}, 27, 0},
    {0xD5, (uint8_t[]){0x50, 0x60, 0x8a, 0x00, 0x35, 0x04, 0x71, 0x02, 0x03, 0x03, 0x03, 0x00, 0x04, 0x02, 0x13, 0x46, 0x03, 0x03, 0x03, 0x03, 0x86, 0x00, 0x00, 0x00, 0x80, 0x52, 0x7c, 0x00, 0x00, 0x00}, 30, 0},
    {0xD6, (uint8_t[]){0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE, 0x00, 0x00, 0x01, 0x83, 0x03, 0x03, 0x33, 0x03, 0x03, 0x33, 0x3F, 0x03, 0x03, 0x03, 0x20, 0x20, 0x00, 0x24, 0x51, 0x23, 0x01, 0x00}, 30, 0},
    {0xD7, (uint8_t[]){0x18, 0x1A, 0x1B, 0x1F, 0x0A, 0x08, 0x0E, 0x0C, 0x00, 0x1F, 0x1d, 0x1F, 0x50, 0x60, 0x04, 0x00, 0x1f, 0x1F, 0x1F}, 19, 0},
    {0xD8, (uint8_t[]){0x18, 0x1A, 0x1B, 0x1f, 0x0B, 0x09, 0x0F, 0x0D, 0x01, 0x1F, 0x1d, 0x1F}, 12, 0},
    {0xD9, (uint8_t[]){0x0F, 0x09, 0x0B, 0x1F, 0x18, 0x19, 0x1F, 0x01, 0x1E, 0x1d, 0x1F}, 11, 0},
    {0xDD, (uint8_t[]){0x0E, 0x08, 0x0A, 0x1F, 0x18, 0x19, 0x1F, 0x00, 0x1E, 0x1A, 0x1F}, 11, 0},
    {0xDF, (uint8_t[]){0x44, 0x33, 0x4B, 0x69, 0x00, 0x0A, 0x02, 0x90}, 8, 0},
    {0xE0, (uint8_t[]){0x35, 0x08, 0x19, 0x1c, 0x0c, 0x09, 0x13, 0x2a, 0x54, 0x21, 0x0b, 0x15, 0x13, 0x25, 0x27, 0x08, 0x00}, 17, 0},
    {0xE1, (uint8_t[]){0x3e, 0x08, 0x19, 0x1c, 0x0c, 0x08, 0x13, 0x2a, 0x54, 0x21, 0x0b, 0x14, 0x13, 0x26, 0x27, 0x08, 0x0f}, 17, 0},
    {0xE2, (uint8_t[]){0x19, 0x20, 0x0A, 0x11, 0x09, 0x06, 0x11, 0x25, 0xD4, 0x22, 0x0B, 0x13, 0x12, 0x2D, 0x32, 0x2f, 0x03}, 17, 0},
    {0xE3, (uint8_t[]){0x38, 0x20, 0x0A, 0x11, 0x09, 0x06, 0x11, 0x25, 0xC4, 0x21, 0x0A, 0x12, 0x11, 0x2C, 0x32, 0x2f, 0x27}, 17, 0},
    {0xE4, (uint8_t[]){0x19, 0x20, 0x0D, 0x14, 0x0D, 0x08, 0x12, 0x2A, 0xD4, 0x26, 0x0E, 0x15, 0x13, 0x34, 0x39, 0x2f, 0x03}, 17, 0},
    {0xE5, (uint8_t[]){0x38, 0x20, 0x0D, 0x13, 0x0D, 0x07, 0x12, 0x29, 0xC4, 0x25, 0x0D, 0x15, 0x12, 0x33, 0x39, 0x2f, 0x27}, 17, 0},
    {0xBB, (uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 8, 0},
    {0x13, (uint8_t[]){0x00}, 0, 0}, /* 0x13 Normal Mode On（屏厂默认序列项） */
};

Lcd::Lcd(MySpi &spi, const LcdConfig &cfg) : m_spi(spi), m_cfg(cfg)
{
}

Lcd::~Lcd()
{
    /* 步骤 1: 先释放 panel，再释放 panel IO（IO 在 init 中独立创建） */
    if (m_panel != nullptr) {
        esp_lcd_panel_del(m_panel);
        m_panel = nullptr;
    }
    if (m_io != nullptr) {
        esp_lcd_panel_io_del(m_io);
        m_io = nullptr;
    }
}

esp_err_t Lcd::init()
{
    /* 步骤 1: 幂等与参数校验 */
    if (m_panel != nullptr) {
        return ESP_OK;
    }
    if (m_cfg.width == 0 || m_cfg.height == 0 ||
        (m_cfg.bits_per_pixel != 16 && m_cfg.bits_per_pixel != 18)) {
        ESP_LOGE(TAG, "分辨率或位宽配置非法（官方驱动支持 16=RGB565、18=RGB666；本屏 QSPI 实测仅 16 可用）");
        return ESP_ERR_INVALID_ARG;
    }
    if (m_cfg.cs_io == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "LCD_CS 未配置，业务层必须传入实际引脚");
        return ESP_ERR_INVALID_ARG;
    }
    if (!m_spi.initialized()) {
        ESP_LOGE(TAG, "QSPI 总线尚未初始化");
        return ESP_ERR_INVALID_STATE;
    }

    /* 步骤 2: 背光先置熄灭态，避免初始化期间花屏 */
    if (m_cfg.backlight_io != GPIO_NUM_NC) {
        /* 释放 app_main 早期预拉低时的普通 GPIO 占用标记，避免 LEDC 注册冲突告警 */
        gpio_reset_pin(m_cfg.backlight_io);
        if (m_cfg.backlight_pwm) {
            ESP_RETURN_ON_ERROR(initBacklightPwm(), TAG, "背光 PWM 初始化失败");
        } else {
            gpio_config_t bl_cfg = {};
            bl_cfg.pin_bit_mask = 1ULL << m_cfg.backlight_io;
            bl_cfg.mode = GPIO_MODE_OUTPUT;
            bl_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
            bl_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
            bl_cfg.intr_type = GPIO_INTR_DISABLE;
            ESP_ERROR_CHECK(gpio_config(&bl_cfg));
            ESP_ERROR_CHECK(gpio_set_level(m_cfg.backlight_io, !m_cfg.backlight_on_level));
        }
    }

    /* 步骤 3: 创建 IO 前先保持硬复位低电平（app_main 已配置为输出并拉低，此处维持即可），
       隔离 SPI 设备/CS 挂载期间可能的毛刺，且不重复申请 GPIO 占用标记 */
    if (m_cfg.reset_io != GPIO_NUM_NC) {
        ESP_ERROR_CHECK(gpio_set_level(m_cfg.reset_io, 0));
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    /* 步骤 4: 在已初始化的 QSPI 总线上创建面板 IO（命令 32bit，参数 8bit，四线模式） */
    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.cs_gpio_num = m_cfg.cs_io;
    io_cfg.dc_gpio_num = GPIO_NUM_NC; /* QSPI 无 DC 线，命令/数据靠 32bit opcode 区分 */
    io_cfg.spi_mode = m_cfg.spi_mode;
    io_cfg.pclk_hz = m_cfg.pclk_hz;
    io_cfg.trans_queue_depth = m_cfg.trans_queue_depth;
    io_cfg.lcd_cmd_bits = 32;
    io_cfg.lcd_param_bits = 8;
    io_cfg.flags.quad_mode = true;
    io_cfg.flags.psram_dma_direct = true; /* 整屏影子帧在 PSRAM，QSPI DMA 直接读，避免分配内部 bounce buffer */
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(m_spi.host()), &io_cfg, &m_io));

    /* 释放 RST 引脚先前的普通 GPIO 占用标记，交由面板驱动重新配置 */
    if (m_cfg.reset_io != GPIO_NUM_NC) {
        gpio_reset_pin(m_cfg.reset_io);
    }

    /* 步骤 5: 创建 AXS15231B 面板句柄（只用其 draw_bitmap 的整帧 QSPI 通道，不走默认 init 顺序） */
    axs15231b_vendor_config_t vendor_cfg = {};
    vendor_cfg.init_cmds = s_init_cmds;
    vendor_cfg.init_cmds_size = sizeof(s_init_cmds) / sizeof(s_init_cmds[0]);
    vendor_cfg.flags.use_qspi_interface = 1;

    esp_lcd_panel_dev_config_t dev_cfg = {};
    dev_cfg.reset_gpio_num = m_cfg.reset_io;
    dev_cfg.rgb_ele_order = m_cfg.rgb_order;
    dev_cfg.bits_per_pixel = m_cfg.bits_per_pixel;
    dev_cfg.vendor_config = &vendor_cfg;
    ESP_ERROR_CHECK(esp_lcd_new_panel_axs15231b(m_io, &dev_cfg, &m_panel));

    /* 步骤 6: 充分的冷启动硬复位 + 软复位，保证电源与内部振荡器稳定后再配置寄存器 */
    if (m_cfg.reset_io != GPIO_NUM_NC) {
        ESP_ERROR_CHECK(gpio_set_level(m_cfg.reset_io, 0));
        vTaskDelay(pdMS_TO_TICKS(20));
        ESP_ERROR_CHECK(gpio_set_level(m_cfg.reset_io, 1));
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    ESP_RETURN_ON_ERROR(sendQspiParam(m_io, LCD_CMD_SWRESET, nullptr, 0), TAG, "SWRESET failed");
    vTaskDelay(pdMS_TO_TICKS(120));

    /* 步骤 7: 严格在睡眠态下发 0xBB 厂商电源/时钟/Gamma 序列，再退出睡眠（SLPOUT）。
       官方 esp_lcd_panel_init() 会先 SLPOUT 再发厂商序列，冷上电（POR）下电源/时钟未按厂家顺序锁存，
       而热复位面板处于热态所以容错——这正是冷上电花屏、软复位正常的核心差异。 */
    for (size_t i = 0; i < sizeof(s_init_cmds) / sizeof(s_init_cmds[0]); ++i) {
        ESP_RETURN_ON_ERROR(sendQspiParam(m_io, s_init_cmds[i].cmd, s_init_cmds[i].data,
                                          s_init_cmds[i].data_bytes), TAG, "init cmd failed");
        if (s_init_cmds[i].delay_ms > 0) {
            vTaskDelay(pdMS_TO_TICKS(s_init_cmds[i].delay_ms));
        }
    }
    ESP_RETURN_ON_ERROR(sendQspiParam(m_io, 0x11, nullptr, 0), TAG, "SLPOUT failed");
    vTaskDelay(pdMS_TO_TICKS(200));

    const uint8_t colmod_val = 0x55; /* RGB565 16bit（本屏 QSPI 实测仅 16bit 可用） */
    ESP_RETURN_ON_ERROR(sendQspiParam(m_io, LCD_CMD_COLMOD, &colmod_val, 1), TAG, "COLMOD failed");
    const uint8_t madctl_val = (m_cfg.rgb_order == LCD_RGB_ELEMENT_ORDER_BGR) ? LCD_CMD_BGR_BIT : 0x00;
    ESP_RETURN_ON_ERROR(sendQspiParam(m_io, LCD_CMD_MADCTL, &madctl_val, 1), TAG, "MADCTL failed");

    /* 步骤 8: 开显示（0x29）前先写一帧全黑 GRAM 归位并清掉冷上电随机显存。
       遵循 QSPI 协议约束：不发送 RASET，只通过 y_start=0 的整屏 draw_bitmap 触发 RAMWR 从头连续写入。 */
    const size_t frame_bytes = static_cast<size_t>(m_cfg.width) * m_cfg.height * 2U;
    void *black_fb = heap_caps_calloc(1, frame_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (black_fb != nullptr) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(m_panel, 0, 0, m_cfg.width, m_cfg.height, black_fb),
                            TAG, "black frame draw failed");
        vTaskDelay(pdMS_TO_TICKS(150)); /* 50MHz QSPI 整帧约 9ms，留足裕量确保 DMA 读完再释放临时缓冲 */
        heap_caps_free(black_fb);
    } else {
        ESP_LOGW(TAG, "临时黑帧缓冲分配失败，跳过预刷黑帧");
    }

    /* 初始化末尾直接开显示（0x29），后续 LVGL 按原厂整屏方式连续刷新 */
    ESP_RETURN_ON_ERROR(sendQspiParam(m_io, 0x29, nullptr, 0), TAG, "DISPON failed");
    vTaskDelay(pdMS_TO_TICKS(200));

    ESP_LOGI(TAG, "AXS15231B 初始化完成 %ux%u, %ubit, QSPI %u kHz (厂商序列先于SLPOUT+预刷黑帧)",
             m_cfg.width, m_cfg.height, m_cfg.bits_per_pixel, static_cast<unsigned>(m_cfg.pclk_hz / 1000));
    return ESP_OK;
}

esp_err_t Lcd::initBacklightPwm()
{
    /* 步骤 1: 配置 LEDC 定时器（自动选时钟源，10bit 分辨率、20kHz） */
    ledc_timer_config_t timer_cfg = {};
    timer_cfg.speed_mode = LEDC_LOW_SPEED_MODE;
    timer_cfg.duty_resolution = m_cfg.backlight_ledc_bits;
    timer_cfg.timer_num = m_cfg.backlight_ledc_timer;
    timer_cfg.freq_hz = m_cfg.backlight_pwm_hz;
    timer_cfg.clk_cfg = LEDC_AUTO_CLK;
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer_cfg), TAG, "背光 PWM 定时器配置失败");
    m_dutyMax = (1UL << static_cast<uint32_t>(m_cfg.backlight_ledc_bits)) - 1UL;

    /* 步骤 2: 配置 LEDC 通道，初始占空比 0（背光熄灭） */
    ledc_channel_config_t ch_cfg = {};
    ch_cfg.gpio_num = static_cast<int>(m_cfg.backlight_io);
    ch_cfg.speed_mode = LEDC_LOW_SPEED_MODE;
    ch_cfg.channel = m_cfg.backlight_ledc_channel;
    ch_cfg.timer_sel = m_cfg.backlight_ledc_timer;
    ch_cfg.duty = 0;
    ch_cfg.hpoint = 0;
    ch_cfg.sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD;
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch_cfg), TAG, "背光 PWM 通道配置失败");
    return ESP_OK;
}

esp_err_t Lcd::setBrightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    if (m_cfg.backlight_io == GPIO_NUM_NC) {
        ESP_LOGW(TAG, "背光引脚未配置，跳过背光控制");
        return ESP_OK;
    }
    if (m_cfg.backlight_pwm) {
        if (m_dutyMax == 0) {
            return ESP_ERR_INVALID_STATE;
        }
        /* 点亮电平为低时占空比取反，保证 100% = 点亮 */
        const uint32_t level = m_cfg.backlight_on_level != 0 ? percent : (100U - percent);
        const uint32_t duty = (m_dutyMax * level + 50U) / 100U;
        const esp_err_t ret = ledc_set_duty(LEDC_LOW_SPEED_MODE, m_cfg.backlight_ledc_channel, duty);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "设置背光占空比失败: %s", esp_err_to_name(ret));
            return ret;
        }
        const esp_err_t upd = ledc_update_duty(LEDC_LOW_SPEED_MODE, m_cfg.backlight_ledc_channel);
        if (upd != ESP_OK) {
            ESP_LOGW(TAG, "更新背光占空比失败: %s", esp_err_to_name(upd));
            return upd;
        }
        ESP_LOGI(TAG, "背光亮度 %u%% (PWM duty=%lu/%lu)", static_cast<unsigned>(percent),
                 static_cast<unsigned long>(duty), static_cast<unsigned long>(m_dutyMax));
        return ESP_OK;
    }
    const bool on = percent > 0;
    const int level = on ? m_cfg.backlight_on_level : !m_cfg.backlight_on_level;
    const esp_err_t ret = gpio_set_level(m_cfg.backlight_io, level);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "设置背光失败: %s", esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGI(TAG, "背光已%s", on ? "点亮" : "熄灭");
    return ESP_OK;
}

esp_err_t Lcd::setBacklight(bool on)
{
    return setBrightness(on ? 100 : 0);
}
