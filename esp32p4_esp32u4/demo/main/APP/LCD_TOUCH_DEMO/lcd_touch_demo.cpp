/*
 * 业务层：CO6300 MIPI-DSI 屏 + CST3530 电容触摸初始化与最小验证
 * 板级接线集中在本文件，BSP 驱动 Config 中的引脚默认 GPIO_NUM_NC
 * 硬件：VCI_EN=GPIO27, TP_INT=GPIO26, IIC_SCL=GPIO28, IIC_SDA=GPIO29
 * 电源树：AXP2101 DCDC1=3.3V(P4+U4)、ALDO1=1.8V(audio)、ALDO3=3.3V(SD+MIC)；
 *         ESP_LDO_V01=3.3V(VDD_FLASHIO)、V02=1.8V(VDD_PSRAM)、
 *         V03=2.5V(MIPI 域专用)、V04=1.8V(VDDIO_6，audio 芯片通信 IO)
 * DSI 参数沿用源示例：1 lane / 480Mbps / VC0
 */
#include "lcd_touch_demo.hpp"

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lcd_panel_ops.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lcd.hpp"
#include "my_dsi.hpp"
#include "my_iic.hpp"
#include "my_ldo.hpp"
#include "touch.hpp"

static constexpr const char *TAG = "LCD_TOUCH_DEMO";

/* 屏参数与彩条缓冲 */
static constexpr int LCD_WIDTH = 262;
static constexpr int LCD_HEIGHT = 928;
static constexpr int LINE_BAND_ROWS = 16;
static constexpr int BPP_RGB888 = 3;
static constexpr uint8_t TOUCH_MAX_POINTS = 5;
static constexpr uint32_t REFRESH_PERIOD_MS = 3000;

/* 总线对象用 static 值对象直接构造（构造函数无副作用） */
static I2cBusConfig makeI2cConfig()
{
    I2cBusConfig cfg = {};
    cfg.scl_io = GPIO_NUM_28;
    cfg.sda_io = GPIO_NUM_29;
    cfg.clk_hz = 400 * 1000;
    return cfg;
}

static DsiBusConfig makeDsiConfig()
{
    DsiBusConfig cfg = {};
    cfg.lane_bit_rate_mbps = 480;  /* RGB888 需约 350Mbps，沿用示例 480Mbps */
    cfg.phy_ldo_chan = 3;           /* ESP_LDO_V03 专供 MIPI 域 */
    cfg.phy_ldo_voltage_mv = 2500;  /* IDF 要求 MIPI DPHY LDO 输出 2.5V */
    return cfg;
}

static LdoChannelConfig makeLdoVddio6Config()
{
    LdoChannelConfig cfg = {};
    cfg.chan_id = 4;        /* ESP_LDO_V04 */
    cfg.voltage_mv = 1800;  /* VDDIO_6 域 1.8V，供 audio 芯片通信 */
    return cfg;
}

static MyLdo g_ldo_vddio6(makeLdoVddio6Config());
static MyIic g_i2c(makeI2cConfig());
static MyDsi g_dsi(makeDsiConfig());

/* 设备对象依赖总线先 init，入口内用局部静态对象延迟构造一次 */
static Lcd *g_lcd = nullptr;
static Touch *g_touch = nullptr;

static LcdConfig makeLcdConfig()
{
    LcdConfig cfg = {};
    cfg.vci_en_io = GPIO_NUM_27;  /* 必须在 DSI 初始化前拉高 */
    cfg.width = LCD_WIDTH;
    cfg.height = LCD_HEIGHT;
    cfg.bits_per_pixel = 24;
    cfg.color_format = LCD_COLOR_FMT_RGB888;
    cfg.rgb_order = LCD_RGB_ELEMENT_ORDER_RGB;
    return cfg;
}

static TouchConfig makeTouchConfig()
{
    TouchConfig cfg = {};
    cfg.int_io = GPIO_NUM_26;  /* 传给触摸驱动配置 INT 输入脚；当前未注册触摸 ISR，board_ui 每 40ms 轮询 I2C 读取坐标 */
    cfg.x_max = LCD_WIDTH;
    cfg.y_max = LCD_HEIGHT;
    return cfg;
}

/* RGB888 调色板（按 RGB 元素顺序写入行带缓冲） */
static const uint8_t s_palette[][3] = {
    {0xFF, 0x00, 0x00},  /* 红 */
    {0x00, 0xFF, 0x00},  /* 绿 */
    {0x00, 0x00, 0xFF},  /* 蓝 */
    {0xFF, 0xFF, 0xFF},  /* 白 */
    {0x00, 0x00, 0x00},  /* 黑 */
    {0x80, 0x80, 0x80},  /* 灰 */
};

/* 用内部 RAM 的行带缓冲逐带刷彩条，避免额外申请整屏 PSRAM 缓冲 */
static esp_err_t drawColorBars(esp_lcd_panel_handle_t panel, uint8_t *band_buf, uint8_t phase)
{
    constexpr size_t palette_cnt = sizeof(s_palette) / sizeof(s_palette[0]);
    for (int y = 0; y < LCD_HEIGHT; y += LINE_BAND_ROWS) {
        const size_t band = static_cast<size_t>(y / LINE_BAND_ROWS);
        const uint8_t *rgb = s_palette[(band / 10 + phase) % palette_cnt];
        for (int i = 0; i < LCD_WIDTH * LINE_BAND_ROWS; ++i) {
            band_buf[i * BPP_RGB888 + 0] = rgb[0];
            band_buf[i * BPP_RGB888 + 1] = rgb[1];
            band_buf[i * BPP_RGB888 + 2] = rgb[2];
        }
        const esp_err_t ret = esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_WIDTH, y + LINE_BAND_ROWS, band_buf);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "刷彩条失败 (y=%d): %s", y, esp_err_to_name(ret));
            return ret;
        }
    }
    return ESP_OK;
}

/* 验证任务：周期性刷新彩条 + 打印触摸坐标；行带缓冲由入口分配并传入 */
extern "C" void lcd_touch_task(void *pvParameters)
{
    uint8_t *band_buf = static_cast<uint8_t *>(pvParameters);
    if (band_buf == nullptr) {
        ESP_LOGE(TAG, "行带缓冲为空，验证任务退出");
        vTaskDelete(nullptr);
    }

    esp_lcd_panel_handle_t panel = g_lcd->panel();
    esp_lcd_touch_handle_t tp = g_touch->handle();

    ESP_LOGI(TAG, "PSRAM=%u MB, free_heap=%u B",
             static_cast<unsigned>(esp_psram_get_size() / (1024 * 1024)),
             static_cast<unsigned>(esp_get_free_heap_size()));

    uint8_t phase = 0;
    TickType_t last_refresh = xTaskGetTickCount();
    uint16_t last_x = 0xFFFF;
    uint16_t last_y = 0xFFFF;

    while (1) {
        /* 1. 周期性换色，确认屏持续刷新 */
        if (pdTICKS_TO_MS(xTaskGetTickCount() - last_refresh) >= REFRESH_PERIOD_MS) {
            last_refresh = xTaskGetTickCount();
            if (drawColorBars(panel, band_buf, ++phase) != ESP_OK) {
                break;
            }
            ESP_LOGI(TAG, "彩条刷新 phase=%u", static_cast<unsigned>(phase));
        }

        /* 2. 读取触摸坐标，按下变化时打印 */
        if (esp_lcd_touch_read_data(tp) == ESP_OK) {
            uint16_t x[TOUCH_MAX_POINTS] = {};
            uint16_t y[TOUCH_MAX_POINTS] = {};
            uint16_t strength[TOUCH_MAX_POINTS] = {};
            uint8_t point_num = 0;
            if (esp_lcd_touch_get_coordinates(tp, x, y, strength, &point_num, TOUCH_MAX_POINTS) && point_num > 0) {
                if (x[0] != last_x || y[0] != last_y) {
                    ESP_LOGI(TAG, "触摸按下: x=%u, y=%u, points=%u",
                             static_cast<unsigned>(x[0]), static_cast<unsigned>(y[0]),
                             static_cast<unsigned>(point_num));
                    last_x = x[0];
                    last_y = y[0];
                }
            } else {
                last_x = 0xFFFF;
                last_y = 0xFFFF;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    heap_caps_free(band_buf);
    vTaskDelete(nullptr);
}

extern "C" void *lcd_touch_demo(void)
{
    static Lcd lcd(g_dsi, makeLcdConfig());
    static Touch touch(g_i2c, makeTouchConfig());
    g_lcd = &lcd;
    g_touch = &touch;

    /* 1. 先使能 ESP_LDO_V04 输出 1.8V，给 VDDIO_6 域（audio 通信）供电 */
    ESP_ERROR_CHECK(g_ldo_vddio6.init());

    /* 2. 再给屏模块上电，必须早于 DSI 总线初始化 */
    ESP_ERROR_CHECK(g_lcd->powerOn());

    /* 3. 初始化总线：MIPI DSI 与 I2C 无依赖关系 */
    ESP_ERROR_CHECK(g_dsi.init());
    ESP_ERROR_CHECK(g_i2c.init());

    /* 4. 初始化设备 */
    ESP_ERROR_CHECK(g_lcd->init());
    /* Touch::init() 只挂载 I2C 句柄与配置 INT 引脚，不做 I2C 通信校验（详见 BSP/TOUCH/README.md） */
    ESP_ERROR_CHECK(g_touch->init());
    if (g_lcd->panelInitError() != ESP_OK) {
        /* init() 对 panel_init 失败只降级：这里把真实情况喊出来，避免黑屏时无人知道 */
        ESP_LOGE(TAG, "屏初始化未成功（%s），显示可能不可用", esp_err_to_name(g_lcd->panelInitError()));
    }

    /* 5. 首屏彩条 + 分配行带缓冲（返回缓冲指针供 freertos_demo 传给 board_ui_task 作初始化成功标志并释放） */
    const size_t band_bytes = static_cast<size_t>(LCD_WIDTH) * LINE_BAND_ROWS * BPP_RGB888;
    uint8_t *band_buf = static_cast<uint8_t *>(heap_caps_malloc(band_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    if (band_buf == nullptr) {
        ESP_LOGE(TAG, "行带缓冲分配失败 (%u B)", static_cast<unsigned>(band_bytes));
        return nullptr;
    }
    ESP_ERROR_CHECK(drawColorBars(g_lcd->panel(), band_buf, 0));

    ESP_LOGI(TAG, "LCD + TOUCH 初始化完成");
    return band_buf;
}

extern "C" int lcd_touch_set_brightness(uint8_t percent)
{
    if (g_lcd == nullptr) {
        return static_cast<int>(ESP_ERR_INVALID_STATE);
    }
    return static_cast<int>(g_lcd->setBrightness(percent));
}

extern "C" MyIic *lcd_touch_shared_i2c(void)
{
    return &g_i2c;
}

extern "C" esp_lcd_panel_handle_t lcd_touch_panel(void)
{
    return (g_lcd != nullptr) ? g_lcd->panel() : nullptr;
}

extern "C" esp_lcd_touch_handle_t lcd_touch_handle(void)
{
    return (g_touch != nullptr) ? g_touch->handle() : nullptr;
}
