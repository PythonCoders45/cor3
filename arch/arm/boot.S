.section .text
.global _start
.extern kernel_main

_start:
    /* Enable VFP/NEON in CPACR */
    mrc p15, 0, r0, c1, c0, 2
    orr r0, r0, #(0xF << 20)
    mcr p15, 0, r0, c1, c0, 2
    isb
    mov r0, #0x40000000
    vmsr fpexc, r0

    ldr sp, =stack_top
    bl kernel_main
1:  wfi
    b 1b

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:
