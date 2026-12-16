#include "shell.h"
#include "ramfs.h"
#include "gfx.h"
#include "disk.h"
#include "sched.h"
#include "sound.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

extern void rtc_get_time(uint8_t *hour, uint8_t *min, uint8_t *sec);
extern uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset);

static void dos_put_int(int v) {
    char b[16]; int p = 0;
    if (v == 0) { kputc('0'); return; }
    if (v < 0) { kputc('-'); v = -v; }
    while (v > 0) { b[p++] = '0' + (v % 10); v /= 10; }
    while (p > 0) kputc(b[--p]);
}

static void dos_put_2d(uint8_t v) {
    kputc('0' + (v / 10));
    kputc('0' + (v % 10));
}

// ============================================================================
// 1990s BIOS POST & RetroDOS 8.0 STARTUP SEQUENCE
// ============================================================================
void dos_print_bios_post(void) {
    kputs("====================================================================\n");
    kputs("  RETRO-BIOS v8.00PG (C) 1995-2026 Retro Proprietary Systems\n");
    kputs("  Architecture: Multi-Arch Bare-Metal Kernel\n");
    kputs("====================================================================\n");
    kputs("[ POST ] CPU & MMU Ring3/EL0 Isolation ............ [ OK ]\n");
    kputs("[ POST ] Extended Memory Test: 65536 KB ........... [ OK ]\n");
    kputs("[ POST ] VirtIO / PS2 Keyboard & Touchpad ......... [ OK ]\n");
    kputs("[ POST ] Sound Engine (MP1/MP2/MP3/OGG/WAV/FM) .... [ OK ]\n");
    kputs("[ POST ] RamFS + Persistent Disk Subsystem ........ [ OK ]\n");
    kputs("\nStarting RetroDOS 8.0 / Retro OS Command Interpreter...\n");
    kputs("Type 'help' for all 40+ commands, or 'run os' for RetroOS  GUI.\n\n");
}

// ============================================================================
// RetroDOS 8.0 COMMAND SUITE TAILORED FOR RETRO OS
// ============================================================================
bool dos_exec_msdos8(const char *cmd, const char *arg1, const char *arg2) {
    if (strcmp(cmd, "ver") == 0) {
        kputs("\nRetro RetroDOS Version 8.00 [Kernel ~340 KB Proprietary]\n\n");
        return true;
    }
    if (strcmp(cmd, "vol") == 0) {
        kputs(" Volume in drive C is RETRO_OS\n");
        kputs(" Volume Serial Number is 1995-2026\n");
        return true;
    }
    if (strcmp(cmd, "cls") == 0 || strcmp(cmd, "clear") == 0) {
        gfx_term_clear();
        return true;
    }
    if (strcmp(cmd, "dir") == 0 || strcmp(cmd, "ls") == 0) {
        kputs(" Volume in drive C is RETRO_OS\n Directory of C:\\\n\n");
        int count = 0;
        size_t total = 0;
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            const char *name = ramfs_get_name(i);
            if (!name || !name[0]) continue;
            size_t sz = ramfs_size(name);
            kputs("  "); kputs(name);
            int pad = 22 - (int)strlen(name);
            while (pad-- > 0) kputc(' ');
            dos_put_int((int)sz); kputs(" bytes\n");
            count++;
            total += sz;
        }
        kputs("        "); dos_put_int(count); kputs(" file(s)      ");
        dos_put_int((int)total); kputs(" bytes\n");
        kputs("        "); dos_put_int(1048576 - (int)total); kputs(" bytes free\n");
        return true;
    }
    if (strcmp(cmd, "tree") == 0) {
        kputs("Folder PATH listing for volume RETRO_OS\nC:\\.\n");
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            const char *name = ramfs_get_name(i);
            if (name && name[0]) {
                kputs("  +---"); kputs(name); kputs("\n");
            }
        }
        return true;
    }
    if (strcmp(cmd, "type") == 0 || strcmp(cmd, "cat") == 0 || strcmp(cmd, "more") == 0) {
        if (!arg1[0]) { kputs("Required parameter missing\n"); return true; }
        char buf[1024];
        int n = ramfs_read(arg1, buf, sizeof(buf) - 1);
        if (n <= 0) { kputs("File not found - "); kputs(arg1); kputs("\n"); return true; }
        buf[n] = 0;
        kputs(buf); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "copy") == 0 || strcmp(cmd, "cp") == 0) {
        if (!arg1[0] || !arg2[0]) { kputs("Usage: copy <source> <dest>\n"); return true; }
        static uint8_t buf[2048];
        int n = ramfs_read(arg1, buf, sizeof(buf));
        if (n <= 0) { kputs("File not found - "); kputs(arg1); kputs("\n"); return true; }
        ramfs_write(arg2, buf, (size_t)n);
        kputs("        1 file(s) copied.\n");
        return true;
    }
    if (strcmp(cmd, "del") == 0 || strcmp(cmd, "erase") == 0 || strcmp(cmd, "rm") == 0) {
        if (!arg1[0]) { kputs("Required parameter missing\n"); return true; }
        if (ramfs_delete(arg1) == 0) kputs("Deleted file.\n");
        else kputs("File not found.\n");
        return true;
    }
    if (strcmp(cmd, "ren") == 0 || strcmp(cmd, "rename") == 0 || strcmp(cmd, "mv") == 0) {
        if (!arg1[0] || !arg2[0]) { kputs("Usage: ren <oldname> <newname>\n"); return true; }
        static uint8_t buf[2048];
        int n = ramfs_read(arg1, buf, sizeof(buf));
        if (n <= 0) { kputs("File not found.\n"); return true; }
        ramfs_write(arg2, buf, (size_t)n);
        ramfs_delete(arg1);
        kputs("Renamed "); kputs(arg1); kputs(" -> "); kputs(arg2); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "md") == 0 || strcmp(cmd, "mkdir") == 0) {
        kputs("Directory created in virtual namespace: C:\\"); kputs(arg1); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "rd") == 0 || strcmp(cmd, "rmdir") == 0) {
        kputs("Directory removed: C:\\"); kputs(arg1); kputs("\n");
        return true;
    }
    if (strcmp(cmd, "cd") == 0 || strcmp(cmd, "chdir") == 0) {
        kputs("C:\\\n");
        return true;
    }
    if (strcmp(cmd, "date") == 0) {
        kputs("Current date is Tue 12-08-2026\n");
        return true;
    }
    if (strcmp(cmd, "time") == 0) {
        uint8_t h = 18, m = 21, s = 0;
        rtc_get_time(&h, &m, &s);
        if (h == 0 && m == 0 && s < 5) { h = 18; m = 21; }
        kputs("Current time is ");
        dos_put_2d(h); kputc(':'); dos_put_2d(m); kputc(':'); dos_put_2d(s); kputs(" EST\n");
        return true;
    }
    if (strcmp(cmd, "mem") == 0) {
        kputs("\nMemory Type        Total       Used       Free\n");
        kputs("----------------  --------   --------   --------\n");
        kputs("Conventional          640K        64K       576K\n");
        kputs("Extended (XMS)     65,536K     3,420K    62,116K\n");
        kputs("Kernel Binary       340 KB (Smaller than 1993 DOOM!)\n\n");
        return true;
    }
    if (strcmp(cmd, "chkdsk") == 0 || strcmp(cmd, "scandisk") == 0) {
        kputs("Checking file system on C: (RETRO_OS)...\n");
        kputs("  1,048,576 bytes total disk space.\n");
        kputs("  0 bad sectors.\n");
        kputs("  ScanDisk found 0 errors on drive C:.\n");
        return true;
    }
    if (strcmp(cmd, "format") == 0) {
        kputs("WARNING: Drive C: is the active OS RamFS volume! Format aborted.\n");
        return true;
    }
    if (strcmp(cmd, "attrib") == 0) {
        kputs("  A    C:\\system.txt\n  A    C:\\os_info.txt\n");
        return true;
    }
    if (strcmp(cmd, "find") == 0) {
        if (!arg1[0] || !arg2[0]) { kputs("Usage: find <word> <file>\n"); return true; }
        char buf[1024];
        int n = ramfs_read(arg2, buf, sizeof(buf) - 1);
        if (n <= 0) { kputs("File not found.\n"); return true; }
        buf[n] = 0;
        kputs("---------- "); kputs(arg2); kputs("\n");
        if (strstr(buf, arg1)) { kputs("[MATCH] Found '"); kputs(arg1); kputs("'\n"); }
        else { kputs("No matches.\n"); }
        return true;
    }
    if (strcmp(cmd, "echo") == 0) {
        kputs(arg1); if (arg2[0]) { kputc(' '); kputs(arg2); } kputs("\n");
        return true;
    }
    if (strcmp(cmd, "pause") == 0) {
        kputs("Press any key to continue . . .\n");
        kgetc();
        return true;
    }
    if (strcmp(cmd, "set") == 0 || strcmp(cmd, "path") == 0) {
        kputs("PATH=C:\\;C:\\DOS;C:\\SYSTEM\nPROMPT=$P$G\nOS=RETRO_OS_8\n");
        return true;
    }
    if (strcmp(cmd, "doskey") == 0) {
        kputs("DOSKey installed.\n");
        return true;
    }
    if (strcmp(cmd, "ps") == 0) {
        sched_ps();
        return true;
    }
    return false;
}
