.section .text
.global _start
.extern kernel_main

_start:
    /* Enable FPU in Machine State Register (MSR[FP] = bit 13) */
    mfmsr 3
    ori   3, 3, 0x2000
    mtmsr 3
    isync

    lis 1, stack_top@ha
    addi 1, 1, stack_top@l
    bl kernel_main
1:  b 1b

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:
