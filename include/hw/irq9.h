/* ARM9 interrupt controller and timers.
 * Sources: 3dbrew "IRQ Registers" (IE/IF addresses, bit numbers; IF is write-1-to-clear)
 *          3dbrew "TIMER Registers" (addresses, control bits, ~67.027964 MHz base clock).
 * UNVERIFIED (not stated on the page): that the timer reloads from the written VAL on overflow (DS-style).
 * Tessera does not depend on it for correctness; it only changes the tick rate. */
#ifndef TESSERA_HW_IRQ9_H
#define TESSERA_HW_IRQ9_H
#include <stdint.h>

#define ARM9_IRQ_IE (*(volatile uint32_t *)0x10001000u)
#define ARM9_IRQ_IF (*(volatile uint32_t *)0x10001004u)

#define ARM9_IRQ_TIMER0        (1u << 8)
#define ARM9_IRQ_PXI_SYNC      (1u << 12)
#define ARM9_IRQ_PXI_NOT_FULL  (1u << 13)
#define ARM9_IRQ_PXI_NOT_EMPTY (1u << 14)

#define ARM9_TIMER_VAL(n) (*(volatile uint16_t *)(0x10003000u + 4u * (n)))
#define ARM9_TIMER_CNT(n) (*(volatile uint16_t *)(0x10003002u + 4u * (n)))
#define ARM9_TIMER_HZ        67027964u        /* 3dbrew: "about 67,027,964 Hz" */
#define ARM9_TIMER_PS_64     1u               /* CNT bits 1:0 = 1 -> F/64 */
#define ARM9_TIMER_IRQ_EN    (1u << 6)
#define ARM9_TIMER_START     (1u << 7)

#endif
