#ifndef KERNEL_SETUP_H
#define KERNEL_SETUP_H

#include <stddef.h>
#include <stdint.h>
#include "mm.h"
#include "irq.h"
#include "sched.h"
#include "usermode.h"
#include "disk.h"
#include "sound.h"
#include "sound_reader.h"
#include "gfx.h"
#include "kbd.h"

void kernel_setup(void);
void kputc(char c);
int  kgetc_nonblock(void);
char kgetc(void);
void kputs(const char *s);
void kprintf(const char *fmt, ...);
void khalt(void);

#endif
