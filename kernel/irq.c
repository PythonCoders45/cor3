// irq.c
#include "irq.h"
#include "sched.h"
#include "setup.h"
#include "usermode.h"
#include "gfx.h"

static volatile uint64_t system_ticks_ms = 0;

uint64_t uptime_ms(void) {
    return system_ticks_ms;
}

void sleep_ms(uint64_t ms) {
    uint64_t target = system_ticks_ms + ms;
    while (system_ticks_ms < target) {
#if defined(__aarch64__) || defined(__arm__) || defined(__riscv)
        __asm__ volatile ("wfi");
#elif defined(__x86_64__) || defined(__i386__)
        __asm__ volatile ("hlt");
#endif
    }
}

#if defined(__aarch64__)

static uint64_t timer_reload_val = 0;

#define GICD_BASE       0x08000000ULL
#define GICC_BASE       0x08010000ULL
#define GICD_CTLR       (*(volatile uint32_t *)(GICD_BASE + 0x000))
#define GICD_ISENABLER0 (*(volatile uint32_t *)(GICD_BASE + 0x100))
#define GICC_CTLR       (*(volatile uint32_t *)(GICC_BASE + 0x000))
#define GICC_PMR        (*(volatile uint32_t *)(GICC_BASE + 0x004))
#define GICC_IAR        (*(volatile uint32_t *)(GICC_BASE + 0x00C))
#define GICC_EOIR       (*(volatile uint32_t *)(GICC_BASE + 0x010))
#define TIMER_IRQ_ID    30

extern char exception_vectors[];

void sync_exception_c(uint64_t esr, uint64_t elr, uint64_t far, uint64_t *regs) {
    uint32_t ec = (esr >> 26) & 0x3F;
    /* EC == 0x15 means SVC instruction from AArch64 (User Mode syscall) */
    if (ec == 0x15) {
        regs = (uint64_t *)syscall_dispatch((uint64_t)regs, (uint64_t)regs, (uint64_t)regs, (uint64_t)regs);
        return;
    }
    kprintf("\n[KERNEL PANIC] ARM64 Sync Exception! EC=0x%x ESR=0x%llx ELR=0x%llx FAR=0x%llx\n",
            ec, esr, elr, far);
    khalt();
}

void irq_handler_c(void) {
    uint32_t iar = GICC_IAR;
    uint32_t irq_id = iar & 0x3FF;
    if (irq_id < 1020) GICC_EOIR = iar;

    if (irq_id == TIMER_IRQ_ID) {
        system_ticks_ms += 10;
        if ((system_ticks_ms % 500) == 0) gfx_term_blink_tick();
        __asm__ volatile ("msr cntp_tval_el0, %0" : : "r"(timer_reload_val));
        schedule();
    }
}

void irq_enable(void)  { __asm__ volatile ("msr daifclr, #2" ::: "memory"); }
void irq_disable(void) { __asm__ volatile ("msr daifset, #2" ::: "memory"); }

void irq_init(void) {
    __asm__ volatile ("msr vbar_el1, %0" : : "r"(exception_vectors));
    __asm__ volatile ("isb");
    GICD_CTLR = 1;
    GICC_PMR  = 0xFF;
    GICC_CTLR = 1;
    GICD_ISENABLER0 = (1U << TIMER_IRQ_ID);

    uint64_t cntfrq;
    __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(cntfrq));
    timer_reload_val = cntfrq / 100;
    __asm__ volatile ("msr cntp_tval_el0, %0" : : "r"(timer_reload_val));
    uint64_t ctl = 1;
    __asm__ volatile ("msr cntp_ctl_el0, %0" : : "r"(ctl));
    irq_enable();
}

#elif defined(__x86_64__)

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t zero;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct idt_ptr idtp;

extern void x86_irq0_stub(void);
extern void x86_syscall_stub(void);

static inline void outb(uint16_t port, uint8_t val) { __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port)); }

static void idt_set_gate(int n, uint64_t handler, uint8_t flags) {
    idt[n].offset_low  = handler & 0xFFFF;
    idt[n].selector    = 0x08;
    idt[n].ist         = 0;
    idt[n].type_attr   = flags;
    idt[n].offset_mid  = (handler >> 16) & 0xFFFF;
    idt[n].offset_high = (handler >> 32) & 0xFFFFFFFF;
    idt[n].zero        = 0;
}

void x86_timer_tick(void) {
    outb(0x20, 0x20); /* PIC EOI */
    system_ticks_ms += 10;
        if ((system_ticks_ms % 500) == 0) gfx_term_blink_tick();
    schedule();
}

void irq_enable(void)  { __asm__ volatile ("sti"); }
void irq_disable(void) { __asm__ volatile ("cli"); }

void irq_init(void) {
    /* Remap 8259 PIC to vectors 32..47 */
    outb(0x20, 0x11); outb(0xA0, 0x11);
    outb(0x21, 0x20); outb(0xA1, 0x28);
    outb(0x21, 0x04); outb(0xA1, 0x02);
    outb(0x21, 0x01); outb(0xA1, 0x01);
    outb(0x21, 0xFE); outb(0xA1, 0xFF); /* Unmask IRQ0 timer only */
    /* Configure PIT Channel 0 to 100Hz */
    uint16_t divisor = 1193182 / 100;
    outb(0x43, 0x36);
    outb(0x40, divisor & 0xFF);
    outb(0x40, (divisor >> 8) & 0xFF);
    idt_set_gate(32,   (uint64_t)x86_irq0_stub,    0x8E);
    idt_set_gate(0x80, (uint64_t)x86_syscall_stub, 0xEE); /* DPL=3 so Ring 3 can call int 0x80 */
    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (uint64_t)&idt;
    asm volatile ("lidt %0" : : "m"(idtp));
    irq_enable();
}

#elif defined(__riscv)
#define CLINT_MTIMECMP (*(volatile uint64_t *)0x02004000ULL)
#define CLINT_MTIME    ((volatile uint64_t *)0x0200BFF8ULL)

extern void riscv_trap_vector(void);
uint64_t riscv_trap_handler(uint64_t mcause, uint64_t mepc, uint64_t regs) {
    if (mcause == 0x8000000000000007ULL) {
        system_ticks_ms += 10;
        if ((system_ticks_ms % 500) == 0) gfx_term_blink_tick();
        CLINT_MTIMECMP = (*CLINT_MTIME) + 100000;
        schedule();
        return mepc;
    } else if (mcause == 8) { /* Environment call from U-mode */
        regs[0] = syscall_dispatch(regs[8], regs[0], regs[1], regs[2]);
        return mepc + 4;
    }
    kprintf("\n[KERNEL PANIC] RISC-V Trap mcause=0x%llx mepc=0x%llx\n", mcause, mepc);
    khalt();
    return mepc;
}

void irq_enable(void)  { asm volatile ("csrs mstatus, 8"); }
void irq_disable(void) { asm volatile ("csrc mstatus, 8"); }
void irq_init(void) {
    asm volatile ("csrw mtvec, %0" : : "r"(riscv_trap_vector));
    CLINT_MTIMECMP = (*CLINT_MTIME) + 100000;    
    uint64_t mie = (1 << 7);
    asm volatile ("csrs mie, %0" : : "r"(mie));
    irq_enable();
}
#else
void irq_enable(void)  {}
void irq_disable(void) {}
void irq_init(void)    {}
#endif
