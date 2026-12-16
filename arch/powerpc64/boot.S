.section .text
.global _start
.extern kernel_main

_start:
    mfmsr 3
    ori   3, 3, 0x2000
    mtmsr 3
    isync

    lis 1, stack_top@highest
    ori 1, 1, stack_top@higher
    sldi 1, 1, 32
    oris 1, 1, stack_top@h
    ori 1, 1, stack_top@l
    bl kernel_main
1:  b 1b

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:
