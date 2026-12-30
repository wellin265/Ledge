/*
 * MP3 帧解码后端：复用参考工程 HEI_MAO_POD2 的 minimp3 后端方案
 * （minimp3 单头解码器见同目录 minimp3.h，许可证见 minimp3_LICENSE.txt，CC0/MIT）。
 * 注册为 esp_audio_codec 的 ESP_AUDIO_TYPE_MP3 帧解码器，容器/帧边界交给
 * libesp_audio_simple_dec.a 的 MP3 simple parser 处理。
 *
 * 关键点（沿用参考实现经验）：输出容量不足时先返回 needed_size 而不消费输入、
 * 不推进 bit reservoir，避免丢帧后爆音或跳帧。
 */
#include <limits.h>
#include <string.h>

#include "esp_audio_dec_reg.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

static const char *TAG = "mp3_backend";

typedef struct {
    mp3dec_t decoder;
    mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
} mp3_context_t;

static esp_audio_err_t mp3_open(void *cfg, uint32_t cfg_sz, void **handle)
{
    (void)cfg;
    (void)cfg_sz;
    if (handle == NULL) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }
    *handle = NULL;
    mp3_context_t *ctx = heap_caps_malloc(sizeof(*ctx), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ctx == NULL) {
        return ESP_AUDIO_ERR_MEM_LACK;
    }
    memset(ctx, 0, sizeof(*ctx));
    mp3dec_init(&ctx->decoder);
    *handle = ctx;
    ESP_LOGI(TAG, "MP3 后端就绪：minimp3 (PSRAM state=%uB)", (unsigned)sizeof(*ctx));
    return ESP_AUDIO_ERR_OK;
}

static esp_audio_err_t mp3_reset(void *handle)
{
    if (handle == NULL) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }
    mp3_context_t *ctx = (mp3_context_t *)handle;
    memset(&ctx->decoder, 0, sizeof(ctx->decoder));
    mp3dec_init(&ctx->decoder);
    return ESP_AUDIO_ERR_OK;
}

static esp_audio_err_t mp3_close(void *handle)
{
    if (handle == NULL) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }
    heap_caps_free(handle);
    return ESP_AUDIO_ERR_OK;
}

static esp_audio_err_t mp3_decode(void *handle, esp_audio_dec_in_raw_t *raw,
                                  esp_audio_dec_out_frame_t *out, esp_audio_dec_info_t *info)
{
    if (handle == NULL || raw == NULL || out == NULL || info == NULL) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }
    raw->consumed = 0;
    out->decoded_size = 0;
    out->needed_size = 0;
    if ((raw->buffer == NULL && raw->len != 0) || raw->len > INT_MAX || out->buffer == NULL) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }
    if (raw->frame_recover != ESP_AUDIO_DEC_RECOVERY_NONE) {
        return ESP_AUDIO_ERR_NOT_SUPPORT;
    }
    if (raw->len == 0) {
        return ESP_AUDIO_ERR_OK;
    }

    mp3_context_t *ctx = (mp3_context_t *)handle;
    if (out->len < sizeof(ctx->pcm)) {
        out->needed_size = sizeof(ctx->pcm);
        return ESP_AUDIO_ERR_BUFF_NOT_ENOUGH;
    }

    mp3dec_frame_info_t frame = {0};
    int samples = mp3dec_decode_frame(&ctx->decoder, raw->buffer, (int)raw->len, ctx->pcm, &frame);
    if (frame.frame_bytes < 0 || (uint32_t)frame.frame_bytes > raw->len) {
        return ESP_AUDIO_ERR_FAIL;
    }
    raw->consumed = (uint32_t)frame.frame_bytes;
    if (frame.frame_bytes == 0) {
        return ESP_AUDIO_ERR_OK;
    }
    if (frame.layer != 3) {
        return ESP_AUDIO_ERR_NOT_SUPPORT;
    }
    /* bit reservoir 未就绪时 consumed>0 而 samples==0 属正常现象，继续喂后续帧 */
    if (frame.channels < 1 || frame.channels > 2 || frame.hz <= 0 ||
        samples < 0 || samples > MINIMP3_MAX_SAMPLES_PER_FRAME / frame.channels) {
        return ESP_AUDIO_ERR_FAIL;
    }

    *info = (esp_audio_dec_info_t){
        .sample_rate = (uint32_t)frame.hz,
        .bits_per_sample = 16,
        .channel = (uint8_t)frame.channels,
        .bitrate = (uint32_t)frame.bitrate_kbps * 1000U,
        .frame_size = (uint32_t)samples * (uint32_t)frame.channels * sizeof(mp3d_sample_t),
    };
    out->decoded_size = info->frame_size;
    if (out->decoded_size != 0) {
        memcpy(out->buffer, ctx->pcm, out->decoded_size);
    }
    return ESP_AUDIO_ERR_OK;
}

esp_err_t player_minimp3_register(void)
{
    static const esp_audio_dec_ops_t ops = {
        .open = mp3_open,
        .decode = mp3_decode,
        .reset = mp3_reset,
        .close = mp3_close,
    };
    return esp_audio_dec_register(ESP_AUDIO_TYPE_MP3, &ops) == ESP_AUDIO_ERR_OK ? ESP_OK : ESP_FAIL;
}
