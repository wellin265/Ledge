/*
 * CO6300 MIPI-DSI 屏驱动：经 MyDsi 注入总线与 DBI IO，不自行创建总线句柄
 * 硬件：262x928 AMOLED，VCI_EN 与 RST 由业务层传入
 */
#include "lcd.hpp"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_lcd_co6300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "my_dsi.hpp"

/* 步骤 1: 屏厂初始化序列，RGB565 / RGB888 按位宽选择 */
static const co6300_lcd_init_cmd_t s_init_cmds_16[] = {
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0xF4, (uint8_t[]){0x5A}, 1, 0},
    {0xF5, (uint8_t[]){0x59}, 1, 0},
    {0xFE, (uint8_t[]){0x80}, 1, 0},
    {0x03, (uint8_t[]){0x00}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0x05}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x03, 0x9F}, 4, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0x7F}, 1, 0},  /* 亮度 50%：0xFF 为 100%，255×50%≈127；须在 0x29 开显示之前 */
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x11, NULL, 0, 60},
    {0x29, NULL, 0, 0},
};

static const co6300_lcd_init_cmd_t s_init_cmds_24[] = {
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0xF4, (uint8_t[]){0x5A}, 1, 0},
    {0xF5, (uint8_t[]){0x59}, 1, 0},
    {0xFE, (uint8_t[]){0x80}, 1, 0},
    {0x03, (uint8_t[]){0x00}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x3A, (uint8_t[]){0x77}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0x05}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x03, 0x9F}, 4, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0x7F}, 1, 0},  /* 亮度 50%：0xFF 为 100%，255×50%≈127；须在 0x29 开显示之前 */
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x11, NULL, 0, 60},
    {0x29, NULL, 0, 0},
};

Lcd::Lcd(MyDsi &dsi, const LcdConfig &cfg) : m_dsi(dsi), m_cfg(cfg)
{
}

Lcd::~Lcd()
{
    if (m_panel != nullptr) {
        esp_lcd_panel_del(m_panel);
        m_panel = nullptr;
    }
}

esp_err_t Lcd::powerOn()
{
    /* 使能屏模块 VCI 电源：先拉低 60ms、再拉高 50ms，需在 DSI 初始化前完成 */
    if (m_cfg.vci_en_io == GPIO_NUM_NC) {
        ESP_LOGW(TAG, "VCI_EN 未配置，跳过屏上电时序");
        return ESP_OK;
    }
    gpio_config_t vci_cfg = {};
    vci_cfg.pin_bit_mask = 1ULL << m_cfg.vci_en_io;
    vci_cfg.mode = GPIO_MODE_OUTPUT;
    vci_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    vci_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    vci_cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&vci_cfg));
    ESP_ERROR_CHECK(gpio_set_level(m_cfg.vci_en_io, 0));
    vTaskDelay(pdMS_TO_TICKS(60));
    ESP_ERROR_CHECK(gpio_set_level(m_cfg.vci_en_io, 1));
    vTaskDelay(pdMS_TO_TICKS(50));
    ESP_LOGI(TAG, "VCI_EN 上电完成");
    return ESP_OK;
}

esp_err_t Lcd::init()
{
    /* 步骤 1: 幂等与参数校验 */
    if (m_panel != nullptr) {
        return ESP_OK;
    }
    if (m_cfg.width == 0 || m_cfg.height == 0) {
        ESP_LOGE(TAG, "分辨率未配置");
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 2: 配置 DPI 时序 */
    esp_lcd_dpi_panel_config_t dpi_cfg = {};
    dpi_cfg.dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
    dpi_cfg.dpi_clock_freq_mhz = m_cfg.dpi_clock_mhz;
    dpi_cfg.virtual_channel = m_cfg.virtual_channel;
    dpi_cfg.in_color_format = m_cfg.color_format;
    dpi_cfg.num_fbs = m_cfg.num_fbs;
    dpi_cfg.video_timing.h_size = m_cfg.width;
    dpi_cfg.video_timing.v_size = m_cfg.height;
    dpi_cfg.video_timing.hsync_back_porch = m_cfg.hsync_back_porch;
    dpi_cfg.video_timing.hsync_pulse_width = m_cfg.hsync_pulse;
    dpi_cfg.video_timing.hsync_front_porch = m_cfg.hsync_front_porch;
    dpi_cfg.video_timing.vsync_back_porch = m_cfg.vsync_back_porch;
    dpi_cfg.video_timing.vsync_pulse_width = m_cfg.vsync_pulse;
    dpi_cfg.video_timing.vsync_front_porch = m_cfg.vsync_front_porch;

    /* 步骤 3: 配置 CO6300 vendor 参数 */
    co6300_vendor_config_t vendor_cfg = {};
    vendor_cfg.flags.use_mipi_interface = 1;
    vendor_cfg.mipi_config.dsi_bus = m_dsi.bus();
    vendor_cfg.mipi_config.dpi_config = &dpi_cfg;
    if (m_cfg.bits_per_pixel == 16) {
        vendor_cfg.init_cmds = s_init_cmds_16;
        vendor_cfg.init_cmds_size = sizeof(s_init_cmds_16) / sizeof(s_init_cmds_16[0]);
    } else {
        vendor_cfg.init_cmds = s_init_cmds_24;
        vendor_cfg.init_cmds_size = sizeof(s_init_cmds_24) / sizeof(s_init_cmds_24[0]);
    }

    esp_lcd_panel_dev_config_t dev_cfg = {};
    dev_cfg.reset_gpio_num = m_cfg.reset_io;
    dev_cfg.rgb_ele_order = m_cfg.rgb_order;
    dev_cfg.bits_per_pixel = m_cfg.bits_per_pixel;
    dev_cfg.vendor_config = &vendor_cfg;

    /* 步骤 4: 创建并初始化 panel */
    ESP_ERROR_CHECK(esp_lcd_new_panel_co6300(m_dsi.io(), &dev_cfg, &m_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(m_panel));
    /* read ID 在部分 MIPI 配置下会超时但不影响显示，与源示例一致不致命；
       真实结果记在 m_initErr 里，上层用 panelInitError() 判断屏是否可用 */
    m_initErr = esp_lcd_panel_init(m_panel);
    if (m_initErr != ESP_OK) {
        ESP_LOGW(TAG, "CO6300 panel init 返回 %s，继续启动", esp_err_to_name(m_initErr));
    }

    ESP_LOGI(TAG, "CO6300 初始化完成 %ux%u, %ubit", m_cfg.width, m_cfg.height, m_cfg.bits_per_pixel);
    return ESP_OK;
}

esp_err_t Lcd::setBrightness(uint8_t percent)
{
    if (m_panel == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t clamped = percent > 100 ? 100 : percent;
    /* 0x51 亮度寄存器：0xFF = 100% */
    const uint8_t value = static_cast<uint8_t>(clamped * 255U / 100U);
    const esp_err_t ret = esp_lcd_panel_io_tx_param(m_dsi.io(), 0x51, &value, 1);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "设置明度 %u%% 失败: %s", static_cast<unsigned>(clamped), esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGI(TAG, "明度设为 %u%%（0x51 = 0x%02X）", static_cast<unsigned>(clamped), value);
    return ESP_OK;
}
