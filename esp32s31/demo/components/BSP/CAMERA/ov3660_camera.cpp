/*
 * OV3660 DVP 摄像头驱动（ESP32-S31）
 * 硬件：8-bit DVP，D0..D7(Y2..Y9)=GPIO46/47/48/49/50/51/52/53，PCLK=54，XCLK=55，
 *       VSYNC=56，DE/HREF=57；SCCB 与触摸共用 MyIic（GPIO0/1），地址 0x3c。
 *       PWDN/RESET 由外部电阻设定，不由 MCU GPIO 控制。
 * 格式：官方 esp_cam_sensor OV3660 的 RGB565_BE 240x240 @20MHz XCLK。
 * 帧管理：3 块 PSRAM DMA 缓冲，ISR 用位图标记“填帧/最新完成/任务占用”，
 *         新帧覆盖未取走的旧 ready 帧；任务释放前 ISR 不覆盖该缓冲。
 */
#include "ov3660_camera.hpp"

#include <cstring>

#include "esp_cam_ctlr_dvp.h"
#include "esp_cam_sensor.h"
#include "esp_cam_sensor_detect.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sccb_intf.h"
#include "my_iic.hpp"
#include "ov3660.h"

extern "C" {
#include "esp_sccb_i2c.h"
}

Ov3660Camera::Ov3660Camera(MyIic &iic, const CameraConfig &cfg) : m_i2c(iic), m_cfg(cfg)
{
}

Ov3660Camera::~Ov3660Camera()
{
    deinit();
}

bool Ov3660Camera::pinsValid() const
{
    if (m_cfg.pclk_io == GPIO_NUM_NC || m_cfg.xclk_io == GPIO_NUM_NC ||
        m_cfg.vsync_io == GPIO_NUM_NC || m_cfg.de_io == GPIO_NUM_NC) {
        return false;
    }
    for (gpio_num_t pin : m_cfg.data_io) {
        if (pin == GPIO_NUM_NC) {
            return false;
        }
    }
    return m_cfg.width > 0 && m_cfg.height > 0 && m_cfg.frame_count >= 2 && m_cfg.frame_count <= 3;
}

uint32_t Ov3660Camera::capturedFrames() const
{
    return __atomic_load_n(&const_cast<uint32_t &>(m_captured), __ATOMIC_ACQUIRE);
}

uint32_t Ov3660Camera::errorCount() const
{
    return __atomic_load_n(&const_cast<uint32_t &>(m_errors), __ATOMIC_ACQUIRE);
}

bool IRAM_ATTR Ov3660Camera::onGetNewTrans(esp_cam_ctlr_handle_t handle, esp_cam_ctlr_trans_t *trans, void *user_data)
{
    (void)handle;
    auto *self = static_cast<Ov3660Camera *>(user_data);
    if (self == nullptr || trans == nullptr) {
        return false;
    }
    /* 原子查找一个未被填帧/待取/占用中标记的槽，并立即占用为“填帧中” */
    uint32_t expected = __atomic_load_n(&self->m_busyMask, __ATOMIC_ACQUIRE);
    int32_t chosen = -1;
    for (;;) {
        chosen = -1;
        for (uint8_t i = 0; i < self->m_cfg.frame_count; ++i) {
            if ((expected & (1U << i)) == 0) {
                chosen = i;
                break;
            }
        }
        if (chosen < 0) {
            /* 理论上 ≤ ready+inuse 两槽，3 槽时不会发生；极端下丢掉本帧 */
            trans->buffer = nullptr;
            trans->buflen = 0;
            __atomic_add_fetch(&self->m_errors, 1, __ATOMIC_RELAXED);
            return false;
        }
        const uint32_t desired = expected | (1U << chosen);
        if (__atomic_compare_exchange_n(&self->m_busyMask, &expected, desired, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            break;
        }
    }
    trans->buffer = self->m_frames[chosen];
    trans->buflen = self->m_frameBytes;
    trans->received_size = 0;
    return false;
}

bool IRAM_ATTR Ov3660Camera::onTransFinished(esp_cam_ctlr_handle_t handle, esp_cam_ctlr_trans_t *trans, void *user_data)
{
    (void)handle;
    auto *self = static_cast<Ov3660Camera *>(user_data);
    if (self == nullptr || trans == nullptr) {
        return false;
    }
    /* DVP 中断会先为新帧调用 on_get_new_trans，再通知上一帧完成；
       因此必须用 trans->buffer 识别完成槽，不能读取当前填帧槽位。 */
    int32_t filled = -1;
    for (uint8_t i = 0; i < self->m_cfg.frame_count; ++i) {
        if (trans->buffer == self->m_frames[i]) {
            filled = i;
            break;
        }
    }
    if (filled < 0) {
        __atomic_add_fetch(&self->m_errors, 1, __ATOMIC_RELAXED);
        return false;
    }
    /* 新帧成为最新 ready；尚未取走的旧 ready 释放（丢弃旧帧） */
    const int32_t old_ready = __atomic_exchange_n(&self->m_readySlot, filled, __ATOMIC_ACQ_REL);
    if (old_ready >= 0 && old_ready != filled) {
        __atomic_fetch_and(&self->m_busyMask, ~(1U << old_ready), __ATOMIC_RELEASE);
    }
    __atomic_add_fetch(&self->m_captured, 1, __ATOMIC_RELAXED);
    BaseType_t woken = pdFALSE;
    if (self->m_frameSem != nullptr) {
        xSemaphoreGiveFromISR(self->m_frameSem, &woken);
    }
    return woken == pdTRUE;
}

bool IRAM_ATTR Ov3660Camera::onTransError(esp_cam_ctlr_handle_t handle, const esp_cam_ctlr_error_event_data_t *edata, void *user_data)
{
    (void)handle;
    (void)edata;
    auto *self = static_cast<Ov3660Camera *>(user_data);
    if (self != nullptr) {
        __atomic_add_fetch(&self->m_errors, 1, __ATOMIC_RELAXED);
    }
    return false;
}

esp_err_t Ov3660Camera::init()
{
    /* 步骤 1: 幂等、总线与引脚校验 */
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_i2c.inited(), ESP_ERR_INVALID_STATE, TAG, "SCCB 所在 I2C 总线尚未初始化");
    ESP_RETURN_ON_FALSE(pinsValid(), ESP_ERR_INVALID_ARG, TAG, "DVP 引脚/分辨率/帧数配置非法");

    m_frameSem = xSemaphoreCreateBinaryStatic(&m_frameSemBuf);
    ESP_RETURN_ON_FALSE(m_frameSem != nullptr, ESP_ERR_NO_MEM, TAG, "创建帧信号量失败");
    __atomic_store_n(&m_busyMask, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&m_readySlot, -1, __ATOMIC_RELAXED);
    __atomic_store_n(&m_captured, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&m_errors, 0U, __ATOMIC_RELAXED);

    /* 步骤 2: 创建 DVP 控制器（内部产生 XCLK，DVP 输入=输出 RGB565，8-bit） */
    esp_cam_ctlr_dvp_pin_config_t pin_cfg = {};
    pin_cfg.data_width = CAM_CTLR_DATA_WIDTH_8;
    for (uint8_t i = 0; i < 8; ++i) {
        pin_cfg.data_io[i] = m_cfg.data_io[i];
    }
    pin_cfg.vsync_io = m_cfg.vsync_io;
    pin_cfg.de_io = m_cfg.de_io;
    pin_cfg.pclk_io = m_cfg.pclk_io;
    pin_cfg.xclk_io = m_cfg.xclk_io;

    esp_cam_ctlr_dvp_config_t dvp = {};
    dvp.ctlr_id = 0;
    dvp.clk_src = CAM_CLK_SRC_DEFAULT;
    dvp.h_res = m_cfg.width;
    dvp.v_res = m_cfg.height;
    dvp.input_data_color_type = CAM_CTLR_COLOR_RGB565;
    dvp.output_data_color_type = CAM_CTLR_COLOR_RGB565;
    dvp.dma_burst_size = 64;
    dvp.pin = &pin_cfg;
    dvp.bk_buffer_dis = 1;
    dvp.xclk_freq = m_cfg.xclk_hz;
    dvp.cam_data_width = 8;
    dvp.byte_swap_en = false;   /* 保留传感器的 RGB565_BE 字节序，预览阶段转换 */
    dvp.bit_swap_en = false;
    esp_err_t ret = esp_cam_new_dvp_ctlr(&dvp, &m_ctlr);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "创建 DVP 控制器失败: %s", esp_err_to_name(ret));
        deinit();
        return ret;
    }

    /* 步骤 3: 分配 PSRAM DMA 帧缓冲；若 PSRAM DMA 不可用则初始化失败 */
    m_frameBytes = static_cast<size_t>(m_cfg.width) * m_cfg.height * 2U;
    for (uint8_t i = 0; i < m_cfg.frame_count; ++i) {
        m_frames[i] = esp_cam_ctlr_alloc_buffer(m_ctlr, m_frameBytes,
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA);
        if (m_frames[i] == nullptr) {
            ESP_LOGE(TAG, "摄像头帧缓冲[%u]分配失败 (%u 字节)", i, static_cast<unsigned>(m_frameBytes));
            deinit();
            return ESP_ERR_NO_MEM;
        }
    }

    /* 步骤 4: 在已注入的 I2C 总线上建立 SCCB，探测 OV3660 */
    sccb_i2c_config_t sccb_cfg = {};
    sccb_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    sccb_cfg.device_address = 0x3C;
    sccb_cfg.scl_speed_hz = m_cfg.sccb_hz;
    sccb_cfg.addr_bits_width = 16;
    sccb_cfg.val_bits_width = 8;
    ret = sccb_new_i2c_io(m_i2c.handle(), &sccb_cfg, &m_sccb);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "创建 SCCB IO 失败: %s", esp_err_to_name(ret));
        deinit();
        return ret;
    }
    esp_cam_sensor_config_t sensor_cfg = {};
    sensor_cfg.sccb_handle = m_sccb;
    sensor_cfg.reset_pin = m_cfg.reset_io;
    sensor_cfg.pwdn_pin = m_cfg.pwdn_io;
    sensor_cfg.xclk_pin = m_cfg.xclk_io;
    sensor_cfg.xclk_freq_hz = m_cfg.xclk_hz;
    sensor_cfg.sensor_port = ESP_CAM_SENSOR_DVP;
    m_sensor = ov3660_detect(&sensor_cfg);
    if (m_sensor == nullptr) {
        ESP_LOGE(TAG, "未检测到 OV3660（SCCB 0x3C）");
        deinit();
        return ESP_ERR_NOT_FOUND;
    }

    /* 步骤 5: 选择官方 OV3660 RGB565_BE 240x240 格式并配置 */
    esp_cam_sensor_format_array_t formats = {};
    ret = esp_cam_sensor_query_format(m_sensor, &formats);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "查询 OV3660 输出格式失败");
        deinit();
        return ret;
    }
    const esp_cam_sensor_format_t *selected = nullptr;
    for (uint32_t i = 0; i < formats.count; ++i) {
        const esp_cam_sensor_format_t &fmt = formats.format_array[i];
        if (fmt.format == ESP_CAM_SENSOR_PIXFORMAT_RGB565_BE && fmt.width == m_cfg.width &&
            fmt.height == m_cfg.height) {
            selected = &fmt;
            break;
        }
    }
    if (selected == nullptr) {
        ESP_LOGE(TAG, "OV3660 不支持所需 RGB565_BE %ux%u 格式（请检查 menuconfig）",
                 static_cast<unsigned>(m_cfg.width), static_cast<unsigned>(m_cfg.height));
        deinit();
        return ESP_ERR_NOT_SUPPORTED;
    }
    ret = esp_cam_sensor_set_format(m_sensor, selected);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "设置 OV3660 格式 %s 失败: %s", selected->name, esp_err_to_name(ret));
        deinit();
        return ret;
    }

    /* 步骤 6: 注册 DVP 回调并启动采集，再打开传感器输出流 */
    esp_cam_ctlr_evt_cbs_t cbs = {};
    cbs.on_get_new_trans = onGetNewTrans;
    cbs.on_trans_finished = onTransFinished;
    cbs.on_error = onTransError;
    ret = esp_cam_ctlr_register_event_callbacks(m_ctlr, &cbs, this);
    if (ret == ESP_OK) {
        ret = esp_cam_ctlr_enable(m_ctlr);
    }
    if (ret == ESP_OK) {
        m_enabled = true;
        ret = esp_cam_ctlr_start(m_ctlr);
    }
    if (ret == ESP_OK) {
        m_started = true;
        int enable_stream = 1;
        ret = esp_cam_sensor_ioctl(m_sensor, ESP_CAM_SENSOR_IOC_S_STREAM, &enable_stream);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "启动摄像头采集失败: %s", esp_err_to_name(ret));
        deinit();
        return ret;
    }
    m_inited = true;
    ESP_LOGI(TAG, "OV3660 已启动: %s, %ux%u RGB565_BE, XCLK=%ukHz, %u 帧缓冲",
             selected->name, static_cast<unsigned>(selected->width), static_cast<unsigned>(selected->height),
             static_cast<unsigned>(m_cfg.xclk_hz / 1000U), static_cast<unsigned>(m_cfg.frame_count));
    return ESP_OK;
}

void Ov3660Camera::deinit()
{
    if (m_sensor != nullptr) {
        if (m_started) {
            int disable_stream = 0;
            (void)esp_cam_sensor_ioctl(m_sensor, ESP_CAM_SENSOR_IOC_S_STREAM, &disable_stream);
        }
    }
    if (m_ctlr != nullptr) {
        if (m_started) {
            (void)esp_cam_ctlr_stop(m_ctlr);
        }
        if (m_enabled) {
            (void)esp_cam_ctlr_disable(m_ctlr);
        }
    }
    if (m_sensor != nullptr) {
        (void)esp_cam_sensor_del_dev(m_sensor);
        m_sensor = nullptr;
    }
    if (m_sccb != nullptr) {
        (void)esp_sccb_del_i2c_io(m_sccb);
        m_sccb = nullptr;
    }
    if (m_ctlr != nullptr) {
        (void)esp_cam_ctlr_del(m_ctlr);
        m_ctlr = nullptr;
    }
    for (uint8_t i = 0; i < m_cfg.frame_count && i < 3; ++i) {
        if (m_frames[i] != nullptr) {
            heap_caps_free(m_frames[i]);
            m_frames[i] = nullptr;
        }
    }
    m_started = false;
    m_enabled = false;
    m_inited = false;
}

esp_err_t Ov3660Camera::acquireFrame(CameraFrame *out, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(out != nullptr, ESP_ERR_INVALID_ARG, TAG, "输出指针为空");
    *out = {};
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "摄像头尚未初始化");
    if (xSemaphoreTake(m_frameSem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    int32_t slot = __atomic_exchange_n(&m_readySlot, -1, __ATOMIC_ACQ_REL);
    if (slot < 0 || slot >= m_cfg.frame_count) {
        return ESP_ERR_NOT_FOUND;
    }
    out->data = static_cast<const uint8_t *>(m_frames[slot]);
    out->bytes = m_frameBytes;
    out->width = m_cfg.width;
    out->height = m_cfg.height;
    out->slot = slot;
    return ESP_OK;
}

void Ov3660Camera::releaseFrame(int32_t slot)
{
    if (slot >= 0 && slot < m_cfg.frame_count) {
        __atomic_fetch_and(&m_busyMask, ~(1U << slot), __ATOMIC_RELEASE);
    }
}
