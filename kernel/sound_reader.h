#ifndef KERNEL_SOUND_READER_H
#define KERNEL_SOUND_READER_H

#include <stdint.h>
#include <stddef.h>

typedef enum {
    AUDIO_FMT_UNKNOWN = 0,
    AUDIO_FMT_WAV,
    AUDIO_FMT_OGG,
    AUDIO_FMT_MPEG /* MP1, MP2, MP3 */
} audio_format_t;

/* Detect audio format from file header magic bytes */
audio_format_t sound_detect_format(const uint8_t *data, size_t size);

/* Decode & play an audio buffer (WAV, OGG, MP1, MP2, or MP3) */
int sound_play_buffer(const uint8_t *data, size_t size);

/* Load an audio file from RamFS by filename and play it */
int sound_play_file(const char *filename);

/* Generate a valid 16-bit PCM RIFF/WAV file in RamFS for testing */
int sound_create_demo_wav(const char *filename);

#endif
