/*
 * MIPI DSI 总线驱动：PHY LDO -> DSI 总线 -> DBI 命令 IO
 * 底层句柄只在本对象内部创建与管理，供 LCD 驱动注入使用
 */
#include "my_dsi.hpp"

#include "esp_check.h"
#include "esp_log.h"

static constexpr const char *TAG = "MYDSI";

MyDsi::MyDsi(const DsiBusConfig &cfg) : m_cfg(cfg)
{
}

MyDsi::~MyDsi()
{
    /* 步骤 1: 逆序释放 DBI IO、DSI 总线、PHY LDO */
    if (m_io != nullptr) {
        esp_lcd_panel_io_del(m_io);
        m_io = nullptr;
    }
    if (m_bus != nullptr) {
        esp_lcd_del_dsi_bus(m_bus);
        m_bus = nullptr;
    }
    if (m_ldo != nullptr) {
        esp_ldo_release_channel(m_ldo);
        m_ldo = nullptr;
    }
}

esp_err_t MyDsi::init()
{
    /* 步骤 1: 幂等检查 */
    if (m_bus != nullptr && m_io != nullptr) {
        return ESP_OK;
    }

    /* 步骤 2: 打开 MIPI PHY 供电 LDO */
    esp_ldo_channel_config_t ldo_cfg = {};
    ldo_cfg.chan_id = m_cfg.phy_ldo_chan;
    ldo_cfg.voltage_mv = m_cfg.phy_ldo_voltage_mv;
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo_cfg, &m_ldo));

    /* 步骤 3: 创建 DSI 总线 */
    esp_lcd_dsi_bus_config_t bus_cfg = {};
    bus_cfg.bus_id = m_cfg.bus_id;
    bus_cfg.num_data_lanes = m_cfg.num_data_lanes;
    /* 0 表示由 IDF 根据芯片 revision 自动选择 PHY PLL 参考时钟（eco7 及以上用新默认值） */
    bus_cfg.phy_clk_src = static_cast<mipi_dsi_phy_pllref_clock_source_t>(0);
    bus_cfg.lane_bit_rate_mbps = m_cfg.lane_bit_rate_mbps;
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_cfg, &m_bus));

    /* 步骤 4: 创建 DBI 命令 IO */
    esp_lcd_dbi_io_config_t io_cfg = {};
    io_cfg.virtual_channel = m_cfg.virtual_channel;
    io_cfg.lcd_cmd_bits = 8;
    io_cfg.lcd_param_bits = 8;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(m_bus, &io_cfg, &m_io));

    ESP_LOGI(TAG, "MIPI DSI 初始化完成 (1 lane, %.0f Mbps)", m_cfg.lane_bit_rate_mbps);
    return ESP_OK;
}
