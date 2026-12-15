/* ARM11 MPCore private memory region: GIC + private timer.
 * Sources: ARM11 MPCore TRM (private memory region, GIC and timer register maps; standard ARM GIC v1 layout);
 *          fastboot3DS interrupt.h (CPU interface = base+0x100, distributor = base+0x1000);
 *          GBATEK "3DS ARM11 Interrupts" (private timer at 0x17E00600, IRQ 0x1D; PXI IRQs 0x50..0x53);
 *          3dbrew "ARM11 Interrupts" (same PXI IDs, priorities 0..0xF, IDs >= 0x20 shared).
 * UNVERIFIED on hardware: MPCORE_BASE = 0x17E00000 (derived from the offsets above), the PERIPHCLK rate. */
#ifndef TESSERA_HW_MPCORE_H
#define TESSERA_HW_MPCORE_H
#include <stdint.h>

#ifdef TESSERA_QEMU
#define MPCORE_BASE 0x10100000u   /* realview-eb-mpcore: periphbase */
#else
#define MPCORE_BASE 0x17E00000u
#endif
#define MP_REG(off) (*(volatile uint32_t *)(MPCORE_BASE + (off)))

/* GIC CPU interface */
#define GICC_CTLR  MP_REG(0x100)
#define GICC_PMR   MP_REG(0x104)
#define GICC_IAR   MP_REG(0x10C)   /* interrupt acknowledge */
#define GICC_EOIR  MP_REG(0x110)   /* end of interrupt */

/* GIC distributor */
#define GICD_CTLR          MP_REG(0x1000)
#define GICD_ISENABLER(n)  MP_REG(0x1100 + 4u * (n))
#define GICD_ICENABLER(n)  MP_REG(0x1180 + 4u * (n))
#define GICD_ICPENDR(n)    MP_REG(0x1280 + 4u * (n))
#define GICD_IPRIORITYR(n) MP_REG(0x1400 + 4u * (n))   /* 4 IDs per word */
#define GICD_ITARGETSR(n)  MP_REG(0x1800 + 4u * (n))   /* 4 IDs per word */
#define GICD_ICFGR(n)      MP_REG(0x1C00 + 4u * (n))   /* 16 IDs per word, 2 bits each */

#define IRQ11_TIMER     29u     /* private timer (core-local) */
#define IRQ11_PXI_SYNC  0x50u   /* unused by Tessera */
#define IRQ11_PXI_NE    0x53u   /* PXI receive FIFO not empty */
#define IRQ11_COUNT     128u    /* 3dbrew/GBATEK: only 0x80 IRQ sources exist */

/* Private timer */
#define PTIMER_LOAD  MP_REG(0x600)
#define PTIMER_CTR   MP_REG(0x604)
#define PTIMER_CTL   MP_REG(0x608)
#define PTIMER_ISR   MP_REG(0x60C)   /* bit0 event flag, write 1 to clear */
#define PTIMER_EN        (1u << 0)
#define PTIMER_AUTORELOAD (1u << 1)
#define PTIMER_IRQ_EN    (1u << 2)
/* PERIPHCLK = ARM11 core clock / 2 = ~134.056 MHz on Old 3DS (268.111 MHz core). UNVERIFIED: only the tick rate depends on it. */
#ifdef TESSERA_QEMU
#define PTIMER_TICKS_PER_MS 1000u
#else
#define PTIMER_TICKS_PER_MS 134056u
#endif

#endif
