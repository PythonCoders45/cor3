#ifndef KERNEL_DISK_H
#define KERNEL_DISK_H

#include <stdint.h>
#include <stddef.h>

int  disk_init(void);
int  disk_is_present(void);
int  disk_read_sector(uint32_t lba, void *buf);
int  disk_write_sector(uint32_t lba, const void *buf);

/* Persistent RamFS <-> Disk synchronization */
int  disk_save_ramfs(void);
int  disk_load_ramfs(void);

#endif
