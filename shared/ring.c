#include "ring.h"

void ring_init(ring_t *r)
{
    volatile uint32_t *w = (volatile uint32_t *)r;
    for (uint32_t i = 0; i < sizeof *r / 4; i++)
        w[i] = 0;
    ring_hook_clean(r, sizeof *r);
}

int ring_push(ring_t *r, const pxi_msg_t *m)
{
    ring_hook_invalidate((const void *)&r->head, 4);
    uint32_t head = r->head, tail = r->tail;   /* tail is ours */
    uint32_t used = tail - head;
    if (used > RING_SLOTS) return PXI_ERR_CORRUPT;
    if (used == RING_SLOTS) return PXI_ERR_FULL;

    ring_slot_t *s = &r->slot[tail & (RING_SLOTS - 1)];
    volatile uint32_t *d = (volatile uint32_t *)&s->m;
    const uint32_t *src = (const uint32_t *)m;
    for (uint32_t i = 0; i < sizeof(pxi_msg_t) / 4; i++)
        d[i] = src[i];
    ring_hook_clean(s, sizeof *s);
    ring_hook_barrier();                 /* slot contents before the index that publishes them */
    r->tail = tail + 1;
    ring_hook_clean((const void *)&r->tail, 4);
    return PXI_OK;
}

int ring_pop(ring_t *r, pxi_msg_t *m)
{
    ring_hook_invalidate((const void *)&r->tail, 4);
    uint32_t tail = r->tail, head = r->head;   /* head is ours */
    uint32_t used = tail - head;
    if (used == 0) return PXI_ERR_EMPTY;
    if (used > RING_SLOTS) return PXI_ERR_CORRUPT;

    ring_slot_t *s = &r->slot[head & (RING_SLOTS - 1)];
    ring_hook_invalidate(s, sizeof *s);
    const volatile uint32_t *src = (const volatile uint32_t *)&s->m;
    uint32_t *d = (uint32_t *)m;
    for (uint32_t i = 0; i < sizeof(pxi_msg_t) / 4; i++)
        d[i] = src[i];
    ring_hook_barrier();                 /* finish reading the slot before freeing it */
    r->head = head + 1;
    ring_hook_clean((const void *)&r->head, 4);
    return PXI_OK;
}
