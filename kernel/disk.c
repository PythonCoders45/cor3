#include "disk.h"
#include "mm.h"
#include "ramfs.h"
#include "setup.h"
#include <string.h>

static int disk_ready = 0;

int disk_is_present(void) { return disk_ready; }

#if defined(__aarch64__) || defined(__riscv)

#if defined(__aarch64__)
#define VIRTIO_MMIO_BASE 0x0A000000ULL
#define VIRTIO_MMIO_STEP 0x200ULL
#else
#define VIRTIO_MMIO_BASE 0x10001000ULL
#define VIRTIO_MMIO_STEP 0x1000ULL
#endif

#define REG32(base, off) (*(volatile uint32_t *)((base) + (off)))

struct virtq_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed));

struct virtq_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[8];
} __attribute__((packed));

struct virtq_used_elem {
    uint32_t id;
    uint32_t len;
} __attribute__((packed));

struct virtq_used {
    uint16_t flags;
    uint16_t idx;
    struct virtq_used_elem ring[8];
} __attribute__((packed));

struct virtio_blk_req {
    uint32_t type;
    uint32_t reserved;
    uint64_t sector;
} __attribute__((packed));

static uintptr_t blk_base = 0;
static struct virtq_desc  *vq_desc  = NULL;
static struct virtq_avail *vq_avail = NULL;
static struct virtq_used  *vq_used  = NULL;
static uint16_t last_used_idx = 0;

int disk_init(void) {
    for (int i = 0; i < 32; i++) {
        uintptr_t base = VIRTIO_MMIO_BASE + (i * VIRTIO_MMIO_STEP);
        uint32_t magic = REG32(base, 0x000);
        uint32_t dev_id = REG32(base, 0x008);
        if (magic == 0x74726976 && dev_id == 2) {
            blk_base = base;
            break;
        }
    }
    if (!blk_base) return -1;

    uint32_t version = REG32(blk_base, 0x004);
    REG32(blk_base, 0x070) = 0;
    REG32(blk_base, 0x070) = 1 | 2;

    if (version == 1) {
        REG32(blk_base, 0x028) = 4096;
    }

    REG32(blk_base, 0x030) = 0;
    uint32_t max_q = REG32(blk_base, 0x034);
    if (max_q == 0) return -1;
    REG32(blk_base, 0x038) = 8;

    uint8_t *qmem = (uint8_t *)pmm_alloc_page();
    if (!qmem) return -1;
    pmm_alloc_page();

    vq_desc  = (struct virtq_desc  *)qmem;
    vq_avail = (struct virtq_avail *)(qmem + 128);
    vq_used  = (struct virtq_used  *)(qmem + 4096);

    if (version == 1) {
        REG32(blk_base, 0x03C) = 4096;
        REG32(blk_base, 0x040) = (uint32_t)((uintptr_t)qmem >> 12);
    } else {
        REG32(blk_base, 0x080) = (uint32_t)(uintptr_t)vq_desc;
        REG32(blk_base, 0x084) = (uint32_t)((uintptr_t)vq_desc >> 32);
        REG32(blk_base, 0x090) = (uint32_t)(uintptr_t)vq_avail;
        REG32(blk_base, 0x094) = (uint32_t)((uintptr_t)vq_avail >> 32);
        REG32(blk_base, 0x0A0) = (uint32_t)(uintptr_t)vq_used;
        REG32(blk_base, 0x0A4) = (uint32_t)((uintptr_t)vq_used >> 32);
        REG32(blk_base, 0x044) = 1;
    }

    REG32(blk_base, 0x070) |= 4 | 8;
    disk_ready = 1;
    return 0;
}

static int virtio_rw(uint32_t lba, void *buf, int write) {
    if (!disk_ready) return -1;

    static struct virtio_blk_req req;
    static volatile uint8_t status;

    req.type     = write ? 1 : 0;
    req.reserved = 0;
    req.sector   = lba;
    status       = 0xFF;

    vq_desc[0].addr  = (uint64_t)(uintptr_t)&req;
    vq_desc[0].len   = sizeof(req);
    vq_desc[0].flags = 1;
    vq_desc[0].next  = 1;

    vq_desc[1].addr  = (uint64_t)(uintptr_t)buf;
    vq_desc[1].len   = 512;
    vq_desc[1].flags = (write ? 0 : 2) | 1;
    vq_desc[1].next  = 2;

    vq_desc[2].addr  = (uint64_t)(uintptr_t)&status;
    vq_desc[2].len   = 1;
    vq_desc[2].flags = 2;
    vq_desc[2].next  = 0;

    vq_avail->ring[vq_avail->idx % 8] = 0;
    __asm__ volatile ("dsb sy" ::: "memory");
    vq_avail->idx++;
    __asm__ volatile ("dsb sy" ::: "memory");

    REG32(blk_base, 0x050) = 0;

    while (vq_used->idx == last_used_idx) {
        __asm__ volatile ("nop");
    }
    last_used_idx = vq_used->idx;
    return (status == 0) ? 0 : -1;
}

int disk_read_sector(uint32_t lba, void *buf)        { return virtio_rw(lba, buf, 0); }
int disk_write_sector(uint32_t lba, const void *buf) { return virtio_rw(lba, (void *)buf, 1); }

#elif defined(__x86_64__)

static inline void outb(uint16_t p, uint8_t v)  { __asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p)           { uint8_t r; __asm__ volatile ("inb %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline uint16_t inw(uint16_t p)          { uint16_t r; __asm__ volatile ("inw %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void outw(uint16_t p, uint16_t v) { __asm__ volatile ("outw %0, %1" : : "a"(v), "Nd"(p)); }

int disk_init(void) {
    outb(0x1F6, 0xA0);
    if (inb(0x1F7) == 0xFF) return -1;
    disk_ready = 1;
    return 0;
}

static void ata_wait(void) {
    while (inb(0x1F7) & 0x80);
}

int disk_read_sector(uint32_t lba, void *buf) {
    if (!disk_ready) return -1;
    ata_wait();
    outb(0x1F6, 0xE0 | ((lba >> 24) & 0x0F));
    outb(0x1F2, 1);
    outb(0x1F3, lba & 0xFF);
    outb(0x1F4, (lba >> 8) & 0xFF);
    outb(0x1F5, (lba >> 16) & 0xFF);
    outb(0x1F7, 0x20);
    ata_wait();
    uint16_t *w = (uint16_t *)buf;
    for (int i = 0; i < 256; i++) w[i] = inw(0x1F0);
    return 0;
}

int disk_write_sector(uint32_t lba, const void *buf) {
    if (!disk_ready) return -1;
    ata_wait();
    outb(0x1F6, 0xE0 | ((lba >> 24) & 0x0F));
    outb(0x1F2, 1);
    outb(0x1F3, lba & 0xFF);
    outb(0x1F4, (lba >> 8) & 0xFF);
    outb(0x1F5, (lba >> 16) & 0xFF);
    outb(0x1F7, 0x30);
    ata_wait();
    const uint16_t *w = (const uint16_t *)buf;
    for (int i = 0; i < 256; i++) outw(0x1F0, w[i]);
    outb(0x1F7, 0xE7);
    ata_wait();
    return 0;
}

#else
int disk_init(void) { return -1; }
int disk_read_sector(uint32_t lba, void *buf) { (void)lba; (void)buf; return -1; }
int disk_write_sector(uint32_t lba, const void *buf) { (void)lba; (void)buf; return -1; }
#endif

#define DISKFS_MAGIC 0x4F534653U

typedef struct {
    uint32_t magic;
    uint32_t file_count;
} __attribute__((packed)) diskfs_superblock_t;

typedef struct {
    char     name[48];
    uint32_t size;
    uint32_t start_sector;
} __attribute__((packed)) diskfs_entry_t;

int disk_save_ramfs(void) {
    if (!disk_ready) return -1;

    uint8_t sector[512];
    memset(sector, 0, 512);

    diskfs_superblock_t *sb = (diskfs_superblock_t *)sector;
    sb->magic = DISKFS_MAGIC;
    sb->file_count = 0;

    diskfs_entry_t *entries = (diskfs_entry_t *)(sector + sizeof(diskfs_superblock_t));
    uint32_t next_sector = 2;

    for (int i = 0; i < RAMFS_MAX_FILES && sb->file_count < 8; i++) {
        const char *fname = ramfs_get_name(i);
        if (!fname) continue;

        size_t fsz = ramfs_size(fname);
        uint8_t *fbuf = (uint8_t *)kmalloc(fsz + 512);
        ramfs_read(fname, fbuf, fsz);

        uint32_t num_sectors = (uint32_t)((fsz + 511) / 512);
        if (num_sectors == 0) num_sectors = 1;

        for (uint32_t s = 0; s < num_sectors; s++) {
            disk_write_sector(next_sector + s, fbuf + (s * 512));
        }

        strncpy(entries[sb->file_count].name, fname, 47);
        entries[sb->file_count].name[47] = '\0';
        entries[sb->file_count].size = (uint32_t)fsz;
        entries[sb->file_count].start_sector = next_sector;

        next_sector += num_sectors;
        sb->file_count++;
        kfree(fbuf);
    }

    return disk_write_sector(0, sector);
}

int disk_load_ramfs(void) {
    if (!disk_ready) return -1;

    uint8_t sector[512];
    if (disk_read_sector(0, sector) < 0) return -1;

    diskfs_superblock_t *sb = (diskfs_superblock_t *)sector;
    if (sb->magic != DISKFS_MAGIC) return -1;

    diskfs_entry_t *entries = (diskfs_entry_t *)(sector + sizeof(diskfs_superblock_t));
    int loaded = 0;

    for (uint32_t i = 0; i < sb->file_count && i < 8; i++) {
        uint32_t fsz = entries[i].size;
        uint32_t num_sectors = (fsz + 511) / 512;
        if (num_sectors == 0) num_sectors = 1;

        uint8_t *fbuf = (uint8_t *)kmalloc(num_sectors * 512 + 1);
        for (uint32_t s = 0; s < num_sectors; s++) {
            disk_read_sector(entries[i].start_sector + s, fbuf + (s * 512));
        }
        ramfs_write(entries[i].name, fbuf, fsz);
        kfree(fbuf);
        loaded++;
    }
    return loaded;
}
