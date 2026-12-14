#include "hw/irq9.h"
#include "sys.h"

volatile uint32_t arm9_ms;
uint32_t sys_ms(void) { return arm9_ms; }

/* Timer 0, F/64 prescaler (~1.0473 MHz), start value chosen for a ~1 ms overflow (65536-1047). */
void arm9_timer_init(void)
{
    ARM9_TIMER_CNT(0) = 0;
    ARM9_TIMER_VAL(0) = 0xFBE9;
    ARM9_TIMER_CNT(0) = ARM9_TIMER_PS_64 | ARM9_TIMER_IRQ_EN | ARM9_TIMER_START;
}
