#ifndef TESSERA_HOME_VIEW_H
#define TESSERA_HOME_VIEW_H
/* Home / launcher demo screen (M5). Pure drawing: no hardware access, so it is also exercised by the host test. */
#include "ui.h"

enum { HOME_PAGE_MENU = 0, HOME_PAGE_GFX = 1, HOME_PAGE_ABOUT = 2 };
enum { HOME_ITEM_SD = 0, HOME_ITEM_MONITOR, HOME_ITEM_GFX, HOME_ITEM_THEME, HOME_ITEM_PRESENT, HOME_ITEM_FASTMEM, HOME_ITEM_VSYNC, HOME_ITEM_FASTTEXT, HOME_ITEM_SETTLE2, HOME_ITEM_RESET, HOME_ITEM_ABOUT, HOME_ITEM_COUNT };

#define HOME_BENCH_N 7
#define HOME_PF_N (GFX_PROF_N + 3)
typedef struct {
    uint32_t ms, sec, frame, fps, frame_ms, present_ms;
    uint32_t wait_ms, draw_ms, bot_ms, dirty_px;   /* last frame: waiting for the old front buffer, drawing, bottom screen, redrawn pixels */
    uint32_t worst_ms, late;               /* worst frame interval over the last 2 s; frames since start that took >= 19 ms */
    int vsync;                             /* top screen: how flips are confirmed: 0 timed, 1 PDC bit 4, 3 VCount wrap */
    uint32_t pf_b[GFX_PROF_N + 3], pf_t[GFX_PROF_N + 3];   /* worst bottom / top frame of the last 2 s, tenths of ms: fill grad round text blit, total, rects, kpx */
    uint32_t vmax, vline;                  /* top screen VCount maximum and V interrupt timing register, diagnostics */
    int vsync_bot, probe_top, probe_bot;   /* diagnostics, see gfx.c probe codes */
    uint32_t fallbacks_top, fallbacks_bot, late_heavy;   /* late_heavy: late frames in which draw+bottom took 14 ms or more */
    uint32_t missed;                       /* frames whose interval was >= 25 ms: a real dropped refresh (late counts 19+ ms, which is partly timer jitter) */
    uint32_t miss[7], preempted;           /* last missed frame: interval, wait, top draw, bottom draw, present, own CPU ms, thread switches; count of misses where the UI thread ran >= 5 ms less than the interval */
    uint32_t hist[6];                      /* frame interval histogram: <=16, 17, 18, 19, 20..24, >=25 ms */
    uint32_t lc[5];                        /* late frames by dominant cause: begin wait, top draw, bottom draw, present, other (time outside the measured parts) */
    const char *build;                     /* build id shown on screen, 0 in tests */
    uint32_t wf_draw, wf_bot, wf_pres;     /* components of the worst frame of the last 2 s */
    int nbuf_top;                          /* 2 = double, 3 = triple buffering of the top screen */
    int fastmem;                           /* framebuffers mapped write-combining */
    int page, sel;
    int32_t top;
    const char *mode_top, *mode_bot;       /* "HW FLIP" / "COPY" / "SINGLE" */
    int dcache;
    uint32_t pool_free, pool_total, switches;
    uint32_t bench[HOME_BENCH_N];          /* ms: fills, alpha fills, text, blits, gradients, raw VRAM write, raw VRAM read */
    int bench_valid;
    uint32_t fb_addr[4];                   /* diagnostics: front top, front bottom, spare top, spare bottom */
} home_t;

void home_draw_top(gfx_t *g, const home_t *h);
/* Rectangles of the top screen that differ between two frames (max HOME_MAX_RECTS). full != 0: whole screen. Returns the count.
 * Drawing is always "clip to the rect, draw the whole scene", so cost is proportional to the rect area. */
#define HOME_MAX_RECTS 8
int home_dirty_top(const home_t *prev, const home_t *cur, int full, gfx_rect_t *out);
int home_dirty_bottom(const home_t *prev, const home_t *cur, int full, gfx_rect_t *out);
/* Brings h->top (first visible menu row) in line with h->sel; call before home_dirty_bottom / home_draw_bottom. */
void home_scroll(home_t *h);
void home_draw_bottom(gfx_t *g, home_t *h);
/* Runs the drawing benchmarks on g (the top screen's draw target) and stores timings in h->bench. */
void home_bench(gfx_t *g, home_t *h);
extern const char *const home_items[HOME_ITEM_COUNT];
#endif
