#ifndef TESSERA_HOME_H
#define TESSERA_HOME_H
#include "fb.h"
/* M5 home screen (double-buffered gfx demo / launcher). Returns when "SD card browser" is chosen; *top / *bot then describe
 * the buffers that are on screen so the legacy direct-drawing SD browser can take over. allow_hwflip=0: copy present. */
void home_run(fb_t *top, fb_t *bot, int allow_hwflip, int fastmem);
#endif
