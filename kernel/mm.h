#ifndef KERNEL_MM_H
#define KERNEL_MM_H

#include <stddef.h>
#include <stdint.h>

#define PAGE_SIZE 4096

/* Initialize Physical Page Allocator and Free-List Heap */
void mm_init(uintptr_t mem_start, size_t mem_size);

/* Physical 4KB Page Frame Allocator */
void *pmm_alloc_page(void);
void  pmm_free_page(void *page);
size_t pmm_get_free_bytes(void);
size_t pmm_get_used_bytes(void);

/* Standard Free-List Heap (also backs musl malloc/calloc/realloc/free) */
void *kmalloc(size_t size);
void  kfree(void *ptr);
void *krealloc(void *ptr, size_t size);

#endif
