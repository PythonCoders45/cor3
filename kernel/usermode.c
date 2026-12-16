#include "usermode.h"
#include "setup.h"
#include "mm.h"
#include "irq.h"
#include "sched.h"

static uint64_t user_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t ret = 0;
#if defined(__aarch64__)
    register uint64_t x8 __asm__("x8") = num;
    register uint64_t x0 __asm__("x0") = a1;
    register uint64_t x1 __asm__("x1") = a2;
    register uint64_t x2 __asm__("x2") = a3;
    __asm__ volatile ("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
    ret = x0;
#elif defined(__x86_64__)
    __asm__ volatile ("int $0x80"
                      : "=a"(ret)
                      : "a"(num), "D"(a1), "S"(a2), "d"(a3)
                      : "memory");
#elif defined(__riscv)
    register uint64_t a7 __asm__("a7") = num;
    register uint64_t r0 __asm__("a0") = a1;
    register uint64_t r1 __asm__("a1") = a2;
    register uint64_t r2 __asm__("a2") = a3;
    __asm__ volatile ("ecall" : "+r"(r0) : "r"(r1), "r"(r2), "r"(a7) : "memory");
    ret = r0;
#else
    ret = syscall_dispatch(num, a1, a2, a3);
#endif
    return ret;
}

uint64_t syscall_dispatch(uint64_t num, uint64_t arg1, uint64_t arg2, uint64_t arg3) {
    (void)arg3;
    switch (num) {
        case SYS_WRITE: {
            const char *str = (const char *)arg1;
            size_t len = (size_t)arg2;
            for (size_t i = 0; i < len; i++) kputc(str[i]);
            return len;
        }
        case SYS_UPTIME:
            return uptime_ms();
        case SYS_EXIT:
            kprintf("[KERNEL] User-Mode task exited cleanly with code %llu\n", arg1);
            task_exit();
            return 0;
        default:
            kprintf("[KERNEL] Unknown syscall %llu\n", num);
            return (uint64_t)-1;
    }
}

/* Unprivileged User-Space Application Code (runs in EL0 / Ring 3 / U-Mode) */
static void user_app_entry(void) {
    const char *msg1 = "  [USER MODE (EL0/Ring3)] Hello from unprivileged user space!\n";
    user_syscall(SYS_WRITE, (uint64_t)msg1, 61, 0);

    uint64_t t = user_syscall(SYS_UPTIME, 0, 0, 0);
    if (t > 0) {
        const char *msg2 = "  [USER MODE (EL0/Ring3)] Verified SYS_UPTIME via hardware trap!\n";
        user_syscall(SYS_WRITE, (uint64_t)msg2, 65, 0);
    }

    user_syscall(SYS_EXIT, 0, 0, 0);
}

#if defined(__aarch64__)
extern void enter_usermode_arm64(void (*entry)(void), uint64_t user_sp);
#elif defined(__x86_64__)
extern void enter_usermode_x86(void (*entry)(void), uint64_t user_sp);
#elif defined(__riscv)
extern void enter_usermode_riscv(void (*entry)(void), uint64_t user_sp);
#endif

static void user_task_wrapper(void) {
    uint8_t *ustack = (uint8_t *)kmalloc(8192);
    uint64_t user_sp = ((uint64_t)ustack + 8192) & ~0xFULL;

#if defined(__aarch64__)
    enter_usermode_arm64(user_app_entry, user_sp);
#elif defined(__x86_64__)
    enter_usermode_x86(user_app_entry, user_sp);
#elif defined(__riscv)
    enter_usermode_riscv(user_app_entry, user_sp);
#else
    user_app_entry();
#endif
}

void run_usermode_demo(void) {
    task_create("user_app", user_task_wrapper);
}
