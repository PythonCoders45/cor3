#ifndef KERNEL_USERMODE_H
#define KERNEL_USERMODE_H

#include <stdint.h>
#include <stddef.h>

/* Syscall numbers shared across all CPUs */
#define SYS_WRITE   1
#define SYS_UPTIME  2
#define SYS_EXIT    3

/* Cross-CPU syscall handler invoked from trap/interrupt stubs */
uint64_t syscall_dispatch(uint64_t num, uint64_t arg1, uint64_t arg2, uint64_t arg3);

/* Spawn and run an unprivileged User-Mode (EL0 / Ring 3 / U-Mode) demo program */
void run_usermode_demo(void);

#endif
