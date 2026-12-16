#ifndef KERNEL_IRQ_H
#define KERNEL_IRQ_H

#include <stdint.h>

/* Initialize CPU Interrupt Vectors, GIC, and 100Hz System Timer */
void irq_init(void);

/* Enable/Disable hardware interrupts globally */
void irq_enable(void);
void irq_disable(void);

/* System timer uptime & blocking delay */
uint64_t uptime_ms(void);
void     sleep_ms(uint64_t ms);

#endif
