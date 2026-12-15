/* ARM11 interrupt dispatch: acknowledge from the GIC, call the handler, end of interrupt. Runs on the IRQ stack. */
#include <stdint.h>
#include "hw/mpcore.h"
#include "pxi.h"

void arm11_timer_irq(void);

void irq_dispatch(void)
{
    for (;;) {
        uint32_t raw = GICC_IAR, id = raw & 0x3FFu;
        if (id >= 0x3FEu) break;                 /* 0x3FF = spurious */
        if (id == IRQ11_TIMER) arm11_timer_irq();
#ifndef TESSERA_QEMU
        else if (id == IRQ11_PXI_NE) pxi_irq();
#endif
        GICC_EOIR = raw;
    }
}
