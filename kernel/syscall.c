#include <stdint.h>
#include "sched.h"
#include "usys.h"

extern volatile uint32_t arm11_ms;
extern void klog_putc(char c);

/* Called from the SVC entry with the user thread's frame (r0 at [2], r7 at [9]); result goes back into r0. */
void syscall_c(uint32_t *f)
{
    static int first;
    if (!first) { first = 1; dbg_mark(33); }
    uint32_t n = f[9], a0 = f[2], ret = 0;
    switch (n) {
    case SYS_EXIT:  thread_exit(a0);
    case SYS_YIELD: thread_yield(); break;
    case SYS_SLEEP: thread_sleep(a0); break;
    case SYS_TICKS: ret = arm11_ms; break;
    case SYS_PUTC:  klog_putc((char)a0); break;
    case SYS_GETID: ret = thread_self()->id; break;
    default:        ret = 0xFFFFFFFFu; break;
    }
    f[2] = ret;
}
