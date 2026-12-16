/* Renders fixed home screens into RAM and hashes the pixels. Built both for the host and for the ARM11 (QEMU) so that
 * the compiled ARM code (no unaligned access, no divide) is proven to draw exactly what the host build draws. */
#include "home_view.h"
#include "hw/lcd.h"

#define SELFTEST_SCRATCH (400 * 240 * 3 + 320 * 240 * 2)   /* bytes the caller must provide, 4-byte aligned */

static uint32_t fnv(uint32_t h, const uint8_t *p, uint32_t n) { while (n--) { h ^= *p++; h *= 16777619u; } return h; }

uint32_t gfx_selftest_hash(uint8_t *scratch)
{
    uint8_t *mem_t = scratch, *mem_b = scratch + 400 * 240 * 3;
    fb_t ft = { mem_t, 240 * 3, 3, PDC_FMT_RGB8, 400, 240 }, fb_ = { mem_b, 240 * 2, 2, PDC_FMT_RGB565, 320, 240 };
    gfx_t gt, gb;
    gfx_init_single(&gt, &ft); gfx_init_single(&gb, &fb_);
    home_t h = { 0 };
    h.ms = 83000; h.sec = 83; h.frame = 5000; h.fps = 52; h.frame_ms = 19; h.present_ms = 1; h.mode_top = "HW FLIP"; h.mode_bot = "COPY";
    h.pool_total = 4096; h.pool_free = 3880; h.switches = 123456; h.sel = 2;
    static uint16_t icon2[24 * 24];
    for (uint32_t i = 0; i < 24 * 24; i++) icon2[i] = (uint16_t)(((i & 31u) << 11) | ((i >> 3) << 5) | (i & 7u));
    static const home_app_row_t rows[3] = {
        { "Hello (built-in)", "Tessera app  built in", "Tessera app", "builtin:hello", "Runs from the firmware image", 0, 1, 1 },
        { "My Tool", "Homebrew  14 KB", "Homebrew (3DSX)", "/3ds/Tool.3dsx", "14 KB", icon2, 2, 0 },
        { "Title 000400000004a000", "Installed title", "Installed title", "", "Title ID 000400000004a000", 0, 3, 0 },
    };
    static home_apps_t av = { 1, APPS_SCAN_DONE, APPS_RUN_OK, 3, 1, 1, 1, rows, "3 entries", "Finished: exit code 0", "ran for 812 ms", { "Hello from a Tessera app!", "42 = 42 ok" }, 2 };
    h.apps = &av; h.asel = 1; h.sd_busy = 1; h.touch_on = 1;
    uint32_t hash = 2166136261u;
    for (int pg = 0; pg < 4; pg++) {
        h.page = pg;
        ui_theme = (pg & 1) ? &ui_theme_light : &ui_theme_dark;
        home_draw_top(&gt, &h); home_draw_bottom(&gb, &h);
        hash = fnv(hash, mem_t, 400 * 240 * 3);
        hash = fnv(hash, mem_b, 320 * 240 * 2);
    }
    ui_theme = &ui_theme_dark;
    return hash;
}
