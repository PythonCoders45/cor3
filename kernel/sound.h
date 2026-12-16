#ifndef KERNEL_SOUND_H
#define KERNEL_SOUND_H

#include <stdint.h>
#include <stddef.h>

/* Musical Note Frequencies (Hz) */
#define NOTE_C4  261.63
#define NOTE_D4  293.66
#define NOTE_E4  329.63
#define NOTE_F4  349.23
#define NOTE_G4  392.00
#define NOTE_A4  440.00
#define NOTE_B4  493.88
#define NOTE_C5  523.25
#define NOTE_E5  659.25
#define NOTE_G5  783.99

int         sound_init(void);
int         sound_is_present(void);
const char *sound_device_info(void);

/* Master Sound Controls */
void sound_set_volume(int percent); /* 0 to 100 */
int  sound_get_volume(void);
void sound_set_mute(int mute);
int  sound_is_muted(void);

/* Audio Synthesis & Playback */
void sound_beep(double freq_hz, uint32_t duration_ms);
void sound_chord(double f1, double f2, double f3, uint32_t duration_ms);
void sound_play_boot_chime(void);
void sound_play_pcm(const int16_t *pcm, uint32_t num_frames, uint32_t sample_rate, int channels);

#endif
