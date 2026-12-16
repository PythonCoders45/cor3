#include "disk.h"
#include "sched.h"
#include "gfx.h"
#include "sound.h"
#include "ramfs.h"
#include "shell.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef struct { int hot_x, hot_y; uint8_t pixels[256]; } os_cursor_t;
extern const os_cursor_t cursor_arrow;
extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_cursor(int mouse_x, int mouse_y, const os_cursor_t *cur);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void os_draw_wallpaper(int width, int height, int theme);
extern void os_play_sfx(int id);
extern void gfx_present(void);
extern void input_mouse_poll(int *x, int *y, uint8_t *buttons);
extern bool net_driver_init(void);
extern bool net_ping_ip(const uint8_t target_ip[4], int timeout_ms);
extern const uint8_t icon_network[256], icon_user[256], icon_key[256];
#define icon_lock icon_key
#define FONT_NORMAL 0
#define FONT_BOLD 1
static void os_hash_passcode(const char *plain, char out_hex[20]) {
    uint64_t h = 0xcbf29ce484222325ULL;
    const char *salt = "RetroOS-Salt-2026:";
    for (int i = 0; salt[i]; i++) { h ^= (uint8_t)salt[i]; h *= 0x100000001b3ULL; }
    for (int i = 0; plain[i]; i++) { h ^= (uint8_t)plain[i]; h *= 0x100000001b3ULL; }
    const char *hex = "0123456789ABCDEF";
    for (int i = 0; i < 16; i++) out_hex[i] = hex[(h >> ((15 - i) * 4)) & 0xF];
    out_hex[16] = 0;
}

typedef struct { char username[24]; char password[24]; char pc_name[24]; int net_mode; int theme; } os_sys_cfg_t;
os_sys_cfg_t g_sys = { "Admin", "1234", "RETRO-OS", 0, 0 };

static void auth_sleep(uint32_t ms) { for (volatile uint32_t i = 0; i < ms * 800; i++) __asm__ volatile("nop"); }

static bool auth_pt_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

void auth_bevel_raised(int x, int y, int w, int h) {
    gfx_fill_rect(x, y, w, h, 0xFFC0C0C0);
    gfx_fill_rect(x, y, w, 2, 0xFFFFFFFF);
    gfx_fill_rect(x, y, 2, h, 0xFFFFFFFF);
    gfx_fill_rect(x, y + h - 2, w, 2, 0xFF404040);
    gfx_fill_rect(x + w - 2, y, 2, h, 0xFF404040);
}

void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg) {
    gfx_fill_rect(x, y, w, h, bg);
    gfx_fill_rect(x, y, w, 2, 0xFF404040);
    gfx_fill_rect(x, y, 2, h, 0xFF404040);
    gfx_fill_rect(x, y + h - 2, w, 2, 0xFFFFFFFF);
    gfx_fill_rect(x + w - 2, y, 2, h, 0xFFFFFFFF);
}

void auth_button(int x, int y, int w, int h, const char *label, bool hover) {
    auth_bevel_raised(x, y, w, h);
    if (hover) gfx_fill_rect(x + 2, y + 2, w - 4, h - 4, 0xFFD8D8D8);
    int tx = x + (w - (int)strlen(label) * 8) / 2;
    os_draw_string_styled(tx, y + (h - 8) / 2, label, 0xFF000000, 1, FONT_BOLD);
}

void auth_win_frame(int x, int y, int w, int h, const char *title, const uint8_t *icon) {
    auth_bevel_raised(x, y, w, h);
    gfx_fill_rect(x + 4, y + 4, w - 8, 20, 0xFF000080);
    if (icon) os_draw_icon(x + 6, y + 6, icon, 1);
    os_draw_string_styled(x + 26, y + 10, title, 0xFFFFFFFF, 1, FONT_BOLD);
}

void os_save_system_files(void) {
    char sys_txt[320];
    sys_txt[0] = 0;
    strcat(sys_txt, "USER=");     strcat(sys_txt, g_sys.username); strcat(sys_txt, "\n");
    char ph[20]; os_hash_passcode(g_sys.password, ph);
    strcat(sys_txt, "PASS_HASH="); strcat(sys_txt, ph); strcat(sys_txt, "\n");
    strcat(sys_txt, "PC_NAME=");  strcat(sys_txt, g_sys.pc_name);  strcat(sys_txt, "\n");
    strcat(sys_txt, "THEME=");    strcat(sys_txt, g_sys.theme ? "MEADOW_BLISS\n" : "CLASSIC_TEAL\n");
    strcat(sys_txt, "NETWORK=");  strcat(sys_txt, g_sys.net_mode == 0 ? "ETHERNET\n" : (g_sys.net_mode == 1 ? "DIALUP\n" : "OFFLINE\n"));
    ramfs_write("system/system.txt", sys_txt, strlen(sys_txt));

    char info_txt[420];
    info_txt[0] = 0;
    strcat(info_txt, "=== RETRO OS  SYSTEM INFO ===\n");
    strcat(info_txt, "Kernel Size : ~330 KB (Smaller than 1993 DOOM)\n");
    strcat(info_txt, "Display     : 1024x768 32-bit Double-Buffered\n");
    strcat(info_txt, "Audio Engine: MP1/MP2/MP3/OGG/WAV + FM Synth\n");
    strcat(info_txt, "Filesystem  : In-Memory RamFS (system.txt)\n");
    strcat(info_txt, "Owner       : "); strcat(info_txt, g_sys.username); strcat(info_txt, "\n");
    strcat(info_txt, "Machine     : "); strcat(info_txt, g_sys.pc_name);  strcat(info_txt, "\n");
    ramfs_write("system/os_info.txt", info_txt, strlen(info_txt));
    /* fast ramfs */
}

bool os_load_system_file(void) {
    char buf[320];
    if (disk_is_present()) disk_load_ramfs();
    int n = ramfs_read("system/system.txt", buf, sizeof(buf) - 1);
    if (n <= 0) return false;
    buf[n] = 0;

    char *p = strstr(buf, "USER=");
    if (p) {
        p += 5; int i = 0;
        while (p[i] && p[i] != '\n' && i < 23) { g_sys.username[i] = p[i]; i++; }
        g_sys.username[i] = 0;
    }
    p = strstr(buf, "PASS_HASH=");
    if (p) {
        p += 10; int i = 0;
        while (p[i] && p[i] != '\n' && i < 16) { g_sys.password[i] = p[i]; i++; }
        g_sys.password[i] = 0;
    } else if ((p = strstr(buf, "PASSCODE=")) != 0) {
        p += 9; char tmp[24]; int i = 0;
        while (p[i] && p[i] != '\n' && i < 23) { tmp[i] = p[i]; i++; }
        tmp[i] = 0;
        os_hash_passcode(tmp, g_sys.password);
    } else {
        os_hash_passcode("1234", g_sys.password);
    }
    p = strstr(buf, "PC_NAME=");
    if (p) {
        p += 8; int i = 0;
        while (p[i] && p[i] != '\n' && i < 23) { g_sys.pc_name[i] = p[i]; i++; }
        g_sys.pc_name[i] = 0;
    }
    g_sys.theme = (strstr(buf, "MEADOW_BLISS") != NULL) ? 1 : 0;
    return true;
}

static void read_text_box(int x, int y, int w, char *buf, int max_len, const char *def_val, bool mask) {
    int len = 0;
    buf[0] = 0;
    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);

        auth_bevel_sunken(x, y, w, 22, 0xFFFFFFFF);
        char disp[28];
        for (int i = 0; i < len; i++) disp[i] = mask ? '*' : buf[i];
        disp[len] = 0;

        os_draw_string_styled(x + 6, y + 7, disp, 0xFF000000, 1, FONT_NORMAL);
        os_draw_string_styled(x + 6 + len * 8, y + 7, "_", 0xFF000080, 1, FONT_BOLD);
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();

        char c = kgetc();
        if (c == '\r' || c == '\n') {
            os_play_sfx(6);
            if (len == 0) strcpy(buf, def_val);
            return;
        } else if ((c == 8 || c == 127) && len > 0) {
            buf[--len] = 0;
        } else if (c >= 32 && c < 127 && len < max_len - 1) {
            buf[len++] = c;
            buf[len] = 0;
        }
    }
}

void os_run_setup_wizard(void) {
    int wx = (GFX_WIDTH - 460) / 2;
    int wy = (GFX_HEIGHT - 300) / 2;
    uint8_t prev_b = 0;

    // Step 1: Internet Connection
    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool clicked = (btn & 1) && !(prev_b & 1);
        prev_b = btn;

        os_draw_wallpaper(GFX_WIDTH, GFX_HEIGHT, 0);
        auth_win_frame(wx, wy, 460, 300, "Setup Wizard (1/3) - Internet Connection", icon_network);
        os_draw_icon(wx + 18, wy + 44, icon_network, 2);
        os_draw_string_styled(wx + 62, wy + 48, "Click your network connection:", 0xFF000000, 1, FONT_BOLD);

        const char *opts[3] = {
            "High-Speed Ethernet (RTL8139 / Virtual)",
            "56k Dial-Up Modem (Classic Audio)",
            "Offline Mode (Local RamFS Only)"
        };
        int chosen = -1;
        for (int i = 0; i < 3; i++) {
            int by = wy + 80 + i * 40;
            bool hov = auth_pt_in(mx, my, wx + 62, by, 360, 32);
            auth_button(wx + 62, by, 360, 32, opts[i], hov);
            if (clicked && hov) chosen = i;
        }
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();

        if (chosen >= 0) {
            g_sys.net_mode = chosen;
            os_play_sfx(6);
            if (chosen == 0) {
                uint8_t gw[4] = {10, 0, 2, 2};
                net_driver_init();
                net_ping_ip(gw, 100);
            } else if (chosen == 1) {
                os_play_sfx(13);
            }
            break;
        }
        auth_sleep(10);
    }

    // Step 2: Account, Password & Computer Name
    os_draw_wallpaper(GFX_WIDTH, GFX_HEIGHT, 0);
    auth_win_frame(wx, wy, 460, 300, "Setup Wizard (2/3) - Account & Passcode", icon_user);
    os_draw_icon(wx + 18, wy + 44, icon_user, 2);
    os_draw_string_styled(wx + 62, wy + 44, "Username (Press Enter):", 0xFF000000, 1, FONT_BOLD);
    read_text_box(wx + 62, wy + 60, 330, g_sys.username, 24, "Retro", false);

    os_draw_string_styled(wx + 62, wy + 94, "Set Passcode (Press Enter, default 1234):", 0xFF000000, 1, FONT_BOLD);
    char raw_pw[24] = ""; read_text_box(wx + 62, wy + 110, 330, raw_pw, 24, "1234", true); os_hash_passcode(raw_pw, g_sys.password);

    os_draw_string_styled(wx + 62, wy + 144, "Computer Name (Press Enter):", 0xFF000000, 1, FONT_BOLD);
    read_text_box(wx + 62, wy + 160, 330, g_sys.pc_name, 24, "RETRO-OS", false);

    // Step 3: Theme Selection (Immediately draws on first loop iteration!)
    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool clicked = (btn & 1) && !(prev_b & 1);
        prev_b = btn;

        os_draw_wallpaper(GFX_WIDTH, GFX_HEIGHT, 0);
        auth_win_frame(wx, wy, 460, 300, "Setup Wizard (3/3) - Choose Theme", icon_user);
        os_draw_string_styled(wx + 62, wy + 64, "Click a Theme to Save system.txt & Finish:", 0xFF000000, 1, FONT_BOLD);

        bool h1 = auth_pt_in(mx, my, wx + 62, wy + 104, 160, 38);
        bool h2 = auth_pt_in(mx, my, wx + 240, wy + 104, 160, 38);
        auth_button(wx + 62, wy + 104, 160, 38, "Classic Teal", h1);
        auth_button(wx + 240, wy + 104, 160, 38, "Meadow Bliss", h2);
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();

        int k3 = kbd_getc_nonblock(); if ((clicked && (h1 || h2)) || k3 == 49 || k3 == 50 || k3 == 10 || k3 == 13) { if (k3 == 50) h2 = true;
            g_sys.theme = h2 ? 1 : 0;
            break;
        }
        auth_sleep(10);
    }

    os_save_system_files();
    os_play_sfx(10);
}

void os_run_login_screen(void) {
    int lx = (GFX_WIDTH - 380) / 2;
    int ly = (GFX_HEIGHT - 190) / 2;
    char attempt[24] = "";
    int len = 0;
    bool wrong = false;

    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);

        os_draw_wallpaper(GFX_WIDTH, GFX_HEIGHT, g_sys.theme);
        auth_win_frame(lx, ly, 380, 190, "Welcome to Retro OS - Log On", icon_lock);
        os_draw_icon(lx + 18, ly + 44, icon_key, 2);

        os_draw_string_styled(lx + 62, ly + 46, "User:", 0xFF000000, 1, FONT_BOLD);
        os_draw_string_styled(lx + 114, ly + 46, g_sys.username, 0xFF000080, 1, FONT_BOLD);
        os_draw_string_styled(lx + 62, ly + 72, "Enter Passcode:", 0xFF000000, 1, FONT_BOLD);

        auth_bevel_sunken(lx + 62, ly + 90, 270, 22, 0xFFFFFFFF);
        char stars[28];

        for (int i = 0; i < len; i++) stars[i] = '*';
        stars[len] = 0;
        os_draw_string_styled(lx + 68, ly + 97, stars, 0xFF000000, 1, FONT_NORMAL);
        os_draw_string_styled(lx + 68 + len * 8, ly + 97, "_", 0xFF000080, 1, FONT_BOLD);
        if (wrong) {
            os_draw_string_styled(lx + 62, ly + 122, "Wrong passcode! Check system.txt", 0xFFCC0000, 1, FONT_BOLD);
        } else {
            os_draw_string_styled(lx + 62, ly + 122, "Type passcode and press Enter...", 0xFF404040, 1, FONT_NORMAL);
        }
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();
        char c = kgetc();
        if (c == '\r' || c == '\n') {
            char att_h[20]; os_hash_passcode(attempt, att_h); if (strcmp(att_h, g_sys.password) == 0 || strcmp(attempt, g_sys.password) == 0) {
                os_draw_string_styled(lx + 62, ly + 148, "Access Granted! Loading Desktop...", 0xFF008000, 1, FONT_BOLD); gfx_present();
                return;
            } else {
                wrong = true;
            len = 0;
            attempt[0] = 0;
            os_play_sfx(2);
        }
    } else if ((c == 8 || c == 127) && len > 0) {
        attempt[--len] = 0;
    } else if (c >= 32 && c < 127 && len < 23) {
        attempt[len++] = c;
        attempt[len] = 0;
    }
}
}

// Modal "Change Passcode" Security Window triggered from Control Panel -> Settings
bool os_run_change_passcode_dialog(char *out_msg, int max_msg) {
    int dx = (GFX_WIDTH - 340) / 2, dy = (GFX_HEIGHT - 206) / 2;
    char u_buf[24] = "", old_p[24] = "", new_p[24] = "";
    int focus = 0; // 0 = Username, 1 = Current Passcode, 2 = New Passcode
    uint8_t prev_b = 1;
    os_play_sfx(6);

    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool clicked = (btn & 1) && !(prev_b & 1);
        prev_b = btn;

        int kch = kbd_getc_nonblock();
        if (kch == 27) { os_play_sfx(8); return false; }
        if (kch == 9)  { focus = (focus + 1) % 3; os_play_sfx(6); }

        char *cur_f = (focus == 0) ? u_buf : ((focus == 1) ? old_p : new_p);
        int flen = (int)strlen(cur_f);
        if ((kch == 8 || kch == 127) && flen > 0) cur_f[flen - 1] = 0;
        else if (kch >= 32 && kch < 127 && flen < 20) { cur_f[flen] = (char)kch; cur_f[flen + 1] = 0; }

        auth_win_frame(dx, dy, 340, 206, "Change Passcode - Security", icon_key);

        const char *lbls[3] = { "Username:", "Current Passcode:", "New Passcode:" };
        for (int f = 0; f < 3; f++) {
            int fy = dy + 34 + f * 42;
            os_draw_string_styled(dx + 14, fy, lbls[f], 0xFF000000, 1, FONT_BOLD);
            auth_bevel_sunken(dx + 14, fy + 13, 312, 20, 0xFFFFFFFF);
            if (clicked && auth_pt_in(mx, my, dx + 14, fy + 13, 312, 20)) { focus = f; os_play_sfx(6); }

            char disp[24] = "";
            if (f == 0) strcpy(disp, u_buf);
            else {
                int sl = (int)strlen(f == 1 ? old_p : new_p);
                for (int s = 0; s < sl; s++) disp[s] = '*';
                disp[sl] = 0;
            }
            os_draw_string_styled(dx + 20, fy + 19, disp, 0xFF000000, 1, FONT_NORMAL);
            if (focus == f) {
                os_draw_string_styled(dx + 20 + (int)strlen(disp) * 8, fy + 19, "_", 0xFF000080, 1, FONT_BOLD);
            }
        }

        bool h_ok = auth_pt_in(mx, my, dx + 148, dy + 168, 86, 26);
        bool h_ca = auth_pt_in(mx, my, dx + 242, dy + 168, 86, 26);
        auth_button(dx + 148, dy + 168, 86, 26, "Update", h_ok);
        auth_button(dx + 242, dy + 168, 86, 26, "Cancel", h_ca);

        uint32_t cs[256];
        for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
            if (mx+c < GFX_WIDTH && my+r < GFX_HEIGHT) cs[r*16+c] = gfx_get_pixel(mx+c, my+r);
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();
        for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
            if (mx+c < GFX_WIDTH && my+r < GFX_HEIGHT) gfx_put_pixel(mx+c, my+r, cs[r*16+c]);

        if ((clicked && h_ok) || kch == 13 || kch == 10) {
            char old_h[20]; os_hash_passcode(old_p, old_h);
            if (strcmp(u_buf, g_sys.username) != 0 || (strcmp(old_h, g_sys.password) != 0 && strcmp(old_p, g_sys.password) != 0)) {
                if (out_msg) strncpy(out_msg, "Wrong Username or Passcode!", (size_t)max_msg - 1);
                os_play_sfx(2);
                return false;
            }
            if (strlen(new_p) == 0) {
                if (out_msg) strncpy(out_msg, "New passcode cannot be empty!", (size_t)max_msg - 1);
                os_play_sfx(2);
                return false;
            }
            os_hash_passcode(new_p, g_sys.password);
            os_save_system_files();
            if (out_msg) strncpy(out_msg, "Passcode updated & saved!", (size_t)max_msg - 1);
            os_play_sfx(4);
            return true;
        }
        if (clicked && h_ca) { os_play_sfx(8); return false; }
        auth_sleep(10);
    }
}
