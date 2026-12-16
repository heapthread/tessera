/* ARM11 side SD access for the shell (M6): card init + FAT32/exFAT mount over the ARM9 SD service (PXI service 3), read-only.
 * The old SD browser (sdui.c) keeps its own private copy; this one is for the launcher threads. One user at a time (the launcher
 * runs a single scan or launch job), so there is no lock. Nothing here writes to the card. */
#ifndef TESSERA_SDFS_H
#define TESSERA_SDFS_H
#include <stdint.h>
#include "fat.h"

/* Initialises the card (first call only) and mounts the first FAT32/exFAT partition. 0 = ready, otherwise <0 and sdfs_error() says why. */
int sdfs_mount(void);
fat_t *sdfs_fat(void);
const char *sdfs_error(void);
/* Activity indicator for the UI: 1 while a read is in progress and for 150 ms afterwards. Safe to call from any thread. */
int sdfs_busy(void);
#endif
