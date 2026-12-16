#include "disk.h"
#include "gfx.h"
#include "ramfs.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_raised(int x, int y, int w, int h);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);

extern const uint8_t icon_info[256], icon_file[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1

// Custom 16x16 Recycle Bin Icon (Palette indices: 0=trans, 7=ltgray, 8=dkgray, 10=green, 15=white)
const uint8_t icon_recycle_bin[256] = {
    0,0,0,0,0,8,8,8,8,8,8,0,0,0,0,0,
    0,0,0,8,7,7,7,7,7,7,7,8,0,0,0,0,
    0,0,8,15,15,15,15,15,15,15,15,15,8,0,0,0,
    0,0,8,8,8,8,8,8,8,8,8,8,8,0,0,0,
    0,0,0,8,7,7,7,7,7,7,7,8,0,0,0,0,
    0,0,0,8,7,7,10,10,10,7,7,8,0,0,0,0,
    0,0,0,8,7,10,7,7,7,10,7,8,0,0,0,0,
    0,0,0,8,7,10,7,7,7,10,7,8,0,0,0,0,
    0,0,0,8,7,7,10,10,10,7,7,8,0,0,0,0,
    0,0,0,8,7,7,7,7,7,7,7,8,0,0,0,0,
    0,0,0,8,7,8,7,8,7,8,7,8,0,0,0,0,
    0,0,0,8,7,8,7,8,7,8,7,8,0,0,0,0,
    0,0,0,8,7,8,7,8,7,8,7,8,0,0,0,0,
    0,0,0,0,8,7,7,7,7,7,8,0,0,0,0,0,
    0,0,0,0,0,8,8,8,8,8,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

static bool wr_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

// ============================================================================
// 1. WELCOME TO RETRO-OS WINDOW (With Persistent Boot Checkbox & Tips)
// ============================================================================
static int g_tip_idx = 0;
static const char *g_tips[4] = {
    "Click Start on the bottom bar to open Games, Paint, Calculator & Settings.",
    "Click the [_] button on any window to hide it into a taskbar tab.",
    "Click the clock in the bottom-right corner to view Date & Power options.",
    "Use Settings to connect VirtIO-Net or customize your desktop theme."
};

bool welcome_should_show_on_boot(void) {
    char buf[8];
    int n = ramfs_read("system/welcome.cfg", buf, sizeof(buf));
    if (n > 0 && buf[0] == '0') return false;
    return true;
}

void app_welcome_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked, bool *out_close) {
    os_draw_string_styled(cx + 12, cy + 8, "Welcome to RetroOS", 0xFF000000, 1, FONT_BOLD);

    // Cream Tip Panel
    int box_w = cw - 118;
    int box_h = ch - 56;
    auth_bevel_sunken(cx + 10, cy + 26, box_w, box_h, 0xFFFFFFE0);
    os_draw_icon(cx + 18, cy + 36, icon_info, 2);
    os_draw_string_styled(cx + 56, cy + 40, "Did you know...", 0xFF000000, 1, FONT_BOLD);

    // Word-wrap current tip cleanly inside cream panel
    const char *tip = g_tips[g_tip_idx % 4];
    int max_chars = (box_w - 20) / 8;
    if (max_chars > 38) max_chars = 38;
    char line[44];
    int pos = 0, ly = cy + 68;
    while (tip[pos] && ly < cy + 26 + box_h - 14) {
        int take = 0;
        while (tip[pos + take] && take < max_chars) take++;
        if (tip[pos + take] && tip[pos + take] != ' ') {
            int back = take;
            while (back > 0 && tip[pos + back] != ' ') back--;
            if (back > 0) take = back;
        }
        memcpy(line, tip + pos, (size_t)take);
        line[take] = 0;
        os_draw_string_styled(cx + 18, ly, line, 0xFF000000, 1, FONT_NORMAL);
        pos += take;
        while (tip[pos] == ' ') pos++;
        ly += 15;
    }

    // Right-Side Buttons (Next Tip & Close)
    int bx = cx + cw - 100;
    bool h_next  = wr_in(mx, my, bx, cy + 26, 90, 26);
    bool h_close = wr_in(mx, my, bx, cy + ch - 28, 90, 24);
    auth_button(bx, cy + 26, 90, 26, "Next Tip", h_next);
    auth_button(bx, cy + ch - 28, 90, 24, "Close", h_close);

    if (clicked && h_next) {
        g_tip_idx = (g_tip_idx + 1) % 4;
        os_play_sfx(6);
    }
    if (clicked && h_close && out_close) {
        *out_close = true;
        os_play_sfx(8);
    }

    // Bottom Checkbox: Show this Welcome Screen next time you start RetroOS
    bool show_boot = welcome_should_show_on_boot();
    int cbx = cx + 10, cby = cy + ch - 22;
    auth_bevel_sunken(cbx, cby, 14, 14, 0xFFFFFFFF);
    if (show_boot) {
        os_draw_string_styled(cbx + 3, cby + 3, "x", 0xFF000080, 1, FONT_BOLD);
    }
    os_draw_string_styled(cbx + 20, cby + 3, "Show Welcome on startup", 0xFF000000, 1, FONT_NORMAL);

    if (clicked && wr_in(mx, my, cbx, cby - 2, 220, 18)) {
        const char *val = show_boot ? "0" : "1";
        ramfs_write("system/welcome.cfg", val, 1); if (disk_is_present()) disk_save_ramfs();
        os_play_sfx(6);
    }
}

// ============================================================================
// 2. RECYCLE BIN APP
// ============================================================================
static int  g_trash_count = 2;
static char g_trash_items[4][32] = {
    "old_boot.bak (4 KB)",
    "temp_cache.tmp (12 KB)",
    "", ""
};

void app_recycle_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked) {
    bool h_emp = wr_in(mx, my, cx + 10, cy + 6, 146, 22);
    auth_button(cx + 10, cy + 6, 146, 22, "Empty Recycle Bin", h_emp);
    if (clicked && h_emp && g_trash_count > 0) {
        g_trash_count = 0;
        os_play_sfx(9);
    }

    auth_bevel_sunken(cx + 8, cy + 34, cw - 16, ch - 42, 0xFFFFFFFF);
    if (g_trash_count == 0) {
        os_draw_string_styled(cx + 18, cy + 48, "Recycle Bin is empty.", 0xFF808080, 1, FONT_NORMAL);
        return;
    }
    for (int i = 0; i < g_trash_count; i++) {
        int iy = cy + 42 + i * 24;
        os_draw_icon(cx + 16, iy, icon_file, 1);
        os_draw_string_styled(cx + 38, iy + 4, g_trash_items[i], 0xFF000000, 1, FONT_NORMAL);
    }
}
