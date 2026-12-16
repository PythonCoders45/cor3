#include "mm.h"
#include <string.h>

/* ---------------------------------------------------------
 * 1. Bitmap Physical Page Frame Allocator (PMM)
 * --------------------------------------------------------- */
static uint8_t  *pmm_bitmap = NULL;
static uintptr_t pmm_base   = 0;
static size_t    pmm_pages  = 0;
static size_t    pmm_used   = 0;

static inline void bitmap_set(size_t bit)   { pmm_bitmap[bit / 8] |=  (1 << (bit % 8)); }
static inline void bitmap_clear(size_t bit) { pmm_bitmap[bit / 8] &= ~(1 << (bit % 8)); }
static inline int  bitmap_test(size_t bit)  { return (pmm_bitmap[bit / 8] >> (bit % 8)) & 1; }

void *pmm_alloc_page(void) {
    for (size_t i = 0; i < pmm_pages; i++) {
        if (!bitmap_test(i)) {
            bitmap_set(i);
            pmm_used++;
            void *addr = (void *)(pmm_base + i * PAGE_SIZE);
            memset(addr, 0, PAGE_SIZE);
            return addr;
        }
    }
    return NULL; /* Out of physical memory */
}

void pmm_free_page(void *page) {
    if (!page) return;
    uintptr_t addr = (uintptr_t)page;
    if (addr < pmm_base) return;
    size_t idx = (addr - pmm_base) / PAGE_SIZE;
    if (idx < pmm_pages && bitmap_test(idx)) {
        bitmap_clear(idx);
        pmm_used--;
    }
}

size_t pmm_get_free_bytes(void) { return (pmm_pages - pmm_used) * PAGE_SIZE; }
size_t pmm_get_used_bytes(void) { return pmm_used * PAGE_SIZE; }

/* ---------------------------------------------------------
 * 2. Free-List Kernel Heap Allocator (Coalescing Blocks)
 * --------------------------------------------------------- */
typedef struct block_header {
    size_t size;
    int    free;
    struct block_header *next;
    struct block_header *prev;
} block_header_t;

#define HEADER_SIZE ((sizeof(block_header_t) + 15) & ~((size_t)15))

static block_header_t *heap_head = NULL;

static block_header_t *heap_expand(size_t min_bytes) {
    size_t total_needed = min_bytes + HEADER_SIZE;
    size_t num_pages = (total_needed + PAGE_SIZE - 1) / PAGE_SIZE;
    if (num_pages < 4) num_pages = 4; /* Grab at least 16KB at a time */

    void *first_page = pmm_alloc_page();
    if (!first_page) return NULL;
    for (size_t i = 1; i < num_pages; i++) {
        if (!pmm_alloc_page()) break;
    }

    block_header_t *blk = (block_header_t *)first_page;
    blk->size = (num_pages * PAGE_SIZE) - HEADER_SIZE;
    blk->free = 1;
    blk->next = NULL;
    blk->prev = NULL;

    if (!heap_head) {
        heap_head = blk;
    } else {
        block_header_t *cur = heap_head;
        while (cur->next) cur = cur->next;
        cur->next = blk;
        blk->prev = cur;
    }
    return blk;
}

void *kmalloc(size_t size) {
    if (size == 0) return NULL;
    size = (size + 15) & ~((size_t)15);

    block_header_t *cur = heap_head;
    while (cur) {
        if (cur->free && cur->size >= size) {
            /* Split block if enough leftover room for another header + 16 bytes */
            if (cur->size >= size + HEADER_SIZE + 16) {
                block_header_t *split = (block_header_t *)((uint8_t *)cur + HEADER_SIZE + size);
                split->size = cur->size - size - HEADER_SIZE;
                split->free = 1;
                split->next = cur->next;
                split->prev = cur;
                if (cur->next) cur->next->prev = split;
                cur->next = split;
                cur->size = size;
            }
            cur->free = 0;
            void *ptr = (uint8_t *)cur + HEADER_SIZE;
            memset(ptr, 0, size);
            return ptr;
        }
        cur = cur->next;
    }

    /* Expand heap from PMM and retry */
    if (!heap_expand(size)) return NULL;
    return kmalloc(size);
}

void kfree(void *ptr) {
    if (!ptr) return;
    block_header_t *blk = (block_header_t *)((uint8_t *)ptr - HEADER_SIZE);
    blk->free = 1;

    /* Coalesce with next block if adjacent and free */
    if (blk->next && blk->next->free &&
        (uint8_t *)blk + HEADER_SIZE + blk->size == (uint8_t *)blk->next) {
        blk->size += HEADER_SIZE + blk->next->size;
        blk->next = blk->next->next;
        if (blk->next) blk->next->prev = blk;
    }

    /* Coalesce with previous block if adjacent and free */
    if (blk->prev && blk->prev->free &&
        (uint8_t *)blk->prev + HEADER_SIZE + blk->prev->size == (uint8_t *)blk) {
        blk->prev->size += HEADER_SIZE + blk->size;
        blk->prev->next = blk->next;
        if (blk->next) blk->next->prev = blk->prev;
    }
}

void *krealloc(void *ptr, size_t size) {
    if (!ptr) return kmalloc(size);
    if (size == 0) { kfree(ptr); return NULL; }
    block_header_t *blk = (block_header_t *)((uint8_t *)ptr - HEADER_SIZE);
    if (blk->size >= size) return ptr;
    void *new_ptr = kmalloc(size);
    if (new_ptr) {
        memcpy(new_ptr, ptr, blk->size);
        kfree(ptr);
    }
    return new_ptr;
}

/* Standard C libc hooks */
void *malloc(size_t size)               { return kmalloc(size); }
void *calloc(size_t nmemb, size_t size) { return kmalloc(nmemb * size); }
void *realloc(void *ptr, size_t size)   { return krealloc(ptr, size); }
void  free(void *ptr)                   { kfree(ptr); }

void mm_init(uintptr_t mem_start, size_t mem_size) {
    uintptr_t aligned_start = (mem_start + PAGE_SIZE - 1) & ~((uintptr_t)(PAGE_SIZE - 1));
    size_t total_pages = mem_size / PAGE_SIZE;
    size_t bitmap_bytes = (total_pages + 7) / 8;
    size_t bitmap_pages = (bitmap_bytes + PAGE_SIZE - 1) / PAGE_SIZE;

    pmm_bitmap = (uint8_t *)aligned_start;
    memset(pmm_bitmap, 0, bitmap_pages * PAGE_SIZE);

    pmm_base  = aligned_start + (bitmap_pages * PAGE_SIZE);
    pmm_pages = total_pages - bitmap_pages;
    pmm_used  = 0;

    heap_head = NULL;
    heap_expand(16 * PAGE_SIZE); /* Pre-allocate initial 64KB kernel heap */
}
