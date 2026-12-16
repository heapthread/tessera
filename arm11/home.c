/* M5: home screen runner. Double-buffered drawing on both screens (VRAM spare buffers), live diagnostics, menu by D-pad. */
#include <stdint.h>
#include "home.h"
#ifndef BUILD_ID
#define BUILD_ID "unknown"
#endif
#include "kmon.h"
#include "hw/lcd.h"
#include "hw/hid.h"
#include "hw/mpcore.h"
#include "parse.h"
#include "../gfx/home_view.h"
#include "../kernel/vm.h"
#include "../kernel/palloc.h"
#include "../kernel/sched.h"
#include "launcher.h"
#include "sdfs.h"

extern volatile uint32_t arm11_ms;
extern gfx_t *kgfx_top, *kgfx_bot;
extern volatile int gfx_home_active;
void screens_set_front(const fb_t *t, const fb_t *b);
/* touch (arm11/main.c owns the codec): start = find the codec path, read = 1 while the screen is touched */
int home_touch_start(void);
int home_touch_read(uint32_t *x, uint32_t *y);

uint32_t gfx_ms(void) { return arm11_ms; }
/* microseconds: millisecond count plus the private timer's position inside the current millisecond (it counts down from LOAD) */
uint32_t gfx_us(void)
{
    uint32_t m, c;
    do { m = arm11_ms; c = PTIMER_CTR; } while (m != arm11_ms);
    return m * 1000u + (((PTIMER_TICKS_PER_MS - 1u) - c) * ((1000u << 20) / PTIMER_TICKS_PER_MS) >> 20);
}
void gfx_sleep_ms(uint32_t ms) { thread_sleep(ms); }

#define VRAM_BASE 0x18000000u
#define VRAM_END  0x18600000u

static int overlap(uint32_t a0, uint32_t a1, uint32_t b0, uint32_t b1) { return a0 < b1 && b0 < a1; }

/* First 4 KiB-aligned VRAM window of `size` bytes that touches none of the n ranges. */
static uint8_t *vram_spare(uint32_t size, const uint32_t (*rng)[2], int n)
{
    for (uint32_t a = VRAM_BASE; a + size <= VRAM_END; a += 0x1000u) {
        int ok = 1;
        for (int i = 0; i < n; i++) if (overlap(a, a + size, rng[i][0], rng[i][1])) { ok = 0; break; }
        if (ok) return (uint8_t *)(uintptr_t)a;
    }
    return 0;
}

static uint32_t keys(void) { return hid_pressed(HID_PAD); }

static void set_fastmem(const fb_t *ft, const fb_t *fbt, int on)
{
    vm_fb_type(VRAM_BASE, VRAM_END - VRAM_BASE, on);
    vm_fb_type((uint32_t)(uintptr_t)ft->base, ft->stride * ft->width, on);        /* fronts that live in FCRAM */
    vm_fb_type((uint32_t)(uintptr_t)fbt->base, fbt->stride * fbt->width, on);
}

static uint32_t area(const gfx_rect_t *r, int n)
{
    uint32_t a = 0;
    for (int i = 0; i < n; i++) a += (uint32_t)(r[i].w * r[i].h);
    return a;
}

void home_run(fb_t *top_out, fb_t *bot_out, int allow_hwflip, int fastmem)
{
    fb_t ft = *top_out, fbt = *bot_out;
    static gfx_t gt, gb;
    uint32_t rng[6][2];
    int nr = 0;
    rng[nr][0] = (uint32_t)(uintptr_t)ft.base;  rng[nr][1] = rng[nr][0] + ft.stride * ft.width;  nr++;
    rng[nr][0] = (uint32_t)(uintptr_t)fbt.base; rng[nr][1] = rng[nr][0] + fbt.stride * fbt.width; nr++;
    /* two spare buffers per screen (triple buffering); fewer if VRAM runs out */
    uint8_t *spare[4];
    for (int i = 0; i < 4; i++) {
        uint32_t sz = (i & 1 ? fbt.stride * fbt.width : ft.stride * ft.width);   /* order: top, bottom, top, bottom */
        spare[i] = vram_spare(sz, (const uint32_t (*)[2])rng, nr);
        if (!spare[i]) continue;
        rng[nr][0] = (uint32_t)(uintptr_t)spare[i]; rng[nr][1] = rng[nr][0] + sz; nr++;
    }
    uint8_t *sp_t = spare[0], *sp_b = spare[1], *sp_t2 = spare[2], *sp_b2 = spare[3];
    set_fastmem(&ft, &fbt, fastmem);          /* write-combining screen memory: the big speed-up (see docs/gfx.md) */
    if (!sp_t || !sp_b) {                      /* no VRAM window: draw straight to the screens, nothing else changes */
        gfx_init_single(&gt, &ft); gfx_init_single(&gb, &fbt);
    } else {
        gfx_init_double(&gt, &ft, (volatile uint32_t *)PDC0_BASE, 1, sp_t, sp_t2, allow_hwflip);
        gfx_init_double(&gb, &fbt, (volatile uint32_t *)PDC1_BASE, 0, sp_b, sp_b2, allow_hwflip);
    }
    kgfx_top = &gt; kgfx_bot = &gb; gfx_home_active = 1;

    home_t h = { 0 }, shown;
    h.mode_top = gt.mode; h.mode_bot = gb.mode;
    h.build = BUILD_ID;
    h.fastmem = fastmem;
    h.dcache = vm_dcache_on();
    h.fb_addr[0] = (uint32_t)(uintptr_t)ft.base; h.fb_addr[1] = (uint32_t)(uintptr_t)fbt.base;
    h.fb_addr[2] = (uint32_t)(uintptr_t)sp_t; h.fb_addr[3] = (uint32_t)(uintptr_t)sp_b;
    h.nbuf_top = gt.nbuf;
    h.pool_total = pa_total();
    shown = h;
    gfx_rect_t cur[HOME_MAX_RECTS], todo[GFX_DMG_OUT], curb[HOME_MAX_RECTS], todob[GFX_DMG_OUT];
    static gfx_dmg_t dmg, dmgb;
    gfx_dmg_init(&dmg, 400, 240);
    gfx_dmg_init(&dmgb, 320, 240);
    h.vsync = gt.method; h.vsync_bot = gb.method; h.probe_top = gt.probe_code; h.probe_bot = gb.probe_code; h.vmax = gt.vmax; h.vline = gt.vline;
    home_t shown_b = h;
    int full_n = 1, full_b = 1, bench_pending = 0, quit = 0;
    uint32_t prev = keys(), fps_t0 = arm11_ms, fps_n = 0, slow_t0 = 0, win_t0 = arm11_ms, last_t0 = 0, w_max = 0, late = 0, missed = 0, late_heavy = 0, wf_d = 0, wf_b = 0, wf_p = 0;
    uint32_t lv_wait = 0, lv_draw = 0, lv_pres = 0, lv_bot = 0, lv_px = 0, lv_frame = 0, lv_fps = 0;
    extern volatile uint32_t arm11_sec;
    uint32_t ct_prev = 0, sw_prev = 0, hl[6] = { 0 }, lmiss[7] = { 0 }, lpre = 0, llc[5] = { 0 };
    int last_page = h.page;
    int touch_prev = 0;
    uint32_t notice_t0 = 0;
    uint32_t pt[GFX_PROF_N + 3], pb[GFX_PROF_N + 3], wt[GFX_PROF_N + 3] = { 0 }, wb[GFX_PROF_N + 3] = { 0 };

    while (!quit) {
        uint32_t t0 = arm11_ms;
        if (last_t0 && h.page == HOME_PAGE_MENU && h.page == last_page) {   /* frame interval statistics (60 Hz = 16.7 ms); only on the menu page: the About page redraws a lot itself */
            uint32_t iv = t0 - last_t0;
            hl[iv <= 16u ? 0 : iv <= 19u ? iv - 16u : iv <= 24u ? 4 : 5]++;
            if (iv > w_max) { w_max = iv; wf_d = lv_draw; wf_b = lv_bot; wf_p = lv_pres; }   /* components of the frame that just ended */
            if (iv >= 19u) {
                if (iv >= 25u) {
                    missed++;
                    uint32_t dc = sched_self_ticks() - ct_prev;
                    if (iv >= dc + 5u) lpre++;
                    lmiss[0] = iv; lmiss[1] = lv_wait; lmiss[2] = lv_draw; lmiss[3] = lv_bot; lmiss[4] = lv_pres; lmiss[5] = dc; lmiss[6] = sched_switches() - sw_prev;
                }
                late++; if (lv_draw + lv_bot >= 14u) late_heavy++;
                uint32_t mx = lv_wait; int c = 0;                    /* dominant measured part of the frame that just ended */
                if (lv_draw > mx) { mx = lv_draw; c = 1; }
                if (lv_bot > mx) { mx = lv_bot; c = 2; }
                if (lv_pres > mx) { mx = lv_pres; c = 3; }
                llc[mx < 5u ? 4 : c]++;
            }
        }
        last_page = h.page;
        last_t0 = t0; ct_prev = sched_self_ticks(); sw_prev = sched_switches();
        if ((uint32_t)(t0 - win_t0) >= 2000u) { win_t0 = t0; h.worst_ms = w_max; h.wf_draw = wf_d; h.wf_bot = wf_b; h.wf_pres = wf_p; w_max = 0;
            for (int q = 0; q < GFX_PROF_N + 3; q++) { h.pf_b[q] = wb[q]; h.pf_t[q] = wt[q]; wb[q] = 0; wt[q] = 0; } }
        gfx_begin(&gt);
        for (int q = 0; q < GFX_PROF_N; q++) gfx_prof_us[q] = 0;
        uint32_t t1 = arm11_ms;
        lv_wait = t1 - t0;
        h.ms = t0; h.sec = arm11_sec; h.frame++;
        if ((uint32_t)(t0 - slow_t0) >= 500u || h.frame == 1) {      /* slowly changing numbers are sampled twice a second so they do not dirty the screen every frame */
            slow_t0 = t0; h.pool_free = pa_free_count(); h.switches = sched_switches();
            h.wait_ms = lv_wait; h.draw_ms = lv_draw; h.present_ms = lv_pres; h.bot_ms = lv_bot; h.dirty_px = lv_px; h.frame_ms = lv_frame; h.fps = lv_fps;
            for (int q = 0; q < 6; q++) h.hist[q] = hl[q];
            for (int q = 0; q < 7; q++) h.miss[q] = lmiss[q];
            for (int q = 0; q < 5; q++) h.lc[q] = llc[q];
            h.preempted = lpre;
            h.missed = missed; h.late = late; h.late_heavy = late_heavy; h.vsync = gt.method; h.vsync_bot = gb.method;
            h.probe_top = gt.probe_code; h.probe_bot = gb.probe_code; h.vmax = gt.vmax; h.vline = gt.vline; h.fallbacks_top = gt.fallbacks; h.fallbacks_bot = gb.fallbacks;
        }
        if (bench_pending) { bench_pending = 0; home_bench(&gt, &h); full_b = 1; full_n = 1; }
        home_scroll(&h);

        int n = home_dirty_top(&shown, &h, full_n > 0, cur);
        int m = gfx_dmg_collect(&dmg, gt.di, cur, n, todo);   /* what changed since this buffer was last drawn */
        for (int i = 0; i < m; i++) {
            gfx_clip(&gt, todo[i].x, todo[i].y, todo[i].w, todo[i].h);
            home_draw_top(&gt, &h);
        }
        gfx_noclip(&gt);
        lv_px = area(todo, m);
        {   /* profile of this frame's top draw; keep the worst of the 2 s window */
            uint32_t q;
            for (q = 0; q < GFX_PROF_N; q++) pt[q] = gfx_prof_us[q] / 100u;
            pt[GFX_PROF_N] = (arm11_ms - t1) * 10u; pt[GFX_PROF_N + 1] = (uint32_t)m; pt[GFX_PROF_N + 2] = (uint32_t)lv_px / 1000u;
            if (pt[GFX_PROF_N] >= wt[GFX_PROF_N]) for (q = 0; q < GFX_PROF_N + 3; q++) wt[q] = pt[q];
            for (q = 0; q < GFX_PROF_N; q++) gfx_prof_us[q] = 0;
        }
        uint32_t t2 = arm11_ms;
        lv_draw = t2 - t1;

        /* bottom screen: also damage tracked, drawn before the top is presented so that both flips are requested together */
        uint32_t tb = arm11_ms;
        gfx_begin(&gb);
        int nb = home_dirty_bottom(&shown_b, &h, full_b > 0, curb);
        int mb = gfx_dmg_collect(&dmgb, gb.di, curb, nb, todob);
        for (int i = 0; i < mb; i++) {
            gfx_clip(&gb, todob[i].x, todob[i].y, todob[i].w, todob[i].h);
            home_draw_bottom(&gb, &h);
        }
        gfx_noclip(&gb);
        shown_b = h;
        lv_bot = arm11_ms - tb;
        {
            uint32_t q;
            for (q = 0; q < GFX_PROF_N; q++) pb[q] = gfx_prof_us[q] / 100u;
            pb[GFX_PROF_N] = lv_bot * 10u; pb[GFX_PROF_N + 1] = (uint32_t)mb; pb[GFX_PROF_N + 2] = (uint32_t)area(todob, mb) / 1000u;
            if (pb[GFX_PROF_N] >= wb[GFX_PROF_N]) for (q = 0; q < GFX_PROF_N + 3; q++) wb[q] = pb[q];
        }

        uint32_t t3 = arm11_ms;
        gfx_present_rects(&gt, cur, n);
        if (mb || !gb.hwflip) gfx_present_rects(&gb, curb, nb);   /* nothing changed on the bottom: no flip */
        lv_pres = arm11_ms - t3;
        shown = h;
        if (full_n) full_n--;
        if (full_b) full_b--;

        uint32_t k = keys(), e = k & ~prev;
        prev = k;
        launcher_poll();
        h.apps = launcher_view(); h.apps_gen = h.apps->gen;
        h.sd_busy = h.page == HOME_PAGE_APPS && sdfs_busy();
        if (h.notice[0] && (uint32_t)(arm11_ms - notice_t0) > 5000u) { h.notice[0] = 0; h.notice_gen++; }
        if (h.touch_on) {                                              /* a tap = a touch that starts now; rows are 34 px, the list starts at y 38 */
            uint32_t tx, ty;
            int down = home_touch_read(&tx, &ty);
            if (down && !touch_prev && (h.page == HOME_PAGE_MENU || h.page == HOME_PAGE_APPS)) {
                if (ty < 28) e |= KEY_B;
                else if (ty >= 38 && tx >= 8 && tx < 312) {
                    int row = 0;
                    while (row < 4 && ty >= 38u + 34u * (uint32_t)(row + 1)) row++;
                    if (ty < 38u + 34u * 5u) {
                        int idx = (h.page == HOME_PAGE_MENU ? h.top : h.atop) + row, n = h.page == HOME_PAGE_MENU ? HOME_ITEM_COUNT : (int)h.apps->n;
                        int *sel = h.page == HOME_PAGE_MENU ? &h.sel : &h.asel;
                        if (idx < n) { if (*sel == idx) e |= KEY_A; else *sel = idx; }
                    }
                }
            }
            touch_prev = down;
        }
        if (h.page == HOME_PAGE_MENU) {
            if (e & KEY_DOWN) h.sel = h.sel + 1 == HOME_ITEM_COUNT ? 0 : h.sel + 1;
            if (e & KEY_UP)   h.sel = h.sel == 0 ? HOME_ITEM_COUNT - 1 : h.sel - 1;
            if (e & KEY_A) {
                switch (h.sel) {
                case HOME_ITEM_APPS:
                    h.page = HOME_PAGE_APPS;
                    if (h.apps->scan == APPS_SCAN_NONE) launcher_scan();
                    break;
                case HOME_ITEM_TOUCH:
                    if (!h.touch_on) {
                        if (home_touch_start()) { h.touch_on = 1; touch_prev = 1; }
                        else { ui_cat(h.notice, sizeof h.notice, "Touch: no touch controller found"); h.notice_gen++; notice_t0 = arm11_ms; }
                    } else h.touch_on = 0;
                    full_b = 1;
                    break;
                case HOME_ITEM_SD: quit = 1; break;
                case HOME_ITEM_MONITOR: {
                    gfx_sync(&gt); gfx_sync(&gb);                   /* let pending flips finish, then hand over the visible buffers */
                    fb_t a = gfx_front_fb(&gt), b = gfx_front_fb(&gb);
                    screens_set_front(&a, &b);
                    kgfx_top = 0; kgfx_bot = 0; gfx_home_active = 0;
                    kmon_run(&a, &b);                               /* returns on START */
                    kgfx_top = &gt; kgfx_bot = &gb; gfx_home_active = 1;
                    prev = keys(); full_n = 1; full_b = 1;
                    break;
                }
                case HOME_ITEM_GFX: h.page = HOME_PAGE_GFX; h.bench_valid = 0; bench_pending = 1; break;
                case HOME_ITEM_THEME: ui_theme = ui_theme == &ui_theme_dark ? &ui_theme_light : &ui_theme_dark; full_n = 1; full_b = 1; break;
                case HOME_ITEM_PRESENT: {
                    int to_hw = !gt.hwflip;
                    gfx_set_hwflip(&gt, to_hw); gfx_set_hwflip(&gb, to_hw);
                    h.mode_top = gt.mode; h.mode_bot = gb.mode; h.vsync = gt.method; h.vsync_bot = gb.method; full_n = 1; full_b = 1;
                    break;
                }
                case HOME_ITEM_FASTMEM:
                    h.fastmem = !h.fastmem; set_fastmem(&ft, &fbt, h.fastmem);
                    full_n = 1; full_b = 1;
                    break;
                case HOME_ITEM_VSYNC:
                    gfx_vsync_allowed = !gt.method;
                    gfx_set_vsync(&gt, gfx_vsync_allowed); gfx_set_vsync(&gb, gfx_vsync_allowed);
                    h.vsync = gt.method; h.vsync_bot = gb.method; h.probe_top = gt.probe_code; h.probe_bot = gb.probe_code; h.vmax = gt.vmax; h.vline = gt.vline; full_n = 1; full_b = 1;
                    break;
                case HOME_ITEM_FASTTEXT: gfx_opt_fasttext = !gfx_opt_fasttext; full_b = 1; full_n = 1; break;
                case HOME_ITEM_SETTLE2: gfx_opt_settle2 = !gfx_opt_settle2; full_b = 1; full_n = 1; break;
                case HOME_ITEM_RESET:
                    late = 0; missed = 0; h.missed = 0; h.preempted = 0; late_heavy = 0; w_max = 0; gt.fallbacks = 0; gb.fallbacks = 0;
                    lpre = 0; for (int q = 0; q < 5; q++) { h.lc[q] = 0; llc[q] = 0; }
                    for (int q = 0; q < 6; q++) { h.hist[q] = 0; hl[q] = 0; }
                    for (int q = 0; q < 7; q++) { h.miss[q] = 0; lmiss[q] = 0; }
                    h.late = 0; h.late_heavy = 0; full_b = 1; full_n = 1;
                    break;
                case HOME_ITEM_ABOUT: h.page = HOME_PAGE_ABOUT; break;
                }
            }
        } else if (h.page == HOME_PAGE_APPS) {
            int n = (int)h.apps->n;
            if (n && (e & KEY_DOWN)) h.asel = h.asel + 1 >= n ? 0 : h.asel + 1;
            if (n && (e & KEY_UP))   h.asel = h.asel == 0 ? n - 1 : h.asel - 1;
            if (n && (e & KEY_R))    h.asel = h.asel + 5 >= n ? n - 1 : h.asel + 5;
            if (n && (e & KEY_L))    h.asel = h.asel < 5 ? 0 : h.asel - 5;
            if (e & KEY_Y) launcher_scan();
            if (e & KEY_B) { if (h.apps->run == APPS_RUN_LOADING || h.apps->run == APPS_RUN_RUNNING) launcher_stop(); else h.page = HOME_PAGE_MENU; }
            if ((e & KEY_A) && n) {
                int r = launcher_launch((uint32_t)h.asel);
                if (r == 1) {                                          /* games and homebrew cannot be started yet: back to the home screen */
                    h.notice[0] = 0; ui_cat(h.notice, sizeof h.notice, launcher_entry_name((uint32_t)h.asel)); ui_cat(h.notice, sizeof h.notice, ": launching is not available yet");
                    h.notice_gen++; notice_t0 = arm11_ms;
                    h.page = HOME_PAGE_MENU;
                }
            }
        } else {
            if (e & KEY_B) { h.page = HOME_PAGE_MENU; }
            if (h.page == HOME_PAGE_GFX && (e & KEY_A)) { h.bench_valid = 0; bench_pending = 1; }
        }

        fps_n++;
        if ((uint32_t)(arm11_ms - fps_t0) >= 1000u) { lv_fps = fps_n; fps_n = 0; fps_t0 = arm11_ms; }
        lv_frame = arm11_ms - t0;
        if (!gt.hwflip) { if (lv_frame < 16) thread_sleep(16 - lv_frame); else thread_sleep(1); }   /* hw flip: presenting waits for the refresh, which paces the loop */
    }

    gfx_sync(&gt); gfx_sync(&gb);
    *top_out = gfx_front_fb(&gt); *bot_out = gfx_front_fb(&gb);
    screens_set_front(top_out, bot_out);
    kgfx_top = 0; kgfx_bot = 0; gfx_home_active = 0;
}
