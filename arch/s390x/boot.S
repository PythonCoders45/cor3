.section .text
.global _start
.extern kernel_main

_start:
    larl %r15, stack_top
    aghi %r15, -160
    brasl %r14, kernel_main
1:  j 1b

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:
