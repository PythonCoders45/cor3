#include "ramfs.h"
#include "mm.h"
#include "setup.h"
#include <string.h>

typedef struct {
    int     used;
    char    name[RAMFS_MAX_NAME];
    uint8_t *data;
    size_t  size;
} ramfs_file_t;

static ramfs_file_t files[RAMFS_MAX_FILES];

static int find_file(const char *name) {
    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        if (files[i].used && strcmp(files[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int ramfs_write(const char *name, const void *data, size_t size) {
    if (!name || !name) return -1;

    int idx = find_file(name);
    if (idx < 0) {
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            if (!files[i].used) {
                idx = i;
                break;
            }
        }
        if (idx < 0) return -1; /* Filesystem full */
        files[idx].used = 1;
        strncpy(files[idx].name, name, RAMFS_MAX_NAME - 1);
        files[idx].name[RAMFS_MAX_NAME - 1] = '\0';
        files[idx].data = NULL;
        files[idx].size = 0;
    }

    if (files[idx].data) {
        kfree(files[idx].data);
        files[idx].data = NULL;
    }

    if (size > 0) {
        files[idx].data = (uint8_t *)kmalloc(size + 1);
        if (!files[idx].data) {
            files[idx].used = 0;
            return -1;
        }
        memcpy(files[idx].data, data, size);
        files[idx].data[size] = '\0';
    }
    files[idx].size = size;
    return (int)size;
}

int ramfs_read(const char *name, void *out_buf, size_t max_len) {
    int idx = find_file(name);
    if (idx < 0) return -1;
    size_t to_copy = files[idx].size < max_len ? files[idx].size : max_len;
    if (to_copy > 0 && files[idx].data) {
        memcpy(out_buf, files[idx].data, to_copy);
    }
    return (int)to_copy;
}

int ramfs_delete(const char *name) {
    int idx = find_file(name);
    if (idx < 0) return -1;
    if (files[idx].data) kfree(files[idx].data);
    files[idx].data = NULL;
    files[idx].size = 0;
    files[idx].used = 0;
    return 0;
}

size_t ramfs_size(const char *name) {
    int idx = find_file(name);
    if (idx < 0) return 0;
    return files[idx].size;
}

void ramfs_list(void) {
    int count = 0;
    kprintf("  SIZE (BYTES)  FILENAME\n");
    kprintf("  ------------  --------------------------------\n");
    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        if (files[i].used) {
            kprintf("  %-12zu  %s\n", files[i].size, files[i].name);
            count++;
        }
    }
    kprintf("  Total: %d file(s)\n", count);
}

void ramfs_init(void) {
    memset(files, 0, sizeof(files));

    const char *readme =
        "Welcome to your custom multi-CPU bare-metal OS!\n"
        "This file is stored dynamically inside ramfs in physical RAM.\n";
    ramfs_write("readme.txt", readme, strlen(readme));

    const char *sysinfo =
        "Architecture: AArch64 (Multi-CPU Kernel Base)\n"
        "Subsystems: PMM + Coalescing Heap + GICv2 100Hz Timer + Round-Robin Scheduler + RamFS\n";
    ramfs_write("sysinfo.txt", sysinfo, strlen(sysinfo));
}

const char *ramfs_get_name(int index) {
    if (index < 0 || index >= RAMFS_MAX_FILES || !files[index].used) return NULL;
    return files[index].name;
}
