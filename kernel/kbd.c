#include "kbd.h"
#include "mm.h"
#include <stdint.h>
#include <stddef.h>

static int shift_held = 0;

static const char evdev_normal[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
    'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0, 'a','s',
    'd','f','g','h','j','k','l',';','\'','`',  0, '\\','z','x','c','v',
    'b','n','m',',','.','/',  0, '*',  0, ' ',  0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0, '-',  0,   0,   0, '+',  0
};

static const char evdev_shift[128] = {
    0,  27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
    'Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0, 'A','S',
    'D','F','G','H','J','K','L',':','"','~',  0, '|','Z','X','C','V',
    'B','N','M','<','>','?',  0, '*',  0, ' ',  0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0, '-',  0,   0,   0, '+',  0
};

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
    uint16_t ring[16];
} __attribute__((packed));

struct virtq_used_elem {
    uint32_t id;
    uint32_t len;
} __attribute__((packed));

struct virtq_used {
    uint16_t flags;
    uint16_t idx;
    struct virtq_used_elem ring[16];
} __attribute__((packed));

struct virtio_input_event {
    uint16_t type;
    uint16_t code;
    uint32_t value;
} __attribute__((packed));

static uintptr_t kbd_base = 0;
static struct virtq_desc  *vq_desc  = NULL;
static struct virtq_avail *vq_avail = NULL;
static struct virtq_used  *vq_used  = NULL;
static struct virtio_input_event *ev_bufs = NULL;
static uint16_t last_used_idx = 0;

int kbd_init(void) {
    for (int i = 0; i < 32; i++) {
        uintptr_t base = VIRTIO_MMIO_BASE + (i * VIRTIO_MMIO_STEP);
        uint32_t magic  = REG32(base, 0x000);
        uint32_t dev_id = REG32(base, 0x008);
        if (magic == 0x74726976 && dev_id == 18) {
            volatile uint8_t *cfg = (volatile uint8_t *)(base + 0x100);
            cfg[0] = 0x11; /* VIRTIO_INPUT_CFG_EV_BITS */
            cfg[1] = 0x01; /* EV_KEY */
            __asm__ volatile("dsb sy" ::: "memory");
            uint8_t sz = cfg[2];
            if (sz >= 4 && (cfg[8 + (30 / 8)] & (1 << (30 % 8)))) {
                kbd_base = base;
                break;
            }
        }
    }
    if (!kbd_base) return -1;

    uint32_t version = REG32(kbd_base, 0x004);
    REG32(kbd_base, 0x070) = 0;
    REG32(kbd_base, 0x070) = 1 | 2; /* ACKNOWLEDGE | DRIVER */

    if (version == 1) {
        REG32(kbd_base, 0x028) = 4096; /* GuestPageSize for legacy v1 */
    } else {
        /* Negotiate v2 features cleanly */
        REG32(kbd_base, 0x014) = 0;
        uint32_t f0 = REG32(kbd_base, 0x010);
        REG32(kbd_base, 0x024) = 0;
        REG32(kbd_base, 0x020) = f0;

        REG32(kbd_base, 0x014) = 1;
        uint32_t f1 = REG32(kbd_base, 0x010);
        REG32(kbd_base, 0x024) = 1;
        REG32(kbd_base, 0x020) = f1;

        REG32(kbd_base, 0x070) |= 8; /* FEATURES_OK */
    }

    REG32(kbd_base, 0x030) = 0; /* QueueSel = 0 (eventq) */
    if (REG32(kbd_base, 0x034) == 0) return -1;
    REG32(kbd_base, 0x038) = 16;

    uint8_t *mem = (uint8_t *)pmm_alloc_page();
    if (!mem) return -1;
    pmm_alloc_page();

    vq_desc  = (struct virtq_desc  *)mem;
    vq_avail = (struct virtq_avail *)(mem + 256);
    vq_used  = (struct virtq_used  *)(mem + 4096);
    ev_bufs  = (struct virtio_input_event *)(mem + 512);

    if (version == 1) {
        REG32(kbd_base, 0x03C) = 4096;
        REG32(kbd_base, 0x040) = (uint32_t)((uintptr_t)mem >> 12);
    } else {
        REG32(kbd_base, 0x080) = (uint32_t)(uintptr_t)vq_desc;
        REG32(kbd_base, 0x084) = (uint32_t)((uintptr_t)vq_desc >> 32);
        REG32(kbd_base, 0x090) = (uint32_t)(uintptr_t)vq_avail;
        REG32(kbd_base, 0x094) = (uint32_t)((uintptr_t)vq_avail >> 32);
        REG32(kbd_base, 0x0A0) = (uint32_t)(uintptr_t)vq_used;
        REG32(kbd_base, 0x0A4) = (uint32_t)((uintptr_t)vq_used >> 32);
        REG32(kbd_base, 0x044) = 1;
    }

    REG32(kbd_base, 0x070) |= 4; /* DRIVER_OK */

    for (uint16_t i = 0; i < 16; i++) {
        (vq_desc + i)->addr  = (uint64_t)(uintptr_t)(ev_bufs + i);
        (vq_desc + i)->len   = sizeof(struct virtio_input_event);
        (vq_desc + i)->flags = 2;
        (vq_desc + i)->next  = 0;
        vq_avail->ring[i]    = i;
    }
    __asm__ volatile ("dsb sy" ::: "memory");
    vq_avail->idx = 16;
    __asm__ volatile ("dsb sy" ::: "memory");
    REG32(kbd_base, 0x050) = 0;

    return 0;
}

int kbd_getc_nonblock(void) {
    if (!kbd_base) return -1;

    while (last_used_idx != vq_used->idx) {
        uint16_t desc_id = vq_used->ring[last_used_idx % 16].id & 0x0F;
        last_used_idx++;

        struct virtio_input_event ev = *(ev_bufs + desc_id);

        vq_avail->ring[vq_avail->idx % 16] = desc_id;
        __asm__ volatile ("dsb sy" ::: "memory");
        vq_avail->idx++;
        __asm__ volatile ("dsb sy" ::: "memory");
        REG32(kbd_base, 0x050) = 0;

        if (ev.type == 1) {
            if (ev.code == 42 || ev.code == 54) {
                shift_held = (ev.value != 0) ? 1 : 0;
            } else if (ev.value == 1 || ev.value == 2) {
                if (ev.code < 128) {
                    char ch = shift_held ? evdev_shift[ev.code] : evdev_normal[ev.code];
                    if (ch != 0) return (int)(unsigned char)ch;
                }
            }
        }
    }
    return -1;
}

#elif defined(__x86_64__) || defined(__i386__)
static inline uint8_t inb(uint16_t p) { uint8_t r; __asm__ volatile ("inb %1, %0" : "=a"(r) : "Nd"(p)); return r; }
int kbd_init(void) { return 0; }
int kbd_getc_nonblock(void) {
    if ((inb(0x64) & 0x01) == 0) return -1;
    uint8_t sc = inb(0x60);
    if (sc == 0x2A || sc == 0x36) { shift_held = 1; return -1; }
    if (sc == 0xAA || sc == 0xB6) { shift_held = 0; return -1; }
    if (sc & 0x80) return -1;
    if (sc < 128) {
        char ch = shift_held ? evdev_shift[sc] : evdev_normal[sc];
        if (ch != 0) return (int)(unsigned char)ch;
    }
    return -1;
}
#else
int kbd_init(void) { return -1; }
int kbd_getc_nonblock(void) { return -1; }
#endif
