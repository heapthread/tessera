/* PXI registers (ARM9 <-> ARM11 mailbox). Same layout on both sides, different base.
 * Source: 3dbrew "PXI" page (fetched 2026-12-14). Offsets/bits below are exactly as listed there.
 * PXI_SEND/PXI_RECV bit layouts are not documented beyond "32-bit FIFO word"; Tessera treats them as opaque words. */
#ifndef TESSERA_HW_PXI_H
#define TESSERA_HW_PXI_H
#include <stdint.h>

#if defined(TESSERA_ARM9)
#define PXI_BASE 0x10008000u   /* PXI_SYNC9/CNT9/SEND9/RECV9 */
#elif defined(TESSERA_ARM11)
#define PXI_BASE 0x10163000u   /* PXI_SYNC11/CNT11/SEND11/RECV11 */
#else
#error "define TESSERA_ARM9 or TESSERA_ARM11"
#endif

#define PXI_SYNC (*(volatile uint32_t *)(PXI_BASE + 0x0u))
#define PXI_CNT  (*(volatile uint16_t *)(PXI_BASE + 0x4u))   /* 3dbrew: 2 bytes wide */
#define PXI_SEND (*(volatile uint32_t *)(PXI_BASE + 0x8u))
#define PXI_RECV (*(volatile uint32_t *)(PXI_BASE + 0xCu))

/* PXI_SYNC: bits 0-7 RO = remote's bits 8-15; bits 8-15 RW = byte sent to remote;
 * bit 29/30 trigger remote sync IRQ (Tessera never writes them); bit 31 local sync-IRQ enable (kept 0). */
#define PXI_SYNC_RECV_BYTE(v)  ((v) & 0xFFu)
#define PXI_SYNC_SEND_SHIFT    8u

/* PXI_CNT */
#define PXI_CNT_SEND_EMPTY     (1u << 0)   /* RO */
#define PXI_CNT_SEND_FULL      (1u << 1)   /* RO */
#define PXI_CNT_SEND_EMPTY_IRQ (1u << 2)   /* RW */
#define PXI_CNT_SEND_FLUSH     (1u << 3)   /* W: write 1 to clear send FIFO */
#define PXI_CNT_RECV_EMPTY     (1u << 8)   /* RO */
#define PXI_CNT_RECV_FULL      (1u << 9)   /* RO */
#define PXI_CNT_RECV_NE_IRQ    (1u << 10)  /* RW: IRQ while receive FIFO not empty */
#define PXI_CNT_ERROR          (1u << 14)  /* RW: read-empty/send-full error; write 1 to ack */
#define PXI_CNT_ENABLE         (1u << 15)  /* RW: enable FIFOs */

#endif
