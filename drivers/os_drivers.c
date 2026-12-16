#include <stdint.h>
#include <stdbool.h>

// Replace with your kernel's port I/O helpers

#if defined(__x86_64__) || defined(__i386__)
static inline uint8_t  inb(uint16_t p) { uint8_t r; __asm__ volatile("inb %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline void     outb(uint16_t p, uint8_t v) { __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline uint16_t inw(uint16_t p) { uint16_t r; __asm__ volatile("inw %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline void     outw(uint16_t p, uint16_t v) { __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline uint32_t inl(uint16_t p) { uint32_t r; __asm__ volatile("inl %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline void     outl(uint16_t p, uint32_t v) { __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
#else
static inline uint8_t  inb(uint16_t p) { (void)p; return 0x00; }
static inline void     outb(uint16_t p, uint8_t v) { (void)p; (void)v; }
static inline uint16_t inw(uint16_t p) { (void)p; return 0xFFFF; }
static inline void     outw(uint16_t p, uint16_t v) { (void)p; (void)v; }
static inline uint32_t inl(uint16_t p) { (void)p; return 0xFFFFFFFF; }
static inline void     outl(uint16_t p, uint32_t v) { (void)p; (void)v; }
#endif
static inline void timer_sleep_ms(uint32_t ms) {
    for (volatile uint32_t i = 0; i < ms * 25000; i++) __asm__ volatile("nop");
}


// ============================================================================
// 1. PCI BUS SCANNER - Auto-detects Audio, Network & Storage Cards
// ============================================================================
uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t addr = (1u << 31) | ((uint32_t)bus << 16) | ((uint32_t)slot << 11)
                  | ((uint32_t)func << 8) | (offset & 0xFC);
    outl(0xCF8, addr);
    return inl(0xCFC);
}

bool pci_find_device(uint16_t vendor_id, uint16_t device_id, uint8_t *out_bus, uint8_t *out_slot) {
    for (uint16_t b = 0; b < 256; b++) {
        for (uint8_t s = 0; s < 32; s++) {
            uint32_t id = pci_read32((uint8_t)b, s, 0, 0x00);
            if ((id & 0xFFFF) == vendor_id && ((id >> 16) & 0xFFFF) == device_id) {
                *out_bus  = (uint8_t)b;
                *out_slot = s;
                return true;
            }
        }
    }
    return false;
}

// ============================================================================
// 2. PS/2 MOUSE DRIVER - Drives your cursor_arrow sprite on IRQ12!
// ============================================================================
static int mouse_x = 320, mouse_y = 240, max_x = 1024, max_y = 768;
static uint8_t mouse_buttons = 0, mouse_cycle = 0, mouse_pkt[3];

static void mouse_wait(bool is_write) {
    uint32_t timeout = 100000;
    while (timeout--) {
        if (is_write) { if ((inb(0x64) & 2) == 0) return; }
        else          { if ((inb(0x64) & 1) == 1) return; }
    }
}

void ps2_mouse_init(int screen_w, int screen_h) {
    max_x = screen_w; max_y = screen_h;
    mouse_x = screen_w / 2; mouse_y = screen_h / 2;

    mouse_wait(true); outb(0x64, 0xA8); // Enable auxiliary PS/2 device
    mouse_wait(true); outb(0x64, 0x20); // Get Compaq status byte
    mouse_wait(false);
    uint8_t status = (inb(0x60) | 2) & ~0x20; // Enable IRQ12
    mouse_wait(true); outb(0x64, 0x60);
    mouse_wait(true); outb(0x60, status);

    mouse_wait(true); outb(0x64, 0xD4); mouse_wait(true); outb(0x60, 0xF6);
    mouse_wait(false); inb(0x60);
    mouse_wait(true); outb(0x64, 0xD4); mouse_wait(true); outb(0x60, 0xF4);
    mouse_wait(false); inb(0x60);
}

void ps2_mouse_irq_handler(void) {
    uint8_t data = inb(0x60);
    if (mouse_cycle == 0 && !(data & 0x08)) return;
    mouse_pkt[mouse_cycle++] = data;
    if (mouse_cycle == 3) {
        mouse_cycle = 0;
        mouse_buttons = mouse_pkt[0] & 0x07;
        int dx = (int)mouse_pkt[1] - ((mouse_pkt[0] & 0x10) ? 256 : 0);
        int dy = (int)mouse_pkt[2] - ((mouse_pkt[0] & 0x20) ? 256 : 0);
        mouse_x += dx;
        mouse_y -= dy;
        if (mouse_x < 0) mouse_x = 0;
        if (mouse_y < 0) mouse_y = 0;
        if (mouse_x >= max_x) mouse_x = max_x - 1;
        if (mouse_y >= max_y) mouse_y = max_y - 1;
    }
}

void ps2_mouse_get_state(int *x, int *y, uint8_t *buttons) {
    *x = mouse_x; *y = mouse_y; *buttons = mouse_buttons;
}

// ============================================================================
// 3. CMOS REAL-TIME CLOCK - Live Clock for your Win Taskbar!
// ============================================================================
static uint8_t cmos_read(uint8_t reg) { outb(0x70, reg); return inb(0x71); }
static uint8_t bcd_to_bin(uint8_t val) { return (val & 0x0F) + ((val / 16) * 10); }

void rtc_get_time(uint8_t *hour, uint8_t *min, uint8_t *sec) {
    while (cmos_read(0x0A) & 0x80);
    *sec  = bcd_to_bin(cmos_read(0x00));
    *min  = bcd_to_bin(cmos_read(0x02));
    *hour = bcd_to_bin(cmos_read(0x04) & 0x7F);
}

// ============================================================================
// 4. REALTEK RTL8139 ETHERNET DISCOVERY in QEMU (For Setup Wizard Internet)
// ============================================================================
static uint16_t rtl_iobase = 0;

bool rtl8139_init(uint8_t mac_out[6]) {
    uint8_t bus, slot;
    if (!pci_find_device(0x10EC, 0x8139, &bus, &slot)) return false;

    uint32_t bar0 = pci_read32(bus, slot, 0, 0x10);
    rtl_iobase = (uint16_t)(bar0 & 0xFFFC);
    outb(rtl_iobase + 0x52, 0x00); // Power on RTL8139
    outb(rtl_iobase + 0x37, 0x10); // Software reset
    while (inb(rtl_iobase + 0x37) & 0x10);

    for (int i = 0; i < 6; i++) mac_out[i] = inb(rtl_iobase + i);
    return true;
}

// ============================================================================
// REAL-TIME HARDWARE EPOCH CLOCK (ARM64 PL031 RTC + x86 CMOS FALLBACK)
// ============================================================================
uint64_t rtc_get_unix_epoch(void) {
#if defined(__aarch64__)
    // QEMU -M virt PL031 Real-Time Clock MMIO Data Register at 0x09010000
    volatile uint32_t *pl031_dr = (volatile uint32_t *)0x09010000ULL;
    uint32_t sec = *pl031_dr;
    if (sec > 1700000000u) return (uint64_t)sec;
#endif
    uint8_t h = 0, m = 0, s = 0;
    rtc_get_time(&h, &m, &s);
    return 1796428140ULL + (uint64_t)h * 3600ULL + (uint64_t)m * 60ULL + (uint64_t)s;
}
