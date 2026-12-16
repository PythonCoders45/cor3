#include <stdbool.h>
extern bool g_win_term_capture;
extern void win_term_capture_char(char c);
#include <stdbool.h>
extern bool dos_exec_extra(const char *line);
#include <stdbool.h>
extern bool shell_exec_extended(const char *line);
extern void dos_print_bios_post(void);
extern void cmd_run_os(void);
#include "shell.h"
#include "setup.h"
#include "ramfs.h"
#include "disk.h"
#include "usermode.h"
#include "sound.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define LINE_MAX 256

static double parse_simple_double(const char *s) {
    double sign = 1.0, val = 0.0, frac = 0.0, div = 1.0;
    if (*s == '-') { sign = -1.0; s++; }
    else if (*s == '+') { s++; }
    while (*s >= '0' && *s <= '9') val = val * 10.0 + (*s++ - '0');
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') { frac = frac * 10.0 + (*s++ - '0'); div *= 10.0; }
    }
    return sign * (val + frac / div);
}

static void read_line(char *buf, size_t max_len) {
    size_t pos = 0;
    while (1) {
        char c = kgetc();
        if (c == '\r' || c == '\n') {
            kputs("\n");
            buf[pos] = '\0';
            return;
        } else if ((c == '\b' || c == 127) && pos > 0) {
            pos--;
            kputs("\b \b");
        } else if (c >= 32 && c < 127 && pos + 1 < max_len) {
            buf[pos++] = c;
            kputc(c);
        }
    }
}

static void execute_command(char *line) {
    while (*line == ' ') line++;
    if (*line == '\0') return;
    if (strcmp(line, "run") != 0 && strcmp(line, "runos") != 0 && shell_exec_extended(line) || dos_exec_extra(line)) return;
    if (strcmp(line, "run") == 0 || strcmp(line, "runos") == 0) {
        cmd_run_os();
        kputs("[OS] Returned to boot terminal. Type 'run os' to launch GUI.\n");
        return;
    }


    char *arg1 = strchr(line, ' ');
    if (arg1) {
        *arg1++ = '\0';
        while (*arg1 == ' ') arg1++;
    }

    if (strcmp(line, "help") == 0) {
        kputs("Available Commands:\n");
        kputs("  ls / cat / write / rm   - Manage files in RamFS\n");
        kputs("  save / load             - Persist RamFS to/from disk.img\n");
        kputs("  runuser                 - Run unprivileged User-Mode (EL0/Ring3) app\n");
        kputs("  sound                   - Show audio status, volume, and mute state\n");
        kputs("  vol <0-100>             - Set master speaker volume\n");
        kputs("  mute / unmute           - Mute or unmute system audio\n");
        kputs("  beep <hz> <ms>          - Play sine wave tone (e.g. beep 440 300)\n");
        kputs("  play <file>             - Decode and play .wav, .ogg, .mp3, .mp2, .mp1\n");
        kputs("  chime / chord           - Play OS startup melody or C-Major chord\n");
        kputs("  chime / chord           - Play OS startup melody or C-Major chord\n");
        kputs("  ps / mem / uptime       - System monitor & hardware timer\n");
        kputs("  calc <op> <num>         - Math via musl (sqrt, sin, cos, log)\n");
        kputs("  clear / halt            - Clear screen / Halt CPU\n");
    } else if (strcmp(line, "ls") == 0) {
        ramfs_list();
    } else if (strcmp(line, "cat") == 0) {
        if (!arg1 || !*arg1) { kputs("Usage: cat <filename>\n"); return; }
        size_t sz = ramfs_size(arg1);
        char *buf = (char *)kmalloc(sz + 1);
        int n = ramfs_read(arg1, buf, sz);
        if (n < 0) kprintf("cat: %s: No such file\n", arg1);
        else { buf[n] = '\0'; kputs(buf); if (n > 0 && buf[n - 1] != '\n') kputs("\n"); }
        kfree(buf);
    } else if (strcmp(line, "write") == 0) {
        if (!arg1 || !*arg1) { kputs("Usage: write <filename> <text>\n"); return; }
        char *text = strchr(arg1, ' ');
        if (!text) { kputs("Usage: write <filename> <text>\n"); return; }
        *text++ = '\0';
        int written = ramfs_write(arg1, text, strlen(text));
        if (written < 0) kputs("write: failed\n");
        else kprintf("Wrote %d bytes to '%s'\n", written, arg1);
    } else if (strcmp(line, "rm") == 0) {
        if (!arg1 || !*arg1) { kputs("Usage: rm <filename>\n"); return; }
        if (ramfs_delete(arg1) < 0) kprintf("rm: %s: No such file\n", arg1);
        else kprintf("Deleted '%s'\n", arg1);
    } else if (strcmp(line, "save") == 0) {
        if (disk_save_ramfs() == 0) kputs("[DISK] Saved permanently to disk.img!\n");
        else kputs("[DISK] Error: No block device attached.\n");
    } else if (strcmp(line, "load") == 0) {
        int n = disk_load_ramfs();
        if (n >= 0) kprintf("[DISK] Loaded %d file(s) from disk.img!\n", n);
        else kputs("[DISK] No saved filesystem found.\n");
    } else if (strcmp(line, "runuser") == 0) {
        kputs("[KERNEL] Spawning unprivileged User-Mode task...\n");
        run_usermode_demo();
        sleep_ms(50);
    } else if (strcmp(line, "sound") == 0) {
        kprintf("[SOUND] Device: %s | Volume: %d%% | Muted: %s\n",
                sound_is_present() ? "Online (44.1kHz Stereo PCM)" : "Offline",
                sound_get_volume(),
                sound_is_muted() ? "YES" : "NO");
    } else if (strcmp(line, "vol") == 0) {
        if (!arg1 || !*arg1) { kprintf("Current Volume: %d%% (Usage: vol <0-100>)\n", sound_get_volume()); return; }
        int v = atoi(arg1);
        sound_set_volume(v);
        kprintf("[SOUND] Volume set to %d%%\n", sound_get_volume());
        sound_beep(NOTE_A4, 100);
    } else if (strcmp(line, "mute") == 0) {
        sound_set_mute(1);
        kputs("[SOUND] Audio muted.\n");
    } else if (strcmp(line, "unmute") == 0) {
        sound_set_mute(0);
        kputs("[SOUND] Audio unmuted.\n");
        sound_beep(NOTE_A4, 100);
    } else if (strcmp(line, "beep") == 0) {
        if (!arg1 || !*arg1) { sound_beep(440.0, 250); return; }
        char *ms_str = strchr(arg1, ' ');
        double hz = parse_simple_double(arg1);
        uint32_t ms = 250;
        if (ms_str) {
            *ms_str++ = '\0';
            while (*ms_str == ' ') ms_str++;
            ms = (uint32_t)atoi(ms_str);
        }
        kprintf("[SOUND] Playing %.1f Hz for %u ms...\n", hz, ms);
        sound_beep(hz, ms);
        } else if (strcmp(line, "chord") == 0) {
        kputs("[SOUND] Playing C-Major polyphonic chord (C5 + E5 + G5)...\n");
        sound_chord(NOTE_C5, NOTE_E5, NOTE_G5, 450);
    } else if (strcmp(line, "play") == 0) {
        if (!arg1 || !*arg1) { kputs("Usage: play <filename.wav|ogg|mp3|mp2|mp1>\n"); return; }
        sound_play_file(arg1);
    } else if (strcmp(line, "chime") == 0) {
        kputs("[SOUND] Playing boot chime...\n");
        sound_play_boot_chime();
    } else if (strcmp(line, "ps") == 0) {
        sched_ps();
    } else if (strcmp(line, "mem") == 0) {
        kprintf("Physical RAM -> Free: %zu MB | Used: %zu KB\n",
                pmm_get_free_bytes() / (1024 * 1024), pmm_get_used_bytes() / 1024);
    } else if (strcmp(line, "uptime") == 0) {
        uint64_t ms = uptime_ms();
        kprintf("System Uptime: %llu ms (%llu.%02llu sec)\n", ms, ms / 1000, (ms % 1000) / 10);
    } else if (strcmp(line, "calc") == 0) {
        if (!arg1 || !*arg1) { kputs("Usage: calc <sqrt|sin|cos|log> <number>\n"); return; }
        char *num_str = strchr(arg1, ' ');
        if (!num_str) { kputs("Usage: calc <sqrt|sin|cos|log> <number>\n"); return; }
        *num_str++ = '\0';
        while (*num_str == ' ') num_str++;
        double x = parse_simple_double(num_str);
        if (strcmp(arg1, "sqrt") == 0)      kprintf("sqrt(%.4f) = %.6f\n", x, sqrt(x));
        else if (strcmp(arg1, "sin") == 0)  kprintf("sin(%.4f)  = %.6f\n", x, sin(x));
        else if (strcmp(arg1, "cos") == 0)  kprintf("cos(%.4f)  = %.6f\n", x, cos(x));
        else if (strcmp(arg1, "log") == 0)  kprintf("log(%.4f)  = %.6f\n", x, log(x));
        else kprintf("Unknown math op '%s'\n", arg1);
    } else if (strcmp(line, "clear") == 0) {
        kputs("\033[2J\033[H");
        gfx_term_clear();
    } else if (strcmp(line, "halt") == 0) {
        kputs("Halting system. Goodbye!\n");
        khalt();
    } else {
        kprintf("Unknown command: '%s' (type 'help')\n", line);
    }
}

void shell_task(void) {
    char line[LINE_MAX];
    kputs("\nType 'help' for commands (try 'sound', 'vol 50', 'beep 440 300', 'chime').\n");
    while (1) {
        kputs("os> ");
        read_line(line, sizeof(line));
        execute_command(line);
    }
}
