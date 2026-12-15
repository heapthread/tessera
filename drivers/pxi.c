/* PXI driver, shared by both CPUs. FIFO = doorbell; messages travel in SPSC rings in AXIWRAM; sync byte = handshake/fault flag. */
#include "pxi.h"
#include "ring.h"
#include "sys.h"
#include "hw/pxi.h"

typedef struct __attribute__((aligned(32))) {
    uint32_t magic, version, pad[6];
    ring_t req;   /* ARM11 -> ARM9 */
    ring_t rep;   /* ARM9 -> ARM11 */
} pxi_shared_t;

#define SHARED ((pxi_shared_t *)PXI_SHARED_BASE)
_Static_assert(sizeof(pxi_shared_t) <= 0x1000, "shared region is 4 KiB");

pxi_stats_t pxi_stats;

#define CNT_RUN (PXI_CNT_ENABLE | PXI_CNT_RECV_NE_IRQ)

void pxi_hw_init(void)
{
    PXI_SYNC = 0;                                    /* send byte 0, sync IRQ disabled */
    PXI_CNT  = PXI_CNT_SEND_FLUSH | PXI_CNT_ERROR | CNT_RUN;
}

void pxi_sync_set(uint8_t b) { PXI_SYNC = (uint32_t)b << PXI_SYNC_SEND_SHIFT; }
uint8_t pxi_sync_get(void)   { return (uint8_t)PXI_SYNC_RECV_BYTE(PXI_SYNC); }

static void drain(void)
{
    for (uint32_t n = 0; n < 64 && !(PXI_CNT & PXI_CNT_RECV_EMPTY); n++) {
        (void)PXI_RECV;                              /* word itself is only a doorbell */
        pxi_stats.bells++;
    }
    if (PXI_CNT & PXI_CNT_ERROR) {
        pxi_stats.fifo_errors++;
        PXI_CNT = PXI_CNT_ERROR | CNT_RUN;           /* write 1 to ack */
    }
}

void pxi_irq(void) { pxi_stats.irqs++; drain(); }

static void bell(uint32_t word)
{
    if (PXI_CNT & PXI_CNT_SEND_FULL) { pxi_stats.dropped++; return; }  /* remote will still drain the ring */
    PXI_SEND = word;
}

#if defined(TESSERA_ARM11)

int pxi11_start(uint32_t timeout_ms)
{
    pxi_shared_t *s = SHARED;
    ring_init(&s->req);
    ring_init(&s->rep);
    s->magic = PXI_SHARED_MAGIC;
    s->version = 1;
    ring_hook_clean(s, 32);
    pxi_sync_set(PXI_ST_ARM11_READY);

    uint32_t t0 = sys_ms(), spins = 0, max = timeout_ms * 4096u;
    for (;;) {
        uint8_t b = pxi_sync_get();
        if (b == PXI_ST_ARM9_ATTACH) return PXI_OK;
        if ((b & 0xF0u) == PXI_ST_FAULT_BASE) return PXI_ERR_REMOTE;
        if ((uint32_t)(sys_ms() - t0) >= timeout_ms || ++spins > max) return PXI_ERR_TIMEOUT;
    }
}

/* Kernel hooks (kernel/pxi_hooks.c): serialise callers and let other threads run while waiting. Defaults suit the single-threaded M1-M3 code. */
__attribute__((weak)) void pxi_lock(void) { }
__attribute__((weak)) void pxi_unlock(void) { }
__attribute__((weak)) void pxi_wait(void) { __asm__ volatile("wfi"); }

static int pxi11_call_locked(uint16_t svc, uint16_t cmd, const uint32_t args[4], pxi_msg_t *reply, uint32_t timeout_ms)
{
    static uint32_t next_tag;
    pxi_shared_t *s = SHARED;
    pxi_msg_t m;
    uint32_t tag = ++next_tag;

    m.service = svc; m.cmd = cmd; m.tag = tag; m.len = 16;
    for (int i = 0; i < 4; i++) m.args[i] = args ? args[i] : 0;
    int rc = ring_push(&s->req, &m);
    if (rc) return rc;
    bell(PXI_BELL_REQ);

    uint32_t t0 = sys_ms(), spins = 0, max = timeout_ms * 4096u;
    for (;;) {
        drain();
        pxi_msg_t r;
        while ((rc = ring_pop(&s->rep, &r)) == PXI_OK) {
            if (r.tag != tag) { pxi_stats.stale++; continue; }
            *reply = r;
            return (r.cmd == PXI_CMD_ERROR) ? PXI_ERR_PROTO : PXI_OK;
        }
        if (rc == PXI_ERR_CORRUPT) return rc;
        if ((pxi_sync_get() & 0xF0u) == PXI_ST_FAULT_BASE) return PXI_ERR_REMOTE;
        if ((uint32_t)(sys_ms() - t0) >= timeout_ms || ++spins > max) return PXI_ERR_TIMEOUT;
        if (spins > 64) pxi_wait();   /* long waits (SD): sleep until the PXI or timer IRQ instead of hammering AXIWRAM, which the ARM9 is writing */
    }
}

int pxi11_call(uint16_t svc, uint16_t cmd, const uint32_t args[4], pxi_msg_t *reply, uint32_t timeout_ms)
{
    pxi_lock();
    int rc = pxi11_call_locked(svc, cmd, args, reply, timeout_ms);
    pxi_unlock();
    return rc;
}

#elif defined(TESSERA_ARM9)

void pxi9_attach(void)
{
    pxi_shared_t *s = SHARED;
    for (;;) {
        if (pxi_sync_get() == PXI_ST_ARM11_READY) {
            ring_hook_invalidate(s, 32);
            if (s->magic == PXI_SHARED_MAGIC && s->version == 1) break;
        }
    }
    pxi_sync_set(PXI_ST_ARM9_ATTACH);
}

void pxi9_service(pxi9_handler_t h)
{
    pxi_shared_t *s = SHARED;
    pxi_msg_t q, r;
    int rc;
    drain();
    while ((rc = ring_pop(&s->req, &q)) == PXI_OK) {
        r.service = q.service; r.cmd = (uint16_t)(q.cmd | PXI_CMD_REPLY); r.tag = q.tag; r.len = 0;
        for (int i = 0; i < 4; i++) r.args[i] = 0;
        h(&q, &r);
        uint32_t spins = 0;
        while (ring_push(&s->rep, &r) != PXI_OK)
            if (++spins > 200000u) { pxi_stats.dropped++; break; }   /* ARM11 not draining: give up, don't hang */
        bell(PXI_BELL_REP);
    }
    if (rc == PXI_ERR_CORRUPT) pxi_sync_set(PXI_ST_FAULT_BASE | 0xCu);
}

#endif
