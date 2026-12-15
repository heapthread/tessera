#ifndef TESSERA_KMON_H
#define TESSERA_KMON_H
#include "fb.h"
/* Kernel monitor: live self-test results (top) and scheduler/memory/thread state (bottom). Returns when START is pressed. */
void kmon_run(const fb_t *top, const fb_t *bot);
#endif
