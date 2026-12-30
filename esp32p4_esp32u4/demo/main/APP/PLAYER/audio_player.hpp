#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * SD 卡音乐播放器服务（MP3 / FLAC / PCM WAV）：
 * - 优先完整扫描 /sdcard/MUSIC（不存在时回退 /sdcard，递归最多 8 层，上限 2048 首，长中文名不丢弃）；
 * - 支持 MP3 / FLAC / PCM WAV / M4A(MP4) / AAC(ADTS) / OGG / OPUS；
 * - 复用现有 CS43131 + MyI2s(I2S1 TX) + MyIic(I2C1)，通过 periph_demo 导出的 DAC 会话锁与提示音互斥；
 * - 复用参考项目验证过的 minimp3 后端 + esp_audio_codec FLAC 解码器/simple parser，WAV 为 PCM 直通；
 * - 与 USB MSC 协调：USB 接管 SD 前先静默播放器（关闭文件与解码器、停耳放），PC 退出后重扫曲库。
 */

enum {
    PLAYER_STATE_IDLE = 0,      /* 就绪/已停止 */
    PLAYER_STATE_PLAYING = 1,   /* 播放中 */
    PLAYER_STATE_PAUSED = 2,    /* 已暂停 */
    PLAYER_STATE_SCANNING = 3,  /* 正在扫描曲库 */
    PLAYER_STATE_NO_SD = 4,     /* 无卡或未挂载 */
    PLAYER_STATE_USB_BUSY = 5,  /* SD 卡已被 USB 共享占用 */
    PLAYER_STATE_ERROR = 6,     /* 播放或解码错误 */
};

typedef struct {
    int state;
    int track_index;            /* 当前选中曲目索引（0 起，无曲目为 -1） */
    int track_count;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bits_per_sample;
    uint8_t volume;
    uint8_t muted;
    char current_name[256];
    char status_msg[64];
    unsigned playlist_generation;
} AudioPlayerSnapshot;

esp_err_t audio_player_start(void);

void audio_player_play_index(int index);
void audio_player_toggle_play_pause(void);
void audio_player_play_next(void);
void audio_player_play_prev(void);
void audio_player_stop(void);
void audio_player_rescan(void);

void audio_player_get_snapshot(AudioPlayerSnapshot *out);
bool audio_player_get_track_name(int index, char *name_out, size_t name_cap);

/* 供 USB SD 仲裁服务调用的握手接口（一般由 UI/按键只调上面的控制接口） */
bool audio_player_quiesce_for_usb(uint32_t timeout_ms);
void audio_player_notify_sd_local(bool local_ready);

#ifdef __cplusplus
}
#endif
