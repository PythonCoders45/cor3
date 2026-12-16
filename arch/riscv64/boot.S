.section .text
.global _start
.extern kernel_main

_start:
    /* Enable Floating-Point Unit (mstatus.FS = Initial/Dirty) */
    li t0, (1 << 13)
    csrs mstatus, t0
    fssr zero

    la sp, stack_top
    call kernel_main
1:  wfi
    j 1b

.section .stack, "aw", @nobits
.align 16
stack_bottom:
    .skip 16384
stack_top:
