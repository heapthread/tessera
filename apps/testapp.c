/* Kernel self-test helper (QEMU make qemu-test and hardware): behaviour chosen by the argument.
 *  0 pointer syscall checks (exit = bitmask of correct answers, expects 0x7F), 1 write own text, 2 write own rodata,
 *  3 spin forever, 4 sleep and exit 7, 5 relocation check (exit = 42), 6 read kernel vector page (NULL), 7 call through kernel address */
#include "tessera.h"

static const uint32_t ro_table = 5;
static const char *volatile names[] = { "a", "bb", "ccc" };
static uint32_t (*volatile fp)(void);
static uint32_t answer(void) { return 40u + (uint32_t)t_strlen(names[1]); }

uint32_t app_main(uint32_t arg)
{
    switch (arg) {
    case 0: {
        char buf[8] = { 'o', 'k', '\n', 0 };
        uint32_t m = 0;
        m |= (t_write(buf, 3) == 3u) << 0;                             /* own stack: allowed */
        m |= (t_write((const void *)0x00000000u, 4) == 0xFFFFFFFFu) << 1;       /* NULL */
        m |= (t_write((const void *)0x10146000u, 4) == 0xFFFFFFFFu) << 2;       /* MMIO */
        m |= (t_write((const void *)0x1FF80000u, 4) == 0xFFFFFFFFu) << 3;       /* kernel image on hardware */
        m |= (t_write((const void *)0x00100000u, 4) == 0xFFFFFFFFu) << 4;       /* kernel image on QEMU */
        m |= (t_write(buf, 0xFFFFFFF0u) == 0xFFFFFFFFu) << 5;                   /* length wraps the address space */
        m |= (t_write(&ro_table, 4) == 4u) << 6;                                /* own read-only data: readable */
        return m;
    }
    case 1: *(volatile uint32_t *)(void *)&answer = 0; return 99;
    case 2: *(volatile uint32_t *)(void *)&ro_table = 1; return 99;
    case 3: for (;;) { } 
    case 4: t_sleep(30); t_sleep(30); return 7;
    case 5: fp = answer; return fp();
    case 6: return *(volatile uint32_t *)0;
    case 7: ((void (*)(void))0x1FF80000u)(); return 99;
    default: return 98;
    }
}
