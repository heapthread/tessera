/* Host test of the SPSC ring: basic semantics, wraparound, full/empty, corruption detection, and a two-thread stress run. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ring.h"

void ring_hook_clean(const void *p, uint32_t n) { (void)p; (void)n; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
void ring_hook_invalidate(const void *p, uint32_t n) { (void)p; (void)n; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
void ring_hook_barrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static pxi_msg_t mk(uint32_t i)
{
    pxi_msg_t m; memset(&m, 0, sizeof m);
    m.service = (uint16_t)i; m.cmd = (uint16_t)(i >> 16); m.tag = i; m.len = 16;
    for (int k = 0; k < 4; k++) m.args[k] = i * 2654435761u + (uint32_t)k;
    return m;
}
static int same(const pxi_msg_t *a, const pxi_msg_t *b) { return memcmp(a, b, sizeof *a) == 0; }

static ring_t R;
#define STRESS_N 2000000u

static void *producer(void *arg)
{
    (void)arg;
    for (uint32_t i = 0; i < STRESS_N;) {
        pxi_msg_t m = mk(i);
        int rc = ring_push(&R, &m);
        if (rc == 0) i++; else CHECK(rc == PXI_ERR_FULL);
    }
    return NULL;
}

int main(void)
{
    pxi_msg_t m, o;
    ring_init(&R);
    CHECK(ring_pop(&R, &o) == PXI_ERR_EMPTY);

    /* fill to capacity, then full */
    for (uint32_t i = 0; i < RING_SLOTS; i++) { m = mk(i); CHECK(ring_push(&R, &m) == 0); }
    m = mk(999);
    CHECK(ring_push(&R, &m) == PXI_ERR_FULL);
    for (uint32_t i = 0; i < RING_SLOTS; i++) { CHECK(ring_pop(&R, &o) == 0); m = mk(i); CHECK(same(&o, &m)); }
    CHECK(ring_pop(&R, &o) == PXI_ERR_EMPTY);

    /* wraparound across many laps, including index wrap at 2^32 */
    R.head = 0xFFFFFFF0u; R.tail = 0xFFFFFFF0u;
    for (uint32_t i = 0; i < 100; i++) {
        m = mk(i); CHECK(ring_push(&R, &m) == 0);
        m = mk(i + 1000); CHECK(ring_push(&R, &m) == 0);
        CHECK(ring_pop(&R, &o) == 0); m = mk(i); CHECK(same(&o, &m));
        CHECK(ring_pop(&R, &o) == 0); m = mk(i + 1000); CHECK(same(&o, &m));
    }
    CHECK(R.tail - R.head == 0);

    /* corrupt indices are detected, not followed */
    ring_init(&R);
    R.tail = RING_SLOTS + 5;
    CHECK(ring_pop(&R, &o) == PXI_ERR_CORRUPT);
    CHECK(ring_push(&R, &m) == PXI_ERR_CORRUPT);

    /* two-thread stress: ordering and payload integrity */
    ring_init(&R);
    pthread_t t;
    pthread_create(&t, NULL, producer, NULL);
    for (uint32_t i = 0; i < STRESS_N;) {
        int rc = ring_pop(&R, &o);
        if (rc == 0) { m = mk(i); CHECK(same(&o, &m)); i++; }
        else CHECK(rc == PXI_ERR_EMPTY);
    }
    pthread_join(t, NULL);
    CHECK(ring_pop(&R, &o) == PXI_ERR_EMPTY);

    printf("ring_test: OK (%u msgs through 2 threads)\n", STRESS_N);
    return 0;
}
