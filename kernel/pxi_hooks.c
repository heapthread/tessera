/* Make PXI calls thread-safe and cooperative under the scheduler (overrides the weak defaults in drivers/pxi.c). */
#include "sched.h"
static mutex_t m = { 1, 0 };
void pxi_lock(void)   { mutex_lock(&m); }
void pxi_unlock(void) { mutex_unlock(&m); }
void pxi_wait(void)   { thread_yield(); __asm__ volatile("wfi"); }
