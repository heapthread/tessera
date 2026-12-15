#include <stdint.h>
#include "sched.h"
void kpanic_exc(uint32_t type, uint32_t pc, uint32_t a, uint32_t b)
{
    static const char *const n[8] = { "RESET", "UNDEFINED", "SVC FROM KERNEL", "PREFETCH ABORT", "DATA ABORT", "RESERVED", "IRQ", "FIQ" };
    kpanic(n[type & 7u], pc, a, b, "?");
}
