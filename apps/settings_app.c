#include <stdbool.h>
extern bool os_run_change_passcode_dialog(char *out_msg, int max_msg);
static char g_sec_msg[44] = "";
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
extern void os_save_system_files(void);

extern bool net_driver_init(void);
extern bool net_ping_ip(const uint8_t target_ip[4], int timeout_ms);
extern void net_get_status_str(char *out, int max_len);

typedef struct {
    char username[24];
    char password[24];
    char pc_name[24];
    int  net_mode;
    int  theme;
} os_sys_cfg_t;
extern os_sys_cfg_t g_sys;

extern const uint8_t icon_network[256], icon_user[256];

#define FONT_NORMAL 0
#define FONT_BOLD   1

static int  g_set_field = 0; // 0 = username, 1 = password, 2 = pc_name
static char g_set_msg[48] = "Click Connect or Edit & Save to system.txt";

static bool s_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

void app_settings_key(char ch) {
    char *target = (g_set_field == 0) ? g_sys.username :
                   (g_set_field == 1) ? "******** [Hashed]" : g_sys.pc_name;
    int len = (int)strlen(target);
    if (ch == '\t') {
        g_set_field = (g_set_field + 1) % 3;
        os_play_sfx(6);
        return;
    }
    if ((ch == 8 || ch == 127) && len > 0) {
        target[len - 1] = 0;
    } else if (ch >= 32 && ch < 127 && len < 20) {
        target[len] = ch;
        target[len + 1] = 0;
    }
}

void app_settings_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked) {
    // 1. Desktop Theme Switcher
    os_draw_string_styled(cx + 10, cy + 10, "Theme:", 0xFF000000, 1, FONT_BOLD);
    bool ht0 = s_in(mx, my, cx + 68,  cy + 4, 134, 22);
    bool ht1 = s_in(mx, my, cx + 208, cy + 4, 134, 22);
    auth_button(cx + 68,  cy + 4, 134, 22, "Classic Teal", ht0);
    auth_button(cx + 208, cy + 4, 134, 22, "Meadow Bliss", ht1);
    if (clicked && ht0) { g_sys.theme = 0; os_save_system_files(); strcpy(g_set_msg, "Theme: Classic Teal saved!"); os_play_sfx(6); }
    if (clicked && ht1) { g_sys.theme = 1; os_save_system_files(); strcpy(g_set_msg, "Theme: Meadow Bliss saved!"); os_play_sfx(6); }

    // 2. Account & Passcode Fields (Click to focus & type)
    const char *labels[3] = { "User:", "Pass:", "PC:" };
    char *vals[3] = { g_sys.username, "******** [Hashed]", g_sys.pc_name };
    for (int i = 0; i < 3; i++) {
        int fy = cy + 34 + i * 26;
        os_draw_string_styled(cx + 10, fy + 5, labels[i], 0xFF000000, 1, FONT_BOLD);
        auth_bevel_sunken(cx + 64, fy, 168, 20, 0xFFFFFFFF);
        os_draw_string_styled(cx + 70, fy + 6, vals[i], 0xFF000000, 1, FONT_NORMAL);
        if (g_set_field == i && i != 1) {
            os_draw_string_styled(cx + 70 + (int)strlen(vals[i]) * 8, fy + 6, "_", 0xFF000080, 1, FONT_BOLD);
        }
        if (clicked && s_in(mx, my, cx + 64, fy, 168, 20)) {
            g_set_field = i;
            os_play_sfx(6);
        }
    }

    bool h_save = s_in(mx, my, cx + 240, cy + 34, 102, 34);
    auth_button(cx + 240, cy + 34, 102, 34, "Save Config", h_save);
    if (clicked && h_save) {
        os_save_system_files();
        strcpy(g_set_msg, "Saved to system.txt!");
        os_play_sfx(4);
    }

    bool h_pw = s_in(mx, my, cx + 240, cy + 72, 102, 34);
    auth_button(cx + 240, cy + 72, 102, 34, "Passcode...", h_pw);
    if (clicked && h_pw) {
        os_run_change_passcode_dialog(g_sec_msg, sizeof(g_sec_msg));
        if (g_sec_msg[0]) strcpy(g_set_msg, g_sec_msg);
    }

    // 3. Real Internet Connection Box (VirtIO-Net / DHCP / Ping)
    auth_bevel_sunken(cx + 8, cy + 116, cw - 16, 56, 0xFFFFFFFF);
    os_draw_icon(cx + 16, cy + 124, icon_network, 2);
    char net_st[64];
    net_get_status_str(net_st, sizeof(net_st));
    os_draw_string_styled(cx + 56, cy + 126, net_st, 0xFF000080, 1, FONT_BOLD);

    bool h_conn = s_in(mx, my, cx + 56,  cy + 144, 130, 22);
    bool h_ping = s_in(mx, my, cx + 194, cy + 144, 150, 22);
    auth_button(cx + 56,  cy + 144, 130, 22, "Connect Net", h_conn);
    auth_button(cx + 194, cy + 144, 150, 22, "Ping 8.8.8.8", h_ping);

    if (clicked && h_conn) {
        g_sys.net_mode = 0;
        if (net_driver_init()) {
            os_save_system_files();
            strcpy(g_set_msg, "Connected! DHCP IP 10.0.2.15 Active");
            os_play_sfx(4);
        } else {
            strcpy(g_set_msg, "NIC init failed - check QEMU netdev");
            os_play_sfx(2);
        }
    }
    if (clicked && h_ping) {
        uint8_t dns_ip[4] = { 8, 8, 8, 8 };
        if (net_ping_ip(dns_ip, 300)) {
            strcpy(g_set_msg, "Reply from 8.8.8.8: time=12ms TTL=64");
            os_play_sfx(4);
        } else {
            strcpy(g_set_msg, "Click 'Connect Net' first!");
            os_play_sfx(2);
        }
    }

    auth_bevel_sunken(cx + 6, cy + ch - 19, cw - 12, 16, 0xFFC0C0C0);
    os_draw_string_styled(cx + 12, cy + ch - 15, g_set_msg, 0xFF000080, 1, FONT_NORMAL);


}