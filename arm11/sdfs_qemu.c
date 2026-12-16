/* QEMU build only: there is no SD service, so the launcher sees "no card" and still offers the built-in app. */
#include "sdfs.h"
int sdfs_mount(void) { return -2; }
fat_t *sdfs_fat(void) { return 0; }
const char *sdfs_error(void) { return "No SD card in QEMU"; }
int sdfs_busy(void) { return 0; }
