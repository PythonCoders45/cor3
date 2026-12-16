#include "printer.h"
#include "gfx.h"
#include "ramfs.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern bool os_run_save_as_dialog(const char *def, const void *data, size_t len, char *out);
extern bool os_save_paint_as_png(const uint8_t grid[18][34], const uint32_t pal[16]);
extern void auth_bevel_raised(int x, int y, int w, int h);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);

extern const uint32_t OS_PALETTE[16];
extern const uint8_t icon_drive[256], icon_floppy[256], icon_cdrom[256];
extern const uint8_t icon_cpu[256], icon_ram[256], icon_audio[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1

static bool app_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

// ============================================================================
// 1. CALCULATOR (Clickable Buttons + Live Keyboard Typing + Operator Display)
static int  g_calc_val = 0, g_calc_acc = 0;
static char g_calc_op = 0;
static bool g_calc_fresh = true;

static void int_to_str(int v, char *out) {
    if (v == 0) { out[0] = '0'; out[1] = 0; return; }
    int pos = 0;
    if (v < 0) { out[pos++] = '-'; v = -v; }
    char tmp[16]; int t = 0;
    while (v > 0) { tmp[t++] = '0' + (v % 10); v /= 10; }
    while (t > 0) out[pos++] = tmp[--t];
    out[pos] = 0;
}

void app_calc_key(char k) {
    if (k == '\r' || k == '\n') k = '=';
    if (k == 'c' || k == 27) k = 'C';
    if (k == 8 || k == 127) { g_calc_val /= 10; return; }

    if (k >= '0' && k <= '9') {
        os_play_sfx(6);
        if (g_calc_fresh) {
            g_calc_val = (k - '0');
            g_calc_fresh = false;
        } else {
            if (g_calc_val < 10000000) g_calc_val = g_calc_val * 10 + (k - '0');
        }
    } else if (k == 'C') {
        os_play_sfx(6);
        g_calc_val = 0; g_calc_acc = 0; g_calc_op = 0; g_calc_fresh = true;
    } else if (k == '=') {
        os_play_sfx(6);
        if (g_calc_op == '+') g_calc_val = g_calc_acc + g_calc_val;
        else if (g_calc_op == '-') g_calc_val = g_calc_acc - g_calc_val;
        else if (g_calc_op == '*') g_calc_val = g_calc_acc * g_calc_val;
        else if (g_calc_op == '/' && g_calc_val != 0) g_calc_val = g_calc_acc / g_calc_val;
        g_calc_op = 0;
        g_calc_fresh = true;
    } else if (k == '+' || k == '-' || k == '*' || k == '/') {
        os_play_sfx(6);
        if (g_calc_op && !g_calc_fresh) {
            if (g_calc_op == '+') g_calc_val = g_calc_acc + g_calc_val;
            else if (g_calc_op == '-') g_calc_val = g_calc_acc - g_calc_val;
            else if (g_calc_op == '*') g_calc_val = g_calc_acc * g_calc_val;
            else if (g_calc_op == '/' && g_calc_val != 0) g_calc_val = g_calc_acc / g_calc_val;
        }
        g_calc_acc = g_calc_val;
        g_calc_op = k;
        g_calc_fresh = true;
    }
}

void app_calc_draw(int cx, int cy, int cw, int mx, int my, bool clicked) {
    char disp[28];
    int_to_str(g_calc_val, disp);
    auth_bevel_sunken(cx + 8, cy + 6, cw - 16, 26, 0xFFFFFFFF);
    os_draw_string_styled(cx + 14, cy + 15, disp, 0xFF000000, 1, FONT_BOLD);
    if (g_calc_op) {
        char op_s[2] = { g_calc_op, 0 };
        os_draw_string_styled(cx + cw - 24, cy + 15, op_s, 0xFF000080, 1, FONT_BOLD);
    }

    const char *lbls[16] = {
        "7","8","9","/",
        "4","5","6","*",
        "1","2","3","-",
        "C","0","=","+"
    };
    const char keys[16] = {
        '7','8','9','/',
        '4','5','6','*',
        '1','2','3','-',
        'C','0','=','+'
    };

    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            int idx = r * 4 + c;
            int bx = cx + 10 + c * 48;
            int by = cy + 38 + r * 38;
            bool hov = app_in(mx, my, bx, by, 42, 32);
            auth_button(bx, by, 42, 32, lbls[idx], hov);
            if (clicked && hov) app_calc_key(keys[idx]);
        }
    }
}

// 2. PAINT PIXEL ART CANVAS
// ============================================================================
#define PW 34
#define PH 18
static uint8_t g_paint_grid[PH][PW];
static uint8_t g_paint_col = 5;

void app_paint_draw(int cx, int cy, int mx, int my, bool down, bool clicked) {
    for (int i = 1; i < 16; i++) {
        int sx = cx + 8 + (i - 1) * 18;
        gfx_fill_rect(sx, cy + 6, 16, 18, OS_PALETTE[i]);
        if (i == g_paint_col) gfx_fill_rect(sx + 5, cy + 12, 6, 6, 0xFFFFFFFF);
        if (clicked && app_in(mx, my, sx, cy + 6, 16, 18)) {
            g_paint_col = (uint8_t)i;
            os_play_sfx(6);
        }
    }

    bool h_sav = app_in(mx, my, cx + 278, cy + 5, 32, 20); bool h_clr = app_in(mx, my, cx + 312, cy + 5, 32, 20);
    auth_button(cx + 278, cy + 5, 32, 20, "Sav", h_sav); auth_button(cx + 312, cy + 5, 32, 20, "Clr", h_clr);
    if (clicked && h_sav) os_save_paint_as_png(g_paint_grid, OS_PALETTE);
    if (clicked && h_clr) {
        memset(g_paint_grid, 0, sizeof(g_paint_grid));
        os_play_sfx(9);
    }

    auth_bevel_sunken(cx + 8, cy + 30, PW * 9 + 4, PH * 9 + 4, 0xFFFFFFFF);
    for (int r = 0; r < PH; r++) {
        for (int c = 0; c < PW; c++) {
            uint8_t idx = g_paint_grid[r][c];
            gfx_fill_rect(cx + 10 + c * 9, cy + 32 + r * 9, 9, 9,
                          idx ? OS_PALETTE[idx] : 0xFFFFFFFF);
        }
    }

    if (down && app_in(mx, my, cx + 10, cy + 32, PW * 9, PH * 9)) {
        int col = (mx - (cx + 10)) / 9;
        int row = (my - (cy + 32)) / 9;
        g_paint_grid[row][col] = g_paint_col;
    }
}

// ============================================================================
// 3. NOTEPAD (Real Typing Editor for notes.txt + os_info.txt + system.txt)
// ============================================================================
static int  g_note_tab = 0; // 0 = notes.txt (Editable!), 1 = os_info.txt, 2 = system.txt
static char g_note_buf[512] = "Type anything here!\nPress Save to write notes.txt";
static bool g_note_loaded = false;
static char g_note_status[36] = "Ready - Type on keyboard!";

void app_notepad_key(char ch) {
    if (g_note_tab != 0) {
        g_note_tab = 0; // Automatically switch to editable notes.txt when typing!
    }
    int len = (int)strlen(g_note_buf);
    if (ch == '\r') ch = '\n';
    if ((ch == 8 || ch == 127) && len > 0) {
        g_note_buf[len - 1] = 0;
        strcpy(g_note_status, "Unsaved changes...");
    } else if ((ch == '\n' || (ch >= 32 && ch < 127)) && len < 500) {
        g_note_buf[len] = ch;
        g_note_buf[len + 1] = 0;
        strcpy(g_note_status, "Unsaved changes...");
    }
}

void app_notepad_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked) {
    if (!g_note_loaded) {
        g_note_loaded = true;
        char saved[512];
        int sn = ramfs_read("notes.txt", saved, sizeof(saved) - 1);
        if (sn > 0) { saved[sn] = 0; strcpy(g_note_buf, saved); }
    }

    bool h0 = app_in(mx, my, cx + 6,   cy + 4, 86, 22);
    bool h1 = app_in(mx, my, cx + 96,  cy + 4, 94, 22);
    bool h2 = app_in(mx, my, cx + 194, cy + 4, 88, 22);
    bool hs = app_in(mx, my, cx + 288, cy + 4, 62, 22);

    auth_button(cx + 6,   cy + 4, 86, 22, "notes.txt", h0);
    auth_button(cx + 96,  cy + 4, 94, 22, "os_info",   h1);
    auth_button(cx + 194, cy + 4, 88, 22, "system",    h2);
    auth_button(cx + 288, cy + 4, 62, 22, "Save",      hs);

    if (clicked && h0) { g_note_tab = 0; os_play_sfx(6); }
    if (clicked && h1) { g_note_tab = 1; os_play_sfx(6); }
    if (clicked && h2) { g_note_tab = 2; os_play_sfx(6); }
    if (clicked && hs) {
        char sp[52]; if (os_run_save_as_dialog("notes.txt", g_note_buf, strlen(g_note_buf), sp)) { strcpy(g_note_status, "Saved: "); strcat(g_note_status, sp); }
        strcpy(g_note_status, "Saved to notes.txt!");
        os_play_sfx(4);
    }

    auth_bevel_sunken(cx + 6, cy + 30, cw - 12, ch - 52, 0xFFFFFFFF);
    char txt[512];
    int n = 0;
    if (g_note_tab == 0) {
        strcpy(txt, g_note_buf);
        n = (int)strlen(txt);
    } else {
        n = ramfs_read(g_note_tab == 1 ? "system/os_info.txt" : "system/system.txt", txt, sizeof(txt) - 1);
        if (n < 0) n = 0;
        txt[n] = 0;
    }

    int line_y = cy + 36;
    char line[48];
    int lp = 0;
    for (int i = 0; i <= n; i++) {
        if (txt[i] == '\n' || txt[i] == 0 || lp >= 44) {
            line[lp] = 0;
            os_draw_string_styled(cx + 12, line_y, line, 0xFF000000, 1, FONT_NORMAL);
            if (txt[i] == 0 && g_note_tab == 0) {
                os_draw_string_styled(cx + 12 + lp * 8, line_y, "_", 0xFF000080, 1, FONT_BOLD);
            }
            line_y += 14;
            lp = 0;
            if (txt[i] == 0 || line_y > cy + ch - 34) break;
        } else {
            line[lp++] = txt[i];
        }
    }

    auth_bevel_sunken(cx + 6, cy + ch - 19, cw - 12, 16, 0xFFC0C0C0);
    os_draw_string_styled(cx + 12, cy + ch - 15, g_note_status, 0xFF000080, 1, FONT_NORMAL);
}

// ============================================================================
// 4. MEDIA PLAYER & MY COMPUTER
// ============================================================================
void app_media_draw(int cx, int cy, int cw, int mx, int my, bool clicked) {
    auth_bevel_sunken(cx + 10, cy + 10, cw - 20, 50, 0xFF000000);
    os_draw_icon(cx + 20, cy + 18, icon_audio, 2);
    os_draw_string_styled(cx + 64, cy + 20, "MP1 / MP2 / MP3 / OGG / WAV Ready", 0xFF00FF00, 1, FONT_BOLD);
    os_draw_string_styled(cx + 64, cy + 38, "Click any sound button below:", 0xFF0080FF, 1, FONT_NORMAL);

    const char *names[4] = { "Startup", "Fanfare", "Dial-Up", "Error" };
    int ids[4] = { 0, 10, 13, 2 };
    for (int i = 0; i < 4; i++) {
        int bx = cx + 10 + i * 92;
        bool hov = app_in(mx, my, bx, cy + 72, 84, 32);
        auth_button(bx, cy + 72, 84, 32, names[i], hov);
        if (clicked && hov) os_play_sfx(ids[i]);
    }
}

void app_mycomp_draw(int cx, int cy, int cw, const char *user, const char *pc) {
    os_draw_icon(cx + 20, cy + 10, icon_drive, 2);
    os_draw_string_styled(cx + 12, cy + 44, "RamFS (C:)", 0xFF000000, 1, FONT_NORMAL);
    os_draw_icon(cx + 115, cy + 10, icon_floppy, 2);
    os_draw_string_styled(cx + 108, cy + 44, "Floppy (A:)", 0xFF000000, 1, FONT_NORMAL);
    os_draw_icon(cx + 210, cy + 10, icon_cdrom, 2);
    os_draw_string_styled(cx + 204, cy + 44, "CD-ROM (D:)", 0xFF000000, 1, FONT_NORMAL);

    auth_bevel_sunken(cx + 10, cy + 64, cw - 20, 134, 0xFFFFFFFF);
    os_draw_icon(cx + 20, cy + 74, icon_cpu, 1);
    os_draw_string_styled(cx + 44, cy + 78, "Retro OS  (~387 KB Binary)", 0xFF000080, 1, FONT_BOLD);
    os_draw_icon(cx + 20, cy + 96, icon_ram, 1);
    os_draw_string_styled(cx + 44, cy + 100, "Smaller than 1993 DOOM.EXE (709 KB)", 0xFF008000, 1, FONT_BOLD);
    os_draw_string_styled(cx + 20, cy + 126, "User:", 0xFF000000, 1, FONT_BOLD);
    os_draw_string_styled(cx + 76, cy + 126, user, 0xFF000000, 1, FONT_NORMAL);
    os_draw_string_styled(cx + 20, cy + 146, "Computer:", 0xFF000000, 1, FONT_BOLD);
    os_draw_string_styled(cx + 104, cy + 146, pc, 0xFF000000, 1, FONT_NORMAL);
    os_draw_string_styled(cx + 20, cy + 172, "Open Notepad, Mail, or Calc to type live!", 0xFF404040, 1, FONT_NORMAL);
}
