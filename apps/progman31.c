#include "gfx.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_raised(int x, int y, int w, int h);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);

extern const uint8_t icon_folder[256], icon_computer[256], icon_settings[256], icon_terminal[256];
extern const uint8_t icon_file[256], icon_calc[256], icon_paint[256], icon_music[256], icon_gamepad[256], icon_info[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1

static int g_pm_group = 0; // 0 = Main, 1 = Accessories, 2 = Games

static bool pm_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

// Draws classic Windows 3.1 Program Manager and returns app_id (>=0) if an app icon is clicked
int app_progman31_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked) {
    int launch_id = -1;

    // Classic Win 3.1 Menu Bar: File  Options  Window  Help
    gfx_fill_rect(cx + 1, cy + 1, cw - 2, 18, 0xFFFFFFFFu);
    gfx_fill_rect(cx + 1, cy + 19, cw - 2, 1, 0xFF000000u);
    os_draw_string_styled(cx + 8,   cy + 6, "File",    0xFF000000u, 1, FONT_NORMAL);
    os_draw_string_styled(cx + 52,  cy + 6, "Options", 0xFF000000u, 1, FONT_NORMAL);
    os_draw_string_styled(cx + 120, cy + 6, "Window",  0xFF000000u, 1, FONT_NORMAL);
    os_draw_string_styled(cx + 180, cy + 6, "Help",    0xFF000000u, 1, FONT_NORMAL);

    // Inner MDI Workspace (Light Gray)
    int wx = cx + 6, wy = cy + 24, ww = cw - 12, wh = ch - 94;
    if (wh < 90) wh = 90;
    auth_bevel_sunken(wx, wy, ww, wh, 0xFFFFFFFFu);

    const char *grp_titles[3] = { "Main", "Accessories", "Games" };
    gfx_fill_rect(wx + 2, wy + 2, ww - 4, 18, 0xFF000080u);
    os_draw_string_styled(wx + 8, wy + 7, grp_titles[g_pm_group], 0xFFFFFFFFu, 1, FONT_BOLD);

    // Group Items (3 per group)
    const char *lbls[3][3] = {
        { "File Manager", "Control Panel", "DOS Prompt" },
        { "Notepad",      "Calculator",    "Paint" },
        { "Arcade Games", "Media Player",  "Read Me" }
    };
    const uint8_t *icos[3][3] = {
        { icon_folder,  icon_settings, icon_terminal },
        { icon_file,    icon_calc,     icon_paint },
        { icon_gamepad, icon_music,    icon_info }
    };
    int app_ids[3][3] = {
        { 11, 7, 10 },
        { 1,  2, 3  },
        { 6,  4, 9  }
    };

    int col_w = (ww - 16) / 3;
    for (int i = 0; i < 3; i++) {
        int ix = wx + 8 + i * col_w + (col_w - 32) / 2;
        int iy = wy + 30;
        bool hov = pm_in(mx, my, wx + 8 + i * col_w, iy - 4, col_w, 56);
        if (hov) gfx_fill_rect(wx + 10 + i * col_w, iy - 2, col_w - 4, 52, 0xFFE8EEF8u);
        os_draw_icon(ix, iy, icos[g_pm_group][i], 2);
        int llen = (int)strlen(lbls[g_pm_group][i]) * 8;
        int lx = wx + 8 + i * col_w + (col_w - llen) / 2;
        os_draw_string_styled(lx, iy + 36, lbls[g_pm_group][i], 0xFF000000u, 1, FONT_NORMAL);
        if (clicked && hov) {
            launch_id = app_ids[g_pm_group][i];
            os_play_sfx(7);
        }
    }

    // Bottom Minimized Group Icons inside Program Manager (Main / Accessories / Games)
    int gy = cy + ch - 64;
    for (int g = 0; g < 3; g++) {
        int gx = cx + 16 + g * 116;
        bool ghov = pm_in(mx, my, gx, gy, 104, 56);
        if (g_pm_group == g || ghov)
            gfx_fill_rect(gx + 34, gy + 2, 36, 36, 0xFFB0C4DEu);
        os_draw_icon(gx + 36, gy + 4, icon_folder, 2);
        int gl = (int)strlen(grp_titles[g]) * 8;
        int glx = gx + (104 - gl) / 2;
        if (g_pm_group == g) gfx_fill_rect(glx - 2, gy + 39, gl + 4, 12, 0xFF000080u);
        os_draw_string_styled(glx, gy + 41, grp_titles[g], g_pm_group == g ? 0xFFFFFFFFu : 0xFF000000u, 1, FONT_BOLD);
        if (clicked && ghov) { g_pm_group = g; os_play_sfx(6); }
    }

    return launch_id;
}
