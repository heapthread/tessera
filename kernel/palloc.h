/* Physical page allocator (4 KiB pages) over one contiguous pool. First fit, bitmap. Not interrupt safe: callers hold IRQs off. */
#ifndef TESSERA_PALLOC_H
#define TESSERA_PALLOC_H
#include <stdint.h>
#define PAGE_SIZE 4096u
#define PA_MAX_PAGES 8192u
void     pa_init(uint32_t base, uint32_t npages);
uint32_t pa_alloc(uint32_t n);                 /* n contiguous pages -> physical address, 0 if none */
int      pa_free(uint32_t pa, uint32_t n);     /* 0 ok, -1 if any page was not allocated (nothing is changed) */
uint32_t pa_free_count(void);
uint32_t pa_total(void);
#endif
