/* Single-producer single-consumer ring of pxi_msg_t in memory shared by two CPUs.
 * head is written only by the consumer, tail only by the producer; each lives in its own 32-byte
 * cache line, and each slot occupies a full line, so clean/invalidate by line never touches the other side's data.
 * Indices run freely (mod 2^32); count = tail - head. */
#ifndef TESSERA_RING_H
#define TESSERA_RING_H
#include <stdint.h>
#include "pxi_proto.h"

#define RING_SLOTS 16u   /* power of two */

typedef struct { pxi_msg_t m; uint32_t pad; } ring_slot_t;
_Static_assert(sizeof(ring_slot_t) == 32, "slot = one cache line");

typedef struct __attribute__((aligned(32))) {
    volatile uint32_t head;  uint32_t pad_h[7];
    volatile uint32_t tail;  uint32_t pad_t[7];
    ring_slot_t slot[RING_SLOTS];
} ring_t;

/* Platform hooks (provided by drivers/cache.c on target, by the test on host). */
void ring_hook_clean(const void *p, uint32_t len);       /* write back dirty lines + drain */
void ring_hook_invalidate(const void *p, uint32_t len);  /* drop cached copy so the next read hits memory */
void ring_hook_barrier(void);                            /* order prior stores before later stores */

void ring_init(ring_t *r);                 /* owner only, before the other side attaches */
int  ring_push(ring_t *r, const pxi_msg_t *m);  /* 0, PXI_ERR_FULL, PXI_ERR_CORRUPT */
int  ring_pop(ring_t *r, pxi_msg_t *m);         /* 0, PXI_ERR_EMPTY, PXI_ERR_CORRUPT */

#endif
