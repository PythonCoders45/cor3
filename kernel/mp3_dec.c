#include "sound.h"
#include "setup.h"
#include <string.h>

#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include <minimp3.h>

int mpeg_decode_and_play(const uint8_t *data, size_t size) {
    mp3dec_t mp3d;
    mp3dec_init(&mp3d);

    size_t offset = 0;
    if (size >= 10 && memcmp(data, "ID3", 3) == 0) {
        uint32_t tag_sz = ((data[6] & 0x7F) << 21) | ((data[7] & 0x7F) << 14) |
                          ((data[8] & 0x7F) << 7)  |  (data[9] & 0x7F);
        offset = 10 + tag_sz;
        if (offset >= size) return -1;
    }

    int16_t frame_pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_frame_info_t info;
    int decoded_any = 0;

    while (offset < size) {
        int samples = mp3dec_decode_frame(&mp3d, data + offset, (int)(size - offset), frame_pcm, &info);
        if (info.frame_bytes <= 0) break;
        offset += (size_t)info.frame_bytes;

        if (samples > 0) {
            if (!decoded_any) {
                kprintf("[AUDIO] Playing MPEG Layer-%d (MP%d): %d Hz, %d-ch, %d kbps\n",
                        info.layer, info.layer, info.hz, info.channels, info.bitrate_kbps);
                decoded_any = 1;
            }
            sound_play_pcm(frame_pcm, (uint32_t)samples, (uint32_t)info.hz, info.channels);
        }
    }

    return decoded_any ? 0 : -1;
}
