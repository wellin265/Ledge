/*
 * 音频文件格式探测与头部元数据跳过（适配自本地参考项目 HEI_MAO_POD2 audio_player.c / video_wav.c）
 * 支持范围：MP3 Layer III、FLAC、PCM WAV（16/24/32bit，单/双声道，含 PCM 子格式 WAVE_FORMAT_EXTENSIBLE）。
 */
#include "audio_probe.hpp"

#include <cstring>
#include <strings.h>
#include <sys/stat.h>

static uint16_t le16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

static uint32_t le32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

static uint32_t be32(const uint8_t *p)
{
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

static bool read_exact(FILE *fp, void *buf, size_t n)
{
    return fread(buf, 1, n, fp) == n;
}

bool audio_file_is_supported_name(const char *name)
{
    if (name == nullptr) {
        return false;
    }
    const char *dot = strrchr(name, '.');
    if (dot == nullptr) {
        return false;
    }
    return strcasecmp(dot, ".mp3") == 0 || strcasecmp(dot, ".flac") == 0 ||
           strcasecmp(dot, ".wav") == 0 || strcasecmp(dot, ".m4a") == 0 ||
           strcasecmp(dot, ".mp4") == 0 || strcasecmp(dot, ".aac") == 0 ||
           strcasecmp(dot, ".ogg") == 0 || strcasecmp(dot, ".opus") == 0;
}

bool audio_player_rate_supported(uint32_t rate)
{
    switch (rate) {
    case 32000:
    case 44100:
    case 48000:
    case 88200:
    case 96000:
    case 176400:
    case 192000:
        return true;
    default:
        return false;
    }
}

static uint64_t be64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v = (v << 8) | p[i];
    }
    return v;
}

/* MP4/M4A：验证 ftyp，并在 moov/mvhd 中提取总时长（不影响流式解码，仅用于进度条） */
static esp_err_t probe_m4a(FILE *fp, AudioFileProbe *info)
{
    uint8_t hdr[16];
    if (fseeko(fp, 0, SEEK_SET) != 0 || !read_exact(fp, hdr, sizeof(hdr)) ||
        memcmp(hdr + 4, "ftyp", 4) != 0) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    info->is_m4a = true;
    info->data_offset = 0;

    auto read_box = [](FILE *f, uint64_t limit, uint64_t *body_off, uint64_t *body_len,
                       char type[4]) -> bool {
        uint8_t h[16];
        if (fread(h, 1, 8, f) != 8) return false;
        uint64_t sz = (static_cast<uint64_t>(h[0]) << 24) | (static_cast<uint64_t>(h[1]) << 16) |
                      (static_cast<uint64_t>(h[2]) << 8) | h[3];
        memcpy(type, h + 4, 4);
        uint64_t hdr_sz = 8;
        if (sz == 1) {
            if (fread(h + 8, 1, 8, f) != 8) return false;
            uint64_t big = 0;
            for (int i = 8; i < 16; ++i) big = (big << 8) | h[i];
            sz = big;
            hdr_sz = 16;
        } else if (sz == 0) {
            sz = limit - (static_cast<uint64_t>(ftello(f)) - hdr_sz);
        }
        const off_t cur = ftello(f);
        if (cur < 0 || sz < hdr_sz) return false;
        *body_off = static_cast<uint64_t>(cur);
        *body_len = sz - hdr_sz;
        if (*body_off + *body_len > limit) return false;
        return true;
    };

    const uint64_t fsz = info->file_size;
    if (fseeko(fp, 0, SEEK_SET) != 0) {
        return ESP_FAIL;
    }
    while (true) {
        const off_t pos = ftello(fp);
        if (pos < 0 || static_cast<uint64_t>(pos) >= fsz) break;
        uint64_t boff = 0, blen = 0;
        char type[4] = {};
        if (!read_box(fp, fsz, &boff, &blen, type)) break;
        const uint64_t next_top = boff + blen;
        if (memcmp(type, "moov", 4) == 0) {
            while (true) {
                const off_t ip = ftello(fp);
                if (ip < 0 || static_cast<uint64_t>(ip) >= boff + blen) break;
                uint64_t io = 0, il = 0;
                char it[4] = {};
                if (!read_box(fp, boff + blen, &io, &il, it)) break;
                if (memcmp(it, "mvhd", 4) == 0 && il >= 20) {
                    uint8_t mb[36] = {};
                    const size_t take = il < sizeof(mb) ? static_cast<size_t>(il) : sizeof(mb);
                    if (fread(mb, 1, take, fp) == take) {
                        const uint8_t ver = mb[0];
                        const uint32_t ts = (ver == 1 && il >= 32) ? be32(mb + 20) : be32(mb + 12);
                        const uint64_t dur = (ver == 1 && il >= 32) ? be64(mb + 24) : be32(mb + 16);
                        if (ts > 0 && dur > 0) {
                            info->duration_ms = (dur / ts) * 1000ULL + (dur % ts) * 1000ULL / ts;
                        }
                    }
                    break;
                }
                if (fseeko(fp, static_cast<off_t>(io + il), SEEK_SET) != 0) break;
            }
            break;
        }
        if (fseeko(fp, static_cast<off_t>(next_top), SEEK_SET) != 0) break;
    }
    return ESP_OK;
}

/* AAC ADTS：跳过 ID3v2 记录音频起点，扫描 ADTS 同步字解析采样率与码率以估算时长 */
static esp_err_t probe_aac(FILE *fp, AudioFileProbe *info)
{
    uint64_t start = 0;
    uint8_t id3[10];
    if (fseeko(fp, 0, SEEK_SET) == 0 && read_exact(fp, id3, sizeof(id3)) &&
        memcmp(id3, "ID3", 3) == 0) {
        const uint64_t tag_sz = (static_cast<uint64_t>(id3[6]) << 21) |
                                (static_cast<uint64_t>(id3[7]) << 14) |
                                (static_cast<uint64_t>(id3[8]) << 7) | id3[9];
        start = 10 + tag_sz + ((id3[5] & 0x10) ? 10 : 0);
        if (start > info->file_size) start = 0;
    }
    info->is_aac = true;
    info->data_offset = start;

    static const uint32_t sr_tab[12] = {96000, 88200, 64000, 48000, 44100, 32000,
                                        24000, 22050, 16000, 12000, 11025, 8000};
    uint8_t buf[16384];
    if (fseeko(fp, static_cast<off_t>(start), SEEK_SET) != 0) return ESP_OK;
    const size_t got = fread(buf, 1, sizeof(buf), fp);
    for (size_t i = 0; i + 7 < got; ++i) {
        /* ADTS：b0=0xFF, b1[7:4]=sync尾+ID+layer(须=0xF), b2[5:2]=sf_idx, ch=((b2&1)<<2)|(b3>>6),
         * frame_len(13bit) = ((b3&3)<<11)|(b4<<3)|(b5>>5)，每帧 1024 个采样点（无独立码率字段） */
        if (buf[i] == 0xFF && (buf[i + 1] & 0xF6) == 0xF0) {
            const uint8_t sr_idx = (buf[i + 2] >> 2) & 0x0F;
            const uint8_t ch = static_cast<uint8_t>(((buf[i + 2] & 0x01) << 2) | ((buf[i + 3] >> 6) & 0x03));
            const uint32_t frame_len = (static_cast<uint32_t>(buf[i + 3] & 0x03) << 11) |
                                       (static_cast<uint32_t>(buf[i + 4]) << 3) | (buf[i + 5] >> 5);
            if (sr_idx >= 12 || frame_len < 7) {
                continue;
            }
            info->sample_rate = sr_tab[sr_idx];
            info->channels = (ch >= 1 && ch <= 2) ? ch : 2;
            info->bits_per_sample = 16;
            /* 按首帧帧长估算平均码率并换算总时长（VBR 为近似值） */
            const uint64_t data_bytes = info->file_size - start;
            const uint64_t denom = static_cast<uint64_t>(frame_len) * info->sample_rate;
            if (denom > 0) {
                info->duration_ms = data_bytes * 1024ULL * 1000ULL / denom;
            }
            break;
        }
    }
    return ESP_OK;
}

static esp_err_t probe_wav(FILE *fp, AudioFileProbe *info)
{
    if (fseeko(fp, 0, SEEK_SET) != 0) {
        return ESP_FAIL;
    }
    uint8_t hdr[12];
    if (!read_exact(fp, hdr, sizeof(hdr)) || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    bool have_fmt = false, have_data = false;
    uint16_t format = 0, channels = 0, block_align = 0, bits = 0;
    uint32_t rate = 0;
    uint64_t data_offset = 0, data_bytes = 0;
    for (unsigned chunk = 0; chunk < 64; ++chunk) {
        uint8_t ch[8];
        if (!read_exact(fp, ch, sizeof(ch))) {
            break;
        }
        const uint32_t size = le32(ch + 4);
        const off_t body = ftello(fp);
        if (body < 0) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        if (!memcmp(ch, "fmt ", 4)) {
            uint8_t fmt[40] = {};
            const size_t take = size < sizeof(fmt) ? size : sizeof(fmt);
            if (size < 16 || !read_exact(fp, fmt, take)) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            format = le16(fmt);
            channels = le16(fmt + 2);
            rate = le32(fmt + 4);
            block_align = le16(fmt + 12);
            bits = le16(fmt + 14);
            /* WAVE_FORMAT_EXTENSIBLE：仅接受 SubFormat = PCM GUID */
            if (format == 0xFFFE) {
                static const uint8_t pcm_guid[16] = {
                    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
                    0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
                const uint16_t cb = size >= 18 ? le16(fmt + 16) : 0;
                const uint16_t valid = size >= 20 ? le16(fmt + 18) : 0;
                if (size < 40 || take < 40 || cb < 22 || !valid || valid > bits ||
                    memcmp(fmt + 24, pcm_guid, sizeof(pcm_guid))) {
                    return ESP_ERR_NOT_SUPPORTED;
                }
                format = 1;
            }
            have_fmt = true;
            const uint64_t skip = static_cast<uint64_t>(size) - take + (size & 1U);
            if (skip && fseeko(fp, static_cast<off_t>(skip), SEEK_CUR) != 0) {
                return ESP_FAIL;
            }
        } else if (!memcmp(ch, "data", 4)) {
            data_offset = static_cast<uint64_t>(body);
            data_bytes = size;
            have_data = true;
            break;
        } else {
            if (size > 0x7FFFFFF0U || fseeko(fp, static_cast<off_t>(size + (size & 1U)), SEEK_CUR) != 0) {
                return ESP_ERR_INVALID_RESPONSE;
            }
        }
    }
    if (!have_fmt || !have_data || data_offset > info->file_size) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (format != 1 || (channels != 1 && channels != 2) ||
        (bits != 16 && bits != 24 && bits != 32) || rate == 0 ||
        block_align != static_cast<uint16_t>(channels * (bits / 8))) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    uint64_t available = info->file_size - data_offset;
    if (data_bytes == 0 || data_bytes == UINT32_MAX || data_bytes > available) {
        data_bytes = available;
    }
    const uint64_t frames = data_bytes / block_align;
    if (frames == 0) {
        return ESP_ERR_NOT_FOUND;
    }
    data_bytes = frames * block_align;

    info->sample_rate = rate;
    info->channels = static_cast<uint8_t>(channels);
    info->bits_per_sample = static_cast<uint8_t>(bits);
    info->duration_ms = frames * 1000ULL / rate;
    info->data_offset = data_offset;
    info->data_bytes = data_bytes;
    info->is_wav = true;
    return ESP_OK;
}

static void probe_mp3(FILE *fp, AudioFileProbe *info)
{
    uint8_t h[10];
    uint64_t start = 0;
    if (fseeko(fp, 0, SEEK_SET) != 0 || fread(h, 1, 10, fp) != 10) {
        return;
    }
    if (!memcmp(h, "ID3", 3)) {
        if ((h[6] | h[7] | h[8] | h[9]) & 0x80) {
            return;
        }
        start = 10 + ((static_cast<uint32_t>(h[6]) << 21) | (static_cast<uint32_t>(h[7]) << 14) |
                      (static_cast<uint32_t>(h[8]) << 7) | h[9]);
        if (h[3] == 4 && (h[5] & 0x10)) {
            start += 10;
        }
    }
    if (start >= info->file_size || fseeko(fp, static_cast<off_t>(start), SEEK_SET) != 0) {
        return;
    }

    uint32_t header = 0;
    static const uint16_t rates[3] = {44100, 48000, 32000};
    static const uint16_t bitrates[2][15] = {
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
    };
    for (uint32_t n = 0; n < 128 * 1024 && start + n < info->file_size; ++n) {
        int c = fgetc(fp);
        if (c == EOF) {
            return;
        }
        header = (header << 8) | static_cast<uint8_t>(c);
        if (n < 3 || (header & 0xFFE00000U) != 0xFFE00000U) {
            continue;
        }
        const unsigned version = (header >> 19) & 3U, layer = (header >> 17) & 3U;
        const unsigned br = (header >> 12) & 15U, sr = (header >> 10) & 3U;
        if (version == 1 || layer != 1 || br == 0 || br == 15 || sr == 3) {
            continue;
        }
        const unsigned rate = rates[sr] / (version == 3 ? 1 : (version == 2 ? 2 : 4));
        const unsigned kbps = bitrates[version == 3][br];
        const unsigned samples = version == 3 ? 1152 : 576;
        const unsigned size = (version == 3 ? 144000 : 72000) * kbps / rate + ((header >> 9) & 1U);
        const uint64_t offset = start + n - 3;
        if (size < 32 || size > 2048 || offset + size > info->file_size) {
            continue;
        }
        uint8_t frame[2048];
        if (fseeko(fp, static_cast<off_t>(offset), SEEK_SET) != 0 || fread(frame, 1, size, fp) != size) {
            return;
        }
        const unsigned channels = ((header >> 6) & 3U) == 3U ? 1 : 2;
        const uint32_t xing = 4 + ((header & 0x10000) ? 0 : 2) + (version == 3 ? (channels == 1 ? 17 : 32) : (channels == 1 ? 9 : 17));
        uint32_t total_frames = 0;
        if (xing + 12 <= size && (!memcmp(frame + xing, "Xing", 4) || !memcmp(frame + xing, "Info", 4)) &&
            (be32(frame + xing + 4) & 1U)) {
            total_frames = be32(frame + xing + 8);
        } else if (size >= 54 && !memcmp(frame + 36, "VBRI", 4)) {
            total_frames = be32(frame + 50);
        }
        info->sample_rate = rate;
        info->channels = static_cast<uint8_t>(channels);
        info->bits_per_sample = 16;
        if (total_frames) {
            info->duration_ms = static_cast<uint64_t>(total_frames) * samples * 1000ULL / rate;
        } else {
            uint64_t end = info->file_size;
            if (end >= 128 && fseeko(fp, static_cast<off_t>(end - 128), SEEK_SET) == 0 &&
                fread(h, 1, 3, fp) == 3 && !memcmp(h, "TAG", 3)) {
                end -= 128;
            }
            info->duration_ms = (end - offset) * 8ULL / kbps;
        }
        info->is_mp3 = true;
        return;
    }
}

esp_err_t audio_file_probe(const char *path, AudioFileProbe *info)
{
    if (path == nullptr || info == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    *info = {};
    struct stat st = {};
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        return ESP_FAIL;
    }
    info->file_size = static_cast<uint64_t>(st.st_size);
    FILE *fp = fopen(path, "rb");
    if (fp == nullptr) {
        return ESP_FAIL;
    }

    const char *ext = strrchr(path, '.');
    const bool is_flac = ext != nullptr && strcasecmp(ext, ".flac") == 0;
    const bool is_wav = ext != nullptr && strcasecmp(ext, ".wav") == 0;
    const bool is_mp3 = ext != nullptr && strcasecmp(ext, ".mp3") == 0;

    const bool is_m4a = ext != nullptr && (strcasecmp(ext, ".m4a") == 0 || strcasecmp(ext, ".mp4") == 0);
    const bool is_aac = ext != nullptr && strcasecmp(ext, ".aac") == 0;
    const bool is_ogg = ext != nullptr && (strcasecmp(ext, ".ogg") == 0 || strcasecmp(ext, ".opus") == 0);
    if (is_m4a || is_aac || is_ogg) {
        esp_err_t ret = ESP_OK;
        if (is_m4a) {
            ret = probe_m4a(fp, info);
        } else if (is_aac) {
            ret = probe_aac(fp, info);
        } else {
            uint8_t ogg_hdr[4] = {};
            ret = (fseeko(fp, 0, SEEK_SET) == 0 && read_exact(fp, ogg_hdr, 4) &&
                   memcmp(ogg_hdr, "OggS", 4) == 0) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
            if (ret == ESP_OK) {
                info->is_ogg = true;
                info->bits_per_sample = 16;
            }
        }
        fclose(fp);
        return ret;
    }
    if (is_wav) {
        const esp_err_t ret = probe_wav(fp, info);
        fclose(fp);
        return ret;
    }
    if (is_mp3 || (!is_flac && audio_file_is_supported_name(path))) {
        probe_mp3(fp, info);
        fclose(fp);
        return info->is_mp3 ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
    }
    if (!is_flac) {
        fclose(fp);
        return ESP_ERR_NOT_SUPPORTED;
    }

    /* FLAC STREAMINFO 前 42 字节 */
    uint8_t h[42];
    if (fseeko(fp, 0, SEEK_SET) != 0 || fread(h, 1, sizeof(h), fp) != sizeof(h) ||
        memcmp(h, "fLaC", 4) || (h[4] & 0x7F) != 0 || h[5] != 0 || h[6] != 0 || h[7] != 34) {
        fclose(fp);
        return ESP_ERR_INVALID_RESPONSE;
    }
    uint64_t packed = 0;
    for (unsigned i = 18; i < 26; ++i) {
        packed = (packed << 8) | h[i];
    }
    fclose(fp);
    info->sample_rate = static_cast<uint32_t>(packed >> 44);
    info->channels = static_cast<uint8_t>((packed >> 41) & 7U) + 1U;
    info->bits_per_sample = static_cast<uint8_t>((packed >> 36) & 31U) + 1U;
    const uint64_t total_samples = packed & UINT64_C(0xFFFFFFFFF);
    if (info->sample_rate == 0 || info->bits_per_sample < 4) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    info->duration_ms = total_samples * 1000ULL / info->sample_rate;
    info->is_flac = true;
    return ESP_OK;
}

esp_err_t audio_mp3_audio_range(FILE *fp, uint64_t file_size, uint64_t *start_out, uint64_t *end_out)
{
    if (fp == nullptr || start_out == nullptr || end_out == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t h[10];
    uint64_t offset = 0;
    if (fseeko(fp, 0, SEEK_SET) != 0 || fread(h, 1, 10, fp) != 10) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (!memcmp(h, "ID3", 3)) {
        if ((h[6] | h[7] | h[8] | h[9]) & 0x80) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        offset = 10 + ((static_cast<uint32_t>(h[6]) << 21) | (static_cast<uint32_t>(h[7]) << 14) |
                       (static_cast<uint32_t>(h[8]) << 7) | h[9]);
        if (h[3] == 4 && (h[5] & 0x10)) {
            offset += 10;
        }
    }
    uint64_t end = file_size;
    if (end >= 128 && fseeko(fp, static_cast<off_t>(end - 128), SEEK_SET) == 0 &&
        fread(h, 1, 3, fp) == 3 && !memcmp(h, "TAG", 3)) {
        end -= 128;
    }
    if (offset >= end) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (fseeko(fp, static_cast<off_t>(offset), SEEK_SET) != 0) {
        return ESP_FAIL;
    }
    *start_out = offset;
    *end_out = end;
    return ESP_OK;
}

esp_err_t audio_flac_frame_start(FILE *fp, uint64_t file_size, uint8_t hdr42[42], uint64_t *frames_offset_out)
{
    if (fp == nullptr || hdr42 == nullptr || frames_offset_out == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    if (fseeko(fp, 0, SEEK_SET) != 0 || fread(hdr42, 1, 42, fp) != 42 ||
        memcmp(hdr42, "fLaC", 4) || (hdr42[4] & 0x7F) != 0 ||
        hdr42[5] != 0 || hdr42[6] != 0 || hdr42[7] != 34) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    bool last = (hdr42[4] & 0x80) != 0;
    uint64_t offset = 42;
    for (unsigned block = 0; !last && block < 1024; ++block) {
        uint8_t h[4];
        if (offset + 4 > file_size || fread(h, 1, 4, fp) != 4) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        const uint32_t size = (static_cast<uint32_t>(h[1]) << 16) | (static_cast<uint32_t>(h[2]) << 8) | h[3];
        if ((h[0] & 0x7F) == 127 || offset + 4 + size > file_size) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        offset += 4 + size;
        last = (h[0] & 0x80) != 0;
        if (fseeko(fp, static_cast<off_t>(offset), SEEK_SET) != 0) {
            return ESP_FAIL;
        }
    }
    if (!last) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    hdr42[4] |= 0x80; /* 虚拟流：STREAMINFO 即最后一个 metadata block */
    *frames_offset_out = offset;
    return ESP_OK;
}
