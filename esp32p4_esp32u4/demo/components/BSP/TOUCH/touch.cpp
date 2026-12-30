/*
 * CST3530 触摸驱动：经 MyIic 注入总线，直接挂 i2c_master 设备，不自建总线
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
    /* 步骤 1: 先释放触摸驱动，再移除 I2C 设备 */
    if (m_touch != nullptr) {
        esp_lcd_touch_del(m_touch);
        m_touch = nullptr;
    }
    if (m_dev != nullptr) {
        i2c_master_bus_rm_device(m_dev);
        m_dev = nullptr;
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

    /* 步骤 2: 挂载 I2C 设备（仅注册句柄，不向从机发起通信，因此 NACK 时此处也会成功） */
    ESP_RETURN_ON_ERROR(m_i2c.addDevice(m_cfg.address, &m_dev), TAG, "挂载 CST3530 失败");

    /* 步骤 3: 创建触摸驱动 */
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
    ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst3530(m_dev, &tp_cfg, &m_touch));

    /* 注意：rst_io=NC 时底层不执行硬复位，也不做 I2C 探测；此日志仅代表软件对象就绪，不代表触摸芯片在线 */
    ESP_LOGI(TAG, "CST3530 初始化完成 (addr=0x%02X)", m_cfg.address);
    return ESP_OK;
}
