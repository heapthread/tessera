/* App output ring (SYS_WRITE): the last 2 KiB an app printed. Pure logic, host-tested by tests/elf_test.c. */
#include "app.h"

#define OUT_SIZE 2048u
static char ring[OUT_SIZE];
static volatile uint32_t head, gen_n;

void app_out_write(const char *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        char c = p[i];
        if (c == '\r') continue;
        if (c != '\n' && (c < 0x20 || c > 0x7E)) c = '?';
        ring[head & (OUT_SIZE - 1u)] = c; head++;
    }
    gen_n++;
}

void app_out_reset(void)
{
    head = 0; gen_n++;
    for (uint32_t i = 0; i < OUT_SIZE; i++) ring[i] = 0;
}

uint32_t app_out_gen(void) { return gen_n; }

uint32_t app_out_lines(char *dst, uint32_t max, uint32_t w)
{
    uint32_t h = head, avail = h < OUT_SIZE ? h : OUT_SIZE;
    if (!avail || !max || w < 2u) return 0;
    if (max > 16u) max = 16u;
    uint32_t lim = h - avail, end = h;
    if (ring[(h - 1u) & (OUT_SIZE - 1u)] == '\n') end--;                /* a trailing newline does not start another line */
    uint32_t st[16], en[16], n = 0, pos = end;
    while (n < max) {
        uint32_t s = pos;
        while (s > lim && ring[(s - 1u) & (OUT_SIZE - 1u)] != '\n') s--;
        st[n] = s; en[n] = pos; n++;
        if (s <= lim) break;
        pos = s - 1u;                                                    /* the newline before this line ends the previous one */
    }
    for (uint32_t k = 0; k < n; k++) {                                   /* oldest first */
        uint32_t i = n - 1u - k, len = en[i] - st[i];
        if (len > w - 1u) len = w - 1u;
        for (uint32_t j = 0; j < len; j++) dst[k * w + j] = ring[(st[i] + j) & (OUT_SIZE - 1u)];
        dst[k * w + len] = 0;
    }
    return n;
}
