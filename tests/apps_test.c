/* Host test for shared/apps.c against a real FAT32 image (tests/mkimg_apps.sh). Usage: apps_test image.img */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apps.h"
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static FILE *img;
static int rd(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
    (void)ctx;
    if (fseek(img, (long)lba * 512, SEEK_SET)) return 1;
    return fread(dst, 512, n, img) == n ? 0 : 1;
}
static const app_ent_t *find(const app_list_t *l, const char *name)
{
    for (uint32_t i = 0; i < l->n; i++) if (!strcmp(l->e[i].name, name)) return &l->e[i];
    return 0;
}
int main(int argc, char **argv)
{
    CHECK(argc >= 2);
    img = fopen(argv[1], "rb"); CHECK(img);
    static fat_t fs; static app_ent_t ents[APPS_MAX]; static uint16_t icons[APPS_MAX * APP_ICON_PIXELS];
    CHECK(fat_mount(&fs, rd, 0) == FAT_OK);
    app_list_t l; apps_init(&l, ents, icons);
    CHECK(apps_add_builtin(&l, "Hello (built-in)", "builtin:hello") == 0);
    CHECK(apps_scan(&fs, &l) == 0);
    for (uint32_t i = 0; i < l.n; i++) printf("  %u kind %u %-28s %s size %u%s\n", i, l.e[i].kind, l.e[i].name, l.e[i].path, l.e[i].size, l.e[i].has_icon ? " icon" : "");
    CHECK(l.errors == 0 && l.truncated == 0);
    /* tessera apps: builtin first, then hello, Zeta (nested and non-elf ignored) */
    CHECK(l.e[0].kind == APPK_TESSERA && l.e[0].builtin && !strcmp(l.e[0].name, "Hello (built-in)"));
    CHECK(l.e[1].kind == APPK_TESSERA && !strcmp(l.e[1].name, "hello") && !strcmp(l.e[1].path, "/tessera/apps/hello.elf") && l.e[1].size > 1000);
    CHECK(l.e[2].kind == APPK_TESSERA && !strcmp(l.e[2].name, "Zeta") && !strcmp(l.e[2].path, "/tessera/apps/Zeta.ELF"));
    CHECK(!find(&l, "inner") && !find(&l, "notes"));
    /* homebrew: name from SMDH (English, newline -> space), plain files by file name, nested one level, not two */
    const app_ent_t *a = find(&l, "My Tool second line"); CHECK(a && a->kind == APPK_3DSX && a->has_icon && !strcmp(a->path, "/3ds/Tool.3dsx"));
    a = find(&l, "Game"); CHECK(a && a->kind == APPK_3DSX && !strcmp(a->path, "/3ds/GameDir/game.3dsx"));
    a = find(&l, "zz_plain"); CHECK(a && !a->has_icon);
    a = find(&l, "broken"); CHECK(a && !a->has_icon);
    CHECK(!find(&l, "too_deep") && !find(&l, "Too deep"));
    /* icon decode: pixel (x,y) = (x*31/23)<<11 | (y*63/23)<<5 | ((x^y)&31) */
    a = find(&l, "Game");
    const uint16_t *ic = icons + (uint32_t)a->icon_slot * APP_ICON_PIXELS;
    for (uint32_t y = 0; y < 24; y++) for (uint32_t x = 0; x < 24; x++) CHECK(ic[y * 24 + x] == (uint16_t)(((x * 31 / 23) << 11) | ((y * 63 / 23) << 5) | ((x ^ y) & 31)));
    /* installed titles */
    uint32_t nt = 0, ndemo = 0;
    for (uint32_t i = 0; i < l.n; i++) if (l.e[i].kind == APPK_TITLE) { nt++; if (l.e[i].tid_hi == 0x00040002) ndemo++; }
    CHECK(nt == 3 && ndemo == 1);
    a = find(&l, "Title 000400000004a000"); CHECK(a && a->tid_lo == 0x0004a000 && a->tid_hi == 0x00040000);
    CHECK(find(&l, "Title 000400000004a001") && !find(&l, "Title 000400000004a002"));
    CHECK(find(&l, "Title 000400020001b000 (demo)"));
    /* order: kinds ascending */
    for (uint32_t i = 1; i < l.n; i++) CHECK(l.e[i - 1].kind <= l.e[i].kind);
    /* a card without any of the folders gives an empty list, not an error */
    puts("apps_test: OK");
    return 0;
}
