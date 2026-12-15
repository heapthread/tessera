/* Host test: page allocator against a shadow bitmap with random alloc/free. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "palloc.h"
#define BASE 0x24000000u
#define N 512u
static unsigned char shadow[N];
static int fail(const char *m) { printf("FAIL: %s\n", m); return 1; }
int main(void)
{
    pa_init(BASE, N);
    if (pa_free_count() != N || pa_total() != N) return fail("init");
    if (pa_alloc(0) || pa_alloc(N + 1)) return fail("bad sizes");
    struct { uint32_t pa, n; } live[64]; int nl = 0;
    srand(1);
    for (int it = 0; it < 20000; it++) {
        if (nl < 64 && (rand() & 1)) {
            uint32_t n = 1 + (uint32_t)rand() % 9, pa = pa_alloc(n);
            if (!pa) continue;
            uint32_t s = (pa - BASE) / PAGE_SIZE;
            for (uint32_t k = s; k < s + n; k++) { if (shadow[k]) return fail("overlap"); shadow[k] = 1; }
            live[nl].pa = pa; live[nl].n = n; nl++;
        } else if (nl) {
            int i = rand() % nl;
            if (pa_free(live[i].pa, live[i].n)) return fail("free");
            if (!pa_free(live[i].pa, live[i].n)) return fail("double free accepted");
            uint32_t s = (live[i].pa - BASE) / PAGE_SIZE;
            for (uint32_t k = s; k < s + live[i].n; k++) shadow[k] = 0;
            live[i] = live[--nl];
        }
        uint32_t used = 0; for (uint32_t k = 0; k < N; k++) used += shadow[k];
        if (pa_free_count() != N - used) return fail("count");
    }
    for (int i = 0; i < nl; i++) pa_free(live[i].pa, live[i].n);
    if (pa_free_count() != N) return fail("final");
    if (pa_free(BASE + 1, 1) == 0 || pa_free(BASE - 4096, 1) == 0) return fail("range checks");
    puts("palloc_test: OK");
    return 0;
}
