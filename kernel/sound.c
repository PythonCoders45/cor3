#include "sound.h"
#include "mm.h"
#include "irq.h"
#include "setup.h"
#include <math.h>
#include <string.h>

typedef enum {
    SND_DEV_NONE = 0,
    SND_DEV_AC97,
    SND_DEV_HDA,
    SND_DEV_PCSPK
} snd_driver_type_t;

static snd_driver_type_t active_driver = SND_DEV_NONE;
static const char *device_desc = "No Audio Hardware Detected";
static int master_volume = 80;
static int master_muted  = 0;

int         sound_is_present(void)   { return active_driver != SND_DEV_NONE; }
const char *sound_device_info(void)  { return device_desc; }
int         sound_get_volume(void)   { return master_volume; }
int         sound_is_muted(void)     { return master_muted; }
void        sound_set_mute(int mute) { master_muted = mute ? 1 : 0; }

void sound_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    master_volume = percent;
}

#if defined(__aarch64__) || defined(__x86_64__) || defined(__riscv)

/* ---------------------------------------------------------
 * Cross-CPU PCI Configuration Space Access
 * --------------------------------------------------------- */
#if defined(__aarch64__)
#define PCIE_ECAM_BASE 0x4010000000ULL
#define PCIE_PIO_BASE  0x3EFF0000ULL
#define PCIE_MMIO_BASE 0x10000000ULL
#elif defined(__riscv)
#define PCIE_ECAM_BASE 0x30000000ULL
#define PCIE_PIO_BASE  0x03000000ULL
#define PCIE_MMIO_BASE 0x40000000ULL
#endif

#if defined(__x86_64__)
static inline void io_out32(uint16_t p, uint32_t v) { __asm__ volatile ("outl %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint32_t io_in32(uint16_t p)          { uint32_t r; __asm__ volatile ("inl %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void io_out16(uint16_t p, uint16_t v) { __asm__ volatile ("outw %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint16_t io_in16(uint16_t p)          { uint16_t r; __asm__ volatile ("inw %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void io_out8(uint16_t p, uint8_t v)   { __asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint8_t io_in8(uint16_t p)            { uint8_t r; __asm__ volatile ("inb %1, %0" : "=a"(r) : "Nd"(p)); return r; }

static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) | (off & 0xFC);
    io_out32(0xCF8, addr);
    return io_in32(0xCFC);
}
static void pci_write32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) | (off & 0xFC);
    io_out32(0xCF8, addr);
    io_out32(0xCFC, val);
}
#else
static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uintptr_t addr = PCIE_ECAM_BASE | ((uintptr_t)bus << 20) | ((uintptr_t)dev << 15) | ((uintptr_t)fn << 12) | off;
    return *(volatile uint32_t *)addr;
}
static void pci_write32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val) {
    uintptr_t addr = PCIE_ECAM_BASE | ((uintptr_t)bus << 20) | ((uintptr_t)dev << 15) | ((uintptr_t)fn << 12) | off;
    *(volatile uint32_t *)addr = val;
}
#endif

static inline void mmio_w32(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; __asm__ volatile ("" ::: "memory"); }
static inline uint32_t mmio_r32(uintptr_t a)         { return *(volatile uint32_t *)a; }
static inline void mmio_w16(uintptr_t a, uint16_t v) { *(volatile uint16_t *)a = v; __asm__ volatile ("" ::: "memory"); }
static inline uint16_t mmio_r16(uintptr_t a)         { return *(volatile uint16_t *)a; }
static inline void mmio_w8(uintptr_t a, uint8_t v)   { *(volatile uint8_t *)a = v; __asm__ volatile ("" ::: "memory"); }
static inline uint8_t mmio_r8(uintptr_t a)           { return *(volatile uint8_t *)a; }

/* ---------------------------------------------------------
 * Intel AC97 All-Speaker Driver (Master + Headphone + Mono + Surround)
 * --------------------------------------------------------- */
#if defined(__x86_64__)
#include <limine.h>
extern volatile struct limine_hhdm_request hhdm_request;
static inline uint32_t dma_phys32(const void *ptr) {
    uint64_t off = hhdm_request.response ? hhdm_request.response->offset : 0;
    return (uint32_t)((uintptr_t)ptr - off);
}
#else
static inline uint32_t dma_phys32(const void *ptr) { return (uint32_t)(uintptr_t)ptr; }
#endif
static uintptr_t nam_base  = 0;
static uintptr_t nabm_base = 0;

typedef struct {
    uint32_t buf_addr;
    uint16_t num_samples;
    uint16_t flags;
} __attribute__((packed)) ac97_bdl_entry_t;

static ac97_bdl_entry_t *ac97_bdl = NULL;

static void ac97_out16(uint16_t reg, uint16_t val) {
#if defined(__x86_64__)
    io_out16((uint16_t)(nam_base + reg), val);
#else
    mmio_w16(nam_base + reg, val);
#endif
}
static uint16_t ac97_in16(uint16_t reg) {
#if defined(__x86_64__)
    return io_in16((uint16_t)(nam_base + reg));
#else
    return mmio_r16(nam_base + reg);
#endif
}
static void ac97_nabm_w8(uint16_t reg, uint8_t val) {
#if defined(__x86_64__)
    io_out8((uint16_t)(nabm_base + reg), val);
#else
    mmio_w8(nabm_base + reg, val);
#endif
}
static uint8_t ac97_nabm_r8(uint16_t reg) {
#if defined(__x86_64__)
    return io_in8((uint16_t)(nabm_base + reg));
#else
    return mmio_r8(nabm_base + reg);
#endif
}
static void ac97_nabm_w32(uint16_t reg, uint32_t val) {
#if defined(__x86_64__)
    io_out32((uint16_t)(nabm_base + reg), val);
#else
    mmio_w32(nabm_base + reg, val);
#endif
}

static int ac97_probe_and_init(uint8_t bus, uint8_t dev, uint8_t fn) {
#if defined(__x86_64__)
    uint32_t bar0 = pci_read32(bus, dev, fn, 0x10) & ~0x3U;
    uint32_t bar1 = pci_read32(bus, dev, fn, 0x14) & ~0x3U;
    if (!bar0) { bar0 = 0x1000; pci_write32(bus, dev, fn, 0x10, bar0 | 1); }
    if (!bar1) { bar1 = 0x1400; pci_write32(bus, dev, fn, 0x14, bar1 | 1); }
    nam_base  = bar0;
    nabm_base = bar1;
#else
    pci_write32(bus, dev, fn, 0x10, 0x1001);
    pci_write32(bus, dev, fn, 0x14, 0x1401);
    nam_base  = PCIE_PIO_BASE + 0x1000;
    nabm_base = PCIE_PIO_BASE + 0x1400;
#endif
    uint32_t cmd = pci_read32(bus, dev, fn, 0x04);
    pci_write32(bus, dev, fn, 0x04, (cmd & 0xFFFF) | 0x05);

    ac97_nabm_w32(0x2C, 0x02);
    for (volatile int d = 0; d < 100000; d++);
    ac97_out16(0x00, 0x01);

    /* Unmute ALL speaker channels: Master, Headphone/Aux, Mono, PCM, Center/LFE, Surround */
    ac97_out16(0x02, 0x0000);
    ac97_out16(0x04, 0x0000);
    ac97_out16(0x06, 0x0000);
    ac97_out16(0x18, 0x0000);
    ac97_out16(0x36, 0x0000);
    ac97_out16(0x38, 0x0000);

    uint16_t ext = ac97_in16(0x2A);
    ac97_out16(0x2A, ext | 0x01);
    ac97_out16(0x2C, 44100);
    ac97_out16(0x2E, 44100);
    ac97_out16(0x30, 44100);

    ac97_bdl = (ac97_bdl_entry_t *)pmm_alloc_page();
    if (!ac97_bdl) return -1;

    active_driver = SND_DEV_AC97;
    device_desc   = "Intel 82801AA AC97 PCI (Master + Headphone + Surround Speakers)";
    return 0;
}

static void ac97_play_pcm(int16_t *pcm, uint32_t total_samples, uint32_t duration_ms) {
    ac97_nabm_w8(0x1B, 0x02);
    while (ac97_nabm_r8(0x1B) & 0x02);

    ac97_bdl_entry_t *entry0 = ac97_bdl;
    entry0->buf_addr    = dma_phys32(pcm);
    entry0->num_samples = (uint16_t)total_samples;
    entry0->flags       = (1 << 14);

    ac97_nabm_w32(0x10, dma_phys32(ac97_bdl));
    ac97_nabm_w8(0x15, 0);
    ac97_nabm_w8(0x1B, 0x01);

    sleep_ms(duration_ms + 15);
    ac97_nabm_w8(0x1B, 0x00);
}

/* ---------------------------------------------------------
 * 2. Intel High Definition Audio (HDA) All-Pin Output Driver
 * --------------------------------------------------------- */
static uintptr_t hda_base = 0;

static uint32_t hda_send_verb(uint8_t codec, uint8_t nid, uint32_t verb, uint16_t payload) {
    uint32_t cmd = ((uint32_t)codec << 28) | ((uint32_t)nid << 20) | (verb << 8) | payload;
    mmio_w16(hda_base + 0x68, 0x02);
    mmio_w32(hda_base + 0x60, cmd);
    mmio_w16(hda_base + 0x68, 0x01);
    for (int t = 0; t < 50000; t++) {
        if (mmio_r16(hda_base + 0x68) & 0x02) {
            return mmio_r32(hda_base + 0x64);
        }
    }
    return 0;
}

static int hda_probe_and_init(uint8_t bus, uint8_t dev, uint8_t fn) {
#if defined(__x86_64__)
    uint32_t bar0 = pci_read32(bus, dev, fn, 0x10) & ~0xFU;
    if (!bar0) { bar0 = 0xFEBF0000U; pci_write32(bus, dev, fn, 0x10, bar0); }
    hda_base = bar0;
#else
    pci_write32(bus, dev, fn, 0x10, (uint32_t)(PCIE_MMIO_BASE + 0x01000000ULL));
    hda_base = PCIE_MMIO_BASE + 0x01000000ULL;
#endif
    uint32_t cmd = pci_read32(bus, dev, fn, 0x04);
    pci_write32(bus, dev, fn, 0x04, (cmd & 0xFFFF) | 0x06);

    mmio_w32(hda_base + 0x08, 0x01);
    for (int t = 0; t < 100000 && !(mmio_r32(hda_base + 0x08) & 0x01); t++);
    for (volatile int d = 0; d < 50000; d++);

    uint16_t statests = mmio_r16(hda_base + 0x0E);
    for (uint8_t c = 0; c < 15; c++) {
        if (!(statests & (1 << c))) continue;

        uint32_t sub_nodes = hda_send_verb(c, 0x00, 0xF00, 0x04);
        uint8_t start_nid = (sub_nodes >> 16) & 0xFF;
        uint8_t num_nodes = sub_nodes & 0xFF;

        for (uint8_t fg = start_nid; fg < start_nid + num_nodes; fg++) {
            hda_send_verb(c, fg, 0x705, 0x00);
            uint32_t wnodes = hda_send_verb(c, fg, 0xF00, 0x04);
            uint8_t w_start = (wnodes >> 16) & 0xFF;
            uint8_t w_count = wnodes & 0xFF;

            for (uint8_t nid = w_start; nid < w_start + w_count; nid++) {
                uint32_t wcap = hda_send_verb(c, nid, 0xF00, 0x09);
                uint8_t wtype = (wcap >> 20) & 0x0F;
                hda_send_verb(c, nid, 0x705, 0x00);
                if (wtype == 0x04) {
                    hda_send_verb(c, nid, 0x707, 0xC0);   /* Out + Headphone Amp Enable */
                    hda_send_verb(c, nid, 0x3B0, 0x00);   /* Unmute Output Amp */
                    hda_send_verb(c, nid, 0x70C, 0x02);   /* External Amp Power On */
                } else if (wtype == 0x00 || wtype == 0x02) {
                    hda_send_verb(c, nid, 0x706, 0x10);   /* Stream 1, Channel 0 */
                    hda_send_verb(c, nid, 0x200, 0x0011); /* 44.1 kHz, 16-bit, Stereo */
                    hda_send_verb(c, nid, 0x3B0, 0x00);   /* Unmute DAC */
                }
            }
        }
    }
    active_driver = SND_DEV_HDA;
    device_desc   = "Intel HD Audio Controller (All Output Pins Enabled)";
    return 0;
}

static void hda_play_pcm(int16_t *pcm, uint32_t pcm_bytes, uint32_t duration_ms) {
    typedef struct {
        uint64_t addr;
        uint32_t len;
        uint32_t ioc;
    } __attribute__((packed)) hda_bdl_t;

    hda_bdl_t *bdl = (hda_bdl_t *)pmm_alloc_page();
    if (!bdl) return;

    bdl->addr = (uint64_t)(uintptr_t)pcm;
    bdl->len  = pcm_bytes;
    bdl->ioc  = 0;

    uint16_t gcap = mmio_r16(hda_base + 0x00);
    uint8_t iss = (gcap >> 8) & 0x0F;
    uintptr_t sd = hda_base + 0x80 + ((uintptr_t)iss * 0x20);

    mmio_w8(sd + 0x00, 0x01);
    for (int t = 0; t < 10000 && !(mmio_r8(sd + 0x00) & 0x01); t++);
    mmio_w8(sd + 0x00, 0x00);
    for (int t = 0; t < 10000 && (mmio_r8(sd + 0x00) & 0x01); t++);

    mmio_w32(sd + 0x08, pcm_bytes);
    mmio_w16(sd + 0x0C, 0);
    mmio_w16(sd + 0x12, 0x0011);
    mmio_w32(sd + 0x18, (uint32_t)(uintptr_t)bdl);
    mmio_w32(sd + 0x1C, (uint32_t)((uintptr_t)bdl >> 32));

    mmio_w32(sd + 0x00, (1U << 20) | 0x02);
    sleep_ms(duration_ms + 15);
    mmio_w32(sd + 0x00, 0x00);

    pmm_free_page(bdl);
}
#endif

#if defined(__x86_64__) || defined(__i386__)
static void pcspk_beep(double freq_hz, uint32_t duration_ms) {
    uint32_t div = (uint32_t)(1193180.0 / freq_hz);
    io_out8(0x43, 0xB6);
    io_out8(0x42, (uint8_t)(div & 0xFF));
    io_out8(0x42, (uint8_t)((div >> 8) & 0xFF));
    uint8_t tmp = io_in8(0x61);
    if ((tmp & 3) != 3) io_out8(0x61, tmp | 3);
    sleep_ms(duration_ms);
    io_out8(0x61, io_in8(0x61) & 0xFC);
}
#endif

/* ---------------------------------------------------------
 * Full PCI Bus/Device/Function Hardware Auto-Detection
 * --------------------------------------------------------- */
int sound_init(void) {
#if defined(__aarch64__) || defined(__x86_64__) || defined(__riscv)
    for (uint8_t dev = 0; dev < 32; dev++) {
        for (uint8_t fn = 0; fn < 8; fn++) {
            uint32_t id = pci_read32(0, dev, fn, 0x00);
            if (id == 0xFFFFFFFFU || id == 0) {
                if (fn == 0) break;
                continue;
            }
            uint32_t class_reg = pci_read32(0, dev, fn, 0x08);
            uint8_t base_class = (class_reg >> 24) & 0xFF;
            uint8_t sub_class  = (class_reg >> 16) & 0xFF;

            if (id == 0x24158086U || (base_class == 0x04 && sub_class == 0x01)) {
                if (ac97_probe_and_init(0, dev, fn) == 0) return 0;
            }
            if (base_class == 0x04 && sub_class == 0x03) {
                if (hda_probe_and_init(0, dev, fn) == 0) return 0;
            }
        }
    }
#endif

#if defined(__x86_64__) || defined(__i386__)
    active_driver = SND_DEV_PCSPK;
    device_desc   = "Legacy PC Speaker (PIT Channel 2)";
    return 0;
#else
    return -1;
#endif
}

static void play_mixed_waves(double f1, double f2, double f3, uint32_t duration_ms) {
    if (active_driver == SND_DEV_NONE || master_muted || master_volume <= 0) {
        sleep_ms(duration_ms);
        return;
    }

#if defined(__x86_64__) || defined(__i386__)
    if (active_driver == SND_DEV_PCSPK) {
        if (f1 > 20.0) pcspk_beep(f1, duration_ms);
        else sleep_ms(duration_ms);
        return;
    }
#endif

#if defined(__aarch64__) || defined(__x86_64__) || defined(__riscv)
    int active_notes = (f1 > 20.0 ? 1 : 0) + (f2 > 20.0 ? 1 : 0) + (f3 > 20.0 ? 1 : 0);
    if (active_notes == 0) {
        sleep_ms(duration_ms);
        return;
    }

    const uint32_t sample_rate = 44100;
    uint32_t total_frames = (sample_rate * duration_ms) / 1000;
    if (total_frames == 0) return;
    if (total_frames > 32000) total_frames = 32000;

    uint32_t total_samples = total_frames * 2;
    size_t pcm_bytes = total_samples * sizeof(int16_t);
    int16_t *pcm = (int16_t *)kmalloc(pcm_bytes);
    if (!pcm) return;

    double amp = ((28000.0 * (double)master_volume) / 100.0) / (double)active_notes;
    const double two_pi = 6.28318530717958647692;

    for (uint32_t i = 0; i < total_frames; i++) {
        double env = 1.0;
        if (i < 220) env = (double)i / 220.0;
        else if (i > total_frames - 220) env = (double)(total_frames - i) / 220.0;

        double t = (double)i / (double)sample_rate;
        double wave = 0.0;
        if (f1 > 20.0) wave += sin(two_pi * f1 * t);
        if (f2 > 20.0) wave += sin(two_pi * f2 * t);
        if (f3 > 20.0) wave += sin(two_pi * f3 * t);

        int16_t sample = (int16_t)(amp * env * wave);
        *(pcm + i * 2)     = sample;
        *(pcm + i * 2 + 1) = sample;
    }

    if (active_driver == SND_DEV_AC97) {
        ac97_play_pcm(pcm, total_samples, duration_ms);
    } else if (active_driver == SND_DEV_HDA) {
        hda_play_pcm(pcm, (uint32_t)pcm_bytes, duration_ms);
    }
    kfree(pcm);
#endif
}

void sound_beep(double freq_hz, uint32_t duration_ms) {
    play_mixed_waves(freq_hz, 0.0, 0.0, duration_ms);
}

void sound_chord(double f1, double f2, double f3, uint32_t duration_ms) {
    play_mixed_waves(f1, f2, f3, duration_ms);
}


void sound_play_pcm(const int16_t *pcm, uint32_t num_frames, uint32_t sample_rate, int channels) {
    if (!pcm || num_frames == 0 || sample_rate == 0 || channels <= 0) return;
    if (active_driver == SND_DEV_NONE || master_muted || master_volume <= 0) return;

#if defined(__aarch64__) || defined(__x86_64__) || defined(__riscv)
    /* Resample & convert to 44100 Hz 16-bit Stereo with master volume applied */
    const uint32_t out_rate = 44100;
    uint32_t out_frames = (uint32_t)(((uint64_t)num_frames * out_rate) / sample_rate);
    if (out_frames == 0) return;

    uint32_t offset = 0;
    while (offset < out_frames) {
        uint32_t chunk_frames = out_frames - offset;
        if (chunk_frames > 30000) chunk_frames = 30000; /* ~680ms per AC97 DMA transfer */

        uint32_t total_samples = chunk_frames * 2;
        size_t chunk_bytes = total_samples * sizeof(int16_t);
        int16_t *buf = (int16_t *)kmalloc(chunk_bytes);
        if (!buf) break;

        for (uint32_t i = 0; i < chunk_frames; i++) {
            uint32_t src_idx = (uint32_t)(((uint64_t)(offset + i) * sample_rate) / out_rate);
            if (src_idx >= num_frames) src_idx = num_frames - 1;

            int32_t l = *(pcm + src_idx * channels);
            int32_t r = (channels > 1) ? *(pcm + src_idx * channels + 1) : l;

            l = (l * master_volume) / 100;
            r = (r * master_volume) / 100;

            *(buf + i * 2)     = (int16_t)l;
            *(buf + i * 2 + 1) = (int16_t)r;
        }

        uint32_t chunk_ms = (chunk_frames * 1000) / out_rate;
        if (active_driver == SND_DEV_AC97) {
            ac97_play_pcm(buf, total_samples, chunk_ms);
        } else if (active_driver == SND_DEV_HDA) {
            hda_play_pcm(buf, (uint32_t)chunk_bytes, chunk_ms);
        }

        kfree(buf);
        offset += chunk_frames;
    }
#else
    (void)pcm; (void)num_frames; (void)sample_rate; (void)channels;
#endif
}

void sound_play_boot_chime(void) {
    sound_beep(NOTE_C5, 110);
    sound_beep(NOTE_E5, 110);
    sound_chord(NOTE_C5, NOTE_E5, NOTE_G5, 280); /* Rich C-Major harmonic chord finale! */
}
