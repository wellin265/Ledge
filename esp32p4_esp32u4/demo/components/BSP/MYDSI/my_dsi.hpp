#pragma once

#include "esp_err.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"

/**
 * @brief MIPI DSI 总线配置，LDO 与速率由业务层传入
 */
struct DsiBusConfig {
    int bus_id = 0;
    uint8_t num_data_lanes = 1;
    float lane_bit_rate_mbps = 360;
    int phy_ldo_chan = 3;           /* ESP_LDO_V03 专供 MIPI 域 */
    int phy_ldo_voltage_mv = 2500;  /* MIPI DPHY LDO 2.5V，勿改 */
    uint8_t virtual_channel = 0;
};

/**
 * @brief 自封装 MIPI DSI 总线：PHY 供电、DSI 总线与 DBI 命令 IO
 */
class MyDsi {
public:
    explicit MyDsi(const DsiBusConfig &cfg = {});
    ~MyDsi();
    MyDsi(const MyDsi &) = delete;
    MyDsi &operator=(const MyDsi &) = delete;

    esp_err_t init();
    esp_lcd_dsi_bus_handle_t bus() const { return m_bus; }
    esp_lcd_panel_io_handle_t io() const { return m_io; }

private:
    DsiBusConfig m_cfg;
    esp_ldo_channel_handle_t m_ldo = nullptr;
    esp_lcd_dsi_bus_handle_t m_bus = nullptr;
    esp_lcd_panel_io_handle_t m_io = nullptr;
};
