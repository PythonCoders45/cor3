#include "setup.h"
#include "ramfs.h"
#include "disk.h"
#include "shell.h"
void idle_monitor_task(void) {
    while (1) sleep_ms(5000);
}
void kernel_main(void) {
    kernel_setup();
    ramfs_init();
    sound_create_demo_wav("demo.wav");
    if (sound_is_present()) sound_play_boot_chime();
    kprintf("==========================================================\n");
    kprintf("  Multi-CPU OS Online: UserMode + VirtIO Disk + RamFS     \n");
    kprintf("==========================================================\n");
    if (disk_is_present()) {
        int restored = disk_load_ramfs();
        if (restored > 0) {
            kprintf("[DISK] Restored %d persistent file(s) from disk.img!\n", restored);
        } else {
            kprintf("[DISK] VirtIO/ATA block device online (empty disk.img).\n");
        }
    }
    task_create("sys_monitor", idle_monitor_task);
    task_create("shell",       shell_task);
    while (1) sleep_ms(1000);
}
