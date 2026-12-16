#include <stdbool.h>
extern bool g_win_term_capture;
extern void win_term_capture_char(char c);
#include "setup.h"
#include <stdarg.h>
#include <string.h>

#define STB_SPRINTF_IMPLEMENTATION
#include <stb_sprintf.h>
#if defined(__x86_64__)
#include <limine.h>
#endif

extern char bss_start[];
extern char bss_end[];
extern char kernel_end[];

static int kernel_errno = 0;
int *__errno_location(void) {
    return &kernel_errno;
}

#if defined(__x86_64__) || defined(__i386__)
#define COM1 0x3F8
static int com1_present = 0;
static inline void outb(uint16_t port, uint8_t val) { __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port)); }
static inline uint8_t inb(uint16_t port) { uint8_t ret; __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port)); return ret; }
static void uart_init(void) {
    outb(COM1 + 7, 0x55);
    if (inb(COM1 + 7) != 0x55) { com1_present = 0; return; }
    com1_present = 1;
    outb(COM1 + 1, 0x00); outb(COM1 + 3, 0x80); outb(COM1 + 0, 0x03);
    outb(COM1 + 1, 0x00); outb(COM1 + 3, 0x03); outb(COM1 + 2, 0xC7); outb(COM1 + 4, 0x0B);
}
static void uart_putc(char c) {
    if (!com1_present) return;
    if (c == '\n') uart_putc('\r');
    while ((inb(COM1 + 5) & 0x20) == 0);
    outb(COM1, (uint8_t)c);
}
static int uart_getc_nonblock(void) {
    if (!com1_present) return -1;
    if ((inb(COM1 + 5) & 0x01) == 0) return -1;
    return (int)inb(COM1);
}
#elif defined(__aarch64__) || defined(__arm__)
#define UART0_DR (*(volatile uint32_t *)0x09000000)
#define UART0_FR (*(volatile uint32_t *)0x09000018)
static void uart_init(void) {}
static void uart_putc(char c) {
    if (c == '\n') uart_putc('\r');
    while (UART0_FR & (1 << 5));
    UART0_DR = (uint32_t)c;
}
static int uart_getc_nonblock(void) {
    if (UART0_FR & (1 << 4)) return -1; /* RXFE: Receive FIFO Empty */
    return (int)(UART0_DR & 0xFF);
}
#elif defined(__riscv)
#define UART0_RBR (*(volatile uint8_t *)0x10000000)
#define UART0_THR (*(volatile uint8_t *)0x10000000)
#define UART0_LSR (*(volatile uint8_t *)0x10000005)
static void uart_init(void) {}
static void uart_putc(char c) {
    if (!com1_present) return;
    if (c == '\n') uart_putc('\r');
    while ((UART0_LSR & 0x20) == 0);
    UART0_THR = (uint8_t)c;
}
static int uart_getc_nonblock(void) {
    if ((UART0_LSR & 0x01) == 0) return -1;
    return (int)UART0_RBR;
}
#else
static void uart_init(void) {}
static void uart_putc(char c) { (void)c; }
static int uart_getc_nonblock(void) { return -1; }
#endif

void kputc(char c) { if (g_win_term_capture) { win_term_capture_char(c); return; } uart_putc(c); gfx_term_putc(c); }
int kgetc_nonblock(void) { int c = kbd_getc_nonblock(); return (c >= 0) ? c : uart_getc_nonblock(); }
char kgetc(void) {
    int c;
    while ((c = kgetc_nonblock()) < 0) {
        task_yield(); /* Yield CPU to background tasks while waiting for keystroke */
    }
    return (char)c;
}

void kputs(const char *s) {
    while (*s) kputc(*s++);
}

void kprintf(const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    stbsp_vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    kputs(buf);
}

void khalt(void) {
    for (;;) {
#if defined(__x86_64__) || defined(__i386__)
        __asm__ volatile ("cli; hlt");
#elif defined(__aarch64__) || defined(__arm__) || defined(__riscv)
        __asm__ volatile ("wfi");
#endif
    }
}

void kernel_setup(void) {
    size_t bss_size = (size_t)(bss_end - bss_start);
    if (bss_size > 0) memset(bss_start, 0, bss_size);

    uart_init();
    #if defined(__x86_64__)
    extern volatile struct limine_memmap_request memmap_request;
    extern volatile struct limine_hhdm_request hhdm_request;
    uintptr_t ram_virt = 0;
    size_t ram_len = 0;
    if (memmap_request.response && hhdm_request.response) {
        uint64_t hhdm = hhdm_request.response->offset;
        for (uint64_t i = 0; i < memmap_request.response->entry_count; i++) {
            struct limine_memmap_entry *e = memmap_request.response->entries[i];
            if (e->type == LIMINE_MEMMAP_USABLE && e->length > ram_len) {
                ram_virt = (uintptr_t)(e->base + hhdm);
                ram_len  = (size_t)e->length;
            }
        }
    }
    if (ram_len > 128 * 1024 * 1024) ram_len = 128 * 1024 * 1024;
    if (ram_virt && ram_len > 0) mm_init(ram_virt, ram_len);
    else mm_init((uintptr_t)kernel_end, 128 * 1024 * 1024);
#else
    mm_init((uintptr_t)kernel_end, 128 * 1024 * 1024);
#endif
    gfx_init();
    kbd_init();
    sched_init();
    irq_init();
    disk_init();
    sound_init();
}

void __assert_fail(const char *expr, const char *file, int line, const char *func) {
    kprintf("\n[KERNEL ASSERT FAILED] %s (%s:%d in %s)\n", expr, file, line, func);
    khalt();
}
