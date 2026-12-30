#pragma once

#include <cstdint>
#include <cstdio>

#include "esp_err.h"

/* 播放器支持的文件格式与元数据探测（解析逻辑参考项目既有实现 audio_player.c / video_wav.c） */
struct AudioFileProbe {
    uint64_t file_size = 0;
    uint32_t sample_rate = 0;
    uint8_t channels = 0;
    uint8_t bits_per_sample = 0;
    uint64_t duration_ms = 0;
    uint64_t data_offset = 0;     /* WAV data chunk 起始偏移 */
    uint64_t data_bytes = 0;      /* WAV data chunk 有效字节数 */
    bool is_wav = false;
    bool is_mp3 = false;
    bool is_flac = false;
    bool is_m4a = false;   /* .m4a / .mp4 音轨（MP4 容器 simple decoder） */
    bool is_aac = false;   /* .aac 裸 ADTS 流（AAC simple decoder，data_offset 为跳过 ID3v2 后的起点） */
    bool is_ogg = false;   /* .ogg / .opus（OGG 容器 simple decoder） */
};

/* 识别音频扩展名 .mp3 / .flac / .wav / .m4a / .mp4 / .aac / .ogg / .opus（大小写不敏感） */
bool audio_file_is_supported_name(const char *name);

/* CS43131 支持的采样率档位（32k/44.1k/48k/88.2k/96k/176.4k/192k） */
bool audio_player_rate_supported(uint32_t sample_rate_hz);

/* 探测文件头元数据（WAV/FLAC 精确帧数时长；MP3 优先 Xing/Info/VBRI，否则按实际首帧码率估算） */
esp_err_t audio_file_probe(const char *path, AudioFileProbe *out);

/* MP3：跳过 ID3v2（含 v2.4 footer）与末尾 ID3v1，输出音频区 [start, end) */
esp_err_t audio_mp3_audio_range(FILE *fp, uint64_t file_size, uint64_t *start_out, uint64_t *end_out);

/* FLAC：跳过所有 Vorbis comment/封面等 metadata block，构造虚拟 42B 头（fLaC + STREAMINFO 且 last=1），
 * 供 esp_audio_simple_dec 从纯音频帧开始解析。 */
esp_err_t audio_flac_frame_start(FILE *fp, uint64_t file_size, uint8_t hdr42[42], uint64_t *frames_offset_out);
