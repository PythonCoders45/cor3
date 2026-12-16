.section .multiboot, "a"
.align 4
.long 0x1BADB002
.long 0x00000003
.long -(0x1BADB002 + 0x00000003)

.code32
.section .text
.global _start
.extern kernel_main

_start:
    cli
    mov $stack_top, %esp

    /* Set up identity-mapped 2MB huge pages for first 1GB (PML4 -> PDPT -> PD) */
    mov $boot_pml4, %edi
    xor %eax, %eax
    mov $3072, %ecx
    rep stosl

    mov $boot_pdpt, %eax
    or $0x03, %eax
    mov %eax, boot_pml4

    mov $boot_pd, %eax
    or $0x03, %eax
    mov %eax, boot_pdpt

    mov $0, %ecx
1:  mov %ecx, %eax
    shl $21, %eax
    or $0x83, %eax          /* Present + RW + 2MB Page */
    mov %eax, boot_pd(,%ecx,8)
    inc %ecx
    cmp $512, %ecx
    jne 1b

    /* Enable PAE in CR4 */
    mov %cr4, %eax
    or $(1 << 5), %eax
    mov %eax, %cr4

    /* Load PML4 into CR3 */
    mov $boot_pml4, %eax
    mov %eax, %cr3

    /* Enable Long Mode (LME) in EFER MSR */
    mov $0xC0000080, %ecx
    rdmsr
    or $(1 << 8), %eax
    wrmsr

    /* Enable Paging in CR0 */
    mov %cr0, %eax
    or $(1 << 31), %eax
    mov %eax, %cr0

    lgdt gdt64_ptr
    ljmp $0x08, $long_mode_start

.code64
long_mode_start:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss

    lea stack_top(%rip), %rsp
    and $-16, %rsp

    /* Enable FPU & SSE */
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

.align 16
gdt64:
    .quad 0x0000000000000000 /* 0x00: Null */
    .quad 0x00AF9A000000FFFF /* 0x08: Kernel Code 64 */
    .quad 0x00AF92000000FFFF /* 0x10: Kernel Data 64 */
    .quad 0x00AFFA000000FFFF /* 0x18: User Code 64 (Ring 3) */
    .quad 0x00AFF2000000FFFF /* 0x20: User Data 64 (Ring 3) */
gdt64_ptr:
    .word . - gdt64 - 1
    .quad gdt64

.section .stack, "aw", @nobits
.align 4096
boot_pml4: .skip 4096
boot_pdpt: .skip 4096
boot_pd:   .skip 4096
stack_bottom:
    .skip 16384
stack_top:
