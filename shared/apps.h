/* App and game discovery on the SD card (M6). Pure logic over the read-only FAT/exFAT reader, host-tested by tests/apps_test.c.
 * Three sources, in this order of the list:
 *   1. Tessera apps:      /tessera/apps/NAME.elf                    (launchable: kernel/app.c)
 *   2. Homebrew:          /3ds/NAME.3dsx and /3ds/DIR/NAME.3dsx       (name and icon from the embedded SMDH when there is one)
 *   3. Installed titles:  /Nintendo 3DS/<id0>/<id1>/title/00040000|00040002/<id>/content   (title id only: the title's name and icon
 *                         live in the encrypted ExeFS, which needs the console's keys, so they cannot be read here)
 * Launching 3DSX and titles is not implemented (the shell returns to the home screen). Never writes. */
#ifndef TESSERA_APPS_H
#define TESSERA_APPS_H
#include <stdint.h>
#include "fat.h"

enum { APPK_TESSERA = 1, APPK_3DSX = 2, APPK_TITLE = 3 };
#define APPS_MAX 96u
#define APP_ICON_W 24u
#define APP_ICON_PIXELS (APP_ICON_W * APP_ICON_W)
#define APP_NAME_MAX 40
#define APP_PATH_MAX 100

typedef struct {
    uint8_t kind, builtin, has_icon, icon_slot;
    char name[APP_NAME_MAX];
    char path[APP_PATH_MAX];            /* "/tessera/apps/x.elf", "/3ds/x/x.3dsx", "builtin:hello"; empty for titles */
    uint32_t size;
    uint32_t tid_hi, tid_lo;            /* titles */
} app_ent_t;

typedef struct {
    app_ent_t *e;                       /* APPS_MAX entries */
    uint16_t *icons;                    /* APPS_MAX * APP_ICON_PIXELS RGB565, row-major, indexed by app_ent_t.icon_slot */
    uint32_t n, nicons;
    uint32_t truncated;                 /* entries that did not fit */
    uint32_t errors;                    /* directories or files that could not be read */
} app_list_t;

void apps_init(app_list_t *l, app_ent_t *e, uint16_t *icons);
/* builtin app launched from memory; path is a free-form id such as "builtin:hello" */
int  apps_add_builtin(app_list_t *l, const char *name, const char *path);
/* scans the card; returns 0 (partial results and l->errors when something could not be read) or a FAT_E_* if nothing could be listed */
int  apps_scan(fat_t *fs, app_list_t *l);
/* stable sort inside each kind by name (case-insensitive) */
void apps_sort(app_list_t *l);
const char *apps_kind_name(uint32_t kind);
#endif
