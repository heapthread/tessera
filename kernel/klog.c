/* Kernel log: 2 KiB ring in memory, mirrored to the platform's debug output when it has one (QEMU UART). */
#include <stdint.h>
#include "sched.h"

#define KLOG_SIZE 2048u
static char ring[KLOG_SIZE];
static volatile uint32_t head;
__attribute__((weak)) void plat_putc(char c) { (void)c; }

void klog_putc(char c)
{
    ring[head & (KLOG_SIZE - 1u)] = c; head++;
    plat_putc(c);
}
void klog(const char *s) { while (*s) klog_putc(*s++); }
uint32_t klog_head(void) { return head; }
char klog_at(uint32_t i) { return ring[i & (KLOG_SIZE - 1u)]; }

/* Boot progress marker: a coloured square per stage on the top screen (platform provides it; no-op elsewhere). Safe from any context. */
__attribute__((weak)) void dbg_mark(uint32_t n) { (void)n; }
