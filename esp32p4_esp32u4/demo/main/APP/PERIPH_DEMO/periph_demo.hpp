#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 板载外设（AXP2101 / KEY / SD / CS43131 / MIC）硬件初始化入口
 * @note 必须在 lcd_touch_demo() 之后调用（依赖 ESP_LDO_V04=1.8V 与 GPIO28/29 共享 I2C 总线已就绪）
 */
void periph_demo(void);

/**
 * @brief 按键轮询与松开事件任务（由 freertos_demo 统一注册）
 */
void key_test_task(void *pvParameters);

/**
 * @brief 全外设综合测试任务（PMIC 状态 / SD 热插拔与读写 / CS43131 正弦波与耳机状态 / MIC PCM 统计），
 *        同时独占执行 UI 的音量、静音、试听请求并维护 PeriphUiInfo 快照，避免多任务并发访问 I2C/I2S
 */
void periph_test_task(void *pvParameters);

/* ---------------- 供 BOARD_UI 使用的只读快照与请求接口（不并发访问 I2C/I2S） ---------------- */
typedef struct {
    unsigned pmic_ok;
    unsigned bat_present;
    unsigned vbus_present;
    unsigned charging;
    unsigned battery_pct_valid;
    unsigned battery_pct;
    unsigned aldo1_mv;
    unsigned aldo3_mv;
    unsigned dac_ok;
    unsigned dac_volume;
    unsigned dac_muted;
    unsigned hp_present;
    unsigned sd_mounted;
    unsigned sd_capacity_mb;
    unsigned sd_free_mb;
    unsigned key_clicks;
    int mic_peak;
} PeriphUiInfo;

void periph_ui_get_info(PeriphUiInfo *out);
void periph_ui_volume_step(int delta_percent);
void periph_ui_toggle_mute(void);
void periph_ui_request_tone(void);

/* ---------------- 供音乐播放器 / USB SD 仲裁服务复用已初始化硬件 ---------------- */
#ifdef __cplusplus
class SdCard;
class Cs43131;
class MyI2s;
extern "C" {
#endif

/** DAC/I2S1 会话互斥锁：播放器在整个 DAC 工作期间持有；提示音仅在拿到锁时执行 */
int periph_demo_dac_lock(unsigned timeout_ms);   /* 返回 1=成功，0=超时 */
void periph_demo_dac_unlock(void);

Cs43131 *periph_demo_dac(void);
MyI2s *periph_demo_dac_i2s(void);
SdCard *periph_demo_sd(void);
void periph_demo_get_volume(unsigned char *vol_percent, unsigned char *muted);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
}
#endif
