#include "gfx.h"
#include <stdint.h>
#include <stdbool.h>

extern void ps2_mouse_init(int screen_w, int screen_h);
extern void ps2_mouse_get_state(int *x, int *y, uint8_t *buttons);

// ============================================================================
// UNIVERSAL VIRTIO-TABLET / TOUCHPAD & MOUSE DRIVER (ARM64, RISC-V, x86_64)
// ============================================================================
#define VIRTIO_MAGIC 0x74726976u

typedef struct __attribute__((packed)) {
    uint16_t type;
    uint16_t code;
    uint32_t value;
} virtio_input_event_t;

typedef struct __attribute__((packed)) {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} vring_desc_t;

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[16];
} vring_avail_t;

typedef struct __attribute__((packed)) {
    uint32_t id;
    uint32_t len;
} vring_used_elem_t;

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t idx;
    vring_used_elem_t ring[16];
} vring_used_t;

static volatile uint32_t *g_vio_base = 0;
static uint8_t g_vring_mem[8192] __attribute__((aligned(4096)));
static virtio_input_event_t g_events[16] __attribute__((aligned(16)));
static vring_desc_t  *g_desc  = 0;
static vring_avail_t *g_avail = 0;
static vring_used_t  *g_used  = 0;
static uint16_t g_last_used = 0;

static int g_cur_x = GFX_WIDTH / 2;
static int g_cur_y = GFX_HEIGHT / 2;
static uint8_t g_cur_btn = 0;

static inline uint32_t mmio_r32(volatile uint32_t *base, uint32_t off) {
    return base[off >> 2];
}
static inline void mmio_w32(volatile uint32_t *base, uint32_t off, uint32_t v) {
    base[off >> 2] = v;
}

static bool probe_virtio_tablet(uintptr_t start, uintptr_t stride, int count) {
    for (int i = 0; i < count; i++) {
        volatile uint32_t *b = (volatile uint32_t *)(start + (uintptr_t)i * stride);
        if (mmio_r32(b, 0x000) != VIRTIO_MAGIC) continue;
        if (mmio_r32(b, 0x008) != 18) continue; // Device ID 18 = VirtIO Input

        // Check if this input device supports EV_ABS (touchpad/tablet) or EV_REL (mouse)
        volatile uint8_t *cfg = (volatile uint8_t *)b + 0x100;
        cfg[0] = 0x11; // VIRTIO_INPUT_CFG_EV_BITS
        cfg[1] = 0x03; // EV_ABS
        __asm__ volatile("dmb sy" ::: "memory");
        uint8_t abs_sz = cfg[2];

        cfg[0] = 0x11;
        cfg[1] = 0x02; // EV_REL
        __asm__ volatile("dmb sy" ::: "memory");
        uint8_t rel_sz = cfg[2];

        if (abs_sz == 0 && rel_sz == 0) continue; // Skip keyboard, pick mouse/tablet!

        g_vio_base = b;
        uint32_t ver = mmio_r32(b, 0x004);
        mmio_w32(b, 0x070, 0); // Reset
        mmio_w32(b, 0x070, 1 | 2); // ACKNOWLEDGE | DRIVER

        if (ver == 1) {
            mmio_w32(b, 0x028, 4096); // Guest page size
        } else {
            mmio_w32(b, 0x070, 1 | 2 | 8); // FEATURES_OK
        }

        mmio_w32(b, 0x030, 0); // Queue 0 (eventq)
        g_desc  = (vring_desc_t  *)g_vring_mem;
        g_avail = (vring_avail_t *)(g_vring_mem + 256);
        g_used  = (vring_used_t  *)(g_vring_mem + 4096);

        for (int q = 0; q < 16; q++) {
            g_desc[q].addr  = (uint64_t)(uintptr_t)&g_events[q];
            g_desc[q].len   = sizeof(virtio_input_event_t);
            g_desc[q].flags = 2; // WRITE
            g_desc[q].next  = 0;
            g_avail->ring[q] = (uint16_t)q;
        }
        g_avail->idx = 16;
        g_last_used = 0;

        if (ver == 1) {
            mmio_w32(b, 0x038, 16);
            mmio_w32(b, 0x03C, 4096);
            mmio_w32(b, 0x040, (uint32_t)((uintptr_t)g_vring_mem >> 12));
        } else {
            mmio_w32(b, 0x038, 16);
            mmio_w32(b, 0x080, (uint32_t)(uintptr_t)g_desc);
            mmio_w32(b, 0x084, (uint32_t)((uint64_t)(uintptr_t)g_desc >> 32));
            mmio_w32(b, 0x090, (uint32_t)(uintptr_t)g_avail);
            mmio_w32(b, 0x094, (uint32_t)((uint64_t)(uintptr_t)g_avail >> 32));
            mmio_w32(b, 0x0A0, (uint32_t)(uintptr_t)g_used);
            mmio_w32(b, 0x0A4, (uint32_t)((uint64_t)(uintptr_t)g_used >> 32));
            mmio_w32(b, 0x044, 1); // QueueReady
        }

        mmio_w32(b, 0x070, 1 | 2 | 4 | 8); // DRIVER_OK
        mmio_w32(b, 0x050, 0); // Notify queue 0
        return true;
    }
    return false;
}

void input_mouse_init(void) {
    g_cur_x = GFX_WIDTH / 2;
    g_cur_y = GFX_HEIGHT / 2;
    g_cur_btn = 0;

#if defined(__aarch64__)
    probe_virtio_tablet(0x0a000000, 0x200, 32);
#elif defined(__riscv)
    probe_virtio_tablet(0x10001000, 0x1000, 8);
#elif defined(__x86_64__) || defined(__i386__)
    ps2_mouse_init(GFX_WIDTH, GFX_HEIGHT);
#endif
}

void input_mouse_poll(int *x, int *y, uint8_t *buttons) {
    if (g_vio_base) {
        __asm__ volatile("dmb sy" ::: "memory");
        while (g_last_used != g_used->idx) {
            uint16_t slot = g_last_used & 15;
            uint32_t id = g_used->ring[slot].id & 15;
            virtio_input_event_t ev = g_events[id];

            if (ev.type == 0x03) { // EV_ABS (Touchpad / Tablet 0..32767)
                if (ev.code == 0x00) g_cur_x = ((int)ev.value * GFX_WIDTH) / 32768;
                if (ev.code == 0x01) g_cur_y = ((int)ev.value * GFX_HEIGHT) / 32768;
            } else if (ev.type == 0x02) { // EV_REL (Relative Mouse)
                if (ev.code == 0x00) g_cur_x += (int32_t)ev.value;
                if (ev.code == 0x01) g_cur_y += (int32_t)ev.value;
            } else if (ev.type == 0x01) { // EV_KEY (Mouse Buttons)
                if (ev.code == 0x110) { // BTN_LEFT
                    if (ev.value) g_cur_btn |= 1; else g_cur_btn &= ~1;
                } else if (ev.code == 0x111) { // BTN_RIGHT
                    if (ev.value) g_cur_btn |= 2; else g_cur_btn &= ~2;
                }
            }

            g_avail->ring[g_avail->idx & 15] = (uint16_t)id;
            __asm__ volatile("dmb sy" ::: "memory");
            g_avail->idx++;
            g_last_used++;
        }
        mmio_w32(g_vio_base, 0x050, 0);
    }
#if defined(__x86_64__) || defined(__i386__)
    else {
        ps2_mouse_get_state(&g_cur_x, &g_cur_y, &g_cur_btn);
    }
#endif

    if (g_cur_x < 0) g_cur_x = 0;
    if (g_cur_y < 0) g_cur_y = 0;
    if (g_cur_x >= GFX_WIDTH)  g_cur_x = GFX_WIDTH - 1;
    if (g_cur_y >= GFX_HEIGHT) g_cur_y = GFX_HEIGHT - 1;

    *x = g_cur_x;
    *y = g_cur_y;
    *buttons = g_cur_btn;
}

void input_mouse_nudge(int dx, int dy, uint8_t btn) {
    g_cur_x += dx;
    g_cur_y += dy;
    if (g_cur_x < 0) g_cur_x = 0;
    if (g_cur_y < 0) g_cur_y = 0;
    if (g_cur_x >= GFX_WIDTH)  g_cur_x = GFX_WIDTH - 1;
    if (g_cur_y >= GFX_HEIGHT) g_cur_y = GFX_HEIGHT - 1;
    g_cur_btn = btn;
}
