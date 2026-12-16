.section .text
.global _start
.extern kernel_main

_start:
    mfc0 $t0, $12
    lui  $t1, 0x2000
    or   $t0, $t0, $t1
    mtc0 $t0, $12

    dla $sp, stack_top
    jal kernel_main
    nop
1:  wait
    b 1b
    nop

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:
