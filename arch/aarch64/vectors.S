.section .text
.align 11
.global exception_vectors
.global enter_usermode_arm64
.extern irq_handler_c
.extern sync_exception_c

.macro SAVE_REGS
    sub sp, sp, #256
    stp x0,  x1,  [sp, #16 * 0]
    stp x2,  x3,  [sp, #16 * 1]
    stp x4,  x5,  [sp, #16 * 2]
    stp x6,  x7,  [sp, #16 * 3]
    stp x8,  x9,  [sp, #16 * 4]
    stp x10, x11, [sp, #16 * 5]
    stp x12, x13, [sp, #16 * 6]
    stp x14, x15, [sp, #16 * 7]
    stp x16, x17, [sp, #16 * 8]
    stp x18, x19, [sp, #16 * 9]
    stp x20, x21, [sp, #16 * 10]
    stp x22, x23, [sp, #16 * 11]
    stp x24, x25, [sp, #16 * 12]
    stp x26, x27, [sp, #16 * 13]
    stp x28, x29, [sp, #16 * 14]
    mrs x0, elr_el1
    mrs x1, spsr_el1
    stp x30, x0,  [sp, #16 * 15]
.endm

.macro RESTORE_REGS
    ldp x30, x0,  [sp, #16 * 15]
    msr elr_el1, x0
    ldp x28, x29, [sp, #16 * 14]
    ldp x26, x27, [sp, #16 * 13]
    ldp x24, x25, [sp, #16 * 12]
    ldp x22, x23, [sp, #16 * 11]
    ldp x20, x21, [sp, #16 * 10]
    ldp x18, x19, [sp, #16 * 9]
    ldp x16, x17, [sp, #16 * 8]
    ldp x14, x15, [sp, #16 * 7]
    ldp x12, x13, [sp, #16 * 6]
    ldp x10, x11, [sp, #16 * 5]
    ldp x8,  x9,  [sp, #16 * 4]
    ldp x6,  x7,  [sp, #16 * 3]
    ldp x4,  x5,  [sp, #16 * 2]
    ldp x2,  x3,  [sp, #16 * 1]
    ldp x0,  x1,  [sp, #16 * 0]
    add sp, sp, #256
.endm

.macro VECTOR_ENTRY label
.align 7
    b \label
.endm

exception_vectors:
    VECTOR_ENTRY sync_stub
    VECTOR_ENTRY irq_stub
    VECTOR_ENTRY fiq_stub
    VECTOR_ENTRY serr_stub

    VECTOR_ENTRY sync_stub
    VECTOR_ENTRY irq_stub
    VECTOR_ENTRY fiq_stub
    VECTOR_ENTRY serr_stub

    /* Lower EL using AArch64 (User Mode EL0 -> Kernel EL1) */
    VECTOR_ENTRY sync_stub
    VECTOR_ENTRY irq_stub
    VECTOR_ENTRY fiq_stub
    VECTOR_ENTRY serr_stub

    VECTOR_ENTRY sync_stub
    VECTOR_ENTRY irq_stub
    VECTOR_ENTRY fiq_stub
    VECTOR_ENTRY serr_stub

sync_stub:
    SAVE_REGS
    mrs x0, esr_el1
    mrs x1, elr_el1
    mrs x2, far_el1
    mov x3, sp
    bl sync_exception_c
    RESTORE_REGS
    eret

irq_stub:
    SAVE_REGS
    bl irq_handler_c
    RESTORE_REGS
    eret

fiq_stub:
serr_stub:
    wfe
    b fiq_stub

/* void enter_usermode_arm64(void (*entry)(void), uint64_t user_sp); */
enter_usermode_arm64:
    msr sp_el0, x1
    msr elr_el1, x0
    mov x2, #0          /* SPSR_EL1 = 0x0 (EL0t, interrupts unmasked) */
    msr spsr_el1, x2
    eret
