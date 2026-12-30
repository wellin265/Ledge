/*
 * SD 音乐播放器引擎（C++ 核心 + C 接口供 BOARD_UI 与 USB_SD 仲裁服务调用）
 *
 * 复用与参考：
 *  - DAC / I2S 输出顺序完全沿用 periph_demo.cpp 的 runDacToneTest 与 CS43131 README：
 *    dac.prepare(fs) -> i2s.setSampleRate(fs) -> i2s.start() -> 预填静音 -> dac.start() -> setVolume；
 *  - MP3 解码使用参考工程验证过的 minimp3 后端（mp3_backend.c）+ esp_audio_codec simple parser；
 *  - FLAC 解码使用乐鑫 esp_audio_codec 的 esp_flac_dec_register + simple parser；
 *  - WAV 使用 audio_probe.cpp 的 RIFF 解析结果直接流式读 PCM data chunk。
 */
#include "audio_player.hpp"
#include "audio_probe.hpp"
#include "usb_sd_service.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include "cs43131.hpp"
#include "esp_audio_simple_dec.h"
#include "esp_err.h"
#include "esp_flac_dec.h"
#include "esp_aac_dec.h"
#include "esp_alac_dec.h"
#include "esp_vorbis_dec.h"
#include "esp_opus_dec.h"
#include "simple_dec/impl/esp_m4a_dec.h"
#include "simple_dec/impl/esp_ogg_dec.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "my_i2s.hpp"
#include "periph_demo.hpp"
#include "sd_card.hpp"

/* mp3_backend.c 提供 */
extern "C" esp_err_t player_minimp3_register(void);

static const char *TAG = "AUDIO_PLAYER";

static constexpr size_t MAX_TRACKS = 2048;
static constexpr size_t MAX_PATH_LEN = 512;
static constexpr size_t MAX_NAME_LEN = 256;
static constexpr size_t IN_BUF_BYTES = 32 * 1024;
static constexpr size_t INITIAL_PCM_BUF_BYTES = 64 * 1024;
static constexpr size_t MAX_PCM_BUF_BYTES = 256 * 1024;
static constexpr size_t PUSH_FRAMES = 512;
static constexpr int MAX_SCAN_DEPTH = 8;

struct TrackEntry {
    char path[MAX_PATH_LEN];
    char name[MAX_NAME_LEN];
};

enum CmdType {
    CMD_NONE = 0,
    CMD_PLAY_INDEX,
    CMD_TOGGLE,
    CMD_NEXT,
    CMD_PREV,
    CMD_STOP,
    CMD_RESCAN,
};

struct PlayerCmd {
    int type;
    int index;
};

static SemaphoreHandle_t s_list_mux = nullptr;
static SemaphoreHandle_t s_quiesce_sem = nullptr;
static QueueHandle_t s_cmd_queue = nullptr;
static std::atomic<bool> s_started{false};
static std::atomic<bool> s_quiesce_req{false};
static portMUX_TYPE s_snap_mux = portMUX_INITIALIZER_UNLOCKED;

static TrackEntry *s_tracks = nullptr;
static size_t s_track_count = 0;
static unsigned s_playlist_gen = 0;

/* 以下会话字段只在 audio_player_task 内访问 */
static SdCard *s_sd = nullptr;
static FILE *s_fp = nullptr;
static esp_audio_simple_dec_handle_t s_dec = nullptr;
static bool s_session_open = false;
static bool s_is_wav = false;

static uint8_t *s_in = nullptr;
static uint32_t s_raw_len = 0;
static uint64_t s_phys_offset = 0;   /* 下次从文件读入的物理字节偏移 */
static uint64_t s_stream_end = 0;    /* 压缩流/WAV data 结束偏移 */
static bool s_input_eof = false;

static uint8_t *s_pcm = nullptr;
static size_t s_pcm_cap = 0;
static uint32_t s_pcm_len = 0;
static uint32_t s_pcm_pos = 0;

static uint32_t s_rate = 0;
static uint8_t s_ch = 0;
static uint8_t s_bits = 0;
static uint64_t s_frames_sent = 0;
static uint64_t s_duration_ms = 0;

static bool s_dac_active = false;
static std::atomic<unsigned> s_i2s_wr_errors{0};
static int s_cur_index = -1;
static bool s_play_intent = false;
static int s_base_state = PLAYER_STATE_IDLE; /* 无 USB/无卡覆盖时的播放状态 */
static uint32_t s_no_progress_loops = 0;
static int s_fail_streak = 0;

static AudioPlayerSnapshot s_snap = {};

static void set_snap_status(const char *msg)
{
    portENTER_CRITICAL(&s_snap_mux);
    if (msg == nullptr) {
        s_snap.status_msg[0] = '\0';
    } else {
        snprintf(s_snap.status_msg, sizeof(s_snap.status_msg), "%s", msg);
    }
    portEXIT_CRITICAL(&s_snap_mux);
}

static void refresh_snapshot_locked()
{
    uint8_t vol = 0, muted_u8 = 0;
    periph_demo_get_volume(&vol, &muted_u8);
    const bool muted = muted_u8 != 0;

    int state = s_base_state;
    if (!usb_sd_can_access_fat()) {
        UsbSdInfo ui = {};
        usb_sd_get_info(&ui);
        if (ui.state == USB_SD_STATE_USB_MSC || (ui.state == USB_SD_STATE_SWITCHING && ui.usb_running)) {
            state = PLAYER_STATE_USB_BUSY;
        } else if (ui.state == USB_SD_STATE_SWITCHING) {
            state = PLAYER_STATE_SCANNING;
        } else {
            state = PLAYER_STATE_NO_SD;
        }
    }

    const uint32_t pos_ms = (s_rate > 0) ? static_cast<uint32_t>((s_frames_sent * 1000ULL) / s_rate) : 0U;
    if (s_base_state == PLAYER_STATE_PLAYING && s_duration_ms > 0 && pos_ms > s_duration_ms) {
        s_duration_ms = pos_ms; /* CBR 估算时长偏小，随实际播放样本修正 */
    }

    portENTER_CRITICAL(&s_snap_mux);
    s_snap.state = state;
    s_snap.track_index = s_cur_index;
    s_snap.track_count = static_cast<int>(s_track_count);
    s_snap.position_ms = pos_ms;
    s_snap.duration_ms = static_cast<uint32_t>(s_duration_ms > 0xFFFFFFFFULL ? 0xFFFFFFFFULL : s_duration_ms);
    s_snap.sample_rate = s_rate;
    s_snap.channels = s_ch;
    s_snap.bits_per_sample = s_bits;
    s_snap.volume = vol;
    s_snap.muted = muted ? 1 : 0;
    s_snap.playlist_generation = s_playlist_gen;
    portEXIT_CRITICAL(&s_snap_mux);
}

void audio_player_get_snapshot(AudioPlayerSnapshot *out)
{
    if (out == nullptr) {
        return;
    }
    portENTER_CRITICAL(&s_snap_mux);
    *out = s_snap;
    portEXIT_CRITICAL(&s_snap_mux);
}

bool audio_player_get_track_name(int index, char *name_out, size_t name_cap)
{
    if (name_out == nullptr || name_cap == 0) {
        return false;
    }
    name_out[0] = '\0';
    if (s_list_mux == nullptr || index < 0) {
        return false;
    }
    bool ok = false;
    if (xSemaphoreTake(s_list_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (s_tracks != nullptr && static_cast<size_t>(index) < s_track_count) {
            snprintf(name_out, name_cap, "%s", s_tracks[index].name);
            ok = true;
        }
        xSemaphoreGive(s_list_mux);
    }
    return ok;
}

static bool copy_track_path(int index, char *path_out, size_t cap)
{
    bool ok = false;
    if (path_out == nullptr || cap == 0 || s_list_mux == nullptr) {
        return false;
    }
    path_out[0] = '\0';
    if (xSemaphoreTake(s_list_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_tracks != nullptr && index >= 0 && static_cast<size_t>(index) < s_track_count) {
            snprintf(path_out, cap, "%s", s_tracks[index].path);
            ok = true;
        }
        xSemaphoreGive(s_list_mux);
    }
    return ok;
}

static void update_snap_name(const char *name)
{
    portENTER_CRITICAL(&s_snap_mux);
    snprintf(s_snap.current_name, sizeof(s_snap.current_name), "%s", name != nullptr ? name : "");
    portEXIT_CRITICAL(&s_snap_mux);
}

static void stop_dac_session(void)
{
    if (!s_dac_active) {
        return;
    }
    Cs43131 *dac = periph_demo_dac();
    MyI2s *i2s = periph_demo_dac_i2s();
    if (i2s != nullptr) {
        int32_t zeros[PUSH_FRAMES * 2] = {};
        size_t written = 0;
        (void)i2s->writeRaw(zeros, PUSH_FRAMES, &written, 50);
        (void)i2s->stop();
    }
    if (dac != nullptr && dac->inited()) {
        (void)dac->stop();
    }
    (void)periph_demo_dac_unlock();
    s_dac_active = false;
}

static esp_err_t start_dac_session(uint32_t rate)
{
    Cs43131 *dac = periph_demo_dac();
    MyI2s *i2s = periph_demo_dac_i2s();
    if (dac == nullptr || i2s == nullptr || !dac->inited() || !i2s->initialized()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!periph_demo_dac_lock(300)) {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = dac->prepare(rate);
    if (ret == ESP_OK) {
        ret = i2s->setSampleRate(rate);
    }
    if (ret == ESP_OK) {
        ret = i2s->start();
    }
    if (ret == ESP_OK) {
        /* 预填 2048 帧静音（4096 帧 DMA 环的一半）垫底后再开耳放，防止起播瞬间断流 */
        int32_t silent[PUSH_FRAMES * 2] = {};
        size_t written = 0;
        for (int i = 0; i < 4; ++i) {
            ret = i2s->writeRaw(silent, PUSH_FRAMES, &written, 200);
            if (ret != ESP_OK) break;
        }
    }
    if (ret == ESP_OK) {
        ret = dac->start();
    }
    if (ret != ESP_OK) {
        (void)i2s->stop();
        (void)dac->stop();
        (void)periph_demo_dac_unlock();
        return ret;
    }

    uint8_t vol = 50, muted_u8 = 0;
    periph_demo_get_volume(&vol, &muted_u8);
    (void)dac->setVolume(vol, muted_u8 != 0);

    s_dac_active = true;
    return ESP_OK;
}

static void close_session(void)
{
    stop_dac_session();
    if (s_dec != nullptr) {
        esp_audio_simple_dec_close(s_dec);
        s_dec = nullptr;
    }
    if (s_fp != nullptr) {
        fclose(s_fp);
        s_fp = nullptr;
    }
    s_session_open = false;
    s_is_wav = false;
    s_raw_len = 0;
    s_pcm_len = 0;
    s_pcm_pos = 0;
    s_no_progress_loops = 0;
}

/* 从 s_pcm 取出一片源 PCM，统一转为 32-bit Philips slot（高 16bit 有效）输出到 I2S1 TX */
static void push_pcm_slice(void)
{
    MyI2s *i2s = periph_demo_dac_i2s();
    if (i2s == nullptr || s_pcm_pos >= s_pcm_len) {
        s_pcm_pos = s_pcm_len = 0;
        return;
    }

    const size_t bytes_per_sample = s_bits / 8;
    const size_t src_ch = s_ch;
    const size_t src_frame_bytes = bytes_per_sample * src_ch;
    if (src_frame_bytes == 0) {
        s_pcm_pos = s_pcm_len = 0;
        return;
    }

    size_t avail_frames = (s_pcm_len - s_pcm_pos) / src_frame_bytes;
    const size_t n = avail_frames < PUSH_FRAMES ? avail_frames : PUSH_FRAMES;
    if (n == 0) {
        s_pcm_pos = s_pcm_len = 0;
        return;
    }

    int32_t slots[PUSH_FRAMES * 2];
    const uint8_t *p = s_pcm + s_pcm_pos;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t *sp = p + i * src_frame_bytes;
        int16_t l = 0, r = 0;
        if (s_bits == 16) {
            l = static_cast<int16_t>(static_cast<uint16_t>(sp[0]) | (static_cast<uint16_t>(sp[1]) << 8));
            r = (src_ch == 2) ? static_cast<int16_t>(static_cast<uint16_t>(sp[2]) | (static_cast<uint16_t>(sp[3]) << 8)) : l;
        } else if (s_bits == 24) {
            /* 24bit 小端：取高 16bit（第 1、2 字节）保证满量程一致 */
            l = static_cast<int16_t>(static_cast<uint16_t>(sp[1]) | (static_cast<uint16_t>(sp[2]) << 8));
            r = (src_ch == 2) ? static_cast<int16_t>(static_cast<uint16_t>(sp[4]) | (static_cast<uint16_t>(sp[5]) << 8)) : l;
        } else { /* 32bit */
            l = static_cast<int16_t>(static_cast<uint16_t>(sp[2]) | (static_cast<uint16_t>(sp[3]) << 8));
            r = (src_ch == 2) ? static_cast<int16_t>(static_cast<uint16_t>(sp[6]) | (static_cast<uint16_t>(sp[7]) << 8)) : l;
        }
        slots[i * 2] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(l)) << 16);
        slots[i * 2 + 1] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(r)) << 16);
    }

    size_t written = 0;
    const esp_err_t wret = i2s->writeRaw(slots, n, &written, 200);
    if (wret != ESP_OK) {
        const unsigned cnt = s_i2s_wr_errors.fetch_add(1) + 1;
        if (cnt % 20 == 1) {
            ESP_LOGW(TAG, "I2S writeRaw 异常/超时累计 %u 次 (ret=%s, 本次写入=%u/%u 帧)",
                     cnt, esp_err_to_name(wret), static_cast<unsigned>(written), static_cast<unsigned>(n));
        }
    }
    if (written > n) {
        written = n;
    }
    s_pcm_pos += static_cast<uint32_t>(written * src_frame_bytes);
    s_frames_sent += written;
    if (s_pcm_pos >= s_pcm_len) {
        s_pcm_pos = 0;
        s_pcm_len = 0;
    }
}

static esp_err_t read_more_input(void)
{
    if (s_phys_offset >= s_stream_end) {
        s_input_eof = true;
        return ESP_OK;
    }
    size_t free_bytes = IN_BUF_BYTES - s_raw_len;
    if (free_bytes == 0) {
        return ESP_OK;
    }
    uint64_t remain = s_stream_end - s_phys_offset;
    size_t want = free_bytes < 16384 ? free_bytes : 16384;
    if (remain < want) {
        want = static_cast<size_t>(remain);
    }
    /* SD 偶发事务超时(0x107)/共享控制器抖动时原地重试，不直接判整首失败 */
    size_t got = 0;
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (!usb_sd_can_access_fat()) {
            return ESP_ERR_INVALID_STATE;
        }
        clearerr(s_fp);
        if (fseeko(s_fp, static_cast<off_t>(s_phys_offset), SEEK_SET) == 0) {
            got = fread(s_in + s_raw_len, 1, want, s_fp);
            if (got > 0) {
                break;
            }
        }
        ESP_LOGW(TAG, "SD 读取重试 (%d/5) offset=%llu", attempt + 1,
                 static_cast<unsigned long long>(s_phys_offset));
        vTaskDelay(pdMS_TO_TICKS(30 + attempt * 20));
    }
    if (got == 0) {
        return ESP_FAIL;
    }
    s_phys_offset += got;
    s_raw_len += static_cast<uint32_t>(got);
    if (s_phys_offset >= s_stream_end) {
        s_input_eof = true;
    }
    return ESP_OK;
}

static esp_err_t open_session_for_track(int index)
{
    close_session();
    if (!usb_sd_can_access_fat() || s_sd == nullptr || !s_sd->mounted()) {
        return ESP_ERR_INVALID_STATE;
    }

    char path[MAX_PATH_LEN] = {};
    if (!copy_track_path(index, path, sizeof(path))) {
        return ESP_ERR_INVALID_ARG;
    }

    AudioFileProbe probe = {};
    esp_err_t ret = audio_file_probe(path, &probe);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "文件头解析失败 %s: %s", path, esp_err_to_name(ret));
        return ret;
    }
    if (probe.channels < 1 || probe.channels > 2) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (probe.is_wav) {
        if (!audio_player_rate_supported(probe.sample_rate) ||
            (probe.bits_per_sample != 16 && probe.bits_per_sample != 24 && probe.bits_per_sample != 32)) {
            ESP_LOGW(TAG, "WAV 参数超出支持范围 Fs=%u bits=%u", probe.sample_rate, probe.bits_per_sample);
            return ESP_ERR_NOT_SUPPORTED;
        }
    } else if (probe.is_flac) {
        if (probe.sample_rate > 96000 || (probe.bits_per_sample != 16 && probe.bits_per_sample != 24)) {
            ESP_LOGW(TAG, "FLAC 超出 96kHz/24bit 解码上限：%uHz/%ubit", probe.sample_rate, probe.bits_per_sample);
            return ESP_ERR_NOT_SUPPORTED;
        }
    } else if (probe.is_mp3) {
        if (probe.sample_rate != 0 && !audio_player_rate_supported(probe.sample_rate)) {
            ESP_LOGW(TAG, "MP3 采样率 %u 不受 DAC 档位支持（仅 32/44.1/48/88.2/96/176.4/192k）", probe.sample_rate);
            return ESP_ERR_NOT_SUPPORTED;
        }
    }

    FILE *fp = fopen(path, "rb");
    if (fp == nullptr) {
        return ESP_FAIL;
    }
    (void)setvbuf(fp, nullptr, _IONBF, 0);

    uint64_t start_off = 0, end_off = probe.file_size;
    uint8_t flac_hdr[42] = {};
    if (probe.is_wav) {
        start_off = probe.data_offset;
        end_off = probe.data_offset + probe.data_bytes;
        if (end_off > probe.file_size) {
            end_off = probe.file_size;
        }
    } else if (probe.is_flac) {
        ret = audio_flac_frame_start(fp, probe.file_size, flac_hdr, &start_off);
        end_off = probe.file_size;
        if (ret != ESP_OK) {
            fclose(fp);
            return ret;
        }
    } else if (probe.is_mp3) {
        ret = audio_mp3_audio_range(fp, probe.file_size, &start_off, &end_off);
        if (ret != ESP_OK) {
            fclose(fp);
            return ret;
        }
    } else if (probe.is_aac) {
        start_off = probe.data_offset; /* 跳过 ID3v2 */
        end_off = probe.file_size;
    } else {
        /* M4A(MP4) / OGG 容器解析器直接从文件头读取 box / OggS 页 */
        start_off = 0;
        end_off = probe.file_size;
    }

    union {
        esp_m4a_dec_cfg_t m4a;
        esp_aac_dec_cfg_t aac;
    } extra_cfg = {};

    if (!probe.is_wav) {
        esp_audio_simple_dec_cfg_t cfg = {};
        cfg.use_frame_dec = false;
        if (probe.is_m4a) {
            cfg.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_M4A;
            extra_cfg.m4a.track_idx = 0;
            extra_cfg.m4a.aac_plus_enable = true;
            cfg.dec_cfg = &extra_cfg.m4a;
            cfg.cfg_size = sizeof(extra_cfg.m4a);
        } else if (probe.is_aac) {
            cfg.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_AAC;
            extra_cfg.aac.no_adts_header = false;
            extra_cfg.aac.aac_plus_enable = true;
            cfg.dec_cfg = &extra_cfg.aac;
            cfg.cfg_size = sizeof(extra_cfg.aac);
        } else if (probe.is_ogg) {
            cfg.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_OGG;
            cfg.dec_cfg = nullptr;
            cfg.cfg_size = 0;
        } else {
            cfg.dec_type = probe.is_flac ? ESP_AUDIO_SIMPLE_DEC_TYPE_FLAC : ESP_AUDIO_SIMPLE_DEC_TYPE_MP3;
        }
        const esp_audio_err_t aerr = esp_audio_simple_dec_open(&cfg, &s_dec);
        if (aerr != ESP_AUDIO_ERR_OK || s_dec == nullptr) {
            ESP_LOGE(TAG, "打开 simple decoder 失败: %d", static_cast<int>(aerr));
            fclose(fp);
            s_dec = nullptr;
            return ESP_FAIL;
        }
    }

    s_fp = fp;
    s_is_wav = probe.is_wav;
    s_phys_offset = start_off;
    s_stream_end = end_off;
    s_input_eof = (start_off >= end_off);
    s_raw_len = 0;
    s_pcm_len = 0;
    s_pcm_pos = 0;
    s_frames_sent = 0;
    s_duration_ms = probe.duration_ms;
    s_rate = probe.sample_rate;
    s_ch = probe.channels;
    s_bits = probe.bits_per_sample;
    s_no_progress_loops = 0;
    s_session_open = true;

    if (probe.is_flac) {
        /* 虚拟 fLaC + STREAMINFO 前缀先放入输入缓冲，后续紧接纯 FLAC 帧 */
        memcpy(s_in, flac_hdr, sizeof(flac_hdr));
        s_raw_len = sizeof(flac_hdr);
    }

    if (s_is_wav) {
        if (s_phys_offset < s_stream_end && fseeko(s_fp, static_cast<off_t>(s_phys_offset), SEEK_SET) != 0) {
            close_session();
            return ESP_FAIL;
        }
        ret = start_dac_session(s_rate);
        if (ret != ESP_OK) {
            close_session();
            return ret;
        }
    }

    char *dot = strrchr(const_cast<char *>(path), '/');
    update_snap_name(dot != nullptr ? dot + 1 : path);
    ESP_LOGI(TAG, "开始播放 [%d]: %s (Fs=%u ch=%u bits=%u dur=%llums)", index,
             dot != nullptr ? dot + 1 : path, s_rate, s_ch, s_bits,
             static_cast<unsigned long long>(s_duration_ms));
    return ESP_OK;
}

/* 当前曲目播放结束：收尾后自动切下一首（循环曲库） */
static void advance_or_stop_after_finish(void)
{
    close_session();
    if (s_track_count == 0) {
        s_play_intent = false;
        s_base_state = PLAYER_STATE_IDLE;
        return;
    }
    s_cur_index = (s_cur_index + 1) % static_cast<int>(s_track_count);
    s_play_intent = true;
    s_base_state = PLAYER_STATE_PLAYING;
}

static int s_open_retry = 0;

static void fail_current_track(esp_err_t err)
{
    const uint32_t pos_ms = (s_rate > 0) ? static_cast<uint32_t>((s_frames_sent * 1000ULL) / s_rate) : 0U;
    ESP_LOGW(TAG, "第 %d 首播放出错: %s (播放位置=%ums, 物理偏移=%llu)，尝试下一首", s_cur_index,
             esp_err_to_name(err), static_cast<unsigned>(pos_ms),
             static_cast<unsigned long long>(s_phys_offset));
    close_session();
    s_open_retry = 0;
    ++s_fail_streak;
    const int max_fail = (s_track_count > 0) ? static_cast<int>(s_track_count) : 1;
    if (s_track_count == 0 || s_fail_streak >= max_fail || !usb_sd_can_access_fat()) {
        s_play_intent = false;
        s_base_state = PLAYER_STATE_ERROR;
        if (err == ESP_ERR_NOT_SUPPORTED) {
            set_snap_status("格式或采样率不支持");
        } else if (err == ESP_FAIL || err == ESP_ERR_TIMEOUT || err == ESP_ERR_INVALID_RESPONSE) {
            set_snap_status("SD 卡读取错误(请重试)");
        } else {
            set_snap_status("播放出错已停止");
        }
        return;
    }
    s_cur_index = (s_cur_index + 1) % static_cast<int>(s_track_count);
    s_play_intent = true;
    s_base_state = PLAYER_STATE_PLAYING;
}

static bool skip_scan_dir(const char *name)
{
    if (name[0] == '.' || name[0] == '$') {
        return true;
    }
    return strcasecmp(name, "System Volume Information") == 0 ||
           strcasecmp(name, "Recovery") == 0;
}

/* 按 UTF-8 完整码点截断复制，绝不因中文长文件名把整首歌丢弃，也不切断汉字 */
static void copy_utf8_trunc(char *dst, size_t cap, const char *src)
{
    if (dst == nullptr || cap == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    const size_t total = strlen(src);
    size_t pos = 0;
    while (pos < total) {
        const unsigned char c = static_cast<unsigned char>(src[pos]);
        size_t clen = 1;
        if ((c & 0x80U) == 0) clen = 1;
        else if ((c & 0xE0U) == 0xC0U) clen = 2;
        else if ((c & 0xF0U) == 0xE0U) clen = 3;
        else if ((c & 0xF8U) == 0xF0U) clen = 4;
        if (pos + clen > total || pos + clen >= cap) {
            break;
        }
        memcpy(dst + pos, src + pos, clen);
        pos += clen;
    }
    dst[pos] = '\0';
}

struct ExtStat {
    char ext[16];
    unsigned total;
    unsigned added;
};

static ExtStat s_ext_stats[32];
static int s_ext_stat_num = 0;
static size_t s_path_too_long = 0;
static size_t s_skipped_hidden = 0;

static void record_ext_stat(const char *name, bool added)
{
    const char *dot = strrchr(name, '.');
    char ext[16] = "<noext>";
    if (dot != nullptr && dot[1] != '\0') {
        size_t i = 0;
        while (i + 1 < sizeof(ext) && dot[i] != '\0') {
            char c = dot[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
            ext[i] = c;
            ++i;
        }
        ext[i] = '\0';
    }
    for (int i = 0; i < s_ext_stat_num; ++i) {
        if (strcmp(s_ext_stats[i].ext, ext) == 0) {
            ++s_ext_stats[i].total;
            if (added) ++s_ext_stats[i].added;
            return;
        }
    }
    if (s_ext_stat_num < 32) {
        ExtStat &e = s_ext_stats[s_ext_stat_num++];
        memset(&e, 0, sizeof(e));
        memcpy(e.ext, ext, strlen(ext) + 1);
        e.total = 1;
        e.added = added ? 1U : 0U;
    }
}

static void scan_dir_recursive(const char *dir_path, int depth, TrackEntry *out, size_t *count)
{
    if (*count >= MAX_TRACKS) {
        return;
    }
    DIR *d = opendir(dir_path);
    if (d == nullptr) {
        ESP_LOGW(TAG, "无法打开目录: %s", dir_path);
        return;
    }
    struct dirent *ent = nullptr;
    unsigned visited = 0;
    while ((ent = readdir(d)) != nullptr) {
        if (++visited % 32 == 0) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        if (skip_scan_dir(ent->d_name)) {
            ++s_skipped_hidden;
            continue;
        }
        char full[MAX_PATH_LEN];
        const int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        if (n < 0 || static_cast<size_t>(n) >= sizeof(full)) {
            ++s_path_too_long;
            continue;
        }
        struct stat st = {};
        bool is_dir = (ent->d_type == DT_DIR);
        if (ent->d_type != DT_DIR && ent->d_type != DT_REG) {
            if (stat(full, &st) != 0) {
                continue;
            }
            is_dir = S_ISDIR(st.st_mode);
        }
        if (is_dir) {
            if (depth < MAX_SCAN_DEPTH) {
                scan_dir_recursive(full, depth + 1, out, count);
            }
        } else {
            const bool supported = audio_file_is_supported_name(ent->d_name);
            record_ext_stat(ent->d_name, supported);
            if (supported) {
                if (*count >= MAX_TRACKS) {
                    break;
                }
                memcpy(out[*count].path, full, strlen(full) + 1);
                copy_utf8_trunc(out[*count].name, sizeof(out[*count].name), ent->d_name);
                ++(*count);
            }
        }
    }
    closedir(d);
}

static int cmp_track_entry(const void *a, const void *b)
{
    return strcasecmp(static_cast<const TrackEntry *>(a)->path,
                      static_cast<const TrackEntry *>(b)->path);
}

static void rescan_playlist_now(void)
{
    /* 重扫时先停播关闭文件，避免旧索引错位与并发文件句柄 */
    close_session();
    s_play_intent = false;
    s_base_state = PLAYER_STATE_SCANNING;
    refresh_snapshot_locked();

    TrackEntry *new_list = static_cast<TrackEntry *>(
        heap_caps_calloc(MAX_TRACKS, sizeof(TrackEntry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (new_list == nullptr) {
        s_base_state = PLAYER_STATE_ERROR;
        set_snap_status("内存不足，扫描失败");
        return;
    }

    size_t new_count = 0;
    char old_path[MAX_PATH_LEN] = {};
    if (s_cur_index >= 0) {
        (void)copy_track_path(s_cur_index, old_path, sizeof(old_path));
    }

    memset(s_ext_stats, 0, sizeof(s_ext_stats));
    s_ext_stat_num = 0;
    s_path_too_long = 0;
    s_skipped_hidden = 0;
    char scan_root[64] = {};
    bool used_music_dir = false;
    if (s_sd != nullptr && s_sd->mounted() && usb_sd_can_access_fat()) {
        snprintf(scan_root, sizeof(scan_root), "%s/MUSIC", s_sd->mountPoint());
        struct stat st = {};
        if (stat(scan_root, &st) == 0 && S_ISDIR(st.st_mode)) {
            used_music_dir = true;
            ESP_LOGI(TAG, "从 /MUSIC 目录完整扫描音频文件（含子目录，上限 %u 首）", static_cast<unsigned>(MAX_TRACKS));
        } else {
            snprintf(scan_root, sizeof(scan_root), "%s", s_sd->mountPoint());
            ESP_LOGW(TAG, "未找到 %s/MUSIC，回退扫描整个 %s", s_sd->mountPoint(), s_sd->mountPoint());
        }
        scan_dir_recursive(scan_root, 0, new_list, &new_count);
        for (int i = 0; i < s_ext_stat_num; ++i) {
            ESP_LOGI(TAG, "扩展名统计 %s: 共 %u 个，纳入曲库 %u 个", s_ext_stats[i].ext,
                     s_ext_stats[i].total, s_ext_stats[i].added);
        }
        if (s_skipped_hidden > 0) {
            ESP_LOGI(TAG, "扫描中跳过隐藏/系统项（.或$开头、System Volume Information 等）: %u 个",
                     static_cast<unsigned>(s_skipped_hidden));
        }
        if (s_path_too_long > 0) {
            ESP_LOGW(TAG, "有 %u 个路径超过 %u 字节未能纳入", static_cast<unsigned>(s_path_too_long),
                     static_cast<unsigned>(MAX_PATH_LEN));
        }
        if (new_count > 0) {
            const size_t show_n = new_count < 5 ? new_count : 5;
            for (size_t i = 0; i < show_n; ++i) {
                ESP_LOGI(TAG, "曲目示例[%u]: %s", static_cast<unsigned>(i), new_list[i].path);
            }
        }
    }
    if (new_count > 1) {
        qsort(new_list, new_count, sizeof(TrackEntry), cmp_track_entry);
    }

    int new_index = -1;
    if (old_path[0] != '\0') {
        for (size_t i = 0; i < new_count; ++i) {
            if (strcmp(new_list[i].path, old_path) == 0) {
                new_index = static_cast<int>(i);
                break;
            }
        }
    }
    if (new_index < 0 && new_count > 0) {
        new_index = (s_cur_index >= 0 && static_cast<size_t>(s_cur_index) < new_count) ? s_cur_index : 0;
    }

    xSemaphoreTake(s_list_mux, portMAX_DELAY);
    TrackEntry *old_list = s_tracks;
    s_tracks = new_list;
    s_track_count = new_count;
    ++s_playlist_gen;
    xSemaphoreGive(s_list_mux);
    if (old_list != nullptr) {
        heap_caps_free(old_list);
    }

    s_cur_index = new_index;
    s_rate = 0;
    s_ch = 0;
    s_bits = 0;
    s_frames_sent = 0;
    s_duration_ms = 0;
    update_snap_name(new_index >= 0 ? new_list[new_index].name : "");
    s_base_state = (new_count > 0) ? PLAYER_STATE_IDLE : (usb_sd_can_access_fat() ? PLAYER_STATE_IDLE : PLAYER_STATE_NO_SD);

    char msg[64];
    snprintf(msg, sizeof(msg), "扫描完成：%u 首(%s)", static_cast<unsigned>(new_count),
             used_music_dir ? "MUSIC" : "根目录");
    set_snap_status(msg);
    refresh_snapshot_locked();
    ESP_LOGI(TAG, "曲库扫描完成：%u 首 (generation=%u)", static_cast<unsigned>(new_count), s_playlist_gen);
}

static void handle_command(const PlayerCmd &cmd)
{
    switch (cmd.type) {
    case CMD_PLAY_INDEX: {
        if (s_track_count == 0 || cmd.index < 0 || static_cast<size_t>(cmd.index) >= s_track_count ||
            !usb_sd_can_access_fat()) {
            return;
        }
        if (cmd.index == s_cur_index && s_session_open) {
            /* 同一曲重新点按：暂停则恢复，播放中不动 */
            s_play_intent = true;
            s_base_state = PLAYER_STATE_PLAYING;
        } else {
            close_session();
            s_cur_index = cmd.index;
            s_play_intent = true;
            s_base_state = PLAYER_STATE_PLAYING;
        }
        break;
    }
    case CMD_TOGGLE:
        if (!usb_sd_can_access_fat() || s_track_count == 0) {
            return;
        }
        if (s_cur_index < 0 || static_cast<size_t>(s_cur_index) >= s_track_count) {
            s_cur_index = 0;
        }
        if (s_play_intent) {
            /* 暂停：关 DAC 释放音频总线，但保留已打开文件与解码器 reservoir 状态 */
            stop_dac_session();
            s_play_intent = false;
            s_base_state = PLAYER_STATE_PAUSED;
            set_snap_status("已暂停");
        } else {
            s_play_intent = true;
            s_base_state = PLAYER_STATE_PLAYING;
            set_snap_status("播放中");
        }
        break;
    case CMD_NEXT:
    case CMD_PREV:
        if (s_track_count == 0 || !usb_sd_can_access_fat()) {
            return;
        }
        {
            const int n = static_cast<int>(s_track_count);
            const int step = (cmd.type == CMD_NEXT) ? 1 : -1;
            const int cur = (s_cur_index >= 0 && s_cur_index < n) ? s_cur_index : 0;
            close_session();
            s_cur_index = ((cur + step) % n + n) % n;
            s_play_intent = true;
            s_base_state = PLAYER_STATE_PLAYING;
        }
        break;
    case CMD_STOP:
        close_session();
        s_play_intent = false;
        s_base_state = PLAYER_STATE_IDLE;
        s_frames_sent = 0;
        set_snap_status("已停止");
        break;
    case CMD_RESCAN:
        rescan_playlist_now();
        break;
    default:
        break;
    }
}

static void player_step_playing(void)
{
    if (!s_play_intent) {
        return;
    }
    if (!usb_sd_can_access_fat()) {
        close_session();
        s_play_intent = false;
        return;
    }

    if (s_cur_index < 0 || static_cast<size_t>(s_cur_index) >= s_track_count) {
        if (s_track_count == 0) {
            return;
        }
        s_cur_index = 0;
    }

    if (!s_session_open) {
        const esp_err_t ret = open_session_for_track(s_cur_index);
        if (ret != ESP_OK) {
            if (ret == ESP_ERR_TIMEOUT || ret == ESP_ERR_INVALID_STATE) {
                /* DAC 正被自检音短暂占用，或状态切换中：稍后重试当前曲，不计失败 */
                vTaskDelay(pdMS_TO_TICKS(120));
                return;
            }
            if (ret != ESP_ERR_NOT_SUPPORTED && ++s_open_retry <= 4) {
                /* 文件打开/头读取阶段的瞬态 SD 错误：留在当前曲重试，不跳曲不误报格式不支持 */
                ESP_LOGW(TAG, "当前曲打开失败(%s)，200ms 后原地重试 %d/4", esp_err_to_name(ret), s_open_retry);
                set_snap_status("SD 读取重试中...");
                vTaskDelay(pdMS_TO_TICKS(200));
                return;
            }
            s_open_retry = 0;
            fail_current_track(ret);
            return;
        }
        s_open_retry = 0;
        s_fail_streak = 0;
    }

    /* 先送完上次解码但未写完的 PCM */
    if (s_pcm_pos < s_pcm_len) {
        if (!s_dac_active) {
            /* MP3/FLAC 首帧刚解出（或由暂停恢复）：以解码器实际格式启动 DAC */
            const esp_err_t dret = start_dac_session(s_rate);
            if (dret != ESP_OK) {
                ESP_LOGW(TAG, "启动 DAC 失败: %s", esp_err_to_name(dret));
                fail_current_track(dret);
                return;
            }
        }
        push_pcm_slice();
        refresh_snapshot_locked();
        return;
    }

    if (s_is_wav) {
        if (s_phys_offset >= s_stream_end) {
            advance_or_stop_after_finish();
            return;
        }
        const size_t frame_bytes = static_cast<size_t>(s_ch) * (s_bits / 8);
        uint64_t remain = s_stream_end - s_phys_offset;
        size_t want = (remain > s_pcm_cap) ? s_pcm_cap : static_cast<size_t>(remain);
        want -= want % frame_bytes;
        if (want == 0) {
            advance_or_stop_after_finish();
            return;
        }
        if (fseeko(s_fp, static_cast<off_t>(s_phys_offset), SEEK_SET) != 0) {
            fail_current_track(ESP_FAIL);
            return;
        }
        const size_t got = fread(s_pcm, 1, want, s_fp);
        if (got == 0) {
            fail_current_track(ESP_FAIL);
            return;
        }
        s_pcm_len = static_cast<uint32_t>(got);
        s_pcm_pos = 0;
        s_phys_offset += got;
        push_pcm_slice();
        refresh_snapshot_locked();
        return;
    }

    /* MP3 / FLAC simple decoder 步进 */
    if (s_pcm_cap < INITIAL_PCM_BUF_BYTES) {
        s_pcm_cap = INITIAL_PCM_BUF_BYTES;
    }
    if (s_raw_len == 0 && !s_input_eof) {
        if (read_more_input() != ESP_OK) {
            fail_current_track(ESP_FAIL);
            return;
        }
    }

    esp_audio_simple_dec_raw_t raw = {};
    raw.buffer = s_in;
    raw.len = s_raw_len;
    raw.eos = s_input_eof;
    raw.frame_recover = ESP_AUDIO_SIMPLE_DEC_RECOVERY_NONE;
    esp_audio_simple_dec_out_t out = {};
    out.buffer = s_pcm;
    out.len = static_cast<uint32_t>(s_pcm_cap);

    const esp_audio_err_t aerr = esp_audio_simple_dec_process(s_dec, &raw, &out);
    if (aerr == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH) {
        const size_t need = out.needed_size > s_pcm_cap * 2 ? out.needed_size : s_pcm_cap * 2;
        if (need > MAX_PCM_BUF_BYTES) {
            fail_current_track(ESP_ERR_NO_MEM);
            return;
        }
        uint8_t *grown = static_cast<uint8_t *>(heap_caps_realloc(s_pcm, need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (grown == nullptr) {
            fail_current_track(ESP_ERR_NO_MEM);
            return;
        }
        s_pcm = grown;
        s_pcm_cap = need;
        return;
    }
    if (aerr != ESP_AUDIO_ERR_OK) {
        ESP_LOGW(TAG, "simple_dec_process 错误: %d (consumed=%u)", static_cast<int>(aerr), raw.consumed);
        fail_current_track(ESP_FAIL);
        return;
    }
    if (raw.consumed > s_raw_len || out.decoded_size > s_pcm_cap) {
        fail_current_track(ESP_FAIL);
        return;
    }

    if (raw.consumed > 0) {
        memmove(s_in, s_in + raw.consumed, s_raw_len - raw.consumed);
        s_raw_len -= raw.consumed;
    }

    bool progress = (raw.consumed > 0 || out.decoded_size > 0);
    if (out.decoded_size > 0) {
        esp_audio_simple_dec_info_t fmt = {};
        if (esp_audio_simple_dec_get_info(s_dec, &fmt) != ESP_AUDIO_ERR_OK) {
            fail_current_track(ESP_FAIL);
            return;
        }
        if (!audio_player_rate_supported(fmt.sample_rate) || fmt.channel < 1 || fmt.channel > 2 ||
            (fmt.bits_per_sample != 16 && fmt.bits_per_sample != 24 && fmt.bits_per_sample != 32)) {
            ESP_LOGW(TAG, "解码格式超出支持：%uHz ch=%u bits=%u", fmt.sample_rate, fmt.channel, fmt.bits_per_sample);
            fail_current_track(ESP_ERR_NOT_SUPPORTED);
            return;
        }
        if (!s_dac_active) {
            s_rate = fmt.sample_rate;
            s_ch = fmt.channel;
            s_bits = fmt.bits_per_sample;
            const esp_err_t dret = start_dac_session(s_rate);
            if (dret != ESP_OK) {
                fail_current_track(dret);
                return;
            }
        } else if (fmt.sample_rate != s_rate || fmt.channel != s_ch || fmt.bits_per_sample != s_bits) {
            ESP_LOGW(TAG, "流中途采样参数变化，暂不支持自动切换");
            fail_current_track(ESP_ERR_NOT_SUPPORTED);
            return;
        }
        s_pcm_len = out.decoded_size;
        s_pcm_pos = 0;
        push_pcm_slice();
        s_no_progress_loops = 0;
        refresh_snapshot_locked();
        return;
    }

    if (s_input_eof && (s_raw_len == 0 || s_no_progress_loops >= 8)) {
        /* EOF 下解码器已消化完能解的帧，残余不足一帧的尾字节正常收尾切下一首，不算播放失败 */
        if (s_raw_len != 0) {
            ESP_LOGI(TAG, "流结束残余 %u 字节不足一帧，正常切下一首", static_cast<unsigned>(s_raw_len));
        }
        advance_or_stop_after_finish();
        return;
    }

    if (!progress) {
        ++s_no_progress_loops;
        if (s_no_progress_loops > 64) {
            fail_current_track(ESP_ERR_INVALID_RESPONSE);
            return;
        }
        if (!s_input_eof) {
            (void)read_more_input();
        }
    } else {
        s_no_progress_loops = 0;
    }
    refresh_snapshot_locked();
}

static void apply_volume_if_changed(void)
{
    static uint8_t last_vol = 0xFF;
    static bool last_muted = false;
    uint8_t vol = 50, muted_u8 = 0;
    periph_demo_get_volume(&vol, &muted_u8);
    const bool muted = muted_u8 != 0;
    if (s_dac_active && (vol != last_vol || muted != last_muted)) {
        Cs43131 *dac = periph_demo_dac();
        if (dac != nullptr) {
            (void)dac->setVolume(vol, muted);
        }
    }
    last_vol = vol;
    last_muted = muted;
}

static void player_task_main(void *arg)
{
    arg = arg;
    /* 等待开机 DAC 自检与播放器任务调度稳定后再首次扫描 */
    vTaskDelay(pdMS_TO_TICKS(1500));

    s_in = static_cast<uint8_t *>(heap_caps_aligned_alloc(64, IN_BUF_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    s_pcm_cap = INITIAL_PCM_BUF_BYTES;
    s_pcm = static_cast<uint8_t *>(heap_caps_malloc(s_pcm_cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (s_in == nullptr || s_pcm == nullptr) {
        ESP_LOGE(TAG, "播放器缓冲分配失败");
        s_base_state = PLAYER_STATE_ERROR;
        set_snap_status("内存不足，播放器不可用");
        refresh_snapshot_locked();
        vTaskDelete(nullptr);
        return;
    }

    rescan_playlist_now();

    uint32_t last_vol_check = 0;
    while (1) {
        /* USB 服务请求静默：立即关文件/解码器/DAC 并发送确认信号 */
        if (s_quiesce_req.load()) {
            close_session();
            s_play_intent = false;
            s_base_state = PLAYER_STATE_PAUSED;
            refresh_snapshot_locked();
            xSemaphoreGive(s_quiesce_sem);
            while (s_quiesce_req.load()) {
                vTaskDelay(pdMS_TO_TICKS(30));
            }
            continue;
        }

        PlayerCmd cmd = {};
        while (xQueueReceive(s_cmd_queue, &cmd, 0) == pdTRUE) {
            handle_command(cmd);
        }

        if (!usb_sd_can_access_fat() && s_session_open) {
            close_session();
            s_play_intent = false;
            refresh_snapshot_locked();
        }

        player_step_playing();

        const uint32_t now_ms = static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
        if (now_ms - last_vol_check >= 150U) {
            last_vol_check = now_ms;
            apply_volume_if_changed();
            refresh_snapshot_locked();
        }

        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

esp_err_t audio_player_start(void)
{
    if (s_started.load()) {
        return ESP_OK;
    }

    if (player_minimp3_register() != ESP_OK) {
        ESP_LOGE(TAG, "注册 MP3(minimp3) 解码器失败");
        return ESP_FAIL;
    }
    if (esp_flac_dec_register() != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "注册 FLAC 解码器失败");
        return ESP_FAIL;
    }

    /* M4A(MP4)/AAC/OGG/OPUS：复用 esp_audio_codec 已编译的容器解析器与解码库，仅按引用链接所需模块 */
    struct { const char *name; esp_audio_err_t (*reg)(void); } extra_regs[] = {
        {"AAC", esp_aac_dec_register},
        {"ALAC", esp_alac_dec_register},
        {"Vorbis", esp_vorbis_dec_register},
        {"Opus", esp_opus_dec_register},
        {"M4A容器", esp_m4a_dec_register},
        {"OGG容器", esp_ogg_dec_register},
    };
    for (const auto &r : extra_regs) {
        const esp_audio_err_t er = r.reg();
        if (er != ESP_AUDIO_ERR_OK) {
            ESP_LOGW(TAG, "注册 %s 解码/容器返回 %d（对应格式可能不可播）", r.name, static_cast<int>(er));
        } else {
            ESP_LOGI(TAG, "已注册 %s 解码支持", r.name);
        }
    }

    s_sd = periph_demo_sd();
    s_list_mux = xSemaphoreCreateMutex();
    s_quiesce_sem = xSemaphoreCreateBinary();
    s_cmd_queue = xQueueCreate(12, sizeof(PlayerCmd));
    if (s_list_mux == nullptr || s_quiesce_sem == nullptr || s_cmd_queue == nullptr) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_snap, 0, sizeof(s_snap));
    s_snap.state = PLAYER_STATE_IDLE;
    s_snap.track_index = -1;
    snprintf(s_snap.status_msg, sizeof(s_snap.status_msg), "正在初始化播放器");
    update_snap_name("");

    if (xTaskCreatePinnedToCore(player_task_main, "audio_player", 32 * 1024, nullptr, 5,
                                nullptr, 1) != pdPASS) {
        ESP_LOGE(TAG, "创建 audio_player 任务失败");
        return ESP_ERR_NO_MEM;
    }
    s_started.store(true);
    return ESP_OK;
}

static void post_cmd(int type, int index = 0)
{
    if (!s_started.load() || s_cmd_queue == nullptr) {
        return;
    }
    PlayerCmd cmd = {type, index};
    (void)xQueueSend(s_cmd_queue, &cmd, 0);
}

void audio_player_play_index(int index)
{
    post_cmd(CMD_PLAY_INDEX, index);
}

void audio_player_toggle_play_pause(void)
{
    post_cmd(CMD_TOGGLE);
}

void audio_player_play_next(void)
{
    post_cmd(CMD_NEXT);
}

void audio_player_play_prev(void)
{
    post_cmd(CMD_PREV);
}

void audio_player_stop(void)
{
    post_cmd(CMD_STOP);
}

void audio_player_rescan(void)
{
    post_cmd(CMD_RESCAN);
}

bool audio_player_quiesce_for_usb(uint32_t timeout_ms)
{
    if (!s_started.load()) {
        return true;
    }
    /* 清掉历史信号量计数后请求静默 */
    while (xSemaphoreTake(s_quiesce_sem, 0) == pdTRUE) {
    }
    s_quiesce_req.store(true);
    const bool ok = (xSemaphoreTake(s_quiesce_sem, pdMS_TO_TICKS(timeout_ms)) == pdTRUE);
    if (!ok) {
        s_quiesce_req.store(false);
        ESP_LOGE(TAG, "USB 请求播放器静默超时");
    }
    return ok;
}

void audio_player_notify_sd_local(bool local_ready)
{
    if (!s_started.load()) {
        return;
    }
    if (local_ready) {
        s_quiesce_req.store(false);
        post_cmd(CMD_RESCAN);
    }
}
