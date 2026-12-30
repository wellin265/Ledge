#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/gpio.h"
#include "esp_cam_ctlr.h"
#include "esp_cam_sensor.h"
#include "esp_err.h"
#include "esp_sccb_types.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class MyIic;

/**
 * @brief OV3660 DVP 摄像头配置
 *
 * S31 DVP 接线（按原理图）：
 *   D0..D7(Y2..Y9) = GPIO46,47,48,49,50,51,52,53；PCLK=54；XCLK=55；VSYNC=56；DE/HREF=57。
 * SCCB 复用触摸 I2C（SCL=GPIO1/SDA=GPIO0，7-bit 地址 0x3c）。
 * PWDN/RESET 只接外部电阻，不接 MCU GPIO，因此对应字段保持 NC。
 */
struct CameraConfig {
    gpio_num_t data_io[8] = {GPIO_NUM_46, GPIO_NUM_47, GPIO_NUM_48, GPIO_NUM_49,
                             GPIO_NUM_50, GPIO_NUM_51, GPIO_NUM_52, GPIO_NUM_53};
    gpio_num_t pclk_io = GPIO_NUM_54;
    gpio_num_t xclk_io = GPIO_NUM_55;
    gpio_num_t vsync_io = GPIO_NUM_56;
    gpio_num_t de_io = GPIO_NUM_57;
    gpio_num_t reset_io = GPIO_NUM_NC;      /* 外部下拉，不由 MCU 驱动 */
    gpio_num_t pwdn_io = GPIO_NUM_NC;       /* 外部上下拉，不由 MCU 驱动 */
    uint16_t width = 240;                   /* 匹配 esp_cam_sensor RGB565_BE 240x240 */
    uint16_t height = 240;
    uint32_t xclk_hz = 20 * 1000 * 1000;    /* 官方 RGB565 240x240 格式要求 20MHz */
    uint32_t sccb_hz = 100 * 1000;          /* SCCB 保守速率，与 AXP2101 共用总线 */
    uint8_t frame_count = 3;                /* 2..3 个 PSRAM DMA 帧缓冲 */
};

/**
 * @brief 一帧由调用方借用的摄像头图像（RGB565 大端）
 */
struct CameraFrame {
    const uint8_t *data = nullptr;
    size_t bytes = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    int32_t slot = -1;
};

/**
 * @brief OV3660 DVP 摄像头：SCCB 由 MyIic 注入，DVP 控制器内部创建
 */
class Ov3660Camera {
public:
    Ov3660Camera(MyIic &iic, const CameraConfig &cfg = {});
    ~Ov3660Camera();
    Ov3660Camera(const Ov3660Camera &) = delete;
    Ov3660Camera &operator=(const Ov3660Camera &) = delete;

    /* 幂等：DVP 控制器 → 帧缓冲 → SCCB/OV3660 → 格式 → 回调 → 启流 */
    esp_err_t init();
    /* 停止视频流、控制器，注销 SCCB/传感器，释放帧缓冲 */
    void deinit();
    /* 取最新完成帧；成功后必须调用 releaseFrame(frame.slot) 归还 */
    esp_err_t acquireFrame(CameraFrame *out, uint32_t timeout_ms);
    void releaseFrame(int32_t slot);

    bool initialized() const { return m_inited; }
    uint16_t width() const { return m_cfg.width; }
    uint16_t height() const { return m_cfg.height; }
    uint32_t capturedFrames() const;
    uint32_t errorCount() const;

private:
    static bool IRAM_ATTR onGetNewTrans(esp_cam_ctlr_handle_t handle, esp_cam_ctlr_trans_t *trans, void *user_data);
    static bool IRAM_ATTR onTransFinished(esp_cam_ctlr_handle_t handle, esp_cam_ctlr_trans_t *trans, void *user_data);
    static bool IRAM_ATTR onTransError(esp_cam_ctlr_handle_t handle, const esp_cam_ctlr_error_event_data_t *edata, void *user_data);
    bool pinsValid() const;

    MyIic &m_i2c;
    CameraConfig m_cfg;
    esp_cam_ctlr_handle_t m_ctlr = nullptr;
    esp_cam_sensor_device_t *m_sensor = nullptr;
    esp_sccb_io_handle_t m_sccb = nullptr;
    void *m_frames[3] = {};
    size_t m_frameBytes = 0;
    uint32_t m_busyMask = 0;          /* bit=正在采集/待取/使用中 */
    int32_t m_readySlot = -1;
    uint32_t m_captured = 0;
    uint32_t m_errors = 0;
    StaticSemaphore_t m_frameSemBuf = {};
    SemaphoreHandle_t m_frameSem = nullptr;
    bool m_started = false;
    bool m_enabled = false;
    bool m_inited = false;
    static constexpr const char *TAG = "OV3660";
};
