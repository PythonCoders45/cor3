.section .text
.global cpu_switch_to
.global riscv_trap_vector
.global enter_usermode_riscv
.extern riscv_trap_handler

/* void cpu_switch_to(uint64_t **prev_sp, uint64_t *next_sp); */
cpu_switch_to:
    addi sp, sp, -112
    sd ra,  0(sp)
    sd s0,  8(sp)
    sd s1,  16(sp)
    sd s2,  24(sp)
    sd s3,  32(sp)
    sd s4,  40(sp)
    sd s5,  48(sp)
    sd s6,  56(sp)
    sd s7,  64(sp)
    sd s8,  72(sp)
    sd s9,  80(sp)
    sd s10, 88(sp)
    sd s11, 96(sp)

    sd sp, 0(a0)
    mv sp, a1

    ld ra,  0(sp)
    ld s0,  8(sp)
    ld s1,  16(sp)
    ld s2,  24(sp)
    ld s3,  32(sp)
    ld s4,  40(sp)
    ld s5,  48(sp)
    ld s6,  56(sp)
    ld s7,  64(sp)
    ld s8,  72(sp)
    ld s9,  80(sp)
    ld s10, 88(sp)
    ld s11, 96(sp)
    addi sp, sp, 112
    ret

.align 4
riscv_trap_vector:
    addi sp, sp, -128
    sd ra,  0(sp)
    sd a0,  8(sp)
    sd a1,  16(sp)
    sd a2,  24(sp)
    sd a3,  32(sp)
    sd a7,  40(sp)
    sd t0,  48(sp)
    sd t1,  56(sp)
    sd t2,  64(sp)

    csrr a0, mcause
    csrr a1, mepc
    mv   a2, sp
    call riscv_trap_handler
    csrw mepc, a0

    ld ra,  0(sp)
    ld a0,  8(sp)
    ld a1,  16(sp)
    ld a2,  24(sp)
    ld a3,  32(sp)
    ld a7,  40(sp)
    ld t0,  48(sp)
    ld t1,  56(sp)
    ld t2,  64(sp)
    addi sp, sp, 128
    mret

/* void enter_usermode_riscv(void (*entry)(void), uint64_t user_sp); */
enter_usermode_riscv:
    csrw mepc, a0
    mv   sp, a1
    li   t0, (3 << 11)
    csrc mstatus, t0      /* Clear MPP -> U-Mode (00) */
    li   t0, (1 << 7)
    csrs mstatus, t0      /* Set MPIE=1 */
    mret

.global task_trampoline_asm
.extern task_exit
task_trampoline_asm:
    csrs mstatus, 8
    jalr s0
    call task_exit
