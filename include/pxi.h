#ifndef TESSERA_PXI_H
#define TESSERA_PXI_H
#include <stdint.h>
#include "pxi_proto.h"

typedef struct {
    uint32_t irqs;        /* FIFO IRQs handled */
    uint32_t bells;       /* doorbell words received */
    uint32_t fifo_errors; /* PXI_CNT error flag seen (read-empty / send-full) */
    uint32_t dropped;     /* doorbells not sent (send FIFO full) or replies dropped */
    uint32_t stale;       /* replies whose tag matched no outstanding call */
} pxi_stats_t;
extern pxi_stats_t pxi_stats;

void     pxi_hw_init(void);            /* flush FIFOs, enable them and the not-empty IRQ; sync byte = 0 */
void     pxi_irq(void);                /* IRQ handler body: drain FIFO, ack error */
void     pxi_sync_set(uint8_t b);
uint8_t  pxi_sync_get(void);

#if defined(TESSERA_ARM11)
/* Initialise shared rings, announce ready, wait for ARM9 to attach. PXI_OK or PXI_ERR_TIMEOUT / PXI_ERR_REMOTE. */
int pxi11_start(uint32_t timeout_ms);
/* Synchronous request with timeout. reply->cmd has PXI_CMD_REPLY set. */
int pxi11_call(uint16_t svc, uint16_t cmd, const uint32_t args[4], pxi_msg_t *reply, uint32_t timeout_ms);
#elif defined(TESSERA_ARM9)
typedef void (*pxi9_handler_t)(const pxi_msg_t *req, pxi_msg_t *rep);
void pxi9_attach(void);                           /* waits for ARM11 ready, then announces attach */
void pxi9_service(pxi9_handler_t h);              /* drain FIFO + request ring, send replies */
#endif

#endif
