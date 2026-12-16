#include "sound.h"
#include <stdbool.h>

extern void os_sfx_set_muted(int muted);
extern void os_play_sfx(int id);

static bool g_audio_muted = false;
static int  g_audio_vol   = 80; // 0 to 100

bool audio_is_muted(void) { return g_audio_muted; }
int  audio_get_volume(void) { return g_audio_vol; }

void audio_toggle_mute(void) {
    g_audio_muted = !g_audio_muted;
    os_sfx_set_muted(g_audio_muted ? 1 : 0);
    sound_set_mute(g_audio_muted ? 1 : 0);
    if (!g_audio_muted) os_play_sfx(6);
}

void audio_change_volume(int delta) {
    g_audio_vol += delta;
    if (g_audio_vol < 0) g_audio_vol = 0;
    if (g_audio_vol > 100) g_audio_vol = 100;
    if (g_audio_vol == 0) {
        g_audio_muted = true;
        os_sfx_set_muted(1);
        sound_set_mute(1);
    } else {
        g_audio_muted = false;
        os_sfx_set_muted(0);
        sound_set_mute(0);
        os_play_sfx(6);
    }
}
