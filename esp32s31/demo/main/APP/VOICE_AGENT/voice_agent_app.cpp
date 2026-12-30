/*
 * 第一页：电脑端 Agent 语音交互界面
 * 当前阶段使用本地回环状态机验证 UI/触摸/麦克风电平；真实 PC 传输由后续 AgentLink 接入。
 * 约束：LVGL 事件只投递动作；UI 更新在 LVGL 锁内由应用任务执行。
 */
#include "voice_agent_app.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "agent_model.hpp"
#include "agent_view.hpp"
#include "board_pins.hpp"
#include "display_lvgl.hpp"
#include "dual_mic.hpp"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lcd.hpp"
#include "my_iic.hpp"
#include "my_i2s.hpp"
#include "my_spi.hpp"
#include "touch.hpp"
#include "lvgl.h"

namespace {

constexpr const char *TAG = "VOICE_AGENT";
constexpr uint32_t kUploadMs = 900;
constexpr uint32_t kLoopbackWorkMs = 3200;
constexpr int64_t kUiRefreshUs = 200 * 1000;

constexpr uint32_t kColorOffline = 0xAEAEB2;
constexpr uint32_t kColorReady = 0x30D158;
constexpr uint32_t kColorListening = 0xFF453A;
constexpr uint32_t kColorSending = 0x3F9EFF;
constexpr uint32_t kColorWorking = 0xFF9F0A;
constexpr uint32_t kColorPaused = 0xFF9F0A;
constexpr uint32_t kColorError = 0xFF453A;
constexpr uint32_t kColorTalkIdle = 0x0974DF;
constexpr uint32_t kColorTalkRecording = 0xC62828;
constexpr uint32_t kColorTalkDisabled = 0x2C2C2E;

struct AppContext {
    QueueHandle_t actions = nullptr;
    AgentView view;
    DisplayLvgl *display = nullptr;
};

struct RuntimeState {
    LinkState link = LinkState::Online;
    AgentPageState state = AgentPageState::Ready;
    bool recording = false;
    bool sending_queued = false;
    uint8_t queued = 0;
    uint8_t upload_pct = 0;
    uint32_t work_elapsed_ms = 0;
    uint32_t recorded_ms = 0;
    int64_t state_since_us = 0;
    int64_t rec_since_us = 0;
    char notice[96] = {};
};

AppContext g_ctx;

/* ----------------------------- 板级配置装配 ----------------------------- */

SpiBusConfig makeSpiConfig()
{
    SpiBusConfig cfg;
    cfg.host = SPI2_HOST;
    cfg.sclk_io = board_pins::kLcdSclk;
    cfg.data0_io = board_pins::kLcdData0;
    cfg.data1_io = board_pins::kLcdData1;
    cfg.data2_io = board_pins::kLcdData2;
    cfg.data3_io = board_pins::kLcdData3;
    cfg.max_transfer_bytes = static_cast<size_t>(board_pins::kLcdWidth) * board_pins::kLcdHeight * 2U;
    return cfg;
}

LcdConfig makeLcdConfig()
{
    LcdConfig cfg;
    cfg.cs_io = board_pins::kLcdCs;
    cfg.reset_io = board_pins::kLcdReset;
    cfg.backlight_io = board_pins::kLcdBacklight;
    cfg.backlight_pwm = true;
    cfg.backlight_pwm_hz = 20 * 1000;
    cfg.width = board_pins::kLcdWidth;
    cfg.height = board_pins::kLcdHeight;
    cfg.bits_per_pixel = 16;
    cfg.rgb_order = LCD_RGB_ELEMENT_ORDER_RGB;
    cfg.pclk_hz = board_pins::kLcdPclkHz;
    return cfg;
}

I2cBusConfig makeI2cConfig()
{
    I2cBusConfig cfg;
    cfg.scl_io = board_pins::kI2cScl;
    cfg.sda_io = board_pins::kI2cSda;
    cfg.clk_hz = 400 * 1000;
    cfg.port = I2C_NUM_0;
    return cfg;
}

TouchConfig makeTouchConfig()
{
    TouchConfig cfg;
    cfg.int_io = board_pins::kTouchInt;
    cfg.rst_io = GPIO_NUM_NC;
    cfg.x_max = board_pins::kLcdHeight;
    cfg.y_max = board_pins::kLcdWidth;
    cfg.swap_xy = true;
    cfg.mirror_x = true;
    cfg.mirror_y = false;
    return cfg;
}

I2sBusConfig makeI2sConfig()
{
    I2sBusConfig cfg;
    cfg.bclk_io = board_pins::kI2sBclk;
    cfg.ws_io = board_pins::kI2sWs;
    cfg.din_io = board_pins::kI2sDin;
    cfg.sample_rate = board_pins::kI2sSampleRate;
    return cfg;
}

DualMicConfig makeMicConfig()
{
    DualMicConfig cfg;
    cfg.block_frames = 256;
    cfg.swap_channels = false;
    return cfg;
}

/* ----------------------------- 状态机辅助 ----------------------------- */

void clearNotice(RuntimeState &rt)
{
    rt.notice[0] = '\0';
}

void setNotice(RuntimeState &rt, const char *text)
{
    strlcpy(rt.notice, text, sizeof(rt.notice));
}

void startSending(RuntimeState &rt, int64_t now, bool queued_item)
{
    rt.recording = false;
    rt.state = AgentPageState::Sending;
    rt.sending_queued = queued_item;
    rt.upload_pct = 0;
    rt.work_elapsed_ms = 0;
    rt.state_since_us = now;
    clearNotice(rt);
}

void stopRecording(RuntimeState &rt, int64_t now)
{
    rt.recorded_ms = static_cast<uint32_t>((now - rt.rec_since_us) / 1000);
    rt.recording = false;

    if (rt.state == AgentPageState::Ready || rt.state == AgentPageState::Done ||
        rt.state == AgentPageState::Error) {
        startSending(rt, now, false);
        ESP_LOGI(TAG, "本地回环: 录音 %ums，开始模拟发送", static_cast<unsigned>(rt.recorded_ms));
        return;
    }

    if (rt.queued < kMaxQueuedRequests) {
        ++rt.queued;
        clearNotice(rt);
        ESP_LOGI(TAG, "本地回环: 录音 %ums，已排队 %u 条", static_cast<unsigned>(rt.recorded_ms),
                 static_cast<unsigned>(rt.queued));
    } else {
        setNotice(rt, "排队已满，请等待当前任务完成。");
    }
}

void handleTalkPress(RuntimeState &rt, int64_t now, bool mic_ok)
{
    if (rt.link == LinkState::Offline || !mic_ok || rt.recording) {
        return;
    }
    if (rt.state == AgentPageState::Sending) {
        setNotice(rt, "语音正在发送，请稍候。");
        return;
    }
    rt.recording = true;
    rt.rec_since_us = now;
    clearNotice(rt);
    ESP_LOGI(TAG, "按下开始录音");
}

void handleTalkRelease(RuntimeState &rt, int64_t now, bool mic_ok)
{
    if (!mic_ok || !rt.recording) {
        return;
    }
    stopRecording(rt, now);
}

void handleQuickCommand(RuntimeState &rt, UiAction action, int64_t now)
{
    if (rt.recording) {
        setNotice(rt, "录音中，请先松开录音键。");
        return;
    }
    if (rt.link == LinkState::Offline) {
        setNotice(rt, "电脑离线，请检查连接。");
        return;
    }

    const bool active = rt.state == AgentPageState::Sending || rt.state == AgentPageState::Working ||
                        rt.state == AgentPageState::Paused;

    switch (action) {
    case UiAction::Yes:
        if (rt.state == AgentPageState::Paused) {
            rt.state = AgentPageState::Working;
            rt.state_since_us = now - static_cast<int64_t>(rt.work_elapsed_ms) * 1000;
            clearNotice(rt);
            ESP_LOGI(TAG, "本地回环: YES 继续任务");
        } else if (rt.state == AgentPageState::Sending) {
            setNotice(rt, "语音正在发送，请稍候。");
        } else if (rt.state == AgentPageState::Working) {
            setNotice(rt, "已发送 YES。");
        } else {
            setNotice(rt, "当前没有进行中的任务。");
        }
        break;
    case UiAction::No:
        if (rt.state == AgentPageState::Sending) {
            setNotice(rt, "语音正在发送，请稍候。");
        } else if (active) {
            setNotice(rt, "已发送 NO。");
        } else {
            setNotice(rt, "当前没有进行中的任务。");
        }
        break;
    case UiAction::Pause:
        if (rt.state == AgentPageState::Working) {
            rt.work_elapsed_ms = static_cast<uint32_t>((now - rt.state_since_us) / 1000);
            rt.state = AgentPageState::Paused;
            rt.state_since_us = now;
            clearNotice(rt);
            ESP_LOGI(TAG, "本地回环: PAUSE 暂停任务");
        } else if (rt.state == AgentPageState::Paused) {
            setNotice(rt, "任务已暂停。");
        } else if (rt.state == AgentPageState::Sending) {
            setNotice(rt, "语音正在发送，请稍候。");
        } else {
            setNotice(rt, "当前没有可暂停的任务。");
        }
        break;
    case UiAction::Skip:
        if (rt.state == AgentPageState::Sending) {
            setNotice(rt, "语音正在发送，请稍候。");
        } else if (active) {
            setNotice(rt, "已发送 SKIP，跳过当前步骤。");
        } else {
            setNotice(rt, "当前没有进行中的任务。");
        }
        break;
    default:
        break;
    }
}

void handleAction(RuntimeState &rt, UiAction action, int64_t now, bool mic_ok)
{
    switch (action) {
    case UiAction::TalkPress:
        handleTalkPress(rt, now, mic_ok);
        break;
    case UiAction::TalkRelease:
        handleTalkRelease(rt, now, mic_ok);
        break;
    default:
        handleQuickCommand(rt, action, now);
        break;
    }
}

void advanceState(RuntimeState &rt, int64_t now, bool mic_ok)
{
    if (rt.link == LinkState::Offline || !mic_ok) {
        return;
    }

    if (rt.state == AgentPageState::Sending) {
        const uint32_t elapsed_ms = static_cast<uint32_t>((now - rt.state_since_us) / 1000);
        const uint32_t pct = elapsed_ms * 100U / kUploadMs;
        rt.upload_pct = static_cast<uint8_t>(pct > 100U ? 100U : pct);
        if (elapsed_ms >= kUploadMs) {
            rt.state = AgentPageState::Working;
            rt.sending_queued = false;
            rt.work_elapsed_ms = 0;
            rt.state_since_us = now;
            clearNotice(rt);
            ESP_LOGI(TAG, "本地回环: 发送完成，Agent 开始处理");
        }
    } else if (rt.state == AgentPageState::Working) {
        rt.work_elapsed_ms = static_cast<uint32_t>((now - rt.state_since_us) / 1000);
        if (rt.work_elapsed_ms >= kLoopbackWorkMs) {
            if (rt.queued > 0) {
                --rt.queued;
                startSending(rt, now, true);
                ESP_LOGI(TAG, "本地回环: 开始发送排队的语音，剩余 %u 条",
                         static_cast<unsigned>(rt.queued));
            } else {
                rt.state = AgentPageState::Done;
                rt.state_since_us = now;
                clearNotice(rt);
                ESP_LOGI(TAG, "本地回环: 任务完成");
            }
        }
    }
}

/* ------------------------------ 音频电平 ------------------------------ */

float dbfsFromSum(uint64_t sum_sq, size_t frames)
{
    if (frames == 0) {
        return -90.0f;
    }
    float rms = std::sqrt(static_cast<float>(sum_sq) / static_cast<float>(frames)) / 32768.0f;
    if (rms < 1e-6f) {
        return -90.0f;
    }
    float db = 20.0f * std::log10(rms);
    return db < -90.0f ? -90.0f : (db > 0.0f ? 0.0f : db);
}

int levelPercent(float db)
{
    if (db <= -60.0f) return 0;
    if (db >= 0.0f) return 100;
    return static_cast<int>((db + 60.0f) * 100.0f / 60.0f);
}

/* ------------------------------- UI 渲染 ------------------------------- */

void renderUi(RuntimeState &rt, int64_t now, float db, int level_pct, bool mic_ok)
{
    const bool offline = rt.link == LinkState::Offline;
    const bool idle_recording = rt.recording && (rt.state == AgentPageState::Ready ||
                                                  rt.state == AgentPageState::Done ||
                                                  rt.state == AgentPageState::Error);
    const bool show_upload = !offline && mic_ok && rt.state == AgentPageState::Sending && !rt.recording;

    const char *state_text = "就绪";
    uint32_t state_dot = kColorReady;
    if (offline) {
        state_text = "离线";
        state_dot = kColorOffline;
    } else if (!mic_ok) {
        state_text = "出错";
        state_dot = kColorError;
    } else if (idle_recording) {
        state_text = "录音中";
        state_dot = kColorListening;
    } else {
        switch (rt.state) {
        case AgentPageState::Ready:
            state_text = "就绪";
            state_dot = kColorReady;
            break;
        case AgentPageState::Sending:
            state_text = "发送中";
            state_dot = kColorSending;
            break;
        case AgentPageState::Working:
            state_text = "处理中";
            state_dot = kColorWorking;
            break;
        case AgentPageState::Paused:
            state_text = "已暂停";
            state_dot = kColorPaused;
            break;
        case AgentPageState::Done:
            state_text = "已完成";
            state_dot = kColorReady;
            break;
        case AgentPageState::Error:
            state_text = "出错";
            state_dot = kColorError;
            break;
        case AgentPageState::Offline:
            state_text = "离线";
            state_dot = kColorOffline;
            break;
        default:
            break;
        }
    }

    char detail[96];
    if (offline) {
        strlcpy(detail, "电脑连接不可用，请检查后重试。", sizeof(detail));
    } else if (!mic_ok) {
        strlcpy(detail, "麦克风不可用，请检查硬件。", sizeof(detail));
    } else if (rt.notice[0] != '\0') {
        strlcpy(detail, rt.notice, sizeof(detail));
    } else if (rt.recording) {
        switch (rt.state) {
        case AgentPageState::Sending:
            strlcpy(detail, "发送中，正在录制下一条。", sizeof(detail));
            break;
        case AgentPageState::Working:
            strlcpy(detail, "处理中，正在录制下一条。", sizeof(detail));
            break;
        case AgentPageState::Paused:
            strlcpy(detail, "已暂停，正在录制下一条。", sizeof(detail));
            break;
        default:
            strlcpy(detail, "正在录音，松开停止并发送。", sizeof(detail));
            break;
        }
    } else {
        switch (rt.state) {
        case AgentPageState::Sending:
            if (rt.queued > 0) {
                std::snprintf(detail, sizeof(detail), "发送中，已排队 %u 条。",
                              static_cast<unsigned>(rt.queued));
            } else if (rt.sending_queued) {
                strlcpy(detail, "正在发送排队的语音...", sizeof(detail));
            } else {
                strlcpy(detail, "正在把语音发送到电脑...", sizeof(detail));
            }
            break;
        case AgentPageState::Working:
            if (rt.queued > 0) {
                std::snprintf(detail, sizeof(detail), "处理中，已排队 %u 条语音。",
                              static_cast<unsigned>(rt.queued));
            } else {
                strlcpy(detail, "助手正在处理你的请求。", sizeof(detail));
            }
            break;
        case AgentPageState::Paused:
            if (rt.queued > 0) {
                std::snprintf(detail, sizeof(detail), "已暂停，已排队 %u 条语音。",
                              static_cast<unsigned>(rt.queued));
            } else {
                strlcpy(detail, "已暂停，点 YES 继续或录音排队。", sizeof(detail));
            }
            break;
        case AgentPageState::Done:
            strlcpy(detail, "任务完成，按住说话开始下一条。", sizeof(detail));
            break;
        case AgentPageState::Error:
            strlcpy(detail, "发送失败，请检查电脑连接后重试。", sizeof(detail));
            break;
        default:
            strlcpy(detail, "按住说话，说出你的请求。", sizeof(detail));
            break;
        }
    }

    const char *record_state = "按住录音";
    if (offline) {
        record_state = "电脑离线";
    } else if (!mic_ok) {
        record_state = "无法录音";
    } else if (rt.recording) {
        record_state = idle_recording ? "正在录音" : "录制下一条";
    } else {
        switch (rt.state) {
        case AgentPageState::Sending:
            record_state = "正在发送";
            break;
        case AgentPageState::Working:
            record_state = "任务处理中";
            break;
        case AgentPageState::Paused:
            record_state = "任务已暂停";
            break;
        default:
            record_state = "按住录音";
            break;
        }
    }

    const char *talk_label = "按住说话";
    uint32_t talk_color = kColorTalkIdle;
    if (offline) {
        talk_label = "离线";
        talk_color = kColorTalkDisabled;
    } else if (!mic_ok) {
        talk_label = "等待";
        talk_color = kColorTalkDisabled;
    } else if (rt.recording) {
        talk_label = idle_recording ? "松开发送" : "松开排队";
        talk_color = kColorTalkRecording;
    } else if (rt.state == AgentPageState::Sending) {
        talk_label = "等待";
        talk_color = kColorTalkDisabled;
    }

    const char *hint = "按住开始录音";
    if (offline) {
        hint = "请检查电脑连接";
    } else if (!mic_ok) {
        hint = "请检查麦克风";
    } else if (rt.recording) {
        hint = idle_recording ? "松开停止并发送" : "松开后排队发送";
    } else {
        switch (rt.state) {
        case AgentPageState::Sending:
            hint = "正在发送，请稍候";
            break;
        case AgentPageState::Working:
            hint = "按住录音可排队下一条";
            break;
        case AgentPageState::Paused:
            hint = "按住录音可排队";
            break;
        case AgentPageState::Done:
            hint = "按住开始下一条";
            break;
        case AgentPageState::Error:
            hint = "检查电脑后重试";
            break;
        default:
            hint = "按住开始录音";
            break;
        }
    }

    uint32_t timer_seconds = 0;
    if (rt.recording) {
        timer_seconds = static_cast<uint32_t>((now - rt.rec_since_us) / 1000000);
    } else if (rt.state == AgentPageState::Sending) {
        timer_seconds = static_cast<uint32_t>((now - rt.state_since_us) / 1000000);
    } else if (rt.state == AgentPageState::Working || rt.state == AgentPageState::Paused ||
               rt.state == AgentPageState::Done) {
        timer_seconds = rt.work_elapsed_ms / 1000U;
    }

    char meter_value[24];
    int bar_percent = 0;
    if (show_upload) {
        std::snprintf(meter_value, sizeof(meter_value), "%u%%", static_cast<unsigned>(rt.upload_pct));
        bar_percent = rt.upload_pct;
    } else {
        const int rounded_db = mic_ok ? static_cast<int>(std::lround(db)) : -60;
        const int clamped_db = rounded_db < -90 ? -90 : (rounded_db > 0 ? 0 : rounded_db);
        std::snprintf(meter_value, sizeof(meter_value), "%d dB", clamped_db);
        bar_percent = mic_ok ? level_pct : 0;
    }

    DisplayLvgl *display = g_ctx.display;
    if (display == nullptr || !display->lock(1000)) {
        return;
    }
    (void)g_ctx.view.setStateText(state_text);
    (void)g_ctx.view.setStateDot(state_dot);
    (void)g_ctx.view.setDetail(detail);
    (void)g_ctx.view.setLinkText(offline ? "电脑离线" : "电脑在线");
    (void)g_ctx.view.setTimer(timer_seconds);
    (void)g_ctx.view.setMeterTitle(show_upload ? "发送进度" : "麦克风电平");
    (void)g_ctx.view.setMeterValue(meter_value);
    (void)g_ctx.view.setMeterPercent(bar_percent);
    (void)g_ctx.view.setRecordState(record_state);
    (void)g_ctx.view.setTalkButton(talk_label, talk_color);
    (void)g_ctx.view.setHint(hint);
    display->unlock();
}

} // namespace

/* ------------------------------- 主入口 ------------------------------- */

void voice_agent_app(void)
{
    static MySpi g_spi(makeSpiConfig());
    static MyIic g_i2c(makeI2cConfig());
    static Lcd g_lcd(g_spi, makeLcdConfig());
    static Touch g_touch(g_i2c, makeTouchConfig());

    ESP_ERROR_CHECK(g_spi.init());
    ESP_ERROR_CHECK(g_i2c.init());
    ESP_ERROR_CHECK(g_lcd.init());
    ESP_ERROR_CHECK(g_touch.init());

    g_ctx.actions = xQueueCreate(16, sizeof(UiAction));
    ESP_ERROR_CHECK(g_ctx.actions != nullptr ? ESP_OK : ESP_ERR_NO_MEM);

    static DisplayLvgl g_display;
    ESP_ERROR_CHECK(g_display.init(g_lcd, g_touch));
    g_ctx.display = &g_display;

    ESP_ERROR_CHECK(g_display.lock(1000) ? ESP_OK : ESP_ERR_TIMEOUT);
    const esp_err_t view_ret = g_ctx.view.init(g_ctx.actions);
    if (view_ret == ESP_OK) {
        lv_obj_invalidate(lv_screen_active());
    }
    g_display.unlock();
    ESP_ERROR_CHECK(view_ret);

    ESP_ERROR_CHECK(g_lcd.setBacklight(true));

    static MyI2s g_i2s(makeI2sConfig());
    static DualMic g_mic(g_i2s, makeMicConfig());
    bool mic_ok = false;
    if (g_i2s.init() == ESP_OK && g_mic.init() == ESP_OK) {
        mic_ok = true;
    } else {
        ESP_LOGE(TAG, "双 Mic 初始化失败，录音功能不可用");
    }

    RuntimeState rt;
    rt.link = LinkState::Online; /* 第一页先用本地回环验证 UI 状态流 */
    rt.state = mic_ok ? AgentPageState::Ready : AgentPageState::Error;
    const int64_t boot_now = esp_timer_get_time();
    rt.state_since_us = boot_now;
    rt.rec_since_us = boot_now;

    int16_t pcm[256 * 2];
    float db_l = -90.0f;
    float db_r = -90.0f;
    int64_t last_render = 0;
    bool dirty = true;

    renderUi(rt, boot_now, -90.0f, 0, mic_ok);
    ESP_LOGI(TAG, "第一页已启动（本地回环 UI 验收模式），mic=%s", mic_ok ? "OK" : "FAIL");

    while (1) {
        int64_t now = esp_timer_get_time();

        UiAction action;
        while (xQueueReceive(g_ctx.actions, &action, 0) == pdTRUE) {
            handleAction(rt, action, now, mic_ok);
            dirty = true;
        }

        if (mic_ok) {
            size_t frames = 0;
            if (g_mic.readBlock(pcm, g_mic.maxBlockFrames(), &frames, 30) == ESP_OK && frames > 0) {
                uint64_t sum_l = 0;
                uint64_t sum_r = 0;
                for (size_t i = 0; i < frames; ++i) {
                    const int32_t l = pcm[i * 2];
                    const int32_t r = pcm[i * 2 + 1];
                    sum_l += static_cast<uint64_t>(l * l);
                    sum_r += static_cast<uint64_t>(r * r);
                }
                const float new_l = dbfsFromSum(sum_l, frames);
                const float new_r = dbfsFromSum(sum_r, frames);
                db_l = db_l <= -89.9f ? new_l : (db_l * 0.65f + new_l * 0.35f);
                db_r = db_r <= -89.9f ? new_r : (db_r * 0.65f + new_r * 0.35f);
            }
        }

        now = esp_timer_get_time();
        advanceState(rt, now, mic_ok);

        if (dirty || now - last_render >= kUiRefreshUs) {
            const float db = db_l > db_r ? db_l : db_r;
            renderUi(rt, now, db, levelPercent(db), mic_ok);
            last_render = now;
            dirty = false;
        }

        if (!mic_ok) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}
