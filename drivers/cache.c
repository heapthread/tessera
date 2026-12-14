/* Cache maintenance by MVA, used around PXI ring handoffs. Same CP15 c7 encodings on ARM946E-S and ARM11 MPCore
 * (ARM946E-S TRM / ARM11 MPCore TRM): c7,c10,1 clean D line; c7,c6,1 invalidate D line; c7,c10,4 drain write buffer / DSB.
 * Harmless when the D-cache is off. Line size 32 on both cores. */
#include <stdint.h>
#include "ring.h"

#define LINE 32u

void ring_hook_clean(const void *p, uint32_t len)
{
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)(LINE - 1), e = (uintptr_t)p + len;
    for (; a < e; a += LINE)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");
}

void ring_hook_invalidate(const void *p, uint32_t len)
{
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)(LINE - 1), e = (uintptr_t)p + len;
    for (; a < e; a += LINE)
        __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(a) : "memory");
}

void ring_hook_barrier(void)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");
}
