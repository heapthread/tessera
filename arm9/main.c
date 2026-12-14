/* ARM9 side (M1): timer tick, IRQs, PXI service loop. Screens are driven from the ARM11. */
#include <stdint.h>
#include "hw/irq9.h"
#include "pxi.h"
#include "sys.h"

void arm9_irq_init(void);
void arm9_timer_init(void);

static void handle(const pxi_msg_t *q, pxi_msg_t *r)
{
    if (q->service == PXI_SVC_SYS && q->cmd == PXI_CMD_PING) {
        r->len = 16;
        r->args[0] = q->args[0];               /* cookie echoed */
        r->args[1] = sys_ms();                 /* ARM9 IRQ-driven ms ticks */
        r->args[2] = ARM9_TIMER_VAL(0);        /* raw hardware timer value (proves the timer runs even without IRQs) */
        r->args[3] = PXI_PONG_MAGIC;
    } else {
        r->cmd = PXI_CMD_ERROR;
        r->len = 4;
        r->args[0] = (uint32_t)PXI_ERR_PROTO;
    }
}

void arm9_main(void)
{
    pxi_hw_init();
    pxi_sync_set(PXI_ST_ARM9_ALIVE);     /* progress markers: ARM11 shows the byte, so a hang here is locatable */
    arm9_timer_init();
    arm9_irq_init();                     /* vectors + IRQ unmask; if ITCM setup is wrong the ARM9 stops before B1 */
    pxi_sync_set(PXI_ST_ARM9_IRQ_ON);
    pxi9_attach();
    uint32_t seen = sys_ms();
    for (;;) {
        pxi9_service(handle);
        /* Sleep only once IRQs are proven to work (ms ticks advanced); otherwise stay polled. */
        if (sys_ms() != seen) {
            seen = 0xFFFFFFFFu;               /* latched: IRQs work */
        }
        if (seen == 0xFFFFFFFFu)
            __asm__ volatile("mcr p15, 0, %0, c7, c0, 4" :: "r"(0));
    }
}
