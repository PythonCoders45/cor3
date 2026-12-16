#include "gfx.h"
#include "ramfs.h"
#include "disk.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// Use built-in stb_image_write for genuine PNG file encoding!
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

typedef struct { int hot_x, hot_y; uint8_t pixels[256]; } os_cursor_t;
extern const os_cursor_t cursor_arrow;
extern void gfx_present(void);
extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_cursor(int mouse_x, int mouse_y, const os_cursor_t *cur);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_raised(int x, int y, int w, int h);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);
extern void input_mouse_poll(int *x, int *y, uint8_t *buttons);
extern const uint8_t icon_file[256], icon_folder[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1

static bool sa_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

bool os_run_save_as_dialog(const char *default_name, const void *data, size_t len, char *out_saved_path) {
    int dx = (GFX_WIDTH - 340) / 2, dy = (GFX_HEIGHT - 176) / 2;
    char fname[28] = "";
    strncpy(fname, default_name, 24);
    fname[24] = 0;

    char dirs[6][20];
    strcpy(dirs[0], "C:/");
    int dcnt = 1, dsel = 0;
    for (int i = 0; i < RAMFS_MAX_FILES && dcnt < 6; i++) {
        const char *fn = ramfs_get_name(i);
        if (!fn) continue;
        const char *sl = strchr(fn, '/');
        if (sl && strcmp(sl, "/.dir") == 0) {
            int nl = (int)(sl - fn);
            if (nl > 18) nl = 18;
            memcpy(dirs[dcnt], fn, (size_t)nl);
            dirs[dcnt][nl] = 0;
            dcnt++;
        }
    }

    uint8_t prev_b = 1;
    os_play_sfx(6);

    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool clicked = (btn & 1) && !(prev_b & 1);
        prev_b = btn;

        int kch = kbd_getc_nonblock();
        int flen = (int)strlen(fname);
        if (kch == 27) { os_play_sfx(8); return false; }
        if ((kch == 8 || kch == 127) && flen > 0) fname[flen - 1] = 0;
        else if (kch >= 32 && kch < 127 && flen < 23) { fname[flen] = (char)kch; fname[flen + 1] = 0; }

        auth_bevel_raised(dx, dy, 340, 176);
        gfx_fill_rect(dx + 4, dy + 4, 332, 20, 0xFF000080);
        os_draw_icon(dx + 6, dy + 6, icon_file, 1);
        os_draw_string_styled(dx + 26, dy + 10, "Save As", 0xFFFFFFFF, 1, FONT_BOLD);

        os_draw_string_styled(dx + 12, dy + 34, "Save in:", 0xFF000000, 1, FONT_BOLD);
        auth_bevel_sunken(dx + 84, dy + 29, 168, 20, 0xFFFFFFFF);
        os_draw_icon(dx + 88, dy + 31, icon_folder, 1);
        os_draw_string_styled(dx + 108, dy + 35, dirs[dsel], 0xFF000080, 1, FONT_BOLD);

        bool h_dir = sa_in(mx, my, dx + 258, dy + 29, 70, 20);
        auth_button(dx + 258, dy + 29, 70, 20, "Folder", h_dir);
        if (clicked && h_dir) { dsel = (dsel + 1) % dcnt; os_play_sfx(6); }

        os_draw_string_styled(dx + 12, dy + 66, "File name:", 0xFF000000, 1, FONT_BOLD);
        auth_bevel_sunken(dx + 96, dy + 61, 232, 22, 0xFFFFFFFF);
        os_draw_string_styled(dx + 102, dy + 68, fname, 0xFF000000, 1, FONT_NORMAL);
        os_draw_string_styled(dx + 102 + (int)strlen(fname) * 8, dy + 68, "_", 0xFF000080, 1, FONT_BOLD);

        os_draw_string_styled(dx + 12, dy + 94, "Type name & press Enter or click Save", 0xFF404040, 1, FONT_NORMAL);

        bool h_save = sa_in(mx, my, dx + 148, dy + 132, 86, 26);
        bool h_canc = sa_in(mx, my, dx + 242, dy + 132, 86, 26);
        auth_button(dx + 148, dy + 132, 86, 26, "Save", h_save);
        auth_button(dx + 242, dy + 132, 86, 26, "Cancel", h_canc);

        uint32_t csave[256];
        for (int cy0 = 0; cy0 < 16; cy0++)
            for (int cx0 = 0; cx0 < 16; cx0++)
                if (mx + cx0 < GFX_WIDTH && my + cy0 < GFX_HEIGHT)
                    csave[cy0 * 16 + cx0] = gfx_get_pixel(mx + cx0, my + cy0);
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();
        for (int cy0 = 0; cy0 < 16; cy0++)
            for (int cx0 = 0; cx0 < 16; cx0++)
                if (mx + cx0 < GFX_WIDTH && my + cy0 < GFX_HEIGHT)
                    gfx_put_pixel(mx + cx0, my + cy0, csave[cy0 * 16 + cx0]);

        if ((clicked && h_save) || kch == 13 || kch == 10) {
            if (fname[0]) {
                char full[52] = "";
                if (dsel > 0) { strcpy(full, dirs[dsel]); strcat(full, "/"); }
                strcat(full, fname);
                ramfs_write(full, data, len);
                if (disk_is_present()) disk_save_ramfs();
                if (out_saved_path) strcpy(out_saved_path, full);
                os_play_sfx(4);
                return true;
            }
        }
        if (clicked && h_canc) { os_play_sfx(8); return false; }
        for (volatile uint32_t d = 0; d < 6000; d++) __asm__ volatile("nop");
    }
}

// Encodes Paint's 34x18 indexed pixel canvas into a real PNG file via stb_image_write!
static uint8_t g_png_buf[8192];
static int     g_png_pos = 0;

static void png_write_cb(void *context, void *data, int size) {
    (void)context;
    if (g_png_pos + size <= (int)sizeof(g_png_buf)) {
        memcpy(g_png_buf + g_png_pos, data, (size_t)size);
        g_png_pos += size;
    }
}

bool os_save_paint_as_png(const uint8_t grid[18][34], const uint32_t pal[16]) {
    static uint8_t rgba[18 * 34 * 4];
    for (int r = 0; r < 18; r++) {
        for (int c = 0; c < 34; c++) {
            uint8_t idx = grid[r][c] & 0x0F;
            uint32_t col = idx ? pal[idx] : 0xFFFFFFFF;
            int off = (r * 34 + c) * 4;
            rgba[off + 0] = (uint8_t)((col >> 16) & 0xFF); // R
            rgba[off + 1] = (uint8_t)((col >> 8)  & 0xFF); // G
            rgba[off + 2] = (uint8_t)(col & 0xFF);         // B
            rgba[off + 3] = 0xFF;                          // A
        }
    }
    g_png_pos = 0;
    stbi_write_png_to_func(png_write_cb, 0, 34, 18, 4, rgba, 34 * 4);
    if (g_png_pos <= 0) return false;
    char saved_path[52];
    return os_run_save_as_dialog("art.png", g_png_buf, (size_t)g_png_pos, saved_path);
}
