#include "gfx.h"
#include "ramfs.h"
#include "sound.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern bool shell_exec_extended(const char *line);
extern bool dos_exec_extra(const char *line);

#define FONT_NORMAL 0
#define FONT_BOLD   1

#define T_ROWS 26
#define T_COLS 74

static char g_tlines[T_ROWS][T_COLS + 1];
static char g_tinput[44] = "";
static int  g_tlen = 0;
static bool g_tinit = false;
static bool g_term_want_close = false;
static char g_line_accum[T_COLS + 1];
static int  g_accum_pos = 0;

static void term_push(const char *s) {
    for (int r = 0; r < T_ROWS - 1; r++) {
        memcpy(g_tlines[r], g_tlines[r + 1], T_COLS + 1);
    }
    strncpy(g_tlines[T_ROWS - 1], s, T_COLS);
    g_tlines[T_ROWS - 1][T_COLS] = 0;
}

static void term_clear_buf(void) {
    memset(g_tlines, 0, sizeof(g_tlines));
    g_accum_pos = 0;
    g_line_accum[0] = 0;
}

// Hook called by kputc/kputs when windowed terminal is executing a command
bool g_win_term_capture = false;

void win_term_capture_char(char c) {
    if (c == '\r') return;
    if (c == '\n' || g_accum_pos >= T_COLS) {
        g_line_accum[g_accum_pos] = 0;
        term_push(g_line_accum);
        g_accum_pos = 0;
        g_line_accum[0] = 0;
        if (c == '\n') return;
    }
    g_line_accum[g_accum_pos++] = c;
    g_line_accum[g_accum_pos] = 0;
}

static void term_exec_line(const char *cmd) {
    char prompt_echo[48] = "os> ";
    strncat(prompt_echo, cmd, 39);
    term_push(prompt_echo);

    while (*cmd == ' ') cmd++;
    if (!cmd[0]) return;

    if (strcmp(cmd, "cls") == 0 || strcmp(cmd, "clear") == 0) {
        term_clear_buf();
        return;
    }
    if (strcmp(cmd, "exit") == 0) {
        g_term_want_close = true;
        return;
    }
    if (strcmp(cmd, "beep") == 0) {
        sound_beep(NOTE_A4, 150);
        term_push("[AUDIO] Beep 440Hz");
        return;
    }
    if (strcmp(cmd, "piano") == 0 || strcmp(cmd, "pause") == 0 || strcmp(cmd, "choice") == 0) {
        term_push("Interactive key modes: use boot shell.");
        return;
    }

    // Execute ALL 70+ real boot terminal commands (asm, crun, encrypt, decrypt, hash, dir, tree, calc, ping, etc.)
    g_accum_pos = 0;
    g_line_accum[0] = 0;
    g_win_term_capture = true;
    bool ok = shell_exec_extended(cmd) || dos_exec_extra(cmd);
    g_win_term_capture = false;

    if (g_accum_pos > 0) {
        g_line_accum[g_accum_pos] = 0;
        term_push(g_line_accum);
        g_accum_pos = 0;
    }
    if (!ok) {
        term_push("Bad command or file name. Type 'help'");
    }
}

void app_terminal_key(char ch) {
    if (ch == '\r' || ch == '\n') {
        os_play_sfx(6);
        g_tinput[g_tlen] = 0;
        term_exec_line(g_tinput);
        g_tlen = 0;
        g_tinput[0] = 0;
    } else if ((ch == 8 || ch == 127) && g_tlen > 0) {
        g_tinput[--g_tlen] = 0;
    } else if (ch >= 32 && ch < 127 && g_tlen < 38) {
        g_tinput[g_tlen++] = ch;
        g_tinput[g_tlen] = 0;
    }
}

void app_terminal_draw(int cx, int cy, int cw, int ch, bool *out_close) {
    if (!g_tinit) {
        g_tinit = true;
        term_clear_buf();
        term_push("RetroDOS 8.0 Full Shell [70+ Commands]");
        term_push("Try: help, demo, crun, asm, encrypt, dir");
    }
    if (g_term_want_close) {
        g_term_want_close = false;
        if (out_close) *out_close = true;
        return;
    }

    auth_bevel_sunken(cx + 4, cy + 4, cw - 8, ch - 8, 0xFF000000);
    int vis_rows = (ch - 26) / 15;
    if (vis_rows > T_ROWS) vis_rows = T_ROWS;
    if (vis_rows < 4) vis_rows = 4;
    int start_r = T_ROWS - vis_rows;

    for (int i = 0; i < vis_rows; i++) {
        int r = start_r + i;
        if (g_tlines[r][0]) {
            os_draw_string_styled(cx + 10, cy + 10 + i * 15, g_tlines[r], 0xFFCCCCCC, 1, FONT_NORMAL);
        }
    }

    int py = cy + 10 + vis_rows * 15;
    os_draw_string_styled(cx + 10, py, "os>", 0xFFFFFFFF, 1, FONT_BOLD);
    os_draw_string_styled(cx + 42, py, g_tinput, 0xFFFFFFFF, 1, FONT_NORMAL);
    os_draw_string_styled(cx + 42 + g_tlen * 8, py, "_", 0xFFFFFFFF, 1, FONT_BOLD);
}
