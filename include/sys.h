#ifndef TESSERA_SYS_H
#define TESSERA_SYS_H
#include <stdint.h>
/* Millisecond tick of the local CPU's hardware timer (IRQ-driven). Wraps at 2^32. */
uint32_t sys_ms(void);
#endif
