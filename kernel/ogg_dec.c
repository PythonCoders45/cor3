#include "sound.h"
#include "setup.h"
#include <stdlib.h>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include <stb_vorbis.c>

int ogg_decode_and_play(const uint8_t *data, size_t size) {
    int channels = 0;
    int sample_rate = 0;
    short *output = NULL;

    int num_frames = stb_vorbis_decode_memory(data, (int)size, &channels, &sample_rate, &output);
    if (num_frames <= 0 || !output) {
        kputs("[AUDIO] Failed to decode OGG Vorbis stream.\n");
        return -1;
    }

    kprintf("[AUDIO] Playing OGG Vorbis: %d Hz, %d-ch (%d frames)\n",
            sample_rate, channels, num_frames);
    sound_play_pcm(output, (uint32_t)num_frames, (uint32_t)sample_rate, channels);
    free(output);
    return 0;
}
