/* The built-in demo app (also installable as /tessera/apps/hello.elf): prints through the app output, proves that relocated
 * pointers and function pointers work, sleeps a little and exits with 0. */
#include "tessera.h"

static const char *volatile words[] = { "Tessera", "user", "app", "running" };
static uint32_t calls;
static uint32_t twice(uint32_t v) { calls++; return v * 2u; }
static uint32_t (*volatile fn[])(uint32_t) = { twice, twice };

uint32_t app_main(uint32_t arg)
{
    (void)arg;
    t_puts("Hello from a Tessera app!\n");
    for (uint32_t i = 0; i < 4; i++) { t_puts(words[i]); t_puts(i == 3 ? "\n" : " "); }
    uint32_t sum = fn[0](20) + fn[1](1);                     /* 42 through two relocated function pointers */
    t_puts("42 = "); t_putu(sum); t_puts(sum == 42u && calls == 2u ? " ok\n" : " WRONG\n");
    for (uint32_t i = 3; i; i--) { t_putu(i); t_puts("... "); t_sleep(250); }
    t_puts("\nbye\n");
    return sum == 42u ? 0u : 1u;
}
