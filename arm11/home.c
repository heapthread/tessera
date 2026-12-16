/* M5: home screen runner. Double-buffered drawing on both screens (VRAM spare buffers), live diagnostics, menu by D-pad. */
#include <stdint.h>
#include "home.h"
#include "kmon.h"
#include "hw/lcd.h"
#include "hw/hid.h"
#include "parse.h"
#include "../gfx/home_view.h"
#include "../kernel/vm.h"
#include "../kernel/palloc.h"
#include "../kernel/sched.h"

extern volatile uint32_t arm11_ms;
extern gfx_t *kgfx_top, *kgfx_bot;
extern volatile int gfx_home_active;
void screens_set_front(const fb_t *t, const fb_t *b);

uint32_t gfx_ms(void) { return arm11_ms; }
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
    uint32_t rng[3][2];
    rng[0][0] = (uint32_t)(uintptr_t)ft.base;  rng[0][1] = rng[0][0] + ft.stride * ft.width;
    rng[1][0] = (uint32_t)(uintptr_t)fbt.base; rng[1][1] = rng[1][0] + fbt.stride * fbt.width;
    uint8_t *sp_t = vram_spare(ft.stride * ft.width, (const uint32_t (*)[2])rng, 2);
    if (sp_t) { rng[2][0] = (uint32_t)(uintptr_t)sp_t; rng[2][1] = rng[2][0] + ft.stride * ft.width; }
    uint8_t *sp_b = sp_t ? vram_spare(fbt.stride * fbt.width, (const uint32_t (*)[2])rng, 3) : 0;
    set_fastmem(&ft, &fbt, fastmem);          /* write-combining screen memory: the big speed-up (see docs/gfx.md) */
    if (!sp_t || !sp_b) {                      /* no VRAM window: draw straight to the screens, nothing else changes */
        gfx_init_single(&gt, &ft); gfx_init_single(&gb, &fbt);
    } else {
        gfx_init_double(&gt, &ft, (volatile uint32_t *)PDC0_BASE, 1, sp_t, allow_hwflip);
        gfx_init_double(&gb, &fbt, (volatile uint32_t *)PDC1_BASE, 0, sp_b, allow_hwflip);
    }
    kgfx_top = &gt; kgfx_bot = &gb; gfx_home_active = 1;

    home_t h = { 0 }, shown;
    h.mode_top = gt.mode; h.mode_bot = gb.mode;
    h.fastmem = fastmem;
    h.dcache = vm_dcache_on();
    h.fb_addr[0] = (uint32_t)(uintptr_t)ft.base; h.fb_addr[1] = (uint32_t)(uintptr_t)fbt.base;
    h.fb_addr[2] = (uint32_t)(uintptr_t)sp_t; h.fb_addr[3] = (uint32_t)(uintptr_t)sp_b;
    h.pool_total = pa_total();
    shown = h;
    gfx_rect_t last[HOME_MAX_RECTS], cur[HOME_MAX_RECTS], todo[2 * HOME_MAX_RECTS];
    int n_last = 0, full_n = 2, bot_dirty = 2, bench_pending = 0, quit = 0;
    uint32_t prev = keys(), fps_t0 = arm11_ms, fps_n = 0, slow_t0 = 0;
    extern volatile uint32_t arm11_sec;

    while (!quit) {
        uint32_t t0 = arm11_ms;
        gfx_begin(&gt);
        uint32_t t1 = arm11_ms;
        h.wait_ms = t1 - t0;
        h.ms = t0; h.sec = arm11_sec; h.frame++;
        if ((uint32_t)(t0 - slow_t0) >= 500u || h.frame == 1) { slow_t0 = t0; h.pool_free = pa_free_count(); h.switches = sched_switches(); }
        if (bench_pending) { bench_pending = 0; home_bench(&gt, &h); bot_dirty = 2; full_n = 2; }

        int n = home_dirty_top(&shown, &h, full_n > 0, cur);
        int m = 0;
        for (int i = 0; i < n; i++) todo[m++] = cur[i];
        if (gt.hwflip || !gt.buf[1])           /* the draw target is two frames old with hardware flipping: also redo last frame's damage */
            for (int i = 0; i < n_last; i++) todo[m++] = last[i];
        for (int i = 0; i < m; i++) {
            gfx_clip(&gt, todo[i].x, todo[i].y, todo[i].w, todo[i].h);
            home_draw_top(&gt, &h);
        }
        gfx_noclip(&gt);
        h.dirty_px = area(todo, m);
        uint32_t t2 = arm11_ms;
        h.draw_ms = t2 - t1;
        gfx_present_rects(&gt, cur, n);
        h.present_ms = arm11_ms - t2;
        shown = h;
        for (int i = 0; i < n; i++) last[i] = cur[i];
        n_last = n;
        if (full_n) full_n--;

        uint32_t tb = arm11_ms;
        if (bot_dirty) {
            gfx_begin(&gb);
            home_draw_bottom(&gb, &h);
            gfx_present(&gb);
            if (!gb.hwflip) bot_dirty = 0; else bot_dirty--;   /* with flipping both buffers need the new picture */
        }
        h.bot_ms = arm11_ms - tb;

        uint32_t k = keys(), e = k & ~prev;
        prev = k;
        if (h.page == HOME_PAGE_MENU) {
            if (e & KEY_DOWN) { h.sel = h.sel + 1 == HOME_ITEM_COUNT ? 0 : h.sel + 1; bot_dirty = 2; }
            if (e & KEY_UP)   { h.sel = h.sel == 0 ? HOME_ITEM_COUNT - 1 : h.sel - 1; bot_dirty = 2; }
            if (e & KEY_A) {
                bot_dirty = 2;
                switch (h.sel) {
                case HOME_ITEM_SD: quit = 1; break;
                case HOME_ITEM_MONITOR: {
                    gfx_begin(&gt); gfx_begin(&gb);                 /* let pending flips finish, then hand over the visible buffers */
                    fb_t a = gfx_front_fb(&gt), b = gfx_front_fb(&gb);
                    screens_set_front(&a, &b);
                    kgfx_top = 0; kgfx_bot = 0; gfx_home_active = 0;
                    kmon_run(&a, &b);                               /* returns on START */
                    kgfx_top = &gt; kgfx_bot = &gb; gfx_home_active = 1;
                    prev = keys(); full_n = 2;
                    break;
                }
                case HOME_ITEM_GFX: h.page = HOME_PAGE_GFX; h.bench_valid = 0; bench_pending = 1; break;
                case HOME_ITEM_THEME: ui_theme = ui_theme == &ui_theme_dark ? &ui_theme_light : &ui_theme_dark; full_n = 2; break;
                case HOME_ITEM_PRESENT: {
                    int to_hw = !gt.hwflip;
                    gfx_set_hwflip(&gt, to_hw); gfx_set_hwflip(&gb, to_hw);
                    h.mode_top = gt.mode; h.mode_bot = gb.mode; full_n = 2;
                    break;
                }
                case HOME_ITEM_FASTMEM:
                    h.fastmem = !h.fastmem; set_fastmem(&ft, &fbt, h.fastmem);
                    full_n = 2;
                    break;
                case HOME_ITEM_ABOUT: h.page = HOME_PAGE_ABOUT; break;
                }
            }
        } else {
            if (e & KEY_B) { h.page = HOME_PAGE_MENU; bot_dirty = 2; }
            if (h.page == HOME_PAGE_GFX && (e & KEY_A)) { h.bench_valid = 0; bench_pending = 1; bot_dirty = 2; }
        }

        fps_n++;
        if ((uint32_t)(arm11_ms - fps_t0) >= 1000u) { h.fps = fps_n; fps_n = 0; fps_t0 = arm11_ms; }
        h.frame_ms = arm11_ms - t0;
        if (h.frame_ms < 16) thread_sleep(16 - h.frame_ms); else thread_sleep(1);
    }

    gfx_begin(&gt); gfx_begin(&gb);
    *top_out = gfx_front_fb(&gt); *bot_out = gfx_front_fb(&gb);
    screens_set_front(top_out, bot_out);
    kgfx_top = 0; kgfx_bot = 0; gfx_home_active = 0;
}
