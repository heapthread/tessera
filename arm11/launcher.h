/* App launcher back end (M6): scans the SD card in a worker thread, launches Tessera apps (kernel/app.c) in another, and exposes
 * a read-only view model for the Apps page (gfx/home_view.h). Called from the home screen thread only. */
#ifndef TESSERA_LAUNCHER_H
#define TESSERA_LAUNCHER_H
#include <stdint.h>
#include "../gfx/home_view.h"

const home_apps_t *launcher_view(void);
void launcher_scan(void);                    /* (re)scan; no-op while a scan or an app is running */
int  launcher_launch(uint32_t idx);          /* 0 started, 1 not launchable yet (game/homebrew), -1 busy, -2 bad index */
void launcher_stop(void);                    /* stop the running app */
void launcher_poll(void);                    /* call every frame: copies new app output into the view */
int  launcher_busy(void);                    /* a scan or an app is running */
const char *launcher_entry_name(uint32_t idx);
#endif
