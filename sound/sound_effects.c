#include <stdint.h>
#include <math.h>

// ============================================================================
// 1. HOOK UP TO YOUR EXISTING KERNEL AUDIO DRIVER
// ============================================================================
// Implement or map ONE of these to your existing audio output:
// Option A: If you have a PCM DMA buffer (AC97 / SB16 / HDA) at 22050 Hz 16-bit mono:
#include "sound.h"
static inline void audio_play_pcm_s16(const int16_t *samples, uint32_t sample_count, uint32_t sample_rate) {
    sound_play_pcm(samples, sample_count, sample_rate, 1);
}
static inline void kernel_beep(uint32_t freq_hz, uint32_t duration_ms) {
    sound_beep((double)freq_hz, duration_ms);
}
static inline void timer_sleep_ms(uint32_t ms) {
    for (volatile uint32_t i = 0; i < ms * 25000; i++) __asm__ volatile("nop");
}


// Set to 1 to use rich multi-voice PCM synthesis, or 0 to use PC-speaker/beep mode
#define USE_PCM_SYNTH 1
#define SYNTH_RATE    22050

// ============================================================================
// 2. SOUND EFFECT IDS (All 14 Classic RetroOS  System Sounds)
// ============================================================================
typedef enum {
    SFX_STARTUP = 0,     // Rich ambient Win startup chord progression
    SFX_SHUTDOWN,        // Descending 4-note RetroOS shutdown melody
    SFX_ERROR,           // Low dissonant "Chord" / Critical Stop thud
    SFX_WARNING,         // Classic "Exclamation" double-bell ping
    SFX_INFO,            // Soft "Asterisk" / Balloon notification pop
    SFX_QUESTION,        // Rising two-tone inquiry chime
    SFX_CLICK,           // Crisp UI button / Start menu click
    SFX_WINDOW_OPEN,     // Quick rising pitch sweep
    SFX_WINDOW_CLOSE,    // Quick falling pitch sweep
    SFX_RECYCLE_EMPTY,   // Paper crumple / retro noise burst
    SFX_WIZARD_DONE,     // Bright celebratory fanfare after Setup Wizard
    SFX_USB_CONNECT,     // Rising two-note hardware chime (ba-ding!)
    SFX_USB_DISCONNECT,  // Falling two-note hardware chime (ding-dong!)
    SFX_DIALUP_MODEM     // Classic 90s dial-up handshake screech & tones
} os_sfx_id_t;

// ============================================================================
// 3. NOTE & ENVELOPE SYNTHESIZER ENGINE (~1.5 KB of code, 0 bytes of WAV ROM!)
// ============================================================================
typedef struct {
    float freq1;         // Primary voice frequency (Hz)
    float freq2;         // Harmony voice 2 (0 = off)
    float freq3;         // Harmony voice 3 (0 = off)
    uint16_t duration_ms;
    uint8_t wave_type;   // 0=Sine (smooth), 1=Triangle (bell), 2=Square (retro), 3=Noise
} synth_step_t;

// Small reusable scratch buffer in BSS
static int16_t synth_buf[SYNTH_RATE * 2]; // Up to 2 seconds per step

static void synth_render_step(const synth_step_t *step) {
#if !USE_PCM_SYNTH
    if (step->freq1 > 0) kernel_beep((uint32_t)step->freq1, step->duration_ms);
    else timer_sleep_ms(step->duration_ms);
    return;
#else
    uint32_t count = (SYNTH_RATE * step->duration_ms) / 1000;
    if (count > SYNTH_RATE * 2) count = SYNTH_RATE * 2;
    if (count == 0) return;

    uint32_t lfsr = 0xACE1u; // Fast deterministic noise generator
    float two_pi = 6.2831853f;

    for (uint32_t i = 0; i < count; i++) {
        float t = (float)i / (float)SYNTH_RATE;
        float progress = (float)i / (float)count;

        // Smooth attack (first 5%) and exponential decay tail
        float env = 1.0f;
        if (progress < 0.05f) {
            env = progress / 0.05f;
        } else {
            env = (1.0f - progress) * (1.0f - progress * 0.4f);
        }

        float sample = 0.0f;
        float freqs[3] = { step->freq1, step->freq2, step->freq3 };
        int active_voices = 0;

        for (int v = 0; v < 3; v++) {
            float f = freqs[v];
            if (f <= 1.0f) continue;
            active_voices++;

            if (step->wave_type == 0) {
                // Warm Sine + subtle octave shimmer
                sample += sinf(two_pi * f * t) * 0.75f + sinf(two_pi * (f * 2.0f) * t) * 0.15f;
            } else if (step->wave_type == 1) {
                // Glassy Bell / FM Electric Piano
                float mod = sinf(two_pi * (f * 2.0f) * t) * (1.0f - progress) * 1.2f;
                sample += sinf(two_pi * f * t + mod);
            } else if (step->wave_type == 2) {
                // Crisp Retro Square Wave
                float s = sinf(two_pi * f * t);
                sample += (s >= 0.0f) ? 0.6f : -0.6f;
            } else {
                // Crisp Paper / Static Noise
                lfsr = (lfsr >> 1) ^ (-(lfsr & 1u) & 0xB400u);
                sample += ((float)(lfsr & 0xFF) / 128.0f) - 1.0f;
            }
        }

        if (active_voices > 1) sample /= (float)active_voices;
        int32_t out = (int32_t)(sample * env * 24000.0f);
        if (out > 32767) out = 32767;
        if (out < -32768) out = -32768;
        synth_buf[i] = (int16_t)out;
    }

    audio_play_pcm_s16(synth_buf, count, SYNTH_RATE);
#endif
}

// ============================================================================
// 4. SOUND EFFECT SCORE TABLES (Authentic Win95 / XP Harmonies)
// ============================================================================

// 1. RetroOS -Inspired Lush Startup Chime (Eb Major 9 -> Ab Major -> Eb)
static const synth_step_t SEQ_STARTUP[] = {
    { 311.13f, 466.16f, 622.25f, 260, 0 }, // Eb4 + Bb4 + Eb5
    { 349.23f, 523.25f, 783.99f, 260, 0 }, // F4  + C5  + G5
    { 415.30f, 622.25f, 932.33f, 340, 1 }, // Ab4 + Eb5 + Bb5 (shimmer bell)
    { 311.13f, 622.25f, 932.33f, 750, 0 }, // Eb4 + Eb5 + Bb5 (warm sustain)
    { 0, 0, 0, 0, 0 }
};

// 2. Classic RetroOS Shutdown Melody (4 descending bell notes)
static const synth_step_t SEQ_SHUTDOWN[] = {
    { 830.61f, 415.30f, 0.0f,    220, 1 }, // Ab5
    { 622.25f, 311.13f, 0.0f,    220, 1 }, // Eb5
    { 415.30f, 207.65f, 0.0f,    240, 1 }, // Ab4
    { 466.16f, 233.08f, 311.13f, 600, 0 }, // Bb4 -> Eb chord
    { 0, 0, 0, 0, 0 }
};

// 3. Critical Stop / Error Chord ("RetroOS Chord")
static const synth_step_t SEQ_ERROR[] = {
    { 146.83f, 185.00f, 220.00f, 320, 2 }, // Low D-major/diminished punchy chord
    { 0, 0, 0, 0, 0 }
};

// 4. Warning / Exclamation Ping
static const synth_step_t SEQ_WARNING[] = {
    { 587.33f, 880.00f, 0.0f,    90,  1 }, // D5 + A5
    { 440.00f, 659.25f, 0.0f,    260, 1 }, // A4 + E5
    { 0, 0, 0, 0, 0 }
};

// 5. Info / Balloon Notification Pop
static const synth_step_t SEQ_INFO[] = {
    { 523.25f, 1046.50f, 0.0f,   70,  0 }, // C5 pop
    { 783.99f, 1567.98f, 0.0f,   140, 1 }, // G5 sparkle
    { 0, 0, 0, 0, 0 }
};

// 6. Question Dialog Chime
static const synth_step_t SEQ_QUESTION[] = {
    { 440.00f, 0.0f,    0.0f,    110, 1 }, // A4
    { 554.37f, 880.00f, 0.0f,    200, 1 }, // C#5 + A5
    { 0, 0, 0, 0, 0 }
};

// 7. Crisp UI / Start Menu Click
static const synth_step_t SEQ_CLICK[] = {
    { 1200.0f, 2400.0f, 0.0f,    18,  2 }, // Ultra-short tactile tick
    { 0, 0, 0, 0, 0 }
};

// 8. Window Maximize / Open Swoosh
static const synth_step_t SEQ_WIN_OPEN[] = {
    { 330.0f,  0.0f,    0.0f,    35,  0 },
    { 495.0f,  0.0f,    0.0f,    35,  0 },
    { 660.0f,  990.0f,  0.0f,    60,  0 },
    { 0, 0, 0, 0, 0 }
};

// 9. Window Minimize / Close Swoosh
static const synth_step_t SEQ_WIN_CLOSE[] = {
    { 660.0f,  990.0f,  0.0f,    35,  0 },
    { 495.0f,  0.0f,    0.0f,    35,  0 },
    { 330.0f,  0.0f,    0.0f,    60,  0 },
    { 0, 0, 0, 0, 0 }
};

// 10. Empty Recycle Bin (Paper Crumple Noise + Pop)
static const synth_step_t SEQ_RECYCLE[] = {
    { 800.0f,  0.0f,    0.0f,    70,  3 }, // Noise burst 1
    { 0.0f,    0.0f,    0.0f,    30,  0 }, // Tiny pause
    { 600.0f,  0.0f,    0.0f,    110, 3 }, // Noise burst 2
    { 523.25f, 783.99f, 0.0f,    90,  1 }, // Clean finish ding
    { 0, 0, 0, 0, 0 }
};

// 11. Setup Wizard Complete Fanfare
static const synth_step_t SEQ_WIZARD_DONE[] = {
    { 523.25f, 659.25f, 0.0f,    130, 1 }, // C5 + E5
    { 659.25f, 783.99f, 0.0f,    130, 1 }, // E5 + G5
    { 783.99f, 1046.50f,0.0f,    150, 1 }, // G5 + C6
    { 1046.50f,1318.51f,1567.98f,480, 0 }, // C6 Major Triumph Chord!
    { 0, 0, 0, 0, 0 }
};

// 12. Hardware Connected (XP "Ba-Ding!")
static const synth_step_t SEQ_HW_IN[] = {
    { 587.33f, 0.0f,    0.0f,    90,  1 }, // D5
    { 880.00f, 1318.51f,0.0f,    220, 1 }, // A5 + E6
    { 0, 0, 0, 0, 0 }
};

// 13. Hardware Disconnected (XP "Ding-Dong!")
static const synth_step_t SEQ_HW_OUT[] = {
    { 880.00f, 0.0f,    0.0f,    90,  1 }, // A5
    { 587.33f, 440.00f, 0.0f,    220, 1 }, // D5 + A4
    { 0, 0, 0, 0, 0 }
};

// 14. 90s Dial-Up Modem Handshake
static const synth_step_t SEQ_DIALUP[] = {
    { 350.0f,  440.0f,  0.0f,    250, 0 }, // Dial tone
    { 1209.0f, 697.0f,  0.0f,    70,  0 }, // DTMF '1'
    { 1336.0f, 770.0f,  0.0f,    70,  0 }, // DTMF '5'
    { 1477.0f, 852.0f,  0.0f,    70,  0 }, // DTMF '9'
    { 2100.0f, 0.0f,    0.0f,    220, 0 }, // Answer tone
    { 1200.0f, 2400.0f, 0.0f,    180, 2 }, // Carrier handshake
    { 1500.0f, 0.0f,    0.0f,    300, 3 }, // V.90 static hiss!
    { 0, 0, 0, 0, 0 }
};

// ============================================================================
// 5. PUBLIC API: CALL `os_play_sfx(SFX_...)` ANYWHERE IN YOUR OS!
// ============================================================================
static int sfx_muted = 0;

void os_sfx_set_muted(int muted) {
    sfx_muted = muted;
}

void os_play_sfx(os_sfx_id_t id) {
    if (sfx_muted) return;

    const synth_step_t *seq = 0;
    switch (id) {
        case SFX_STARTUP:        seq = SEQ_STARTUP;     break;
        case SFX_SHUTDOWN:       seq = SEQ_SHUTDOWN;    break;
        case SFX_ERROR:          seq = SEQ_ERROR;       break;
        case SFX_WARNING:        seq = SEQ_WARNING;     break;
        case SFX_INFO:           seq = SEQ_INFO;        break;
        case SFX_QUESTION:       seq = SEQ_QUESTION;    break;
        case SFX_CLICK:          seq = SEQ_CLICK;       break;
        case SFX_WINDOW_OPEN:    seq = SEQ_WIN_OPEN;    break;
        case SFX_WINDOW_CLOSE:   seq = SEQ_WIN_CLOSE;   break;
        case SFX_RECYCLE_EMPTY:  seq = SEQ_RECYCLE;     break;
        case SFX_WIZARD_DONE:    seq = SEQ_WIZARD_DONE; break;
        case SFX_USB_CONNECT:    seq = SEQ_HW_IN;       break;
        case SFX_USB_DISCONNECT: seq = SEQ_HW_OUT;      break;
        case SFX_DIALUP_MODEM:   seq = SEQ_DIALUP;      break;
        default: return;
    }
    for (int i = 0; seq[i].duration_ms > 0; i++) {
        synth_render_step(&seq[i]);
    }
}
