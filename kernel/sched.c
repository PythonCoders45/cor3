#include "sched.h"
#include "mm.h"
#include "irq.h"
#include "setup.h"

extern void cpu_switch_to(uint64_t **prev_sp, uint64_t *next_sp);
extern void task_trampoline_asm(void);

static task_t tasks[MAX_TASKS];
static int current_task = 0;
static int sched_ready  = 0;

void sched_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        tasks[i].id = i;
        tasks[i].state = TASK_UNUSED;
        tasks[i].sp = NULL;
        tasks[i].stack_base = NULL;
    }
    tasks[0].id    = 0;
    tasks[0].name  = "kernel_main";
    tasks[0].state = TASK_RUNNING;
    current_task   = 0;
    sched_ready    = 1;
}

int task_create(const char *name, void (*entry)(void)) {
    irq_disable();
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_UNUSED) {
            uint8_t *stack = (uint8_t *)kmalloc(TASK_STACK_SIZE);
            if (!stack) { irq_enable(); return -1; }

            uint64_t *sp = (uint64_t *)(stack + TASK_STACK_SIZE);
#if defined(__aarch64__)
            sp -= 14;
            for (int j = 0; j < 14; j++) sp[j] = 0;
            sp[0]  = (uint64_t)entry;               /* x19 */
            sp[11] = (uint64_t)task_trampoline_asm; /* x30 (LR) */
#elif defined(__x86_64__)
            sp -= 7;
            for (int j = 0; j < 7; j++) sp[j] = 0;
            sp[0] = (uint64_t)entry;                /* r15 */
            sp[6] = (uint64_t)task_trampoline_asm;  /* ret addr */
#elif defined(__riscv)
            sp -= 14;
            for (int j = 0; j < 14; j++) sp[j] = 0;
            sp[0] = (uint64_t)task_trampoline_asm;  /* ra */
            sp[1] = (uint64_t)entry;                /* s0 */
#endif
            tasks[i].id         = i;
            tasks[i].name       = name;
            tasks[i].stack_base = stack;
            tasks[i].sp         = sp;
            tasks[i].state      = TASK_READY;
            irq_enable();
            return i;
        }
    }
    irq_enable();
    return -1;
}

void schedule(void) {
    if (!sched_ready) return;
    int prev = current_task;
    int next = -1;
    for (int i = 1; i <= MAX_TASKS; i++) {
        int idx = (prev + i) % MAX_TASKS;
        if (tasks[idx].state == TASK_READY) { next = idx; break; }
    }
    if (next == -1 || next == prev) return;
    if (tasks[prev].state == TASK_RUNNING) tasks[prev].state = TASK_READY;
    tasks[next].state = TASK_RUNNING;
    current_task = next;
    cpu_switch_to(&tasks[prev].sp, tasks[next].sp);
}

void task_yield(void) {
    irq_disable();
    schedule();
    irq_enable();
}

void task_exit(void) {
    irq_disable();
    tasks[current_task].state = TASK_ZOMBIE;
    schedule();
    khalt();
}

int task_current_id(void) { return current_task; }

void sched_ps(void) {
    const char *state_names[] = { "UNUSED", "READY", "RUNNING", "ZOMBIE" };
    kprintf("  PID  STATE     NAME\n");
    kprintf("  ---  --------  ----------------\n");
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state != TASK_UNUSED) {
            kprintf("  %-3d  %-8s  %s\n",
                    tasks[i].id, state_names[tasks[i].state], tasks[i].name);
        }
    }
}
