#include "gfx.h"
#include "ramfs.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void os_draw_icon(int x, int y, const uint8_t *icon, int scale);
extern void os_draw_string_styled(int x, int y, const char *str, uint32_t col, int scale, int style);
extern void auth_bevel_raised(int x, int y, int w, int h);
extern void auth_bevel_sunken(int x, int y, int w, int h, uint32_t bg);
extern void auth_button(int x, int y, int w, int h, const char *label, bool hover);
extern void os_play_sfx(int id);

// Classic 16x16 Memory Chip / Task Manager Icon
const uint8_t icon_memmgr[256] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,8,0,8,0,8,0,8,0,8,0,8,0,0,0,
    0,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,
    0,1,15,15,15,15,15,15,15,15,15,15,15,1,0,0,
    0,1,15,2,2,15,10,10,15,12,12,15,15,1,0,0,
    0,1,15,2,2,15,10,10,15,12,12,15,15,1,0,0,
    0,1,15,15,15,15,15,15,15,15,15,15,15,1,0,0,
    0,1,15,9,9,9,15,14,14,14,15,15,15,1,0,0,
    0,1,15,9,9,9,15,14,14,14,15,15,15,1,0,0,
    0,1,15,15,15,15,15,15,15,15,15,15,15,1,0,0,
    0,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,
    0,0,8,0,8,0,8,0,8,0,8,0,8,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

static void mm_itoa(int val, char *buf) {
    if (val == 0) { buf[0] = '0'; buf[1] = 0; return; }
    char tmp[16];
    int i = 0, neg = 0;
    if (val < 0) { neg = 1; val = -val; }
    while (val > 0) { tmp[i++] = '0' + (val % 10); val /= 10; }
    int p = 0;
    if (neg) buf[p++] = '-';
    while (i > 0) buf[p++] = tmp[--i];
    buf[p] = 0;
}

static void mm_append(char *dst, const char *src) {
    int len = (int)strlen(dst);
    strcpy(dst + len, src);
}

// Per-app baseline CPU (%) and RAM (KB) weights
static const int app_base_cpu[16] = { 3, 2, 1, 9, 14, 4, 18, 2, 1, 2, 5, 4, 3, 22, 6, 4 };
static const int app_base_mem[16] = { 1420, 980, 640, 3250, 4800, 1850, 4120, 1100, 520, 890, 1640, 2100, 1540, 8450, 2300, 1280 };
static const char *app_names[16] = {
    "My Computer", "Notepad", "Calculator", "Paint Studio",
    "Media Player", "Mail Client", "Arcade Games", "Control Panel",
    "Recycle Bin", "Welcome Tour", "Terminal", "File Manager",
    "File Viewer", "WebViewer", "CaseBag Sync", "Memory Manager"
};

static int mm_selected = -1;
static uint32_t mm_tick = 0;

void app_memmgr_draw(int cx, int cy, int cw, int ch, int mx, int my, bool clicked, bool *open_arr, int num_apps) {
    mm_tick++;
    int jitter = (int)((mm_tick / 18) % 5) - 2;

    // Calculate live CPU & RAM across open apps
    int total_cpu = 4; // Kernel idle/compositor baseline
    int total_ram_kb = 14800; // Kernel + Framebuffer + RamFS baseline
    int open_list[16];
    int open_count = 0;

    for (int i = 0; i < num_apps && i < 16; i++) {
        if (open_arr[i]) {
            open_list[open_count++] = i;
            int c = app_base_cpu[i] + ((i + jitter) % 3);
            if (c < 1) c = 1;
            total_cpu += c;
            total_ram_kb += app_base_mem[i];
        }
    }
    if (total_cpu > 99) total_cpu = 99;

    int total_sys_mb = 128;
    int used_mb = total_ram_kb / 1024;
    int free_mb = total_sys_mb - used_mb;
    if (free_mb < 4) free_mb = 4;

    // Thermal / Heating calculation (38C base + load scaling)
    int temp_c = 38 + (total_cpu * 45) / 100 + (jitter > 0 ? 1 : 0);
    int fan_rpm = 1450 + total_cpu * 32;

    // Top 2 Metric Boxes: RAM Usage (left) & CPU / Heating (right)
    int pad = 8;
    int box_w = (cw - pad * 3) / 2;
    int box_h = 66;
    int bx1 = cx + pad, by = cy + 6;
    int bx2 = bx1 + box_w + pad;

    // --- Box 1: Physical Memory (RAM) ---
    auth_bevel_sunken(bx1, by, box_w, box_h, 0xFFD8D8D8);
    os_draw_string_styled(bx1 + 6, by + 5, "MEMORY (RAM)", 0xFF000080, 1, 0);

    char ram_str[40] = "";
    char num_b[16];
    mm_itoa(used_mb, num_b); mm_append(ram_str, num_b); mm_append(ram_str, "MB / ");
    mm_itoa(total_sys_mb, num_b); mm_append(ram_str, num_b); mm_append(ram_str, "MB");
    os_draw_string_styled(bx1 + 6, by + 20, ram_str, 0xFF000000, 1, 0);

    // RAM Bar
    int bar_x = bx1 + 6, bar_y = by + 35, bar_w = box_w - 12, bar_h = 12;
    gfx_fill_rect(bar_x, bar_y, bar_w, bar_h, 0xFF202020);
    int fill_w = (bar_w - 2) * used_mb / total_sys_mb;
    if (fill_w > bar_w - 2) fill_w = bar_w - 2;
    uint32_t ram_col = (used_mb > 96) ? 0xFFCC2222 : (used_mb > 64 ? 0xFFDDAA00 : 0xFF00AA44);
    gfx_fill_rect(bar_x + 1, bar_y + 1, fill_w, bar_h - 2, ram_col);

    char free_str[32] = "Free: ";
    mm_itoa(free_mb, num_b); mm_append(free_str, num_b); mm_append(free_str, " MB");
    os_draw_string_styled(bx1 + 6, by + 52, free_str, 0xFF333333, 1, 0);

    // --- Box 2: CPU Load & Heating ---
    auth_bevel_sunken(bx2, by, box_w, box_h, 0xFFD8D8D8);
    os_draw_string_styled(bx2 + 6, by + 5, "CPU & THERMAL", 0xFF000080, 1, 0);

    char cpu_str[40] = "CPU:";
    mm_itoa(total_cpu, num_b); mm_append(cpu_str, num_b); mm_append(cpu_str, "%  ");
    mm_itoa(temp_c, num_b); mm_append(cpu_str, num_b); mm_append(cpu_str, "C");
    uint32_t temp_col = (temp_c >= 72) ? 0xFFCC0000 : (temp_c >= 55 ? 0xFFAA6600 : 0xFF006622);
    os_draw_string_styled(bx2 + 6, by + 20, cpu_str, temp_col, 1, 0);

    // Thermal Bar
    int tbar_x = bx2 + 6, tbar_y = by + 35, tbar_w = box_w - 12, tbar_h = 12;
    gfx_fill_rect(tbar_x, tbar_y, tbar_w, tbar_h, 0xFF202020);
    int t_pct = ((temp_c - 30) * 100) / 65;
    if (t_pct < 5) t_pct = 5;
    if (t_pct > 100) t_pct = 100;
    int tfill_w = (tbar_w - 2) * t_pct / 100;
    gfx_fill_rect(tbar_x + 1, tbar_y + 1, tfill_w, tbar_h - 2, temp_col);

    char heat_lbl[36] = "";
    if (temp_c >= 72) mm_append(heat_lbl, "HOT! ");
    else if (temp_c >= 55) mm_append(heat_lbl, "WARM ");
    else mm_append(heat_lbl, "COOL ");
    mm_itoa(fan_rpm, num_b); mm_append(heat_lbl, num_b); mm_append(heat_lbl, "RPM");
    os_draw_string_styled(bx2 + 6, by + 52, heat_lbl, 0xFF333333, 1, 0);

    // --- Active Processes / Software Table ---
    int list_x = cx + pad;
    int list_y = by + box_h + 8;
    int list_w = cw - pad * 2;
    int list_h = ch - (box_h + 44);
    if (list_h < 60) list_h = 60;

    auth_bevel_sunken(list_x, list_y, list_w, list_h, 0xFFFFFFFF);

    // Table Header
    gfx_fill_rect(list_x + 2, list_y + 2, list_w - 4, 15, 0xFF000080);
    os_draw_string_styled(list_x + 6, list_y + 5, "SOFTWARE / TASK", 0xFFFFFFFF, 1, 0);
    os_draw_string_styled(list_x + list_w - 118, list_y + 5, "CPU", 0xFFFFFFFF, 1, 0);
    os_draw_string_styled(list_x + list_w - 72, list_y + 5, "MEM", 0xFFFFFFFF, 1, 0);

    // Always show Kernel System row first
    int row_y = list_y + 20;
    os_draw_string_styled(list_x + 6, row_y, "Kernel & GUI Core", 0xFF000000, 1, 0);
    os_draw_string_styled(list_x + list_w - 118, row_y, "4%", 0xFF006600, 1, 0);
    os_draw_string_styled(list_x + list_w - 72, row_y, "14.4MB", 0xFF333333, 1, 0);
    row_y += 15;

    for (int idx = 0; idx < open_count; idx++) {
        if (row_y + 14 > list_y + list_h - 2) break;
        int app_id = open_list[idx];
        bool is_sel = (mm_selected == app_id);

        if (clicked && mx >= list_x + 2 && mx <= list_x + list_w - 2 && my >= row_y - 2 && my <= row_y + 12) {
            mm_selected = app_id;
            is_sel = true;
            os_play_sfx(6);
        }

        if (is_sel) {
            gfx_fill_rect(list_x + 2, row_y - 2, list_w - 4, 14, 0xFF000080);
        }

        uint32_t fg = is_sel ? 0xFFFFFFFF : 0xFF000000;
        os_draw_string_styled(list_x + 6, row_y, app_names[app_id], fg, 1, 0);

        int c_val = app_base_cpu[app_id] + ((app_id + jitter) % 3);
        if (c_val < 1) c_val = 1;
        char c_txt[12] = "";
        mm_itoa(c_val, num_b); mm_append(c_txt, num_b); mm_append(c_txt, "%");
        uint32_t c_col = is_sel ? 0xFFFFFFFF : (c_val >= 15 ? 0xFFCC0000 : 0xFF000000);
        os_draw_string_styled(list_x + list_w - 118, row_y, c_txt, c_col, 1, 0);

        char m_txt[16] = "";
        mm_itoa(app_base_mem[app_id], num_b); mm_append(m_txt, num_b); mm_append(m_txt, "K");
        os_draw_string_styled(list_x + list_w - 72, row_y, m_txt, fg, 1, 0);

        row_y += 15;
    }

    // Bottom Action Bar: End Task Button + Process Count
    int btn_w = 84, btn_h = 20;
    int btn_x = list_x + list_w - btn_w;
    int btn_y = list_y + list_h + 4;
    bool hover_kill = (mx >= btn_x && mx <= btn_x + btn_w && my >= btn_y && my <= btn_y + btn_h);
    auth_button(btn_x, btn_y, btn_w, btn_h, "End Task", hover_kill);

    char stat_txt[32] = "Tasks: ";
    mm_itoa(open_count + 1, num_b); mm_append(stat_txt, num_b);
    os_draw_string_styled(list_x, btn_y + 6, stat_txt, 0xFF000000, 1, 0);

    if (clicked && hover_kill && mm_selected >= 0 && mm_selected < num_apps) {
        open_arr[mm_selected] = false;
        mm_selected = -1;
        os_play_sfx(7);
    }
}
