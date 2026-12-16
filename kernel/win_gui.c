#include "disk.h"
#include "sched.h"
#include "gfx.h"
#include "sound.h"
#include "ramfs.h"
#include "shell.h"
#include "cursors.h"
extern const os_cursor_t cursor_arrow;
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void gfx_present(void);
extern int gfx_gui_active;
extern bool os_load_system_file(void);
extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_cursor(int mouse_x, int mouse_y, const os_cursor_t *cur);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_sfx_set_muted(int muted);
extern void os_play_sfx(int id);
extern void input_mouse_init(void);
extern void input_mouse_poll(int *x, int *y, uint8_t *buttons);

extern void auth_bevel_raised(int x, int y, int w, int h);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);
extern void os_run_setup_wizard(void);
extern void os_run_login_screen(void);

extern const uint8_t icon_computer[256], icon_folder[256], icon_file[256], icon_calc[256];
extern const uint8_t icon_paint[256], icon_music[256], icon_gamepad[256], icon_settings[256];
extern const uint8_t icon_terminal[256], icon_viewer[256], icon_info[256];

extern int  app_progman31_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked);
extern void app_notepad_key(char ch);
extern void app_notepad_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked);
extern void app_calc_key(char ch);
extern void app_calc_draw(int cx, int cy, int cw, int mx, int my, bool clicked);
extern void app_paint_draw(int cx, int cy, int mx, int my, bool down, bool clicked);
extern void app_media_draw(int cx, int cy, int cw, int mx, int my, bool clicked);
extern void app_games_key(char ch);
extern void app_games_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked);
extern void app_settings_key(char ch);
extern void app_settings_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked);
extern void app_welcome_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked, bool *out_close);
extern void app_terminal_key(char ch);
extern void app_terminal_draw(int cx, int cy, int cw, int ch, bool *out_close);
extern void app_filemgr_key(char ch);
extern void app_filemgr_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked, bool *out_open_term, char *out_view_path);
extern void app_fileviewer_open(const char *path);
extern void app_fileviewer_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked);

#define FONT_NORMAL 0
#define FONT_BOLD   1
#define NUM_APPS    13

typedef struct {
    bool open, minimized, fullscreen;
    int ox, oy, ow, oh;
    int x, y, w, h;
    const char *title;
    const uint8_t *icon;
} win_t;

static win_t g_wins[NUM_APPS] = {
    { true,  false, false, 0,0,0,0, 120, 36,  400, 270, "Program Manager",     icon_computer },
    { false, false, false, 0,0,0,0, 90,  40,  340, 230, "Notepad",             icon_file },
    { false, false, false, 0,0,0,0, 180, 50,  240, 230, "Calculator",          icon_calc },
    { false, false, false, 0,0,0,0, 100, 30,  360, 250, "Paintbrush",          icon_paint },
    { false, false, false, 0,0,0,0, 150, 60,  320, 200, "Media Player",        icon_music },
    { false, false, false, 0,0,0,0, 140, 50,  340, 220, "Program Manager",     icon_computer },
    { false, false, false, 0,0,0,0, 110, 24,  380, 292, "Arcade Games",        icon_gamepad },
    { false, false, false, 0,0,0,0, 130, 44,  360, 240, "Control Panel",       icon_settings },
    { false, false, false, 0,0,0,0, 140, 50,  340, 220, "Program Manager",     icon_computer },
    { false, false, false, 0,0,0,0, 145, 58,  350, 210, "Read Me - Win 3.1",   icon_info },
    { false, false, false, 0,0,0,0, 95,  32,  420, 250, "MS-DOS Prompt",       icon_terminal },
    { false, false, false, 0,0,0,0, 80,  28,  430, 260, "File Manager",        icon_folder },
    { false, false, false, 0,0,0,0, 125, 42,  400, 250, "File Viewer",         icon_viewer }
};

static int g_z[NUM_APPS] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0 };

static bool pt_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

static void focus_win(int id) {
    int pos = -1;
    for (int i = 0; i < NUM_APPS; i++) if (g_z[i] == id) { pos = i; break; }
    if (pos == -1 || pos == NUM_APPS - 1) return;
    for (int i = pos; i < NUM_APPS - 1; i++) g_z[i] = g_z[i + 1];
    g_z[NUM_APPS - 1] = id;
}

static void gui_sleep(uint32_t ms) {
    for (volatile uint32_t i = 0; i < ms * 500; i++) __asm__ volatile("nop");
}

void cmd_run_os(void) {
    if (!gfx_is_present()) gfx_init();
    gfx_gui_active = 1;
    input_mouse_init();
    if (!os_load_system_file()) os_run_setup_wizard();
    else os_run_login_screen();

    g_wins[0].open = true; g_wins[0].minimized = false; focus_win(0);
    int g_drag_id = -1, g_drag_ox = 0, g_drag_oy = 0;
    int g_resize_id = -1, g_res_ow = 0, g_res_oh = 0, g_res_mx = 0, g_res_my = 0;
    uint8_t prev_b = 1;

    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool down = (btn & 1) != 0;
        bool clicked = down && !(prev_b & 1);
        prev_b = btn;

        int kch = kbd_getc_nonblock();
        if (kch > 0) {
            int top_id = g_z[NUM_APPS - 1];
            if (g_wins[top_id].open && !g_wins[top_id].minimized) {
                if (top_id == 1) app_notepad_key((char)kch);
                else if (top_id == 2) app_calc_key((char)kch);
                else if (top_id == 6) app_games_key((char)kch);
                else if (top_id == 7) app_settings_key((char)kch);
                else if (top_id == 10) app_terminal_key((char)kch);
                else if (top_id == 11) app_filemgr_key((char)kch);
            }
        }
        if (!down) { g_drag_id = -1; g_resize_id = -1; }
        if (g_drag_id >= 0) {
            int nx = mx - g_drag_ox, ny = my - g_drag_oy;
            if (nx < 0) nx = 0;
            if (ny < 0) ny = 0;
            if (nx + g_wins[g_drag_id].w > GFX_WIDTH) nx = GFX_WIDTH - g_wins[g_drag_id].w;
            if (ny + g_wins[g_drag_id].h > GFX_HEIGHT - 48) ny = GFX_HEIGHT - 48 - g_wins[g_drag_id].h;
            g_wins[g_drag_id].x = nx; g_wins[g_drag_id].y = ny;
        }
        if (g_resize_id >= 0) {
            int nw = g_res_ow + (mx - g_res_mx), nh = g_res_oh + (my - g_res_my);
            if (nw < 240) nw = 240;
            if (nh < 160) nh = 160;
            if (g_wins[g_resize_id].x + nw > GFX_WIDTH) nw = GFX_WIDTH - g_wins[g_resize_id].x;
            if (g_wins[g_resize_id].y + nh > GFX_HEIGHT - 48) nh = GFX_HEIGHT - 48 - g_wins[g_resize_id].y;
            g_wins[g_resize_id].w = nw; g_wins[g_resize_id].h = nh;
        }
        // 1. Classic Windows 3.1 Light-Gray Desktop Wallpaper (No Start Bar!)
        gfx_fill_rect(0, 0, GFX_WIDTH, GFX_HEIGHT, 0xFFD4D0C8u);
        // 2. Bottom Desktop Minimized App Icons (y = 428)
        int min_x = 18;
        for (int i = 0; i < NUM_APPS; i++) {
            if (!g_wins[i].open || !g_wins[i].minimized) continue;
            os_draw_icon(min_x + 16, GFX_HEIGHT - 50, g_wins[i].icon, 2);
            int tl = (int)strlen(g_wins[i].title);
            if (tl > 10) tl = 10;
            char short_t[14]; strncpy(short_t, g_wins[i].title, (size_t)tl); short_t[tl] = 0;
            os_draw_string_styled(min_x + 32 - tl * 4, GFX_HEIGHT - 14, short_t, 0xFF000000u, 1, FONT_NORMAL);
            if (clicked && pt_in(mx, my, min_x, GFX_HEIGHT - 52, 68, 50)) {
                g_wins[i].minimized = false;
                focus_win(i);
                os_play_sfx(7);
            }
            min_x += 104;
        }
        // 3. Draw Windows in Z-Order with Classic Windows 3.1 Chrome ([-], [v], [^])
        int top_focused = -1;
        for (int z = NUM_APPS - 1; z >= 0; z--) {
            int id = g_z[z];
            if (g_wins[id].open && !g_wins[id].minimized) { top_focused = id; break; }
        }
        for (int z = 0; z < NUM_APPS; z++) {
            int id = g_z[z];
            win_t *w = &g_wins[id];
            if (!w->open || w->minimized) continue;
            bool focused = (id == top_focused);
            if (clicked && pt_in(mx, my, w->x, w->y, w->w, w->h)) {
                bool covered = false;
                for (int hz = z + 1; hz < NUM_APPS; hz++) {
                    int hid = g_z[hz];
                    if (g_wins[hid].open && !g_wins[hid].minimized &&
                        pt_in(mx, my, g_wins[hid].x, g_wins[hid].y, g_wins[hid].w, g_wins[hid].h)) {
                        covered = true; break;
                    }
                }
                if (!covered) {
                    focus_win(id);
                    focused = true;
                    if (!w->fullscreen && pt_in(mx, my, w->x + w->w - 14, w->y + w->h - 14, 14, 14)) {
                        g_resize_id = id; g_res_ow = w->w; g_res_oh = w->h; g_res_mx = mx; g_res_my = my;
                    } else if (!w->fullscreen && pt_in(mx, my, w->x + 22, w->y + 3, w->w - 64, 18)) {
                        g_drag_id = id; g_drag_ox = mx - w->x; g_drag_oy = my - w->y;
                    }
                }
            }
            // Classic Windows 3.1 Window Frame
            gfx_fill_rect(w->x, w->y, w->w, w->h, 0xFF000000u);
            gfx_fill_rect(w->x + 1, w->y + 1, w->w - 2, w->h - 2, 0xFFC0C0C0u);
            gfx_fill_rect(w->x + 3, w->y + 3, w->w - 6, w->h - 6, 0xFFFFFFFFu);
            gfx_fill_rect(w->x + 3, w->y + 21, w->w - 6, 1, 0xFF000000u);
            // Active Navy (#000080) or Inactive White Title Bar
            gfx_fill_rect(w->x + 22, w->y + 3, w->w - 62, 18, focused ? 0xFF000080u : 0xFFFFFFFFu);
            int tlen = (int)strlen(w->title) * 8;
            int tx = w->x + 22 + ((w->w - 62) - tlen) / 2;
            if (tx < w->x + 26) tx = w->x + 26;
            os_draw_string_styled(tx, w->y + 8, w->title, focused ? 0xFFFFFFFFu : 0xFF000000u, 1, FONT_BOLD);
            // Top-Left [-] Control Menu Box (Click to Close)
            bool h_ctl = pt_in(mx, my, w->x + 3, w->y + 3, 18, 18);
            auth_button(w->x + 3, w->y + 3, 18, 18, "-", h_ctl);
            if (clicked && h_ctl) {
                if (id == 0) { gfx_gui_active = 0; gfx_term_clear(); return; } // Closing Program Manager exits Windows 3.1
                w->open = false; os_play_sfx(8); continue;
            }
            // Top-Right [v] Minimize & [^] Maximize Buttons
            bool h_min = pt_in(mx, my, w->x + w->w - 39, w->y + 3, 18, 18);
            bool h_max = pt_in(mx, my, w->x + w->w - 21, w->y + 3, 18, 18);
            auth_button(w->x + w->w - 39, w->y + 3, 18, 18, "v", h_min);
            auth_button(w->x + w->w - 21, w->y + 3, 18, 18, "^", h_max);
            if (clicked && h_min) { w->minimized = true; os_play_sfx(6); continue; }
            if (clicked && h_max) {
                if (!w->fullscreen) {
                    w->ox = w->x; w->oy = w->y; w->ow = w->w; w->oh = w->h;
                    w->x = 0; w->y = 0; w->w = GFX_WIDTH; w->h = GFX_HEIGHT - 52; w->fullscreen = true;
                } else {
                    w->x = w->ox; w->y = w->oy; w->w = w->ow; w->h = w->oh; w->fullscreen = false;
                }
                os_play_sfx(6);
            }
            int cx = w->x + 4, cy = w->y + 22, cw = w->w - 8, ch = w->h - 26;
            bool win_click = clicked && focused && pt_in(mx, my, cx, cy, cw, ch);
            if (id == 0) {
                int lid = app_progman31_draw(cx, cy, cw, ch, mx, my, win_click);
                if (lid >= 0 && lid < NUM_APPS) {
                    g_wins[lid].open = true; g_wins[lid].minimized = false; focus_win(lid);
                }
            }
            else if (id == 1) app_notepad_draw(cx, cy, cw, ch, mx, my, win_click);
            else if (id == 2) app_calc_draw(cx, cy, cw, mx, my, win_click);
            else if (id == 3) app_paint_draw(cx, cy, mx, my, down && focused, win_click);
            else if (id == 4) app_media_draw(cx, cy, cw, mx, my, win_click);
            else if (id == 6) app_games_draw(cx, cy, cw, ch, mx, my, win_click);
            else if (id == 7) app_settings_draw(cx, cy, cw, ch, mx, my, win_click);
            else if (id == 9) { bool cwf=false; app_welcome_draw(cx, cy, cw, ch, mx, my, win_click, &cwf); if (cwf) w->open=false; }
            else if (id == 10) { bool ctf=false; app_terminal_draw(cx, cy, cw, ch, &ctf); if (ctf) w->open=false; }
            else if (id == 11) {
                bool ot=false; char vp[44]="";
                app_filemgr_draw(cx, cy, cw, ch, mx, my, win_click, &ot, vp);
                if (ot) { g_wins[10].open=true; g_wins[10].minimized=false; focus_win(10); }
                if (vp[0]) { app_fileviewer_open(vp); g_wins[12].open=true; g_wins[12].minimized=false; focus_win(12); }
            }
            else if (id == 12) app_fileviewer_draw(cx, cy, cw, ch, mx, my, win_click);
        }
        // 4. Context-Aware White Cursor Rendering
        const os_cursor_t *act_cur = &cursor_arrow;
        int top_w = g_z[NUM_APPS - 1];
        if (g_resize_id >= 0) act_cur = &cursor_resize;
        else if (g_drag_id >= 0) act_cur = &cursor_move;
        else if (g_wins[top_w].open && !g_wins[top_w].minimized) {
            if (pt_in(mx, my, g_wins[top_w].x + g_wins[top_w].w - 14, g_wins[top_w].y + g_wins[top_w].h - 14, 14, 14))
                act_cur = &cursor_resize;
            else if (pt_in(mx, my, g_wins[top_w].x + 22, g_wins[top_w].y + 3, g_wins[top_w].w - 64, 18))
                act_cur = &cursor_move;
        }
        uint32_t cs[256];
        for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
            if (mx+c < GFX_WIDTH && my+r < GFX_HEIGHT) cs[r * 16 + c] = gfx_get_pixel(mx+c, my+r);
        os_draw_cursor(mx, my, act_cur);
        gfx_present();
        for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
            if (mx+c < GFX_WIDTH && my+r < GFX_HEIGHT) gfx_put_pixel(mx+c, my+r, cs[r * 16 + c]);
        gui_sleep(5);
    }
}
