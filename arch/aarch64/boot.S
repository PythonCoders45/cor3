.section .text
.global _start
.extern kernel_main

_start:
    /* Immediate hardware heartbeat: print "BOOT\r\n" to PL011 UART (0x09000000) */
    movz x1, #0x0900, lsl #16
    mov  w2, #'B'
    str  w2, [x1]
    mov  w2, #'O'
    str  w2, [x1]
    mov  w2, #'O'
    str  w2, [x1]
    mov  w2, #'T'
    str  w2, [x1]
    mov  w2, #'\r'
    str  w2, [x1]
    mov  w2, #'\n'
    str  w2, [x1]

    /* Enable FP/SIMD at EL1 (CPACR_EL1.FPEN = 0b11) */
    mov x0, #(3 << 20)
    msr cpacr_el1, x0
    isb

    ldr x0, =stack_top
    mov sp, x0

    bl kernel_main
1:  wfe
    b 1b

.section .stack, "aw", @nobits
.align 16
stack_bottom:
    .skip 16384
stack_top:
