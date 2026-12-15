#include "palloc.h"

static uint32_t base_pa, total, nfree;
static uint32_t bm[PA_MAX_PAGES / 32];          /* bit set = allocated */

static int  used(uint32_t i) { return (bm[i >> 5] >> (i & 31u)) & 1u; }
static void setb(uint32_t i, int v) { if (v) bm[i >> 5] |= 1u << (i & 31u); else bm[i >> 5] &= ~(1u << (i & 31u)); }

void pa_init(uint32_t base, uint32_t n)
{
    if (n > PA_MAX_PAGES) n = PA_MAX_PAGES;
    base_pa = base; total = n; nfree = n;
    for (uint32_t i = 0; i < PA_MAX_PAGES / 32; i++) bm[i] = 0;
}

uint32_t pa_alloc(uint32_t n)
{
    if (!n || n > nfree) return 0;
    uint32_t run = 0;
    for (uint32_t i = 0; i < total; i++) {
        run = used(i) ? 0 : run + 1;
        if (run == n) {
            uint32_t s = i + 1 - n;
            for (uint32_t k = s; k <= i; k++) setb(k, 1);
            nfree -= n;
            return base_pa + s * PAGE_SIZE;
        }
    }
    return 0;
}

int pa_free(uint32_t pa, uint32_t n)
{
    if (pa < base_pa || (pa & (PAGE_SIZE - 1u))) return -1;
    uint32_t s = (pa - base_pa) / PAGE_SIZE;
    if (!n || s + n > total) return -1;
    for (uint32_t k = s; k < s + n; k++) if (!used(k)) return -1;
    for (uint32_t k = s; k < s + n; k++) setb(k, 0);
    nfree += n;
    return 0;
}

uint32_t pa_free_count(void) { return nfree; }
uint32_t pa_total(void) { return total; }
