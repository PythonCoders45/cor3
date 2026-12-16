.code64
.section .text
.global cpu_switch_to
.global x86_irq0_stub
.global x86_syscall_stub
.global enter_usermode_x86
.extern x86_timer_tick
.extern syscall_dispatch

/* void cpu_switch_to(uint64_t **prev_sp, uint64_t *next_sp); */
cpu_switch_to:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15

    mov %rsp, (%rdi)
    mov %rsi, %rsp

    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret

x86_irq0_stub:
    push %rax
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    push %r8
    push %r9
    push %r10
    push %r11
    call x86_timer_tick
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rdi
    pop %rsi
    pop %rdx
    pop %rcx
    pop %rax
    iretq

x86_syscall_stub:
    /* RAX=num, RDI=a1, RSI=a2, RDX=a3 */
    push %rcx
    push %r11
    mov %rdx, %rcx
    mov %rsi, %rdx
    mov %rdi, %rsi
    mov %rax, %rdi
    call syscall_dispatch
    pop %r11
    pop %rcx
    iretq

/* void enter_usermode_x86(void (*entry)(void), uint64_t user_sp); */
enter_usermode_x86:
    cli
    mov $0x23, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs

    pushq $0x23       /* User SS (0x20 | RPL 3) */
    pushq %rsi        /* User RSP */
    pushq $0x202      /* RFLAGS with IF=1 */
    pushq $0x1B       /* User CS (0x18 | RPL 3) */
    pushq %rdi        /* User RIP */
    iretq

.global task_trampoline_asm
.extern task_exit
task_trampoline_asm:
    sti
    call *%r15
    call task_exit
