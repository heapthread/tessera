#include "hw/mpcore.h"
#include "sys.h"
#include "../kernel/sched.h"

volatile uint32_t arm11_ms;
volatile uint32_t arm11_sec;
static uint32_t sub;

uint32_t sys_ms(void) { return arm11_ms; }

void arm11_timer_init(void)
{
    PTIMER_CTL  = 0;
    PTIMER_ISR  = 1;
    PTIMER_LOAD = PTIMER_TICKS_PER_MS - 1;
    PTIMER_CTL  = PTIMER_EN | PTIMER_AUTORELOAD | PTIMER_IRQ_EN;
}

void arm11_timer_irq(void)
{
    PTIMER_ISR = 1;
    arm11_ms++;
    sched_tick();
    if (++sub == 1000) { sub = 0; arm11_sec++; }
}
