#include "printer.h"
#include "gfx.h"
#include "ramfs.h"
#include "disk.h"
#include "sound.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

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

#define FONT_NORMAL 0
#define FONT_BOLD   1


static int  g_print_jobs = 0;
static char g_last_job[48] = "None (Universal Printer Ready)";

void printer_init(void) { ramfs_write("printers/.dir", "DIR", 3); }
int printer_get_job_count(void) { return g_print_jobs; }
const char *printer_get_last_job(void) { return g_last_job; }

bool printer_print_document(const char *doc_title, const char *text, char *out_spool_path) {
    if (!text) return false;
    printer_init();
    static char page[4600];
    strcpy(page, "================================================\n");
    strcat(page, "  RETRO-OS UNIVERSAL PRINT DRIVER v1.0 (PCL/TXT)\n");
    strcat(page, "  Document: ");
    strncat(page, doc_title ? doc_title : "Untitled", 32);
    strcat(page, "\n================================================\n\n");
    strncat(page, text, sizeof(page) - strlen(page) - 64);
    strcat(page, "\n\n--- END OF PRINTED PAGE ---\n");

    g_print_jobs++;
    char fname[44] = "printers/print_";
    fname[15] = '0' + ((g_print_jobs / 10) % 10);
    fname[16] = '0' + (g_print_jobs % 10);
    fname[17] = 0;
    strcat(fname, ".txt");

    ramfs_write(fname, page, strlen(page));
    if (disk_is_present()) disk_save_ramfs();
    strcpy(g_last_job, fname);
    if (out_spool_path) strcpy(out_spool_path, fname);
    sound_beep(520.0, 45);
    sound_beep(780.0, 55);
    return true;
}

static bool pr_in(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

// Modal "Print" Dialog Window with Printer Icon, Driver Selector & Copies Counter
bool os_run_print_dialog(const char *doc_title, const char *text, char *out_spool_path) {
    int dx = (GFX_WIDTH - 340) / 2, dy = (GFX_HEIGHT - 178) / 2;
    const char *drivers[2] = { "Universal PCL/TXT Spooler", "LPT1 Parallel / Raw Port" };
    int drv_sel = 0, copies = 1;
    uint8_t prev_b = 1;
    os_play_sfx(6);

    while (1) {
        int mx = 0, my = 0; uint8_t btn = 0;
        input_mouse_poll(&mx, &my, &btn);
        bool clicked = (btn & 1) && !(prev_b & 1); prev_b = btn;
        int kch = kbd_getc_nonblock();
        if (kch == 27) { os_play_sfx(8); return false; }

        auth_bevel_raised(dx, dy, 340, 178);
        gfx_fill_rect(dx + 4, dy + 4, 332, 20, 0xFF000080);
        os_draw_icon(dx + 6, dy + 6, icon_printer, 1);
        os_draw_string_styled(dx + 26, dy + 10, "Print", 0xFFFFFFFF, 1, FONT_BOLD);

        // Printer Selection Row
        os_draw_icon(dx + 14, dy + 34, icon_printer, 2);
        os_draw_string_styled(dx + 54, dy + 34, "Printer:", 0xFF000000, 1, FONT_BOLD);
        auth_bevel_sunken(dx + 54, dy + 48, 208, 20, 0xFFFFFFFF);
        os_draw_string_styled(dx + 58, dy + 54, drivers[drv_sel], 0xFF000080, 1, FONT_NORMAL);
        bool h_drv = pr_in(mx, my, dx + 266, dy + 48, 60, 20);
        auth_button(dx + 266, dy + 48, 60, 20, "Switch", h_drv);
        if (clicked && h_drv) { drv_sel = 1 - drv_sel; os_play_sfx(6); }

        // Document & Copies Info
        os_draw_string_styled(dx + 14, dy + 78, "Document:", 0xFF000000, 1, FONT_BOLD);
        os_draw_string_styled(dx + 94, dy + 78, doc_title ? doc_title : "Untitled", 0xFF000000, 1, FONT_NORMAL);

        os_draw_string_styled(dx + 14, dy + 102, "Copies:", 0xFF000000, 1, FONT_BOLD);
        char cstr[4] = { (char)('0' + copies), 0 };
        auth_bevel_sunken(dx + 94, dy + 97, 32, 20, 0xFFFFFFFF);
        os_draw_string_styled(dx + 106, dy + 103, cstr, 0xFF000000, 1, FONT_BOLD);
        bool h_cp = pr_in(mx, my, dx + 130, dy + 97, 24, 20);
        auth_button(dx + 130, dy + 97, 24, 20, "+", h_cp);
        if (clicked && h_cp) { copies = (copies % 9) + 1; os_play_sfx(6); }

        bool h_prn = pr_in(mx, my, dx + 148, dy + 138, 86, 26);
        bool h_can = pr_in(mx, my, dx + 242, dy + 138, 86, 26);
        auth_button(dx + 148, dy + 138, 86, 26, "Print", h_prn);
        auth_button(dx + 242, dy + 138, 86, 26, "Cancel", h_can);

        uint32_t cs[256];
        for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
            if (mx+c < GFX_WIDTH && my+r < GFX_HEIGHT) cs[r*16+c] = gfx_get_pixel(mx+c, my+r);
        os_draw_cursor(mx, my, &cursor_arrow);
        gfx_present();
        for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
            if (mx+c < GFX_WIDTH && my+r < GFX_HEIGHT) gfx_put_pixel(mx+c, my+r, cs[r*16+c]);

        if ((clicked && h_prn) || kch == 13 || kch == 10) {
            bool ok = false;
            for (int i = 0; i < copies; i++)
                ok = printer_print_document(doc_title, text, out_spool_path);
            return ok;
        }
        if (clicked && h_can) { os_play_sfx(8); return false; }
        for (volatile uint32_t d = 0; d < 6000; d++) __asm__ volatile("nop");
    }
}
