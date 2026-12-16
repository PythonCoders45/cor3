#ifndef KERNEL_RAMFS_H
#define KERNEL_RAMFS_H

#include <stddef.h>
#include <stdint.h>

#define RAMFS_MAX_FILES   64
#define RAMFS_MAX_NAME    48

void   ramfs_init(void);
int    ramfs_write(const char *name, const void *data, size_t size);
int    ramfs_read(const char *name, void *out_buf, size_t max_len);
int    ramfs_delete(const char *name);
size_t ramfs_size(const char *name);
void   ramfs_list(void);
const char *ramfs_get_name(int index);

#endif
