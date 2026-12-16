#include "sound_reader.h"
#include "sound.h"
#include "ramfs.h"
#include "mm.h"
#include "setup.h"
#include <string.h>
#include <math.h>

extern int ogg_decode_and_play(const uint8_t *data, size_t size);
extern int mpeg_decode_and_play(const uint8_t *data, size_t size);

audio_format_t sound_detect_format(const uint8_t *data, size_t size) {
    if (!data || size < 4) return AUDIO_FMT_UNKNOWN;
    if (size >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WAVE", 4) == 0) return AUDIO_FMT_WAV;
    if (memcmp(data, "OggS", 4) == 0) return AUDIO_FMT_OGG;
    if (memcmp(data, "ID3", 3) == 0 || (data[0] == 0xFF && (data[1] & 0xE0) == 0xE0)) return AUDIO_FMT_MPEG;
    return AUDIO_FMT_UNKNOWN;
}

static int decode_and_play_wav(const uint8_t *data, size_t size) {
    if (size < 44) return -1;

    uint16_t audio_fmt   = *(const uint16_t *)(data + 20);
    uint16_t channels    = *(const uint16_t *)(data + 22);
    uint32_t sample_rate = *(const uint32_t *)(data + 24);
    uint16_t bits_per_sm = *(const uint16_t *)(data + 34);

    if (audio_fmt != 1 || channels == 0 || sample_rate == 0) {
        kputs("[AUDIO] Unsupported WAV encoding (only uncompressed PCM supported).\n");
        return -1;
    }

    size_t pos = 12;
    const uint8_t *pcm_data = NULL;
    uint32_t pcm_bytes = 0;

    while (pos + 8 <= size) {
        const uint8_t *chunk_id = data + pos;
        uint32_t chunk_sz = *(const uint32_t *)(data + pos + 4);
        if (memcmp(chunk_id, "data", 4) == 0) {
            pcm_data  = data + pos + 8;
            pcm_bytes = chunk_sz;
            if (pos + 8 + pcm_bytes > size) pcm_bytes = (uint32_t)(size - (pos + 8));
            break;
        }
        pos += 8 + chunk_sz + (chunk_sz & 1);
    }

    if (!pcm_data || pcm_bytes == 0) return -1;

    if (bits_per_sm == 16) {
        uint32_t num_frames = pcm_bytes / (channels * 2);
        kprintf("[AUDIO] Playing WAV: %u Hz, %u-ch, 16-bit (%u frames)\n",
                sample_rate, channels, num_frames);
        sound_play_pcm((const int16_t *)pcm_data, num_frames, sample_rate, channels);
        return 0;
    } else if (bits_per_sm == 8) {
        uint32_t total_samples = pcm_bytes;
        uint32_t num_frames = total_samples / channels;
        int16_t *pcm16 = (int16_t *)kmalloc(total_samples * sizeof(int16_t));
        if (!pcm16) return -1;
        for (uint32_t i = 0; i < total_samples; i++) {
            *(pcm16 + i) = (int16_t)(((int)pcm_data[i] - 128) << 8);
        }
        kprintf("[AUDIO] Playing WAV: %u Hz, %u-ch, 8-bit (%u frames)\n",
                sample_rate, channels, num_frames);
        sound_play_pcm(pcm16, num_frames, sample_rate, channels);
        kfree(pcm16);
        return 0;
    }

    return -1;
}

int sound_play_buffer(const uint8_t *data, size_t size) {
    audio_format_t fmt = sound_detect_format(data, size);
    switch (fmt) {
        case AUDIO_FMT_WAV:  return decode_and_play_wav(data, size);
        case AUDIO_FMT_OGG:  return ogg_decode_and_play(data, size);
        case AUDIO_FMT_MPEG: return mpeg_decode_and_play(data, size);
        default:
            kputs("[AUDIO] Unknown audio format (supported: .wav, .ogg, .mp3, .mp2, .mp1).\n");
            return -1;
    }
}

int sound_play_file(const char *filename) {
    size_t sz = ramfs_size(filename);
    if (sz == 0) {
        kprintf("[AUDIO] File not found or empty: %s\n", filename);
        return -1;
    }
    uint8_t *buf = (uint8_t *)kmalloc(sz);
    if (!buf) return -1;

    if (ramfs_read(filename, buf, sz) < 0) {
        kfree(buf);
        return -1;
    }

    int res = sound_play_buffer(buf, sz);
    kfree(buf);
    return res;
}

int sound_create_demo_wav(const char *filename) {
    const uint32_t rate = 44100;
    const uint32_t frames = rate / 2;
    const uint32_t data_bytes = frames * 4;
    const uint32_t total_bytes = 44 + data_bytes;

    uint8_t *wav = (uint8_t *)kmalloc(total_bytes);
    if (!wav) return -1;

    memcpy(wav + 0,  "RIFF", 4);
    *(uint32_t *)(wav + 4)  = total_bytes - 8;
    memcpy(wav + 8,  "WAVE", 4);
    memcpy(wav + 12, "fmt ", 4);
    *(uint32_t *)(wav + 16) = 16;
    *(uint16_t *)(wav + 20) = 1;
    *(uint16_t *)(wav + 22) = 2;
    *(uint32_t *)(wav + 24) = rate;
    *(uint32_t *)(wav + 28) = rate * 4;
    *(uint16_t *)(wav + 32) = 4;
    *(uint16_t *)(wav + 34) = 16;
    memcpy(wav + 36, "data", 4);
    *(uint32_t *)(wav + 40) = data_bytes;

    int16_t *pcm = (int16_t *)(wav + 44);
    const double two_pi = 6.28318530717958647692;
    for (uint32_t i = 0; i < frames; i++) {
        double t = (double)i / (double)rate;
        double freq = (i < frames / 2) ? NOTE_E4 : NOTE_B4;
        int16_t s = (int16_t)(16000.0 * sin(two_pi * freq * t));
        *(pcm + i * 2)     = s;
        *(pcm + i * 2 + 1) = s;
    }

    int res = ramfs_write(filename, wav, total_bytes);
    kfree(wav);
    return (res >= 0) ? 0 : -1;
}
