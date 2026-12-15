/* Hardware-only kernel test: PXI traffic from several threads at once while the scheduler preempts them. */
#include <stdint.h>
#include "pxi.h"
#include "../kernel/sched.h"
#include "../kernel/ktest.h"
#include "../ui/text.h"

extern volatile int pxi_link_up;
extern volatile uint32_t arm11_ms;
static volatile uint32_t errs[3], oks[3];

static void pinger(void *a)
{
    uint32_t id = (uint32_t)(uintptr_t)a;
    for (uint32_t i = 0; i < 150; i++) {
        uint32_t args[4] = { (id << 16) | i, 0, 0, 0 };
        pxi_msg_t r;
        int rc = pxi11_call(PXI_SVC_SYS, PXI_CMD_PING, args, &r, 200);
        if (rc == PXI_OK && r.args[0] == args[0] && r.args[3] == PXI_PONG_MAGIC) oks[id]++; else errs[id]++;
    }
}

static void cat(char *d, const char *s) { uint32_t n = 0; while (d[n]) n++; while (*s && n < 28) d[n++] = *s++; d[n] = 0; }

int ktest_hw(char *info)
{
    uint32_t t0 = arm11_ms;
    while (!pxi_link_up) { if (arm11_ms - t0 > 6000) return -1; thread_sleep(20); }
    thread_t *t[3];
    for (uint32_t i = 0; i < 3; i++) t[i] = kthread_create("ping", pinger, (void *)(uintptr_t)i, PRIO_NORMAL, 2, 0);
    for (uint32_t i = 0; i < 3; i++) if (t[i]) thread_join(t[i]);
    uint32_t ok = oks[0] + oks[1] + oks[2], er = errs[0] + errs[1] + errs[2];
    char b[12];
    info[0] = 0; fmt_u32(b, ok); cat(info, b); cat(info, " OK ERR "); fmt_u32(b, er); cat(info, b);
    return er == 0 && ok == 450;
}
