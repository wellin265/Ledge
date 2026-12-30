/*
 * LCD 显示测试：不使用 LVGL / UI 框架，直接写整屏帧缓冲进行显示验证
 * 硬件：3.48 寸 172x640 TFT，AXS15231B QSPI（CLK12 CS10 D0~D3=11/13/14/9 RST17 BL16），
 *       触摸与屏同芯片，I2C（SCL1 SDA0，INT15，地址 0x3B）。
 * 关键约束：本屏 QSPI 只支持从 (0,0) 开始的整屏顺序刷新，且像素为「大端 RGB565」，
 *       因此帧缓冲按面板字节序直接生成，每帧 esp_lcd_panel_draw_bitmap(panel, 0,0,172,640, fb)
 *       并等待 DMA 完成回调后才能改写帧缓冲，避免撕裂。
 */
#include "lcd_test.hpp"

#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "lcd.hpp"
#include "my_iic.hpp"
#include "my_spi.hpp"
#include "touch.hpp"

static constexpr const char *TAG = "LCD_TEST";

/* 屏参数与帧缓冲：172x640x2B = 220,160B，放内部 DMA SRAM */
static constexpr uint16_t LCD_H_RES = 172;
static constexpr uint16_t LCD_V_RES = 640;
static constexpr size_t FRAME_BYTES = static_cast<size_t>(LCD_H_RES) * LCD_V_RES * sizeof(uint16_t);
static constexpr uint32_t FRAME_PERIOD_MS = 16; /* 目标 ~60fps，实际由整屏 QSPI DMA 时间决定（50MHz 约 9ms） */
static constexpr uint32_t DMA_DONE_TIMEOUT_MS = 100;

static uint16_t *s_fb = nullptr;
static SemaphoreHandle_t s_dmaDoneSem = nullptr;
static StaticSemaphore_t s_dmaDoneSemBuf;

/* 板级接线：QSPI 总线 */
static SpiBusConfig makeSpiConfig()
{
    SpiBusConfig cfg;
    cfg.host = SPI2_HOST;
    cfg.sclk_io = GPIO_NUM_12;  /* QSPI_CLK */
    cfg.data0_io = GPIO_NUM_11; /* QSPI_D0 */
    cfg.data1_io = GPIO_NUM_13; /* QSPI_D1 */
    cfg.data2_io = GPIO_NUM_14; /* QSPI_D2 */
    cfg.data3_io = GPIO_NUM_9;  /* QSPI_D3 */
    cfg.max_transfer_bytes = FRAME_BYTES; /* 整屏单次传输 */
    return cfg;
}

static LcdConfig makeLcdConfig()
{
    LcdConfig cfg;
    cfg.cs_io = GPIO_NUM_10;        /* LCD_CS */
    cfg.reset_io = GPIO_NUM_17;     /* LCD_RST（触摸复位与此共脚） */
    cfg.backlight_io = GPIO_NUM_16; /* LCD_BL，高电平点亮 */
    cfg.backlight_pwm = true;
    cfg.backlight_pwm_hz = 20 * 1000;
    cfg.width = LCD_H_RES;
    cfg.height = LCD_V_RES;
    cfg.bits_per_pixel = 16; /* RGB565，本屏 QSPI 实测仅输出 565 */
    cfg.rgb_order = LCD_RGB_ELEMENT_ORDER_RGB;
    cfg.pclk_hz = 50 * 1000 * 1000; /* 30/50MHz 验证正常，60MHz 花屏 */
    return cfg;
}

/* 板级接线：触摸 I2C */
static I2cBusConfig makeI2cConfig()
{
    I2cBusConfig cfg;
    cfg.scl_io = GPIO_NUM_1;
    cfg.sda_io = GPIO_NUM_0;
    cfg.clk_hz = 400 * 1000;
    cfg.port = I2C_NUM_0;
    return cfg;
}

static TouchConfig makeTouchConfig()
{
    TouchConfig cfg;
    cfg.int_io = GPIO_NUM_15;
    cfg.rst_io = GPIO_NUM_NC; /* 与 LCD_RST 共脚 */
    cfg.x_max = LCD_V_RES;    /* 原始轴 X=长边 640，经 swap_xy 对齐 172 宽竖屏 */
    cfg.y_max = LCD_H_RES;
    cfg.swap_xy = true;
    cfg.mirror_x = true;
    cfg.mirror_y = false;
    return cfg;
}

/* 总线对象用 static 值对象直接构造，设备对象在入口内延迟构造 */
static MySpi g_spi(makeSpiConfig());
static MyIic g_i2c(makeI2cConfig());

/* ---------- 面板字节序 RGB565 ----------
 * 常规 RGB565 数值 0xF800（红）在小端内存里是 [00, F8]，而面板要求先收高字节 [F8, 00]，
 * 因此写入帧缓冲的 uint16_t 需要字节对调；这里直接生成「面板大端」值，刷屏无需任何 swap。 */
static constexpr uint16_t rgb565be(uint8_t r, uint8_t g, uint8_t b)
{
    const uint16_t v = static_cast<uint16_t>((static_cast<uint16_t>(r & 0xF8) << 8) |
                                            (static_cast<uint16_t>(g & 0xFC) << 3) |
                                            (static_cast<uint16_t>(b) >> 3));
    return static_cast<uint16_t>((v >> 8) | (v << 8));
}

/* 静态测试图案：坐标 → 颜色（纯函数，局部擦除后可按原样恢复，不需要第二块缓冲） */
static uint16_t patternColor(int32_t x, int32_t y)
{
    const uint16_t black = 0x0000;
    const uint16_t white = 0xFFFF;
    if (y < 48) { /* 五段色条：红 绿 蓝 白 黑 */
        static constexpr uint16_t bars[5] = {
            rgb565be(255, 0, 0), rgb565be(0, 255, 0), rgb565be(0, 0, 255), white, black,
        };
        return bars[(x * 5) / LCD_H_RES];
    }
    if (y < 96) { /* 四级灰阶 */
        static constexpr uint8_t gray[4] = {0, 85, 170, 255};
        const uint8_t v = gray[(x * 4) / LCD_H_RES];
        return rgb565be(v, v, v);
    }
    if (y < 144) { /* 2px 黑白细竖线：验证清晰度与横向字节序 */
        return ((x % 4) < 2) ? white : black;
    }
    if (y < 192) { /* 8px 棋盘格：验证纵向排列 */
        return (((x / 8) + (y / 8)) & 1) ? white : black;
    }
    /* 下方动画区：黑底 + 32px 暗灰网格（作为移动方块的位置参照） */
    if ((x % 32) == 0 || (y % 32) == 0) {
        return rgb565be(32, 32, 32);
    }
    return black;
}

static void drawStaticPattern()
{
    for (int32_t y = 0; y < LCD_V_RES; ++y) {
        uint16_t *row = s_fb + y * LCD_H_RES;
        for (int32_t x = 0; x < LCD_H_RES; ++x) {
            row[x] = patternColor(x, y);
        }
    }
}

static void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_H_RES) { w = LCD_H_RES - x; }
    if (y + h > LCD_V_RES) { h = LCD_V_RES - y; }
    if (w <= 0 || h <= 0) {
        return;
    }
    for (int32_t row = 0; row < h; ++row) {
        uint16_t *dst = s_fb + (y + row) * LCD_H_RES + x;
        for (int32_t col = 0; col < w; ++col) {
            dst[col] = color;
        }
    }
}

/* 擦除动态元素后按静态图案原样恢复该区域 */
static void restoreArea(int32_t x, int32_t y, int32_t w, int32_t h)
{
    for (int32_t row = y; row < y + h; ++row) {
        if (row < 0 || row >= LCD_V_RES) {
            continue;
        }
        for (int32_t col = x; col < x + w; ++col) {
            if (col < 0 || col >= LCD_H_RES) {
                continue;
            }
            s_fb[row * LCD_H_RES + col] = patternColor(col, row);
        }
    }
}

/* QSPI 颜色传输完成回调（ISR 上下文）：唤醒等待整帧发送结束的任务 */
static bool IRAM_ATTR lcdDmaDoneCallback(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata,
                                         void *user_ctx)
{
    (void)io;
    (void)edata;
    (void)user_ctx;
    BaseType_t woken = pdFALSE;
    if (s_dmaDoneSem != nullptr) {
        xSemaphoreGiveFromISR(s_dmaDoneSem, &woken);
    }
    return woken == pdTRUE;
}

/* 整屏发送并等 DMA 读完（之后才能改帧缓冲，避免撕裂） */
static bool sendFrame(esp_lcd_panel_handle_t panel)
{
    xSemaphoreTake(s_dmaDoneSem, 0); /* 丢弃残留完成信号 */
    const esp_err_t ret = esp_lcd_panel_draw_bitmap(panel, 0, 0, LCD_H_RES, LCD_V_RES, s_fb);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "整屏发送失败: %s", esp_err_to_name(ret));
        return false;
    }
    if (xSemaphoreTake(s_dmaDoneSem, pdMS_TO_TICKS(DMA_DONE_TIMEOUT_MS)) != pdTRUE) {
        ESP_LOGW(TAG, "等待 QSPI 整屏 DMA 完成超时");
        return false;
    }
    return true;
}

static bool readTouch(esp_lcd_touch_handle_t tp, int32_t &x, int32_t &y)
{
    if (esp_lcd_touch_read_data(tp) != ESP_OK) {
        return false;
    }
    uint16_t tx = 0;
    uint16_t ty = 0;
    uint8_t num = 0;
    if (!esp_lcd_touch_get_coordinates(tp, &tx, &ty, nullptr, &num, 1) || num == 0) {
        return false;
    }
    x = tx;
    y = ty;
    return (x >= 0 && x < LCD_H_RES && y >= 0 && y < LCD_V_RES);
}

static void drawTouchCursor(int32_t x, int32_t y)
{
    const uint16_t red = rgb565be(255, 0, 0);
    fillRect(x - 6, y - 1, 13, 3, red);
    fillRect(x - 1, y - 6, 3, 13, red);
}

static void animationLoop(esp_lcd_panel_handle_t panel, esp_lcd_touch_handle_t tp)
{
    constexpr int32_t BOX_SIZE = 32;
    constexpr int32_t BOX_Y = 320;
    constexpr int32_t BOX_STEP = 3;

    const uint16_t yellow = rgb565be(255, 220, 0);
    int32_t boxX = 0;
    int32_t step = BOX_STEP;
    int32_t prevBoxX = 0;
    int32_t prevTx = 0;
    int32_t prevTy = 0;
    bool prevTouched = false;

    uint32_t frames = 0;
    int64_t statStart = esp_timer_get_time();
    TickType_t lastWake = xTaskGetTickCount();

    while (1) {
        /* 步骤 1: 恢复上一帧动态元素覆盖的静态图案 */
        restoreArea(prevBoxX, BOX_Y, BOX_SIZE, BOX_SIZE);
        if (prevTouched) {
            restoreArea(prevTx - 6, prevTy - 6, 13, 13);
        }

        /* 步骤 2: 画本帧移动方块 */
        boxX += step;
        if (boxX <= 0 || boxX + BOX_SIZE >= LCD_H_RES) {
            step = -step;
            boxX += step;
        }
        fillRect(boxX, BOX_Y, BOX_SIZE, BOX_SIZE, yellow);
        prevBoxX = boxX;

        /* 步骤 3: 读触摸并画十字光标（验证触摸坐标与局部绘制） */
        int32_t tx = 0;
        int32_t ty = 0;
        const bool touched = readTouch(tp, tx, ty);
        if (touched) {
            drawTouchCursor(tx, ty);
        }
        prevTouched = touched;
        prevTx = tx;
        prevTy = ty;

        /* 步骤 4: 整屏刷新（等 DMA 完成后才允许下一帧改写帧缓冲） */
        sendFrame(panel);

        /* 步骤 5: 每 2 秒打印实测帧率与平均帧耗时 */
        ++frames;
        const int64_t now = esp_timer_get_time();
        if (now - statStart >= 2000000) {
            ESP_LOGI(TAG, "fps=%u, avg_frame=%lldus, box_x=%ld, touch=%s",
                     static_cast<unsigned>(frames * 1000000ULL / static_cast<uint64_t>(now - statStart)),
                     static_cast<long long>((now - statStart) / frames), static_cast<long>(boxX),
                     touched ? "yes" : "no");
            frames = 0;
            statStart = now;
        }
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(FRAME_PERIOD_MS));
    }
}

void lcd_test(void)
{
    /* 设备对象延迟构造（构造时不碰硬件） */
    static Lcd lcd(g_spi, makeLcdConfig());
    static Touch touch(g_i2c, makeTouchConfig());

    /* 1. 初始化总线：QSPI 与 I2C 无依赖关系 */
    ESP_ERROR_CHECK(g_spi.init());
    ESP_ERROR_CHECK(g_i2c.init());

    /* 2. 初始化设备：先屏（硬复位，触摸复位共脚依赖此步）后触摸 */
    ESP_ERROR_CHECK(lcd.init());
    ESP_ERROR_CHECK(touch.init());

    /* 3. 分配整屏帧缓冲（内部 DMA SRAM，面板大端 RGB565） */
    s_fb = static_cast<uint16_t *>(heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (s_fb == nullptr) {
        ESP_LOGE(TAG, "整屏帧缓冲 %u 字节分配失败", static_cast<unsigned>(FRAME_BYTES));
        return;
    }
    ESP_LOGI(TAG, "帧缓冲 %u 字节 @ %p（内部 DMA SRAM）", static_cast<unsigned>(FRAME_BYTES), s_fb);

    /* 4. 注册 QSPI 传输完成回调 */
    s_dmaDoneSem = xSemaphoreCreateBinaryStatic(&s_dmaDoneSemBuf);
    if (s_dmaDoneSem == nullptr) {
        ESP_LOGE(TAG, "创建 DMA 完成信号量失败");
        return;
    }
    esp_lcd_panel_io_callbacks_t io_cbs = {};
    io_cbs.on_color_trans_done = lcdDmaDoneCallback;
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(lcd.io(), &io_cbs, nullptr));

    /* 5. 画静态测试图并发首帧，之后点亮背光 */
    drawStaticPattern();
    sendFrame(lcd.panel());
    ESP_ERROR_CHECK(lcd.setBacklight(true));
    ESP_LOGI(TAG, "LCD 测试启动：%ux%u RGB565 大端，QSPI 50MHz，整屏帧缓冲", LCD_H_RES, LCD_V_RES);

    /* 6. 动画循环（含触摸十字光标与帧率统计） */
    animationLoop(lcd.panel(), touch.handle());
}
