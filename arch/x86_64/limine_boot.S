.code64
.section .text
.global limine_entry
.extern kernel_main

limine_entry:
    cli
    lea stack_top(%rip), %rsp
    and $-16, %rsp

    /* Build 10-byte GDTR on the stack using full 64-bit address of gdt64 */
    lea gdt64(%rip), %rax
    pushq %rax
    subq $2, %rsp
    movw $(gdt64_end - gdt64 - 1), (%rsp)
    lgdt (%rsp)
    addq $10, %rsp

    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss

    lea 1f(%rip), %rax
    pushq $0x08
    pushq %rax
    lretq

1:
    mov %cr0, %rax
    and $~(1 << 2), %ax
    or $(1 << 1), %ax
    mov %rax, %cr0
    mov %cr4, %rax
    or $(3 << 9), %rax
    mov %rax, %cr4
    fninit

    call kernel_main
2:  cli
    hlt
    jmp 2b

.section .rodata
.align 16
gdt64:
    .quad 0x0000000000000000 /* 0x00: Null */
    .quad 0x00AF9A000000FFFF /* 0x08: Kernel Code 64 */
    .quad 0x00AF92000000FFFF /* 0x10: Kernel Data 64 */
    .quad 0x00AFFA000000FFFF /* 0x18: User Code 64 (Ring 3) */
    .quad 0x00AFF2000000FFFF /* 0x20: User Data 64 (Ring 3) */
gdt64_end:

.section .stack, "aw", @nobits
.align 16
stack_bottom:
    .skip 32768
stack_top:
