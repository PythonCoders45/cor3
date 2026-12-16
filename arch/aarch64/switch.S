.section .text
.global cpu_switch_to

/* void cpu_switch_to(uint64_t **prev_sp, uint64_t *next_sp); */
cpu_switch_to:
    /* Save callee-saved registers + LR (x30) onto current thread's stack */
    sub sp, sp, #112
    stp x19, x20, [sp, #16 * 0]
    stp x21, x22, [sp, #16 * 1]
    stp x23, x24, [sp, #16 * 2]
    stp x25, x26, [sp, #16 * 3]
    stp x27, x28, [sp, #16 * 4]
    stp x29, x30, [sp, #16 * 5]

    /* Save current SP into *prev_sp (x0) */
    mov x9, sp
    str x9, [x0]

    /* Load next thread's SP from next_sp (x1) */
    mov sp, x1

    /* Restore next thread's callee-saved registers + LR */
    ldp x19, x20, [sp, #16 * 0]
    ldp x21, x22, [sp, #16 * 1]
    ldp x23, x24, [sp, #16 * 2]
    ldp x25, x26, [sp, #16 * 3]
    ldp x27, x28, [sp, #16 * 4]
    ldp x29, x30, [sp, #16 * 5]
    add sp, sp, #112

    ret

.global task_trampoline_asm
.extern task_exit
task_trampoline_asm:
    /* Re-enable IRQs (daifclr #2) and branch-and-link to entry in x19 */
    msr daifclr, #2
    blr x19
    bl task_exit
