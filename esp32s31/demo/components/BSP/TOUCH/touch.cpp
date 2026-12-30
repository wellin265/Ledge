/*
 * AXS15231B 触摸驱动：经 MyIic 注入 I2C 总线，不自行创建总线
 * 硬件：与屏同芯片的触摸控制器，地址 0x3B，INT=TP_INT，RST 与 LCD_RST 共脚
 */
#include "touch.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "my_iic.hpp"

Touch::Touch(MyIic &i2c, const TouchConfig &cfg) : m_i2c(i2c), m_cfg(cfg)
{
}

Touch::~Touch()
{
    /* 步骤 1: 先释放触摸驱动，再释放触摸面板 IO */
    if (m_touch != nullptr) {
        esp_lcd_touch_del(m_touch);
        m_touch = nullptr;
    }
    if (m_io != nullptr) {
        esp_lcd_panel_io_del(m_io);
        m_io = nullptr;
    }
}

esp_err_t Touch::init()
{
    /* 步骤 1: 幂等与参数校验 */
    if (m_touch != nullptr) {
        return ESP_OK;
    }
    if (m_cfg.x_max == 0 || m_cfg.y_max == 0) {
        ESP_LOGE(TAG, "触摸坐标范围未配置");
        return ESP_ERR_INVALID_ARG;
    }
    if (m_i2c.handle() == nullptr) {
        ESP_LOGE(TAG, "I2C 总线尚未初始化");
        return ESP_ERR_INVALID_STATE;
    }

    /* 步骤 2: 在已初始化的 I2C 总线上创建触摸面板 IO（字段与厂家宏定义一致，逐项赋值避免 C++ 缺省初始化告警） */
    esp_lcd_panel_io_i2c_config_t io_cfg = {};
    io_cfg.dev_addr = ESP_LCD_TOUCH_IO_I2C_AXS15231B_ADDRESS;
    io_cfg.control_phase_bytes = 1;
    io_cfg.dc_bit_offset = 0;
    io_cfg.lcd_cmd_bits = 8;
    io_cfg.flags.disable_control_phase = 1;
    io_cfg.scl_speed_hz = m_cfg.i2c_clk_hz;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(m_i2c.handle(), &io_cfg, &m_io));

    /* 步骤 3: 创建 AXS15231B 触摸驱动 */
    esp_lcd_touch_config_t tp_cfg = {};
    tp_cfg.x_max = m_cfg.x_max;
    tp_cfg.y_max = m_cfg.y_max;
    tp_cfg.rst_gpio_num = m_cfg.rst_io;
    tp_cfg.int_gpio_num = m_cfg.int_io;
    tp_cfg.levels.reset = 0;
    tp_cfg.levels.interrupt = 0;
    tp_cfg.flags.swap_xy = m_cfg.swap_xy;
    tp_cfg.flags.mirror_x = m_cfg.mirror_x;
    tp_cfg.flags.mirror_y = m_cfg.mirror_y;
    ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_axs15231b(m_io, &tp_cfg, &m_touch));

    ESP_LOGI(TAG, "AXS15231B 触摸初始化完成 (addr=0x%02X, x_max=%u, y_max=%u, swap=%d, mx=%d, my=%d)",
             ESP_LCD_TOUCH_IO_I2C_AXS15231B_ADDRESS, m_cfg.x_max, m_cfg.y_max,
             static_cast<int>(m_cfg.swap_xy), static_cast<int>(m_cfg.mirror_x), static_cast<int>(m_cfg.mirror_y));
    return ESP_OK;
}
