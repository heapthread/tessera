#ifndef TESSERA_HOME_VIEW_H
#define TESSERA_HOME_VIEW_H
/* Home / launcher demo screen (M5). Pure drawing: no hardware access, so it is also exercised by the host test. */
#include "ui.h"

enum { HOME_PAGE_MENU = 0, HOME_PAGE_GFX = 1, HOME_PAGE_ABOUT = 2, HOME_PAGE_APPS = 3 };
enum { HOME_ITEM_APPS = 0, HOME_ITEM_SD, HOME_ITEM_MONITOR, HOME_ITEM_GFX, HOME_ITEM_THEME, HOME_ITEM_PRESENT, HOME_ITEM_FASTMEM, HOME_ITEM_VSYNC, HOME_ITEM_FASTTEXT, HOME_ITEM_SETTLE2, HOME_ITEM_TOUCH, HOME_ITEM_RESET, HOME_ITEM_ABOUT, HOME_ITEM_COUNT };

/* Launcher view model (M6): what the Apps page shows. Filled by arm11/launcher.c, only read here. Strings live in launcher memory. */
#define HOME_OUT_LINES 5
#define HOME_OUT_W 48
typedef struct { const char *name, *sub, *kind, *path, *extra; const uint16_t *icon565; uint8_t kind_id, launchable; } home_app_row_t;   /* icon: 24x24 RGB565 or 0 */
enum { APPS_SCAN_NONE = 0, APPS_SCAN_RUNNING, APPS_SCAN_DONE, APPS_SCAN_FAILED };
enum { APPS_RUN_IDLE = 0, APPS_RUN_LOADING, APPS_RUN_RUNNING, APPS_RUN_OK, APPS_RUN_FAILED };
typedef struct {
    uint32_t gen;                          /* changes whenever anything below changes: the page repaints */
    int scan, run;
    uint32_t n, n_tessera, n_3dsx, n_title;
    const home_app_row_t *rows;            /* n rows */
    char scan_msg[56], run_msg[56], run_msg2[56];
    char out[HOME_OUT_LINES][HOME_OUT_W];  /* newest app output lines, oldest first */
    uint32_t nout;
} home_apps_t;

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
    const home_apps_t *apps;               /* launcher view, 0 in tests that do not need it */
    uint32_t apps_gen;                     /* apps->gen as last seen */
    int asel; int32_t atop;                /* Apps page: selected row, first visible row */
    int sd_busy;                           /* SD indicator in the Apps title bar */
    int touch_on;                          /* menu toggle */
    char notice[64]; uint32_t notice_gen;  /* one line on the home screen, e.g. "game launching is not available yet" */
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
