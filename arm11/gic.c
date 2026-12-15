/* ARM GIC (MPCore) setup for core 0. Register meanings per ARM GIC architecture / MPCore TRM. */
#include "hw/mpcore.h"

void gic_init(void)
{
    GICC_CTLR = 0;
    GICD_CTLR = 0;
    for (uint32_t i = 0; i < IRQ11_COUNT / 32; i++) {
        GICD_ICENABLER(i) = 0xFFFFFFFFu;
        GICD_ICPENDR(i)   = 0xFFFFFFFFu;
    }
    for (uint32_t i = 0; i < IRQ11_COUNT / 4; i++)
        GICD_IPRIORITYR(i) = 0x80808080u;                     /* mid priority (top 4 bits significant) */
    for (uint32_t i = 8; i < IRQ11_COUNT / 4; i++)
        GICD_ITARGETSR(i) = 0x01010101u;                      /* shared IRQs -> CPU0 (IDs 0..31 are core-private, RO) */

#ifndef TESSERA_QEMU
    /* PXI recv-not-empty: level-sensitive, 1-N model (ICFGR field: bit1 edge, bit0 1-N). */
    uint32_t sh = (IRQ11_PXI_NE & 15u) * 2u, w = IRQ11_PXI_NE >> 4;
    GICD_ICFGR(w) = (GICD_ICFGR(w) & ~(3u << sh)) | (1u << sh);

#endif
    GICD_ISENABLER(0)                  = 1u << IRQ11_TIMER;
#ifndef TESSERA_QEMU
    GICD_ISENABLER(IRQ11_PXI_NE >> 5)  = 1u << (IRQ11_PXI_NE & 31u);
#endif
    GICC_PMR  = 0xF0;
    GICC_CTLR = 1;
    GICD_CTLR = 1;
}
