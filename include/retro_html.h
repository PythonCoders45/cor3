#ifndef RETRO_HTML_H
#define RETRO_HTML_H
#include "ramfs.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void gfx_fill_rect(int x, int y, int w, int h, uint32_t color);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);
extern void os_play_sfx(int id);

static bool g_rhtml_vid_playing = false;
extern bool g_rhtml_link_hover;
static int  g_rhtml_vid_frame = 0;

static uint32_t rhtml_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t rhtml_parse_color(const char *s, uint32_t fallback) {
    while (*s == ' ' || *s == ':' || *s == '"' || *s == '\'') s++;
    if (*s == '#') {
        uint32_t v = 0;
        for (int i = 1; i <= 6 && s[i]; i++) {
            char c = s[i];
            int d = (c>='0'&&c<='9')?(c-'0'):(c>='a'&&c<='f')?(c-'a'+10):(c>='A'&&c<='F')?(c-'A'+10):-1;
            if (d < 0) break;
            v = (v << 4) | (uint32_t)d;
        }
        return 0xFF000000u | v;
    }
    if (strncmp(s, "red", 3) == 0) return 0xFFCC0000u;
    if (strncmp(s, "blue", 4) == 0) return 0xFF0000CCu;
    if (strncmp(s, "navy", 4) == 0) return 0xFF000080u;
    if (strncmp(s, "green", 5) == 0) return 0xFF007700u;
    return fallback;
}

static void rhtml_extract_attr(const char *tag, const char *attr, char *out, int max_out) {
    out[0] = 0;
    const char *p = strstr(tag, attr); if (!p) return;
    p += strlen(attr); while (*p == ' ' || *p == '=') p++;
    char q = (*p == '"' || *p == '\'') ? *p++ : ' ';
    int i = 0;
    while (*p && *p != q && *p != '>' && i < max_out - 1) out[i++] = *p++;
    out[i] = 0;
}

// Draws either a PNG from RamFS (e.g. "art.png") or a built-in colorful Web banner!
static int rhtml_draw_img(int x, int y, int vy, int vh, const char *src) {
    static uint8_t pbuf[8192];
    int n = src[0] ? ramfs_read(src, pbuf, sizeof(pbuf)) : 0;
    if (n > 45 && pbuf[0] == 137 && pbuf[1] == 80 && pbuf[2] == 78 && pbuf[3] == 71) {
        int iw = (int)rhtml_be32(pbuf + 16), ih = (int)rhtml_be32(pbuf + 20);
        const uint8_t *idat = 0; uint32_t ilen = 0;
        int pos = 8;
        while (pos + 12 <= n) {
            uint32_t cl = rhtml_be32(pbuf + pos);
            if (memcmp(pbuf + pos + 4, "IDAT", 4) == 0) { idat = pbuf + pos + 8; ilen = cl; }
            pos += 12 + (int)cl;
        }
        if (idat && iw > 0 && ih > 0 && ilen > 7) {
            int sc = 2, stride = 1 + iw * 4;
            for (int r = 0; r < ih; r++) {
                int dy = y + r * sc;
                if (dy < vy + 2 || dy + sc > vy + vh - 2) continue;
                const uint8_t *row = idat + 7 + r * stride + 1;
                for (int c = 0; c < iw; c++) {
                    uint32_t col = 0xFF000000u | ((uint32_t)row[c*4]<<16) | ((uint32_t)row[c*4+1]<<8) | row[c*4+2];
                    gfx_fill_rect(x + c * sc, dy, sc, sc, col);
                }
            }
            return ih * sc + 6;
        }
    }
    // Built-in Web Graphic Banner fallback
    int bw = 160, bh = 36;
    if (y >= vy + 2 && y + bh <= vy + vh - 2) {
        gfx_fill_rect(x, y, bw, bh, 0xFF000080u);
        gfx_fill_rect(x + 2, y + 2, bw - 4, bh - 4, 0xFF008080u);
        os_draw_string_styled(x + 12, y + 14, src[0] ? src : "RetroWeb Graphic", 0xFFFFFFFFu, 1, 1);
    }
    return bh + 6;
}

// Draws an interactive <video> player box with Play/Pause button and live animated bars!
static int rhtml_draw_video(int x, int y, int vy, int vh, int mx, int my, bool clicked) {
    int vw = 190, vbh = 74;
    if (y >= vy + 2 && y + vbh <= vy + vh - 2) {
        gfx_fill_rect(x, y, vw, vbh - 22, 0xFF101020u);
        if (g_rhtml_vid_playing) g_rhtml_vid_frame++;
        for (int b = 0; b < 10; b++) {
            int bh = 8 + (((b * 7 + g_rhtml_vid_frame) % 16) * 2);
            uint32_t c = (b % 2 == 0) ? 0xFF00FF88u : 0xFF00AAFFu;
            gfx_fill_rect(x + 14 + b * 16, y + 46 - bh, 12, bh, c);
        }
        os_draw_string_styled(x + 8, y + 6, g_rhtml_vid_playing ? "LIVE STREAMING..." : "HTML5 VIDEO PLAYER", 0xFFFFFFFFu, 1, 1);
        bool h_pl = (mx >= x && mx < x + 76 && my >= y + vbh - 20 && my < y + vbh);
        auth_button(x, y + vbh - 20, 76, 20, g_rhtml_vid_playing ? "Pause" : "Play", h_pl);
        if (clicked && h_pl) { g_rhtml_vid_playing = !g_rhtml_vid_playing; os_play_sfx(6); }
    }
    return vbh + 6;
}

static void retro_html_render(const char *html, int vx, int vy, int vw, int vh,
                              int scroll, int base_scale, int mx, int my, bool clicked,
                              char *out_href, int max_href) {
    if (out_href && max_href > 0) out_href[0] = 0;
    g_rhtml_link_hover = false;
    uint32_t bg_col = 0xFFFFFFFFu, fg_col = 0xFF000000u;
    const char *bg_css = strstr(html, "background-color:");
    if (bg_css) bg_col = rhtml_parse_color(bg_css + 17, bg_col);
    gfx_fill_rect(vx, vy, vw, vh, bg_col);

    const char *body = strstr(html, "<body");
    if (body) { const char *gt = strchr(body, '>'); if (gt) body = gt + 1; }
    else { const char *hb = strstr(html, "\r\n\r\n"); body = hb ? (hb + 4) : html; }

    int cx = vx + 8, cy = vy + 6 - scroll * 14 * base_scale;
    int scale = base_scale, style = 0;
    uint32_t cur_col = fg_col;
    bool in_link = false, in_skip = false;
    char cur_href[96] = "";

    for (int i = 0; body[i]; i++) {
        if (strncmp(body + i, "<style", 6) == 0 || strncmp(body + i, "<script", 7) == 0) in_skip = true;
        if (strncmp(body + i, "</style>", 8) == 0 || strncmp(body + i, "</script>", 9) == 0) {
            in_skip = false; while (body[i] && body[i] != '>') i++; continue;
        }
        if (in_skip) continue;

        if (body[i] == '<') {
            char tag[160]; int tp = 0;
            while (body[i] && body[i] != '>' && tp < 159) tag[tp++] = body[i++];
            tag[tp] = 0;

            if (strncmp(tag, "<h1", 3) == 0 || strncmp(tag, "<h2", 3) == 0) {
                cx = vx + 8; cy += 14 * scale; scale = base_scale + 1; style = 1; cur_col = 0xFF000080u;
            } else if (strncmp(tag, "</h1", 4) == 0 || strncmp(tag, "</h2", 4) == 0) {
                cx = vx + 8; cy += 15 * scale; scale = base_scale; style = 0; cur_col = fg_col;
            } else if (strncmp(tag, "<b", 2) == 0 || strncmp(tag, "<strong", 7) == 0) style = 1;
            else if (strncmp(tag, "</b", 3) == 0 || strncmp(tag, "</strong", 8) == 0) style = 0;
            else if (strncmp(tag, "<p", 2) == 0 || strncmp(tag, "<br", 3) == 0 || strncmp(tag, "</p", 3) == 0) {
                cx = vx + 8; cy += 14 * scale;
            } else if (strncmp(tag, "<li", 3) == 0) {
                cx = vx + 16; cy += 14 * scale;
                if (cy >= vy + 2 && cy + 10 <= vy + vh - 4) os_draw_string_styled(vx + 8, cy, "*", cur_col, scale, 1);
            } else if (strncmp(tag, "<hr", 3) == 0) {
                cx = vx + 8; cy += 8;
                if (cy >= vy + 2 && cy <= vy + vh - 4) gfx_fill_rect(vx + 8, cy, vw - 16, 1, 0xFF808080u);
                cy += 8;
            } else if (strncmp(tag, "<img", 4) == 0) {
                char src[48]; rhtml_extract_attr(tag, "src", src, sizeof(src));
                cx = vx + 8; cy += 6;
                cy += rhtml_draw_img(cx, cy, vy, vh, src);
            } else if (strncmp(tag, "<video", 6) == 0) {
                cx = vx + 8; cy += 6;
                cy += rhtml_draw_video(cx, cy, vy, vh, mx, my, clicked);
            } else if (strncmp(tag, "<a ", 3) == 0) {
                in_link = true; cur_col = 0xFF0000EEu;
                rhtml_extract_attr(tag, "href", cur_href, sizeof(cur_href));
            } else if (strncmp(tag, "</a", 3) == 0) {
                in_link = false; cur_col = fg_col; cur_href[0] = 0;
            }
            char st_attr[64]; rhtml_extract_attr(tag, "style", st_attr, sizeof(st_attr));
            const char *cp = strstr(st_attr, "color:");
            if (cp) cur_col = rhtml_parse_color(cp + 6, cur_col);
            continue;
        }

        char ch = body[i];
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
        int cw_px = 8 * scale;
        if (cx + cw_px > vx + vw - 8) { cx = vx + 8; cy += 13 * scale; }
        if (cy >= vy + 2 && cy + 10 * scale <= vy + vh - 2) {
            char s2[2] = { ch, 0 };
            os_draw_string_styled(cx, cy, s2, cur_col, scale, style);
            if (in_link) {
                gfx_fill_rect(cx, cy + 9 * scale, cw_px, 1, 0xFF0000EEu);
                if (cur_href[0] && mx >= cx - 2 && mx <= cx + cw_px + 2 && my >= cy - 2 && my <= cy + 13 * scale) g_rhtml_link_hover = true;
                if (clicked && cur_href[0] && mx >= cx && mx < cx + cw_px && my >= cy && my < cy + 12 * scale)
                    if (out_href) strncpy(out_href, cur_href, (size_t)max_href - 1);
            }
        }
        cx += cw_px;
    }
}
#endif
