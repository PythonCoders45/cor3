#include "printer.h"
#include "sound.h"
#include "gfx.h"
#include "ramfs.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_play_sfx(int id);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);
extern const uint8_t icon_file[256], icon_paint[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1

static char g_view_path[48] = "system/system.txt";
static int  g_view_scroll = 0;

static bool fv_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

static bool fv_ends_with(const char *s, const char *ext) {
    size_t sl = strlen(s), el = strlen(ext);
    return (sl >= el && strcmp(s + sl - el, ext) == 0);
}

static uint32_t fv_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

void app_fileviewer_open(const char *path) {
    strncpy(g_view_path, path, 47);
    g_view_path[47] = 0;
    g_view_scroll = 0;
}

// Decodes & draws a PNG file (IHDR + uncompressed DEFLATE IDAT) scaled cleanly in the viewer!
static void fv_draw_png(int x, int y, int w, int h, const uint8_t *buf, int len) {
    if (len < 45 || buf[0] != 137 || buf[1] != 80 || buf[2] != 78 || buf[3] != 71) {
        os_draw_string_styled(x + 12, y + 14, "Invalid PNG header.", 0xFFCC0000, 1, FONT_BOLD);
        return;
    }
    int img_w = 0, img_h = 0;
    const uint8_t *idat = 0;
    uint32_t idat_len = 0;

    int pos = 8;
    while (pos + 12 <= len) {
        uint32_t clen = fv_be32(buf + pos);
        const uint8_t *tag = buf + pos + 4;
        const uint8_t *cdata = buf + pos + 8;
        if (pos + 12 + (int)clen > len) break;
        if (memcmp(tag, "IHDR", 4) == 0 && clen >= 8) {
            img_w = (int)fv_be32(cdata);
            img_h = (int)fv_be32(cdata + 4);
        } else if (memcmp(tag, "IDAT", 4) == 0) {
            idat = cdata;
            idat_len = clen;
        }
        pos += 12 + (int)clen;
    }

    if (!idat || img_w <= 0 || img_h <= 0 || idat_len < 11) {
        os_draw_string_styled(x + 12, y + 14, "Unsupported PNG stream.", 0xFFCC0000, 1, FONT_BOLD);
        return;
    }

    // Skip 2-byte zlib header + 5-byte DEFLATE block header = offset 7
    const uint8_t *px = idat + 7;
    int stride = 1 + img_w * 4;
    if (7 + img_h * stride > (int)idat_len) return;

    int scale = (w - 24) / img_w;
    if ((h - 28) / img_h < scale) scale = (h - 28) / img_h;
    if (scale < 1) scale = 1;
    if (scale > 7) scale = 7;

    int ox = x + (w - img_w * scale) / 2;
    int oy = y + 8;

    for (int r = 0; r < img_h; r++) {
        const uint8_t *row = px + r * stride + 1; // +1 skips filter byte
        for (int c = 0; c < img_w; c++) {
            uint32_t col = 0xFF000000u | ((uint32_t)row[c*4] << 16) |
                           ((uint32_t)row[c*4+1] << 8) | row[c*4+2];
            gfx_fill_rect(ox + c * scale, oy + r * scale, scale, scale, col);
        }
    }
    os_draw_string_styled(x + 10, y + h - 14, "PNG Image Rendered (32-bit RGBA)", 0xFF008000, 1, FONT_BOLD);
}

extern const uint8_t icon_viewer[256];
typedef struct { int hot_x, hot_y; uint8_t pixels[256]; } os_cursor_t;
extern const os_cursor_t cursor_arrow;
extern void gfx_present(void);
extern void os_draw_cursor(int mouse_x, int mouse_y, const os_cursor_t *cur);
extern void auth_bevel_raised(int x, int y, int w, int h);
extern void input_mouse_poll(int *x, int *y, uint8_t *buttons);

static void fv_open_file_dialog(void) {
    char files[16][44];
    int fcnt = 0, fsel = 0;
    for (int i = 0; i < RAMFS_MAX_FILES && fcnt < 16; i++) {
        const char *fn = ramfs_get_name(i);
        if (fn && fn[0] && !fv_ends_with(fn, "/.dir")) {
            strncpy(files[fcnt], fn, 43);
            files[fcnt][43] = 0;
            if (strcmp(files[fcnt], g_view_path) == 0) fsel = fcnt;
            fcnt++;
        }
    }
    if (fcnt == 0) return;

    int dx = (GFX_WIDTH - 320) / 2, dy = (GFX_HEIGHT - 210) / 2;
    uint8_t prev_b = 1;
    os_play_sfx(6);

    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool clicked = (btn & 1) && !(prev_b & 1);
        prev_b = btn;

        int kch = kbd_getc_nonblock();
        if (kch == 27) { os_play_sfx(8); return; }

        auth_bevel_raised(dx, dy, 320, 210);
        gfx_fill_rect(dx + 4, dy + 4, 312, 20, 0xFF000080);
        os_draw_icon(dx + 6, dy + 6, icon_viewer, 1);
        os_draw_string_styled(dx + 26, dy + 10, "Open File - File Viewer", 0xFFFFFFFF, 1, FONT_BOLD);

        auth_bevel_sunken(dx + 10, dy + 30, 300, 138, 0xFFFFFFFF);
        for (int i = 0; i < fcnt && i < 7; i++) {
            int ry = dy + 34 + i * 19;
            bool sel = (fsel == i);
            if (sel) gfx_fill_rect(dx + 12, ry - 1, 296, 18, 0xFF000080);
            os_draw_icon(dx + 16, ry, fv_ends_with(files[i], ".png") ? icon_viewer : icon_file, 1);
            os_draw_string_styled(dx + 36, ry + 4, files[i], sel ? 0xFFFFFFFF : 0xFF000000, 1, FONT_NORMAL);
            if (clicked && fv_in(mx, my, dx + 12, ry - 1, 296, 18)) {
                if (fsel == i) { app_fileviewer_open(files[i]); os_play_sfx(4); return; }
                fsel = i; os_play_sfx(6);
            }
        }

        bool h_open = fv_in(mx, my, dx + 132, dy + 174, 84, 26);
        bool h_canc = fv_in(mx, my, dx + 224, dy + 174, 84, 26);
        auth_button(dx + 132, dy + 174, 84, 26, "Open", h_open);
        auth_button(dx + 224, dy + 174, 84, 26, "Cancel", h_canc);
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

        if ((clicked && h_open) || kch == 13 || kch == 10) {
            app_fileviewer_open(files[fsel]);
            os_play_sfx(4);
            return;
        }
        if (clicked && h_canc) { os_play_sfx(8); return; }
        for (volatile uint32_t d = 0; d < 6000; d++) __asm__ volatile("nop");
    }
}

static bool g_fv_playing = false;

static void fv_draw_audio(int x, int y, int w, int h, int mx, int my, bool clicked, const uint8_t *buf, int len) {
    (void)h;
    gfx_fill_rect(x + 12, y + 14, w - 24, 54, 0xFF000040u);
    os_draw_string_styled(x + 22, y + 22, "RETRO-AUDIO MEDIA DECK", 0xFF00FF88u, 1, FONT_BOLD);
    os_draw_string_styled(x + 22, y + 38, g_fv_playing ? "Status: Playing PCM Audio..." : "Status: Ready (WAV / PCM / Synth)", 0xFFFFFFFFu, 1, FONT_NORMAL);

    for (int b = 0; b < 14; b++) {
        int bh = g_fv_playing ? (6 + ((b * 5 + len) % 14)) : 4;
        gfx_fill_rect(x + 22 + b * 16, y + 64 - bh, 11, bh, g_fv_playing ? 0xFF00FF00u : 0xFF406080u);
    }

    bool h_pl = fv_in(mx, my, x + 22,  y + 82, 84, 24);
    bool h_st = fv_in(mx, my, x + 114, y + 82, 84, 24);
    auth_button(x + 22,  y + 82, 84, 24, "Play Audio", h_pl);
    auth_button(x + 114, y + 82, 84, 24, "Stop",       h_st);

    if (clicked && h_pl) {
        g_fv_playing = true;
        sound_set_mute(0);
        if (len > 44 && buf[0] == 'R' && buf[1] == 'I' && buf[2] == 'F' && buf[3] == 'F') {
            uint16_t chs = (uint16_t)(buf[22] | (buf[23] << 8));
            uint32_t sr  = (uint32_t)(buf[24] | (buf[25] << 8) | (buf[26] << 16) | (buf[27] << 24));
            if (chs < 1 || chs > 2) chs = 1;
            if (sr < 8000 || sr > 48000) sr = 22050;
            uint32_t frames = (uint32_t)(len - 44) / (2u * chs);
            sound_play_pcm((const int16_t *)(buf + 44), frames, sr, (int)chs);
        } else {
            sound_chord(261.63, 329.63, 392.00, 350);
        }
        g_fv_playing = false;
    }
    if (clicked && h_st) {
        g_fv_playing = false;
        sound_set_mute(1);
    }
}

void app_fileviewer_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked) {
    bool h_next = fv_in(mx, my, cx + 6,  cy + 4, 84, 20);
    bool h_up   = fv_in(mx, my, cx + 94, cy + 4, 34, 20);
    bool h_dn   = fv_in(mx, my, cx + 132, cy + 4, 34, 20);
    bool h_pr   = fv_in(mx, my, cx + 170, cy + 4, 46, 20);
    auth_button(cx + 6,   cy + 4, 84, 20, "Next File", h_next);
    auth_button(cx + 94,  cy + 4, 34, 20, "Up",        h_up);
    auth_button(cx + 132, cy + 4, 34, 20, "Dn",        h_dn);
    auth_button(cx + 170, cy + 4, 46, 20, "Print",     h_pr);

    auth_bevel_sunken(cx + 220, cy + 4, cw - 226, 20, 0xFFFFFFFF);
    os_draw_string_styled(cx + 226, cy + 10, g_view_path, 0xFF000080, 1, FONT_BOLD);

    if (clicked && fv_in(mx, my, cx + 220, cy + 4, cw - 226, 20)) fv_open_file_dialog();
    if (clicked && h_up && g_view_scroll > 0) { g_view_scroll--; os_play_sfx(6); }
    if (clicked && h_dn) { g_view_scroll++; os_play_sfx(6); }
    if (clicked && h_pr) { static char ptxt[2048]; int pn = ramfs_read(g_view_path, ptxt, sizeof(ptxt)-1); if (pn > 0) { ptxt[pn]=0; char sp[48]; os_run_print_dialog(g_view_path, ptxt, sp); } }
    if (clicked && h_next) {
        // Cycle to next non-.dir file in RamFS
        int cur_idx = -1;
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            const char *fn = ramfs_get_name(i);
            if (fn && strcmp(fn, g_view_path) == 0) { cur_idx = i; break; }
        }
        for (int step = 1; step <= RAMFS_MAX_FILES; step++) {
            int ni = (cur_idx + step) % RAMFS_MAX_FILES;
            const char *fn = ramfs_get_name(ni);
            if (fn && fn[0] && !fv_ends_with(fn, "/.dir")) {
                app_fileviewer_open(fn);
                os_play_sfx(6);
                break;
            }
        }
    }

    int bx = cx + 6, by = cy + 28, bw = cw - 12, bh = ch - 34;
    auth_bevel_sunken(bx, by, bw, bh, 0xFFFFFFFF);

    static uint8_t fbuf[8192];
    int n = ramfs_read(g_view_path, fbuf, sizeof(fbuf) - 1);
    if (n <= 0) {
        os_draw_string_styled(bx + 12, by + 14, "File empty or not found.", 0xFF808080, 1, FONT_NORMAL);
        return;
    }

    if (fv_ends_with(g_view_path, ".png")) {
        fv_draw_png(bx, by, bw, bh, fbuf, n);
        return;
    }
    if (fv_ends_with(g_view_path, ".wav") || fv_ends_with(g_view_path, ".ogg") || fv_ends_with(g_view_path, ".mp3") || fv_ends_with(g_view_path, ".snd")) {
        fv_draw_audio(bx, by, bw, bh, mx, my, clicked, fbuf, n);
        return;
    }

    // Text / Code Viewer with Scrolling
    fbuf[n] = 0;
    int max_cols = (bw - 16) / 8;
    if (max_cols > 46) max_cols = 46;
    char line[50];
    int lp = 0, line_no = 0, py = by + 8;

    for (int i = 0; i <= n; i++) {
        if (fbuf[i] == '\n' || fbuf[i] == 0 || lp >= max_cols) {
            line[lp] = 0;
            if (line_no >= g_view_scroll && py + 14 <= by + bh - 4) {
                os_draw_string_styled(bx + 8, py, line, 0xFF000000, 1, FONT_NORMAL);
                py += 14;
            }
            line_no++;
            lp = 0;
            if (fbuf[i] == 0) break;
        } else if (fbuf[i] != '\r') {
            line[lp++] = fbuf[i];
        }
    }
}

// Custom 16x16 Magnifying-Glass Document Viewer Icon
const uint8_t icon_viewer[256] = {
    0,0,8,8,8,8,8,8,8,0,0,0,0,0,0,0,
    0,0,8,15,15,15,15,15,8,8,0,0,0,0,0,0,
    0,0,8,15,7,7,7,15,15,8,0,0,0,0,0,0,
    0,0,8,15,15,15,15,15,15,8,0,0,0,0,0,0,
    0,0,8,15,7,7,9,9,9,9,0,0,0,0,0,0,
    0,0,8,15,15,9,11,11,11,11,9,0,0,0,0,0,
    0,0,8,15,7,9,11,15,11,11,9,0,0,0,0,0,
    0,0,8,15,15,9,11,11,11,11,9,0,0,0,0,0,
    0,0,8,15,7,7,9,9,9,9,9,0,0,0,0,0,
    0,0,8,15,15,15,15,15,15,8,8,6,0,0,0,0,
    0,0,8,15,7,7,7,15,15,8,0,8,6,0,0,0,
    0,0,8,15,15,15,15,15,15,8,0,0,8,6,0,0,
    0,0,8,8,8,8,8,8,8,8,0,0,0,8,6,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,8,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
