#ifndef KERNEL_SCHED_H
#define KERNEL_SCHED_H

#include <stdint.h>
#include <stddef.h>

#define MAX_TASKS      16
#define TASK_STACK_SIZE 8192

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_ZOMBIE
} task_state_t;

typedef struct task {
    int          id;
    const char  *name;
    task_state_t state;
    uint64_t    *sp;
    uint8_t     *stack_base;
} task_t;

void sched_init(void);
int  task_create(const char *name, void (*entry)(void));
void schedule(void);
void task_yield(void);
void task_exit(void);
int  task_current_id(void);
void sched_ps(void);

#endif
