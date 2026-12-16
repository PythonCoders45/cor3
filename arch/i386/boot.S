.section .multiboot
.align 4
.long 0x1BADB002
.long 0x00000003
.long -(0x1BADB002 + 0x00000003)

.section .text
.global _start
.extern kernel_main

_start:
    cli
    mov $stack_top, %esp
    and $-16, %esp

    /* Enable FPU and SSE */
    mov %cr0, %eax
    and $0xFFFB, %ax
    or $0x2, %ax
    mov %eax, %cr0

    mov %cr4, %eax
    or $0x600, %eax
    mov %eax, %cr4
    fninit

    call kernel_main
1:  hlt
    jmp 1b

.section .bss
.align 16
stack_bottom:
    .skip 16384
stack_top:
