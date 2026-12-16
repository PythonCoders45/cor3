#include "shell.h"
#include "ramfs.h"
#include "gfx.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void cmd_run_os(void);

static void dx_put_int(int v) {
    char b[16]; int p = 0;
    if (v == 0) { kputc('0'); return; }
    if (v < 0) { kputc('-'); v = -v; }
    while (v > 0) { b[p++] = '0' + (v % 10); v /= 10; }
    while (p > 0) kputc(b[--p]);
}

bool dos_exec_extra(const char *line) {
    char cmd[32], a1[48], a2[64];
    cmd[0] = a1[0] = a2[0] = 0;
    while (*line == ' ') line++;
    int i = 0; while (*line && *line != ' ' && i < 31) cmd[i++] = *line++; cmd[i] = 0;
    while (*line == ' ') line++;
    i = 0; while (*line && *line != ' ' && i < 47) a1[i++] = *line++; a1[i] = 0;
    while (*line == ' ') line++;
    i = 0; while (*line && i < 63) a2[i++] = *line++; a2[i] = 0;

    if (!cmd[0]) return false;

    if (strcmp(cmd, "rem") == 0) return true; // Batch comment
    if (strcmp(cmd, "win") == 0) { cmd_run_os(); return true; } // Classic RetroDOS 'win' alias!

    if (strcmp(cmd, "label") == 0) {
        kputs("Volume in drive C: is "); kputs(a1[0] ? a1 : "RETRO_OS"); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "xcopy") == 0 || strcmp(cmd, "move") == 0) {
        if (!a1[0] || !a2[0]) { kputs("Usage: xcopy/move <src> <dst>\n"); return true; }
        static uint8_t buf[2048];
        int n = ramfs_read(a1, buf, sizeof(buf));
        if (n <= 0) { kputs("File not found.\n"); return true; }
        ramfs_write(a2, buf, (size_t)n);
        if (strcmp(cmd, "move") == 0) ramfs_delete(a1);
        kputs("        1 file(s) "); kputs(strcmp(cmd, "move") == 0 ? "moved.\n" : "copied.\n");
        return true;
    }
    if (strcmp(cmd, "fc") == 0) {
        if (!a1[0] || !a2[0]) { kputs("Usage: fc <file1> <file2>\n"); return true; }
        static uint8_t b1[1024], b2[1024];
        int n1 = ramfs_read(a1, b1, sizeof(b1));
        int n2 = ramfs_read(a2, b2, sizeof(b2));
        if (n1 <= 0 || n2 <= 0) { kputs("FC: cannot open file(s)\n"); return true; }
        if (n1 == n2 && memcmp(b1, b2, (size_t)n1) == 0) kputs("FC: no differences encountered\n");
        else kputs("FC: files differ in size or content\n");
        return true;
    }
    if (strcmp(cmd, "mode") == 0) {
        kputs("Status for device CON:\n  Columns=125  Lines=41  Display=1024x768x32\n");
        return true;
    }
    if (strcmp(cmd, "prompt") == 0) {
        kputs("Prompt updated: C:\\RETRO_OS>\n");
        return true;
    }
    if (strcmp(cmd, "choice") == 0) {
        kputs(a1[0] ? a1 : "Continue?"); kputs(" [Y,N]? ");
        char c = kgetc(); kputc(c); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "debug") == 0) {
        kputs("-r\nPC=0000000040080000  SP=0000000040100000  EL=1/Ring0  MODE=64BIT\n");
        return true;
    }
    if (strcmp(cmd, "calc") == 0) {
        if (!a1[0]) { kputs("Usage: calc 12+34 (supports +, -, *, /)\n"); return true; }
        int lhs = 0, rhs = 0; char op = 0; const char *p = a1;
        while (*p >= '0' && *p <= '9') lhs = lhs * 10 + (*p++ - '0');
        if (*p == '+' || *p == '-' || *p == '*' || *p == '/') op = *p++;
        while (*p >= '0' && *p <= '9') rhs = rhs * 10 + (*p++ - '0');
        int res = (op == '+') ? lhs + rhs : (op == '-') ? lhs - rhs : (op == '*') ? lhs * rhs : (op == '/' && rhs) ? lhs / rhs : lhs;
        kputs("= "); dx_put_int(res); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "reboot") == 0) {
        kputs("Rebooting system...\n");
#if defined(__x86_64__) || defined(__i386__)
        __asm__ volatile("outb %0, %1" :: "a"((uint8_t)0xFE), "Nd"((uint16_t)0x64));
#endif
        cmd_run_os();
        return true;
    }
    if (strcmp(cmd, "shutdown") == 0 || strcmp(cmd, "halt") == 0) {
        kputs("It is now safe to turn off your computer.\n");
        while (1) __asm__ volatile("nop");
    }
    return false;
}
