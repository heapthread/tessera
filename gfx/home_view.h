#ifndef TESSERA_HOME_VIEW_H
#define TESSERA_HOME_VIEW_H
/* Home / launcher demo screen (M5). Pure drawing: no hardware access, so it is also exercised by the host test. */
#include "ui.h"

enum { HOME_PAGE_MENU = 0, HOME_PAGE_GFX = 1, HOME_PAGE_ABOUT = 2 };
enum { HOME_ITEM_SD = 0, HOME_ITEM_MONITOR, HOME_ITEM_GFX, HOME_ITEM_THEME, HOME_ITEM_PRESENT, HOME_ITEM_ABOUT, HOME_ITEM_COUNT };

#define HOME_BENCH_N 5
typedef struct {
    uint32_t ms, frame, fps, frame_ms, present_ms;
    int page, sel;
    int32_t top;
    const char *mode_top, *mode_bot;       /* "HW FLIP" / "COPY" / "SINGLE" */
    int dcache;
    uint32_t pool_free, pool_total, switches;
    uint32_t bench[HOME_BENCH_N];          /* ms: fills, alpha fills, text, blits, gradients */
    int bench_valid;
    uint32_t fb_addr[4];                   /* diagnostics: front top, front bottom, spare top, spare bottom */
} home_t;

void home_draw_top(gfx_t *g, const home_t *h);
void home_draw_bottom(gfx_t *g, home_t *h);
/* Runs the drawing benchmarks on g (the top screen's draw target) and stores timings in h->bench. */
void home_bench(gfx_t *g, home_t *h);
extern const char *const home_items[HOME_ITEM_COUNT];
#endif
