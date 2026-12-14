#include <stdint.h>
#include "hw/irq9.h"
#include "pxi.h"
#include "pxi_proto.h"

extern volatile uint32_t arm9_ms;
extern const uint32_t arm9_vectors_begin[], arm9_vectors_end[];

/* ARM946E-S TRM CP15: c9,c1,1 = ITCM region register (base[31:12], size[5:1], enable[0]; size 6 = 32 KiB);
 * c1,c0,0 bit 18 = ITCM enable, bit 19 = ITCM load mode, bit 13 = high vectors.
 * We need vectors at 0x00000000 backed by ITCM. If a region at base 0 is already enabled we keep it.
 * UNVERIFIED on hardware: that boot9/Luma leave ITCM/MPU in a state where this works. If it does not, IRQs never
 * fire; the ARM9 then runs fully polled (see arm9/main.c) and ARM11 shows "ARM9 TICKS: 0". */
void arm9_irq_init(void)
{
    uint32_t v, itcm;
    __asm__ volatile("mrc p15, 0, %0, c9, c1, 1" : "=r"(itcm));
    if (!((itcm & 1u) && (itcm & 0xFFFFF000u) == 0))
        __asm__ volatile("mcr p15, 0, %0, c9, c1, 1" :: "r"(0xDu));          /* base 0, 32 KiB, enabled */
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v));
    v |= 1u << 18;                    /* ITCM on */
    v &= ~((1u << 19) | (1u << 13));  /* not load mode; low vectors */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(v));

    volatile uint32_t *dst = (volatile uint32_t *)0;
    for (const uint32_t *s = arm9_vectors_begin; s < arm9_vectors_end; s++)
        *dst++ = *s;

    ARM9_IRQ_IE = 0;
    ARM9_IRQ_IF = 0xFFFFFFFFu;        /* write-1-to-clear (3dbrew) */
    ARM9_IRQ_IE = ARM9_IRQ_TIMER0 | ARM9_IRQ_PXI_NOT_EMPTY;
    __asm__ volatile("mrs %0, cpsr; bic %0, %0, #0x80; msr cpsr_c, %0" : "=&r"(v));  /* unmask IRQ */
}

void arm9_irq(void)
{
    uint32_t f = ARM9_IRQ_IF;
    if (f & ARM9_IRQ_TIMER0) arm9_ms++;
    if (f & ARM9_IRQ_PXI_NOT_EMPTY) pxi_irq();
    ARM9_IRQ_IF = f;                  /* ack after servicing (PXI is level: FIFO already drained) */
}

void arm9_fault(uint32_t type, uint32_t lr)
{
    (void)lr;
    pxi_sync_set((uint8_t)(PXI_ST_FAULT_BASE | (type & 0xF)));
    for (;;) { }
}
