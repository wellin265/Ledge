/*
 * 板载外设综合测试业务层
 * 接线集中在 makeXxxConfig() 中，BSP 驱动 Config 的引脚默认 GPIO_NUM_NC：
 *   AXP2101：与触摸共用 I2C（SCL=28, SDA=29，器件 100kHz），PMIC_IRQ=GPIO23；ALDO1=1.8V、ALDO3=3.3V
 *   KEY    ：GPIO13，按下低有效，与 PMIC PWRON 共用物理按键（长按 4s PMIC 硬件关机）
 *   SD     ：硬件 SDIO1 = IDF Slot0（CLK=43, CMD=44, D0=39, D1=40, D2=41, D3=42, DET=45 插卡拉低）
 *   CS43131：I2C1（SCL=50, SDA=51 @100kHz），RST=54，ASP（BCK=53, LRCK=52, SDIN=49），板上晶振供 MCLK
 *   MIC    ：ZTS6672 标准 I2S（CLK=22, WS=20, DIN=21，I2S0 RX，16kHz）
 */
#include "periph_demo.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <inttypes.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "axp2101.hpp"
#include "cs43131.hpp"
#include "key.hpp"
#include "lcd_touch_demo.hpp"
#include "mic.hpp"
#include "my_i2s.hpp"
#include "my_iic.hpp"
#include "sd_card.hpp"
#include "board_ui.hpp"
#include "usb_sd_service.hpp"
#include "audio_player.hpp"

static const char *TAG = "PERIPH_DEMO";

/* 测试程序可调参数 */
static constexpr uint32_t CS43131_MCLK_FREQ_HZ = 24576000; /* 原理图 X5 实测为 24.576MHz，采样率自动对应 48kHz */
static constexpr uint8_t DAC_TEST_VOLUME_PERCENT = 40;     /* 正弦波提示音音量，避免过响 */
static constexpr uint32_t DAC_TONE_DURATION_MS = 1200;     /* 每次提示音时长 */
static constexpr uint16_t MIC_TEST_FRAMES = 256;           /* MIC 单次块帧数 */
static constexpr uint32_t SD_RETRY_PERIOD_MS = 2000;       /* SD 插拔/未挂载轮询间隔（仅变化时做完整测试） */
static constexpr uint32_t PERIODIC_TEST_PERIOD_MS = 20000; /* 无按键操作时自动周期复测间隔 */
static constexpr float PI_F = 3.14159265358979f;

static uint32_t dacSampleRateForMclk()
{
    /* 44.1kHz 家族对应 22.5792MHz 晶振，48kHz 对应 24.576MHz 晶振，保证整数倍 MCLK */
    return (CS43131_MCLK_FREQ_HZ == 22579200U) ? 44100U : 48000U;
}

/* ---------------- 配置构造函数（业务层显式给引脚赋值） ---------------- */
static Axp2101Config makeAxpConfig()
{
    Axp2101Config cfg = {};
    cfg.irq_io = GPIO_NUM_23; /* PMIC_IRQ */
    cfg.aldo1_mv = 1800;
    cfg.aldo3_mv = 3300;
    return cfg;
}

static KeyConfig makeKeyConfig()
{
    KeyConfig cfg = {};
    cfg.key_io = GPIO_NUM_13;
    cfg.active_low = true;
    cfg.internal_pullup = true;
    cfg.debounce_ms = 30;
    cfg.long_press_guard_ms = 3500; /* 小于 PMIC 4s 硬件关机时间 */
    return cfg;
}

static SdCardConfig makeSdConfig()
{
    SdCardConfig cfg = {};
    cfg.clk_io = GPIO_NUM_43;
    cfg.cmd_io = GPIO_NUM_44;
    cfg.d0_io = GPIO_NUM_39;
    cfg.d1_io = GPIO_NUM_40;
    cfg.d2_io = GPIO_NUM_41;
    cfg.d3_io = GPIO_NUM_42;
    cfg.cd_io = GPIO_NUM_45;
    cfg.cd_active_low = true; /* 插卡拉低 */
    cfg.bus_width = 4;
    cfg.slot = SDMMC_HOST_SLOT_0;
    cfg.max_freq_khz = SDMMC_FREQ_HIGHSPEED; /* 保留 40MHz 高频：配合输入采样延迟相位与常开时钟保障信号余量 */
    return cfg;
}

static I2cBusConfig makeAudioI2cConfig()
{
    I2cBusConfig cfg = {};
    cfg.port = I2C_NUM_1;     /* 触摸+PMIC 用 I2C0(GPIO28/29)，音频 DAC 独立用 I2C1(GPIO50/51) */
    cfg.scl_io = GPIO_NUM_50; /* AUDIO_SCL_1V8 */
    cfg.sda_io = GPIO_NUM_51; /* AUDIO_SDA_1V8 */
    cfg.clk_hz = 100 * 1000;
    cfg.internal_pullup = true;
    return cfg;
}

static Cs43131Config makeDacConfig()
{
    Cs43131Config cfg = {};
    cfg.rst_io = GPIO_NUM_54; /* DAC_RST_1V8 */
    cfg.mclk_freq_hz = CS43131_MCLK_FREQ_HZ;
    cfg.xtal_is_crystal = true;
    cfg.xtal_bias_reg = (CS43131_MCLK_FREQ_HZ == 22579200U) ? 0x04 : 0x06;
    cfg.asp_master = false;   /* P4 作 I2S master，CS43131 ASP 作 slave */
    cfg.default_volume_percent = DAC_TEST_VOLUME_PERCENT;
    return cfg;
}

static I2sBusConfig makeDacI2sConfig()
{
    I2sBusConfig cfg = {};
    cfg.port = I2S_NUM_1;     /* TX 独立使用 I2S1，RX 使用 I2S0 */
    cfg.is_tx = true;
    cfg.bclk_io = GPIO_NUM_53; /* DAC_BCK_1V8 */
    cfg.ws_io = GPIO_NUM_52;   /* DAC_LRCK_1V8 */
    cfg.dout_io = GPIO_NUM_49; /* DAC_SDIN_1V8（DAC 的数据输入脚，对应 P4 的 DOUT） */
    cfg.mclk_io = GPIO_NUM_NC; /* MCLK 由板上晶振提供，不占 P4 引脚 */
    /* DMA 8*512=4096 帧立体声：48kHz 下约 85ms 输出缓冲（44.1kHz 下约 93ms；原 4*256 在 44.1kHz 下仅约 23ms，SD 短暂停顿就会欠载出沙沙声） */
    cfg.dma_desc_num = 8;
    cfg.dma_frame_num = 512;
    cfg.sample_rate = dacSampleRateForMclk();
    cfg.slot_bits = I2S_DATA_BIT_WIDTH_32BIT;
    cfg.slot_mode = I2S_SLOT_MODE_STEREO;
    return cfg;
}

static I2sBusConfig makeMicI2sConfig()
{
    I2sBusConfig cfg = {};
    cfg.port = I2S_NUM_0;     /* 标准 I2S RX 挂 I2S0 */
    cfg.is_tx = false;
    cfg.bclk_io = GPIO_NUM_22; /* I2S_CLK */
    cfg.ws_io = GPIO_NUM_20;   /* I2S_WS */
    cfg.din_io = GPIO_NUM_21;  /* I2S_DIN */
    cfg.mclk_io = GPIO_NUM_NC;
    cfg.sample_rate = 16000;
    cfg.slot_bits = I2S_DATA_BIT_WIDTH_32BIT;
    cfg.slot_mode = I2S_SLOT_MODE_STEREO; /* 同时读 L/R 两个时隙以便测试自动识别实际声道 */
    return cfg;
}

static MicConfig makeMicConfig()
{
    MicConfig cfg = {};
    cfg.block_frames = MIC_TEST_FRAMES;
    cfg.stereo_out = true; /* 测试程序输出交错 L/R 并分别统计 */
    return cfg;
}

/* 文件作用域对象指针与总线实例 */
static MyIic g_audio_i2c(makeAudioI2cConfig());
static MyI2s g_dac_i2s(makeDacI2sConfig());
static MyI2s g_mic_i2s(makeMicI2sConfig());

static Axp2101 *g_pmic = nullptr;
static Key *g_key = nullptr;
static SdCard *g_sd = nullptr;
static Cs43131 *g_dac = nullptr;
static SemaphoreHandle_t g_dac_mux = nullptr; /* DAC/I2S1 会话锁：与音乐播放器互斥 */
static Mic *g_mic = nullptr;

static bool s_pmic_ok = false;
static bool s_dac_ok = false;
static bool s_mic_ok = false;
static bool s_periph_inited = false;
static std::atomic<uint32_t> s_click_count{0};

/* UI 与 periph_test_task 之间的请求/快照通道：硬件 I/O 全在 periph_test_task 单任务内执行 */
static std::atomic<int> s_dac_vol{DAC_TEST_VOLUME_PERCENT};
static std::atomic<bool> s_dac_muted{false};
static std::atomic<bool> s_vol_dirty{false};
static std::atomic<bool> s_req_tone{false};
static std::atomic<int> s_mic_level{0};

static portMUX_TYPE s_uiSnapMux = portMUX_INITIALIZER_UNLOCKED;
static Axp2101Status s_cached_pmic = {};
static bool s_cached_pmic_valid = false;
static bool s_cached_hp = false;
static uint32_t s_sd_cap_mb = 0;
static uint32_t s_sd_free_mb = 0;

/* MIC 窗口统计：仅在 periph_test_task 单任务内访问，用于周期/联动日志 */
static int32_t s_mic_win_lpeak = 0, s_mic_win_rpeak = 0;
static uint64_t s_mic_win_lsum = 0, s_mic_win_rsum = 0;
static size_t s_mic_win_frames = 0;

/* ---------------- 测试子项 ---------------- */
static void runPmicTest(void)
{
    if (!s_pmic_ok || g_pmic == nullptr) {
        ESP_LOGE(TAG, "[PMIC] 驱动未就绪，跳过 PMIC 测试");
        return;
    }
    Axp2101Status st = {};
    const esp_err_t ret = g_pmic->readStatus(&st);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "[PMIC] readStatus 失败: %s", esp_err_to_name(ret));
        return;
    }
    portENTER_CRITICAL(&s_uiSnapMux);
    s_cached_pmic = st;
    s_cached_pmic_valid = true;
    portEXIT_CRITICAL(&s_uiSnapMux);
    ESP_LOGI(TAG, "[PMIC] ID=0x%02X | VBUS=%d BAT=%d 充电=%d | 电量=%s%u%% | ALDO1=%s %umV(期望1800) | ALDO3=%s %umV(期望3300)",
             st.chip_id, st.vbus_present ? 1 : 0, st.bat_present ? 1 : 0, st.charging ? 1 : 0,
             st.battery_pct_valid ? "" : "N/A ", st.battery_pct,
             st.aldo1_enabled ? "ON" : "OFF", static_cast<unsigned>(st.aldo1_mv),
             st.aldo3_enabled ? "ON" : "OFF", static_cast<unsigned>(st.aldo3_mv));
    const bool ok = (st.chip_id == 0x4A) && st.aldo1_enabled && st.aldo3_enabled &&
                    (st.aldo1_mv == 1800) && (st.aldo3_mv == 3300);
    if (ok) {
        ESP_LOGI(TAG, "[PMIC] 测试通过（DCDC1 未改动）");
    } else {
        ESP_LOGE(TAG, "[PMIC] 测试异常：请核对电源轨使能与电压回读");
    }
}

static void runSdFsTest(void)
{
    if (g_sd == nullptr || !g_sd->mounted()) {
        return;
    }
    SdCardInfo info = {};
    if (g_sd->info(&info) == ESP_OK) {
        ESP_LOGI(TAG, "[SD] 已挂载: name=%s, 容量=%.2f MiB (%" PRIu64 " B), sector=%uB, 目录=%s",
                 info.name, static_cast<double>(info.capacity_bytes) / (1024.0 * 1024.0),
                 info.capacity_bytes, static_cast<unsigned>(info.sector_size), g_sd->mountPoint());
    }

    /* 列根目录（最多打印 12 项） */
    DIR *dir = opendir(g_sd->mountPoint());
    if (dir != nullptr) {
        struct dirent *ent = nullptr;
        unsigned shown = 0;
        ESP_LOGI(TAG, "[SD] 根目录前 12 项：");
        while ((ent = readdir(dir)) != nullptr && shown < 12) {
            ESP_LOGI(TAG, "[SD]   %-28s (%s)", ent->d_name, ent->d_type == DT_DIR ? "DIR" : "FILE");
            ++shown;
        }
        closedir(dir);
        ESP_LOGI(TAG, "[SD] 目录遍历完成（共打印 %u 项）", shown);
    } else {
        ESP_LOGW(TAG, "[SD] opendir 失败");
    }

    /* 非破坏性读写回环测试：写小文件 -> 读回校验 -> 删除，绝不清卡/格式化 */
    char path[64] = {};
    snprintf(path, sizeof(path), "%s/p4_periph_test.txt", g_sd->mountPoint());
    const char payload[] = "ESP32-P4 SD Slot0 FATFS R/W OK\n";
    FILE *fp = fopen(path, "wb");
    if (fp == nullptr) {
        ESP_LOGW(TAG, "[SD] 写测试文件打开失败（若卡写保护可忽略）");
        return;
    }
    const size_t w = fwrite(payload, 1, sizeof(payload), fp);
    fclose(fp);
    if (w != sizeof(payload)) {
        ESP_LOGE(TAG, "[SD] 写测试文件不完整: %u/%u B", static_cast<unsigned>(w),
                 static_cast<unsigned>(sizeof(payload)));
        return;
    }

    char rbuf[64] = {};
    fp = fopen(path, "rb");
    if (fp == nullptr) {
        ESP_LOGE(TAG, "[SD] 测试文件重开读取失败");
        (void)remove(path);
        return;
    }
    const size_t r = fread(rbuf, 1, sizeof(rbuf) - 1, fp);
    fclose(fp);
    (void)remove(path);
    if (r == sizeof(payload) && memcmp(rbuf, payload, r) == 0) {
        ESP_LOGI(TAG, "[SD] 文件写入→读回→删除测试通过");
    } else {
        ESP_LOGE(TAG, "[SD] 文件回读校验不一致 (r=%u)", static_cast<unsigned>(r));
    }
}

/* 首次自检用：已挂载则直接做完整文件系统测试 */
static void runSdTest(void)
{
    if (g_sd == nullptr) {
        return;
    }
    if (!g_sd->cardPresent()) {
        ESP_LOGI(TAG, "[SD] 当前未插卡，进入后台热插拔监听");
        return;
    }
    if (!g_sd->mounted() && g_sd->mount() != ESP_OK) {
        return;
    }
    runSdFsTest();
}

/* 周期调用：只在拔卡卸载、重新插卡挂载成功的瞬间处理，已挂载期间不反复读写用户卡 */
static void serviceSdHotplug(void)
{
    if (g_sd == nullptr) {
        return;
    }
    if (!g_sd->cardPresent()) {
        if (g_sd->mounted()) {
            ESP_LOGW(TAG, "[SD] 检测到 SD 卡拔出，卸载 FATFS");
            (void)g_sd->unmount();
        }
        return;
    }
    if (!g_sd->mounted()) {
        if (g_sd->mount() == ESP_OK) {
            runSdFsTest(); /* 仅本次挂载做一次完整测试 */
        }
    }
}

/* 播放一段 1kHz 正弦波并检查 ASP 状态，验证 CS43131 DAC 完整链路 */
static void runDacToneTestInner(const char *trigger_reason, uint32_t duration_ms)
{
    if (!s_dac_ok || g_dac == nullptr) {
        ESP_LOGW(TAG, "[CS43131] 未就绪，跳过 DAC 测试（%s）", trigger_reason);
        return;
    }
    const uint32_t fs = dacSampleRateForMclk();
    ESP_LOGI(TAG, "[CS43131] 开始 DAC 测试（%s）：Fs=%uHz, 1kHz 正弦波 %ums, 音量=%u%%%s",
             trigger_reason, static_cast<unsigned>(fs), static_cast<unsigned>(duration_ms),
             static_cast<unsigned>(s_dac_vol.load()), s_dac_muted.load() ? "(当前静音)" : "");

    if (g_dac->prepare(fs) != ESP_OK) {
        ESP_LOGE(TAG, "[CS43131] prepare 失败");
        return;
    }
    if (g_dac_i2s.setSampleRate(fs) != ESP_OK || g_dac_i2s.start() != ESP_OK) {
        ESP_LOGE(TAG, "[CS43131] 启动 I2S TX 失败");
        return;
    }

    /* 先送一小块静音，保证 DAC 使能前 BCLK/LRCK 已稳定输出 */
    int32_t silent[128 * 2] = {};
    size_t written = 0;
    (void)g_dac_i2s.writeRaw(silent, 128, &written, 100);
    (void)g_dac->start();
    (void)g_dac->setVolume(static_cast<uint8_t>(s_dac_vol.load()), s_dac_muted.load());

    const uint32_t start_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
    uint32_t sample_idx = 0;
    int32_t block[128 * 2] = {};
    while (static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) - start_ms < duration_ms) {
        for (int i = 0; i < 128; ++i) {
            const float t = static_cast<float>(sample_idx + static_cast<uint32_t>(i)) /
                            static_cast<float>(fs);
            const float s = sinf(2.0f * PI_F * 1000.0f * t) * 12000.0f;
            const int16_t pcm16 = static_cast<int16_t>(s);
            /* 32bit slot 高 16bit 为 PCM 数据 */
            const uint32_t slot = (static_cast<uint32_t>(static_cast<uint16_t>(pcm16)) << 16);
            block[i * 2] = static_cast<int32_t>(slot);     /* L */
            block[i * 2 + 1] = static_cast<int32_t>(slot); /* R */
        }
        sample_idx += 128;
        (void)g_dac_i2s.writeRaw(block, 128, &written, 200);
    }

    /* 再送一段静音后软静音下电，并读取 ASP 错误状态（读后清除） */
    memset(block, 0, sizeof(block));
    for (int k = 0; k < 2; ++k) {
        (void)g_dac_i2s.writeRaw(block, 128, &written, 100);
    }
    (void)g_dac->stop();
    (void)g_dac_i2s.stop();

    uint8_t irq1 = 0, asp_irq = 0;
    bool hp = false;
    if (g_dac->readDiagnostics(&irq1, &asp_irq, &hp) == ESP_OK) {
        portENTER_CRITICAL(&s_uiSnapMux);
        s_cached_hp = hp;
        portEXIT_CRITICAL(&s_uiSnapMux);
        ESP_LOGI(TAG, "[CS43131] 测试结束状态: 耳机插入检测=%d, irq1=0x%02X, asp_irq=0x%02X%s",
                 hp ? 1 : 0, irq1, asp_irq,
                 (asp_irq & 0xF8) ? "（注意：有 ASP 溢出/错误/时钟异常标志）" : "（无 ASP 错误标志）");
    }
}

static void runDacToneTest(const char *trigger_reason, uint32_t duration_ms = DAC_TONE_DURATION_MS)
{
    if (g_dac_mux != nullptr && xSemaphoreTake(g_dac_mux, pdMS_TO_TICKS(60)) != pdTRUE) {
        ESP_LOGW(TAG, "[CS43131] DAC 正被音乐播放器占用，跳过提示音（%s）", trigger_reason);
        return;
    }
    runDacToneTestInner(trigger_reason, duration_ms);
    if (g_dac_mux != nullptr) {
        xSemaphoreGive(g_dac_mux);
    }
}

/* 单步采集一块 MIC 数据（只在 periph_test_task 内调用）：累计窗口统计并刷新给 UI 的电平峰值 */
static void sampleMicStep(void)
{
    if (!s_mic_ok || g_mic == nullptr) {
        return;
    }
    int16_t pcm[MIC_TEST_FRAMES * 2] = {};
    size_t frames = 0;
    if (g_mic->readBlock(pcm, &frames, 30) != ESP_OK || frames == 0) {
        return;
    }
    int32_t l_peak = 0, r_peak = 0;
    uint64_t l_sum = 0, r_sum = 0;
    for (size_t i = 0; i < frames; ++i) {
        const int32_t lv = (pcm[i * 2] < 0) ? -pcm[i * 2] : pcm[i * 2];
        const int32_t rv = (pcm[i * 2 + 1] < 0) ? -pcm[i * 2 + 1] : pcm[i * 2 + 1];
        if (lv > l_peak) l_peak = lv;
        if (rv > r_peak) r_peak = rv;
        l_sum += static_cast<uint64_t>(lv);
        r_sum += static_cast<uint64_t>(rv);
    }
    if (l_peak > s_mic_win_lpeak) s_mic_win_lpeak = l_peak;
    if (r_peak > s_mic_win_rpeak) s_mic_win_rpeak = r_peak;
    s_mic_win_lsum += l_sum;
    s_mic_win_rsum += r_sum;
    s_mic_win_frames += frames;

    /* 快起慢落的包络，UI 电平条跳动更自然 */
    const int block_peak = (l_peak > r_peak) ? l_peak : r_peak;
    const int prev = s_mic_level.load();
    s_mic_level.store((block_peak > prev) ? block_peak : (prev * 3 / 4));
}

/* 输出自上次调用以来累计窗口的 MIC 统计并清零窗口 */
static void runMicTest(const char *reason)
{
    if (!s_mic_ok || g_mic == nullptr) {
        ESP_LOGW(TAG, "[MIC] 未就绪，跳过 MIC 测试（%s）", reason);
        return;
    }
    const size_t total_frames = s_mic_win_frames;
    const int32_t l_peak = s_mic_win_lpeak, r_peak = s_mic_win_rpeak;
    const uint32_t l_avg = total_frames ? static_cast<uint32_t>(s_mic_win_lsum / total_frames) : 0;
    const uint32_t r_avg = total_frames ? static_cast<uint32_t>(s_mic_win_rsum / total_frames) : 0;
    s_mic_win_lpeak = s_mic_win_rpeak = 0;
    s_mic_win_lsum = s_mic_win_rsum = 0;
    s_mic_win_frames = 0;

    if (total_frames == 0) {
        ESP_LOGW(TAG, "[MIC] 窗口内未读到数据（%s）", reason);
        return;
    }
    ESP_LOGI(TAG, "[MIC] 采样统计（%s，%u 帧）：L peak=%ld avg=%lu | R peak=%ld avg=%lu",
             reason, static_cast<unsigned>(total_frames),
             static_cast<long>(l_peak), static_cast<unsigned long>(l_avg),
             static_cast<long>(r_peak), static_cast<unsigned long>(r_avg));
}

/* ---------------- 对外入口与任务 ---------------- */
void periph_demo(void)
{
    if (s_periph_inited) {
        return;
    }
    ESP_LOGI(TAG, "========== 板载外设初始化开始（PMIC / KEY / SD / CS43131 / MIC） ==========");
    if (g_dac_mux == nullptr) {
        g_dac_mux = xSemaphoreCreateMutex();
    }

    /* 1. AXP2101：先开启/确认 ALDO1(1.8V audio)、ALDO3(3.3V SD+MIC)，再访问这些外设 */
    MyIic *shared_i2c = lcd_touch_shared_i2c();
    if (shared_i2c == nullptr || !shared_i2c->inited()) {
        ESP_LOGE(TAG, "共享 I2C 总线（GPIO28/29）未就绪，PMIC 测试不可用");
    } else {
        static Axp2101 s_pmic(*shared_i2c, makeAxpConfig());
        g_pmic = &s_pmic;
        s_pmic_ok = (g_pmic->init() == ESP_OK);
        if (s_pmic_ok) {
            vTaskDelay(pdMS_TO_TICKS(30)); /* 等 ALDO 输出稳定 */
        }
    }

    /* 2. KEY（GPIO13） */
    static Key s_key(makeKeyConfig());
    g_key = &s_key;
    if (g_key->init() != ESP_OK) {
        ESP_LOGE(TAG, "KEY(GPIO13) 初始化失败");
    }

    /* 3. SD 卡：ALDO3 已确认开启后挂载（未插卡只告警，测试任务支持后续热插拔重试） */
    static SdCard s_sd(makeSdConfig());
    g_sd = &s_sd;
    if (g_sd->mount() == ESP_OK) {
        ESP_LOGI(TAG, "SD 初始挂载成功");
    } else {
        ESP_LOGW(TAG, "SD 初始未挂载（未插卡或卡异常），测试任务每 %u ms 检查重试", static_cast<unsigned>(SD_RETRY_PERIOD_MS));
    }

    /* 4. CS43131：VDDIO_6(ESP_LDO_V04=1.8V) 已在 LCD 阶段开启，这里配 1.8V I2C1 + RST + 晶振 */
    if (g_audio_i2c.init() == ESP_OK) {
        static Cs43131 s_dac(g_audio_i2c, makeDacConfig());
        g_dac = &s_dac;
        if (g_dac->init() == ESP_OK) {
            s_dac_ok = true;
        } else {
            ESP_LOGE(TAG, "CS43131 初始化失败（请检查晶振频率 CS43131_MCLK_FREQ_HZ 设置是否为 %u）",
                     static_cast<unsigned>(CS43131_MCLK_FREQ_HZ));
        }
    }
    if (s_dac_ok) {
        if (g_dac_i2s.init() != ESP_OK) {
            ESP_LOGE(TAG, "CS43131 I2S TX 总线初始化失败");
            s_dac_ok = false;
        }
    }

    /* 5. ZTS6672 MIC：标准 I2S RX */
    if (g_mic_i2s.init() == ESP_OK) {
        static Mic s_mic(g_mic_i2s, makeMicConfig());
        g_mic = &s_mic;
        if (g_mic->init() == ESP_OK) {
            s_mic_ok = true;
        } else {
            ESP_LOGE(TAG, "MIC 驱动初始化失败");
        }
    }

    s_periph_inited = true;

    /* 启动 SD 本地/USB MSC 资源仲裁服务与音乐播放器（复用上面已初始化的 g_sd / g_dac / g_dac_i2s） */
    if (usb_sd_service_start(g_sd) != ESP_OK) {
        ESP_LOGE(TAG, "USB SD 仲裁服务启动失败，SD 热插拔回退到原测试任务");
    }
    if (audio_player_start() != ESP_OK) {
        ESP_LOGE(TAG, "音乐播放器启动失败");
    }

    ESP_LOGI(TAG, "外设初始化结果汇总: PMIC=%s, KEY=GPIO13(松开触发), SD=%s, CS43131=%s, MIC=%s",
             s_pmic_ok ? "OK" : "FAIL",
             (g_sd && g_sd->mounted()) ? "已挂载" : "未挂载(待插卡)",
             s_dac_ok ? "OK" : "FAIL", s_mic_ok ? "OK" : "FAIL");
}

extern "C" void key_test_task(void *pvParameters)
{
    pvParameters = pvParameters;
    ESP_LOGI(TAG, "[KEY] GPIO13 物理键（松开触发，PMIC 4s 长按关机保护不变）：单击=原测试/播放器播放暂停/退出USB，500ms 内双击=仪表盘与播放器页切换，三击=进入/退出 USB 磁盘模式");

    int pending_clicks = 0;
    int64_t first_click_ms = 0;
    static constexpr int64_t MULTI_CLICK_WINDOW_MS = 500;

    while (1) {
        if (g_key != nullptr) {
            const KeyEvent ev = g_key->poll();
            const int64_t now_ms = esp_timer_get_time() / 1000LL;
            if (ev == KEY_EVENT_CLICK) {
                if (pending_clicks == 0 || (now_ms - first_click_ms) > MULTI_CLICK_WINDOW_MS) {
                    pending_clicks = 1;
                    first_click_ms = now_ms;
                } else {
                    ++pending_clicks;
                }
                if (pending_clicks >= 3) {
                    pending_clicks = 0;
                    ESP_LOGI(TAG, "[KEY] 三击 → 切换 USB 磁盘模式");
                    usb_sd_toggle_mode();
                }
            } else if (ev == KEY_EVENT_IGNORED_LONG) {
                pending_clicks = 0;
                ESP_LOGW(TAG, "[KEY] 按住 %lu ms 后松开，超过保护门限不触发业务（仅用于关机/测试忽略路径）",
                         static_cast<unsigned long>(g_key->lastPressDurationMs()));
            }

            /* 多击窗口到期后派发单击/双击动作 */
            if (pending_clicks > 0 && (now_ms - first_click_ms) >= MULTI_CLICK_WINDOW_MS) {
                const int count = pending_clicks;
                pending_clicks = 0;
                if (count == 2) {
                    board_ui_toggle_player_page();
                    ESP_LOGI(TAG, "[KEY] 双击 → 切换仪表盘/播放器页面");
                } else if (count == 1) {
                    UsbSdInfo usb_info = {};
                    usb_sd_get_info(&usb_info);
                    if (usb_info.state == USB_SD_STATE_USB_MSC) {
                        ESP_LOGI(TAG, "[KEY] USB 磁盘模式下单击 → 退出 USB 磁盘并归还本地存储");
                        usb_sd_request_local();
                    } else if (board_ui_is_player_page()) {
                        ESP_LOGI(TAG, "[KEY] 播放器页单击 → 播放/暂停");
                        audio_player_toggle_play_pause();
                    } else {
                        const uint32_t n = s_click_count.fetch_add(1) + 1;
                        ESP_LOGI(TAG, "[KEY] 仪表盘单击（第 %lu 次，按住 %lu ms）→ 触发原 DAC 提示音 + MIC 测试",
                                 static_cast<unsigned long>(n),
                                 static_cast<unsigned long>(g_key->lastPressDurationMs()));
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

extern "C" void periph_test_task(void *pvParameters)
{
    pvParameters = pvParameters;
    vTaskDelay(pdMS_TO_TICKS(800)); /* 稍等 PMIC/SD 上电与日志稳定 */

    /* 首轮全量自检：PMIC → SD → MIC（连续采样约 400ms）→ CS43131 提示音 */
    runPmicTest();
    runSdTest();
    {
        const uint32_t mic_warm_start = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
        while (static_cast<uint32_t>(esp_timer_get_time() / 1000ULL) - mic_warm_start < 400) {
            sampleMicStep();
        }
    }
    runMicTest("开机自检");
    runDacToneTest("开机自检");

    uint32_t seen_clicks = s_click_count.load();
    TickType_t last_sd_check = xTaskGetTickCount();
    TickType_t last_info_refresh = xTaskGetTickCount();
    TickType_t last_periodic = xTaskGetTickCount();

    while (1) {
        /* 1. UI 请求处理：音量/静音修改、触摸试听（DAC 操作只在本任务执行，避免并发冲突） */
        if (s_vol_dirty.load() && s_dac_ok && g_dac != nullptr) {
            if (g_dac_mux == nullptr || xSemaphoreTake(g_dac_mux, 0) == pdTRUE) {
                if (s_vol_dirty.exchange(false)) {
                    (void)g_dac->setVolume(static_cast<uint8_t>(s_dac_vol.load()), s_dac_muted.load());
                    ESP_LOGI(TAG, "[UI] 音量设为 %d%%，静音=%d", s_dac_vol.load(), s_dac_muted.load() ? 1 : 0);
                }
                if (g_dac_mux != nullptr) {
                    xSemaphoreGive(g_dac_mux);
                }
            }
            /* 锁被播放器持有时保留 s_vol_dirty，由播放器或后续空闲周期应用 */
        }
        if (s_req_tone.exchange(false)) {
            runDacToneTest("触摸试听", 600);
            last_periodic = xTaskGetTickCount();
        }

        /* 2. 物理按键单击联动测试 */
        const uint32_t clicks = s_click_count.load();
        if (clicks != seen_clicks) {
            seen_clicks = clicks;
            runDacToneTest("按键松开单击触发");
            runMicTest("按键联动");
            last_periodic = xTaskGetTickCount();
        }

        /* 3. MIC 连续采样一步（同时驱动 UI 电平条与窗口统计） */
        sampleMicStep();

        const TickType_t now = xTaskGetTickCount();
        /* 4. SD 热插拔与剩余容量周期更新 */
        if (pdTICKS_TO_MS(now - last_sd_check) >= SD_RETRY_PERIOD_MS) {
            last_sd_check = now;
            if (!usb_sd_service_running()) {
                /* 仲裁服务未运行时保持原逻辑 */
                serviceSdHotplug();
            }
            if (g_sd != nullptr) {
                usb_sd_fat_lock();
                if (usb_sd_can_access_fat() && g_sd->mounted()) {
                    /* 新挂载只做一次非破坏性读写自检；USB 占用时绝不访问本地 FAT */
                    static unsigned s_tested_local_gen = 0;
                    UsbSdInfo ui = {};
                    usb_sd_get_info(&ui);
                    if (ui.local_generation != s_tested_local_gen) {
                        s_tested_local_gen = ui.local_generation;
                        if (s_tested_local_gen > 1) {
                            runSdFsTest();
                        }
                    }
                    uint64_t total_bytes = 0, free_bytes = 0;
                    if (esp_vfs_fat_info(g_sd->mountPoint(), &total_bytes, &free_bytes) == ESP_OK) {
                        portENTER_CRITICAL(&s_uiSnapMux);
                        s_sd_cap_mb = static_cast<uint32_t>(total_bytes / (1024ULL * 1024ULL));
                        s_sd_free_mb = static_cast<uint32_t>(free_bytes / (1024ULL * 1024ULL));
                        portEXIT_CRITICAL(&s_uiSnapMux);
                    }
                }
                usb_sd_fat_unlock();
            }
        }

        /* 5. UI 电池与耳机插入快照周期刷新（只读接口） */
        if (pdTICKS_TO_MS(now - last_info_refresh) >= 3000) {
            last_info_refresh = now;
            if (s_pmic_ok && g_pmic != nullptr) {
                Axp2101Status st = {};
                if (g_pmic->readStatus(&st) == ESP_OK) {
                    portENTER_CRITICAL(&s_uiSnapMux);
                    s_cached_pmic = st;
                    s_cached_pmic_valid = true;
                    portEXIT_CRITICAL(&s_uiSnapMux);
                }
            }
            if (s_dac_ok && g_dac != nullptr) {
                bool hp = false;
                if (g_dac->headphonePresent(&hp) == ESP_OK) {
                    portENTER_CRITICAL(&s_uiSnapMux);
                    s_cached_hp = hp;
                    portEXIT_CRITICAL(&s_uiSnapMux);
                }
            }
        }

        /* 6. 定期输出 PMIC / MIC 健康日志 */
        if (pdTICKS_TO_MS(now - last_periodic) >= PERIODIC_TEST_PERIOD_MS) {
            last_periodic = now;
            runPmicTest();
            runMicTest("周期自检");
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

extern "C" int periph_demo_dac_lock(unsigned timeout_ms)
{
    if (g_dac_mux == nullptr) {
        return 1; /* 锁尚未创建时按空闲处理（仅启动早期） */
    }
    return xSemaphoreTake(g_dac_mux, pdMS_TO_TICKS(timeout_ms)) == pdTRUE ? 1 : 0;
}

extern "C" void periph_demo_dac_unlock(void)
{
    if (g_dac_mux != nullptr) {
        xSemaphoreGive(g_dac_mux);
    }
}

extern "C" Cs43131 *periph_demo_dac(void)
{
    return s_dac_ok ? g_dac : nullptr;
}

extern "C" MyI2s *periph_demo_dac_i2s(void)
{
    return s_dac_ok ? &g_dac_i2s : nullptr;
}

extern "C" SdCard *periph_demo_sd(void)
{
    return g_sd;
}

extern "C" void periph_demo_get_volume(unsigned char *vol_percent, unsigned char *muted)
{
    if (vol_percent != nullptr) {
        *vol_percent = static_cast<unsigned char>(s_dac_vol.load());
    }
    if (muted != nullptr) {
        *muted = s_dac_muted.load() ? 1U : 0U;
    }
}

void periph_ui_get_info(PeriphUiInfo *out)
{
    if (out == nullptr) {
        return;
    }
    *out = {};
    out->pmic_ok = s_pmic_ok ? 1U : 0U;
    out->dac_ok = s_dac_ok ? 1U : 0U;
    out->dac_volume = static_cast<unsigned>(s_dac_vol.load());
    out->dac_muted = s_dac_muted.load() ? 1U : 0U;
    out->key_clicks = s_click_count.load();
    out->mic_peak = s_mic_level.load();

    portENTER_CRITICAL(&s_uiSnapMux);
    if (s_cached_pmic_valid) {
        out->bat_present = s_cached_pmic.bat_present ? 1U : 0U;
        out->vbus_present = s_cached_pmic.vbus_present ? 1U : 0U;
        out->charging = s_cached_pmic.charging ? 1U : 0U;
        out->battery_pct_valid = s_cached_pmic.battery_pct_valid ? 1U : 0U;
        out->battery_pct = s_cached_pmic.battery_pct;
        out->aldo1_mv = s_cached_pmic.aldo1_mv;
        out->aldo3_mv = s_cached_pmic.aldo3_mv;
    }
    out->hp_present = s_cached_hp ? 1U : 0U;
    out->sd_mounted = (g_sd != nullptr && g_sd->mounted()) ? 1U : 0U;
    out->sd_capacity_mb = s_sd_cap_mb;
    out->sd_free_mb = s_sd_free_mb;
    portEXIT_CRITICAL(&s_uiSnapMux);
}

void periph_ui_volume_step(int delta_percent)
{
    int vol = s_dac_vol.load() + delta_percent;
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    s_dac_vol.store(vol);
    if (delta_percent > 0) {
        s_dac_muted.store(false); /* 加音量时自动取消静音，交互直觉 */
    }
    s_vol_dirty.store(true);
}

void periph_ui_toggle_mute(void)
{
    s_dac_muted.store(!s_dac_muted.load());
    s_vol_dirty.store(true);
}

void periph_ui_request_tone(void)
{
    s_req_tone.store(true);
}
